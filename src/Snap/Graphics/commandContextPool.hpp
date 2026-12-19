#pragma once

#include "Graphics/commandContext.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Graphics {

struct CommandContextPool {
  static const size_t MaxCommandContexts = 1024;

  std::vector<Ref<CommandContext>> CommandContextPools;
  std::vector<Ref<CommandContext>> UnusedCommandContexts;
  std::vector<std::pair<uint64_t, Ref<CommandContext>>> SubmittedCommands;

  std::mutex mutex;

  auto GetCommandContext(const GraphicsContext &context, uint32_t queueFamily) -> Result<Ref<CommandContext>>;
  auto Pool(const struct GraphicsContext &context, const Ref<CommandContext> &commandContext) -> Error;
  auto DeInitialize() -> void;
  static auto GetInstance() -> CommandContextPool &;
};

} // namespace Graphics