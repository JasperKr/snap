#pragma once

#include "Graphics/buffer.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
namespace DebugTools {

struct ReadbackDebugger {
  struct ReadbackInfo {
    double CreatedAt;
    double ReceivedAt;

    uint64_t CreatedAtFrame;
    uint64_t ReceivedAtFrame;

    Ref<Graphics::BufferReadback> Readback;
    std::string Name;

    uint64_t ID;

    std::function<std::string(uint8_t const *data, uint64_t size)> Decode;
  };

  std::vector<ReadbackInfo> readbacks;

  auto Readback(const Graphics::GraphicsContext &context, const std::string &name, const Ref<Graphics::Buffer> &buffer,
                const std::function<std::string(uint8_t const *data, uint64_t size)> &decode, uint64_t offset, uint64_t size) -> Error;

  auto DrawGUI(const Graphics::GraphicsContext &context) -> Error;

  static auto GetInstance() -> ReadbackDebugger & {
    static ReadbackDebugger instance{};
    return instance;
  }
};

} // namespace DebugTools