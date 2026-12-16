#pragma once
#include "Core/Layer.hpp"
#include "Project/LauncherRegistry.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTemplate.hpp"
#include "Core/Export.hpp"
#include "Gui/SplashScreen.hpp"
#include "Graphics/Texture2D.hpp"
#include "Systems/Prerequisites.hpp"
#include "Systems/LauncherSettings.hpp"
#include "Systems/LauncherProjectView.hpp"
#include "Systems/LibraryThumbnails.hpp"
#include "Utils/OwnedTask.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <functional>
#include <future>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

struct ImGuiListClipper;

namespace Funke {

	class LauncherLayer : public Layer {
	public:
		using Layer::Layer;

		void OnAttach(Application& app) override;
		void OnPreRender(Application& app) override;
		void OnUpdate(Application& app, float dt) override;
		void OnDetach(Application& app) override;

		// Shared with the asset-library parser; internal to the launcher.
		enum class AssetLibraryStage : std::uint8_t {
			Idle = 0,
			FetchingManifest,
			Downloading,
			Verifying,
			Extracting,
			Importing,
			Done,
			Error,
		};

		struct AssetLibraryEntry {
			std::string Id;
			std::string Name;
			std::string Author;
			std::string ShortDescription;
			std::string Description;
			std::vector<std::string> Tags;
			std::string Category;
			std::string Version;
			std::string License;
			std::string ThumbnailUrl;
			std::vector<std::string> ScreenshotUrls;
			std::string ArchiveUrl;
			std::string ArchiveSha256;
			std::uint64_t ArchiveSizeBytes = 0;
			std::string ArchiveRootInZip;
			std::string EngineMinVersion;
			std::string EngineMaxVersion;
			std::vector<std::string> RequiredPackages;
			std::string Homepage;
			std::string SourceUrl;
		};

	private:
		LibraryThumbnails m_LibraryThumbnails;
		struct CreateProjectTaskState {
			std::mutex Mutex;
			std::thread Worker;
			std::optional<FunkeProject> CreatedProject;
			std::string Error;
			std::string Stage = "Idle";
			float Progress = 0.0f;
			int BuildExitCode = 0;
			bool Running = false;
			bool Finished = false;
			bool Success = false;
			bool InitialBuildSucceeded = true;
		};

		// Async deep-copy of an existing project; Stage/Progress read by the popup each frame.
		struct DuplicateProjectTaskState {
			std::mutex Mutex;
			std::thread Worker;
			std::optional<FunkeProject> Result;
			std::string Error;
			std::string Stage = "Idle";
			float Progress = 0.0f;
			bool Running = false;
			bool Finished = false;
			bool Success = false;
		};

		// Worker for template saves and refreshes; Stage/Progress read by the popup each frame.
		struct TemplateTaskState {
			std::mutex Mutex;
			std::thread Worker;
			std::optional<ProjectTemplate> Result;
			std::string Error;
			std::string Stage = "Idle";
			float Progress = 0.0f;
			bool Running = false;
			bool Finished = false;
			bool Success = false;
		};

		struct ProjectSizeTaskState {
			std::atomic<bool> Finished{false};
			std::string DisplayText = "unavailable";
			// Joins before the results are destroyed. The worker never owns this state.
			OwnedTask Worker;
		};

		// Async regen → build → spawn pipeline; Stage/Progress read by the overlay each frame.
		struct OpenProjectTaskState {
			std::mutex Mutex;
			std::thread Worker;
			LauncherProjectEntry Entry;
			bool LaunchRuntime = false;
			std::string Stage = "Idle";
			float Progress = 0.0f;
			std::string Error;
			bool Running = false;
			bool Finished = false;
			bool Success = false;
			unsigned long SpawnedProcessId = 0;
			double SpawnedAtUnixMs = 0.0;
		};

		struct AssetLibraryTaskState {
			std::mutex Mutex;
			std::thread Worker;
			std::string EntryId;          // index.json entry id
			std::string DisplayName;      // surfaced to the overlay
			AssetLibraryStage Stage = AssetLibraryStage::Idle;
			float Progress = 0.0f;        // 0..1; per-stage for Downloading
			std::string Error;
			std::string TargetProjectPath; // populated once Importing succeeds
			std::string FinalName;         // resolved project name; registry add happens on the render thread
			bool Running = false;
			bool Finished = false;
			bool Success = false;
		};

