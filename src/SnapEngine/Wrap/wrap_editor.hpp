#pragma once

#include "Editor/editor.hpp"
#include "Wrap/Helpers/lua_enum.hpp"
#include "Wrap/wrap.hpp"
#include "lua.hpp"
#include <lua.h>
#include <vector>

namespace Engine::Wrap_Editor {

auto wrap_Initialize(lua_State *state) -> int;

auto wrap_PickObject(lua_State *state) -> int;
auto wrap_DeselectObjects(lua_State *state) -> int;
auto wrap_SelectObjects(lua_State *state) -> int;
auto wrap_AddObjectsToSelection(lua_State *state) -> int;
auto wrap_RemoveObjectFromSelection(lua_State *state) -> int;

auto wrap_SetCamera(lua_State *state) -> int;
auto wrap_OverlaySelectedObjectsOutline(lua_State *state) -> int;
auto wrap_SetRelativeMousePosition(lua_State *state) -> int;

auto wrap_StartTranslating(lua_State *state) -> int;
auto wrap_StartRotating(lua_State *state) -> int;
auto wrap_StartScaling(lua_State *state) -> int;
auto wrap_SetTransformAxis(lua_State *state) -> int;
auto wrap_ApplyTransform(lua_State *state) -> int;
auto wrap_CancelTransform(lua_State *state) -> int;
auto wrap_IsTransforming(lua_State *state) -> int;

static const std::vector<luaL_Reg> EditorLib = {
    {"initialize", wrap_Initialize},
    {"pickObject", wrap_PickObject},
    {"deselectObjects", wrap_DeselectObjects},
    {"selectObjects", wrap_SelectObjects},
    {"addObjectsToSelection", wrap_AddObjectsToSelection},
    {"removeObjectFromSelection", wrap_RemoveObjectFromSelection},
    {"setCamera", wrap_SetCamera},
    {"overlaySelectedObjectsOutline", wrap_OverlaySelectedObjectsOutline},
    {"setRelativeMousePosition", wrap_SetRelativeMousePosition},
    {"startTranslating", wrap_StartTranslating},
    {"startRotating", wrap_StartRotating},
    {"startScaling", wrap_StartScaling},
    {"setTransformAxis", wrap_SetTransformAxis},
    {"applyTransform", wrap_ApplyTransform},
    {"cancelTransform", wrap_CancelTransform},
    {"isTransforming", wrap_IsTransforming},
};

static const ::LuaWrap::LuaEnum<TransformAxis> TransformAxisEnum{"TransformAxis",
                                                                 {
                                                                     {"none", TransformAxis::None}, // none
                                                                     {"x", TransformAxis::X},       // x | yz plane
                                                                     {"y", TransformAxis::Y},       // y | xz plane
                                                                     {"z", TransformAxis::Z},       // z | xy plane
                                                                     {"yz", TransformAxis::YZ},     // x | yz plane
                                                                     {"xz", TransformAxis::XZ},     // y | xz plane
                                                                     {"xy", TransformAxis::XY},     // z | xy plane
                                                                     {"xyz", TransformAxis::XYZ},   // free
                                                                 }};

static const std::vector<lua_CFunction> childrenInitFunctions{};

extern "C" inline auto luaopen_editor(lua_State *state) -> int {
  auto module = ::LuaWrap::LuaModule{
      .Name = "editor",
      .Functions = EditorLib, // NOLINT
      .ChildrenInitFunctions = childrenInitFunctions,
  };

  RegisterLuaModule(state, module);
  return 1;
}

} // namespace Engine::Wrap_Editor
