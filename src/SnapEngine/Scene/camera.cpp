
#include "camera.hpp"
#include "Graphics/Buffers/structured.hpp"
#include "Graphics/bufferformat.hpp"
#include "Graphics/draw.hpp"
#include "Graphics/graphics.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/renderState.hpp"
#include "Graphics/shader.hpp"
#include "Graphics/texture.hpp"
#include "Graphics/uniformWriter.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/Math/math.hpp"
#include "Modules/Math/matrix.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/Peripherals/keyboard.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/stackVector.hpp"
#include "Modules/window.hpp"
#include "Renderer/rendertargetManager.hpp"
#include "Renderer/shaderManager.hpp"
#include "Scene/displayName.hpp"
#include "Scene/environment.hpp"
#include "Scene/frustum.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "Scene/userdata.hpp"
#include "Scene/volume.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include "renderer.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <flecs.h>
#include <imgui.h>
#include <lauxlib.h>

#include <lualib.h>
#include <span>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Engine {

using namespace Graphics;

const std::vector<BufferComponent> CameraBufferComponents{
    Graphics::BufferComponent{.name = "ViewMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "InverseViewMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "ProjectionMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "InverseProjectionMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "ViewProjectionMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "InverseViewProjectionMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "RotationProjectionMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "InverseRotationProjectionMatrix", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .rowCount = 4},
    Graphics::BufferComponent{.name = "Position", .format = VK_FORMAT_R32G32B32_SFLOAT},
    Graphics::BufferComponent{.name = "Near", .format = VK_FORMAT_R32_SFLOAT},
    Graphics::BufferComponent{.name = "Far", .format = VK_FORMAT_R32_SFLOAT},
    Graphics::BufferComponent{.name = "NearMulFar", .format = VK_FORMAT_R32_SFLOAT},
    Graphics::BufferComponent{.name = "FarMinusNear", .format = VK_FORMAT_R32_SFLOAT},
    Graphics::BufferComponent{.name = "Settings", .format = VK_FORMAT_R32_UINT},
    Graphics::BufferComponent{.name = "Jitter", .format = VK_FORMAT_R32G32_SFLOAT},
    Graphics::BufferComponent{.name = "Frustum", .format = VK_FORMAT_R32G32B32A32_SFLOAT, .arraySize = 6},
};

const auto CameraBufferFormat = Graphics::BufferFormat(CameraBufferComponents);

struct CameraBufferStruct {
  Math::Matrix4x4 ViewMatrix;
  Math::Matrix4x4 InverseViewMatrix;
  Math::Matrix4x4 ProjectionMatrix;
  Math::Matrix4x4 InverseProjectionMatrix;
  Math::Matrix4x4 ViewProjectionMatrix;
  Math::Matrix4x4 InverseViewProjectionMatrix;
  Math::Matrix4x4 RotationProjectionMatrix;
  Math::Matrix4x4 InverseRotationProjectionMatrix;

  Math::Vec3 Position;
  float Near{};

  float Far{};
  float NearMulFar{};
  float FarMinusNear{};
  uint32_t Settings{};

  Math::Vec2 Jitter;
  Math::Uvec2 padding{};

  std::array<Math::Plane, 6> Frustum;
};

static constexpr std::array<Math::Vec2, 4> JitterPattern = {
    Math::Vec2{2.5F, 0.5F},
    Math::Vec2{0.5F, 1.5F},
    Math::Vec2{3.5F, 2.5F},
    Math::Vec2{1.5F, 3.5F},
};

auto Camera::Update(const Math::Matrix4x4 &worldMatrix) -> void {
  if (settings.DoPostProcessing) {
    Jitter = JitterPattern.at(Graphics::GetCurrentGraphicsContext()->currentFrame % JitterPattern.size());
    Jitter /= 4.0F; // NOLINT
    Jitter -= 0.5F; // NOLINT

    Jitter /= Math::Vec2(Dimensions);
  } else {
    Jitter = Math::Vec2(0.0F);
  }

  if (ProjectionDirty) {
    Matrices.ProjectionMatrix = Math::Matrix4x4::Perspective(VerticalFOVRad, AspectRatio, NearPlane, FarPlane);
    Matrices.InverseProjectionMatrix = Matrices.ProjectionMatrix.InverseTranspose();

    ProjectionDirty = false;
  }

  Matrices.ViewMatrix = worldMatrix.InverseTranspose();
  Matrices.InverseViewMatrix = worldMatrix;
  Matrices.RotationMatrix = Matrices.ViewMatrix.AsMatrix3x3();
  Matrices.InverseRotationMatrix = Matrices.RotationMatrix.Transpose();

  constexpr float kUvToNdcScale = 2.0F;

  // Jitter is stored in UV space; clip-space/NDC offset is twice that range.
  auto jitteredProjection = Matrices.ProjectionMatrix;
  jitteredProjection.At(0, 2) += Jitter.x * kUvToNdcScale;
  jitteredProjection.At(1, 2) += Jitter.y * kUvToNdcScale;

  Matrices.ViewProjectionMatrix = jitteredProjection * Matrices.ViewMatrix;
  Matrices.InverseViewProjectionMatrix = Matrices.ViewProjectionMatrix.InverseTranspose();
  Matrices.RotationProjectionMatrix = jitteredProjection * Matrices.RotationMatrix;
  Matrices.InverseRotationProjectionMatrix = Matrices.RotationProjectionMatrix.InverseTranspose();
}

void Camera::RegisterCameraSystems(Scene &scene) {
  auto cameraProjection =
      scene.world.system<Camera, Transform>().kind(flecs::PostUpdate).each([](flecs::entity entity, Camera &camera, Transform &transform) -> void {
        camera.Update(transform.GetWorldMatrix());
      });

  auto cameraFrustum = scene.world.system<Camera, Frustum>().kind(flecs::PostUpdate).each([](flecs::entity entity, Camera &camera, Frustum &frustum) -> void {
    frustum = Frustum::FromMatrices(camera.Matrices.ViewProjectionMatrix, camera.Matrices.InverseViewProjectionMatrix);
  });

  cameraFrustum.depends_on(cameraProjection);
}

auto Camera::Create(const Graphics::GraphicsContext &context, float verticalFOVDeg, Math::Uvec2 Dimensions, float near, float far) -> Result<Camera> {
  Camera camera;
  camera.VerticalFOVRad = Math::DegToRad(verticalFOVDeg);
  camera.Dimensions = Dimensions;
  camera.AspectRatio = static_cast<float>(Dimensions.x) / static_cast<float>(Dimensions.y);
  camera.NearPlane = near;
  camera.FarPlane = far;

  Graphics::StructuredBufferCreationInfo info{
      .memoryFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
      .usageFlags = static_cast<uint32_t>(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT) | static_cast<uint32_t>(VK_BUFFER_USAGE_TRANSFER_DST_BIT) |
                    static_cast<uint32_t>(VK_BUFFER_USAGE_TRANSFER_SRC_BIT),
      .debugName = "Camera Buffer",
  };

  camera.CameraBuffer = CHECK_RES(Graphics::StructuredBuffer::Create(context, CameraBufferFormat, 2, info));

  camera.ConfigureRendertargets();
  return camera;
}

auto Camera::ApplyPostProcessing(const Graphics::GraphicsContext &context) -> Error {
  auto shader = CHECK_RES(Renderer::RendererInstance.GetShaderManager().GetShader(Renderer::ShaderKey::PostProcessing));
  Graphics::RenderState::SetShader(shader);

  OwnedTextures.PostProcessed = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, Rendertargets.PostProcessed))->GetTexture();

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .texture = OwnedTextures.PostProcessed,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                             }}));

  [[likely]]
  if (OwnedTextures.BloomFinal.isValid()) {
    CHECK_ERR(shader->Send(context, "IncomingLight", settings.DebugVariance ? OwnedTextures.VariableRateModeDebug : OwnedTextures.BloomFinal));
  } else {
    // Bloom might be skipped in the case of a really tiny viewport
    CHECK_ERR(shader->Send(context, "IncomingLight", OwnedTextures.TAA));
  }

  auto &postProcessingConfig = GetPostProcessingConfig();
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "Temperature", postProcessingConfig.Temperature));
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "Tint", postProcessingConfig.Tint));
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "ApplyAGX", postProcessingConfig.ApplyAGX));
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "Contrast", postProcessingConfig.Contrast));
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "Saturation", postProcessingConfig.Saturation));
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "Vignette", postProcessingConfig.Vignette));
  CHECK_ERR(Graphics::UniformWriter::Send(shader, "Exposure", postProcessingConfig.Exposure));

  CHECK_ERR(Renderer::DrawFullScreen(context));

  if (OwnedTextures.BloomFinal.isValid()) {
    ERR_ASSERT(CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertarget(OwnedTextures.BloomFinal)));
  }

  return {};
}

