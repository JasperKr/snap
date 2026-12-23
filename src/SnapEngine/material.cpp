#include "material.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/texture.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Scene/displayName.hpp"
#include "Scene/userdata.hpp"
#include "Wrap/Helpers/lua_enum.hpp"
#include "Wrap/wrap.hpp"
#include "Wrap/wrap_engine.hpp"
#include "renderer.hpp"
#include <cstdint>
#include <imgui.h>
#include <lua.hpp>
#include <vulkan/vulkan_core.h>

namespace Engine::Renderer {

const static ::LuaWrap::LuaEnum<AlphaMode> LuaAlphaModeEnum("AlphaMode", {
                                                                             {"opaque", AlphaMode::Opaque},
                                                                             {"mask", AlphaMode::Mask},
                                                                             {"blend", AlphaMode::Blend},
                                                                         });

const static ::LuaWrap::LuaEnum<VkCullModeFlags> LuaCullModeEnum("CullMode", {
                                                                                 {"none", VK_CULL_MODE_NONE},
                                                                                 {"front", VK_CULL_MODE_FRONT_BIT},
                                                                                 {"back", VK_CULL_MODE_BACK_BIT},
                                                                                 {"all", VK_CULL_MODE_FRONT_AND_BACK},
                                                                             });

auto LuaMaterial::wrap_setTextureUVIndex(lua_State *state) -> int {
  auto *material = LUA_CK_RES(::LuaWrap::ComponentFromLua<Material>(state, 1));

  auto textureType = luaL_checkinteger(state, 2);
  if (textureType < 0 || textureType >= static_cast<int>(material->textureUVIndices.size())) {
    return luaL_error(state, "Invalid texture type index");
  }

  auto uvIndex = luaL_checkinteger(state, 3);
  if (uvIndex < 0 || uvIndex > UINT8_MAX) {
    return luaL_error(state, "UV index must be between 0 and UINT8_MAX");
  }

  material->textureUVIndices.at(textureType) = static_cast<uint8_t>(uvIndex);
  return 0;
}

auto LuaMaterial::wrap_getTextureUVIndex(lua_State *state) -> int {
  auto *material = LUA_CK_RES(::LuaWrap::ComponentFromLua<Material>(state, 1));

  auto textureType = luaL_checkinteger(state, 2);
  if (textureType < 0 || textureType >= static_cast<int>(material->textureUVIndices.size())) {
    return luaL_error(state, "Invalid texture type index");
  }

  lua_pushinteger(state, material->textureUVIndices.at(textureType));

  return 1;
}

auto LuaMaterial::wrap_setCullMode(lua_State *state) -> int {
  auto *material = LUA_CK_RES(::LuaWrap::ComponentFromLua<Material>(state, 1));

  auto result = LuaCullModeEnum.FromLua(state, 2);
  if (Error::IsError(result)) {
    return luaL_error(state, "%s", result.error().message.c_str());
  }

  material->cullMode = result.value();
  material->dirty = true;
  return 0;
}

auto LuaMaterial::wrap_getCullMode(lua_State *state) -> int {
  auto *material = LUA_CK_RES(::LuaWrap::ComponentFromLua<Material>(state, 1));

  auto result = LuaCullModeEnum.ToLua(state, material->cullMode);
  if (Error::IsError(result)) {
    return luaL_error(state, "%s", result.message.c_str());
  }

  return 1;
}

auto LuaMaterial::wrap_setAlphaMode(lua_State *state) -> int {
  auto *material = LUA_CK_RES(::LuaWrap::ComponentFromLua<Material>(state, 1));

  auto result = LuaAlphaModeEnum.FromLua(state, 2);
  if (Error::IsError(result)) {
    return luaL_error(state, "%s", result.error().message.c_str());
  }

  material->alphaMode = result.value();
  material->dirty = true;
  return 0;
}

auto LuaMaterial::wrap_getAlphaMode(lua_State *state) -> int {
  auto *material = LUA_CK_RES(::LuaWrap::ComponentFromLua<Material>(state, 1));

  auto result = LuaAlphaModeEnum.ToLua(state, material->alphaMode);
  if (Error::IsError(result)) {
    return luaL_error(state, "%s", result.message.c_str());
  }

  return 1;
}

// NOLINTNEXTLINE
auto Material::DrawGUI(flecs::entity entity, const std::vector<flecs::entity> &entityList) -> void {
  // ImGui::Text("Cull Mode: %s", LuaCullModeEnum.ToString(cullMode).c_str());
  // ImGui::Text("Alpha Mode: %s", LuaAlphaModeEnum.ToString(alphaMode).c_str());

  if (ImGui::BeginCombo("Cull Mode", LuaCullModeEnum.ToString(cullMode).c_str())) {
    for (const auto &option : LuaCullModeEnum.GetOptions()) {
      bool isSelected = option.second == cullMode;
      if (ImGui::Selectable(option.first.c_str(), isSelected)) {
        cullMode = option.second;
        dirty = true;
        if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) {
          for (const auto &other : entityList) {
            other.get_mut<Material>().cullMode = option.second;
            other.get_mut<Material>().dirty = true;
          }
        }
      }

      if (isSelected) {
        ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }

  if (ImGui::BeginCombo("Alpha Mode", LuaAlphaModeEnum.ToString(alphaMode).c_str())) {
    for (const auto &option : LuaAlphaModeEnum.GetOptions()) {
      bool isSelected = option.second == alphaMode;
      if (ImGui::Selectable(option.first.c_str(), isSelected)) {
        alphaMode = option.second;
        dirty = true;
        if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) {
          for (const auto &other : entityList) {
            other.get_mut<Material>().alphaMode = option.second;
            other.get_mut<Material>().dirty = true;
          }
        }
      }

      if (isSelected) {
        ImGui::SetItemDefaultFocus();
      }
    }
    ImGui::EndCombo();
  }

  if (ImGui::ColorEdit4("Albedo Factor", albedoFactor.Ptr())) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) { // clang-format off
      for (const auto &other : entityList) { auto &mat = other.get_mut<Material>(); mat.albedoFactor = albedoFactor; mat.dirty = true; }
    } // clang-format on
  }

  if (ImGui::SliderFloat("Roughness Factor", &roughnessFactor, 0.0F, 1.0F)) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) { // clang-format off
      for (const auto &other : entityList) { auto &mat = other.get_mut<Material>(); mat.roughnessFactor = roughnessFactor; mat.dirty = true; }
    } // clang-format on
  }

  if (ImGui::SliderFloat("Metallic Factor", &metallicFactor, 0.0F, 1.0F)) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) { // clang-format off
      for (const auto &other : entityList) { auto &mat = other.get_mut<Material>(); mat.metallicFactor = metallicFactor; mat.dirty = true; }
    } // clang-format on
  }

  if (ImGui::SliderFloat("Reflectance Factor", &reflectanceFactor, 0.0F, 1.0F)) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) { // clang-format off
      for (const auto &other : entityList) { auto &mat = other.get_mut<Material>(); mat.reflectanceFactor = reflectanceFactor; mat.dirty = true; }
    } // clang-format on
  }

  if (ImGui::DragFloat3("Emissive Factor", emissiveFactor.Ptr(), 0.01F)) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) { // clang-format off
      for (const auto &other : entityList) { auto &mat = other.get_mut<Material>(); mat.emissiveFactor = emissiveFactor; mat.dirty = true; }
    } // clang-format on
  }

  if (ImGui::SliderFloat("Alpha Cutoff", &alphaCutoff, 0.0F, 1.0F)) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftAlt)) { // clang-format off
      for (const auto &other : entityList) { auto &mat = other.get_mut<Material>(); mat.alphaCutoff = alphaCutoff; mat.dirty = true; }
    } // clang-format on
  }

  ImGui::Separator();

  constexpr int MaxUVSets = 3;
  constexpr ImVec2 PreviewSize = ImVec2(200, 200);

  if (ImGui::TreeNodeEx("Textures")) {
    ImGui::BeginDisabled(!albedoTexture.isValid());
    if (ImGui::CollapsingHeader("Albedo Texture")) {
      if (albedoTexture.isValid()) { // NOLINTNEXTLINE
        ImGui::Image(reinterpret_cast<ImTextureID>(albedoTexture.get()), PreviewSize);
        dirty = dirty || ImGui::SliderInt("Vertex uv index", &textureUVIndices.at(0), 0, MaxUVSets);
      }
    }
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!metallicRoughnessTexture.isValid());
    if (ImGui::CollapsingHeader("Metallic Roughness Texture")) {
      if (metallicRoughnessTexture.isValid()) { // NOLINTNEXTLINE
        ImGui::Image(reinterpret_cast<ImTextureID>(metallicRoughnessTexture.get()), PreviewSize);
        dirty = dirty || ImGui::SliderInt("Vertex uv index - Metallic", &textureUVIndices.at(3), 0, MaxUVSets);
        dirty = dirty || ImGui::SliderInt("Vertex uv index - Roughness", &textureUVIndices.at(2), 0, MaxUVSets);
      }
    }
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!ambientOcclusionTexture.isValid());
    if (ImGui::CollapsingHeader("Ambient Occlusion Texture")) {
      if (ambientOcclusionTexture.isValid()) { // NOLINTNEXTLINE
        ImGui::Image(reinterpret_cast<ImTextureID>(ambientOcclusionTexture.get()), PreviewSize);
        dirty = dirty || ImGui::SliderInt("Vertex uv index", &textureUVIndices.at(4), 0, MaxUVSets);
      }
    }
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!normalTexture.isValid());
    if (ImGui::CollapsingHeader("Normal Texture")) {
      if (normalTexture.isValid()) { // NOLINTNEXTLINE
        ImGui::Image(reinterpret_cast<ImTextureID>(normalTexture.get()), PreviewSize);
        dirty = dirty || ImGui::SliderInt("Vertex uv index", &textureUVIndices.at(1), 0, MaxUVSets);
      }
    }
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!emissiveTexture.isValid());
    if (ImGui::CollapsingHeader("Emissive Texture")) {
      if (emissiveTexture.isValid()) { // NOLINTNEXTLINE
        ImGui::Image(reinterpret_cast<ImTextureID>(emissiveTexture.get()), PreviewSize);
        dirty = dirty || ImGui::SliderInt("Vertex uv index", &textureUVIndices.at(6), 0, MaxUVSets);
      }
    }
    ImGui::EndDisabled();

    ImGui::BeginDisabled(!reflectanceTexture.isValid());
    if (ImGui::CollapsingHeader("Reflectance Texture")) {
      if (reflectanceTexture.isValid()) { // NOLINTNEXTLINE
        ImGui::Image(reinterpret_cast<ImTextureID>(reflectanceTexture.get()), PreviewSize);
        dirty = dirty || ImGui::SliderInt("Vertex uv index", &textureUVIndices.at(5), 0, MaxUVSets);
      }
    }
    ImGui::EndDisabled();

    ImGui::TreePop();
  }

  if (preview.isValid()) {
    ImGui::Image( // NOLINTNEXTLINE
        reinterpret_cast<ImTextureID>(preview.get()), PreviewSize);
  }
}

