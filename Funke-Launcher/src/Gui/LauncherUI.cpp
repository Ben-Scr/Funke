#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Gui/ImGuiFonts.hpp"
#include "Graphics/Texture2D.hpp"
#include "Project/LauncherRegistry.hpp"
#include "Project/ProjectTemplate.hpp"
#include "Localization/Localization.hpp"
#include "Core/Platform.hpp"
#include "Serialization/Path.hpp"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <functional>

namespace Funke::LauncherUI {
	static bool IsLauncherStyleDark() {
		const ImVec4 bg = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
		return (0.2126f * bg.x + 0.7152f * bg.y + 0.0722f * bg.z) < 0.5f;
	}

	LauncherPalette GetLauncherPalette() {
		const bool dark = IsLauncherStyleDark();
		const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
		LauncherPalette p{};
		p.LogoTint      = dark ? IM_COL32_WHITE : IM_COL32_BLACK;
		p.Sidebar       = dark ? IM_COL32(19, 19, 19, 255)   : IM_COL32(252, 252, 252, 255);
		p.SidebarBorder = dark ? IM_COL32(255, 255, 255, 22) : IM_COL32(0, 0, 0, 20);
		p.Navigation    = NavigationColors::ForTheme(dark);
		p.Card          = dark ? IM_COL32(33, 33, 33, 255)   : IM_COL32(255, 255, 255, 255);
		p.CardHover     = dark ? IM_COL32(43, 43, 43, 255)   : IM_COL32(248, 249, 252, 255);
		p.CardSelected  = dark ? IM_COL32(26, 26, 26, 255)   : IM_COL32(234, 240, 253, 255);
		p.CardBorder    = dark ? IM_COL32(255, 255, 255, 36) : IM_COL32(0, 0, 0, 22);
		p.Chip          = dark ? IM_COL32(255, 255, 255, 16) : IM_COL32(0, 0, 0, 13);
		p.Accent        = ImGui::GetColorU32(accent);
		p.Primary       = dark ? IM_COL32(8, 102, 171, 255) : p.Accent;
		p.PrimaryHover  = dark ? IM_COL32(12, 115, 187, 255) : ImGui::GetColorU32(ImVec4(
			std::min(accent.x + 0.08f, 1.0f), std::min(accent.y + 0.08f, 1.0f), std::min(accent.z + 0.06f, 1.0f), 1.0f));
		p.AccentSoft    = ImGui::GetColorU32(ImVec4(accent.x, accent.y, accent.z, dark ? 0.16f : 0.12f));
		p.AccentText    = dark ? IM_COL32(131, 201, 255, 255) : p.Accent;
		p.TextDim       = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		p.Danger        = IM_COL32(166, 31, 31, 255);
		p.DangerHover   = IM_COL32(217, 46, 46, 255);
		p.Error = dark ? ImVec4(0.949f, 0.420f, 0.400f, 1.0f) : ImVec4(0.769f, 0.200f, 0.220f, 1.0f);
		p.Warning = dark ? ImVec4(0.973f, 0.749f, 0.333f, 1.0f) : ImVec4(0.690f, 0.447f, 0.020f, 1.0f);
		return p;
	}

	// Unscaled base size: PushFont(nullptr, size) applies global scale itself, so GetFontSize() would double-scale.
	float BaseFontSize() {
		const float base = ImGui::GetStyle().FontSizeBase;
		return base > 0.0f ? base : k_FunkeImGuiFontSize;
	}

	float IconButtonWidth(const std::string& label) {
		const ImGuiStyle& style = ImGui::GetStyle();
		return ImGui::GetFontSize() + style.ItemInnerSpacing.x
			+ ImGui::CalcTextSize(label.c_str()).x + style.FramePadding.x * 2.0f
			+ ImGui::GetFontSize() * 0.6f;
	}

