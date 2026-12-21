#include "UILauncher.hpp"
#include "Core/Platform.hpp"

#include <algorithm>

namespace Funke {
	namespace Glyph = UI::Kit::Icons;

	void UILauncher::Templates(Key parent) {
		auto& search = m_TemplatePageSearch;
		auto& category = m_TemplatePageCategory;
		auto& selection = m_TemplatePageSelectedId;
		{
			auto header = Group(parent, Kind::Row, 52, 8);
			Header(header, FNK_TR("launcher.nav.templates"), Localization::Format("launcher.templates.count",
				std::to_string(m_ProjectTemplates.size()), std::to_string(m_CustomTemplateCount)));
			Button(header, 300, FNK_TR("launcher.templates.create_from_project"), [this] {
				Choices projects;
				for (const auto* project : GetSortedProjectsView()) {
					projects.emplace_back(project->Name + "  —  " + project->Path, [this, entry = *project] { RequestSaveAsTemplate(entry); });
				}
				ProjectChoices(300, std::move(projects));
			}, 196, Tone::Normal, Glyph::Plus, !m_Registry.GetProjects().empty(), FNK_TR("launcher.templates.create_from_project_tooltip"));
		}
		auto toolbar = Group(parent, Kind::Row, 34, 7);
		Search(toolbar, 310, search, FNK_TR("launcher.templates.search_placeholder"));
		auto categories = m_TemplateCategories;
		categories.insert(categories.begin(), FNK_TR("launcher.create.template.all"));
		const auto current = std::find(categories.begin() + 1, categories.end(), category);
		Dropdown(toolbar, 312, categories, current == categories.end() ? 0 : int(current - categories.begin()),
			[&category, categories](int n) { category = n ? categories[n] : ""; }, 144.f, FNK_TR("launcher.template_save.category"));
		Button(toolbar, 313, {}, [this] { RefreshProjectTemplates(); }, 34, Tone::Normal, Glyph::Refresh, true, FNK_TR("launcher.sort.tooltip.refresh"));
		const auto list = Scroll(parent, 314);
		FilterTemplatePage();
		if (m_TemplateFilter->All.empty()) Note(list, FNK_TR(m_TemplateDiscovery.valid() ?
			"launcher.progress.working" : m_ProjectTemplates.empty() ? "launcher.templates.none" : "launcher.templates.no_matches"));
		const int columns = std::max(1, int(m_ContentWidth / 240));
		auto tiles = [&](const std::vector<const ProjectTemplate*>& items, const char* heading) {
			if (items.empty()) return;
			Text(list, FNK_TR(heading), 16, m_Colors.Muted, 24);
			Key line = 0;
			for (size_t i = 0; i < items.size(); ++i) {
				const auto& item = *items[i];
				if (i % columns == 0) line = Group(list, Kind::Row, 193.f, 10);
				const Key id = (std::hash<std::string>{}(item.Id) & 0x0ffffffffffffff0ull) | (1ull << 62);
				auto choose = [&selection, key = item.Id] { selection = key; };
				auto use = [this, key = item.Id] { BeginCreateProjectFromTemplate(key); };
				auto menu = [this, item, choose] {
					choose();
					float x = -1, y = -1;
					m_Document->GetPointer(x, y);
					TemplateMenu(item, x, y);
				};
				Card(line, id, item.DisplayName, selection == item.Id, choose, use, menu);
				const auto body = Group(id, Kind::Column, 0, 7, 9);
				Picture(body, item.DisplayName, Preview(item.PreviewImagePath), 0.f, 103.f);
				auto detail = Group(body, Kind::Row, 0, 4);
				auto text = Group(detail, Kind::Column, 0, 1);
				Text(text, item.DisplayName, 16, 0, 22);
				Text(text, item.Description.empty() ? item.Category : item.Description, 14, m_Colors.Muted);
				Button(detail, id + 1, {}, menu, 34, Tone::Quiet, Glyph::More, true, FNK_TR("launcher.list.more"));
			}
			if (items.size() % columns)
				for (size_t i = items.size() % columns; i < size_t(columns); ++i) Group(line, Kind::Spacer);
		};
		tiles(m_TemplateFilter->BuiltIn, "launcher.templates.section.builtin");
		tiles(m_TemplateFilter->Custom, "launcher.templates.section.custom");
		const auto footer = Group(parent, Kind::Row, 34, 8);
		Button(footer, 316, FNK_TR("launcher.create.template.open_folder"), [this] {
			OpenUserTemplatesFolder();
			if (!m_CreateError.empty()) ShowError(std::exchange(m_CreateError, {}));
		}, 0, Tone::Normal, Glyph::FolderOpen);
		Button(footer, 317, FNK_TR("launcher.templates.new_project"), [this] {
			BeginCreateProjectFromTemplate(m_TemplatePageSelectedId);
		}, 0, Tone::Primary, Glyph::Plus, !selection.empty());
	}

