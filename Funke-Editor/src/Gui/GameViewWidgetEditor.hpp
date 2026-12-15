#pragma once
#include "Gui/WidgetCanvasInspector.hpp"
#include "Gui/WidgetEditState.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Undo/StructureEditCommand.hpp"
#include <glm/glm.hpp>

namespace Funke::GameViewWidgetEditor {
	struct Surface {
		ImVec2 Origin, Size;
		float Width, Height;
		bool World;
		glm::mat4 Matrix{ 1.f };

		bool Map(Scene& scene, ScreenOverlay& layer, Vec2& cursor) {
			if (!layer.DesignSize(Width, Height)) return false;
			const auto mouse = ImGui::GetMousePos();
			const float u = (mouse.x - Origin.x) / Size.x, v = (mouse.y - Origin.y) / Size.y;
			if (!World) { cursor = { u * Width, v * Height }; return true; }
			glm::mat4 vp;
			if (!WorldUI::CameraViewProjection(scene, Size.x / Size.y, vp)) return false;
			Matrix = vp * WorldUI::CanvasToWorld(scene.GetRegistry(), layer.WorldRoot);
			if (!WorldUI::ProjectPointer(Matrix, { 2 * u - 1, 1 - 2 * v }, cursor)) return false;
			cursor = { cursor.x + Width * .5f, Height * .5f - cursor.y };
			return true;
		}

		bool Point(float x, float y, ImVec2& result) const {
			float u = x / Width, v = y / Height;
			if (World) {
				const auto p = Matrix * glm::vec4(x - Width * .5f, Height * .5f - y, 0, 1);
				if (p.w < 1e-6f) return false;
				u = .5f + .5f * p.x / p.w;
				v = .5f - .5f * p.y / p.w;
			}
			result = { Origin.x + u * Size.x, Origin.y + v * Size.y };
			return true;
		}
		bool Outline(OverlayItem item, ImU32 color, bool selected) const {
			ImVec2 a, b, c, d;
			const float right = item.X + item.Width, bottom = item.Y + item.Height;
			if (!Point(item.X, item.Y, a) || !Point(right, item.Y, b) ||
				!Point(right, bottom, c) || !Point(item.X, bottom, d)) return false;
			auto* draw = ImGui::GetWindowDrawList();
			draw->AddQuad(a, b, c, d, color, selected ? 2.f : 1.f);
			if (!selected) return false;
			draw->AddRectFilled({ c.x - 5, c.y - 5 }, { c.x + 5, c.y + 5 }, color);
			const auto mouse = ImGui::GetMousePos();
			return std::abs(mouse.x - c.x) <= 8 && std::abs(mouse.y - c.y) <= 8;
		}
	};