	bool AccentButtonWithIcon(Icons::Type icon, const std::string& label, ImVec2 size) {
		const LauncherPalette pal = GetLauncherPalette();
		ImGui::PushStyleColor(ImGuiCol_Button, pal.Primary);
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.PrimaryHover);
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, pal.Primary);
		ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
		const bool clicked = Icons::ButtonWithIcon(icon, label.c_str(), size, true);
		ImGui::PopStyleColor(4);
		return clicked;
	}

	// Square button with a "⋯" glyph; there is no bundled dots icon.
	bool MoreButton(const char* id, float size) {
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		const bool clicked = ImGui::Button(id, ImVec2(size, size));
		const ImVec2 c(p0.x + size * 0.5f, p0.y + size * 0.5f);
		const float r = std::max(1.5f, size * 0.06f);
		const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		for (int k = -1; k <= 1; ++k) {
			dl->AddCircleFilled(ImVec2(c.x + k * size * 0.22f, c.y), r, col);
		}
		return clicked;
	}

	bool BeginContextMenu(const char* id) {
		const float em = ImGui::GetFontSize();
		const float pad = std::round(em * 0.4f);
		ImGui::SetNextWindowSizeConstraints(ImVec2(std::round(em * 15.5f), 0), ImVec2(FLT_MAX, FLT_MAX));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
		const bool open = ImGui::BeginPopupContextItem(id);
		ImGui::PopStyleVar();
		if (open) ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
		return open;
	}

	void EndContextMenu() {
		ImGui::PopStyleVar();
		ImGui::EndPopup();
	}

	void ContextMenuSeparator() {
		const float pad = std::round(ImGui::GetFontSize() * 0.3f);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const float width = ImGui::GetContentRegionAvail().x;
		ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x + pad, p.y + pad),
			ImVec2(p.x + width - pad, p.y + pad), ImGui::GetColorU32(ImGuiCol_Separator));
		ImGui::Dummy(ImVec2(0, 2 * pad + 1));
	}

	static bool ContextRow(const char* id, ImVec2 size, bool danger = false) {
		ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0, 0, 0, 0));
		const bool clicked = ImGui::Selectable(id, false, ImGuiSelectableFlags_SpanAvailWidth, size);
		ImGui::PopStyleColor(2);
		if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
			const bool held = ImGui::IsItemActive();
			const ImU32 fill = danger ? ImGui::GetColorU32(ImGui::ColorConvertFloat4ToU32(GetLauncherPalette().Error), held ? 0.24f : 0.14f)
				: ImGui::GetColorU32(held ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered);
			ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
				fill, ImGui::GetStyle().FrameRounding);
		}
		return clicked;
	}

	bool ContextAction(Icons::Type icon, const std::string& label) {
		const float em = ImGui::GetFontSize();
		const bool danger = icon == Icons::Type::Delete;
		const float height = std::round(em * 1.85f);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::PushID(label.c_str());
		const bool clicked = ContextRow("##action", ImVec2(ImGui::CalcTextSize(label.c_str()).x + em * 3.2f, height), danger);
		ImGui::PopID();
		const ImU32 text = danger ? ImGui::GetColorU32(GetLauncherPalette().Error) : ImGui::GetColorU32(ImGuiCol_Text);
		const ImU32 tint = danger || ImGui::IsItemHovered() ? text : ImGui::GetColorU32(ImGuiCol_Text, 0.75f);
		const float y = p.y + std::round((height - em) * 0.5f);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		Icons::Draw(dl, icon, ImVec2(p.x + std::round(em * 0.65f), y), em, tint);
		dl->AddText(ImVec2(p.x + std::round(em * 2.4f), y), text, label.c_str());
		return clicked;
	}

	bool ProjectInfoAction(const LauncherProjectEntry& entry, const Texture2D* thumbnail) {
		const float em = ImGui::GetFontSize();
		const float pad = std::round(em * 0.55f);
		const float side = std::round(em * 2.2f);
		const float height = side + 2 * pad;
		const bool clicked = ContextRow("##projectInfo", ImVec2(0, height));
		const ImVec2 min = ImGui::GetItemRectMin();
		const ImVec2 max = ImGui::GetItemRectMax();
		ImGui::SetItemTooltip("%s\n%s", entry.Name.c_str(), entry.Path.c_str());
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 thumb(min.x + pad, min.y + pad);
		DrawProjectThumbnail(dl, thumb, ImVec2(thumb.x + side, thumb.y + side), entry, thumbnail, em * 0.4f, 1.0f);
		const ImVec2 title(thumb.x + side + pad, thumb.y);
		const float right = max.x - pad - em * 1.3f;
		ImGui::PushFont(nullptr, BaseFontSize() * 1.12f);
		ImGui::RenderTextEllipsis(dl, title, ImVec2(right, max.y), right,
			entry.Name.c_str(), entry.Name.c_str() + entry.Name.size(), nullptr);
		ImGui::PopFont();
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
		dl->AddText(ImVec2(title.x, thumb.y + side - ImGui::GetTextLineHeight()), dim, FNK_TR("launcher.context.info").c_str());
		ImGui::PopFont();
		Icons::Draw(dl, Icons::Type::ArrowRight, ImVec2(max.x - pad - em, min.y + (height - em) * 0.5f), em, dim);
		return clicked;
	}

	ImU32 ProjectThumbColor(std::string_view name) {
		static constexpr ImU32 k_Colors[] = {
			IM_COL32(127, 119, 221, 255), IM_COL32(29, 158, 117, 255), IM_COL32(216, 90, 48, 255),
			IM_COL32(212, 83, 126, 255),  IM_COL32(55, 138, 221, 255), IM_COL32(99, 153, 34, 255),
			IM_COL32(186, 117, 23, 255),  IM_COL32(83, 74, 183, 255),
		};
		const size_t h = std::hash<std::string_view>{}(name);
		return k_Colors[h % (sizeof(k_Colors) / sizeof(k_Colors[0]))];
	}

	// "DungeonSwiper" -> "DS", "Test Game" -> "TG", "Test54" -> "T5".
	std::string ProjectInitials(std::string_view name) {
		std::string out;
		auto pushChar = [&](size_t i) -> size_t {
			const unsigned char c = static_cast<unsigned char>(name[i]);
			size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
			len = std::min(len, name.size() - i);
			if (len == 1) out += static_cast<char>(std::toupper(c));
			else out.append(name.substr(i, len));
			return len;
		};

		size_t i = 0;
		while (i < name.size() && static_cast<unsigned char>(name[i]) < 0x80
			&& !std::isalnum(static_cast<unsigned char>(name[i]))) {
			++i;
		}
		if (i >= name.size()) return "?";

		const size_t firstLen = pushChar(i);
		for (size_t j = i + firstLen; j < name.size(); ++j) {
			const unsigned char c = static_cast<unsigned char>(name[j]);
			const unsigned char prev = static_cast<unsigned char>(name[j - 1]);
			if (c >= 0x80 || prev >= 0x80) continue;
			const bool wordStart = !std::isalnum(prev) && std::isalnum(c);
			const bool camel = std::isupper(c) != 0;
			const bool digitRun = std::isdigit(c) && !std::isdigit(prev);
			if (wordStart || camel || digitRun) {
				pushChar(j);
				break;
			}
		}
		return out;
	}

	// Pill anchored at its right edge; returns its left x.
	float DrawChipRightAligned(ImDrawList* dl, float right, float centerY, const char* text, const LauncherPalette& pal) {
		const float em = ImGui::GetFontSize();
		const ImVec2 ts = ImGui::CalcTextSize(text);
		const float h = ts.y + em * 0.4f;
		const float w = ts.x + em * 1.1f;
		const ImVec2 a(right - w, centerY - h * 0.5f);
		const ImVec2 b(right, centerY + h * 0.5f);
		dl->AddRectFilled(a, b, pal.Chip, h * 0.5f);
		dl->AddText(ImVec2(a.x + (w - ts.x) * 0.5f, a.y + (h - ts.y) * 0.5f), pal.TextDim, text);
		return a.x;
	}

	void DrawTemplateTitle(ImDrawList* dl, ImVec2 min, ImVec2 max, float fontScale,
		const ProjectTemplate& projectTemplate, const LauncherPalette& pal) {
		const float mid = (min.y + max.y) * 0.5f;
		const float left = min.x;
		float right = max.x;
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		const float em = ImGui::GetFontSize();
		auto chip = [&](const std::string& label) {
			if (right - left >= ImGui::CalcTextSize(label.c_str()).x + em * 6.5f) {
				right = DrawChipRightAligned(dl, right, mid, label.c_str(), pal) - em * 0.4f;
			}
		};
		if (projectTemplate.IsUserTemplate) {
			chip(FNK_TR("launcher.create.template.custom"));
		}
		if (!projectTemplate.Category.empty() && projectTemplate.Category != projectTemplate.DisplayName) {
			chip(projectTemplate.Category);
		}
		ImGui::PopFont();

		ImGui::PushFont(nullptr, BaseFontSize() * fontScale);
		const ImVec2 pos(left, mid - ImGui::GetTextLineHeight() * 0.5f);
		const std::string& name = projectTemplate.DisplayName;
		ImGui::RenderTextEllipsis(dl, pos, ImVec2(right, max.y), right, name.c_str(), name.c_str() + name.size(), nullptr);
		ImGui::PopFont();
	}

	bool SidebarNavItem(const char* id, NavigationIcon icon, const std::string& label, bool active, const LauncherPalette& pal) {
		const float em = ImGui::GetFontSize();
		const float h = std::round(em * 2.3f);
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		const float w = ImGui::GetContentRegionAvail().x;
		const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
		const bool hovered = ImGui::IsItemHovered();
		const ImVec2 p1(p0.x + w, p0.y + h);

		ImDrawList* dl = ImGui::GetWindowDrawList();
		pal.Navigation.DrawBackground(dl, p0, p1, em, active, hovered);
		const ImVec2 iconCenter(p0.x + em * 1.3f, p0.y + h * 0.5f);
		DrawSidebarIcon(dl, icon, iconCenter, em, pal.Navigation, active);
		dl->AddText(ImVec2(p0.x + em * 2.55f, p0.y + (h - em) * 0.5f), pal.Navigation.Label(active), label.c_str());
		return clicked;
	}

	// Segmented toggle glyphs: three rows for list, a 2x2 grid for grid.
	bool ViewModeButton(const char* id, bool grid, bool active, const LauncherPalette& pal) {
		const float size = ImGui::GetFrameHeight();
		if (active) {
			ImGui::PushStyleColor(ImGuiCol_Button, pal.AccentSoft);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, pal.AccentSoft);
		}
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		const bool clicked = ImGui::Button(id, ImVec2(size, size));
		if (active) ImGui::PopStyleColor(2);

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImU32 col = active ? pal.AccentText : ImGui::GetColorU32(ImGuiCol_Text);
		const float inset = std::round(size * 0.3f);
		const ImVec2 a(p0.x + inset, p0.y + inset);
		const ImVec2 b(p0.x + size - inset, p0.y + size - inset);
		if (grid) {
			const float gap = std::max(1.0f, std::round(size * 0.08f));
			const float cx = std::round((a.x + b.x) * 0.5f);
			const float cy = std::round((a.y + b.y) * 0.5f);
			dl->AddRectFilled(a, ImVec2(cx - gap * 0.5f, cy - gap * 0.5f), col, 1.0f);
			dl->AddRectFilled(ImVec2(cx + gap * 0.5f, a.y), ImVec2(b.x, cy - gap * 0.5f), col, 1.0f);
			dl->AddRectFilled(ImVec2(a.x, cy + gap * 0.5f), ImVec2(cx - gap * 0.5f, b.y), col, 1.0f);
			dl->AddRectFilled(ImVec2(cx + gap * 0.5f, cy + gap * 0.5f), b, col, 1.0f);
		}
		else {
			const float h = b.y - a.y;
			for (int r = 0; r < 3; ++r) {
				const float y = std::round(a.y + h * (0.1f + 0.4f * r));
				dl->AddRectFilled(ImVec2(a.x, y), ImVec2(b.x, y + std::max(1.5f, h * 0.16f)), col, 1.0f);
			}
		}
		return clicked;
	}


	// Small muted group heading with a hairline underneath.
	void FormSection(const std::string& title) {
		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.5f));
		ImGui::PushFont(nullptr, BaseFontSize() * 0.92f);
		ImGui::PushStyleColor(ImGuiCol_Text, GetLauncherPalette().AccentText);
		ImGui::TextUnformatted(title.c_str());
		ImGui::PopStyleColor();
		ImGui::PopFont();
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y),
			ImGui::GetColorU32(ImGuiCol_Border));
		ImGui::Dummy(ImVec2(0.0f, 4.0f));
	}

	struct FormRowState { float StartX = 0.0f; float LabelBottom = 0.0f; };
	static FormRowState s_FormRow;

	// Label (+ optional muted description) in the left column; leaves the cursor in the right column
	// with the item width set to fill it. Close with EndFormRow().
	void BeginFormRow(const std::string& label, const std::string& description, bool responsive) {
		const float avail = ImGui::GetContentRegionAvail().x;
		const bool stacked = responsive && avail < ImGui::GetFontSize() * 36.0f;
		const float labelW = stacked ? avail : std::round(avail * 0.40f);
		const float startY = ImGui::GetCursorPosY();
		s_FormRow.StartX = ImGui::GetCursorPosX();

		ImGui::BeginGroup();
		ImGui::AlignTextToFramePadding();
		if (responsive) ImGui::PushTextWrapPos(s_FormRow.StartX + labelW - ImGui::GetFontSize());
		ImGui::TextUnformatted(label.c_str());
		if (responsive) ImGui::PopTextWrapPos();
		if (!description.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, GetLauncherPalette().TextDim);
			ImGui::PushTextWrapPos(s_FormRow.StartX + labelW - ImGui::GetFontSize());
			ImGui::TextWrapped("%s", description.c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}
		ImGui::EndGroup();
		s_FormRow.LabelBottom = ImGui::GetCursorPosY();

		ImGui::SetCursorPos(ImVec2(s_FormRow.StartX + (stacked ? 0.0f : labelW),
			stacked ? s_FormRow.LabelBottom : startY));
		ImGui::SetNextItemWidth(stacked ? avail : avail - labelW);
	}

	void EndFormRow() {
		const float y = std::max(ImGui::GetCursorPosY(), s_FormRow.LabelBottom);
		ImGui::SetCursorPos(ImVec2(s_FormRow.StartX, y));
		ImGui::Dummy(ImVec2(0.0f, 2.0f));
	}

	void BeginSettingsSection(const char* id, const std::string& title) {
		const float em = ImGui::GetFontSize();
		ImGui::PushStyleColor(ImGuiCol_ChildBg, GetLauncherPalette().Card);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(em, em * 0.8f));
		ImGui::BeginChild(id, ImVec2(0.0f, 0.0f),
			ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
		ImGui::TextUnformatted(title.c_str());
		ImGui::Separator();
		ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
	}

	// Animated on/off switch in the launcher accent.
	bool ToggleSwitch(const char* id, bool* value, const LauncherPalette& pal) {
		const float frameH = ImGui::GetFrameHeight();
		const float h = std::round(frameH * 0.62f);
		const float w = std::round(h * 1.8f);
		const ImVec2 p = ImGui::GetCursorScreenPos();
		const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, frameH));
		if (clicked) *value = !*value;

		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID animId = ImGui::GetItemID();
		const float target = *value ? 1.0f : 0.0f;
		float t = storage->GetFloat(animId, target);
		t += (target - t) * std::min(1.0f, ImGui::GetIO().DeltaTime * 18.0f);
		if (std::abs(target - t) < 0.01f) t = target;
		storage->SetFloat(animId, t);

		const ImVec4 off = ImGui::GetStyleColorVec4(ImGuiCol_FrameBgActive);
		const ImVec4 on = ImGui::ColorConvertU32ToFloat4(pal.Accent);
		const ImVec4 track(off.x + (on.x - off.x) * t, off.y + (on.y - off.y) * t, off.z + (on.z - off.z) * t, 1.0f);
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 a(p.x, p.y + (frameH - h) * 0.5f);
		dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), ImGui::GetColorU32(track), h * 0.5f);
		dl->AddCircleFilled(ImVec2(a.x + h * 0.5f + t * (w - h), a.y + h * 0.5f), h * 0.5f - 2.0f, IM_COL32_WHITE);
		return clicked;
	}

	static float DialogButtonWidth(std::initializer_list<std::string> labels) {
		float buttonW = ImGui::GetFontSize() * 6.5f;
		for (const std::string& label : labels) {
			buttonW = std::max(buttonW, IconButtonWidth(label));
		}
		return buttonW;
	}

	static float DialogButtonHeight() {
		return std::round(ImGui::GetFrameHeight() + ImGui::GetFontSize() * 0.3f);
	}

	// Right-aligned equal-width footer buttons; `primary` gets the accent fill. Returns the clicked index or -1.
	int DialogFooter(std::initializer_list<std::string> labels, int primary, bool primaryEnabled, FooterTone tone) {
		const float buttonW = DialogButtonWidth(labels);
		const int count = static_cast<int>(labels.size());
		const float buttonH = DialogButtonHeight();

		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.4f));
		const ImVec2 p = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y),
			ImGui::GetColorU32(ImGuiCol_Border));
		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.4f));

		const LauncherPalette pal = GetLauncherPalette();
		int clicked = -1;
		int index = 0;
		for (const std::string& label : labels) {
			const float width = ImGuiDialog::FooterButton(index, count, buttonW);
			const bool isPrimary = index == primary;
			if (isPrimary) {
				const bool danger = tone == FooterTone::Danger;
				ImGui::PushStyleColor(ImGuiCol_Button, danger ? pal.Danger : pal.Primary);
				ImGui::PushStyleColor(ImGuiCol_ButtonHovered, danger ? pal.DangerHover : pal.PrimaryHover);
				ImGui::PushStyleColor(ImGuiCol_ButtonActive, danger ? pal.Danger : pal.Primary);
				ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32_WHITE);
				if (!primaryEnabled) ImGui::BeginDisabled();
			}
			if (ImGui::Button(label.c_str(), ImVec2(width, buttonH))) clicked = index;
			if (isPrimary) {
				if (!primaryEnabled) ImGui::EndDisabled();
				ImGui::PopStyleColor(4);
			}
			++index;
		}
		return clicked;
	}

	bool BeginDialog(const char* popupId, const std::string& title, float widthEm, bool* closeRequested) {
		if (closeRequested) *closeRequested = false;
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float em = ImGui::GetFontSize();
		const float margin = em * 1.5f;
		const float width = std::max(em * 12.0f, std::min(std::round(widthEm * em), viewport->Size.x - margin * 2.0f));
		const float maxHeight = std::max(em * 8.0f, viewport->Size.y - margin * 2.0f);

		// Pinned to the launcher's own viewport and re-centered every frame, so it follows window resizes.
		ImGui::SetNextWindowViewport(viewport->ID);
		ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
		ImGui::SetNextWindowSizeConstraints(ImVec2(width, 0.0f), ImVec2(width, maxHeight));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(em * 1.4f), std::round(em * 1.2f)));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, std::round(em * 0.8f));
		const bool open = ImGui::BeginPopupModal(popupId, nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove
			| ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize);
		ImGui::PopStyleVar(2);
		if (!open) return false;

		const float startX = ImGui::GetCursorPosX();
		const float headerTop = ImGui::GetCursorPosY();
		const float availW = ImGui::GetContentRegionAvail().x;
		const float closeSize = std::round(em * 1.7f);

		ImGui::PushFont(nullptr, BaseFontSize() * 1.25f);
		const float titleH = ImGui::GetTextLineHeight();
		ImGui::PushTextWrapPos(startX + availW - (closeRequested ? closeSize + em * 0.5f : 0.0f));
		ImGui::TextUnformatted(title.c_str());
		ImGui::PopTextWrapPos();
		ImGui::PopFont();
		const float afterTitle = ImGui::GetCursorPosY();

		if (closeRequested) {
			ImGui::SetCursorPos(ImVec2(startX + availW - closeSize, headerTop + (titleH - closeSize) * 0.5f));
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			if (ImGui::InvisibleButton("##DialogClose", ImVec2(closeSize, closeSize))) *closeRequested = true;
			const bool hovered = ImGui::IsItemHovered();
			ImDrawList* dl = ImGui::GetWindowDrawList();
			const ImVec2 c(p0.x + closeSize * 0.5f, p0.y + closeSize * 0.5f);
			if (hovered) dl->AddCircleFilled(c, closeSize * 0.5f, ImGui::GetColorU32(ImGuiCol_ButtonHovered));
			const float r = closeSize * 0.17f;
			const ImU32 col = ImGui::GetColorU32(ImGuiCol_Text, hovered ? 1.0f : 0.6f);
			const float thickness = std::max(1.5f, em * 0.1f);
			dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, thickness);
			dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), col, thickness);

			if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::IsAnyItemActive()
				&& ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
				*closeRequested = true;
			}
		}

		ImGui::SetCursorPos(ImVec2(startX, afterTitle));
		ImGui::Dummy(ImVec2(0.0f, em * 0.35f));
		return true;
	}

	void EndDialog() {
		ImGui::EndPopup();
	}

	void BeginDialogBody(const char* id, int footerRows) {
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();
		const float footer = footerRows > 0
			? em * 0.8f + style.ItemSpacing.y * 3.0f + footerRows * DialogButtonHeight() + (footerRows - 1) * style.ItemSpacing.y
			: 0.0f;
		// The dialog latched its own padding at Begin; the cursor start still holds it.
		const float bottomPadding = ImGui::GetCursorStartPos().y;
		const float dialogMaxHeight = ImGui::GetMainViewport()->Size.y - em * 3.0f;
		const float maxHeight = std::max(ImGui::GetTextLineHeight() * 2.0f,
			dialogMaxHeight - ImGui::GetCursorPosY() - footer - bottomPadding);
		ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, maxHeight));
		const bool reset = ImGui::IsWindowAppearing();
		ImGui::BeginChild(id, ImVec2(0.0f, 0.0f), ImGuiChildFlags_AutoResizeY, ImGuiWindowFlags_NoBackground);
		if (reset) ImGui::SetScrollY(0.0f);
		ImGui::PushTextWrapPos(0.0f);
		++ImGuiDialog::t_BodyDepth;
	}

	void EndDialogBody() {
		ImGuiDialog::EndBody();
	}

	void FieldLabel(const std::string& label) {
		// Form labels end with ":" for the side-by-side rows; above a field the colon is noise.
		std::string_view text = label;
		while (!text.empty() && (text.back() == ':' || text.back() == ' ')) text.remove_suffix(1);
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		ImGui::PushStyleColor(ImGuiCol_Text, GetLauncherPalette().TextDim);
		ImGui::TextUnformatted(text.data(), text.data() + text.size());
		ImGui::PopStyleColor();
		ImGui::PopFont();
		ImGui::SetNextItemWidth(-FLT_MIN);
	}

	void InfoRowLabel(const std::string& label, float labelWidth) {
		const float startX = ImGui::GetCursorPosX();
		ImGui::AlignTextToFramePadding();
		ImGui::PushStyleColor(ImGuiCol_Text, GetLauncherPalette().TextDim);
		ImGui::TextUnformatted(label.c_str());
		ImGui::PopStyleColor();
		ImGui::SameLine(startX + labelWidth);
	}

	void TextTailEllipsis(const std::string& text, float maxWidth, ImU32 color) {
		const char* shown = text.c_str();
		std::string cut;
		if (ImGui::CalcTextSize(shown).x > maxWidth) {
			const float dotsW = ImGui::CalcTextSize("...").x;
			size_t start = 0;
			while (start < text.size()) {
				++start;
				while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0xC0) == 0x80) ++start;
				if (ImGui::CalcTextSize(text.c_str() + start).x + dotsW <= maxWidth) break;
			}
			cut = "..." + text.substr(start);
			shown = cut.c_str();
		}
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::TextUnformatted(shown);
		ImGui::PopStyleColor();
		if (!cut.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", text.c_str());
	}

	void ChipFlow(const std::vector<std::string>& labels, float maxWidth, const LauncherPalette& pal) {
		if (labels.empty()) return;
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		const float em = ImGui::GetFontSize();
		const float chipH = std::round(ImGui::GetTextLineHeight() + em * 0.4f);
		const float gap = std::round(em * 0.4f);
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		float x = 0.0f;
		float y = 0.0f;
		for (const std::string& label : labels) {
			const ImVec2 textSize = ImGui::CalcTextSize(label.c_str());
			const float chipW = std::round(textSize.x + em * 1.1f);
			if (x > 0.0f && x + chipW > maxWidth) {
				x = 0.0f;
				y += chipH + gap;
			}
			const ImVec2 a(origin.x + x, origin.y + y);
			dl->AddRectFilled(a, ImVec2(a.x + chipW, a.y + chipH), pal.Chip, chipH * 0.5f);
			dl->AddText(ImVec2(a.x + (chipW - textSize.x) * 0.5f, a.y + (chipH - textSize.y) * 0.5f), pal.TextDim, label.c_str());
			x += chipW + gap;
		}
		ImGui::PopFont();
		ImGui::Dummy(ImVec2(maxWidth, y + chipH));
	}

	void PathWell(const std::string& path) {
		const float em = ImGui::GetFontSize();
		const ImVec2 pad(std::round(em * 0.7f), std::round(em * 0.45f));
		const float width = ImGui::GetContentRegionAvail().x;
		const float height = ImGui::GetTextLineHeight() + pad.y * 2.0f;
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		ImGui::GetWindowDrawList()->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height),
			ImGui::GetColorU32(ImGuiCol_FrameBg, 0.6f), ImGui::GetStyle().FrameRounding);
		ImGui::SetCursorScreenPos(ImVec2(p0.x + pad.x, p0.y + pad.y));
		TextTailEllipsis(path, width - pad.x * 2.0f, ImGui::GetColorU32(ImGuiCol_TextDisabled));
		ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + height));
		ImGui::Dummy(ImVec2(width, 0.0f));
	}

	void ProgressLine(float progress, const std::string& stage) {
		const float em = ImGui::GetFontSize();
		const float width = ImGui::GetContentRegionAvail().x;
		const float height = std::max(3.0f, std::round(em * 0.35f));
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), ImGui::GetColorU32(ImGuiCol_FrameBg), height * 0.5f);
		const float filled = std::max(height, width * std::clamp(progress, 0.0f, 1.0f));
		dl->AddRectFilled(p0, ImVec2(p0.x + filled, p0.y + height), GetLauncherPalette().Accent, height * 0.5f);
		ImGui::Dummy(ImVec2(width, height));
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		TextTailEllipsis(stage.empty() ? std::string(" ") : stage, width, ImGui::GetColorU32(ImGuiCol_TextDisabled));
		ImGui::PopFont();
	}

	bool BackButton(const char* id, const std::string& tooltip) {
		const float size = std::round(ImGui::GetFrameHeight() + ImGui::GetFontSize() * 0.35f);
		ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, size * 0.5f);
		const bool clicked = Icons::IconButton(id, Icons::Type::ArrowLeft, ImVec2(size, size));
		ImGui::PopStyleVar();
		if (!tooltip.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip.c_str());
		return clicked;
	}

	bool SearchField(const char* id, const std::string& hint, std::string& text, float width) {
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();
		const float frameH = ImGui::GetFrameHeight();
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 p0 = ImGui::GetCursorScreenPos();
		dl->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + frameH), ImGui::GetColorU32(ImGuiCol_FrameBg), style.FrameRounding);
		const float iconSize = em * 0.9f;
		Icons::Draw(dl, Icons::Type::Search, ImVec2(p0.x + em * 0.7f, p0.y + (frameH - iconSize) * 0.5f), iconSize,
			ImGui::GetColorU32(ImGuiCol_TextDisabled));

		const float inset = em * 1.9f;
		ImGui::SetCursorScreenPos(ImVec2(p0.x + inset, p0.y));
		ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
		ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, style.FramePadding.y));
		char buffer[256];
		std::snprintf(buffer, sizeof(buffer), "%s", text.c_str());
		ImGui::SetNextItemWidth(std::max(1.0f, width - inset - em * 0.5f));
		const bool changed = ImGui::InputTextWithHint(id, hint.c_str(), buffer, sizeof(buffer));
		if (changed) text = buffer;
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(3);
		ImGui::SetCursorScreenPos(ImVec2(p0.x + width, p0.y));
		ImGui::Dummy(ImVec2(0.0f, frameH));
		return changed;
	}

	void CenteredText(const char* text, ImU32 color) {
		const float avail = ImGui::GetContentRegionAvail().x;
		const float textW = ImGui::CalcTextSize(text).x;
		ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (avail - textW) * 0.5f));
		ImGui::PushStyleColor(ImGuiCol_Text, color);
		ImGui::TextUnformatted(text);
		ImGui::PopStyleColor();
	}

	// Big title + dim subtitle on the left; returns the header height for aligning right-side buttons.
	float PageHeader(const std::string& title, const std::string& subtitle) {
		const float top = ImGui::GetCursorPosY();
		ImGui::PushFont(nullptr, BaseFontSize() * 1.6f);
		ImGui::TextUnformatted(title.c_str());
		ImGui::PopFont();
		ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetColorU32(ImGuiCol_TextDisabled));
		ImGui::TextWrapped("%s", subtitle.c_str());
		ImGui::PopStyleColor();
		return ImGui::GetCursorPosY() - top - ImGui::GetStyle().ItemSpacing.y;
	}
	// Fills [min,max] with the project's preview image (cropped to cover) or, without one, a colored tile with initials.
	void DrawProjectThumbnail(ImDrawList* dl, ImVec2 min, ImVec2 max, const LauncherProjectEntry& entry,
		const Texture2D* thumbnail, float rounding, float initialsScale, ImDrawFlags corners)
	{
		const float boxW = max.x - min.x;
		const float boxH = max.y - min.y;
		if (thumbnail && thumbnail->IsValid() && thumbnail->GetHeight() > 0.0f && boxH > 0.0f) {
			const float imageAspect = thumbnail->GetWidth() / thumbnail->GetHeight();
			const float boxAspect = boxW / boxH;
			const ImTextureID textureId = static_cast<ImTextureID>(static_cast<intptr_t>(thumbnail->GetHandle()));
			// A portrait capture cropped into a landscape box would show only a thin middle band; pillarbox it like the Game View.
			if (boxAspect > imageAspect * 1.5f) {
				dl->AddRectFilled(min, max, IM_COL32(0, 0, 0, 255), rounding, corners);
				const float imageW = boxH * imageAspect;
				const float x0 = min.x + (boxW - imageW) * 0.5f;
				dl->AddImage(textureId, ImVec2(x0, min.y), ImVec2(x0 + imageW, max.y), ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
				return;
			}
			float u0 = 0.0f, u1 = 1.0f, v0 = 0.0f, v1 = 1.0f;
			if (boxAspect > imageAspect) {
				const float visible = imageAspect / boxAspect;
				v0 = (1.0f - visible) * 0.5f;
				v1 = 1.0f - v0;
			}
			else {
				const float visible = boxAspect / imageAspect;
				u0 = (1.0f - visible) * 0.5f;
				u1 = 1.0f - u0;
			}
			// Texture2D loads flipped (GL convention), so V runs bottom-up.
			dl->AddImageRounded(textureId, min, max, ImVec2(u0, 1.0f - v0), ImVec2(u1, 1.0f - v1), IM_COL32_WHITE, rounding, corners);
			return;
		}

		dl->AddRectFilled(min, max, ProjectThumbColor(entry.Name), rounding, corners);
		const std::string initials = ProjectInitials(entry.Name);
		ImGui::PushFont(nullptr, BaseFontSize() * initialsScale);
		const ImVec2 isz = ImGui::CalcTextSize(initials.c_str());
		dl->AddText(ImVec2(min.x + (boxW - isz.x) * 0.5f, min.y + (boxH - isz.y) * 0.5f),
			IM_COL32_WHITE, initials.c_str());
		ImGui::PopFont();
	}
	// Native folder dialog; returns an empty string when cancelled.
	std::string PickFolder(const std::string& title) {
		const std::optional<std::filesystem::path> picked = Platform::PickFolder({}, title);
		return picked ? Path::ToUtf8(*picked) : std::string();
	}

	// ── Relative Time Formatting ────────────────────────────────────
}
