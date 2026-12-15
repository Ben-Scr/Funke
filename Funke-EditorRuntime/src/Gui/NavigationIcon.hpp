#pragma once

#include <imgui.h>
#include <cmath>
#include <initializer_list>

namespace Funke {
	enum class NavigationIcon {
		Monitor, Landscape, Flag, Hammer, Sliders, Servers, Atom, Processor,
		Folder, Layout, Package
	};

	struct NavigationColors {
		ImU32 SelectedBg;
		ImU32 SelectedText;
		ImU32 InactiveIcon;
		ImU32 Hover;

		static NavigationColors ForTheme(bool dark) {
			if (dark) {
				return { IM_COL32(49, 49, 49, 255), IM_COL32_WHITE, IM_COL32(123, 123, 123, 255), IM_COL32(255, 255, 255, 12) };
			}
			return { IM_COL32(232, 232, 232, 255), IM_COL32(32, 32, 32, 255), IM_COL32(131, 131, 131, 255), IM_COL32(0, 0, 0, 8) };
		}

		void DrawBackground(ImDrawList* dl, ImVec2 min, ImVec2 max, float em, bool selected, bool hovered) const {
			if (selected || hovered)
				dl->AddRectFilled(min, max, ImGui::GetColorU32(selected ? SelectedBg : Hover), em * 0.45f);
		}

		ImU32 Label(bool selected) const {
			return selected ? ImGui::GetColorU32(SelectedText) : ImGui::GetColorU32(ImGuiCol_Text);
		}
	};

