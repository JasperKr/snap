#include "scene.hpp"
#include "Editor/editor.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/bvh.hpp"
#include "Graphics/draw.hpp"
#include "Graphics/graphics.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/renderState.hpp"
#include "Graphics/shader.hpp"
#include "Graphics/texture.hpp"
#include "Graphics/uniformWriter.hpp"

#include "Jolt/Jolt.h" // IWYU pragma: keep
#include "Jolt/Physics/PhysicsSystem.h"

#include "Modules/Math/matrix.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/bindings.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/reflectBindings.hpp"
#include "Renderer/lightProbe.hpp"
#include "Renderer/rendertargetManager.hpp"
#include "Renderer/shaderManager.hpp"
#include "Scene/Geometry/Sdf/sdf.hpp"
#include "Scene/Geometry/Sdf/sdfBox.hpp"
#include "Scene/Geometry/Sdf/sdfCapsule.hpp"
#include "Scene/Geometry/Sdf/sdfCone.hpp"
#include "Scene/Geometry/Sdf/sdfCylinder.hpp"
#include "Scene/Geometry/Sdf/sdfSphere.hpp"
#include "Scene/Geometry/Sdf/sdfVisualiser.hpp"
#include "Scene/Geometry/Shapes/boxShape.hpp"
#include "Scene/Geometry/Shapes/capsuleShape.hpp"
#include "Scene/Geometry/Shapes/convexHullShape.hpp"
#include "Scene/Geometry/Shapes/cylinderShape.hpp"
#include "Scene/Geometry/Shapes/heightFieldShape.hpp"
#include "Scene/Geometry/Shapes/meshShape.hpp"
#include "Scene/Geometry/Shapes/planeShape.hpp"
#include "Scene/Geometry/Shapes/sphereShape.hpp"
#include "Scene/Geometry/Shapes/taperedCapsuleShape.hpp"
#include "Scene/Geometry/Shapes/taperedCylinderShape.hpp"
#include "Scene/Geometry/boundingBox.hpp"
#include "Scene/Geometry/bounds.hpp"
#include "Scene/Geometry/geometry.hpp"
#include "Scene/Geometry/model.hpp"
#include "Scene/Geometry/rigidbody.hpp"
#include "Scene/Geometry/shape.hpp"
#include "Scene/Lights/directionalLight.hpp"
#include "Scene/Lights/light.hpp"
#include "Scene/Lights/pointLight.hpp"
#include "Scene/Lights/rectangleLight.hpp"
#include "Scene/Lights/sphereLight.hpp"
#include "Scene/Lights/spotLight.hpp"
#include "Scene/camera.hpp"
#include "Scene/frustum.hpp"
#include "Scene/transform.hpp"
#include "Scene/volume.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include "defer.hpp"
#include "material.hpp"
#include "renderer.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <flecs.h>
#include <imgui.h>
#include <lua.hpp>
#include <public/tracy/Tracy.hpp>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <vulkan/vulkan_core.h>

#include "../Snap/Modules/Peripherals/keyboard.hpp"

