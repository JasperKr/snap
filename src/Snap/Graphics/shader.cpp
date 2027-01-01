#include "shader.hpp"
#include "Graphics/Buffers/structured.hpp"
#include "Graphics/allocations.hpp"
#include "Graphics/bufferformat.hpp"
#include "Graphics/descriptorHeap.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/reflect.hpp"
#include "Graphics/snapshot.hpp"
#include "Graphics/texture.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/console.hpp"
#include "Modules/error.hpp"
#include "Modules/filesystem.hpp"
#include "Modules/object.hpp"
#include "Modules/slangErrorHelper.hpp"
#include "Modules/window.hpp"
#include "graphics.hpp"
#include "slang/slang-com-ptr.h"
#include "slang/slang.h"
#include <array>
#include <condition_variable>
#include <cstring>
#include <format>
#include <public/tracy/Tracy.hpp>
#include <span>
#include <string_view>
#include <utility>

#include "vulkan/vulkan_core.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Graphics {

// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
thread_local std::unordered_map<VkShaderModule, BoundState> BoundStates;

static const uint32_t MaxConcurrentSlangSessionCount = 6;

static std::vector<slang::IGlobalSession *> SessionStorage; // For destruction
static std::vector<slang::IGlobalSession *> UnusedGlobalSlangSessions;
static std::condition_variable SlangSessionCV;
static std::mutex SlangSessionMutex;

thread_local slang::IGlobalSession *GlobalSlangSession;
static uint32_t SlangSessionCount = 0;
std::vector<const char *> ShaderSearchPaths;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

inline auto GetGlobalSlangSession() -> Result<slang::IGlobalSession *> {
  if (GlobalSlangSession == nullptr) {
    std::unique_lock<std::mutex> lock(SlangSessionMutex);

    if (SlangSessionCount < MaxConcurrentSlangSessionCount) {
      ZoneScopedN("Create new global session");

      CHECK_ERR(SlangError::Create(slang::createGlobalSession(&GlobalSlangSession)));

      SessionStorage.emplace_back(GlobalSlangSession);
      SlangSessionCount++;
    } else {
      ZoneScopedN("Reuse existing global session");

      SlangSessionCV.wait(lock, [&]() -> bool { return !UnusedGlobalSlangSessions.empty(); });

      GlobalSlangSession = UnusedGlobalSlangSessions.back();
      UnusedGlobalSlangSessions.pop_back();
    }
  }

  return GlobalSlangSession;
}

inline auto ReleaseGlobalSlangSession() -> void {
  std::lock_guard<std::mutex> lock(SlangSessionMutex);

  if (GlobalSlangSession != nullptr) {
    UnusedGlobalSlangSessions.emplace_back(GlobalSlangSession);
    GlobalSlangSession = nullptr;

    SlangSessionCV.notify_one();
  }
}

auto GetCompilerOptions() -> std::vector<slang::CompilerOptionEntry> * {
  static std::vector<slang::CompilerOptionEntry> CompilerOptions = {
      slang::CompilerOptionEntry{.name = slang::CompilerOptionName::Optimization,
                                 .value =
                                     slang::CompilerOptionValue{
                                         .kind = slang::CompilerOptionValueKind::Int,
                                         .intValue0 = SLANG_OPTIMIZATION_LEVEL_MAXIMAL,
                                     }},
      slang::CompilerOptionEntry{.name = slang::CompilerOptionName::EmitSpirvMethod,
                                 .value =
                                     slang::CompilerOptionValue{
                                         .kind = slang::CompilerOptionValueKind::Int,
                                         .intValue0 = SlangEmitSpirvMethod::SLANG_EMIT_SPIRV_DIRECTLY,
                                     }},
      slang::CompilerOptionEntry{.name = slang::CompilerOptionName::VulkanUseEntryPointName,
                                 .value =
                                     slang::CompilerOptionValue{
                                         .kind = slang::CompilerOptionValueKind::Int,
                                         .intValue0 = 1,
                                     }},
      slang::CompilerOptionEntry{.name = slang::CompilerOptionName::DebugInformation,
                                 .value =
                                     slang::CompilerOptionValue{
                                         .kind = slang::CompilerOptionValueKind::Int,
                                         .intValue0 = SlangDebugInfoLevel::SLANG_DEBUG_INFO_LEVEL_NONE,
                                     }},
      slang::CompilerOptionEntry{.name = slang::CompilerOptionName::FloatingPointMode,
                                 .value =
                                     slang::CompilerOptionValue{
                                         .kind = slang::CompilerOptionValueKind::Int,
                                         .intValue0 = SlangFloatingPointMode::SLANG_FLOATING_POINT_MODE_FAST,
                                     }},
  };

  return &CompilerOptions;
}

