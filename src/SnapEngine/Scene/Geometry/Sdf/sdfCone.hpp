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

struct SDFCone {
  float theta;
  float height;

  float sinTheta;
  float cosTheta;

  [[nodiscard]] auto Evaluate(Math::Vec3 localPosition) const -> float { return Surfaces::CappedCone(localPosition, Math::Vec3(sinTheta, cosTheta, height)); }

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

static const Type sdfConeType = Type("SDFCone");

struct LuaSDFCone : LuaWrap::LuaECSObject {
  explicit LuaSDFCone(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &sdfConeType; }
  auto GetInstanceType() const -> const Type * override { return &sdfConeType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDFCone> { return Ref<LuaSDFCone>::Make(entity); }

  static auto GetTheta(lua_State *state) -> int;
  static auto SetTheta(lua_State *state) -> int;
  static auto GetHeight(lua_State *state) -> int;
  static auto SetHeight(lua_State *state) -> int;

  static auto Create(lua_State *state) -> int;
};

inline auto GetSDFConeClass() -> ::LuaWrap::LuaClass {
  return {.Name = "SDFCone",
          .Type = LuaSDFCone::GetType(),
          .Methods =
              {
                  {"getTheta", LuaSDFCone::GetTheta},
                  {"setTheta", LuaSDFCone::SetTheta},
                  {"getHeight", LuaSDFCone::GetHeight},
                  {"setHeight", LuaSDFCone::SetHeight},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
              TransformComponent,
              SDFComponent,
          }};
}

}; // namespace Engine