auto Material::Update(const Graphics::GraphicsContext &context) -> Error {
  if (!dirty && obtainedSSBOIndex) {
    return {};
  }

  dirty = false;

  if (!obtainedSSBOIndex) {
    materialSSBOIndex = CHECK_RES(RendererInstance.GetNewMaterialIndex());
    obtainedSSBOIndex = true;
  }

  return Write(context);
}

inline auto WriteAddress(const Graphics::GraphicsContext &context, Ref<Graphics::Texture> &texture, Math::Uvec2 &out) -> Error {
  if (!texture.isValid()) {
    out.x = 0UL;
    out.y = 0UL;

    return {};
  }

  out.x = CHECK_RES(texture->GetAddress(context, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE));
  out.y = CHECK_RES(texture->GetSampler(context));

  return {};
}

auto Material::Write(const Graphics::GraphicsContext &context) -> Error {
  MaterialData materialData{};

  materialData.albedoFactor[0] = albedoFactor.x;
  materialData.albedoFactor[1] = albedoFactor.y;
  materialData.albedoFactor[2] = albedoFactor.z;
  materialData.albedoFactor[3] = albedoFactor.w;

  materialData.roughnessFactor = roughnessFactor;
  materialData.metallicFactor = metallicFactor;
  materialData.reflectanceFactor = reflectanceFactor;

  materialData.emissiveFactor[0] = emissiveFactor.x;
  materialData.emissiveFactor[1] = emissiveFactor.y;
  materialData.emissiveFactor[2] = emissiveFactor.z;

  materialData.alphaCutoff = alphaCutoff;
  materialData.alphaMode = static_cast<uint32_t>(alphaMode);
  materialData.cullMode = static_cast<uint32_t>(cullMode);

  CHECK_ERR(WriteAddress(context, albedoTexture, materialData.AlbedoAddress));
  CHECK_ERR(WriteAddress(context, normalTexture, materialData.NormalAddress));
  CHECK_ERR(WriteAddress(context, metallicRoughnessTexture, materialData.MetallicRoughnessAddress));
  CHECK_ERR(WriteAddress(context, ambientOcclusionTexture, materialData.AmbientOcclusionAddress));
  CHECK_ERR(WriteAddress(context, reflectanceTexture, materialData.ReflectanceAddress));
  CHECK_ERR(WriteAddress(context, emissiveTexture, materialData.EmissiveAddress));

  uint64_t packedIndices = 0;
  for (size_t i = 0; i < textureUVIndices.size(); ++i) {
    packedIndices |= (static_cast<uint64_t>(textureUVIndices.at(i)) << (i * UINT8_WIDTH));
  }
  materialData.textureUVIndices[0] = packedIndices & ~0U;
  materialData.textureUVIndices[1] = (packedIndices >> UINT32_WIDTH) & ~0U;

  auto *ptr = RendererInstance.GetMaterialUploadManager().GetPtrAt(materialSSBOIndex);
  memcpy(ptr, &materialData, sizeof(MaterialData));
  RendererInstance.GetMaterialUploadManager().MarkUpdated(materialSSBOIndex);

  return {};
}

