static const uint DrawLayers = 2U;         // Opaque + Masked, Blend
static const uint PipelineStateCount = 3U; // Only varies in cull mode. Front, Back, None

struct VkDrawMeshTasksIndirectCommandEXT {
  uint32_t groupCountX;
  uint32_t groupCountY;
  uint32_t groupCountZ;
  uint32_t PADDING;
};

uniform RWStructuredBuffer<VkDrawMeshTasksIndirectCommandEXT>.Handle DrawInfo;
uniform StructuredBuffer<uint>.Handle ClusterCount;
uniform StructuredBuffer<uint>.Handle RenderInfoCount;

[shader("compute")]
[numthreads(DrawLayers * PipelineStateCount * 2, 1, 1)]
void computeMain(uint invocationID: SV_DispatchThreadID) {
  if (invocationID >= 12) {
    return;
  }

  uint count = 0;

  if (invocationID < 6)
    count = ClusterCount[invocationID];
  else
    count = RenderInfoCount[invocationID - 6] / 4;

  uint dispatchCount = (count + 63) / 64;
  DrawInfo[invocationID] = VkDrawMeshTasksIndirectCommandEXT(dispatchCount, 1, 1);
}
