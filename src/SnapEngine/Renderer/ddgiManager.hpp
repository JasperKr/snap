#pragma once

#include "Graphics/graphicsContext.hpp"
#include "Graphics/renderState.hpp"
#include "Graphics/texture.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Renderer/ddgiProbe.hpp"
#include <cstdint>
#include <vector>
#include <vulkan/vulkan_core.h>
namespace Renderer {

struct DDGICascade {
  std::vector<DDGIProbe> Probes;
  Math::Uvec3 Resolution{};
  Math::Vec3 Size;
  Math::Vec3 Position;
};

struct DDGIManager {
  static constexpr uint32_t ProbeTextureResolution = 16U;
  static constexpr uint32_t ProbesPerCascadeAxis = 16; // sqrt(16 ^ 3) = 64, meaning we can nicely fit all probes onto the atlas.
  static constexpr uint32_t ProbesPerCascade = ProbesPerCascadeAxis * ProbesPerCascadeAxis * ProbesPerCascadeAxis;
  static constexpr uint32_t TextureResolution = 64 * ProbeTextureResolution; // sqrt of ProbesPerCascade, std::sqrt is not constexpr in C++ 23.
  static constexpr uint32_t CascadeCount = 8;
  Ref<Graphics::Texture> TextureAtlas;
  std::vector<DDGICascade> Cascades;

  auto Initialize(const Graphics::GraphicsContext &context) -> Error {
    Graphics::TextureCreationInfo info{
        .size = VkExtent3D(TextureResolution, TextureResolution, 1),
        .arrayLayers = CascadeCount,
        .format = VK_FORMAT_E5B9G9R9_UFLOAT_PACK32,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
        .textureType = Graphics::TextureType::DEFAULT,
    };

    TextureAtlas = CHECK_RES(Graphics::Texture::Create(context, info));
    Cascades.resize(CascadeCount);

    uint32_t cascadeIndex = 0U;
    for (auto &cascade : Cascades) {
      cascade.Resolution = Math::Uvec3(ProbesPerCascadeAxis);
      cascade.Size = Math::Vec3(float(1U << cascadeIndex));
      cascade.Position = -cascade.Size / 2.0F; // Temporary

      cascadeIndex++;
    }

    return {};
  }

  auto Update(const Graphics::GraphicsContext &context) -> Error {
    // Graphics::RenderState::SetShader();
  }
};

} // namespace Renderer