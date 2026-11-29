#pragma once

#include "Scene/Geometry/boundingBox.hpp"
#include "Scene/Geometry/boundingSphere.hpp"

namespace Engine {

struct LocalBounds {
  BoundingSphere SphereBounds;
  BoundingBox BoxBounds;

  auto DrawGUI(flecs::entity entity) const -> void {
    SphereBounds.DrawGUI(entity);
    BoxBounds.DrawGUI(entity);
  }
};

struct WorldBounds {
  BoundingBox BoxBounds;

  auto DrawGUI(flecs::entity entity) const -> void { BoxBounds.DrawGUI(entity); }
};

} // namespace Engine