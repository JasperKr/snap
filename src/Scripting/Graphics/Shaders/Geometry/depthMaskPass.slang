import camera;
import material;
import Indirect.drawlists;
import transform;
#include "Geometry/Indirect/cullPrecise.slang"
import Indirect.meshletPayload;

struct MeshStageOutput {
  float4 sv_position : SV_Position;
  float2 tex_coord : TEXCOORDS;
  uint meshIndex : MESHIDX;
};

[shader("mesh")]
[numthreads(128, 1, 1)]
[outputtopology("triangle")]
void meshMain(uint instance: SV_GroupThreadID, uint group: SV_GroupID, in payload TaskPayload payload, out vertices MeshStageOutput vertices[64],
              out indices uint3 triangles[126]) {
  if (group >= payload.MeshletCount) {
    return;
  }

  uint meshletIndex = payload.MeshletOffset[group];
  uint meshIdx = payload.MeshIndices[group];

  DrawItem item = DrawItems[meshIdx];
  Meshlet meshlet = item.Meshlets[meshletIndex];

  SetMeshOutputCounts(meshlet.VertexCount, meshlet.TriangleCount);

  Transform transform = GetModelTransform(item.TransformIndex);

  if (instance < meshlet.VertexCount) {
    uint vertexIndex = item.MeshletVertices[instance + meshlet.VertexOffset];
    Vertex vertex = item.Vertices[vertexIndex];

    MeshStageOutput outVtx;

    float4 worldPos = mul(float4(vertex.Position, 1.0), transform.ModelMatrix);
    outVtx.sv_position = mul(CameraData[0].ViewProjectionMatrix, worldPos);
    outVtx.tex_coord = vertex.TexCoords;
    outVtx.meshIndex = meshIdx;

    vertices[instance] = outVtx;
  }

  if (instance < meshlet.TriangleCount) {
    triangles[instance] = item.GetTriangle(instance + meshlet.TriangleOffset / 3);
  }
}

[shader("fragment")]
void fragmentMain(MeshStageOutput input) {
  MaterialData matData = DrawItems[input.meshIndex].GetMaterial();
  float4 texColor = matData.AlbedoOrDefault(input.tex_coord);

  float alpha = texColor.a * matData.albedoFactor.a;

  // No need to check if material is alpha masked
  // Since this shader is only used for alpha masked materials
  if (alpha <= matData.alphaCutoff) {
    discard;
  }
}
