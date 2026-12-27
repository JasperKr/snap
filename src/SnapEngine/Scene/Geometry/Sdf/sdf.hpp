#pragma once

#include "Modules/object.hpp"
#include "Wrap/Helpers/lua_enum.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <cstdint>
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>

namespace Engine {

enum class SDFMode : uint8_t {
  None,

  Min,
  Max,
  Sub,
};

static const ::LuaWrap::LuaEnum<SDFMode> LuaSDFMode{
    "SDFMode",
    {
        {"min", SDFMode::Min},
        {"max", SDFMode::Max},
        {"sub", SDFMode::Sub},
    },
};

struct SDF {
  SDFMode mode = SDFMode::None;
  uint32_t function = UINT32_MAX;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;
};

static const Type SDFType = Type("SDF");

struct LuaSDF : LuaWrap::LuaECSObject {
  explicit LuaSDF(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto GetType() -> const Type * { return &SDFType; }
  auto GetInstanceType() const -> const Type * override { return &SDFType; }

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaSDF> { return Ref<LuaSDF>::Make(entity); }

  static auto GetMode(lua_State *state) -> int;
  static auto SetMode(lua_State *state) -> int;

  static auto Create(lua_State *state) -> int;
};

extern const ::LuaWrap::LuaComponent SDFComponent;

}; // namespace Engine