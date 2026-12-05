#pragma once

#include "Graphics/FrameGraph/virtualState.hpp"
#include "Modules/error.hpp"
#include "commands.hpp"
#include <cstdint>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Graphics {

struct VirtualCommandBuffer { // NOLINT
  friend struct FrameGraph;

  auto Append(const VirtualCommandBuffer &buffer) -> Error {
    ERR_ASSERT(buffer.queueFamily == buffer.queueFamily);

    commands.append_range(buffer.commands);

    return {};
  }

  auto Draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance) -> Error;
  auto DrawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance) -> Error;
  auto DrawIndirect(VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) -> Error;
  auto DrawIndexedIndirect(VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) -> Error;
  auto DrawIndirectCount(VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t drawCount, uint32_t stride)
      -> Error;
  auto DrawIndexedIndirectCount(VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t drawCount, uint32_t stride)
      -> Error;
  auto DrawMeshTasks(uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) -> Error;
  auto DrawMeshTasksIndirect(VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride) -> Error;
  auto DrawMeshTasksIndirectCount(VkBuffer buffer, VkDeviceSize offset, VkBuffer countBuffer, VkDeviceSize countBufferOffset, uint32_t drawCount,
                                  uint32_t stride) -> Error;
  auto Dispatch(uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ) -> Error;
  auto DispatchIndirect(VkBuffer buffer, VkDeviceSize offsets) -> Error;
  auto BlitImage(VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount,
                 const VkImageBlit *pRegions, VkFilter filter) -> Error;
  auto CopyBuffer(VkBuffer srcBuffer, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferCopy *pRegions) -> Error;
  auto CopyImage(VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount,
                 const VkImageCopy *pRegions) -> Error;
  auto CopyBufferToImage(VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkBufferImageCopy *pRegions) -> Error;
  auto CopyImageToBuffer(VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy *pRegions) -> Error;

  // Custom command, workaround for the barrier system working on an image-based granularity, not range based
  auto MipmapTexture(Texture *texture) -> Error;
  auto FillBuffer(VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize size, uint32_t data) -> Error;
  auto BuildAccelerationStructuresKHR(uint32_t infoCount, const VkAccelerationStructureBuildGeometryInfoKHR *pInfos,
                                      const VkAccelerationStructureBuildRangeInfoKHR *const *ppBuildRangeInfos, uint32_t readCount, const VkBuffer *bufferReads,
                                      uint32_t writeCount, const VkBuffer *bufferWrites) -> Error;
  auto CopyAccelerationStructureKHR(const VkCopyAccelerationStructureInfoKHR *pInfo) -> Error;
  auto ResetQueryPool(VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount) -> Error;
  auto WriteAccelerationStructuresPropertiesKHR(uint32_t accelerationStructureCount, const VkAccelerationStructureKHR *pAccelerationStructures,
                                                VkQueryType queryType, VkQueryPool queryPool, uint32_t firstQuery) -> Error;
  auto BindIndexBuffer(const Args::VkCmdBindIndexBuffer &arguments) -> void;
  auto BindVertexBuffers(uint32_t firstBinding, uint32_t bindingCount, const VkBuffer *pBuffers, const VkDeviceSize *pOffsets) -> void;
  auto SetVertexInputEXT(uint32_t vertexBindingDescriptionCount, const VkVertexInputBindingDescription2EXT *pVertexBindingDescriptions,
                         uint32_t vertexAttributeDescriptionCount, const VkVertexInputAttributeDescription2EXT *pVertexAttributeDescriptions) -> void;
  auto ClearAttachments(uint32_t attachmentCount, const VkClearAttachment *pAttachments, uint32_t rectCount, const VkClearRect *pRects) -> Error;
  auto BeginDebugUtilsLabelEXT(const Args::VkCmdBeginDebugUtilsLabelEXT &arguments) -> void;
  auto EndDebugUtilsLabelEXT(const Args::VkCmdEndDebugUtilsLabelEXT &arguments) -> void;
  auto InsertDebugUtilsLabelEXT(const Args::VkCmdInsertDebugUtilsLabelEXT &arguments) -> void;
  auto PipelineBarrier2(const VkDependencyInfo *pDependencyInfo) -> Error;

  [[nodiscard]] auto GetQueueFamily() const -> uint32_t { return queueFamily; }

  auto Reset() -> void;

  auto AddCommand(CommandID command) -> Error;

  std::vector<Command> commandStorage;
  std::vector<uint16_t> commands;

  [[nodiscard]] auto GetCommand(uint32_t identifier) -> Command & { return commandStorage.at(identifier); }

  CommandID currentRenderPass = InvalidCommandID;

  uint32_t queueFamily;
  VirtualState currentState;
  std::vector<std::vector<uint32_t>> caches;
  VCmdThreadInfo threadInfo;
  bool initialized = false;

  auto Shutdown() -> void {
    caches = {};
    commandStorage = {};
    commands = {};
    threadInfo.Shutdown();
  }

  auto GetNewCommand(CommandType type) -> CommandID;

private:
  auto NewRenderpass() -> void;
};

} // namespace Graphics