namespace Engine {

using namespace Graphics;

auto LuaScene::LoadBinding(lua_State *state) -> int {
  Bindings::LuaBoundStruct<Scene> bindings("Scene");
  bindings.RegisterMember<&Scene::name>("Name");
  bindings.DocumentCustomMethod(Bindings::MethodInfo{.name = "DrawUiElement", .description = "Draws a UI element for this scene."});
  bindings.Register(state);

  return 0;
}

auto Scene::RunPreRenderCommands(const GraphicsContext &context) -> Error {
  auto &renderer = Renderer::RendererInstance;
  auto &manager = renderer.GetShaderManager();

  CHECK_ERR(renderer.NewFrame(context));

  RenderState::PushDebugMarker("Clear frame data");
  auto &geometryBuffers = renderer.Geometry.DrawBuffers;
  CHECK_ERR(geometryBuffers.Counts->Clear(context, 0));

  RenderState::PopDebugMarker();

  for (const auto &system : preRender) {
    ZoneScopedN("Pre render system");
    system.run();
  }

  return {};
}

auto Scene::RefitAccelerationStructures(const GraphicsContext &context) -> Error {
  CHECK_ERR(UpdateBLASesAndTLASInstances());
  CHECK_ERR(FinalizePreRenderUploads());

  return {};
}

auto Scene::PrepareDrawLists(const GraphicsContext &context, const Frustum &frustum, const Camera &camera, const std::vector<uint32_t> *drawList) -> Error {
  auto &renderer = Renderer::RendererInstance;
  auto &manager = renderer.GetShaderManager();
  auto &geometryBuffers = renderer.Geometry.DrawBuffers;

  size_t count = world.count<Geometry>();
  uint32_t lodTreeUpperBound = 0;

  struct ModelTransformData {
    ModelTransformData() = default;

    Math::Matrix4x4 modelMatrix;
    Math::Matrix4x4 normalMatrix;

    constexpr explicit ModelTransformData(const Transform &transform) : modelMatrix(transform.GetWorldMatrix()) {
      normalMatrix = Math::Matrix4x4(transform.GetNormalMatrix());
    }
  };

  static std::vector<ModelTransformData> modelTransforms;
  static std::vector<uint32_t> meshIndices;

  modelTransforms.resize(renderer.TransformAllocator.backingAllocationSize / renderer.TransformAllocator.itemSize);
  meshIndices.clear();

  uint32_t offset = UINT32_MAX;
  uint32_t max = 0;

  world.each<Geometry>([&](flecs::entity entity, const Geometry &geometry) -> void {
    lodTreeUpperBound = std::max(geometry.lodBvhDepth, lodTreeUpperBound);

    offset = std::min(offset, geometry.transformIndex);
    max = std::max(max, geometry.transformIndex + 1);

    modelTransforms.at(geometry.transformIndex) = ModelTransformData(entity.get_mut<Transform>());
    meshIndices.emplace_back(geometry.meshIndex);
  });

  if (drawList != nullptr) {
    count = drawList->size();
  }

  CHECK_ERR(renderer.AssureModelBufferSizes(context, count));

  if (drawList == nullptr) {
    if (count > 0) {
      CHECK_ERR(renderer.MeshIndices->SetData(context, std::span<uint32_t>{meshIndices}));
    }
  } else {
    CHECK_ERR(renderer.MeshIndices->SetData(context, std::span<const uint32_t>{*drawList}));
  }

  if (max != 0) {
    auto span = std::span<const ModelTransformData>(modelTransforms.data() + offset, max - offset); // NOLINT
    CHECK_ERR(renderer.GetModelTransformsBuffer()->GetBuffer()->SetData(context, span, offset));
  }

  auto cullRough = CHECK_RES(manager.GetShader(Renderer::ShaderKey::CullRough));
  auto indirect = CHECK_RES(manager.GetShader(Renderer::ShaderKey::Indirect));
  auto prefixSum = CHECK_RES(manager.GetShader(Renderer::ShaderKey::PrefixSum));

  RenderState::SetShader(cullRough);

  RenderState::PushDebugMarker("Cull meshes");

  // [node a, node b, 6x render info, 6x cluster count]
  Math::Uvec2 NodeARange = {0, 4};
  Math::Uvec2 NodeBRange = {4, 4};
  Math::Uvec2 RenderInfoRange = {8, 4 * 6};
  Math::Uvec2 ClusterCntRange = {8 + (4 * 6), 4 * 6};

  // 6 for final draws, 6 for prefix sums, 1 for lod selection loop
  Math::Uvec2 DrawCmdRange = {0, 16 * 6};
  Math::Uvec2 PrefixSumCmdRange = {16 * 6, 16 * 6};
  Math::Uvec2 SelectLodCmdRange = {16 * 6 * 2, 16};

  CHECK_ERR(cullRough->Send(context, "NodeCount", {geometryBuffers.Counts, StorageBuffer::readwrite, NodeARange.x, NodeARange.y}));
  CHECK_ERR(cullRough->Send(context, "NodeInfos", {geometryBuffers.NodeInfoA, StorageBuffer::readwrite}));

  CHECK_ERR(UniformWriter::Send(cullRough, "MeshCount", (uint32_t)count));
  CHECK_ERR(cullRough->Send(context, "MeshIndices", {renderer.MeshIndices, StorageBuffer::read}));
  CHECK_ERR(cullRough->Send(context, "Meshes", {renderer.MeshBuffer->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(cullRough->Send(context, "CameraData", {camera.GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(cullRough->Send(context, "Materials", {renderer.GetMaterialsBuffer()->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(cullRough->Send(context, "ModelTransforms", {renderer.GetModelTransformsBuffer()->GetBuffer(), StorageBuffer::read}));
#ifndef NDEBUG
  CHECK_ERR(cullRough->Send(context, "DebugOutput", {geometryBuffers.DebugInfo, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(prefixSum->Send(context, "DebugOutput", {geometryBuffers.DebugInfo, Graphics::StorageBuffer::readwrite}));
#endif

  CHECK_ERR(DispatchWithin(context, {static_cast<uint32_t>(count), 1, 1}));

  RenderState::PopDebugMarker();
  RenderState::PushDebugMarker("Determine lods");
  auto lodsIndirect = CHECK_RES(manager.GetShader(Renderer::ShaderKey::LodsIndirect));
  auto selectLods = CHECK_RES(manager.GetShader(Renderer::ShaderKey::SelectLods));

  std::array<Math::Uvec2, 2> Ranges{NodeARange, NodeBRange};
  std::array<Ref<Buffer>, 2> NodeBuffers{geometryBuffers.NodeInfoA, geometryBuffers.NodeInfoB};

  ERR_ASSERT(lodTreeUpperBound < 32);

  for (uint32_t i = 0; i < (camera.settings.DepthOnly ? 3 : 6); i++) {
    CHECK_ERR(selectLods->Send(context, KeyElement{"RenderInfos", i}, {geometryBuffers.RenderInfo.at(i), StorageBuffer::readwrite}));
  }

  CHECK_ERR(selectLods->Send(context, "RenderInfoCount", {geometryBuffers.Counts, StorageBuffer::readwrite, RenderInfoRange.x, RenderInfoRange.y}));
  CHECK_ERR(selectLods->Send(context, "Meshes", {renderer.MeshBuffer->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(selectLods->Send(context, "CameraData", {camera.GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(selectLods->Send(context, "Materials", {renderer.GetMaterialsBuffer()->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(selectLods->Send(context, "ModelTransforms", {renderer.GetModelTransformsBuffer()->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(selectLods->Send(context, "ClusterCount", {geometryBuffers.Counts, StorageBuffer::readwrite, ClusterCntRange.x, ClusterCntRange.y}));

  CHECK_ERR(UniformWriter::Send(selectLods, "Threshold", renderer.LodThreshold));

  for (uint32_t i = 0; i <= lodTreeUpperBound; i++) {
    auto range = Ranges.at(i & 1U);
    auto &buffer = NodeBuffers.at(i & 1U);

    auto otherRange = Ranges.at((i + 1U) & 1U);
    auto &otherBuffer = NodeBuffers.at((i + 1U) & 1U);

    RenderState::SetShader(lodsIndirect);

    CHECK_ERR(lodsIndirect->Send(context, "NodeCount", {geometryBuffers.Counts, StorageBuffer::read, range.x, range.y}));
    //6 for final draws, 6 for prefix sums, 1 for lod selection loop
    CHECK_ERR(lodsIndirect->Send(context, "DispatchInfo", {geometryBuffers.DrawCommands, StorageBuffer::write, SelectLodCmdRange.x, SelectLodCmdRange.y}));
    CHECK_ERR(Dispatch(context, {1, 1, 1}));

    CHECK_ERR(selectLods->Send(context, "NodeCount", {geometryBuffers.Counts, StorageBuffer::read, range.x, range.y}));
    CHECK_ERR(selectLods->Send(context, "NodeInfos", {buffer, StorageBuffer::read}));

    CHECK_ERR(geometryBuffers.Counts->Clear(context, 0, otherRange.x, otherRange.y));

    CHECK_ERR(selectLods->Send(context, "NextNodeCount", {geometryBuffers.Counts, StorageBuffer::readwrite, otherRange.x, otherRange.y}));
    CHECK_ERR(selectLods->Send(context, "NextNodeInfos", {otherBuffer, StorageBuffer::readwrite}));

    RenderState::SetShader(selectLods);
    CHECK_ERR(DispatchIndirect(context, geometryBuffers.DrawCommands, 16 * 12));
  }

  RenderState::PopDebugMarker();
  RenderState::PushDebugMarker("Calculate Indirect draw lists");

  RenderState::SetShader(indirect);
  CHECK_ERR(indirect->Send(context, "RenderInfoCount", {geometryBuffers.Counts, StorageBuffer::read, RenderInfoRange.x, RenderInfoRange.y}));
  CHECK_ERR(indirect->Send(context, "ClusterCount", {geometryBuffers.Counts, StorageBuffer::read, ClusterCntRange.x, ClusterCntRange.y}));
  CHECK_ERR(indirect->Send(context, "DrawInfo", {geometryBuffers.DrawCommands, StorageBuffer::write}));

  CHECK_ERR(Dispatch(context, {1, 1, 1}));

  RenderState::PopDebugMarker();
  RenderState::PushDebugMarker("Prefix sum draw lists");

  RenderState::SetShader(prefixSum);
  CHECK_ERR(prefixSum->Send(context, "RenderInfoCount", {geometryBuffers.Counts, StorageBuffer::read, RenderInfoRange.x, RenderInfoRange.y}));
  CHECK_ERR(prefixSum->Send(context, "PrefixInfos", {geometryBuffers.PrefixSumInfo, StorageBuffer::readwrite}));

  for (uint32_t i = 0; i < (camera.settings.DepthOnly ? 3 : 6); i++) {
    CHECK_ERR(geometryBuffers.PrefixSumInfo->Clear(context, 0, 0, geometryBuffers.PrefixSumInfo->size));
    CHECK_ERR(prefixSum->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(i), StorageBuffer::readwrite}));
    CHECK_ERR(UniformWriter::Send(prefixSum, "MaterialVariant", i));
    CHECK_ERR(DispatchIndirect(context, geometryBuffers.DrawCommands, (i + 6) * 16));

    // struct RenderInfo {
    //   uint MeshIndex;
    //   uint GroupIndex;
    //   uint ClusterCount;
    //   uint PrefixOffset;
    // };

    // CHECK_ERR(DebugTools::ReadbackDebugger::GetInstance().Readback(
    //     context, "Prefix sum info", geometryBuffers.RenderInfo.at(i),
    //     [](const uint8_t *data, uint64_t size) -> std::string {
    //       const auto *castData = reinterpret_cast<RenderInfo const *>(data);
    //       std::stringstream stream;
    //       uint32_t localSum = 0;
    //       for (int i = 0; i < size / sizeof(RenderInfo); i++) {
    //         RenderInfo info = castData[i];
    //         if (info.ClusterCount == 0) {
    //           break;
    //         }
    //         stream << std::format("Mesh: {}, Count: {}, Offset: {}\n", info.MeshIndex, info.ClusterCount, info.PrefixOffset); // NOLINT
    //         assert(localSum == info.PrefixOffset);
    //         localSum += info.ClusterCount;
    //       }
    //       return stream.str();
    //     },
    //     0, 256 * 16));
  }

  RenderState::PopDebugMarker();

  return {};
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity)
auto Scene::DrawOpaqueModels(const GraphicsContext &context, Camera &camera) -> Error {
  ZoneScoped;

  auto &renderer = Renderer::RendererInstance;
  auto &geometryBuffers = renderer.Geometry.DrawBuffers;

  // Shader configuration

  auto &textures = camera.GetOwnedTextures();
  auto &manager = renderer.GetShaderManager();
  auto cameraBuffer = camera.GetBuffer();
  auto transforms = renderer.GetModelTransformsBuffer();
  auto materialBuffer = renderer.GetMaterialsBuffer();

  auto depthMasked = CHECK_RES(manager.GetShader(Renderer::ShaderKey::DepthMaskPass));
  auto deferred = CHECK_RES(manager.GetShader(Renderer::ShaderKey::Deferred));
  auto forward = CHECK_RES(manager.GetShader(Renderer::ShaderKey::TransparencyForward));

  CHECK_ERR(depthMasked->Send(context, "CameraData", {cameraBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(deferred->Send(context, "CameraData", {cameraBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(forward->Send(context, "CameraData", {cameraBuffer, Graphics::StorageBuffer::read}));

#ifndef NDEBUG
  CHECK_ERR(depthMasked->Send(context, "DebugOutput", {geometryBuffers.DebugInfo, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(deferred->Send(context, "DebugOutput", {geometryBuffers.DebugInfo, Graphics::StorageBuffer::readwrite}));
  CHECK_ERR(forward->Send(context, "DebugOutput", {geometryBuffers.DebugInfo, Graphics::StorageBuffer::readwrite}));
#endif

  CHECK_ERR(depthMasked->Send(context, "ModelTransforms", {transforms, StorageBuffer::read}));
  CHECK_ERR(deferred->Send(context, "ModelTransforms", {transforms, StorageBuffer::read}));
  CHECK_ERR(forward->Send(context, "ModelTransforms", {transforms, StorageBuffer::read}));

  CHECK_ERR(depthMasked->Send(context, "Materials", {materialBuffer, StorageBuffer::read}));
  CHECK_ERR(deferred->Send(context, "Materials", {materialBuffer, StorageBuffer::read}));
  CHECK_ERR(forward->Send(context, "Materials", {materialBuffer, StorageBuffer::read}));

  CHECK_ERR(depthMasked->Send(context, "RenderInfoCount", {geometryBuffers.Counts, StorageBuffer::read, 8, 4 * 6}));
  CHECK_ERR(deferred->Send(context, "RenderInfoCount", {geometryBuffers.Counts, StorageBuffer::read, 8, 4 * 6}));
  CHECK_ERR(forward->Send(context, "RenderInfoCount", {geometryBuffers.Counts, StorageBuffer::read, 8, 4 * 6}));

  CHECK_ERR(depthMasked->Send(context, "Meshes", {renderer.MeshBuffer->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(deferred->Send(context, "Meshes", {renderer.MeshBuffer->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(forward->Send(context, "Meshes", {renderer.MeshBuffer->GetBuffer(), StorageBuffer::read}));

  CHECK_ERR(UniformWriter::Send(depthMasked, "Threshold", renderer.LodThreshold));
  CHECK_ERR(UniformWriter::Send(deferred, "Threshold", renderer.LodThreshold));
  CHECK_ERR(UniformWriter::Send(forward, "Threshold", renderer.LodThreshold));

  const auto &rendertargets = camera.GetRendertargets();

  // Depth Opaque prepass

  textures.Depth = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Depth))->GetTexture();

  RenderState::SetDepthMode(true, true, VK_COMPARE_OP_GREATER);
  RenderState::SetWindingOrder(VK_FRONT_FACE_COUNTER_CLOCKWISE);

  CHECK_ERR(RenderState::SetRenderTargets(context, {{
                                                       .clearValue = VkClearValue{0.0F, 0},
                                                       .texture = textures.Depth,
                                                       .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                                   }}));

  const auto stride = sizeof(uint32_t) * 4;

  Graphics::RenderState::PushDebugMarker("Depth Masked Prepass");

  RenderState::SetShader(depthMasked);
  ERR_ASSERT(RenderState::GetBindPoint() == VK_PIPELINE_BIND_POINT_GRAPHICS);

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_NONE);
  CHECK_ERR(depthMasked->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(0), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(depthMasked, "MaterialVariant", 0));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 0 * stride));

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_FRONT_BIT);
  CHECK_ERR(depthMasked->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(1), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(depthMasked, "MaterialVariant", 1));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 1 * stride));

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_BACK_BIT);
  CHECK_ERR(depthMasked->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(2), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(depthMasked, "MaterialVariant", 2));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 2 * stride));

  Graphics::RenderState::PopDebugMarker();

  if (camera.settings.DepthOnly) {
    return {};
  }

  textures.Albedo = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Albedo))->GetTexture();
  textures.Normal = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Normal))->GetTexture();
  textures.Material = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Material))->GetTexture();
  textures.Emissive = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Emissive))->GetTexture();
  textures.Motion = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Motion))->GetTexture();

  RenderState::SetDepthMode(true, false, VK_COMPARE_OP_EQUAL);
  RenderState::SetShader(deferred);

  CHECK_ERR(RenderState::SetRenderTargets(context, {{
                                                        .texture = textures.Depth,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                    },
                                                    {
                                                        .blendMode = BlendmodeNone,
                                                        .texture = textures.Albedo,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                    },
                                                    {
                                                        .blendMode = BlendmodeNone,
                                                        .texture = textures.Normal,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                    },
                                                    {
                                                        .blendMode = BlendmodeNone,
                                                        .texture = textures.Material,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                    },
                                                    {
                                                        .blendMode = BlendmodeNone,
                                                        .texture = textures.Emissive,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                    },
                                                    {
                                                        .blendMode = BlendmodeNone,
                                                        .texture = textures.Motion,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                    }}));

  Graphics::RenderState::PushDebugMarker("Masked Materials");

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_NONE);
  CHECK_ERR(deferred->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(0), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(deferred, "MaterialVariant", 0));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 0 * stride));

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_FRONT_BIT);
  CHECK_ERR(deferred->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(1), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(deferred, "MaterialVariant", 1));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 1 * stride));

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_BACK_BIT);
  CHECK_ERR(deferred->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(2), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(deferred, "MaterialVariant", 2));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 2 * stride));

  Graphics::RenderState::PopDebugMarker();

  RenderState::SetWindingOrder(VK_FRONT_FACE_CLOCKWISE);

  return {};
}

auto Scene::DrawTransparentModels(const GraphicsContext &context, Camera &camera) -> Error {
  auto &renderer = Renderer::RendererInstance;
  auto &geometryBuffers = renderer.Geometry.DrawBuffers;

  auto &textures = camera.GetOwnedTextures();
  auto &manager = renderer.GetShaderManager();
  auto cameraBuffer = camera.GetBuffer();
  auto transforms = renderer.GetModelTransformsBuffer();
  auto materialBuffer = renderer.GetMaterialsBuffer();

  auto forward = CHECK_RES(manager.GetShader(Renderer::ShaderKey::TransparencyForward));
  CHECK_ERR(UniformWriter::Send(forward, "DirectionalLightCount", renderer.GetSceneLightBuffers().DirectionalLightCount));
  CHECK_ERR(renderer.BindLightBuffers(context, forward));
  CHECK_ERR(forward->Send(context, "BlueNoiseTexture", renderer.GetBlueNoiseTexture()));
  CHECK_ERR(forward->Send(context, "SceneBVH", renderer.GetSceneTLAS()));

  Graphics::RenderState::PushDebugMarker("Transparent Materials");

  RenderState::SetWindingOrder(VK_FRONT_FACE_COUNTER_CLOCKWISE);
  RenderState::SetDepthMode(true, false, VK_COMPARE_OP_GREATER);
  RenderState::SetShader(forward);

  CHECK_ERR(RenderState::SetRenderTargets(context, {{
                                                        .texture = textures.Depth,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                    },
                                                    {
                                                        .blendMode = DefaultBlendMode,
                                                        .texture = textures.IncomingLight,
                                                        .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                    }}));

  const auto stride = sizeof(uint32_t) * 4;

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_NONE);
  CHECK_ERR(forward->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(3), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(forward, "MaterialVariant", 3));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 3 * stride));

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_FRONT_BIT);
  CHECK_ERR(forward->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(4), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(forward, "MaterialVariant", 4));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 4 * stride));

  Graphics::RenderState::SetCullMode(VK_CULL_MODE_BACK_BIT);
  CHECK_ERR(forward->Send(context, "RenderInfos", {geometryBuffers.RenderInfo.at(5), StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(forward, "MaterialVariant", 5));
  CHECK_ERR(DrawMeshTasksIndirect(context, geometryBuffers.DrawCommands, 5 * stride));

  RenderState::SetWindingOrder(VK_FRONT_FACE_CLOCKWISE);

  Graphics::RenderState::PopDebugMarker();

  return {};
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity)
Scene::Scene(std::string name) : name(std::move(name)) {
  AddGuiMethod<Transform>(&Transform::DrawGUI, true);

  AddGuiMethod<Camera>(&Camera::DrawGUI, true);
  AddGuiMethod<Renderer::Material>(&Renderer::Material::DrawGUI, true);
  AddGuiMethod<LocalBounds>(&LocalBounds::DrawGUI);
  AddGuiMethod<WorldBounds>(&WorldBounds::DrawGUI);
  AddGuiMethod<Light>(&Light::DrawGUI, true);

  AddGuiMethod<Model>(&Model::DrawGUI);
  AddGuiMethod<Shape>(&Shape::DrawGUI);
  AddGuiMethod<Geometry>(&Geometry::DrawGUI);
  AddGuiMethod<Renderer::LightProbe>(&Renderer::LightProbe::DrawGUI, true);
  AddGuiMethod<Engine::Volume>(&Engine::Volume::DrawGUI, true);

  AddGuiMethod<Engine::Physics::Rigidbody>(&Engine::Physics::Rigidbody::DrawGUI, true);

  AddGuiMethod<Engine::Physics::BoxShape>(&Engine::Physics::BoxShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::CylinderShape>(&Engine::Physics::CylinderShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::PlaneShape>(&Engine::Physics::PlaneShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::TaperedCylinderShape>(&Engine::Physics::TaperedCylinderShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::ConvexHullShape>(&Engine::Physics::ConvexHullShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::MeshShape>(&Engine::Physics::MeshShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::TaperedCapsuleShape>(&Engine::Physics::TaperedCapsuleShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::CapsuleShape>(&Engine::Physics::CapsuleShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::HeightFieldShape>(&Engine::Physics::HeightFieldShape::DrawGUI, true);
  AddGuiMethod<Engine::Physics::SphereShape>(&Engine::Physics::SphereShape::DrawGUI, true);

  AddGuiMethod<Engine::SDFSphere>(&Engine::SDFSphere::DrawGUI, true);
  AddGuiMethod<Engine::SDFBox>(&Engine::SDFBox::DrawGUI, true);
  AddGuiMethod<Engine::SDFCapsule>(&Engine::SDFCapsule::DrawGUI, true);
  AddGuiMethod<Engine::SDFCylinder>(&Engine::SDFCylinder::DrawGUI, true);
  AddGuiMethod<Engine::SDFCone>(&Engine::SDFCone::DrawGUI, true);
  AddGuiMethod<Engine::SDF>(&Engine::SDF::DrawGUI, true);
  AddGuiMethod<Engine::SDFVisualiser>(&Engine::SDFVisualiser::DrawGUI, true);

  PhysicsSystem.Init(Physics::MaxRigidbodies, 0UL, Physics::MaxBodyPairs, Physics::MaxContactConstraints, PhysicsBroadPhaseLayer, PhysicsObjectBroadphaseFilter,
                     PhysicsObjectObjectFilter);

  auto transformSystem = world.system<Engine::Transform, Engine::Transform *>()
                             .term_at(1)
                             .up()      // Start at parents
                             .cascade() // Breadth-first
                             .each([](Transform &transform, Transform *parentTransform) -> auto {
                               transform.UpdateLocalMatrix();
                               transform.UpdateWorldMatrix(parentTransform);
                             });

  auto postTransformSystem = world.system<Engine::Transform>().each([](Transform &transform) -> auto { transform.MarkChildrenUpdated(); });

  postTransformSystem.depends_on(transformSystem);

  auto preBoundsCascadeSystem = world.system<Engine::WorldBounds>().each([](Engine::WorldBounds &bbox) -> auto { bbox.BoxBounds.Reset(); });

  preBoundsCascadeSystem.depends_on(transformSystem);

  auto boundingBoxSystem = world.system<Engine::Transform, Engine::LocalBounds, Engine::WorldBounds>().each(
      [](flecs::entity entity, Engine::Transform &transform, Engine::LocalBounds &bbox, Engine::WorldBounds &wbbox) -> auto {
        wbbox.BoxBounds.Construct(transform, bbox.BoxBounds);
      });
  boundingBoxSystem.depends_on(preBoundsCascadeSystem);

  auto postBoundingboxSystem = world.system<Engine::WorldBounds, Engine::WorldBounds *>()
                                   .term_at(1)
                                   .up()      // Start at parents
                                   .cascade() // Breadth-first
                                   .desc()    // Reverse order, so children are processed before parents
                                   .each([](Engine::WorldBounds &bbox, Engine::WorldBounds *parentBbox) -> auto {
                                     if (parentBbox != nullptr) {
                                       parentBbox->BoxBounds.UnionInPlace(bbox.BoxBounds);
                                     }
                                   });

  postBoundingboxSystem.depends_on(boundingBoxSystem);

  Camera::RegisterCameraSystems(*this);

  auto &instance = Renderer::RendererInstance;
  auto &buffers = instance.GetSceneLightBuffers();

  preRender.emplace_back(world.system<Renderer::Material>().kind(0).each([this](Renderer::Material &material) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = material.Update(*GetCurrentGraphicsContext());
  }));

  preRender.emplace_back(world.system<DirectionalLight>().kind(0).each([this, &buffers](flecs::entity entity, const DirectionalLight &light) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = light.Write(buffers.DirectionalLightData, entity);
  }));

  preRender.emplace_back(world.system<PointLight>().kind(0).each([this, &buffers](flecs::entity entity, const PointLight &light) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = light.Write(buffers.PointLightData, entity);
  }));

  preRender.emplace_back(world.system<SpotLight>().kind(0).each([this, &buffers](flecs::entity entity, const SpotLight &light) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = light.Write(buffers.SpotLightData, entity);
  }));

  preRender.emplace_back(world.system<RectangleLight>().kind(0).each([this, &buffers](flecs::entity entity, const RectangleLight &light) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = light.Write(buffers.RectangleLightData, entity);
  }));

  preRender.emplace_back(world.system<SphereLight>().kind(0).each([this, &buffers](flecs::entity entity, const SphereLight &light) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = light.Write(buffers.SphereLightData, entity);
  }));

  preRender.emplace_back(world.system<Camera>().kind(0).each([this](flecs::entity entity, const Camera &camera) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    lastUpdateResult = camera.WriteToBuffer();
  }));

  preRender.emplace_back(world.system<Geometry, LocalBounds>().kind(0).each([this](flecs::entity entity, Geometry &geometry, LocalBounds &bounds) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    auto &renderer = Renderer::RendererInstance;

    const auto *material = entity.try_get<Renderer::Material>();
    auto idx = material != nullptr ? material->materialSSBOIndex : renderer.NoMaterial.materialSSBOIndex;

    if (geometry.meshInfo.MaterialIndex != idx) {
      geometry.dirty = true;
    }

    [[unlikely]]
    if (geometry.dirty) {
      geometry.dirty = false;

      [[unlikely]]
      if (geometry.meshIndex == UINT32_MAX) {
        lastUpdateResult = Error::Create("Invalid mesh index");
        return;
      }

      auto &context = *GetCurrentGraphicsContext();
      geometry.meshInfo.MaterialIndex = material != nullptr ? material->materialSSBOIndex : renderer.NoMaterial.materialSSBOIndex;
      geometry.meshInfo.Bounds = Math::Vec4(bounds.SphereBounds.Center, bounds.SphereBounds.Radius);

      auto span = std::span<Renderer::GPUMesh>(&geometry.meshInfo, 1);

      lastUpdateResult = renderer.MeshBuffer->GetBuffer()->SetData(context, span, geometry.meshIndex * renderer.MeshAllocator.itemSize);
      [[unlikely]] if (lastUpdateResult.IsError()) { return; }
    }
  }));
}

auto Scene::FinalizePreRenderUploads() -> Error {
  ZoneScopedN("Finalize pre render uploads");

  auto &instance = Renderer::RendererInstance;
  auto &buffers = instance.GetSceneLightBuffers();

  auto &ctx = *GetCurrentGraphicsContext();
  auto &renderer = Renderer::RendererInstance;

  CHECK_ERR(BVHManagerInstance.Update(ctx));
  CHECK_ERR(renderer.GetVolumeManager().Update(ctx));
  if (!renderer.GetSceneTLAS()->GetInstances().empty()) {
    CHECK_ERR(renderer.SceneNeedsTLASRebuild() ? renderer.GetSceneTLAS()->Rebuild(ctx) : renderer.GetSceneTLAS()->Refit(ctx));
    renderer.SetSceneNeedsTLASRebuild(false);
  }

  CHECK_ERR(buffers.DirectionalLightsBuffer->GetBuffer()->SetData(ctx, buffers.DirectionalLightData));
  CHECK_ERR(buffers.PointLightsBuffer->GetBuffer()->SetData(ctx, buffers.PointLightData));
  CHECK_ERR(buffers.SpotLightsBuffer->GetBuffer()->SetData(ctx, buffers.SpotLightData));
  CHECK_ERR(buffers.RectangleLightsBuffer->GetBuffer()->SetData(ctx, buffers.RectangleLightData));
  CHECK_ERR(buffers.SphereLightsBuffer->GetBuffer()->SetData(ctx, buffers.SphereLightData));
  CHECK_ERR(renderer.GetMaterialUploadManager().Flush(ctx));

  return {};
};

auto Scene::UpdateBLASesAndTLASInstances() -> Error {
  static auto updateVolumes = world.system<Volume>().kind(0).each([this](flecs::entity entity, Volume &volume) -> auto {
    [[unlikely]] if (lastUpdateResult.IsError()) { return; }

    auto &transform = entity.get_mut<Transform>();
    const auto &worldMatrix = transform.GetWorldMatrix();
    auto &ctx = *GetCurrentGraphicsContext();

    auto &renderer = Renderer::RendererInstance;

    static BoundingBox localBox = {
        .Min = {-0.5, -0.5, -0.5},
        .Max = {0.5, 0.5, 0.5},
    };

    BoundingBox worldBox{};

    worldBox.Construct(transform, localBox);

    lastUpdateResult = renderer.GetVolumeManager().UpdateInstance(ctx, volume.tlasIndex, volume, worldBox.Min, worldBox.Max);

    [[unlikely]] if (lastUpdateResult.IsError()) { return; }
  });

  static auto updateModels =
      world.system<Geometry, Renderer::Material>().kind(0).each([this](flecs::entity entity, Geometry &geometry, Renderer::Material &material) -> auto {
        [[unlikely]] if (lastUpdateResult.IsError()) { return; }

        auto &transform = entity.get_mut<Transform>();
        const auto &worldMatrix = transform.GetWorldMatrix();

        auto &renderer = Renderer::RendererInstance;

        if (geometry.blas != nullptr) {
          bool isOpaque = material.alphaMode == Renderer::AlphaMode::Opaque;
          VkGeometryInstanceFlagsKHR flags = 0;

          flags |= isOpaque ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR;
          flags |= material.cullMode == VK_CULL_MODE_BACK_BIT ? VK_GEOMETRY_INSTANCE_TRIANGLE_FLIP_FACING_BIT_KHR : 0U;
          flags |= material.cullMode == VK_CULL_MODE_NONE ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0U;

          if (!geometry.hasTlasIndex) {
            geometry.hasTlasIndex = true;

            auto result = renderer.GetSceneTLAS()->AddInstance(geometry.blas, worldMatrix, flags);

            if (Error::IsError(result)) {
              lastUpdateResult = result.error();
              return;
            }

            geometry.tlasIndex = result.value();

            renderer.SetSceneNeedsTLASRebuild(true);
          } else {
            renderer.GetSceneTLAS()->UpdateInstanceTransform(geometry.tlasIndex, worldMatrix);
            renderer.GetSceneTLAS()->UpdateInstanceFlags(geometry.tlasIndex, flags);
          }
        }
      });

  updateVolumes.run();
  updateModels.run();

  return {};
}

auto Scene::Update(double deltaTime) const -> Error {
  Renderer::RendererInstance.GetLineDrawer().NewFrame();
  Renderer::RendererInstance.GetPrimitiveDrawer().NewFrame();

  world.progress(static_cast<float>(deltaTime));
  Renderer::GlobalRenderTargetManager.Update();
  DeferredManager::Instance.Update();

  return lastUpdateResult;
}

auto Scene::SetEnvironment(flecs::entity environment) -> void { currentEnvironment = environment; }

auto Scene::GetEnvironment() const -> flecs::entity { return currentEnvironment; }

auto LuaScene::Update(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));

  auto deltaTime = luaL_checknumber(state, 2);
  auto updateResult = scene->Update(deltaTime);
  if (Error::IsError(updateResult)) {
    return luaL_error(state, "%s", updateResult.ToString().c_str());
  }

  return 0;
}

auto LuaScene::UpdateDrawState(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));

