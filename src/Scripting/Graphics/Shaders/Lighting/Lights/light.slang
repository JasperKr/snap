module light;

import pixel;

public struct Light {};

public uniform Sampler2DArray<float>.Handle ShadowVisibilityTexture;

public enum LightType : uint {
  None,
  DirectionalLight,
  PointLight,
  SpotLight,
  RectangleLight,
  SphereLight,
};

#define LT_NONE 0
#define LT_DIRECTIONAL_LIGHT 1
#define LT_POINT_LIGHT 2
#define LT_SPOT_LIGHT 3
#define LT_RECTANGLE_LIGHT 4
#define LT_SPHERE_LIGHT 5

public interface ILight {
  float3 GetPosition();
  float4 GetRotation();
  float GetIntensity();
  float3 GetColor();

  float3 GetIntensityAt(float3 WorldPosition, Pixel pixel, float3 ViewDirection);

  bool TraceShadowBlueNoise(float3 WorldPosition, float3 Normal, uint2 screenCoords, uint frameRandomState);
  bool TraceShadowHashNoise(float3 WorldPosition, float3 Normal, inout uint RngState);

  float SampleShadow(int2 screenCoords);
};

public float AttenuateCusp(float distance, float radius, float falloff) {
  float s = distance / radius;

  if (s >= 1.0) {
    return 0.0;
  }

  float s2 = s * s;
  float iS2 = 1.0 - s2;

  return (iS2 * iS2) / (1.0 + falloff * s);
}
