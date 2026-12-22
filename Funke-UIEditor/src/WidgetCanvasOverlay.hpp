#pragma once
#include "PanelInput.hpp"
#include "WidgetCanvasEdit.hpp"
#include "Gui/WidgetSurface.hpp"
#include "Core/Input.hpp"
#include <WidgetTree.hpp>

namespace Funke::UIEditor::CanvasEdit {
	inline constexpr Key k_OverlayFirst = k_GameViewFirst + 800;
	inline constexpr Key k_OverlayLimit = k_OverlayFirst + 10;

	class Overlay {
		struct Outline {
			std::array<Vec2, 4> Points{};
			bool Visible = false;
			void Project(const WidgetSurface& surface, OverlayItem item) {
				const float x = item.X, y = item.Y, r = x + item.Width, b = y + item.Height;
				Visible = surface.Point(x, y, Points[0]) && surface.Point(r, y, Points[1])
					&& surface.Point(r, b, Points[2]) && surface.Point(x, b, Points[3]);
			}
			bool operator==(const Outline& other) const {
				if (Visible != other.Visible) return false;
				if (Visible) for (int i = 0; i < 4; ++i)
					if (Points[i].x != other.Points[i].x || Points[i].y != other.Points[i].y) return false;
				return true;
			}
		};
		Outline m_Selection, m_Hover;
		float m_DoubleClick = 0;
		Vec2 m_Click{};
		Target m_Last{ 0, entt::null, 0 };

	public:
		void Build(UI::WidgetTree& tree, const UI::Widget& image, const Kit::Palette& palette) const {
			if (!m_Selection.Visible && !m_Hover.Visible) return;
			using namespace UI;
			Key key = k_OverlayFirst;
			auto clip = MakeWidget(key++, image.Parent, Kind::Stack);
			clip.Width = image.Width;
			clip.Height = image.Height;
			clip.AlignX = image.AlignX;
			clip.AlignY = image.AlignY;
			clip.Options = ClipChildren | ExcludeSemantics;
			tree.Add(clip);
			auto draw = [&](const Outline& outline, uint32_t color, float thickness) {
				if (!outline.Visible) return;
				for (int i = 0; i < 4; ++i) {
					const auto a = outline.Points[i], b = outline.Points[(i + 1) % 4];
					auto line = MakeWidget(key++, clip.Id, Kind::Line);
					line.X = std::min(a.x, b.x);
					line.Y = std::min(a.y, b.y);
					line.Width = std::max(.01f, std::abs(a.x - b.x));
					line.Height = std::max(.01f, std::abs(a.y - b.y));
					line.Value = (a.x < b.x) != (a.y < b.y) ? 1.f : 0.f;
					line.Background = color;
					line.BorderWidth = thickness;
					line.Options = ExcludeSemantics;
					tree.Add(line);
				}
			};
			draw(m_Hover, palette.Text, 1);
			draw(m_Selection, palette.Accent, 2);
			if (m_Selection.Visible) {
				const auto c = m_Selection.Points[2];
				auto knob = MakeWidget(key, clip.Id, Kind::Box);
				knob.X = c.x - 5;
				knob.Y = c.y - 5;
				knob.Width = knob.Height = 10;
				knob.Radius = 2;
				knob.Options = ExcludeSemantics;
				knob.Background = palette.Accent;
				tree.Add(knob);
			}
		}