// NOLINTNEXTLINE
static slang::TargetDesc SpvTargetDesc = {
    .format = SLANG_SPIRV,
    .profile = SLANG_PROFILE_UNKNOWN,
    .compilerOptionEntries = nullptr,
    .compilerOptionEntryCount = 0,
};

Ref<Shader> DefaultShaderModule = {}; // NOLINT

auto LoadShaderModule() -> Error {
  ZoneScoped;

  auto *session = CHECK_RES(GetGlobalSlangSession());
  SpvTargetDesc.profile = session->findProfile("spirv_1_5");
  ERR_ASSERT(SpvTargetDesc.profile != SLANG_PROFILE_UNKNOWN);

  auto *options = GetCompilerOptions();
  const std::vector<std::string_view> capabilities = {"spvRayQueryKHR",     "spvDescriptorHeapEXT",     "spvRayTracingKHR",
                                                      "spvGroupNonUniform", "spvGroupNonUniformBallot", "spvGroupNonUniformArithmetic"};

  for (auto capability : capabilities) {
    auto &option = options->emplace_back();

    option.name = slang::CompilerOptionName::Capability;
    option.value.kind = slang::CompilerOptionValueKind::Int;
    option.value.intValue0 = session->findCapability(capability.data());
  }

  SpvTargetDesc.compilerOptionEntries = options->data();
  SpvTargetDesc.compilerOptionEntryCount = options->size();

  ReleaseGlobalSlangSession();

  DefaultShaderModule = CHECK_RES(Shader::Create(*GetCurrentGraphicsContext(), "default2D", "Default shader"));

  return Error::Success();
}

void UnloadShaderModule(const Graphics::GraphicsContext &context) {
  DefaultShaderModule.reset();

  for (auto *session : SessionStorage) {
    session->release();
  }

  SessionStorage.clear();
  slang::shutdown();
}

auto SlangStageToVkStage(SlangStage stage) -> VkShaderStageFlagBits {
  switch (stage) {
  case SLANG_STAGE_VERTEX:
    return VK_SHADER_STAGE_VERTEX_BIT;
  case SLANG_STAGE_HULL:
    return VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
  case SLANG_STAGE_DOMAIN:
    return VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
  case SLANG_STAGE_GEOMETRY:
    return VK_SHADER_STAGE_GEOMETRY_BIT;
  case SLANG_STAGE_FRAGMENT:
    return VK_SHADER_STAGE_FRAGMENT_BIT;
  case SLANG_STAGE_COMPUTE:
    return VK_SHADER_STAGE_COMPUTE_BIT;
  case SLANG_STAGE_MESH:
    return VK_SHADER_STAGE_MESH_BIT_EXT;
  case SLANG_STAGE_AMPLIFICATION:
    return VK_SHADER_STAGE_TASK_BIT_EXT;
  case SLANG_STAGE_RAY_GENERATION:
    return VK_SHADER_STAGE_RAYGEN_BIT_KHR;
  case SLANG_STAGE_ANY_HIT:
    return VK_SHADER_STAGE_ANY_HIT_BIT_KHR;
  case SLANG_STAGE_CLOSEST_HIT:
    return VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR;
  case SLANG_STAGE_MISS:
    return VK_SHADER_STAGE_MISS_BIT_KHR;
  case SLANG_STAGE_CALLABLE:
    return VK_SHADER_STAGE_CALLABLE_BIT_KHR;
  default:
    return VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
  }
}

