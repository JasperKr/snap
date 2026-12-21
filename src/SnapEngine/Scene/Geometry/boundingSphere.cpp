#include "boundingSphere.hpp"
#include "Modules/Math/vector.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace Engine {

auto BoundingSphere::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void {
  ImGui::Text("Center: (%.2f, %.2f, %.2f)", Center.x, Center.y, Center.z);
  ImGui::Text("Radius: %.2f", Radius);
}

[[nodiscard]] auto BoundingSphere::GetCenter() const -> Math::Vec3 { return Center; }
[[nodiscard]] auto BoundingSphere::GetRadius() const -> float { return Radius; }
auto BoundingSphere::Construct(const std::vector<Math::Vec3> &points) -> BoundingSphere {
  BoundingSphere sphere{};

  if (points.empty()) {
    return sphere;
  }

  auto min = points.front();
  auto max = points.front();

  for (const auto &point : points) {
    min = min.Min(point);
    max = max.Max(point);
  }

  sphere.Center = (min + max) / 2.0F;

  for (const auto &point : points) {
    sphere.Radius = std::max<float>(sphere.Radius, sphere.Center.DistanceSqr(point));
  }

  sphere.Radius = std::sqrt(sphere.Radius);

  return sphere;
}

auto BoundingSphere::Construct(const uint8_t *points, uint32_t count, uint32_t stride) -> BoundingSphere {
  BoundingSphere sphere{};

  if (count == 0) {
    return sphere;
  }

  auto min = reinterpret_cast<Math::Vec3 const *>(points)[0]; // NOLINT
  auto max = reinterpret_cast<Math::Vec3 const *>(points)[0]; // NOLINT

  for (uint32_t i = 0; i < count; i++) {
    Math::Vec3 const *data = reinterpret_cast<Math::Vec3 const *>(points + static_cast<size_t>(stride * i)); // NOLINT

    min = min.Min(data[0]); // NOLINT
    max = max.Max(data[0]); // NOLINT
  }

  sphere.Center = (min + max) / 2.0F;

  for (uint32_t i = 0; i < count; i++) {
    Math::Vec3 const *data = reinterpret_cast<Math::Vec3 const *>(points + static_cast<size_t>(stride * i)); // NOLINT

    sphere.Radius = std::max<float>(sphere.Radius, sphere.Center.DistanceSqr(data[0])); // NOLINT
  }

  sphere.Radius = std::sqrt(sphere.Radius);

  return sphere;
}

auto LuaBoundingSphere::GetCenter(lua_State *state) -> int {
  auto *boundingSphere = LUA_CK_RES(::LuaWrap::ComponentFromLua<BoundingSphere>(state, 1));

  lua_pushnumber(state, boundingSphere->Center.x);
  lua_pushnumber(state, boundingSphere->Center.y);
  lua_pushnumber(state, boundingSphere->Center.z);

  return 3;
}

auto LuaBoundingSphere::GetRadius(lua_State *state) -> int {
  auto *boundingSphere = LUA_CK_RES(::LuaWrap::ComponentFromLua<BoundingSphere>(state, 1));

  lua_pushnumber(state, boundingSphere->Radius);

  return 3;
}

const ::LuaWrap::LuaClass BoundingSphereClass = {.Name = "BoundingSphere",
                                                 .Type = LuaBoundingSphere::GetType(),
                                                 .Methods = {
                                                     {"getCenter", LuaBoundingSphere::GetCenter},
                                                     {"getRadius", LuaBoundingSphere::GetRadius},
                                                 }};

}; // namespace Engine