auto Camera::RenderSkybox(const Graphics::GraphicsContext &context, const Environment &environment) -> Error {
  Graphics::RenderState::SetDepthMode(false, false, VK_COMPARE_OP_ALWAYS);

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {{
                                                                  .texture = OwnedTextures.IncomingLight,
                                                                  .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                              },
                                                              {
                                                                  .blendMode = Graphics::BlendmodeNone,
                                                                  .texture = OwnedTextures.Motion,
                                                                  .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                              }}));

  auto shader = CHECK_RES(Renderer::RendererInstance.GetShaderManager().GetShader(Renderer::ShaderKey::Skybox));

  CHECK_ERR(shader->Send(context, "DepthTexture", OwnedTextures.Depth));
  CHECK_ERR(shader->Send(context, "CameraData", {CameraBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(shader->Send(context, "SkyboxTexture", environment.SkyboxTexture));

  Graphics::RenderState::SetShader(shader);
  CHECK_ERR(Renderer::DrawFullScreen(context));

  return {};
}

auto Camera::FillSkybox(const Graphics::GraphicsContext &context, const Environment &environment) -> Error {
  Graphics::RenderState::SetDepthMode(false, false, VK_COMPARE_OP_ALWAYS);

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {{
                                                                 .texture = OwnedTextures.DirectLighting,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                             }}));

  auto shader = CHECK_RES(Renderer::RendererInstance.GetShaderManager().GetShader(Renderer::ShaderKey::FillSkybox));

  CHECK_ERR(shader->Send(context, "CameraData", {CameraBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(shader->Send(context, "SkyboxTexture", environment.SkyboxTexture));

  Graphics::RenderState::SetShader(shader);
  CHECK_ERR(Renderer::DrawFullScreen(context));

  return {};
}

auto Camera::UpdateClosestLightProbes(int max, std::vector<uint8_t> &data, Scene &scene) -> void {

  if (max <= 0) {
    return;
  }

  struct ProbeData {
    Renderer::LightProbe probe;
    Transform transform;
  };

  auto context = *Graphics::GetCurrentGraphicsContext();

  std::vector<std::pair<float, ProbeData>> probes;

  scene.world.each([&](flecs::entity entity, const Transform &transform, const Renderer::LightProbe &lightProbe) -> void {
    auto distanceSqr = (transform.GetPosition() - GetPosition()).LengthSqr();
    probes.emplace_back(distanceSqr, ProbeData{.probe = lightProbe, .transform = transform});
  });

  std::ranges::sort(probes, [](const auto &first, const auto &second) -> bool { return first.first < second.first; });

  for (int i = 0; i < std::min(max, static_cast<int>(probes.size())); ++i) {
    const auto &probeData = probes[i].second;
    probeData.probe.WriteToBuffer(data, i * Renderer::LightProbeBufferFormat.GetStride(), probeData.transform);
  }

  VisibleProbeCount = std::min(max, static_cast<int>(probes.size()));
}

auto Camera::ApplyLightProbes(const Graphics::GraphicsContext &context, Scene &scene) -> Error {

  Graphics::RenderState::PushDebugMarker("Apply Light Probes");

  constexpr int MaxLightProbes = 64;

  auto probeData = std::vector<uint8_t>(MaxLightProbes * Renderer::LightProbeBufferFormat.GetStride());

  UpdateClosestLightProbes(MaxLightProbes, probeData, scene);

  CHECK_ERR(Renderer::RendererInstance.GetLightProbeBuffer()->GetBuffer()->SetData(context, probeData));

  auto &textures = GetOwnedTextures();
  const auto &rendertargets = GetRendertargets();

  textures.Irradiance = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.Irradiance))->GetTexture();

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {{
                                                                  .blendMode = Graphics::BlendmodeAdditive,
                                                                  .texture = textures.DirectLighting,
                                                                  .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                              },
                                                              {
                                                                  .blendMode = Graphics::BlendmodeNone,
                                                                  .texture = textures.Irradiance,
                                                                  .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                              }}));

  auto shader = CHECK_RES(Renderer::RendererInstance.GetShaderManager().GetShader(Renderer::ShaderKey::ApplyEnvironmentMap));
  Graphics::RenderState::SetShader(shader);
  Graphics::RenderState::SetDepthMode(false, false, VK_COMPARE_OP_ALWAYS);
  Graphics::RenderState::SetCullMode(VK_CULL_MODE_NONE);

  auto &prefilterManager = Renderer::RendererInstance.GetPrefilterManager();
  CHECK_ERR(shader->Send(context, "CameraData", {CameraBuffer, Graphics::StorageBuffer::read}));
  CHECK_ERR(shader->Send(context, "IrradianceTextures", prefilterManager.GetIrradianceMaps()));
  CHECK_ERR(shader->Send(context, "SpecularTextures", prefilterManager.GetRadianceMaps()));

  CHECK_ERR(shader->Send(context, "LightProbes", {Renderer::RendererInstance.GetLightProbeBuffer(), Graphics::StorageTexture::read}));

  CHECK_ERR(Graphics::UniformWriter::Send(shader, "LightProbeCount", static_cast<uint32_t>(VisibleProbeCount)));

  CHECK_ERR(shader->Send(context, "AlbedoTexture", textures.Albedo));
  CHECK_ERR(shader->Send(context, "NormalTexture", textures.Normal));
  CHECK_ERR(shader->Send(context, "MaterialTexture", textures.Material));
  CHECK_ERR(shader->Send(context, "DepthTexture", textures.Depth));
  CHECK_ERR(shader->Send(context, "AmbientOcclusionTexture", textures.AmbientOcclusion));
  CHECK_ERR(shader->Send(context, "Meshes", {Renderer::RendererInstance.MeshBuffer, Graphics::StorageBuffer::read}))
  CHECK_ERR(shader->Send(context, "Materials", {Renderer::RendererInstance.GetMaterialsBuffer()->GetBuffer(), StorageBuffer::read}));
  CHECK_ERR(shader->Send(context, "SceneBVH", Renderer::RendererInstance.GetSceneTLAS()));

  CHECK_ERR(shader->Send(context, "DDGIRadiance", Renderer::RendererInstance.DDGIManager.RadianceAtlas));
  CHECK_ERR(shader->Send(context, "DDGIDepth", Renderer::RendererInstance.DDGIManager.DepthAtlas));
  CHECK_ERR(shader->Send(context, "Cascades", {Renderer::RendererInstance.DDGIManager.CascadeBuffer, StorageBuffer::read}));
  CHECK_ERR(shader->Send(context, "DDGIProbes", {Renderer::RendererInstance.DDGIManager.ProbeBuffer, StorageBuffer::read}));

  CHECK_ERR(Renderer::DrawFullScreen(context));

  Graphics::RenderState::PopDebugMarker();

  return {};
}

