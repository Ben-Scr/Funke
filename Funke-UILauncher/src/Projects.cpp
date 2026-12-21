#include "UILauncher.hpp"
#include "Core/Platform.hpp"

#include <SDL3/SDL_clipboard.h>
#include <algorithm>

namespace Funke {
	namespace Glyph = UI::Kit::Icons;

	void UILauncher::Projects(Key parent) {
		const auto& projects = GetSortedProjectsView();
		const bool narrow = m_ContentWidth < 540;
		const Key header = narrow ? parent : Group(parent, Kind::Row, 52, 9);
		Header(header, FNK_TR("launcher.nav.projects"), projects.size() == 1 ? FNK_TR("launcher.projects.count_one") :
			Localization::Format("launcher.projects.count", std::to_string(projects.size())));
		const Key actions = narrow ? Group(parent, Kind::Row, 34, 8) : header;
		Button(actions, 200, FNK_TR("launcher.action.open_existing"), [this] { BrowseForExistingProject(); },
			narrow ? 0.f : 154.f, Tone::Normal, Glyph::FolderOpen, true, FNK_TR("launcher.action.open_existing_tooltip"));
		Button(actions, 201, FNK_TR("launcher.action.new_blank"), [this] { BeginCreateProject(); },
			narrow ? 0.f : 150.f, Tone::Primary, Glyph::Plus);
		if (m_PrerequisiteProbe.valid() && m_PrerequisiteProbe.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
			m_Prerequisites = m_PrerequisiteProbe.get();
		auto warning = [&](Key id, const char* message, const char* url) {
			auto row = Group(parent, Kind::Row, 36, 8);
			Text(row, FNK_TR(message), 14, m_Colors.Error);
			Button(row, id, FNK_TR("launcher.prereq.download"), [url] { Platform::OpenUrl(url); }, 100);
		};
		if (m_Prerequisites.Checked && !m_Prerequisites.DotNetSdk)
			warning(202, "launcher.prereq.dotnet_missing", k_DotNetSdkDownloadUrl);
		if (m_Prerequisites.NativeDevelopment && !m_Prerequisites.MsvcBuildTools)
			warning(203, "launcher.prereq.msvc_missing", k_MsvcBuildToolsDownloadUrl);

		const auto toolbar = Group(parent, Kind::Row, 34, 7);
		Search(toolbar, 210, m_LauncherSearch, FNK_TR("launcher.search.projects_placeholder"));
		const auto controls = m_ContentWidth < 430 ? Group(parent, Kind::Row, 34, 6) : toolbar;
		Dropdown(controls, 212, { FNK_TR("launcher.sort.mode.last_opened"), FNK_TR("launcher.sort.mode.name"),
			FNK_TR("launcher.sort.mode.created") }, int(m_Settings.Sort), [this](int value) {
				m_Settings.Sort = SortMode(value);
				m_Settings.Save();
			}, narrow ? 116.f : 154.f, FNK_TR("launcher.sort.label"));
		Button(controls, 213, {}, [this] { m_Settings.SortReverse = !m_Settings.SortReverse; m_Settings.Save(); },
			34, Tone::Normal, UIEditor::EditorIcons::Get(m_Settings.SortReverse ? "arrow_up" : "arrow_down", 18), true,
			FNK_TR(m_Settings.SortReverse ? "launcher.sort.tooltip.ascending" : "launcher.sort.tooltip.descending"));
		Button(controls, 214, {}, [this] { RefreshProjectsList(); }, 34, Tone::Normal, Glyph::Refresh, true, FNK_TR("launcher.sort.tooltip.refresh"));
		const bool grid = m_Settings.ProjectView == ProjectViewMode::Grid;
		for (bool tile : { false, true }) {
			Button(controls, tile ? 216 : 215, {}, [this, tile] {
				m_Settings.ProjectView = tile ? ProjectViewMode::Grid : ProjectViewMode::List;
				m_Settings.Save();
			}, 34, tile == grid ? Tone::Selected : Tone::Normal, tile ? Glyph::Grid : Glyph::List, true,
				FNK_TR(tile ? "launcher.view.grid" : "launcher.view.list"));
		}

		const auto& shown = m_ProjectView.Filter(m_LauncherSearch);
		if (shown.empty()) {
			Group(parent, Kind::Spacer);
			Text(parent, FNK_TR(projects.empty() ? "launcher.list.empty.title" : "launcher.asset_library.empty"),
				19, 0, 30, false, UI::TextAlign::Center);
			if (projects.empty()) Text(parent, FNK_TR("launcher.list.empty.subtitle"), 15, m_Colors.Muted, 28, false, UI::TextAlign::Center);
			Group(parent, Kind::Spacer);
			return;
		}
		const auto list = Scroll(parent, grid ? 221 : 220, 9);
		const int columns = grid ? std::max(1, int(m_ContentWidth / 225)) : 1;
		const float height = grid ? 221.f : 60.f;
		UI::ScrollMetrics metrics;
		m_Document->GetScroll(grid ? 221 : 220, metrics);
		const int first = std::max(0, int(metrics.Offset / (height + 9)) - 2);
		const int end = first + int(m_Height / (height + 9)) + 6;
		Key line = 0;
		for (size_t i = 0; i < shown.size(); ++i) {
			const int rowIndex = int(i) / columns;
			if (i % columns == 0) line = Group(list, Kind::Row, height, 10);
			if (rowIndex < first || rowIndex > end) continue;
			const auto entry = *shown[i];
			const Key id = (std::hash<std::string>{}(entry.Path) & 0x0ffffffffffffff0ull) | (1ull << 61);
			const bool selected = entry.Path == m_SelectedProjectPath;
			auto choose = [this, entry] { m_SelectedProjectPath = entry.Path; };
			auto open = [this, entry, choose] { choose(); OpenProject(entry); };
			auto menu = [this, entry, choose] {
				choose();
				float x = -1, y = -1;
				m_Document->GetPointer(x, y);
				ProjectMenu(entry, x, y);
			};
			Card(line, id, entry.Name, selected, choose, open, menu);
			const auto& card = GetProjectCard(entry);
			const auto body = Group(id, grid ? Kind::Column : Kind::Row, 0, grid ? 5.f : 13.f, 10);
			if (selected) {
				// Paint the outline above the button's hover feedback.
				auto& surface = m_Tree.MutableNodes().back();
				surface.Radius = 9;
				surface.Background = m_Colors.Canvas;
				surface.BorderColor = m_Colors.Accent;
				surface.BorderWidth = 1;
			}
			if (grid || m_ContentWidth >= 390) Picture(body, entry.Name, Preview(card.ThumbnailPath), grid ? 0.f : 71.f, grid ? 109.f : 40.f);
			const auto identity = Group(body, Kind::Column, grid ? 46.f : 0.f, 1, 0, 0, 0, entry.Path);
			Text(identity, entry.Name, 17);
			Text(identity, entry.Path, 15, m_Colors.Muted);
			const auto hovered = m_Document->Hovered();
			const bool showActions = grid || selected || (hovered >= id && hovered <= id + 3) || m_Document->Focused() == id;
			if (!grid && m_ContentWidth > (showActions ? 640 : 480)) {
				const auto metadata = Group(body, Kind::Row, 0, 6, 0, -1);
				Chip(metadata, GetProjectSizeDisplayText(entry));
				Chip(metadata, card.RelativeTime);
			}
			const auto details = Group(body, Kind::Row, grid ? 34.f : 0.f, 6, 0, grid ? 0.f : -1.f);
			if (grid && m_ContentWidth / columns > 300) Chip(details, GetProjectSizeDisplayText(entry));
			if (showActions) {
				Button(details, id + 1, FNK_TR("launcher.list.open"), open, grid ? 0.f : 74.f,
					Tone::Primary, UIEditor::EditorIcons::Get("pen", 15, Glyph::Pen), true, {}, 27);
				Button(details, id + 2, {}, [this, entry, choose] { choose(); ExecuteProject(entry); },
					27, Tone::Normal, UIEditor::EditorIcons::Get("play", 15, Glyph::Play), true, FNK_TR("launcher.context.execute_project"), 27);
			}
			Button(details, id + 3, {}, menu, 27, Tone::Normal, Glyph::More, true, FNK_TR("launcher.list.more"), 27);
			if (i == 0 && m_AutomationDialog == "project-menu") {
				UI::Rect r;
				if (m_Document->GetBounds(id, r)) {
					m_AutomationDialog.clear();
					ProjectMenu(entry, r.X + 80, r.Y + 25);
				}
			}

		}
		if (shown.size() % columns) {
			for (size_t i = shown.size() % columns; i < size_t(columns); ++i) Group(line, Kind::Spacer);
		}
	}

	void UILauncher::ProjectMenu(LauncherProjectEntry entry, float x, float y) {
		m_SelectedProjectPath = entry.Path;
		Context(x, y, {
			{ FNK_TR("launcher.info.title"), [this, entry] { m_PendingInfoProject = entry; m_OpenInfoPopup = true; } },
			{ FNK_TR("launcher.context.open_in_editor"), [this, entry] { OpenProject(entry); } },
			{ FNK_TR("launcher.context.execute_project"), [this, entry] { ExecuteProject(entry); } },
			{},
			{ FNK_TR(RevealKey), [this, entry] { OpenProjectInExplorer(entry); } },
			{ FNK_TR("launcher.context.copy_path"), [entry] { SDL_SetClipboardText(entry.Path.c_str()); } },
			{},
			{ FNK_TR("launcher.context.rename"), [this, entry] { RequestProjectRename(entry); } },
			{ FNK_TR("launcher.context.duplicate"), [this, entry] { RequestProjectDuplicate(entry); } },
			{ FNK_TR("launcher.context.save_as_template"), [this, entry] { RequestSaveAsTemplate(entry); } },
			{},
			{ FNK_TR("launcher.context.remove_from_list"), [this, entry] { RemoveProjectFromList(entry); } },
			{ FNK_TR("launcher.context.delete_project"), [this, entry] { RequestProjectDelete(entry); } }
		}, { Glyph::Info, Glyph::Layout, Glyph::Play, Glyph::FolderOpen, Glyph::Link, Glyph::Pen,
			Glyph::Copy, Glyph::Save, Glyph::Minus, Glyph::Trash });
	}
}
