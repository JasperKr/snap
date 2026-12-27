#include "sdfBox.hpp"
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

auto LuaSDFBox::GetSize(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFBox>(state, 1));
  lua_pushnumber(state, shape->size.x);
  lua_pushnumber(state, shape->size.y);
  lua_pushnumber(state, shape->size.z);

  return 3;
}

auto LuaSDFBox::SetSize(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDFBox>(state, 1));
  shape->size.x = std::max<float>(0.001, (float)luaL_checknumber(state, 2));
  shape->size.y = std::max<float>(0.001, (float)luaL_checknumber(state, 3));
  shape->size.z = std::max<float>(0.001, (float)luaL_checknumber(state, 4));

  return 0;
}

// scene:createShape(name, lods)
auto LuaSDFBox::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  Math::Vec3 size;

  size.x = std::max<float>(0.001, (float)luaL_checknumber(state, 3));
  size.y = std::max<float>(0.001, (float)luaL_checknumber(state, 4));
  size.z = std::max<float>(0.001, (float)luaL_checknumber(state, 5));

  auto shapeEntity = scene->world.entity();

  shapeEntity.set<SDFBox>(SDFBox{.size = size});
  shapeEntity.add<Transform>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "Box SDF")});
  shapeEntity.add<SDF>();

  shapeEntity.set<LocalBounds>(LocalBounds{
      .SphereBounds =
          {
              .Center = {},
              .Radius = Math::Vec3(size).Length(),
          },
      .BoxBounds =
          {
              .Min = -size * 0.5F,
              .Max = size * 0.5F,
          },
  });

  shapeEntity.add<WorldBounds>();

  auto luaShape = LuaSDFBox::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDFBox::GetType(), luaShape.get());

  return 1;
}

auto SDFBox::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::DragFloat3("Size", size.Ptr(), 0.1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFBox>().size = size;
    }
  }
}

} // namespace Engine