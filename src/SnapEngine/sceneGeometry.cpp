#include "sceneGeometry.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "meshoptimizer.h"
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#define CLUSTERLOD_IMPLEMENTATION
#include "meshoptimizer/demo/clusterlod.h"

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
#ifndef NDEBUG
  DrawBuffers.DebugInfo.reset();
#endif
  DrawBuffers.debugInfoReadbacks.clear();
}

void BuildContinuousLods(const std::span<VertexData> &vertices, const std::span<uint32_t> &indices) {
  clodConfig config = clodDefaultConfig(/*max_triangles=*/126);

  // If raytracing: config = clodDefaultConfigRT(config.max_triangles);

  const std::array<float, 1> attribute_weights = {0.5F};

  clodMesh mesh = {};
  mesh.indices = indices.data();
  mesh.index_count = indices.size();
  mesh.vertex_count = vertices.size();
  mesh.vertex_positions = &vertices[0].position[0];
  mesh.vertex_positions_stride = sizeof(VertexData);
  mesh.vertex_attributes = reinterpret_cast<const float *>(&vertices[0].normal); // NOLINT ===> TODO: Is this fine?
  mesh.vertex_attributes_stride = sizeof(VertexData);
  mesh.attribute_weights = attribute_weights.data();
  mesh.attribute_count = attribute_weights.size();
  mesh.attribute_protect_mask = (1U << 1U) | (1U << 2U);

  std::vector<clodGroup> groups;

  std::vector<std::pair<uint32_t, uint32_t>> group_clusters; // per group: (offset, count) into cluster_data
  std::vector<std::pair<int32_t, uint32_t>> cluster_data;    // per cluster: (clodCluster::refined, triangle count)

  clodBuild(config, mesh, [&](clodGroup group, const clodCluster *clusters, size_t cluster_count) -> int32_t {
    group_clusters.emplace_back(uint32_t(cluster_data.size()), uint32_t(cluster_count));

    for (size_t i = 0; i < cluster_count; ++i) {
      const clodCluster &cluster = clusters[i]; // NOLINT

      cluster_data.emplace_back(cluster.refined, uint32_t(cluster.index_count / 3));
    }

    groups.emplace_back(group);
    return int32_t(groups.size() - 1);
  });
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

auto SceneGeometry::StartReadback(const Graphics::GraphicsContext &context) -> Error {
  auto readback = CHECK_RES(DrawBuffers.DebugInfo->Readback(context, 0, sizeof(SceneGeometry::RenderDebugInfo)));
  DrawBuffers.debugInfoReadbacks.emplace_back(readback);

  CHECK_ERR(DrawBuffers.DebugInfo->Clear(context, 0, 0, sizeof(SceneGeometry::RenderDebugInfo)));

  Utils::UnorderedErase(DrawBuffers.debugInfoReadbacks, [&](const Ref<Graphics::BufferReadback> &readback) -> bool {
    std::lock_guard<std::mutex> lock(readback->mutex);

    if (readback->completed) {
      DebugInfo = *reinterpret_cast<SceneGeometry::RenderDebugInfo *>(readback->data->GetData()); // NOLINT
    }

    return readback->completed;
  });

  return {};
}

} // namespace Engine::Renderer