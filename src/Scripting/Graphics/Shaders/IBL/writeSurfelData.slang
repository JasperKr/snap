import utils;
import ddgiProbe;
import surfel;
import helpers;

uniform float UpdateRate;
uniform StructuredBuffer<Surfel>.Handle Surfels;
uniform StructuredBuffer<Cascade>.Handle Cascades;
uniform RWTexture2DArray<float3>.Handle ProbeRadiance;
uniform RWTexture2DArray<float2>.Handle ProbeDepth;
uniform StructuredBuffer<uint>.Handle ProbeSurfelIndices;
uniform StructuredBuffer<Probe>.Handle DDGIProbes;

// Executed as cascadeCount*probesInCascade x 16 x 16
[shader("compute")]
[numthreads(1, 8, 8)]
void computeMain(uint3 dispatch: SV_DispatchThreadID) {
  uint cascadeIndex = dispatch.x / (16U * 16U * 16U);
  uint probeIndex = dispatch.x % (16U * 16U * 16U);
  uint3 localDispatch = uint3(probeIndex.x, probeIndex.x / 16U, probeIndex.x / (16U * 16U)) % 16U;
  uint globalProbeIndex = probeIndex + cascadeIndex * (16U * 16U * 16U);

  if (cascadeIndex != 0) {
    if (all(localDispatch >= 4) && all(localDispatch < 12)) {
      return;
    }
  }

  if (cascadeIndex >= 8) {
    return;
  }

  Cascade cascade = Cascades[cascadeIndex];
  Probe probe = DDGIProbes[globalProbeIndex];
  float3 position = cascade.Position + cascade.Size * float3(localDispatch) / float3(cascade.Resolution);
  uint2 atlasCoords = probe.GetAltasCoords().xy;
  float multiplier = 1.0 - UpdateRate;

  if (cascadeIndex != probe.GetAltasCoords().z) {
    return;
  }

  float2 uvs = (float2(dispatch.yz) + 0.5F) / 16.0F;
  uint2 depthCoords = dispatch.yz + atlasCoords * 16;

  float2 previousDist = ProbeDepth.Load(uint3(depthCoords, cascadeIndex));
  float2 currentDist = float2(0.0F);
  float currentWeight = 0.0F;
  for (int i = 0; i < clamp(probe.SurfelCount, 0, 32); i++) {
    Surfel surfel = Surfels[ProbeSurfelIndices[globalProbeIndex * 32 + i]];
    float3 probeToSurfel = normalize(surfel.Position - position);

    float influence = max(0.0F, dot(probeToSurfel, DecodeOctahedron(uvs)));
    float dist = saturate(distance(position, surfel.Position) / 1000.0F);
    currentDist += float2(dist, dist * dist) * influence;
    currentWeight += influence;
  }
  previousDist = lerp(previousDist, currentDist / max(0.001, currentWeight), multiplier);
  ProbeDepth.Store(uint3(depthCoords, cascadeIndex), previousDist);

  if (all(dispatch.yz < 9)) {
    float2 uvs = (float2(dispatch.yz) + 0.5F) / 9.0F;
    uint2 textureCoords = dispatch.yz + atlasCoords * 9;

    float3 previousIncoming = ProbeRadiance.Load(uint3(textureCoords, cascadeIndex));
    float3 currentIncoming = float3(0.0F);
    float currentWeight = 0.0F;
    for (int i = 0; i < clamp(probe.SurfelCount, 0, 32); i++) {
      Surfel surfel = Surfels[ProbeSurfelIndices[globalProbeIndex * 32 + i]];
      float3 probeToSurfel = normalize(surfel.Position - position);

      float influence = max(0.0F, dot(probeToSurfel, DecodeOctahedron(uvs)));
      float3 incoming = surfel.ReadIncomingLight();

      currentIncoming += incoming * influence;
      currentWeight += influence;
    }

    currentIncoming /= max(0.001, currentWeight);
    previousIncoming = lerp(previousIncoming, currentIncoming, multiplier);
    ProbeRadiance.Store(uint3(textureCoords, cascadeIndex), previousIncoming);
  }
}
