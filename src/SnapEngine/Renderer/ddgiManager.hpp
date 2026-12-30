#pragma once

#include "Graphics/buffer.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/texture.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Renderer/ddgiProbe.hpp"
#include <cstdint>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Engine::Renderer {

struct DDGICascade {
  std::vector<DDGIProbe> Probes;
  Ref<Graphics::Buffer> ProbeBuffer;
  Math::Vec3 Position;
  Math::Vec3 Size;
};

struct GPU_DDGICascade {
  Math::Vec3 Position;
  uint padding0{};

  Math::Vec3 Size;
  uint padding1{};
};

struct DDGIManager {
  static constexpr uint32_t ProbeDepthResolution = 16U;
  static constexpr uint32_t ProbeIrradianceResolution = 9U;
  static constexpr uint32_t ProbesPerCascadeAxis = 16; // sqrt(16 ^ 3) = 64, meaning we can nicely fit all probes onto the atlas.
  static constexpr uint32_t ProbesPerCascade = ProbesPerCascadeAxis * ProbesPerCascadeAxis * ProbesPerCascadeAxis;

  static constexpr uint32_t ProbesPerTextureAxis = 64; // sqrt of ProbesPerCascade, std::sqrt is not constexpr in C++ 23.
  static constexpr uint32_t DepthResolution = ProbesPerTextureAxis * ProbeDepthResolution;
  static constexpr uint32_t IrradianceResolution = ProbesPerTextureAxis * ProbeIrradianceResolution;

  static constexpr uint32_t CascadeCount = 8;
  static constexpr uint32_t SurfelStructureSize = 32;

  float UpdateRate = 0.95F;

  Ref<Graphics::Texture> RadianceAtlas;
  Ref<Graphics::Texture> DepthAtlas;
  Ref<Graphics::Buffer> Surfels;
  Ref<Graphics::Buffer> SurfelCount;
  Ref<Graphics::Buffer> ProbeSurfelIndices;
  Ref<Graphics::Buffer> ProbeBuffer;

  std::vector<DDGICascade> Cascades;
  Ref<Graphics::Buffer> CascadeBuffer;

  auto Initialize(const Graphics::GraphicsContext &context) -> Error;

  auto Update(const Graphics::GraphicsContext &context) const -> Error;
};

} // namespace Engine::Renderer