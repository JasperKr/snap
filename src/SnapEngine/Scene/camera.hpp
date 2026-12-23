#pragma once

#include "Graphics/Buffers/structured.hpp"
#include "Graphics/bufferformat.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/texture.hpp"
#include "Modules/Math/ray.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/type.hpp"
#include "Renderer/rendertargetManager.hpp"
#include "Scene/environment.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include <cstdint>
#include <vector>
namespace Engine {

enum class AgxLook : uint8_t {
  Default,
  Punchy,
  Golden,
};

struct Camera { // NOLINT
  friend struct LuaCamera;

  struct Settings {
    bool DoPostProcessing = true;
    bool DrawPrimitives = false;
    bool DepthOnly = false;
    bool ForceOpaque = false;

    Math::Vec3 AlbedoWeights = {0.1, 0.1, 0.1};
    Math::Vec3 MaterialWeights = {0.1, 0.1, 0.1};
    float NormalWeight = {0.2};
    float DistanceWeights = {10.0};

    float VarianceThreshold = {1.0};
    bool DebugVariance = false;

    bool SpecularEnabled = true;
  };

  struct Matrices {
    Math::Matrix4x4 RotationMatrix;
    Math::Matrix4x4 InverseRotationMatrix;
    Math::Matrix4x4 ViewMatrix;
    Math::Matrix4x4 InverseViewMatrix;
    Math::Matrix4x4 ProjectionMatrix;
    Math::Matrix4x4 InverseProjectionMatrix;
    Math::Matrix4x4 ViewProjectionMatrix;
    Math::Matrix4x4 InverseViewProjectionMatrix;
    Math::Matrix4x4 RotationProjectionMatrix;
    Math::Matrix4x4 InverseRotationProjectionMatrix;
  };

  Matrices Matrices;
  Math::Vec2 Jitter;

  [[nodiscard]] auto GetForward() const -> Math::Vec3;
  [[nodiscard]] auto GetUp() const -> Math::Vec3;
  [[nodiscard]] auto GetRight() const -> Math::Vec3;
  [[nodiscard]] auto GetPosition() const -> Math::Vec3;
  [[nodiscard]] auto Project(Math::Vec3 position) const -> Math::Vec3;
  [[nodiscard]] auto InverseProject(Math::Vec3 uvs) const -> Math::Vec3;
  [[nodiscard]] auto InverseProject_Rotation(Math::Vec3 uvs) const -> Math::Vec3;
  [[nodiscard]] auto GetRay(Math::Vec2 uvs) const -> Math::Ray;
  [[nodiscard]] auto GetFrustum() const -> struct Frustum;
  auto Update(const Math::Matrix4x4 &worldMatrix) -> void;

  void SetVerticalFOV(float fovDeg);
  void SetAspectRatio(float aspectRatio);
  void SetNearPlane(float nearPlane);
  void SetFarPlane(float farPlane);
  void SetSettings(const Settings &newSettings);
  auto SetDimensions(Math::Uvec2 newDimensions) -> void;

  [[nodiscard]] auto GetAspectRatio() const -> float;
  [[nodiscard]] auto GetVerticalFOV() const -> float;
  [[nodiscard]] auto GetNearPlane() const -> float;
  [[nodiscard]] auto GetFarPlane() const -> float;
  [[nodiscard]] auto GetBuffer() const -> Ref<Graphics::StructuredBuffer>;
  [[nodiscard]] auto GetDimensions() const -> Math::Uvec2;

  static void RegisterCameraSystems(struct Scene &scene);
  static auto Create(const Graphics::GraphicsContext &context, float verticalFOVDeg, Math::Uvec2 Dimensions, float near, float far) -> Result<Camera>;
  auto WriteToBuffer() const -> Error;
  auto Render(const Graphics::GraphicsContext &context, Scene &scene, const std::vector<uint32_t> *drawList = nullptr) -> Error;
  auto RenderSkyboxOnly(const Graphics::GraphicsContext &context, const Environment &environment) -> Error;

  // Descriptors for the textures we'd like to own.
  struct CameraRendertargets {
    // Depth texture
    Renderer::RendertargetDescriptor Depth;

    // Normals, encoded as a2r10g10b10_unorm, should be encoded from [-1, 1] to [0, 1] when writing and [0, 1] to [-1, 1] when reading
    Renderer::RendertargetDescriptor Normal;

    // Albedo, encoded as a2r10g10b10_unorm
    Renderer::RendertargetDescriptor Albedo;

    // Materials, r8g8b8a8_unorm, where R = metallic, G = perceptual roughness, B = reflectance, A = texture ao
    Renderer::RendertargetDescriptor Material;

    // Emissive, encoded as b10g11r11_ufloat
    Renderer::RendertargetDescriptor Emissive;

