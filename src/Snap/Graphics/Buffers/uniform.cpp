#include "uniform.hpp"
#include "Graphics/graphicsContext.hpp"
#include <cassert>
#include <cstdint>
#include <public/tracy/Tracy.hpp>
#include <span>
#include <vector>

#include "Modules/Helpers/utils.hpp"
#include "Modules/error.hpp"
#include "vulkan/vulkan_core.h"

namespace Graphics {

auto CommandUniformsBuffer::Create(const GraphicsContext &context) -> Result<CommandUniformsBuffer> {
  CommandUniformsBuffer obj{};
  BufferCreationInfo info{};

  info.size = InitialUniformBufferSize;
  info.persistentMapping = false;
  info.stagingBuffer = true;
  info.properties = (uint32_t)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  info.usage = (uint32_t)VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
  info.debugName = "Frame Uniform Buffer";

  obj.buffer = CHECK_RES(Buffer::Create(context, info));
  obj.uboAlignment = context.deviceProperties.limits.minUniformBufferOffsetAlignment;

  return obj;
}

auto CommandUniformsBuffer::Write(const GraphicsContext &context, const std::span<const uint8_t> &data) -> Error {
  ZoneScoped;

  [[unlikely]]
  if (data.size() == 0) {
    return {};
  }

  ERR_ASSERT(data.size() <= MaximumUniformBufferSize);
  const auto requiredSize = Utils::AlignUp(offset + data.size(), uboAlignment);

  [[unlikely]]
  if (requiredSize > internalSize) {
    while (requiredSize > internalSize) {
      internalSize *= 2;
    }

    [[unlikely]]
    if (internalSize > MaximumUniformBufferSize) {
      return Error::Create("Uniform buffer exceeded maximum allowed size.");
    }

    // Cannot set offset to 0 here because the previous offset must be valid
    CHECK_ERR(buffer->SetData(context, stagingBuffer, 0, offset));
    stagingBuffer.resize(internalSize);

    Graphics::BufferCreationInfo info{};
    info.size = internalSize;
    info.persistentMapping = false;
    info.stagingBuffer = true;
    info.properties = (uint32_t)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    info.usage = (uint32_t)VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    info.debugName = "Frame Uniform Buffer";

    buffer = CHECK_RES(Graphics::Buffer::Create(context, info));
  }

  ERR_ASSERT(requiredSize <= stagingBuffer.size());

  // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
  memcpy(stagingBuffer.data() + offset, data.data(), data.size());
  offset = Utils::AlignUp(offset + data.size(), uboAlignment);

  return {};
}

auto CommandUniformsBuffer::Finalize(const GraphicsContext &context) -> Error {
  ZoneScoped;

  if (offset == 0) {
    return {};
  }

  CHECK_ERR(buffer->SetData(context, stagingBuffer, 0, offset));

  return {};
}

} // namespace Graphics