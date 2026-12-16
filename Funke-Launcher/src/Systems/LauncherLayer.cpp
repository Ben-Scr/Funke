#include "Systems/LauncherLayer.hpp"
#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Version.hpp"
#include "Gui/BuildProgressOverlay.hpp"
#include "Gui/CustomTitlebar.hpp"
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

namespace Funke {
	using namespace LauncherUI;

	static void OpenUrlInBrowser(const char* url) {
		Platform::OpenUrl(url ? url : "");
	}

	void LauncherLayer::OnAttach(Application& app) {
		(void)app;
		Application::SetIsPlaying(false);
		if (const char* project = std::getenv("FUNKE_LAUNCHER_OPEN_PROJECT")) m_AutomationOpenProject = project;
		if (!m_AutomationOpenProject.empty()) {
			if (const char* report = std::getenv("FUNKE_LAUNCHER_OPEN_REPORT")) m_AutomationOpenReport = report;
		}

		// Settings drive the splash theme and UI defaults.
		m_Settings.Load();
		if (const char* theme = std::getenv("FUNKE_LAUNCHER_THEME")) {
			if (std::string_view(theme) == "dark") m_ThemeOverrideDark = true;
			else if (std::string_view(theme) == "light") m_ThemeOverrideDark = false;
		}
		ApplyLauncherThemeIfNeeded();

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

		m_Splash.Begin();
		m_PrerequisiteProbe = std::async(std::launch::async, &ProbePrerequisites);
	}

	void LauncherLayer::RenderPrerequisiteBanner() {
		if (!m_Prerequisites.Checked && m_PrerequisiteProbe.valid()
			&& m_PrerequisiteProbe.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			m_Prerequisites = m_PrerequisiteProbe.get();
		}
		if (!m_Prerequisites.Checked || (m_Prerequisites.DotNetSdk
			&& (!m_Prerequisites.NativeDevelopment || m_Prerequisites.MsvcBuildTools))) return;

		const ImVec4 warning(0.96f, 0.68f, 0.26f, 1.0f);
		auto row = [&](const char* id, const std::string& text, const char* url) {
			ImGui::PushID(id);
			ImGui::PushStyleColor(ImGuiCol_Text, warning);
			ImGui::TextUnformatted(text.c_str());
			ImGui::PopStyleColor();
			ImGui::SameLine();
			if (ImGui::SmallButton(FNK_TR("launcher.prereq.download").c_str())) {
				OpenUrlInBrowser(url);
			}
			ImGui::PopID();
		};
		if (!m_Prerequisites.DotNetSdk) {
			row("dotnet", FNK_TR("launcher.prereq.dotnet_missing"), k_DotNetSdkDownloadUrl);
		}
		if (m_Prerequisites.NativeDevelopment && !m_Prerequisites.MsvcBuildTools) {
			row("msvc", FNK_TR("launcher.prereq.msvc_missing"), k_MsvcBuildToolsDownloadUrl);
		}
		ImGui::Spacing();
	}

	void LauncherLayer::StartProjectValidation(bool reload) {
		if (m_ProjectValidation.valid()) {
			m_ReloadQueued |= reload;
			return;
		}
		m_ValidationRevision = m_Registry.GetRevision();
		// Copy the current revision as well as the entries. Load advances it, invalidating
		// the view's entry pointers even if the registry file has identical contents.
		m_ProjectValidation = std::async(std::launch::async, [registry = m_Registry, reload]() mutable {
			if (reload) registry.Load();
			const bool pruned = registry.ValidateAll();
			return ProjectScan{ std::move(registry), pruned };
		});
	}