[[nodiscard]] auto Material::GetMainSortKey() const -> uint64_t {
  Hash::Hasher hasher;

  hasher.Add(shader ? shader->hash() : 0);
  hasher.Add(albedoTexture ? (void *)albedoTexture->view : nullptr);
  hasher.Add(metallicRoughnessTexture ? (void *)metallicRoughnessTexture->view : nullptr);
  hasher.Add(ambientOcclusionTexture ? (void *)ambientOcclusionTexture->view : nullptr);
  hasher.Add(reflectanceTexture ? (void *)reflectanceTexture->view : nullptr);
  hasher.Add(emissiveTexture ? (void *)emissiveTexture->view : nullptr);

  return hasher.Get();
}

[[nodiscard]] auto Material::GetSecondarySortKey() const -> uint64_t {
  Hash::Hasher hasher;

  hasher.Add(cullMode);
  hasher.Add((uint32_t)alphaMode);
  hasher.Add(albedoFactor.Hash());
  hasher.Add(std::hash<float>()(roughnessFactor));
  hasher.Add(std::hash<float>()(metallicFactor));
  hasher.Add(std::hash<float>()(reflectanceFactor));
  hasher.Add(emissiveFactor.Hash());

  return hasher.Get();
}

auto GetMaterialClass() -> ::LuaWrap::LuaClass {
  return {.Name = "Material",
          .Type = LuaMaterial::GetType(),
          .Methods =
              {
                  {"setCullMode", LuaMaterial::wrap_setCullMode},
                  {"getCullMode", LuaMaterial::wrap_getCullMode},
                  {"setAlphaMode", LuaMaterial::wrap_setAlphaMode},
                  {"getAlphaMode", LuaMaterial::wrap_getAlphaMode},
                  {"setTextureUVIndex", LuaMaterial::wrap_setTextureUVIndex},
                  {"getTextureUVIndex", LuaMaterial::wrap_getTextureUVIndex},
              },
          .Components = {
              DisplayNameComponent,
              UserdataComponent,
          }};
}
} // namespace Engine::Renderer