const std::vector<SlangStage> SlangStages = {
    SLANG_STAGE_VERTEX,      SLANG_STAGE_HULL, SLANG_STAGE_DOMAIN,        SLANG_STAGE_GEOMETRY,       SLANG_STAGE_FRAGMENT,
    SLANG_STAGE_COMPUTE,     SLANG_STAGE_MESH, SLANG_STAGE_AMPLIFICATION, SLANG_STAGE_RAY_GENERATION, SLANG_STAGE_ANY_HIT,
    SLANG_STAGE_CLOSEST_HIT, SLANG_STAGE_MISS, SLANG_STAGE_CALLABLE,
};

inline auto SlangStageToString(SlangStage stage) -> std::string_view {
  switch (stage) {
  case SLANG_STAGE_VERTEX:
    return "vertex";
  case SLANG_STAGE_HULL:
    return "tessellationControl";
  case SLANG_STAGE_DOMAIN:
    return "tessellationEvaluation";
  case SLANG_STAGE_GEOMETRY:
    return "geometry";
  case SLANG_STAGE_FRAGMENT:
    return "fragment";
  case SLANG_STAGE_COMPUTE:
    return "compute";
  case SLANG_STAGE_MESH:
    return "mesh";
  case SLANG_STAGE_AMPLIFICATION:
    return "amplification";
  case SLANG_STAGE_RAY_GENERATION:
    return "rayGeneration";
  case SLANG_STAGE_ANY_HIT:
    return "anyHit";
  case SLANG_STAGE_CLOSEST_HIT:
    return "closestHit";
  case SLANG_STAGE_MISS:
    return "miss";
  case SLANG_STAGE_CALLABLE:
    return "callable";
  default:
    return "unknown";
  }
}

