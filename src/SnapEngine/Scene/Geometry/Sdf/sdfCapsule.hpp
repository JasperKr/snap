#pragma once

#include "Modules/Math/vector.hpp"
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

struct SDFCapsule {
  float radius;
  float height;

  [[nodiscard]] auto Evaluate(Math::Vec3 localPosition) const -> float { return Surfaces::Capsule(localPosition, height, radius); }

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

static const Type sdfCapsuleType = Type("SDFCapsule");

struct LuaSDFCapsule : LuaWrap::LuaECSObject {
  explicit LuaSDFCapsule(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &sdfCapsuleType; }
  auto GetInstanceType() const -> const Type * override { return &sdfCapsuleType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDFCapsule> { return Ref<LuaSDFCapsule>::Make(entity); }

  static auto GetRadius(lua_State *state) -> int;
  static auto SetRadius(lua_State *state) -> int;
  static auto GetHeight(lua_State *state) -> int;
  static auto SetHeight(lua_State *state) -> int;

  static auto Create(lua_State *state) -> int;
};

inline auto GetSDFCapsuleClass() -> ::LuaWrap::LuaClass {
  return {.Name = "SDFCapsule",
          .Type = LuaSDFCapsule::GetType(),
          .Methods =
              {
                  {"getRadius", LuaSDFCapsule::GetRadius},
                  {"setRadius", LuaSDFCapsule::SetRadius},
                  {"getHeight", LuaSDFCapsule::GetHeight},
                  {"setHeight", LuaSDFCapsule::SetHeight},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
              TransformComponent,
              SDFComponent,
          }};
}

}; // namespace Engine