#include "Systems/LauncherController.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Version.hpp"
#include <algorithm>
#include <cmath>

namespace Funke {
	void LauncherController::OnAttach(Application& app) {
		(void)app;
		Application::SetIsPlaying(false);
		if (const char* project = std::getenv("FUNKE_LAUNCHER_OPEN_PROJECT")) m_AutomationOpenProject = project;
		if (!m_AutomationOpenProject.empty()) {
			if (const char* report = std::getenv("FUNKE_LAUNCHER_OPEN_REPORT")) m_AutomationOpenReport = report;
			// Play instead of Open.
			if (const char* runtime = std::getenv("FUNKE_LAUNCHER_OPEN_RUNTIME")) m_AutomationOpenRuntime = std::string_view(runtime) == "1";
		}

		// Settings drive the splash theme and UI defaults.
		m_Settings.Load();
		if (const char* theme = std::getenv("FUNKE_LAUNCHER_THEME")) {
			if (std::string_view(theme) == "dark") m_ThemeOverrideDark = true;
			else if (std::string_view(theme) == "light") m_ThemeOverrideDark = false;
		}

		if (m_Settings.LanguageAuto) {
			Localization::SetLanguage(Localization::GetSystemLanguage());
		}

		const std::string defaultLocation = m_Settings.DefaultProjectsLocation.empty()
			? FunkeProject::GetDefaultProjectsDir()
			: m_Settings.DefaultProjectsLocation;
		std::snprintf(m_NewProjectLocation, sizeof(m_NewProjectLocation), "%s",
			defaultLocation.c_str());
		std::snprintf(m_SettingsLocationBuffer, sizeof(m_SettingsLocationBuffer), "%s",
			defaultLocation.c_str());
		std::snprintf(m_SettingsCompanyBuffer, sizeof(m_SettingsCompanyBuffer), "%s",
			m_Settings.DefaultCompany.c_str());

		if (const char* page = std::getenv("FUNKE_LAUNCHER_PAGE"); page && std::string_view(page) == "templates") {
			m_ActivePage = LauncherPage::Templates;
			RefreshProjectTemplates();
		}
		else if (page && std::string_view(page) == "assets") {
			m_ActivePage = LauncherPage::AssetLibrary;
		}
		else if (page && std::string_view(page) == "settings") {
			m_ActivePage = LauncherPage::Settings;
		}
		else if (page && std::string_view(page) == "new-project") {
			BeginCreateProject();
		}
		if (const char* dialog = std::getenv("FUNKE_LAUNCHER_DIALOG")) m_AutomationDialog = dialog;

		m_PrerequisiteProbe = std::async(std::launch::async, &ProbePrerequisites);
	}

	void LauncherController::SaveRegistry() {
		if (m_Registry.Save()) return;
		ShowError(m_Registry.GetError());
		StartProjectValidation();
	}

	void LauncherController::StartProjectValidation(bool reload) {
		if (m_ProjectValidation.valid()) {
			m_ReloadQueued |= reload;
			return;
		}
		m_ValidationRevision = m_Registry.GetRevision();
		// Copy the current revision as well as the entries. Load advances it, invalidating
		// the view's entry pointers even if the registry file has identical contents.
		m_ProjectValidation = std::async(std::launch::async, [registry = m_Registry, reload]() mutable {
			if (reload && !registry.Load()) return ProjectScan{ std::move(registry), false };
			const bool pruned = registry.ValidateAll();
			return ProjectScan{ std::move(registry), pruned };
		});
	}

