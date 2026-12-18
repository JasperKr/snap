import camera;
import material;
import Indirect.drawlists;
import transform;
#include "Geometry/Indirect/cullPrecise.slang"
import Indirect.meshletPayload;

struct MeshStageOutput {
  float4 sv_position : SV_Position;
  float2 tex_coord : TEXCOORDS;
  uint materialIndex : MATIDX;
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
  uint2 range = mesh.ClusterRanges[renderInfo.GroupIndex];

  Cluster cluster = mesh.Clusters[clusterOffset + range.x];

  SetMeshOutputCounts(cluster.VertexCount, cluster.TriangleCount);

  Transform transform = GetModelTransform(mesh.TransformIndex);

  if (instance < cluster.VertexCount) {
    uint vertexIndex = mesh.ClusterVertices[instance + cluster.VertexOffset];
    Vertex vertex = mesh.Vertices[vertexIndex];

    MeshStageOutput outVtx;

    float4 worldPos = mul(float4(vertex.Position, 1.0), transform.ModelMatrix);

    outVtx.sv_position = mul(CameraData[0].ViewProjectionMatrix, worldPos);
    outVtx.tex_coord = vertex.TexCoords;
    outVtx.materialIndex = mesh.MaterialIndex;

    vertices[instance] = outVtx;
  }

  if (instance < cluster.TriangleCount) {
    triangles[instance] = mesh.GetTriangle(instance + cluster.TriangleOffset);
  }
}

[shader("fragment")]
void fragmentMain(MeshStageOutput input) {
  Material material = Materials[input.materialIndex];

  if (material.alphaMode == AlphaMode.Mask) {
    float4 texColor = material.AlbedoOrDefault(input.tex_coord);
    float alpha = texColor.a * material.albedoFactor.a;

    // No need to check if material is alpha masked
    // Since this shader is only used for alpha masked materials
    if (alpha <= material.alphaCutoff) {
      discard;
    }
  }
}
