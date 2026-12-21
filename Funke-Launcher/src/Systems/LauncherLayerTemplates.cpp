#include "Systems/LauncherLayer.hpp"
#include "Gui/ViewportTooltip.hpp"
#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Platform.hpp"
#include "Utils/CaseInsensitiveSearch.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <unordered_set>

namespace Funke {
	using namespace LauncherUI;

	static void BeginTemplateRows(ImGuiListClipper& clipper, const std::vector<const ProjectTemplate*>& items,
		const std::string& selectedId, size_t columns, float stride) {
		clipper.Begin(static_cast<int>((items.size() + columns - 1) / columns), stride);
		// Keep the selected tile's popup and overlay controls alive when scrolling.
		if (!ImGui::IsAnyItemActive() && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)) return;
		const auto selected = std::find_if(items.begin(), items.end(),
			[&](const auto* item) { return item->Id == selectedId; });
		if (selected != items.end())
			clipper.IncludeItemByIndex(static_cast<int>((selected - items.begin()) / columns));
	}

	static void TemplateTooltip(const ProjectTemplate& projectTemplate) {
		if (!ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) return;
		EditorRuntime::ShowTooltip(projectTemplate.Description.empty() ? projectTemplate.DisplayName
			: projectTemplate.DisplayName + "\n" + projectTemplate.Description);
	}

	void LauncherLayer::RenderTemplatePicker() {
		const LauncherPalette pal = GetLauncherPalette();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();
		const float startX = ImGui::GetCursorPosX();
		const float availW = ImGui::GetContentRegionAvail().x;

		if (m_TemplateDiscovery.valid()) {
			ImGui::TextDisabled("%s", FNK_TR("launcher.progress.working").c_str());
			return;
		}
		if (m_ProjectTemplates.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
			ImGui::TextWrapped("%s", FNK_TR("launcher.create.template.none").c_str());
			ImGui::PopStyleColor();
			return;
		}

		// Category tabs come from the templates themselves, so a "2.5D" template adds its own tab.
		const float rowTop = ImGui::GetCursorPosY();
		auto categoryTab = [&](const std::string& label, const std::string& value) {
			const bool active = m_TemplateCategoryFilter == value;
			ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ImGui::GetFrameHeight() * 0.5f);
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(em * 0.9f, style.FramePadding.y));
			ImGui::PushStyleColor(ImGuiCol_Button, active ? pal.Primary : pal.Chip);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? pal.PrimaryHover : pal.CardHover);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, active ? pal.Primary : ImGui::GetColorU32(ImGuiCol_ButtonActive));
			ImGui::PushStyleColor(ImGuiCol_Text, active ? IM_COL32_WHITE : ImGui::GetColorU32(ImGuiCol_Text));
			if (ImGui::Button((label + "##TemplateCategory").c_str())) {
				m_TemplateCategoryFilter = value;
			}
			ImGui::PopStyleColor(4);
			ImGui::PopStyleVar(2);
		};
		categoryTab(FNK_TR("launcher.create.template.all"), "");
		for (const std::string& category : m_TemplateCategories) {
			ImGui::SameLine();
			categoryTab(category, category);
		}

		// Search shares the tab row when there is room, else it drops below.
		ImGui::SameLine();
		const float tabsRight = ImGui::GetCursorPosX();
		const float searchW = std::round(std::min(em * 15.0f, availW));
		if (startX + availW - tabsRight >= searchW + em) {
			ImGui::SetCursorPos(ImVec2(startX + availW - searchW, rowTop));
		}
		else {
			ImGui::NewLine();
		}
		SearchField("##NewProjectTemplateSearch", FNK_TR("launcher.templates.search_placeholder"), m_NewProjectTemplateSearch,
			std::min(searchW, ImGui::GetContentRegionAvail().x));
		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));

		FilterProjectTemplates(m_TemplateCategoryFilter, m_NewProjectTemplateSearch);
		const auto& shown = m_TemplateFilter->All;

		ImGui::BeginChild("##NewProjectTemplateGrid", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
		const float gap = std::round(em * 0.8f);
		const float listW = ImGui::GetContentRegionAvail().x;
		const int columns = std::max(1, static_cast<int>((listW + gap) / (em * 11.5f + gap)));
		const float tileW = std::floor((listW - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
		const float previewH = std::round(tileW * 9.0f / 16.0f);
		const float pad = std::round(em * 0.7f);
		const float tileH = previewH + std::round(em * 2.5f);
		const float rounding = std::round(em * 0.3f);
		ImDrawList* dl = ImGui::GetWindowDrawList();

		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGuiListClipper clipper;
		BeginTemplateRows(clipper, shown, m_SelectedTemplateId, columns, tileH + gap);
		while (clipper.Step()) for (size_t i = size_t(clipper.DisplayStart) * columns;
			i < std::min(shown.size(), size_t(clipper.DisplayEnd) * columns); ++i) {
			const ProjectTemplate& projectTemplate = *shown[i];
			const size_t col = i % static_cast<size_t>(columns);
			const size_t row = i / static_cast<size_t>(columns);
			ImGui::PushID(projectTemplate.Id.c_str());

			const ImVec2 p0(origin.x + col * (tileW + gap), origin.y + row * (tileH + gap));
			const ImVec2 p1(p0.x + tileW, p0.y + tileH);
			ImGui::SetCursorScreenPos(p0);
			const bool activated = ImGui::InvisibleButton("##TemplateTile", ImVec2(tileW, tileH), ImGuiButtonFlags_EnableNav);
			const bool focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
			TemplateTooltip(projectTemplate);
			const bool hovered = ImGui::IsItemHovered();
			if (activated || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
				m_SelectedTemplateId = projectTemplate.Id;
			}
			if (projectTemplate.IsUserTemplate && BeginContextMenu("##TemplateTileCtx")) {
				if (ContextAction(Icons::Type::FileManager, FNK_TR("launcher.context.open_in_explorer"))) {
					if (!Platform::OpenPath(Path::FromUtf8(projectTemplate.RootDirectory))) {
						m_CreateError = "Failed to open the template folder";
					}
				}
				if (ContextAction(Icons::Type::Delete, FNK_TR("launcher.template_delete.menu"))) {
					m_PendingDeleteTemplate = projectTemplate;
					m_DeleteTemplateError.clear();
					m_OpenDeleteTemplatePopup = true;
				}
				EndContextMenu();
			}

			const bool selected = projectTemplate.Id == m_SelectedTemplateId;
			dl->AddRectFilled(p0, p1, selected ? pal.CardSelected : hovered ? pal.CardHover : pal.Card, rounding);
			const LauncherProjectEntry tileEntry{ projectTemplate.DisplayName, projectTemplate.RootDirectory };
			DrawProjectThumbnail(dl, p0, ImVec2(p1.x, p0.y + previewH), tileEntry,
				projectTemplate.PreviewImagePath.empty() ? nullptr : GetCachedImage(projectTemplate.PreviewImagePath),
				rounding, 2.0f, ImDrawFlags_RoundCornersTop);
			dl->AddRect(p0, p1, selected ? pal.Accent : pal.CardBorder, rounding, 0, selected ? 2.0f : 1.0f);
			if (focused) {
				dl->AddRect(p0, p1, ImGui::GetColorU32(ImGuiCol_NavCursor), rounding, 0, 3.0f);
			}

			// Selection badge: accent disc with a check, top-right of the preview.
			if (selected) {
				const float r = std::round(em * 0.75f);
				const ImVec2 c(p1.x - pad - r, p0.y + pad + r);
				dl->AddCircleFilled(c, r, pal.Primary);
				const ImVec2 check[3] = { ImVec2(c.x - r * 0.42f, c.y + r * 0.02f), ImVec2(c.x - r * 0.1f, c.y + r * 0.34f),
					ImVec2(c.x + r * 0.45f, c.y - r * 0.3f) };
				dl->AddPolyline(check, 3, IM_COL32_WHITE, ImDrawFlags_None, std::max(1.5f, em * 0.13f));
			}

			DrawTemplateTitle(dl, ImVec2(p0.x + pad, p0.y + previewH), ImVec2(p1.x - pad, p1.y), 1.1f, projectTemplate, pal);

			ImGui::PopID();
		}
		const size_t rows = (shown.size() + columns - 1) / static_cast<size_t>(columns);
		ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + rows * (tileH + gap)));
		ImGui::Dummy(ImVec2(0.0f, 0.0f));

		if (shown.empty()) {
			ImGui::Dummy(ImVec2(0.0f, em * 2.0f));
			CenteredText(FNK_TR("launcher.templates.no_matches").c_str(), pal.TextDim);
		}

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
		ImGui::TextWrapped("%s", FNK_TR(m_CustomTemplateCount != 0
			? "launcher.create.template.manage_hint" : "launcher.create.template.hint").c_str());
		ImGui::PopStyleColor();
		ImGui::PopFont();
		const std::string folderLabel = FNK_TR("launcher.create.template.open_folder");
		if (Icons::ButtonWithIcon(Icons::Type::OpenFolder, folderLabel.c_str(),
			ImVec2(IconButtonWidth(folderLabel), ImGui::GetFrameHeight()), true)) {
			OpenUserTemplatesFolder();
		}
		ImGui::EndChild();
	}

	void LauncherLayer::RenderDeleteTemplatePopup() {
		constexpr const char* k_DeleteTemplateId = "###LauncherDeleteTemplate";
		if (m_OpenDeleteTemplatePopup) {
			ImGui::OpenPopup(k_DeleteTemplateId);
			m_OpenDeleteTemplatePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_DeleteTemplateId, FNK_TR("launcher.template_delete.title"), 30.0f, &close)) {
			return;
		}
		if (!m_PendingDeleteTemplate.has_value()) {
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		BeginDialogBody("##DeleteTemplateBody");
		ImGuiDialog::Message("##Confirmation", Localization::Format("launcher.template_delete.message",
			m_PendingDeleteTemplate->DisplayName).c_str());
		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1f));
		PathWell(m_PendingDeleteTemplate->RootDirectory);
		if (!m_DeleteTemplateError.empty()) {
			ImGui::Spacing();
			ImGuiDialog::Error("##DeleteTemplateError", m_DeleteTemplateError.c_str(), GetLauncherPalette().Error, FNK_TR("common.copy_details").c_str());
		}
		EndDialogBody();

		const int clicked = DialogFooter({ FNK_TR("launcher.template_delete.cancel"),
			FNK_TR("launcher.template_delete.confirm") }, 1, true, FooterTone::Danger);
		if (clicked == 1) {
			if (ProjectTemplates::DeleteUserTemplate(*m_PendingDeleteTemplate, &m_DeleteTemplateError)) {
				m_PendingDeleteTemplate.reset();
				RefreshProjectTemplates();
				ImGui::CloseCurrentPopup();
			}
		}
		else if (clicked == 0 || close) {
			m_PendingDeleteTemplate.reset();
			ImGui::CloseCurrentPopup();
		}
		EndDialog();
	}

	void LauncherLayer::RenderSaveTemplatePopup() {
		constexpr const char* k_SaveTemplateId = "###LauncherSaveTemplate";
		if (m_OpenSaveTemplatePopup) {
			ImGui::OpenPopup(k_SaveTemplateId);
			m_OpenSaveTemplatePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_SaveTemplateId, FNK_TR("launcher.template_save.title"), 32.0f, &close)) {
			return;
		}
		if (!m_PendingTemplateProject.has_value()) {
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		auto subtitle = [&](const std::string& text) {
			ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
			ImGui::TextUnformatted(text.c_str());
			ImGui::PopStyleColor();
			ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		};

		if (m_SavedTemplate.has_value()) {
			BeginDialogBody("##SavedTemplateBody");
			subtitle(Localization::Format("launcher.template_save.saved", m_SavedTemplate->DisplayName));
			PathWell(m_SavedTemplate->RootDirectory);
			EndDialogBody();
			const int clicked = DialogFooter({ FNK_TR("launcher.template_save.close"),
				FNK_TR("launcher.template_save.use_now") }, 1);
			if (clicked >= 0 || close) {
				const std::string templateId = m_SavedTemplate->Id;
				m_SavedTemplate.reset();
				m_PendingTemplateProject.reset();
				ImGui::CloseCurrentPopup();
				if (clicked == 1) {
					BeginCreateProjectFromTemplate(templateId);
				}
			}
			EndDialog();
			return;
		}

		BeginDialogBody("##SaveTemplateBody");
		subtitle(Localization::Format("launcher.template_save.subtitle", m_PendingTemplateProject->Name));

		ImGui::BeginDisabled(m_IsSavingTemplate);
		FieldLabel(FNK_TR("launcher.template_save.name"));
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::InputText("##TemplateName", m_TemplateNameBuffer, sizeof(m_TemplateNameBuffer), ImGuiInputTextFlags_AutoSelectAll);

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		FieldLabel(FNK_TR("launcher.template_save.description"));
		ImGui::InputText("##TemplateDescription", m_TemplateDescriptionBuffer, sizeof(m_TemplateDescriptionBuffer));

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		FieldLabel(FNK_TR("launcher.template_save.category"));
		ImGui::InputTextWithHint("##TemplateCategory", FNK_TR("launcher.template_save.category_hint").c_str(),
			m_TemplateCategoryBuffer, sizeof(m_TemplateCategoryBuffer));
		ImGui::EndDisabled();

		if (m_IsSavingTemplate) {
			RenderTemplateTaskProgress(m_SaveTemplateTask);
		}
		if (!m_SaveTemplateError.empty()) {
			ImGui::Spacing();
			ImGuiDialog::Error("##SaveTemplateError", m_SaveTemplateError.c_str(), pal.Error, FNK_TR("common.copy_details").c_str());
		}

		std::string trimmedName = m_TemplateNameBuffer;
		while (!trimmedName.empty() && trimmedName.back() == ' ') trimmedName.pop_back();
		while (!trimmedName.empty() && trimmedName.front() == ' ') trimmedName.erase(trimmedName.begin());
		const bool canSave = !trimmedName.empty() && !m_IsSavingTemplate;
		EndDialogBody();

		ImGui::BeginDisabled(m_IsSavingTemplate);
		const int clicked = DialogFooter({ FNK_TR("launcher.template_save.cancel"),
			FNK_TR("launcher.template_save.save_button") }, 1, canSave);
		ImGui::EndDisabled();
		if (clicked == 1 && canSave) {
			m_SaveTemplateError.clear();
			m_IsSavingTemplate = true;
			StartTemplateTask(m_SaveTemplateTask, [projectRoot = m_PendingTemplateProject->Path,
				info = ProjectTemplateCreateInfo{ trimmedName, m_TemplateDescriptionBuffer, m_TemplateCategoryBuffer }](
					ProjectTemplate& outTemplate, std::string& outError, const ProjectTemplates::ProgressCallback& progress) {
				return ProjectTemplates::CreateFromProject(projectRoot, info, outTemplate, &outError, {}, progress);
			});
		}
		// The snapshot can't be aborted half-way, so the dialog stays until the worker is done.
		else if ((clicked == 0 || close) && !m_IsSavingTemplate) {
			m_PendingTemplateProject.reset();
			ImGui::CloseCurrentPopup();
		}
		EndDialog();
	}

	void LauncherLayer::RenderTemplateTaskProgress(TemplateTaskState& task) {
		std::string stage;
		float progress = 0.0f;
		{
			std::scoped_lock lock(task.Mutex);
			stage = task.Stage;
			progress = task.Progress;
		}
		ImGui::Spacing();
		ProgressLine(progress, stage);
	}

	void LauncherLayer::RenderTemplatesTab() {
		const LauncherPalette pal = GetLauncherPalette();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();
		const float startX = ImGui::GetCursorPosX();
		const float availW = ImGui::GetContentRegionAvail().x;

		if (m_TemplateDiscovery.valid()) {
			PageHeader(FNK_TR("launcher.nav.templates"), FNK_TR("launcher.progress.working"));
			return;
		}
		const std::string countText = Localization::Format("launcher.templates.count",
			std::to_string(m_ProjectTemplates.size()), std::to_string(m_CustomTemplateCount));
		PageHeader(FNK_TR("launcher.nav.templates"), countText);
		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));

		// Toolbar: search + refresh, then the category filter chips.
		const float frameH = ImGui::GetFrameHeight();
		SearchField("##TemplateSearch", FNK_TR("launcher.templates.search_placeholder"), m_TemplatePageSearch,
			availW - frameH - style.ItemSpacing.x);
		ImGui::SameLine();
		if (Icons::IconButton("##TemplatesRefresh", Icons::Type::Refresh, ImVec2(frameH, frameH))) {
			RefreshProjectTemplates();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.sort.tooltip.refresh").c_str());
		}

		auto categoryChip = [&](const std::string& label, const std::string& value) {
			const bool active = m_TemplatePageCategory == value;
			ImGui::PushStyleColor(ImGuiCol_Button, active ? pal.Primary : pal.Chip);
			ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? pal.PrimaryHover : pal.CardHover);
			ImGui::PushStyleColor(ImGuiCol_ButtonActive, active ? pal.Primary : ImGui::GetColorU32(ImGuiCol_ButtonActive));
			ImGui::PushStyleColor(ImGuiCol_Text, active ? IM_COL32_WHITE : ImGui::GetColorU32(ImGuiCol_Text));
			if (ImGui::Button((label + "##TemplatePageCategory").c_str())) {
				m_TemplatePageCategory = value;
			}
			ImGui::PopStyleColor(4);
		};
		categoryChip(FNK_TR("launcher.create.template.all"), "");
		for (const std::string& category : m_TemplateCategories) {
			ImGui::SameLine();
			categoryChip(category, category);
		}
		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));

		FilterTemplatePage();
		const auto& customTemplates = m_TemplateFilter->Custom;
		const auto& builtInTemplates = m_TemplateFilter->BuiltIn;

		const float buttonH = std::round(frameH + em * 0.35f);
		ImGui::BeginChild("##TemplateList", ImVec2(0.0f, -buttonH - style.ItemSpacing.y), ImGuiChildFlags_None);
		if (!builtInTemplates.empty()) {
			FormSection(FNK_TR("launcher.templates.section.builtin"));
			RenderTemplateTiles(builtInTemplates);
		}
		if (!customTemplates.empty()) {
			FormSection(FNK_TR("launcher.templates.section.custom"));
			RenderTemplateTiles(customTemplates);
		}
		if (builtInTemplates.empty() && customTemplates.empty()) {
			ImGui::TextDisabled("%s", FNK_TR(m_ProjectTemplates.empty() ? "launcher.templates.none" : "launcher.templates.no_matches").c_str());
		}

		ImGui::Spacing();
		const std::string fromProjectLabel = FNK_TR("launcher.templates.create_from_project");
		const std::string folderLabel = FNK_TR("launcher.create.template.open_folder");
		const float fromProjectW = IconButtonWidth(fromProjectLabel);
		const float folderW = IconButtonWidth(folderLabel);
		const bool fitBoth = fromProjectW + style.ItemSpacing.x + folderW <= ImGui::GetContentRegionAvail().x;
		if (Icons::ButtonWithIcon(Icons::Type::Plus, fromProjectLabel.c_str(), ImVec2(fromProjectW, frameH), true)) {
			ImGui::OpenPopup("##TemplateSourcePicker");
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.templates.create_from_project_tooltip").c_str());
		}
		ImGui::SetNextWindowSizeConstraints(ImVec2(em * 16.0f, 0.0f), ImVec2(em * 28.0f, em * 22.0f));
		if (ImGui::BeginPopup("##TemplateSourcePicker")) {
			const auto& projects = GetSortedProjectsView();
			if (projects.empty()) {
				ImGui::TextDisabled("%s", FNK_TR("launcher.templates.no_projects").c_str());
			}
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(projects.size()));
			while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
				const auto* entry = projects[static_cast<size_t>(i)];
				ImGui::PushID(entry->Path.c_str());
				if (ImGui::Selectable(entry->Name.c_str())) {
					RequestSaveAsTemplate(*entry);
				}
				if (ImGui::IsItemHovered()) {
					EditorRuntime::ShowTooltip(entry->Path.c_str());
				}
				ImGui::PopID();
			}
			ImGui::EndPopup();
		}
		if (fitBoth) ImGui::SameLine();
		if (Icons::ButtonWithIcon(Icons::Type::OpenFolder, folderLabel.c_str(), ImVec2(folderW, frameH), true)) {
			OpenUserTemplatesFolder();
		}
		ImGui::EndChild();

		const std::string newLabel = FNK_TR("launcher.templates.new_project");
		const float newW = IconButtonWidth(newLabel);
		ImGui::SetCursorPosX(startX + std::max(0.0f, availW - newW));
		ImGui::BeginDisabled(m_TemplatePageSelectedId.empty());
		if (AccentButtonWithIcon(Icons::Type::Plus, newLabel, ImVec2(newW, buttonH))) {
			m_PendingNewProjectTemplateId = m_TemplatePageSelectedId;
		}
		ImGui::EndDisabled();

		// m_ProjectTemplates must not be rediscovered while the tiles still point into it.
		if (m_PendingNewProjectTemplateId.has_value()) {
			const std::string templateId = std::move(*m_PendingNewProjectTemplateId);
			m_PendingNewProjectTemplateId.reset();
			BeginCreateProjectFromTemplate(templateId);
		}
	}

	void LauncherLayer::RenderTemplateTiles(const std::vector<const ProjectTemplate*>& templates) {
		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		const float gap = std::round(em * 0.8f);
		const float listW = ImGui::GetContentRegionAvail().x;
		const int columns = std::max(1, static_cast<int>((listW + gap) / (em * 14.0f + gap)));
		const float tileW = std::floor((listW - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
		const float previewH = std::round(tileW * 9.0f / 16.0f);
		const float pad = std::round(em * 0.75f);
		const float tileH = previewH + std::round(em * 3.1f);
		const float rounding = std::round(em * 0.3f);
		ImDrawList* dl = ImGui::GetWindowDrawList();

		const ImVec2 origin = ImGui::GetCursorScreenPos();
		ImGuiListClipper clipper;
		BeginTemplateRows(clipper, templates, m_TemplatePageSelectedId, columns, tileH + gap);
		while (clipper.Step()) for (size_t i = size_t(clipper.DisplayStart) * columns;
			i < std::min(templates.size(), size_t(clipper.DisplayEnd) * columns); ++i) {
			const ProjectTemplate& projectTemplate = *templates[i];
			const size_t col = i % static_cast<size_t>(columns);
			const size_t row = i / static_cast<size_t>(columns);
			ImGui::PushID(projectTemplate.Id.c_str());

			const ImVec2 p0(origin.x + col * (tileW + gap), origin.y + row * (tileH + gap));
			const ImVec2 p1(p0.x + tileW, p0.y + tileH);
			ImGui::SetCursorScreenPos(p0);
			ImGui::SetNextItemAllowOverlap();
			const bool activated = ImGui::InvisibleButton("##TemplateTile", ImVec2(tileW, tileH), ImGuiButtonFlags_EnableNav);
			const bool focused = ImGui::IsItemFocused() && ImGui::GetIO().NavVisible;
			TemplateTooltip(projectTemplate);
			const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
			// Same as the project tiles: keep the actions submitted while one of them is held.
			const bool showActions = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem
				| ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
			if (activated || ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
				m_TemplatePageSelectedId = projectTemplate.Id;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				m_PendingNewProjectTemplateId = projectTemplate.Id;
			}
			if (BeginContextMenu("##TemplateTileCtx")) {
				RenderTemplateContextMenu(projectTemplate);
				EndContextMenu();
			}

			const bool selected = m_TemplatePageSelectedId == projectTemplate.Id;
			dl->AddRectFilled(p0, p1, selected ? pal.CardSelected : hovered ? pal.CardHover : pal.Card, rounding);
			const LauncherProjectEntry tileEntry{ projectTemplate.DisplayName, projectTemplate.RootDirectory };
			DrawProjectThumbnail(dl, p0, ImVec2(p1.x, p0.y + previewH), tileEntry,
				projectTemplate.PreviewImagePath.empty() ? nullptr : GetCachedImage(projectTemplate.PreviewImagePath),
				rounding, 2.0f, ImDrawFlags_RoundCornersTop);
			dl->AddRect(p0, p1, selected ? pal.Accent : pal.CardBorder, rounding, 0, selected ? 1.5f : 1.0f);

			if (focused) {
				dl->AddRect(p0, p1, ImGui::GetColorU32(ImGuiCol_NavCursor), rounding, 0, 3.0f);
			}

			DrawTemplateTitle(dl, ImVec2(p0.x + pad, p0.y + previewH), ImVec2(p1.x - pad, p1.y), 1.1f, projectTemplate, pal);

			if (showActions || selected) {
				const float bh = ImGui::GetFrameHeight();
				const float by = p0.y + previewH - bh - pad * 0.6f;
				const float right = p1.x - pad * 0.6f - bh;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (MoreButton("##More", bh)) {
					m_TemplatePageSelectedId = projectTemplate.Id;
					ImGui::OpenPopup("##TemplateTileCtx");
				}
				if (ImGui::IsItemHovered()) {
					EditorRuntime::ShowTooltip(FNK_TR("launcher.list.more").c_str());
				}
			}

			ImGui::PopID();
		}
		const size_t rows = (templates.size() + columns - 1) / static_cast<size_t>(columns);
		ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + rows * (tileH + gap)));
		ImGui::Dummy(ImVec2(0.0f, 0.0f));
	}

	void LauncherLayer::RenderTemplateContextMenu(const ProjectTemplate& projectTemplate) {
		if (ContextAction(Icons::Type::Plus, FNK_TR("launcher.templates.new_project"))) {
			m_PendingNewProjectTemplateId = projectTemplate.Id;
		}
		ContextMenuSeparator();

		if (projectTemplate.IsUserTemplate) {
			if (ContextAction(Icons::Type::Pen, FNK_TR("launcher.templates.edit"))) {
				RequestEditTemplate(projectTemplate);
			}
			const bool hasSource = !projectTemplate.SourceProjectPath.empty()
				&& FunkeProject::Validate(projectTemplate.SourceProjectPath);
			if (!hasSource) ImGui::BeginDisabled();
			if (ContextAction(Icons::Type::PlayOutline, FNK_TR("launcher.templates.open_source"))) {
				OpenTemplateSourceProject(projectTemplate);
			}
			if (ContextAction(Icons::Type::Refresh, FNK_TR("launcher.templates.refresh"))) {
				m_PendingRefreshTemplate = projectTemplate;
				m_RefreshTemplateError.clear();
				m_OpenRefreshTemplatePopup = true;
			}
			if (!hasSource) ImGui::EndDisabled();
			if (!hasSource && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
				EditorRuntime::ShowTooltip(FNK_TR("launcher.templates.refresh_unavailable").c_str());
			}
			ContextMenuSeparator();
		}

		if (ContextAction(Icons::Type::FileManager, FNK_TR("launcher.context.open_in_explorer"))) {
			if (!Platform::OpenPath(Path::FromUtf8(projectTemplate.RootDirectory))) {
				ShowError("Failed to open the template folder");
			}
		}
		if (projectTemplate.IsUserTemplate
			&& ContextAction(Icons::Type::Delete, FNK_TR("launcher.template_delete.menu"))) {
			m_PendingDeleteTemplate = projectTemplate;
			m_DeleteTemplateError.clear();
			m_OpenDeleteTemplatePopup = true;
		}
	}

	void LauncherLayer::RenderEditTemplatePopup() {
		constexpr const char* k_EditTemplateId = "###LauncherEditTemplate";
		if (m_OpenEditTemplatePopup) {
			ImGui::OpenPopup(k_EditTemplateId);
			m_OpenEditTemplatePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_EditTemplateId, FNK_TR("launcher.template_edit.title"), 32.0f, &close)) {
			return;
		}
		if (!m_PendingEditTemplate.has_value()) {
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		BeginDialogBody("##EditTemplateBody");
		ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
		ImGui::TextUnformatted(FNK_TR("launcher.template_edit.subtitle").c_str());
		ImGui::PopStyleColor();
		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));

		FieldLabel(FNK_TR("launcher.template_save.name"));
		if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
		ImGui::InputText("##EditTemplateName", m_EditTemplateNameBuffer, sizeof(m_EditTemplateNameBuffer), ImGuiInputTextFlags_AutoSelectAll);

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		FieldLabel(FNK_TR("launcher.template_save.description"));
		ImGui::InputText("##EditTemplateDescription", m_EditTemplateDescriptionBuffer, sizeof(m_EditTemplateDescriptionBuffer));

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		FieldLabel(FNK_TR("launcher.template_save.category"));
		ImGui::InputTextWithHint("##EditTemplateCategory", FNK_TR("launcher.template_save.category_hint").c_str(),
			m_EditTemplateCategoryBuffer, sizeof(m_EditTemplateCategoryBuffer));

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		FieldLabel(FNK_TR("launcher.template_edit.source"));
		{
			const float folderW = ImGui::GetFrameHeight();
			const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - folderW - gap);
			ImGui::InputTextWithHint("##EditTemplateSource", FNK_TR("launcher.template_edit.source_hint").c_str(),
				m_EditTemplateSourceBuffer, sizeof(m_EditTemplateSourceBuffer));
			ImGui::SameLine(0.0f, gap);
			if (Icons::IconButton("##BrowseTemplateSource", Icons::Type::OpenFolder, ImVec2(folderW, folderW))) {
				if (const std::string picked = PickFolder(FNK_TR("launcher.template_edit.source")); !picked.empty()) {
					std::snprintf(m_EditTemplateSourceBuffer, sizeof(m_EditTemplateSourceBuffer), "%s", picked.c_str());
				}
			}
			if (ImGui::IsItemHovered()) EditorRuntime::ShowTooltip(FNK_TR("launcher.settings.browse").c_str());
		}

		const std::string sourcePath = m_EditTemplateSourceBuffer;
		const bool sourceValid = sourcePath.empty() || FunkeProject::Validate(sourcePath);
		if (!sourceValid) {
			ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
			ImGui::PushStyleColor(ImGuiCol_Text, pal.Warning);
			ImGui::TextUnformatted(FNK_TR("launcher.template_edit.source_invalid").c_str());
			ImGui::PopStyleColor();
			ImGui::PopFont();
		}
		if (!m_EditTemplateError.empty()) {
			ImGui::Spacing();
			ImGuiDialog::Error("##EditTemplateError", m_EditTemplateError.c_str(), pal.Error, FNK_TR("common.copy_details").c_str());
		}

		std::string trimmedName = m_EditTemplateNameBuffer;
		while (!trimmedName.empty() && trimmedName.back() == ' ') trimmedName.pop_back();
		while (!trimmedName.empty() && trimmedName.front() == ' ') trimmedName.erase(trimmedName.begin());
		EndDialogBody();
		const int clicked = DialogFooter({ FNK_TR("launcher.template_edit.cancel"), FNK_TR("launcher.template_edit.save") },
			1, !trimmedName.empty() && sourceValid);
		if (clicked == 1 && !trimmedName.empty() && sourceValid) {
			ProjectTemplate updated;
			if (ProjectTemplates::UpdateUserTemplate(*m_PendingEditTemplate,
				{ trimmedName, m_EditTemplateDescriptionBuffer, m_EditTemplateCategoryBuffer }, sourcePath,
				updated, &m_EditTemplateError)) {
				m_PendingEditTemplate.reset();
				RefreshProjectTemplates();
				ImGui::CloseCurrentPopup();
			}
		}
		else if (clicked == 0 || close) {
			m_PendingEditTemplate.reset();
			ImGui::CloseCurrentPopup();
		}
		EndDialog();
	}

	void LauncherLayer::RenderRefreshTemplatePopup() {
		constexpr const char* k_RefreshTemplateId = "###LauncherRefreshTemplate";
		if (m_OpenRefreshTemplatePopup) {
			ImGui::OpenPopup(k_RefreshTemplateId);
			m_OpenRefreshTemplatePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_RefreshTemplateId, FNK_TR("launcher.template_refresh.title"), 32.0f, &close)) {
			return;
		}
		if (m_CloseRefreshTemplatePopup || !m_PendingRefreshTemplate.has_value()) {
			m_CloseRefreshTemplatePopup = false;
			m_PendingRefreshTemplate.reset();
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		const ProjectTemplate& projectTemplate = *m_PendingRefreshTemplate;
		BeginDialogBody("##RefreshTemplateBody");
		ImGuiDialog::Message("##Confirmation", Localization::Format("launcher.template_refresh.message", projectTemplate.DisplayName).c_str());
		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.1f));
		if (!projectTemplate.SourceProjectPath.empty()) PathWell(projectTemplate.SourceProjectPath);
		ImGui::PushStyleColor(ImGuiCol_Text, GetLauncherPalette().TextDim);
		ImGui::TextUnformatted(FNK_TR("launcher.template_refresh.note").c_str());
		ImGui::PopStyleColor();

		if (m_IsRefreshingTemplate) {
			RenderTemplateTaskProgress(m_RefreshTemplateTask);
		}
		if (!m_RefreshTemplateError.empty()) {
			ImGui::Spacing();
			ImGuiDialog::Error("##RefreshTemplateError", m_RefreshTemplateError.c_str(), GetLauncherPalette().Error, FNK_TR("common.copy_details").c_str());
		}
		EndDialogBody();

		ImGui::BeginDisabled(m_IsRefreshingTemplate);
		const int clicked = DialogFooter({ FNK_TR("launcher.template_refresh.cancel"),
			FNK_TR("launcher.template_refresh.confirm") }, 1, !m_IsRefreshingTemplate);
		ImGui::EndDisabled();
		if (clicked == 1 && !m_IsRefreshingTemplate) {
			m_RefreshTemplateError.clear();
			m_IsRefreshingTemplate = true;
			StartTemplateTask(m_RefreshTemplateTask, [projectTemplate](ProjectTemplate& outTemplate, std::string& outError,
				const ProjectTemplates::ProgressCallback& progress) {
				return ProjectTemplates::RefreshFromSourceProject(projectTemplate, outTemplate, &outError, progress);
			});
		}
		// Rewriting the template can't be aborted half-way, so the dialog stays until the worker is done.
		else if ((clicked == 0 || close) && !m_IsRefreshingTemplate) {
			m_PendingRefreshTemplate.reset();
			ImGui::CloseCurrentPopup();
		}
		EndDialog();
	}

}