// NOLINTNEXTLINE
static inline auto LoadSlang(const GraphicsContext &context, Ref<Shader> &shader) -> Error {
  ZoneScoped;

  slang::SessionDesc sessionDesc = {};
  sessionDesc.allowGLSLSyntax = false;
  sessionDesc.defaultMatrixLayoutMode = SlangMatrixLayoutMode::SLANG_MATRIX_LAYOUT_ROW_MAJOR;

  auto sourceBaseDir = Filesystem::GetSourceBaseDirectory();
  auto sourceDir = Filesystem::GetSourceDirectory();
  auto saveDir = Filesystem::GetSaveDirectory();

  auto shaderDirectory = Path::Join({"src", "Snap", "Graphics", "Shaders"});
  const auto &sourceBack = Path::Join(sourceDir, std::string(".."));

  std::vector<const char *> searchPaths = {
      sourceDir.c_str(), sourceBack.c_str(), saveDir.c_str(), sourceBaseDir.c_str(), shaderDirectory.c_str(),
  };

  searchPaths.insert(searchPaths.end(), ShaderSearchPaths.begin(), ShaderSearchPaths.end());

  std::string directories = "To be searched:\n";
  for (const auto &path : searchPaths) {
    directories += " - " + std::string(path) + "\n";
  }

  sessionDesc.searchPaths = searchPaths.data();
  sessionDesc.searchPathCount = static_cast<uint32_t>(searchPaths.size());
  sessionDesc.targets = &SpvTargetDesc;
  sessionDesc.targetCount = 1;
  sessionDesc.preprocessorMacros = shader->preprocessorMacros.data();
  sessionDesc.preprocessorMacroCount = static_cast<uint32_t>(shader->preprocessorMacros.size());

  auto *globalSession = CHECK_RES(GetGlobalSlangSession());

  PrintInfo("Compiling shader: {}", shader->moduleName);

  Slang::ComPtr<slang::ISession> session;
  {
    ZoneScopedN("Create session");

    auto result = globalSession->createSession(sessionDesc, session.writeRef());

    CHECK_ERR(SlangError::Create(result));
  }

  Slang::ComPtr<slang::IBlob> diagnosticsBlob;
  {
    ZoneScopedN("Load Module");
    shader->slangModule = session->loadModule(shader->moduleName.c_str(), diagnosticsBlob.writeRef());
  }

  if (diagnosticsBlob != nullptr) {
    auto diagnostics = std::string(static_cast<const char *>(diagnosticsBlob->getBufferPointer()), diagnosticsBlob->getBufferSize());

    if (diagnosticsBlob.get() == nullptr || (diagnosticsBlob->getBufferSize() == 0U)) {
      return Error::Create("Unknown error");
    }

    return Error::Createf("Diagnostics:\n{}", diagnostics);
  }

  ERR_ASSERT(shader->slangModule != nullptr);

  auto entryPointCount = shader->slangModule->getDefinedEntryPointCount();
  std::vector<Slang::ComPtr<slang::IEntryPoint>> entryPoints;
  std::vector<SlangStage> stages;

  PrintDebug("Shader entry points:");
  PrintDebug(" - Count: " + std::to_string(entryPointCount));

  auto allowedEntryPointCount = SlangStages.size();
  for (SlangInt32 i = 0; i < allowedEntryPointCount; i++) {
    auto stage = SlangStages.at(i);
    auto entryPointName = std::format("{}Main", SlangStageToString(stage));

    Slang::ComPtr<slang::IEntryPoint> entryPoint = nullptr;

    auto result = shader->slangModule->findEntryPointByName(entryPointName.c_str(), entryPoint.writeRef());

    if (entryPoint.readRef() == nullptr || SlangError::IsError(result)) {
      continue;
    }

    shader->entryPointToStageIndex[stage] = entryPoints.size();
    entryPoints.emplace_back(entryPoint);

    auto vkStage = SlangStageToVkStage(stage);
    shader->entryPoints.emplace_back(entryPointName, vkStage);
    shader->combinedShaderStages = static_cast<VkShaderStageFlagBits>(static_cast<uint32_t>(shader->combinedShaderStages) | (uint32_t)vkStage);

    stages.emplace_back(stage);

    PrintDebug(" - {}; index: {}", entryPointName, std::to_string(entryPoints.size() - 1));
  }

  std::vector<slang::IComponentType *> componentTypes;
  componentTypes.emplace_back(shader->slangModule);

  for (auto &entryPoint : entryPoints) {
    componentTypes.emplace_back(entryPoint);
  }

  Slang::ComPtr<slang::IComponentType> composedProgram;

  PrintDebug("Composing program...");
  {
    ZoneScopedN("Create composite component type");

    auto result = session->createCompositeComponentType(componentTypes.data(), static_cast<SlangInt>(componentTypes.size()), composedProgram.writeRef(),
                                                        diagnosticsBlob.writeRef());

    CHECK_ERR(SlangError::Create(result, diagnosticsBlob, composedProgram.readRef()));
  }

  PrintDebug("Linking program...");

  {
    ZoneScopedN("Link program");

    auto result = composedProgram->link(shader->linkedProgram.writeRef(), diagnosticsBlob.writeRef());

    CHECK_ERR(SlangError::Create(result, diagnosticsBlob, shader->linkedProgram.readRef()));
  }

  PrintDebug("Getting program layout...");

  {
    ZoneScopedN("Get program layout");

    shader->programLayout = shader->linkedProgram->getLayout(0, diagnosticsBlob.writeRef());

    if (diagnosticsBlob != nullptr) {
      auto diagnostics = std::string_view(static_cast<const char *>(diagnosticsBlob->getBufferPointer()), diagnosticsBlob->getBufferSize());
      return Error::Createf("Shader: {}, Diagnostics:\n{}", shader->moduleName, diagnostics);
    }
  }

  ERR_ASSERT(!shader->entryPoints.empty());

  if ((shader->combinedShaderStages & ((uint)VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_TASK_BIT_EXT)) != 0) { // TODO: Add this for amplification shaders
    auto *entrypointReflection = shader->programLayout->getEntryPointByIndex(0);

    std::array<SlangUInt, 3> out_workgroupSize = {1, 1, 1};
    SlangUInt out_waveSize = 0;

    entrypointReflection->getComputeThreadGroupSize(3, out_workgroupSize.data());
    entrypointReflection->getComputeWaveSize(&out_waveSize);

    shader->threadgroupSize =
        Math::Uvec3{static_cast<uint32_t>(out_workgroupSize[0]), static_cast<uint32_t>(out_workgroupSize[1]), static_cast<uint32_t>(out_workgroupSize[2])};
    shader->waveSize = static_cast<uint32_t>(out_waveSize);

    auto invocationlimit = context.deviceProperties.limits.maxComputeWorkGroupInvocations;

    Math::Uvec3 sizelimit{
        context.deviceProperties.limits.maxComputeWorkGroupSize[0],
        context.deviceProperties.limits.maxComputeWorkGroupSize[1],
        context.deviceProperties.limits.maxComputeWorkGroupSize[2],
    };

    ERR_ASSERT(out_workgroupSize[0] * out_workgroupSize[1] * out_workgroupSize[2] <= invocationlimit);

    ERR_ASSERT(shader->threadgroupSize.x <= sizelimit.x);
    ERR_ASSERT(shader->threadgroupSize.y <= sizelimit.y);
    ERR_ASSERT(shader->threadgroupSize.z <= sizelimit.z);
  }

  Slang::ComPtr<slang::IBlob> spirvCode;

  auto vkStages = VK_PIPELINE_STAGE_2_NONE;

  for (const auto &stage : shader->entryPoints) {
    switch (stage.second) {
    case VK_SHADER_STAGE_VERTEX_BIT:
      vkStages |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
      break;
    case VK_SHADER_STAGE_FRAGMENT_BIT:
      vkStages |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
      break;
    case VK_SHADER_STAGE_COMPUTE_BIT:
      vkStages |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
      break;
    case VK_SHADER_STAGE_TASK_BIT_EXT:
      vkStages |= VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT;
      break;
    case VK_SHADER_STAGE_MESH_BIT_EXT:
      vkStages |= VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT;
      break;
    default:
      return Error::Createf("Unknown shader stage: {}", (int)stage.second);
    }
  }

  shader->combinedPipelineStages = vkStages;

  {
    ZoneScopedN("Get target code");

    auto result = shader->linkedProgram->getTargetCode(0, // targetIndex
                                                       spirvCode.writeRef(), diagnosticsBlob.writeRef());

    if (diagnosticsBlob != nullptr) {
      auto diagnostics = std::string_view(static_cast<const char *>(diagnosticsBlob->getBufferPointer()), diagnosticsBlob->getBufferSize());
      return Error::Createf("Shader: {}, Diagnostics:\n{}", shader->moduleName, diagnostics);
    }
  }

  ReleaseGlobalSlangSession();

  PrintDebug("Creating Vulkan shader module...");

  size_t codeSize = spirvCode->getBufferSize();
  std::vector<uint32_t> data(codeSize / 4);
  memcpy(data.data(), spirvCode->getBufferPointer(), codeSize);

  // NOLINTNEXTLINE
  std::span<uint8_t> spirvCodeSpan(reinterpret_cast<uint8_t *>(data.data()), codeSize);

  CHECK_ERR(Filesystem::WriteFile(Path::FilenameNoExt(shader->moduleName) + ".spv", spirvCodeSpan));

  VkShaderModuleCreateInfo moduleCreateInfo = {};
  moduleCreateInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  moduleCreateInfo.codeSize = data.size() * sizeof(uint32_t);
  moduleCreateInfo.pCode = data.data();
  {
    ZoneScopedN("Create vulkan shadermodule");

    std::lock_guard<std::mutex> lock(Graphics::GraphicsContext::mutexes.device);
    CHECK_NEW_ERR(vkCreateShaderModule(context.device, &moduleCreateInfo, GetAllocationCallbacks(), &shader->module));

    VkDebugUtilsObjectNameInfoEXT nameInfo = {};
    nameInfo.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
    nameInfo.objectType = VK_OBJECT_TYPE_SHADER_MODULE;

    // NOLINTNEXTLINE
    nameInfo.objectHandle = reinterpret_cast<uint64_t>(shader->module);
    nameInfo.pObjectName = shader->moduleName.c_str();

    vkSetDebugUtilsObjectNameEXT(context.device, &nameInfo);
  }

#if Enable_Snapshots
  Snapshot::CaptureEvent(Snapshot::ShaderModuleCreateEvent(shader->module, shader->moduleName));
#endif

  PrintDebug("Shader module created successfully.");

  return Error::Success();
}