		struct AssetLibraryIndex {
			int SchemaVersion = 0;
			std::string GeneratedAt;
			using EntriesList = std::vector<AssetLibraryEntry>;
			std::shared_ptr<const EntriesList> Entries = std::make_shared<const EntriesList>();
			bool Loaded = false;           // false if a fetch hasn't succeeded yet
			bool FetchInFlight = false;
			std::string FetchError;        // last fetch error, if any
			std::chrono::steady_clock::time_point LastRefreshedAt{};
		};

		using SortMode = LauncherSettings::SortMode;

		// "Auto" is a distinct entry so future DPI heuristics can plug in without migrating saved settings; currently behaves like P100.
		using FontScale = LauncherSettings::FontScale;

		using ThemeSetting = LauncherSettings::ThemeSetting;

		using DirectoryNameConvention = LauncherSettings::DirectoryNameConvention;

		enum class LauncherPage : uint8_t {
			Projects = 0,
			AssetLibrary = 1,
			Templates = 2,
			Settings = 3,
			// Sub-page of Projects/Templates: the sidebar keeps the page it was opened from highlighted.
			NewProject = 4,
		};

		void RenderLauncherPanel();
		void RenderSidebar();
		void RenderMyProjectsTab();
		void RenderPrerequisiteBanner();
		void RenderAssetLibraryTab();
		void RenderAssetLibraryDetailModal();
		void RenderAssetLibraryTrustModal();
		void RenderAssetLibraryDoneModal();
		void RenderProjectList();
		void BeginProjectRows(ImGuiListClipper& clipper, const LauncherProjectView::Entries& projects,
			size_t columns, float stride);
		void RenderProjectRows(const std::vector<const LauncherProjectEntry*>& projects, std::string& removePath);
		void RenderProjectGrid(const std::vector<const LauncherProjectEntry*>& projects, std::string& removePath);
		void RenderProjectContextMenu(const LauncherProjectEntry& entry, size_t index, std::string& removePath);
		struct ProjectCard {
			std::string ThumbnailPath;
			std::string RelativeTime;
			std::optional<std::time_t> LastOpened;
			std::optional<std::time_t> UpdatedAt;
		};
		const ProjectCard& GetProjectCard(const LauncherProjectEntry& entry);
		std::unordered_map<std::string, ProjectCard> m_ProjectCards;
		uint64_t m_CardRevision = 0;
		void RenderNewProjectPage();
		void RenderNewProjectForm(float width);
		// Leaves the New Project page for the page it was opened from.
		void EndCreateProject();
		void RunAutomationDialog();
		void RenderDeleteProjectPopups();
		void RenderSettingsPage();
		void SaveProjectDefaults();
		void RenderProjectInfoPopup();
		void RenderErrorPopup();
		void RenderLanguageRestartModal();
		void RenderRenameProjectPopup();
		void RequestProjectRename(const LauncherProjectEntry& entry);
		void RenderDuplicateProjectPopup();
		void RequestProjectDuplicate(const LauncherProjectEntry& entry);
		void StartDuplicateProjectAsync(const std::string& sourceRoot, const std::string& newName,
			const std::string& location, const std::string& directoryName);
		void PollDuplicateProjectTask();
		void ResetDuplicateProjectTask(bool clearWorker = true);
		void RemoveProjectFromList(const LauncherProjectEntry& entry);
		void BeginCreateProject();
		const LauncherProjectEntry* GetSelectedProject() const;

