#pragma once

#include "Graphics/allocator.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/bufferformat.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/texture.hpp"
#include "Modules/Helpers/units.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <array>
#include <cstdint>
#include <meshoptimizer/demo/clusterlod.h>
#include <meshoptimizer/src/meshoptimizer.h>
#include <utility>
#include <vector>
#include <vulkan/vulkan_core.h>

struct clodGroup;
struct clodCluster;

namespace Engine::Renderer {

const std::vector<Graphics::BufferComponent> ModelTransformBufferComponents = {
    Graphics::BufferComponent{
        .name = "ModelMatrix",
        .format = VK_FORMAT_R32G32B32A32_SFLOAT,
        .rowCount = 4,
    },
    Graphics::BufferComponent{
        .name = "NormalMatrix",
        .format = VK_FORMAT_R32G32B32A32_SFLOAT,
        .rowCount = 4,
    },
};

const std::vector<Graphics::BufferComponent> MeshBufferComponents = {
    Graphics::BufferComponent{
        .name = "Vertices",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "ClusterCullData",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "Clusters",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "ClusterVertices",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "ClusterTriangles",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "Groups",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "ClusterRanges",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "Nodes",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "MaterialIndex",
        .format = VK_FORMAT_R32_UINT,
    },
    Graphics::BufferComponent{
        .name = "TransformIndex",
        .format = VK_FORMAT_R32_UINT,
    },
    Graphics::BufferComponent{
        .name = "RootNodeCount",
        .format = VK_FORMAT_R32_UINT,
    },
    Graphics::BufferComponent{
        .name = "padding",
        .format = VK_FORMAT_R32_UINT,
    },
    Graphics::BufferComponent{
        .name = "RT_Vertices",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "RT_Indices",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "Bounds",
        .format = VK_FORMAT_R32G32B32A32_SFLOAT,
    },
};

struct GPUMesh {
  Math::Uvec2 Vertices{};
  Math::Uvec2 ClusterCullData{};
  Math::Uvec2 Clusters{}; // Parent cluster, bounds, vtx cnt and indices offset
  Math::Uvec2 ClusterVertices{};

  Math::Uvec2 ClusterTriangles{};
  Math::Uvec2 Groups{};        // Group = tree depth + bounds
  Math::Uvec2 ClusterRanges{}; // [Group] = cluster range
  Math::Uvec2 Nodes{};         // Tree nodes

  uint32_t MaterialIndex{};
  uint32_t TransformIndex{};
  uint32_t RootNodeCount{};
  uint32_t padding{};

  Math::Uvec2 RT_Vertices{};
  Math::Uvec2 RT_Indices{};

  Math::Vec4 Bounds; // sphere center + radius
};

struct GPUCluster {
  std::array<float, 3> center;
  int refined;

  float radius;
  float error;

  uint32_t VertexOffset;
  uint32_t VertexCount;

  uint32_t TriangleOffset;
  uint32_t TriangleCount;

  uint32_t padding_0;
  uint32_t padding_1;
};

struct GPUClodGroup {
  // sphere bounds, in mesh coordinate space
  std::array<float, 3> center;
  float radius;

  // combined simplification error, in mesh coordinate space
  float error;

  int depth;

  uint32_t padding_0;
  uint32_t padding_1;
};

struct VertexData {
  float position[3]; // NOLINT
  uint32_t normal;

  float texcoord[2]; // NOLINT
  uint32_t tangent;
  uint32_t color;
};

struct MeshletCullData {
  explicit MeshletCullData(meshopt_Bounds bounds)
      : BoundingSpherePosition(bounds.center[0], bounds.center[1], bounds.center[2]), BoundingSphereRadius(bounds.radius),
        ConePosition(bounds.cone_apex[0], bounds.cone_apex[1], bounds.cone_apex[2]) {
    uint32_t axis_x = static_cast<uint8_t>(bounds.cone_axis_s8[0]);
    uint32_t axis_y = static_cast<uint8_t>(bounds.cone_axis_s8[1]);
    uint32_t axis_z = static_cast<uint8_t>(bounds.cone_axis_s8[2]);
    uint32_t theta = static_cast<uint8_t>(bounds.cone_cutoff_s8);

    ConeData = axis_x | axis_y << 8U | axis_z << 16U | theta << 24U;
  }

  Math::Vec3 BoundingSpherePosition;
  float BoundingSphereRadius{};

  Math::Vec3 ConePosition;
  uint ConeData{};
};

struct MeshLODInfo {
  std::vector<GPUClodGroup> groups;
  std::vector<GPUCluster> clusters;
  std::vector<uint32_t> clusterVertices;
  std::vector<uint32_t> clusterTriangles;
  std::vector<MeshletCullData> culldata;

  std::vector<std::pair<uint32_t, uint32_t>> clusterRanges; // per group: (offset, count) into cluster_data
  std::vector<clodNode> nodes;
};

auto BuildContinuousLods(const std::span<VertexData> &vertices, const std::span<uint32_t> &indices) -> MeshLODInfo;

struct SceneGeometry {
  static constexpr uint32_t MaxDrawsPerPass = 1024UL * 32U; // n opaque front facing, n opaque back facing, n masked none, etc

  enum class RenderError : uint32_t { // NOLINT Flags enum
    None = 0,
    Invalid_Binary_Search_Not_Found = 1,
    Invalid_Binary_Search_Iteration_Limit = 2,
    Invalid_Prefix_Sum = 4,
    Invalid_Item_To_Prefix_Sum = 8,
  };

  struct RenderDebugInfo {
    uint32_t ClusterCount;
    uint32_t ModelCount;
    uint32_t ClustersCulled;
    uint32_t ModelsCulled;

    Math::Uvec3 padding;
    RenderError ErrorCode;

    std::array<uint32_t, 8> DrawVariantCounts;
  };

  struct DrawBuffers {
    std::array<Ref<Graphics::Buffer>, 6> RenderInfo; // 6x draw lists
    Ref<Graphics::Buffer> Counts;                    // 2 + 6 + 6 element count buffer: [node a, node b, 6x render info, 6x cluster count]
    Ref<Graphics::Buffer> NodeInfoA;
    Ref<Graphics::Buffer> NodeInfoB;
    Ref<Graphics::Buffer> DrawCommands;
    Ref<Graphics::Buffer> PrefixSumInfo;
#ifndef NDEBUG
    Ref<Graphics::Buffer> DebugInfo;
    std::vector<Ref<Graphics::BufferReadback>> debugInfoReadbacks;
#endif
  };

  struct MeshDataAllocation {
    Graphics::PoolAllocator Allocator = Graphics::PoolAllocator(Units::Memory::MiBToBytes(32), Units::Memory::KiBToBytes(16), 1);
    Ref<Graphics::Buffer> MeshData;
  };

  std::vector<MeshDataAllocation> MeshDataAllocations;

  auto AllocateMesh(const Graphics::GraphicsContext &context, const std::vector<VertexData> &vertices, Math::Vec4 Bounds, uint32_t materialIndex,
                    uint32_t transformIndex, const MeshLODInfo &lodInfo) -> Result<GPUMesh>;

  auto StartReadback(const Graphics::GraphicsContext &context) -> Error;
  auto Initialize(const Graphics::GraphicsContext &context) -> Error;
  void Deinitialize();

  /*
  opaque prepass: NONE, BACK, FRONT
  masked prepass: NONE, BACK, FRONT
  transparency  : NONE, BACK, FRONT
  */
  DrawBuffers DrawBuffers;
  RenderDebugInfo DebugInfo;
};

} // namespace Engine::Renderer