	void UILauncher::TemplateMenu(ProjectTemplate item, float x, float y) {
		Choices choices;
		choices.emplace_back(FNK_TR("launcher.templates.new_project"), [this, item] { BeginCreateProjectFromTemplate(item.Id); });
		if (item.IsUserTemplate) {
			choices.emplace_back(FNK_TR("launcher.templates.edit"), [this, item] { RequestEditTemplate(item); });
			if (!item.SourceProjectPath.empty() && FunkeProject::Validate(item.SourceProjectPath)) {
				choices.emplace_back(FNK_TR("launcher.templates.open_source"), [this, item] { OpenTemplateSourceProject(item); });
				choices.emplace_back(FNK_TR("launcher.templates.refresh"), [this, item] {
					m_PendingRefreshTemplate = item;
					m_RefreshTemplateError.clear();
					m_OpenRefreshTemplatePopup = true;
				});
			}
		}
		choices.emplace_back(FNK_TR(RevealKey), [this, item] {
			if (!Platform::OpenPath(Path::FromUtf8(item.RootDirectory))) ShowError("Cannot open " + item.RootDirectory);
		});
		if (item.IsUserTemplate) choices.emplace_back(FNK_TR("launcher.template_delete.menu"), [this, item] {
			m_PendingDeleteTemplate = item;
			m_DeleteTemplateError.clear();
			m_OpenDeleteTemplatePopup = true;
		});
		Context(x, y, std::move(choices), { Glyph::Plus });
	}

	void UILauncher::TemplatePicker(Key parent, float width) {
		const auto controls = Group(parent, width >= 440 ? Kind::Row : Kind::Column, -1, 8);
		const auto toolbar = Group(controls, Kind::Wrap, -1, 8);
		auto tab = [&](const std::string& label, const std::string& category) {
			const bool active = m_TemplateCategoryFilter == category;
			auto& button = Button(toolbar, ++m_Next, label, [this, category] { m_TemplateCategoryFilter = category; },
				-1, active ? Tone::Primary : Tone::Normal, {}, true, {}, 27);
			button.MinWidth = 41;
			button.Radius = 14;
			if (active) { button.Options |= UI::Selected; button.Style = UI::CustomSelection; }
		};
		tab(FNK_TR("launcher.create.template.all"), {});
		for (const auto& category : m_TemplateCategories) tab(category, category);
		const auto search = Group(controls, Kind::Row, 27, 0, 0, std::min(width, 228.f));
		Search(search, 310, m_NewProjectTemplateSearch, FNK_TR("launcher.templates.search_placeholder"), 27);

		FilterProjectTemplates(m_TemplateCategoryFilter, m_NewProjectTemplateSearch);
		const auto& shown = m_TemplateFilter->All;
		Add(315, parent, Kind::Scroll);
		const auto list = Group(315, Kind::Column, -1, 12);
		m_Tree.MutableNodes().back().WidthPercent = 100;
		const int columns = std::max(1, int((width + 12) / 186));
		const float previewH = (width - (columns - 1) * 12) / columns * 9 / 16;
		Key line = 0;
		for (size_t i = 0; i < shown.size(); ++i) {
			if (i % columns == 0) line = Group(list, Kind::Row, previewH + 38, 12);
			const auto& item = *shown[i];
			const bool selected = item.Id == m_SelectedTemplateId;
			const Key id = (std::hash<std::string>{}(item.Id) & 0x0ffffffffffffff0ull) | (1ull << 62);
			Card(line, id, item.DisplayName, selected, [this, key = item.Id] { m_SelectedTemplateId = key; },
				[] {}, [this, item] {
					float x = 0, y = 0;
					m_Document->GetPointer(x, y);
					TemplateMenu(item, x, y);
				});
			auto& tile = m_Tree.MutableNodes().back();
			tile.Radius = 5;
			const float border = selected ? 1.6f : .8f;
			tile.BorderWidth = border;
			const auto content = Group(id, Kind::Column, 0, 0, border);
			if (selected) {
				auto& surface = m_Tree.MutableNodes().back();
				surface.Background = m_Colors.Canvas;
				surface.BorderWidth = border;
				surface.BorderColor = m_Colors.Accent;
				surface.Radius = 5;
			}
			const auto preview = Group(content, Kind::Stack, previewH - border);
			auto& frame = m_Tree.MutableNodes().back();
			frame.Options = UI::ClipChildren;
			frame.RadiusTopLeft = frame.RadiusTopRight = 4;
			if (const auto texture = Preview(item.PreviewImagePath)) {
				auto& image = Add(0, preview, Kind::Image);
				image.Texture = texture;
				image.Fit = UI::ImageFit::Cover;
			} else Picture(preview, item.DisplayName, 0, 0, previewH - border);
			if (selected) {
				const auto badge = Group(preview, Kind::Stack, 22, 0, 0, 22);
				auto& disc = m_Tree.MutableNodes().back();
				disc.AlignX = 1;
				disc.X = -10;
				disc.Y = 10;
				disc.Background = m_Colors.Primary;
				disc.Radius = 11;
				UI::Kit::AddIcon(m_Tree, ++m_Next, badge, Glyph::Check, 15, 0xffffffff, 3);
			}
			const auto title = Group(content, Kind::Row, 0, 8);
			Group(title, Kind::Spacer, 0, 0, 0, 2);
			Text(title, item.DisplayName, 17);
			if (item.IsUserTemplate) Chip(title, FNK_TR("launcher.create.template.custom"));
		}
		if (shown.size() % columns)
			for (size_t i = shown.size() % columns; i < size_t(columns); ++i) Group(line, Kind::Spacer);
		if (shown.empty()) Note(list, FNK_TR(m_TemplateDiscovery.valid() ? "launcher.progress.working" : "launcher.templates.no_matches"));
		Group(list, Kind::Spacer, 1);
		const auto help = Group(list, Kind::Column, -1, 1);
		Text(help, FNK_TR(m_CustomTemplateCount ? "launcher.create.template.manage_hint" : "launcher.create.template.hint"),
			13.5f, m_Colors.Muted, 0, true);
		Button(help, 316, FNK_TR("launcher.create.template.open_folder"), [this] {
			OpenUserTemplatesFolder();
			if (!m_CreateError.empty()) ShowError(std::exchange(m_CreateError, {}));
		}, -1, Tone::Normal, UIEditor::EditorIcons::Get("open_folder", 15, Glyph::FolderOpen), true, {}, 27).MinWidth = 156;
	}