		// Deferred via m_OpenErrorPopup so it's safe to call inside an ImGui::Begin*-scope.
		void ShowError(std::string message);
		void OpenProject(const LauncherProjectEntry& entry);
		void ExecuteProject(const LauncherProjectEntry& entry);
		void OpenProjectInExplorer(const LauncherProjectEntry& entry);
		void BrowseForExistingProject();
		void BrowseForDefaultProjectsLocation();
		void RequestProjectDelete(const LauncherProjectEntry& entry);
		bool DeleteProjectFromDisk(const LauncherProjectEntry& entry);
		void StartCreateProjectAsync(const std::string& name, const std::string& location,
			const std::string& directoryName, bool initializeGit,
			std::optional<ProjectTemplate> projectTemplate);
		void RenderTemplatePicker();
		const ProjectTemplate* GetSelectedTemplate() const;
		void RefreshProjectTemplates();
		void PollProjectTemplates(bool wait = false);
		void FilterProjectTemplates(const std::string& category, const std::string& query);
		void RequestSaveAsTemplate(const LauncherProjectEntry& entry);
		void RenderSaveTemplatePopup();
		void PollSaveTemplateTask();
		using TemplateTaskWork = std::function<bool(ProjectTemplate& outTemplate, std::string& outError,
			const ProjectTemplates::ProgressCallback& progress)>;
		static void StartTemplateTask(TemplateTaskState& task, TemplateTaskWork work);
		// True once the worker finished; the task is reset and ready for the next run.
		static bool PollTemplateTask(TemplateTaskState& task, std::optional<ProjectTemplate>& outResult, std::string& outError);
		static void ResetTemplateTask(TemplateTaskState& task, bool clearWorker = true);
		static void RenderTemplateTaskProgress(TemplateTaskState& task);
		void RenderDeleteTemplatePopup();
		void OpenUserTemplatesFolder();
		void BeginCreateProjectFromTemplate(const std::string& templateId);

		// Templates page.
		void RenderTemplatesTab();
		void RenderTemplateTiles(const std::vector<const ProjectTemplate*>& templates);
		void RenderTemplateContextMenu(const ProjectTemplate& projectTemplate);
		void RequestEditTemplate(const ProjectTemplate& projectTemplate);
		void RenderEditTemplatePopup();
		void RenderRefreshTemplatePopup();
		void PollRefreshTemplateTask();
		void OpenTemplateSourceProject(const ProjectTemplate& projectTemplate);
		// Cached by file path and re-checked every 2s, like the project thumbnails.
		const Texture2D* GetCachedImage(const std::string& filePath);
		void PollCreateProjectTask();
		void ResetCreateProjectTask(bool clearWorker = true);
		void StartProjectLaunch(const LauncherProjectEntry& entry, bool launchRuntime);
		void OpenProjectWorkerBody(const LauncherProjectEntry& entry, bool launchRuntime);
		void PollOpenProjectTask();
		void WriteProjectOpenReport(bool complete, bool success, unsigned long pid, double spawnedAtUnixMs, const std::string& error) const;

		void UpdateProgressPopup();

		// Asset library: fetch index, queue downloads, poll worker.
		void StartFetchAssetLibraryIndex();
		void StartAssetLibraryDownload(const AssetLibraryEntry& entry);
		void AssetLibraryDownloadWorkerBody(AssetLibraryEntry entry, std::string baseDir);
		void PollAssetLibraryTask();
		// Returns the cached entry by id, or nullptr if no longer present.
		const AssetLibraryEntry* FindAssetLibraryEntry(std::string_view id) const;
		// Convenience: build the localized stage string for the overlay.
		std::string AssetLibraryStageText(AssetLibraryStage stage,
			std::string_view displayName) const;
		std::shared_ptr<ProjectSizeTaskState> GetOrStartProjectSizeTask(const LauncherProjectEntry& entry);
		std::string GetProjectSizeDisplayText(const LauncherProjectEntry& entry);
		const LauncherProjectView::Entries& GetSortedProjectsView();
		void RefreshProjectsList();
		float GetEffectiveFontScale() const;
		bool IsEffectiveThemeDark() const;
		void ApplyLauncherThemeIfNeeded();

		LauncherSettings m_Settings;
		LauncherRegistry m_Registry;
		struct ProjectScan {
			LauncherRegistry Registry;
			bool Pruned = false;
		};
		void StartProjectValidation(bool reload = true);
		std::future<ProjectScan> m_ProjectValidation;
		bool m_ReloadQueued = false;
		uint64_t m_ValidationRevision = 0;
		LauncherProjectView m_ProjectView;
		std::unordered_map<std::string, std::shared_ptr<ProjectSizeTaskState>> m_ProjectSizeTasks;
		// Avoid starting a filesystem walk for every project on a fast scroll.
		std::array<std::weak_ptr<ProjectSizeTaskState>, 2> m_ActiveSizeScans;
		// Cached filesystem creation timestamps keyed by project path, so
		// "Created" sort doesn't stat the disk every frame. Populated lazily.
		using CreationDates = std::unordered_map<std::string, std::int64_t>;
		CreationDates m_CreatedAtCache;
		std::future<CreationDates> m_CreationDates;
		uint64_t m_CreationDatesRevision = UINT64_MAX;

