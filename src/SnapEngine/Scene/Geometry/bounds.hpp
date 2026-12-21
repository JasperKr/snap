#pragma once

#include "Scene/Geometry/boundingBox.hpp"
#include "Scene/Geometry/boundingSphere.hpp"

namespace Engine {

struct LocalBounds {
  BoundingSphere SphereBounds;
  BoundingBox BoxBounds;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void {
    SphereBounds.DrawGUI(entity, entityList);
    BoxBounds.DrawGUI(entity, entityList);
  }
};

struct WorldBounds {
  BoundingBox BoxBounds;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void { BoxBounds.DrawGUI(entity, entityList); }
};

} // namespace Engine