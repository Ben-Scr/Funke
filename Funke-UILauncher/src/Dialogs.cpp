#include "UILauncher.hpp"

#include <SDL3/SDL_clipboard.h>
#include <algorithm>

namespace Funke {
	namespace Glyph = UI::Kit::Icons;

	void UILauncher::BeginDialog(Key id, const std::string& title, bool busy) {
		m_Modal = id;
		m_Busy = busy;
		const float height = id == 610 ? 210.f : id == 611 || id == 550 || id == 551 || id == 601 ? 295.f :
			id == 602 || id == 600 || id == 612 || id == 622 || id == 623 ? 340.f : 482.f;
		auto& panel = Add(id, 1, Kind::Column, {}, title);
		panel.Options = UI::Modal | UI::ClipChildren;
		panel.Width = std::min(530.f, m_Width - 24);
		panel.Height = std::min(height, m_Height - 20);
		panel.AlignX = panel.AlignY = .5f;
		panel.Background = m_Colors.Card;
		panel.Radius = 12;
		panel.Padding = 18;
		panel.Gap = 12;
		panel.BorderWidth = 1;
		panel.BorderColor = m_Colors.Border;
		auto head = Group(id, Kind::Row, 34, 8);
		Text(head, title, 21);
		Button(head, id + 1000, {}, [this, id] {
			if (auto it = m_Handlers.find(id); it != m_Handlers.end()) it->second({ id, UI::EventType::Cancel, 0 });
		}, 34, Tone::Quiet, Glyph::Close, !busy, FNK_TR("launcher.info.close"));
		m_Body = Scroll(id, id + 2000, 7);
		if (busy) m_Tree.MutableNodes().back().Options |= UI::Disabled;
		m_DialogFooter = Group(id, Kind::Row, 34, 9);
	}

	void UILauncher::Footer(bool& visible, const std::string& cancel, const std::string& confirm, Action action,
		bool enabled, Tone tone) {
		auto dismiss = [&visible] { visible = false; };
		m_Handlers[m_Modal] = [dismiss, busy = m_Busy](const UI::Event& e) {
			if (!busy && e.Type == UI::EventType::Cancel) dismiss();
		};
		const float width = std::min(185.f, (m_Width - 72) * .5f);
		Group(m_DialogFooter, Kind::Spacer);
		Button(m_DialogFooter, m_Modal + 3000, cancel, dismiss, width, action ? Tone::Normal : Tone::Primary, {}, !m_Busy);
		if (action) Button(m_DialogFooter, m_Modal + 4000, confirm, std::move(action), width, tone, {}, enabled && !m_Busy);
	}

	void UILauncher::Dialogs() {
		if (m_OpenErrorPopup) {
			BeginDialog(600, FNK_TR("launcher.error.title"));
			Note(m_Body, m_ErrorMessage, m_Colors.Text);
			Button(m_Body, 700, FNK_TR("common.copy_details"), [this] { SDL_SetClipboardText(m_ErrorMessage.c_str()); }, 175, Tone::Normal, Glyph::Copy);
			Footer(m_OpenErrorPopup, FNK_TR("launcher.error.ok"));
		} else if (m_OpenLanguageRestartPopup) {
			BeginDialog(601, Localization::GetFallback("launcher.settings.language.restart_title"));
			Note(m_Body, Localization::GetFallback("launcher.settings.language.restart_required"), m_Colors.Text);
			Footer(m_OpenLanguageRestartPopup, Localization::GetFallback("launcher.settings.language.restart_later"),
				Localization::GetFallback("launcher.settings.language.restart_now"), [] { RestartLauncherProcess(); });
		} else {
			ProjectDialogs();
			if (!m_Modal) TemplateDialogs();
			if (!m_Modal) LibraryDialogs();
		}
	}

