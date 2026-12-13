import camera;
import material;
import utils;
import Lighting.pixel;
import Lighting.physicallyBased;
import constants;
import Indirect.drawlists;
import transform;

#include "Geometry/Indirect/cullPrecise.slang"
import Indirect.meshletPayload;

import random;

struct MeshStageOutput {
  float4 sv_position : SV_Position;
  float3 normal : NORMAL;
  uint materialIndex : MATIDX;
  float4 tangent : TANGENT;
  float2 tex_coord : TEXCOORDS;
  float4 color : COLOR;
  float4 currentClip : CURRENT_CLIP;
  float4 previousClip : PREV_CLIP;
  // uint clusterOffset : CLUSTERIDX;
};

[shader("mesh")]
[numthreads(128, 1, 1)]
[outputtopology("triangle")]
void meshMain(uint instance: SV_GroupThreadID, uint group: SV_GroupID, in payload TaskPayload payload, out vertices MeshStageOutput vertices[64],
              out indices uint3 triangles[126]) {
  uint clusterOffset = payload.ClusterOffset[group];
  uint renderInfoIndex = payload.RenderInfoIndices[group];

  RenderInfo renderInfo = RenderInfos[renderInfoIndex];
  Mesh mesh = Meshes[renderInfo.MeshIndex];
  uint2 range = __unpackUint2x16ToUint32(mesh.ClusterRanges[renderInfo.GroupIndex]);

  Cluster cluster = mesh.Clusters[clusterOffset + range.x];

  SetMeshOutputCounts(cluster.VertexCount, cluster.TriangleCount);

  Transform transform = GetModelTransform(mesh.TransformIndex);

  if (instance < cluster.VertexCount) {
    uint vertexIndex = mesh.ClusterVertices[instance + cluster.VertexOffset];
    Vertex vertex = mesh.Vertices[vertexIndex];

    MeshStageOutput outVtx;

    float4 worldPos = mul(float4(vertex.Position, 1.0), transform.ModelMatrix);
    outVtx.sv_position = mul(CameraData[0].ViewProjectionMatrix, worldPos);
    outVtx.currentClip = outVtx.sv_position;
    outVtx.previousClip = mul(CameraData[1].ViewProjectionMatrix, worldPos);

    float3x3 NormalMatrix = float3x3(transform.NormalMatrix);

    outVtx.tex_coord = vertex.TexCoords;
    outVtx.normal = normalize(mul(NormalMatrix, vertex.GetNormal()).xyz);

    outVtx.tangent = vertex.GetTangent();
    outVtx.tangent.xyz = normalize(mul(NormalMatrix, outVtx.tangent.xyz));

    outVtx.color = vertex.GetColor();
    outVtx.materialIndex = mesh.MaterialIndex;
    // outVtx.clusterOffset = clusterOffset;

    vertices[instance] = outVtx;
  }

  if (instance < cluster.TriangleCount) {
    triangles[instance] = mesh.GetTriangle(instance + cluster.TriangleOffset);
  }
}

struct FragmentOutput {
  float4 Albedo : SV_Target0;
  float4 Normal : SV_Target1;
  float4 Material : SV_Target2;
  float4 Emissive : SV_Target3;
  float2 Motion : SV_Target4;
}

[shader("fragment")]
FragmentOutput fragmentMain(MeshStageOutput input, bool isFrontFace: SV_IsFrontFace) {
  float3 normal = normalize(input.normal);
  float4 tangent = float4(normalize(input.tangent.xyz), input.tangent.w);

  if (!isFrontFace) {
    normal = -normal;
    tangent = -tangent;
  }

  Material material = Materials[input.materialIndex];
  float4 texColor = material.AlbedoOrDefault(input.tex_coord);

  float3 albedo = texColor.rgb * material.albedoFactor.rgb;

  // uint colorRngState = input.clusterOffset;
  // albedo.r = 0.2 + 0.6 * RandomNormalDistributionValue(colorRngState);
  // albedo.g = 0.2 + 0.6 * RandomNormalDistributionValue(colorRngState);
  // albedo.b = 0.2 + 0.6 * RandomNormalDistributionValue(colorRngState);

  float2 metallicRoughness = material.MetallicRoughnessOrDefault(input.tex_coord);

  float3 normalMap = normalize(material.NormalOrDefault(input.tex_coord) * 2.0f - 1.0f);

  float3 bitangent = cross(normal, tangent.xyz) * tangent.w;
  float3x3 TBN = float3x3(tangent.xyz, bitangent, normal);
  TBN = transpose(TBN);
  normal = mul(TBN, normalMap);

  float3 emissiveSample = material.EmissiveOrDefault(input.tex_coord);
  float reflectanceSample = material.ReflectanceOrDefault(input.tex_coord);

  float metallic = metallicRoughness.x * material.metallicFactor;
  float perceptualRoughness = metallicRoughness.y * material.roughnessFactor;
  float reflectance = reflectanceSample * material.reflectanceFactor;

  MaterialChannel packedMaterial = MaterialChannel(metallic, perceptualRoughness, reflectance, 1.0F);

  float3 emissive = emissiveSample * material.emissiveFactor;

  float2 currentNDC = input.currentClip.xy / input.currentClip.w;
  float2 previousNDC = input.previousClip.xy / input.previousClip.w;

  currentNDC = currentNDC * 0.5 + 0.5;   // remap to [0, 1] range
  previousNDC = previousNDC * 0.5 + 0.5; // remap to [0, 1] range

  float2 motion = currentNDC - previousNDC;
  // motion = motion * 0.5 + 0.5; // remap to [0, 1] range

  if (CameraData[0].HistoryInvalidated()) {
    motion = float2(0.0f);
  }

  return FragmentOutput(float4(albedo, 0.0), float4(normalize(normal) * 0.5 + 0.5, 0.0), packedMaterial.packed, float4(emissive, 1.0),
                        PackMotionVector(motion));
}
