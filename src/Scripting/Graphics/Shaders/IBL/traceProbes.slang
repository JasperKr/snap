import constants;
import utils;
import helpers;
import physicallyBased;

import material;
import Geometry.Indirect.drawlists;
import raytracing;
import surfel;
import random;
import ddgiProbe;
import Geometry.transform;

uniform StructuredBuffer<Mesh>.Handle Meshes;
uniform RWStructuredBuffer<Surfel>.Handle Surfels;
uniform RWStructuredBuffer<uint>.Handle SurfelCount;
uniform RWStructuredBuffer<uint>.Handle ProbeSurfelIndices;

uniform StructuredBuffer<Cascade>.Handle Cascades;
uniform RWStructuredBuffer<Probe>.Handle DDGIProbes;
uniform uint FrameRandomState;

bool Sample(RayDesc ray, inout uint index) {
  uint meshIndex;
  uint primitiveIndex;
  float2 barycentrics;

  if (!TraceClosestHitRay(ray, meshIndex, primitiveIndex, barycentrics)) {
    return false;
  }

  Mesh mesh = Meshes[meshIndex];
  Material material = mesh.GetMaterial();

  uint i0 = mesh.RT_Indices[primitiveIndex * 3];
  uint i1 = mesh.RT_Indices[primitiveIndex * 3 + 1];
  uint i2 = mesh.RT_Indices[primitiveIndex * 3 + 2];

  Vertex vertex0 = mesh.RT_Vertices[i0];
  Vertex vertex1 = mesh.RT_Vertices[i1];
  Vertex vertex2 = mesh.RT_Vertices[i2];

  half3 uvw = half3((half)(1.0F - (barycentrics.x + barycentrics.y)), (half)barycentrics.x, (half)barycentrics.y);
  float2 uvs = vertex0.TexCoords * uvw.x + vertex1.TexCoords * uvw.y + vertex2.TexCoords * uvw.z;
  float3 position = vertex0.Position * uvw.x + vertex1.Position * uvw.y + vertex2.Position * uvw.z;
  float3 normal = vertex0.GetNormal() * uvw.x + vertex1.GetNormal() * uvw.y + vertex2.GetNormal() * uvw.z;

  float4x4 modelMatrix = mesh.GetModelMatrix();
  float4x4 normalMatrix = mesh.GetNormalMatrix();

  position = mul(float4(position, 1.0), modelMatrix).xyz;
  normal = normalize(mul(float3x3(normalMatrix), normal).xyz);

  float3 sampleUVPos = float3(uvs, 2.0);

  half3 albedo = material.AlbedoOrDefault(sampleUVPos).rgb * (half3)material.albedoFactor.rgb;
  half3 emissive = material.EmissiveOrDefault(sampleUVPos).rgb * (half3)material.emissiveFactor.rgb;
  half2 metallicRoughness = material.MetallicRoughnessOrDefault(sampleUVPos) * half2((half)material.metallicFactor, (half)material.roughnessFactor);
  half reflectance = material.ReflectanceOrDefault(sampleUVPos) * (half)material.reflectanceFactor;

  Surfel surfel =
      Surfel.Create(position + normal * 0.01F, (half3)normal, (half3)ray.Direction, albedo, metallicRoughness.x, metallicRoughness.y, reflectance, emissive);

  // uint count = WaveActiveSum(1U);
  // index = 0;

  // if (WaveIsFirstLane()) {
  //   InterlockedAdd(SurfelCount[0], count, index);
  // }

  // index = WaveReadLaneFirst(index);
  // index += WavePrefixSum(1U);

  InterlockedAdd(SurfelCount[0], 1, index);

  Surfels[index] = surfel;

  return true;
}

// Executed as 32*16*cascadeCountx16x16
[shader("compute")]
[numthreads(32, 1, 2)]
void computeMain(uint3 dispatch: SV_DispatchThreadID, uint3 localID: SV_GroupThreadID) {
  uint cascadeIndex = dispatch.x / (16U * 32U);
  uint3 localDispatch = dispatch;
  localDispatch.x /= 32U;
  localDispatch.x %= 16U;

  uint probeIndex = localDispatch.x + localDispatch.y * 16U + localDispatch.z * 16U * 16U;
  uint globalProbeIndex = probeIndex + cascadeIndex * (16U * 16U * 16U);

  if (localID.x == 0) {
    DDGIProbes[globalProbeIndex].SurfelCount = 0;
  }

  if (cascadeIndex != 0) {
    if (all(localDispatch >= 4) && all(localDispatch < 12)) {
      return;
    }
  }

  Cascade cascade = Cascades[cascadeIndex];
  uint rngState = FrameRandomState + dispatch.x + dispatch.y * 32 * 16 + dispatch.z * 32 * 16 * 16;

  float3 position = cascade.Position + cascade.Size * float3(localDispatch) / float3(cascade.Resolution);

  AllMemoryBarrierWithGroupSync();

  float3 direction = normalize(RandomDirection(rngState));
  RayDesc ray = RayDesc(position, 0.01F, direction, 1000.0F);

  uint index = 0;
  if (Sample(ray, index)) {
    uint surfelIndex;
    InterlockedAdd(DDGIProbes[globalProbeIndex].SurfelCount, 1U, surfelIndex);

    if (surfelIndex < 32) { // Should always be the case
      ProbeSurfelIndices[globalProbeIndex * 32 + surfelIndex] = index;
    }
  }

  // TODO: Store probes with SurfelCount > 0, and only iterate over those.
}
