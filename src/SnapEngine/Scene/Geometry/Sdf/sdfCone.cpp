#include "sdfCone.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <algorithm>
#include <imgui.h>
#include <lauxlib.h>
#include <lua.h>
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

  shapeEntity.set<SDFCone>(SDFCone{
      .theta = std::max<float>(0.001, (float)luaL_checknumber(state, 3)),
      .height = std::max<float>(0.001, (float)luaL_checknumber(state, 4)),
  });

  shapeEntity.add<Transform>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "Cone SDF")});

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