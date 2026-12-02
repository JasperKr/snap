static const uint DrawLayers = 3U;         // Opaque, Masked, Blend
static const uint PipelineStateCount = 3U; // Only varies in cull mode. Front, Back, None

struct VkDrawMeshTasksIndirectCommandEXT {
  uint32_t groupCountX;
  uint32_t groupCountY;
  uint32_t groupCountZ;
  uint32_t PADDING;
};

uniform RWStructuredBuffer<VkDrawMeshTasksIndirectCommandEXT>.Handle DrawInfo;
uniform StructuredBuffer<uint>.Handle MeshletCount;

[shader("compute")]
[numthreads(DrawLayers * PipelineStateCount, 1, 1)]
void computeMain(uint invocationID: SV_DispatchThreadID) {
  uint drawCount = MeshletCount[invocationID];
  uint dispatchCount = (drawCount + 63) / 64;

  DrawInfo[invocationID] = VkDrawMeshTasksIndirectCommandEXT(dispatchCount, 1, 1);
}
