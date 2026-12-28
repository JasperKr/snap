#pragma once

#include "Modules/Math/vector.hpp"
#include <cstdint>
namespace Renderer {

struct DDGIProbe {
  Math::Uvec2 AtlasOffset;
  uint32_t Cascade;
  uint32_t LocalIndex;
};

} // namespace Renderer