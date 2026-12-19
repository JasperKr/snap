#pragma once

// A command context is a high level concept for rendering
// Graphics Context -> Thread Context (To be removed in favour of this) -> Command Context -> Virtual Command Buffer.
// The idea is that with this we can remove the requirement of one context per thread per frame.
// And we can just grab a new context whenever without destroying old state (UBO Stuff for example).

#include "Graphics/Buffers/uniform.hpp"
#include "Graphics/FrameGraph/virtualCommandBuffer.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/sampler.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/type.hpp"
#include <cstdint>
#include <memory>

namespace Graphics {

static const Type CommandContextType = Type("CommandContext");

struct CommandContext : Object {
  std::unique_ptr<VirtualCommandBuffer> CommandBuffer;
  std::unique_ptr<CommandUniformsBuffer> UniformsBuffer;

  Ref<Buffer> UploadBuffer;
  uint64_t UploadBufferOffset;

  // The timeline value these commands will be recorded onto
  uint64_t CommandTimelineValue{};
  uint32_t QueueFamily{};

  SamplerDescription DefaultSamplerDescription;

  static auto GetType() -> Type const * { return &CommandContextType; }
  auto GetInstanceType() const -> Type const * override { return CommandContext::GetType(); }

  static auto Create(const GraphicsContext &context, uint32_t queueFamily) -> Result<Ref<CommandContext>>;
  auto Reset() -> void; // Upon pool fetch
};

auto GetCurrentCommandContext() -> CommandContext *;
auto SetCurrentCommandContext(const Ref<CommandContext> &context) -> void;

} // namespace Graphics