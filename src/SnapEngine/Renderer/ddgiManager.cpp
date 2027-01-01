#include "ddgiManager.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/draw.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/renderState.hpp"
#include "Graphics/shader.hpp"
#include "Graphics/texture.hpp"
#include "Graphics/uniformWriter.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Renderer/ddgiProbe.hpp"
#include "Renderer/shaderManager.hpp"
#include "renderer.hpp"
#include <cstdint>
#include <span>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Engine::Renderer {

auto DDGIManager::Initialize(const Graphics::GraphicsContext &context) -> Error {
  Graphics::TextureCreationInfo atlasInfo{
      .size = VkExtent3D(IrradianceResolution, IrradianceResolution, 1),
      .arrayLayers = CascadeCount,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
      .textureType = Graphics::TextureType::ARRAY,
  };

  RadianceAtlas = CHECK_RES(Graphics::Texture::Create(context, atlasInfo));

  atlasInfo.format = VK_FORMAT_R16G16_UNORM;
  atlasInfo.size = VkExtent3D(DepthResolution, DepthResolution, 1);
  DepthAtlas = CHECK_RES(Graphics::Texture::Create(context, atlasInfo));

  Graphics::BufferCreationInfo surfelInfo{
      .size = SurfelStructureSize * 1024L * 1024L * 5U, // 16MB of surfel data; ~520k surfels.
      .usage = VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Surfel buffer",
  };
  Surfels = CHECK_RES(Graphics::Buffer::Create(context, surfelInfo));

  Graphics::BufferCreationInfo surfelIndicesInfo{
      .size = 128L * ProbesPerCascade * CascadeCount,
      .usage = VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Surfel buffer",
  };

  ProbeSurfelIndices = CHECK_RES(Graphics::Buffer::Create(context, surfelIndicesInfo));

  Graphics::BufferCreationInfo surfelCountInfo{
      .size = 8,
      .usage = VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_2_TRANSFER_DST_BIT | VK_BUFFER_USAGE_2_TRANSFER_SRC_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Surfel Count buffer",
  };
  SurfelCount = CHECK_RES(Graphics::Buffer::Create(context, surfelCountInfo));

  Cascades.resize(CascadeCount);
  std::vector<GPU_DDGICascade> gpuCascades;
  gpuCascades.resize(CascadeCount);

  std::vector<DDGIProbe> initialProbeData;
  initialProbeData.reserve(ProbesPerCascade);
  Math::Uvec2 atlasOffset{};

  for (int probe_z = 0; probe_z < ProbesPerCascadeAxis; probe_z++) {
    for (int probe_y = 0; probe_y < ProbesPerCascadeAxis; probe_y++) {
      for (int probe_x = 0; probe_x < ProbesPerCascadeAxis; probe_x++) {
        uint32_t index = (probe_z * ProbesPerCascadeAxis * ProbesPerCascadeAxis) + (probe_y * ProbesPerCascadeAxis) + probe_x;

        auto &probe = initialProbeData.emplace_back();
        probe.SetIndex(index);
        probe.SetActive(true);
        probe.WriteAtlasOffset(atlasOffset);

        atlasOffset.x++;
        if (atlasOffset.x > ProbesPerTextureAxis) {
          atlasOffset.y++;
          atlasOffset.x = 0;

          if (atlasOffset.y >= ProbesPerTextureAxis) {
            return Error::Create("Unexpectedly exceeded atlas dimensions");
          }
        }
      }
    }
  }

  std::vector<DDGIProbe> finalInitialProbeData;
  finalInitialProbeData.reserve(ProbesPerCascade * CascadeCount); // NOLINT

  uint32_t cascadeIndex = 0U;
  for (auto &cascade : Cascades) {
    for (auto &probe : initialProbeData) {
      probe.WriteAtlasCascade(cascadeIndex);
    }

    cascade.Size = Math::Vec3(float(1U << cascadeIndex) * 32.0F);
    cascade.Position = -cascade.Size / 2.0F + (cascade.Size / ProbesPerCascadeAxis) / 2.0F; // Temporary

    gpuCascades.at(cascadeIndex) = GPU_DDGICascade{
        .Position = cascade.Position,
        .Size = cascade.Size,
    };

    cascadeIndex++;

    finalInitialProbeData.append_range(initialProbeData);
  }

  Graphics::BufferCreationInfo probeInfo{
      .size = sizeof(DDGIProbe) * ProbesPerCascade * CascadeCount,
      .usage = VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Probe buffer",
      // NOLINTNEXTLINE
      .initialData = std::span<uint8_t>(reinterpret_cast<uint8_t *>(finalInitialProbeData.data()), finalInitialProbeData.size() * sizeof(DDGIProbe)),
  };
  ProbeBuffer = CHECK_RES(Graphics::Buffer::Create(context, probeInfo));

  Graphics::BufferCreationInfo cascadeInfo{
      .size = sizeof(GPU_DDGICascade) * CascadeCount,
      .usage = VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT,
      .properties = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .stagingBuffer = false,
      .persistentMapping = false,
      .debugName = "Cascade buffer",
      // NOLINTNEXTLINE
      .initialData = std::span<uint8_t>(reinterpret_cast<uint8_t *>(gpuCascades.data()), gpuCascades.size() * sizeof(GPU_DDGICascade)),
  };
  CascadeBuffer = CHECK_RES(Graphics::Buffer::Create(context, cascadeInfo));

  return {};
}

