#include "sdfCylinder.hpp"
#include "Scene/Geometry/Sdf/sdf.hpp"
#include "Scene/Geometry/bounds.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <algorithm>
#include <imgui.h>
#include <lauxlib.h>

#include <lua.hpp>

namespace Engine {

auto LuaSDFCylinder::GetRadius(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCylinder>(state, 1));
  lua_pushnumber(state, shape->radius);

  return 1;
}

auto LuaSDFCylinder::SetRadius(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCylinder>(state, 1));
  shape->radius = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

auto LuaSDFCylinder::GetHeight(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCylinder>(state, 1));
  lua_pushnumber(state, shape->height);

  return 1;
}

auto LuaSDFCylinder::SetHeight(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCylinder>(state, 1));
  shape->height = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

auto LuaSDFCylinder::GetCornerRounding(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCylinder>(state, 1));
  lua_pushnumber(state, shape->rounding);

  return 1;
}

auto LuaSDFCylinder::SetCornerRounding(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCylinder>(state, 1));
  shape->rounding = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

// scene:createShape(name, lods)
auto LuaSDFCylinder::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  auto shapeEntity = scene->world.entity();

  float radius = std::max<float>(0.001, (float)luaL_checknumber(state, 3));
  float height = std::max<float>(0.001, (float)luaL_checknumber(state, 4));

  shapeEntity.set<SDFCylinder>(SDFCylinder{
      .radius = radius,
      .height = height,
  });

  shapeEntity.get_mut<SDFCylinder>().rounding = std::min(shapeEntity.get<SDFCylinder>().radius, (float)luaL_optnumber(state, 5, 0.0F));
  shapeEntity.add<Transform>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "Cylinder SDF")});
  shapeEntity.add<SDF>();

  shapeEntity.set<LocalBounds>(LocalBounds{
      .SphereBounds =
          {
              .Center = {},
              .Radius = Math::Vec2(radius, height).Length(),
          },
      .BoxBounds =
          {
              .Min = Math::Vec3{-radius, -height, -radius},
              .Max = Math::Vec3{radius, height, radius},
          },
  });

  shapeEntity.add<WorldBounds>();

  auto luaShape = LuaSDFCylinder::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDFCylinder::GetType(), luaShape.get());

  return 1;
}

auto SDFCylinder::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::DragFloat("Radius", &radius, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCylinder>().radius = radius;
    }
  }

  if (ImGui::DragFloat("Height", &height, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCylinder>().height = height;
    }
  }

  if (ImGui::DragFloat("Corner rounding", &rounding, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCylinder>().rounding = rounding;
    }
  }
}

} // namespace Engine