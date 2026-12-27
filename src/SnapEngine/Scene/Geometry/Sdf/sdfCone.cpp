#include "sdfCone.hpp"
#include "Scene/Geometry/Sdf/sdf.hpp"
#include "Scene/Geometry/bounds.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <lauxlib.h>

#include <lua.hpp>

namespace Engine {

auto LuaSDFCone::GetTheta(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCone>(state, 1));
  lua_pushnumber(state, shape->theta);

  return 1;
}

auto LuaSDFCone::SetTheta(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCone>(state, 1));
  shape->theta = std::max<float>(0.001, (float)luaL_checknumber(state, 2));
  shape->sinTheta = std::sin(shape->theta);
  shape->cosTheta = std::cos(shape->theta);

  return 0;
}

auto LuaSDFCone::GetHeight(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCone>(state, 1));
  lua_pushnumber(state, shape->height);

  return 1;
}

auto LuaSDFCone::SetHeight(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCone>(state, 1));
  shape->height = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

// scene:createShape(name, lods)
auto LuaSDFCone::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  auto shapeEntity = scene->world.entity();

  float theta = std::max<float>(0.001, (float)luaL_checknumber(state, 3));
  float height = std::max<float>(0.001, (float)luaL_checknumber(state, 4));

  shapeEntity.set<SDFCone>(SDFCone{
      .theta = theta,
      .height = height,
      .sinTheta = std::sin(theta),
      .cosTheta = std::cos(theta),
  });

  float horizontal = std::sin(theta) * height;

  shapeEntity.add<Transform>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "Cone SDF")});
  shapeEntity.add<SDF>();

  shapeEntity.set<LocalBounds>(LocalBounds{
      .SphereBounds =
          {
              .Center = {},
              .Radius = Math::Vec2(horizontal, height).Length(),
          },
      .BoxBounds =
          {
              .Min = Math::Vec3{-horizontal, -height, -horizontal},
              .Max = Math::Vec3{horizontal, 0, horizontal},
          },
  });

  shapeEntity.add<WorldBounds>();

  auto luaShape = LuaSDFCone::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDFCone::GetType(), luaShape.get());

  return 1;
}

auto SDFCone::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::DragFloat("Theta", &theta, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCone>().theta = theta;
    }
  }

  if (ImGui::DragFloat("Height", &height, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCone>().height = height;
    }
  }
}

} // namespace Engine