auto Camera::ApplyAmbientOcclusion(const Graphics::GraphicsContext &context) -> Error {
  Graphics::RenderState::PushDebugMarker("Ambient Occlusion");

  auto [width, height] = GetDimensions();

  auto &textures = GetOwnedTextures();
  const auto &rendertargets = GetRendertargets();
  auto &renderer = Renderer::RendererInstance;
  auto &shaderManager = renderer.GetShaderManager();

  textures.AmbientOcclusionSamples =
      CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.AmbientOcclusionSamples))->GetTexture();
  if (!textures.PreviousAmbientOcclusion.isValid()) {
    textures.PreviousAmbientOcclusion = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.AmbientOcclusion))->GetTexture();
  }

  auto frameRandomState = Math::Random(0, 255);

  auto ambientOcclusionShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::RTAO));
  CHECK_ERR(ambientOcclusionShader->Send(context, "DepthTexture", textures.Depth));
  CHECK_ERR(ambientOcclusionShader->Send(context, "NormalTexture", textures.Normal));
  CHECK_ERR(ambientOcclusionShader->Send(context, "BlueNoiseTexture", renderer.GetBlueNoiseTexture()));
  CHECK_ERR(ambientOcclusionShader->Send(context, "CameraData", {GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(ambientOcclusionShader->Send(context, "SceneBVH", renderer.GetSceneTLAS()));
  CHECK_ERR(ambientOcclusionShader->Send(context, "OutputTexture", {textures.AmbientOcclusionSamples, Graphics::StorageTexture::write}));
  CHECK_ERR(Graphics::UniformWriter::Send(ambientOcclusionShader, "FrameRandomState", frameRandomState));

  Graphics::RenderState::SetShader(ambientOcclusionShader);

  CHECK_ERR(DispatchWithin(context, Math::Uvec3(width, height, 1)));

  textures.AmbientOcclusion = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.AmbientOcclusion))->GetTexture();

  auto aoDenoiseShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::AO_Denoise));
  CHECK_ERR(aoDenoiseShader->Send(context, "DepthTexture", textures.Depth));
  CHECK_ERR(aoDenoiseShader->Send(context, "PreviousDepthTexture", textures.PreviousDepth));
  CHECK_ERR(aoDenoiseShader->Send(context, "MotionTexture", textures.Motion));
  CHECK_ERR(aoDenoiseShader->Send(context, "RayHitTexture", textures.AmbientOcclusionSamples));
  CHECK_ERR(aoDenoiseShader->Send(context, "CameraData", {GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(aoDenoiseShader->Send(context, "PreviousOutputTexture", textures.PreviousAmbientOcclusion));
  CHECK_ERR(aoDenoiseShader->Send(context, "OutputTexture", {textures.AmbientOcclusion, Graphics::StorageTexture::write}));

  Graphics::RenderState::SetShader(aoDenoiseShader);

  CHECK_ERR(Graphics::DispatchWithin(context, Math::Uvec3(width, height, 1)));

  Graphics::RenderState::PopDebugMarker();

  return {};
}

auto Camera::CalculateShadows(const Graphics::GraphicsContext &context) -> Error {
  RenderState::PushDebugMarker("Shadows");

  auto [width, height] = GetDimensions();

  auto &textures = GetOwnedTextures();
  const auto &rendertargets = GetRendertargets();
  auto &renderer = Renderer::RendererInstance;
  auto &shaderManager = renderer.GetShaderManager();

  using K = Renderer::ShaderKey;

  textures.ShadowHitFlags = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.ShadowHitFlags))->GetTexture();

  auto shadowPoint = CHECK_RES(shaderManager.GetShader(K::Shadows_Point));
  auto shadowSpot = CHECK_RES(shaderManager.GetShader(K::Shadows_Spot));
  auto shadowSphere = CHECK_RES(shaderManager.GetShader(K::Shadows_Sphere));
  auto shadowRectangle = CHECK_RES(shaderManager.GetShader(K::Shadows_Rectangle));
  auto shadowDenoise = CHECK_RES(shaderManager.GetShader(K::Shadows_Denoise));
  auto shadowsReset = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::Shadows_ClearHitFlags));
  CHECK_ERR(shadowsReset->Send(context, "OutputTexture", {textures.ShadowHitFlags, StorageBuffer::write}));

  auto shadowDirectional = CHECK_RES(shaderManager.GetShader(K::Shadows_Directional));
  CHECK_ERR(shadowDirectional->Send(context, "DepthTexture", textures.Depth));
  CHECK_ERR(shadowDirectional->Send(context, "NormalTexture", textures.Normal));

  auto frameRandomState = Math::Random(0, 255);
  CHECK_ERR(UniformWriter::Send(shadowDirectional, "FrameRandomState", frameRandomState));
  auto &blueNoiseTex = renderer.GetBlueNoiseTexture();

  // CHECK_ERR(shadowPoint->Send(context, "BlueNoiseTexture", blueNoiseTex));
  // CHECK_ERR(shadowSpot->Send(context, "BlueNoiseTexture", blueNoiseTex));
  // CHECK_ERR(shadowSphere->Send(context, "BlueNoiseTexture", blueNoiseTex));
  // CHECK_ERR(shadowRectangle->Send(context, "BlueNoiseTexture", blueNoiseTex));

  CHECK_ERR(shadowDirectional->Send(context, "SceneBVH", renderer.GetSceneTLAS()));
  CHECK_ERR(shadowDirectional->Send(context, "BlueNoiseTexture", blueNoiseTex));

  CHECK_ERR(renderer.BindLightBuffers(context, shadowDirectional));

  CHECK_ERR(UniformWriter::Send(shadowDirectional, "LayerOffset", 0U));
  CHECK_ERR(UniformWriter::Send(shadowDirectional, "LightIndex", 0U));
  CHECK_ERR(shadowDirectional->Send(context, "CameraData", {GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(shadowDirectional->Send(context, "OutputTexture", {textures.ShadowHitFlags, StorageBuffer::write}));

  Graphics::RenderState::SetShader(shadowsReset);

  CHECK_ERR(DispatchWithin(context, Math::Uvec3(width / 4, height / 4, 1)));

  RenderState::SetShader(shadowDirectional);

  CHECK_ERR(DispatchWithin(context, Math::Uvec3(width, height, 1)));

  textures.ShadowVisibility = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.ShadowVisibility))->GetTexture();

  if (!textures.PreviousShadowVisibility.isValid()) {
    textures.PreviousShadowVisibility = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.ShadowVisibility))->GetTexture();
  }

  CHECK_ERR(UniformWriter::Send(shadowDenoise, {"LayerOffset"}, 0U));
  CHECK_ERR(shadowDenoise->Send(context, "CameraData", {GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(shadowDenoise->Send(context, "OutputTexture", {textures.ShadowVisibility, StorageBuffer::write}));
  CHECK_ERR(shadowDenoise->Send(context, "MotionTexture", textures.Motion));
  CHECK_ERR(shadowDenoise->Send(context, "PreviousOutputTexture", textures.PreviousShadowVisibility));
  CHECK_ERR(shadowDenoise->Send(context, "RayHitTexture", textures.ShadowHitFlags));
  CHECK_ERR(shadowDenoise->Send(context, "DepthTexture", textures.Depth));
  CHECK_ERR(shadowDenoise->Send(context, "PreviousDepthTexture", textures.PreviousDepth));

  RenderState::SetShader(shadowDenoise);

  CHECK_ERR(DispatchWithin(context, Math::Uvec3(width, height, 1)));

  RenderState::PopDebugMarker();

  return {};
}

auto Camera::ApplyVolumetricLighting(const Graphics::GraphicsContext &context) -> Error {
  auto [width, height] = GetDimensions();

  auto &textures = GetOwnedTextures();
  const auto &rendertargets = GetRendertargets();
  auto &renderer = Renderer::RendererInstance;
  auto &shaderManager = renderer.GetShaderManager();
  auto &volumeManager = Renderer::RendererInstance.GetVolumeManager();

  textures.VolumetricLighting = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.VolumetricLighting))->GetTexture();

  Math::StackVector<Math::Uvec2, 4> offsets{{0, 0}, {1, 1}, {1, 0}, {0, 1}};
  Math::Uvec2 offset = offsets[context.currentFrame % 4U];

  if (HistoryInvalidated) {
    auto clearShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::Clear));

    CHECK_ERR(clearShader->Send(context, "ClearTexture", {textures.VolumetricLighting, StorageTexture::write}));
    CHECK_ERR(UniformWriter::Send(clearShader, "ClearValue", Math::Vec4(0.0, 0.0, 0.0, 1.0)));

    RenderState::SetShader(clearShader);

    CHECK_ERR(DispatchWithin(context, {width, height, 1}));
  }

  auto volumetricLightingShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::VolumetricLighting));
  CHECK_ERR(volumetricLightingShader->Send(context, "CameraData", {GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(UniformWriter::Send(volumetricLightingShader, "PixelOffset", offset));

  CHECK_ERR(volumetricLightingShader->Send(context, "OutputTexture", {textures.VolumetricLighting, StorageTexture::write}));
  CHECK_ERR(volumetricLightingShader->Send(context, "VolumeBVH", volumeManager.GetTLAS()));
  CHECK_ERR(volumetricLightingShader->Send(context, "Volumes", {volumeManager.GetVolumeInstanceData(), StorageBuffer::read}));
  CHECK_ERR(volumetricLightingShader->Send(context, "DepthTexture", textures.Depth));

  auto frameRandomState = Math::Random(0, 255);
  CHECK_ERR(Graphics::UniformWriter::Send(volumetricLightingShader, "FrameRandomState", frameRandomState));
  CHECK_ERR(renderer.BindLightBuffers(context, volumetricLightingShader));

  Graphics::RenderState::PushDebugMarker("Volumetrics");

  RenderState::SetShader(volumetricLightingShader);

  CHECK_ERR(DispatchWithin(context, Math::Uvec3(width / 2, height / 2, 1)));

  auto volumetricsWriteShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::WriteVolumetrics));
  CHECK_ERR(volumetricsWriteShader->Send(context, "Volumetrics", textures.VolumetricLighting));

  RenderState::SetShader(volumetricsWriteShader);
  CHECK_ERR(RenderState::SetRenderTargets(context, {{
                                                       .blendMode = BlendmodeAlphaPremultiplied,
                                                       .texture = textures.IncomingLight,
                                                       .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                   }}));

  CHECK_ERR(Renderer::DrawFullScreen(context));
  Graphics::RenderState::PopDebugMarker();

  ERR_ASSERT(CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertarget(textures.VolumetricLighting)));

  return {};
}

