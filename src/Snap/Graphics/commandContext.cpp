#include "commandContext.hpp"
#include "Graphics/FrameGraph/virtualCommandBuffer.hpp"
#include "Graphics/renderState.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <cstdint>
#include <memory>

namespace Graphics {

auto CommandContext::Create(const GraphicsContext &context, uint32_t queueFamily) -> Result<Ref<CommandContext>> {
  ERR_ASSERT(queueFamily != UINT32_MAX);

  Ref<CommandContext> commandContext = Ref<CommandContext>::Make();

  commandContext->CommandTimelineValue = Graphics::semaphoreManager.NewSemaphoreValue();
  commandContext->QueueFamily = queueFamily;

  commandContext->CommandBuffer = std::make_unique<VirtualCommandBuffer>();
  commandContext->CommandBuffer->threadInfo.Initialize(commandContext->CommandBuffer.get());
  commandContext->CommandBuffer->queueFamily = queueFamily;

  Graphics::SetDirtyState();
  CHECK_ERR(Graphics::RenderState::BeginFrame(context));

  commandContext->UniformsBuffer = std::make_unique<CommandUniformsBuffer>(CHECK_RES(CommandUniformsBuffer::Create(context)));

  return commandContext;
}

auto CommandContext::Reset() -> void {
  CommandTimelineValue = Graphics::semaphoreManager.NewSemaphoreValue();
  QueueFamily = UINT32_MAX;
  UniformsBuffer->NewFrame();
  CommandBuffer->Reset();
  DefaultSamplerDescription = SamplerDescription();
  UploadBufferOffset = 0;
}

inline auto GetCurrentCommandContext_Internal() -> CommandContext ** {
  thread_local CommandContext *ctx;
  return &ctx;
}

auto GetCurrentCommandContext() -> CommandContext * { return *GetCurrentCommandContext_Internal(); }
auto SetCurrentCommandContext(const Ref<CommandContext> &context) -> void { *GetCurrentCommandContext_Internal() = context.get(); }

} // namespace Graphics