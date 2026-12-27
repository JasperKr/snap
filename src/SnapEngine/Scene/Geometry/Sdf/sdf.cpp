#include "sdf.hpp"
#include "Modules/Math/vector.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <imgui.h>
#include <lauxlib.h>

#include <lua.hpp>

namespace Engine {

auto LuaSDF::GetMode(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDF>(state, 1));
  LUA_CK_ERR(LuaSDFMode.ToLua(state, shape->mode));

  return 1;
}

auto LuaSDF::SetMode(lua_State *state) -> int {
  auto *shape = LUA_CK_RES(::LuaWrap::ComponentFromLua<SDF>(state, 1));
  shape->mode = LUA_CK_RES(LuaSDFMode.FromLua(state, 2));

  return 0;
}

// scene:createShape(name, lods)
auto LuaSDF::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  Math::Vec3 size;

  auto shapeEntity = scene->world.entity();

  shapeEntity.set<SDF>(SDF{.mode = LUA_CK_RES(LuaSDFMode.FromLua(state, 3))});
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "SDF")});

  auto luaShape = LuaSDF::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDF::GetType(), luaShape.get());

  return 1;
}

auto SDF::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::BeginCombo("Combine Mode", LuaSDFMode.ToString(mode).c_str())) {
    for (const auto &option : LuaSDFMode.GetOptions()) {
      bool isSelected = option.second == mode;
      if (ImGui::Selectable(option.first.c_str(), isSelected)) {
        mode = option.second;

        if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) {
          for (const auto &other : entityList) {
            other.get_mut<SDF>().mode = option.second;
          }
        }
      }

      if (isSelected) {
        ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }
}

const ::LuaWrap::LuaComponent SDFComponent = {};

} // namespace Engine