    // Motion vectors, encoded as rg16_snorm
    Renderer::RendertargetDescriptor Motion;

    // Final Incoming light, encoded as b10g11r11_ufloat
    Renderer::RendertargetDescriptor IncomingLight;

    // Direct illumination, encoded as b10g11r11_ufloat
    Renderer::RendertargetDescriptor DirectLighting;

    // Diffuse irradiance, encoded as b10g11r11_ufloat
    Renderer::RendertargetDescriptor Irradiance;

    // Post-processed output, encoded as a2r10g10b10_unorm
    Renderer::RendertargetDescriptor PostProcessed;

    // Bloom-Downsample Chain, encoded as b10g11r11_ufloat
    Renderer::RendertargetDescriptor BloomDownsampleChain;

    // Shadow visibility array texture, encoded as an array of r8_unorm
    Renderer::RendertargetDescriptor ShadowVisibility;

    // Shadow hit flag array texture, encoded as r32ui
    Renderer::RendertargetDescriptor ShadowHitFlags;

    // Ambient occlusion texture, encoded as r8g8_unorm
    Renderer::RendertargetDescriptor AmbientOcclusion;

    // Ambient occlusion samples texture, encoded as r8_uint
    Renderer::RendertargetDescriptor AmbientOcclusionSamples;

    Renderer::RendertargetDescriptor TemporalAntiAliasing;

    Renderer::RendertargetDescriptor VolumetricLighting;

    Renderer::RendertargetDescriptor VariableRateMode;

    Renderer::RendertargetDescriptor VariableRateModeDebug;
  };

  // References to the textures we currently own. Dynamic
  struct AllocatedTextures {
    Ref<Graphics::Texture> Depth;
    Ref<Graphics::Texture> PreviousDepth;
    Ref<Graphics::Texture> Normal;
    Ref<Graphics::Texture> Albedo;
    Ref<Graphics::Texture> Material;
    Ref<Graphics::Texture> Emissive;
    Ref<Graphics::Texture> Motion;
    Ref<Graphics::Texture> IncomingLight;
    Ref<Graphics::Texture> TAA;
    Ref<Graphics::Texture> PreviousTAA;
    Ref<Graphics::Texture> DirectLighting;
    Ref<Graphics::Texture> Irradiance;
    Ref<Graphics::Texture> PostProcessed;
    Ref<Graphics::Texture> BloomFinal;
    Ref<Graphics::Texture> BloomDownsampleChain;
    Ref<Graphics::Texture> ShadowVisibility;
    Ref<Graphics::Texture> PreviousShadowVisibility;
    Ref<Graphics::Texture> ShadowHitFlags;
    Ref<Graphics::Texture> AmbientOcclusion;
    Ref<Graphics::Texture> PreviousAmbientOcclusion;
    Ref<Graphics::Texture> AmbientOcclusionSamples;
    Ref<Graphics::Texture> VolumetricLighting;
    Ref<Graphics::Texture> VariableRateMode;
    Ref<Graphics::Texture> VariableRateModeDebug;
  };

  struct PersistentTextureSettings {
    bool Depth = false;
    bool PreviousDepth = false;
    bool Normal = false;
    bool Albedo = false;
    bool Material = false;
    bool Emissive = false;
    bool Motion = false;
    bool IncomingLight = false;
    bool TAA = false;
    bool PreviousTAA = false;
    bool DirectLighting = false;
    bool Irradiance = false;
    bool PostProcessed = false;
    bool BloomFinal = false;
    bool BloomDownsampleChain = false;
    bool ShadowVisibility = false;
    bool PreviousShadowVisibility = false;
    bool ShadowHitFlags = false;
    bool AmbientOcclusion = false;
    bool PreviousAmbientOcclusion = false;
    bool AmbientOcclusionSamples = false;
    bool VolumetricLighting = false;
    bool VariableRateMode = false;
    bool VariableRateModeDebug = false;
  };

  // NOLINTBEGIN
  struct PostProcessingConfig {
    float Temperature = 0.0F;
    float Tint = 0.0F;
    bool ApplyAGX = true;
    float Contrast = 1.0F;
    float Saturation = 1.0F;
    float Vignette = 0.0F;
    float Exposure = 0.2F;
    AgxLook Look = AgxLook::Default;
  };
  // NOLINTEND

  auto SetPostProcessingConfig(const PostProcessingConfig &config) -> void;
  void SetPersistentTextureSettings(const PersistentTextureSettings &newSettings);

  [[nodiscard]] auto GetPostProcessingConfig() const -> PostProcessingConfig;
  [[nodiscard]] auto GetPostProcessingConfig() -> PostProcessingConfig &;
  [[nodiscard]] auto GetOwnedTextures() const -> const AllocatedTextures &;
  [[nodiscard]] auto GetOwnedTextures() -> AllocatedTextures &;
  [[nodiscard]] auto GetRendertargets() const -> const CameraRendertargets &;
  [[nodiscard]] auto GetSettings() const -> Settings;
  [[nodiscard]] auto GetPersistentTextureSettings() const -> PersistentTextureSettings;