	void UILauncher::ProjectDialogs() {
		if (m_OpenInfoPopup && m_PendingInfoProject) {
			const auto& entry = *m_PendingInfoProject;
			BeginDialog(609, FNK_TR("launcher.info.title"));
			const auto& card = GetProjectCard(entry);
			const auto identity = Group(m_Body, Kind::Row, 68, 12);
			Picture(identity, entry.Name, Preview(card.ThumbnailPath), 113, 64);
			Text(identity, entry.Name, 20);
			auto [it, inserted] = m_EngineVersionCache.try_emplace(entry.Path);
			if (inserted) {
				FunkeProject project;
				if (FunkeProject::TryLoad(entry.Path, project, nullptr, false)) it->second = project.EngineVersion;
			}
			if (!m_CreatedAtCache.contains(entry.Path)) m_CreatedAtCache[entry.Path] = ProjectCreatedAtUnix(entry.Path);
			auto info = [&](const char* label, const std::string& value) {
				const auto line = Group(m_Body, Kind::Row, 28, 8);
				const auto key = Group(line, Kind::Stack, 0, 0, 0, 125);
				Text(key, FNK_TR(label), 14, m_Colors.Muted);
				Text(line, value);
			};
			Note(m_Body, entry.Path, m_Colors.Text);
			auto buttons = Group(m_Body, Kind::Row, 34, 7);
			Button(buttons, 701, FNK_TR("launcher.context.copy_path"), [entry] { SDL_SetClipboardText(entry.Path.c_str()); }, 0, Tone::Normal, Glyph::Copy);
			Button(buttons, 702, FNK_TR(RevealKey), [this, entry] { OpenProjectInExplorer(entry); }, 0, Tone::Normal, Glyph::FolderOpen);
			info("launcher.info.created", FormatLocalDateTime(m_CreatedAtCache.at(entry.Path)));
			auto last = entry.LastOpened.substr(0, 16);
			std::replace(last.begin(), last.end(), 'T', ' ');
			info("launcher.info.last_opened", last.empty() ? FNK_TR("launcher.info.never") : card.RelativeTime + "   " + last);
			info("launcher.info.size", GetProjectSizeDisplayText(entry));
			info("launcher.info.engine_version", it->second.empty() ? FNK_TR("launcher.info.unknown") : it->second);
			Footer(m_OpenInfoPopup, FNK_TR("launcher.info.close"), FNK_TR("launcher.context.open_in_editor"),
				[this, entry] { m_OpenInfoPopup = false; OpenProject(entry); });
		} else if (m_OpenRenamePopup && m_PendingRenameProject) {
			BeginDialog(610, FNK_TR("launcher.rename.title"));
			InputBox(m_Body, 710, m_RenameBuffer, FNK_TR("launcher.rename.new_name"));
			auto rename = [this] {
				if (!FunkeProject::IsValidProjectName(m_RenameBuffer)) return;
				if (m_Registry.RenameProject(m_PendingRenameProject->Path, m_RenameBuffer)) m_Registry.Save();
				m_OpenRenamePopup = false;
			};
			m_Handlers[710] = [edit = m_Handlers.at(710), rename](const UI::Event& e) {
				edit(e);
				if (e.Type == UI::EventType::Submitted) rename();
			};
			Footer(m_OpenRenamePopup, FNK_TR("launcher.rename.cancel"), FNK_TR("launcher.rename.save"), rename,
				FunkeProject::IsValidProjectName(m_RenameBuffer));
		} else if (m_OpenDuplicatePopup && m_PendingDuplicateProject) {
			BeginDialog(612, FNK_TR("launcher.duplicate.title"), m_IsDuplicating);
			InputBox(m_Body, 712, m_DuplicateNameBuffer, FNK_TR("launcher.duplicate.new_name"));
			InputBox(m_Body, 714, m_DuplicateLocationBuffer, FNK_TR("launcher.duplicate.location"), true);
			const auto dir = LauncherSettings::ApplyDirectoryNameConvention(m_DuplicateNameBuffer, m_Settings.DirectoryConvention);
			Note(m_Body, Path::Combine(m_DuplicateLocationBuffer, dir));
			Note(m_Body, m_DuplicateError, m_Colors.Error);
			if (m_IsDuplicating) Progress(m_Body, m_DuplicateTask);
			Footer(m_OpenDuplicatePopup, FNK_TR("launcher.duplicate.cancel"), FNK_TR("launcher.duplicate.duplicate_button"), [this, dir] {
				StartDuplicateProjectAsync(m_PendingDuplicateProject->Path, m_DuplicateNameBuffer, m_DuplicateLocationBuffer, dir);
			}, *m_DuplicateLocationBuffer && FunkeProject::IsValidProjectName(m_DuplicateNameBuffer) && FunkeProject::IsValidProjectName(dir));
		} else if ((m_OpenDeleteConfirmPopup || m_OpenDeleteFinalConfirmPopup) && m_PendingDeleteProject) {
			const bool finalStep = m_OpenDeleteFinalConfirmPopup;
			BeginDialog(finalStep ? 602 : 611, FNK_TR(finalStep ? "launcher.delete_final.title" : "launcher.delete.title"));
			Note(m_Body, Localization::Format(finalStep ? "launcher.delete_final.message" : "launcher.delete.message",
				m_PendingDeleteProject->Name), m_Colors.Text);
			Note(m_Body, FNK_TR(finalStep ? "launcher.delete_final.body" : "launcher.delete.body"));
			Note(m_Body, m_PendingDeleteProject->Path, m_Colors.Text);
			Note(m_Body, m_DeleteError, m_Colors.Error);
			if (!finalStep) Footer(m_OpenDeleteConfirmPopup, FNK_TR("launcher.delete.cancel"), FNK_TR("launcher.delete.continue"), [this] {
				m_OpenDeleteConfirmPopup = false;
				m_OpenDeleteFinalConfirmPopup = true;
			});
			else Footer(m_OpenDeleteFinalConfirmPopup, FNK_TR("launcher.delete.cancel"), FNK_TR("launcher.delete_final.confirm"), [this] {
				if (DeleteProjectFromDisk(*m_PendingDeleteProject)) m_OpenDeleteFinalConfirmPopup = false;
			}, true, Tone::Danger);
		}
	}

