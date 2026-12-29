#include "sdfVisualiser.hpp"
#include "Graphics/graphics.hpp"
#include "Modules/Math/matrix.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/console.hpp"
#include "Modules/error.hpp"
#include "Scene/Geometry/Sdf/sdf.hpp"
#include "Scene/Geometry/Sdf/sdfBox.hpp"
#include "Scene/Geometry/Sdf/sdfCapsule.hpp"
#include "Scene/Geometry/Sdf/sdfCone.hpp"
#include "Scene/Geometry/Sdf/sdfCylinder.hpp"
#include "Scene/Geometry/Sdf/sdfSphere.hpp"
#include "Scene/Geometry/boundingBox.hpp"
#include "Scene/Geometry/bounds.hpp"
#include "Scene/Geometry/geometry.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/wrap.hpp"
#include "dualContouring.hpp"
#include "flecs/addons/cpp/entity.hpp"
#include "material.hpp"
#include "renderer.hpp"
#include "sceneGeometry.hpp"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <imgui.h>
#include <lauxlib.h>
#include <lua.hpp>
#include <public/tracy/Tracy.hpp>
#include <variant>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Engine {

struct SDFEntry {
  Math::Matrix4x4 modelMatrix;
  SDFMode mode = SDFMode::Min;
  std::variant<SDFBox, SDFSphere, SDFCylinder, SDFCapsule, SDFCone> sdf;
  [[nodiscard]] auto Evaluate(const Math::Vec3 &position) const -> float {
    return std::visit([&position](const auto &current) -> float { return current.Evaluate(position); }, sdf);
  }
};

auto PackToSigned10Bit(float value) -> uint32_t {
  value = std::max(std::min(value, 1.0F), -1.0F);
  value = (value * 0.5F) + 0.5F;                                     // Map from [-1,1] to [0,1] NOLINT
  auto intValue = static_cast<int32_t>(std::round(value * 1023.0F)); // NOLINT
  return static_cast<uint32_t>(intValue) & 0x3FF;                    // NOLINT
}

