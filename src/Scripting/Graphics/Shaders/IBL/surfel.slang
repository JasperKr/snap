module surfel;

import utils;
import pixel;
import physicallyBased;

import directionalLight;
import constants;

public struct Surfel {
  public float3 Position;
  public uint AlbedoMetallic; // [r,g,b,me]

  public uint2 EmissiveRoughnessReflectance; // [r, r, g, g] [b, b, ro, re]
  uint Normal;
  uint ViewDirection;

  public half3 GetAlbedo() { return unpackUnorm4x8ToHalf(AlbedoMetallic).rgb; }
  public half3 GetNormal() { return UnpackNormal(Normal).rgb; }
  public half3 GetViewDirection() { return UnpackNormal(ViewDirection).rgb; }
  public half3 GetEmissive() { return half3(unpackHalf2x16ToHalf(EmissiveRoughnessReflectance.r), unpackHalf2x16ToHalf(EmissiveRoughnessReflectance.g).r); }
  public half GetMetallic() { return unpackUnorm4x8ToHalf(AlbedoMetallic).a; }
  public half GetPerceptualRoughness() { return unpackUnorm4x8ToHalf(EmissiveRoughnessReflectance.g).z; }
  public half GetReflectance() { return unpackUnorm4x8ToHalf(EmissiveRoughnessReflectance.g).w; }
  public bool IsSkyboxSurfel() { return Normal == uint.maxValue; }

  // Only valid after having shaded
  public float3 ReadIncomingLight() { return float3(asfloat(EmissiveRoughnessReflectance), asfloat(AlbedoMetallic)); }

  public static Surfel CreateSkyboxSurfel(half3 rayDirection) {
    Surfel surfel;

    surfel.ViewDirection = PackNormal(rayDirection);
    surfel.Normal = uint.maxValue;

    return surfel;
  }

  public static Surfel Create(float3 position, half3 normal, half3 raydirection, half3 albedo, half metallic, half perceptualRoughness, half reflectance,
                              half3 emissive) {
    Surfel surfel;

    surfel.Position = position;
    surfel.Normal = PackNormal(normal);
    surfel.AlbedoMetallic = packUnorm4x8(half4(albedo, metallic));
    surfel.EmissiveRoughnessReflectance =
        uint2(packHalf2x16(emissive.rg),
              (packHalf2x16(emissive.bb) & 0xFFFFU) | ((packUnorm4x8(half4(perceptualRoughness, reflectance, (half)0.0F, (half)0.0F)) & 0xFFFFU) << 16U));
    surfel.ViewDirection = PackNormal(raydirection);

    return surfel;
  }

  public float3 Shade(inout uint RngState) {
    half3 viewDirection = GetViewDirection();

    Pixel pixel;
    pixel.Normal = GetNormal();
    pixel.Albedo = GetAlbedo();
    pixel.Metallic = GetMetallic();
    pixel.PerceptualRoughness = GetPerceptualRoughness();
    pixel.Roughness = CalculateRoughness(pixel.PerceptualRoughness);
    pixel.Fresnel0 = ComputeFresnel0(pixel.Albedo, pixel.Metallic, GetReflectance());
    pixel.NoV = ClampNoV(dot(pixel.Normal, viewDirection));
    pixel.LambdaV = ComputeLambdaV(pixel.Roughness, pixel.NoV);

    float3 incomingLight = float3(0.0F);

    for (int i = 0; i < DirectionalLightCount; i++) {
      var light = DirectionalLights.Load(i);
      float3 incoming = light.GetIntensityAt(Position, pixel, viewDirection);

      if (any(incoming > 0.0F)) {
        incoming *= float(!light.TraceShadowHashNoise(Position, pixel.Normal, RngState));
      }

      incomingLight += incoming;
    }

    return incomingLight;
  }
};
