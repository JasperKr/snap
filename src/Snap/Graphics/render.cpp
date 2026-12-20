#include "render.hpp"
#include "Graphics/FrameGraph/framegraph.hpp"
#include "Graphics/FrameGraph/virtualCommandBuffer.hpp"
#include "Graphics/commandContext.hpp"
#include "Graphics/commandContextPool.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/resource.hpp"
#include "Graphics/semaphoreManager.hpp"
#include "Graphics/swapchainManager.hpp"
#include "Libraries/vma.hpp"
#include "Modules/console.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/window.hpp"
#include "graphics.hpp"
#include "renderState.hpp"
#include <array>
#include <cassert>
#include <cstddef>
#include <mutex>

#include "vulkan/vulkan_core.h"
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "../external/tracy/public/tracy/Tracy.hpp"

namespace Graphics {

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
SwapchainManager swapchainManager;

struct CmdBufferInfo {
  static std::unordered_map<uint32_t, std::vector<VkCommandBuffer>> commandBuffers;
  static std::unordered_map<uint32_t, std::vector<VkCommandBuffer>> unusedCommandBuffers;
  static std::unordered_map<uint32_t, std::array<std::vector<VkCommandBuffer>, FRAMES_IN_FLIGHT>> usedCommandBuffers;
};

std::unordered_map<uint32_t, std::vector<VkCommandBuffer>> CmdBufferInfo::commandBuffers{};
std::unordered_map<uint32_t, std::vector<VkCommandBuffer>> CmdBufferInfo::unusedCommandBuffers{};
std::unordered_map<uint32_t, std::array<std::vector<VkCommandBuffer>, FRAMES_IN_FLIGHT>> CmdBufferInfo::usedCommandBuffers{};

inline auto GetCommandBuffer(const GraphicsContext &context, uint32_t queueFamily) -> Result<VkCommandBuffer> {
  if (CmdBufferInfo::unusedCommandBuffers[queueFamily].empty()) {
    VkCommandBufferAllocateInfo allocInfo = {};
    allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandPool = context.commandPools.at(queueFamily);
    allocInfo.commandBufferCount = 1;

    VkCommandBuffer cmdBuffer = VK_NULL_HANDLE;

    {
      std::lock_guard<std::mutex> lock(Graphics::GraphicsContext::mutexes.device);
      CHECK_NEW_ERR(vkAllocateCommandBuffers(context.device, &allocInfo, &cmdBuffer));
    }

    vkResetCommandBuffer(cmdBuffer, 0);
    CmdBufferInfo::usedCommandBuffers[queueFamily].at(context.frameIndex).emplace_back(cmdBuffer);

    return cmdBuffer;
  }

  VkCommandBuffer cmdBuffer = CmdBufferInfo::unusedCommandBuffers[queueFamily].back();
  CmdBufferInfo::unusedCommandBuffers[queueFamily].pop_back();

  vkResetCommandBuffer(cmdBuffer, 0);

  return cmdBuffer;
}

void ResetPreviousCommandBuffers(Graphics::GraphicsContext &context) {
  for (auto cmdBuffers : CmdBufferInfo::usedCommandBuffers) {
    for (VkCommandBuffer cmdBuffer : cmdBuffers.second.at(context.frameIndex)) {
      CmdBufferInfo::unusedCommandBuffers.at(cmdBuffers.first).emplace_back(cmdBuffer);
    }
  }
}

static auto EndRecording(Graphics::GraphicsContext &context, uint32_t frameIndex) -> Error {
  ZoneScoped;
  Graphics::ProcessReleasedResources(context);

  return Error::Success();
}

auto AcquireNextSwapchainImage(Graphics::GraphicsContext &context) -> Error {
  ZoneScoped;
  std::lock_guard<std::mutex> lock(Graphics::GraphicsContext::mutexes.device);

  if (context.inFlight[context.frameIndex] != VK_NULL_HANDLE) {
    ZoneScopedN("Wait for in-flight fence");
    CHECK_NEW_ERR(vkWaitForFences(context.device, 1, &context.inFlight[context.frameIndex], VK_TRUE, UINT64_MAX));

    CHECK_NEW_ERR(vkResetFences(context.device, 1, &context.inFlight[context.frameIndex]));
  }

  {
    ZoneScopedN("Acquire next image");
    auto res = (vkAcquireNextImageKHR(context.device, context.swapchainInfo.swapchain, UINT64_MAX, context.imageAvailable[context.frameIndex], VK_NULL_HANDLE,
                                      &context.swapchainImageIndex));

    if (res == VK_ERROR_OUT_OF_DATE_KHR || res == VK_SUBOPTIMAL_KHR) {
      if (res == VK_ERROR_OUT_OF_DATE_KHR) {
        PrintInfo("Swapchain out-of-date");
      } else {
        PrintInfo("Swapchain suboptimal");
      }

      // Swapchain is out of date, need to recreate
      swapchainManager.MakeDirty();
    }

    CHECK_NEW_ERR(res);
  }

  return Error::Success();
}

auto PresentFrame(Graphics::GraphicsContext &context) -> Error {
  ZoneScoped;

  VkPresentInfoKHR presentInfo = {};
  presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
  presentInfo.waitSemaphoreCount = 1;
  presentInfo.pWaitSemaphores = &context.renderFinished.at(context.swapchainImageIndex);
  presentInfo.swapchainCount = 1;
  presentInfo.pSwapchains = &context.swapchainInfo.swapchain;
  presentInfo.pImageIndices = &context.swapchainImageIndex;

  // Present the image
  CHECK_NEW_ERR(vkQueuePresentKHR(context.queues.at(context.graphicsQueueFamily), &presentInfo));

  return {};
}

auto InitializeRendering(Graphics::GraphicsContext &context, Window::WindowContext &windowContext) -> Error {
  ZoneScoped;

  swapchainManager = CHECK_RES(SwapchainManager::Initialize(context, windowContext));

  CHECK_ERR(AcquireNextSwapchainImage(context));

  return Error::Success();
}

auto DeinitializeRendering(GraphicsContext &context) -> void { swapchainManager.Deinitialize(context); }

struct CmdBufferSubmitInfo {
  VkCommandBuffer buffer;
  uint32_t queueFamily;
};

inline auto SubmitCommandBuffers(Graphics::GraphicsContext &context, const std::vector<CmdBufferSubmitInfo> &buffers) -> Error {
  ZoneScoped;

  VkSemaphoreSubmitInfo waitInfo = {};
  waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
  waitInfo.semaphore = context.imageAvailable[context.frameIndex];
  waitInfo.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

  VkSemaphoreSubmitInfo signalInfo = {};
  signalInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;

  assert(context.renderFinished.size() > context.swapchainImageIndex);

  signalInfo.semaphore = context.renderFinished.at(context.swapchainImageIndex);
  signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

  for (const auto &info : buffers) {
    ZoneScopedN("Submit command buffer to queue");

    VkCommandBufferSubmitInfo cmdbufferSubmitInfo{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
        .commandBuffer = info.buffer,
    };

    VkSubmitInfo2 submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submitInfo.commandBufferInfoCount = 1;
    submitInfo.pCommandBufferInfos = &cmdbufferSubmitInfo;
    VkFence fence = VK_NULL_HANDLE;

    if (info.queueFamily == context.graphicsQueueFamily) {
      submitInfo.waitSemaphoreInfoCount = 1;
      submitInfo.pWaitSemaphoreInfos = &waitInfo;
      submitInfo.signalSemaphoreInfoCount = 1;
      submitInfo.pSignalSemaphoreInfos = &signalInfo;

      fence = context.inFlight[context.frameIndex];
    }

    auto *queue = context.queues.at(info.queueFamily);

    CHECK_NULL(queue);
    CHECK_NEW_ERR(vkQueueSubmit2(queue, 1, &submitInfo, fence));
  }

  auto timelineValue = CHECK_RES(Graphics::semaphoreManager.UpdateSemaphoreValues(context));

  {
    ZoneScopedN("Submit timeline semaphore signal");

    VkSemaphore globalTimelineSemaphore = Graphics::semaphoreManager.semaphore;
    if (globalTimelineSemaphore != VK_NULL_HANDLE) {
      VkSemaphoreSubmitInfo timelineSignalInfo = {};
      timelineSignalInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
      timelineSignalInfo.semaphore = globalTimelineSemaphore;
      timelineSignalInfo.value = timelineValue;
      timelineSignalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

      VkSubmitInfo2 submitTimeline = {};
      submitTimeline.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
      submitTimeline.signalSemaphoreInfoCount = 1;
      submitTimeline.pSignalSemaphoreInfos = &timelineSignalInfo;

      auto *queue = context.queues.at(context.graphicsQueueFamily);

      CHECK_NULL(queue);
      CHECK_NEW_ERR(vkQueueSubmit2(queue, 1, &submitTimeline, VK_NULL_HANDLE));
    }
  }

  return Error::Success();
}

auto Present(Graphics::GraphicsContext &context, const std::vector<Ref<CommandContext>> &commands) -> Error {
  ZoneScoped;

  context.currentlyReordering = true;

  ResetPreviousCommandBuffers(context);

  // Match and combine by queue family
  std::unordered_map<uint32_t, std::vector<VirtualCommandBuffer *>> combined;
  for (const auto &command : commands) {
    combined[command->QueueFamily].emplace_back(command->CommandBuffer.get());
  }

  std::vector<uint64_t> orderedSemaphoreValues = {};

  orderedSemaphoreValues.reserve(commands.size());
  for (const auto &command : commands) {
    orderedSemaphoreValues.emplace_back(command->CommandTimelineValue);
    context.lastCommandTimelineValue = command->CommandTimelineValue;
  }

  Graphics::semaphoreManager.QueueTimelineValues(orderedSemaphoreValues);

  static FrameGraph graph;

  int index = 0;
  std::vector<CmdBufferSubmitInfo> cmdBuffersToSubmit;

  bool transitioned = false;

  for (auto &cmdBuffer : combined) {
    VkCommandBuffer vkCmdBuffer = CHECK_RES(GetCommandBuffer(context, cmdBuffer.first));

    cmdBuffersToSubmit.push_back({
        .buffer = vkCmdBuffer,
        .queueFamily = static_cast<uint32_t>(cmdBuffer.first),
    });

    VkCommandBufferBeginInfo beginInfo = {};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(vkCmdBuffer, &beginInfo);

    CHECK_ERR(graph.Submit(context, cmdBuffer.second));
    CHECK_ERR(graph.Write(context, vkCmdBuffer));

    if (cmdBuffer.first == context.graphicsQueueFamily) {
      ERR_ASSERT(!transitioned);
      context.commandBuffer = vkCmdBuffer;

      VkMemoryBarrier2 barrier{
          .sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
          .pNext = nullptr,
          .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
          .srcAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
          .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
          .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
      };

      VkDependencyInfo dep{.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &barrier};
      vkCmdPipelineBarrier2(vkCmdBuffer, &dep);

      CHECK_ERR(swapchainManager.EndFrame(context));
      context.commandBuffer = nullptr;
      transitioned = true;
    }

    vkEndCommandBuffer(vkCmdBuffer);
    graph = {};

    index++;
  }

  ERR_ASSERT(transitioned);

  CHECK_ERR(EndRecording(context, context.frameIndex));

  CHECK_ERR(SubmitCommandBuffers(context, cmdBuffersToSubmit));

  CHECK_ERR(PresentFrame(context));

  context.currentFrame++;
  context.frameIndex = context.currentFrame % FRAMES_IN_FLIGHT;

  auto *windowContext = Window::GetWindowContext();
  CHECK_NULL(windowContext);

  // TODO: Improve this
  if (windowContext->swapchainOutOfDate) {
    windowContext->swapchainOutOfDate = false;
    swapchainManager.MakeDirty();
  }

  CHECK_ERR(swapchainManager.NewFrame(context, *windowContext, context.currentFrame));

  CHECK_ERR(AcquireNextSwapchainImage(context));

  Graphics::SetDirtyState();
  CHECK_ERR(RenderState::BeginFrame(context));

  for (const auto &commandContext : commands) {
    CHECK_ERR(CommandContextPool::GetInstance().Pool(context, commandContext));
  }

  context.currentlyReordering = false;

  return Error::Success();
}
} // namespace Graphics