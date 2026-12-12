#include <pch.hpp>
#include "Gui/PackageManagerPanel.hpp"
#include "Gui/ImGuiDialog.hpp"

#include "Core/Log.hpp"
#include "Core/PackageHost.hpp"
#include "Gui/EditorTheme.hpp"
#include "Gui/EditorUI.hpp"
#include "Gui/ImGuiImplWebGPU.hpp"
#include "Gui/ImGuiUtils.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SpecialFolder.hpp"
#include "Utils/PackageToolPath.hpp"
#include "Utils/Process.hpp"

#include <fstream>
#include <sstream>

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "Core/Platform.hpp"
#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"

namespace Funke {

	namespace {

		constexpr const char* k_FunkeRegistryUrl =
			"https://raw.githubusercontent.com/Ben-Scr/Funke-PackageRegistry/main/index.json";

		// FUNKE_PACKAGE_REGISTRY_URL points tests at a local registry.
		const char* RegistryOverrideUrl() {
			const char* url = std::getenv("FUNKE_PACKAGE_REGISTRY_URL");
			return url && *url ? url : nullptr;
		}

		std::string RegistryUrl() {
			const char* url = RegistryOverrideUrl();
			return url ? url : k_FunkeRegistryUrl;
		}

		bool MatchesFilter(const std::string& haystack, const char* filter) {
			if (!filter || filter[0] == '\0') return true;
			return StringHelper::ToLower(haystack).find(StringHelper::ToLower(filter)) != std::string::npos;
		}

		// NuGet IDs are case-insensitive — dotnet may write different casing than the search API.
		bool EqualsIgnoreCase(const std::string& a, const std::string& b) {
			if (a.size() != b.size()) return false;
			for (size_t i = 0; i < a.size(); ++i) {
				const unsigned char ca = static_cast<unsigned char>(a[i]);
				const unsigned char cb = static_cast<unsigned char>(b[i]);
				if (std::tolower(ca) != std::tolower(cb)) return false;
			}
			return true;
		}

		bool IsSha256Hex(std::string_view value) {
			return value.size() == 64
				&& std::all_of(value.begin(), value.end(), [](unsigned char c) {
					return std::isxdigit(c) != 0;
				});
		}

		constexpr float k_CardPadding = 10.0f;

		// Package rows sit in cards; callers must pair these inside the row's PushID scope.
		void BeginPackageCard() {
			EditorUI::BeginCard("##pkg");
			ImGui::Dummy(ImVec2(0.0f, k_CardPadding * 0.5f));
			ImGui::Indent(k_CardPadding);
			ImGui::PushTextWrapPos(ImGui::GetContentRegionMax().x - k_CardPadding);
		}

		void EndPackageCard() {
			ImGui::PopTextWrapPos();
			ImGui::Unindent(k_CardPadding);
			ImGui::Dummy(ImVec2(0.0f, k_CardPadding * 0.5f));
			EditorUI::EndCard();
			ImGui::Spacing();
		}

		// X for a right-aligned row button inside a package card.
		float CardButtonX(float buttonWidth) {
			return ImGui::GetContentRegionMax().x - buttonWidth - k_CardPadding;
		}

	} // namespace

	void PackageManagerPanel::Initialize(PackageManager* manager) {
		m_Manager = manager;
		m_AutomationTask = std::make_shared<AutomationTaskState>();
		m_DiskInstallTask = std::make_shared<DiskInstallTaskState>();
		m_RegistryFetchTask = std::make_shared<RegistryFetchTaskState>();
		m_CloudInstallTask = std::make_shared<CloudInstallTaskState>();
		m_GitInstallTask = std::make_shared<GitInstallTaskState>();
		m_NewPackageTask = std::make_shared<NewPackageTaskState>();
		m_PlatformPickTask = std::make_shared<DiskInstallTaskState>();
	}

	void PackageManagerPanel::Shutdown() {
		// Wait for every worker before tearing down the state they touch.
		if (m_AutomationWorker.joinable()) {
			m_AutomationWorker.join();
		}
		if (m_RegistryFetchWorker.joinable()) {
			m_RegistryFetchWorker.join();
		}
		if (m_CloudInstallWorker.joinable()) {
			m_CloudInstallWorker.join();
		}
		if (m_GitInstallWorker.joinable()) {
			m_GitInstallWorker.join();
		}
		if (m_NewPackageWorker.joinable()) {
			m_NewPackageWorker.join();
		}
		// An update whose build never reported back returns the project to its earlier packages.
		m_PendingTransaction.reset();
		m_RollbackRebuildRunning = false;
		// Drain futures explicitly before nulling m_Manager: std::async destructors block, which would stall the UI thread.
		if (m_OperationFuture.valid()) {
			m_OperationFuture.wait();
		}
		if (m_SearchFuture.valid()) {
			m_SearchFuture.wait();
		}
		m_Manager = nullptr;
		m_SearchResults.clear();
		m_InstalledNuGetPackages.clear();
		m_AllManifests.clear();
		m_RegistryEntries.clear();
		m_AutomationTask.reset();
		m_DiskInstallTask.reset();
		m_RegistryFetchTask.reset();
		m_CloudInstallTask.reset();
		m_GitInstallTask.reset();
		m_NewPackageTask.reset();
		m_PlatformPickTask.reset();
		m_PlatformPackages.clear();
	}

	void PackageManagerPanel::Render() {
		// Poll async NuGet search/operation futures (legacy flow).
		if (m_IsSearching && m_SearchFuture.valid()) {
			if (m_SearchFuture.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
				m_SearchResults = m_SearchFuture.get();
				m_IsSearching = false;
				m_StatusMessage = std::to_string(m_SearchResults.size()) + " NuGet results";
				m_StatusIsError = false;
			}
		}
		if (m_IsOperating && m_OperationFuture.valid()) {
			if (m_OperationFuture.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
				auto result = m_OperationFuture.get();
				m_IsOperating = false;
				m_StatusMessage = result.Message;
				m_StatusIsError = !result.Success;

				// Refresh from disk now — dotnet may partially write the .csproj on failure.
				if (m_Manager) {
					m_InstalledNuGetPackages = m_Manager->GetInstalledPackages();
					m_InstalledNuGetDirty = false;

					for (auto& pkg : m_SearchResults) {
						bool installed = false;
						std::string installedVersion;
						for (const auto& inst : m_InstalledNuGetPackages) {
							if (EqualsIgnoreCase(pkg.Id, inst.Id)) {
								installed = true;
								installedVersion = inst.Version;
								break;
							}
						}
						pkg.IsInstalled = installed;
						pkg.InstalledVersion = installed ? installedVersion : "";
					}
				}

				if (m_Manager && m_Manager->NeedsReload()) {
					if (ScriptEngine::IsInitialized())
						ScriptSystem::ReloadManagedAssemblies();
					m_Manager->ClearReloadFlag();
				}
			}
		}

		Update();

		// Same structure as Editor Preferences: tabs first, then the active page in its own scroll area.
		int activeTab = -1;
		if (EditorUI::BeginTabBar("##PackageManagerTabs", ImGuiTabBarFlags_None, /*tabListPopup=*/false)) {
			constexpr const char* tabs[] = { "Search Packages", "In Project", "Platforms" };
			for (int i = 0; i < IM_ARRAYSIZE(tabs); ++i) {
				if (EditorUI::BeginTabItem(tabs[i])) {
					activeTab = i;
					EditorUI::EndTabItem();
				}
			}
			EditorUI::EndTabBar();
		}
		if (activeTab >= 0) {
			if (activeTab == 2 && m_TabIndex != 2) m_PlatformPackagesDirty = true;
			m_TabIndex = activeTab;
			// One text line stays free below for the status strip.
			const float statusHeight = ImGui::GetTextLineHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
			if (ImGui::BeginChild("##PackageManagerPage", ImVec2(0.0f, -statusHeight), ImGuiChildFlags_NavFlattened)) {
				if (activeTab == 0) RenderSearchPackagesTab();
				else if (activeTab == 1) RenderInstalledPackagesTab();
				else RenderPlatformPackagesTab();
			}
			ImGui::EndChild();
		}

		// Status strip — pinned to the bottom of the panel.
		if (m_IsOperating) {
			EditorUI::StatusText(EditorUI::Tone::Warning, m_StatusMessage.c_str());
		}
		else if (m_StatusIsError) {
			EditorUI::StatusText(EditorUI::Tone::Error, m_StatusMessage.c_str());
		}
		else if (!m_StatusMessage.empty()) {
			EditorUI::StatusText(EditorUI::Tone::Neutral, m_StatusMessage.c_str());
		}

		// Floating install-windows opened from the "+" menu.
		RenderGitInstallWindow();
		RenderNuGetInstallWindow();
		RenderNewPackageWindow();
		RenderInstallErrorPopup();
	}

	void PackageManagerPanel::Update() {
		PollAutomationTask();
		PollDiskInstallTask();
		PollRegistryFetchTask();
		PollCloudInstallTask();
		PollGitInstallTask();
		PollNewPackageTask();
		PollPlatformPickTask();
		RefreshManifestsIfDirty();
		RefreshRegistryIfDirty();
	}

