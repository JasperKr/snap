import utils;
import ddgiProbe;
import surfel;
import helpers;

uniform float UpdateRate;
uniform StructuredBuffer<Surfel>.Handle Surfels;
uniform StructuredBuffer<Cascade>.Handle Cascades;
uniform restrict RWTexture2DArray<float3>.Handle ProbeRadiance;
uniform restrict RWTexture2DArray<float2>.Handle ProbeDepth;
uniform StructuredBuffer<uint>.Handle ProbeSurfelIndices;
uniform StructuredBuffer<Probe>.Handle DDGIProbes;

float3 GetViewDirection(uint info) { return unpackSnorm4x8ToFloat(info).rgb; }
float GetDistance(uint info) { return unpackUnorm4x8ToFloat(info).a; }

groupshared float3[128] SurfelIncomingLight;
groupshared uint[128] SurfelViewInfo;

// Executed as cascadeCount*probesInCascade x 16 x 16
[shader("compute")]
[numthreads(1, 8, 8)]
void computeMain(uint3 dispatch: SV_DispatchThreadID, uint3 localID: SV_GroupThreadID) {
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

  uint localSurfelIndex = (localID.y + localID.z * 8) * 2;

  for (int i = 0; i < 2; i++) {
    Surfel surfel = Surfels[ProbeSurfelIndices[globalProbeIndex * 128 + localSurfelIndex + i]];
    if (surfel.IsSkyboxSurfel()) {
      SurfelIncomingLight[localSurfelIndex + i] = surfel.Position;
      SurfelViewInfo[localSurfelIndex + i] = packSnorm4x8(half4((half3)surfel.GetViewDirection(), (half)1.0));
    } else {
      float dist = saturate(distance(position, surfel.Position) / 1000.0F);

      SurfelIncomingLight[localSurfelIndex + i] = surfel.ReadIncomingLight();
      SurfelViewInfo[localSurfelIndex + i] = packSnorm4x8(half4((half3)normalize(surfel.Position - position), half(dist * 2.0 - 1.0)));
    }
  }

  GroupMemoryBarrierWithGroupSync();

  float2 uvs = (float2(dispatch.yz) + 0.5F) / 16.0F;
  uint2 depthCoords = dispatch.yz + atlasCoords * 16;

  float3 currentDist = float3(0.0F);
  float3 texelDirection = DecodeOctahedron(uvs);

  for (int i = 0; i < 128; i += 4) {
    uint4 info = uint4(SurfelViewInfo[i], SurfelViewInfo[i + 1], SurfelViewInfo[i + 2], SurfelViewInfo[i + 3]);

    float4 influences = max(0.0F, float4(dot(GetViewDirection(info.x), texelDirection), dot(GetViewDirection(info.y), texelDirection),
                                         dot(GetViewDirection(info.z), texelDirection), dot(GetViewDirection(info.w), texelDirection)));

    float4 distances = float4(GetDistance(info.x), GetDistance(info.y), GetDistance(info.z), GetDistance(info.w));

    currentDist += float3(distances.x, distances.x * distances.x, 1.0) * influences.x;
    currentDist += float3(distances.y, distances.y * distances.y, 1.0) * influences.y;
    currentDist += float3(distances.z, distances.z * distances.z, 1.0) * influences.z;
    currentDist += float3(distances.w, distances.w * distances.w, 1.0) * influences.w;
  }

  float2 previousDist = ProbeDepth.Load(uint3(depthCoords, cascadeIndex));
  ProbeDepth.Store(uint3(depthCoords, cascadeIndex), lerp(previousDist, currentDist.xy / max(0.001, currentDist.z), multiplier));

  if (all(dispatch.yz < 9)) {
    float2 uvs = (float2(dispatch.yz) + 0.5F) / 9.0F;
    uint2 textureCoords = dispatch.yz + atlasCoords * 9;

    float4 currentIncoming = float4(0.0F);
    for (int i = 0; i < 128; i += 4) {
      uint4 info = uint4(SurfelViewInfo[i], SurfelViewInfo[i + 1], SurfelViewInfo[i + 2], SurfelViewInfo[i + 3]);

      float4 influences = max(0.0F, float4(dot(GetViewDirection(info.x), texelDirection), dot(GetViewDirection(info.y), texelDirection),
                                           dot(GetViewDirection(info.z), texelDirection), dot(GetViewDirection(info.w), texelDirection)));

      currentIncoming += float4(SurfelIncomingLight[i] * influences.x, influences.x);
      currentIncoming += float4(SurfelIncomingLight[i + 1] * influences.y, influences.y);
      currentIncoming += float4(SurfelIncomingLight[i + 2] * influences.z, influences.z);
      currentIncoming += float4(SurfelIncomingLight[i + 3] * influences.w, influences.w);
    }

    currentIncoming.rgb /= max(0.001, currentIncoming.w);
    float3 previousIncoming = ProbeRadiance.Load(uint3(textureCoords, cascadeIndex));
    ProbeRadiance.Store(uint3(textureCoords, cascadeIndex), lerp(previousIncoming, currentIncoming.rgb, multiplier));
  }
}