	void LauncherController::OnUpdate(Application&, float) {
		if (!m_StartupWorkDone && !m_ProjectValidation.valid()) StartProjectValidation();
		if (!m_ProjectValidation.valid()
			|| m_ProjectValidation.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;

		auto scanned = m_ProjectValidation.get();
		if (m_ReloadQueued || m_Registry.GetRevision() != m_ValidationRevision) {
			// A later refresh needs a fresh read. Otherwise validate the newer in-memory edits.
			const bool reload = m_ReloadQueued;
			m_ReloadQueued = false;
			StartProjectValidation(reload);
			return;
		}
		if (scanned.Registry.GetRevision() != m_ValidationRevision) {
			m_Registry = std::move(scanned.Registry);
			if (!m_Registry.GetError().empty()) ShowError(m_Registry.GetError());
			else if (scanned.Pruned && !m_Registry.Save()) ShowError(m_Registry.GetError());
			m_CreatedAtCache.clear();
			m_EngineVersionCache.clear();
			for (auto& [_, task] : m_ProjectSizeTasks) {
				if (task) task->Worker.RequestStop();
			}
			m_ProjectSizeTasks.clear();
		}
		if (!m_StartupWorkDone) {
			FNK_INFO_TAG("Launcher", "Funke Launcher opened ({} project(s))", m_Registry.GetProjects().size());
			m_StartupWorkDone = true;
		}
	}

	void LauncherController::OnDetach(Application& app) {
		if (m_ProjectValidation.valid()) m_ProjectValidation.wait();
		if (m_CreationDates.valid()) m_CreationDates.wait();
		if (m_TemplateDiscovery.valid()) m_TemplateDiscovery.wait();
		m_LibraryThumbnails.Shutdown();
		(void)app;
		SaveProjectDefaults();
		ResetCreateProjectTask();
		ResetDuplicateProjectTask();
		ResetTemplateTask(m_SaveTemplateTask);
		ResetTemplateTask(m_RefreshTemplateTask);
		if (m_OpenTask.Worker.joinable()) {
			m_OpenTask.Worker.join();
		}
		// Join before teardown: destructor would call terminate() if the thread is still joinable.
		if (m_AssetLibraryTask.Worker.joinable()) {
			m_AssetLibraryTask.Worker.join();
		}
		// Stopping all workers first lets their shutdown overlap.
		for (auto& [_, task] : m_ProjectSizeTasks) {
			if (task) {
				task->Worker.RequestStop();
			}
		}
		m_ProjectSizeTasks.clear();
	}

	void LauncherController::PollTasks() {
		Localization::Poll();
		if (!m_AutomationOpenProject.empty() && !m_AutomationOpenStarted) {
			m_AutomationOpenStarted = true;
			const LauncherProjectEntry entry{ Path::ToUtf8(Path::FromUtf8(m_AutomationOpenProject).filename()), m_AutomationOpenProject };
			if (m_AutomationOpenRuntime) ExecuteProject(entry);
			else OpenProject(entry);
		}

		// Language/font download results surface in secondary windows, never
		// inline in Settings: progress goes to the native progress window
		// (UpdateProgressPopup); the outcome lands here exactly once.
		if (const auto dl = Localization::GetActiveDownload()) {
			if (dl->Running) {
				m_LanguageDownloadWasRunning = true;
			}
			else if (m_LanguageDownloadWasRunning) {
				m_LanguageDownloadWasRunning = false;
				if (dl->Failed) {
					// English: the just-selected language's font isn't loaded yet, so a localized message would be unreadable boxes.
					ShowError(Localization::FormatFallback("launcher.settings.language.download_failed", dl->Error));
				}
				else if (dl->RestartRequired) {
					m_OpenLanguageRestartPopup = true;
				}
			}
		}

		PollCreateProjectTask();
		PollDuplicateProjectTask();
		PollSaveTemplateTask();
		PollRefreshTemplateTask();
		PollOpenProjectTask();
		// m_IsOpening holds for 1.5s after the worker reports success so LastOpened is committed after the editor window appears.
		bool taskRunning = false;
		{
			std::scoped_lock lock(m_OpenTask.Mutex);
			taskRunning = m_OpenTask.Running || m_OpenTask.Finished;
		}
		if (m_IsOpening && !taskRunning) {
			float elapsed = std::chrono::duration<float>(
				std::chrono::steady_clock::now() - m_OpenStartTime).count();
			if (elapsed >= 1.5f) {
				m_IsOpening = false;
				if (!m_DeferredUpdatePath.empty()) {
					m_Registry.UpdateLastOpened(m_DeferredUpdatePath);
					SaveRegistry();
					m_DeferredUpdatePath.clear();
				}
			}
		}

		PollAssetLibraryTask();
	}

	void LauncherController::BeginCreateProject() {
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

	void LauncherController::EndCreateProject() {
		if (m_ActivePage == LauncherPage::NewProject) {
			m_ActivePage = m_CreateReturnPage;
		}
	}

	void LauncherController::RequestProjectDuplicate(const LauncherProjectEntry& entry) {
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

	void LauncherController::RunAutomationDialog() {
		const std::string dialog = std::move(m_AutomationDialog);
		m_AutomationDialog.clear();
		if (dialog == "error") {
			ShowError("Project folder could not be checked: Access is denied.");
			return;
		}
		if (dialog == "restart") {
			m_OpenLanguageRestartPopup = true;
			return;
		}
		if (dialog == "create") {
			// End-to-end check of the New Project page; only with an explicit target so it can't land in real projects.
			const char* location = std::getenv("FUNKE_LAUNCHER_CREATE_LOCATION");
			if (!location || !*location) return;
			BeginCreateProject();
			PollProjectTemplates(true);
			std::snprintf(m_NewProjectLocation, sizeof(m_NewProjectLocation), "%s", location);
			const ProjectTemplate* selected = GetSelectedTemplate();
			StartCreateProjectAsync(m_NewProjectName, m_NewProjectLocation,
				LauncherSettings::ApplyDirectoryNameConvention(m_NewProjectName, m_Settings.DirectoryConvention), false,
				selected ? std::optional<ProjectTemplate>(*selected) : std::nullopt);
			return;
		}
		if (dialog == "edit-template" || dialog == "delete-template" || dialog == "refresh-template") {
			RefreshProjectTemplates();
			PollProjectTemplates(true);
			if (m_ProjectTemplates.empty()) return;
			// Custom templates sort last and are the only ones these dialogs are offered for.
			const ProjectTemplate& projectTemplate = m_ProjectTemplates.back();
			if (dialog == "edit-template") RequestEditTemplate(projectTemplate);
			else if (dialog == "delete-template") {
				m_PendingDeleteTemplate = projectTemplate;
				m_OpenDeleteTemplatePopup = true;
			}
			else {
				m_PendingRefreshTemplate = projectTemplate;
				m_OpenRefreshTemplatePopup = true;
			}
			return;
		}

		const auto& projects = GetSortedProjectsView();
		if (projects.empty()) return;
		const LauncherProjectEntry entry = *projects.front();
		m_SelectedProjectPath = entry.Path;
		if (dialog == "info") {
			m_PendingInfoProject = entry;
			m_OpenInfoPopup = true;
		}
		else if (dialog == "rename") RequestProjectRename(entry);
		else if (dialog == "duplicate") RequestProjectDuplicate(entry);
		else if (dialog == "delete") RequestProjectDelete(entry);
		else if (dialog == "delete-final") {
			m_PendingDeleteProject = entry;
			m_OpenDeleteFinalConfirmPopup = true;
		}
		else if (dialog == "save-template") RequestSaveAsTemplate(entry);
	}

	void LauncherController::ShowError(std::string message) {
		m_ErrorMessage = std::move(message);
		m_OpenErrorPopup = true;
	}
}
