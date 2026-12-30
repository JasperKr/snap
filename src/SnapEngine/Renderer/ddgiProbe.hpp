#pragma once

#include "Modules/Math/vector.hpp"
#include <cstdint>
namespace Engine::Renderer {

struct DDGIProbe {
  uint32_t Index;       // 12-bit index, active
  uint32_t AtlasOffset; // 6-bit x, 6-bit y, 3-bit cascade
  uint32_t padding0;
  uint32_t SurfelCount;

  auto WriteAtlasOffset(Math::Uvec2 position) -> void {
    AtlasOffset = position.x & 0x3FU;
    AtlasOffset |= (position.y & 0x3FU) << 6U;
  }

  auto WriteAtlasCascade(uint32_t cascade) -> void {
    AtlasOffset &= ~(0x7U << 12U);
    AtlasOffset |= (cascade & 0x7U) << 12U;
  }

  auto SetActive(bool active) -> void {
    Index &= 0xFFFU;
    Index |= uint32_t(active) << 12U;
  }

  auto SetIndex(uint32_t index) -> void {
    Index &= 0x1000U;
    Index |= index & 0xFFFU;
  }
};

} // namespace Engine::Renderer