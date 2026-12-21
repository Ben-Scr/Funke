#include <pch.hpp>
#include "Gui/PackageManagerPanel.hpp"
#include "Gui/ImGuiDialog.hpp"

#include "Core/Log.hpp"
#include "Core/PackageHost.hpp"
#include "Gui/EditorIcons.hpp"
#include "Gui/EditorTheme.hpp"
#include "Gui/EditorUI.hpp"
#include "Gui/ImGuiImplWebGPU.hpp"
#include "Gui/ImGuiUtils.hpp"
#include "Gui/NavigationIcon.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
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
#include "Utils/Hash.hpp"

namespace Funke {

	namespace {

		constexpr const char* k_FunkeRegistryUrl = k_DefaultPackageRegistryUrl;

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

		float ActionWidth() {
			return std::max(ImGui::GetFontSize() * 5.2f,
				ImGui::CalcTextSize("Uninstall").x + 2.0f * ImGui::GetStyle().FramePadding.x);
		}

		void SameLineIfFits(float width) {
			const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
			if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= right)
				ImGui::SameLine();
		}

		void PackageBadge(const char* label, EditorUI::Tone tone = EditorUI::Tone::Neutral) {
			const float width = ImGui::CalcTextSize(label).x + 12.0f;
			SameLineIfFits(width);
			if (width <= ImGui::GetContentRegionAvail().x) EditorUI::Badge(label, tone);
			else EditorUI::StatusText(tone, label);
		}

		void Requirement(EditorUI::Tone tone, const std::string& label) {
			SameLineIfFits(ImGui::CalcTextSize(label.c_str()).x);
			EditorUI::StatusText(tone, label.c_str());
		}

		void RowIcon(std::optional<EngineModule> module = std::nullopt) {
			const char* name = nullptr;
			NavigationIcon icon = NavigationIcon::Package;
			if (module) {
				switch (*module) {
					case EngineModule::TwoD: name = "sprite_layers"; break;
					case EngineModule::ThreeD: break;
					case EngineModule::Physics2D:
					case EngineModule::Physics3D: icon = NavigationIcon::Atom; break;
					case EngineModule::CSharp: name = "shader_code"; break;
					case EngineModule::Bolt: name = "terminal"; break;
					case EngineModule::TextShaping: name = "text"; break;
				}
			}
			const float side = std::round(ImGui::GetFontSize() * 1.25f);
			const float frame = ImGui::GetFrameHeight();
			const ImVec2 p = ImGui::GetCursorScreenPos();
			const ImU32 color = ImGui::GetColorU32(EditorTheme::Colors::Highlight());
			const auto texture = name ? EditorIcons::Get(name, static_cast<int>(side)) : 0;
			if (!texture) {
				DrawNavigationIcon(ImGui::GetWindowDrawList(), icon, ImVec2(p.x + frame * 0.5f, p.y + frame * 0.5f),
					ImGui::GetFontSize(), color, false);
			}
			else {
				const float inset = std::floor((frame - side) * 0.5f);
				const ImVec2 min(p.x + inset, p.y + inset);
				ImGui::GetWindowDrawList()->AddImage(static_cast<ImTextureID>(texture), min,
					ImVec2(min.x + side, min.y + side), ImVec2(0, 1), ImVec2(1, 0), color);
			}
			ImGui::Dummy(ImVec2(frame, frame));
			ImGui::SameLine();
		}

