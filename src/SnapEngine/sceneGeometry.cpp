#include "sceneGeometry.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/console.hpp"
#include "Modules/error.hpp"
#include "Modules/filesystem.hpp"
#include "meshoptimizer.h"
#include <array>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <format>
#include <meshoptimizer/demo/clusterlod.h>
#include <span>
#include <sstream>
#include <vector>

namespace Engine::Renderer {

auto Renderer::SceneGeometry::Initialize(const Graphics::GraphicsContext &context) -> Error {
  for (auto &RenderInfo : DrawBuffers.RenderInfo) {
    Graphics::BufferCreationInfo renderInfosInfo = {
        .size = MaxDrawsPerPass * sizeof(uint32_t) * 4,
        .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
        .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
        .stagingBuffer = false,
        .persistentMapping = false,
        .debugName = "Draw lists",
    };

    RenderInfo = CHECK_RES(Graphics::Buffer::Create(context, renderInfosInfo));
  }

  Graphics::BufferCreationInfo nodeInfoInfo = {
      .size = MaxDrawsPerPass * sizeof(uint32_t) * 2,
      .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Lod Node info",
  };

  DrawBuffers.NodeInfoA = CHECK_RES(Graphics::Buffer::Create(context, nodeInfoInfo));
  DrawBuffers.NodeInfoB = CHECK_RES(Graphics::Buffer::Create(context, nodeInfoInfo));

  Graphics::BufferCreationInfo drawCommandInfo = {
      .size = (sizeof(uint32_t) * 4) * 19, // uint32_t * 4: structure size, 9 for final draws, 9 for prefix sums, 1 for lod selection loop
      .usage = (uint32_t)VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Draw commands",
  };

  DrawBuffers.DrawCommands = CHECK_RES(Graphics::Buffer::Create(context, drawCommandInfo));

  Graphics::BufferCreationInfo countInfo = {
      .size = MaxDrawsPerPass * sizeof(uint32_t) * 29,
      .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Count info",
  };

  DrawBuffers.Counts = CHECK_RES(Graphics::Buffer::Create(context, countInfo));

#ifndef NDEBUG
  Graphics::BufferCreationInfo debugInfo = {
      .size = sizeof(RenderDebugInfo),
      .usage = (uint32_t)VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Debug render info",
  };

  DrawBuffers.DebugInfo = CHECK_RES(Graphics::Buffer::Create(context, debugInfo));
#endif

  return {};
}

auto SceneGeometry::Deinitialize() -> void {
  DrawBuffers.Counts.reset();
  DrawBuffers.NodeInfoA.reset();
  DrawBuffers.NodeInfoB.reset();
  DrawBuffers.DrawCommands.reset();
  DrawBuffers.RenderInfo = {};
#ifndef NDEBUG
  DrawBuffers.DebugInfo.reset();
  DrawBuffers.debugInfoReadbacks.clear();
#endif
}

auto BuildContinuousLods(const std::span<VertexData> &vertices, const std::span<uint32_t> &indices) -> MeshLODInfo {
  clodConfig config = {};
  config.max_vertices = 64;
  config.min_triangles = 126 / 3;
  config.max_triangles = 126;

  config.partition_spatial = true;
  config.partition_size = 16;

  config.cluster_spatial = false;
  config.cluster_split_factor = 2.0F;

  config.optimize_clusters = true;
  config.optimize_clusters_level = 1;

  config.simplify_ratio = 0.5F;
  config.simplify_threshold = 0.85F;
  config.simplify_error_merge_previous = 1.F;
  config.simplify_error_factor_sloppy = 2.0F;
  config.simplify_permissive = true;
  config.simplify_fallback_permissive =
      false; // note: by default we run in permissive mode, but it's also possible to disable that and use it only as a fallback
  config.simplify_fallback_sloppy = true;

  // If raytracing: config = clodDefaultConfigRT(config.max_triangles);

  const std::array<float, 1> attribute_weights = {0.5F};

  clodMesh mesh = {};
  mesh.indices = indices.data();
  mesh.index_count = indices.size();
  mesh.vertex_count = vertices.size();
  mesh.vertex_positions = &vertices[0].position[0];
  mesh.vertex_positions_stride = sizeof(VertexData);
  mesh.vertex_attributes = reinterpret_cast<const float *>(&vertices[0].texcoord); // NOLINT ===> TODO: Is this fine?
  mesh.vertex_attributes_stride = sizeof(VertexData);
  mesh.attribute_weights = attribute_weights.data();
  mesh.attribute_count = attribute_weights.size();
  mesh.attribute_protect_mask = (1U << 0U) | (1U << 1U);

  MeshLODInfo output{};
  std::vector<clodGroup> groups;

  clodBuild(config, mesh, [&](clodGroup group, const clodCluster *clusters, size_t cluster_count) -> int32_t {
    assert(cluster_count != 0U);
    assert(output.clusters.size() <= 0xFFFFU);
    assert(cluster_count <= 0xFFFFU);

    output.clusterRanges.emplace_back(output.clusters.size() | (cluster_count << 16U));

    for (size_t i = 0; i < cluster_count; ++i) {
      const clodCluster &cluster = clusters[i]; // NOLINT

      GPUCluster gpuCluster = {
          .center = {cluster.bounds.center[0], cluster.bounds.center[1], cluster.bounds.center[2]},
          .refined = cluster.refined,
          .radius = cluster.bounds.radius,
          .error = cluster.bounds.error,
      };

      std::vector<uint32_t> meshletVertices(64);
      std::vector<uint8_t> meshletTriangleIndices(126UL * 3);

      assert(cluster.index_count % 3 == 0);
      uint32_t unique = meshopt_extractMeshletIndices(meshletVertices.data(), meshletTriangleIndices.data(), cluster.indices, cluster.index_count);
      meshletVertices.resize(unique);

      std::vector<uint32_t> meshletTriangles;
      meshletTriangles.reserve(126UL);

      for (int i = 0; i < cluster.index_count; i += 3) {
        uint32_t idx0 = meshletTriangleIndices[i];     // NOLINT
        uint32_t idx1 = meshletTriangleIndices[i + 1]; // NOLINT
        uint32_t idx2 = meshletTriangleIndices[i + 2]; // NOLINT

        assert(idx0 <= UINT8_MAX && idx1 <= UINT8_MAX && idx2 <= UINT8_MAX);

        meshletTriangles.emplace_back(idx0 | (idx1 << 8U) | (idx2 << 16U));
      }

      output.culldata.emplace_back(meshopt_computeMeshletBounds(meshletVertices.data(), meshletTriangleIndices.data(), cluster.index_count / 3,
                                                                &vertices[0].position[0], vertices.size(), sizeof(VertexData)));

      gpuCluster.VertexCount = unique;
      gpuCluster.VertexOffset = output.clusterVertices.size();

      gpuCluster.TriangleCount = meshletTriangles.size();
      gpuCluster.TriangleOffset = output.clusterTriangles.size();

      output.clusterVertices.append_range(meshletVertices);
      output.clusterTriangles.append_range(meshletTriangles);

      output.clusters.emplace_back(gpuCluster);
    }

    groups.emplace_back(group);

    output.groups.emplace_back(GPUClodGroup{
        .center = {group.simplified.center[0], group.simplified.center[1], group.simplified.center[2]},
        .radius = group.simplified.radius,
        .error = group.simplified.error,
        .depth = group.depth,
    });

    return int32_t(output.groups.size() - 1);
  });

  assert(output.culldata.size() != 0);

  size_t node_width = 8;
  size_t levels = groups.back().depth + 1; // groups are generated in order of increasing depth

  output.nodes.resize(clodBuildHierarchyBound(groups.size(), node_width, levels));
  output.nodes.resize(clodBuildHierarchy(output.nodes.data(), groups.data(), groups.size(), node_width, levels));

  // std::stringstream stream;
  // stream << "digraph FrameGraph {\n";
  // stream << "rankdir=LR;\n";
  // stream << R"(
  //   bgcolor="#1e1e1e";

  //   node [
  //       color="#888888",
  //       fontcolor="white",
  //       style="filled",
  //       fillcolor="#2d2d2d"
  //   ];

  //   edge [
  //       color="#aaaaaa",
  //       fontcolor="white"
  //   ];
  // )";

  // int idx = 0;

  // stream << "\"root\" [label = \"Root node\"]\n";

  // for (int i = 0; i < levels; i++) {
  //   stream << std::format("\"root\" -> \"{}\"\n", i);
  // }

  // for (const auto &node : output.nodes) {
  //   PrintInfo("Node group: {}, depth: {}, child range; [{} - {}]", node.group, node.group == -1 ? -1 : output.groups[node.group].depth, node.child_offset,
  //             node.child_count);
  //   uint32_t clusterCount = 0;
  //   int refined = 0;

  //   if (node.group != -1) {
  //     clusterCount = output.clusterRanges[node.group] >> 16U;
  //     refined = output.clusters[(output.clusterRanges[node.group] & 0xFFFFU)].refined;
  //   }

  //   stream << std::format("\"{}\" [label=\"Node #{} (group: {}, {} clusters, refined: {}, error: {})\"]\n", idx, idx, node.group, clusterCount, refined,
  //                         node.bounds.error);
  //   if (node.group == -1) {
  //     for (int j = 0; j < node.child_count; j++) {
  //       stream << std::format("\"{}\" -> \"{}\"\n", idx, node.child_offset + j);
  //     }
  //   } else {
  //     assert(node.child_count == 0);
  //   }
  //   idx++;
  // }

  // stream << "}\n";

  // static std::atomic<int> count;
  // int treeIdx = count.fetch_add(1);

  // auto err = (Filesystem::WriteFile(std::format("Tree_{}", treeIdx), stream.str()));

  return output;
}

auto SceneGeometry::AllocateMesh(const Graphics::GraphicsContext &context, const std::vector<VertexData> &vertices, Math::Vec4 Bounds, uint32_t materialIndex,
                                 uint32_t transformIndex, std::array<float, 8> lodRanges, const MeshLODInfo &lodInfo) -> Result<GPUMesh> {

  uint32_t spaceRequired = Utils::AlignUp(sizeof(VertexData) * vertices.size(), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(MeshletCullData) * lodInfo.culldata.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(GPUCluster) * lodInfo.clusters.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(uint32_t) * lodInfo.clusterVertices.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(uint32_t) * lodInfo.clusterTriangles.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(GPUClodGroup) * lodInfo.groups.size()), 16);
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(uint32_t) * lodInfo.clusterRanges.size()), 16); // 16-bit offset, 16-bit count
  spaceRequired = Utils::AlignUp(spaceRequired + (sizeof(clodNode) * lodInfo.nodes.size()), 16);

  ERR_ASSERT(vertices.size() != 0);
  ERR_ASSERT(lodInfo.culldata.size() != 0);
  ERR_ASSERT(lodInfo.clusters.size() != 0);
  ERR_ASSERT(lodInfo.clusterVertices.size() != 0);
  ERR_ASSERT(lodInfo.clusterTriangles.size() != 0);
  ERR_ASSERT(lodInfo.groups.size() != 0);
  ERR_ASSERT(lodInfo.clusterRanges.size() != 0);
  ERR_ASSERT(lodInfo.nodes.size() != 0);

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
      .MaterialIndex = materialIndex,
      .TransformIndex = transformIndex,
      .RootNodeCount = static_cast<uint32_t>(lodInfo.groups.back().depth + 1),
      .ClusterCount = static_cast<uint32_t>(lodInfo.clusters.size()),
      .Bounds = Bounds,
      .LODRanges = lodRanges,
  };

  uint32_t size = sizeof(VertexData) * vertices.size();
  memcpy(OpaqueData.data(), vertices.data(), size); // NOLINT
  meshInfo.Vertices = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset, size)));
  uint32_t relativeOffset = Utils::AlignUp(size, 16);

  size = sizeof(MeshletCullData) * lodInfo.culldata.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.culldata.data(), size); // NOLINT
  meshInfo.ClusterCullData = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(GPUCluster) * lodInfo.clusters.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.clusters.data(), size); // NOLINT
  meshInfo.Clusters = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(uint32_t) * lodInfo.clusterVertices.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.clusterVertices.data(), size); // NOLINT
  meshInfo.ClusterVertices = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(uint32_t) * lodInfo.clusterTriangles.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.clusterTriangles.data(), size); // NOLINT
  meshInfo.ClusterTriangles = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(GPUClodGroup) * lodInfo.groups.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.groups.data(), size); // NOLINT
  meshInfo.Groups = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(uint32_t) * lodInfo.clusterRanges.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.clusterRanges.data(), size); // NOLINT
  meshInfo.ClusterRanges = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
  relativeOffset = Utils::AlignUp(relativeOffset + size, 16);

  size = sizeof(clodNode) * lodInfo.nodes.size();
  memcpy(OpaqueData.data() + relativeOffset, lodInfo.nodes.data(), size); // NOLINT
  meshInfo.Nodes = Math::Uvec2(CHECK_RES(buffer->GetAddress(context, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, offset + relativeOffset, size)));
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