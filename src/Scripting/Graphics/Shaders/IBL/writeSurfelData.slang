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

float3 GetViewDirection(uint2 info) { return float3(unpackHalf2x16ToFloat(info.x), unpackHalf2x16ToFloat(info.y).x); }
float GetDistance(uint info) { return unpackHalf2x16ToFloat(info).y; }

groupshared half3[128] SurfelIncomingLight;
groupshared half4[128] SurfelViewInfo;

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
      SurfelIncomingLight[localSurfelIndex + i] = (half3)surfel.Position;

      half3 dir = surfel.GetViewDirection();
      SurfelViewInfo[localSurfelIndex + i] = half4(dir, (half)1.0);
    } else {
      float dist = saturate(distance(position, surfel.Position) / 1000.0F);

      SurfelIncomingLight[localSurfelIndex + i] = (half3)surfel.ReadIncomingLight();

      float3 dir = normalize(surfel.Position - position);
      SurfelViewInfo[localSurfelIndex + i] = half4((half3)dir, (half)dist);
    }
  }

  GroupMemoryBarrierWithGroupSync();

  float2 uvs0 = (float2(dispatch.yz * 2) + 0.5F) / 16.0F;
  float2 uvs1 = (float2(dispatch.yz * 2 + 1) + 0.5F) / 16.0F;
  float2 uvs2 = (float2(dispatch.yz * 2 + uint2(1, 0)) + 0.5F) / 16.0F;
  float2 uvs3 = (float2(dispatch.yz * 2 + uint2(0, 1)) + 0.5F) / 16.0F;

  uint2 depthCoords0 = dispatch.yz * 2 + atlasCoords * 16;
  uint2 depthCoords1 = dispatch.yz * 2 + 1 + atlasCoords * 16;
  uint2 depthCoords2 = dispatch.yz * 2 + uint2(1, 0) + atlasCoords * 16;
  uint2 depthCoords3 = dispatch.yz * 2 + uint2(0, 1) + atlasCoords * 16;

  half3 texelDirection0 = (half3)DecodeOctahedron(uvs0);
  half3 texelDirection1 = (half3)DecodeOctahedron(uvs1);
  half3 texelDirection2 = (half3)DecodeOctahedron(uvs2);
  half3 texelDirection3 = (half3)DecodeOctahedron(uvs3);

  half3 currentDist0 = half3(0.0F);
  half3 currentDist1 = half3(0.0F);
  half3 currentDist2 = half3(0.0F);
  half3 currentDist3 = half3(0.0F);

  for (int i = 0; i < 128; i += 4) {
    half4 info0 = SurfelViewInfo[i];
    half4 info1 = SurfelViewInfo[i + 1];
    half4 info2 = SurfelViewInfo[i + 2];
    half4 info3 = SurfelViewInfo[i + 3];

    half4 distances = half4(info0.w, info1.w, info2.w, info3.w);
    half4 distSqr = distances * distances;

    half4 influences = max(
        (half)0.0F, half4(dot(info0.xyz, texelDirection0), dot(info1.xyz, texelDirection0), dot(info2.xyz, texelDirection0), dot(info3.xyz, texelDirection0)));
    currentDist0 += half3(distances.x, distSqr.x, (half)1.0) * influences.x;
    currentDist0 += half3(distances.y, distSqr.y, (half)1.0) * influences.y;
    currentDist0 += half3(distances.z, distSqr.z, (half)1.0) * influences.z;
    currentDist0 += half3(distances.w, distSqr.w, (half)1.0) * influences.w;

    influences = max((half)0.0F,
                     half4(dot(info0.xyz, texelDirection0), dot(info1.xyz, texelDirection0), dot(info2.xyz, texelDirection0), dot(info3.xyz, texelDirection0)));
    currentDist1 += half3(distances.x, distSqr.x, (half)1.0) * influences.x;
    currentDist1 += half3(distances.y, distSqr.y, (half)1.0) * influences.y;
    currentDist1 += half3(distances.z, distSqr.z, (half)1.0) * influences.z;
    currentDist1 += half3(distances.w, distSqr.w, (half)1.0) * influences.w;

    influences = max((half)0.0F,
                     half4(dot(info0.xyz, texelDirection0), dot(info1.xyz, texelDirection0), dot(info2.xyz, texelDirection0), dot(info3.xyz, texelDirection0)));
    currentDist2 += half3(distances.x, distSqr.x, (half)1.0) * influences.x;
    currentDist2 += half3(distances.y, distSqr.y, (half)1.0) * influences.y;
    currentDist2 += half3(distances.z, distSqr.z, (half)1.0) * influences.z;
    currentDist2 += half3(distances.w, distSqr.w, (half)1.0) * influences.w;

    influences = max((half)0.0F,
                     half4(dot(info0.xyz, texelDirection0), dot(info1.xyz, texelDirection0), dot(info2.xyz, texelDirection0), dot(info3.xyz, texelDirection0)));
    currentDist3 += half3(distances.x, distSqr.x, (half)1.0) * influences.x;
    currentDist3 += half3(distances.y, distSqr.y, (half)1.0) * influences.y;
    currentDist3 += half3(distances.z, distSqr.z, (half)1.0) * influences.z;
    currentDist3 += half3(distances.w, distSqr.w, (half)1.0) * influences.w;
  }

  float2 previousDist0 = ProbeDepth.Load(uint3(depthCoords0, cascadeIndex));
  float2 previousDist1 = ProbeDepth.Load(uint3(depthCoords1, cascadeIndex));
  float2 previousDist2 = ProbeDepth.Load(uint3(depthCoords2, cascadeIndex));
  float2 previousDist3 = ProbeDepth.Load(uint3(depthCoords3, cascadeIndex));

  ProbeDepth.Store(uint3(depthCoords0, cascadeIndex), lerp(previousDist0, currentDist0.xy / max(0.001, currentDist0.z), multiplier));
  ProbeDepth.Store(uint3(depthCoords1, cascadeIndex), lerp(previousDist1, currentDist1.xy / max(0.001, currentDist1.z), multiplier));
  ProbeDepth.Store(uint3(depthCoords2, cascadeIndex), lerp(previousDist2, currentDist2.xy / max(0.001, currentDist2.z), multiplier));
  ProbeDepth.Store(uint3(depthCoords3, cascadeIndex), lerp(previousDist3, currentDist3.xy / max(0.001, currentDist3.z), multiplier));

  float2 uvs = (float2(dispatch.yz) + 0.5F) / 8.0F;
  uint2 textureCoords = dispatch.yz + atlasCoords * 8;
  float3 texelDirection = DecodeOctahedron(uvs);

  float4 currentIncoming = float4(0.0F);
  for (int i = 0; i < 128; i += 4) {
    half4 info0 = SurfelViewInfo[i];
    half4 info1 = SurfelViewInfo[i + 1];
    half4 info2 = SurfelViewInfo[i + 2];
    half4 info3 = SurfelViewInfo[i + 3];

    float4 influences =
        max(0.0F, float4(dot(info0.xyz, texelDirection), dot(info1.xyz, texelDirection), dot(info2.xyz, texelDirection), dot(info3.xyz, texelDirection)));

    currentIncoming += float4(SurfelIncomingLight[i] * influences.x, influences.x);
    currentIncoming += float4(SurfelIncomingLight[i + 1] * influences.y, influences.y);
    currentIncoming += float4(SurfelIncomingLight[i + 2] * influences.z, influences.z);
    currentIncoming += float4(SurfelIncomingLight[i + 3] * influences.w, influences.w);
  }

  currentIncoming.rgb /= max((half)0.001, currentIncoming.w);
  float3 previousIncoming = ProbeRadiance.Load(uint3(textureCoords, cascadeIndex));
  ProbeRadiance.Store(uint3(textureCoords, cascadeIndex), lerp(previousIncoming, currentIncoming.rgb, multiplier));
}