		void BeginPackageRow(const std::string& name, const std::string& version) {
			ImGui::BeginGroup();
			ImGui::PushTextWrapPos(0.0f);
			RowIcon();
			ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x);
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted(name.c_str());
			if (!version.empty()) {
				const std::string label = "v" + version;
				SameLineIfFits(ImGui::CalcTextSize(label.c_str()).x);
				ImGui::AlignTextToFramePadding();
				ImGui::TextDisabled("%s", label.c_str());
			}
		}

		void EndPackageRow() {
			ImGui::Unindent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x);
			ImGui::PopTextWrapPos();
			ImGui::EndGroup();
			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();
		}

		void AlignActions(float width) {
			const float x = ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - width);
			SameLineIfFits(width);
			ImGui::SetCursorPosX(x);
		}

		bool PackageAction(const char* label, bool remove = false) {
			if (!remove) ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Colors::Highlight());
			const bool clicked = EditorUI::Button(label, EditorUI::ButtonVariant::Default, ImVec2(ActionWidth(), 0));
			if (!remove) ImGui::PopStyleColor();
			return clicked;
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
		m_Manifests.Reset({});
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
				if (EditorUI::BeginTabItem(tabs[i], nullptr, i == 1 && m_SelectInstalled ? ImGuiTabItemFlags_SetSelected : 0)) {
					activeTab = i;
					EditorUI::EndTabItem();
				}
			}
			m_SelectInstalled = false;
			EditorUI::EndTabBar();
		}
		if (activeTab >= 0) {
			if (activeTab == 2 && m_TabIndex != 2) m_PlatformPackagesDirty = true;
			m_TabIndex = activeTab;
			if (activeTab == 0) RenderSearchPackagesTab();
			else if (activeTab == 1) RenderInstalledPackagesTab();
			else RenderPlatformPackagesTab();
		}

		// Status strip — pinned to the bottom of the panel.
		if (!m_StatusMessage.empty() && ImGui::GetContentRegionAvail().y > 0) {
			if (ImGui::BeginChild("##PackageStatus")) {
				const auto tone = m_IsOperating ? EditorUI::Tone::Warning :
					m_StatusIsError ? EditorUI::Tone::Error : EditorUI::Tone::Neutral;
				EditorUI::StatusText(tone, m_StatusMessage.c_str());
			}
			ImGui::EndChild();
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
		m_Manifests.Reset(FunkePackageInstaller::EnumerateAll(projectRoot));
		m_Resolution = project ? FunkePackageInstaller::ResolveProject(*project, m_Manifests.All()) : PackageResolution{};

		m_Lock = {};
		m_MissingLockedPackages.clear();
		m_MissingLockedAvailability.clear();
		if (project) {
			std::string lockError;
			if (!PackageLock::TryLoad(project->RootDirectory, m_Lock, &lockError)) {
				FNK_WARN_TAG("FunkePackages", "{}", lockError);
			}
			for (const PackageLockEntry& entry : m_Lock.Packages) {
				if (m_Manifests.Find(entry.Name)) continue;
				m_MissingLockedPackages.push_back(entry);
				m_MissingLockedAvailability.push_back(entry.Source == "registry" ? PackageLockSources::Availability{}
					: PackageLockSources::Describe(entry, Path::FromUtf8(project->RootDirectory)));
			}
		}
		m_ManifestsDirty = false;
	}

	// ── Search Packages tab ────────────────────────────────────────────────────────

	bool PackageManagerPanel::BeginPackageList(const char* id, bool resetScroll) {
		const float height = m_StatusMessage.empty() ? 0.0f : std::min(
			ImGui::CalcTextSize(m_StatusMessage.c_str(), nullptr, false, ImGui::GetContentRegionAvail().x).y
				+ ImGui::GetStyle().ItemSpacing.y, ImGui::GetContentRegionAvail().y * 0.3f);
		if (resetScroll) ImGui::SetNextWindowScroll(ImVec2(-1, 0));
		return ImGui::BeginChild(id, ImVec2(0, -height), ImGuiChildFlags_NavFlattened);
	}

	void PackageManagerPanel::RenderSearchPackagesTab() {
		EditorUI::BeginToolbar("##PackageSearchToolbar");

		const float em = ImGui::GetFontSize();
		const float width = ImGui::GetContentRegionAvail().x;
		const float labelWidth = ImGui::CalcTextSize("Add package").x + 1.5f * em + 2 * ImGui::GetStyle().FramePadding.x;
		const bool compact = width < labelWidth + 10 * em;
		const float addWidth = compact ? ImGui::GetFrameHeight() : labelWidth;
		const bool changed = EditorUI::SearchField("##FunkeFilter", m_FunkeSearchFilterBuffer, sizeof(m_FunkeSearchFilterBuffer),
			"Filter packages...", std::max(1.0f, width - addWidth - ImGui::GetStyle().ItemSpacing.x));
		ImGui::SameLine();

		const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
		// "Create new package" works without a project (engine-developer flow targeting
		// `<repo>/packages/`). The other entries still need a project — they install
		// into the project's csproj / allow-list. Gate them individually inside the popup.
		const bool canOpenMenu = !m_IsOperating && !automating;
		const bool canInstallToProject = ProjectManager::GetCurrentProject() && canOpenMenu;
		if (!canOpenMenu) ImGui::BeginDisabled();
		if (compact ? EditorUI::IconButton("##AddPackage", "plus", nullptr, false, false, addWidth, "+")
			: EditorUI::IconTextButton("plus", "Add package", EditorUI::ButtonVariant::Primary, ImVec2(addWidth, 0))) {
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

		if (BeginPackageList("##SearchResults", changed)) {
			const bool filtering = m_FunkeSearchFilterBuffer[0] != '\0';
			if (EditorUI::BeginSection("Engine Modules", "Built into the engine", true, filtering)) {
				RenderEngineModulesSection(RowMode::ShowAll);
				EditorUI::EndSection();
			}
			if (EditorUI::BeginSection("Funke Registry", nullptr, true, filtering)) {
				RenderFunkeRegistrySection();
				EditorUI::EndSection();
			}
		}
		ImGui::EndChild();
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
		if (fetching || !m_RegistryStatusMessage.empty()) {
			SameLineIfFits(10 * ImGui::GetFontSize());
			ImGui::AlignTextToFramePadding();
			EditorUI::StatusText(fetching ? EditorUI::Tone::Warning :
				m_RegistryStatusIsError ? EditorUI::Tone::Error : EditorUI::Tone::Neutral,
				fetching ? "Fetching..." : m_RegistryStatusMessage.c_str());
		}
		ImGui::Spacing();

		// Track which on-disk engine packages we've already rendered so we
		// can skip duplicate cloud rows for packages already installed/present.
		std::vector<std::string> seenNames;
		seenNames.reserve(m_Manifests.All().size());

		int shown = 0;
		for (const auto& manifest : m_Manifests.All()) {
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

		for (const auto& manifest : m_Manifests.All()) {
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

			// Show the release that would actually be installed; fall back to the newest for context.
			const RegistryPackageVersion* compatible = entry.FindBest(VersionRange::Any(), GetEngineCompatibilityVersion());
			const RegistryPackageVersion* shownVersion = compatible ? compatible : entry.Latest();

			BeginPackageRow(entry.Name, shownVersion ? shownVersion->VersionText : "");
			FunkePackageManifest layers;
			layers.HasNativeLayer = entry.HasNativeLayer;
			layers.HasNativeStandaloneLayer = entry.HasNativeStandaloneLayer;
			layers.HasCSharpLayer = entry.HasCSharpLayer;
			RenderLayerBadges(layers);
			AlignActions(ActionWidth());
			const bool installable = canInstall && compatible != nullptr;
			if (!installable) ImGui::BeginDisabled();
			if (PackageAction("Install")) {
				HandleRegistryInstall(entry.Name, false);
			}
			if (!installable) ImGui::EndDisabled();
			if (!compatible) {
				EditorUI::Tooltip(("No release supports Funke " + GetEngineCompatibilityVersion().ToString()
					+ (!shownVersion || shownVersion->EngineRange.empty() ? std::string() : " (newest needs " + shownVersion->EngineRange + ")")).c_str());
			}

			if (!entry.Description.empty()) {
				EditorUI::StatusText(EditorUI::Tone::Neutral, entry.Description.c_str());
			}
			if (shownVersion) {
				if (!shownVersion->EngineRange.empty()) ImGui::TextDisabled("Engine: %s", shownVersion->EngineRange.c_str());
				RenderDependencyLine(shownVersion->Dependencies);
				RenderModuleRequirementLine(shownVersion->Modules);
			}
			EndPackageRow();
			ImGui::PopID();
			++shown;
		}

		if (shown == 0) {
			if (m_RegistryEntries.empty() && m_Manifests.All().empty()) {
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
			// Pinned by source path + content hash, so another machine restores the same bytes or is told what is missing.
			PackageLockEntry pinned;
			std::string pinError;
			if (!PackageLockSources::MakeLocalEntry(result.PackageName, installedVersion, Path::FromUtf8(picked),
				Path::FromUtf8(project->RootDirectory), pinned, &pinError)) {
				FNK_WARN_TAG("FunkePackages", "Could not hash {} for packages-lock.json: {}", picked, pinError);
				pinned = PackageLockEntry{ result.PackageName, installedVersion, "local", {}, {}, {} };
			}
			FunkePackageInstaller::UpdateLock(*project, { pinned });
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
			const float searchWidth = ImGui::CalcTextSize("Search").x + 2 * ImGui::GetStyle().FramePadding.x;
			EditorUI::SearchField("##NuGetSearch", m_NuGetSearchBuffer, sizeof(m_NuGetSearchBuffer),
				"Search NuGet...", std::max(1.0f, ImGui::GetContentRegionAvail().x - searchWidth - ImGui::GetStyle().ItemSpacing.x));
			ImGui::SameLine();

			const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
			bool canSearch = !m_IsSearching && !m_IsOperating && !automating && std::strlen(m_NuGetSearchBuffer) > 0;
			if (!canSearch) ImGui::BeginDisabled();
			if (EditorUI::Button("Search", EditorUI::ButtonVariant::Primary) || (enterPressed && canSearch)) {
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
		const bool changed = EditorUI::SearchField("##InstalledFilter", m_InstalledFilterBuffer, sizeof(m_InstalledFilterBuffer),
			"Filter installed packages...");
		EditorUI::EndToolbar();

		if (BeginPackageList("##InstalledPackages", changed)) {
			RenderLockRestoreBanner();
			const bool filtering = m_InstalledFilterBuffer[0] != '\0';
			if (EditorUI::BeginSection("Engine Modules", nullptr, true, filtering)) {
				RenderEngineModulesSection(RowMode::InstalledOnly);
				EditorUI::EndSection();
			}
			if (EditorUI::BeginSection("Funke Packages", nullptr, true, filtering)) {
				RenderInstalledFunkePackagesSection();
				EditorUI::EndSection();
			}
			if (EditorUI::BeginSection("User Packages", nullptr, true, filtering)) {
				RenderInstalledUserPackagesSection();
				EditorUI::EndSection();
			}
			if (EditorUI::BeginSection("NuGet Packages", nullptr, true, filtering)) {
				RenderInstalledNuGetPackagesSection();
				EditorUI::EndSection();
			}
		}
		ImGui::EndChild();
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
		for (const auto& manifest : m_Manifests.All()) {
			const bool funkePackage = manifest.IsEngine || isFromRegistry(manifest.Name);
			if (!funkePackage) continue;
			if (!IsPackageInstalled(manifest.Name) && !IsDependencyOnly(manifest.Name)) continue;
			if (!MatchesFilter(manifest.Name, m_InstalledFilterBuffer)) continue;
			RenderFunkePackageRow(manifest, "installed-index", RowMode::InstalledOnly);
			++shown;
		}
		if (shown == 0) {
			ImGui::TextDisabled("%s", *m_InstalledFilterBuffer ? "No matching Funke packages." : "No Funke packages installed.");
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
		for (const auto& manifest : m_Manifests.All()) {
			if (manifest.IsEngine) continue;
			if (isFromRegistry(manifest.Name)) continue;
			if (!IsPackageInstalled(manifest.Name) && !IsDependencyOnly(manifest.Name)) continue;
			if (!MatchesFilter(manifest.Name, m_InstalledFilterBuffer)) continue;
			RenderFunkePackageRow(manifest, "installed-user", RowMode::InstalledOnly);
			++shown;
		}
		if (shown == 0) {
			ImGui::TextDisabled("%s", *m_InstalledFilterBuffer ? "No matching user packages." : "No user packages installed.");
		}
	}

	void PackageManagerPanel::RenderInstalledNuGetPackagesSection() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			EditorUI::EmptyState("No project open.", "Open a project to see its installed NuGet packages.");
			return;
		}

		if (!m_Manager || !m_Manager->IsReady()) {
			ImGui::TextDisabled("NuGet source unavailable.");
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
			ImGui::TextDisabled("%s", *m_InstalledFilterBuffer ? "No matching NuGet packages." : "No NuGet packages installed.");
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
		for (const FunkePackageManifest& other : m_Manifests.All()) {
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
		for (const PackageDependency& dependency : dependencies) {
			const auto* manifest = m_Manifests.Find(dependency.Name);
			const std::string label = dependency.Range == "*" ? dependency.Name : dependency.Name + " " + dependency.Range;
			if (!manifest) {
				Requirement(EditorUI::Tone::Warning, label + " (will be installed)");
				continue;
			}
			const auto range = VersionRange::Parse(dependency.Range);
			const auto version = SemanticVersion::Parse(manifest->Version);
			const bool fits = range && (range->IsAny() || (version && range->IsSatisfiedBy(*version)));
			if (fits) {
				Requirement(EditorUI::Tone::Success, label);
			}
			else {
				Requirement(EditorUI::Tone::Error, label + " (have " + manifest->Version + ")");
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
		const float em = ImGui::GetFontSize();
		const float width = ImGui::GetContentRegionAvail().x;
		const bool wide = width >= 55 * em;
		const bool showState = mode == RowMode::ShowAll && width >= 31 * em;
		ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(em * 0.4f, em * 0.48f));
		if (!ImGui::BeginTable("##Modules", 2 + wide + showState,
				ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_NoPadOuterX)) {
			ImGui::PopStyleVar();
			return;
		}
		ImGui::TableSetupColumn("Module", wide ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch,
			wide ? 13.5f * em : 1.0f);
		if (wide) ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
		if (showState) ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, em * 6.0f);
		ImGui::TableSetupColumn("Action", ImGuiTableColumnFlags_WidthFixed, ActionWidth());
		m_Manifests.UpdateInstalled(project->Packages);
		int shown = 0;
		for (EngineModule module : k_AllEngineModules) {
			const std::string id(EngineModules::GetId(module));
			if (mode == RowMode::InstalledOnly && !project->HasModule(id)) continue;
			if (!MatchesFilter(id, filter) && !MatchesFilter(std::string(EngineModules::GetDescription(module)), filter)) continue;
			RenderEngineModuleRow(module, wide, showState);
			++shown;
		}
		ImGui::EndTable();
		ImGui::PopStyleVar();
		if (shown == 0) {
			ImGui::TextDisabled("%s", *filter ? "No matching engine modules." : "No engine modules enabled.");
		}
	}

	void PackageManagerPanel::RenderEngineModuleRow(EngineModule module, bool wide, bool showState) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return;
		const std::string id(EngineModules::GetId(module));
		const bool enabled = project->HasModule(id);
		const bool compiled = EngineModules::IsCompiled(module);

		ImGui::PushID(id.c_str());
		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		if (ImGui::GetContentRegionAvail().x >= 12.5f * ImGui::GetFontSize()) RowIcon(module);
		ImGui::AlignTextToFramePadding();
		ImGui::TextWrapped("%s", id.c_str());
		EditorUI::Tooltip("Part of the engine, not a download. Game builds leave out the modules a project doesn't use.");
		if (wide) {
			ImGui::TableNextColumn();
			ImGui::AlignTextToFramePadding();
		}
		EditorUI::StatusText(EditorUI::Tone::Neutral, std::string(EngineModules::GetDescription(module)).c_str());
		if (enabled != EngineModules::IsActive(module) && compiled) {
			EditorUI::StatusText(EditorUI::Tone::Warning, enabled ? "Added, reload pending" : "Removed, reload pending");
		}
		const std::string& names = m_Manifests.DependentNames(id);
		if (!names.empty()) {
			ImGui::PushTextWrapPos(0.0f);
			ImGui::TextDisabled("Needed by: %s", names.c_str());
			ImGui::PopTextWrapPos();
		}

		if (showState) {
			ImGui::TableNextColumn();
			if (enabled) EditorUI::Badge("In project", EditorUI::Tone::Success);
		}
		ImGui::TableNextColumn();
		const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
		const bool cloudInstalling = m_CloudInstallTask && m_CloudInstallTask->Running.load(std::memory_order_acquire);
		const bool canMutate = compiled && !m_IsOperating && !automating && !cloudInstalling;
		if (!canMutate) ImGui::BeginDisabled();
		const bool clicked = PackageAction(enabled ? "Remove" : "Add", enabled);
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

		ImGui::PopID();
	}

	void PackageManagerPanel::RenderModuleRequirementLine(const std::vector<std::string>& modules) {
		if (modules.empty()) return;
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		ImGui::TextDisabled("Engine modules:");
		for (const std::string& id : modules) {
			const std::optional<EngineModule> module = EngineModules::FromId(id);
			if (!module || !EngineModules::IsCompiled(*module)) {
				Requirement(EditorUI::Tone::Error, id + " (not in this engine)");
			}
			else if (project && project->HasModule(id)) {
				Requirement(EditorUI::Tone::Success, id);
			}
			else {
				Requirement(EditorUI::Tone::Warning, id + " (enabled on install)");
			}
		}
	}

	void PackageManagerPanel::RenderLockRestoreBanner() {
		if (m_MissingLockedPackages.empty()) return;
		ImGui::PushID("lock-restore");
		EditorUI::BeginCard("##LockRestore");
		EditorUI::StatusText(EditorUI::Tone::Warning,
			(std::to_string(m_MissingLockedPackages.size()) + " package(s) from packages-lock.json are not on disk").c_str());

		size_t restorable = 0;
		for (size_t i = 0; i < m_MissingLockedPackages.size(); ++i) {
			const PackageLockEntry& entry = m_MissingLockedPackages[i];
			if (entry.Source == "registry") {
				const bool pinned = Hash::IsSha256Hex(entry.Sha256);
				restorable += pinned ? 1 : 0;
				if (pinned) ImGui::BulletText("%s %s", entry.Name.c_str(), entry.Version.c_str());
				else ImGui::BulletText("%s %s: the lock has no SHA-256; install it again from the registry", entry.Name.c_str(), entry.Version.c_str());
				continue;
			}
			const PackageLockSources::Availability& availability = m_MissingLockedAvailability[i];
			restorable += availability.Restorable ? 1 : 0;
			if (availability.Restorable) {
				ImGui::BulletText("%s", availability.Text.c_str());
			}
			else {
				ImGui::Bullet();
				ImGui::PushTextWrapPos(0.0f);
				ImGui::TextColored(EditorTheme::Colors::Warning(), "Missing: %s", availability.Text.c_str());
				ImGui::PopTextWrapPos();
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
			EditorUI::Tooltip("Registry packages: the exact version with the locked SHA-256. Git packages: the locked commit. "
				"Local packages: copied only when their contents match the locked hash. All of them or none are installed.");
			ImGui::TextDisabled("Registry authority: %s", RegistryUrl().c_str());
		}
		EditorUI::EndCard();
		ImGui::PopID();
	}

	void PackageManagerPanel::RenderLayerBadges(const FunkePackageManifest& manifest) {
		if (manifest.HasNativeLayer) PackageBadge("Native");
		if (manifest.HasNativeStandaloneLayer) PackageBadge("Standalone");
		if (manifest.HasCSharpLayer) PackageBadge("C#");
		if (!manifest.HasNativeLayer && !manifest.HasNativeStandaloneLayer && !manifest.HasCSharpLayer)
			PackageBadge("No layers declared");
	}

	void PackageManagerPanel::RenderFunkePackageRow(const FunkePackageManifest& manifest, const char* idHint, RowMode mode) {
		const bool installed = IsPackageInstalled(manifest.Name);
		const bool dependencyOnly = IsDependencyOnly(manifest.Name);
		if (mode == RowMode::InstalledOnly && !installed && !dependencyOnly) {
			return;
		}

		ImGui::PushID((std::string(idHint) + ":" + manifest.Name).c_str());
		BeginPackageRow(manifest.Name, manifest.Version);
		RenderLayerBadges(manifest);

		FunkeProject* project = ProjectManager::GetCurrentProject();
		const bool automating = m_AutomationTask && m_AutomationTask->Running.load(std::memory_order_acquire);
		const bool cloudInstalling = m_CloudInstallTask && m_CloudInstallTask->Running.load(std::memory_order_acquire);
		const bool canMutate = (project != nullptr) && !m_IsOperating && !automating && !cloudInstalling;
		const RegistryPackageVersion* update = (installed || dependencyOnly) ? FindRegistryUpdate(manifest) : nullptr;

		if (dependencyOnly) {
			PackageBadge("Dependency", EditorUI::Tone::Info);
			EditorUI::Tooltip("Loaded because another package needs it; it goes away with the last package that requires it.");
		}
		else if (installed && mode == RowMode::ShowAll) {
			PackageBadge("In project", EditorUI::Tone::Success);
		}
		if (update) {
			const std::string updateLabel = "Update to " + update->VersionText;
			const float updateWidth = ImGui::CalcTextSize(updateLabel.c_str()).x + ImGui::GetStyle().FramePadding.x * 2.0f;
			const float actionsWidth = updateWidth + (installed ? ActionWidth() + ImGui::GetStyle().ItemSpacing.x : 0.0f);
			AlignActions(actionsWidth);
			if (!canMutate) ImGui::BeginDisabled();
			if (EditorUI::Button(updateLabel.c_str(), EditorUI::ButtonVariant::Primary, ImVec2(std::min(updateWidth, ImGui::GetContentRegionAvail().x), 0))) {
				HandleRegistryInstall(manifest.Name, true);
			}
			if (!canMutate) ImGui::EndDisabled();
			EditorUI::Tooltip(updateLabel.c_str());
		}
		if (installed) {
			AlignActions(ActionWidth());
			if (!canMutate) ImGui::BeginDisabled();
			if (PackageAction("Uninstall", true)) {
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
		else if (project && !dependencyOnly) {
			AlignActions(ActionWidth());
			if (!canMutate) ImGui::BeginDisabled();
			if (PackageAction("Install")) {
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
			EditorUI::StatusText(EditorUI::Tone::Neutral, manifest.Description.c_str());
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
			if (const PackageLoadFailure* failure = PackageHost::FindLoadFailure(manifest.Name)) {
				const std::string text = "Not loaded: " + failure->Reason + ". Details are in the log ([PackageHost]).";
				EditorUI::StatusText(EditorUI::Tone::Error, text.c_str());
			}
		}
		EndPackageRow();
		ImGui::PopID();
	}

	void PackageManagerPanel::RenderNugetPackageRow(const PackageInfo& pkg, int index) {
		ImGui::PushID(index);
		BeginPackageRow(pkg.Id, pkg.Version);
		if (pkg.Verified) PackageBadge("Verified", EditorUI::Tone::Info);
		AlignActions(ActionWidth());

		bool disabled = m_IsOperating;
		if (disabled) ImGui::BeginDisabled();

		if (pkg.IsInstalled) {
			if (PackageAction("Remove", true)) {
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
			if (PackageAction("Install")) {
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
			EditorUI::StatusText(EditorUI::Tone::Neutral, pkg.Description.c_str());
		}
		if (!pkg.Authors.empty() || pkg.TotalDownloads > 0) {
			ImGui::TextDisabled("%s", pkg.Authors.c_str());
			if (pkg.TotalDownloads > 0) {
				SameLineIfFits(10 * ImGui::GetFontSize());
				if (pkg.TotalDownloads >= 1000000)
					ImGui::TextDisabled("| %.1fM downloads", pkg.TotalDownloads / 1000000.0);
				else if (pkg.TotalDownloads >= 1000)
					ImGui::TextDisabled("| %.1fK downloads", pkg.TotalDownloads / 1000.0);
				else
					ImGui::TextDisabled("| %lld downloads", pkg.TotalDownloads);
			}
		}
		EndPackageRow();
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

			ProjectTooling::AutomateResult automation;
			try {
				automation = ProjectTooling::AutomateForProject(projectRoot, buildConfiguration, "x64",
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
				PackageManifestIndex manifests;
				manifests.Reset(FunkePackageInstaller::EnumerateAll(project->RootDirectory));
				for (const std::string& name : mustLoad) {
					const auto* manifest = manifests.Find(name);
					// PackageHost resolves against the modules this editor session applied; one enabled by the
					// install only becomes active on reload, so the package loads then rather than having failed.
					bool waits = false;
					for (const std::string& module : manifests.RequiredModules(name)) {
						const std::optional<EngineModule> engineModule = EngineModules::FromId(module);
						waits |= engineModule && !EngineModules::IsActive(*engineModule);
					}
					if (name == pendingInstall) waitsForReload = waits;
					if (!waits && (!manifest
						|| FunkePackageInstaller::ShouldRollbackAfterLoad(*manifest, PackageHost::IsPackageLoaded(name)))) {
						failedToLoad = name;
						break;
					}
				}
			}
			const bool shouldRollback = !failedToLoad.empty();

			if (shouldRollback && m_PendingTransaction) {
				const PackageLoadFailure* failure = PackageHost::FindLoadFailure(failedToLoad);
				const bool initFailed = failure && failure->Reason.starts_with("FunkePackage_OnLoad");
				RollBackRegistryTransaction(initFailed
					? "The package '" + failedToLoad + "' was downloaded, verified and built, but failed to initialize in "
						"the running editor (" + failure->Reason + "). It was unloaded again. See the editor's log (lines tagged [PackageHost])."
					: "The package '" + failedToLoad + "' was downloaded, verified and built, but failed to load "
						"into the running editor. The most common cause is a binary-compatibility mismatch: the package's "
						"DLL was built against a different version of Funke-Engine. See the editor's log (lines tagged [PackageHost]).",
					pendingInstall);
				return;
			}
			const bool preserveLock = m_PendingTransaction && m_RestoringLock;
			if (m_PendingTransaction) m_PendingTransaction->Commit();
			m_PendingTransaction.reset();
			m_PendingTransactionProjectRoot.clear();

			// A failed native load would otherwise fail again on every project open.
			bool didRollback = false;
			if (shouldRollback) {
				FunkePackageInstaller::UninstallFromProject(*project, pendingInstall);
				didRollback = true;
			}
			if (!preserveLock) FunkePackageInstaller::UpdateLock(*project);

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
				std::string installedDir;
				for (const FunkePackageManifest& manifest : FunkePackageInstaller::EnumeratePackages(project->PackagesDirectory, false)) {
					if (manifest.Name != packageName) continue;
					installedVersion = manifest.Version;
					installedDir = manifest.PackageDir;
				}
				// The commit, not the branch, is what a fresh checkout restores.
				PackageLockEntry pinned;
				std::string pinError;
				if (!PackageLockSources::MakeGitEntry(packageName, installedVersion, m_GitHubUrlBuffer,
					Path::FromUtf8(installedDir), pinned, &pinError)) {
					FNK_WARN_TAG("FunkePackages", "Could not read the commit of {}: {}", installedDir, pinError);
				}
				FunkePackageInstaller::UpdateLock(*project, { pinned });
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
			FunkePackageInstaller::ToPackageManifests(m_Manifests.All()), packageName, "*",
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
		// Unavailable git/local entries stay listed as missing; they are never swapped for another source.
		std::vector<PackageLockEntry> sourceRestores;
		for (size_t i = 0; i < m_MissingLockedPackages.size(); ++i) {
			if (m_MissingLockedPackages[i].Source != "registry" && m_MissingLockedAvailability[i].Restorable) {
				sourceRestores.push_back(m_MissingLockedPackages[i]);
			}
		}
		const size_t count = plan.Steps.size() + sourceRestores.size();
		if (count == 0) return;
		m_StatusMessage = "Restoring " + std::to_string(count) + " package(s) from packages-lock.json...";
		m_StatusIsError = false;
		StartRegistrySteps(std::move(plan.Steps), {}, "Restoring packages...", std::move(sourceRestores), true);
	}

	void PackageManagerPanel::StartRegistrySteps(std::vector<PackageInstallStep> steps, std::string requestedName, std::string title,
		std::vector<PackageLockEntry> sourceRestores, bool restoreLock) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project || !m_CloudInstallTask) return;
		if (IsBusy()) {
			m_StatusMessage = "Another package operation is still running.";
			m_StatusIsError = true;
			return;
		}

		const std::filesystem::path toolPath = Funke::PackageTool::ResolveExecutable();
		if (toolPath.empty() && !steps.empty()) {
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
			m_RestoringLock = restoreLock;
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
		std::vector<std::string> outputNames;
		for (const PackageInstallStep& step : steps) outputNames.push_back(step.Name);
		for (const PackageLockEntry& entry : sourceRestores) outputNames.push_back(entry.Name);
		for (const std::string& packageName : outputNames) {
			for (const std::string& target : { "Pkg." + packageName, "Pkg." + packageName + ".Native" }) {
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
		const std::filesystem::path projectRoot = Path::FromUtf8(project->RootDirectory);
		m_CloudInstallWorker = std::thread([state, toolPath, packagesDir, projectRoot, transaction, steps = std::move(steps),
			sourceRestores = std::move(sourceRestores)]() {
			const std::string packagesDirUtf8 = Path::ToUtf8(packagesDir);
			RegistryStepsResult result = RunRegistryInstallSteps(steps, packagesDir, *transaction,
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

			if (result.Success && !sourceRestores.empty()) {
				// Staged and verified as a whole first; only then do the folders join the transaction.
				const std::vector<std::filesystem::path> before = PackageUpdateTransaction::ListFolders(packagesDir);
				LockedSourceRestoreOptions options;
				options.Progress = [&](size_t index, const PackageLockEntry& entry) {
					std::scoped_lock lock(state->Mutex);
					state->Stage = "Restoring " + entry.Name + " " + entry.Version + " from " + entry.Source
						+ " (" + std::to_string(index + 1) + "/" + std::to_string(sourceRestores.size()) + ")...";
				};
				const LockedSourceRestoreResult restored = RestoreLockedSources(sourceRestores, projectRoot, packagesDir, options);
				transaction->RecordCreatedFolders(before);
				if (restored.Success) {
					result.LockHints.insert(result.LockHints.end(), restored.LockHints.begin(), restored.LockHints.end());
				}
				else {
					std::string rollbackError;
					result.Success = false;
					result.Error = restored.Error;
					if (!transaction->Rollback(rollbackError)) {
						result.Error += "\n\nThe previous packages could not be fully restored: " + rollbackError;
					}
					result.LockHints.clear();
				}
			}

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
		// Restore consumes the lock verbatim, including sources still unavailable on this machine.
		if (!m_RestoringLock && !FunkePackageInstaller::UpdateLock(*project, hints)) {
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

	bool PackageManagerPanel::StartRestoreCommand(std::string& outMessage) {
		if (!ProjectManager::GetCurrentProject() || IsBusy()) {
			outMessage = "Open a project and wait for pending package operations.";
			return false;
		}
		m_ManifestsDirty = true;
		RefreshManifestsIfDirty();
		m_InstallErrorMessage.clear();
		m_OpenInstallErrorPopup = false;
		m_StatusMessage.clear();
		m_StatusIsError = false;
		HandleRestoreFromLock();
		outMessage = !m_InstallErrorMessage.empty() ? m_InstallErrorMessage : m_StatusMessage;
		if (outMessage.empty()) outMessage = "No missing packages can be restored.";
		return !m_StatusMessage.empty() && !m_StatusIsError && m_InstallErrorMessage.empty();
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
			const PackageLoadFailure* failure = PackageHost::FindLoadFailure(packageName);
			state.AddMember("loadFailure", failure ? Json::Value(failure->Reason) : Json::Value());
		}
		Json::Value loaded = Json::Value::MakeArray();
		for (const LoadedPackage& package : PackageHost::GetLoaded()) loaded.Append(package.Name);
		state.AddMember("loadedPackages", loaded);
		Json::Value failures = Json::Value::MakeArray();
		for (const PackageLoadFailure& failure : PackageHost::GetLoadFailures()) {
			Json::Value row = Json::Value::MakeObject();
			row.AddMember("name", failure.Name);
			row.AddMember("version", failure.Version);
			row.AddMember("reason", failure.Reason);
			failures.Append(std::move(row));
		}
		state.AddMember("loadFailures", failures);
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

		const bool picking = m_PlatformPickTask && m_PlatformPickTask->Running.load(std::memory_order_acquire);
		if (picking) ImGui::BeginDisabled();
		if (EditorUI::IconTextButton("plus", "Install from folder", EditorUI::ButtonVariant::Primary)) {
			HandlePlatformFolderInstall();
		}
		if (picking) ImGui::EndDisabled();
		EditorUI::Tooltip("Copies a platform package folder into your Funke user data, where every project finds it.");
		SameLineIfFits(ImGui::CalcTextSize("Refresh").x + 2 * ImGui::GetStyle().FramePadding.x);
		if (EditorUI::Button("Refresh")) {
			m_PlatformPackagesDirty = true;
		}
		const std::filesystem::path userRoot = PlatformPackages::GetUserInstallRoot();
		if (!userRoot.empty()) {
			SameLineIfFits(ImGui::CalcTextSize(Platform::RevealInFileManagerLabel()).x + 2 * ImGui::GetStyle().FramePadding.x);
			if (EditorUI::Button(Platform::RevealInFileManagerLabel())) {
				std::error_code ec;
				std::filesystem::create_directories(userRoot, ec);
				Platform::RevealInFileManager(userRoot);
			}
			EditorUI::Tooltip(("Install folder: " + Path::ToUtf8(userRoot)).c_str());
		}
		if (BeginPackageList("##Platforms")) {
			EditorUI::StatusText(EditorUI::Tone::Neutral, "Platform packages add export targets to Build Profiles for all projects.");
			ImGui::Spacing();
			if (m_PlatformPackages.empty()) {
				std::string roots;
				for (const std::filesystem::path& root : PlatformPackages::GetSearchRoots()) {
					roots += "\n" + Path::ToUtf8(root);
				}
				EditorUI::EmptyState("No platform packages found.",
					("Install one from a folder, or put it into one of these folders:" + roots).c_str());
			}
			else if (EditorUI::BeginSection("Platform Packages", nullptr, true)) {
				for (const PlatformPackageInfo& package : m_PlatformPackages) RenderPlatformPackageRow(package);
				EditorUI::EndSection();
			}
		}
		ImGui::EndChild();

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
		BeginPackageRow(package.Name, package.Version);

		const std::filesystem::path userRoot = PlatformPackages::GetUserInstallRoot();
		const bool userInstalled = IsInsideDirectory(package.Directory, userRoot);
		if (package.Platform) {
			PackageBadge(FunkeBuildProfile::PlatformDisplayName(*package.Platform), EditorUI::Tone::Info);
		}
		else {
			PackageBadge("Build component");
		}
		const std::string engineRoot = FunkeProject::GetEngineRootDir();
		const bool fromEngine = !engineRoot.empty()
			&& IsInsideDirectory(package.Directory, Path::FromUtf8(engineRoot) / "platforms");
		PackageBadge(userInstalled ? "Installed" : fromEngine ? "Engine" : "FUNKE_PLATFORM_PACKAGES");
		const char* host = PlatformPackages::CurrentHostName();
		if (package.Protocol != PlatformPackages::k_SupportedProtocol) {
			PackageBadge(("Builder protocol " + std::to_string(package.Protocol) + " not supported").c_str(),
				EditorUI::Tone::Error);
		}
		else if (!package.SupportsHost(host)) {
			PackageBadge(("Needs " + package.Hosts).c_str(), EditorUI::Tone::Warning);
			EditorUI::Tooltip((std::string("The builder does not run on ") + host + ".").c_str());
		}
		else {
			PackageBadge("Ready", EditorUI::Tone::Success);
		}
		if (userInstalled) {
			AlignActions(ActionWidth());
			if (PackageAction("Remove", true)) {
				m_PlatformRemoveCandidate = Path::ToUtf8(package.Directory.filename());
			}
		}

		if (!package.Description.empty()) {
			ImGui::TextWrapped("%s", package.Description.c_str());
		}
		ImGui::TextDisabled("%s", Path::ToUtf8(package.Directory).c_str());
		EndPackageRow();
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