	void UILauncher::NewProject(Key parent) {
		const auto head = Group(parent, Kind::Row, 49, 12);
		auto& back = Button(head, 320, {}, [this] { EndCreateProject(); }, 32, Tone::Normal, Glyph::ChevronLeft,
			!m_IsCreating, FNK_TR("launcher.create.back"), 32);
		back.AlignY = 0;
		back.Radius = 16;
		const auto title = Group(head, Kind::Column, 48);
		Text(title, FNK_TR("launcher.create.title"), 24, 0, 28);
		Text(title, FNK_TR("launcher.create.subtitle"), 15, m_Colors.Muted, 20);
		const bool narrow = m_ContentWidth < 560;
		const float formWidth = narrow ? m_ContentWidth : std::clamp(m_ContentWidth * .38f, 258.f, 365.f);
		const auto area = Group(parent, Kind::Row, 0, 18);
		if (!narrow) {
			const auto picker = Group(area, Kind::Column, 0, 15);
			if (m_IsCreating) m_Tree.MutableNodes().back().Options = UI::Disabled;
			TemplatePicker(picker, m_ContentWidth - formWidth - 18);
		}
		const auto form = Group(area, Kind::Column, 0, 10, 16, formWidth);
		auto& box = m_Tree.MutableNodes().back();
		box.Background = m_Colors.Card;
		box.Radius = 11;
		box.BorderColor = m_Colors.Border;
		box.BorderWidth = 1;
		Add(321, form, Kind::Scroll);
		const auto body = Group(321, Kind::Column, -1, 5);
		m_Tree.MutableNodes().back().WidthPercent = 100;
		if (m_IsCreating) m_Tree.MutableNodes().back().Options |= UI::Disabled;
		const auto* item = GetSelectedTemplate();
		if (narrow && !m_ProjectTemplates.empty()) {
			std::vector<std::string> names;
			int n = 0;
			for (const auto& t : m_ProjectTemplates) {
				if (item == &t) n = int(names.size());
				names.push_back(t.DisplayName);
			}
			Dropdown(body, 322, names, n, [this](int i) { m_SelectedTemplateId = m_ProjectTemplates[i].Id; }, 0, FNK_TR("launcher.nav.templates"));
		}
		if (item) {
			const float height = std::min((formWidth - 32) * 9 / 16, std::max(90.f, (m_Height - 190) * .34f));
			Picture(body, item->DisplayName, Preview(item->PreviewImagePath), 0, height);
			Group(body, Kind::Spacer, 1);
			Text(body, item->DisplayName, 19, 0, 21);
			Text(body, item->Description, 15.2f, m_Colors.Muted, 0, true);
			if (!item->Modules.empty()) {
				const auto chips = Group(body, Kind::Wrap, -1, 6);
				for (auto module : item->Modules) {
					if (module.starts_with("Funke.")) module.erase(0, 6);
					if (module.starts_with("Scripting.")) module.erase(0, 10);
					Chip(chips, module == "CSharp" ? "C#" : module);
				}
			}
		} else Note(body, FNK_TR(m_TemplateDiscovery.valid() ? "launcher.progress.working" : "launcher.create.template.none"));
		Group(body, Kind::Spacer, 1);
		auto& divider = Add(0, body, Kind::Box);
		divider.Height = 1;
		divider.Background = m_Colors.Border;
		InputBox(body, ProjectNameField, m_NewProjectName, FNK_TR("launcher.create.project_name"), false, 27);
		if (m_FocusNewProjectName) { m_Focus = ProjectNameField; m_FocusNewProjectName = false; }
		Group(body, Kind::Spacer, 2);
		InputBox(body, ProjectLocationField, m_NewProjectLocation, FNK_TR("launcher.create.location"), true, 27);
		const auto dir = LauncherSettings::ApplyDirectoryNameConvention(m_NewProjectName, m_Settings.DirectoryConvention);
		const auto path = Path::Combine(m_NewProjectLocation, dir);
		const bool valid = FunkeProject::IsValidProjectName(m_NewProjectName) && FunkeProject::IsValidProjectName(dir);
		const auto now = std::chrono::steady_clock::now();
		if (path != m_NewProjectCheckedPath || now - m_NewProjectPathCheckedAt > std::chrono::seconds(1)) {
			m_NewProjectPathCheckedAt = now;
			m_NewProjectCheckedPath = path;
			std::error_code ec;
			m_NewProjectPathExists = valid && *m_NewProjectLocation && std::filesystem::exists(Path::FromUtf8(path), ec);
		}
		if (!valid && *m_NewProjectName) Note(body, FNK_TR("launcher.create.error.invalid_name"), m_Colors.Error);
		else if (m_NewProjectPathExists && !m_IsCreating) Note(body, FNK_TR("launcher.create.error.exists"), m_Colors.Error);
		else Text(body, path, 13.5f, m_Colors.Muted, 18);
		Group(body, Kind::Spacer, 2);
		auto& git = Add(326, body, Kind::Toggle, FNK_TR("launcher.create.init_git"));
		git.Height = 16;
		git.Value = m_NewProjectInitializeGit ? 1.f : 0.f;
		m_Handlers[326] = [this](const UI::Event& e) { if (e.Type == UI::EventType::Change) m_NewProjectInitializeGit = e.Value > .5f; };
		Text(body, FNK_TR("launcher.create.init_git.tooltip"), 13.5f, m_Colors.Muted, 0, true);
		Note(body, m_CreateError, m_Colors.Error);
		if (m_IsCreating) Progress(form, m_CreateTask);
		auto footer = Group(form, Kind::Row, 34, 8);
		Button(footer, 327, FNK_TR("launcher.create.cancel"), [this] { EndCreateProject(); }, (formWidth - 40) * .37f, Tone::Normal, {}, !m_IsCreating);
		const bool canCreate = valid && *m_NewProjectLocation && !m_NewProjectPathExists && !m_IsCreating && !m_TemplateDiscovery.valid();
		Button(footer, 328, FNK_TR("launcher.create.create_button"), [this] { m_CreateRequested = true; },
			0, Tone::Primary, Glyph::Plus, canCreate);
		// Validate the latest edits even when text and Enter arrive in the same frame.
		if (m_CreateRequested && canCreate) {
			StartCreateProjectAsync(m_NewProjectName, m_NewProjectLocation, dir, m_NewProjectInitializeGit,
				item ? std::optional<ProjectTemplate>(*item) : std::nullopt);
		}
	}
}