	inline void DrawNavigationIcon(ImDrawList* dl, NavigationIcon icon, ImVec2 center,
		float em, ImU32 color, bool filled, ImU32 fillDetail = 0)
	{
		// Snap the icon box as a unit so fractional zoom keeps the paths symmetric.
		const float size = std::round(em * 1.2f);
		const ImVec2 origin(std::round(center.x - size * 0.5f), std::round(center.y - size * 0.5f));
		const float scale = size / 20.0f;
		const float stroke = 2.0f * scale;
		const ImU32 detail = filled ? (fillDetail ? fillDetail : ImGui::GetColorU32(ImGuiCol_WindowBg)) : color;
		auto point = [&](float x, float y) {
			return ImVec2(origin.x + x * scale, origin.y + y * scale);
		};
		auto line = [&](std::initializer_list<ImVec2> points, float weight = 2.0f) {
			for (ImVec2 p : points) dl->PathLineTo(point(p.x, p.y));
			dl->PathStroke(color, 0, weight * scale);
		};
		auto box = [&](float x, float y, float w, float h, float radius = 1.5f) {
			if (filled) {
				dl->AddRectFilled(point(x, y), point(x + w, y + h), color, radius * scale);
			} else {
				dl->PathRect(point(x + 1, y + 1), point(x + w - 1, y + h - 1), radius * scale);
				dl->PathStroke(color, ImDrawFlags_Closed, stroke);
			}
		};
		auto finishShape = [&]() {
			if (filled) dl->PathFillConcave(color);
			else dl->PathStroke(color, ImDrawFlags_Closed, stroke);
		};
		auto shape = [&](std::initializer_list<ImVec2> points) {
			for (ImVec2 p : points) dl->PathLineTo(point(p.x, p.y));
			finishShape();
		};

		switch (icon) {
		case NavigationIcon::Monitor:
			box(1, 2, 18, 13, 2);
			line({ {10, 15}, {10, 17} }, 3);
			line({ {5, 17.5f}, {15, 17.5f} });
			break;
		case NavigationIcon::Landscape:
			dl->PathRect(point(2, 2.5f), point(18, 17.5f), 2 * scale);
			dl->PathStroke(color, ImDrawFlags_Closed, stroke);
			dl->AddCircleFilled(point(6.5f, 7), (filled ? 2.2f : 1.65f) * scale, color);
			if (filled)
				shape({ {2, 15}, {7, 10.5f}, {9, 12.5f}, {13.5f, 7}, {18, 12}, {18, 17}, {2, 17} });
			else
				line({ {2, 15}, {7, 10.5f}, {9, 12.5f}, {13.5f, 7}, {18, 12} });
			break;
		case NavigationIcon::Flag:
			line({ {3, 1.5f}, {3, 19} });
			dl->PathLineTo(point(3, 3));
			dl->PathBezierCubicCurveTo(point(10, -1), point(11, 7), point(18, 3));
			dl->PathLineTo(point(18, 12));
			dl->PathBezierCubicCurveTo(point(11, 16), point(10, 8), point(3, 12));
			finishShape();
			break;
		case NavigationIcon::Hammer:
			line({ {11, 9}, {2.5f, 17.5f} }, filled ? 4.5f : 3.2f);
			shape({ {5, 5}, {8, 2}, {11.5f, 2}, {18.5f, 9}, {14.5f, 13}, {8, 6.5f} });
			break;
		case NavigationIcon::Sliders:
			for (int i = 0; i < 2; ++i) {
				const float x = i == 0 ? 6.5f : 13.5f;
				const float y = i == 0 ? 5.5f : 14.5f;
				line({ {1, y}, {x - 3, y} });
				line({ {x + 3, y}, {19, y} });
				if (filled) dl->AddCircleFilled(point(x, y), 4 * scale, color);
				else dl->AddCircle(point(x, y), 3 * scale, color, 0, stroke);
			}
			break;
		case NavigationIcon::Servers:
			for (float y : { 2.0f, 11.0f }) {
				box(1, y, 18, 7);
				dl->AddCircleFilled(point(5.5f, y + 3.5f), (filled ? 1.4f : 1.0f) * scale, detail);
			}
			break;
		case NavigationIcon::Atom:
			for (float angle : { -0.7854f, 0.7854f }) {
				dl->AddEllipse(point(10, 10), ImVec2(10 * scale, 4 * scale), color,
					angle, 32, (filled ? 2.3f : 1.75f) * scale);
			}
			dl->AddCircleFilled(point(10, 10), (filled ? 2.6f : 1.7f) * scale, color);
			break;
		case NavigationIcon::Processor:
			for (float t : { 6.0f, 10.0f, 14.0f }) {
				line({ {t, 0}, {t, 3} });
				line({ {t, 17}, {t, 20} });
				line({ {0, t}, {3, t} });
				line({ {17, t}, {20, t} });
			}
			box(2.5f, 2.5f, 15, 15, 2);
			dl->AddRectFilled(point(7, 7), point(13, 13), detail, scale);
			break;
		case NavigationIcon::Folder:
			dl->PathArcToFast(point(4, 5), 2 * scale, 6, 9);
			dl->PathLineTo(point(8, 3));
			dl->PathLineTo(point(10.5f, 5.5f));
			dl->PathArcToFast(point(16, 7.5f), 2 * scale, 9, 12);
			dl->PathArcToFast(point(16, 15), 2 * scale, 0, 3);
			dl->PathArcToFast(point(4, 15), 2 * scale, 3, 6);
			finishShape();
			break;
		case NavigationIcon::Layout:
			box(1, 2, 18, 6);
			box(1, 10, 7, 8);
			box(10, 10, 9, 8);
			break;
		case NavigationIcon::Package:
			if (filled) {
				shape({ {10, 1.5f}, {18, 5.5f}, {10, 9.5f}, {2, 5.5f} });
				shape({ {2, 7.5f}, {9, 11.1f}, {9, 19}, {2, 15.5f} });
				shape({ {11, 11.1f}, {18, 7.5f}, {18, 15.5f}, {11, 19} });
			} else {
				shape({ {10, 1.5f}, {18, 5.5f}, {18, 14.5f}, {10, 18.5f}, {2, 14.5f}, {2, 5.5f} });
				line({ {2, 5.5f}, {10, 9.5f}, {18, 5.5f} });
				line({ {10, 9.5f}, {10, 18.5f} });
			}
			break;
		}
	}

	inline void DrawSidebarIcon(ImDrawList* dl, NavigationIcon icon, ImVec2 center, float em,
		const NavigationColors& colors, bool selected)
	{
		const ImU32 tint = selected ? colors.SelectedText : colors.InactiveIcon;
		DrawNavigationIcon(dl, icon, center, em, ImGui::GetColorU32(tint), true,
			selected ? ImGui::GetColorU32(colors.SelectedBg) : ImGui::GetColorU32(ImGuiCol_WindowBg));
	}
}
