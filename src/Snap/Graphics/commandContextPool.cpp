#include "commandContextPool.hpp"
#include "Graphics/commandContext.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <cstdint>
#include <mutex>
#include <utility>

namespace Graphics {

auto CommandContextPool::GetCommandContext(const GraphicsContext &context, uint32_t queueFamily) -> Result<Ref<CommandContext>> {
  ERR_ASSERT(queueFamily != UINT32_MAX);

  std::unique_lock<std::mutex> lock(mutex);

  if (CommandContextPools.size() >= MaxCommandContexts) {
    return Error::Create("Too many command buffers"); // Leak?
  }

  // for (auto &pair : SubmittedCommands) {
  Utils::UnorderedErase(SubmittedCommands, [&](std::pair<uint64_t, Ref<CommandContext>> &pair) -> bool {
    if (pair.first + FRAMES_IN_FLIGHT <= context.currentFrame) {
      UnusedCommandContexts.emplace_back(pair.second);
      return true;
    }

    return false;
  });

  if (UnusedCommandContexts.empty()) {
    return CommandContextPools.emplace_back(CHECK_RES(CommandContext::Create(context, queueFamily)));
  }

  auto commandContext = UnusedCommandContexts.back();
  UnusedCommandContexts.pop_back();
  CHECK_NULL(commandContext);

  commandContext->Reset();
  commandContext->QueueFamily = queueFamily;
  commandContext->CommandBuffer->queueFamily = queueFamily;

  return commandContext;
}

auto CommandContextPool::Pool(const GraphicsContext &context, const Ref<CommandContext> &commandContext) -> Error {
  std::unique_lock<std::mutex> lock(mutex);

  CHECK_NULL(commandContext);
  SubmittedCommands.emplace_back(context.currentFrame, commandContext);

  return {};
}

auto CommandContextPool::DeInitialize() -> void {
  std::unique_lock<std::mutex> lock(mutex);

  for (auto &context : CommandContextPools) {
    context->CommandBuffer->Shutdown();
    context->UniformsBuffer.reset();
  }

  CommandContextPools.clear();
  UnusedCommandContexts.clear();
}

auto CommandContextPool::GetInstance() -> CommandContextPool & {
  static CommandContextPool pool;
  return pool;
}

} // namespace Graphics