import camera;
import Indirect.drawlists;
import transform;
#include "Geometry/Indirect/cullPrecise.slang"
import Indirect.meshletPayload;

struct MeshStageOutput {
  float4 sv_position : SV_Position;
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
    vertices[instance] = outVtx;
  }

  if (instance < cluster.TriangleCount) {
    triangles[instance] = mesh.GetTriangle(instance + cluster.TriangleOffset);
  }
}

[shader("fragment")]
void fragmentMain(MeshStageOutput input) {}
