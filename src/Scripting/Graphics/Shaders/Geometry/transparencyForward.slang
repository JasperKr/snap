import camera;
import material;
import utils;
import Lighting.pixel;
import Lighting.physicallyBased;
import constants;
import Lighting.Lights.directionalLight;
import transform;

import Indirect.drawlists;
#include "Geometry/Indirect/cullPrecise.slang"
import Indirect.meshletPayload;

uniform uint FrameRandomState;

struct MeshStageOutput {
  float4 sv_position : SV_Position;
  float3 worldPos : WORLDPOSITION;
  uint materialIndex : MATIDX;
  float3 normal : NORMAL;
  float4 tangent : TANGENT;
  float2 tex_coord : TEXCOORDS;
  float4 color : COLOR;
};

[shader("mesh")]
[numthreads(128, 1, 1)]
[outputtopology("triangle")]
void meshMain(uint instance: SV_GroupThreadID, uint group: SV_GroupID, in payload TaskPayload payload, out vertices MeshStageOutput vertices[64],
              out indices uint3 triangles[126]) {
  if (group >= payload.ClusterCount) {
    return;
  }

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
    outVtx.worldPos = worldPos.xyz;
    outVtx.sv_position = mul(CameraData[0].ViewProjectionMatrix, worldPos);

    float3x3 NormalMatrix = float3x3(transform.NormalMatrix);

    outVtx.tex_coord = vertex.TexCoords;
    outVtx.normal = normalize(mul(NormalMatrix, vertex.GetNormal()).xyz);

    float4 tangent = vertex.GetTangent();
    outVtx.tangent.xyz = normalize(mul(NormalMatrix, tangent.xyz));
    outVtx.tangent.w = tangent.w;

    outVtx.color = vertex.GetColor();
    outVtx.materialIndex = mesh.MaterialIndex;

    vertices[instance] = outVtx;
  }

  if (instance < cluster.TriangleCount) {
    triangles[instance] = mesh.GetTriangle(instance + cluster.TriangleOffset);
  }
}

[shader("fragment")]
float4 fragmentMain(MeshStageOutput input, bool isFrontFace: SV_IsFrontFace) {
  float3 normal = normalize(input.normal);
  float4 tangent = float4(normalize(input.tangent.xyz), input.tangent.w);

  if (!isFrontFace) {
    normal = -normal;
    tangent.xyz = -tangent.xyz;
  }

  Material material = Materials[input.materialIndex];
  float4 texColor = material.AlbedoOrDefault(input.tex_coord);

  float alpha = texColor.a * material.albedoFactor.a;
  float3 albedo = texColor.rgb * material.albedoFactor.rgb;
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
  float3 emissive = emissiveSample * material.emissiveFactor;

  Pixel pixel;
  pixel.Normal = normal;
  pixel.Albedo = albedo;
  pixel.Metallic = metallic;
  pixel.Roughness = CalculateRoughness(perceptualRoughness);
  pixel.PerceptualRoughness = perceptualRoughness;
  pixel.Fresnel0 = ComputeFresnel0(albedo, metallic, reflectance);

  float3 viewDir = normalize(CameraData[0].Position - input.worldPos);

  pixel.NoV = ClampNoV(dot(normal, viewDir));
  pixel.LambdaV = ComputeLambdaV(pixel.Roughness, pixel.NoV);

  float3 direct = float3(0.0);

  for (int i = 0; i < DirectionalLightCount; i++) {
    var light = DirectionalLights.Load(i);

    direct += light.GetIntensityAt(input.worldPos, pixel, viewDir);
  }

  float3 E = prefilteredDFG(pixel.PerceptualRoughness, pixel.Fresnel0, pixel.NoV);
  float3 diffuse = ComputeDiffuseColor(pixel.Albedo, pixel.Metallic);

  float3 irradiance = float3(0.5, 0.5, 0.5); // Some ambient lighting
  irradiance *= INV_PI;

  float3 radiance = irradiance; // Specular IBL contribution
  irradiance *= (1.0f.xxx - E) * diffuse;
  radiance *= E;

  float3 color = direct + irradiance + radiance + emissive;

  return float4(color * alpha, alpha);
}