auto Camera::ApplyLighting(const Graphics::GraphicsContext &context, Scene &scene) -> Error {
  auto [width, height] = GetDimensions();

  auto &textures = GetOwnedTextures();
  const auto &rendertargets = GetRendertargets();
  auto &renderer = Renderer::RendererInstance;
  auto &shaderManager = renderer.GetShaderManager();

  Graphics::RenderState::PushDebugMarker("Lighting");

  auto lightingShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::SimpleLighting));
  CHECK_ERR(lightingShader->Send(context, "CameraData", {GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(lightingShader->Send(context, "AlbedoTexture", textures.Albedo));
  CHECK_ERR(lightingShader->Send(context, "MaterialTexture", textures.Material));
  CHECK_ERR(lightingShader->Send(context, "EmissiveTexture", textures.Emissive));

  auto sendInfo = [&](const Ref<Shader> &shader) -> Error {
    CHECK_ERR(shader->Send(context, "NormalTexture", textures.Normal));
    CHECK_ERR(shader->Send(context, "DepthTexture", textures.Depth));

    return {};
  };

  CHECK_ERR(sendInfo(lightingShader));
  CHECK_ERR(renderer.BindLightBuffers(context, lightingShader));

  ERR_ASSERT(CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertargets(
      {textures.PreviousShadowVisibility, textures.ShadowHitFlags, textures.AmbientOcclusionSamples, textures.PreviousAmbientOcclusion})));

  textures.PreviousShadowVisibility = textures.ShadowVisibility;
  textures.PreviousAmbientOcclusion = textures.AmbientOcclusion;

  RenderState::SetShader(lightingShader);
  CHECK_ERR(lightingShader->Send(context, "ShadowVisibilityTexture", textures.ShadowVisibility));

  textures.DirectLighting = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.DirectLighting))->GetTexture();

  CHECK_ERR(RenderState::SetRenderTargets(context, {{
                                                       .texture = textures.DirectLighting,
                                                       .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, // TODO: Set back to don't care
                                                   }}));

  RenderState::SetWindingOrder(VK_FRONT_FACE_CLOCKWISE);

  CHECK_ERR(Renderer::DrawFullScreen(context));

  // TODO: Remove Normals, Motion and Material here once we need them for post-processing effects
  ERR_ASSERT(CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertargets({
      textures.Albedo,
      textures.Normal,
      textures.Material,
      textures.Emissive,
      textures.Motion,
  })));

  OwnedTextures.IncomingLight = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, Rendertargets.IncomingLight))->GetTexture();

  CHECK_ERR(ApplyLightProbes(context, scene));

  Graphics::RenderState::SetShader({});
  Graphics::RenderState::SetDepthMode(false, false, VK_COMPARE_OP_ALWAYS);
  Graphics::RenderState::SetCullMode(VK_CULL_MODE_NONE);

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .blendMode = Graphics::BlendmodeNone,
                                                                 .texture = OwnedTextures.IncomingLight,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                             }}));

  CHECK_ERR(Graphics::Draw(context, OwnedTextures.DirectLighting));

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .blendMode = Graphics::BlendmodeAdditive,
                                                                 .texture = OwnedTextures.IncomingLight,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                             }}));

  CHECK_ERR(Graphics::Draw(context, OwnedTextures.Irradiance));

  textures.ShadowVisibility.reset();
  textures.AmbientOcclusion.reset();

  Graphics::RenderState::PopDebugMarker();

  return {};
}

auto Camera::ReleaseRendertargets() -> Error {
  auto &manager = Renderer::GlobalRenderTargetManager;

  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Depth));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.PreviousDepth));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Normal));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Albedo));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Material));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Emissive));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Motion));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.IncomingLight));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.TAA));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.PreviousTAA));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.DirectLighting));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.Irradiance));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.PostProcessed));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.BloomFinal));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.BloomDownsampleChain));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.ShadowVisibility));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.PreviousShadowVisibility));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.ShadowHitFlags));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.AmbientOcclusion));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.PreviousAmbientOcclusion));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.AmbientOcclusionSamples));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.VolumetricLighting));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.VariableRateMode));
  CHECK_RES(manager.ReleaseRendertarget(OwnedTextures.VariableRateModeDebug));

  OwnedTextures = AllocatedTextures();

  return {};
}

auto Camera::CalculateVariance(const GraphicsContext &context) -> Error {
  auto [width, height] = GetDimensions();

  auto &textures = GetOwnedTextures();
  const auto &rendertargets = GetRendertargets();
  auto &renderer = Renderer::RendererInstance;
  auto &shaderManager = renderer.GetShaderManager();

  auto varianceShader = CHECK_RES(shaderManager.GetShader(Renderer::ShaderKey::Variance));

  OwnedTextures.VariableRateMode = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.VariableRateMode))->GetTexture();
  OwnedTextures.VariableRateModeDebug =
      CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, rendertargets.VariableRateModeDebug))->GetTexture();

  CHECK_ERR(UniformWriter::Send(varianceShader, "AlbedoWeights", settings.AlbedoWeights));
  CHECK_ERR(UniformWriter::Send(varianceShader, "MaterialWeights", settings.MaterialWeights));
  CHECK_ERR(UniformWriter::Send(varianceShader, "NormalWeight", settings.NormalWeight));
  CHECK_ERR(UniformWriter::Send(varianceShader, "DistanceWeights", settings.DistanceWeights));
  CHECK_ERR(UniformWriter::Send(varianceShader, "VarianceThreshold", settings.VarianceThreshold));

  CHECK_ERR(varianceShader->Send(context, "AlbedoTexture", OwnedTextures.Albedo));
  CHECK_ERR(varianceShader->Send(context, "DepthTexture", OwnedTextures.Depth));
  CHECK_ERR(varianceShader->Send(context, "NormalTexture", OwnedTextures.Normal));
  CHECK_ERR(varianceShader->Send(context, "MaterialTexture", OwnedTextures.Material));
  CHECK_ERR(varianceShader->Send(context, "VRCSModeTexture", {OwnedTextures.VariableRateMode, StorageTexture::write}));
  CHECK_ERR(varianceShader->Send(context, "VRCSModeDebugTexture", {OwnedTextures.VariableRateModeDebug, StorageTexture::write}));
  CHECK_ERR(varianceShader->Send(context, "CameraData", {GetBuffer(), StorageBuffer::read}))

  RenderState::SetShader(varianceShader);

  CHECK_ERR(DispatchWithin(context, {width, height, 1}));

  return {};
}

