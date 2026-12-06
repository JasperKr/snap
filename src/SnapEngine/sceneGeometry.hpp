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
#include <meshoptimizer/src/meshoptimizer.h>
#include <vector>
#include <vulkan/vulkan_core.h>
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
        .name = "CullData",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "Meshlets",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "MeshletVertices",
        .format = VK_FORMAT_R32G32_UINT,
    },
    Graphics::BufferComponent{
        .name = "Bounds",
        .format = VK_FORMAT_R32G32B32A32_SFLOAT,
    },
    Graphics::BufferComponent{
        .name = "MeshletTriangles",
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
        .name = "DrawRanges",
        .format = VK_FORMAT_R32G32_UINT,
        .arraySize = 8,
    },
    Graphics::BufferComponent{
        .name = "LodRanges",
        .format = VK_FORMAT_R32_SFLOAT,
        .arraySize = 8,
    },
};

struct GPUMesh {
  Math::Uvec2 VerticesBuffer{};
  Math::Uvec2 MeshletCullData{};
  Math::Uvec2 Meshlets{};
  Math::Uvec2 MeshletVertices{};

  Math::Vec4 Bounds; // sphere center + radius

  Math::Uvec2 MeshletTriangles{};
  uint32_t MaterialIndex{};
  uint32_t TransformIndex{};

  std::array<Math::Uvec2, 8> LodMeshletRanges{};
  std::array<float, 8> LODRanges{};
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

void BuildContinuousLods(const std::span<VertexData> &vertices, const std::span<uint32_t> &indices);

struct SceneGeometry {
  static constexpr uint32_t MaxDrawsPerPass = 1024UL * 32U; // n opaque front facing, n opaque back facing, n masked none, etc

  enum class RenderError : uint32_t { // NOLINT Flags enum
    None = 0,
    Invalid_Binary_Search_Not_Found = 1,
    Invalid_Binary_Search_Iteration_Limit = 2,
    Invalid_Prefix_Sum = 4,
  };

  struct RenderDebugInfo {
    uint32_t MeshletCount;
    uint32_t ModelCount;
    uint32_t MeshletsCulled;
    uint32_t ModelsCulled;

    Math::Uvec3 padding;
    RenderError ErrorCode;

    std::array<uint32_t, 9> DrawVariantCounts;
  };

  struct DrawBuffers {
    std::array<Ref<Graphics::Buffer>, 9> DrawLists; // 9x draw lists
    Ref<Graphics::Buffer> DrawIndices;              // 9 element uint buffer
    Ref<Graphics::Buffer> MeshletCount;             // 9 element uint buffer
    Ref<Graphics::Buffer> DrawCommands;             // 9x element command buffer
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

  auto AllocateMesh(const Graphics::GraphicsContext &context, const std::vector<VertexData> &vertices, const std::vector<meshopt_Meshlet> &meshlets,
                    const std::vector<MeshletCullData> &meshletCullData, const std::vector<uint32_t> &meshletVertices, const std::vector<uint32_t> &triangles,
                    Math::Vec4 Bounds, uint32_t materialIndex, uint32_t transformIndex, std::array<Math::Uvec2, 8> lodMeshletRanges,
                    std::array<float, 8> lodRanges) -> Result<GPUMesh>;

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