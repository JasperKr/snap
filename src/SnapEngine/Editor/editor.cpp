#include "editor.hpp"
#include "Editor/graphicsDebugTools.hpp"
#include "Editor/gui.hpp"
#include "Editor/icons.hpp"
#include "Editor/lineDrawer.hpp"
#include "Graphics/buffer.hpp"
#include "Graphics/draw.hpp"
#include "Graphics/graphics.hpp"
#include "Graphics/graphicsContext.hpp"
#include "Graphics/graphicsState.hpp"
#include "Graphics/renderState.hpp"
#include "Graphics/renderTarget.hpp"
#include "Graphics/shader.hpp"
#include "Graphics/uniformWriter.hpp"
#include "Modules/Helpers/utils.hpp"
#include "Modules/Math/eulerAngle.hpp"
#include "Modules/Math/math.hpp"
#include "Modules/Math/quaternion.hpp"
#include "Modules/Math/ray.hpp"
#include "Modules/Math/vector.hpp"
#include "Modules/error.hpp"
#include "Modules/object.hpp"
#include "Modules/timer.hpp"
#include "Modules/window.hpp"
#include "Renderer/shaderManager.hpp"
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
#include "Scene/Geometry/rigidbody.hpp"
#include "Scene/camera.hpp"
#include "Scene/displayName.hpp"
#include "Scene/scene.hpp"
#include "Scene/transform.hpp"
#include "flecs/addons/cpp/c_types.hpp"
#include "flecs/addons/cpp/entity.hpp"
#include "renderer.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <imgui.h>

#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace Engine {

std::queue<PickEntityReadback> Editor::PickedEntities{};
MoveData Editor::MoveInfo{};

std::vector<flecs::entity> Editor::SelectedEntities{};
flecs::entity Editor::EditorCamera{};
Camera Editor::OutlineCamera{};
EditorStyle Editor::Style{};

auto EntityName(const flecs::entity &entity) -> std::string_view {
  const char *entityName = entity.name();

  if (entityName == nullptr || std::string_view(entityName).empty()) {
    if (entity != flecs::ChildOf) {
      entityName = "Unnamed Component";
    } else {
      entityName = "Unnamed Entity";
    }
  }

  const auto *name = entity.try_get<DisplayName>();
  if (name != nullptr && !name->Name.empty()) {
    entityName = name->Name.c_str();
  }

  return {entityName};
}

struct HierarchyInterfaceInfo {
  std::vector<uint32_t> selectedEntityIndices;
  std::vector<flecs::entity> entities;
  std::vector<bool> preSearchOpenedState;
  uint32_t currentIndex{};
  uint32_t clickedEntityIndex{};
  uint32_t lastClickedEntityIndex{};
  flecs::entity clickedEntity;
  bool loadPreSearchState;
};

auto DrawEntity(const flecs::entity &entity, bool partOfTree, HierarchyInterfaceInfo &info) -> bool {
  auto entityName = EntityName(entity);

  ImGui::PushID(static_cast<int>(entity.id()));
  ImGuiTreeNodeFlags nodeFlags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_OpenOnDoubleClick;

  if (std::ranges::contains(Editor::SelectedEntities, entity)) {
    // NOLINTNEXTLINE
    nodeFlags |= ImGuiTreeNodeFlags_Selected;
    info.selectedEntityIndices.emplace_back(info.currentIndex);
  }

  if (partOfTree) {
    ImGui::SetNextItemOpen(true);
  }

  if (info.loadPreSearchState) {
    ImGui::SetNextItemOpen(info.preSearchOpenedState.at(info.currentIndex));
  }

  bool node = ImGui::TreeNodeEx(entityName.data(), nodeFlags);

  if (ImGui::IsItemClicked()) {
    info.clickedEntity = entity;
    info.clickedEntityIndex = info.currentIndex;
  }

  return node;
}

inline auto fuzzyMatch(const std::string_view &pattern, const std::string_view &str) -> bool {
  size_t index = 0;
  for (char character : str) {
    if (index < pattern.size() && tolower(character) == tolower(pattern[index])) {
      ++index;
    }
  }
  return index == pattern.size();
}

inline auto matchesRecursive(const flecs::entity &entity, const std::string_view &filter) -> MatchType {
  if (filter.empty()) {
    return MatchType::This; // If filter is empty, match all entities
  }

  if (fuzzyMatch(filter, std::string_view(entity.name()))) {
    return MatchType::This;
  }

  auto matches = MatchType::None;
  entity.children([&](flecs::entity child) -> void {
    if (matches != MatchType::None) {
      return; // If a match has already been found, skip further checks
    }

    if (matchesRecursive(child, filter) != MatchType::None) {
      matches = MatchType::Child;
    }
  });

  return matches;
}

auto DrawEntityHierarchy(const flecs::entity &entity, std::string_view filter, std::vector<flecs::entity> &selected, HierarchyInterfaceInfo &info) -> void {
  auto match = matchesRecursive(entity, filter);
  if (match == MatchType::None) {
    return; // Skip entities that don't match the filter
  }

  const char *entityName = entity.name();
  if (strcmp(entityName, "flecs") == 0 || strcmp(entityName, "Engine") == 0) {
    return; // Skip internal flecs root entity
  }

  // Skip systems
  if (entity.has(flecs::System)) {
    return;
  }

  bool partOfTree = false;
  if (!selected.empty()) {
    partOfTree = selected.back() == entity;

    if (partOfTree) {
      selected.pop_back();
    }

    if (selected.empty()) {
      partOfTree = false; // Don't force open last entity
    }
  }

  bool drawChildren = DrawEntity(entity, partOfTree || (match != MatchType::None && !filter.empty()), info);
  if (filter.empty() && !info.loadPreSearchState) {
    info.preSearchOpenedState.emplace_back(drawChildren);
  }

  info.entities.emplace_back(entity);
  info.currentIndex++;

  if (match == MatchType::This) {
    // If this entity matches, all children should be shown regardless of their names
    filter = "";
  }

  if (drawChildren) {
    entity.children([&](flecs::entity child) -> void { DrawEntityHierarchy(child, filter, selected, info); });
    ImGui::TreePop();
  }

  ImGui::PopID();
}

