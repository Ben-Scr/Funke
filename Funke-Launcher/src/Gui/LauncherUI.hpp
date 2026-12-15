#pragma once

#include "Gui/Icons.hpp"
#include "Gui/NavigationIcon.hpp"
#include <imgui.h>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	class Texture2D;
	struct LauncherProjectEntry;
	struct ProjectTemplate;
}

namespace Funke::LauncherUI {
	struct LauncherPalette {
		ImU32 LogoTint;
		ImU32 Sidebar;
		ImU32 SidebarBorder;
		NavigationColors Navigation;
		ImU32 Card;
		ImU32 CardHover;
		ImU32 CardSelected;
		ImU32 CardBorder;
		ImU32 Chip;
		ImU32 Accent;
		ImU32 Primary;
		ImU32 PrimaryHover;
		ImU32 AccentSoft;
		ImU32 AccentText;
		ImU32 TextDim;
		ImU32 Danger;
		ImU32 DangerHover;
		ImVec4 Error;
		ImVec4 Warning;
	};

	enum class FooterTone { Accent, Danger };

	LauncherPalette GetLauncherPalette();
	float BaseFontSize();
	float IconButtonWidth(const std::string& label);
	bool AccentButtonWithIcon(Icons::Type icon, const std::string& label, ImVec2 size);
	bool MoreButton(const char* id, float size);
	bool BeginContextMenu(const char* id);
	void EndContextMenu();
	void ContextMenuSeparator();
	bool ContextAction(Icons::Type icon, const std::string& label);
	bool ProjectInfoAction(const LauncherProjectEntry& entry, const Texture2D* thumbnail);
	ImU32 ProjectThumbColor(std::string_view name);
	std::string ProjectInitials(std::string_view name);
	void DrawTemplateTitle(ImDrawList* dl, ImVec2 min, ImVec2 max, float fontScale,
		const ProjectTemplate& projectTemplate, const LauncherPalette& pal);
	float DrawChipRightAligned(ImDrawList* dl, float right, float centerY, const char* text, const LauncherPalette& pal);
	bool SidebarNavItem(const char* id, NavigationIcon icon, const std::string& label, bool active, const LauncherPalette& pal);
	bool ViewModeButton(const char* id, bool grid, bool active, const LauncherPalette& pal);
	void FormSection(const std::string& title);
	void BeginFormRow(const std::string& label, const std::string& description = {}, bool responsive = false);
	void EndFormRow();
	void BeginSettingsSection(const char* id, const std::string& title);
	bool ToggleSwitch(const char* id, bool* value, const LauncherPalette& pal);
	int DialogFooter(std::initializer_list<std::string> labels, int primary, bool primaryEnabled = true,
		FooterTone tone = FooterTone::Accent);

	// Modal card inside the launcher window, over the dimmed page. Returns false while closed; pair an open one with EndDialog().
	// closeRequested turns true on the header's close button or Escape; leave it null for dialogs that must be answered.
	bool BeginDialog(const char* popupId, const std::string& title, float widthEm, bool* closeRequested = nullptr);
	void EndDialog();
	// Scrolls once the dialog would outgrow the launcher window, so the footer stays visible.
	void BeginDialogBody(const char* id, int footerRows = 1);
	void EndDialogBody();
	// Stacked form field: small dim label, then the cursor on a full-width item.
	void FieldLabel(const std::string& label);
	// Dim label column, value column; the row is one frame high so trailing buttons line up.
	void InfoRowLabel(const std::string& label, float labelWidth);
	// Single line, cut from the front ("...\Projects\Game") so the end of a path stays readable.
	void TextTailEllipsis(const std::string& text, float maxWidth, ImU32 color);
	// Rounded pills that wrap to the next line; draws at the cursor and advances it.
	void ChipFlow(const std::vector<std::string>& labels, float maxWidth, const LauncherPalette& pal);
	// Dim path in a recessed well, cut from the front when it doesn't fit.
	void PathWell(const std::string& path);
	// Thin rounded progress bar with the stage text underneath.
	void ProgressLine(float progress, const std::string& stage);
	bool BackButton(const char* id, const std::string& tooltip);
	// Frame with a magnifier glyph and the input inside it; returns true when the text changed.
	bool SearchField(const char* id, const std::string& hint, std::string& text, float width);
	void CenteredText(const char* text, ImU32 color);
	float PageHeader(const std::string& title, const std::string& subtitle);
	void DrawProjectThumbnail(ImDrawList* dl, ImVec2 min, ImVec2 max, const LauncherProjectEntry& entry, const Texture2D* thumbnail, float rounding, float initialsScale, ImDrawFlags corners = ImDrawFlags_RoundCornersAll);
	std::string PickFolder(const std::string& title);
}
