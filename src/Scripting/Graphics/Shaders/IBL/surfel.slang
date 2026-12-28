module surfel;

import utils;
import pixel;
import physicallyBased;

import directionalLight;

public struct Surfel {
  public float3 Position;
  uint AlbedoMetallic; // [r,g,b,me]

  uint2 EmissiveRoughnessReflectance; // [r, r, g, g] [b, b, ro, re]
  uint Normal;
  uint ViewDirection;

  public half3 GetAlbedo() { return unpackUnorm4x8ToHalf(AlbedoMetallic).rgb; }
  public half3 GetNormal() { return normalize(unpackSnorm4x8ToHalf(Normal).rgb); }
  public half3 GetViewDirection() { return normalize(unpackSnorm4x8ToHalf(ViewDirection).rgb); }
  public half3 GetEmissive() { return half3(unpackHalf2x16ToHalf(EmissiveRoughnessReflectance.r), unpackHalf2x16ToHalf(EmissiveRoughnessReflectance.g).r); }
  public half GetMetallic() { return unpackUnorm4x8ToHalf(AlbedoMetallic).a; }
  public half GetPerceptualRoughness() { return unpackUnorm4x8ToHalf(EmissiveRoughnessReflectance.g).z; }
  public half GetReflectance() { return unpackUnorm4x8ToHalf(EmissiveRoughnessReflectance.g).w; }
  public uint GetProbeIndex() { return (Normal & 0xFF000000U) >> 24U | (ViewDirection & 0xFF000000U) >> 16U; }

  [mutating]
  public void OverrideDataWithIncomingLight(float3 IncomingLight) {
    AlbedoMetallic = bit_cast<uint>(IncomingLight.x);
    Normal = bit_cast<uint>(IncomingLight.y);
    ViewDirection = bit_cast<uint>(IncomingLight.z);
  }

  // Only valid after having shaded
  public float3 ReadIncomingLight() { return float3(bit_cast<float>(AlbedoMetallic), bit_cast<float>(Normal), bit_cast<float>(ViewDirection)); }

  public __init(float3 position, half3 normal, half3 raydirection, half3 albedo, half metallic, half perceptualRoughness, half reflectance, half3 emissive,
                uint probeIndex) {
    // We have a 16x16x16 grid of probes per cascade, so we need log2(16^3): 12 bits to store the index in the cascade.
    // We have 8 cascades; log2(8): 3, so we require 15 bits for probe indices.

    Position = position;
    Normal = packSnorm4x8(half4(normal, 0)) | (probeIndex & 0xFFU) << 24U;
    AlbedoMetallic = packUnorm4x8(half4(albedo, metallic));
    EmissiveRoughnessReflectance =
        uint2(packHalf2x16(emissive.rg),
              (packHalf2x16(emissive.bb) & 0xFFFFU) | ((packUnorm4x8(half4(perceptualRoughness, reflectance, (half)0.0F, (half)0.0F)) & 0xFFFFU) << 16U));
    ViewDirection = packSnorm4x8(half4(raydirection, 0)) | (probeIndex & 0xFF00U) << 16U;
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
