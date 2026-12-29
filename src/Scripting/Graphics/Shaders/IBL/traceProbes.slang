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

uniform StructuredBuffer<Cascade>.Handle Cascades;
uniform uint FrameRandomState;

void Sample(uint probeIndex, RayDesc ray) {
  uint meshIndex;
  uint primitiveIndex;
  float2 barycentrics;
  bool hit = TraceClosestHitRay(ray, meshIndex, primitiveIndex, barycentrics);

  if (hit) {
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

    Surfel surfel = Surfel(position + normal * 0.01F, (half3)normal, (half3)ray.Direction, albedo, metallicRoughness.x, metallicRoughness.y, reflectance,
                           emissive, probeIndex);

    uint count = WaveActiveSum(1U);
    uint idx = 0;

    if (WaveIsFirstLane()) {
      InterlockedAdd(SurfelCount[0], count, idx);
    }

    uint index = WaveReadLaneFirst(idx) + WavePrefixSum(1U);

    Surfels[index] = surfel;
  }
}

// Executed as 16*cascadeCountx16x16
[shader("compute")]
[numthreads(4, 4, 4)]
void computeMain(uint3 dispatch: SV_DispatchThreadID) {
  uint cascadeIndex = dispatch.x / 16U;
  uint probeIndex = (dispatch.x % 16U) + dispatch.y * 16U + dispatch.z * 16U * 16U;
  uint3 localDispatch = dispatch;
  localDispatch.x %= 16U;

  Cascade cascade = Cascades[cascadeIndex];
  Probe probe = cascade.Probes[probeIndex];
  uint indexWithCascade = probeIndex | cascadeIndex << 12;
  uint rngState = probeIndex + FrameRandomState;

  float3 position = cascade.Position + cascade.Size * float3(localDispatch) / float3(cascade.Resolution);

  float3 direction = RandomDirection(rngState);
  RayDesc ray = RayDesc(position, 0.01F, direction, 1000.0F);

  Sample(indexWithCascade, ray);
}