	bool PackageManagerPanel::GetActiveLoadingPopup(std::string& outTitle,
		std::string& outStage, float& outProgress) {
		if (m_CloudInstallTask && m_CloudInstallTask->Running.load(std::memory_order_acquire)) {
			std::scoped_lock lock(m_CloudInstallTask->Mutex);
			outTitle = m_CloudInstallTask->Title;
			outStage = m_CloudInstallTask->Stage;
			outProgress = m_CloudInstallTask->Progress;
			return true;
		}
		if (m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire)) {
			std::scoped_lock lock(m_AutomationTask->Mutex);
			outTitle = m_AutomationTask->Title;
			outStage = m_AutomationTask->Stage;
			outProgress = m_AutomationTask->Progress;
			return true;
		}
		// These report no fraction; the bar loops while they run.
		const float pulse = static_cast<float>(std::fmod(ImGui::GetTime() * 0.4, 1.0));
		if (m_IsOperating && m_OperationFuture.valid()) {
			outTitle = (m_OperationWasInstall ? "Installing " : "Removing ") + m_OperationTarget + "...";
			outStage = m_StatusMessage;
			outProgress = pulse;
			return true;
		}
		if (m_GitInstallTask && m_GitInstallTask->Running.load(std::memory_order_acquire)) {
			outTitle = "Installing Package from Git...";
			outStage = "Cloning repository...";
			outProgress = pulse;
			return true;
		}
		if (m_NewPackageTask && m_NewPackageTask->Running.load(std::memory_order_acquire)) {
			std::scoped_lock lock(m_NewPackageTask->Mutex);
			outTitle = "Creating " + m_NewPackageTask->PackageName + "...";
			outStage = "Scaffolding the package...";
			outProgress = pulse;
			return true;
		}
		return false;
	}

	void PackageManagerPanel::RenderInstallErrorPopup() {
		if (m_OpenInstallErrorPopup) {
			ImGui::OpenPopup("Package install failed");
			m_OpenInstallErrorPopup = false;
		}

		// Center on the next display.
		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		ImGuiDialog::NextMessageWindow();

		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		if (ImGuiDialog::BeginModal("Package install failed", nullptr,
				ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
			ImGui::PushTextWrapPos(ImGui::GetContentRegionAvail().x);
			EditorUI::StatusText(EditorUI::Tone::Error, "Installation could not complete.");
			ImGui::Spacing();
			ImGuiDialog::Message("##InstallError", m_InstallErrorMessage.c_str());
			ImGui::PopTextWrapPos();

			const int clicked = EditorUI::DialogFooter({ "Copy details", "Close" }, 1);
			if (clicked == 0) {
				ImGui::SetClipboardText(m_InstallErrorMessage.c_str());
			}
			if (clicked == 1 ||
				ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
				ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
				m_InstallErrorMessage.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}

	void PackageManagerPanel::RefreshManifestsIfDirty() {
		if (!m_ManifestsDirty) return;
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const std::string projectRoot = project ? project->RootDirectory : std::string{};
		m_AllManifests = FunkePackageInstaller::EnumerateAll(projectRoot);
		m_Resolution = project ? FunkePackageInstaller::ResolveProject(*project, m_AllManifests) : PackageResolution{};

		m_Lock = {};
		m_MissingLockedPackages.clear();
		if (project) {
			std::string lockError;
			if (!PackageLock::TryLoad(project->RootDirectory, m_Lock, &lockError)) {
				FNK_WARN_TAG("FunkePackages", "{}", lockError);
			}
			for (const PackageLockEntry& entry : m_Lock.Packages) {
				const bool onDisk = std::any_of(m_AllManifests.begin(), m_AllManifests.end(),
					[&](const FunkePackageManifest& manifest) { return manifest.Name == entry.Name; });
				if (!onDisk) m_MissingLockedPackages.push_back(entry);
			}
		}
		m_ManifestsDirty = false;
	}

	// ── Search Packages tab ────────────────────────────────────────────────────────

	void PackageManagerPanel::RenderSearchPackagesTab() {
		EditorUI::BeginToolbar("##PackageSearchToolbar");

		// Filter fills the row minus the "+" button and the separator slot (two gaps + 7px hairline).
		const float plusWidth = ImGui::GetFrameHeight();
		const float trailingWidth = plusWidth + ImGui::GetStyle().ItemSpacing.x * 2.0f + 7.0f;
		EditorUI::SearchField("##FunkeFilter", m_FunkeSearchFilterBuffer, sizeof(m_FunkeSearchFilterBuffer),
			"Filter packages...", std::max(1.0f, ImGui::GetContentRegionAvail().x - trailingWidth));
		EditorUI::ToolbarSeparator();

		const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
		// "Create new package" works without a project (engine-developer flow targeting
		// `<repo>/packages/`). The other entries still need a project — they install
		// into the project's csproj / allow-list. Gate them individually inside the popup.
		const bool canOpenMenu = !m_IsOperating && !automating;
		const bool canInstallToProject = ProjectManager::GetCurrentProject() && canOpenMenu;
		if (!canOpenMenu) ImGui::BeginDisabled();
		if (EditorUI::IconButton("##AddPackage", "plus", nullptr, false, false, plusWidth)) {
			ImGui::OpenPopup("##AddPackageMenu");
		}
		if (!canOpenMenu) ImGui::EndDisabled();
		EditorUI::Tooltip(canOpenMenu ? "Add a package" : "Wait for current operation to finish");

		// Must stay inside the toolbar child: OpenPopup above resolves against its ID stack.
		if (ImGui::BeginPopup("##AddPackageMenu")) {
			if (ImGui::MenuItem("Create new package...")) {
				m_NewPackageNameBuffer[0] = '\0';
				m_NewPackageDescriptionBuffer[0] = '\0';
				m_NewPackageLayerNative = true;
				m_NewPackageLayerStandalone = false;
				m_NewPackageLayerCsharp = false;
				m_NewPackageTarget = ProjectManager::GetCurrentProject() ? 1 : 0;
				m_NewPackageError.clear();
				m_ShowNewPackageWindow = true;
			}
			ImGui::Separator();
			if (!canInstallToProject) ImGui::BeginDisabled();
			if (ImGui::MenuItem("Install package from disk")) {
				HandleDiskInstall();
			}
			if (ImGui::MenuItem("Install package from git URL")) {
				m_GitHubUrlBuffer[0] = '\0';
				m_ShowGitInstallWindow = true;
			}
			if (ImGui::MenuItem("Install package from NuGet")) {
				m_ShowNuGetInstallWindow = true;
			}
			if (!canInstallToProject) ImGui::EndDisabled();
			ImGui::EndPopup();
		}

		EditorUI::EndToolbar();

		if (EditorUI::SectionHeader("Engine Modules", true)) {
			RenderEngineModulesSection(RowMode::ShowAll);
		}

		if (EditorUI::SectionHeader("Funke Registry", true)) {
			RenderFunkeRegistrySection();
		}
	}

	void PackageManagerPanel::RenderFunkeRegistrySection() {
		// Refresh row — manual re-fetch + status line. The fetch worker runs
		// off the main thread (kicked by RefreshRegistryIfDirty), so the
		// button just sets the dirty flag.
		const bool fetching = m_RegistryFetchTask
			&& m_RegistryFetchTask->Running.load(std::memory_order_acquire);
		if (fetching) ImGui::BeginDisabled();
		if (ImGui::Button("Refresh registry")) {
			m_RegistryDirty = true;
		}
		if (fetching) ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();
		if (fetching) {
			EditorUI::StatusText(EditorUI::Tone::Warning, "Fetching...");
		}
		else if (m_RegistryStatusIsError) {
			EditorUI::StatusText(EditorUI::Tone::Error, m_RegistryStatusMessage.c_str());
		}
		else if (!m_RegistryStatusMessage.empty()) {
			EditorUI::StatusText(EditorUI::Tone::Neutral, m_RegistryStatusMessage.c_str());
		}
		ImGui::Spacing();

		// Track which on-disk engine packages we've already rendered so we
		// can skip duplicate cloud rows for packages already installed/present.
		std::vector<std::string> seenNames;
		seenNames.reserve(m_AllManifests.size());

		int shown = 0;
		for (const auto& manifest : m_AllManifests) {
			if (!manifest.IsEngine) continue;
			seenNames.push_back(manifest.Name);
			if (!MatchesFilter(manifest.Name, m_FunkeSearchFilterBuffer)) continue;
			RenderFunkePackageRow(manifest, "search-engine", RowMode::ShowAll);
			++shown;
		}

		// Cloud-only entries: anything in m_RegistryEntries not present on disk.
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool cloudInstalling = m_CloudInstallTask
			&& m_CloudInstallTask->Running.load(std::memory_order_acquire);
		const bool automating = m_AutomationTask
			&& m_AutomationTask->Running.load(std::memory_order_acquire);
		const bool canInstall = (project != nullptr) && !m_IsOperating && !automating && !cloudInstalling;

		for (const auto& manifest : m_AllManifests) {
			if (manifest.IsEngine) continue;
			const bool inRegistry = FindRegistryPackage(m_RegistryEntries, manifest.Name) != nullptr;
			if (!inRegistry) continue;
			seenNames.push_back(manifest.Name);
			if (!MatchesFilter(manifest.Name, m_FunkeSearchFilterBuffer)) continue;
			RenderFunkePackageRow(manifest, "search-registry", RowMode::ShowAll);
			++shown;
		}

		for (const auto& entry : m_RegistryEntries) {
			if (std::find(seenNames.begin(), seenNames.end(), entry.Name) != seenNames.end()) {
				continue; // already rendered above (engine or installed-from-registry)
			}
			if (!MatchesFilter(entry.Name, m_FunkeSearchFilterBuffer)) continue;

			ImGui::PushID(("registry:" + entry.Name).c_str());
			BeginPackageCard();

			// Show the release that would actually be installed; fall back to the newest for context.
			const RegistryPackageVersion* compatible = entry.FindBest(VersionRange::Any(), GetEngineCompatibilityVersion());
			const RegistryPackageVersion* shownVersion = compatible ? compatible : entry.Latest();

			ImGui::AlignTextToFramePadding();
			ImGui::TextColored(EditorTheme::Colors::Info(), "%s", entry.Name.c_str());
			ImGui::SameLine();
			ImGui::TextDisabled("v%s", shownVersion->VersionText.c_str());

			const float buttonWidth = 90.0f;
			ImGui::SameLine(CardButtonX(buttonWidth));
			const bool installable = canInstall && compatible != nullptr;
			if (!installable) ImGui::BeginDisabled();
			if (EditorUI::Button("Install", EditorUI::ButtonVariant::Primary, ImVec2(buttonWidth, 0))) {
				HandleRegistryInstall(entry.Name, false);
			}
			if (!installable) ImGui::EndDisabled();
			if (!compatible) {
				EditorUI::Tooltip(("No release supports Funke " + GetEngineCompatibilityVersion().ToString()
					+ (shownVersion->EngineRange.empty() ? std::string() : " (newest needs " + shownVersion->EngineRange + ")")).c_str());
			}

			// Layer badges. We don't have an on-disk manifest yet, so synthesize
			// one from the registry entry — RenderLayerBadges only reads the
			// three Has*Layer bools (and Name for the imgui id), nothing else.
			FunkePackageManifest pseudoManifest;
			pseudoManifest.Name = entry.Name;
			pseudoManifest.HasNativeLayer = entry.HasNativeLayer;
			pseudoManifest.HasNativeStandaloneLayer = entry.HasNativeStandaloneLayer;
			pseudoManifest.HasCSharpLayer = entry.HasCSharpLayer;
			RenderLayerBadges(pseudoManifest);

			if (!entry.Description.empty()) {
				ImGui::TextWrapped("%s", entry.Description.c_str());
			}
			if (!shownVersion->EngineRange.empty()) {
				ImGui::TextDisabled("Engine: %s", shownVersion->EngineRange.c_str());
			}
			// Missing dependencies are installed along with the package.
			RenderDependencyLine(shownVersion->Dependencies);
			RenderModuleRequirementLine(shownVersion->Modules);
			EndPackageCard();
			ImGui::PopID();
			++shown;
		}

		if (shown == 0) {
			if (m_RegistryEntries.empty() && m_AllManifests.empty()) {
				EditorUI::EmptyState("No packages available yet.", "Use Refresh registry to fetch the package list.");
			}
			else {
				EditorUI::EmptyState("No packages match the filter.");
			}
		}
	}

	void PackageManagerPanel::HandleDiskInstall() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			m_StatusMessage = "Open a project before installing a package.";
			m_StatusIsError = true;
			return;
		}

		// Already in flight — ignore re-clicks.
		if (m_DiskInstallTask && m_DiskInstallTask->Running.load(std::memory_order_acquire)) {
			return;
		}

		// The OS dialog reports back on its own thread; the main thread polls in PollDiskInstallTask.
		{
			std::scoped_lock lock(m_DiskInstallTask->Mutex);
			m_DiskInstallTask->Finished = false;
			m_DiskInstallTask->PickedPath.clear();
		}
		m_DiskInstallTask->Running.store(true, std::memory_order_release);

		m_StatusMessage = "Choose a package folder...";
		m_StatusIsError = false;

		auto state = m_DiskInstallTask;
		Platform::PickFolderAsync([state](std::optional<std::filesystem::path> picked) {
			std::scoped_lock lock(state->Mutex);
			// Clear Running inside the mutex so any observer seeing Running==false is guaranteed to see Finished==true.
			state->Running.store(false, std::memory_order_release);
			state->PickedPath = picked ? Path::ToUtf8(*picked) : std::string();
			state->Finished = true;
		});
	}

	void PackageManagerPanel::PollDiskInstallTask() {
		if (!m_DiskInstallTask) return;

		bool finished = false;
		std::string picked;
		{
			std::scoped_lock lock(m_DiskInstallTask->Mutex);
			finished = m_DiskInstallTask->Finished;
			if (finished) picked = std::move(m_DiskInstallTask->PickedPath);
		}
		if (!finished) return;

		// Clear Finished so we don't re-process. Worker has already cleared Running.
		{
			std::scoped_lock lock(m_DiskInstallTask->Mutex);
			m_DiskInstallTask->Finished = false;
			m_DiskInstallTask->PickedPath.clear();
		}

		// User cancelled — clear transient status.
		if (picked.empty()) {
			if (m_StatusMessage == "Choose a package folder...") {
				m_StatusMessage.clear();
			}
			return;
		}

		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			m_StatusMessage = "Project closed before install completed.";
			m_StatusIsError = true;
			return;
		}

		auto result = FunkePackageInstaller::InstallFromLocal(picked, project->PackagesDirectory);
		m_StatusMessage = result.Message;
		m_StatusIsError = !result.Success;
		if (!result.Success) return;

		if (!result.PackageName.empty()) {
			FunkePackageInstaller::InstallToProject(*project, result.PackageName);
			// The source folder is machine-specific, so the lock only records that it was a local copy.
			std::string installedVersion;
			for (const FunkePackageManifest& manifest : FunkePackageInstaller::EnumeratePackages(project->PackagesDirectory, false)) {
				if (manifest.Name == result.PackageName) installedVersion = manifest.Version;
			}
			FunkePackageInstaller::UpdateLock(*project, { PackageLockEntry{ result.PackageName,
				installedVersion, "local", {}, {}, {} } });
		}
		m_ManifestsDirty = true;
		StartPostInstallAutomation(result.PackageName);
	}

	// ── New-Package wizard ──────────────────────────────────────────────────────
	// UI front-end over scripts/packages/NewPackage.py. Uses --no-premake so project installs stay local.
	void PackageManagerPanel::RenderNewPackageWindow() {
		if (!m_ShowNewPackageWindow) return;

		ImGui::SetNextWindowSize(ImVec2(560, 0), ImGuiCond_FirstUseEver);
		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		if (ImGui::Begin("Create new package", &m_ShowNewPackageWindow,
			ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking)) {

			ImGui::TextWrapped("Scaffolds a new Funke package — manifest, source stubs, and "
				"(optionally) the project allow-list entry. Backed by scripts/packages/NewPackage.py.");
			ImGui::Spacing();

			ImGui::TextUnformatted("Name");
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##NewPkgName", "e.g. Funke.Foo or MyGame.Loot",
				m_NewPackageNameBuffer, sizeof(m_NewPackageNameBuffer));
			ImGui::TextDisabled("PascalCase segments separated by '.', e.g. Funke.Tilemap2D.");

			ImGui::Spacing();
			ImGui::TextUnformatted("Description (optional)");
			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputText("##NewPkgDesc", m_NewPackageDescriptionBuffer,
				sizeof(m_NewPackageDescriptionBuffer));

			ImGui::Spacing();
			ImGui::TextUnformatted("Layers");
			ImGui::Indent();
			ImGuiUtils::Switch("Native (engine_core)##NewPkgNative", &m_NewPackageLayerNative);
			EditorUI::Tooltip("C++ that links Funke-Engine and can use FNK_*_TAG, ECS, etc.");
			ImGuiUtils::Switch("Standalone C++ (no engine link)##NewPkgStandalone",
				&m_NewPackageLayerStandalone);
			EditorUI::Tooltip("C++ that does NOT link Funke-Engine. Mutually exclusive with Native.");
			ImGuiUtils::Switch("C# (.NET 10.0)##NewPkgCsharp", &m_NewPackageLayerCsharp);
			EditorUI::Tooltip("Managed assembly (Pkg.<Name>.dll). Auto-bridges to the native sibling "
				"if Native or Standalone is also checked.");
			ImGui::Unindent();

			// Mutual exclusion guardrail mirrors the CLI's parse_layers() check.
			if (m_NewPackageLayerNative && m_NewPackageLayerStandalone) {
				EditorUI::StatusText(EditorUI::Tone::Warning, "Native and Standalone are mutually exclusive.");
			}

			ImGui::Spacing();
			ImGui::TextUnformatted("Target");
			ImGui::Indent();
			FunkeProject* project = ProjectManager::GetCurrentProject();
			const std::filesystem::path engineRoot = FunkeProject::GetEngineRootDir();
			std::error_code sourceCheckoutError;
			const bool sourceCheckout = std::filesystem::is_regular_file(
				engineRoot / "premake5.lua", sourceCheckoutError) && !sourceCheckoutError;
			if (!sourceCheckout && project && m_NewPackageTarget == 0) {
				m_NewPackageTarget = 1;
			}
			if (!sourceCheckout) ImGui::BeginDisabled();
			ImGui::RadioButton("Engine packages (<repo>/packages/)##NewPkgEngine",
				&m_NewPackageTarget, 0);
			if (!sourceCheckout) {
				ImGui::EndDisabled();
				EditorUI::Tooltip("Engine packages require a source checkout.");
			}
			if (!project) ImGui::BeginDisabled();
			ImGui::RadioButton(project
				? "This project (<project>/Packages/)##NewPkgProject"
				: "This project (<no project loaded>)##NewPkgProject",
				&m_NewPackageTarget, 1);
			if (!project) ImGui::EndDisabled();
			ImGui::Unindent();

			if (!m_NewPackageError.empty()) {
				ImGui::Spacing();
				EditorUI::StatusText(EditorUI::Tone::Error, m_NewPackageError.c_str());
			}

			const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
			const bool layerOk =
				(m_NewPackageLayerNative || m_NewPackageLayerStandalone || m_NewPackageLayerCsharp)
				&& !(m_NewPackageLayerNative && m_NewPackageLayerStandalone);
			const bool nameOk = std::strlen(m_NewPackageNameBuffer) > 0;
			const bool targetOk = m_NewPackageTarget == 0 ? sourceCheckout : project != nullptr;
			const bool canCreate = layerOk && nameOk && targetOk && !m_NewPackageIsCreating
				&& !m_IsOperating && !automating
				&& !(m_GitInstallTask && m_GitInstallTask->Running.load(std::memory_order_acquire));

			const int clicked = EditorUI::DialogFooter({ "Create", "Cancel" }, 0, -1, canCreate ? 0u : 1u);
			if (clicked == 0 && canCreate) {
				HandleNewPackageCreate();
			}
			else if (clicked == 1) {
				m_ShowNewPackageWindow = false;
				m_NewPackageError.clear();
			}
		}
		ImGui::End();
	}

	void PackageManagerPanel::HandleNewPackageCreate() {
		m_NewPackageError.clear();

		const std::string engineRoot = FunkeProject::GetEngineRootDir();
		if (engineRoot.empty()) {
			m_NewPackageError = "Engine root not resolved; cannot locate scripts/packages/NewPackage.py.";
			return;
		}

		const std::filesystem::path scriptPath =
			std::filesystem::path(engineRoot) / "scripts" / "packages" / "NewPackage.py";
		if (!std::filesystem::exists(scriptPath)) {
			m_NewPackageError = "scripts/packages/NewPackage.py not found at: " + scriptPath.generic_string();
			return;
		}
		if (m_NewPackageTarget == 0) {
			std::error_code sourceCheckoutError;
			if (!std::filesystem::is_regular_file(
					std::filesystem::path(engineRoot) / "premake5.lua", sourceCheckoutError)
				|| sourceCheckoutError) {
				m_NewPackageError = "Engine packages require a Funke source checkout.";
				return;
			}
		}

		// Comma separator — host shells don't re-parse it on either platform.
		std::vector<std::string> layerTokens;
		if (m_NewPackageLayerNative)     layerTokens.emplace_back("native");
		if (m_NewPackageLayerStandalone) layerTokens.emplace_back("standalone");
		if (m_NewPackageLayerCsharp)     layerTokens.emplace_back("csharp");
		std::string layersArg;
		for (size_t i = 0; i < layerTokens.size(); ++i) {
			if (i > 0) layersArg += ',';
			layersArg += layerTokens[i];
		}

		std::vector<std::string> command = {
			"python",
			scriptPath.generic_string(),
			std::string(m_NewPackageNameBuffer),
			"--layers", layersArg,
			"--no-premake",
		};

		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (m_NewPackageTarget == 1) {
			if (!project) {
				m_NewPackageError = "Project target selected but no project is loaded.";
				return;
			}
			command.emplace_back("--project");
			command.emplace_back(project->RootDirectory);
		}

		if (std::strlen(m_NewPackageDescriptionBuffer) > 0) {
			command.emplace_back("--description");
			command.emplace_back(m_NewPackageDescriptionBuffer);
		}

		if (!m_NewPackageTask || m_NewPackageTask->Running.load(std::memory_order_acquire)) {
			return; // a creation is already in flight
		}

		// Capture the package name before the worker runs — the continuation in
		// PollNewPackageTask() clears the wizard buffer on success.
		const std::string newPackageName = m_NewPackageNameBuffer;
		{
			std::scoped_lock lock(m_NewPackageTask->Mutex);
			m_NewPackageTask->Finished = false;
			m_NewPackageTask->Success = false;
			m_NewPackageTask->Output.clear();
			m_NewPackageTask->PackageName = newPackageName;
		}
		m_NewPackageTask->Running.store(true, std::memory_order_release);
		m_NewPackageIsCreating = true;
		m_StatusMessage = std::string("Creating package '") + newPackageName + "'...";
		m_StatusIsError = false;

		if (m_NewPackageWorker.joinable()) m_NewPackageWorker.join();
		auto state = m_NewPackageTask;
		const auto engineRootCopy = engineRoot;
		m_NewPackageWorker = std::thread([state, command, engineRootCopy]() {
			Process::Result result = Process::Run(command, std::filesystem::path(engineRootCopy),
				std::chrono::minutes(3));
			{
				std::scoped_lock lock(state->Mutex);
				state->Success = result.Succeeded();
				if (result.Succeeded()) {
					state->Output.clear();
				} else if (result.TimedOut) {
					state->Output = "Scaffolder timed out after 3 minutes. Output:\n" + result.Output;
				} else {
					state->Output = "Scaffolder failed (exit " + std::to_string(result.ExitCode) +
						"). Output:\n" + result.Output;
				}
				state->Finished = true;
			}
			state->Running.store(false, std::memory_order_release);
		});
	}

	void PackageManagerPanel::RenderGitInstallWindow() {
		if (!m_ShowGitInstallWindow) return;

		ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_FirstUseEver);
		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		if (ImGui::Begin("Install package from git URL", &m_ShowGitInstallWindow,
			ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking)) {

			ImGui::SetNextItemWidth(-1.0f);
			ImGui::InputTextWithHint("##GitUrl", "https://github.com/owner/repo.git",
				m_GitHubUrlBuffer, sizeof(m_GitHubUrlBuffer));
			ImGui::TextDisabled("The repository's root must contain funke-package.lua.");

			FunkeProject* project = ProjectManager::GetCurrentProject();
			const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
			const bool cloning = m_GitInstallTask && m_GitInstallTask->Running.load(std::memory_order_acquire);
			const bool canInstall = project && std::strlen(m_GitHubUrlBuffer) > 0 && !m_IsOperating && !automating && !cloning;

			const int clicked = EditorUI::DialogFooter({ "Install", "Cancel" }, 0, -1, canInstall ? 0u : 1u);
			if (clicked == 0 && canInstall) {
				const std::string url = m_GitHubUrlBuffer;
				const std::string packagesDir = project->PackagesDirectory;
				if (m_GitInstallTask && !m_GitInstallTask->Running.load(std::memory_order_acquire)) {
					{
						std::scoped_lock lock(m_GitInstallTask->Mutex);
						m_GitInstallTask->Finished = false;
						m_GitInstallTask->Success = false;
						m_GitInstallTask->Message.clear();
						m_GitInstallTask->PackageName.clear();
					}
					m_GitInstallTask->Running.store(true, std::memory_order_release);
					m_StatusMessage = "Cloning " + url + "...";
					m_StatusIsError = false;
					if (m_GitInstallWorker.joinable()) m_GitInstallWorker.join();
					auto state = m_GitInstallTask;
					m_GitInstallWorker = std::thread([state, url, packagesDir]() {
						auto result = FunkePackageInstaller::InstallFromGitHub(url, packagesDir);
						{
							std::scoped_lock lock(state->Mutex);
							state->Success = result.Success;
							state->Message = result.Message;
							state->PackageName = result.PackageName;
							state->Finished = true;
						}
						state->Running.store(false, std::memory_order_release);
					});
				}
			}
			else if (clicked == 1) {
				m_ShowGitInstallWindow = false;
			}
		}
		ImGui::End();
	}

	void PackageManagerPanel::RenderNuGetInstallWindow() {
		if (!m_ShowNuGetInstallWindow) return;

		ImGui::SetNextWindowSize(ImVec2(640, 480), ImGuiCond_FirstUseEver);
		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		if (ImGui::Begin("Install package from NuGet", &m_ShowNuGetInstallWindow,
			ImGuiWindowFlags_NoDocking)) {

			if (!m_Manager || !m_Manager->IsReady()) {
				EditorUI::EmptyState("NuGet source unavailable.");
				ImGui::End();
				return;
			}

			m_SelectedSource = 0;

			// SearchField has no EnterReturnsTrue: Enter while an item in this window is active
			// (the field deactivates on Enter this frame) submits the query.
			const bool enterPressed = ImGui::IsWindowFocused() && ImGui::IsAnyItemActive()
				&& (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false));
			EditorUI::SearchField("##NuGetSearch", m_NuGetSearchBuffer, sizeof(m_NuGetSearchBuffer),
				"Search NuGet...", ImGui::GetContentRegionAvail().x - 70.0f);
			ImGui::SameLine();

			const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
			bool canSearch = !m_IsSearching && !m_IsOperating && !automating && std::strlen(m_NuGetSearchBuffer) > 0;
			if (!canSearch) ImGui::BeginDisabled();
			if (ImGui::Button("Search", ImVec2(60, 0)) || (enterPressed && canSearch)) {
				TriggerNuGetSearch();
			}
			if (!canSearch) ImGui::EndDisabled();

			ImGui::Separator();
			// Leave room for DialogFooter: spacing, separator, spacing, button row.
			const float footerHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 3.0f + 1.0f;
			ImGui::BeginChild("##NuGetResults", ImVec2(0, -footerHeight));
			if (m_IsSearching) {
				EditorUI::EmptyState("Searching...");
			}
			else if (m_SearchResults.empty() && !m_LastNuGetQuery.empty()) {
				EditorUI::EmptyState("No results found.", "Try a different package ID or keyword.");
			}
			else {
				for (int i = 0; i < static_cast<int>(m_SearchResults.size()); i++) {
					RenderNugetPackageRow(m_SearchResults[i], i);
				}
			}
			ImGui::EndChild();

			if (EditorUI::DialogFooter({ "Close" }, -1) == 0) {
				m_ShowNuGetInstallWindow = false;
			}
		}
		ImGui::End();
	}

	// ── Installed Packages tab ─────────────────────────────────────────────────────

	void PackageManagerPanel::RenderInstalledPackagesTab() {
		EditorUI::BeginToolbar("##InstalledPackagesToolbar");
		EditorUI::SearchField("##InstalledFilter", m_InstalledFilterBuffer, sizeof(m_InstalledFilterBuffer),
			"Filter installed packages...");
		EditorUI::EndToolbar();

		RenderLockRestoreBanner();

		if (EditorUI::SectionHeader("Engine Modules##installed", true)) {
			RenderEngineModulesSection(RowMode::InstalledOnly);
		}

		if (EditorUI::SectionHeader("Funke Packages##installed", true)) {
			RenderInstalledFunkePackagesSection();
		}

		if (EditorUI::SectionHeader("User Packages##installed", true)) {
			RenderInstalledUserPackagesSection();
		}

		if (EditorUI::SectionHeader("NuGet Packages##installed", true)) {
			RenderInstalledNuGetPackagesSection();
		}
	}

	void PackageManagerPanel::RenderInstalledFunkePackagesSection() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			EditorUI::EmptyState("No project open.", "Open a project to see its installed Funke packages.");
			return;
		}

		auto isFromRegistry = [&](const std::string& name) {
			return FindRegistryPackage(m_RegistryEntries, name) != nullptr;
		};

		int shown = 0;
		for (const auto& manifest : m_AllManifests) {
			const bool funkePackage = manifest.IsEngine || isFromRegistry(manifest.Name);
			if (!funkePackage) continue;
			if (!IsPackageInstalled(manifest.Name) && !IsDependencyOnly(manifest.Name)) continue;
			if (!MatchesFilter(manifest.Name, m_InstalledFilterBuffer)) continue;
			RenderFunkePackageRow(manifest, "installed-index", RowMode::InstalledOnly);
			++shown;
		}
		if (shown == 0) {
			EditorUI::EmptyState("No Funke packages installed.", "Use the Search tab to install one.");
		}
	}

	void PackageManagerPanel::RenderInstalledUserPackagesSection() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			EditorUI::EmptyState("No project open.", "Open a project to see its installed user packages.");
			return;
		}

		auto isFromRegistry = [&](const std::string& name) {
			return FindRegistryPackage(m_RegistryEntries, name) != nullptr;
		};
		int shown = 0;
		for (const auto& manifest : m_AllManifests) {
			if (manifest.IsEngine) continue;
			if (isFromRegistry(manifest.Name)) continue;
			if (!IsPackageInstalled(manifest.Name) && !IsDependencyOnly(manifest.Name)) continue;
			if (!MatchesFilter(manifest.Name, m_InstalledFilterBuffer)) continue;
			RenderFunkePackageRow(manifest, "installed-user", RowMode::InstalledOnly);
			++shown;
		}
		if (shown == 0) {
			EditorUI::EmptyState("No user packages installed.", "Add a package via the Search tab.");
		}
	}

	void PackageManagerPanel::RenderInstalledNuGetPackagesSection() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			EditorUI::EmptyState("No project open.", "Open a project to see its installed NuGet packages.");
			return;
		}

		if (!m_Manager || !m_Manager->IsReady()) {
			EditorUI::EmptyState("NuGet source unavailable.");
			return;
		}

		if (m_InstalledNuGetDirty) {
			m_InstalledNuGetPackages = m_Manager->GetInstalledPackages();
			m_InstalledNuGetDirty = false;
		}

		int shown = 0;
		for (int i = 0; i < static_cast<int>(m_InstalledNuGetPackages.size()); i++) {
			const auto& pkg = m_InstalledNuGetPackages[i];
			if (!MatchesFilter(pkg.Id, m_InstalledFilterBuffer)) continue;
			RenderNugetPackageRow(pkg, i + 100000);
			++shown;
		}
		if (shown == 0) {
			EditorUI::EmptyState("No NuGet packages installed.", "Use the Search tab's '+' menu to install one.");
		}
	}

	// ── Shared helpers ─────────────────────────────────────────────────────────────

	bool PackageManagerPanel::IsPackageInstalled(const std::string& name) const {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return false;
		return std::find(project->Packages.begin(), project->Packages.end(), name) != project->Packages.end();
	}

	bool PackageManagerPanel::IsDependencyOnly(const std::string& name) const {
		return !IsPackageInstalled(name)
			&& std::find(m_Resolution.AutoIncluded.begin(), m_Resolution.AutoIncluded.end(), name) != m_Resolution.AutoIncluded.end();
	}

	const RegistryPackageVersion* PackageManagerPanel::FindRegistryUpdate(const FunkePackageManifest& manifest) const {
		if (manifest.IsEngine) return nullptr;
		const RegistryPackage* package = FindRegistryPackage(m_RegistryEntries, manifest.Name);
		const auto installed = SemanticVersion::Parse(manifest.Version);
		if (!package || !installed) return nullptr;
		const RegistryPackageVersion* best = package->FindBest(VersionRange::Any(), GetEngineCompatibilityVersion());
		if (!best || !best->Version || !(*best->Version > *installed)) return nullptr;

		// Offer only what installed dependents accept; anything else needs them updated first.
		for (const FunkePackageManifest& other : m_AllManifests) {
			for (const PackageDependency& dependency : other.Dependencies) {
				if (dependency.Name != manifest.Name) continue;
				const auto range = VersionRange::Parse(dependency.Range);
				if (range && !range->IsAny() && !range->IsSatisfiedBy(*best->Version)) return nullptr;
			}
		}
		return best;
	}

	void PackageManagerPanel::RenderDependencyLine(const std::vector<PackageDependency>& dependencies) {
		if (dependencies.empty()) return;
		ImGui::TextDisabled("Requires:");
		bool first = true;
		for (const PackageDependency& dependency : dependencies) {
			ImGui::SameLine(0.0f, first ? -1.0f : 2.0f);
			if (!first) {
				ImGui::TextDisabled(",");
				ImGui::SameLine();
			}
			first = false;

			const auto manifest = std::find_if(m_AllManifests.begin(), m_AllManifests.end(),
				[&](const FunkePackageManifest& candidate) { return candidate.Name == dependency.Name; });
			const std::string label = dependency.Range == "*" ? dependency.Name : dependency.Name + " " + dependency.Range;
			if (manifest == m_AllManifests.end()) {
				ImGui::TextColored(EditorTheme::Colors::Warning(), "%s (will be installed)", label.c_str());
				continue;
			}
			const auto range = VersionRange::Parse(dependency.Range);
			const auto version = SemanticVersion::Parse(manifest->Version);
			const bool fits = range && (range->IsAny() || (version && range->IsSatisfiedBy(*version)));
			if (fits) {
				ImGui::TextColored(EditorTheme::Colors::Success(), "%s", label.c_str());
			}
			else {
				ImGui::TextColored(EditorTheme::Colors::Error(), "%s (have %s)", label.c_str(), manifest->Version.c_str());
			}
		}
	}

	void PackageManagerPanel::RenderEngineModulesSection(RowMode mode) {
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			EditorUI::EmptyState("No project open.", "Open a project to choose its engine modules.");
			return;
		}
		const char* filter = mode == RowMode::ShowAll ? m_FunkeSearchFilterBuffer : m_InstalledFilterBuffer;
		int shown = 0;
		for (EngineModule module : k_AllEngineModules) {
			const std::string id(EngineModules::GetId(module));
			if (mode == RowMode::InstalledOnly && !project->HasModule(id)) continue;
			if (!MatchesFilter(id, filter) && !MatchesFilter(std::string(EngineModules::GetDescription(module)), filter)) continue;
			RenderEngineModuleRow(module, mode == RowMode::ShowAll ? "search-module" : "installed-module");
			++shown;
		}
		if (shown == 0 && mode == RowMode::InstalledOnly) {
			EditorUI::EmptyState("No engine modules enabled.", "The project uses only UI and audio. Add Funke.2D, Funke.3D or a script language from the Search tab.");
		}
	}

	void PackageManagerPanel::RenderEngineModuleRow(EngineModule module, const char* idHint) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return;
		const std::string id(EngineModules::GetId(module));
		const bool enabled = project->HasModule(id);
		const bool compiled = EngineModules::IsCompiled(module);

		ImGui::PushID((std::string(idHint) + ":" + id).c_str());
		BeginPackageCard();

		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(EditorTheme::Colors::Info(), "%s", id.c_str());
		ImGui::SameLine();
		EditorUI::Badge("engine module");
		EditorUI::Tooltip("Part of the engine, not a download. Game builds leave out the modules a project doesn't use.");
		if (enabled != EngineModules::IsActive(module) && compiled) {
			ImGui::SameLine();
			EditorUI::Badge(enabled ? "added, reload pending" : "removed, reload pending", EditorUI::Tone::Warning);
		}

		const float buttonWidth = 90.0f;
		const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
		const bool cloudInstalling = m_CloudInstallTask && m_CloudInstallTask->Running.load(std::memory_order_acquire);
		const bool canMutate = compiled && !m_IsOperating && !automating && !cloudInstalling;
		ImGui::SameLine(CardButtonX(buttonWidth));
		if (!canMutate) ImGui::BeginDisabled();
		const bool clicked = enabled
			? EditorUI::Button("Remove", EditorUI::ButtonVariant::Danger, ImVec2(buttonWidth, 0))
			: EditorUI::Button("Add", EditorUI::ButtonVariant::Primary, ImVec2(buttonWidth, 0));
		if (!canMutate) ImGui::EndDisabled();
		if (!compiled) EditorUI::Tooltip("This editor build was compiled without the module.");
		if (clicked) {
			const auto result = enabled
				? FunkePackageInstaller::DisableModule(*project, id)
				: FunkePackageInstaller::EnableModule(*project, id);
			m_StatusMessage = result.Message;
			m_StatusIsError = !result.Success;
			m_ManifestsDirty = true;
		}

		ImGui::TextWrapped("%s", std::string(EngineModules::GetDescription(module)).c_str());
		const std::vector<std::string> dependents = FindModuleDependents(
			FunkePackageInstaller::ToPackageManifests(m_AllManifests), project->Packages, id);
		if (!dependents.empty()) {
			std::string names;
			for (const std::string& name : dependents) names += (names.empty() ? "" : ", ") + name;
			ImGui::TextDisabled("Needed by: %s", names.c_str());
		}
		EndPackageCard();
		ImGui::PopID();
	}

	void PackageManagerPanel::RenderModuleRequirementLine(const std::vector<std::string>& modules) {
		if (modules.empty()) return;
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		ImGui::TextDisabled("Engine modules:");
		bool first = true;
		for (const std::string& id : modules) {
			ImGui::SameLine(0.0f, first ? -1.0f : 2.0f);
			if (!first) {
				ImGui::TextDisabled(",");
				ImGui::SameLine();
			}
			first = false;
			const std::optional<EngineModule> module = EngineModules::FromId(id);
			if (!module || !EngineModules::IsCompiled(*module)) {
				ImGui::TextColored(EditorTheme::Colors::Error(), "%s (not in this engine)", id.c_str());
			}
			else if (project && project->HasModule(id)) {
				ImGui::TextColored(EditorTheme::Colors::Success(), "%s", id.c_str());
			}
			else {
				ImGui::TextColored(EditorTheme::Colors::Warning(), "%s (enabled on install)", id.c_str());
			}
		}
	}

	void PackageManagerPanel::RenderLockRestoreBanner() {
		if (m_MissingLockedPackages.empty()) return;
		ImGui::PushID("lock-restore");
		BeginPackageCard();
		EditorUI::StatusText(EditorUI::Tone::Warning,
			(std::to_string(m_MissingLockedPackages.size()) + " package(s) from packages-lock.json are not on disk").c_str());

		size_t restorable = 0;
		for (const PackageLockEntry& entry : m_MissingLockedPackages) {
			const bool fromRegistry = entry.Source == "registry" && IsSha256Hex(entry.Sha256);
			restorable += fromRegistry ? 1 : 0;
			if (fromRegistry) {
				ImGui::BulletText("%s %s", entry.Name.c_str(), entry.Version.c_str());
			}
			else if (entry.Source == "git" && !entry.Url.empty()) {
				ImGui::BulletText("%s %s: reinstall from %s", entry.Name.c_str(), entry.Version.c_str(), entry.Url.c_str());
			}
			else {
				ImGui::BulletText("%s %s: copy it into Packages/ by hand (source: %s)", entry.Name.c_str(), entry.Version.c_str(), entry.Source.c_str());
			}
		}

		const bool busy = (m_CloudInstallTask && m_CloudInstallTask->Running.load(std::memory_order_acquire))
			|| (m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire));
		if (restorable > 0) {
			if (busy) ImGui::BeginDisabled();
			if (EditorUI::Button("Restore locked versions", EditorUI::ButtonVariant::Primary)) {
				HandleRestoreFromLock();
			}
			if (busy) ImGui::EndDisabled();
			EditorUI::Tooltip("Resolves each exact version through the Funke registry and requires its SHA-256 to match the lock");
			ImGui::TextDisabled("Registry authority: %s", RegistryUrl().c_str());
		}
		EndPackageCard();
		ImGui::PopID();
	}

	void PackageManagerPanel::RenderLayerBadges(const FunkePackageManifest& manifest) {
		bool any = false;
		if (manifest.HasNativeLayer) {
			EditorUI::Badge("native", EditorUI::Tone::Success);
			any = true;
		}
		if (manifest.HasNativeStandaloneLayer) {
			if (any) ImGui::SameLine();
			EditorUI::Badge("native_standalone");
			any = true;
		}
		if (manifest.HasCSharpLayer) {
			if (any) ImGui::SameLine();
			EditorUI::Badge("csharp", EditorUI::Tone::Info);
			any = true;
		}
		if (!any) {
			ImGui::TextDisabled("(no layers declared)");
		}
	}

	void PackageManagerPanel::RenderFunkePackageRow(const FunkePackageManifest& manifest, const char* idHint, RowMode mode) {
		const bool installed = IsPackageInstalled(manifest.Name);
		const bool dependencyOnly = IsDependencyOnly(manifest.Name);
		if (mode == RowMode::InstalledOnly && !installed && !dependencyOnly) {
			return;
		}

		ImGui::PushID((std::string(idHint) + ":" + manifest.Name).c_str());
		BeginPackageCard();

		// Header line: name, version and layer badges on the left, the action on the right.
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted(manifest.Name.c_str());
		ImGui::SameLine();
		ImGui::TextDisabled("v%s", manifest.Version.c_str());
		ImGui::SameLine();
		RenderLayerBadges(manifest);

		FunkeProject* project = ProjectManager::GetCurrentProject();
		const float buttonWidth = 90.0f;
		const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
		const bool cloudInstalling = m_CloudInstallTask && m_CloudInstallTask->Running.load(std::memory_order_acquire);
		const bool canMutate = (project != nullptr) && !m_IsOperating && !automating && !cloudInstalling;
		const RegistryPackageVersion* update = (installed || dependencyOnly) ? FindRegistryUpdate(manifest) : nullptr;

		if (dependencyOnly) {
			ImGui::SameLine(CardButtonX(buttonWidth));
			EditorUI::Badge("dependency");
			EditorUI::Tooltip("Loaded because another package needs it; it goes away with the last package that requires it.");
		}
		else if (installed) {
			ImGui::SameLine(CardButtonX(buttonWidth));
			if (!canMutate) ImGui::BeginDisabled();
			if (EditorUI::Button("Uninstall", EditorUI::ButtonVariant::Danger, ImVec2(buttonWidth, 0))) {
				auto check = FunkePackageInstaller::CheckCanUninstall(*project, manifest.Name);
				auto result = check.Success ? FunkePackageInstaller::UninstallFromProject(*project, manifest.Name) : check;
				m_StatusMessage = result.Message;
				m_StatusIsError = !result.Success;
				if (result.Success) {
					m_ManifestsDirty = true;
					// Uninstall — no package being added, so no rollback check.
					StartPostInstallAutomation({}, manifest.Name);
				}
			}
			if (!canMutate) ImGui::EndDisabled();
		}
		if (update) {
			const std::string updateLabel = "Update to " + update->VersionText;
			const float updateWidth = ImGui::CalcTextSize(updateLabel.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
			ImGui::SameLine(CardButtonX(buttonWidth) - updateWidth - ImGui::GetStyle().ItemSpacing.x);
			if (!canMutate) ImGui::BeginDisabled();
			if (EditorUI::Button(updateLabel.c_str(), EditorUI::ButtonVariant::Primary, ImVec2(updateWidth, 0))) {
				HandleRegistryInstall(manifest.Name, true);
			}
			if (!canMutate) ImGui::EndDisabled();
		}
		else if (project && !installed && !dependencyOnly) {
			ImGui::SameLine(CardButtonX(buttonWidth));
			if (!canMutate) ImGui::BeginDisabled();
			if (EditorUI::Button("Install", EditorUI::ButtonVariant::Primary, ImVec2(buttonWidth, 0))) {
				auto result = FunkePackageInstaller::InstallToProject(*project, manifest.Name);
				m_StatusMessage = result.Message;
				m_StatusIsError = !result.Success;
				if (result.Success) {
					m_ManifestsDirty = true;
					StartPostInstallAutomation(manifest.Name);
				}
			}
			if (!canMutate) ImGui::EndDisabled();
		}

		if (!manifest.Description.empty()) {
			ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
			ImGui::TextWrapped("%s", manifest.Description.c_str());
			ImGui::PopStyleColor();
		}
		if (!manifest.EngineRange.empty()) {
			ImGui::TextDisabled("Engine: %s", manifest.EngineRange.c_str());
		}
		RenderDependencyLine(manifest.Dependencies);
		RenderModuleRequirementLine(manifest.Modules);
		if (installed || dependencyOnly) {
			for (const std::string& message : m_Resolution.GetMessages(manifest.Name)) {
				ImGui::TextColored(EditorTheme::Colors::Error(), "%s", message.c_str());
			}
		}
		EndPackageCard();
		ImGui::PopID();
	}

	void PackageManagerPanel::RenderNugetPackageRow(const PackageInfo& pkg, int index) {
		ImGui::PushID(index);
		BeginPackageCard();

		ImGui::AlignTextToFramePadding();
		if (pkg.Verified) {
			ImGui::TextColored(EditorTheme::Colors::Info(), "%s", pkg.Id.c_str());
		}
		else {
			ImGui::TextUnformatted(pkg.Id.c_str());
		}
		ImGui::SameLine();
		ImGui::TextDisabled("v%s", pkg.Version.c_str());

		const float buttonWidth = 80.0f;
		ImGui::SameLine(CardButtonX(buttonWidth));

		bool disabled = m_IsOperating;
		if (disabled) ImGui::BeginDisabled();

		if (pkg.IsInstalled) {
			if (EditorUI::Button("Remove", EditorUI::ButtonVariant::Danger, ImVec2(buttonWidth, 0))) {
				m_IsOperating = true;
				m_OperationWasInstall = false;
				m_OperationTarget = pkg.Id;
				m_OperationVersion.clear();
				m_StatusMessage = "Removing " + pkg.Id + "...";
				m_StatusIsError = false;
				m_OperationFuture = m_Manager->RemoveAsync(m_SelectedSource, pkg.Id);
			}
		}
		else {
			if (EditorUI::Button("Install", EditorUI::ButtonVariant::Primary, ImVec2(buttonWidth, 0))) {
				m_IsOperating = true;
				m_OperationWasInstall = true;
				m_OperationTarget = pkg.Id;
				m_OperationVersion = pkg.Version;
				m_StatusMessage = "Installing " + pkg.Id + " " + pkg.Version + "...";
				m_StatusIsError = false;
				m_OperationFuture = m_Manager->InstallAsync(m_SelectedSource, pkg.Id, pkg.Version);
			}
		}
		if (disabled) ImGui::EndDisabled();

		if (!pkg.Description.empty()) {
			ImGui::TextWrapped("%s", pkg.Description.c_str());
		}
		if (!pkg.Authors.empty() || pkg.TotalDownloads > 0) {
			ImGui::TextDisabled("%s", pkg.Authors.c_str());
			if (pkg.TotalDownloads > 0) {
				ImGui::SameLine();
				if (pkg.TotalDownloads >= 1000000)
					ImGui::TextDisabled("| %.1fM downloads", pkg.TotalDownloads / 1000000.0);
				else if (pkg.TotalDownloads >= 1000)
					ImGui::TextDisabled("| %.1fK downloads", pkg.TotalDownloads / 1000.0);
				else
					ImGui::TextDisabled("| %lld downloads", pkg.TotalDownloads);
			}
		}
		EndPackageCard();
		ImGui::PopID();
	}

	void PackageManagerPanel::TriggerNuGetSearch() {
		m_LastNuGetQuery = m_NuGetSearchBuffer;
		m_IsSearching = true;
		m_StatusMessage = "Searching NuGet...";
		m_StatusIsError = false;
		m_SearchFuture = m_Manager->SearchAsync(m_SelectedSource, m_LastNuGetQuery, 20);
	}

	bool PackageManagerPanel::StartPostInstallAutomation(const std::string& justInstalledPackageName,
		const std::string& removedPackageName) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return false;
		if (!m_AutomationTask) return false;
		if (m_AutomationTask->Running.load(std::memory_order_acquire)) return false;

		// Track the package name so PollAutomationTask can roll back on load failure; empty = no rollback.
		m_PendingPostInstallPackageName = justInstalledPackageName;
		const std::string projectRoot = project->RootDirectory;

		{
			std::scoped_lock lock(m_AutomationTask->Mutex);
			m_AutomationTask->Title = m_RollbackRebuildRunning ? std::string("Restoring Packages...")
				: !justInstalledPackageName.empty() ? "Installing " + justInstalledPackageName + "..."
				: !removedPackageName.empty() ? "Removing " + removedPackageName + "..."
				: std::string("Refreshing Packages...");
			m_AutomationTask->Stage = "Refreshing package state...";
			m_AutomationTask->Progress = 0.05f;
			m_AutomationTask->Finished = false;
			m_AutomationTask->Success = false;
			m_AutomationTask->Error.clear();
			m_AutomationTask->ProjectRoot = projectRoot;
		}
		m_AutomationTask->Running.store(true, std::memory_order_release);

		// Join any prior worker before spawning a new one.
		if (m_AutomationWorker.joinable()) {
			m_AutomationWorker.join();
		}

		const std::string buildConfiguration = FunkeProject::GetActiveBuildConfiguration();
		auto state = m_AutomationTask;
		m_AutomationWorker = std::thread([state, projectRoot, buildConfiguration]() {
			{
				std::scoped_lock lock(state->Mutex);
				state->Stage = "Generating package workspace...";
				state->Progress = 0.15f;
			}

			FunkeProject::AutomateResult automation;
			try {
				automation = FunkeProject::AutomateForProject(projectRoot, buildConfiguration, "x64",
					[&state](float progress, std::string_view stage) {
						std::scoped_lock lock(state->Mutex);
						state->Progress = std::max(state->Progress, 0.05f + 0.9f * progress);
						state->Stage = std::string(stage);
					});
			}
			catch (const std::exception& exception) {
				std::scoped_lock lock(state->Mutex);
				state->Error = std::string("Package automation failed: ") + exception.what();
				state->Progress = 1.0f;
				state->Finished = true;
				state->Running.store(false, std::memory_order_release);
				return;
			}

			{
				std::scoped_lock lock(state->Mutex);
				if (!automation.Regenerate.Succeeded) {
					state->Error = "Package workspace generation failed.";
					if (!automation.Regenerate.Output.empty()) {
						state->Error += "\n\n" + automation.Regenerate.Output;
					}
				}
				else if (!automation.Build.Succeeded) {
					state->Error = "Package build failed.";
					if (!automation.Build.Output.empty()) {
						state->Error += "\n\n" + automation.Build.Output;
					}
				}
				else {
					state->Success = true;
					state->Stage = "Package build complete";
				}
				state->Progress = 1.0f;
				state->Finished = true;
			}
			state->Running.store(false, std::memory_order_release);
		});
		return true;
	}

	void PackageManagerPanel::PollAutomationTask() {
		if (!m_AutomationTask) return;

		bool finished = false;
		bool success = false;
		std::string error;
		std::string projectRoot;
		{
			std::scoped_lock lock(m_AutomationTask->Mutex);
			finished = m_AutomationTask->Finished;
			success = m_AutomationTask->Success;
			error = m_AutomationTask->Error;
			projectRoot = m_AutomationTask->ProjectRoot;
		}

		if (!finished) return;

		// Race-protected: only the main thread mutates Finished back to false.
		{
			std::scoped_lock lock(m_AutomationTask->Mutex);
			m_AutomationTask->Finished = false;
		}

		if (m_AutomationWorker.joinable()) {
			m_AutomationWorker.join();
		}

		// Clear up-front so a fault in LoadInstalled doesn't leave the name and cause a phantom rollback later.
		const std::string pendingInstall = std::move(m_PendingPostInstallPackageName);
		m_PendingPostInstallPackageName.clear();
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool originalProjectIsActive = project && project->RootDirectory == projectRoot;

		if (m_RollbackRebuildRunning) {
			m_RollbackRebuildRunning = false;
			std::string report = std::move(m_RollbackReport);
			m_RollbackReport.clear();
			if (success && originalProjectIsActive) PackageHost::LoadInstalled();
			report += success ? std::string("\n\nThe restored packages were rebuilt.")
				: "\n\nThe restored packages could not be rebuilt:\n\n" + error;
			m_StatusMessage.clear();
			m_StatusIsError = false;
			m_InstallErrorMessage = std::move(report);
			m_OpenInstallErrorPopup = true;
			m_ManifestsDirty = true;
			return;
		}

		if (success) {
			if (!originalProjectIsActive) {
				if (m_PendingTransaction) m_PendingTransaction->Commit();
				m_PendingTransaction.reset();
				m_StatusMessage = "Package build complete for the original project. The active project changed, "
					"so no package was loaded or modified; it will load when that project opens again.";
				m_StatusIsError = false;
				m_ManifestsDirty = true;
				return;
			}

			const size_t newlyLoaded = PackageHost::LoadInstalled();
			// Just-added and replaced packages must load; replaced ones were moved aside by the registry update.
			std::vector<std::string> mustLoad;
			if (!pendingInstall.empty()) mustLoad.push_back(pendingInstall);
			if (m_PendingTransaction) {
				for (const std::string& name : m_PendingTransaction->GetReplacedPackageNames()) {
					if (name != pendingInstall) mustLoad.push_back(name);
				}
			}
			std::string failedToLoad;
			bool waitsForReload = false;
			if (!mustLoad.empty()) {
				const std::vector<FunkePackageManifest> manifests =
					FunkePackageInstaller::EnumerateAll(project->RootDirectory);
				for (const std::string& name : mustLoad) {
					const auto manifest = std::find_if(manifests.begin(), manifests.end(),
						[&](const FunkePackageManifest& candidate) {
							return candidate.Name == name;
						});
					// PackageHost resolves against the modules this editor session applied; one enabled by the
					// install only becomes active on reload, so the package loads then rather than having failed.
					bool waits = false;
					for (const std::string& module : CollectRequiredModules(FunkePackageInstaller::ToPackageManifests(manifests), name)) {
						const std::optional<EngineModule> engineModule = EngineModules::FromId(module);
						waits |= engineModule && !EngineModules::IsActive(*engineModule);
					}
					if (name == pendingInstall) waitsForReload = waits;
					if (!waits && (manifest == manifests.end()
						|| FunkePackageInstaller::ShouldRollbackAfterLoad(*manifest, PackageHost::IsPackageLoaded(name)))) {
						failedToLoad = name;
						break;
					}
				}
			}
			const bool shouldRollback = !failedToLoad.empty();

			if (shouldRollback && m_PendingTransaction) {
				RollBackRegistryTransaction("The package '" + failedToLoad + "' was downloaded, verified and built, but failed to load "
					"into the running editor. The most common cause is a binary-compatibility mismatch: the package's "
					"DLL was built against a different version of Funke-Engine. See the editor's log (lines tagged [PackageHost]).",
					pendingInstall);
				return;
			}
			if (m_PendingTransaction) m_PendingTransaction->Commit();
			m_PendingTransaction.reset();
			m_PendingTransactionProjectRoot.clear();

			// A failed native load would otherwise fail again on every project open.
			bool didRollback = false;
			if (shouldRollback) {
				FunkePackageInstaller::UninstallFromProject(*project, pendingInstall);
				didRollback = true;
			}
			FunkePackageInstaller::UpdateLock(*project);

			if (didRollback) {
				m_StatusMessage.clear();
				m_StatusIsError = false;
				m_InstallErrorMessage =
					"The package '" + pendingInstall + "' was downloaded and verified, but failed to load "
					"into the running editor. The most common cause is a binary-compatibility mismatch — "
					"the package's published DLL was built against a different version of Funke-Engine.\n\n"
					"The package has been removed from this project's allow-list, so your project is safe "
					"and will open normally next time. To install it, ask the publisher to rebuild against "
					"the current engine, or check the package's release notes for a compatible version.\n\n"
					"See the editor's log for the exact failure mode (see lines tagged [PackageHost]).";
				m_OpenInstallErrorPopup = true;
			}
			else if (waitsForReload) {
				m_StatusMessage = "Installed '" + pendingInstall + "'. It loads after the editor reloads with the engine "
					"module it needs (see the banner above).";
				m_StatusIsError = false;
			}
			else if (newlyLoaded > 0) {
				m_StatusMessage = "Package operation complete; loaded " +
					std::to_string(newlyLoaded) + " new package(s). "
					"Reload the .csproj in your C# IDE if a new namespace doesn't resolve.";
				m_StatusIsError = false;
			}
			else {
				m_StatusMessage = "Package operation complete; project package references refreshed. "
					"Reload the .csproj in your C# IDE if a new namespace doesn't resolve.";
				m_StatusIsError = false;
			}
		}
		else if (m_PendingTransaction) {
			RollBackRegistryTransaction(error.empty() ? std::string("Package automation failed.") : error,
				originalProjectIsActive ? pendingInstall : std::string());
			return;
		}
		else {
			if (!pendingInstall.empty()) {
				if (originalProjectIsActive) {
					FunkePackageInstaller::UninstallFromProject(*project, pendingInstall);
					if (!error.empty()) {
						error += "\n\nThe package was removed from this project's allow-list.";
					}
				}
				else {
					if (!error.empty()) error += "\n\n";
					error += "The active project changed; no project allow-list was modified.";
				}
			}
			// Premake/MSBuild output can be hundreds of lines — surface the full
			// text in the modal popup. Don't echo a redundant one-liner in the
			// bottom strip; the popup is the canonical channel for errors.
			m_StatusMessage.clear();
			m_StatusIsError = false;
			m_InstallErrorMessage = error.empty() ? std::string("Package automation failed.") : error;
			m_OpenInstallErrorPopup = true;
		}

		m_ManifestsDirty = true;
	}

	void PackageManagerPanel::PollGitInstallTask() {
		if (!m_GitInstallTask) return;

		bool finished = false, success = false;
		std::string message, packageName;
		{
			std::scoped_lock lock(m_GitInstallTask->Mutex);
			finished = m_GitInstallTask->Finished;
			success = m_GitInstallTask->Success;
			message = m_GitInstallTask->Message;
			packageName = m_GitInstallTask->PackageName;
		}
		if (!finished) return;
		{
			std::scoped_lock lock(m_GitInstallTask->Mutex);
			m_GitInstallTask->Finished = false;
		}
		if (m_GitInstallWorker.joinable()) m_GitInstallWorker.join();

		m_StatusMessage = message;
		m_StatusIsError = !success;
		if (success) {
			// Continuation on the main thread, mirroring the old inline flow:
			// register the cloned package with the project + kick automation.
			FunkeProject* project = ProjectManager::GetCurrentProject();
			if (project && !packageName.empty()) {
				FunkePackageInstaller::InstallToProject(*project, packageName);
				// The clone folder is named after the repository, not the package.
				std::string installedVersion;
				for (const FunkePackageManifest& manifest : FunkePackageInstaller::EnumeratePackages(project->PackagesDirectory, false)) {
					if (manifest.Name == packageName) installedVersion = manifest.Version;
				}
				FunkePackageInstaller::UpdateLock(*project, { PackageLockEntry{ packageName,
					installedVersion, "git", std::string(m_GitHubUrlBuffer), {}, {} } });
			}
			m_ManifestsDirty = true;
			m_GitHubUrlBuffer[0] = '\0';
			m_ShowGitInstallWindow = false;
			StartPostInstallAutomation(packageName);
		}
	}

	void PackageManagerPanel::PollNewPackageTask() {
		if (!m_NewPackageTask) return;

		bool finished = false, success = false;
		std::string output, packageName;
		{
			std::scoped_lock lock(m_NewPackageTask->Mutex);
			finished = m_NewPackageTask->Finished;
			success = m_NewPackageTask->Success;
			output = m_NewPackageTask->Output;
			packageName = m_NewPackageTask->PackageName;
		}
		if (!finished) return;
		{
			std::scoped_lock lock(m_NewPackageTask->Mutex);
			m_NewPackageTask->Finished = false;
		}
		if (m_NewPackageWorker.joinable()) m_NewPackageWorker.join();

		m_NewPackageIsCreating = false;

		if (!success) {
			m_NewPackageError = output.empty() ? std::string("Package creation failed.") : output;
			FNK_ERROR_TAG("FunkePackages", "{}", m_NewPackageError);
			m_StatusMessage = "Package creation failed.";
			m_StatusIsError = true;
			return;
		}

		FNK_INFO_TAG("FunkePackages", "Created package '{}'.", packageName);

		// Project-local package creation updates the project allow-list + props,
		// but the editor must not regenerate the engine solution.
		m_ManifestsDirty = true;
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (project) {
			auto installResult = FunkePackageInstaller::InstallToProject(*project, packageName);
			m_StatusMessage = installResult.Message;
			m_StatusIsError = !installResult.Success;
			if (installResult.Success) {
				StartPostInstallAutomation(packageName);
			}
		}
		else {
			m_StatusMessage = std::string("Package '") + packageName +
				"' created. Run premake5 vs2022 + rebuild the engine solution to pick it up.";
			m_StatusIsError = false;
		}

		m_ShowNewPackageWindow = false;
		m_NewPackageNameBuffer[0] = '\0';
		m_NewPackageDescriptionBuffer[0] = '\0';
	}

	// ── Cloud Registry ─────────────────────────────────────────────────────────────

	namespace {
		bool ReadFileUtf8(const std::filesystem::path& path, std::string& outText) {
			std::ifstream in(path, std::ios::binary);
			if (!in.is_open()) return false;
			std::ostringstream ss;
			ss << in.rdbuf();
			outText = ss.str();
			return true;
		}

		std::filesystem::path RegistryCachePath() {
			// The registry is a trust authority for lock restores, so its cache must not live in a project-controlled folder.
			// An overridden registry gets its own cache so the real one is never replaced by test data.
			return Path::FromUtf8(Path::GetSpecialFolderPath(SpecialFolder::LocalAppData))
				/ "Funke" / "PackageRegistry" / (RegistryOverrideUrl() ? "index.override.json" : "index.json");
		}

		std::vector<std::string> BuildPackageToolBase(const std::filesystem::path& toolPath) {
			std::vector<std::string> command;
			if (toolPath.extension() == ".dll") {
				command.push_back("dotnet");
				command.push_back(toolPath.string());
			}
			else {
				command.push_back(toolPath.string());
			}
			return command;
		}
	} // namespace

	void PackageManagerPanel::RefreshRegistryIfDirty() {
		if (!m_RegistryDirty) return;
		if (!m_RegistryFetchTask) return;
		if (m_RegistryFetchTask->Running.load(std::memory_order_acquire)) return;

		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			m_RegistryDirty = false;
			m_RegistryEntries.clear();
			m_RegistryStatusMessage = "Open a project to browse the Funke registry.";
			m_RegistryStatusIsError = false;
			return;
		}

		const std::filesystem::path toolPath = Funke::PackageTool::ResolveExecutable();
		if (toolPath.empty()) {
			m_RegistryDirty = false;
			m_RegistryStatusMessage = "Funke-PackageTool not found — cannot fetch registry.";
			m_RegistryStatusIsError = true;
			return;
		}

		const std::filesystem::path cachePath = RegistryCachePath();
		std::error_code ec;
		std::filesystem::create_directories(cachePath.parent_path(), ec);

		// Join the prior worker before mutating state.
		if (m_RegistryFetchWorker.joinable()) {
			m_RegistryFetchWorker.join();
		}

		{
			std::scoped_lock lock(m_RegistryFetchTask->Mutex);
			m_RegistryFetchTask->Finished = false;
			m_RegistryFetchTask->Success = false;
			m_RegistryFetchTask->Error.clear();
			m_RegistryFetchTask->CachedJsonPath = cachePath.string();
		}
		m_RegistryFetchTask->Running.store(true, std::memory_order_release);
		m_RegistryDirty = false;
		m_RegistryStatusMessage = "Fetching registry...";
		m_RegistryStatusIsError = false;

		auto state = m_RegistryFetchTask;
		const std::string url = RegistryUrl();
		const std::string cachePathStr = cachePath.string();
		m_RegistryFetchWorker = std::thread([state, toolPath, url, cachePathStr]() {
			std::vector<std::string> command = BuildPackageToolBase(toolPath);
			command.push_back("registry-fetch");
			command.push_back(url);
			command.push_back(cachePathStr);

			const Process::Result result = Process::Run(command, {},
				std::chrono::milliseconds(30000));

			std::scoped_lock lock(state->Mutex);
			state->Success = result.Succeeded();
			if (!state->Success) {
				if (result.TimedOut && result.Output.empty()) {
					state->Error = "Registry fetch timed out.";
				}
				else {
					state->Error = result.Output.empty()
						? std::string("Registry fetch failed (exit ")
							+ std::to_string(result.ExitCode) + ")."
						: result.Output;
				}
			}
			state->Finished = true;
			state->Running.store(false, std::memory_order_release);
		});
	}

	void PackageManagerPanel::PollRegistryFetchTask() {
		if (!m_RegistryFetchTask) return;

		bool finished = false;
		bool success = false;
		std::string error;
		std::string cachePath;
		{
			std::scoped_lock lock(m_RegistryFetchTask->Mutex);
			finished = m_RegistryFetchTask->Finished;
			success = m_RegistryFetchTask->Success;
			error = m_RegistryFetchTask->Error;
			cachePath = m_RegistryFetchTask->CachedJsonPath;
		}
		if (!finished) return;

		{
			std::scoped_lock lock(m_RegistryFetchTask->Mutex);
			m_RegistryFetchTask->Finished = false;
		}

		if (m_RegistryFetchWorker.joinable()) {
			m_RegistryFetchWorker.join();
		}

		// On either outcome, try to load from cache: a fresh fetch wrote
		// the file; a failed fetch falls back to whatever was cached on a
		// prior session (offline-first behavior).
		std::string jsonText;
		const bool haveCache = ReadFileUtf8(cachePath, jsonText);

		if (success && haveCache) {
			std::string parseError;
			ParseRegistryIndex(jsonText, m_RegistryEntries, parseError);
			if (!parseError.empty()) {
				m_RegistryStatusMessage = parseError;
				m_RegistryStatusIsError = true;
			}
			else {
				m_RegistryStatusMessage = std::to_string(m_RegistryEntries.size())
					+ " package(s) in registry.";
				m_RegistryStatusIsError = false;
			}
		}
		else if (!success && haveCache) {
			std::string parseError;
			ParseRegistryIndex(jsonText, m_RegistryEntries, parseError);
			m_RegistryStatusMessage = parseError.empty()
				? std::string("Using cached registry (offline).")
				: parseError;
			m_RegistryStatusIsError = !parseError.empty();
		}
		else {
			m_RegistryEntries.clear();
			m_RegistryStatusMessage = error.empty()
				? std::string("Could not reach registry; no cache available.")
				: error;
			m_RegistryStatusIsError = true;
		}
	}

	namespace {
		std::string JoinLines(const std::vector<std::string>& lines) {
			std::string text;
			for (const std::string& line : lines) text += (text.empty() ? "" : "\n") + line;
			return text;
		}
	} // namespace

	void PackageManagerPanel::HandleRegistryInstall(const std::string& packageName, bool update) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			m_StatusMessage = "Open a project before installing a package.";
			m_StatusIsError = true;
			return;
		}

		const PackageInstallPlan plan = PlanRegistryInstall(m_RegistryEntries,
			FunkePackageInstaller::ToPackageManifests(m_AllManifests), packageName, "*",
			GetEngineCompatibilityVersion(), update);
		if (!plan.IsValid()) {
			m_InstallErrorMessage = (update ? "Cannot update " : "Cannot install ") + packageName + ":\n\n" + JoinLines(plan.Errors);
			m_OpenInstallErrorPopup = true;
			return;
		}

		if (plan.Steps.empty()) {
			// Everything needed is already on disk; only the project list may be missing it.
			if (!update && !IsPackageInstalled(packageName)) {
				const auto result = FunkePackageInstaller::InstallToProject(*project, packageName);
				m_StatusMessage = result.Message;
				m_StatusIsError = !result.Success;
				if (result.Success) {
					m_ManifestsDirty = true;
					StartPostInstallAutomation(packageName);
				}
			}
			else {
				m_StatusMessage = packageName + " is already installed.";
				m_StatusIsError = false;
			}
			return;
		}

		std::string summary;
		for (const PackageInstallStep& step : plan.Steps) {
			if (step.Requested) continue;
			summary += (summary.empty() ? "" : ", ") + step.Name + " " + step.Version;
		}
		m_StatusMessage = (update ? "Updating " : "Installing ") + packageName
			+ (summary.empty() ? std::string() : " with " + summary) + "...";
		m_StatusIsError = false;
		StartRegistrySteps(plan.Steps, update ? std::string() : packageName,
			(update ? "Updating " : "Installing ") + packageName + "...");
	}

	void PackageManagerPanel::HandleRestoreFromLock() {
		PackageInstallPlan plan = PlanLockedRegistryRestore(m_RegistryEntries, m_MissingLockedPackages);
		if (!plan.IsValid()) {
			m_InstallErrorMessage = "Cannot restore packages-lock.json:\n\n" + JoinLines(plan.Errors);
			m_OpenInstallErrorPopup = true;
			return;
		}
		if (plan.Steps.empty()) return;
		m_StatusMessage = "Restoring " + std::to_string(plan.Steps.size()) + " package(s) from packages-lock.json...";
		m_StatusIsError = false;
		StartRegistrySteps(std::move(plan.Steps), {}, "Restoring packages...");
	}

	void PackageManagerPanel::StartRegistrySteps(std::vector<PackageInstallStep> steps, std::string requestedName, std::string title) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project || !m_CloudInstallTask) return;
		if (IsBusy()) {
			m_StatusMessage = "Another package operation is still running.";
			m_StatusIsError = true;
			return;
		}

		const std::filesystem::path toolPath = Funke::PackageTool::ResolveExecutable();
		if (toolPath.empty()) {
			m_StatusMessage = "Funke-PackageTool not found.";
			m_StatusIsError = true;
			return;
		}

		// Join the prior worker before mutating state.
		if (m_CloudInstallWorker.joinable()) {
			m_CloudInstallWorker.join();
		}

		{
			std::scoped_lock lock(m_CloudInstallTask->Mutex);
			m_CloudInstallTask->Title = std::move(title);
			m_CloudInstallTask->Stage = "Preparing...";
			m_CloudInstallTask->Progress = 0.05f;
			m_CloudInstallTask->Finished = false;
			m_CloudInstallTask->Success = false;
			m_CloudInstallTask->Error.clear();
			m_CloudInstallTask->PackageName.clear();
			m_CloudInstallTask->RequestedName = std::move(requestedName);
			m_CloudInstallTask->LockHints.clear();
		}
		m_CloudInstallTask->Running.store(true, std::memory_order_release);

		auto state = m_CloudInstallTask;
		const std::filesystem::path packagesDir = Path::FromUtf8(project->PackagesDirectory);
		auto transaction = std::make_shared<PackageUpdateTransaction>(packagesDir,
			Path::FromUtf8(project->RootDirectory) / ".funke" / "package-backup");
		// Everything the follow-up steps rewrite, so a later build or load failure can restore it byte for byte.
		transaction->CaptureFile(Path::FromUtf8(PackageLock::GetPath(project->RootDirectory)));
		transaction->CaptureFile(packagesDir / "FunkePackages.props");
		if (!project->CsprojPath.empty()) transaction->CaptureFile(Path::FromUtf8(project->CsprojPath));
		// Package build outputs too: a failed build or a rejected load must not leave the new release's binaries loadable.
		const std::string buildConfiguration = FunkeProject::GetActiveBuildConfiguration();
		for (const PackageInstallStep& step : steps) {
			for (const std::string& target : { "Pkg." + step.Name, "Pkg." + step.Name + ".Native" }) {
				const std::string output = FunkeProject::GetProjectPackageOutputDirectory(project->RootDirectory, target, buildConfiguration);
				if (!output.empty() && !transaction->CaptureDirectory(Path::FromUtf8(output), 512ull * 1024 * 1024)) {
					FNK_WARN_TAG("FunkePackages", "Build output {} is too large to keep for a rollback; a failed update rebuilds it instead.", output);
				}
			}
		}
		{
			std::scoped_lock lock(state->Mutex);
			state->Transaction = transaction;
			state->ProjectRoot = project->RootDirectory;
		}
		m_CloudInstallWorker = std::thread([state, toolPath, packagesDir, transaction, steps = std::move(steps)]() {
			const std::string packagesDirUtf8 = Path::ToUtf8(packagesDir);
			const RegistryStepsResult result = RunRegistryInstallSteps(steps, packagesDir, *transaction,
				[&](const PackageInstallStep& step, std::string& outError) {
					std::vector<std::string> command = BuildPackageToolBase(toolPath);
					command.push_back("registry-download");
					command.push_back(step.DownloadUrl);
					command.push_back(step.Sha256);
					command.push_back(packagesDirUtf8);
					// Bounded: Shutdown() joins this worker, so a stalled download must not hang the editor.
					const Process::Result download = Process::Run(command, {}, std::chrono::milliseconds(180000));
					if (download.Succeeded()) return true;
					if (download.TimedOut && download.Output.empty()) outError = "download timed out.";
					else if (download.Output.empty()) outError = "download failed (exit " + std::to_string(download.ExitCode) + ").";
					else outError = download.Output;
					return false;
				},
				[&](size_t index, const PackageInstallStep& step) {
					std::scoped_lock lock(state->Mutex);
					state->Stage = (step.Kind == PackageInstallStep::Action::Update ? "Updating " : "Downloading ")
						+ step.Name + " " + step.Version + " (" + std::to_string(index + 1) + "/" + std::to_string(steps.size()) + ")...";
					state->Progress = 0.1f + 0.8f * static_cast<float>(index) / static_cast<float>(steps.size());
				});

			std::scoped_lock lock(state->Mutex);
			state->Success = result.Success;
			state->Error = result.Error;
			state->Stage = result.Success ? "Downloaded and verified" : "Failed";
			state->Progress = result.Success ? 0.9f : 0.0f;
			state->LockHints = result.LockHints;
			state->Finished = true;
			state->Running.store(false, std::memory_order_release);
		});
	}

	void PackageManagerPanel::PollCloudInstallTask() {
		if (!m_CloudInstallTask) return;

		bool success = false;
		std::string error;
		std::string requestedName;
		std::vector<PackageLockEntry> hints;
		std::shared_ptr<PackageUpdateTransaction> transaction;
		std::string projectRoot;
		{
			std::scoped_lock lock(m_CloudInstallTask->Mutex);
			if (!m_CloudInstallTask->Finished) return;
			success = m_CloudInstallTask->Success;
			error = m_CloudInstallTask->Error;
			requestedName = m_CloudInstallTask->RequestedName;
			hints = m_CloudInstallTask->LockHints;
			transaction = std::move(m_CloudInstallTask->Transaction);
			m_CloudInstallTask->Transaction.reset();
			projectRoot = m_CloudInstallTask->ProjectRoot;
			m_CloudInstallTask->Finished = false;
		}

		if (m_CloudInstallWorker.joinable()) {
			m_CloudInstallWorker.join();
		}
		m_ManifestsDirty = true;

		if (!success) {
			m_StatusMessage.clear();
			m_StatusIsError = false;
			m_InstallErrorMessage = (error.empty() ? std::string("Registry install failed.") : error)
				+ "\n\nPackages that were already installed were restored.";
			m_OpenInstallErrorPopup = true;
			return;
		}

		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project || project->RootDirectory != projectRoot) {
			std::string rollbackError;
			const bool restored = !transaction || transaction->Rollback(rollbackError);
			m_StatusMessage = restored
				? "The project changed during the download; the downloaded packages were removed again."
				: "The project changed during the download and its packages could not be restored: " + rollbackError;
			m_StatusIsError = true;
			return;
		}

		m_PendingTransaction = std::move(transaction);
		m_PendingTransactionProjectRoot = projectRoot;
		std::string addedToProject;
		if (!requestedName.empty() && !IsPackageInstalled(requestedName)) {
			const auto result = FunkePackageInstaller::InstallToProject(*project, requestedName);
			if (!result.Success) {
				RollBackRegistryTransaction("Downloaded " + requestedName + " but could not add it to project.json: " + result.Message, {});
				return;
			}
			addedToProject = requestedName;
		}
		if (!FunkePackageInstaller::UpdateLock(*project, hints)) {
			RollBackRegistryTransaction("Could not write " + PackageLock::GetPath(project->RootDirectory) + ".", addedToProject);
			return;
		}
		FunkePackageInstaller::RegeneratePackageReferences(*project);

		m_StatusMessage = "Downloaded and verified " + std::to_string(hints.size()) + " package(s).";
		m_StatusIsError = false;
		// A just-added or replaced package rolls back if it then fails to build or load (ABI mismatch safety net).
		if (!StartPostInstallAutomation(addedToProject)) {
			RollBackRegistryTransaction("Another package build is still running.", addedToProject);
		}
	}

	void PackageManagerPanel::RollBackRegistryTransaction(std::string reason, const std::string& addedPackageName) {
		const std::shared_ptr<PackageUpdateTransaction> transaction = std::move(m_PendingTransaction);
		m_PendingTransaction.reset();
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool projectIsActive = project && project->RootDirectory == m_PendingTransactionProjectRoot;
		m_PendingTransactionProjectRoot.clear();

		// The in-memory package list first; the captured files then return to their exact earlier bytes.
		if (projectIsActive && !addedPackageName.empty()) {
			FunkePackageInstaller::UninstallFromProject(*project, addedPackageName);
		}
		std::string rollbackError;
		const bool restored = !transaction || transaction->Rollback(rollbackError);
		std::string report = std::move(reason);
		report += restored
			? "\n\nThe project's packages, packages-lock.json and package references were restored to their state before the operation."
			: "\n\nThe previous state could not be fully restored: " + rollbackError;
		m_ManifestsDirty = true;

		// The failed build may have replaced outputs of the restored packages.
		if (restored && transaction && transaction->ReplacedPackages() && projectIsActive) {
			m_RollbackReport = report;
			m_RollbackRebuildRunning = true;
			if (StartPostInstallAutomation()) return;
			m_RollbackRebuildRunning = false;
			m_RollbackReport.clear();
			report += "\n\nThe restored packages were not rebuilt; use Refresh Packages.";
		}
		m_StatusMessage.clear();
		m_StatusIsError = false;
		m_InstallErrorMessage = std::move(report);
		m_OpenInstallErrorPopup = true;
	}

	bool PackageManagerPanel::IsBusy() const {
		auto active = [](const auto& state) {
			if (!state) return false;
			if (state->Running.load(std::memory_order_acquire)) return true;
			std::scoped_lock lock(state->Mutex);
			return state->Finished;
		};
		return active(m_CloudInstallTask) || active(m_AutomationTask) || active(m_GitInstallTask) || active(m_NewPackageTask)
			|| m_PendingTransaction || m_RollbackRebuildRunning || m_IsOperating;
	}

	void PackageManagerPanel::RequestRegistryRefresh() {
		m_RegistryDirty = true;
		m_ManifestsDirty = true;
	}

	bool PackageManagerPanel::StartRegistryInstallCommand(const std::string& packageName, bool update, std::string& outMessage) {
		if (!ProjectManager::GetCurrentProject()) {
			outMessage = "no project is open";
			return false;
		}
		if (IsBusy()) {
			outMessage = "a package operation is still running";
			return false;
		}
		if (m_RegistryDirty || (m_RegistryFetchTask && m_RegistryFetchTask->Running.load(std::memory_order_acquire))) {
			outMessage = "the registry is still loading";
			return false;
		}
		RefreshManifestsIfDirty();
		m_InstallErrorMessage.clear();
		m_OpenInstallErrorPopup = false;
		m_StatusMessage.clear();
		m_StatusIsError = false;

		HandleRegistryInstall(packageName, update);

		const bool failed = !m_InstallErrorMessage.empty() || m_StatusIsError;
		outMessage = !m_InstallErrorMessage.empty() ? m_InstallErrorMessage : m_StatusMessage;
		return !failed;
	}

	std::string PackageManagerPanel::DescribeStateJson(const std::string& packageName) const {
		Json::Value state = Json::Value::MakeObject();
		state.AddMember("busy", IsBusy());
		state.AddMember("registryLoading", m_RegistryDirty
			|| (m_RegistryFetchTask && m_RegistryFetchTask->Running.load(std::memory_order_acquire)));
		state.AddMember("registryPackages", static_cast<int>(m_RegistryEntries.size()));
		state.AddMember("registryStatus", m_RegistryStatusMessage);
		state.AddMember("registryStatusIsError", m_RegistryStatusIsError);
		state.AddMember("status", m_StatusMessage);
		state.AddMember("statusIsError", m_StatusIsError);
		state.AddMember("error", m_InstallErrorMessage);
		if (!packageName.empty()) {
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			std::string installedVersion;
			for (const FunkePackageManifest& manifest : FunkePackageInstaller::EnumerateAll(project ? project->RootDirectory : std::string{})) {
				if (manifest.Name == packageName && !manifest.IsEngine) installedVersion = manifest.Version;
			}
			state.AddMember("package", packageName);
			state.AddMember("installedVersion", installedVersion);
			state.AddMember("inProject", project && std::find(project->Packages.begin(), project->Packages.end(), packageName) != project->Packages.end());
			std::string loadedVersion;
			for (const LoadedPackage& loaded : PackageHost::GetLoaded()) {
				if (loaded.Name == packageName) loadedVersion = loaded.Version.empty() ? std::string("loaded") : loaded.Version;
			}
			state.AddMember("loadedVersion", loadedVersion);
		}
		Json::Value loaded = Json::Value::MakeArray();
		for (const LoadedPackage& package : PackageHost::GetLoaded()) loaded.Append(package.Name);
		state.AddMember("loadedPackages", loaded);
		return Json::Stringify(state);
	}

	// ── Platforms tab ──────────────────────────────────────────────────────────────

	namespace {
		bool IsInsideDirectory(const std::filesystem::path& path, const std::filesystem::path& root) {
			if (root.empty()) return false;
			std::error_code ec;
			const std::filesystem::path relative = std::filesystem::weakly_canonical(path, ec)
				.lexically_relative(std::filesystem::weakly_canonical(root, ec));
			return !ec && !relative.empty() && *relative.begin() != "..";
		}
	}

	void PackageManagerPanel::RenderPlatformPackagesTab() {
		if (m_PlatformPackagesDirty) {
			m_PlatformPackages = PlatformPackages::Discover(true);
			m_PlatformPackagesDirty = false;
		}

		ImGui::TextWrapped("Platform packages add export targets (Android, iOS, Web, ...) to Build Profiles. "
			"They belong to the editor, not to a project.");
		const bool picking = m_PlatformPickTask && m_PlatformPickTask->Running.load(std::memory_order_acquire);
		if (picking) ImGui::BeginDisabled();
		if (EditorUI::Button("Install from Folder...", EditorUI::ButtonVariant::Primary)) {
			HandlePlatformFolderInstall();
		}
		if (picking) ImGui::EndDisabled();
		EditorUI::Tooltip("Copies a platform package folder into your Funke user data, where every project finds it.");
		ImGui::SameLine();
		if (ImGui::Button("Refresh")) {
			m_PlatformPackagesDirty = true;
		}
		const std::filesystem::path userRoot = PlatformPackages::GetUserInstallRoot();
		if (!userRoot.empty()) {
			ImGui::SameLine();
			if (ImGui::Button(Platform::RevealInFileManagerLabel())) {
				std::error_code ec;
				std::filesystem::create_directories(userRoot, ec);
				Platform::RevealInFileManager(userRoot);
			}
			EditorUI::Tooltip(("Install folder: " + Path::ToUtf8(userRoot)).c_str());
		}
		ImGui::Spacing();

		if (m_PlatformPackages.empty()) {
			std::string roots;
			for (const std::filesystem::path& root : PlatformPackages::GetSearchRoots()) {
				roots += "\n" + Path::ToUtf8(root);
			}
			EditorUI::EmptyState("No platform packages found.",
				("Install one from a folder, or put it into one of these folders:" + roots).c_str());
		}
		for (const PlatformPackageInfo& package : m_PlatformPackages) {
			RenderPlatformPackageRow(package);
		}

		if (!m_PlatformRemoveCandidate.empty()) {
			ImGui::OpenPopup("Remove platform package?");
		}
		const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
		ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		ImGuiDialog::NextMessageWindow();
		if (ImGuiDialog::BeginModal("Remove platform package?", nullptr,
				ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
			const std::filesystem::path target = userRoot / Path::FromUtf8(m_PlatformRemoveCandidate);
			if (ImGuiDialog::BeginBody("##RemovePackageDetails")) {
				ImGui::Text("Delete %s from", m_PlatformRemoveCandidate.c_str());
				ImGui::TextDisabled("%s", Path::ToUtf8(target).c_str());
				ImGui::TextUnformatted("Build profiles for its platform stop working until it is installed again.");
			}
			ImGuiDialog::EndBody();
			const int action = EditorUI::DialogFooter({ "Remove", "Cancel" }, 1, 0);
			if (action == 0) {
				std::error_code ec;
				if (IsInsideDirectory(target, userRoot)) std::filesystem::remove_all(target, ec);
				m_StatusMessage = ec ? "Could not remove " + m_PlatformRemoveCandidate + ": " + ec.message()
					: "Removed " + m_PlatformRemoveCandidate + ".";
				m_StatusIsError = static_cast<bool>(ec);
				m_PlatformPackagesDirty = true;
				m_PlatformRemoveCandidate.clear();
				ImGui::CloseCurrentPopup();
			}
			if (action == 1) {
				m_PlatformRemoveCandidate.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}

	void PackageManagerPanel::RenderPlatformPackageRow(const PlatformPackageInfo& package) {
		ImGui::PushID(("platform:" + package.Name).c_str());
		BeginPackageCard();

		ImGui::AlignTextToFramePadding();
		ImGui::TextColored(EditorTheme::Colors::Info(), "%s", package.Name.c_str());
		ImGui::SameLine();
		ImGui::TextDisabled("v%s", package.Version.c_str());

		const std::filesystem::path userRoot = PlatformPackages::GetUserInstallRoot();
		const bool userInstalled = IsInsideDirectory(package.Directory, userRoot);
		if (userInstalled) {
			const float buttonWidth = 90.0f;
			ImGui::SameLine(CardButtonX(buttonWidth));
			if (EditorUI::Button("Remove", EditorUI::ButtonVariant::Danger, ImVec2(buttonWidth, 0))) {
				m_PlatformRemoveCandidate = Path::ToUtf8(package.Directory.filename());
			}
		}

		if (package.Platform) {
			EditorUI::Badge((std::string("platform: ") + FunkeBuildProfile::PlatformDisplayName(*package.Platform)).c_str(),
				EditorUI::Tone::Info);
		}
		else {
			EditorUI::Badge("build component");
		}
		ImGui::SameLine();
		const std::string engineRoot = FunkeProject::GetEngineRootDir();
		const bool fromEngine = !engineRoot.empty()
			&& IsInsideDirectory(package.Directory, Path::FromUtf8(engineRoot) / "platforms");
		EditorUI::Badge(userInstalled ? "installed" : fromEngine ? "engine" : "FUNKE_PLATFORM_PACKAGES");
		const char* host = PlatformPackages::CurrentHostName();
		if (package.Protocol != PlatformPackages::k_SupportedProtocol) {
			ImGui::SameLine();
			EditorUI::Badge(("builder protocol " + std::to_string(package.Protocol) + " not supported").c_str(),
				EditorUI::Tone::Error);
		}
		else if (!package.SupportsHost(host)) {
			ImGui::SameLine();
			EditorUI::Badge(("needs " + package.Hosts).c_str(), EditorUI::Tone::Warning);
			EditorUI::Tooltip((std::string("The builder does not run on ") + host + ".").c_str());
		}
		else {
			ImGui::SameLine();
			EditorUI::Badge("ready", EditorUI::Tone::Success);
		}

		if (!package.Description.empty()) {
			ImGui::TextWrapped("%s", package.Description.c_str());
		}
		ImGui::TextDisabled("%s", Path::ToUtf8(package.Directory).c_str());
		EndPackageCard();
		ImGui::PopID();
	}

	void PackageManagerPanel::HandlePlatformFolderInstall() {
		if (!m_PlatformPickTask || m_PlatformPickTask->Running.load(std::memory_order_acquire)) return;
		{
			std::scoped_lock lock(m_PlatformPickTask->Mutex);
			m_PlatformPickTask->Finished = false;
			m_PlatformPickTask->PickedPath.clear();
		}
		m_PlatformPickTask->Running.store(true, std::memory_order_release);
		auto state = m_PlatformPickTask;
		Platform::PickFolderAsync([state](std::optional<std::filesystem::path> picked) {
			std::scoped_lock lock(state->Mutex);
			state->Running.store(false, std::memory_order_release);
			state->PickedPath = picked ? Path::ToUtf8(*picked) : std::string();
			state->Finished = true;
		});
	}

	void PackageManagerPanel::PollPlatformPickTask() {
		if (!m_PlatformPickTask) return;
		std::string picked;
		{
			std::scoped_lock lock(m_PlatformPickTask->Mutex);
			if (!m_PlatformPickTask->Finished) return;
			m_PlatformPickTask->Finished = false;
			picked = std::move(m_PlatformPickTask->PickedPath);
			m_PlatformPickTask->PickedPath.clear();
		}
		if (picked.empty()) return;

		const std::filesystem::path source = Path::FromUtf8(picked);
		const std::optional<PlatformPackageInfo> manifest = PlatformPackages::ReadManifest(source);
		if (!manifest) {
			m_StatusMessage = "No platform package in " + picked + " (needs an funke-package.lua of kind \"platform\" or \"build-component\").";
			m_StatusIsError = true;
			return;
		}
		const std::filesystem::path userRoot = PlatformPackages::GetUserInstallRoot();
		const std::filesystem::path destination = userRoot / Path::FromUtf8(manifest->Name);
		if (userRoot.empty() || IsInsideDirectory(source, destination) || IsInsideDirectory(destination, source)) {
			m_StatusMessage = "Cannot install " + manifest->Name + " from " + picked + ".";
			m_StatusIsError = true;
			return;
		}
		std::error_code ec;
		std::filesystem::remove_all(destination, ec);
		ec.clear();
		std::filesystem::create_directories(destination, ec);
		if (!ec) {
			std::filesystem::copy(source, destination,
				std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing, ec);
		}
		if (ec) {
			m_StatusMessage = "Installing " + manifest->Name + " failed: " + ec.message();
			m_StatusIsError = true;
			return;
		}
		m_StatusMessage = "Installed " + manifest->Name + " " + manifest->Version + " to " + Path::ToUtf8(destination) + ".";
		m_StatusIsError = false;
		m_PlatformPackagesDirty = true;
	}

}
