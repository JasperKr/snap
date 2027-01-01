module sampleDDGI;

import ddgiProbe;
import helpers;
import constants;

uniform Texture2DArray<float3>.Handle DDGIRadiance;
uniform Texture2DArray<float2>.Handle DDGIDepth;
uniform StructuredBuffer<Cascade>.Handle Cascades;
uniform StructuredBuffer<Probe>.Handle DDGIProbes;

bool IsWithinAABB(float3 position, float3 aabbMin, float3 aabbMax) { return all(position > aabbMin) && all(position < aabbMax); }

int GetCascade(float3 position) {
  for (int i = 0; i < 8; i++) {
    var cascade = Cascades[i];

    if (IsWithinAABB(position, cascade.Position, cascade.Position + cascade.Size)) {
      return i;
    }
  }

  return -1;
}

float3 GetProbePosition(float3 position, int cascadeIndex, out float3 ijk) {
  var cascade = Cascades[cascadeIndex];

  float3 localPosition = (position - cascade.Position) / cascade.Size * 16.0F;
  float3 rootPosition = floor(localPosition);

  ijk = localPosition - rootPosition;

  return position - cascade.Position;
}

public float3 SampleDDGI(float3 position, float3 normal) {
  int cascadeIndex = GetCascade(position);

  if (cascadeIndex == -1) {
    return float3(0.0F);
  }

  float3 ijk;
  float3 rootPosition = GetProbePosition(position, cascadeIndex, ijk);
  float totalWeight = 0.0F;
  float3 incomingLight = float3(0.0F);

  var cascade = Cascades[cascadeIndex];
  float3 probeOffset = cascade.Size / 16.0F;
  uint3 probeGridPosition = clamp((uint3)floor(rootPosition / cascade.Size * 16.0F), 0, 14);
  float2 uvs = EncodeOctahedron(normal);

  uint3 currentSample = uint3(0);
  for (currentSample.x = 0; currentSample.x < 2; currentSample.x++) {
    for (currentSample.y = 0; currentSample.y < 2; currentSample.y++) {
      for (currentSample.z = 0; currentSample.z < 2; currentSample.z++) {
        float3 curIJK = select(currentSample != 0, ijk, 1.0 - ijk);

        float3 probePosition = rootPosition + float3(currentSample) * probeOffset;
        float3 sampleToProbe = (probePosition - position);
        float dist = length(sampleToProbe);
        sampleToProbe *= rcp(dist);

        float facingWeight = (dot(sampleToProbe, normal) + 1.0) * 0.5;
        facingWeight *= facingWeight;
        float influence = facingWeight + 0.2;
        influence *= curIJK.x * curIJK.y * curIJK.z + 0.001;

        uint3 gridPosition = probeGridPosition + currentSample;
        uint probeIndex = gridPosition.x + gridPosition.y * 16U + gridPosition.z * 16U * 16U;
        uint globalProbeIndex = probeIndex + cascadeIndex * (16U * 16U * 16U);

        var probe = DDGIProbes[globalProbeIndex];
        uint3 atlasCoords = probe.GetAltasCoords();
        uint3 depthCoords = uint3(atlasCoords.xy * 16 + (uint2)floor(uvs * 16.0F), atlasCoords.z);
        uint3 irradianceCoords = uint3(atlasCoords.xy * 8 + (uint2)floor(uvs * 8.0F), atlasCoords.z);

        float2 depths = DDGIDepth.Load(uint4(depthCoords, 0)) * 1000.0;
        float mean0 = depths.x;
        float mean1 = depths.y;

        if (dist > mean0) {
          float variance = abs(mean0 * mean0 - mean1);
          float diff = dist - mean0;

          influence *= variance / (variance + diff * diff);
        }

        incomingLight += sqrt(DDGIRadiance.Load(uint4(irradianceCoords, 0))) * influence;
        totalWeight += influence;
      }
    }
  }

  incomingLight /= max(totalWeight, 0.0001);
  incomingLight *= incomingLight;

  return incomingLight;
}