	void LauncherLayer::OnUpdate(Application&, float) {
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
			if (scanned.Pruned) m_Registry.Save();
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

	void LauncherLayer::OnPreRender(Application& app) {
		PollProjectTemplates();
		PumpThumbnailDecodes();
		m_LibraryThumbnails.Pump();
		ApplyLauncherThemeIfNeeded();
		// MUST precede Begin/Text calls: NewFrame already ran, so scale takes effect immediately for this frame's metrics.
		ImGui::GetIO().FontGlobalScale = GetEffectiveFontScale();

		// Keep the splash visible until project validation finishes.
		if (m_Splash.IsActive()) {
			m_Splash.Render(app, m_StartupWorkDone);
			if (m_Splash.IsCovering()) {
				return;
			}
		}

		if (!m_StartupWorkDone) return;

		// Stay responsive during interaction and the splash. An idle launcher wakes
		// on native events with a 50 ms timeout for background polling.
		const auto& context = *ImGui::GetCurrentContext();
		// A focused text field can stay active indefinitely after typing stops.
		const bool activeControl = ImGui::IsAnyItemActive() && !ImGui::GetInputTextState(context.ActiveId);
		if (m_Splash.IsActive() || !context.InputEventsTrail.empty() || activeControl
			|| ImGui::IsAnyMouseDown() || ImGui::GetDragDropPayload()) {
			m_LastInteraction = ImGui::GetTime();
		}
		else if (ImGui::GetTime() - m_LastInteraction >= 1.25) {
			app.RequestIdleWait(50);
		}

		Localization::Poll();
		if (!m_AutomationOpenProject.empty() && !m_AutomationOpenStarted) {
			m_AutomationOpenStarted = true;
			OpenProject({ Path::ToUtf8(Path::FromUtf8(m_AutomationOpenProject).filename()), m_AutomationOpenProject });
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
		const std::string titlebarText = FNK_TR("launcher.title") + std::string(" ") + std::string(FNK_VERSION);
		EditorRuntime::RenderTitlebar(EditorRuntime::TitlebarConfig{ titlebarText, /*Centered=*/false });
		RenderLauncherPanel();
		UpdateProgressPopup();
	}

	void LauncherLayer::OnDetach(Application& app) {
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

		// MUST precede renderer teardown: Texture2D destructors access the WebGPU device.
		m_Splash.Shutdown();
		m_LogoTexture.Destroy();
		for (auto& decode : m_ThumbnailDecodes) {
			if (decode.Image.valid()) decode.Image.wait();
		}
		m_ThumbnailDecodes = {};
		m_ProjectThumbnails.clear();
		Icons::Shutdown();
	}

	void LauncherLayer::RenderLauncherPanel() {
		// Pull async open-task results before we draw anything.
		PollOpenProjectTask();

		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		// Offset the panel below the custom titlebar (0 when disabled).
		const float titlebarH = EditorRuntime::GetTitlebarRowHeight();
		ImGui::SetNextWindowPos(ImVec2(viewport->Pos.x, viewport->Pos.y + titlebarH));
		ImGui::SetNextWindowSize(ImVec2(viewport->Size.x, viewport->Size.y - titlebarH));

		ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize
			| ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking
			| ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar
			| ImGuiWindowFlags_NoScrollWithMouse;

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
		ImGui::Begin("##Launcher", nullptr, flags);
		ImGui::PopStyleVar(3);

		// m_IsOpening holds for 1.5s after the worker reports success so LastOpened is committed after the editor window appears.
		bool taskRunning = false;
		{
			std::scoped_lock lock(m_OpenTask.Mutex);
			taskRunning = m_OpenTask.Running;
		}
		if (m_IsOpening && !taskRunning) {
			float elapsed = std::chrono::duration<float>(
				std::chrono::steady_clock::now() - m_OpenStartTime).count();
			if (elapsed >= 1.5f) {
				m_IsOpening = false;
				if (!m_DeferredUpdatePath.empty()) {
					m_Registry.UpdateLastOpened(m_DeferredUpdatePath);
					m_Registry.Save();
					m_DeferredUpdatePath.clear();
				}
			}
		}

		PollAssetLibraryTask();

		const LauncherPage previousPage = m_ActivePage;
		RenderSidebar();
		if (previousPage == LauncherPage::Settings && m_ActivePage != previousPage) {
			SaveProjectDefaults();
		}
		ImGui::SameLine(0.0f, 0.0f);

		const float em = ImGui::GetFontSize();
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(em * 1.6f), std::round(em * 1.3f)));
		ImGui::BeginChild("##LauncherContent", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar();

		switch (m_ActivePage) {
			case LauncherPage::Projects:
				RenderMyProjectsTab();
				break;
			case LauncherPage::AssetLibrary:
				// First visit fetches; later visits hit the cache (Refresh re-fetches explicitly).
				if (!m_AssetLibraryAutoFetchAttempted && !m_AssetLibrary.Loaded && !m_AssetLibrary.FetchInFlight) {
					m_AssetLibraryAutoFetchAttempted = true;
					StartFetchAssetLibraryIndex();
				}
				RenderAssetLibraryTab();
				break;
			case LauncherPage::Templates:
				RenderTemplatesTab();
				break;
			case LauncherPage::Settings:
				RenderSettingsPage();
				break;
			case LauncherPage::NewProject:
				RenderNewProjectPage();
				break;
		}

		ImGui::EndChild();

		// Deferred to here: the page that requested it has finished drawing.
		if (m_PendingCreatedProjectOpen.has_value()) {
			const LauncherProjectEntry created = std::move(*m_PendingCreatedProjectOpen);
			m_PendingCreatedProjectOpen.reset();
			OpenProject(created);
		}
		if (!m_AutomationDialog.empty() && m_StartupWorkDone) RunAutomationDialog();

		// Modals live at panel scope — independent of the active page.
		RenderDeleteProjectPopups();
		RenderProjectInfoPopup();
		RenderErrorPopup();
		RenderRenameProjectPopup();
		RenderDuplicateProjectPopup();
		RenderSaveTemplatePopup();
		RenderEditTemplatePopup();
		RenderRefreshTemplatePopup();
		RenderDeleteTemplatePopup();
		RenderAssetLibraryDetailModal();
		RenderAssetLibraryTrustModal();
		RenderAssetLibraryDoneModal();
		RenderLanguageRestartModal();

		ImGui::End();
	}

	void LauncherLayer::RenderSidebar() {
		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		const float width = std::round(em * 12.5f);

		ImGui::PushStyleColor(ImGuiCol_ChildBg, pal.Sidebar);
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(std::round(em * 0.75f), std::round(em * 1.1f)));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
		ImGui::BeginChild("##LauncherSidebar", ImVec2(width, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor();

		ImDrawList* dl = ImGui::GetWindowDrawList();
		const ImVec2 winPos = ImGui::GetWindowPos();
		const ImVec2 winSize = ImGui::GetWindowSize();
		dl->AddLine(ImVec2(winPos.x + winSize.x - 1.0f, winPos.y),
			ImVec2(winPos.x + winSize.x - 1.0f, winPos.y + winSize.y), pal.SidebarBorder);

		// Brand block: logo + name + version.
		if (!m_LogoLoadAttempted) {
			m_LogoLoadAttempted = true;
			const std::string logoPath = Path::Combine(Path::ResolveFunkeAssets("Textures"), "icon.png");
			if (!logoPath.empty() && std::filesystem::exists(logoPath)) {
				m_LogoTexture = Texture2D(logoPath.c_str(), Filter::Bilinear, Wrap::Clamp, Wrap::Clamp);
			}
		}

		const float logoSize = std::round(em * 2.2f);
		const ImVec2 brandPos = ImGui::GetCursorScreenPos();
		const ImVec2 logoPos(brandPos.x + em * 0.4f, brandPos.y);
		if (m_LogoTexture.GetHandle() != 0) {
			dl->AddImage(static_cast<ImTextureID>(static_cast<intptr_t>(m_LogoTexture.GetHandle())),
				logoPos, ImVec2(logoPos.x + logoSize, logoPos.y + logoSize),
				ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f), pal.LogoTint);
		}
		else {
			const ImVec2 c(logoPos.x + logoSize * 0.5f, logoPos.y + logoSize * 0.5f);
			const float r = logoSize * 0.5f;
			dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), pal.Accent);
		}

