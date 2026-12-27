#include "geometry.hpp"
#include "Graphics/mesh.hpp"
#include "Modules/object.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Wrap/wrap.hpp"
#include "identifier.hpp"
#include "renderer.hpp"
#include <imgui.h>

namespace Engine {

auto Geometry::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) const -> void {}

auto LuaGeometry::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  auto mesh = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Graphics::Mesh>(state, 3));

  auto &renderer = Renderer::RendererInstance;

  auto entity = scene->world.entity();
  uint32_t transformIndex = LUA_CK_RES(renderer.TransformAllocator.Allocate());
  uint32_t meshIndex = LUA_CK_RES(renderer.MeshAllocator.Allocate());

  entity.set<Geometry>(Geometry{
      .transformIndex = static_cast<uint32_t>(transformIndex / renderer.TransformAllocator.itemSize),
      .meshIndex = static_cast<uint32_t>(meshIndex / renderer.MeshAllocator.itemSize),
  });
  entity.add<Transform>();
  entity.set<DisplayName>({luaL_optstring(state, 2, "Geometry")});

  auto luaGeometry = LuaGeometry::FromEntity(entity);
  ::LuaWrap::PushObject(state, LuaGeometry::GetType(), luaGeometry.get());

  return 1;
}

const ::LuaWrap::LuaComponent GeometryComponent = {{
    {"create", LuaGeometry::Create},
}};

auto Geometry::Destroy() const -> void {
  auto &renderer = Renderer::RendererInstance;

  if (transformIndex != UINT32_MAX) {
    auto err = Renderer::RendererInstance.TransformAllocator.DeAllocate(transformIndex * renderer.TransformAllocator.itemSize);
  }

  if (meshIndex != UINT32_MAX) {
    auto err = Renderer::RendererInstance.MeshAllocator.DeAllocate(meshIndex * renderer.MeshAllocator.itemSize);
  }

  if (blas != nullptr) {
    auto err = Renderer::RendererInstance.GetBLASPool()->DeAllocate(blas->GetPoolAddress());
  }
}
} // namespace Engine