		std::optional<bool> m_LastAppliedDarkTheme;
		// FUNKE_LAUNCHER_THEME=dark|light: shown for this run only, never saved.
		std::optional<bool> m_ThemeOverrideDark;

		char m_SettingsLocationBuffer[1024]{};
		bool m_SettingsLocationDirty = false;
		char m_SettingsCompanyBuffer[256]{};
		bool m_SettingsCompanyDirty = false;

		char m_NewProjectName[256]{};
		char m_NewProjectLocation[512]{};
		bool m_NewProjectInitializeGit = true;
		std::string m_CreateError;
		// Re-discovered each time the New Project page opens so new template folders show up without a restart.
		std::future<std::vector<ProjectTemplate>> m_TemplateDiscovery;
		bool m_TemplateDiscoveryQueued = false;
		std::vector<ProjectTemplate> m_ProjectTemplates;
		std::vector<std::string> m_TemplateCategories;
		size_t m_CustomTemplateCount = 0;
		struct TemplateFilter {
			std::string Category;
			std::string Query;
			std::vector<const ProjectTemplate*> All, BuiltIn, Custom;
		};
		std::optional<TemplateFilter> m_TemplateFilter;
		std::string m_SelectedTemplateId;
		std::string m_TemplateCategoryFilter;
		std::string m_NewProjectTemplateSearch;
		LauncherPage m_CreateReturnPage = LauncherPage::Projects;
		bool m_FocusNewProjectName = false;
		// "Folder already exists" is re-checked when the target path changes and about once a second.
		std::string m_NewProjectCheckedPath;
		bool m_NewProjectPathExists = false;
		std::chrono::steady_clock::time_point m_NewProjectPathCheckedAt{};

		std::optional<LauncherProjectEntry> m_PendingTemplateProject;
		bool m_OpenSaveTemplatePopup = false;
		bool m_IsSavingTemplate = false;
		char m_TemplateNameBuffer[128]{};
		char m_TemplateDescriptionBuffer[512]{};
		char m_TemplateCategoryBuffer[64]{};
		std::string m_SaveTemplateError;
		// Set once the worker succeeds; the popup then switches to its "saved" state.
		std::optional<ProjectTemplate> m_SavedTemplate;
		TemplateTaskState m_SaveTemplateTask;

		std::optional<ProjectTemplate> m_PendingDeleteTemplate;
		bool m_OpenDeleteTemplatePopup = false;
		std::string m_DeleteTemplateError;

		std::string m_TemplatePageSearch;
		std::string m_TemplatePageCategory;
		std::string m_TemplatePageSelectedId;
		// Deferred to after the tile loop: creating a project rediscovers m_ProjectTemplates.
		std::optional<std::string> m_PendingNewProjectTemplateId;

		std::optional<ProjectTemplate> m_PendingEditTemplate;
		bool m_OpenEditTemplatePopup = false;
		char m_EditTemplateNameBuffer[128]{};
		char m_EditTemplateDescriptionBuffer[512]{};
		char m_EditTemplateCategoryBuffer[64]{};
		char m_EditTemplateSourceBuffer[512]{};
		std::string m_EditTemplateError;

		std::optional<ProjectTemplate> m_PendingRefreshTemplate;
		bool m_OpenRefreshTemplatePopup = false;
		bool m_IsRefreshingTemplate = false;
		bool m_CloseRefreshTemplatePopup = false;
		std::string m_RefreshTemplateError;
		TemplateTaskState m_RefreshTemplateTask;

		bool m_IsCreating = false;
		std::string m_DeferredUpdatePath;
		CreateProjectTaskState m_CreateTask;
		std::future<PrerequisiteStatus> m_PrerequisiteProbe;
		PrerequisiteStatus m_Prerequisites;
		std::optional<LauncherProjectEntry> m_PendingCreatedProjectOpen;

		bool m_IsOpening = false;
		std::chrono::steady_clock::time_point m_OpenStartTime;
		std::string m_OpeningProjectName;
		OpenProjectTaskState m_OpenTask;
		std::string m_AutomationOpenProject;
		std::string m_AutomationOpenReport;
		bool m_AutomationOpenStarted = false;
		double m_AutomationOpenStartedAtUnixMs = 0.0;
		std::chrono::steady_clock::time_point m_AutomationOpenStart;