// NOLINTNEXTLINE
auto Camera::Render(const Graphics::GraphicsContext &context, Scene &scene, const std::vector<uint32_t> *drawList) -> Error {
  ZoneScoped;

  CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertargets({
      OwnedTextures.DirectLighting,
      OwnedTextures.PreviousDepth,
      OwnedTextures.Normal,
      OwnedTextures.Albedo,
      OwnedTextures.Material,
      OwnedTextures.Emissive,
      OwnedTextures.Motion,
      OwnedTextures.Irradiance,
  }));

  if (HistoryInvalidated) {
    CHECK_ERR(ReleaseRendertargets());
  }

  OwnedTextures.PreviousDepth = OwnedTextures.Depth;

  const auto &frustum = GetFrustum();

  CHECK_ERR(scene.RunPreRenderCommands(context));
  CHECK_ERR(scene.PrepareDrawLists(context, frustum, *this, drawList));

  CHECK_ERR(Renderer::RendererInstance.DDGIManager.Update(context));

  Graphics::RenderState::PushDebugMarker("Draw Models");

  CHECK_ERR(scene.DrawOpaqueModels(context, *this));

  if (settings.DepthOnly) {
    return {};
  }

  if (!OwnedTextures.PreviousDepth.isValid()) {
    OwnedTextures.PreviousDepth = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, Rendertargets.Depth))->GetTexture();
  }

  Graphics::RenderState::PopDebugMarker();
  Graphics::RenderState::PushDebugMarker("Apply lighting");

  // CHECK_ERR(CalculateVariance(context));
  CHECK_ERR(ApplyAmbientOcclusion(context));
  CHECK_ERR(CalculateShadows(context));
  CHECK_ERR(ApplyLighting(context, scene));

  const auto &entity = scene.currentEnvironment;
  if (entity.is_valid()) {
    const auto *environment = entity.try_get<Environment>();

    if (environment != nullptr) {
      Graphics::RenderState::PushDebugMarker("Render Skybox");

      CHECK_ERR(RenderSkybox(context, *environment));

      Graphics::RenderState::PopDebugMarker();
    }
  }

  if (!settings.ForceOpaque) {
    CHECK_ERR(scene.DrawTransparentModels(context, *this));
  }

  if (scene.world.count<Volume>() > 0) {
    CHECK_ERR(ApplyVolumetricLighting(context)); // TODO: Skip if not volumes present / visible?
  }

  Graphics::RenderState::PopDebugMarker();

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                  .blendMode = Graphics::DefaultBlendMode,
                                                                  .texture = OwnedTextures.IncomingLight,
                                                                  .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                              },
                                                              Graphics::RenderState::RenderTarget{
                                                                  .texture = OwnedTextures.Depth,
                                                                  .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                              }}));

  if (settings.DrawPrimitives) {
    RenderState::SetCullMode(VK_CULL_MODE_NONE);
    Graphics::RenderState::PushDebugMarker("Draw Primitives");
    CHECK_ERR(Renderer::RendererInstance.GetLineDrawer().Render(context, *this));
    CHECK_ERR(Renderer::RendererInstance.GetPrimitiveDrawer().Render(context, *this));
    Graphics::RenderState::PopDebugMarker();
  }

  Graphics::RenderState::PushDebugMarker("Temporal Anti-Aliasing");

  auto taaShader = CHECK_RES(Renderer::RendererInstance.GetShaderManager().GetShader(Renderer::ShaderKey::TAA));

  OwnedTextures.TAA = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, Rendertargets.TemporalAntiAliasing))->GetTexture();

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {{
                                                                 .blendMode = Graphics::BlendmodeNone,
                                                                 .texture = OwnedTextures.TAA,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                             }}));

  if (!OwnedTextures.PreviousTAA.isValid()) {
    OwnedTextures.PreviousTAA = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, Rendertargets.TemporalAntiAliasing))->GetTexture();
  }

  Graphics::RenderState::SetShader(taaShader);
  CHECK_ERR(taaShader->Send(context, {"IncomingLight"}, OwnedTextures.IncomingLight));
  CHECK_ERR(taaShader->Send(context, {"PreviousIncomingLight"}, OwnedTextures.PreviousTAA));
  CHECK_ERR(taaShader->Send(context, {"MotionTexture"}, OwnedTextures.Motion));
  CHECK_ERR(taaShader->Send(context, {"CameraData"}, {CameraBuffer, StorageBuffer::read}));

  CHECK_ERR(Renderer::DrawFullScreen(context));

  ERR_ASSERT(CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertarget(OwnedTextures.PreviousTAA)));

  OwnedTextures.PreviousTAA = OwnedTextures.TAA;

  Graphics::RenderState::PopDebugMarker();

  if (settings.DoPostProcessing) {
    Graphics::RenderState::PushDebugMarker("Apply Bloom");
    CHECK_ERR(Renderer::RendererInstance.GetBloomManager().ApplyBloom(context, *this));
    Graphics::RenderState::PopDebugMarker();

    Graphics::RenderState::PushDebugMarker("Apply Post Processing");
    CHECK_ERR(ApplyPostProcessing(context));
    Graphics::RenderState::PopDebugMarker();
  }

  // ERR_ASSERT(CHECK_RES(Renderer::GlobalRenderTargetManager.ReleaseRendertargets({
  //     OwnedTextures.VariableRateMode,
  //     OwnedTextures.VariableRateModeDebug,
  // })));

  HistoryInvalidated = false;

  return {};
}

auto Camera::RenderSkyboxOnly(const Graphics::GraphicsContext &context, const Environment &environment) -> Error {
  OwnedTextures.DirectLighting = CHECK_RES(Renderer::GlobalRenderTargetManager.GetRendertarget(context, Rendertargets.DirectLighting))->GetTexture();

  CHECK_ERR(FillSkybox(context, environment));

  HistoryInvalidated = false;
  return {};
}

auto Camera::ConfigureRendertargets() -> void {
  // Default clamp = edge
  // Default border color = white

  Rendertargets.Depth = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_D32_SFLOAT,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.Normal = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_A2R10G10B10_UNORM_PACK32,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.Albedo = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_A2R10G10B10_UNORM_PACK32,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.Material = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R8G8B8A8_UNORM,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.Emissive = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.Motion = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R16G16_SNORM,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.IncomingLight = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.DirectLighting = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.Irradiance = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.PostProcessed = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_A2R10G10B10_UNORM_PACK32,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_LINEAR,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.BloomDownsampleChain = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .requiresMipmaps = true,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_LINEAR,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.ShadowVisibility = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .arrayLayers = 16,
      .format = VK_FORMAT_R8_UNORM,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.ShadowHitFlags = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R32_UINT,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.AmbientOcclusion = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R8G8_UNORM,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.AmbientOcclusionSamples = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R8_UNORM,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.TemporalAntiAliasing = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_B10G11R11_UFLOAT_PACK32,
      .minFilter = VK_FILTER_LINEAR,
      .magFilter = VK_FILTER_LINEAR,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_LINEAR,
      .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
  };

  Rendertargets.VolumetricLighting = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R16G16B16A16_SFLOAT,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
  };

  Rendertargets.VariableRateMode = Renderer::RendertargetDescriptor{
      .size = Utils::CeilDiv(Dimensions, 2),
      .format = VK_FORMAT_R8_UINT,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
  };

  Rendertargets.VariableRateModeDebug = Renderer::RendertargetDescriptor{
      .size = Dimensions,
      .format = VK_FORMAT_R8G8B8A8_UNORM,
      .minFilter = VK_FILTER_NEAREST,
      .magFilter = VK_FILTER_NEAREST,
      .mipFilter = VK_SAMPLER_MIPMAP_MODE_NEAREST,
      .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT,
  };
}

