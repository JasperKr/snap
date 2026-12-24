#pragma once

#include "Modules/object.hpp"
#include "Scene/displayName.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>

namespace Engine {

struct SDFCylinder {
  float radius;
  float height;
  float rounding;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

static const Type sdfCylinderType = Type("SDFCylinder");

struct LuaSDFCylinder : LuaWrap::LuaECSObject {
  explicit LuaSDFCylinder(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &sdfCylinderType; }
  auto GetInstanceType() const -> const Type * override { return &sdfCylinderType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDFCylinder> { return Ref<LuaSDFCylinder>::Make(entity); }

  static auto GetRadius(lua_State *state) -> int;
  static auto SetRadius(lua_State *state) -> int;
  static auto GetHeight(lua_State *state) -> int;
  static auto SetHeight(lua_State *state) -> int;
  static auto GetCornerRounding(lua_State *state) -> int;
  static auto SetCornerRounding(lua_State *state) -> int;

  static auto Create(lua_State *state) -> int;
};

inline auto GetSDFCylinderClass() -> ::LuaWrap::LuaClass {
  return {.Name = "SDFCylinder",
          .Type = LuaSDFCylinder::GetType(),
          .Methods =
              {
                  {"getRadius", LuaSDFCylinder::GetRadius},
                  {"setRadius", LuaSDFCylinder::SetRadius},
                  {"getHeight", LuaSDFCylinder::GetHeight},
                  {"setHeight", LuaSDFCylinder::SetHeight},
                  {"getCornerRounding", LuaSDFCylinder::GetCornerRounding},
                  {"setCornerRounding", LuaSDFCylinder::SetCornerRounding},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
              TransformComponent,
          }};
}

}; // namespace Engine