auto Shader::Create(const Graphics::GraphicsContext &context, const std::string &modulename, const std::string &name,
                    const std::vector<slang::PreprocessorMacroDesc> *preprocessorMacros) -> Result<Ref<Shader>> {
  ZoneScoped;

  ZoneName(modulename.c_str(), modulename.size());

  Ref<Shader> shader = Ref<Shader>::Make();
  shader->name = name;
  shader->moduleName = modulename;

  if (name == "") {
    shader->name = modulename;
  }

  if (preprocessorMacros != nullptr) {
    shader->preprocessorMacros = *preprocessorMacros;
  }

  switch (Window::GetWindowContext()->colorSpace) {
  case Window::ColorSpace::GammaCorrect:
    shader->preprocessorMacros.emplace_back("__COLORSPACE_GAMMA_CORRECT", "1");
    break;
  case Window::ColorSpace::Linear:
    shader->preprocessorMacros.emplace_back("__COLORSPACE_LINEAR", "1");
    break;
  case Window::ColorSpace::HDR:
    shader->preprocessorMacros.emplace_back("__COLORSPACE_HDR", "1");
    break;
  }

#ifndef NDEBUG
  shader->preprocessorMacros.emplace_back("__DEBUG", "1");
#endif

  // Compile Slang to SPIR-V and create shader module
  CHECK_ERR(LoadSlang(context, shader));

  CHECK_ERR(Reflect::ReflectShader(context, *shader.get()));

#if Enable_Snapshots
  Snapshot::CaptureEvent(Snapshot::ShaderModuleCreateEvent(shader->module, shader->moduleName));
#endif

  shader->uniformsSize = shader->reflection.globalBufferFormat.GetStride();

  // shader->slangModule->release();
  // shader->linkedProgram->release();

  shader->programLayout = nullptr;
  shader->slangModule = nullptr;
  shader->linkedProgram = nullptr;

  return shader;
}