auto SDFVisualiser::GenerateMesh(flecs::entity entity) -> Error {
  ZoneScoped;

  std::vector<SDFEntry> entries;
  entries.reserve(entity.world().count<SDF>());

  BoundingBox checkBounds = entity.get<WorldBounds>().BoxBounds;
  Matrix4x4 worldMatrix = entity.get<Transform>().GetWorldMatrix().InverseTranspose();

  entity.world().each([&](flecs::entity entity, const SDF &sdf, const Transform &transform, const LocalBounds &bounds) -> void {
    ZoneScopedN("Create entries");

    if (!bounds.BoxBounds.CheckIntersection(checkBounds)) {
      return;
    }

    if (entity.has<SDFBox>()) {
      entries.push_back({.modelMatrix = transform.GetWorldMatrix().InverseTranspose(), .mode = sdf.mode, .sdf = entity.get<SDFBox>()});
    } else if (entity.has<SDFSphere>()) {
      entries.push_back({.modelMatrix = transform.GetWorldMatrix().InverseTranspose(), .mode = sdf.mode, .sdf = entity.get<SDFSphere>()});
    } else if (entity.has<SDFCylinder>()) {
      entries.push_back({.modelMatrix = transform.GetWorldMatrix().InverseTranspose(), .mode = sdf.mode, .sdf = entity.get<SDFCylinder>()});
    } else if (entity.has<SDFCapsule>()) {
      entries.push_back({.modelMatrix = transform.GetWorldMatrix().InverseTranspose(), .mode = sdf.mode, .sdf = entity.get<SDFCapsule>()});
    } else if (entity.has<SDFCone>()) {
      entries.push_back({.modelMatrix = transform.GetWorldMatrix().InverseTranspose(), .mode = sdf.mode, .sdf = entity.get<SDFCone>()});
    }
  });

  if (entries.empty()) {
    return Error::Create("No SDF's");
  }

  if (Resolution.x <= 0 || Resolution.y <= 0 || Resolution.z <= 0) {
    return Error::Create("Invalid resolution.");
  }

  auto sample = [&](const Math::Vec3 &position) -> float {
    Math::Vec3 localPosition = Math::Vec3(entries.at(0).modelMatrix * Math::Vec4(position, 1.0F));
    float distance = entries.at(0).Evaluate(localPosition);

    for (int i = 1; i < entries.size(); i++) {
      const auto &entry = entries.at(i);
      Math::Vec3 localPosition = Math::Vec3(entry.modelMatrix * Math::Vec4(position, 1.0F));
      float thisDistance = entry.Evaluate(localPosition);

      switch (entry.mode) {
      case SDFMode::Min:
        distance = std::min(distance, thisDistance);
        break;
      case SDFMode::Max:
        distance = std::max(distance, thisDistance);
        break;
      case SDFMode::Sub:
        distance = std::max(distance, -thisDistance);
        break;
      case SDFMode::None:
        break;
      }
    }

    return distance;
  };

  auto mesh = DualContouring::isosurface(sample, IsoLevel, {checkBounds.Min, checkBounds.Max}, Math::Uvec3(Resolution));

  if (entity.has<Geometry>()) {
    entity.get<Geometry>().Destroy();
    entity.remove<Geometry>();
  }

  if (!entity.has<Renderer::Material>()) {
    entity.add<Renderer::Material>();
  }

  if (mesh.indices.empty() || mesh.points.empty()) {
    return Error::Create("No triangle data");
  }

  std::vector<Renderer::VertexData> vertices;
  vertices.reserve(mesh.points.size());

  {
    ZoneScopedN("Vertex conversion + Normals");

    for (const auto &vertex : mesh.points) {
      float right = sample(vertex + Vec3{0.001F, 0.0F, 0.0F}) - sample(vertex - Vec3{0.001F, 0.0F, 0.0F});
      float upward = sample(vertex + Vec3{0.0F, 0.001F, 0.0F}) - sample(vertex - Vec3{0.0F, 0.001F, 0.0F});
      float forward = sample(vertex + Vec3{0.0F, 0.0F, 0.001F}) - sample(vertex - Vec3{0.0F, 0.0F, 0.001F});

      Vec3 normal = Vec3{right, upward, forward}.Normalize();
      Vec3 tangent = normal.GetTangent();

      vertices.emplace_back(Renderer::VertexData{
          .position = {vertex.x, vertex.y, vertex.z},
          .normal = (PackToSigned10Bit(normal.x)) | (PackToSigned10Bit(normal.y) << 10U) | (PackToSigned10Bit(normal.z) << 20U),
          .texcoord = {0U, 0U},
          .tangent = (PackToSigned10Bit(tangent.x)) | (PackToSigned10Bit(tangent.y) << 10U) | (PackToSigned10Bit(tangent.z) << 20U),
          .color = 0xFFFFFFFFU,
      });
    }
  }

  const auto &context = *Graphics::GetCurrentGraphicsContext();

  uint32_t transformIndex =
      CHECK_RES(Engine::Renderer::RendererInstance.TransformAllocator.Allocate()) / Engine::Renderer::RendererInstance.TransformAllocator.itemSize;
  uint32_t meshIndex = CHECK_RES(Engine::Renderer::RendererInstance.MeshAllocator.Allocate()) / Engine::Renderer::RendererInstance.MeshAllocator.itemSize;

  const auto &localBounds = entity.get<LocalBounds>();

  auto lodInfo = Engine::Renderer::BuildContinuousLods(vertices, mesh.indices);

  auto meshInfo = CHECK_RES(Engine::Renderer::RendererInstance.Geometry.AllocateMesh(
      context, vertices, Math::Vec4(localBounds.SphereBounds.Center, localBounds.SphereBounds.Radius), 0, transformIndex, lodInfo));

  auto vboCreateInfo = Graphics::BufferCreationInfo{
      .size = sizeof(Renderer::VertexData) * vertices.size(),
      .usage = (uint)VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
               VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = true,
      .persistentMapping = false,
      .debugName = "Temporary mesh vertices",
      .initialData = std::span<uint8_t>(reinterpret_cast<uint8_t *>(vertices.data()), vertices.size() * sizeof(Renderer::VertexData)), // NOLINT
  };

  auto iboCreateInfo = Graphics::BufferCreationInfo{
      .size = sizeof(uint32_t) * mesh.indices.size(),
      .usage = (uint)VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR |
               VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = true,
      .persistentMapping = false,
      .debugName = "Temporary mesh indices",
      .initialData = std::span<uint8_t>(reinterpret_cast<uint8_t *>(mesh.indices.data()), mesh.indices.size() * sizeof(uint32_t)), // NOLINT
  };

  auto temporaryVertexBuffer = CHECK_RES(Graphics::Buffer::Create(context, vboCreateInfo));
  auto temporaryIndexBuffer = CHECK_RES(Graphics::Buffer::Create(context, iboCreateInfo));

  auto blas = CHECK_RES(Graphics::BLAS::Create(context, Engine::Renderer::RendererInstance.GetBLASPool(), temporaryVertexBuffer, temporaryIndexBuffer,
                                               vertices.size(), mesh.indices.size(), sizeof(Renderer::VertexData)));

  entity.set<Engine::Geometry>({
      .transformIndex = transformIndex,
      .meshIndex = meshIndex,
      .blas = blas,
      .lodBvhDepth = static_cast<uint32_t>(lodInfo.groups.back().depth),
      .meshInfo = meshInfo,
  });

  return {};
}

