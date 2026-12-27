#include "sdfCapsule.hpp"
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

auto LuaSDFCapsule::GetRadius(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCapsule>(state, 1));
  lua_pushnumber(state, shape->radius);

  return 1;
}

auto LuaSDFCapsule::SetRadius(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCapsule>(state, 1));
  shape->radius = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

auto LuaSDFCapsule::GetHeight(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCapsule>(state, 1));
  lua_pushnumber(state, shape->height);

  return 1;
}

auto LuaSDFCapsule::SetHeight(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFCapsule>(state, 1));
  shape->height = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

// scene:createShape(name, lods)
auto LuaSDFCapsule::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  auto shapeEntity = scene->world.entity();

  float radius = std::max<float>(0.001, (float)luaL_checknumber(state, 3));
  float height = std::max<float>(0.001, (float)luaL_checknumber(state, 4));

  shapeEntity.set<SDFCapsule>(SDFCapsule{
      .radius = radius,
      .height = height,
  });

  shapeEntity.add<Transform>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "Capsule SDF")});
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

  auto luaShape = LuaSDFCapsule::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDFCapsule::GetType(), luaShape.get());

  return 1;
}

auto SDFCapsule::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::DragFloat("Radius", &radius, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCapsule>().radius = radius;
    }
  }

  if (ImGui::DragFloat("Height", &height, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFCapsule>().height = height;
    }
  }
}

} // namespace Engine