[[nodiscard]] auto Camera::Project(Math::Vec3 position) const -> Math::Vec3 {
  Math::Vec4 clip = Matrices.ViewProjectionMatrix.Transpose() * Math::Vec4(position, 1.0F);
  clip /= clip.w;
  clip *= 0.5F;
  clip += 0.5F;
  return Math::Vec3(clip);
}

[[nodiscard]] auto Camera::InverseProject(Math::Vec3 uvs) const -> Math::Vec3 {
  uvs *= 2.0F;
  uvs -= 1.0F;
  Math::Vec4 world = Matrices.InverseViewProjectionMatrix.Transpose() * Math::Vec4(uvs, 1.0F);
  world /= world.w;
  return Math::Vec3(world);
}

[[nodiscard]] auto Camera::InverseProject_Rotation(Math::Vec3 uvs) const -> Math::Vec3 {
  uvs *= 2.0F;
  uvs -= 1.0F;
  Math::Vec4 world = Matrices.InverseRotationProjectionMatrix.Transpose() * Math::Vec4(uvs, 1.0F);
  world /= world.w;
  return Math::Vec3(world);
}

[[nodiscard]] auto Camera::GetRay(Math::Vec2 uvs) const -> Math::Ray { return Math::Ray(GetPosition(), InverseProject_Rotation(Math::Vec3{uvs, 1.0F})); }

[[nodiscard]] auto Camera::GetForward() const -> Math::Vec3 {
  return Math::Vec3{-Matrices.ViewMatrix.At(2, 0), -Matrices.ViewMatrix.At(2, 1), -Matrices.ViewMatrix.At(2, 2)};
}

[[nodiscard]] auto Camera::GetUp() const -> Math::Vec3 {
  return Math::Vec3{Matrices.ViewMatrix.At(1, 0), Matrices.ViewMatrix.At(1, 1), Matrices.ViewMatrix.At(1, 2)};
}

[[nodiscard]] auto Camera::GetRight() const -> Math::Vec3 {
  return Math::Vec3{Matrices.ViewMatrix.At(0, 0), Matrices.ViewMatrix.At(0, 1), Matrices.ViewMatrix.At(0, 2)};
}

[[nodiscard]] auto Camera::GetPosition() const -> Math::Vec3 {
  return Math::Vec3{Matrices.InverseViewMatrix.At(3, 0), Matrices.InverseViewMatrix.At(3, 1), Matrices.InverseViewMatrix.At(3, 2)};
}

auto Camera::WriteToBuffer() const -> Error {
  auto context = *Graphics::GetCurrentGraphicsContext();

  assert(sizeof(CameraBufferStruct) == CameraBuffer->GetStride());

  CHECK_ERR(CameraBuffer->GetBuffer()->CopyTo(context, *CameraBuffer->GetBuffer(), 0, sizeof(CameraBufferStruct), sizeof(CameraBufferStruct)));

  uint32_t settingsBitmask{};
  settingsBitmask |= 0U; // Projection type
  settingsBitmask |= static_cast<uint32_t>(HistoryInvalidated) << 1U;
  settingsBitmask |= static_cast<uint32_t>(settings.SpecularEnabled) << 2U;
  settingsBitmask |= static_cast<uint32_t>(settings.DepthOnly) << 3U;
  settingsBitmask |= static_cast<uint32_t>(settings.ForceOpaque) << 4U;

  auto data = CameraBufferStruct{
      .ViewMatrix = Matrices.ViewMatrix,
      .InverseViewMatrix = Matrices.InverseViewMatrix,
      .ProjectionMatrix = Matrices.ProjectionMatrix,
      .InverseProjectionMatrix = Matrices.InverseProjectionMatrix,
      .ViewProjectionMatrix = Matrices.ViewProjectionMatrix,
      .InverseViewProjectionMatrix = Matrices.InverseViewProjectionMatrix,
      .RotationProjectionMatrix = Matrices.RotationProjectionMatrix,
      .InverseRotationProjectionMatrix = Matrices.InverseRotationProjectionMatrix,
      .Position = GetPosition(),
      .Near = NearPlane,
      .Far = FarPlane,
      .NearMulFar = NearPlane * FarPlane,
      .FarMinusNear = FarPlane - NearPlane,
      .Settings = settingsBitmask,
      .Jitter = Jitter,
      .Frustum = GetFrustum().GetPlanes(),
  };

  const auto *uint8Ptr = reinterpret_cast<const uint8_t *>(&data); // NOLINT
  auto span = std::span<const uint8_t>(uint8Ptr, sizeof(CameraBufferStruct));

  return CameraBuffer->GetBuffer()->SetData(context, span);
}

auto Camera::GetFrustum() const -> Frustum { return Frustum::FromMatrices(Matrices.ViewProjectionMatrix, Matrices.InverseViewProjectionMatrix); }

// NOLINTBEGIN
auto Camera::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  const int MinFOV = 1;
  const int MaxFOV = 175;
  const float MinPlane = 0.01F;
  const float MaxPlane = 10000.0F;

  ImGui::SeparatorText("Camera Settings");
  float fovDeg = Math::RadToDeg(VerticalFOVRad);
  bool edited = false;
  if (ImGui::DragFloat("Vertical FOV", &fovDeg, 1.0F, MinFOV, MaxFOV)) {
    VerticalFOVRad = Math::DegToRad(fovDeg);
    edited = true;
  }

  edited = edited || ImGui::DragFloat("Near Plane", &NearPlane, 1.0F, MinPlane, MaxPlane);
  edited = edited || ImGui::DragFloat("Far Plane", &FarPlane, 1.0F, MinPlane, MaxPlane);

  FarPlane = std::max(FarPlane, NearPlane + 1.0F);

  if (edited) {
    ProjectionDirty = true;
  }

  ImGui::SeparatorText("Post Processing Settings");
  auto &config = GetPostProcessingConfig();
  ImGui::Checkbox("AGX", &config.ApplyAGX);
  ImGui::DragFloat("Temperature", &config.Temperature, 0.1F, -100.0F, 100.0F);
  ImGui::DragFloat("Tint", &config.Tint, 0.1F, -100.0F, 100.0F);
  ImGui::DragFloat("Contrast", &config.Contrast, 0.01F, 0.0F, 10.0F);
  ImGui::DragFloat("Saturation", &config.Saturation, 0.01F, 0.0F, 10.0F);
  ImGui::DragFloat("Vignette", &config.Vignette, 0.01F, 0.0F, 10.0F);
  ImGui::DragFloat("Exposure", &config.Exposure, 0.01F, 0.0F, 10.0F);

  ImGui::DragFloat3("Albedo Variance Weight", settings.AlbedoWeights.Ptr(), 0.01);
  ImGui::DragFloat3("Material Variance Weight", settings.MaterialWeights.Ptr(), 0.01);
  ImGui::DragFloat("Distance Variance Weight", &settings.DistanceWeights, 0.01);
  ImGui::DragFloat("Normal Variance Weight", &settings.NormalWeight, 0.01);
  ImGui::DragFloat("Variance Threshold", &settings.VarianceThreshold, 0.001);
  ImGui::Checkbox("Toggle Variance debug", &settings.DebugVariance);
}
// NOLINTEND

// MARK: Lua Camera

