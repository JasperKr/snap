#pragma once

#include "Graphics/commandContext.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <cstdint>
#include <sys/types.h>

#include <vulkan/vulkan_core.h>

namespace Graphics::Threading {

// Acquire a command buffer for the current thread, must have rendering permission
auto AcquireCommandContext(Graphics::GraphicsContext &context, uint32_t queueFamily) -> Result<Ref<CommandContext>>;

// Submit the commands recorded on the current thread
auto SubmitCommands(Graphics::GraphicsContext &context) -> Error;

// Initialize the render threading module
auto Initialize(Graphics::GraphicsContext &context) -> Error;

// Deinitialize the render threading module
auto Deinitialize(Graphics::GraphicsContext &context) -> Error;

} // namespace Graphics::Threading