#include "wrap_editor.hpp"
#include "Editor/editor.hpp"
#include "Graphics/graphics.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Scene/camera.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <lauxlib.h>
#include <lua.h>

namespace Engine::Wrap_Editor {

auto wrap_Initialize(lua_State *state) -> int {
  LUA_CK_ERR(Editor::Initialize(*Graphics::GetCurrentGraphicsContext()));

  return {};
}

auto wrap_PickObject(lua_State *state) -> int {
  Math::Vec2 mousePos = Math::Vec2{luaL_checkscalar(state, 1), luaL_checkscalar(state, 2)};

  LUA_CK_ERR(Editor::PickEntity(*Graphics::GetCurrentGraphicsContext(), mousePos));

  return 0;
}

auto wrap_OverlaySelectedObjectsOutline(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<::Engine::Scene>(state, 1));

  LUA_CK_ERR(Editor::RenderSelectedObjectsOutline(*Graphics::GetCurrentGraphicsContext(), *scene));

  return 0;
}

auto wrap_SetCamera(lua_State *state) -> int {
  auto camera = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));

  Editor::EditorCamera = camera->entity;

  return 0;
}

auto wrap_SetRelativeMousePosition(lua_State *state) -> int {
  Editor::MoveInfo.CurrentMousePosition = {
      static_cast<float>(luaL_checknumber(state, 1)),
      static_cast<float>(luaL_checknumber(state, 2)),
  };

  return 0;
}

auto wrap_StartTranslating(lua_State *state) -> int {
  Editor::StartTranslating();

  return 0;
}

auto wrap_StartRotating(lua_State *state) -> int {
  Editor::StartRotating();

  return 0;
}

auto wrap_StartScaling(lua_State *state) -> int {
  Editor::StartScaling();

  return 0;
}

auto wrap_SetTransformAxis(lua_State *state) -> int {
  Editor::SetTransformAxis(TransformAxisEnum.FromLua(state, 1, TransformAxis::None));

  return 0;
}

auto wrap_ApplyTransform(lua_State *state) -> int {
  Editor::FinalizeTransform();

  return 0;
}

auto wrap_CancelTransform(lua_State *state) -> int {
  Editor::CancelTransform();

  return 0;
}

auto wrap_IsTransforming(lua_State *state) -> int {
  lua_pushboolean(state, (int)Editor::MoveInfo.StartedTransforming);

  return 1;
}

auto wrap_DeselectObjects(lua_State *state) -> int {
  Editor::SelectedEntities.clear();

  return 0;
}

auto wrap_SelectObjects(lua_State *state) -> int {
  Editor::SelectedEntities.clear();

  if (lua_type(state, 1) == LUA_TTABLE) {
    for (int i = 0; i < lua_objlen(state, 1); i++) {
      lua_pushinteger(state, i);
      lua_gettable(state, 1);
      Editor::SelectedEntities.emplace_back(*LUA_CK_NULL(::LuaWrap::EntityFromLua(state, -1)));
      lua_pop(state, 1);
    }
  } else {
    Editor::SelectedEntities = {*LUA_CK_NULL(::LuaWrap::EntityFromLua(state, 1))};
  }

  return 0;
}
auto wrap_AddObjectsToSelection(lua_State *state) -> int {
  if (lua_type(state, 1) == LUA_TTABLE) {
    for (int i = 0; i < lua_objlen(state, 1); i++) {
      lua_pushinteger(state, i);
      lua_gettable(state, 1);
      Editor::SelectedEntities.emplace_back(*LUA_CK_NULL(::LuaWrap::EntityFromLua(state, -1)));
      lua_pop(state, 1);
    }
  } else {
    Editor::SelectedEntities.emplace_back(*LUA_CK_NULL(::LuaWrap::EntityFromLua(state, 1)));
  }

  return 0;
}
auto wrap_RemoveObjectFromSelection(lua_State *state) -> int {
  auto entity = *LUA_CK_NULL(::LuaWrap::EntityFromLua(state, 1));

  lua_pushinteger(state, Utils::UnorderedErase(Editor::SelectedEntities, entity));

  return 1;
}

} // namespace Engine::Wrap_Editor