inline auto DrawAddComponentPopup(flecs::entity parent) {
  if (ImGui::BeginMenu("Physics")) {
    if (ImGui::BeginMenu("Shapes")) {
      if (ImGui::MenuItem("Box shape")) {
        parent.add<Physics::BoxShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Sphere shape")) {
        parent.add<Physics::SphereShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Capsule shape")) {
        parent.add<Physics::CapsuleShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Tapered capsule shape")) {
        parent.add<Physics::TaperedCapsuleShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Cylinder shape")) {
        parent.add<Physics::CylinderShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Tapered cylinder shape")) {
        parent.add<Physics::TaperedCylinderShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Convex hull shape")) {
        parent.add<Physics::ConvexHullShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Plane shape")) {
        parent.add<Physics::PlaneShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Mesh shape")) {
        parent.add<Physics::MeshShape>();
        ImGui::CloseCurrentPopup();
      }

      if (ImGui::MenuItem("Height field shape")) {
        parent.add<Physics::HeightFieldShape>();
        ImGui::CloseCurrentPopup();
      }

      ImGui::EndMenu();
    }

    if (ImGui::MenuItem("Rigidbody")) {
      parent.add<Physics::Rigidbody>();
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndMenu();
  }
}

inline auto DrawRendererDebugInfo() -> Error {
#ifndef NDEBUG

  if (ImGui::Begin("Renderer debug info")) {
    auto &info = Renderer::RendererInstance.Geometry.DebugInfo;

    ImGui::Text("Clusters rendered: %u", info.ClusterCount);
    ImGui::Text("Clusters culled: %u", info.ClustersCulled);
    ImGui::Text("Models rendered: %u", info.ModelCount);
    ImGui::Text("Models culled: %u", info.ModelsCulled);

    static std::array<const char *, 2> MaterialDrawModes = {"Opaque + Masked", "Transparent"};
    static std::array<const char *, 3> CullModes = {"None", "Front", "Back"};

    if (ImGui::BeginTable("Render stage info", 4)) {
      for (int row = 0; row < 4; row++) {
        ImGui::TableNextRow();
        for (int column = 0; column < 3; column++) {
          ImGui::TableSetColumnIndex(column);
          if (row == 0) {
            if (column != 0) {
              ImGui::Text("%s", MaterialDrawModes.at(column - 1));
            }
          } else if (column == 0) {
            ImGui::Text("%s", CullModes.at(row - 1));
          } else {
            ImGui::Text("%u", info.DrawVariantCounts.at(((column - 1) * 3) + row - 1));
          }
        }
      }
      ImGui::EndTable();
    }

    using RenderError = Renderer::SceneGeometry::RenderError;

    static Utils::EnumStringHelper<RenderError> ErrorStringHelper{{
        {"None", RenderError::None},
        {"Invalid binary search - not found", RenderError::Invalid_Binary_Search_Not_Found},
        {"Invalid binary search - iteration limit", RenderError::Invalid_Binary_Search_Iteration_Limit},
        {"Invalid prefix sum", RenderError::Invalid_Prefix_Sum},
        {"Invalid item to prefix sum", RenderError::Invalid_Item_To_Prefix_Sum},
    }};

    if ((uint32_t)info.ErrorCode != 0) {
      for (const auto bit : Utils::BitMaskRange<uint32_t>(static_cast<uint32_t>(info.ErrorCode))) {
        ImGui::TextColored(ImVec4(0.9, 0.1, 0.1, 1.0), "Rendering error: %s", ErrorStringHelper.ToString(static_cast<RenderError>(bit)).data());
      }
    }
  }

  ImGui::End();
#endif

  return {};
}

inline auto DrawEntityEditor(flecs::entity entity, const Ref<Scene> &scene) -> void {
  if (Editor::SelectedEntities.empty()) {
    return;
  }

  // Does this need to be destroyed?
  auto transform = scene->world.component<Transform>();
  auto &style = ImGui::GetStyle();

  float widthAvailable = ImGui::GetContentRegionAvail().x;
  float cursorPosX = ImGui::GetCursorScreenPos().x;
  auto *drawList = ImGui::GetWindowDrawList();
  drawList->ChannelsSplit(2);

  static flecs::entity lastEntitySelected;
  static constexpr float AnimationTime = 0.1F;

  // first bool: is currently opened, second vec2: x: animation time, y: size, z: last size for scissor
  static std::unordered_map<uint64_t, std::pair<bool, Math::Vec3>> widgetStates;

  if (lastEntitySelected != entity) {
    widgetStates.clear();
    lastEntitySelected = entity;
  }

  ImGui::PushID(static_cast<int>(entity.id()));
  entity.each([&](flecs::id identifier) -> auto {
    if (!identifier.is_entity()) {
      return;
    }

    auto componentEntity = identifier.entity();

    if (componentEntity == flecs::ChildOf || !componentEntity.is_valid()) {
      return;
    }

    auto componentName = EntityName(componentEntity);

    auto iter = scene->drawFunctions.find(componentEntity.id());
    if (iter != scene->drawFunctions.end()) {
      ImGui::PushID(static_cast<int>(componentEntity.id()));
      auto name = std::format("{}", componentName.data());

      ImGui::BeginGroup();
      drawList->ChannelsSetCurrent(1);
      auto clipMin = ImGui::GetCursorScreenPos();
      float clipHeight = 100.0F;
      bool wasAnimating = false;

      auto widgetID = componentEntity.id();

      if (widgetStates.contains(widgetID)) {
        clipHeight = widgetStates.at(widgetID).second.z;
      }

      auto clipMax = clipMin;
      clipMax.x += widthAvailable;
      clipMax.y += clipHeight;

      ImGui::PushClipRect(clipMin, clipMax, true);

      ImGui::Dummy(ImVec2(0, style.ItemSpacing.y / 2.0F));
      bool node = ImGui::TreeNodeEx(name.c_str(), iter->second.defaultOpen ? ImGuiTreeNodeFlags_DefaultOpen : 0);
      float cursorHeightAfterNode = ImGui::GetCursorPosY();
      float treeNodeHeight = ImGui::GetItemRectSize().y + style.ItemSpacing.y;
      ImGui::SameLine();

      if (widgetStates.contains(widgetID)) {
        wasAnimating = (node && !widgetStates.at(widgetID).first) || (!node && widgetStates.at(widgetID).first);
      }

      if (!node && wasAnimating) {
        ImGui::Indent();
      }

      Gui::PushBlankButtonStyle();
      ImGui::PushFont(Gui::IconsFont, 0.0F);
      float width = ImGui::CalcTextSize(Gui::Icon_more_horiz).x;

      ImGui::SetCursorPosX(widthAvailable - width);
      ImGui::SetNextItemWidth(std::max(width, 1.0F));
      if (ImGui::SmallButton(Gui::Icon_more_horiz)) {
        ImGui::OpenPopup("Component options");
      }

      bool isTransform = componentEntity == transform;
      ImGui::PopFont();

      if (ecs_has_id(scene->world, componentEntity, EcsCanToggle)) {
        ImGui::SameLine();
        ImGui::SetCursorPosX(widthAvailable - width - (style.ItemSpacing.x * 3.0F));

        bool enabled = componentEntity.enabled();
        if (ImGui::Checkbox("##Enable", &enabled)) {
          entity.enable(componentEntity.id(), enabled);
        }
      }

      Gui::PopBlankButtonStyle();
      bool removed = false;

      if (ImGui::BeginPopup("Component options")) {
        Gui::PushBlankButtonStyle();

        ImGui::BeginDisabled(isTransform);

        if (ImGui::Button("Remove component") && !isTransform) {
          entity.remove(componentEntity);

          removed = true;
        }

        ImGui::EndDisabled();

        Gui::PopBlankButtonStyle();
        ImGui::EndPopup();
      }

      if (node || wasAnimating) {
        if (!removed) {
          static std::vector<flecs::entity> filtered;
          filtered.clear();

          for (flecs::entity selected : Editor::SelectedEntities) {
            if (selected.has(componentEntity)) {
              filtered.emplace_back(selected);
            }
          }

          iter->second.func(entity, filtered);
        }

        if (node) {
          ImGui::TreePop();
        } else {
          ImGui::Unindent();
        }
      }
      ImGui::Dummy(ImVec2(0, style.ItemSpacing.y / 2.0F));

      ImGui::PopClipRect();
      ImGui::EndGroup();
      auto min = ImGui::GetItemRectMin();
      auto max = ImGui::GetItemRectMax();

      float animatedSize = max.y - min.y;
      float nextAnimatedSize = max.y - min.y;

      if (!node && wasAnimating) {
        animatedSize = treeNodeHeight + (style.ItemSpacing.y * 2.0F);
        nextAnimatedSize = treeNodeHeight + (style.ItemSpacing.y * 2.0F);
      }

      if (!widgetStates.contains(widgetID)) {
        auto &widgetState = widgetStates[widgetID];

        widgetState.second.x = 0.0F;
        widgetState.second.y = animatedSize;
        widgetState.second.z = widgetState.second.y;
      }

      auto &widgetState = widgetStates.at(widgetID);
      bool animating = false;

      if (node && !widgetState.first) { // Opening
        // Animation finished
        if (widgetState.second.x >= AnimationTime || animatedSize == widgetState.second.y) {
          widgetState.first = true;
        } else {
          animating = true;
        }

        animatedSize = std::lerp(widgetState.second.y, animatedSize, widgetState.second.x / AnimationTime);
        widgetState.second.x = std::min(AnimationTime, widgetState.second.x + static_cast<float>(Timer::GetDelta()));
        nextAnimatedSize = std::lerp(widgetState.second.y, nextAnimatedSize, widgetState.second.x / AnimationTime);
      } else if (!node && widgetState.first) { // Closing
        // Animation finished
        if (widgetState.second.x >= AnimationTime || animatedSize == widgetState.second.y) {
          widgetState.first = false;
        } else {
          animating = true;
        }

        animating = true;
        animatedSize = std::lerp(widgetState.second.y, animatedSize, widgetState.second.x / AnimationTime);
        widgetState.second.x = std::min(AnimationTime, widgetState.second.x + static_cast<float>(Timer::GetDelta()));
        nextAnimatedSize = std::lerp(widgetState.second.y, nextAnimatedSize, widgetState.second.x / AnimationTime);
      } else {
        widgetState.second.x = 0.0F;
        widgetState.second.y = animatedSize;
      }

      widgetState.second.z = nextAnimatedSize;
      max.x = cursorPosX + widthAvailable;
      max.y = min.y + animatedSize;

      if (animating) {
        ImGui::SetCursorPosY(cursorHeightAfterNode + (style.ItemSpacing.y / 2.0F));
        ImGui::Dummy(ImVec2(0, animatedSize - treeNodeHeight - (style.ItemSpacing.y * 2.0F)));
      }

      drawList->ChannelsSetCurrent(0);
      drawList->AddRectFilled(min, max, 0x0AFFFFFF, style.FrameRounding);

      ImGui::PopID();
    }
  });

  drawList->ChannelsMerge();

  if (Gui::ButtonCentered("Add component")) {
    ImGui::OpenPopup("Add component");
  }

  if (ImGui::BeginPopup("Add component")) {
    DrawAddComponentPopup(entity);

    ImGui::EndPopup();
  }

  ImGui::PopID();
}

inline auto DrawTree(flecs::entity parent) -> void {
  auto *worldBounds = parent.try_get_mut<WorldBounds>();

  if (worldBounds != nullptr) {
    Renderer::RendererInstance.GetLineDrawer().OverlayWireframeBox(worldBounds->BoxBounds.Min, worldBounds->BoxBounds.Max, {0.7F, 0.7F, 0.7F, 1.0F}, 2.0F);
  }

  parent.children([&](flecs::entity child) -> void { DrawTree(child); });
}

auto ScreenSpaceBounds(Math::Vec3 pos, float radius, const Camera &camera) -> std::optional<Math::Vec4> {
  if (pos.z < camera.GetNearPlane() - radius) {
    return std::nullopt;
  }

  if (pos.z < radius + camera.GetNearPlane()) {
    return Math::Vec4(0.0, 0.0, 1.0, 1.0);
  }

  auto cmr = pos * radius;
  float czr2 = (pos.z * pos.z) - (radius * radius);

  float _vx = std::sqrt((pos.x * pos.x) + czr2);
  float minx = (_vx * pos.x - cmr.z) / (_vx * pos.z + cmr.x);
  float maxx = (_vx * pos.x + cmr.z) / (_vx * pos.z - cmr.x);

  float _vy = std::sqrt((pos.y * pos.y) + czr2);
  float miny = (_vy * pos.y - cmr.z) / (_vy * pos.z + cmr.y);
  float maxy = (_vy * pos.y + cmr.z) / (_vy * pos.z - cmr.y);

  float p00 = camera.Matrices.ProjectionMatrix.At(0, 0);
  float p11 = camera.Matrices.ProjectionMatrix.At(1, 1);

  auto aabb = Math::Vec4(minx * p00, miny * p11, maxx * p00, maxy * p11);

  auto temp = aabb;

  aabb.x = (temp.x * 0.5F) + 0.5F;
  aabb.y = (temp.w * 0.5F) + 0.5F;
  aabb.z = (temp.z * 0.5F) + 0.5F;
  aabb.w = (temp.y * 0.5F) + 0.5F;

  return aabb;
}

auto CheckGizmoIntersection() -> void {
  auto ray = Editor::EditorCamera.get<Camera>().GetRay(Editor::MoveInfo.CurrentMousePosition);
  auto scale = (Editor::MoveInfo.Origin - ray.Origin).Length() * 0.15F;

  float dist = -1.0F;
  Editor::MoveInfo.AxisHovered = TransformAxis::None;

  if (Editor::MoveInfo.Mode == TransformMode::Translate || Editor::MoveInfo.Mode == TransformMode::Scale) {
    auto xIntersection = ray.IntersectCapsule(Editor::MoveInfo.Origin, Editor::MoveInfo.Origin + Math::Vec3{scale, 0, 0}, scale * 0.1F);
    if ((dist < 0.0F || xIntersection < dist) && xIntersection >= 0.0F) {
      dist = xIntersection;
      Editor::MoveInfo.AxisHovered = TransformAxis::X;
    }

    auto yIntersection = ray.IntersectCapsule(Editor::MoveInfo.Origin, Editor::MoveInfo.Origin + Math::Vec3{0, scale, 0}, scale * 0.1F);
    if ((dist < 0.0F || yIntersection < dist) && yIntersection >= 0.0F) {
      dist = yIntersection;
      Editor::MoveInfo.AxisHovered = TransformAxis::Y;
    }

    auto zIntersection = ray.IntersectCapsule(Editor::MoveInfo.Origin, Editor::MoveInfo.Origin + Math::Vec3{0, 0, scale}, scale * 0.1F);
    if ((dist < 0.0F || zIntersection < dist) && zIntersection >= 0.0F) {
      dist = zIntersection;
      Editor::MoveInfo.AxisHovered = TransformAxis::Z;
    }
  } else if (Editor::MoveInfo.Mode == TransformMode::Rotate) {
    const float r90 = std::numbers::pi * 0.5F;

    auto xIntersection = ray.IntersectTorus(Editor::MoveInfo.Origin, Math::Conversions::ToQuaternion(Math::EulerAngle{0, r90, 0}), scale, scale * 0.1F);
    if ((dist < 0.0F || xIntersection < dist) && xIntersection >= 0.0F) {
      dist = xIntersection;
      Editor::MoveInfo.AxisHovered = TransformAxis::X;
    }

    auto yIntersection = ray.IntersectTorus(Editor::MoveInfo.Origin, Math::Conversions::ToQuaternion(Math::EulerAngle{r90, 0, 0}), scale, scale * 0.1F);
    if ((dist < 0.0F || yIntersection < dist) && yIntersection >= 0.0F) {
      dist = yIntersection;
      Editor::MoveInfo.AxisHovered = TransformAxis::Y;
    }

    auto zIntersection = ray.IntersectTorus(Editor::MoveInfo.Origin, Math::Conversions::ToQuaternion(Math::EulerAngle{0, 0, 0}), scale, scale * 0.1F);
    if ((dist < 0.0F || zIntersection < dist) && zIntersection >= 0.0F) {
      dist = zIntersection;
      Editor::MoveInfo.AxisHovered = TransformAxis::Z;
    }
  }
}

auto Editor::Initialize(const Graphics::GraphicsContext &context) -> Error {
  OutlineCamera = CHECK_RES(Camera::Create(context, 90.0F, {128, 128}, 0.1, 1000.0));
  OutlineCamera.SetSettings({
      .DoPostProcessing = false,
      .DrawPrimitives = false,
      .DepthOnly = true,
      .ForceOpaque = true,
  });

  return {};
}

auto Editor::RenderSelectedObjectsOutline(const Graphics::GraphicsContext &context, Scene &scene) -> Error {
  auto &camera = EditorCamera.get_mut<Camera>();
  auto &manager = Renderer::RendererInstance.ShaderManager;

  Editor::OutlineCamera.VerticalFOVRad = camera.VerticalFOVRad;
  Editor::OutlineCamera.AspectRatio = camera.AspectRatio;
  Editor::OutlineCamera.NearPlane = camera.NearPlane;
  Editor::OutlineCamera.FarPlane = camera.FarPlane;

  Editor::OutlineCamera.SetDimensions(camera.GetDimensions());
  Editor::OutlineCamera.Matrices = camera.Matrices;
  CHECK_ERR(Editor::OutlineCamera.WriteToBuffer());

  static std::vector<uint32_t> drawList;
  drawList.clear();

  for (const auto &entity : Editor::SelectedEntities) {
    const auto *geometry = entity.try_get<Geometry>();

    if (geometry != nullptr) {
      drawList.emplace_back(geometry->meshIndex);
    }
  }

  // Camera defaults to rendering everything with an empty draw list.
  if (drawList.empty()) {
    return {};
  }

  CHECK_ERR(Editor::OutlineCamera.Render(context, scene, &drawList));
  auto outline = CHECK_RES(manager.GetShader(Renderer::ShaderKey::Outline));

  Graphics::RenderState::SetShader(outline);
  CHECK_ERR(outline->Send(context, "DepthTexture", Editor::OutlineCamera.GetOwnedTextures().Depth));
  CHECK_ERR(Graphics::UniformWriter::Send(outline, "OutlineColor", Style.OutlineColor));

  Graphics::RenderState::SetDepthMode(false, false, VK_COMPARE_OP_ALWAYS);
  Graphics::RenderState::SetCullMode(VK_CULL_MODE_NONE);

  CHECK_ERR(Graphics::RenderState::SetRenderTargets(context, {Graphics::RenderState::RenderTarget{
                                                                 .blendMode = Graphics::DefaultBlendMode,
                                                                 .texture = camera.GetOwnedTextures().PostProcessed,
                                                                 .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
                                                             }}));

  CHECK_ERR(Renderer::DrawFullScreen(context));

  return {};
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity)
auto DrawEditorGUI(const Ref<Scene> &scene) -> Error {
  CHECK_ERR(DebugTools::ReadbackDebugger::GetInstance().DrawGUI(*Graphics::GetCurrentGraphicsContext()));

  if (ImGui::Begin("DDGI Debugger")) {
    ImGui::DragFloat("Persistence", &Renderer::RendererInstance.DDGIManager.UpdateRate, 0.01, 0.0F, 1.0F);
    // NOLINTNEXTLINE
    ImGui::Image(reinterpret_cast<ImTextureID>(Renderer::RendererInstance.DDGIManager.RadianceAtlas.get()), ImGui::GetContentRegionAvail());
  }
  ImGui::End();

  if (ImGui::GetTextLineHeightWithSpacing() == 0) {
    return {};
  }

  auto pickReadbackResult = CHECK_RES(Editor::PopEntityPickResult());
  std::vector<flecs::entity> SelectedEntityTree;
  static std::vector<flecs::entity> LastSelectedEntities;

  // Last != current prevents the ui from forcing the tree to open every tick
  if (!Editor::SelectedEntities.empty() && LastSelectedEntities != Editor::SelectedEntities) {
    flecs::entity current = Editor::SelectedEntities.front();

    while (current != flecs::entity::null()) {
      SelectedEntityTree.emplace_back(current);
      current = current.parent();
    }

    LastSelectedEntities = Editor::SelectedEntities;
  }

  if (pickReadbackResult != std::nullopt && Editor::MoveInfo.AxisHovered == TransformAxis::None) {
    auto &pickResult = pickReadbackResult.value();

    scene->world.each<Geometry>([&](flecs::entity entity, const Geometry &geometry) -> void {
      if (geometry.hasTlasIndex && geometry.tlasIndex == pickResult.InstanceID) {
        Editor::MoveInfo.Cancel();

        if (Editor::SelectedEntities.empty()) {
          Editor::SelectedEntities = {entity};
        } else {
          Editor::SelectedEntities = {};
        }
      }
    });
  }

  if (Editor::MoveInfo.AxisHovered != TransformAxis::None && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    Editor::SetTransformAxis(Editor::MoveInfo.AxisHovered);
  }

  Editor::MoveInfo.Transforms.clear();

  for (const auto entity : Editor::SelectedEntities) {
    auto *transform = entity.try_get_mut<Transform>();

    if (transform != nullptr) {
      Editor::MoveInfo.Transforms.emplace_back(transform);
    }
  }

  CheckGizmoIntersection();
  Editor::MoveInfo.Update();

  if (!Editor::SelectedEntities.empty()) {
    Editor::DrawGizmo();
  }

  ImGui::Begin(scene->name.c_str());

  static char buf[256] = {};                    // NOLINT
  ImGui::InputText("Search", buf, sizeof(buf)); // NOLINT
  ImGui::SameLine();

  ImGui::Separator();

  static float hierarchyHeightRatio = 0.5F; // NOLINT

  auto availableHeight = ImGui::GetContentRegionAvail().y;

  static HierarchyInterfaceInfo hierarchyInfo{
      .selectedEntityIndices = {},
      .entities = {},
      .currentIndex = 0,
      .clickedEntityIndex = UINT32_MAX,
      .lastClickedEntityIndex = UINT32_MAX,
      .clickedEntity = {},
  };

  hierarchyInfo.clickedEntityIndex = UINT32_MAX;
  hierarchyInfo.clickedEntity = {};
  hierarchyInfo.currentIndex = 0;
  hierarchyInfo.entities.clear();
  hierarchyInfo.selectedEntityIndices.clear();
  hierarchyInfo.loadPreSearchState = false;

  static bool wasSearching = false;

  if (std::string_view(buf).empty()) { // NOLINT
    if (wasSearching) {
      hierarchyInfo.loadPreSearchState = true;
    } else {
      hierarchyInfo.preSearchOpenedState.clear();
    }

    wasSearching = false;
  } else {
    wasSearching = true;
  }

  if (ImGui::BeginChild("Entity Hierarchy", ImVec2(0, availableHeight * hierarchyHeightRatio), // NOLINT
                        ImGuiChildFlags_Borders)) {
    scene->world.entity(0).children([&](flecs::entity entity) -> void {
      DrawEntityHierarchy(entity, std::string_view(buf), SelectedEntityTree, hierarchyInfo); // NOLINT
    });
  }
  ImGui::EndChild();

  static uint32_t lastRenderedEntityCount = 0;
  if (lastRenderedEntityCount != hierarchyInfo.currentIndex) {
    hierarchyInfo.lastClickedEntityIndex = UINT32_MAX;
  }
  lastRenderedEntityCount = hierarchyInfo.currentIndex;

  if (hierarchyInfo.clickedEntityIndex != UINT32_MAX) {
    if (ImGui::IsKeyDown(ImGuiKey_LeftShift)) {

      if (hierarchyInfo.lastClickedEntityIndex != UINT32_MAX) {
        uint32_t lowest = std::min(hierarchyInfo.clickedEntityIndex, hierarchyInfo.lastClickedEntityIndex);
        uint32_t highest = std::max(hierarchyInfo.clickedEntityIndex, hierarchyInfo.lastClickedEntityIndex);

        for (uint32_t index = lowest; index <= highest; index++) {
          flecs::entity entity = hierarchyInfo.entities.at(index);
          if (!std::ranges::contains(Editor::SelectedEntities, entity)) {
            Editor::SelectedEntities.emplace_back(entity);
          }
        }
      }
    } else if (ImGui::IsKeyDown(ImGuiKey_LeftCtrl)) {
      if (std::ranges::contains(Editor::SelectedEntities, hierarchyInfo.clickedEntity)) {
        Utils::UnorderedErase(Editor::SelectedEntities, hierarchyInfo.clickedEntity);
      } else {
        Editor::SelectedEntities.emplace_back(hierarchyInfo.clickedEntity);
      }
    } else {
      Editor::SelectedEntities = {hierarchyInfo.clickedEntity};
    }

    Editor::MoveInfo.UpdatedTransformAxis = true;
    hierarchyInfo.lastClickedEntityIndex = hierarchyInfo.clickedEntityIndex;
  }

  auto cursorPos = ImGui::GetCursorPos();

  if (ImGui::GetContentRegionAvail().x == 0) {
    ImGui::End();
    return {};
  }

  ImGui::InvisibleButton(" ", ImVec2(ImGui::GetContentRegionAvail().x, ImGui::GetTextLineHeightWithSpacing()));

  if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
    hierarchyHeightRatio += ImGui::GetIO().MouseDelta.y / availableHeight;
    hierarchyHeightRatio = std::clamp(hierarchyHeightRatio, 0.1F, 0.9F); // NOLINT
  }

  bool stylePushed = false;

  if (ImGui::IsItemHovered()) {
    ImGui::PushStyleColor(ImGuiCol_Separator, ImGui::GetStyle().Colors[ImGuiCol_SeparatorHovered]);
    stylePushed = true;
  }
  ImGui::SetCursorPos(cursorPos);

  ImGui::SeparatorText("");

  if (stylePushed) {
    ImGui::PopStyleColor();
  }

  if (!Editor::SelectedEntities.empty()) {
    if (ImGui::BeginChild("Selected Entity", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
      DrawEntityEditor(Editor::SelectedEntities.front(), scene);
    }
    ImGui::EndChild();
  }

  ImGui::End();

  CHECK_ERR(DrawRendererDebugInfo());

  return {};
}

auto Editor::PickEntity(const Graphics::GraphicsContext &context, Math::Vec2 mousePos) -> Error {
  auto shader = CHECK_RES(Renderer::RendererInstance.GetShaderManager().GetShader(Renderer::ShaderKey::ObjectPicker));
  auto &tlas = Renderer::RendererInstance.GetSceneTLAS();

  Graphics::BufferCreationInfo info{
      .size = sizeof(uint32_t) * 4,
      .usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
      .stagingBuffer = true,
      .persistentMapping = true,
      .debugName = "Entity Pick Buffer",
  };

  auto pickBuffer = CHECK_RES(Graphics::Buffer::Create(context, info));

  const auto &camera = Editor::EditorCamera.get<Camera>();

  CHECK_ERR(shader->Send(context, {"SceneBVH"}, tlas));
  CHECK_ERR(shader->Send(context, {"CameraData"}, {camera.GetBuffer(), Graphics::StorageBuffer::read}));
  CHECK_ERR(shader->Send(context, {"TraceResults"}, {pickBuffer, Graphics::StorageBuffer::write}));

  CHECK_ERR(Graphics::UniformWriter::Send(shader, {"uv"}, mousePos));
  Graphics::RenderState::SetShader(shader);
  CHECK_ERR(Graphics::Dispatch(context, {1, 1, 1}));

  auto readback = CHECK_RES(pickBuffer->Readback(context));

  PickEntityReadback pickReadback{
      .Buffer = pickBuffer,
      .Readback = readback,
  };

  PickedEntities.push(pickReadback);

  return {};
}

auto Editor::PopEntityPickResult() -> Result<std::optional<PickEntityResult>> {
  if (PickedEntities.empty()) {
    return std::nullopt;
  }

  auto pickReadback = PickedEntities.front();

  if (!pickReadback.Readback.isValid()) {
    PickedEntities.pop();
    return std::nullopt;
  }

  std::lock_guard<std::mutex> lock(pickReadback.Readback->mutex);

  if (!pickReadback.Readback->completed) {
    return std::nullopt;
  }

  PickedEntities.pop();

  if (Error::IsError(pickReadback.Readback->error)) {
    return pickReadback.Readback->error;
  }

  auto data = pickReadback.Readback->data;

  struct PickResult {
    uint32_t instanceID;
    uint32_t primitiveID;
    uint32_t hit;
    uint32_t padding;
  };

  const auto *pickResult = // NOLINTNEXTLINE
      reinterpret_cast<const PickResult *>(data->GetData());

  if (pickResult->hit == 0) {
    return std::nullopt;
  }

  PickEntityResult pickedEntity;
  pickedEntity.PrimitiveID = pickResult->primitiveID;
  pickedEntity.InstanceID = pickResult->instanceID;

  return pickedEntity;
}

auto GizmoTranslation(const MoveData &moveData, const Math::Ray &currentRay) -> Math::Vec3 {
  Math::Vec3 OriginToCamera = currentRay.Origin - moveData.Origin;

  switch (moveData.Axis) {
  case TransformAxis::None:
    return {};
  case TransformAxis::X: // Plane on to X axis, normal = OriginToCamera
  {
    Math::Vec3 normal = OriginToCamera;
    normal.x = 0.0F;
    normal = normal.Normalize();
    Math::Plane plane(moveData.Origin, normal);
    auto intersection = currentRay.IntersectPlane2Way(plane);
    if (!intersection.has_value()) {
      return {};
    }

    Math::Vec3 intersectionPoint = intersection.value();
    Math::Vec3 translation = intersectionPoint - moveData.Origin;
    translation.y = 0.0F;
    translation.z = 0.0F;

    return translation;
  }
  case TransformAxis::Y: // Plane on to Y axis, normal = OriginToCamera
  {
    Math::Vec3 normal = OriginToCamera;
    normal.y = 0.0F;
    normal = normal.Normalize();
    Math::Plane plane(moveData.Origin, normal);
    auto intersection = currentRay.IntersectPlane2Way(plane);
    if (!intersection.has_value()) {
      return {};
    }

    Math::Vec3 intersectionPoint = intersection.value();
    Math::Vec3 translation = intersectionPoint - moveData.Origin;
    translation.x = 0.0F;
    translation.z = 0.0F;

    return translation;
  }
  case TransformAxis::Z: // Plane on to Z axis, normal = OriginToCamera
  {
    Math::Vec3 normal = OriginToCamera;
    normal.z = 0.0F;
    normal = normal.Normalize();
    Math::Plane plane(moveData.Origin, normal);
    auto intersection = currentRay.IntersectPlane2Way(plane);
    if (!intersection.has_value()) {
      return {};
    }

    Math::Vec3 intersectionPoint = intersection.value();
    Math::Vec3 translation = intersectionPoint - moveData.Origin;
    translation.x = 0.0F;
    translation.y = 0.0F;

    return translation;
  }
  case TransformAxis::XY: // Plane on to XY plane
  {
    Math::Plane plane(moveData.Origin, Math::Vec3(0.0F, 0.0F, 1.0F));
    auto intersection = currentRay.IntersectPlane2Way(plane);
    if (!intersection.has_value()) {
      return {};
    }

    Math::Vec3 intersectionPoint = intersection.value();
    Math::Vec3 translation = intersectionPoint - moveData.Origin;
    translation.z = 0.0F;

    return translation;
  }
  case TransformAxis::XZ: // Plane on to XZ plane
  {
    Math::Plane plane(moveData.Origin, Math::Vec3(0.0F, 1.0F, 0.0F));
    auto intersection = currentRay.IntersectPlane2Way(plane);
    if (!intersection.has_value()) {
      return {};
    }

    Math::Vec3 intersectionPoint = intersection.value();
    Math::Vec3 translation = intersectionPoint - moveData.Origin;
    translation.y = 0.0F;

    return translation;
  }
  case TransformAxis::YZ: // Plane on to YZ plane
  {
    Math::Plane plane(moveData.Origin, Math::Vec3(1.0F, 0.0F, 0.0F));
    auto intersection = currentRay.IntersectPlane2Way(plane);
    if (!intersection.has_value()) {
      return {};
    }

    Math::Vec3 intersectionPoint = intersection.value();
    Math::Vec3 translation = intersectionPoint - moveData.Origin;
    translation.x = 0.0F;

    return translation;
  }
  case TransformAxis::XYZ: {
    Math::Vec3 originalPoint = currentRay.PointAt(moveData.OriginalDistance);
    Math::Vec3 currentPoint = currentRay.PointAt(moveData.Distance);
    Math::Vec3 translation = currentPoint - originalPoint;
    return translation;
  }
  }

  return {};
}

auto GizmoRotation(const MoveData &moveData, const Math::Ray &currentRay) -> Math::Quaternion {
  switch (moveData.Axis) {
  case TransformAxis::None:
  case TransformAxis::XYZ:
    return {};
  case TransformAxis::X:
  case TransformAxis::YZ: { // Rotate around X axis
    Math::Vec3 axis = Math::Vec3(1.0F, 0.0F, 0.0F);
    auto intersection = moveData.OriginalRay.IntersectPlane2Way(Math::Plane(moveData.Origin, axis));
    if (!intersection.has_value()) {
      return {};
    }
    auto intersection2 = currentRay.IntersectPlane2Way(Math::Plane(moveData.Origin, axis));
    if (!intersection2.has_value()) {
      return {};
    }

    Math::Vec3 originalPoint = intersection.value() - moveData.Origin;
    Math::Vec3 currentPoint = intersection2.value() - moveData.Origin;
    Math::Vec2 original2D(originalPoint.y, originalPoint.z);
    Math::Vec2 current2D(currentPoint.y, currentPoint.z);
    float angle = std::atan2(current2D.y, current2D.x) - std::atan2(original2D.y, original2D.x);
    Math::EulerAngle eulerAngle(angle, 0.0F, 0.0F);
    Math::Quaternion rotation = Math::Conversions::ToQuaternion(eulerAngle);

    return rotation;
  }
  case TransformAxis::Y:
  case TransformAxis::XZ: { // Rotate around Y axis
    Math::Vec3 axis = Math::Vec3(0.0F, 1.0F, 0.0F);
    auto intersection = moveData.OriginalRay.IntersectPlane2Way(Math::Plane(moveData.Origin, axis));
    if (!intersection.has_value()) {
      return {};
    }
    auto intersection2 = currentRay.IntersectPlane2Way(Math::Plane(moveData.Origin, axis));
    if (!intersection2.has_value()) {
      return {};
    }

    Math::Vec3 originalPoint = intersection.value() - moveData.Origin;
    Math::Vec3 currentPoint = intersection2.value() - moveData.Origin;
    Math::Vec2 original2D(originalPoint.x, originalPoint.z);
    Math::Vec2 current2D(currentPoint.x, currentPoint.z);
    float angle = std::atan2(current2D.y, current2D.x) - std::atan2(original2D.y, original2D.x);
    Math::EulerAngle eulerAngle(0.0F, angle, 0.0F);
    Math::Quaternion rotation = Math::Conversions::ToQuaternion(eulerAngle);

    return rotation;
  }
  case TransformAxis::Z:
  case TransformAxis::XY: { // Rotate around Z axis
    Math::Vec3 axis = Math::Vec3(0.0F, 0.0F, 1.0F);
    auto intersection = moveData.OriginalRay.IntersectPlane2Way(Math::Plane(moveData.Origin, axis));
    if (!intersection.has_value()) {
      return {};
    }
    auto intersection2 = currentRay.IntersectPlane2Way(Math::Plane(moveData.Origin, axis));
    if (!intersection2.has_value()) {
      return {};
    }

    Math::Vec3 originalPoint = intersection.value() - moveData.Origin;
    Math::Vec3 currentPoint = intersection2.value() - moveData.Origin;
    Math::Vec2 original2D(originalPoint.x, originalPoint.y);
    Math::Vec2 current2D(currentPoint.x, currentPoint.y);
    float angle = std::atan2(current2D.y, current2D.x) - std::atan2(original2D.y, original2D.x);
    Math::EulerAngle eulerAngle(0.0F, 0.0F, angle);
    Math::Quaternion rotation = Math::Conversions::ToQuaternion(eulerAngle);

    return rotation;
  }
  }
}

auto GizmoScale(const MoveData &moveData) -> Math::Vec3 {
  Math::Vec2 mouseDelta = moveData.CurrentMousePosition - moveData.StartMousePosition;
  auto size = Window::GetDimensions(Graphics::GetCurrentGraphicsContext()->sdlWindow);
  mouseDelta.x /= float(size.x);
  mouseDelta.y /= float(size.y);

  float scaling = (mouseDelta.x + mouseDelta.y) * 10.0F; // NOLINT
  if (scaling < 0.0) {
    scaling = 1.0F / -scaling;
  } else {
    scaling = 1.0F + scaling;
  }

  switch (moveData.Axis) {
  case TransformAxis::None:
    return {};
  case TransformAxis::X:
    return {scaling, 1.0F, 1.0F};
  case TransformAxis::Y:
    return {1.0F, scaling, 1.0F};
  case TransformAxis::Z:
    return {1.0F, 1.0F, scaling};
  case TransformAxis::XY:
    return {scaling, scaling, 1.0F};
  case TransformAxis::XZ:
    return {scaling, 1.0F, scaling};
  case TransformAxis::YZ:
    return {1.0F, scaling, scaling};
  case TransformAxis::XYZ:
    return {scaling, scaling, scaling};
  }
}

void TransformGizmo(MoveData &moveData, const Math::Ray &currentRay) {
  switch (moveData.Mode) {
  default:
    return;
  case TransformMode::Translate: {
    Math::Vec3 translation = GizmoTranslation(moveData, currentRay);
    Math::Vec3 newTranslation = translation - moveData.CurrentTranslation;

    for (auto *transform : moveData.Transforms) {
      transform->ApplyTranslation(newTranslation);
    }

    moveData.CurrentTranslation = translation;

    break;
  }
  case TransformMode::Rotate: {
    Math::Quaternion rotation = GizmoRotation(moveData, currentRay);
    Math::Quaternion newRotation = rotation * moveData.CurrentRotation.Inverse();

    for (auto *transform : moveData.Transforms) {
      transform->ApplyRotation(newRotation);
    }

    moveData.CurrentRotation = rotation;

    break;
  }
  case TransformMode::Scale: {
    Math::Vec3 scale = GizmoScale(moveData);
    Math::Vec3 scaling = scale / moveData.CurrentScale;

    for (auto *transform : moveData.Transforms) {
      transform->ApplyScaling(scaling);
    }

    moveData.CurrentScale = scale;

    break;
  }
  }
}

auto MoveData::Update() -> void {
  if ((UpdatedTransformAxis || !StartedTransforming) && !Transforms.empty()) {
    StartMousePosition = CurrentMousePosition;

    Origin = {};
    for (const auto *transform : Transforms) {
      Origin += transform->GetWorldMatrix().GetTranslation();
    }

    Origin /= float(Transforms.size());

    UpdatedTransformAxis = false;
  }

  if (Transforms.empty()) {
    Axis = TransformAxis::None;
    Mode = TransformMode::None;
    StartedTransforming = false;
    UpdatedTransformAxis = false;

    return;
  }

  TransformGizmo(*this, Editor::EditorCamera.get<Camera>().GetRay(CurrentMousePosition));
}

auto MoveData::Apply() -> void {
  CurrentTranslation = {};
  CurrentRotation = {};
  CurrentScale = {1, 1, 1};

  Origin = {};
  for (const auto *transform : Transforms) {
    Origin += transform->GetWorldMatrix().GetTranslation();
  }

  Origin /= float(Transforms.size());
}

auto MoveData::Cancel() -> void {
  Origin = {};

  for (auto *transform : Transforms) {
    transform->ApplyTranslation(-CurrentTranslation);
    transform->ApplyRotation(CurrentRotation.Inverse());
    transform->ApplyScaling(Math::Vec3(1.0F) / CurrentScale);

    Origin += transform->GetWorldMatrix().GetTranslation();
  }

  Origin /= float(Transforms.size());
  Origin -= CurrentTranslation;

  CurrentTranslation = {};
  CurrentRotation = {};
  CurrentScale = {1, 1, 1};
}

auto Editor::StartTranslating() -> void {
  if (Editor::MoveInfo.Mode == TransformMode::None) {
    Editor::MoveInfo.StartedTransforming = true;
  } else {
    Editor::MoveInfo.Cancel();
  }

  Editor::MoveInfo.Mode = TransformMode::Translate;
}

auto Editor::StartRotating() -> void {
  if (Editor::MoveInfo.Mode == TransformMode::None) {
    Editor::MoveInfo.StartedTransforming = true;
  } else {
    Editor::MoveInfo.Cancel();
  }

  Editor::MoveInfo.Mode = TransformMode::Rotate;
}

auto Editor::StartScaling() -> void {
  if (Editor::MoveInfo.Mode == TransformMode::None) {
    Editor::MoveInfo.StartedTransforming = true;
  } else {
    Editor::MoveInfo.Cancel();
  }

  Editor::MoveInfo.Mode = TransformMode::Scale;
}

auto Editor::SetTransformAxis(TransformAxis axis) -> void {
  if (Editor::MoveInfo.Axis != axis) {
    Editor::MoveInfo.Cancel();

    Editor::MoveInfo.UpdatedTransformAxis = true;
  }

  Editor::MoveInfo.Axis = axis;
}

auto Editor::FinalizeTransform() -> void { Editor::MoveInfo.Apply(); }
auto Editor::CancelTransform() -> void {
  Editor::MoveInfo.Cancel();

  Editor::MoveInfo.Axis = TransformAxis::None;
  Editor::MoveInfo.Mode = TransformMode::None;
  Editor::MoveInfo.StartedTransforming = false;
  Editor::MoveInfo.UpdatedTransformAxis = false;
}

inline auto DrawArrow(const Math::Vec3 &origin, const Math::Vec3 &direction, float length, float headLength, float headWidth, const Math::PackedColor &color,
                      float thickness) -> void {
  auto &lineDrawer = Renderer::RendererInstance.GetLineDrawer();
  auto &primDrawer = Renderer::RendererInstance.GetPrimitiveDrawer();

  Math::Vec3 arrowTip = origin + direction * length;
  lineDrawer.OverlayLine(origin, arrowTip, color, thickness);

  const auto &tangent = direction.GetTangent();
  Math::Vec3 bitangent = direction.Cross(tangent).Normalize();

  arrowTip += direction * headLength * 0.5;
  Math::Vec3 headBase = arrowTip - direction * headLength;

  // NOLINTBEGIN
  const int segments = 16;
  for (int i = 0; i < segments; ++i) {
    float angle1 = (2.0F * M_PI * i) / segments;
    float angle2 = (2.0F * M_PI * (i + 1)) / segments;

    float c1 = std::cos(angle1) * headWidth;
    float s1 = std::sin(angle1) * headWidth;
    float c2 = std::cos(angle2) * headWidth;
    float s2 = std::sin(angle2) * headWidth;

    Math::Vec3 headPoint1 = headBase + tangent * c1 + bitangent * s1;
    Math::Vec3 headPoint2 = headBase + tangent * c2 + bitangent * s2;

    primDrawer.OverlayPrimitive(arrowTip, headPoint1, headPoint2, color);
  }

  // NOLINTEND
}

const std::vector<Math::Vec3> vertices{{1, 1, -1}, {1, -1, -1}, {1, 1, 1}, {1, -1, 1}, {-1, 1, -1}, {-1, -1, -1}, {-1, 1, 1}, {-1, -1, 1}};
const std::vector<std::array<uint32_t, 4>> quads{{0, 1, 2, 3}, {0, 4, 5, 1}, {0, 4, 6, 2}, {1, 5, 7, 3}, {2, 6, 7, 3}, {4, 5, 7, 6}};
const std::vector<uint32_t> quadIndices{0, 1, 2, 0, 3, 2};
const std::vector<uint32_t> indices = []() -> std::vector<uint32_t> {
  std::vector<uint32_t> localIndices;

  for (const std::array<uint32_t, 4> quadData : quads) {
    for (const uint32_t localIdx : quadIndices) {
      localIndices.emplace_back(quadData.at(localIdx));
    }
  }

  return localIndices;
}();

inline auto DrawBoxPrimitive(const Math::Vec3 &origin, const Math::Vec3 &halfSize, const Math::PackedColor &color) -> void {
  auto &primDrawer = Renderer::RendererInstance.GetPrimitiveDrawer();
  std::vector<Math::Vec3> localVertices = vertices;

  for (auto &vertex : localVertices) {
    vertex = vertex * halfSize + origin;
  }

  primDrawer.OverlayPrimitive(localVertices, indices, color);
}

inline auto DrawScaleWidget(const Math::Vec3 &origin, const Math::Vec3 &direction, float length, float boxSize, Math::PackedColor color, float thickness) {
  auto &lineDrawer = Renderer::RendererInstance.GetLineDrawer();
  auto &primDrawer = Renderer::RendererInstance.GetPrimitiveDrawer();

  Math::Vec3 tip = origin + direction * length;
  lineDrawer.OverlayLine(origin, tip, color, thickness);

  DrawBoxPrimitive(tip, Math::Vec3(boxSize), color);
}

inline auto DrawRotationWidget(const Math::Vec3 &origin, const Math::Vec3 &upward, const Math::Vec3 &right, float radius, Math::PackedColor color,
                               float thickness, bool drawSnappingMarkers) {
  constexpr int segments = 36;
  constexpr float stepsize = (std::numbers::pi_v<float> * 2.0F) / float(segments);

  auto &lineDrawer = Renderer::RendererInstance.GetLineDrawer();

  Math::Vec3 forward = upward.Cross(right);
  Math::Vec3 previousPosition = right * radius + origin;

  for (float theta = stepsize; theta <= std::numbers::pi_v<float> * 2.0F; theta += stepsize) {
    Math::Vec2 current = Math::Vec2(std::cos(theta), std::sin(theta));
    Math::Vec3 position = (right * current.x + forward * current.y) * radius + origin;
    lineDrawer.OverlayLine(position, previousPosition, color, thickness);

    if (drawSnappingMarkers) {
      Math::Vec3 lineFirstPosition = (right * current.x + forward * current.y) * radius * 1.05F + origin;
      Math::Vec3 lineSecondPosition = (right * current.x + forward * current.y) * radius * 1.15F + origin;

      lineDrawer.OverlayLine(lineFirstPosition, lineSecondPosition, Math::PackedColor(0.75F, 0.75F, 0.75F, 1.0F), thickness * 0.5F);
    }

    previousPosition = position;
  }
}

auto Editor::DrawGizmo() -> void {
  const auto &camera = EditorCamera.get<Camera>();

  float scale = (MoveInfo.Origin - camera.GetPosition()).Length() * 0.15F; // NOLINT
  const float thickness = 6.0F;
  Math::Vec3 originToCamera = (camera.GetPosition() - MoveInfo.Origin).Normalize();

  float arrowLength = scale;
  float arrowHeadLength = scale * 0.2F; // NOLINT
  float arrowHeadWidth = scale * 0.1F;  // NOLINT

  Math::PackedColor x_axis{0.95F, 0.05F, 0.05F, 1.0F};
  Math::PackedColor y_axis{0.05F, 0.95F, 0.05F, 1.0F};
  Math::PackedColor z_axis{0.05F, 0.05F, 0.95F, 1.0F};

  const float hoveredMultiplier = 1.1F;

  float m_x = MoveInfo.AxisHovered == TransformAxis::X ? hoveredMultiplier : 1.0F;
  float m_y = MoveInfo.AxisHovered == TransformAxis::Y ? hoveredMultiplier : 1.0F;
  float m_z = MoveInfo.AxisHovered == TransformAxis::Z ? hoveredMultiplier : 1.0F;

  switch (MoveInfo.Mode) {
  case TransformMode::Translate:
    DrawArrow(MoveInfo.Origin, Math::Vec3{1.0F, 0.0F, 0.0F}, arrowLength * m_x, arrowHeadLength * m_x, arrowHeadWidth * m_x, x_axis, thickness * m_x);
    DrawArrow(MoveInfo.Origin, Math::Vec3{0.0F, 1.0F, 0.0F}, arrowLength * m_y, arrowHeadLength * m_y, arrowHeadWidth * m_y, y_axis, thickness * m_y);
    DrawArrow(MoveInfo.Origin, Math::Vec3{0.0F, 0.0F, 1.0F}, arrowLength * m_z, arrowHeadLength * m_z, arrowHeadWidth * m_z, z_axis, thickness * m_z);
    break;
  case TransformMode::Rotate:
    DrawRotationWidget(MoveInfo.Origin, Math::Vec3{1.0F, 0.0F, 0.0F}, Math::Vec3{0.0F, 1.0F, 0.0F}, scale * m_x, x_axis, thickness * m_x, false);
    DrawRotationWidget(MoveInfo.Origin, Math::Vec3{0.0F, 1.0F, 0.0F}, Math::Vec3{0.0F, 0.0F, 1.0F}, scale * m_y, y_axis, thickness * m_y, false);
    DrawRotationWidget(MoveInfo.Origin, Math::Vec3{0.0F, 0.0F, 1.0F}, Math::Vec3{1.0F, 0.0F, 0.0F}, scale * m_z, z_axis, thickness * m_z, false);
    break;
  case TransformMode::Scale:
    DrawScaleWidget(MoveInfo.Origin, Math::Vec3{1.0F, 0.0F, 0.0F}, arrowLength * m_x, arrowHeadWidth * m_x, x_axis, thickness * m_x);
    DrawScaleWidget(MoveInfo.Origin, Math::Vec3{0.0F, 1.0F, 0.0F}, arrowLength * m_y, arrowHeadWidth * m_y, y_axis, thickness * m_y);
    DrawScaleWidget(MoveInfo.Origin, Math::Vec3{0.0F, 0.0F, 1.0F}, arrowLength * m_z, arrowHeadWidth * m_z, z_axis, thickness * m_z);
    break;
  case TransformMode::None:
    break;
  }
}
} // namespace Engine