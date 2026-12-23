import camera;
import constants;
import utils;

import pointLight;
import rectangleLight;
import sphereLight;
import spotLight;

uniform WTexture3D<uint>.Handle Clusters;
uniform RWStructuredBuffer<uint>.Handle LightIndices; // 16 bits per light, 13 index, 3 type.
uniform RWStructuredBuffer<uint>.Handle LightCount;   // (2^3; 3 being the bit count for types) 8 size uint count buffer;
uniform Sampler2D.Handle LoZTexture;

bool sphereConeIntersection(float4 sphereCenter, float3 tileCenter, float tileCos, float tileSin, out float near, out float far) {
  float lightDistSqr = dot(sphereCenter.xyz, sphereCenter.xyz);
  float lightDist = sqrt(lightDistSqr);
  float3 lightCenterVec = sphereCenter.xyz / lightDist;
  float lightSin = saturate(sphereCenter.w / lightDist);
  float lightCos = sqrt(1.0 - lightSin * lightSin);

  float lightTileCos = dot(lightCenterVec, tileCenter);
  float lightTileSin = sqrt(1.0 - lightTileCos * lightTileCos);
  // sum angle = light cone half angle + tile cone half angle
  float sumCos = sphereCenter.w > lightDist ? -1.0 : (tileCos * lightCos - tileSin * lightSin);

  // diff angle = sum angle - tile cone half angle
  // clamp to handle the case when light center is within tile cone
  float diffSin = saturate(lightTileSin * tileCos - lightTileCos * tileSin);
  float diffCos = diffSin == 0.0 ? 1.0 : lightTileCos * tileCos + lightTileSin * tileSin;
  float lightTileDistOffset = sqrt(sphereCenter.w * sphereCenter.w - lightDistSqr * diffSin * diffSin);
  float lightTileDistBase = lightDist * diffCos;

  near = lightTileDistBase - lightTileDistOffset;
  far = lightTileDistBase + lightTileDistOffset;

  return lightTileCos >= sumCos;
}

bool PointLightVisible(float3 tileCenter, float tileCos, float tileSin, out float near, out float far, uint lightIndex) {
  var light = PointLights[lightIndex];

  float3 position = CameraData[0].WorldToView(light.GetPosition());
  return sphereConeIntersection(float4(position, light.Range), tileCenter, tileCos, tileSin, near, far);
}

bool SpotLightVisible(float3 tileCenter, float tileCos, float tileSin, out float near, out float far, uint lightIndex) {
  var light = SpotLights[lightIndex];

  float3 position = CameraData[0].WorldToView(light.GetPosition());
  return sphereConeIntersection(float4(position, light.Range), tileCenter, tileCos, tileSin, near, far);
}

bool RectangleLightVisible(float3 tileCenter, float tileCos, float tileSin, out float near, out float far, uint lightIndex) {
  var light = RectangleLights[lightIndex];

  float3 position = CameraData[0].WorldToView(light.GetPosition());
  return sphereConeIntersection(float4(position, light.Range), tileCenter, tileCos, tileSin, near, far);
}

bool SphereLightVisible(float3 tileCenter, float tileCos, float tileSin, out float near, out float far, uint lightIndex) {
  var light = SphereLights[lightIndex];

  float3 position = CameraData[0].WorldToView(light.GetPosition());
  return sphereConeIntersection(float4(position, light.Range), tileCenter, tileCos, tileSin, near, far);
}

// 13-bit index, 3-bit type
uint getIndex(uint index, uint type) { return clamp((index << 3u) | type, 0u, 0xFFFFu); }

static const uint MaxLightsPerCluster = 256;
#define TILE_CLUSTER_COUNT 8
#define THREAD_COUNT 64

groupshared uint[TILE_CLUSTER_COUNT][MaxLightsPerCluster / 2] ClusterLightIndices;
groupshared uint[TILE_CLUSTER_COUNT] ClusterLightCount;

void writeTileLightIndex(uint cluster, uint index, uint arrayIndex) {
  index <<= (arrayIndex & 1u) * 16u;
  InterlockedOr(ClusterLightIndices[cluster][arrayIndex / 2u], index);
}

uint readTileLightIndex(uint cluster, uint arrayIndex) { return (ClusterLightIndices[cluster][arrayIndex / 2u] >> ((arrayIndex & 1u) * 16u)) & 0xFFFFu; }

uint packTileData(uint index, uint count) {
  index = clamp(index, 0u, (1u << 8U) - 1u);
  count = clamp(count, 0u, (1u << 24u) - 1u);

  return (index << 8u) | count;
}

uniform uint2 TileCount;

