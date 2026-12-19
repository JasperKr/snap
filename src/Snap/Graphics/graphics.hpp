#pragma once

#include "Graphics/deviceSettings.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/semaphoreManager.hpp"
#include "Modules/window.hpp"

#include "Modules/error.hpp"
#include "volk/volk.h"
#include <vulkan/vulkan.h>

namespace Graphics {

auto Initialize(GraphicsContext &context, Window::WindowContext &wcontext, const DeviceSettings &deviceSettings) -> Error;
auto GetVirtualCommandBuffer() -> struct VirtualCommandBuffer *;
void Deinitialize(GraphicsContext &context);

// Graphics context NOLINTNEXTLINE
extern GraphicsContext *g_ctx;
void SetCurrentGraphicsContext(GraphicsContext *ctx);
auto GetCurrentGraphicsContext() -> GraphicsContext *;

auto GetDeferredDestructionAllowed() -> bool &;

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
extern SemaphoreManager semaphoreManager;
thread_local extern std::string ContextDebugname;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

} // namespace Graphics