#pragma once

#include "Modules/Math/vector.hpp"
#include "Modules/object.hpp"
#include "Scene/Geometry/Sdf/SDFFunctions.hpp"
#include "Scene/Geometry/Sdf/sdf.hpp"
#include "Scene/displayName.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>

namespace Engine {

struct SDFBox {
  Math::Vec3 size;

  [[nodiscard]] auto Evaluate(Math::Vec3 localPosition) const -> float { return Surfaces::Box(localPosition, size); }

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

static const Type sdfBoxType = Type("SDFBox");

struct LuaSDFBox : LuaWrap::LuaECSObject {
  explicit LuaSDFBox(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &sdfBoxType; }
  auto GetInstanceType() const -> const Type * override { return &sdfBoxType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDFBox> { return Ref<LuaSDFBox>::Make(entity); }

  static auto GetSize(lua_State *state) -> int;
  static auto SetSize(lua_State *state) -> int;

  static auto Create(lua_State *state) -> int;
};

inline auto GetSDFBoxClass() -> ::LuaWrap::LuaClass {
  return {.Name = "SDFBox",
          .Type = LuaSDFBox::GetType(),
          .Methods =
              {
                  {"getSize", LuaSDFBox::GetSize},
                  {"setSize", LuaSDFBox::SetSize},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
              TransformComponent,
              SDFComponent,
          }};
}

}; // namespace Engine