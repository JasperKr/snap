#pragma once

#include "Modules/object.hpp"
#include "Scene/Geometry/Sdf/SDFFunctions.hpp"
#include "Scene/Geometry/Sdf/sdf.hpp"
#include "Scene/displayName.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>

namespace Engine {

struct SDFSphere {
  static const uint32_t FunctionIndex = 2;

  float radius;

  [[nodiscard]] auto Evaluate(Math::Vec3 localPosition) const -> float { return Surfaces::Sphere(localPosition, radius); }

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

static const Type sdfSphereType = Type("SDFSphere");

struct LuaSDFSphere : LuaWrap::LuaECSObject {
  explicit LuaSDFSphere(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &sdfSphereType; }
  auto GetInstanceType() const -> const Type * override { return &sdfSphereType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDFSphere> { return Ref<LuaSDFSphere>::Make(entity); }

  static auto GetRadius(lua_State *state) -> int;
  static auto SetRadius(lua_State *state) -> int;

  static auto Create(lua_State *state) -> int;
};

inline auto GetSDFSphereClass() -> ::LuaWrap::LuaClass {
  return {.Name = "SDFSphere",
          .Type = LuaSDFSphere::GetType(),
          .Methods =
              {
                  {"getRadius", LuaSDFSphere::GetRadius},
                  {"setRadius", LuaSDFSphere::SetRadius},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
              TransformComponent,
              SDFComponent,
          }};
}

}; // namespace Engine