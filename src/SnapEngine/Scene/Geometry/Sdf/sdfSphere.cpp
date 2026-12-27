#include "sdfSphere.hpp"
#include "Modules/Math/vector.hpp"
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

auto LuaSDFSphere::GetRadius(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFSphere>(state, 1));
  lua_pushnumber(state, shape->radius);

  return 1;
}

auto LuaSDFSphere::SetRadius(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFSphere>(state, 1));
  shape->radius = std::max<float>(0.001, (float)luaL_checknumber(state, 2));

  return 0;
}

// scene:createShape(name, lods)
auto LuaSDFSphere::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  auto radius = static_cast<float>(luaL_checknumber(state, 3));

  auto shapeEntity = scene->world.entity();

  shapeEntity.set<SDFSphere>(SDFSphere{.radius = radius});
  shapeEntity.add<Transform>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "Sphere SDF")});
  shapeEntity.add<SDF>();

  shapeEntity.set<LocalBounds>(LocalBounds{
      .SphereBounds =
          {
              .Center = {},
              .Radius = radius,
          },
      .BoxBounds =
          {
              .Min = Math::Vec3{-radius},
              .Max = Math::Vec3{radius},
          },
  });

  shapeEntity.add<WorldBounds>();

  auto luaShape = LuaSDFSphere::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDFSphere::GetType(), luaShape.get());

  return 1;
}

auto SDFSphere::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::DragFloat("Radius", &radius, 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFSphere>().radius = radius;
    }
  }
}

} // namespace Engine