  auto InvalidateHistory() -> void;
  auto ReleaseRendertargets() -> Error;
  auto DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void;

  static constexpr VkImageSubresourceRange BaseMipRange = VkImageSubresourceRange{
      .baseMipLevel = 0,
      .levelCount = 1,
      .baseArrayLayer = 0,
      .layerCount = 1,
  };

  ~Camera() { auto err = ReleaseRendertargets(); }

  Settings settings;
  PersistentTextureSettings persistentTextureSettings;

  float VerticalFOVRad{};
  Math::Uvec2 Dimensions;
  float AspectRatio{};
  float NearPlane{};
  float FarPlane{};

  Ref<struct Graphics::StructuredBuffer> CameraBuffer;

  CameraRendertargets Rendertargets;
  AllocatedTextures OwnedTextures;
  PostProcessingConfig postProcessingConfig;

  int VisibleProbeCount = 0;

  bool ProjectionDirty = true;
  bool HistoryInvalidated = true;

private:
  auto ConfigureRendertargets() -> void;
  auto ApplyPostProcessing(const Graphics::GraphicsContext &context) -> Error;
  auto RenderSkybox(const Graphics::GraphicsContext &context, const Environment &environment) -> Error;
  auto FillSkybox(const Graphics::GraphicsContext &context, const Environment &environment) -> Error;
  auto ApplyLightProbes(const Graphics::GraphicsContext &context, Scene &scene) -> Error;

  auto ApplyAmbientOcclusion(const Graphics::GraphicsContext &context) -> Error;
  auto CalculateShadows(const Graphics::GraphicsContext &context) -> Error;
  auto ApplyLighting(const Graphics::GraphicsContext &context, Scene &scene) -> Error;
  auto ApplyVolumetricLighting(const Graphics::GraphicsContext &context) -> Error;
  auto CalculateVariance(const Graphics::GraphicsContext &context) -> Error;

  auto UpdateClosestLightProbes(int max, std::vector<uint8_t> &data, Scene &scene) -> void;
};

extern const Graphics::BufferFormat CameraBufferFormat;

static const Type CameraType = Type("Camera");

struct LuaCamera : LuaWrap::LuaECSObject {
  explicit LuaCamera(flecs::entity entity) : LuaECSObject(entity) {}

  static auto Create(lua_State *state) -> int;

  static auto GetType() -> const Type * { return &CameraType; }
  [[nodiscard]] auto GetInstanceType() const -> const Type * override { return LuaCamera::GetType(); }

  static auto Render(lua_State *state) -> int;

  static auto GetName(lua_State *state) -> int;
  static auto SetName(lua_State *state) -> int;

  static auto GetVerticalFOV(lua_State *state) -> int;
  static auto SetVerticalFOV(lua_State *state) -> int;

  static auto GetAspectRatio(lua_State *state) -> int;
  static auto SetAspectRatio(lua_State *state) -> int;

  static auto GetNearPlane(lua_State *state) -> int;
  static auto SetNearPlane(lua_State *state) -> int;

  static auto GetFarPlane(lua_State *state) -> int;
  static auto SetFarPlane(lua_State *state) -> int;

  static auto GetBuffer(lua_State *state) -> int;
  static auto GetRendertarget(lua_State *state) -> int;

  static auto GetDimensions(lua_State *state) -> int;
  static auto SetDimensions(lua_State *state) -> int;

  static auto GetWidth(lua_State *state) -> int;
  static auto SetWidth(lua_State *state) -> int;

  static auto GetHeight(lua_State *state) -> int;
  static auto SetHeight(lua_State *state) -> int;

  static auto GetPersistentTextureSettings(lua_State *state) -> int;
  static auto SetPersistentTextureSettings(lua_State *state) -> int;

  static auto GetRotationMatrix(lua_State *state) -> int;
  static auto GetInverseRotationMatrix(lua_State *state) -> int;
  static auto GetViewMatrix(lua_State *state) -> int;
  static auto GetInverseViewMatrix(lua_State *state) -> int;
  static auto GetProjectionMatrix(lua_State *state) -> int;
  static auto GetInverseProjectionMatrix(lua_State *state) -> int;
  static auto GetViewProjectionMatrix(lua_State *state) -> int;
  static auto GetInverseViewProjectionMatrix(lua_State *state) -> int;
  static auto GetRotationProjectionMatrix(lua_State *state) -> int;
  static auto GetInverseRotationProjectionMatrix(lua_State *state) -> int;
};

auto GetLuaCameraClass() -> ::LuaWrap::LuaClass;

} // namespace Engine