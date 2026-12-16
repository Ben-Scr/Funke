#include <pch.hpp>
#include "Gui/EditorTheme.hpp"
#include "Gui/GameViewWidgetEditor.hpp"
#include "Gui/EditorMenu.hpp"
#include "Gui/EditorUI.hpp"
#include "Gui/EditorKeyboard.hpp"
#include "Gui/EditorShortcuts.hpp"
#include "Gui/ImGuiUtils.hpp"
#include "Systems/ImGuiEditorLayer.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Core/EngineModules.hpp"

#include <imgui.h>
#include <imgui_internal.h>
#include <ImGuizmo.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <filesystem>
#include <fstream>

#include <glm/gtc/matrix_transform.hpp>

#include "Components/Forward.hpp"
#include "Components/General/General.hpp"
#include "Components/UI/UI.hpp"
#include "Components/Tags.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Collections/AspectRatio.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Localization/GameLocalization.hpp"
#include "Core/Window.hpp"
#include "Diagnostics/StatsOverlay.hpp"
#include "Editor/ApplicationEditorAccess.hpp"
#include "Editor/BoundsResize.hpp"
#include "Editor/GameView2DLayer.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/GizmoRenderer.hpp"
#include "Graphics/Gizmo.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/RenderStatistics.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/GameViews.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Gui/EditorIcons.hpp"
#include "Math/Trigonometry.hpp"
#include "Math/VectorMath.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/Path.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Inspector/ReferencePicker.hpp"
#include "Editor/EditorPreferences.hpp"
#include "Scene/EntityPicker.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#include "Systems/UILayoutSystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke {

	namespace {
		// â”€â”€ Editor View overlay pills â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// Floating toolbars drawn as child windows over the viewport image. Being child windows, they
		// already shadow the parent's IsWindowHovered/item hover (box-select, bounds handles, ImGuizmo);
		// the camera reads raw engine input, so it checks these flags explicitly.
		constexpr float k_ViewportPillMargin = 8.0f;
		bool s_EditorViewOverlayHovered = false;
		// Set when a middle-press starts on a pill; holds until release so that drag never pans.
		bool s_EditorViewPanBlocked = false;
		void BeginViewportPill(const char* id, const ImVec2& screenPos) {
			ImGui::SetCursorScreenPos(screenPos);
			ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_PopupBg));
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(4.0f, 4.0f));
			ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
			ImGui::BeginChild(id, ImVec2(0.0f, 0.0f),
				ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeX | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
			ImGui::PopStyleVar(3);
			ImGui::PopStyleColor();
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
		}

		constexpr const char* k_EditorViewSettingsPopup = "##EditorViewSettings";
		constexpr const char* k_EditorViewDrawModeLabels[] = { "Default", "Triangle", "Mixed" };

		bool IsToolbarItemVisible(EditorViewToolbarItem item) {
			return EditorPreferences::IsEditorViewToolbarItemVisible(item);
		}

		// Keeps an empty options pill from drawing when every element in it is switched off.
		bool HasVisibleViewOptions() {
			if (!IsToolbarItemVisible(EditorViewToolbarItem::OptionsPill)) return false;
			const bool viewModeToggle = EngineModules::IsActive(EngineModule::TwoD) && EngineModules::IsActive(EngineModule::ThreeD)
				&& IsToolbarItemVisible(EditorViewToolbarItem::ViewMode3D);
			return viewModeToggle
				|| IsToolbarItemVisible(EditorViewToolbarItem::DrawMode)
				|| IsToolbarItemVisible(EditorViewToolbarItem::Gizmos)
				|| IsToolbarItemVisible(EditorViewToolbarItem::PostProcessing)
				|| IsToolbarItemVisible(EditorViewToolbarItem::Rendering)
				|| IsToolbarItemVisible(EditorViewToolbarItem::GridSnap);
		}

		void DrawEditorViewSettingsMenu() {
			auto itemSwitch = [](const char* label, EditorViewToolbarItem item, bool enabled) {
				const bool visible = IsToolbarItemVisible(item);
				if (ImGui::MenuItem(label, nullptr, visible, enabled)) {
					EditorPreferences::SetEditorViewToolbarItemVisible(item, !visible);
				}
			};
			// Keeps the menu open so several elements can be toggled in a row.
			ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
			ImGui::TextDisabled("Editor View");
			itemSwitch("Gizmo Modes", EditorViewToolbarItem::GizmoModes, true);
			ImGui::Separator();
			ImGui::TextDisabled("Toolbar");
			itemSwitch("Show View Options", EditorViewToolbarItem::OptionsPill, true);
			const bool rightVisible = IsToolbarItemVisible(EditorViewToolbarItem::OptionsPill);
			ImGui::Indent();
			if (EngineModules::IsActive(EngineModule::TwoD) && EngineModules::IsActive(EngineModule::ThreeD)) {
				itemSwitch("3D Toggle", EditorViewToolbarItem::ViewMode3D, rightVisible);
			}
			itemSwitch("Draw Mode", EditorViewToolbarItem::DrawMode, rightVisible);
			itemSwitch("Gizmos", EditorViewToolbarItem::Gizmos, rightVisible);
			itemSwitch("Post Processing", EditorViewToolbarItem::PostProcessing, rightVisible);
			itemSwitch("Rendering", EditorViewToolbarItem::Rendering, rightVisible);
			itemSwitch("Grid Snap", EditorViewToolbarItem::GridSnap, rightVisible);
			ImGui::Unindent();
			ImGui::PopItemFlag();
			ImGui::Separator();
			if (EditorUI::IconMenuItem("##ResetEditorViewToolbar", "reset", "Restore the default Editor View toolbar.",
				!EditorPreferences::IsEditorViewToolbarDefault(), "Restore Defaults")) {
				EditorPreferences::ResetEditorViewToolbar();
			}
			ImGui::TextDisabled("Hidden tools stay in the command palette (%s).", EditorShortcuts::k_CommandPaletteLabel);
		}

		constexpr const char* k_GameViewSettingsPopup = "##GameViewSettings";

		void DrawGameViewSettingsMenu() {
			if (EditorMenu::Begin(EditorMenu::Icon::Localization, "Language Preview", !Application::GetIsPlaying() && GameLocalization::IsLoaded())) {
				const std::string preview = GameLocalization::GetPreviewLanguage();
				if (ImGui::MenuItem("Off (authored text)", nullptr, preview.empty())) GameLocalization::SetPreviewLanguage({});
				if (ImGui::MenuItem("Project / system language")) {
					GameLocalization::SetPreviewLanguage(GameLocalization::ChooseStartLanguage({}, GameLocalization::GetSystemLanguage(),
						GameLocalization::GetAvailableLanguages(), GameLocalization::GetFallbackLanguage()));
				}
				ImGui::Separator();
				for (const auto& language : GameLocalization::GetAvailableLanguages()) {
					const std::string label = language.DisplayName + " (" + language.Code + ")";
					if (ImGui::MenuItem(label.c_str(), nullptr, preview == language.Code)) GameLocalization::SetPreviewLanguage(language.Code);
				}
				ImGui::Separator();
				ImGui::TextDisabled("Preview only; cleared on Play and project change.");
				if (const auto missing = GameLocalization::GetMissingPreviewKeyCount(); missing > 0)
					ImGui::TextDisabled("%zu missing keys (see Console)", missing);
				ImGui::EndMenu();
			}
			auto itemSwitch = [](const char* label, GameViewToolbarItem item, bool enabled) {
				const bool visible = EditorPreferences::IsGameViewToolbarItemVisible(item);
				if (ImGui::MenuItem(label, nullptr, visible, enabled)) {
					EditorPreferences::SetGameViewToolbarItemVisible(item, !visible);
				}
			};
			ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
			ImGui::TextDisabled("Game View");
			itemSwitch("Show Toolbar", GameViewToolbarItem::Toolbar, true);
			const bool barVisible = EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::Toolbar);
			ImGui::Indent();
			itemSwitch("Aspect Ratio", GameViewToolbarItem::Aspect, barVisible);
			itemSwitch("VSync", GameViewToolbarItem::VSync, barVisible);
			itemSwitch("Stats", GameViewToolbarItem::Stats, barVisible);
			itemSwitch("Logs", GameViewToolbarItem::Logs, barVisible);
			ImGui::Unindent();
			ImGui::PopItemFlag();
			if (EditorUI::IconMenuItem("##ResetGameViewToolbar", "reset", "Restore the default Game View toolbar.",
				!EditorPreferences::IsGameViewToolbarDefault(), "Restore Defaults")) {
				EditorPreferences::ResetGameViewToolbar();
			}
		}

		// Call inside a pill after its style pushes are popped; the popup takes the default style.
		void DrawEditorViewSettingsPopup() {
			if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
				ImGui::OpenPopup(k_EditorViewSettingsPopup);
			}
			if (ImGui::BeginPopup(k_EditorViewSettingsPopup)) {
				DrawEditorViewSettingsMenu();
				ImGui::EndPopup();
			}
		}

		// Returns the pill's size (for placement next frame).
		ImVec2 EndViewportPill() {
			ImGui::PopStyleColor();
			if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
				s_EditorViewOverlayHovered = true;
			}
			const ImVec2 size = ImGui::GetWindowSize();
			ImGui::EndChild();
			return size;
		}

		// â”€â”€ UI alignment guides â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// While a single UI (RectTransform) element is dragged, snap its edges and
		// centers to other UI elements' edges/centers and draw the connecting guide
		// lines (Figma/Unity-style smart guides). `bl`/`tr` are the dragged rect's
		// resolved corners in canvas space; `frameDelta` is this frame's gizmo motion
		// in world space. Returns the (possibly snapped) world-space delta to apply.
		// Rects are compared as axis-aligned bounds, so rotated elements snap by
		// their unrotated AABB. Editor-only; nothing here touches runtime state.
		Vec2 ApplyUIAlignmentSnap(
			Scene& scene, EntityHandle dragged,
			const Vec2& bl, const Vec2& tr, float worldScale, Vec2 frameDelta,
			const AABB& camAABB, const Vec2& imageTopLeft, const Vec2& viewportSize)
		{
			const float viewW = std::max(1.0f, viewportSize.x);
			const float viewH = std::max(1.0f, viewportSize.y);
			// Snap threshold is authored in screen pixels for a zoom-independent feel;
			// convert to world units per axis using the camera's visible extent.
			const float worldPerPxX = (camAABB.Max.x - camAABB.Min.x) / viewW;
			const float worldPerPxY = (camAABB.Max.y - camAABB.Min.y) / viewH;
			const float thrPx = EditorPreferences::GetAlignmentSnapThreshold();
			const float thrX = thrPx * worldPerPxX;
			const float thrY = thrPx * worldPerPxY;

			// Dragged rect in world space at the current (unsnapped) gizmo position.
			const Vec2 dMin{ bl.x * worldScale + frameDelta.x, bl.y * worldScale + frameDelta.y };
			const Vec2 dMax{ tr.x * worldScale + frameDelta.x, tr.y * worldScale + frameDelta.y };
			const float dEdgeX[3] = { dMin.x, (dMin.x + dMax.x) * 0.5f, dMax.x };
			const float dEdgeY[3] = { dMin.y, (dMin.y + dMax.y) * 0.5f, dMax.y };

			// Descendants move with the dragged element, so they must not be snap
			// targets (a stretched child shares the parent's edge and would freeze it).
			auto isSelfOrDescendant = [&](EntityHandle e) -> bool {
				EntityHandle cur = e;
				int guard = 0;
				while (cur != entt::null && guard++ < 4096) {
					if (cur == dragged) return true;
					if (!scene.HasComponent<HierarchyComponent>(cur)) break;
					cur = scene.GetComponent<HierarchyComponent>(cur).Parent;
				}
				return false;
			};

			// Best (closest) match per axis. `guide` is the world line position,
			// `snap` the correction to add to frameDelta, `spanLo/spanHi` the
			// candidate's extent on the other axis (for drawing the connecting line).
			struct AxisMatch { bool active = false; float dist = 0.0f; float snap = 0.0f; float guide = 0.0f; float spanLo = 0.0f; float spanHi = 0.0f; };
			AxisMatch mx, my;

			auto view = scene.GetRegistry().view<RectTransform2DComponent>(entt::exclude<DisabledTag>);
			for (auto&& [e, c] : view.each()) {
				if (isSelfOrDescendant(e)) continue;
				const Vec2 cbl = c.GetBottomLeft();
				const Vec2 ctr = c.GetTopRight();
				const Vec2 cMin{ cbl.x * worldScale, cbl.y * worldScale };
				const Vec2 cMax{ ctr.x * worldScale, ctr.y * worldScale };
				const float cEdgeX[3] = { cMin.x, (cMin.x + cMax.x) * 0.5f, cMax.x };
				const float cEdgeY[3] = { cMin.y, (cMin.y + cMax.y) * 0.5f, cMax.y };

				for (int i = 0; i < 3; ++i) {
					for (int j = 0; j < 3; ++j) {
						const float dx = std::abs(dEdgeX[i] - cEdgeX[j]);
						if (dx <= thrX && (!mx.active || dx < mx.dist)) {
							mx.active = true; mx.dist = dx; mx.snap = cEdgeX[j] - dEdgeX[i];
							mx.guide = cEdgeX[j];
							mx.spanLo = std::min(cMin.y, dMin.y); mx.spanHi = std::max(cMax.y, dMax.y);
						}
						const float dy = std::abs(dEdgeY[i] - cEdgeY[j]);
						if (dy <= thrY && (!my.active || dy < my.dist)) {
							my.active = true; my.dist = dy; my.snap = cEdgeY[j] - dEdgeY[i];
							my.guide = cEdgeY[j];
							my.spanLo = std::min(cMin.x, dMin.x); my.spanHi = std::max(cMax.x, dMax.x);
						}
					}
				}
			}

			if (mx.active) frameDelta.x += mx.snap;
			if (my.active) frameDelta.y += my.snap;

			if (mx.active || my.active) {
				// Extend each guide to also span the snapped dragged rect so the line
				// visibly connects both elements.
				const Vec2 sMin{ bl.x * worldScale + frameDelta.x, bl.y * worldScale + frameDelta.y };
				const Vec2 sMax{ tr.x * worldScale + frameDelta.x, tr.y * worldScale + frameDelta.y };
				auto toScreen = [&](float wx, float wy) -> ImVec2 {
					const float u = (wx - camAABB.Min.x) / std::max(1e-6f, camAABB.Max.x - camAABB.Min.x);
					const float v = (camAABB.Max.y - wy) / std::max(1e-6f, camAABB.Max.y - camAABB.Min.y);
					return ImVec2(imageTopLeft.x + u * viewportSize.x, imageTopLeft.y + v * viewportSize.y);
				};
				ImDrawList* dl = ImGui::GetWindowDrawList();
				const ImU32 col = IM_COL32(255, 90, 170, 230);
				if (mx.active) {
					const float lo = std::min(mx.spanLo, std::min(sMin.y, sMax.y));
					const float hi = std::max(mx.spanHi, std::max(sMin.y, sMax.y));
					dl->AddLine(toScreen(mx.guide, lo), toScreen(mx.guide, hi), col, 1.0f);
				}
				if (my.active) {
					const float lo = std::min(my.spanLo, std::min(sMin.x, sMax.x));
					const float hi = std::max(my.spanHi, std::max(sMin.x, sMax.x));
					dl->AddLine(toScreen(lo, my.guide), toScreen(hi, my.guide), col, 1.0f);
				}
			}

			return frameDelta;
		}

		// â”€â”€ UI resize alignment guides â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// Bounds (Rect) tool analogue of ApplyUIAlignmentSnap: snaps only the dragged
		// edge(s) of a UI rect to other UI elements' edges/centers and draws the guide
		// lines. blWorld/trWorld are the rect's current world AABB; xe/ye (-1/0/+1) pick
		// which edge moves per axis; worldDelta is this frame's raw edge motion (world).
		// Returns the snapped delta. Caller gates on a single, unrotated selection.
		Vec2 ApplyUIResizeAlignmentSnap(
			Scene& scene, EntityHandle dragged,
			const Vec2& blWorld, const Vec2& trWorld, int xe, int ye,
			float worldScale, Vec2 worldDelta,
			const AABB& camAABB, const Vec2& imageTopLeft, const Vec2& viewportSize)
		{
			const float worldPerPxX = (camAABB.Max.x - camAABB.Min.x) / std::max(1.0f, viewportSize.x);
			const float worldPerPxY = (camAABB.Max.y - camAABB.Min.y) / std::max(1.0f, viewportSize.y);
			const float thrPx = EditorPreferences::GetAlignmentSnapThreshold();
			const float thrX = thrPx * worldPerPxX;
			const float thrY = thrPx * worldPerPxY;

			auto isSelfOrDescendant = [&](EntityHandle e) -> bool {
				EntityHandle cur = e; int guard = 0;
				while (cur != entt::null && guard++ < 4096) {
					if (cur == dragged) return true;
					if (!scene.HasComponent<HierarchyComponent>(cur)) break;
					cur = scene.GetComponent<HierarchyComponent>(cur).Parent;
				}
				return false;
			};

			// Moving-edge world positions after the raw delta (only the active axes matter).
			const float movX = (xe > 0 ? trWorld.x : blWorld.x) + worldDelta.x;
			const float movY = (ye > 0 ? trWorld.y : blWorld.y) + worldDelta.y;

			struct AxisMatch { bool active = false; float dist = 0.f, snap = 0.f, guide = 0.f, spanLo = 0.f, spanHi = 0.f; };
			AxisMatch mx, my;

			auto view = scene.GetRegistry().view<RectTransform2DComponent>(entt::exclude<DisabledTag>);
			for (auto&& [e, c] : view.each()) {
				if (isSelfOrDescendant(e)) continue;
				const Vec2 cbl = c.GetBottomLeft();
				const Vec2 ctr = c.GetTopRight();
				const Vec2 cMin{ cbl.x * worldScale, cbl.y * worldScale };
				const Vec2 cMax{ ctr.x * worldScale, ctr.y * worldScale };
				const float cEdgeX[3] = { cMin.x, (cMin.x + cMax.x) * 0.5f, cMax.x };
				const float cEdgeY[3] = { cMin.y, (cMin.y + cMax.y) * 0.5f, cMax.y };
				if (xe != 0) {
					for (int j = 0; j < 3; ++j) {
						const float dx = std::abs(movX - cEdgeX[j]);
						if (dx <= thrX && (!mx.active || dx < mx.dist)) {
							mx.active = true; mx.dist = dx; mx.snap = cEdgeX[j] - movX; mx.guide = cEdgeX[j];
							mx.spanLo = std::min(cMin.y, std::min(blWorld.y, trWorld.y));
							mx.spanHi = std::max(cMax.y, std::max(blWorld.y, trWorld.y));
						}
					}
				}
				if (ye != 0) {
					for (int j = 0; j < 3; ++j) {
						const float dy = std::abs(movY - cEdgeY[j]);
						if (dy <= thrY && (!my.active || dy < my.dist)) {
							my.active = true; my.dist = dy; my.snap = cEdgeY[j] - movY; my.guide = cEdgeY[j];
							my.spanLo = std::min(cMin.x, std::min(blWorld.x, trWorld.x));
							my.spanHi = std::max(cMax.x, std::max(blWorld.x, trWorld.x));
						}
					}
				}
			}

			if (mx.active) worldDelta.x += mx.snap;
			if (my.active) worldDelta.y += my.snap;

			if (mx.active || my.active) {
				auto toScreen = [&](float wx, float wy) -> ImVec2 {
					const float u = (wx - camAABB.Min.x) / std::max(1e-6f, camAABB.Max.x - camAABB.Min.x);
					const float v = (camAABB.Max.y - wy) / std::max(1e-6f, camAABB.Max.y - camAABB.Min.y);
					return ImVec2(imageTopLeft.x + u * viewportSize.x, imageTopLeft.y + v * viewportSize.y);
				};
				ImDrawList* dl = ImGui::GetWindowDrawList();
				const ImU32 col = IM_COL32(255, 90, 170, 230);
				if (mx.active) dl->AddLine(toScreen(mx.guide, mx.spanLo), toScreen(mx.guide, mx.spanHi), col, 1.0f);
				if (my.active) dl->AddLine(toScreen(my.spanLo, my.guide), toScreen(my.spanHi, my.guide), col, 1.0f);
			}
			return worldDelta;
		}

		// â”€â”€ UI scale alignment guides â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// Scale-gizmo analogue: with this frame's per-axis `factor` about pivotWorld,
		// snap whichever box edge lands nearest another element's edge/center by adjusting
		// the factor on that axis (edge maps pivot + (edge-pivot)*factor), and draws the
		// guide. blWorld/trWorld = current world AABB. Single-select, unrotated. Returns
		// the adjusted factor.
		Vec2 ApplyUIScaleAlignmentSnap(
			Scene& scene, EntityHandle dragged,
			const Vec2& blWorld, const Vec2& trWorld, const Vec2& pivotWorld,
			float worldScale, Vec2 factor,
			const AABB& camAABB, const Vec2& imageTopLeft, const Vec2& viewportSize)
		{
			const float worldPerPxX = (camAABB.Max.x - camAABB.Min.x) / std::max(1.0f, viewportSize.x);
			const float worldPerPxY = (camAABB.Max.y - camAABB.Min.y) / std::max(1.0f, viewportSize.y);
			const float thrPx = EditorPreferences::GetAlignmentSnapThreshold();
			const float thrX = thrPx * worldPerPxX;
			const float thrY = thrPx * worldPerPxY;

			auto isSelfOrDescendant = [&](EntityHandle e) -> bool {
				EntityHandle cur = e; int guard = 0;
				while (cur != entt::null && guard++ < 4096) {
					if (cur == dragged) return true;
					if (!scene.HasComponent<HierarchyComponent>(cur)) break;
					cur = scene.GetComponent<HierarchyComponent>(cur).Parent;
				}
				return false;
			};

			const float edgesX[2] = { blWorld.x, trWorld.x };
			const float edgesY[2] = { blWorld.y, trWorld.y };

			struct AxisMatch { bool active = false; float dist = 0.f, newFactor = 1.f, guide = 0.f, spanLo = 0.f, spanHi = 0.f; };
			AxisMatch mx, my;

			auto view = scene.GetRegistry().view<RectTransform2DComponent>(entt::exclude<DisabledTag>);
			for (auto&& [e, c] : view.each()) {
				if (isSelfOrDescendant(e)) continue;
				const Vec2 cbl = c.GetBottomLeft();
				const Vec2 ctr = c.GetTopRight();
				const Vec2 cMin{ cbl.x * worldScale, cbl.y * worldScale };
				const Vec2 cMax{ ctr.x * worldScale, ctr.y * worldScale };
				const float cEdgeX[3] = { cMin.x, (cMin.x + cMax.x) * 0.5f, cMax.x };
				const float cEdgeY[3] = { cMin.y, (cMin.y + cMax.y) * 0.5f, cMax.y };
				for (int k = 0; k < 2; ++k) {
					const float denomX = edgesX[k] - pivotWorld.x;
					if (std::abs(denomX) >= 1e-4f) {
						const float postX = pivotWorld.x + denomX * factor.x;
						for (int j = 0; j < 3; ++j) {
							const float dx = std::abs(postX - cEdgeX[j]);
							if (dx <= thrX && (!mx.active || dx < mx.dist)) {
								mx.active = true; mx.dist = dx; mx.guide = cEdgeX[j];
								mx.newFactor = (cEdgeX[j] - pivotWorld.x) / denomX;
								mx.spanLo = std::min(cMin.y, std::min(blWorld.y, trWorld.y));
								mx.spanHi = std::max(cMax.y, std::max(blWorld.y, trWorld.y));
							}
						}
					}
					const float denomY = edgesY[k] - pivotWorld.y;
					if (std::abs(denomY) >= 1e-4f) {
						const float postY = pivotWorld.y + denomY * factor.y;
						for (int j = 0; j < 3; ++j) {
							const float dy = std::abs(postY - cEdgeY[j]);
							if (dy <= thrY && (!my.active || dy < my.dist)) {
								my.active = true; my.dist = dy; my.guide = cEdgeY[j];
								my.newFactor = (cEdgeY[j] - pivotWorld.y) / denomY;
								my.spanLo = std::min(cMin.x, std::min(blWorld.x, trWorld.x));
								my.spanHi = std::max(cMax.x, std::max(blWorld.x, trWorld.x));
							}
						}
					}
				}
			}

			if (mx.active) factor.x = mx.newFactor;
			if (my.active) factor.y = my.newFactor;

			if (mx.active || my.active) {
				auto toScreen = [&](float wx, float wy) -> ImVec2 {
					const float u = (wx - camAABB.Min.x) / std::max(1e-6f, camAABB.Max.x - camAABB.Min.x);
					const float v = (camAABB.Max.y - wy) / std::max(1e-6f, camAABB.Max.y - camAABB.Min.y);
					return ImVec2(imageTopLeft.x + u * viewportSize.x, imageTopLeft.y + v * viewportSize.y);
				};
				ImDrawList* dl = ImGui::GetWindowDrawList();
				const ImU32 col = IM_COL32(255, 90, 170, 230);
				if (mx.active) dl->AddLine(toScreen(mx.guide, mx.spanLo), toScreen(mx.guide, mx.spanHi), col, 1.0f);
				if (my.active) dl->AddLine(toScreen(my.spanLo, my.guide), toScreen(my.spanHi, my.guide), col, 1.0f);
			}
			return factor;
		}

		// â”€â”€ Sprite selection outline â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// The editor selection gizmo traces a sprite's opaque silhouette rather
		// than its rectangular quad. We extract the texture's alpha contour â€”
		// outer edge AND interior holes â€” via marching squares once per (texture
		// asset, sprite slice), in the renderer's unit-quad local space
		// ([-0.5, 0.5]Â²), and cache it as a flat segment list (pairs: [0]-[1],
		// [2]-[3], â€¦). Each frame the gizmo transforms those points by the entity
		// transform, so the outline hugs the texture and follows rotation/scale.
		// Adjacent segments share endpoints, so drawn as thick quads they merge
		// into a continuous line. Textures with no opaque texels fall back to the
		// quad.

		struct SpriteOutlineKey {
			uint64_t AssetId;
			uint64_t SliceHash;
			bool operator==(const SpriteOutlineKey& o) const {
				return AssetId == o.AssetId && SliceHash == o.SliceHash;
			}
		};
		struct SpriteOutlineKeyHash {
			size_t operator()(const SpriteOutlineKey& k) const {
				return std::hash<uint64_t>{}(k.AssetId) ^ (std::hash<uint64_t>{}(k.SliceHash) << 1);
			}
		};

		// Empty vector = "no silhouette" (fully transparent / undecodable); the
		// caller then falls back to the rectangular quad.
		std::unordered_map<SpriteOutlineKey, std::vector<Vec2>, SpriteOutlineKeyHash> g_SpriteContourCache;

		std::vector<Vec2> BuildSpriteContours(Texture2D& tex, const SpriteRendererComponent& sprite) {
			std::unique_ptr<ImageData> image = tex.GetImageData();
			if (!image || image->Width <= 0 || image->Height <= 0 || !image->Pixels) return {};

			const int w = image->Width;
			const int h = image->Height;
			const unsigned char* px = image->Pixels;

			const SpriteUVRect uv = ResolveSpriteUVRect(sprite.TextureAssetId, sprite.SpriteName, w, h);
			const float uSpan = uv.U1 - uv.U0;
			const float vSpan = uv.V1 - uv.V0;
			if (std::abs(uSpan) < 1e-6f || std::abs(vSpan) < 1e-6f) return {};

			// Sampling resolution = slice texel size, capped so build cost and the
			// emitted vertex count stay bounded.
			constexpr int kCap = 192;
			const int sliceW = std::max(1, static_cast<int>(std::lround(std::abs(uSpan) * w)));
			const int sliceH = std::max(1, static_cast<int>(std::lround(std::abs(vSpan) * h)));
			const int mw = std::min(sliceW, kCap);
			const int mh = std::min(sliceH, kCap);

			auto clampi = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };

			// Alpha sample grid with a 1-cell transparent border so edge-opaque
			// pixels still produce a closed contour at the slice boundary.
			const int gw = mw + 2;
			const int gh = mh + 2;
			std::vector<float> A(static_cast<size_t>(gw) * static_cast<size_t>(gh), 0.0f);
			bool any = false;
			for (int my = 0; my < mh; ++my) {
				const float baseY = (static_cast<float>(my) + 0.5f) / static_cast<float>(mh);
				const float v = uv.V0 + baseY * vSpan;
				const int ty = clampi(static_cast<int>(v * static_cast<float>(h)), 0, h - 1);
				const size_t rowBase = static_cast<size_t>(ty) * static_cast<size_t>(w);
				for (int mx = 0; mx < mw; ++mx) {
					const float baseX = (static_cast<float>(mx) + 0.5f) / static_cast<float>(mw);
					const float u = uv.U0 + baseX * uSpan;
					const int tx = clampi(static_cast<int>(u * static_cast<float>(w)), 0, w - 1);
					const float a = static_cast<float>(px[(rowBase + static_cast<size_t>(tx)) * 4u + 3u]);
					A[static_cast<size_t>(my + 1) * gw + (mx + 1)] = a;
					if (a >= 16.0f) any = true;
				}
			}
			if (!any) return {};

			constexpr float kThreshold = 16.0f;
			auto at = [&](int gx, int gy) -> float { return A[static_cast<size_t>(gy) * gw + gx]; };
			// Grid point â†’ unit-quad local space. Interior cell mx maps to grid
			// point gx = mx+1 at baseX (mx+0.5)/mw, i.e. baseX = (gxf-0.5)/mw.
			auto gridToLocal = [&](float gxf, float gyf) -> Vec2 {
				const float baseX = (gxf - 0.5f) / static_cast<float>(mw);
				const float baseY = (gyf - 0.5f) / static_cast<float>(mh);
				return Vec2{ baseX - 0.5f, 0.5f - baseY };
			};

			std::vector<Vec2> segs;
			for (int gy = 0; gy < gh - 1; ++gy) {
				for (int gx = 0; gx < gw - 1; ++gx) {
					const float aTL = at(gx,     gy);
					const float aTR = at(gx + 1, gy);
					const float aBR = at(gx + 1, gy + 1);
					const float aBL = at(gx,     gy + 1);
					int c = 0;
					if (aTL >= kThreshold) c |= 1;
					if (aTR >= kThreshold) c |= 2;
					if (aBR >= kThreshold) c |= 4;
					if (aBL >= kThreshold) c |= 8;
					if (c == 0 || c == 15) continue;

					// Edge crossing points (interpolated at the threshold) in grid
					// coords. Only edges with a sign change are queried per case.
					auto frac = [&](float a0, float a1) { return (kThreshold - a0) / (a1 - a0); };
					auto top    = [&] { return Vec2{ static_cast<float>(gx) + frac(aTL, aTR), static_cast<float>(gy) }; };
					auto right  = [&] { return Vec2{ static_cast<float>(gx + 1), static_cast<float>(gy) + frac(aTR, aBR) }; };
					auto bottom = [&] { return Vec2{ static_cast<float>(gx) + frac(aBL, aBR), static_cast<float>(gy + 1) }; };
					auto left   = [&] { return Vec2{ static_cast<float>(gx), static_cast<float>(gy) + frac(aTL, aBL) }; };

					auto emit = [&](Vec2 g0, Vec2 g1) {
						segs.push_back(gridToLocal(g0.x, g0.y));
						segs.push_back(gridToLocal(g1.x, g1.y));
					};

					switch (c) {
					case 1:  emit(left(),   top());    break;
					case 2:  emit(top(),    right());  break;
					case 3:  emit(left(),   right());  break;
					case 4:  emit(right(),  bottom()); break;
					case 5:  emit(left(),   top());    emit(right(), bottom()); break; // saddle
					case 6:  emit(top(),    bottom()); break;
					case 7:  emit(left(),   bottom()); break;
					case 8:  emit(left(),   bottom()); break;
					case 9:  emit(top(),    bottom()); break;
					case 10: emit(top(),    right());  emit(left(),  bottom()); break; // saddle
					case 11: emit(right(),  bottom()); break;
					case 12: emit(left(),   right());  break;
					case 13: emit(top(),    right());  break;
					case 14: emit(left(),   top());    break;
					default: break;
					}
				}
			}
			return segs;
		}

		// Returns the cached contour segment list, building it on first use.
		// nullptr means "no silhouette this frame" (texture not resolved yet, or
		// transparent) â€” the caller draws the rectangular quad instead.
		const std::vector<Vec2>* GetSpriteSelectionContours(const SpriteRendererComponent& sprite) {
			if (static_cast<uint64_t>(sprite.TextureAssetId) == 0) return nullptr;

			const SpriteOutlineKey key{
				static_cast<uint64_t>(sprite.TextureAssetId),
				std::hash<std::string>{}(sprite.SpriteName) };

			auto it = g_SpriteContourCache.find(key);
			if (it == g_SpriteContourCache.end()) {
				Texture2D* tex = TextureManager::GetTexture(sprite.TextureHandle);
				if (!tex || !tex->IsValid()) return nullptr; // not ready â€” retry next frame, don't cache
				it = g_SpriteContourCache.emplace(key, BuildSpriteContours(*tex, sprite)).first;
			}
			return it->second.size() >= 2 ? &it->second : nullptr;
		}
	}

	void ImGuiEditorLayer::UpdateProjectThumbnail(Scene& scene) {
		const bool dirty = scene.IsDirty();
		if (Application::GetIsPlaying() || IsInPrefabEditMode()) {
			m_ThumbnailSceneWasDirty = dirty;
			return;
		}

		const bool justSaved = m_ThumbnailSceneWasDirty && !dirty;
		m_ThumbnailSceneWasDirty = dirty;
		// Initial capture waits ~1.5s so textures and scripts have settled after the project opens.
		const bool initial = !m_ThumbnailInitialCaptureDone && ++m_ThumbnailFrameCounter > 90;
		if (!justSaved && !initial) return;

		m_ThumbnailInitialCaptureDone = true;
		CaptureProjectThumbnail(scene);
	}

	bool ImGuiEditorLayer::CaptureProjectThumbnail(Scene& scene) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return false;
		Camera2DComponent* camera = Camera2DComponent::GetMain();
		Viewport* cameraViewport = camera && camera->IsValid() ? camera->GetViewport() : nullptr;
		// Same camera choice as the Game View: a Camera3D renders the scene, a Camera2D only the 2D overlay.
		const EntityHandle camera3DEntity = Camera3DComponent::FindMain(scene);
		const bool hasCamera3D = camera3DEntity != entt::null
			&& Application::GetInstance() && Application::GetInstance()->GetRenderer3D();
		if (!cameraViewport && !hasCamera3D) return false;

		// Capture at the game's own aspect (build lock, else Game View) so portrait games aren't squashed into 16:9.
		float aspect = AspectRatioFromLabel(project->BuildAspect);
		if (aspect <= 0.0f) aspect = AspectRatioFromLabel(project->GameViewAspect);
		if (aspect <= 0.0f && m_GameViewFBO.IsValid() && m_GameViewFBO.GetHeight() > 0) {
			aspect = static_cast<float>(m_GameViewFBO.GetWidth()) / static_cast<float>(m_GameViewFBO.GetHeight());
		}
		if (aspect <= 0.0f) aspect = 16.0f / 9.0f;
		aspect = std::clamp(aspect, 0.25f, 4.0f);

		constexpr int k_ThumbLongSide = 480;
		const int thumbWidth = aspect >= 1.0f ? k_ThumbLongSide : std::max(1, static_cast<int>(std::round(k_ThumbLongSide * aspect)));
		const int thumbHeight = aspect >= 1.0f ? std::max(1, static_cast<int>(std::round(k_ThumbLongSide / aspect))) : k_ThumbLongSide;
		Framebuffer fbo(thumbWidth, thumbHeight);
		if (!fbo.IsValid()) return false;

		std::optional<Camera3DView> view3D;
		if (hasCamera3D) {
			const auto& registry = scene.GetRegistry();
			view3D = Renderer3D::MakePreciseView(Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, camera3DEntity),
				registry.get<Camera3DComponent>(camera3DEntity),
				static_cast<float>(thumbWidth) / static_cast<float>(thumbHeight));
			view3D->LodViewId = scene.GetEntityPersistentID(camera3DEntity);
		}

		const int savedW = cameraViewport ? cameraViewport->GetWidth() : 0;
		const int savedH = cameraViewport ? cameraViewport->GetHeight() : 0;
		if (cameraViewport) {
			cameraViewport->SetSize(thumbWidth, thumbHeight);
			camera->UpdateViewport();
		}
		const GameView2DLayer layer2D = ResolveGameView2DLayer(cameraViewport ? camera : nullptr, view3D ? &*view3D : nullptr);
		const Color clearColor = view3D
			? scene.GetRegistry().get<Camera3DComponent>(camera3DEntity).ClearColor
			: camera->GetClearColor();
		RenderSceneIntoFBO(fbo, scene, layer2D.ViewProjection, layer2D.ViewAABB, /*withGizmos=*/false, /*sharedGizmosOnly=*/true, clearColor,
			false, false, EditorViewDrawMode::Default, GizmoLayerMask::Shared, view3D ? &*view3D : nullptr);
		if (cameraViewport) {
			cameraViewport->SetSize(savedW, savedH);
			camera->UpdateViewport();
		}

		std::vector<uint8_t> pixels;
		if (!fbo.ReadPixelsRGBA8(pixels)) {
			FNK_CORE_WARN_TAG("Editor", "Project thumbnail: framebuffer readback failed.");
			return false;
		}
		for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;

		const std::filesystem::path dir = Path::FromUtf8(project->RootDirectory) / ".funke";
		std::error_code ec;
		std::filesystem::create_directories(dir, ec);
		std::ofstream file(dir / "thumbnail.png", std::ios::binary | std::ios::trunc);
		if (!file) return false;
		const int ok = stbi_write_png_to_func(
			[](void* ctx, void* data, int size) {
				static_cast<std::ofstream*>(ctx)->write(static_cast<const char*>(data), size);
			},
			&file, thumbWidth, thumbHeight, 4, pixels.data(), thumbWidth * 4);
		return ok != 0 && file.good();
	}

	void ImGuiEditorLayer::RenderSceneIntoFBO(Framebuffer& fbo, Scene& scene,
		const glm::mat4& vp, const AABB& viewportAABB,
		bool withGizmos, bool sharedGizmosOnly, const Color& clearColor,
		bool onlyPassedScene, bool uiInWorldSpace,
		EditorViewDrawMode drawMode,
		GizmoLayerMask gizmoLayerMask,
		const Camera3DView* view3D, const EditorViewSettings* editorSettings)
	{
		auto* app = Application::GetInstance();
		if (!app) return;
		// Only the Editor View passes its settings: the Hierarchy's eye never changes what the game camera shows.
		const EditorVisibility::FilterScope hiddenFilter(editorSettings != nullptr);
		// Null while the project leaves Funke.2D out; 3D, UI and gizmos still render.
		auto* renderer = app->GetRenderer2D();
		Renderer3D* renderer3D = view3D ? app->GetRenderer3D() : nullptr;

		struct RenderStateGuard {
			PolygonMode PreviousPolygonMode = PolygonMode::Filled;
			Renderer2D* Renderer = nullptr;
			Renderer3D* RendererThreeD = nullptr;
			RenderViewOptions Previous2D;
			RenderViewOptions Previous3D;
			bool PreviousPost2D = true;
			bool PreviousPost3D = true;
			bool PreviousCompose = false;

			~RenderStateGuard() {
				RenderApi::SetPolygonMode(PreviousPolygonMode);
				if (Renderer) {
					Renderer->SetComposeOverTarget(PreviousCompose);
					Renderer->SetViewOptions(Previous2D);
					Renderer->SetPostProcessingEnabled(PreviousPost2D);
				}
				if (RendererThreeD) {
					RendererThreeD->SetViewOptions(Previous3D);
					RendererThreeD->SetPostProcessingEnabled(PreviousPost3D);
				}
			}
		};

		RenderStateGuard stateGuard{
			RenderApi::GetPolygonMode(),
			renderer, renderer3D,
			renderer ? renderer->GetViewOptions() : RenderViewOptions{},
			renderer3D ? renderer3D->GetViewOptions() : RenderViewOptions{},
			renderer ? renderer->IsPostProcessingEnabled() : true,
			renderer3D ? renderer3D->IsPostProcessingEnabled() : true,
			renderer && renderer->IsComposingOverTarget()
		};
		if (editorSettings) {
			if (renderer) {
				renderer->SetViewOptions(editorSettings->Rendering);
				renderer->SetPostProcessingEnabled(m_ShowPostProcessing);
			}
			if (renderer3D) {
				renderer3D->SetViewOptions(editorSettings->Rendering);
				renderer3D->SetPostProcessingEnabled(m_ShowPostProcessing);
			}
		}
		const bool showUI = !editorSettings || editorSettings->ShowUI;
		// The screen canvas at z = 0 can cover the entire scene when a game opens its pause menu.
		const bool showScreenUI = !editorSettings || editorSettings->ShouldDrawScreenUI(view3D != nullptr, Application::GetIsPlaying() && !onlyPassedScene);
		RenderApi::SetPolygonMode(PolygonMode::Filled);

		const int w = fbo.GetWidth();
		const int h = fbo.GetHeight();

		// All immediate-mode state goes through RenderApi â€” no glXxx calls
		// in editor code. Backend translation lives in
		// `Graphics/Backend/WebGPUApi.cpp`.
		if (!editorSettings && !uiInWorldSpace && GameViews::Render([&](const auto& render) {
			if (onlyPassedScene) render(scene);
			else SceneManager::ForeachLoadedScene(render);
		}, renderer, app->GetRenderer3D(), app->GetGuiRenderer(), &fbo)) {
			RenderApi::BindDefaultFramebuffer();
			if (const auto* window = Application::GetWindow())
				RenderApi::SetViewport(0, 0, window->GetWidth(), window->GetHeight());
			return;
		}
		RenderApi::BindFramebuffer(fbo);
		RenderApi::SetViewport(0, 0, w, h);
		RenderApi::SetClearColor(clearColor);
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);

		if (renderer3D) {
			// The main Camera3D's Post Processing, as in the runtime; the Editor View gates it with its toolbar toggle.
			const PostProcessing2DComponent* postProcessing = nullptr;
			if (const EntityHandle camera = Camera3DComponent::FindMain(scene); camera != entt::null) {
				if (scene.GetComponent<Camera3DComponent>(camera).PostProcessingEnabled) {
					postProcessing = scene.GetRegistry().try_get<PostProcessing2DComponent>(camera);
				}
			}
			const bool postProcess = renderer3D->BeginPostProcess(postProcessing, clearColor);
			renderer3D->RenderSky(*view3D, &scene);
			auto renderScenes3D = [&]() {
				if (onlyPassedScene) {
					renderer3D->RenderScene(scene, *view3D);
				}
				else {
					SceneManager::ForeachLoadedScene([&](Scene& s) {
						renderer3D->RenderScene(s, *view3D);
						});
				}
			};
			if (drawMode != EditorViewDrawMode::Triangle) renderScenes3D();
			// Mixed: the edges depth-test against the shaded meshes drawn just before.
			if (drawMode != EditorViewDrawMode::Default) {
				RenderApi::SetPolygonMode(PolygonMode::Wireframe);
				renderScenes3D();
				RenderApi::SetPolygonMode(PolygonMode::Filled);
			}
			// Editor grid and selection outlines are depth-tested against the meshes, so they join the intermediate.
			if (withGizmos) renderer3D->QueueGizmos(*view3D,
				sharedGizmosOnly ? GizmoLayerMask::Shared : gizmoLayerMask);
			renderer3D->FlushLines(*view3D, true);
			if (showUI) {
				if (onlyPassedScene) renderer3D->RenderWorldUI(scene, *view3D);
				else SceneManager::ForeachLoadedScene([&](Scene& s) { renderer3D->RenderWorldUI(s, *view3D); });
			}
			if (postProcess) renderer3D->EndPostProcess();
			if (renderer) renderer->SetComposeOverTarget(true);
		}

		// Sprites-only lambda: only the sprite pipeline honours PolygonMode::Wireframe; GuiRenderer/GizmoRenderer2D paint filled quads regardless and would mask it out.
		auto runSpriteRender = [&]() {
			if (!renderer) return;
			if (onlyPassedScene) {
				renderer->RenderSceneWithVP(scene, vp, viewportAABB);
			}
			else {
				renderer->RenderScenesWithVP([](const auto& render) {
					SceneManager::ForeachLoadedScene(render);
				}, vp, viewportAABB);
			}
		};

		auto runOverlayRender = [&]() {
			// UI submits BEFORE gizmos so selection outlines and manipulators paint on top even when UI fills the viewport.
			if (auto* gui = app->GetGuiRenderer(); gui && showScreenUI) {
				const float pixelToWorldScale = uiInWorldSpace
					? GuiRenderer::ComputeWorldUIPixelScale()
					: 0.0f;
				auto renderOne = [&](Scene& s) {
					if (uiInWorldSpace) {
						gui->RenderScene(s, vp, pixelToWorldScale, renderer3D == nullptr);
					} else {
						gui->RenderScene(s, renderer3D == nullptr);
					}
				};
				if (onlyPassedScene) {
					renderOne(scene);
				}
				else {
					SceneManager::ForeachLoadedScene([&](Scene& s) {
						renderOne(s);
						});
				}
			}

			// NOT gated on Gizmo::IsEnabled(): that flag is the user/script Shared-layer
			// toggle, and EditorOnly component gizmos must stay visible in play mode even
			// when a game script sets Gizmo.IsEnabled = false. The layer mask below selects
			// which layers render; disabled user gizmos already self-skip at draw time.
			if (withGizmos) {
				const GizmoLayerMask layerMask = sharedGizmosOnly ? GizmoLayerMask::Shared : gizmoLayerMask;
				GizmoRenderer2D::RenderWithVP(vp, layerMask);
			}
		};

		auto runWireframePass = [&]() {
			RenderApi::SetPolygonMode(PolygonMode::Wireframe);
			// Sprites only â€” UI and gizmos don't honour the wireframe flag
			// and would paint filled quads on top of the wireframe edges.
			runSpriteRender();
			RenderApi::SetPolygonMode(PolygonMode::Filled);
		};

		auto runFilledPass = [&]() {
			RenderApi::SetPolygonMode(PolygonMode::Filled);
			runSpriteRender();
			runOverlayRender();
		};

		switch (drawMode) {
		case EditorViewDrawMode::Triangle:
			runWireframePass();
			runOverlayRender();
			break;
		case EditorViewDrawMode::Mixed:
			runFilledPass();
			runWireframePass();
			break;
		case EditorViewDrawMode::Default:
		default:
			runFilledPass();
			break;
		}

		RenderApi::BindDefaultFramebuffer();

		auto* window = Application::GetWindow();
		if (window) {
			RenderApi::SetViewport(0, 0, window->GetWidth(), window->GetHeight());
		}
	}

	bool ImGuiEditorLayer::DrawTransform2DGizmos(Scene& scene, const glm::mat4& viewProjection,
		const Vec2& imageTopLeft, const Vec2& viewportSize, const Camera3DView* view3D) {
		Scene* renderScene = &scene;
		bool gizmoActive = false;
		ComputeUILayout(scene);
		const AABB camAABB = m_EditorCamera.GetViewportAABB();
		const Vec2 camPos = m_EditorCamera.GetPosition();
		const float halfW = camAABB.Scale().x * 0.5f;
		const float halfH = camAABB.Scale().y * 0.5f;
		glm::mat4 gizmoView = view3D ? view3D->View
			: glm::translate(glm::mat4(1.0f), glm::vec3(-camPos.x, -camPos.y, -10.0f));
		const glm::mat4 gizmoProj = view3D ? view3D->Projection
			: glm::ortho(-halfW, halfW, -halfH, halfH, 0.01f, 1000.0f);
		const EntityHandle canvasRoot = scene.IsValid(m_SelectedEntity)
			? WorldUI::FindRoot(scene.GetRegistry(), m_SelectedEntity) : entt::null;
		const bool canvasGizmo = canvasRoot != entt::null
			&& (!scene.HasComponent<Transform2DComponent>(m_SelectedEntity) || m_GizmoMode == EditorGizmoMode::Bounds);
		glm::mat4 canvasWorld(1.0f);
		if (canvasGizmo) {
			canvasWorld = WorldUI::CanvasToWorld(scene.GetRegistry(), canvasRoot)
				* glm::scale(glm::mat4(1.0f), glm::vec3(1.0f / WorldUI::k_PixelsToWorld, 1.0f / WorldUI::k_PixelsToWorld, 1.0f));
			gizmoView *= canvasWorld;
		}
		const glm::mat4 vp = viewProjection * canvasWorld;
		const glm::mat4 inverseVP = glm::inverse(vp);
		auto screenToPlane = [&](const ImVec2& screen, Vec2& world) {
			const float x = (screen.x - imageTopLeft.x) / viewportSize.x * 2.0f - 1.0f;
			const float y = 1.0f - (screen.y - imageTopLeft.y) / viewportSize.y * 2.0f;
			glm::vec4 nearPoint = inverseVP * glm::vec4(x, y, 0.0f, 1.0f);
			glm::vec4 farPoint = inverseVP * glm::vec4(x, y, 1.0f, 1.0f);
			if (std::abs(nearPoint.w) < 1e-6f || std::abs(farPoint.w) < 1e-6f) return false;
			nearPoint /= nearPoint.w;
			farPoint /= farPoint.w;
			const glm::vec3 direction = glm::vec3(farPoint - nearPoint);
			if (std::abs(direction.z) < 1e-6f) return false;
			const float t = -nearPoint.z / direction.z;
			if (t < 0.0f) return false;
			world = Vec2{ nearPoint.x + direction.x * t, nearPoint.y + direction.y * t };
			return true;
		};
		if (m_GizmoMode == EditorGizmoMode::Bounds
			&& m_SelectedEntity != entt::null
			&& renderScene->IsValid(m_SelectedEntity))
		{
			RectTransform2DComponent* rect = nullptr;
			Transform2DComponent* tf = nullptr;
			renderScene->TryGetComponent<RectTransform2DComponent>(m_SelectedEntity, rect);
			if (!rect) {
				TransformHierarchySystem::Propagate(*renderScene);
				renderScene->TryGetComponent<Transform2DComponent>(m_SelectedEntity, tf);
			}

			if (rect || tf) {
				const float worldScale = rect ? (canvasGizmo ? WorldUI::k_PixelsToWorld : GuiRenderer::ComputeWorldUIPixelScale()) : 1.0f;
				Vec2 blWorld, trWorld, pivotWorld;
				float boxRot;
				if (rect) {
					const Vec2 bl = rect->GetBottomLeft();
					const Vec2 tr = rect->GetTopRight();
					const Vec2 pv = rect->ResolvedValid ? rect->ResolvedPivot
						: Vec2{ (bl.x + tr.x) * 0.5f, (bl.y + tr.y) * 0.5f };
					blWorld = Vec2{ bl.x * worldScale, bl.y * worldScale };
					trWorld = Vec2{ tr.x * worldScale, tr.y * worldScale };
					pivotWorld = Vec2{ pv.x * worldScale, pv.y * worldScale };
					boxRot = rect->Rotation;
				}
				else {
					const Vec2 half{ std::abs(tf->Scale.x) * 0.5f, std::abs(tf->Scale.y) * 0.5f };
					blWorld = Vec2{ tf->Position.x - half.x, tf->Position.y - half.y };
					trWorld = Vec2{ tf->Position.x + half.x, tf->Position.y + half.y };
					pivotWorld = tf->Position;
					boxRot = tf->Rotation;
				}

				auto worldToScreen = [&](const Vec2& w, ImVec2& outScreen) -> bool {
					glm::vec4 wp(w.x, w.y, 0.0f, 1.0f);
					glm::vec4 cp = vp * wp;
					if (cp.w <= 0.0f || (view3D && cp.z < 0.0f)) return false;
					outScreen.x = ((cp.x / cp.w) * 0.5f + 0.5f) * viewportSize.x;
					outScreen.y = (1.0f - ((cp.y / cp.w) * 0.5f + 0.5f)) * viewportSize.y;
					return true;
				};

				const float worldPerScreenPxX = camAABB.Scale().x / std::max(1.0f, viewportSize.x);
				const float worldPerScreenPxY = camAABB.Scale().y / std::max(1.0f, viewportSize.y);

				struct ResizeHandle { int xe; int ye; const char* id; ImGuiMouseCursor cursor; };
				const ResizeHandle handles[8] = {
					{ -1,  1, "##BndTL", ImGuiMouseCursor_ResizeNWSE },
					{  0,  1, "##BndT",  ImGuiMouseCursor_ResizeNS   },
					{  1,  1, "##BndTR", ImGuiMouseCursor_ResizeNESW },
					{ -1,  0, "##BndL",  ImGuiMouseCursor_ResizeEW   },
					{  1,  0, "##BndR",  ImGuiMouseCursor_ResizeEW   },
					{ -1, -1, "##BndBL", ImGuiMouseCursor_ResizeNESW },
					{  0, -1, "##BndB",  ImGuiMouseCursor_ResizeNS   },
					{  1, -1, "##BndBR", ImGuiMouseCursor_ResizeNWSE },
				};
				constexpr float kHandleSizePx = 12.0f;
				const float kHalf = kHandleSizePx * 0.5f;

				for (const ResizeHandle& h : handles) {
					Vec2 hp{
						h.xe < 0 ? blWorld.x : (h.xe > 0 ? trWorld.x : (blWorld.x + trWorld.x) * 0.5f),
						h.ye < 0 ? blWorld.y : (h.ye > 0 ? trWorld.y : (blWorld.y + trWorld.y) * 0.5f)
					};
					if (boxRot != 0.0f) {
						hp = pivotWorld + Vector::Rotated(hp - pivotWorld, boxRot);
					}
					ImVec2 screen;
					if (!worldToScreen(hp, screen)) continue;

					const ImVec2 hTL(imageTopLeft.x + screen.x - kHalf,
						imageTopLeft.y + screen.y - kHalf);
					ImGui::SetCursorScreenPos(hTL);
					ImGui::InvisibleButton(h.id, ImVec2(kHandleSizePx, kHandleSizePx));
					if (ImGui::IsItemActivated() && !m_GizmoDragActive) {
						BeginGizmoTransformDrag(*renderScene);
					}
					const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
					gizmoActive |= hot;
					if (hot) {
						ImGui::SetMouseCursor(h.cursor);
					}
					ImDrawList* dl = ImGui::GetWindowDrawList();
					const ImVec2 hBR(hTL.x + kHandleSizePx, hTL.y + kHandleSizePx);
					dl->AddRectFilled(hTL, hBR, IM_COL32(38, 38, 44, 255));
					dl->AddRect(hTL, hBR,
						hot ? IM_COL32(120, 220, 255, 255) : IM_COL32(77, 204, 255, 255),
						0.0f, 0, 1.6f);
					if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
						const ImVec2 md = ImGui::GetIO().MouseDelta;
						Vec2 worldDelta{ md.x * worldPerScreenPxX, -md.y * worldPerScreenPxY };
						if (view3D || canvasGizmo) {
							const ImVec2 mouse = ImGui::GetMousePos();
							Vec2 current, previous;
							if (!screenToPlane(mouse, current)
								|| !screenToPlane(ImVec2(mouse.x - md.x, mouse.y - md.y), previous)) continue;
							worldDelta = current - previous;
						}
						float dWorldX = worldDelta.x;
						float dWorldY = worldDelta.y;

						if (rect && boxRot == 0.0f
							&& !view3D && !canvasGizmo && EditorPreferences::GetAlignmentGuidesEnabled()
							&& !ImGui::IsKeyDown(ImGuiKey_LeftCtrl)) {
							const Vec2 rawDelta{ dWorldX, dWorldY };
							const Vec2 input{ rawDelta.x + m_AlignSnapDebt.x, rawDelta.y + m_AlignSnapDebt.y };
							const Vec2 snapped = ApplyUIResizeAlignmentSnap(*renderScene, m_SelectedEntity,
								blWorld, trWorld, h.xe, h.ye, worldScale, input,
								camAABB, Vec2{ imageTopLeft.x, imageTopLeft.y },
								Vec2{ viewportSize.x, viewportSize.y });
							m_AlignSnapDebt.x += rawDelta.x - snapped.x;
							m_AlignSnapDebt.y += rawDelta.y - snapped.y;
							dWorldX = snapped.x;
							dWorldY = snapped.y;
						}
						else {
							m_AlignSnapDebt = Vec2{ 0.0f, 0.0f };
						}

						const Vec2 resizeDelta{ dWorldX, dWorldY };
						if (rect) {
							BoundsResize::Rect(*rect, worldScale, resizeDelta, h.xe, h.ye);
						}
						else {
							BoundsResize::Transform(*tf, resizeDelta, h.xe, h.ye);
							tf->MarkDirty();
							renderScene->MarkTransformDirty(m_SelectedEntity);
						}
						renderScene->MarkDirty();
					}
					if (ImGui::IsItemDeactivated() && m_GizmoDragActive) {
						CommitGizmoTransformDrag(*renderScene);
					}
				}
			}
		}

		if (m_GizmoMode != EditorGizmoMode::None
			&& m_GizmoMode != EditorGizmoMode::Bounds
			&& m_SelectedEntity != entt::null
			&& renderScene->IsValid(m_SelectedEntity)
			&& renderScene->HasComponent<Transform2DComponent>(m_SelectedEntity))
		{
			TransformHierarchySystem::Propagate(*renderScene);
			const Transform2DComponent& primary = renderScene->GetComponent<Transform2DComponent>(m_SelectedEntity);

			Vec2 gizmoCenter{ primary.Position.x, primary.Position.y };
			Vec2 centerSum{ 0.0f, 0.0f };
			int centerCount = 0;
			for (EntityHandle handle : GetSelectedEntities(*renderScene)) {
				Transform2DComponent* selectedTransform = nullptr;
				if (renderScene->TryGetComponent<Transform2DComponent>(handle, selectedTransform) && selectedTransform) {
					centerSum.x += selectedTransform->Position.x;
					centerSum.y += selectedTransform->Position.y;
					++centerCount;
				}
			}
			if (centerCount > 0) {
				gizmoCenter = { centerSum.x / static_cast<float>(centerCount),
								centerSum.y / static_cast<float>(centerCount) };
			}
			const bool groupTransform = centerCount > 1;

			glm::mat4 model;
			if (groupTransform) {
				model = glm::translate(glm::mat4(1.0f), glm::vec3(gizmoCenter.x, gizmoCenter.y, 0.0f));
			}
			else if (m_GizmoMode == EditorGizmoMode::Translate) {
				model = glm::translate(glm::mat4(1.0f), glm::vec3(primary.Position.x, primary.Position.y, 0.0f)) *
					glm::rotate(glm::mat4(1.0f), primary.Rotation, glm::vec3(0.0f, 0.0f, 1.0f));
			}
			else {
				model = glm::translate(glm::mat4(1.0f), glm::vec3(primary.Position.x, primary.Position.y, 0.0f)) *
					glm::rotate(glm::mat4(1.0f), primary.Rotation, glm::vec3(0.0f, 0.0f, 1.0f)) *
					glm::scale(glm::mat4(1.0f), glm::vec3(primary.Scale.x, primary.Scale.y, 1.0f));
			}

			ImGuizmo::OPERATION op = view3D
				? static_cast<ImGuizmo::OPERATION>(ImGuizmo::TRANSLATE_X | ImGuizmo::TRANSLATE_Y)
				: ImGuizmo::TRANSLATE;
			ImGuizmo::MODE gizmoSpace = ImGuizmo::LOCAL;
			if (m_GizmoMode == EditorGizmoMode::Rotate) {
				op = ImGuizmo::ROTATE_Z;
				gizmoSpace = ImGuizmo::WORLD;
			}
			else if (m_GizmoMode == EditorGizmoMode::Scale) {
				op = ImGuizmo::SCALE;
				gizmoSpace = ImGuizmo::LOCAL;
			}

			ImGuizmo::BeginFrame();
			ImGuizmo::SetOrthographic(view3D == nullptr);
			ImGuizmo::SetDrawlist();
			ImGuizmo::SetRect(imageTopLeft.x, imageTopLeft.y, viewportSize.x, viewportSize.y);
			ImGuizmo::AllowAxisFlip(false);
			const bool isTranslate = (m_GizmoMode == EditorGizmoMode::Translate);
			ImGuizmo::SetAxisMask(false, false, isTranslate || m_GizmoMode == EditorGizmoMode::Scale);
			ImGuizmo::SetAxisLimit(isTranslate && !view3D ? 1.0e6f : 0.0025f);
			ImGuizmo::SetPlaneLimit(0.02f);

			const bool snapOverride = ImGui::IsKeyDown(ImGuiKey_LeftCtrl);

			float snapValues[3] = { 0.0f, 0.0f, 0.0f };
			const float* snapPtr = nullptr;
			if (m_GizmoMode == EditorGizmoMode::Rotate
				&& (EditorPreferences::GetRotationSnapEnabled() || snapOverride)) {
				snapValues[0] = snapValues[1] = snapValues[2] = EditorPreferences::GetRotationSnapDegrees();
				snapPtr = snapValues;
			}
			else if (m_GizmoMode == EditorGizmoMode::Scale
				&& (EditorPreferences::GetScaleSnapEnabled() || snapOverride)) {
				snapValues[0] = snapValues[1] = snapValues[2] = EditorPreferences::GetScaleSnap();
				snapPtr = snapValues;
			}
			ImGuizmo::Manipulate(&gizmoView[0][0], &gizmoProj[0][0], op, gizmoSpace, &model[0][0], nullptr, snapPtr);

			gizmoActive |= ImGuizmo::IsOver() || ImGuizmo::IsUsing();

			if (!ImGuizmo::IsUsing()) {
				m_GizmoGroupScalePrev = Vec2{ 1.0f, 1.0f };
			}

			if (ImGuizmo::IsUsing() && !m_GizmoDragActive) {
				BeginGizmoTransformDrag(*renderScene);
			}

			if (ImGuizmo::IsUsing()) {
				if (m_GizmoMode == EditorGizmoMode::Translate) {
					Vec2 newPos{
						primary.Position.x + (model[3][0] - gizmoCenter.x),
						primary.Position.y + (model[3][1] - gizmoCenter.y)
					};
					if (EditorPreferences::GetGridSnapEnabled() || snapOverride) {
						const float gx = EditorPreferences::GetGridSizeX();
						const float gy = EditorPreferences::GetGridSizeY();
						if (gx > 0.0f) newPos.x = std::round(newPos.x / gx) * gx;
						if (gy > 0.0f) newPos.y = std::round(newPos.y / gy) * gy;
					}
					ApplyGizmoManipulation(*renderScene, newPos, primary.Rotation, primary.Scale);
				}
				else if (groupTransform) {
					if (m_GizmoMode == EditorGizmoMode::Rotate) {
						const float deltaAngle = std::atan2(model[0][1], model[0][0]);
						ApplyGroupRotationScale(*renderScene, gizmoCenter, deltaAngle, Vec2{ 1.0f, 1.0f });
					}
					else {
						const Vec2 totalScale{
							std::sqrt(model[0][0] * model[0][0] + model[0][1] * model[0][1]),
							std::sqrt(model[1][0] * model[1][0] + model[1][1] * model[1][1])
						};
						const Vec2 factor{
							m_GizmoGroupScalePrev.x != 0.0f ? totalScale.x / m_GizmoGroupScalePrev.x : 1.0f,
							m_GizmoGroupScalePrev.y != 0.0f ? totalScale.y / m_GizmoGroupScalePrev.y : 1.0f
						};
						ApplyGroupRotationScale(*renderScene, gizmoCenter, 0.0f, factor);
						m_GizmoGroupScalePrev = totalScale;
					}
				}
				else {
					const Vec2 newPos{ model[3][0], model[3][1] };
					const float newRot = std::atan2(model[0][1], model[0][0]);
					const Vec2 newScale{
						std::sqrt(model[0][0] * model[0][0] + model[0][1] * model[0][1]),
						std::sqrt(model[1][0] * model[1][0] + model[1][1] * model[1][1])
					};
					ApplyGizmoManipulation(*renderScene, newPos, newRot, newScale);
				}
			}

			if (!ImGuizmo::IsUsing() && m_GizmoDragActive) {
				CommitGizmoTransformDrag(*renderScene);
			}
		}

		if (m_GizmoMode != EditorGizmoMode::None
			&& m_GizmoMode != EditorGizmoMode::Bounds
			&& m_SelectedEntity != entt::null
			&& renderScene->IsValid(m_SelectedEntity)
			&& renderScene->HasComponent<RectTransform2DComponent>(m_SelectedEntity)
			&& !renderScene->HasComponent<Transform2DComponent>(m_SelectedEntity))
		{
			auto& rect = renderScene->GetComponent<RectTransform2DComponent>(m_SelectedEntity);
			const float worldScale = (canvasGizmo ? WorldUI::k_PixelsToWorld : GuiRenderer::ComputeWorldUIPixelScale());

			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const Vec2 pivotCanvas = rect.ResolvedValid
				? rect.ResolvedPivot
				: Vec2{ (bl.x + tr.x) * 0.5f, (bl.y + tr.y) * 0.5f };
			const Vec2 pivotWorld{ pivotCanvas.x * worldScale, pivotCanvas.y * worldScale };

			Vec2 centroidSum{ 0.0f, 0.0f };
			int uiSelectedCount = 0;
			for (EntityHandle handle : GetSelectedEntities(*renderScene)) {
				RectTransform2DComponent* r = nullptr;
				if (renderScene->TryGetComponent<RectTransform2DComponent>(handle, r) && r
					&& !renderScene->HasComponent<Transform2DComponent>(handle)) {
					const Vec2 rbl = r->GetBottomLeft();
					const Vec2 rtr = r->GetTopRight();
					const Vec2 rp = r->ResolvedValid
						? r->ResolvedPivot
						: Vec2{ (rbl.x + rtr.x) * 0.5f, (rbl.y + rtr.y) * 0.5f };
					centroidSum.x += rp.x;
					centroidSum.y += rp.y;
					++uiSelectedCount;
				}
			}
			const bool groupTransform = uiSelectedCount > 1;
			const Vec2 gizmoStartWorld = groupTransform
				? Vec2{ (centroidSum.x / static_cast<float>(uiSelectedCount)) * worldScale,
						(centroidSum.y / static_cast<float>(uiSelectedCount)) * worldScale }
				: pivotWorld;

			glm::mat4 model;
			if (groupTransform) {
				model = glm::translate(glm::mat4(1.0f),
					glm::vec3(gizmoStartWorld.x, gizmoStartWorld.y, 0.0f));
			}
			else {
				model =
					glm::translate(glm::mat4(1.0f), glm::vec3(pivotWorld.x, pivotWorld.y, 0.0f)) *
					glm::rotate(glm::mat4(1.0f), rect.Rotation, glm::vec3(0.0f, 0.0f, 1.0f));
				if (m_GizmoMode != EditorGizmoMode::Translate) {
					model = model * glm::scale(glm::mat4(1.0f),
						glm::vec3(rect.Scale.x, rect.Scale.y, 1.0f));
				}
			}

			ImGuizmo::OPERATION op = view3D
				? static_cast<ImGuizmo::OPERATION>(ImGuizmo::TRANSLATE_X | ImGuizmo::TRANSLATE_Y)
				: ImGuizmo::TRANSLATE;
			ImGuizmo::MODE gizmoSpace = ImGuizmo::LOCAL;
			if (m_GizmoMode == EditorGizmoMode::Rotate) {
				op = ImGuizmo::ROTATE_Z;
				gizmoSpace = ImGuizmo::WORLD;
			}
			else if (m_GizmoMode == EditorGizmoMode::Scale) {
				op = ImGuizmo::SCALE;
				gizmoSpace = ImGuizmo::LOCAL;
			}

			ImGuizmo::BeginFrame();
			ImGuizmo::SetOrthographic(view3D == nullptr);
			ImGuizmo::SetDrawlist();
			ImGuizmo::SetRect(imageTopLeft.x, imageTopLeft.y, viewportSize.x, viewportSize.y);
			ImGuizmo::AllowAxisFlip(false);
			const bool isTranslate = (m_GizmoMode == EditorGizmoMode::Translate);
			ImGuizmo::SetAxisMask(false, false, isTranslate || m_GizmoMode == EditorGizmoMode::Scale);
			ImGuizmo::SetAxisLimit(isTranslate && !view3D ? 1.0e6f : 0.0025f);
			ImGuizmo::SetPlaneLimit(0.02f);

			const bool snapOverride = ImGui::IsKeyDown(ImGuiKey_LeftCtrl);
			float snapValues[3] = { 0.0f, 0.0f, 0.0f };
			const float* snapPtr = nullptr;
			if (m_GizmoMode == EditorGizmoMode::Rotate
				&& (EditorPreferences::GetRotationSnapEnabled() || snapOverride)) {
				snapValues[0] = snapValues[1] = snapValues[2] = EditorPreferences::GetRotationSnapDegrees();
				snapPtr = snapValues;
			}
			else if (m_GizmoMode == EditorGizmoMode::Scale
				&& (EditorPreferences::GetScaleSnapEnabled() || snapOverride)) {
				snapValues[0] = snapValues[1] = snapValues[2] = EditorPreferences::GetScaleSnap();
				snapPtr = snapValues;
			}

			ImGuizmo::Manipulate(&gizmoView[0][0], &gizmoProj[0][0], op, gizmoSpace,
				&model[0][0], nullptr, snapPtr);
			gizmoActive |= ImGuizmo::IsOver() || ImGuizmo::IsUsing();

			if (!ImGuizmo::IsUsing()) {
				m_GizmoGroupScalePrev = Vec2{ 1.0f, 1.0f };
			}

			if (ImGuizmo::IsUsing() && !m_GizmoDragActive) {
				BeginGizmoTransformDrag(*renderScene);
			}

			if (ImGuizmo::IsUsing()) {
				if (m_GizmoMode == EditorGizmoMode::Translate) {
					Vec2 frameDelta{ model[3][0] - gizmoStartWorld.x, model[3][1] - gizmoStartWorld.y };

					if (!view3D && !canvasGizmo && EditorPreferences::GetAlignmentGuidesEnabled() && !snapOverride) {
						const Vec2 rawDelta = frameDelta;
						const Vec2 input{ rawDelta.x + m_AlignSnapDebt.x, rawDelta.y + m_AlignSnapDebt.y };
						const Vec2 applied = ApplyUIAlignmentSnap(*renderScene, m_SelectedEntity,
							bl, tr, worldScale, input, camAABB,
							Vec2{ imageTopLeft.x, imageTopLeft.y },
							Vec2{ viewportSize.x, viewportSize.y });
						m_AlignSnapDebt.x += rawDelta.x - applied.x;
						m_AlignSnapDebt.y += rawDelta.y - applied.y;
						frameDelta = applied;
					}
					else {
						m_AlignSnapDebt = Vec2{ 0.0f, 0.0f };
					}

					const Vec2 deltaCanvas{ frameDelta.x / worldScale, frameDelta.y / worldScale };
					ApplyUIGroupTranslate(*renderScene, deltaCanvas);
				}
				else if (m_GizmoMode == EditorGizmoMode::Rotate) {
					const float rawAngle = std::atan2(model[0][1], model[0][0]);
					const float deltaAngle = groupTransform ? rawAngle : (rawAngle - rect.Rotation);
					ApplyUIGroupRotationScale(*renderScene, gizmoStartWorld, deltaAngle,
						Vec2{ 1.0f, 1.0f }, worldScale);
				}
				else { // Scale
					const Vec2 totalScale{
						std::sqrt(model[0][0] * model[0][0] + model[0][1] * model[0][1]),
						std::sqrt(model[1][0] * model[1][0] + model[1][1] * model[1][1])
					};
					Vec2 factor;
					if (groupTransform) {
						factor = {
							m_GizmoGroupScalePrev.x != 0.0f ? totalScale.x / m_GizmoGroupScalePrev.x : 1.0f,
							m_GizmoGroupScalePrev.y != 0.0f ? totalScale.y / m_GizmoGroupScalePrev.y : 1.0f
						};
						m_GizmoGroupScalePrev = totalScale;
					}
					else {
						factor = {
							rect.Scale.x != 0.0f ? totalScale.x / rect.Scale.x : 1.0f,
							rect.Scale.y != 0.0f ? totalScale.y / rect.Scale.y : 1.0f
						};
					}
					if (!groupTransform && rect.Rotation == 0.0f
						&& !view3D && !canvasGizmo && EditorPreferences::GetAlignmentGuidesEnabled() && !snapOverride) {
						factor = ApplyUIScaleAlignmentSnap(*renderScene, m_SelectedEntity,
							Vec2{ bl.x * worldScale, bl.y * worldScale },
							Vec2{ tr.x * worldScale, tr.y * worldScale },
							pivotWorld, worldScale, factor, camAABB,
							Vec2{ imageTopLeft.x, imageTopLeft.y },
							Vec2{ viewportSize.x, viewportSize.y });
					}
					ApplyUIGroupRotationScale(*renderScene, gizmoStartWorld, 0.0f, factor, worldScale);
				}
			}

			if (!ImGuizmo::IsUsing() && m_GizmoDragActive) {
				CommitGizmoTransformDrag(*renderScene);
			}
		}

		return gizmoActive;
	}

	void ImGuiEditorLayer::DrawSnapGrid(const AABB& viewBounds) {
		const float gx = EditorPreferences::GetGridSizeX();
		const float gy = EditorPreferences::GetGridSizeY();
		if (gx <= 0.0f || gy <= 0.0f) return;

		// Skip when the grid would be too dense to read (and a draw-call hazard).
		constexpr float k_MaxLinesPerAxis = 220.0f;
		if ((viewBounds.Max.x - viewBounds.Min.x) / gx > k_MaxLinesPerAxis) return;
		if ((viewBounds.Max.y - viewBounds.Min.y) / gy > k_MaxLinesPerAxis) return;

		const Color previousColor = Gizmo::GetColor();
		const float previousLineWidth = Gizmo::GetLineWidth();
		const GizmoLayer previousLayer = Gizmo::GetLayer();

		Gizmo::SetLayer(GizmoLayer::EditorOnly);
		Gizmo::SetLineWidth(1.0f);

		Gizmo::SetColor(Color(0.55f, 0.55f, 0.62f, 0.16f));

		// Cell boundaries sit half a cell off the snap points (which are multiples
		// of the grid size), so an entity snapped to a multiple lands centered in a
		// cell rather than straddling a line crossing.
		const float startX = (std::ceil(viewBounds.Min.x / gx - 0.5f) + 0.5f) * gx;
		for (float x = startX; x <= viewBounds.Max.x; x += gx) {
			Gizmo::DrawLine(Vec2{ x, viewBounds.Min.y }, Vec2{ x, viewBounds.Max.y });
		}
		const float startY = (std::ceil(viewBounds.Min.y / gy - 0.5f) + 0.5f) * gy;
		for (float y = startY; y <= viewBounds.Max.y; y += gy) {
			Gizmo::DrawLine(Vec2{ viewBounds.Min.x, y }, Vec2{ viewBounds.Max.x, y });
		}

		Gizmo::SetColor(previousColor);
		Gizmo::SetLineWidth(previousLineWidth);
		Gizmo::SetLayer(previousLayer);
	}

	void ImGuiEditorLayer::DrawWorldAxes(const AABB& viewBounds) {
		const Color previousColor = Gizmo::GetColor();
		const float previousLineWidth = Gizmo::GetLineWidth();
		const GizmoLayer previousLayer = Gizmo::GetLayer();

		Gizmo::SetLayer(GizmoLayer::EditorOnly);
		Gizmo::SetLineWidth(1.5f);

		// X axis (horizontal, y = 0) in red; only emitted when the origin row is on-screen.
		if (viewBounds.Min.y <= 0.0f && viewBounds.Max.y >= 0.0f) {
			Gizmo::SetColor(Color(0.85f, 0.25f, 0.25f, 0.85f));
			Gizmo::DrawLine(Vec2{ viewBounds.Min.x, 0.0f }, Vec2{ viewBounds.Max.x, 0.0f });
		}
		// Y axis (vertical, x = 0) in green; only emitted when the origin column is on-screen.
		if (viewBounds.Min.x <= 0.0f && viewBounds.Max.x >= 0.0f) {
			Gizmo::SetColor(Color(0.30f, 0.80f, 0.35f, 0.85f));
			Gizmo::DrawLine(Vec2{ 0.0f, viewBounds.Min.y }, Vec2{ 0.0f, viewBounds.Max.y });
		}

		Gizmo::SetColor(previousColor);
		Gizmo::SetLineWidth(previousLineWidth);
		Gizmo::SetLayer(previousLayer);
	}

	void ImGuiEditorLayer::DrawEditorComponentGizmos(Scene& scene, bool componentGizmosEnabled) {
		const Color previousColor = Gizmo::GetColor();
		const float previousLineWidth = Gizmo::GetLineWidth();
		const GizmoLayer previousLayer = Gizmo::GetLayer();
		Gizmo::SetLayer(GizmoLayer::EditorOnly);

		// Always-visible component gizmos (Camera frames, package components flagged
		// drawEditorGizmoAlways): drawn for every matching entity, gated only on the
		// editor-view gizmo toggle â€” independent of selection.
		if (componentGizmosEnabled) {
			DrawAlwaysVisibleComponentGizmos(scene);
		}

		// Selection-only gizmos: draw each selected entity's gizmos by reusing the
		// single-entity path; m_SelectedEntity is that path's cursor, so save/restore
		// it around the walk.
		const std::vector<EntityHandle> selection = GetSelectedEntities(scene);

		// RectTransform gizmos read resolved corners, so refresh the UI layout once
		// here (it's a whole-scene pass) rather than once per selected entity.
		for (EntityHandle entity : selection) {
			if (entity != entt::null && scene.IsValid(entity)
				&& scene.HasComponent<RectTransform2DComponent>(entity)) {
				ComputeUILayout(scene);
				break;
			}
		}

		if (selection.size() <= 1) {
			DrawComponentGizmosForActiveEntity(scene, componentGizmosEnabled);
			// Brush feedback stays visible with component gizmos off; it is the tool's cursor.
			DrawEditorToolPreview(scene);
		}
		else {
			const EntityHandle activeEntity = m_SelectedEntity;
			for (EntityHandle entity : selection) {
				m_SelectedEntity = entity;
				DrawComponentGizmosForActiveEntity(scene, componentGizmosEnabled);
			}
			m_SelectedEntity = activeEntity;
		}

		Gizmo::SetLayer(previousLayer);
		Gizmo::SetColor(previousColor);
		Gizmo::SetLineWidth(previousLineWidth);
	}

	void ImGuiEditorLayer::DrawAlwaysVisibleComponentGizmos(Scene& scene) {
		// Built-in: Camera viewport frame for every camera in the scene.
		auto camView = scene.GetRegistry().view<Camera2DComponent, Transform2DComponent>();
		for (auto entity : camView) {
			if (scene.GetRegistry().all_of<EditorHiddenTag>(entity)) continue;
			DrawCameraFrameGizmo(scene, entity);
		}

		// Package/registry components opted into always-draw via SetEditorGizmo(fn, true):
		// run their gizmo for every entity that has the component.
		auto* app = Application::GetInstance();
		if (!app || !app->GetSceneManager()) return;
		auto allEntities = scene.GetRegistry().view<entt::entity>();
		SceneManager::GetComponentRegistry().ForEachComponentInfo(
			[&](const std::type_index&, const ComponentInfo& info) {
				if (!info.drawEditorGizmo || !info.drawEditorGizmoAlways || !info.has) return;
				for (auto handle : allEntities) {
					if (scene.GetRegistry().all_of<EditorHiddenTag>(handle)) continue;
					Entity entity = scene.GetEntity(handle);
					if (info.has(entity)) info.drawEditorGizmo(entity);
				}
			});
	}

	float ImGuiEditorLayer::GetGameViewAspect() const {
		if (m_GameViewAspectPresetIndex == k_GameViewProjectAspectIndex) {
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			return project ? AspectRatioFromLabel(project->BuildAspect) : 0.0f;
		}
		const int index = std::clamp(m_GameViewAspectPresetIndex, 0, static_cast<int>(k_AspectRatioPresets.size()) - 1);
		return k_AspectRatioPresets[index].Aspect;
	}

	void ImGuiEditorLayer::DrawCameraFrameGizmo(Scene& scene, EntityHandle entity) {
		Transform2DComponent* transform = nullptr;
		Camera2DComponent* camera = nullptr;
		if (!scene.TryGetComponent<Transform2DComponent>(entity, transform) || !transform) return;
		if (!scene.TryGetComponent<Camera2DComponent>(entity, camera) || !camera) return;

		Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::CameraFrame));
		Gizmo::SetLineWidth(1.5f);
		// Frame at the configured Game View aspect, not the live window aspect â€” WorldViewPort() tracks m_Viewport (the OS window) here, so it overstates the camera's horizontal view. Free Aspect (0) has no fixed ratio â†’ keep the window aspect.
		Vec2 camFrame = camera->WorldViewPort();
		const float gvAspect = GetGameViewAspect();
		if (gvAspect > 0.0f) camFrame.x = camFrame.y * gvAspect;
		Gizmo::DrawWireSquare(transform->Position, camFrame, transform->GetRotationDegrees());
	}

	void ImGuiEditorLayer::DrawComponentGizmosForActiveEntity(Scene& scene, bool componentGizmosEnabled) {
		if (m_SelectedEntity == entt::null || !scene.IsValid(m_SelectedEntity)) {
			return;
		}

		const bool hasTransform = scene.HasComponent<Transform2DComponent>(m_SelectedEntity);
		const bool hasRectTransform = scene.HasComponent<RectTransform2DComponent>(m_SelectedEntity);

		// Package gizmo callbacks may target transformless entities, so no early-out on missing transform.

		const Color previousColor = Gizmo::GetColor();
		const float previousLineWidth = Gizmo::GetLineWidth();
		const GizmoLayer previousLayer = Gizmo::GetLayer();

		Gizmo::SetLayer(GizmoLayer::EditorOnly);

		if (componentGizmosEnabled && hasTransform) {
			auto& transform = scene.GetComponent<Transform2DComponent>(m_SelectedEntity);
			const float rotationDegrees = transform.GetRotationDegrees();
	
			if (scene.HasComponent<SpriteRendererComponent>(m_SelectedEntity)) {
				const auto& sprite = scene.GetComponent<SpriteRendererComponent>(m_SelectedEntity);

				// Outline thickness is constant in screen pixels (converted to world
				// units via the editor camera's world-per-pixel), so it reads the
				// same at any zoom. A dark halo under a bright core keeps the line
				// clearly visible on both light and dark sprites.
				const AABB outlineCamAABB = m_EditorCamera.GetViewportAABB();
				const float outlineWorldPerPx = outlineCamAABB.Scale().x / std::max(1.0f, static_cast<float>(m_EditorViewFBO.GetWidth()));
				const float coreWidth = 1.5f * outlineWorldPerPx;
				const float haloWidth = 3.0f * outlineWorldPerPx;

				// Trace the texture's opaque silhouette (outer edge + interior holes,
				// cached, in unit-quad local space); TransformPoint folds in
				// Scale/Rotation/Position so it tracks the rendered sprite. Fall back
				// to the quad when the texture has no silhouette (procedural,
				// transparent, or still loading).
				const std::vector<Vec2>* contours = GetSpriteSelectionContours(sprite);
				auto drawSpriteOutline = [&](const Color& color, float width) {
					Gizmo::SetColor(color);
					if (contours) {
						const std::vector<Vec2>& segs = *contours;
						for (size_t i = 0; i + 1 < segs.size(); i += 2) {
							Gizmo::DrawThickLine(transform.TransformPoint(segs[i]),
								transform.TransformPoint(segs[i + 1]), width);
						}
					}
					else {
						const Vec2 c0 = transform.TransformPoint(Vec2{ -0.5f, -0.5f });
						const Vec2 c1 = transform.TransformPoint(Vec2{  0.5f, -0.5f });
						const Vec2 c2 = transform.TransformPoint(Vec2{  0.5f,  0.5f });
						const Vec2 c3 = transform.TransformPoint(Vec2{ -0.5f,  0.5f });
						Gizmo::DrawThickLine(c0, c1, width);
						Gizmo::DrawThickLine(c1, c2, width);
						Gizmo::DrawThickLine(c2, c3, width);
						Gizmo::DrawThickLine(c3, c0, width);
					}
				};
				drawSpriteOutline(EditorPreferences::GetGizmoColor(EditorGizmoColor::SpriteOutlineHalo), haloWidth); // halo (under)
				drawSpriteOutline(EditorPreferences::GetGizmoColor(EditorGizmoColor::SpriteOutline), coreWidth);   // bright core (on top)
			}

			// Camera frame is drawn for ALL cameras in DrawAlwaysVisibleComponentGizmos,
			// not only the selected one.
	
			if (EngineModules::IsActive(EngineModule::Physics2D) && scene.HasComponent<BoxCollider2DComponent>(m_SelectedEntity)) {
				auto& collider = scene.GetComponent<BoxCollider2DComponent>(m_SelectedEntity);
				// Detached prefab scenes have no live Box2D shape; use the authored size for their gizmos.
				const Vec2 localScale = collider.GetLocalScale(scene);
				const Vec2 worldSize = collider.IsValid()
					? collider.GetScale()
					: Vec2{ transform.Scale.x * localScale.x, transform.Scale.y * localScale.y };
				if (worldSize.x != 0.0f && worldSize.y != 0.0f) {
					const Vec2 center = transform.Position + Vector::Rotated(collider.GetCenter(), transform.Rotation);
					Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::PhysicsCollider));
					Gizmo::SetLineWidth(2.0f);
					Gizmo::DrawWireSquare(center, worldSize, rotationDegrees);
				}
			}
	
			if (EngineModules::IsActive(EngineModule::Physics2D) && scene.HasComponent<CircleCollider2DComponent>(m_SelectedEntity)) {
				auto& collider = scene.GetComponent<CircleCollider2DComponent>(m_SelectedEntity);
				// Detached prefab-edit scene: no live shape â†’ GetRadius() is 0. Fall back to
				// the authored logical radius scaled by the larger transform axis (matches
				// CircleCollider2DComponent::ComputeWorldRadius).
				const float worldRadius = collider.IsValid()
					? collider.GetRadius()
					: collider.GetLocalRadius(scene) * std::max(std::abs(transform.Scale.x), std::abs(transform.Scale.y));
				if (worldRadius > 0.0f) {
					const Vec2 center = transform.Position + Vector::Rotated(collider.GetCenter(), transform.Rotation);
					Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::PhysicsCollider));
					Gizmo::SetLineWidth(2.0f);
					Gizmo::DrawWireCircle(center, worldRadius);
				}
			}
	
			if (EngineModules::IsActive(EngineModule::Physics2D) && scene.HasComponent<PolygonCollider2DComponent>(m_SelectedEntity)) {
				auto& collider = scene.GetComponent<PolygonCollider2DComponent>(m_SelectedEntity);
				// A live shape gives its convex pieces in entity-local space; a detached
				// prefab-edit scene has none, so decompose the authored paths the same way.
				std::vector<std::vector<Vec2>> pieces = collider.GetShapePolygons();
				if (pieces.empty()) pieces = collider.ComputeLocalPieces(transform.Scale);
				Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::PhysicsCollider));
				Gizmo::SetLineWidth(2.0f);
				const float rot = transform.Rotation;
				for (const std::vector<Vec2>& worldPoints : pieces) {
					if (worldPoints.size() < 3) continue;
					for (size_t i = 0; i < worldPoints.size(); ++i) {
						const Vec2 a = transform.Position + Vector::Rotated(worldPoints[i], rot);
						const Vec2 b = transform.Position + Vector::Rotated(worldPoints[(i + 1) % worldPoints.size()], rot);
						Gizmo::DrawLine(a, b);
					}
				}
			}
	
			if (scene.HasComponent<ParticleSystem2DComponent>(m_SelectedEntity)) {
				auto& particleSystem = scene.GetComponent<ParticleSystem2DComponent>(m_SelectedEntity);
				Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::ParticleSystem));
				Gizmo::SetLineWidth(2.0f);
	
				std::visit([&](auto&& shape) {
					using T = std::decay_t<decltype(shape)>;
					if constexpr (std::is_same_v<T, ParticleSystem2DComponent::CircleParams>) {
						const float radius = shape.Radius * std::max(std::abs(transform.Scale.x), std::abs(transform.Scale.y));
						const float arc = std::clamp(shape.Arc, 0.0f, 360.0f);
						if (arc >= 359.999f) {
							Gizmo::DrawWireCircle(transform.Position, radius);
						}
						else {
							// Sector matching the emission range: sweep `arc` degrees from the
							// entity's local +X (rotated by its rotation), plus the bounding radii.
							const Vec2 center = transform.Position;
							const float base = transform.Rotation;
							const float sweep = arc * 0.01745329252f;
							const int segments = std::max(2, static_cast<int>(arc / 6.0f) + 1);
							Vec2 prev = center + Vector::FromAngle(base) * radius;
							Gizmo::DrawLine(center, prev);
							for (int seg = 1; seg <= segments; ++seg) {
								const float a = base + sweep * (static_cast<float>(seg) / static_cast<float>(segments));
								const Vec2 cur = center + Vector::FromAngle(a) * radius;
								Gizmo::DrawLine(prev, cur);
								prev = cur;
							}
							Gizmo::DrawLine(center, prev);
						}
					}
					else if constexpr (std::is_same_v<T, ParticleSystem2DComponent::SquareParams>) {
						const Vec2 size(
							std::abs(shape.HalfExtends.x * transform.Scale.x) * 2.0f,
							std::abs(shape.HalfExtends.y * transform.Scale.y) * 2.0f);
						Gizmo::DrawWireSquare(transform.Position, size, rotationDegrees);
					}
					else if constexpr (std::is_same_v<T, ParticleSystem2DComponent::EdgeParams>) {
						const float halfLength = shape.Length * 0.5f;
						Gizmo::DrawLine(
							transform.TransformPoint(Vec2{ -halfLength, 0.0f }),
							transform.TransformPoint(Vec2{ halfLength, 0.0f }));
					}
				}, particleSystem.Shape);
	
				Vec2 moveDirection = particleSystem.ParticleSettings.MoveDirection;
				if (Vector::LengthSquared(moveDirection) < 0.0001f) {
					moveDirection = Vector::Up();
				}
				moveDirection = Vector::Normalized(Vector::Rotated(moveDirection, transform.Rotation));
				const float indicatorLength = std::max(0.75f, std::max(std::abs(transform.Scale.x), std::abs(transform.Scale.y)));
				Gizmo::DrawLine(transform.Position, transform.Position + moveDirection * indicatorLength);
			}
		} // end if (hasTransform)

		if (hasRectTransform) {
			// Layout is refreshed once up front by DrawEditorComponentGizmos (before
			// the selection walk), so the resolved corners read below are current.
			auto& rect = scene.GetComponent<RectTransform2DComponent>(m_SelectedEntity);

			// Mirror RenderSceneIntoFBO's uiInWorldSpace=true scale so the outline lands on the rendered widget.
			const float worldScale = GuiRenderer::ComputeWorldUIPixelScale();

			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const Vec2 pivot = rect.ResolvedValid ? rect.ResolvedPivot
				: Vec2{ (bl.x + tr.x) * 0.5f, (bl.y + tr.y) * 0.5f };

			Vec2 corners[4] = {
				Vec2{ bl.x * worldScale, bl.y * worldScale },
				Vec2{ tr.x * worldScale, bl.y * worldScale },
				Vec2{ tr.x * worldScale, tr.y * worldScale },
				Vec2{ bl.x * worldScale, tr.y * worldScale },
			};

			// Rotate around the resolved pivot (in world units now) so
			// non-centered pivots match what the renderer draws.
			if (rect.Rotation != 0.0f) {
				const Vec2 worldPivot{ pivot.x * worldScale, pivot.y * worldScale };
				for (int i = 0; i < 4; ++i) {
					corners[i] = worldPivot + Vector::Rotated(corners[i] - worldPivot, rect.Rotation);
				}
			}

			Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::RectTransform));
			Gizmo::SetLineWidth(2.0f);
			Gizmo::DrawLine(corners[0], corners[1]);
			Gizmo::DrawLine(corners[1], corners[2]);
			Gizmo::DrawLine(corners[2], corners[3]);
			Gizmo::DrawLine(corners[3], corners[0]);
			// Resize grips are drawn by the Bounds (Rect) tool during the interaction pass,
			// so they only appear in that mode. This block just draws the selection outline.

			if (componentGizmosEnabled && scene.HasComponent<TextRendererComponent>(m_SelectedEntity)) {
				const auto& text = scene.GetComponent<TextRendererComponent>(m_SelectedEntity);

				const float marginScale = worldScale * std::max(0.01f, std::abs(rect.Scale.x));
				const float ml = text.Margin.x * marginScale;
				const float mt = text.Margin.y * marginScale;
				const float mr = text.Margin.z * marginScale;
				const float mb = text.Margin.w * marginScale;

				// Work in unrotated space so margin offsets stay axis-aligned in the rect's local frame (Margin.x insets along local +X regardless of rotation), then rotate the result.
				const Vec2 innerBL{ bl.x * worldScale + ml, bl.y * worldScale + mb };
				const Vec2 innerTR{ tr.x * worldScale - mr, tr.y * worldScale - mt };
				Vec2 inner[4] = {
					Vec2{ innerBL.x, innerBL.y },
					Vec2{ innerTR.x, innerBL.y },
					Vec2{ innerTR.x, innerTR.y },
					Vec2{ innerBL.x, innerTR.y },
				};
				if (rect.Rotation != 0.0f) {
					const Vec2 worldPivot{ pivot.x * worldScale, pivot.y * worldScale };
					for (int i = 0; i < 4; ++i) {
						inner[i] = worldPivot + Vector::Rotated(inner[i] - worldPivot, rect.Rotation);
					}
				}

				Gizmo::SetColor(EditorPreferences::GetGizmoColor(EditorGizmoColor::TextMargin));
				Gizmo::SetLineWidth(1.0f);
				Gizmo::DrawLine(inner[0], inner[1]);
				Gizmo::DrawLine(inner[1], inner[2]);
				Gizmo::DrawLine(inner[2], inner[3]);
				Gizmo::DrawLine(inner[3], inner[0]);

				const AABB camAABB = m_EditorCamera.GetViewportAABB();
				const float worldPerScreenPx = camAABB.Scale().x / std::max(1.0f, static_cast<float>(m_EditorViewFBO.GetWidth()));
				const float handleHalf = 5.0f * worldPerScreenPx;
				const Vec2 handleSize{ handleHalf * 2.0f, handleHalf * 2.0f };
				const float rectRotDeg = Degrees(rect.Rotation);

				const Vec2 midL{ (inner[0].x + inner[3].x) * 0.5f, (inner[0].y + inner[3].y) * 0.5f };
				const Vec2 midR{ (inner[1].x + inner[2].x) * 0.5f, (inner[1].y + inner[2].y) * 0.5f };
				const Vec2 midB{ (inner[0].x + inner[1].x) * 0.5f, (inner[0].y + inner[1].y) * 0.5f };
				const Vec2 midT{ (inner[2].x + inner[3].x) * 0.5f, (inner[2].y + inner[3].y) * 0.5f };
				Gizmo::DrawWireSquare(midL, handleSize, rectRotDeg);
				Gizmo::DrawWireSquare(midR, handleSize, rectRotDeg);
				Gizmo::DrawWireSquare(midB, handleSize, rectRotDeg);
				Gizmo::DrawWireSquare(midT, handleSize, rectRotDeg);
			}
		}

		if (componentGizmosEnabled) {
			if (auto* app = Application::GetInstance()) {
				if (app->GetSceneManager()) {
					Entity selected = scene.GetEntity(m_SelectedEntity);
					SceneManager::GetComponentRegistry().ForEachComponentInfo(
						[&](const std::type_index&, const ComponentInfo& info) {
							// Always-draw components are handled in DrawAlwaysVisibleComponentGizmos.
							if (info.drawEditorGizmo && !info.drawEditorGizmoAlways
								&& info.has && info.has(selected)) {
								info.drawEditorGizmo(selected);
							}
						});
				}
			}
		}

		Gizmo::SetLayer(previousLayer);
		Gizmo::SetColor(previousColor);
		Gizmo::SetLineWidth(previousLineWidth);
	}

	namespace {
		bool HasParticleSystem(Scene& scene, EntityHandle entity) {
			return entity != entt::null && scene.IsValid(entity)
				&& (scene.HasComponent<ParticleSystem2DComponent>(entity) || scene.HasComponent<ParticleSystem3DComponent>(entity));
		}

		// Calls fn with whichever particle component the entity has (2D and 3D conflict, so at most one).
		template <typename TFn>
		void WithParticleSystem(Scene& scene, EntityHandle entity, TFn&& fn) {
			if (!HasParticleSystem(scene, entity)) return;
			if (scene.HasComponent<ParticleSystem2DComponent>(entity)) fn(scene.GetComponent<ParticleSystem2DComponent>(entity));
			else fn(scene.GetComponent<ParticleSystem3DComponent>(entity));
		}
	}

	void ImGuiEditorLayer::TickParticlePreview(Scene& scene) {
		// Editor-only preview path. In play mode the particle update systems own
		// the per-frame tick, so bailing here avoids a double-step on the selected entity.
		if (Application::GetIsPlaying()) {
			return;
		}

		// Mirror RenderEditorView's prefab-edit override so the preview
		// targets the detached prefab scene when one is being edited and
		// never leaks ticks back onto the main scene's components.
		Scene* renderScene = IsInPrefabEditMode() ? m_PrefabEditScene.get() : &scene;
		if (!renderScene) {
			return;
		}
		const std::uint64_t renderSceneId = static_cast<std::uint64_t>(renderScene->GetSceneId());
		const bool selectedParticleSystem = HasParticleSystem(*renderScene, m_SelectedEntity);

		if (m_ParticlePreviewEntity != entt::null
			&& (m_ParticlePreviewSceneId != renderSceneId
				|| !selectedParticleSystem
				|| m_SelectedEntity != m_ParticlePreviewEntity))
		{
			if (m_ParticlePreviewSceneId == renderSceneId) {
				WithParticleSystem(*renderScene, m_ParticlePreviewEntity, [&](auto& previous) {
					if (previous.IsEmitting() || previous.IsSimulating()) {
						previous.StopAndReset();
						renderScene->MarkDirty();
					}
				});
			}

			m_ParticlePreviewEntity = entt::null;
			m_ParticlePreviewSceneId = 0;
		}

		if (!selectedParticleSystem) {
			return;
		}

		bool running = false;
		WithParticleSystem(*renderScene, m_SelectedEntity, [&](auto& ps) { running = ps.IsEmitting() || ps.IsSimulating(); });
		if (!running) {
			if (m_ParticlePreviewEntity == m_SelectedEntity && m_ParticlePreviewSceneId == renderSceneId) {
				m_ParticlePreviewEntity = entt::null;
				m_ParticlePreviewSceneId = 0;
			}
			return;
		}

		m_ParticlePreviewEntity = m_SelectedEntity;
		m_ParticlePreviewSceneId = renderSceneId;

		// Unscaled dt: editor preview ignores TimeScale so designers see
		// the effect at its authored cadence regardless of debug slow-mo.
		const float dt = Time::GetDeltaTimeUnscaled();
		if (renderScene->HasComponent<ParticleSystem2DComponent>(m_SelectedEntity)) {
			renderScene->GetComponent<ParticleSystem2DComponent>(m_SelectedEntity).PreviewUpdate(dt);
			return;
		}
		const auto& registry = renderScene->GetRegistry();
		const glm::mat4 emitterWorld = registry.all_of<Transform3DComponent>(m_SelectedEntity)
			? Transform3DHierarchySystem::ComputeWorldMatrix(registry, m_SelectedEntity) : glm::mat4(1.0f);
		const Application* app = Application::GetInstance();
		renderScene->GetComponent<ParticleSystem3DComponent>(m_SelectedEntity).Simulate(dt,
			emitterWorld,
			app ? app->GetEffectiveGraphicsSettings().ParticleQuality : ParticleQualityLevel::High);
	}

	void ImGuiEditorLayer::DrawParticlePreviewControls(Scene& renderScene, const Vec2& imageTopLeft, const Vec2& viewportSize) {
		if (!HasParticleSystem(renderScene, m_SelectedEntity)) {
			return;
		}
		const ImGuiWindowFlags overlayFlags =
			ImGuiWindowFlags_NoSavedSettings |
			ImGuiWindowFlags_NoScrollbar |
			ImGuiWindowFlags_NoScrollWithMouse |
			ImGuiWindowFlags_NoNav;
		const ImGuiStyle& style = ImGui::GetStyle();
		const float spacing = style.ItemSpacing.x;
		const ImVec2 overlaySize{
			64.0f + 72.0f + 64.0f + spacing * 2.0f + style.WindowPadding.x * 2.0f,
			ImGui::GetFrameHeight() + style.WindowPadding.y * 2.0f
		};
		const ImVec2 overlayPos{
			std::max(imageTopLeft.x + 8.0f, imageTopLeft.x + viewportSize.x - overlaySize.x - 12.0f),
			std::max(imageTopLeft.y + 8.0f, imageTopLeft.y + viewportSize.y - overlaySize.y - 12.0f)
		};
		ImGui::SetCursorScreenPos(overlayPos);
		ImGui::SetNextWindowBgAlpha(0.86f);
		if (ImGui::BeginChild("##ParticleSystemViewportControls", overlaySize, ImGuiChildFlags_Borders, overlayFlags)) {
			WithParticleSystem(renderScene, m_SelectedEntity, [&](auto& particleSystem) {
				const bool isRunning = particleSystem.IsEmitting() || particleSystem.IsSimulating();
				if (ImGui::Button(isRunning ? "Pause" : "Play", ImVec2(64.0f, 0.0f))) {
					if (isRunning) {
						particleSystem.Pause();
					}
					else {
						particleSystem.Play();
					}
					renderScene.MarkDirty();
				}
				ImGui::SameLine();
				if (ImGui::Button("Restart", ImVec2(72.0f, 0.0f))) {
					particleSystem.Restart();
					renderScene.MarkDirty();
				}
				ImGui::SameLine();
				if (ImGui::Button("Stop", ImVec2(64.0f, 0.0f))) {
					particleSystem.StopAndReset();
					renderScene.MarkDirty();
				}
			});
		}
		ImGui::EndChild();
	}

	void ImGuiEditorLayer::DrawEditorToolPill(Scene& scene, const ComponentInfo& tool, const ImVec2& pos) {
		(void)scene;
		BeginViewportPill("##EditorToolPill", pos);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, ImGui::GetStyle().ItemSpacing.y));
		const std::string toggleTooltip = (m_EditorToolEnabled ? "Stop painting " : "Paint ") + tool.displayName
			+ " cells in the Editor View. One stroke is one undo step.";
		if (EditorUI::ToggleButton("Brush##EditorToolToggle", m_EditorToolEnabled, toggleTooltip.c_str())) {
			m_EditorToolEnabled = !m_EditorToolEnabled;
			if (!m_EditorToolEnabled) FinishEditorToolStroke(nullptr);
		}
		if (m_EditorToolEnabled) {
			struct ModeButton { const char* Id; const char* Icon; const char* Tooltip; EditorBrushMode Mode; };
			const ModeButton modes[] = {
				{ "##BrushPaint", "pen", "Paint: click or drag to fill single cells", EditorBrushMode::Paint },
				{ "##BrushErase", "clear", "Erase: click or drag to clear cells", EditorBrushMode::Erase },
				{ "##BrushRect", "bounding_box", "Rectangle: drag a rectangle, filled on release", EditorBrushMode::Rectangle },
			};
			for (const ModeButton& mode : modes) {
				ImGui::SameLine();
				if (EditorUI::IconButton(mode.Id, mode.Icon, mode.Tooltip, m_EditorBrush.Mode == mode.Mode)) {
					m_EditorBrush.Mode = mode.Mode;
				}
			}

			// Same thumbnail picker and asset drag-drop as Inspector texture fields; 0 = the component's fallback.
			ImGui::SameLine(0.0f, ImGui::GetStyle().ItemSpacing.x * 2.0f);
			constexpr const char* k_TextureFieldKey = "##EditorToolBrushTexture";
			bool missing = false;
			std::string secondary;
			const std::string display = m_EditorBrush.Texture == 0 ? std::string("Tileset (fallback)")
				: ReferencePicker::ResolveAssetDisplay(m_EditorBrush.Texture, AssetKind::Texture, missing, &secondary);
			const float fieldWidth = ImGui::GetFontSize() * 9.0f;
			const std::string label = ImGuiUtils::Ellipsize(display, fieldWidth - ImGui::GetStyle().FramePadding.x * 2.0f)
				+ "##BrushTextureField";
			ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_FrameBg));
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered));
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive));
			if (missing) ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Colors::Error());
			if (ImGui::Button(label.c_str(), ImVec2(fieldWidth, 0.0f))) {
				ReferencePicker::OpenForFieldKey(k_TextureFieldKey, "Brush Texture",
					ReferencePicker::CollectAssetsByKind(AssetKind::Texture, false), ReferencePicker::Style::Thumbnails);
			}
			if (missing) ImGui::PopStyleColor();
			ImGui::PopStyleColor(3);
			EditorUI::Tooltip("Texture painted into each cell. Click to pick, drop a texture here, right-click to use the component's Tileset.");
			if (ImGui::BeginDragDropTarget()) {
				if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_BROWSER_ITEM"); payload && payload->Data) {
					const std::string path(static_cast<const char*>(payload->Data));
					const uint64_t guid = AssetRegistry::GetGUID(path);
					if (guid != 0 && AssetRegistry::GetKind(guid) == AssetKind::Texture) m_EditorBrush.Texture = guid;
				}
				ImGui::EndDragDropTarget();
			}
			if (ImGui::BeginPopupContextItem("##BrushTextureContext")) {
				if (ImGui::MenuItem("Use Tileset (fallback)")) m_EditorBrush.Texture = 0;
				ImGui::EndPopup();
			}
			if (auto picked = ReferencePicker::ConsumeSelection(k_TextureFieldKey)) {
				m_EditorBrush.Texture = PropertyValue::FromString(PropertyType::TextureRef, *picked).UIntValue;
			}

			ImGui::SameLine();
			float tint[4] = { m_EditorBrush.Tint.r, m_EditorBrush.Tint.g, m_EditorBrush.Tint.b, m_EditorBrush.Tint.a };
			if (ImGui::ColorEdit4("##BrushTint", tint, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel
				| ImGuiColorEditFlags_AlphaBar | ImGuiColorEditFlags_AlphaPreviewHalf)) {
				m_EditorBrush.Tint = Color{ tint[0], tint[1], tint[2], tint[3] };
			}
			EditorUI::Tooltip("Color painted into each cell");
		}
		ImGui::PopStyleVar();
		m_EditorToolPillHeight = EndViewportPill().y;
	}

	void ImGuiEditorLayer::RenderEditorViewSettingsMenu() {
		if (EditorMenu::Begin(EditorMenu::Icon::Rendering, "Rendering")) {
			RenderEditorViewRenderingMenu();
			ImGui::EndMenu();
		}
		ImGui::Separator();
		DrawEditorViewSettingsMenu();
	}

	void ImGuiEditorLayer::RenderGameViewSettingsMenu() {
		DrawGameViewSettingsMenu();
	}

	void ImGuiEditorLayer::RenderEditorViewRenderingMenu() {
		s_EditorViewOverlayHovered = true; // Camera input must not pass through an open rendering popup.
		auto settings = EditorPreferences::GetViewSettings(m_EditorView3D);
		bool changed = false;
		ImGui::TextDisabled("%s rendering preview", m_EditorView3D ? "3D" : "2D");
		auto toggle = [&](const char* label, const char* icon, bool& value, const char* tooltip, bool enabled = true) {
			ImGui::BeginDisabled(!enabled);
			const float size = std::round(ImGui::GetFontSize() * 1.1f);
			const float height = ImGui::GetFrameHeight();
			const auto texture = EditorIcons::Get(icon, static_cast<int>(std::ceil(size * ImGui::GetIO().DisplayFramebufferScale.x)));
			if (texture) {
				const ImVec2 cursor = ImGui::GetCursorScreenPos();
				const ImVec2 pos(cursor.x, cursor.y + std::floor((height - size) * 0.5f));
				ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(texture), pos,
					ImVec2(pos.x + size, pos.y + size), ImVec2(0, 1), ImVec2(1, 0), ImGui::GetColorU32(ImGuiCol_Text));
			}
			ImGui::Dummy(ImVec2(size, height));
			ImGui::SameLine();
			changed |= ImGuiUtils::Switch(label, &value);
			EditorUI::Tooltip(tooltip);
			ImGui::EndDisabled();
		};
		if (m_EditorView3D) {
			toggle("Lighting", "theme_light", settings.Rendering.Lighting,
				"Off: unlit base colors and textures. Custom mesh shaders are temporarily bypassed so they cannot apply their own lighting.");
			toggle("Shadows", "view_shadows", settings.Rendering.Shadows,
				"Preview directional shadows when enabled by the project and light. Requires Lighting.", settings.Rendering.Lighting);
			toggle("Fog", "mist", settings.Rendering.Fog, "Preview the main camera's distance fog. Does not enable fog on the camera.");
			toggle("Skybox", "view_skybox", settings.Rendering.Skybox, "Show the camera's sky background. Hiding it preserves sky ambient lighting.");
			ImGui::Separator();
		}
		if (EngineModules::IsActive(EngineModule::TwoD)) {
			toggle("2D Scene Effects", "scene_effects", settings.Rendering.SceneEffects,
				"Preview package effects on 2D content, including Funke.Lighting2D lighting and shadows. Separate from camera post-processing.");
		}
		toggle("Custom Material Shaders", "shader_graph", settings.Rendering.CustomShaders,
			"Off: use standard materials for meshes and sprites, and the procedural sky. Camera post-processing has its own toggle.");
		ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
		if (EditorMenu::Begin(EditorMenu::Icon::ShaderCode, "Individual Shaders", settings.Rendering.CustomShaders)) {
			std::map<uint64_t, std::string> shaders;
			auto addMaterial = [&](uint64_t guid) {
				const Material* material = MaterialLibrary::Get(guid);
				if (!material || material->Shader == 0 || shaders.contains(material->Shader)) return;
				const auto path = Path::FromUtf8(CustomShaderLibrary::GetPath(material->Shader));
				shaders.emplace(material->Shader, path.empty() ? std::to_string(material->Shader) : Path::ToUtf8(path.filename()));
			};
			auto collect = [&](Scene& scene) {
				const auto& registry = scene.GetRegistry();
				if (EngineModules::IsActive(EngineModule::TwoD))
					for (auto [entity, sprite] : registry.view<const SpriteRendererComponent>().each()) addMaterial(sprite.Material);
				if (m_EditorView3D) {
					for (auto [entity, mesh] : registry.view<const MeshRendererComponent>().each()) addMaterial(mesh.Material);
					for (auto [entity, mesh] : registry.view<const SkinnedMeshRendererComponent>().each()) addMaterial(mesh.Material);
					const auto camera = Camera3DComponent::FindMain(scene);
					if (camera != entt::null) addMaterial(registry.get<Camera3DComponent>(camera).SkyboxMaterial);
				}
			};
			if (IsInPrefabEditMode() && m_PrefabEditScene) collect(*m_PrefabEditScene);
			else SceneManager::ForeachLoadedScene(collect);
			if (shaders.empty()) ImGui::TextDisabled("No custom material shaders in the current scenes.");
			for (const auto& [guid, name] : shaders) {
				const std::string label = name + "##" + std::to_string(guid);
				const bool enabled = settings.Rendering.AllowsShader(guid);
				if (ImGui::MenuItem(label.c_str(), nullptr, enabled)) {
					if (enabled) settings.Rendering.DisabledShaders.push_back(guid);
					else std::erase(settings.Rendering.DisabledShaders, guid);
					changed = true;
				}
				EditorUI::Tooltip(CustomShaderLibrary::GetPath(guid));
			}
			ImGui::TextDisabled("Shader exclusions last for this editor session.");
			ImGui::EndMenu();
		}
		ImGui::PopItemFlag();
		toggle("Particles", "particle_burst", settings.Rendering.Particles, "Hide particle rendering; simulation and preview playback continue.");
		toggle("User Interface", "ui_layout", settings.ShowUI, "Show screen-space and world-space UI. Selection handles remain available.");
		if (m_EditorView3D) {
			toggle("Screen UI in Play Mode", "ui_layout", settings.ShowScreenUIInPlay,
				"Show game menus and HUD on the 3D Editor View's XY plane during Play. World-space UI stays visible.", settings.ShowUI);
		}
		toggle("Grid and Axes", "grid", settings.ShowGrid, "Show the editing grid and axes. Grid snapping remains independent.");
		bool postProcessing = m_ShowPostProcessing;
		toggle("Post Processing", "post_processing", postProcessing, "Preview camera effects and anti-aliasing; shared with the toolbar toggle.");
		m_ShowPostProcessing = postProcessing;
		ImGui::Separator();
		if (EditorUI::IconMenuItem("##ResetViewRendering", "reset", "Restore rendering defaults for this view mode.",
			settings != EditorViewSettings{} || !m_ShowPostProcessing, "Restore Defaults")) {
			settings = EditorViewSettings{};
			m_ShowPostProcessing = true;
			changed = true;
		}
		ImGui::TextDisabled("Editor View only. Game View and scene assets stay unchanged.");
		if (changed) EditorPreferences::SetViewSettings(m_EditorView3D, settings);
	}

	// Editor View options in the viewport's top-right pill; returns false when nothing was drawn.
	bool ImGuiEditorLayer::RenderEditorViewToolbarOptions() {
		if (!IsToolbarItemVisible(EditorViewToolbarItem::OptionsPill)) return false;
		const ImVec2 pillSpacing(4.0f, ImGui::GetStyle().ItemSpacing.y);
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, pillSpacing);

		// Hidden tools leave no gaps.
		bool anyDrawn = false;
		auto beginElement = [&](EditorViewToolbarItem item) {
			if (!IsToolbarItemVisible(item)) return false;
			if (anyDrawn) ImGui::SameLine();
			anyDrawn = true;
			return true;
		};

		// With only one of the 2D/3D modules active the view mode is fixed (ResolveEditorViewMode).
		if (EngineModules::IsActive(EngineModule::TwoD) && EngineModules::IsActive(EngineModule::ThreeD)
			&& beginElement(EditorViewToolbarItem::ViewMode3D)) {
			if (EditorUI::ToggleButton("3D##EditorViewMode", m_EditorView3D)) {
				SetEditorView3D(!m_EditorView3D);
			}
			EditorUI::Tooltip("3D scene camera: RMB look/orbit + WASD/QE, Shift boost, MMB pan, wheel zoom, F focus. "
				"Configure navigation in Edit > Preferences > Camera. Off: 2D camera.");
		}

		if (beginElement(EditorViewToolbarItem::DrawMode)) {
			const int currentIndex = static_cast<int>(m_EditorViewDrawMode);
			const float iconSize = std::round(ImGui::GetFontSize() * 0.95f);
			constexpr const char* modeIcons[] = { "view_shaded", "view_wireframe", "view_mixed" };
			static_assert(IM_ARRAYSIZE(modeIcons) == IM_ARRAYSIZE(k_EditorViewDrawModeLabels));
			const auto icon = EditorIcons::Get(modeIcons[currentIndex],
				static_cast<int>(iconSize * ImGui::GetIO().DisplayFramebufferScale.x));
			if (icon) {
				const float pad = (ImGui::GetFrameHeight() - iconSize) * 0.5f;
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(icon),
					ImVec2(pos.x, pos.y + pad), ImVec2(pos.x + iconSize, pos.y + pad + iconSize),
					ImVec2(0, 1), ImVec2(1, 0), ImGui::GetColorU32(ImGuiCol_Text));
				ImGui::Dummy(ImVec2(iconSize, ImGui::GetFrameHeight()));
				ImGui::SameLine();
			}
			// Fits the longest label ("Triangle") plus the arrow.
			ImGui::SetNextItemWidth(ImGui::CalcTextSize("Triangle").x + ImGui::GetStyle().FramePadding.x * 2.0f + ImGui::GetFrameHeight());
			if (EditorUI::BeginCombo("##EditorViewDrawMode", k_EditorViewDrawModeLabels[currentIndex])) {
				for (int i = 0; i < IM_ARRAYSIZE(k_EditorViewDrawModeLabels); ++i) {
					const bool selected = (i == currentIndex);
					if (ImGui::Selectable(k_EditorViewDrawModeLabels[i], selected)) {
						m_EditorViewDrawMode = static_cast<EditorViewDrawMode>(i);
					}
					if (selected) {
						ImGui::SetItemDefaultFocus();
					}
				}
				EditorUI::EndCombo();
			}
			EditorUI::Tooltip("Editor View draw mode (Default / Triangle wireframe / Mixed overlay)");
		}

		if (beginElement(EditorViewToolbarItem::Rendering)) {
			const auto& settings = EditorPreferences::GetViewSettings(m_EditorView3D);
			if (EditorUI::IconButton("##EditorRendering", "render_controls", "Editor View rendering settings", settings != EditorViewSettings{}, false, 0.0f, "Rendering"))
				ImGui::OpenPopup("##EditorRenderingPopup");
			ImGui::PopStyleVar();
			if (ImGui::BeginPopup("##EditorRenderingPopup")) {
				RenderEditorViewRenderingMenu();
				ImGui::EndPopup();
			}
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, pillSpacing);
		}

		if (beginElement(EditorViewToolbarItem::Gizmos)) {
			if (EditorUI::ToggleButton("Gizmos##EditorView", m_ShowGizmos)) {
				m_ShowGizmos = !m_ShowGizmos;
			}
			EditorUI::Tooltip("Toggle gizmos in the Editor View");
		}

		if (beginElement(EditorViewToolbarItem::PostProcessing)) {
			if (EditorUI::IconButton("##PostProcessingEditorView", "post_processing",
					m_ShowPostProcessing ? "Post-processing: On" : "Post-processing: Off", m_ShowPostProcessing,
					false, 0.0f, "Post Processing")) {
				m_ShowPostProcessing = !m_ShowPostProcessing;
			}
		}

		// Grid-snapping toggle + grid-size settings popup.
		if (beginElement(EditorViewToolbarItem::GridSnap)) {
			if (EditorUI::IconButton("##GridSnapEditorView", "grid",
					"Toggle grid snapping for entities dragged in the Editor View", EditorPreferences::GetGridSnapEnabled(),
					false, 0.0f, "Snap")) {
				EditorPreferences::SetGridSnapEnabled(!EditorPreferences::GetGridSnapEnabled());
			}

			ImGui::SameLine(0.0f, 2.0f);
			if (ImGui::ArrowButton("##GridSnapSettings", ImGuiDir_Down)) {
				ImGui::OpenPopup("##GridSnapPopup");
			}
			EditorUI::Tooltip("Grid snapping settings");
			// Popup contents keep the default spacing; it must still be begun inside this child (same ID stack as OpenPopup).
			ImGui::PopStyleVar();

			if (ImGui::BeginPopup("##GridSnapPopup")) {
				bool enabled = EditorPreferences::GetGridSnapEnabled();
				if (ImGuiUtils::Switch("Snap to grid", &enabled)) {
					EditorPreferences::SetGridSnapEnabled(enabled);
				}

				bool linked = EditorPreferences::GetGridSnapLinkXY();
				float gridX = EditorPreferences::GetGridSizeX();
				float gridY = EditorPreferences::GetGridSizeY();

				ImGui::TextUnformatted("Grid Size");

				const bool linkToggled = EditorUI::IconButton("##GridSnapLink", "link",
					"Link X and Y so they share one grid size", linked, false, 0.0f, linked ? "Linked" : "Unlinked");
				if (linkToggled) {
					linked = !linked;
					EditorPreferences::SetGridSnapLinkXY(linked);
					if (linked) {
						EditorPreferences::SetGridSizeY(EditorPreferences::GetGridSizeX());
					}
				}

				ImGui::SameLine();
				ImGui::SetNextItemWidth(70.0f);
				if (ImGui::DragFloat("X##GridSizeX", &gridX, 0.05f,
						EditorPreferences::k_MinGridSize, 1000.0f, "%.3f")) {
					EditorPreferences::SetGridSizeX(gridX);
					if (linked) {
						EditorPreferences::SetGridSizeY(gridX);
					}
				}

				ImGui::SameLine();
				ImGui::BeginDisabled(linked);
				ImGui::SetNextItemWidth(70.0f);
				if (ImGui::DragFloat("Y##GridSizeY", &gridY, 0.05f,
						EditorPreferences::k_MinGridSize, 1000.0f, "%.3f")) {
					EditorPreferences::SetGridSizeY(gridY);
				}
				ImGui::EndDisabled();

				ImGui::Separator();

				// Rotation snap: rotate in fixed-degree steps (gizmo Rotate mode).
				bool rotSnap = EditorPreferences::GetRotationSnapEnabled();
				if (ImGui::Checkbox("Snap rotation", &rotSnap)) {
					EditorPreferences::SetRotationSnapEnabled(rotSnap);
				}
				ImGui::SameLine();
				float rotDeg = EditorPreferences::GetRotationSnapDegrees();
				ImGui::SetNextItemWidth(70.0f);
				if (ImGui::DragFloat("##RotationSnap", &rotDeg, 0.5f,
						EditorPreferences::k_MinRotationSnap, 360.0f, "%.1f")) {
					EditorPreferences::SetRotationSnapDegrees(rotDeg);
				}

				// Scale snap: scale in fixed factor steps on X/Y (gizmo Scale mode).
				bool sclSnap = EditorPreferences::GetScaleSnapEnabled();
				if (ImGui::Checkbox("Snap scale", &sclSnap)) {
					EditorPreferences::SetScaleSnapEnabled(sclSnap);
				}
				ImGui::SameLine();
				float sclInc = EditorPreferences::GetScaleSnap();
				ImGui::SetNextItemWidth(70.0f);
				if (ImGui::DragFloat("##ScaleSnap", &sclInc, 0.01f,
						EditorPreferences::k_MinScaleSnap, 100.0f, "%.3f")) {
					EditorPreferences::SetScaleSnap(sclInc);
				}

				ImGui::Separator();

				// UI alignment guides: smart-guide snapping when dragging a UI
				// (RectTransform) element against other UI elements' edges/centers.
				bool alignGuides = EditorPreferences::GetAlignmentGuidesEnabled();
				if (ImGui::Checkbox("UI alignment guides", &alignGuides)) {
					EditorPreferences::SetAlignmentGuidesEnabled(alignGuides);
				}
				EditorUI::Tooltip("Show alignment guides and snap when dragging UI (RectTransform) elements");
				ImGui::SameLine();
				float alignThresh = EditorPreferences::GetAlignmentSnapThreshold();
				ImGui::SetNextItemWidth(70.0f);
				if (ImGui::DragFloat("##AlignSnapThreshold", &alignThresh, 0.5f,
						EditorPreferences::k_MinAlignmentSnapThreshold, 64.0f, "%.0f px")) {
					EditorPreferences::SetAlignmentSnapThreshold(alignThresh);
				}

				ImGui::EndPopup();
			}
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, pillSpacing);
		}

		ImGui::PopStyleVar();
		return anyDrawn;
	}

	void ImGuiEditorLayer::RenderEditorView(Scene& scene) {
		if (m_AssetPreview3D.IsOpen()) {
			m_IsEditorViewHovered = m_IsEditorViewFocused = false;
			m_AssetPreview3D.Render();
			return;
		}
		// NoScrollbar/NoScrollWithMouse: InvisibleButton overlays set off-panel cursor positions that extend CursorMaxPos and trigger a spurious scrollbar.
		// Zero padding: the viewport image fills the panel edge to edge; the toolbars float over it as pills.
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		// Dev tooling: FUNKE_EDITOR_FOCUS_VIEW=editor keeps this tab in front for the first frames (scripts/dev/Run.ps1
		// screenshots); several frames because the startup layout load can still re-select another tab.
		static int s_FocusFramesFromEnvironment = [] {
			const char* value = std::getenv("FUNKE_EDITOR_FOCUS_VIEW");
			return value && std::string_view(value) == "editor" ? 300 : 0;
		}();
		if (s_FocusFramesFromEnvironment > 0) {
			ImGui::SetNextWindowFocus();
			--s_FocusFramesFromEnvironment;
		}
		// Dev tooling: FUNKE_EDITOR_DRAW_MODE=triangle|mixed starts the Editor View in that draw mode (Run.ps1 -DrawMode).
		static bool s_DrawModeFromEnvironmentPending = true;
		if (s_DrawModeFromEnvironmentPending) {
			s_DrawModeFromEnvironmentPending = false;
			if (const char* value = std::getenv("FUNKE_EDITOR_DRAW_MODE")) {
				const std::string_view mode(value);
				if (mode == "triangle") m_EditorViewDrawMode = EditorViewDrawMode::Triangle;
				else if (mode == "mixed") m_EditorViewDrawMode = EditorViewDrawMode::Mixed;
			}
		}
		if (m_FocusEditorViewOnSelection) ImGui::SetNextWindowFocus();
		m_IsEditorViewActive = ImGui::Begin("Editor View", nullptr,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();

		// Last frame's pill hover (same latency as m_IsEditorViewHovered); re-measured when the pills draw.
		const bool overlayHovered = s_EditorViewOverlayHovered;
		s_EditorViewOverlayHovered = false;

		if (!m_IsEditorViewActive) {
			m_IsEditorViewHovered = false;
			m_IsEditorViewFocused = false;
			s_EditorViewPanBlocked = false;
			ImGui::End();
			return;
		}

		// Top-left pill: transform tools.
		auto drawToolsPill = [&](const ImVec2& pos) -> ImVec2 {
			BeginViewportPill("##EditorViewToolsPill", pos);
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2.0f, ImGui::GetStyle().ItemSpacing.y));
			// Selection and transform tools.
			{
				struct GizmoModeButton { const char* Label; const char* Icon; const char* Tooltip; EditorGizmoMode Mode; };
				const GizmoModeButton modeButtons[] = {
					{ "None##GizmoMode",   "pointer",  "Select (no gizmo)",          EditorGizmoMode::None },
					{ "Move##GizmoMode",   "move",     "Move (translate)",  EditorGizmoMode::Translate },
					{ "Rotate##GizmoMode", "rotation", "Rotate",            EditorGizmoMode::Rotate },
					{ "Scale##GizmoMode",  "scale",    "Scale",             EditorGizmoMode::Scale },
					{ "Rect##GizmoMode",   "bounding_box","Resize bounds (width/height) â€” edges resize one axis, corners both", EditorGizmoMode::Bounds },
				};
				bool first = true;
				for (const GizmoModeButton& b : modeButtons) {
					if (!first) {
						ImGui::SameLine();
					}
					first = false;
					const bool active = (m_GizmoMode == b.Mode);
					if (EditorUI::IconButton(b.Label, b.Icon, b.Tooltip, active)) {
						m_GizmoMode = b.Mode;
					}
				}
			}
			ImGui::PopStyleVar();
			DrawEditorViewSettingsPopup();
			return EndViewportPill();
		};

		Scene* renderScene = IsInPrefabEditMode() ? m_PrefabEditScene.get() : &scene;

		const ImVec2 viewportSize = ImGui::GetContentRegionAvail();

		// Top-right pill: view options, right-aligned with last frame's width (0 on the first frame).
		auto drawOptionsPill = [&](const ImVec2& imageTopLeft) {
			const float x = std::max(imageTopLeft.x + k_ViewportPillMargin,
				imageTopLeft.x + viewportSize.x - k_ViewportPillMargin - m_EditorViewOptionsPillWidth);
			BeginViewportPill("##EditorViewOptionsPill", ImVec2(x, imageTopLeft.y + k_ViewportPillMargin));
			RenderEditorViewToolbarOptions();
			DrawEditorViewSettingsPopup();
			m_EditorViewOptionsPillWidth = EndViewportPill().x;
		};

		// Floating toolbars over the image's top corners. Child windows render above this window's draw list,
		// so gizmos/guides/marquee drawn earlier stay underneath them.
		auto drawPills = [&](const ImVec2& imageTopLeft) {
			if (IsToolbarItemVisible(EditorViewToolbarItem::GizmoModes)) {
				drawToolsPill(ImVec2(imageTopLeft.x + k_ViewportPillMargin, imageTopLeft.y + k_ViewportPillMargin));
			}
			if (HasVisibleViewOptions()) {
				drawOptionsPill(imageTopLeft);
			}
		};
		const int fbW = static_cast<int>(viewportSize.x);
		const int fbH = static_cast<int>(viewportSize.y);

		ResolveEditorViewMode();
		if (fbW > 0 && fbH > 0 && std::exchange(m_FocusEditorViewOnSelection, false)) {
			if (m_EditorView3D) m_EditorCamera3DFocusSelectionPending = true;
			else FocusSelectedEntity(*renderScene);
		}
		if (fbW > 0 && fbH > 0 && m_EditorView3D) {
			// Brushes edit 2D cells; the 3D view never routes strokes.
			FinishEditorToolStroke(nullptr);
			m_EditorToolHovering = false;
			const Vec2 topLeft = RenderEditorView3D(*renderScene, Vec2{ viewportSize.x, viewportSize.y }, overlayHovered);
			drawPills(ImVec2(topLeft.x, topLeft.y));
			DrawParticlePreviewControls(*renderScene, topLeft, Vec2{ viewportSize.x, viewportSize.y });
		}
		else if (fbW > 0 && fbH > 0) {

			m_EditorViewFBO.Recreate(fbW, fbH);
			m_EditorCamera.SetViewportSize(fbW, fbH);

			if (m_EditorViewFBO.IsValid()) {

				auto* app = Application::GetInstance();
				if (app) {
					auto& input = app->GetInput();
					float dt = Time::GetDeltaTimeUnscaled();

					// Wheel/middle-press over a pill must not drive the camera; a pan begun in the view may still cross one.
					if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
						s_EditorViewPanBlocked = overlayHovered;
					}
					else if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
						s_EditorViewPanBlocked = false;
					}

					Vec2 mouseDelta = { 0.0f, 0.0f };
					if (m_IsEditorViewHovered && !s_EditorViewPanBlocked && input.GetMouse(MouseButton::Middle)) {
						mouseDelta = input.GetMouseDelta();
					}
					float scroll = (m_IsEditorViewHovered && !overlayHovered) ? input.ScrollValue() : 0.0f;

					// Any user-initiated camera input cancels an in-flight focus
					// lerp; otherwise next frame's UpdateEditorCameraFocus would
					// pull the camera right back to the focus target.
					if (m_EditorCameraFocusActive
						&& (scroll != 0.0f || mouseDelta.x != 0.0f || mouseDelta.y != 0.0f)) {
						m_EditorCameraFocusActive = false;
					}

					m_EditorCamera.Update(dt, m_IsEditorViewHovered, mouseDelta, scroll);
				}

				glm::mat4 vp = m_EditorCamera.GetViewProjectionMatrix();
				AABB viewAABB = m_EditorCamera.GetViewportAABB();
				Gizmo::SetViewportAABBOverride(viewAABB);
				// Faint grid overlay aligned to the snap spacing, shown while snapping is on.
				// Grid overlay also appears while Left Ctrl is held over the view, so the
				// temporary Ctrl-snap has a visible grid to snap to.
				const auto& viewSettings = EditorPreferences::GetViewSettings(false);
				if (viewSettings.ShowGrid && (EditorPreferences::GetGridSnapEnabled()
					|| (ImGui::IsKeyDown(ImGuiKey_LeftCtrl) && m_IsEditorViewHovered))) {
					DrawSnapGrid(viewAABB);
				}
				if (viewSettings.ShowGrid) DrawWorldAxes(viewAABB);
				DrawEditorComponentGizmos(*renderScene, m_ShowGizmos);

				static const Color k_EditorClearColor(0.18f, 0.18f, 0.20f, 1.0f);
				const Color k_PrefabClearColor(k_PrefabEditClearR, k_PrefabEditClearG, k_PrefabEditClearB, 1.0f);
				const Color& clearColor = IsInPrefabEditMode() ? k_PrefabClearColor : k_EditorClearColor;
				// uiInWorldSpace=true: UI joins sprites and gizmos in
				// the editor camera's world space so the user can pan
				// and zoom around the UI like any scene object.
				// RenderSceneIntoFBO scopes the preview overrides and restores the previous renderer state.
				RenderSceneIntoFBO(m_EditorViewFBO, *renderScene, vp, viewAABB,
					true, false, clearColor, IsInPrefabEditMode(), true, m_EditorViewDrawMode,
					m_ShowGizmos ? GizmoLayerMask::All : GizmoLayerMask::EditorOnly, nullptr, &viewSettings);
				Gizmo::ClearViewportAABBOverride();

				ImGui::Image(
					static_cast<ImTextureID>(static_cast<intptr_t>(m_EditorViewFBO.GetColorTextureBackendId())),
					viewportSize);

				ImVec2 imageTopLeft = ImGui::GetItemRectMin();

				// Cache the viewport image rect (screen space) for the undo/redo toast overlay.
				m_EditorViewImageX = imageTopLeft.x;
				m_EditorViewImageY = imageTopLeft.y;
				m_EditorViewImageW = viewportSize.x;
				m_EditorViewImageH = viewportSize.y;

				// Drag-and-drop: drop a texture or prefab from the Asset Browser onto
				// the viewport to spawn it at the cursor. While a payload hovers we
				// draw a crosshaired-ring placement marker (no text) and create the
				// entity at the drop point on release. Disabled in prefab-edit mode
				// (would add a second root to the single-root prefab scene).
				if (renderScene && !IsInPrefabEditMode()) {
					const ImRect dropRect(imageTopLeft,
						ImVec2(imageTopLeft.x + viewportSize.x, imageTopLeft.y + viewportSize.y));
					if (ImGui::BeginDragDropTargetCustom(dropRect, ImGui::GetID("##EditorViewAssetDrop"))) {
						const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_BROWSER_ITEM",
							ImGuiDragDropFlags_AcceptBeforeDelivery | ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
						if (payload && payload->Data) {
							// Only show the marker / spawn for asset types SpawnAssetEntityAt
							// handles (textures + prefabs); other drops (scenes, scripts) pass through.
							const std::string droppedPath(static_cast<const char*>(payload->Data));
							const size_t dot = droppedPath.find_last_of('.');
							std::string ext = (dot == std::string::npos) ? std::string() : droppedPath.substr(dot);
							std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
							const bool spawnable = (ext == ".prefab" || ext == ".png" || ext == ".jpg"
								|| ext == ".jpeg" || ext == ".bmp" || ext == ".tga");

							if (spawnable) {
								const ImVec2 mp = ImGui::GetMousePos();
								ImDrawList* dl = ImGui::GetWindowDrawList();
								constexpr float kRing = 12.0f;
								constexpr float kTick = 6.0f;
								const ImU32 cBright = IM_COL32(120, 230, 140, 240);
								const ImU32 cDark = IM_COL32(0, 0, 0, 150);
								auto drawMarker = [&](ImU32 col, float th) {
									dl->AddCircle(mp, kRing, col, 32, th);
									dl->AddLine(ImVec2(mp.x - kRing - kTick, mp.y), ImVec2(mp.x - kRing, mp.y), col, th);
									dl->AddLine(ImVec2(mp.x + kRing, mp.y), ImVec2(mp.x + kRing + kTick, mp.y), col, th);
									dl->AddLine(ImVec2(mp.x, mp.y - kRing - kTick), ImVec2(mp.x, mp.y - kRing), col, th);
									dl->AddLine(ImVec2(mp.x, mp.y + kRing), ImVec2(mp.x, mp.y + kRing + kTick), col, th);
								};
								drawMarker(cDark, 4.0f);    // dark halo for contrast on any background
								drawMarker(cBright, 2.0f);
								dl->AddCircleFilled(mp, 2.5f, cBright);

								if (payload->IsDelivery()) {
									const AABB dropCamAABB = m_EditorCamera.GetViewportAABB();
									const float u = (mp.x - imageTopLeft.x) / std::max(1.0f, viewportSize.x);
									const float v = (mp.y - imageTopLeft.y) / std::max(1.0f, viewportSize.y);
									const Vec2 dropWorld{
										dropCamAABB.Min.x + u * (dropCamAABB.Max.x - dropCamAABB.Min.x),
										dropCamAABB.Max.y - v * (dropCamAABB.Max.y - dropCamAABB.Min.y)
									};
									SpawnAssetEntityAt(*renderScene, droppedPath, dropWorld);
								}
							}
						}
						ImGui::EndDragDropTarget();
					}
				}

				drawPills(imageTopLeft);
				if (const ComponentInfo* tool = GetActiveEditorTool(*renderScene)) {
					DrawEditorToolPill(*renderScene, *tool, ImVec2(imageTopLeft.x + k_ViewportPillMargin,
						imageTopLeft.y + viewportSize.y - k_ViewportPillMargin - m_EditorToolPillHeight));
				}

				DrawParticlePreviewControls(*renderScene, Vec2{ imageTopLeft.x, imageTopLeft.y }, Vec2{ viewportSize.x, viewportSize.y });


				if (m_ShowGizmos) {
				const float iconSize = 24.0f;
				const float halfIcon = iconSize * 0.5f;
				auto camView = renderScene->GetRegistry().view<Camera2DComponent, Transform2DComponent>();
				for (auto [ent, cam, transform] : camView.each()) {
					glm::vec4 worldPos(transform.Position.x, transform.Position.y, 0.0f, 1.0f);
					glm::vec4 clipPos = vp * worldPos;
					if (clipPos.w == 0.0f) continue;

					float ndcX = clipPos.x / clipPos.w;
					float ndcY = clipPos.y / clipPos.w;
					float screenX = (ndcX * 0.5f + 0.5f) * viewportSize.x;
					float screenY = (1.0f - (ndcY * 0.5f + 0.5f)) * viewportSize.y;

					if (screenX < -halfIcon || screenX > viewportSize.x + halfIcon ||
						screenY < -halfIcon || screenY > viewportSize.y + halfIcon) {
						continue;
					}

					uint64_t camIcon = EditorIcons::Get("camera", 24);
					if (!camIcon) {
						continue;
					}

					ImVec2 iconPos(imageTopLeft.x + screenX - halfIcon, imageTopLeft.y + screenY - halfIcon);
					ImGui::GetWindowDrawList()->AddImage(
						static_cast<ImTextureID>(static_cast<intptr_t>(camIcon)),
						iconPos,
						ImVec2(iconPos.x + iconSize, iconPos.y + iconSize),
						ImVec2(0, 1), ImVec2(1, 0));
				}
				}

				if (m_SelectedEntity != entt::null
					&& m_ShowGizmos
					&& renderScene->IsValid(m_SelectedEntity)
					&& renderScene->HasComponent<TextRendererComponent>(m_SelectedEntity)
					&& renderScene->HasComponent<RectTransform2DComponent>(m_SelectedEntity))
				{
					auto& text = renderScene->GetComponent<TextRendererComponent>(m_SelectedEntity);
					auto& rect = renderScene->GetComponent<RectTransform2DComponent>(m_SelectedEntity);

					const float worldScale = GuiRenderer::ComputeWorldUIPixelScale();
					const Vec2 bl = rect.GetBottomLeft();
					const Vec2 tr = rect.GetTopRight();
					const Vec2 pivot = rect.ResolvedValid ? rect.ResolvedPivot
						: Vec2{ (bl.x + tr.x) * 0.5f, (bl.y + tr.y) * 0.5f };
					const float marginScale = worldScale * std::max(0.01f, std::abs(rect.Scale.x));

					// Inner-rect midpoints in world space (matches the
					// gizmo block in DrawEditorComponentGizmos so the
					// invisible buttons sit exactly on the painted squares).
					const float innerLx = bl.x * worldScale + text.Margin.x * marginScale;
					const float innerRx = tr.x * worldScale - text.Margin.z * marginScale;
					const float innerBy = bl.y * worldScale + text.Margin.w * marginScale;
					const float innerTy = tr.y * worldScale - text.Margin.y * marginScale;
					const float midLx = innerLx, midLy = (innerBy + innerTy) * 0.5f;
					const float midRx = innerRx, midRy = (innerBy + innerTy) * 0.5f;
					const float midBx = (innerLx + innerRx) * 0.5f, midBy = innerBy;
					const float midTx = (innerLx + innerRx) * 0.5f, midTy = innerTy;

					Vec2 handles[4] = {
						Vec2{ midLx, midLy }, // 0 = Left
						Vec2{ midRx, midRy }, // 1 = Right
						Vec2{ midBx, midBy }, // 2 = Bottom
						Vec2{ midTx, midTy }, // 3 = Top
					};
					if (rect.Rotation != 0.0f) {
						const Vec2 worldPivot{ pivot.x * worldScale, pivot.y * worldScale };
						for (int i = 0; i < 4; ++i) {
							handles[i] = worldPivot + Vector::Rotated(handles[i] - worldPivot, rect.Rotation);
						}
					}

					// Worldâ†’screen for each handle (same projection used
					// by the camera-icon overlay above).
					auto worldToScreen = [&](const Vec2& w, ImVec2& outScreen) -> bool {
						glm::vec4 wp(w.x, w.y, 0.0f, 1.0f);
						glm::vec4 cp = vp * wp;
						if (cp.w == 0.0f) return false;
						const float ndcX = cp.x / cp.w;
						const float ndcY = cp.y / cp.w;
						outScreen.x = (ndcX * 0.5f + 0.5f) * viewportSize.x;
						outScreen.y = (1.0f - (ndcY * 0.5f + 0.5f)) * viewportSize.y;
						return true;
					};

					// World units per screen pixel â€” needed to convert the
					// drag delta back into the rect's local pixel-domain
					// margin units.
					const AABB camAABB = m_EditorCamera.GetViewportAABB();
					const float worldPerScreenPxX = camAABB.Scale().x / std::max(1.0f, viewportSize.x);
					const float worldPerScreenPxY = camAABB.Scale().y / std::max(1.0f, viewportSize.y);

					constexpr const char* kButtonIds[4] = {
						"##TextMarginL", "##TextMarginR",
						"##TextMarginB", "##TextMarginT",
					};
					constexpr float kHandleSizePx = 12.0f;
					const float kHalf = kHandleSizePx * 0.5f;

					// Do NOT restore cursor after this loop: restoring with SetCursorScreenPos re-sets IsSetPos, causing ImGui::End to assert (cursor.y > max.y).

					for (int i = 0; i < 4; ++i) {
						ImVec2 screen;
						if (!worldToScreen(handles[i], screen)) continue;

						const ImVec2 btnTL(imageTopLeft.x + screen.x - kHalf,
							imageTopLeft.y + screen.y - kHalf);
						ImGui::SetCursorScreenPos(btnTL);
						ImGui::InvisibleButton(kButtonIds[i], ImVec2(kHandleSizePx, kHandleSizePx));

						if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
							// Cursor hint matching the axis being dragged.
							ImGui::SetMouseCursor(
								(i < 2) ? ImGuiMouseCursor_ResizeEW
										: ImGuiMouseCursor_ResizeNS);
						}
						if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
							const ImVec2 mouseDelta = ImGui::GetIO().MouseDelta;
							const float worldDx = mouseDelta.x * worldPerScreenPxX;
							const float worldDy = -mouseDelta.y * worldPerScreenPxY;
							// World-to-rect-pixel: divide by marginScale.
							const float pixDx = (marginScale > 0.0f) ? worldDx / marginScale : 0.0f;
							const float pixDy = (marginScale > 0.0f) ? worldDy / marginScale : 0.0f;
							switch (i) {
							case 0: text.Margin.x += pixDx; break; // Left   â†’ drag right grows left margin
							case 1: text.Margin.z -= pixDx; break; // Right  â†’ drag right SHRINKS right margin
							case 2: text.Margin.w += pixDy; break; // Bottom â†’ drag up grows bottom margin
							case 3: text.Margin.y -= pixDy; break; // Top    â†’ drag up SHRINKS top margin
							}
							if (renderScene) renderScene->MarkDirty();
						}
					}
					// (No cursor restore â€” see comment above the loop.)
				}

				// An enabled brush owns left-mouse input: no transform gizmo, no click/box selection.
				const bool brushActive = UpdateEditorTool(*renderScene, Vec2{ imageTopLeft.x, imageTopLeft.y },
					Vec2{ viewportSize.x, viewportSize.y }, overlayHovered);
				const bool gizmoActive = brushActive || DrawTransform2DGizmos(*renderScene, vp,
					Vec2{ imageTopLeft.x, imageTopLeft.y }, Vec2{ viewportSize.x, viewportSize.y });

				// Selection: a left-drag draws a marquee that box-selects every entity it
				// touches; a plain click (press + release without dragging) selects the
				// entity under the cursor, as before.
				const AABB selectCamAABB = m_EditorCamera.GetViewportAABB();
				auto screenToWorld = [&](float sx, float sy) -> Vec2 {
					const float u = (sx - imageTopLeft.x) / std::max(1.0f, viewportSize.x);
					const float v = (sy - imageTopLeft.y) / std::max(1.0f, viewportSize.y);
					return Vec2{
						selectCamAABB.Min.x + u * (selectCamAABB.Max.x - selectCamAABB.Min.x),
						selectCamAABB.Max.y - v * (selectCamAABB.Max.y - selectCamAABB.Min.y)
					};
				};

				// Begin on left-press inside the viewport image (not on a gizmo handle or
				// other active item). The actual selection is deferred to release.
				if (!gizmoActive
					&& ImGui::IsMouseClicked(ImGuiMouseButton_Left)
					&& ImGui::IsWindowHovered()
					&& !ImGui::IsAnyItemActive())
				{
					const ImVec2 mp = ImGui::GetMousePos();
					const float lx = mp.x - imageTopLeft.x;
					const float ly = mp.y - imageTopLeft.y;
					if (lx >= 0.0f && lx < viewportSize.x && ly >= 0.0f && ly < viewportSize.y) {
						m_BoxSelectPending = true;
						m_BoxSelectActive = false;
						m_BoxSelectStartScreen = Vec2{ mp.x, mp.y };
					}
				}

				// Promote to a box-select once the press drags past a small threshold.
				if (m_BoxSelectPending && !m_BoxSelectActive
					&& ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
					m_BoxSelectActive = true;
				}

				// Draw the marquee on top of the viewport image while dragging.
				if (m_BoxSelectActive) {
					const ImVec2 cur = ImGui::GetMousePos();
					const ImVec2 rMin{ std::min(m_BoxSelectStartScreen.x, cur.x), std::min(m_BoxSelectStartScreen.y, cur.y) };
					const ImVec2 rMax{ std::max(m_BoxSelectStartScreen.x, cur.x), std::max(m_BoxSelectStartScreen.y, cur.y) };
					EditorUI::DrawSelectionRect(ImGui::GetWindowDrawList(), rMin, rMax);
				}

				// Resolve on release: box-select if dragged, else single-click select.
				if (m_BoxSelectPending && ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
					const bool hasModifier = ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift;

					if (m_BoxSelectActive) {
						const ImVec2 cur = ImGui::GetMousePos();
						const Vec2 w0 = screenToWorld(m_BoxSelectStartScreen.x, m_BoxSelectStartScreen.y);
						const Vec2 w1 = screenToWorld(cur.x, cur.y);
						const AABB worldRect{
							Vec2{ std::min(w0.x, w1.x), std::min(w0.y, w1.y) },
							Vec2{ std::max(w0.x, w1.x), std::max(w0.y, w1.y) }
						};
						// Bounds reads need current transforms + UI layout.
						TransformHierarchySystem::Propagate(*renderScene);
						ComputeUILayout(*renderScene);
						std::vector<EntityHandle> inBox;
						EntityPicker::PickEntitiesInRect(*renderScene, worldRect, inBox);
					EditorVisibility::EraseHidden(renderScene->GetRegistry(), inBox);
						SelectEntitiesInBox(inBox, hasModifier);
					}
					else {
						const ImVec2 mp = ImGui::GetMousePos();
						const float lx = mp.x - imageTopLeft.x;
						const float ly = mp.y - imageTopLeft.y;
						if (lx >= 0.0f && lx < viewportSize.x && ly >= 0.0f && ly < viewportSize.y) {
							const Vec2 worldPoint = screenToWorld(mp.x, mp.y);
							// Pixel-precise hit testing reads current transforms + UI layout.
							TransformHierarchySystem::Propagate(*renderScene);
							ComputeUILayout(*renderScene);
							std::vector<EntityHandle> stack;
							EntityPicker::PickEntitiesAtPoint(*renderScene, worldPoint, stack, /*pixelPrecise*/ true);
						EditorVisibility::EraseHidden(renderScene->GetRegistry(), stack);

							if (stack.empty()) {
								if (!hasModifier) ClearEntitySelection();
								m_PickCycleStack.clear();
							}
							else if (hasModifier) {
								// Ctrl/Shift-click toggles the topmost entity; no cycling.
								ToggleEntitySelection(stack.front(), -1);
								m_PickCycleStack.clear();
							}
							else {
								// Plain click selects the topmost entity. A repeat click at
								// the same spot over the same overlap set advances to the
								// entity beneath the current one (wrapping), so stacked
								// entities are all reachable.
								EntityHandle pick = stack.front();
								const float dx = mp.x - m_PickCycleScreenPos.x;
								const float dy = mp.y - m_PickCycleScreenPos.y;
								constexpr float k_PickCycleTolPx = 3.0f;
								const bool sameSpot = (dx * dx + dy * dy) <= (k_PickCycleTolPx * k_PickCycleTolPx);
								if (sameSpot && stack == m_PickCycleStack) {
									auto it = std::find(stack.begin(), stack.end(), m_SelectedEntity);
									if (it != stack.end()) {
										const size_t next = (static_cast<size_t>(it - stack.begin()) + 1) % stack.size();
										pick = stack[next];
									}
								}
								SetSingleEntitySelection(pick, -1);
								m_PickCycleScreenPos = Vec2{ mp.x, mp.y };
								m_PickCycleStack = std::move(stack);
							}
						}
					}

					m_BoxSelectPending = false;
					m_BoxSelectActive = false;
				}

				// Safety: drop a stale drag if the release was missed (e.g. panel lost focus).
				if (m_BoxSelectPending && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
					m_BoxSelectPending = false;
					m_BoxSelectActive = false;
				}
			}
		}
		else {
			ImGui::TextDisabled("Editor View has no drawable area");
		}

		m_IsEditorViewHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
		m_IsEditorViewFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

		DrawUndoToast();
		ImGui::End();
	}

	void ImGuiEditorLayer::RenderGameView(Scene& scene) {
		// Play starts focused on the game, as in Unity, so its input and cursor lock apply without an extra click.
		if (std::exchange(m_FocusGameViewOnPlay, false)) ImGui::SetNextWindowFocus();
		// Dev tooling: FUNKE_EDITOR_FOCUS_VIEW=game, the Game View counterpart of =editor (Run.ps1 -GameView).
		static int s_FocusFramesFromEnvironment = [] {
			const char* value = std::getenv("FUNKE_EDITOR_FOCUS_VIEW");
			return value && std::string_view(value) == "game" ? 300 : 0;
		}();
		if (s_FocusFramesFromEnvironment > 0) {
			ImGui::SetNextWindowFocus();
			--s_FocusFramesFromEnvironment;
		}
		m_IsGameViewActive = ImGui::Begin("Game View", nullptr, ImGuiWindowFlags_NoNavInputs);
		EditorKeyboard::ReserveGameNavigation();

		if (Application::GetIsPlaying() || !m_IsGameViewActive || !m_WidgetEdit.Enabled) m_WidgetEdit.Dragging = false;
		if (!m_IsGameViewActive) {
			// A hidden tab keeps its dock size; the Editor Bridge sizes the unseen game from it.
			m_HiddenGameViewSize = Vec2{ ImGui::GetWindowSize().x, ImGui::GetWindowSize().y };
			ImGui::End();
			m_IsGameViewFocused = false;
			m_IsGameViewHovered = false;
			ApplicationEditorAccess::SetGameInputEnabled(false);
			return;
		}

		m_GameViewAspectPresetIndex = std::clamp(m_GameViewAspectPresetIndex, k_GameViewProjectAspectIndex, static_cast<int>(k_AspectRatioPresets.size()) - 1);
		if (!m_GameViewAspectLoaded) {
			if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
				if (project->GameViewAspect == k_GameViewProjectAspectLabel) {
					m_GameViewAspectPresetIndex = k_GameViewProjectAspectIndex;
				}
				for (int i = 0; i < static_cast<int>(k_AspectRatioPresets.size()); ++i) {
					if (project->GameViewAspect == k_AspectRatioPresets[i].Label) {
						m_GameViewAspectPresetIndex = i;
						break;
					}
				}
			}
			m_GameViewAspectLoaded = true;
		}
		if (!m_GameViewVsyncLoaded) {
			if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
				m_GameViewVsync = project->GameViewVsync;
			}
			m_GameViewVsyncLoaded = true;
		}

		// The visibility menu lives in Edit â€º View (and the toolbar's right-click), so an all-hidden toolbar is skipped.
		const bool anyGameViewItem = EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::Aspect)
			|| EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::VSync)
			|| EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::Stats)
			|| EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::Logs);
		if (EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::Toolbar) && anyGameViewItem) {
			EditorUI::BeginToolbar("##GameViewToolbar");
			EditorKeyboard::ReserveGameNavigation();
			// Separators only between elements that are drawn, so hidden ones leave no gaps.
			bool anyDrawn = false;
			auto beginElement = [&](GameViewToolbarItem item, bool separator) {
				if (!EditorPreferences::IsGameViewToolbarItemVisible(item)) return false;
				if (anyDrawn) {
					if (separator) EditorUI::ToolbarSeparator();
					else ImGui::SameLine();
				}
				anyDrawn = true;
				return true;
			};
			if (beginElement(GameViewToolbarItem::Aspect, false)) {
				ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8.0f);
				std::string projectAspectLabel = "Project (Free Aspect)";
				if (const FunkeProject* project = ProjectManager::GetCurrentProject();
					project && AspectRatioFromLabel(project->BuildAspect) > 0.0f) {
					projectAspectLabel = "Project (" + project->BuildAspect + ")";
				}
				const char* currentAspectLabel = m_GameViewAspectPresetIndex == k_GameViewProjectAspectIndex
					? projectAspectLabel.c_str()
					: k_AspectRatioPresets[m_GameViewAspectPresetIndex].Label;
				if (EditorUI::BeginCombo("##GameViewAspect", currentAspectLabel)) {
					for (int i = k_GameViewProjectAspectIndex; i < static_cast<int>(k_AspectRatioPresets.size()); ++i) {
						const bool isProject = i == k_GameViewProjectAspectIndex;
						const bool selected = (i == m_GameViewAspectPresetIndex);
						if (ImGui::Selectable(isProject ? projectAspectLabel.c_str() : k_AspectRatioPresets[i].Label, selected)) {
							m_GameViewAspectPresetIndex = i;
							if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
								project->GameViewAspect = isProject ? k_GameViewProjectAspectLabel : k_AspectRatioPresets[i].Label;
								project->Save();
							}
						}
						if (isProject) {
							EditorUI::Tooltip("Use the project's Aspect Ratio (Project Settings > Build), as the shipped game shows it");
						}
						if (selected) {
							ImGui::SetItemDefaultFocus();
						}
					}
					EditorUI::EndCombo();
				}
			}
			if (beginElement(GameViewToolbarItem::VSync, false)) {
				if (ImGuiUtils::Switch("VSync##GameView", &m_GameViewVsync)) {
					m_GameViewHasRendered = false;
					if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
						project->GameViewVsync = m_GameViewVsync;
						project->Save();
					}
				}
			}
			if (beginElement(GameViewToolbarItem::Stats, true)) {
				if (EditorUI::ToggleButton("Stats##GameView", m_ShowGameViewStats)) {
					m_ShowGameViewStats = !m_ShowGameViewStats;
				}
			}
			if (beginElement(GameViewToolbarItem::Logs, !EditorPreferences::IsGameViewToolbarItemVisible(GameViewToolbarItem::Stats))) {
				// The log overlay stacks below the stats overlay when both are visible.
				if (EditorUI::ToggleButton("Logs##GameView", m_ShowGameViewLogs)) {
					m_ShowGameViewLogs = !m_ShowGameViewLogs;
				}
			}
			const auto overlays = ScreenOverlay::All(scene);
			if (!Application::GetIsPlaying() && std::any_of(overlays.begin(), overlays.end(),
				[](auto* overlay) { return overlay->DesignOwner() != entt::null; })) {
				if (anyDrawn) ImGui::SameLine();
				if (EditorUI::ToggleButton("Edit UI##GameView", m_WidgetEdit.Enabled)) m_WidgetEdit.Enabled = !m_WidgetEdit.Enabled;
				EditorUI::Tooltip("Select and drag widgets. Resize from the bottom right. Double-click to edit text.");
			}
			if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
				ImGui::OpenPopup(k_GameViewSettingsPopup);
			}
			if (ImGui::BeginPopup(k_GameViewSettingsPopup)) {
				DrawGameViewSettingsMenu();
				ImGui::EndPopup();
			}
			EditorUI::EndToolbar();
		}

		const ImVec2 viewportSize = ImGui::GetContentRegionAvail();
		// The Editor Bridge's fixed surface (`funke editor play --size WxH`) wins over the aspect preset.
		const bool bridgeSurface = m_BridgeSurfaceWidth > 0 && m_BridgeSurfaceHeight > 0;
		const float targetAspect = bridgeSurface
			? static_cast<float>(m_BridgeSurfaceWidth) / static_cast<float>(m_BridgeSurfaceHeight)
			: GetGameViewAspect();

		ImVec2 renderSize = viewportSize;
		if (targetAspect > 0.0f && viewportSize.x > 0.0f && viewportSize.y > 0.0f) {
			const float availableAspect = viewportSize.x / viewportSize.y;
			if (availableAspect > targetAspect) {
				renderSize.x = viewportSize.y * targetAspect;
			}
			else {
				renderSize.y = viewportSize.x / targetAspect;
			}
		}

		const int fbW = bridgeSurface ? m_BridgeSurfaceWidth : std::max(1, static_cast<int>(std::round(renderSize.x)));
		const int fbH = bridgeSurface ? m_BridgeSurfaceHeight : std::max(1, static_cast<int>(std::round(renderSize.y)));

		// After Escape the Game View stays focused, so a click into the game is what takes the mouse back.
		auto trackCanvasClick = [this]() {
			if (ImGui::IsItemHovered() && (ImGui::IsMouseClicked(ImGuiMouseButton_Left)
				|| ImGui::IsMouseClicked(ImGuiMouseButton_Right) || ImGui::IsMouseClicked(ImGuiMouseButton_Middle)))
				m_GameViewCanvasClicked = true;
		};

		if (viewportSize.x > 0.0f && viewportSize.y > 0.0f) {
			Camera2DComponent* gameCam = Camera2DComponent::GetMain();
			const bool hasCamera2D = gameCam && gameCam->IsValid();
			// A Camera3D renders the scene; a Camera2D alongside it only drives the 2D overlay.
			const EntityHandle camera3DEntity = Camera3DComponent::FindMain(scene);
			const bool hasCamera3D = camera3DEntity != entt::null
				&& Application::GetInstance() && Application::GetInstance()->GetRenderer3D();
			if (hasCamera2D || hasCamera3D || !m_GameViewFBO.IsValid()) {
				m_GameViewFBO.Recreate(fbW, fbH);
			}

			auto drawNoCameraFallback = [&]() {
				const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
				const ImVec2 canvasMax(canvasMin.x + viewportSize.x, canvasMin.y + viewportSize.y);
				const ImVec2 imageMin(
					canvasMin.x + (viewportSize.x - renderSize.x) * 0.5f,
					canvasMin.y + (viewportSize.y - renderSize.y) * 0.5f);
				const ImVec2 imageMax(imageMin.x + renderSize.x, imageMin.y + renderSize.y);

				ImGui::InvisibleButton("##GameViewCanvas", viewportSize);
				trackCanvasClick();
				ImDrawList* drawList = ImGui::GetWindowDrawList();
				drawList->AddRectFilled(canvasMin, canvasMax, IM_COL32(0, 0, 0, 255));
				if (m_GameViewHasRendered && m_GameViewFBO.IsValid()) {
					drawList->AddImage(
						static_cast<ImTextureID>(static_cast<intptr_t>(m_GameViewFBO.GetColorTextureBackendId())),
						imageMin,
						imageMax);
				}
				drawList->AddRect(imageMin, imageMax, IM_COL32(255, 255, 255, 40));

				const char* message = "no main camera in scene";
				const ImVec2 textSize = ImGui::CalcTextSize(message);
				drawList->AddText(
					ImVec2(imageMin.x + (renderSize.x - textSize.x) * 0.5f,
						imageMin.y + (renderSize.y - textSize.y) * 0.5f),
					ImGui::GetColorU32(ImGuiCol_TextDisabled),
					message);

				float statsRenderedHeight = 0.0f;
				if (m_ShowGameViewStats) {
					// Nothing renders without a camera.
					const RenderGeometryStats nothingDrawn{};
					m_GameViewStatsOverlay.RefreshIfDue(fbW, fbH, &nothingDrawn);
					statsRenderedHeight = m_GameViewStatsOverlay.RenderInRect(imageMin, imageMax);
				}
				if (m_ShowGameViewLogs) {
					if (!m_GameViewLogOverlay) {
						m_GameViewLogOverlay = std::make_unique<Funke::Diagnostics::LogOverlay>();
					}
					const float logYOffset = statsRenderedHeight > 0.0f
						? statsRenderedHeight + 8.0f
						: 0.0f;
					m_GameViewLogOverlay->RenderInRect(imageMin, imageMax, logYOffset);
				}
			};

			if (m_GameViewFBO.IsValid() && (hasCamera2D || hasCamera3D)) {
				Viewport* savedViewport = hasCamera2D ? gameCam->GetViewport() : nullptr;
				if (hasCamera2D && !savedViewport) {
					drawNoCameraFallback();
					m_IsGameViewHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
					m_IsGameViewFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
					ApplicationEditorAccess::SetGameInputEnabled(m_IsGameViewFocused);
					ImGui::End();
					return;
				}
				const int savedW = savedViewport ? savedViewport->GetWidth() : 0;
				const int savedH = savedViewport ? savedViewport->GetHeight() : 0;

				// RAII guard: if RenderSceneIntoFBO throws, the camera viewport
				// is still restored before the exception unwinds out of ImGui::End.
				struct ViewportRestoreGuard {
					Viewport* vp;
					int w;
					int h;
					Camera2DComponent* cam;
					~ViewportRestoreGuard() {
						if (!vp) return;
						vp->SetSize(w, h);
						cam->UpdateViewport();
					}
				} guard{ savedViewport, savedW, savedH, gameCam };

				std::optional<Camera3DView> gameView3D;
				if (hasCamera3D) {
					const auto& registry = scene.GetRegistry();
					gameView3D = Renderer3D::MakePreciseView(Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, camera3DEntity),
						registry.get<Camera3DComponent>(camera3DEntity), static_cast<float>(fbW) / static_cast<float>(fbH));
					gameView3D->LodViewId = scene.GetEntityPersistentID(camera3DEntity);
				}

				if (hasCamera2D) {
					savedViewport->SetSize(fbW, fbH);
					gameCam->UpdateViewport();
				}
				const GameView2DLayer layer2D = ResolveGameView2DLayer(hasCamera2D ? gameCam : nullptr, gameView3D ? &*gameView3D : nullptr);
				const glm::mat4& vp = layer2D.ViewProjection;
				const AABB& viewAABB = layer2D.ViewAABB;
				const Color gameClearColor = gameView3D
					? scene.GetRegistry().get<Camera3DComponent>(camera3DEntity).ClearColor
					: gameCam->GetClearColor();
				const auto now = std::chrono::steady_clock::now();
				float targetFps = 0.0f;
				const bool appVsyncEnabled = Window::IsVsync();
				if (m_GameViewVsync && appVsyncEnabled) {
					if (auto* window = Application::GetWindow()) {
						const std::optional<DisplayMode> displayMode = window->GetDisplayMode();
						targetFps = displayMode && displayMode->RefreshRate > 0.0f ? displayMode->RefreshRate : 60.0f;
					}
					else {
						targetFps = 60.0f;
					}
				}
				else {
					targetFps = std::max(Application::GetTargetFramerate(), 0.0f);
				}

				bool renderFrame = !m_GameViewHasRendered
					|| m_LastGameViewFbW != fbW
					|| m_LastGameViewFbH != fbH;
				if (!renderFrame && targetFps > 0.0f) {
					const auto frameDuration = std::chrono::duration<double>(1.0 / static_cast<double>(targetFps));
					renderFrame = now - m_LastGameViewRenderTime >= frameDuration;
				}
				else if (targetFps <= 0.0f) {
					renderFrame = true;
				}

				const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
				const ImVec2 canvasMax(canvasMin.x + viewportSize.x, canvasMin.y + viewportSize.y);
				const ImVec2 imageMin(
					canvasMin.x + (viewportSize.x - renderSize.x) * 0.5f,
					canvasMin.y + (viewportSize.y - renderSize.y) * 0.5f);
				const ImVec2 imageMax(imageMin.x + renderSize.x, imageMin.y + renderSize.y);

				// MUST precede RenderSceneIntoFBO: UIRegion pins layout/event coords to the panel rect; subtract mainViewportPos to convert ImGui desktop coords to window-client space (avoids Y-drift when window is not at desktop Y=0).
				const ImVec2 mainViewportPos = ImGui::GetMainViewport()->Pos;
				if (bridgeSurface) {
					// The image is scaled to fit the panel; the region maps window pixels onto the fixed surface.
					const Vec2 scale{ static_cast<float>(fbW) / std::max(renderSize.x, 1.0f), static_cast<float>(fbH) / std::max(renderSize.y, 1.0f) };
					Window::SetUIRegion(
						static_cast<int>(std::round((imageMin.x - mainViewportPos.x) * scale.x)),
						static_cast<int>(std::round((imageMin.y - mainViewportPos.y) * scale.y)),
						fbW, fbH, scale);
				}
				else {
					Window::SetUIRegion(
						static_cast<int>(imageMin.x - mainViewportPos.x),
						static_cast<int>(imageMin.y - mainViewportPos.y),
						static_cast<int>(renderSize.x),
						static_cast<int>(renderSize.y));
				}

				if (renderFrame) {
					const RenderGeometryStats geometryBefore = CaptureRenderGeometryTotals();
					RenderSceneIntoFBO(m_GameViewFBO, scene, vp, viewAABB, true, true, gameClearColor,
						false, false, EditorViewDrawMode::Default, GizmoLayerMask::All, gameView3D ? &*gameView3D : nullptr);
					m_GameViewGeometry = CaptureRenderGeometryTotals() - geometryBefore;
					m_LastGameViewRenderTime = now;
					m_LastGameViewFbW = fbW;
					m_LastGameViewFbH = fbH;
					m_GameViewHasRendered = true;
				}

				// guard's destructor restores the viewport â€” explicit restore here
				// is no longer needed and would be a redundant double-set.

				ImGui::InvisibleButton("##GameViewCanvas", viewportSize);
				trackCanvasClick();
				ImDrawList* drawList = ImGui::GetWindowDrawList();
				drawList->AddRectFilled(canvasMin, canvasMax, IM_COL32(0, 0, 0, 255));

				// FBO sampling uses default UVs â€” see RenderEditorView for
				// the rationale. Game View shares the same convention.
				drawList->AddImage(
					static_cast<ImTextureID>(static_cast<intptr_t>(m_GameViewFBO.GetColorTextureBackendId())),
					imageMin,
					imageMax);
				drawList->AddRect(imageMin, imageMax, IM_COL32(255, 255, 255, 40));

				if (m_WidgetEdit.Enabled && !Application::GetIsPlaying()) {
					GameViewWidgetEditor::Draw(scene, m_WidgetEdit, imageMin, renderSize, fbW, fbH,
						[this](EntityHandle owner) { SetSingleEntitySelection(owner, -1); },
						[&](auto command) { PushStructureUndo(scene, std::move(command)); m_GameViewHasRendered = false; });
				}
				float statsRenderedHeight = 0.0f;
				if (m_ShowGameViewStats) {
					m_GameViewStatsOverlay.RefreshIfDue(fbW, fbH, &m_GameViewGeometry);
					statsRenderedHeight = m_GameViewStatsOverlay.RenderInRect(imageMin, imageMax);
				}

				if (m_ShowGameViewLogs) {
					if (!m_GameViewLogOverlay) {
						m_GameViewLogOverlay = std::make_unique<Funke::Diagnostics::LogOverlay>();
					}
					const float logYOffset = statsRenderedHeight > 0.0f
						? statsRenderedHeight + 8.0f
						: 0.0f;
					m_GameViewLogOverlay->RenderInRect(imageMin, imageMax, logYOffset);
				}
			}
			else {
				drawNoCameraFallback();
			}
		}
		else {
			ImGui::TextDisabled("Game View has no drawable area");
		}

		m_IsGameViewHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_RootAndChildWindows);
		m_IsGameViewFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		ApplicationEditorAccess::SetGameInputEnabled(m_IsGameViewFocused);
		ImGui::End();
	}

} // namespace Funke
