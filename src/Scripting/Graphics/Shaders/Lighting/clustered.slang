module clustered;

uniform Texture3D<uint>.Handle Clusters;
uniform StructuredBuffer<uint>.Handle LightIndices;
uniform uint DirectionalLightCount;

import pointLight;
import spotLight;
import directionalLight;
import rectangleLight;
import sphereLight;
import pixel;
import physicallyBased;

uint2 getTileInfo(uint3 tilePosition) { return Clusters.Load(uint4(tilePosition, 0)); }

// uint2(index, type)
uint2 getLightInfo(uint lightIndex) {
  // 14 bits for the index, 2 bits for the type
  uint data = LightIndices[lightIndex];

  return uint2(data >> 3u, data & 0x7u);
}

float3 sampleLighting(const Pixel pixel, const float3 worldPosition, const float3 viewDirection, const float NoV, const uint2 info, const int cascade,
                      const float cascadeBlending, inout uint rnd, uint pixelIndex) {
  // lights in the buffer are layed out as:
  // Point -> Spot -> Area -> Sphere
  // No directional lights in the buffer since those aren't culled

  // info: uint2(index, count)

  float3 Lo = float3(0.0);

  uint offset = 0u;
  uint2 lightInfo = getLightInfo(info.x);

  if (info.y > 1u) {
    while (offset < info.y && lightInfo.y != uint(SHADER_LIGHT_TYPE)) {
      offset++;
      lightInfo = getLightInfo(info.x + offset);
    }
  }

#ifdef SHADER_LIGHT_TYPE_DIRECTIONAL
  while (lightInfo.y == (uint(POINT_LIGHT)) && offset < info.y) {
    Lo += samplePointLight(worldPosition, lightInfo.x, pixel, viewDirection, NoV, rnd, pixelIndex);
    offset++;
    lightInfo = getLightInfo(info.x + offset);
  }
#elif defined(SHADER_LIGHT_TYPE_POINT)
  while (lightInfo.y == (uint(SPOT_LIGHT)) && offset < info.y) {
    Lo += sampleSpotLight(worldPosition, lightInfo.x, pixel, viewDirection, NoV, pixelIndex);
    offset++;
    lightInfo = getLightInfo(info.x + offset);
  }
#elif defined(SHADER_LIGHT_TYPE_SPOT)
  while (lightInfo.y == (uint(AREA_LIGHT)) && offset < info.y) {
    Lo += sampleAreaLight(worldPosition, lightInfo.x, pixel, viewDirection, pixelIndex);
    offset++;
    lightInfo = getLightInfo(info.x + offset);
  }
#elif defined(SHADER_LIGHT_TYPE_SPHERE)
  while (lightInfo.y == (uint(SPHERE_LIGHT)) && offset < info.y) {
    Lo += sampleSphereLight(worldPosition, lightInfo.x, pixel, viewDirection, pixelIndex);
    offset++;
    lightInfo = getLightInfo(info.x + offset);
  }
#elif defined(SHADER_LIGHT_TYPE_RECTANGLE)
  for (uint i = 0u; i < DirectionalLightAmount; i++) {
    Lo += sampleDirectionalLight(worldPosition, i, pixel, viewDirection, NoV, cascade, cascadeBlending, rnd, pixelIndex);
  }
#endif

  return Lo;
}
