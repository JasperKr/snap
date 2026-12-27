#pragma once

#include "Graphics/allocations.hpp"
#include "Graphics/allocator.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/resource.hpp"
#include "Graphics/semaphoreManager.hpp"
#include "Modules/Helpers/units.hpp"
#include "Modules/Math/matrix.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#include <vulkan/vulkan_core.h>
namespace Graphics {

struct CompactionEvent {
  VkDeviceSize compactedSize;
  struct BLAS *blas;
};

struct BLASPool {
private:
  struct Entry {
    Ref<Buffer> buffer;
    VkDeviceAddress deviceAddress;
    PoolAllocator allocator;

    auto operator==(const Entry &other) const -> bool { return other.buffer->handle == buffer->handle; }
  };

  std::vector<Entry> entries;

public:
  struct AllocationInfo {
    VkDeviceAddress deviceAddress;
    VkDeviceSize offset;
    Ref<Buffer> buffer;
  };

  auto Allocate(const GraphicsContext &context, VkDeviceSize size) -> Result<AllocationInfo>;
  auto DeAllocate(VkDeviceSize address) -> Error;
  auto DeInitialize() -> void;
  auto Initialize() -> void;

private:
  static constexpr VkDeviceSize EntrySize = Units::Memory::MiBToBytes(64);
  static constexpr VkDeviceSize AllocationAlignment = 256; // Bytes
  static constexpr VkDeviceSize ChunkSize = EntrySize / 256;

  auto CreateEntry(const GraphicsContext &context) -> Error;
  bool isInitialized = false;
};

struct BVHManager {
public:
  static const size_t InitialScratchBufferSize = 1UL * 1024 * 1024;
  static std::mutex CompactionMutex;
  static std::mutex ScratchBufferMutex;

  auto GetBVHScratchBuffer(const GraphicsContext &context, VkDeviceSize minimumSize) -> Result<Ref<Buffer>>;

  auto Initialize(const GraphicsContext &context) -> Error;
  auto DeInitialize() -> void;
  auto Update(const GraphicsContext &context) -> Error;

  [[nodiscard]] auto GetCompactionEvents() -> std::vector<CompactionEvent> & { return CompactionEvents; }

  auto AddCompactionEvent(const CompactionEvent &event) -> void {
    std::lock_guard<std::mutex> lock(CompactionMutex);

    CompactionEvents.emplace_back(event);
  }

private:
  Ref<Buffer> BvhScratchBuffer;

  std::vector<CompactionEvent> CompactionEvents;
};

extern BVHManager BVHManagerInstance; // NOLINT

auto InitializeBVHModule(const struct GraphicsContext &context) -> Error;
auto DeInitializeBVHModule() -> void;

static const Type LuaBLASType = Type("BottomLevelAccelerationStructure");
static const Type LuaTLASType = Type("TopLevelAccelerationStructure");
static constexpr size_t InitialTLASInstanceBufferCapacity = 1024UL; // 1k instances

// Bottom-Level Acceleration Structure.
struct BLAS : Object, Identifiable {
  BLAS() = default;

  BLAS(const BLAS &) = delete;
  BLAS(BLAS &&) = delete;
  auto operator=(const BLAS &) -> BLAS & = delete;
  auto operator=(BLAS &&) -> BLAS & = delete;

  ~BLAS() override {
    ScheduleDestruction<VkAccelerationStructureKHR>(
        [](const GraphicsContext &context, VkAccelerationStructureKHR accelerationStructure) -> auto {
          vkDestroyAccelerationStructureKHR(context.device, accelerationStructure, GetAllocationCallbacks());
        },
        SemaphoreManager::GetSemaphoreValue(), accelerationStructure);

    assert(pool != nullptr);

    // auto result = pool->DeAllocate(poolAddress);
  }

  static auto Create(const GraphicsContext &context, BLASPool *pool, const Ref<Graphics::Buffer> &vertices, const Ref<Graphics::Buffer> &indices,
                     uint32_t vertexCount, uint32_t indexCount, uint32_t stride) -> Result<Ref<BLAS>>;

  static auto Create(const GraphicsContext &context, BLASPool *pool, const Ref<Buffer> &aabbs, uint32_t count) -> Result<Ref<BLAS>>;

  static auto GetType() -> Type const * { return &LuaBLASType; }
  auto GetInstanceType() const -> Type const * override { return BLAS::GetType(); }

  [[nodiscard]] auto GetDeviceAddress() const -> VkDeviceAddress;

  auto Rebuild(const GraphicsContext &context) -> Error;
  auto Refit(const GraphicsContext &context) -> Error;
  auto Compact(const GraphicsContext &context) -> Error;
  auto GetPoolAddress() const -> VkDeviceSize;

