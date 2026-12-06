#include "sceneGeometry.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "meshoptimizer.h"
#include <array>
#include <cstdint>
#include <vector>

namespace Engine::Renderer {

auto Renderer::SceneGeometry::Initialize(const Graphics::GraphicsContext &context) -> Error {
  for (auto &DrawList : DrawBuffers.DrawLists) {
    Graphics::BufferCreationInfo drawListsInfo = {
        .size = MaxDrawsPerPass * sizeof(uint32_t) * 16,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        .stagingBuffer = false,
        .persistentMapping = false,
        .debugName = "Draw lists",
    };

    DrawList = CHECK_RES(Graphics::Buffer::Create(context, drawListsInfo));
  }

  Graphics::BufferCreationInfo drawCommandInfo = {
      .size = (sizeof(uint32_t) * 4) * 9 * 2, // uint32_t * 4: structure size, * 9: draw variants, * 2: draws & prefix sums
      .usage = (uint32_t)VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Draw commands",
  };

  DrawBuffers.DrawCommands = CHECK_RES(Graphics::Buffer::Create(context, drawCommandInfo));

#ifndef NDEBUG
  Graphics::BufferCreationInfo debugInfo = {
      .size = sizeof(RenderDebugInfo),
      .usage = (uint32_t)VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Debug render info",
  };

  DrawBuffers.DebugInfo = CHECK_RES(Graphics::Buffer::Create(context, debugInfo));
#endif

  Graphics::BufferCreationInfo drawCountsInfo = {
      .size = sizeof(uint32_t) * 9,
      .usage = (uint32_t)VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_2_TRANSFER_DST_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Draw command counts",
  };

  DrawBuffers.DrawIndices = CHECK_RES(Graphics::Buffer::Create(context, drawCountsInfo));

  Graphics::BufferCreationInfo meshletCountInfo = {
      .size = sizeof(uint32_t) * 9,
      .usage = (uint32_t)VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_2_TRANSFER_DST_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Meshlet counts",
  };

  DrawBuffers.MeshletCount = CHECK_RES(Graphics::Buffer::Create(context, meshletCountInfo));

  return {};
}

auto SceneGeometry::Deinitialize() -> void {
  DrawBuffers.DrawCommands.reset();
  DrawBuffers.DrawIndices.reset();
  DrawBuffers.MeshletCount.reset();
  DrawBuffers.DrawLists = {};
}

auto SceneGeometry::AllocateMesh(const Graphics::GraphicsContext &context, const std::vector<VertexData> &vertices,
                                 const std::vector<meshopt_Meshlet> &meshlets, const std::vector<MeshletCullData> &meshletCullData,
                                 const std::vector<uint32_t> &meshletVertices, const std::vector<uint32_t> &triangles, Math::Vec4 Bounds,
                                 uint32_t materialIndex, uint32_t transformIndex, std::array<Math::Uvec2, 8> lodMeshletRanges, std::array<float, 8> lodRanges)
    -> Result<GPUMesh> {
  uint32_t spaceRequired = Utils::AlignUp(sizeof(VertexData) * vertices.size(), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(meshopt_Meshlet) * meshlets.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(MeshletCullData) * meshletCullData.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(uint32_t) * meshletVertices.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(uint32_t) * triangles.size()), 16);

  uint32_t offset{};
  bool found = false;
  Ref<Graphics::Buffer> buffer;

  for (auto &allocation : MeshDataAllocations) {
    if (allocation.Allocator.HasSpaceFor(spaceRequired)) {
      offset = CHECK_RES(allocation.Allocator.Allocate(spaceRequired));
      buffer = allocation.MeshData;
      found = true;
      break;
    }
  }

  if (!found) {
    auto &allocation = MeshDataAllocations.emplace_back();
    if (!allocation.Allocator.HasSpaceFor(spaceRequired)) {
      return Error::Create("Mesh is too large to fit in any block");
    }

    auto createInfo = Graphics::BufferCreationInfo{
        .size = allocation.Allocator.backingAllocationSize,
        .usage = VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_2_TRANSFER_DST_BIT,
        .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        .stagingBuffer = false,
        .persistentMapping = false,
        .debugName = "Mesh Data",
    };

    allocation.MeshData = CHECK_RES(Graphics::Buffer::Create(context, createInfo));
    buffer = allocation.MeshData;

    offset = CHECK_RES(allocation.Allocator.Allocate(spaceRequired));
    found = true;
  }

  if (!found) {
    return Error::Create("Unable to allocate memory");
  }

  std::vector<uint8_t> OpaqueData(spaceRequired);
  GPUMesh meshInfo{
      .Bounds = Bounds,
      .MaterialIndex = materialIndex,
      .TransformIndex = transformIndex,
      .LodMeshletRanges = lodMeshletRanges,
      .LODRanges = lodRanges,
  };

  uint32_t size = sizeof(VertexData) * vertices.size();
  memcpy(OpaqueData.data(), vertices.data(), size); // NOLINT
  meshInfo.VerticesBuffer = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset, size)));
  uint32_t relativeOffset = Utils::AlignUp(size, 16);

  size = sizeof(meshopt_Meshlet) * meshlets.size();
  memcpy(OpaqueData.data() + relativeOffset, meshlets.data(), size); // NOLINT
  meshInfo.Meshlets = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(MeshletCullData) * meshletCullData.size();
  memcpy(OpaqueData.data() + relativeOffset, meshletCullData.data(), size); // NOLINT
  meshInfo.MeshletCullData = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(uint32_t) * meshletVertices.size();
  memcpy(OpaqueData.data() + relativeOffset, meshletVertices.data(), size); // NOLINT
  meshInfo.MeshletVertices = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(uint32_t) * triangles.size();
  memcpy(OpaqueData.data() + relativeOffset, triangles.data(), size); // NOLINT
  meshInfo.MeshletTriangles = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  CHECK_ERR(buffer->SetData(context, OpaqueData, offset));

  return meshInfo;
}

} // namespace Engine::Renderer