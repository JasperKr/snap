#pragma once

#include "Graphics/bvh.hpp"
#include "Modules/object.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include "sceneGeometry.hpp"
#include <cstdint>
#include <flecs.h>
#include <lua.hpp>
namespace Engine {

static const Type geometryType = Type("Geometry");

struct Geometry { // NOLINT
  uint32_t tlasIndex = 0;
  bool hasTlasIndex = false;

  uint32_t transformIndex = UINT32_MAX;
  uint32_t meshIndex = UINT32_MAX;
  Ref<Graphics::BLAS> blas;
  uint32_t lodBvhDepth = 0;

  Renderer::GPUMesh meshInfo;

  // No clue how to map vertex id -> mesh id currently

  auto Destroy() const -> void;

  bool dirty = true;

  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void;
};

struct LuaGeometry : LuaWrap::LuaECSObject {
  explicit LuaGeometry(const flecs::entity &entity) : LuaECSObject(entity) {}

  static auto FromEntity(const flecs::entity &entity) -> Ref<LuaGeometry> { return Ref<LuaGeometry>::Make(entity); }

  static auto GetType() -> const Type * { return &geometryType; }
  auto GetInstanceType() const -> const Type * override { return &geometryType; }

  static auto Create(lua_State *state) -> int;
};

extern const ::LuaWrap::LuaComponent GeometryComponent;

} // namespace Engine