StorageBuffer::StorageBuffer(const Ref<StructuredBuffer> &buffer, uint64_t access) {
  resource = buffer->GetBuffer();
  this->access = access;
  type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
}

StorageBuffer::StorageBuffer(const Ref<StructuredBuffer> &buffer, uint64_t access, uint64_t offset, uint64_t size) : offset(offset), size(size) {
  resource = buffer->GetBuffer();
  this->access = access;
  type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
}

UniformBuffer::UniformBuffer(const Ref<StructuredBuffer> &buffer) {
  resource = buffer->GetBuffer();
  access = VK_ACCESS_2_UNIFORM_READ_BIT;
  type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
}

auto Shader::GetUniform(const ResourceKey &key) const -> const FlatComponent * {
  const Result<ResolvedKey> resolved = ResolveKey(key);

  [[unlikely]]
  if (Error::IsError(resolved)) {
    return nullptr;
  }

  return &GetUniform(resolved.value());
}

auto Shader::GetUniform(ResolvedKey key) const -> const FlatComponent & {
  assert(key < reflection.keyToInfo.size());
  return reflection.keyToInfo.at(key);
}

auto Shader::ResolveKey(const ResourceKey &key) const -> Result<ResolvedKey> {
  ZoneScoped;

  auto iter = reflection.keyMapping.find(key);

  ERR_ASSERT_MSG(iter != reflection.keyMapping.end(), std::format("Key '{}' Not found.", Reflect::ResourceKeyToString(key)));
  return iter->second;
}

auto Shader::Send(const ResourceKey &key, const std::span<const uint8_t> &data) const -> Error {
  ZoneScopedN("Shader::Send data span");

  const auto &info = *CK_NULL_MOVE(GetUniform(key));

  ERR_ASSERT(info.offset + data.size() <= uniformsSize);
  ERR_ASSERT(info.size == data.size());

  // NOLINTNEXTLINE, pointer arithmetic
  memcpy(GetState().uniforms.data() + info.offset, data.data(), data.size());

  return Error::Success();
}

auto Shader::Send(ResolvedKey key, const std::span<const uint8_t> &data) const -> Error {
  ZoneScopedN("Shader::Send data span");

  const auto &info = GetUniform(key);

  ERR_ASSERT(info.offset + data.size() <= uniformsSize);
  ERR_ASSERT(info.size == data.size());

  // NOLINTNEXTLINE, pointer arithmetic
  memcpy(GetState().uniforms.data() + info.offset, data.data(), data.size());

  return Error::Success();
}