	inline void Draw(Scene& scene, WidgetEditState& edit, ImVec2 origin, ImVec2 size, int width, int height,
		auto selectOwner, auto pushUndo) {
		const auto* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("WidgetCanvas");
		if (!info || !info->serialize || !info->deserialize || !info->has) return;
		const auto sceneId = uint64_t(scene.GetSceneId());
		if (edit.SceneId != sceneId) edit.Select(sceneId, entt::null, 0);
		const bool hovered = ImGui::IsItemHovered();
		const bool click = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
		const auto highlight = ImGui::GetColorU32(ImGuiCol_CheckMark);
		using namespace WidgetCanvasInspector;
		const char* popup = "Edit widget text##WidgetCanvas";
		auto visitRow = [&](auto fn) {
			if (!scene.IsValid(edit.Owner)) return;
			Entity entity = scene.GetEntity(edit.Owner);
			if (!info->has(entity)) return;
			auto data = info->serialize(entity);
			auto* list = data.FindMember("widgets");
			if (!list || !list->IsArray()) return;
			for (auto& row : list->GetArray()) {
				if (Number(row, "id") != edit.Key) continue;
				if (!fn(row)) break;
				const std::array owners{ edit.Owner };
				StructureEditRecorder recorder(scene, owners, "Edit Widget Canvas");
				info->deserialize(entity, data);
				scene.MarkDirty();
				scene.MarkUIDirty();
				pushUndo(recorder.Finish(scene, owners));
				break;
			}
		};

		if (ImGui::IsKeyPressed(ImGuiKey_Escape) || !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
			edit.Dragging = false;
		bool hit = false, found = false;
		ImGui::PushClipRect(origin, { origin.x + size.x, origin.y + size.y }, true);
		for (auto* layer : ScreenOverlay::All(scene)) {
			const auto owner = layer->DesignOwner();
			if (owner == entt::null || !scene.IsValid(owner)) continue;
			Surface surface{ origin, size, float(width), float(height), layer->WorldRoot != entt::null };
			Vec2 cursor;
			if (!surface.Map(scene, *layer, cursor)) continue;
			OverlayItem selected{ edit.Key };
			const bool active = owner == edit.Owner && edit.Key && layer->DesignItem(0, 0, selected);
			if (active) found = true;
			const bool corner = active && surface.Outline(selected, highlight, true);
			if (active && edit.Dragging) {
				const float dx = std::round(cursor.x - edit.Start.x), dy = std::round(cursor.y - edit.Start.y);
				auto preview = selected;
				if (edit.Resize) {
					preview.Width = std::clamp(preview.Width + dx, 1.f, 1e7f);
					preview.Height = std::clamp(preview.Height + dy, 1.f, 1e7f);
				} else { preview.X += dx; preview.Y += dy; }
				surface.Outline(preview, ImGui::GetColorU32(ImGuiCol_Text), true);
				ImGui::SetMouseCursor(edit.Resize ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeAll);
				if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
					edit.Dragging = false;
					if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && (dx || dy)) visitRow([&](Value& row) {
						auto move = [&](const char* axis, const char* align, float delta, float growth) {
							const double value = row.FindMember(axis)->AsDoubleOr(0)
								+ (edit.Resize ? growth * row.FindMember(align)->AsDoubleOr(0) : delta);
							row.AddMember(axis, Value(std::clamp(value, -1e7, 1e7)));
						};
						move("X", "AlignX", dx, preview.Width - selected.Width);
						move("Y", "AlignY", dy, preview.Height - selected.Height);
						if (edit.Resize) {
							if (dx) row.AddMember("Width", Value(double(preview.Width)));
							if (dy) row.AddMember("Height", Value(double(preview.Height)));
						}
						return true;
					});
				}
				break;
			}
			if (edit.Dragging || !hovered || hit) continue;
			OverlayItem picked;
			if (corner) picked = selected;
			else if (!layer->DesignItem(cursor.x, cursor.y, picked)) continue;
			hit = true;
			ImGui::SetMouseCursor(corner ? ImGuiMouseCursor_ResizeNWSE : ImGuiMouseCursor_ResizeAll);
			if (!active || picked.Id != selected.Id) surface.Outline(picked, ImGui::GetColorU32(ImGuiCol_Text), false);
			if (!click) continue;
			selectOwner(owner);
			edit.Select(sceneId, owner, picked.Id);
			edit.Start = cursor;
			edit.Resize = corner;
			found = true;
			if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !corner) {
				visitRow([&](Value& row) {
					const auto* text = row.FindMember("text");
					edit.Label = text ? text->AsStringOr() : std::string{};
					ImGui::OpenPopup(popup);
					return false;
				});
			} else edit.Dragging = true;
			break;
		}
		ImGui::PopClipRect();
		if (!found) edit.Dragging = false;
		if (ImGui::BeginPopup(popup)) {
			if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
			EditLabel("##Label", edit.Label, true, { 300, 100 });
			if (ImGui::Button("Apply")) {
				visitRow([&](Value& row) { row.AddMember("text", Value(edit.Label.c_str())); return true; });
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
			ImGui::EndPopup();
		}
	}
}