  LUA_CK_ERR(scene->RefitAccelerationStructures(*GetCurrentGraphicsContext()));

  return 0;
}

auto LuaScene::DrawUiElement(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));

  auto drawResult = DrawEditorGUI(scene);
  if (Error::IsError(drawResult)) {
    return luaL_error(state, "%s", drawResult.ToString().c_str());
  }

  return 0;
}

auto LuaScene::SetEnvironment(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));
  auto *environment = LUA_CK_NULL(::LuaWrap::EntityFromLua(state, 2));

  scene->SetEnvironment(*environment);

  return 0;
}

const ::LuaWrap::LuaClass SceneLuaClass{
    .Name = "Scene",
    .Type = Scene::GetType(),
    .Methods =
        {
            {"drawUIElement", LuaScene::DrawUiElement},
            {"update", LuaScene::Update},
            {"updateDrawState", LuaScene::UpdateDrawState},
            {"newModel", LuaModel::Create},
            {"newShape", LuaShape::Create},
            {"newGeometry", LuaGeometry::Create},
            {"newDirectionalLight", LuaDirectionalLight::Create},
            {"newPointLight", LuaPointLight::Create},
            {"newSpotLight", LuaSpotLight::Create},
            {"newRectangleLight", LuaRectangleLight::Create},
            {"newSphereLight", LuaSphereLight::Create},
            {"newCamera", LuaCamera::Create},
            {"setEnvironment", LuaScene::SetEnvironment},
            {"newEnvironment", LuaEnvironment::Create},
            {"newLightProbe", Renderer::LuaLightProbe::Create},
            {"newVolume", Engine::LuaVolume::Create},
            {"newSphereSDF", Engine::LuaSDFSphere::Create},
            {"newBoxSDF", Engine::LuaSDFBox::Create},
            {"newCapsuleSDF", Engine::LuaSDFCapsule::Create},
            {"newCylinderSDF", Engine::LuaSDFCylinder::Create},
            {"newConeSDF", Engine::LuaSDFCone::Create},
            {"newSDFVisualiser", Engine::LuaSDFVisualiser::Create},
        },
    .Children = {},
};

} // namespace Engine