auto Shader::Send(const ResolvedKey key, const uint64_t data) const -> Error {
  ZoneScopedN("Shader::Send device address");

  const auto &info = GetUniform(key);

  ERR_ASSERT(info.size == 8);

  // NOLINTNEXTLINE, pointer arithmetic
  memcpy(GetState().uniforms.data() + info.offset, &data, sizeof(uint64_t));

  return Error::Success();
}

auto Shader::Send(const ResolvedKey key, const CombinedImageSampler address) const -> Error {
  ZoneScopedN("Shader::Send texture + sampler address");

  const auto &info = GetUniform(key);

  assert(info.size == 8);
  assert(address.image != 0 && address.sampler != 0);

  // NOLINTNEXTLINE, pointer arithmetic
  memcpy(GetState().uniforms.data() + info.offset, &address, sizeof(CombinedImageSampler));

  return Error::Success();
}

auto Shader::Send(const GraphicsContext &context, const ResourceKey &key, const UniformBuffer &buffer) -> Error {
  ZoneScopedN("Shader::Send uniform buffer");
  VkDeviceSize address = CHECK_RES(buffer.resource->GetAddress(context, buffer.type, 0, buffer.resource->size));
  ERR_ASSERT(DescriptorHeapManager::GetInstance().IsBufferOffsetValid(address));

  ERR_ASSERT((buffer.resource->usage & VK_BUFFER_USAGE_2_UNIFORM_BUFFER_BIT) != 0U);

  const ResolvedKey resolved = CHECK_RES(ResolveKey(key));
  GetState().userBoundBuffers[resolved] = buffer;

  return Send(resolved, address);
}

auto Shader::Send(const GraphicsContext &context, const ResourceKey &key, const DynamicUniformBuffer &buffer) -> Error {
  ZoneScopedN("Shader::Send dynamic uniform buffer");
  VkDeviceSize address = CHECK_RES(buffer.resource->GetAddress(context, buffer.type, buffer.offset, buffer.size));
  ERR_ASSERT(DescriptorHeapManager::GetInstance().IsBufferOffsetValid(address));

  ERR_ASSERT((buffer.resource->usage & VK_BUFFER_USAGE_2_UNIFORM_BUFFER_BIT) != 0U);

  const ResolvedKey resolved = CHECK_RES(ResolveKey(key));
  GetState().userBoundBuffers[resolved] = UniformBuffer{buffer.resource};

  return Send(resolved, address);
}