// scene:newCamera(name, verticalFOV, width, height, near, far)
auto LuaCamera::Create(lua_State *state) -> int {
  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 1));

  auto context = *Graphics::GetCurrentGraphicsContext();

  const auto *name = luaL_optstring(state, 2, "Camera");
  const auto fov = luaL_optscalar(state, 3, 60.0);
  const auto width = luaL_optint(state, 4, Window::GetWidth(context.sdlWindow));
  const auto height = luaL_optint(state, 5, Window::GetHeight(context.sdlWindow));
  const auto near = luaL_optscalar(state, 6, 0.1F);
  const auto far = luaL_optscalar(state, 7, 1000.0F);

  luaL_checktype(state, 8, LUA_TTABLE);
  lua_getfield(state, 8, "postprocessing");
  const auto doPostprocessing = luaL_optboolean(state, -1, true);
  lua_pop(state, 1);

  lua_getfield(state, 8, "primitives");
  const auto drawPrimitives = luaL_optboolean(state, -1, false);
  lua_pop(state, 1);

  auto camera = LUA_CK_RES(Camera::Create(context, fov, {static_cast<uint32_t>(width), static_cast<uint32_t>(height)}, near, far));
  camera.settings.DoPostProcessing = doPostprocessing;
  camera.settings.DrawPrimitives = drawPrimitives;

  auto entity = scene->world.entity();
  entity.set<Camera>(camera);
  entity.add<Frustum>();
  entity.add<Transform>();
  entity.add<Userdata>();
  entity.set<DisplayName>({luaL_optstring(state, 2, "Camera")});

  auto luaCamera = Ref<LuaCamera>::Make(entity);

  ::LuaWrap::PushObject(state, LuaCamera::GetType(), luaCamera.get());
  return 1;
}

auto LuaCamera::SetAspectRatio(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  camera->SetAspectRatio(luaL_checkscalar(state, 2));

  return 0;
}

auto LuaCamera::SetVerticalFOV(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  camera->SetVerticalFOV(luaL_checkscalar(state, 2));

  return 0;
}

auto LuaCamera::SetNearPlane(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  camera->SetNearPlane(luaL_checkscalar(state, 2));

  return 0;
}

auto LuaCamera::SetFarPlane(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  camera->SetFarPlane(luaL_checkscalar(state, 2));

  return 0;
}

auto LuaCamera::GetAspectRatio(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  lua_pushnumber(state, camera->GetAspectRatio());
  return 1;
}

auto LuaCamera::GetVerticalFOV(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  lua_pushnumber(state, camera->GetVerticalFOV());
  return 1;
}

auto LuaCamera::GetNearPlane(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  lua_pushnumber(state, camera->GetNearPlane());
  return 1;
}

auto LuaCamera::GetFarPlane(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  lua_pushnumber(state, camera->GetFarPlane());
  return 1;
}

auto LuaCamera::GetBuffer(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  ::LuaWrap::PushObject(state, Graphics::StructuredBuffer::GetType(), camera->GetBuffer().get());
  return 1;
}

auto LuaCamera::Render(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  auto scene = LUA_CK_NULL(::LuaWrap::ObjectFromLua<Scene>(state, 2));
  auto context = *Graphics::GetCurrentGraphicsContext();

  LUA_CK_ERR(camera->Render(context, *scene, {}));

  return 0;
}

auto LuaCamera::GetRendertarget(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  auto context = *Graphics::GetCurrentGraphicsContext();

  const auto *name = luaL_checkstring(state, 2);

  const std::unordered_map<std::string_view, Ref<Graphics::Texture> Camera::AllocatedTextures::*> allocatedTextureMap = {
      {"Depth", &Camera::AllocatedTextures::Depth},
      {"Normal", &Camera::AllocatedTextures::Normal},
      {"Albedo", &Camera::AllocatedTextures::Albedo},
      {"Material", &Camera::AllocatedTextures::Material},
      {"Emissive", &Camera::AllocatedTextures::Emissive},
      {"Motion", &Camera::AllocatedTextures::Motion},
      {"IncomingLight", &Camera::AllocatedTextures::IncomingLight},
      {"TAA", &Camera::AllocatedTextures::TAA},
      {"PreviousTAA", &Camera::AllocatedTextures::PreviousTAA},
      {"DirectLighting", &Camera::AllocatedTextures::DirectLighting},
      {"Irradiance", &Camera::AllocatedTextures::Irradiance},
      {"PostProcessed", &Camera::AllocatedTextures::PostProcessed},
  };

  auto iter = allocatedTextureMap.find(name);
  if (iter == allocatedTextureMap.end()) {
    return luaL_error(state, "Invalid rendertarget name: %s", name);
  }

  auto &texture = camera->OwnedTextures.*(iter->second);

  ::LuaWrap::PushObject(state, Graphics::Texture::GetType(), texture.get());
  return 1;
}

auto LuaCamera::GetDimensions(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  const auto &size = camera->GetDimensions();

  lua_pushinteger(state, size.x);
  lua_pushinteger(state, size.y);
  return 2;
}

auto LuaCamera::SetDimensions(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  auto *camera = LUA_CK_NULL(obj->entity.try_get_mut<Camera>());

  const auto width = luaL_checkinteger(state, 2);
  const auto height = luaL_checkinteger(state, 3);

  camera->SetDimensions({static_cast<uint32_t>(width), static_cast<uint32_t>(height)});

  return 0;
}

auto LuaCamera::GetWidth(lua_State *state) -> int {
  auto obj = LUA_CK_NULL(::LuaWrap::ObjectFromLua<LuaCamera>(state, 1));
  const auto *camera = LUA_CK_NULL(obj->entity.try_get<Camera>());

  const auto &size = camera->GetDimensions();

  lua_pushinteger(state, size.x);
  return 1;
}

auto LuaCamera::GetHeight(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));

  const auto &size = camera->GetDimensions();

  lua_pushinteger(state, size.y);
  return 1;
}

auto LuaCamera::SetWidth(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));

  const auto width = luaL_checkinteger(state, 2);
  const auto &size = camera->GetDimensions();

  camera->SetDimensions({static_cast<uint32_t>(width), size.y});

  return 0;
}

auto LuaCamera::SetHeight(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));

  const auto height = luaL_checkinteger(state, 2);
  const auto &size = camera->GetDimensions();

  camera->SetDimensions({size.x, static_cast<uint32_t>(height)});

  return 0;
}

const std::unordered_map<std::string_view, bool Camera::PersistentTextureSettings::*> persistentTextureMap = {
    {"Depth", &Camera::PersistentTextureSettings::Depth},
    {"PreviousDepth", &Camera::PersistentTextureSettings::PreviousDepth},
    {"Normal", &Camera::PersistentTextureSettings::Normal},
    {"Albedo", &Camera::PersistentTextureSettings::Albedo},
    {"Material", &Camera::PersistentTextureSettings::Material},
    {"Emissive", &Camera::PersistentTextureSettings::Emissive},
    {"Motion", &Camera::PersistentTextureSettings::Motion},
    {"IncomingLight", &Camera::PersistentTextureSettings::IncomingLight},
    {"TAA", &Camera::PersistentTextureSettings::TAA},
    {"PreviousTAA", &Camera::PersistentTextureSettings::PreviousTAA},
    {"DirectLighting", &Camera::PersistentTextureSettings::DirectLighting},
    {"Irradiance", &Camera::PersistentTextureSettings::Irradiance},
    {"PostProcessed", &Camera::PersistentTextureSettings::PostProcessed},
    {"BloomFinal", &Camera::PersistentTextureSettings::BloomFinal},
    {"BloomDownsampleChain", &Camera::PersistentTextureSettings::BloomDownsampleChain},
    {"ShadowVisibility", &Camera::PersistentTextureSettings::ShadowVisibility},
    {"PreviousShadowVisibility", &Camera::PersistentTextureSettings::PreviousShadowVisibility},
    {"ShadowHitFlags", &Camera::PersistentTextureSettings::ShadowHitFlags},
    {"AmbientOcclusion", &Camera::PersistentTextureSettings::AmbientOcclusion},
    {"PreviousAmbientOcclusion", &Camera::PersistentTextureSettings::PreviousAmbientOcclusion},
    {"AmbientOcclusionSamples", &Camera::PersistentTextureSettings::AmbientOcclusionSamples},
    {"VolumetricLighting", &Camera::PersistentTextureSettings::VolumetricLighting},
};