		void Update(ShellHost& host, UI::Document& doc, Key imageKey, float dt, auto topmost) {
			auto& context = host.Context();
			auto& edit = host.WidgetEdit;
			auto* scene = context.GetEditedScene();
			UI::Rect image;
			m_DoubleClick -= dt;
			Outline selection, hover;
			auto cursor = UI::Cursor::Default;
			using In = PanelInput;
			const bool released = In::GetMouseUp(MouseButton::Left);
			const auto& view = context.GetGameView();
			if (!edit.Enabled || !view.IsValid() || context.IsPlaying() || !scene || !doc.GetBounds(imageKey, image) || image.Width < 1 || image.Height < 1) {
				edit.Dragging = false;
				m_DoubleClick = 0;
			} else {
				if (In::GetKeyDown(KeyCode::Esc) || (!released && !In::GetMouse(MouseButton::Left))) edit.Dragging = false;
				const auto sceneId = uint64_t(scene->GetSceneId());
				if (sceneId != edit.SceneId) edit.Select(sceneId, entt::null, 0);
				const auto pointer = In::GetMousePosition() / context.GetUIScale();
				const Vec2 local{ pointer.x - image.X, pointer.y - image.Y };
				const bool over = image.Contains(pointer.x, pointer.y) && topmost(doc, pointer.x, pointer.y) == imageKey;
				bool hit = false, found = false;
				for (auto* layer : ScreenOverlay::All(*scene)) {
					const auto owner = layer->DesignOwner();
					if (owner == entt::null || !scene->IsValid(owner)) continue;
					WidgetSurface surface{ {}, { image.Width, image.Height }, float(view.Width), float(view.Height), layer->WorldRoot != entt::null };
					Vec2 point;
					if (!surface.Map(*scene, *layer, local, point)) continue;
					OverlayItem selected{ edit.Key };
					const bool active = owner == edit.Owner && edit.Key && layer->DesignItem(0, 0, selected);
					if (active) {
						found = true;
						selection.Project(surface, selected);
					}
					const auto corner = selection.Points[2];
					const bool resize = active && selection.Visible && std::abs(local.x - corner.x) <= 8 && std::abs(local.y - corner.y) <= 8;
					if (edit.Dragging && active) {
						cursor = edit.Resize ? UI::Cursor::ResizeDiagonal : UI::Cursor::Move;
						const float dx = std::round(point.x - edit.Start.x), dy = std::round(point.y - edit.Start.y);
						auto preview = selected;
						if (edit.Resize) {
							preview.Width = std::clamp(preview.Width + dx, 1.f, 1e7f);
							preview.Height = std::clamp(preview.Height + dy, 1.f, 1e7f);
						} else {
							preview.X += dx;
							preview.Y += dy;
						}
						selection.Project(surface, preview);
						if (released) {
							edit.Dragging = false;
							if (dx || dy) {
								m_DoubleClick = 0;
								Change(host, { sceneId, owner, edit.Key }, [&](Value&, auto& rows, size_t i) {
									WidgetCanvasData::Transform(rows[i], edit.Resize, dx, dy, selected.Width, selected.Height);
									return true;
								});
							}
						}
						break;
					}
					if (edit.Dragging || !over || hit) continue;
					OverlayItem picked;
					if (resize) picked = selected;
					else if (!layer->DesignItem(point.x, point.y, picked)) continue;
					hit = true;
					cursor = resize ? UI::Cursor::ResizeDiagonal : UI::Cursor::Move;
					if (!active || picked.Id != edit.Key) hover.Project(surface, picked);
					if (!In::GetMouseDown(MouseButton::Left)) continue;
					context.SetSelection({ owner }, owner);
					edit.Select(sceneId, owner, picked.Id);
					edit.Start = point;
					edit.Resize = resize;
					found = true;
					selection.Project(surface, picked);
					hover.Visible = false;
					if (!resize && m_DoubleClick > 0 && m_Last.SceneId == sceneId && m_Last.Owner == owner && m_Last.Key == picked.Id
						&& std::abs(local.x - m_Click.x) <= 5 && std::abs(local.y - m_Click.y) <= 5) {
						m_DoubleClick = 0;
						EditText(host, m_Last);
					} else {
						m_Last = { sceneId, owner, picked.Id };
						m_Click = local;
						m_DoubleClick = .4f;
						edit.Dragging = true;
					}
					break;
				}
				if (!found) edit.Dragging = false;
			}
			doc.SetCursor(imageKey, cursor);
			if (selection != m_Selection || hover != m_Hover) {
				m_Selection = selection;
				m_Hover = hover;
				host.Invalidate();
			}
		}
	};
}