auto Shader::Send(const GraphicsContext &context, const ResourceKey &key, const StorageBuffer &buffer) -> Error {
  ZoneScopedN("Shader::Send storage buffer");
  VkDeviceSize address =
      CHECK_RES(buffer.resource->GetAddress(context, buffer.type, buffer.offset, buffer.size == VK_WHOLE_SIZE ? buffer.resource->size : buffer.size));

  ERR_ASSERT(buffer.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
  assert(DescriptorHeapManager::GetInstance().IsBufferOffsetValid(address));

  ERR_ASSERT((buffer.resource->usage & VK_BUFFER_USAGE_2_STORAGE_BUFFER_BIT) != 0U);

  const ResolvedKey resolved = CHECK_RES(ResolveKey(key));
  GetState().userBoundBuffers[resolved] = buffer; // NOLINT (TODO: Some day track bound buffer ranges)

  return Send(resolved, address);
}

auto Shader::Send(const GraphicsContext &context, const ResourceKey &key, const SampledTexture &texture) -> Error {
  ZoneScopedN("Shader::Send sampled texture");

  VkDeviceSize address = CHECK_RES(texture.resource->GetAddress(context, texture.type));
  assert(DescriptorHeapManager::GetInstance().IsImageOffsetValid(address));

  ERR_ASSERT((texture.resource->imageMemory->usage & VK_IMAGE_USAGE_2_SAMPLED_BIT_KHR) != 0U);

  const ResolvedKey resolved = CHECK_RES(ResolveKey(key));
  GetState().userBoundTextures[resolved] = texture;

  VkDeviceSize samplerAddress = CHECK_RES(texture.resource->GetSampler(context));

  return Send(resolved, {
                            .image = static_cast<uint32_t>(address),
                            .sampler = static_cast<uint32_t>(samplerAddress),
                        });
}

auto Shader::Send(const GraphicsContext &context, const ResourceKey &key, const StorageTexture &texture) -> Error {
  ZoneScopedN("Shader::Send storage texture");

  VkDeviceSize address = CHECK_RES(texture.resource->GetAddress(context, texture.type));
  ERR_ASSERT(DescriptorHeapManager::GetInstance().IsImageOffsetValid(address));

  ERR_ASSERT((texture.resource->imageMemory->usage & VK_IMAGE_USAGE_2_STORAGE_BIT_KHR) != 0U);

  const ResolvedKey resolved = CHECK_RES(ResolveKey(key));
  GetState().userBoundTextures[resolved] = texture;

  return Send(resolved, address);
}

auto Shader::Send(const GraphicsContext &context, const ResourceKey &key, const Ref<TLAS> &accelStructure) -> Error {
  ZoneScopedN("Shader::Send acceleration structure");

  const ResolvedKey resolved = CHECK_RES(ResolveKey(key));
  GetState().userBoundAccelerationStructures[resolved] = {
      .access = VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR,
      .type = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR,
      .resource = accelStructure,
  };

  return Send(resolved, accelStructure->GetDeviceAddress());
}

auto Shader::hash() const -> size_t {
  return reinterpret_cast<size_t>(module); // NOLINT
}

auto Shader::GetThreadgroupSize() const -> Result<Math::Uvec3> {
  [[unlikely]]
  if (threadgroupSize.x == 0 || threadgroupSize.y == 0 || threadgroupSize.z == 0) {
    return Error::Unexpected("Shader is not a compute shader or threadgroup size not set.");
  }
  return threadgroupSize;
}

auto Shader::GetWaveSize() const -> uint32_t { return waveSize; }

constexpr auto ShaderStageFlagsToPipelineStageFlags(VkShaderStageFlags shaderStages) -> VkPipelineStageFlags2 {
  VkPipelineStageFlags2 pipelineStages = 0;

  if (shaderStages == VK_SHADER_STAGE_ALL) {
    return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
  }

  if ((shaderStages & VK_SHADER_STAGE_VERTEX_BIT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
  }
  if ((shaderStages & VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_TESSELLATION_CONTROL_SHADER_BIT;
  }
  if ((shaderStages & VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_TESSELLATION_EVALUATION_SHADER_BIT;
  }
  if ((shaderStages & VK_SHADER_STAGE_GEOMETRY_BIT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT;
  }
  if ((shaderStages & VK_SHADER_STAGE_FRAGMENT_BIT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
  }
  if ((shaderStages & VK_SHADER_STAGE_COMPUTE_BIT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
  }
  if ((shaderStages & VK_SHADER_STAGE_TASK_BIT_EXT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_TASK_SHADER_BIT_EXT;
  }
  if ((shaderStages & VK_SHADER_STAGE_MESH_BIT_EXT) != 0U) {
    pipelineStages |= VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT;
  }

  return pipelineStages;
}
Shader::~Shader() {
  auto *ctx = GetCurrentGraphicsContext();

  auto &state = GetState();
  state.userBoundBuffers.clear();
  state.userBoundTextures.clear();

  BoundStateManager.EraseState(*this);

  if (GetVirtualCommandBuffer() == nullptr) {
    std::lock_guard<std::mutex> lock(GraphicsContext::mutexes.device);

    vkDestroyShaderModule(ctx->device, module, GetAllocationCallbacks());

    return;
  }

  ScheduleDestruction<VkShaderModule>(
      [](const GraphicsContext &context, VkShaderModule &module) -> auto { vkDestroyShaderModule(context.device, module, GetAllocationCallbacks()); },
      SemaphoreManager::GetSemaphoreValue(), module);
}
[[nodiscard]] auto Shader::GetState() const -> BoundState & {
  auto &state = BoundStateManager.GetState(*this);

  [[unlikely]]
  if (state.uniforms.empty()) {
    state.uniforms.resize(uniformsSize);
  }

  [[unlikely]]
  if (state.userBoundBuffers.empty()) {
    state.userBoundBuffers.resize(reflection.keyToInfo.size());
    state.userBoundAccelerationStructures.resize(reflection.keyToInfo.size());
    state.userBoundTextures.resize(reflection.keyToInfo.size());
  }

  return state;
}
} // namespace Graphics