		// Single-slot: only one library download in flight at a time.
		AssetLibraryIndex m_AssetLibrary;
		AssetLibraryTaskState m_AssetLibraryTask;
		// Surface an index-fetch failure exactly once per attempt (sticky, not edge —
		// an auto-fetch can fail between two polls). Re-armed when a new fetch starts.
		bool m_AssetLibraryFetchErrorReported = false;
		// Auto-fetch the index once per session on first tab open; failures don't auto-retry (Refresh is manual).
		bool m_AssetLibraryAutoFetchAttempted = false;
		std::string m_LauncherSearch;
		std::string m_AssetLibrarySelectedTag;     // empty = "All tags"
		std::string m_AssetLibraryDetailEntryId;
		int m_AssetLibraryDetailScreenshot = 0;
		// One-shot: when set, the trust modal opens with this entry pending.
		// After ack the worker is kicked off and the field cleared.
		std::optional<AssetLibraryEntry> m_PendingTrustedDownload;
		bool m_OpenAssetLibraryDetailPopup = false;
		bool m_OpenAssetLibraryTrustPopup = false;
		bool m_OpenAssetLibraryDonePopup = false;

		std::optional<LauncherProjectEntry> m_PendingDeleteProject;
		bool m_OpenDeleteConfirmPopup = false;
		bool m_OpenDeleteFinalConfirmPopup = false;
		std::string m_DeleteError;

		// m_EngineVersionCache memoises the parsed engineVersion; invalidated alongside m_CreatedAtCache in RefreshProjectsList.
		std::optional<LauncherProjectEntry> m_PendingInfoProject;
		bool m_OpenInfoPopup = false;
		mutable std::unordered_map<std::string, std::string> m_EngineVersionCache;

		std::optional<LauncherProjectEntry> m_PendingRenameProject;
		bool m_OpenRenamePopup = false;
		char m_RenameBuffer[256]{};

		std::optional<LauncherProjectEntry> m_PendingDuplicateProject;
		bool m_OpenDuplicatePopup = false;
		bool m_CloseDuplicatePopup = false;
		bool m_IsDuplicating = false;
		char m_DuplicateNameBuffer[256]{};
		char m_DuplicateLocationBuffer[512]{};
		std::string m_DuplicateError;
		DuplicateProjectTaskState m_DuplicateTask;

		std::string m_SelectedProjectPath;
		std::string m_ActiveCardPath;
		size_t m_ActiveCardIndex = 0;

		LauncherPage m_ActivePage = LauncherPage::Projects;

		using ProjectViewMode = LauncherSettings::ProjectViewMode;

		struct ThumbnailDecode {
			std::string Path;
			std::filesystem::file_time_type Stamp{};
			std::future<std::unique_ptr<ImageData>> Image;
		};
		void PumpThumbnailDecodes();
		std::array<ThumbnailDecode, 2> m_ThumbnailDecodes;
		size_t m_NextThumbnailDecode = 0;

		struct ProjectThumbnail {
			Texture2D Texture;
			int LastUsedFrame = -1;
			const ThumbnailDecode* Pending = nullptr;
			std::filesystem::file_time_type Stamp{};
			std::chrono::steady_clock::time_point CheckedAt{};
		};
		std::unordered_map<std::string, ProjectThumbnail> m_ProjectThumbnails;
		bool m_TrimThumbnails = false;
		int m_LastThumbnailRefreshFrame = -1;
		Texture2D m_LogoTexture;
		bool m_LogoLoadAttempted = false;

		// Two slots so launching the runtime via "Execute" doesn't make "Open In Editor" think the project is already open.
		struct RunningProjectProcesses {
			unsigned long EditorPid = 0;
			unsigned long RuntimePid = 0;
		};
		std::unordered_map<std::string, RunningProjectProcesses> m_RunningProjects;

		std::string m_ErrorMessage;
		bool m_OpenErrorPopup = false;

		bool m_OpenLanguageRestartPopup = false;
		// Edge-detect: fire the download-result window once when a language/font download finishes.
		bool m_LanguageDownloadWasRunning = false;

		// Startup splash + deferred heavy startup (registry scan) that runs
		// behind it, so the splash holds until the launcher is actually ready.
		EditorRuntime::SplashScreen m_Splash;
		bool m_StartupWorkDone = false;
		double m_LastInteraction = 0.0;
		// FUNKE_LAUNCHER_DIALOG: opens one dialog on the first project after startup, for screenshots.
		std::string m_AutomationDialog;
	};

}