auto DDGIManager::Update(const Graphics::GraphicsContext &context) const -> Error {
  Graphics::RenderState::PushDebugMarker("DDGI");

  auto &manager = RendererInstance.GetShaderManager();
  auto trace = CHECK_RES(manager.GetShader(ShaderKey::TraceProbes));
  Graphics::RenderState::SetShader(trace);

  Graphics::RenderState::PushDebugMarker("Trace probes");

  CHECK_ERR(SurfelCount->Clear(context, 0));

  CHECK_ERR(trace->Send(context, "Meshes", {RendererInstance.MeshBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(trace->Send(context, "Materials", {RendererInstance.GetMaterialsBuffer()->GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(trace->Send(context, "ModelTransforms", {RendererInstance.GetModelTransformsBuffer()->GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(trace->Send(context, "Surfels", {Surfels, Graphics::StorageBuffer::write}));
  CHECK_ERR(trace->Send(context, "SurfelCount", {SurfelCount, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(trace->Send(context, "ProbeSurfelIndices", {ProbeSurfelIndices, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(trace->Send(context, "Cascades", {CascadeBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(trace->Send(context, "SceneBVH", RendererInstance.SceneTLAS));
  CHECK_ERR(trace->Send(context, "DDGIProbes", {ProbeBuffer, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(Graphics::UniformWriter::Send(trace, "FrameRandomState", (uint32_t)Math::Random(0L, UINT32_MAX)));
  CHECK_ERR(RendererInstance.BindLightBuffers(context, trace));

  CHECK_ERR(Graphics::DispatchWithin(context, Math::Uvec3(CascadeCount * ProbesPerCascadeAxis * 128, ProbesPerCascadeAxis, ProbesPerCascadeAxis)));

  Graphics::RenderState::PopDebugMarker();
  Graphics::RenderState::PushDebugMarker("Shade surfels");

  auto shade = CHECK_RES(manager.GetShader(ShaderKey::ShadeSurfels));

  CHECK_ERR(shade->Send(context, "Surfels", {Surfels, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(shade->Send(context, "SurfelCount", {SurfelCount, Graphics::StorageBuffer::read}));
  CHECK_ERR(shade->Send(context, "SceneBVH", RendererInstance.SceneTLAS));
  CHECK_ERR(shade->Send(context, "DDGIRadiance", RendererInstance.DDGIManager.RadianceAtlas));
  CHECK_ERR(shade->Send(context, "DDGIDepth", RendererInstance.DDGIManager.DepthAtlas));
  CHECK_ERR(shade->Send(context, "Cascades", {RendererInstance.DDGIManager.CascadeBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(shade->Send(context, "DDGIProbes", {ProbeBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(shade->Send(context, "IrradianceTextures", RendererInstance.GetPrefilterManager().GetIrradianceMaps()));
  CHECK_ERR(RendererInstance.BindLightBuffers(context, shade));

  // CHECK_ERR(DebugTools::ReadbackDebugger::GetInstance().Readback(
  //     context, "Surfel count", SurfelCount,
  //     [](const uint8_t *data, uint64_t size) -> std::string {
  //       const auto *castData = reinterpret_cast<uint32_t const *>(data);
  //       return std::format("Surfel count: {}", castData[0]);
  //     },
  //     0, 4));

  Graphics::RenderState::SetShader(shade);
  CHECK_ERR(Graphics::UniformWriter::Send(shade, "CountSource", 0));
  CHECK_ERR(RendererInstance.DispatchIndirect(context, IndirectConfig{
                                                           .WorkgroupSize = {32, 1, 1},
                                                           .AxisMapping = {0, -1, -1},
                                                           .Counts = SurfelCount,
                                                       }));

  CHECK_ERR(Graphics::UniformWriter::Send(shade, "CountSource", 1));
  CHECK_ERR(RendererInstance.DispatchIndirect(context, IndirectConfig{
                                                           .WorkgroupSize = {32, 1, 1},
                                                           .AxisMapping = {1, -1, -1},
                                                           .Counts = SurfelCount,
                                                       }));

  Graphics::RenderState::PopDebugMarker();
  Graphics::RenderState::PushDebugMarker("Store surfel data");

  auto store = CHECK_RES(manager.GetShader(ShaderKey::StoreSurfels));

  CHECK_ERR(Graphics::UniformWriter::Send(store, "UpdateRate", UpdateRate));
  CHECK_ERR(store->Send(context, "Surfels", {Surfels, Graphics::StorageBuffer::read}));
  // CHECK_ERR(store->Send(context, "SurfelCount", {SurfelCount, Graphics::StorageBuffer::read}));
  CHECK_ERR(store->Send(context, "Cascades", {CascadeBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(store->Send(context, "ProbeRadiance", {RadianceAtlas, Graphics::StorageTexture::readwrite}));
  CHECK_ERR(store->Send(context, "ProbeDepth", {DepthAtlas, Graphics::StorageTexture::readwrite}));
  CHECK_ERR(store->Send(context, "ProbeSurfelIndices", {ProbeSurfelIndices, Graphics::StorageBuffer::read}));
  CHECK_ERR(store->Send(context, "DDGIProbes", {ProbeBuffer, Graphics::StorageBuffer::read}));

  Graphics::RenderState::SetShader(store);
  // CHECK_ERR(RendererInstance.DispatchIndirect(context, IndirectConfig{
  //                                                          .WorkgroupSize = {1, 8, 8},
  //                                                          .AxisMapping = {0, -1, -1},
  //                                                          .Counts = SurfelCount,
  //                                                      }));
  CHECK_ERR(Graphics::DispatchWithin(context, Math::Uvec3(CascadeCount * ProbesPerCascade, ProbeDepthResolution / 2, ProbeDepthResolution / 2)));

  Graphics::RenderState::PopDebugMarker();
  Graphics::RenderState::PopDebugMarker();

  return {};
}

}; // namespace Engine::Renderer