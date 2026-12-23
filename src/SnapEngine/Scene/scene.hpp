#pragma once
#include "Graphics/graphicsContext.hpp"

/*
The Jolt headers don't include Jolt/Jolt.h.
Always include Jolt/Jolt.h before including any other Jolt header.
You can use Jolt/Jolt.h in your precompiled header to speed up compilation.
*/
#include "Jolt/Jolt.h" // IWYU pragma: keep
#include "Jolt/Physics/PhysicsSystem.h"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/type.hpp"
#include "Wrap/wrap.hpp"
#include "physicsSetup.hpp"
#include <flecs.h>
#include <functional>
#include <lua.hpp>
#include <string>
#include <vector>

struct DrawGuiFuncStorage {
  std::function<void(flecs::entity, const std::vector<flecs::entity> &)> func;
  bool defaultOpen;
};

template <typename T> using DrawGuiFunction = std::function<void(T *, flecs::entity, const std::vector<flecs::entity> &)>;

namespace Engine {

static const Type SceneType = Type("Scene");

struct Scene : Object {
  flecs::world world;
  std::vector<flecs::system> preRender;

  std::string name;
  Error lastUpdateResult = Error::Success();
  flecs::entity currentEnvironment;
  std::unordered_map<flecs::id_t, DrawGuiFuncStorage> drawFunctions;

  JPH::PhysicsSystem PhysicsSystem;
  Physics::BPLayerInterfaceImpl PhysicsBroadPhaseLayer;
  Physics::ObjectVsBroadPhaseLayerFilterImpl PhysicsObjectBroadphaseFilter;
  JPH::ObjectLayerPairFilter PhysicsObjectObjectFilter;

  explicit Scene(std::string name);

  static auto GetType() -> const Type * { return &SceneType; }
  auto GetInstanceType() const -> const Type * override { return &SceneType; }

  auto DrawUiElement() const -> Error;
  static auto DrawOpaqueModels(const Graphics::GraphicsContext &context, struct Camera &camera) -> Error;
  static auto DrawTransparentModels(const Graphics::GraphicsContext &context, struct Camera &camera) -> Error;
  auto PrepareDrawLists(const Graphics::GraphicsContext &context, const struct Frustum &frustum, const struct Camera &camera,
                        const std::vector<uint32_t> *drawList) -> Error;
  auto Update(double deltaTime) const -> Error;

  auto UpdateTransforms() const -> void;
  auto UpdateBoundingBoxes() const -> void;

  auto SetEnvironment(flecs::entity environment) -> void;
  auto GetEnvironment() const -> flecs::entity;

  auto RunPreRenderCommands(const Graphics::GraphicsContext &context) -> Error;
  auto RefitAccelerationStructures(const Graphics::GraphicsContext &context) -> Error;

private:
  template <typename T> auto AddGuiMethod(const DrawGuiFunction<T> &drawFunction, bool defaultOpen = false) -> void {
    drawFunctions[world.component<T>().id()] =
        DrawGuiFuncStorage{.func = [drawFunction](flecs::entity entity, const std::vector<flecs::entity> &entityList) -> auto {
                             drawFunction(entity.try_get_mut<T>(), entity, entityList);
                           },
                           .defaultOpen = defaultOpen};
  }

  static auto FinalizePreRenderUploads() -> Error;
  auto UpdateBLASesAndTLASInstances() -> Error;
};

struct LuaScene : Object {
  explicit LuaScene(Ref<Scene> &scene) : scene(scene) {}

  Ref<Scene> scene;

  static auto GetType() -> const Type * { return &SceneType; }
  [[nodiscard]] auto GetInstanceType() const -> const Type * override { return LuaScene::GetType(); }

  static auto LoadBinding(lua_State *state) -> int;
  static auto DrawUiElement(lua_State *state) -> int;
  static auto Update(lua_State *state) -> int;
  static auto UpdateDrawState(lua_State *state) -> int;

  static auto GetName(lua_State *state) -> int;
  static auto SetName(lua_State *state) -> int;

  static auto SetEnvironment(lua_State *state) -> int;
};

extern const ::LuaWrap::LuaClass SceneLuaClass;

} // namespace Engine