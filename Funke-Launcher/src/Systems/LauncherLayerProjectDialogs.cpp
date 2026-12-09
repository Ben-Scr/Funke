#include "Systems/LauncherLayer.hpp"
#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"
#include "Utils/Timer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Funke {
	using namespace LauncherUI;

	void LauncherLayer::BeginCreateProject() {
		SaveProjectDefaults();
		if (m_ActivePage != LauncherPage::NewProject) {
			m_CreateReturnPage = m_ActivePage;
		}
		m_ActivePage = LauncherPage::NewProject;
		// A creation started earlier keeps running when the user wanders off; show it again instead of resetting the form.
		if (m_IsCreating) return;

		m_CreateError.clear();
		m_NewProjectTemplateSearch.clear();
		m_FocusNewProjectName = true;
		// Pre-fill the name so a one-click "Create" works — matches Unity Hub / Godot defaults.
		std::snprintf(m_NewProjectName, sizeof(m_NewProjectName), "%s",
			FNK_TR("launcher.create.default_project_name").c_str());
		// Re-snap the location: the user may have changed the default in settings since OnAttach.
		const std::string defaultLocation = m_Settings.DefaultProjectsLocation.empty()
			? FunkeProject::GetDefaultProjectsDir()
			: m_Settings.DefaultProjectsLocation;
		std::snprintf(m_NewProjectLocation, sizeof(m_NewProjectLocation), "%s",
			defaultLocation.c_str());

		RefreshProjectTemplates();
	}

	void LauncherLayer::EndCreateProject() {
		if (m_ActivePage == LauncherPage::NewProject) {
			m_ActivePage = m_CreateReturnPage;
		}
	}

	void LauncherLayer::RenderRenameProjectPopup() {
		constexpr const char* k_RenameId = "###LauncherRenameProject";

		if (m_OpenRenamePopup) {
			ImGui::OpenPopup(k_RenameId);
			m_OpenRenamePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_RenameId, FNK_TR("launcher.rename.title"), 28.0f, &close)) {
			return;
		}
		if (!m_PendingRenameProject.has_value()) {
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		FieldLabel(FNK_TR("launcher.rename.new_name"));
		if (ImGui::IsWindowAppearing()) {
			ImGui::SetKeyboardFocusHere();
		}
		const bool submitted = ImGui::InputText("##RenameField", m_RenameBuffer,
			sizeof(m_RenameBuffer), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);

		const std::string trimmed = m_RenameBuffer;
		const bool canCommit = FunkeProject::IsValidProjectName(trimmed);

		const int action = DialogFooter({ FNK_TR("launcher.rename.cancel"), FNK_TR("launcher.rename.save") }, 1, canCommit);
		if ((action == 1 || submitted) && canCommit) {
			if (m_Registry.RenameProject(m_PendingRenameProject->Path, trimmed)) {
				m_Registry.Save();
			}
			m_PendingRenameProject.reset();
			ImGui::CloseCurrentPopup();
		}
		else if (action == 0 || close) {
			m_PendingRenameProject.reset();
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}


	void LauncherLayer::RequestProjectDuplicate(const LauncherProjectEntry& entry) {
		m_PendingDuplicateProject = entry;
		m_DuplicateError.clear();
		// Prefill "<Name> Copy" into the source's parent directory so the common
		// case (a sibling copy) needs no edits.
		const std::string suggested = entry.Name + " Copy";
		std::snprintf(m_DuplicateNameBuffer, sizeof(m_DuplicateNameBuffer), "%s", suggested.c_str());
		const std::filesystem::path parent = std::filesystem::path(entry.Path).parent_path();
		std::snprintf(m_DuplicateLocationBuffer, sizeof(m_DuplicateLocationBuffer), "%s", parent.string().c_str());
		m_OpenDuplicatePopup = true;
	}

	void LauncherLayer::RenderDuplicateProjectPopup() {
		constexpr const char* k_DuplicateId = "###LauncherDuplicateProject";

		if (m_OpenDuplicatePopup) {
			ImGui::OpenPopup(k_DuplicateId);
			m_OpenDuplicatePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_DuplicateId, FNK_TR("launcher.duplicate.title"), 32.0f, &close)) {
			return;
		}

		// Closed from PollDuplicateProjectTask once the worker succeeds.
		if (m_CloseDuplicatePopup || !m_PendingDuplicateProject.has_value()) {
			m_CloseDuplicatePopup = false;
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		const LauncherPalette pal = GetLauncherPalette();
		BeginDialogBody("##DuplicateBody");
		ImGui::BeginDisabled(m_IsDuplicating);
		FieldLabel(FNK_TR("launcher.duplicate.new_name"));
		if (ImGui::IsWindowAppearing()) {
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::InputText("##DuplicateName", m_DuplicateNameBuffer, sizeof(m_DuplicateNameBuffer), ImGuiInputTextFlags_AutoSelectAll);

		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.2f));
		FieldLabel(FNK_TR("launcher.duplicate.location"));
		{
			const float folderW = ImGui::GetFrameHeight();
			const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - folderW - gap);
			ImGui::InputText("##DuplicateLocation", m_DuplicateLocationBuffer, sizeof(m_DuplicateLocationBuffer));
			ImGui::SameLine(0.0f, gap);
			if (Icons::IconButton("##BrowseDuplicateLocation", Icons::Type::OpenFolder, ImVec2(folderW, folderW))) {
				if (const std::string picked = PickFolder(FNK_TR("launcher.duplicate.location")); !picked.empty()) {
					std::snprintf(m_DuplicateLocationBuffer, sizeof(m_DuplicateLocationBuffer), "%s", picked.c_str());
				}
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", FNK_TR("launcher.settings.browse").c_str());
		}
		ImGui::EndDisabled();

		const std::string directoryName = LauncherSettings::ApplyDirectoryNameConvention(m_DuplicateNameBuffer, m_Settings.DirectoryConvention);
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		TextTailEllipsis(Path::Combine(m_DuplicateLocationBuffer, directoryName), ImGui::GetContentRegionAvail().x, pal.TextDim);
		ImGui::PopFont();

		if (!m_DuplicateError.empty()) {
			ImGui::Spacing();
			ImGuiDialog::Error("##DuplicateError", m_DuplicateError.c_str(), pal.Error, FNK_TR("common.copy_details").c_str());
		}

		if (m_IsDuplicating) {
			std::string stage;
			float progress = 0.0f;
			{
				std::scoped_lock lock(m_DuplicateTask.Mutex);
				stage = m_DuplicateTask.Stage;
				progress = m_DuplicateTask.Progress;
			}
			ImGui::Spacing();
			ProgressLine(progress, stage);
		}

		EndDialogBody();
		const bool canDuplicate = FunkeProject::IsValidProjectName(m_DuplicateNameBuffer)
			&& FunkeProject::IsValidProjectName(directoryName) && !m_IsDuplicating;
		ImGui::BeginDisabled(m_IsDuplicating);
		const int action = DialogFooter({ FNK_TR("launcher.duplicate.cancel"),
			FNK_TR("launcher.duplicate.duplicate_button") }, 1, canDuplicate);
		ImGui::EndDisabled();
		if (action == 1 && canDuplicate) {
			StartDuplicateProjectAsync(m_PendingDuplicateProject->Path,
				std::string(m_DuplicateNameBuffer), std::string(m_DuplicateLocationBuffer), directoryName);
		}
		// The copy can't be aborted half-way, so the dialog stays until the worker is done.
		if ((action == 0 || close) && !m_IsDuplicating) {
			m_PendingDuplicateProject.reset();
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}

	void LauncherLayer::RenderDeleteProjectPopups() {
		constexpr const char* k_DeleteId = "###LauncherDeleteProject";
		constexpr const char* k_DeleteFinalId = "###LauncherDeleteProjectFinal";

		if (m_OpenDeleteConfirmPopup) {
			ImGui::OpenPopup(k_DeleteId);
			m_OpenDeleteConfirmPopup = false;
		}
		if (m_OpenDeleteFinalConfirmPopup) {
			ImGui::OpenPopup(k_DeleteFinalId);
			m_OpenDeleteFinalConfirmPopup = false;
		}

		const LauncherPalette pal = GetLauncherPalette();
		// Both steps show the same project card so it is obvious what is about to go.
		auto projectCard = [&](const LauncherProjectEntry& entry) {
			const float em = ImGui::GetFontSize();
			ImGui::Dummy(ImVec2(0.0f, em * 0.15f));
			const float pad = std::round(em * 0.6f);
			const float cardH = std::round(em * 3.6f);
			const float thumbH = cardH - pad * 2.0f;
			const float thumbW = std::round(thumbH * 16.0f / 9.0f);
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			const ImVec2 p1(p0.x + ImGui::GetContentRegionAvail().x, p0.y + cardH);
			ImDrawList* dl = ImGui::GetWindowDrawList();
			dl->AddRectFilled(p0, p1, ImGui::GetColorU32(ImGuiCol_FrameBg, 0.6f), em * 0.5f);
			DrawProjectThumbnail(dl, ImVec2(p0.x + pad, p0.y + pad), ImVec2(p0.x + pad + thumbW, p0.y + pad + thumbH),
				entry, GetProjectThumbnail(entry.Path), em * 0.35f, 1.0f);
			const float textX = p0.x + pad * 2.0f + thumbW;
			const float lineH = ImGui::GetTextLineHeight();
			ImGui::SetCursorScreenPos(ImVec2(textX, p0.y + (cardH - lineH * 2.0f) * 0.5f));
			ImGui::BeginGroup();
			TextTailEllipsis(entry.Name, p1.x - pad - textX, ImGui::GetColorU32(ImGuiCol_Text));
			ImGui::SetCursorScreenPos(ImVec2(textX, p0.y + (cardH - lineH * 2.0f) * 0.5f + lineH));
			TextTailEllipsis(entry.Path, p1.x - pad - textX, pal.TextDim);
			ImGui::EndGroup();
			ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
			ImGui::Dummy(ImVec2(p1.x - p0.x, 0.0f));
		};

		bool close = false;
		if (BeginDialog(k_DeleteId, FNK_TR("launcher.delete.title"), 32.0f, &close)) {
			if (!m_PendingDeleteProject.has_value()) {
				ImGui::CloseCurrentPopup();
				EndDialog();
				return;
			}

			const LauncherProjectEntry& entry = *m_PendingDeleteProject;
			BeginDialogBody("##DeleteBody");
			ImGuiDialog::Message("##Confirmation", Localization::Format("launcher.delete.message", entry.Name).c_str());
			ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
			ImGui::TextUnformatted(FNK_TR("launcher.delete.body").c_str());
			ImGui::PopStyleColor();
			projectCard(entry);
			EndDialogBody();

			const int action = DialogFooter({ FNK_TR("launcher.delete.cancel"), FNK_TR("launcher.delete.continue") }, 1);
			if (action == 1) {
				m_OpenDeleteFinalConfirmPopup = true;
				ImGui::CloseCurrentPopup();
			}
			else if (action == 0 || close) {
				m_PendingDeleteProject.reset();
				ImGui::CloseCurrentPopup();
			}

			EndDialog();
		}

		if (BeginDialog(k_DeleteFinalId, FNK_TR("launcher.delete_final.title"), 32.0f, &close)) {
			if (!m_PendingDeleteProject.has_value()) {
				ImGui::CloseCurrentPopup();
				EndDialog();
				return;
			}

			const LauncherProjectEntry& entry = *m_PendingDeleteProject;
			BeginDialogBody("##DeleteFinalBody");
			ImGuiDialog::Message("##Confirmation", Localization::Format("launcher.delete_final.message", entry.Name).c_str());
			ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
			ImGui::TextUnformatted(FNK_TR("launcher.delete_final.body").c_str());
			ImGui::PopStyleColor();
			projectCard(entry);

			if (!m_DeleteError.empty()) {
				ImGui::Spacing();
				ImGuiDialog::Error("##DeleteError", m_DeleteError.c_str(), pal.Error, FNK_TR("common.copy_details").c_str());
			}
			EndDialogBody();

			const int action = DialogFooter({ FNK_TR("launcher.delete.cancel"), FNK_TR("launcher.delete_final.confirm") },
				1, true, FooterTone::Danger);
			if (action == 1 && DeleteProjectFromDisk(entry)) {
				m_PendingDeleteProject.reset();
				ImGui::CloseCurrentPopup();
			}
			else if (action == 0 || close) {
				m_PendingDeleteProject.reset();
				m_DeleteError.clear();
				ImGui::CloseCurrentPopup();
			}

			EndDialog();
		}
	}


	void LauncherLayer::RenderNewProjectPage() {
		const float em = ImGui::GetFontSize();
		const float startX = ImGui::GetCursorPosX();
		const float availW = ImGui::GetContentRegionAvail().x;

		// Header: back button on the title's line, then the title block.
		const float headerTop = ImGui::GetCursorPosY();
		ImGui::PushFont(nullptr, BaseFontSize() * 1.6f);
		const float titleLineH = ImGui::GetTextLineHeight();
		ImGui::PopFont();
		const float backSize = std::round(ImGui::GetFrameHeight() + em * 0.35f);
		ImGui::SetCursorPosY(headerTop + std::max(0.0f, (titleLineH - backSize) * 0.5f));
		ImGui::BeginDisabled(m_IsCreating);
		bool leave = BackButton("##NewProjectBack", FNK_TR("launcher.create.back"));
		ImGui::EndDisabled();

		ImGui::SetCursorPos(ImVec2(startX + backSize + em * 0.8f, headerTop));
		ImGui::BeginGroup();
		PageHeader(FNK_TR("launcher.create.title"), FNK_TR("launcher.create.subtitle"));
		ImGui::EndGroup();
		ImGui::SetCursorPos(ImVec2(startX, std::max(ImGui::GetCursorPosY(), headerTop + backSize) + em * 0.6f));

		// Two columns: the template gallery takes the slack, the details + form column keeps a readable width.
		const float gap = std::round(em * 1.2f);
		const float detailsW = std::round(std::clamp(availW * 0.38f, em * 17.0f, em * 24.0f));
		const float pickerW = std::max(em * 8.0f, availW - detailsW - gap);

		ImGui::BeginChild("##NewProjectTemplates", ImVec2(pickerW, 0.0f), ImGuiChildFlags_None,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::BeginDisabled(m_IsCreating);
		RenderTemplatePicker();
		ImGui::EndDisabled();
		ImGui::EndChild();

		ImGui::SameLine(0.0f, gap);
		RenderNewProjectForm(detailsW);

		if (!m_IsCreating && !ImGui::IsAnyItemActive()
			&& !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)
			&& ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
			leave = true;
		}
		if (leave) EndCreateProject();
	}

	void LauncherLayer::RenderNewProjectForm(float width) {
		const LauncherPalette pal = GetLauncherPalette();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();

		ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.Card);
		ImGui::PushStyleColor(ImGuiCol_Border, pal.CardBorder);
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, std::round(em * 0.7f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(em * 1.1f), std::round(em * 1.1f)));
		ImGui::BeginChild("##NewProjectDetails", ImVec2(width, 0.0f),
			ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor(2);

		const std::string directoryName = LauncherSettings::ApplyDirectoryNameConvention(m_NewProjectName, m_Settings.DirectoryConvention);
		const std::string targetPath = Path::Combine(m_NewProjectLocation, directoryName);
		const bool nameValid = FunkeProject::IsValidProjectName(m_NewProjectName) && FunkeProject::IsValidProjectName(directoryName);

		// Stat the target at most about once a second; the worker checks again before it creates anything.
		const auto now = std::chrono::steady_clock::now();
		if (targetPath != m_NewProjectCheckedPath || now - m_NewProjectPathCheckedAt > std::chrono::seconds(1)) {
			m_NewProjectCheckedPath = targetPath;
			m_NewProjectPathCheckedAt = now;
			std::error_code ec;
			m_NewProjectPathExists = nameValid && m_NewProjectLocation[0] != '\0'
				&& std::filesystem::exists(Path::FromUtf8(targetPath), ec) && !ec;
		}
		const bool targetTaken = m_NewProjectPathExists && !m_IsCreating;
		const bool canCreate = nameValid && !targetTaken && m_NewProjectLocation[0] != '\0' && !m_IsCreating;

		const float buttonH = std::round(ImGui::GetFrameHeight() + em * 0.45f);
		float footerH = buttonH + em * 0.9f;
		if (m_IsCreating) {
			footerH += em * 0.35f + ImGui::GetTextLineHeight() + style.ItemSpacing.y * 2.0f;
		}

		ImGui::BeginChild("##NewProjectFormBody", ImVec2(0.0f, -footerH), ImGuiChildFlags_None);
		const float bodyW = ImGui::GetContentRegionAvail().x;
		ImDrawList* dl = ImGui::GetWindowDrawList();

		// What you get: the selected template's preview, name, description and modules.
		if (const ProjectTemplate* selected = GetSelectedTemplate()) {
			const float previewH = std::round(std::min(bodyW * 9.0f / 16.0f, std::max(em * 6.0f, ImGui::GetWindowHeight() * 0.34f)));
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			const LauncherProjectEntry previewEntry{ selected->DisplayName, selected->RootDirectory };
			DrawProjectThumbnail(dl, p0, ImVec2(p0.x + bodyW, p0.y + previewH), previewEntry,
				selected->PreviewImagePath.empty() ? nullptr : GetCachedImage(selected->PreviewImagePath),
				std::round(em * 0.5f), 2.4f);
			dl->AddRect(p0, ImVec2(p0.x + bodyW, p0.y + previewH), pal.CardBorder, std::round(em * 0.5f));
			ImGui::Dummy(ImVec2(bodyW, previewH));
			ImGui::Dummy(ImVec2(0.0f, em * 0.15f));

			// Name with the chips right-aligned on the same line.
			ImGui::PushFont(nullptr, BaseFontSize() * 1.25f);
			const float nameH = ImGui::GetTextLineHeight();
			ImGui::PopFont();
			const ImVec2 namePos = ImGui::GetCursorScreenPos();
			float chipsLeft = namePos.x + bodyW;
			ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
			if (!selected->Category.empty()) {
				chipsLeft = DrawChipRightAligned(dl, chipsLeft, namePos.y + nameH * 0.5f, selected->Category.c_str(), pal) - em * 0.4f;
			}
			if (selected->IsUserTemplate) {
				chipsLeft = DrawChipRightAligned(dl, chipsLeft, namePos.y + nameH * 0.5f,
					FNK_TR("launcher.create.template.custom").c_str(), pal) - em * 0.4f;
			}
			ImGui::PopFont();
			dl->PushClipRect(namePos, ImVec2(std::max(namePos.x, chipsLeft), namePos.y + nameH), true);
			ImGui::PushFont(nullptr, BaseFontSize() * 1.25f);
			dl->AddText(namePos, ImGui::GetColorU32(ImGuiCol_Text), selected->DisplayName.c_str());
			ImGui::PopFont();
			dl->PopClipRect();
			ImGui::Dummy(ImVec2(bodyW, nameH));

			if (!selected->Description.empty()) {
				ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextUnformatted(selected->Description.c_str());
				ImGui::PopTextWrapPos();
				ImGui::PopStyleColor();
			}

			// Module ids read better without the shared prefix: "Funke.Scripting.CSharp" -> "C#".
			std::vector<std::string> modules;
			for (std::string module : selected->Modules) {
				for (std::string_view prefix : { std::string_view("Funke."), std::string_view("Scripting.") }) {
					if (module.starts_with(prefix)) module.erase(0, prefix.size());
				}
				if (module == "CSharp") module = "C#";
				if (!module.empty()) modules.push_back(std::move(module));
			}
			if (!modules.empty()) {
				ImGui::Dummy(ImVec2(0.0f, em * 0.1f));
				ChipFlow(modules, bodyW, pal);
			}
		}
		else {
			ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(FNK_TR("launcher.create.template.none").c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}

		ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
		{
			const ImVec2 p = ImGui::GetCursorScreenPos();
			dl->AddLine(p, ImVec2(p.x + bodyW, p.y), ImGui::GetColorU32(ImGuiCol_Border));
		}
		ImGui::Dummy(ImVec2(0.0f, em * 0.3f));

		ImGui::BeginDisabled(m_IsCreating);
		FieldLabel(FNK_TR("launcher.create.project_name"));
		if (m_FocusNewProjectName) {
			m_FocusNewProjectName = false;
			ImGui::SetKeyboardFocusHere();
		}
		ImGui::InputText("##ProjName", m_NewProjectName, sizeof(m_NewProjectName), ImGuiInputTextFlags_AutoSelectAll);

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		FieldLabel(FNK_TR("launcher.create.location"));
		{
			const float folderW = ImGui::GetFrameHeight();
			const float inner = style.ItemInnerSpacing.x;
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - folderW - inner);
			ImGui::InputText("##ProjLocation", m_NewProjectLocation, sizeof(m_NewProjectLocation));
			ImGui::SameLine(0.0f, inner);
			if (Icons::IconButton("##BrowseLocation", Icons::Type::OpenFolder, ImVec2(folderW, folderW))) {
				if (const std::string picked = PickFolder(FNK_TR("launcher.create.location")); !picked.empty()) {
					std::snprintf(m_NewProjectLocation, sizeof(m_NewProjectLocation), "%s", picked.c_str());
				}
			}
			if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", FNK_TR("launcher.settings.browse").c_str());
		}

		// Under the fields: where the project lands, or why it can't be created there.
		ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
		if (m_NewProjectName[0] != '\0' && !nameValid) {
			ImGui::PushStyleColor(ImGuiCol_Text, pal.Error);
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(FNK_TR("launcher.create.error.invalid_name").c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}
		else if (targetTaken) {
			ImGui::PushStyleColor(ImGuiCol_Text, pal.Error);
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(FNK_TR("launcher.create.error.exists").c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
		}
		else {
			TextTailEllipsis(targetPath, ImGui::GetContentRegionAvail().x, pal.TextDim);
		}
		ImGui::PopFont();

		ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
		{
			const float rowX = ImGui::GetCursorPosX();
			const float rowW = ImGui::GetContentRegionAvail().x;
			const float switchW = std::round(std::round(ImGui::GetFrameHeight() * 0.62f) * 1.8f);
			ImGui::AlignTextToFramePadding();
			ImGui::PushTextWrapPos(rowX + rowW - switchW - em * 0.5f);
			ImGui::TextUnformatted(FNK_TR("launcher.create.init_git").c_str());
			ImGui::PopTextWrapPos();
			ImGui::SameLine(rowX + rowW - switchW);
			ToggleSwitch("##InitGit", &m_NewProjectInitializeGit, pal);
			ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
			ImGui::PushStyleColor(ImGuiCol_Text, pal.TextDim);
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextUnformatted(FNK_TR("launcher.create.init_git.tooltip").c_str());
			ImGui::PopTextWrapPos();
			ImGui::PopStyleColor();
			ImGui::PopFont();
		}
		ImGui::EndDisabled();

		if (!m_CreateError.empty()) {
			ImGui::Spacing();
			ImGuiDialog::Error("##CreateError", m_CreateError.c_str(), pal.Error, FNK_TR("common.copy_details").c_str());
		}
		ImGui::EndChild();

		// Pinned footer: inline progress while the worker runs, then Cancel + Create across the column.
		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));
		if (m_IsCreating) {
			std::string stage;
			float progress = 0.0f;
			{
				std::scoped_lock lock(m_CreateTask.Mutex);
				stage = m_CreateTask.Stage;
				progress = m_CreateTask.Progress;
			}
			ProgressLine(progress, stage);
		}

		const ProjectTemplate* selectedTemplate = GetSelectedTemplate();
		const float footerW = ImGui::GetContentRegionAvail().x;
		const std::string cancelLabel = m_IsCreating ? FNK_TR("launcher.create.working") : FNK_TR("launcher.create.cancel");
		const float cancelW = std::round(std::max(ImGui::CalcTextSize(cancelLabel.c_str()).x + style.FramePadding.x * 2.0f + em,
			footerW * 0.36f));
		bool create = false;
		ImGui::BeginDisabled(m_IsCreating);
		if (ImGui::Button(cancelLabel.c_str(), ImVec2(cancelW, buttonH))) {
			EndCreateProject();
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(!canCreate);
		if (AccentButtonWithIcon(Icons::Type::Plus, FNK_TR("launcher.create.create_button"),
			ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), buttonH))) {
			create = true;
		}
		ImGui::EndDisabled();

		if (canCreate && !ImGui::IsAnyItemActive()
			&& !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)
			&& (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
			create = true;
		}
		if (create && canCreate) {
			Timer timer;
			StartCreateProjectAsync(std::string(m_NewProjectName), std::string(m_NewProjectLocation),
				directoryName, m_NewProjectInitializeGit,
				selectedTemplate ? std::optional<ProjectTemplate>(*selectedTemplate) : std::nullopt);
			FNK_INFO_TAG("Project", "Queued async project creation in {}", StringHelper::ToString(timer));
		}

		ImGui::EndChild();
	}

}