		const float textX = logoPos.x + logoSize + em * 0.65f;
		ImGui::PushFont(nullptr, BaseFontSize() * 1.35f);
		const float nameH = ImGui::GetTextLineHeight();
		ImGui::PopFont();
		const float versionH = ImGui::GetTextLineHeight();
		const float textTop = brandPos.y + (logoSize - nameH - versionH) * 0.5f;

		ImGui::SetCursorScreenPos(ImVec2(textX, textTop));
		ImGui::PushFont(nullptr, BaseFontSize() * 1.35f);
		ImGui::TextUnformatted("Funke");
		ImGui::PopFont();
		ImGui::SetCursorScreenPos(ImVec2(textX, textTop + nameH));
		ImGui::TextDisabled("%s", FNK_VERSION);

		ImGui::SetCursorScreenPos(ImVec2(brandPos.x, brandPos.y + logoSize + em * 1.4f));

		// The New Project page belongs to the page it was opened from.
		const LauncherPage highlighted = m_ActivePage == LauncherPage::NewProject ? m_CreateReturnPage : m_ActivePage;
		if (SidebarNavItem("##NavProjects", NavigationIcon::Folder, FNK_TR("launcher.nav.projects"),
			highlighted == LauncherPage::Projects, pal)) {
			m_ActivePage = LauncherPage::Projects;
		}
		if (SidebarNavItem("##NavTemplates", NavigationIcon::Layout, FNK_TR("launcher.nav.templates"),
			highlighted == LauncherPage::Templates, pal)) {
			if (m_ActivePage != LauncherPage::Templates) {
				RefreshProjectTemplates();
			}
			m_ActivePage = LauncherPage::Templates;
		}
		if (SidebarNavItem("##NavAssetLibrary", NavigationIcon::Package, FNK_TR("launcher.nav.asset_library"),
			highlighted == LauncherPage::AssetLibrary, pal)) {
			m_ActivePage = LauncherPage::AssetLibrary;
		}

