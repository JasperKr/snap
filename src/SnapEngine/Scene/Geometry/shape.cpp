#include "shape.hpp"
#include "Scene/Geometry/boundingBox.hpp"
#include "Scene/Geometry/geometry.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Wrap/wrap.hpp"
#include <lua.hpp>

namespace Engine {

auto LuaShape::GetGeometries(lua_State *state) -> int {
  auto shape = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaShape>(state, 1));

  if (lua_gettop(state) == 1) {
    lua_newtable(state);
  } else {
    luaL_checktype(state, 2, LUA_TTABLE);
  }

  int index = 1;
  shape->entity.children([&](flecs::entity entity) -> void {
    lua_pushinteger(state, index++);
    auto lodObject = LuaGeometry::FromEntity(entity);
    ::LuaWrap::PushObject(state, LuaGeometry::GetType(), lodObject.get());
    lua_settable(state, -3);
  });

  return 1;
}

// scene:createShape(name, geometries)
auto LuaShape::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  const char *name = luaL_checkstring(state, 2);

  auto shapeEntity = scene->world.entity();

  luaL_checktype(state, 3, LUA_TTABLE);
  int lodCount = static_cast<int>(lua_objlen(state, 3));

  for (int i = 1; i <= lodCount; ++i) {
    lua_pushinteger(state, i);
    lua_gettable(state, 3);

    auto geometry = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaGeometry>(state, -1));
    geometry->entity.child_of(shapeEntity);
  }
  lua_pop(state, lodCount);

  BoundingBox boundingBox{};

  shapeEntity.children([&](flecs::entity entity) -> void {
    auto boundingBoxRef = entity.get_ref<BoundingBox>();
    if (boundingBoxRef.get() != nullptr) {
      boundingBox.UnionInPlace(*boundingBoxRef.get());
    }
  });

  shapeEntity.set<DisplayName>({name});
  shapeEntity.add<Shape>();
  shapeEntity.set<BoundingBox>(boundingBox);
  shapeEntity.add<Transform>();

  auto luaShape = LuaShape::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaShape::GetType(), luaShape.get());

  return 1;
}

auto Shape::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void {}

} // namespace Engine