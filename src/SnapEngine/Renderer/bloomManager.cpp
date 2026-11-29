#include "bloomManager.hpp"
#include "Graphics/draw.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/renderState.hpp"
#include "Graphics/shader.hpp"
#include "Graphics/texture.hpp"
#include "Graphics/uniformWriter.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/console.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Renderer/rendertargetManager.hpp"
#include "Scene/camera.hpp"
#include "renderer.hpp"
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Engine::Renderer {

auto BloomManager::Initialize(const Graphics::GraphicsContext &context) -> Error {
  // clang-format off
  DownsampleShader = CHECK_RES(Graphics::Shader::Create(context, "PostProcessing/Bloom/bloomDownsample", "Bloom downsample shader"));
  UpsampleShader =   CHECK_RES(Graphics::Shader::Create(context, "PostProcessing/Bloom/bloomUpsample",   "Bloom upsample shader"  ));
  ThresholdShader =  CHECK_RES(Graphics::Shader::Create(context, "PostProcessing/Bloom/bloomThreshold",  "Bloom threshold shader" ));
  DirtShader =       CHECK_RES(Graphics::Shader::Create(context, "PostProcessing/Bloom/bloomApplyDirt",  "Bloom dirt shader"      ));
  // clang-format on

  DirtTexture = CHECK_RES(Graphics::Texture::FromFile(context, "Graphics/Assets/lens_dirt.DDS", VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));

  return {};
}

auto BloomManager::Deinitialize() -> void {
  DownsampleShader = nullptr;
  UpsampleShader = nullptr;
  ThresholdShader = nullptr;
  DirtShader = nullptr;
  DirtTexture = nullptr;
}

// NOLINTNEXTLINE
auto BloomManager::ApplyBloom(const Graphics::GraphicsContext &context, Camera &camera) -> Error {

  const auto &renderTargets = camera.GetRendertargets();
  auto &textures = camera.GetOwnedTextures();

  auto *downsampleChain = CHECK_RES(GlobalRenderTargetManager.GetRendertarget(context, renderTargets.BloomDownsampleChain));
  textures.BloomDownsampleChain = downsampleChain->GetTexture();

  auto mipCount = textures.BloomDownsampleChain->subresourceRange.levelCount;
  if (mipCount < 2) {
    return {};
  }

  std::vector<Ref<Graphics::Texture>> views;

  for (uint32_t mip = 0; mip < textures.BloomDownsampleChain->subresourceRange.levelCount; mip++) {
    auto view = CHECK_RES(downsampleChain->GetTexture(context, VkImageSubresourceRange{
                                                                   .baseMipLevel = mip,
                                                                   .levelCount = 1,
                                                                   .baseArrayLayer = 0,
                                                                   .layerCount = 1,
                                                               }));

    views.emplace_back(view);
  }

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .blendMode = Graphics::BlendmodeNone,
                                                                 .texture = views.at(0),
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                             }}));

  Graphics::RenderState::SetDepthMode(false, false, VK_COMPARE_OP_ALWAYS);

  Graphics::RenderState::SetShader(ThresholdShader);

  CHECK_ERR(Graphics::UniformWriter::Send(ThresholdShader, "threshold", 0.0F));

  CHECK_ERR(ThresholdShader->Send(context, "mainScene", textures.TAA));

  CHECK_ERR(DrawFullScreen(context));

  Graphics::RenderState::SetShader(DownsampleShader);

  auto maxDownsampleMip = std::min(mipCount - 1, static_cast<uint32_t>(8)); // NOLINT

  for (uint32_t mipLevel = 1; mipLevel < maxDownsampleMip; ++mipLevel) {
    assert(mipLevel < views.size());
    auto &view = views.at(mipLevel);

    CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                   .blendMode = Graphics::BlendmodeNone,
                                                                   .texture = view,
                                                                   .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                                               }}));

    CHECK_ERR(DownsampleShader->Send(context, "mainScene", views.at(mipLevel - 1)));

    CHECK_ERR(Graphics::UniformWriter::Send(DownsampleShader, {"viewportSize"}, Math::Uvec2(view->GetWidth(), view->GetHeight())));

    CHECK_ERR(DrawFullScreen(context));
  }

  Graphics::RenderState::SetShader(UpsampleShader);

  // NOLINTNEXTLINE
  CHECK_ERR(Graphics::UniformWriter::Send(UpsampleShader, {"intensity"}, 0.25F));
  CHECK_ERR(Graphics::UniformWriter::Send(UpsampleShader, {"viewportSize"},
                                          Math::Uvec2(textures.BloomDownsampleChain->GetWidth(), textures.BloomDownsampleChain->GetHeight())));

  for (auto mipLevel = maxDownsampleMip - 1; mipLevel > 1; --mipLevel) {
    assert(mipLevel < views.size());
    auto &view = views.at(mipLevel);

    CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                   .blendMode = Graphics::BlendmodeAdditive,
                                                                   .texture = views.at(mipLevel - 1),
                                                                   .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                               }}));

    CHECK_ERR(UpsampleShader->Send(context, "mainScene", view));
    CHECK_ERR(DrawFullScreen(context));
  }

  Graphics::RenderState::SetShader(DirtShader);
  CHECK_ERR(DirtShader->Send(context, "mainScene", DirtTexture));

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .blendMode = Graphics::BlendmodeMultiply,
                                                                 .texture = views.at(1),
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                             }}));

  CHECK_ERR(DrawFullScreen(context));

  auto *descriptor = CHECK_RES(GlobalRenderTargetManager.GetRendertarget(context, renderTargets.IncomingLight));
  textures.BloomFinal = CHECK_RES(descriptor->GetTexture(context, Camera::BaseMipRange));

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .blendMode = Graphics::BlendmodeAdditive,
                                                                 .texture = textures.BloomFinal,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                                             }}));

  Graphics::RenderState::SetShader({});
  CHECK_ERR(Graphics::Draw(context, textures.TAA));
  CHECK_ERR(Graphics::Draw(context, views.at(1)));

  ERR_ASSERT(CHECK_RES(GlobalRenderTargetManager.ReleaseRendertarget(textures.BloomDownsampleChain)));

  return {};
}
} // namespace Engine::Renderer