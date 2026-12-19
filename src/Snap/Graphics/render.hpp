#pragma once

#include "Graphics/commandContext.hpp"
#include "Graphics/swapchainManager.hpp"
#include "Modules/error.hpp"
#include <string>
#include <vector>
namespace Graphics {

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
extern SwapchainManager swapchainManager;

auto Present(GraphicsContext &context, const std::vector<Ref<CommandContext>> &commands) -> Error;
auto InitializeRendering(GraphicsContext &context, Window::WindowContext &windowContext) -> Error;
auto DeinitializeRendering(GraphicsContext &context) -> void;
auto UseCommands(uint64_t key) -> void;
auto UseCommands(const std::string &name) -> void;

} // namespace Graphics