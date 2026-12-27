#pragma once

#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Scene/displayName.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>

namespace Engine {

struct SDFVisualiser {
  Math::Ivec3 Resolution{100};
  Math::Vec3 Size{10};
  float IsoLevel = 0.0;

  auto GenerateMesh(flecs::entity entity) -> Error;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;

  auto UpdateBounds(flecs::entity entity) const -> void;
};

static const Type sdfVisualiserType = Type("SDFVisualiser");

struct LuaSDFVisualiser : LuaWrap::LuaECSObject {
  explicit LuaSDFVisualiser(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &sdfVisualiserType; }
  auto GetInstanceType() const -> const Type * override { return &sdfVisualiserType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDFVisualiser> { return Ref<LuaSDFVisualiser>::Make(entity); }
  static auto GenerateMesh(lua_State *state) -> int;
  static auto Create(lua_State *state) -> int;
};

inline auto GetSDFVisualiserClass() -> ::LuaWrap::LuaClass {
  return {.Name = "SDFVisualiser",
          .Type = LuaSDFVisualiser::GetType(),
          .Methods =
              {
                  {"generateMesh", LuaSDFVisualiser::GenerateMesh},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
              TransformComponent,
          }};
}

}; // namespace Engine