	void UILauncher::TemplateDialogs() {
		if (m_OpenSaveTemplatePopup && m_SavedTemplate) {
			BeginDialog(622, FNK_TR("launcher.template_save.title"));
			Note(m_Body, Localization::Format("launcher.template_save.saved", m_SavedTemplate->DisplayName), m_Colors.Text);
			Note(m_Body, m_SavedTemplate->RootDirectory);
			Footer(m_OpenSaveTemplatePopup, FNK_TR("launcher.template_save.close"), FNK_TR("launcher.template_save.use_now"), [this] {
				m_OpenSaveTemplatePopup = false;
				BeginCreateProjectFromTemplate(m_SavedTemplate->Id);
			});
		} else if ((m_OpenSaveTemplatePopup && m_PendingTemplateProject) || (m_OpenEditTemplatePopup && m_PendingEditTemplate)) {
			const bool edit = m_OpenEditTemplatePopup;
			BeginDialog(edit ? 620 : 621, FNK_TR(edit ? "launcher.template_edit.title" : "launcher.template_save.title"), m_IsSavingTemplate);
			Note(m_Body, edit ? FNK_TR("launcher.template_edit.subtitle") : Localization::Format("launcher.template_save.subtitle", m_PendingTemplateProject->Name));
			auto& name = edit ? m_EditTemplateNameBuffer : m_TemplateNameBuffer;
			InputBox(m_Body, 720, name, FNK_TR("launcher.template_save.name"));
			InputBox(m_Body, 721, edit ? m_EditTemplateDescriptionBuffer : m_TemplateDescriptionBuffer, FNK_TR("launcher.template_save.description"));
			InputBox(m_Body, 722, edit ? m_EditTemplateCategoryBuffer : m_TemplateCategoryBuffer, FNK_TR("launcher.template_save.category"),
				false, 34, FNK_TR("launcher.template_save.category_hint"));
			std::string trimmed = name;
			trimmed.erase(0, trimmed.find_first_not_of(' '));
			trimmed.erase(trimmed.find_last_not_of(' ') + 1);
			if (edit) {
				InputBox(m_Body, 723, m_EditTemplateSourceBuffer, FNK_TR("launcher.template_edit.source"), true,
					34, FNK_TR("launcher.template_edit.source_hint"));
				const bool valid = !*m_EditTemplateSourceBuffer || FunkeProject::Validate(m_EditTemplateSourceBuffer);
				if (!valid) Note(m_Body, FNK_TR("launcher.template_edit.source_invalid"), m_Colors.Error);
				Note(m_Body, m_EditTemplateError, m_Colors.Error);
				Footer(m_OpenEditTemplatePopup, FNK_TR("launcher.template_edit.cancel"), FNK_TR("launcher.template_edit.save"), [this, trimmed] {
					ProjectTemplate updated;
					if (ProjectTemplates::UpdateUserTemplate(*m_PendingEditTemplate, { trimmed, m_EditTemplateDescriptionBuffer,
						m_EditTemplateCategoryBuffer }, m_EditTemplateSourceBuffer, updated, &m_EditTemplateError)) {
						m_OpenEditTemplatePopup = false;
						RefreshProjectTemplates();
					}
				}, valid && !trimmed.empty());
			} else {
				if (m_IsSavingTemplate) Progress(m_Body, m_SaveTemplateTask);
				Note(m_Body, m_SaveTemplateError, m_Colors.Error);
				Footer(m_OpenSaveTemplatePopup, FNK_TR("launcher.template_save.cancel"), FNK_TR("launcher.template_save.save_button"), [this, trimmed] {
					m_SaveTemplateError.clear();
					m_IsSavingTemplate = true;
					StartTemplateTask(m_SaveTemplateTask, [root = m_PendingTemplateProject->Path,
						info = ProjectTemplateCreateInfo{ trimmed, m_TemplateDescriptionBuffer, m_TemplateCategoryBuffer }](
							ProjectTemplate& result, std::string& error, const ProjectTemplates::ProgressCallback& progress) {
						return ProjectTemplates::CreateFromProject(root, info, result, &error, {}, progress);
					});
				}, !trimmed.empty());
			}
		} else if (m_OpenDeleteTemplatePopup && m_PendingDeleteTemplate) {
			BeginDialog(623, FNK_TR("launcher.template_delete.title"));
			Note(m_Body, Localization::Format("launcher.template_delete.message", m_PendingDeleteTemplate->DisplayName), m_Colors.Text);
			Note(m_Body, m_PendingDeleteTemplate->RootDirectory);
			Note(m_Body, m_DeleteTemplateError, m_Colors.Error);
			Footer(m_OpenDeleteTemplatePopup, FNK_TR("launcher.template_delete.cancel"), FNK_TR("launcher.template_delete.confirm"), [this] {
				if (ProjectTemplates::DeleteUserTemplate(*m_PendingDeleteTemplate, &m_DeleteTemplateError)) {
					m_OpenDeleteTemplatePopup = false;
					RefreshProjectTemplates();
				}
			}, true, Tone::Danger);
		} else if (m_OpenRefreshTemplatePopup && m_PendingRefreshTemplate) {
			BeginDialog(624, FNK_TR("launcher.template_refresh.title"), m_IsRefreshingTemplate);
			Note(m_Body, Localization::Format("launcher.template_refresh.message", m_PendingRefreshTemplate->DisplayName), m_Colors.Text);
			Note(m_Body, m_PendingRefreshTemplate->SourceProjectPath);
			Note(m_Body, FNK_TR("launcher.template_refresh.note"));
			if (m_IsRefreshingTemplate) Progress(m_Body, m_RefreshTemplateTask);
			Note(m_Body, m_RefreshTemplateError, m_Colors.Error);
			Footer(m_OpenRefreshTemplatePopup, FNK_TR("launcher.template_refresh.cancel"), FNK_TR("launcher.template_refresh.confirm"), [this] {
				m_RefreshTemplateError.clear();
				m_IsRefreshingTemplate = true;
				StartTemplateTask(m_RefreshTemplateTask, [item = *m_PendingRefreshTemplate](ProjectTemplate& result,
					std::string& error, const ProjectTemplates::ProgressCallback& progress) {
					return ProjectTemplates::RefreshFromSourceProject(item, result, &error, progress);
				});
			});
		}
	}
}