		// Settings pinned to the bottom of the sidebar.
		const float navH = std::round(em * 2.3f);
		const float bottomY = ImGui::GetWindowHeight() - ImGui::GetStyle().WindowPadding.y - navH;
		if (ImGui::GetCursorPosY() < bottomY) {
			ImGui::SetCursorPosY(bottomY);
		}
		if (SidebarNavItem("##NavSettings", NavigationIcon::Sliders, FNK_TR("launcher.nav.settings"),
			highlighted == LauncherPage::Settings, pal)) {
			m_ActivePage = LauncherPage::Settings;
		}

		ImGui::EndChild();
	}

	void LauncherLayer::RunAutomationDialog() {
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

	void LauncherLayer::ShowError(std::string message) {
		m_ErrorMessage = std::move(message);
		m_OpenErrorPopup = true;
	}

	void LauncherLayer::RenderErrorPopup() {
		constexpr const char* k_ErrorId = "###LauncherError";

		if (m_OpenErrorPopup) {
			ImGui::OpenPopup(k_ErrorId);
			m_OpenErrorPopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_ErrorId, FNK_TR("launcher.error.title"), 32.0f, &close)) {
			return;
		}
		BeginDialogBody("##ErrorBody");
		ImGuiDialog::Message("##ErrorMessage", m_ErrorMessage.c_str());
		EndDialogBody();
		const int action = DialogFooter({ FNK_TR("common.copy_details"), FNK_TR("launcher.error.ok") }, 1);
		if (action == 0) ImGui::SetClipboardText(m_ErrorMessage.c_str());
		if (action == 1 || close) {
			m_ErrorMessage.clear();
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}
}
