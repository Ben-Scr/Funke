#include "Systems/ImGuiEditorLayer.hpp"
#include "Core/Application.hpp"
#include "DevTools/DevConsole.hpp"
#include "Gui/EditorUI.hpp"
#include "Gui/ImGuiImplWebGPU.hpp"
#include "Packages/GitHubSource.hpp"
#include "Packages/NuGetSource.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/Directory.hpp"
#include "Serialization/Path.hpp"
#include <cfloat>

namespace Funke {
	void ImGuiEditorLayer::RenderProjectPanel() {
		if (!m_AssetBrowserInitialized) {
			std::string assetsRoot;
			FunkeProject* project = ProjectManager::GetCurrentProject();
			if (project) assetsRoot = project->AssetsDirectory;
			else assetsRoot = Path::Combine(Path::ExecutableDir(), "Assets");

			if (!Directory::Exists(assetsRoot)) {
				Directory::Create(assetsRoot);
			}

			m_AssetBrowser.Initialize(assetsRoot);
			m_AssetBrowserInitialized = true;
		}

		m_AssetBrowser.Render();
		if (m_AssetBrowser.TakeSelectionActivated() && !m_AssetBrowser.GetSelectedPath().empty()) {
			ClearEntitySelection();
		}
	}

	void ImGuiEditorLayer::EnsurePackageManagerInitialized() {
		if (m_PackageManagerInitialized) return;
		m_PackageManager.Initialize();

		if (m_PackageManager.IsReady()) {
			m_PackageManager.AddSource(std::make_unique<NuGetSource>(m_PackageManager.GetToolPath()));
			m_PackageManager.AddSource(std::make_unique<GitHubSource>(
				m_PackageManager.GetToolPath(),
				"https://raw.githubusercontent.com/Ben-Scr/index-packages/main/index.json",
				"Engine Packages"));
		}

		m_PackageManagerPanel.Initialize(&m_PackageManager);
		m_PackageManagerInitialized = true;
	}

	void ImGuiEditorLayer::RenderPackageManagerPanel() {
#if defined(FUNKE_WEB_EDITOR)
		if (!m_ShowPackageManager) return;
		EditorUI::NextWindowDefaultSize();
		ImGui::Begin("Package Manager", &m_ShowPackageManager);
		EditorUI::EmptyState("Package installation requires the desktop editor.", "C# scripts compile in the browser. Native extensions need a matching Web runtime build.");
		ImGui::End();
		return;
#endif
		if (!m_ShowPackageManager) {
			// Downloads and package builds started from the window finish after it is closed.
			if (m_PackageManagerInitialized) m_PackageManagerPanel.Update();
			return;
		}

		EnsurePackageManagerInitialized();

		ImGui::SetNextWindowSizeConstraints(ImVec2(420, 320), ImVec2(FLT_MAX, FLT_MAX));
		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		EditorUI::NextWindowDefaultSize();
		ImGui::Begin("Package Manager", &m_ShowPackageManager);
		m_PackageManagerPanel.Render();
		ImGui::End();
	}

	void ImGuiEditorLayer::RegisterPackageCommands() {
#if !defined(FUNKE_WEB_EDITOR)
		DevConsole::Register("package.status", "package.status [name]",
			"Package Manager state as JSON: busy, registry, last status and error, installed and loaded version of [name].",
			[this](const std::vector<std::string>& args) -> DevCommandResult {
				EnsurePackageManagerInitialized();
				return DevCommandResult::Ok(m_PackageManagerPanel.DescribeStateJson(args.empty() ? std::string() : args[0]));
			});
		DevConsole::Register("package.registry", "package.registry",
			"Fetches the package registry again, like the Package Manager's refresh.",
			[this](const std::vector<std::string>&) -> DevCommandResult {
				EnsurePackageManagerInitialized();
				m_PackageManagerPanel.RequestRegistryRefresh();
				return DevCommandResult::Ok("registry refresh requested; poll package.status");
			});
		DevConsole::Register("package.restore", "package.restore", "Restore available locked versions using the Package Manager.",
			[this](const std::vector<std::string>& args) -> DevCommandResult {
				if (!args.empty()) return DevCommandResult::Error("package.restore takes no arguments");
				if (Application::GetIsPlaying()) return DevCommandResult::Error("stop Play mode first");
				EnsurePackageManagerInitialized();
				std::string message;
				if (!m_PackageManagerPanel.StartRestoreCommand(message)) return DevCommandResult::Error(message);
				return DevCommandResult::Ok(message);
			});
		auto install = [this](bool update) {
			return [this, update](const std::vector<std::string>& args) -> DevCommandResult {
				if (args.size() != 1) return DevCommandResult::Error(update ? "package.update needs a package name" : "package.install needs a package name");
				if (Application::GetIsPlaying()) return DevCommandResult::Error("stop Play mode first");
				EnsurePackageManagerInitialized();
				std::string message;
				if (!m_PackageManagerPanel.StartRegistryInstallCommand(args[0], update, message)) return DevCommandResult::Error(message);
				return DevCommandResult::Ok(message.empty() ? std::string("started; poll package.status") : message);
			};
		};
		DevConsole::Register("package.install", "package.install <name>",
			"Installs a registry package through the Package Manager's Install button handler.", install(false));
		DevConsole::Register("package.update", "package.update <name>",
			"Updates a project package through the Package Manager's Update button handler (rolls back on failure).", install(true));
#endif
	}

	void ImGuiEditorLayer::UnregisterPackageCommands() {
#if !defined(FUNKE_WEB_EDITOR)
		for (const char* name : { "package.status", "package.registry", "package.install", "package.update", "package.restore" }) {
			DevConsole::Unregister(name);
		}
#endif
	}
}
