#include "Graphics/renderThread.hpp"
#include "Graphics/allocations.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/commandContextPool.hpp"
#include "Graphics/graphics.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/renderState.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"

#include <cassert>
#include <cstdint>

namespace Graphics::Threading {

auto AcquireCommandContext(Graphics::GraphicsContext &context, uint32_t queueFamily) -> Result<Ref<CommandContext>> {
  CHECK_NULL(context.device);

  auto commandContext = CHECK_RES(CommandContextPool::GetInstance().GetCommandContext(context, queueFamily));

  SetCurrentCommandContext(commandContext);
  CHECK_NULL(GetVirtualCommandBuffer());

  Graphics::SetDirtyState();
  CHECK_ERR(Graphics::RenderState::BeginFrame(context));

  return commandContext;
}

auto SubmitCommands(Graphics::GraphicsContext &context) -> Error {
  CHECK_ERR(RenderState::FinalizeFrame(context));

  return {};
}

auto Initialize(Graphics::GraphicsContext &context) -> Error {
  GlobalAllocations.RegisterNewThreadAllocations();
  CHECK_ERR(Graphics::RenderState::Load(context));

  return Error::Success();
}

auto Deinitialize(Graphics::GraphicsContext &context) -> Error {
  RenderState::Shutdown(context);

  return Error::Success();
}

} // namespace Graphics::Threading