auto LuaCamera::GetPersistentTextureSettings(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));

  const auto &settings = camera->GetPersistentTextureSettings();

  lua_newtable(state);

  for (const auto &[name, ptr] : persistentTextureMap) {
    lua_pushstring(state, name.data());
    lua_pushboolean(state, static_cast<int>(settings.*ptr));
    lua_settable(state, -3);
  }

  return 1;
}

auto LuaCamera::SetPersistentTextureSettings(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));

  Camera::PersistentTextureSettings newSettings;

  luaL_checktype(state, 2, LUA_TTABLE);

  for (const auto &[name, ptr] : persistentTextureMap) {
    lua_pushstring(state, name.data());
    lua_gettable(state, 2);
    if (lua_isboolean(state, -1)) {
      newSettings.*ptr = static_cast<bool>(lua_toboolean(state, -1));
    }
    lua_pop(state, 1);
  }

  camera->SetPersistentTextureSettings(newSettings);

  return 0;
}

auto LuaCamera::GetRotationMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.RotationMatrix.ToLua(state);
}

auto LuaCamera::GetInverseRotationMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.InverseRotationMatrix.ToLua(state);
}

auto LuaCamera::GetViewMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.ViewMatrix.ToLua(state);
}

auto LuaCamera::GetInverseViewMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.InverseViewMatrix.ToLua(state);
}

auto LuaCamera::GetProjectionMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.ProjectionMatrix.ToLua(state);
}

auto LuaCamera::GetInverseProjectionMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.InverseProjectionMatrix.ToLua(state);
}

auto LuaCamera::GetViewProjectionMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.ViewProjectionMatrix.ToLua(state);
}

auto LuaCamera::GetInverseViewProjectionMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.InverseViewProjectionMatrix.ToLua(state);
}

auto LuaCamera::GetRotationProjectionMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.RotationProjectionMatrix.ToLua(state);
}

auto LuaCamera::GetInverseRotationProjectionMatrix(lua_State *state) -> int {
  auto *camera = LUA_CK_RES(::LuaWrap::ComponentFromLua<Camera>(state, 1));
  return camera->Matrices.InverseRotationProjectionMatrix.ToLua(state);
}

auto GetLuaCameraClass() -> ::LuaWrap::LuaClass {
  const ::LuaWrap::LuaClass LuaCameraClass = {.Name = "Camera",
                                              .Type = LuaCamera::GetType(),
                                              .Methods =
                                                  {
                                                      {"getAspectRatio", LuaCamera::GetAspectRatio},
                                                      {"setAspectRatio", LuaCamera::SetAspectRatio},
                                                      {"getVerticalFOV", LuaCamera::GetVerticalFOV},
                                                      {"setVerticalFOV", LuaCamera::SetVerticalFOV},
                                                      {"getNearPlane", LuaCamera::GetNearPlane},
                                                      {"setNearPlane", LuaCamera::SetNearPlane},
                                                      {"getFarPlane", LuaCamera::GetFarPlane},
                                                      {"setFarPlane", LuaCamera::SetFarPlane},
                                                      {"getBuffer", LuaCamera::GetBuffer},
                                                      {"render", LuaCamera::Render},
                                                      {"getRendertarget", LuaCamera::GetRendertarget},
                                                      {"getDimensions", LuaCamera::GetDimensions},
                                                      {"setDimensions", LuaCamera::SetDimensions},
                                                      {"getWidth", LuaCamera::GetWidth},
                                                      {"setWidth", LuaCamera::SetWidth},
                                                      {"getHeight", LuaCamera::GetHeight},
                                                      {"setHeight", LuaCamera::SetHeight},
                                                      {"getPersistentTextureSettings", LuaCamera::GetPersistentTextureSettings},
                                                      {"setPersistentTextureSettings", LuaCamera::SetPersistentTextureSettings},
                                                      {"getRotationMatrix", LuaCamera::GetRotationMatrix},
                                                      {"getInverseRotationMatrix", LuaCamera::GetInverseRotationMatrix},
                                                      {"getViewMatrix", LuaCamera::GetViewMatrix},
                                                      {"getInverseViewMatrix", LuaCamera::GetInverseViewMatrix},
                                                      {"getProjectionMatrix", LuaCamera::GetProjectionMatrix},
                                                      {"getInverseProjectionMatrix", LuaCamera::GetInverseProjectionMatrix},
                                                      {"getViewProjectionMatrix", LuaCamera::GetViewProjectionMatrix},
                                                      {"getInverseViewProjectionMatrix", LuaCamera::GetInverseViewProjectionMatrix},
                                                      {"getRotationProjectionMatrix", LuaCamera::GetRotationProjectionMatrix},
                                                      {"getInverseRotationProjectionMatrix", LuaCamera::GetInverseRotationProjectionMatrix},
                                                  },
                                              .Components = {
                                                  TransformComponent,
                                                  FrustumComponent,
                                                  DisplayNameComponent,
                                                  UserdataComponent,
                                              }};

  return LuaCameraClass;
}

void Camera::SetVerticalFOV(float fovDeg) {
  VerticalFOVRad = Math::DegToRad(fovDeg);
  ProjectionDirty = true;
}
void Camera::SetAspectRatio(float aspectRatio) {
  AspectRatio = aspectRatio;
  ProjectionDirty = true;
}
void Camera::SetNearPlane(float nearPlane) {
  NearPlane = nearPlane;
  ProjectionDirty = true;
}
void Camera::SetFarPlane(float farPlane) {
  FarPlane = farPlane;
  ProjectionDirty = true;
}
auto Camera::SetDimensions(Math::Uvec2 newDimensions) -> void {
  if (Dimensions == newDimensions) {
    return;
  }

  Dimensions = newDimensions;
  ProjectionDirty = true;
  ConfigureRendertargets();
  AspectRatio = static_cast<float>(Dimensions.x) / static_cast<float>(Dimensions.y);
  InvalidateHistory();
}
auto Camera::SetPostProcessingConfig(const PostProcessingConfig &config) -> void { postProcessingConfig = config; }
void Camera::SetPersistentTextureSettings(const PersistentTextureSettings &newSettings) { persistentTextureSettings = newSettings; }
auto Camera::InvalidateHistory() -> void { HistoryInvalidated = true; }
void Camera::SetSettings(const Settings &newSettings) { settings = newSettings; }

[[nodiscard]] auto Camera::GetPostProcessingConfig() const -> PostProcessingConfig { return postProcessingConfig; }
[[nodiscard]] auto Camera::GetPostProcessingConfig() -> PostProcessingConfig & { return postProcessingConfig; }
[[nodiscard]] auto Camera::GetOwnedTextures() const -> const AllocatedTextures & { return OwnedTextures; }
[[nodiscard]] auto Camera::GetOwnedTextures() -> AllocatedTextures & { return OwnedTextures; }
[[nodiscard]] auto Camera::GetRendertargets() const -> const CameraRendertargets & { return Rendertargets; }
[[nodiscard]] auto Camera::GetSettings() const -> Settings { return settings; }
[[nodiscard]] auto Camera::GetPersistentTextureSettings() const -> PersistentTextureSettings { return persistentTextureSettings; }
[[nodiscard]] auto Camera::GetDimensions() const -> Math::Uvec2 { return Dimensions; }
[[nodiscard]] auto Camera::GetAspectRatio() const -> float { return AspectRatio; }
[[nodiscard]] auto Camera::GetVerticalFOV() const -> float { return Math::RadToDeg(VerticalFOVRad); }
[[nodiscard]] auto Camera::GetNearPlane() const -> float { return NearPlane; }
[[nodiscard]] auto Camera::GetFarPlane() const -> float { return FarPlane; }
[[nodiscard]] auto Camera::GetBuffer() const -> Ref<Graphics::StructuredBuffer> { return CameraBuffer; }
} // namespace Engine