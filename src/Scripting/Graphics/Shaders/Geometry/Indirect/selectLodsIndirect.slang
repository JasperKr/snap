struct VkDrawMeshTasksIndirectCommandEXT {
  uint32_t groupCountX;
  uint32_t groupCountY;
  uint32_t groupCountZ;
  uint32_t PADDING;
};

uniform RWStructuredBuffer<VkDrawMeshTasksIndirectCommandEXT>.Handle DispatchInfo;
uniform StructuredBuffer<uint>.Handle NodeCount;

[shader("compute")]
[numthreads(1, 1, 1)]
void computeMain(uint invocationID: SV_DispatchThreadID) { DispatchInfo[invocationID] = VkDrawMeshTasksIndirectCommandEXT((NodeCount[0] + 63) / 64, 1, 1); }