[shader("compute")]
[numthreads(8, 8, 1)]
[WaveSize(TILE_CLUSTER_COUNT, THREAD_COUNT)]
void computeMain(uint2 group: SV_GroupID, uint2 localID: SV_GroupThreadID, uint localIdx: SV_GroupIndex) {
  // Reset ClusterLightIndices, because we atomicOr them, they need to be cleared first
  for (uint i = localIdx; i < MaxLightsPerCluster / 2; i += THREAD_COUNT)
    for (uint clusterIndex = 0u; clusterIndex < TILE_CLUSTER_COUNT; clusterIndex++)
      ClusterLightIndices[clusterIndex][i] = 0u;

  if (localIdx < TILE_CLUSTER_COUNT)
    ClusterLightCount[localIdx] = 0u;

  uint workgroupTileIndex = group.y * TileCount.x + group.x;
  group = min(group, TileCount - 1);

  float viewFar = LoZTexture.SampleLevelZero(group).r;

  float2 uv0 = float2(group) / float2(TileCount);
  float2 uv05 = float2(group + 0.5) / float2(TileCount);
  float2 uv1 = float2(group + 1) / float2(TileCount);

  float3[2] sides = float3[2](CameraData[0].GetRayDirection(uv0), CameraData[0].GetRayDirection(uv1));

  // 1 / (sqrt(2) / 2) or sqrt(2)
  // * n for the factor at the edges of the screen
  // float edgeFactor = length(0.5 - uv05) * (1.41421356237 * 0.01) + 0.0003;

  // calculate tile cone
  float3 tileCenterVec = CameraData[0].GetRayDirection(uv05);
  float tileCos = dot(sides[0], sides[1]) - 0.00025;
  float tileSin = sqrt(1.0 - tileCos * tileCos);

  float stepSize = 1.0 / float(TILE_CLUSTER_COUNT);

  float tileDistMax = length(CameraData[0].ClipToView(float3(uv05, viewFar))) + 0.05;
  tileDistMax *= stepSize;

  if (any(group >= TileCount))
    return;

  GroupMemoryBarrierWithGroupSync();

  for (uint i = localIdx; i < PointLightCount; i += THREAD_COUNT) {
    float near, far;
    if (PointLightVisible(tileCenterVec, tileCos, tileSin, near, far, i)) {
      for (uint clusterIndex = 0u; clusterIndex < TILE_CLUSTER_COUNT; clusterIndex++) {
        if (!(near <= tileDistMax * float(clusterIndex + 1u) && far >= tileDistMax * float(clusterIndex)))
          continue;

        uint count = WaveActiveCountBits(true);
        uint idx = 0;

        if (WaveIsFirstLane()) {
          InterlockedAdd(ClusterLightCount[clusterIndex], count, idx);
        }

        uint tileIndex = WaveReadLaneFirst(idx) + WavePrefixSum(1u);
        writeTileLightIndex(clusterIndex, getIndex(i, PointLight::Type), tileIndex);
      }
    }
  }

  // Assure lights are added in the correct order
  if (SpotLightCount > 0)
    GroupMemoryBarrierWithGroupSync();

  for (uint i = localIdx; i < SpotLightCount; i += THREAD_COUNT) {
    float near, far;
    if (SpotLightVisible(tileCenterVec, tileCos, tileSin, near, far, i)) {
      for (uint clusterIndex = 0u; clusterIndex < TILE_CLUSTER_COUNT; clusterIndex++) {
        if (!(near <= tileDistMax * float(clusterIndex + 1u) && far >= tileDistMax * float(clusterIndex)))
          continue;

        uint count = WaveActiveCountBits(true);
        uint idx = 0;

        if (WaveIsFirstLane()) {
          InterlockedAdd(ClusterLightCount[clusterIndex], count, idx);
        }

        uint tileIndex = WaveReadLaneFirst(idx) + WavePrefixSum(1u);
        writeTileLightIndex(clusterIndex, getIndex(i, SpotLight::Type), tileIndex);
      }
    }
  }

  if (RectangleLightCount > 0)
    GroupMemoryBarrierWithGroupSync();

  for (uint i = localIdx; i < RectangleLightCount; i += THREAD_COUNT) {
    float near, far;
    if (RectangleLightVisible(tileCenterVec, tileCos, tileSin, near, far, i)) {
      for (uint clusterIndex = 0u; clusterIndex < TILE_CLUSTER_COUNT; clusterIndex++) {
        if (!(near <= tileDistMax * float(clusterIndex + 1u) && far >= tileDistMax * float(clusterIndex)))
          continue;

        uint count = WaveActiveCountBits(true);
        uint idx = 0;

        if (WaveIsFirstLane()) {
          InterlockedAdd(ClusterLightCount[clusterIndex], count, idx);
        }

        uint tileIndex = WaveReadLaneFirst(idx) + WavePrefixSum(1u);
        writeTileLightIndex(clusterIndex, getIndex(i, RectangleLight::Type), tileIndex);
      }
    }
  }

  if (SphereLightCount > 0)
    GroupMemoryBarrierWithGroupSync();

  for (uint i = localIdx; i < SphereLightCount; i += THREAD_COUNT) {
    float near, far;
    if (SphereLightVisible(tileCenterVec, tileCos, tileSin, near, far, i)) {
      for (uint clusterIndex = 0u; clusterIndex < TILE_CLUSTER_COUNT; clusterIndex++) {
        if (!(near <= tileDistMax * float(clusterIndex + 1u) && far >= tileDistMax * float(clusterIndex)))
          continue;

        uint count = WaveActiveCountBits(true);
        uint idx = 0;

        if (WaveIsFirstLane()) {
          InterlockedAdd(ClusterLightCount[clusterIndex], count, idx);
        }

        uint tileIndex = WaveReadLaneFirst(idx) + WavePrefixSum(1u);
        writeTileLightIndex(clusterIndex, getIndex(i, SphereLight::Type), tileIndex);
      }
    }
  }

  GroupMemoryBarrierWithGroupSync();

  if (localIdx > TILE_CLUSTER_COUNT)
    return;

  uint indicesSum = WaveActiveSum(ClusterLightCount[localIdx]);
  uint index = 0;

  if (localIdx == 0)
    InterlockedAdd(LightCount[0], indicesSum, index);

  index = WaveReadLaneFirst(index);

  uint count = ClusterLightCount[localIdx];
  index += WavePrefixSum(count);

  Clusters.Store(uint3(group, localIdx), (index & 0x00FFFFFFU) | count << 24u);
  for (uint i = 0u; i < count; i++)
    LightIndices[index++] = readTileLightIndex(localIdx, i);
}
