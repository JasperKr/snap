#pragma once

#include "Modules/Math/vector.hpp"
#include "Modules/object.hpp"
#include "Modules/type.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <cstdint>
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>
#include <vector>
namespace Engine {
struct BoundingSphere {
  Math::Vec3 Center;
  float Radius{};

  [[nodiscard]] auto GetCenter() const -> Math::Vec3;
  [[nodiscard]] auto GetRadius() const -> float;

  static auto Construct(const std::vector<Math::Vec3> &points) -> BoundingSphere;
  static auto Construct(const uint8_t *points, uint32_t count, uint32_t stride) -> BoundingSphere;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void;
};

static const Type boundingSphereType = Type("BoundingSphere");

struct LuaBoundingSphere : LuaWrap::LuaECSObject {
  explicit LuaBoundingSphere(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &boundingSphereType; }
  auto GetInstanceType() const -> const Type * override { return &boundingSphereType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaBoundingSphere> { return Ref<LuaBoundingSphere>::Make(entity); }

  static auto GetCenter(lua_State *state) -> int;
  static auto GetRadius(lua_State *state) -> int;
};

extern const ::LuaWrap::LuaClass BoundingSphereClass;

} // namespace Engine