auto LuaSDFVisualiser::GenerateMesh(lua_State *state) -> int { return 0; }

auto LuaSDFVisualiser::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));

  auto shapeEntity = scene->world.entity();

  shapeEntity.add<SDFVisualiser>();
  shapeEntity.add<Transform>();
  shapeEntity.add<LocalBounds>();
  shapeEntity.add<WorldBounds>();
  shapeEntity.add<Userdata>();
  shapeEntity.set<DisplayName>({luaL_optstring(state, 2, "SDF Visualiser")});
  shapeEntity.get<SDFVisualiser>().UpdateBounds(shapeEntity);

  auto luaShape = LuaSDFVisualiser::FromEntity(shapeEntity);
  ::LuaWrap::PushObject(state, LuaSDFVisualiser::GetType(), luaShape.get());

  return 1;
}

auto SDFVisualiser::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  if (ImGui::DragFloat3("Size", Size.Ptr(), 0.1F)) {
    UpdateBounds(entity);

    for (const auto &other : entityList) {
      other.get_mut<SDFVisualiser>().Size = Size;
      other.get<SDFVisualiser>().UpdateBounds(other);
    }
  }

  if (ImGui::DragInt3("Resolution", Resolution.Ptr(), 1)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFVisualiser>().Resolution = Resolution;
    }
  }

  if (ImGui::DragFloat("Iso Level", &IsoLevel, 0.1F)) {
    for (const auto &other : entityList) {
      other.get_mut<SDFVisualiser>().IsoLevel = IsoLevel;
    }
  }

  if (ImGui::Button("Build mesh")) {
    auto err = GenerateMesh(entity);
    if (err.IsError()) {
      PrintError("{}", err.ToString());
    }
  }
}

auto SDFVisualiser::UpdateBounds(flecs::entity entity) const -> void {
  auto &bounds = entity.get_mut<LocalBounds>();
  bounds.BoxBounds = {
      .Min = -Size,
      .Max = Size,
  };

  bounds.SphereBounds = {
      .Center = {},
      .Radius = Size.Length(),
  };
}
} // namespace Engine