  // DO NOT USE. INTERNAL
  auto FinalizeCompaction(const GraphicsContext &context, VkDeviceSize compactedSize) -> Error;

private:
  Ref<Buffer> accelerationStructureBuffer;
  VkDeviceSize poolAddress{};
  VkDeviceSize poolOffset{};
  BLASPool *pool = nullptr;
  VkDeviceAddress accelerationStructureAddress = 0;
  VkAccelerationStructureKHR accelerationStructure = VK_NULL_HANDLE;

  struct MeshData {
    Ref<Buffer> vertexBuffer;
    Ref<Buffer> indexBuffer;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    VkIndexType indexFormat = VK_INDEX_TYPE_NONE_KHR;
    VkFormat vertexFormat = VK_FORMAT_UNDEFINED;
    uint32_t vertexStride = 0;
    uint32_t vertexOffset = 0;
  };

  struct AABBData {
    Ref<Buffer> aabbs;
    uint32_t aabbCount;
  };

  VkGeometryTypeKHR geometryType = VK_GEOMETRY_TYPE_MAX_ENUM_KHR;

  std::variant<MeshData, AABBData> geometryInfo = MeshData();

  VkGeometryFlagsKHR geometryFlags = VK_GEOMETRY_FLAG_BITS_MAX_ENUM_KHR;

  std::mutex mutex;
};

// Top-Level Acceleration Structure.
struct TLAS : Object, Identifiable {
  TLAS() = default;

  TLAS(const TLAS &) = delete;
  TLAS(TLAS &&) = delete;
  auto operator=(const TLAS &) -> TLAS & = delete;
  auto operator=(TLAS &&) -> TLAS & = delete;

  ~TLAS() override {
    if (accelerationStructureBuffer != nullptr) {
      TotalAllocatedMemory.fetch_sub(accelerationStructureBuffer->size);
    }

    ScheduleDestruction<VkAccelerationStructureKHR>(
        [](const GraphicsContext &context, VkAccelerationStructureKHR accelerationStructure) -> auto {
          vkDestroyAccelerationStructureKHR(context.device, accelerationStructure, GetAllocationCallbacks());
        },
        SemaphoreManager::GetSemaphoreValue(), accelerationStructure);
  }

  static auto Create(const GraphicsContext &context, const std::string_view &debugname = "Unnamed TLAS") -> Result<Ref<TLAS>>;

  static auto GetType() -> Type const * { return &LuaTLASType; }
  auto GetInstanceType() const -> Type const * override { return TLAS::GetType(); }

  [[nodiscard]] auto GetDeviceAddress() const -> VkDeviceAddress;

  auto AddInstance(const Ref<BLAS> &blas, const Math::Matrix4x4 &transform, VkGeometryInstanceFlagsKHR flags) -> Result<uint32_t>;
  auto RemoveInstance(uint32_t index) -> void;
  auto UpdateInstanceTransform(uint32_t index, const Math::Matrix4x4 &transform) -> void;
  auto UpdateInstanceFlags(uint32_t index, VkGeometryInstanceFlagsKHR flags) -> void;
  auto GetInstanceFlags(uint32_t index) -> Result<VkGeometryInstanceFlagsKHR>;

  auto GetInstances() const -> const std::vector<VkAccelerationStructureInstanceKHR> & { return instances; }

  auto GetInstanceBuffer() const -> Ref<Buffer> { return instanceBuffer; }
  auto GetTLASBuffer() const -> Ref<Buffer> { return accelerationStructureBuffer; }

  auto GetAccelerationStructure() const -> VkAccelerationStructureKHR { return accelerationStructure; }

  auto Refit(const GraphicsContext &context) -> Error;
  auto Rebuild(const GraphicsContext &context) -> Error;

  auto GetDebugName() const -> std::string_view { return debugName; }

  auto MarkUse() -> void {
    if (instanceBuffer != nullptr) {
      instanceBuffer->MarkUse();
    }

    if (accelerationStructureBuffer != nullptr) {
      accelerationStructureBuffer->MarkUse();
    }
  }

  auto GetHeapAddress() const -> VkDeviceSize { return heapAddress; }

  static std::atomic<size_t> TotalAllocatedMemory;

private:
  Ref<Buffer> accelerationStructureBuffer;
  VkAccelerationStructureKHR accelerationStructure = VK_NULL_HANDLE;
  VkDeviceAddress accelerationStructureAddress = 0;

  std::vector<VkAccelerationStructureInstanceKHR> instances;

  Ref<Buffer> instanceBuffer;
  uint32_t instanceCount = 0;

  size_t instanceCapacity = InitialTLASInstanceBufferCapacity;
  std::string debugName = "Unnamed TLAS";

  auto UpdateAddresses(const GraphicsContext &context) -> Error;
  VkDeviceSize heapAddress{};
};

} // namespace Graphics