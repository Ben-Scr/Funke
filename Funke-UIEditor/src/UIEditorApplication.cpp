#include "PackageInspector.hpp"
#include "Scene/EntityHelper.hpp"
#include "Bridge/EditorBridgeLayer.hpp"
#include "Core/Platform.hpp"
#include <Funke.hpp>
#include "Core/Application.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Core/Window.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Packages/StaticPackages.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Utils/CharConv.hpp"

#include "EditorContext.hpp"
#include "Editor/EditorSmokeTest.hpp"
#include <FunkeUI.hpp>
#include "BuildWindow.hpp"
#include "Editor/ExternalEditor.hpp"
#include "UIEditorLayer.hpp"

#include <SDL3/SDL_hints.h>
#include <charconv>
#include <filesystem>
#include <stdexcept>

// The UI package's native entry points, from Pkg.Funke.UI.Native.lib.
extern "C" FUNKE_UI_API int FunkePackage_OnLoad();
extern "C" FUNKE_UI_API void FunkePackage_OnUnload();

using namespace Funke;

namespace {
	UIEditor::LaunchOptions s_Options;
	bool s_Build = false, s_CiSmokeTest = false;
	std::string s_BuildProfile, s_BuildOutput;
	UIEditor::EditorContext s_Context;

	class UIEditorApplication final : public Application {
	public:
		UIEditorApplication() { SetEditorHost(true); }

		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config;
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			const std::string title = "Funke UI Editor - " + (project ? project->DisplayName() : std::string("No Project"))
				+ " - " + s_Options.Scene;
			config.WindowSpecification = WindowSpecification(1600, 900, title, true, true, false);
			config.WindowSpecification.MinWidth = 960;
			config.WindowSpecification.MinHeight = 600;
			if (project) config.Graphics = project->Graphics;
			config.AutoCreateDefaultCamera2D = false;
			// Editor mode loads field metadata and watches sources without running gameplay in edit mode.
			// A batch export compiles the project itself. Starting the editor compiler
			// as well would let both jobs write the same project files and assemblies.
			config.EnableScripting = !s_Build;
			config.EnableAudio = true;
			config.EnablePhysics2D = true;
			config.RunInBackground = true;
			// An editor with docked panels: no F11 fullscreen, which would cover the OS and break its windows.
			config.EnableFullscreenToggle = false;
			config.Vsync = true;
			return config;
		}

		void ConfigureScenes() override {
			// Before the scenes load: systems such as audio and animation check this to stay in edit mode.
			Application::SetIsPlaying(false);
			if (UIEditor::GetReloadState().Pending) ReloadProject();
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			auto& edited = SceneManager::RegisterScene(s_Options.Scene);
			if (project) {
				const auto path = project->GetSceneFilePath(s_Options.Scene);
				if (s_Build || s_CiSmokeTest) edited.OnLoadFromFile(path);
				else {
					s_Options.RecoveredScene = std::make_shared<std::string>();
					auto recover = [project, name = s_Options.Scene, recovery = s_Options.RecoveredScene](Scene& scene) {
						// A later explicit reload must report failure and preserve the current document.
						if (Application::IsStartupLoadComplete()) return false;
						if (!File::IsDirectory(project->AssetsDirectory)) return false;
						for (int suffix = 1; suffix <= 10000; ++suffix) {
							auto fresh = suffix == 1 ? std::string("Untitled") : "Untitled " + std::to_string(suffix);
							const auto target = project->GetSceneFilePath(fresh);
							if (target.empty() || fresh == name || File::Exists(target) || File::Exists(target + ".meta")) continue;
							scene.SetName(fresh);
							EntityHelper::CreateCamera2DEntity(scene);
							*recovery = fresh;
							FNK_CORE_ERROR_TAG("UIEditor", "Could not load '{}'. Opened unsaved '{}' and left the original untouched.", name, fresh);
							return true;
						}
						return false;
					};
					if (path.empty()) edited.OnLoadChecked(recover);
					else edited.OnLoadFromFile(path, recover);
				}
			}
			edited.WithoutDefaultCamera2D().SetAsStartupScene();
			// Loaded second (additively), so its document draws over everything the edited scene puts on screen.
			SceneManager::RegisterScene(UIEditor::k_UISceneName).WithoutDefaultCamera2D().SetPersistent(true).SetAsStartupScene();
		}

		void ConfigureLayers() override {
			if (!s_Build && !s_CiSmokeTest) PushLayer<UIEditor::PackageInspector>();
		}

		void Start() override {
			m_CommandLineBuild = s_Build;
			// The click that activates an editor window must also reach its controls.
			SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
			// OnQuit detached it; Reload App starts here again.
			s_Context.GetLogs().Attach();
			if (Window* window = Application::GetWindow()) {
				window->SetTitlebarDarkMode(true);
				// The editor starts maximized; agent runs keep their fixed size for comparable shots.
				if (!RunAutomation::IsBackground()) window->MaximizeWindow();
			}
			m_Layer = &PushOverlay<UIEditor::UIEditorLayer>(s_Context, s_Options);
			if (!s_Build) m_Bridge = &PushOverlay<EditorBridgeLayer>(*m_Layer);
		}

		void Update() override {
			if (!Application::IsStartupLoadComplete()) return;
			if (s_CiSmokeTest && !m_SmokeVerified) {
				// The editor overlay binds the document on its first update, after Application::Update.
				if (!s_Context.IsInitialized() && !m_WaitedForShell) {
					m_WaitedForShell = true;
					return;
				}
				if (!s_Context.IsInitialized() || !s_Context.GetDocument() || s_Context.GetEditedScene() == s_Context.GetUIScene())
					throw std::runtime_error("UIEditor CI smoke test has no project document");
				FNK_CORE_INFO_TAG("UIEditor", "Smoke test window is {}", Application::GetWindow()->IsMaximized() ? "maximized" : "normal");
				EditorSmokeTest::Verify(s_Context.GetEditedScene());
				m_SmokeVerified = true;
			}
			if (!s_Build) return;
			s_Build = false;
			// A cancelled or interrupted export must not report success.
			SetExitCode(1);
			std::string error;
			if (!UIEditor::BuildWindows::StartCommandLineBuild(s_BuildProfile, s_BuildOutput, error)) {
				FNK_CORE_ERROR_TAG("Build", "Command-line build failed: {}", error);
				Quit();
			}
		}

		void OnUnhandledFrameException(const std::string& message) override {
			const auto recovery = SceneRecovery::DescribeCrashSnapshot(s_Context.SnapshotRecovery(true));
			FNK_CORE_ERROR_TAG("SceneRecovery", "{}", recovery);
			if (!RunAutomation::IsBackground() && !m_CommandLineBuild && !s_CiSmokeTest)
				Platform::ShowMessageBox(Platform::MessageBoxKind::Error, "Funke UIEditor - Unexpected Error",
					"Funke UIEditor has to close after an unexpected error.\n\n" + message + "\n\n" + recovery);
		}

		void OnPaused() override { if (m_Bridge) m_Bridge->OnEnginePaused(); }

		void OnQuit() override {
			m_Bridge = nullptr;
			// Before the scenes go: the document and camera textures belong to them.
			if (m_Layer) m_Layer->Shutdown();
			ScreenCapture::WaitForWrites();
			ExternalEditor::JoinPendingLaunchThreads();
			s_Context.GetLogs().Detach();
		}

	private:
		bool m_CommandLineBuild = false;
		bool m_SmokeVerified = false, m_WaitedForShell = false;
		// Reload App reads project.json again, in place: the current project object stays the one everything points to.
		static void ReloadProject() {
			s_Options.Scene = UIEditor::GetReloadState().Scene;
			FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project) return;
			FunkeProject loaded;
			std::string error;
			if (!FunkeProject::TryLoad(project->RootDirectory, loaded, &error, false)) {
				FNK_CORE_WARN_TAG("UIEditor", "Reload App kept the loaded project settings: {}", error);
				return;
			}
			*project = std::move(loaded);
			ProjectManager::ApplyCurrentProjectSettings();
		}

		EditorBridgeLayer* m_Bridge = nullptr;
		UIEditor::UIEditorLayer* m_Layer = nullptr;
	};

	std::string Unquote(std::string value) {
		if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
		return value;
	}

	bool ParseSeconds(const std::string& text, float& out) {
		std::string trimmed = text;
		if (!trimmed.empty() && trimmed.back() == 's') trimmed.pop_back();
		float value = 0;
		const auto [end, error] = CharConv::ParseFloat(trimmed.data(), trimmed.data() + trimmed.size(), value);
		if (error != std::errc() || end != trimmed.data() + trimmed.size() || value < 0) return false;
		out = value;
		return true;
	}

	// Takes "--name value" and "--name=value".
	bool TakeValue(const Application::CommandLineArgs& args, int& i, std::string_view name, std::string& out) {
		const std::string_view arg = args[i];
		if (arg == name && i + 1 < args.Count && args[i + 1]) {
			out = Unquote(args[++i]);
			return true;
		}
		if (arg.size() > name.size() && arg.substr(0, name.size()) == name && arg[name.size()] == '=') {
			out = Unquote(std::string(arg.substr(name.size() + 1)));
			return true;
		}
		return false;
	}

	// A person who starts the editor from the Launcher or a file sees no console.
	[[noreturn]] void FailToOpen(const std::string& message) {
		// RunAutomation is only configured once the application exists.
		const auto args = Application::GetCommandLineArgs();
		const auto run = RunAutomation::ParseOptions(args.Count, args.Values);
		if (!s_Build && !s_CiSmokeTest && !run.Background && !run.PrefsProfile && !run.QuitAt && run.InputScriptPath.empty() && run.ScreenshotAt.empty())
			Platform::ShowMessageBox(Platform::MessageBoxKind::Error, "Funke Editor - Project Open Failed", message);
		throw std::runtime_error(message);
	}

	void ParseArguments() {
		const Application::CommandLineArgs args = Application::GetCommandLineArgs();
		for (int i = 1; i < args.Count; ++i) {
			if (!args[i]) continue;
			std::string value;
			if (TakeValue(args, i, "--project", value)) s_Options.ProjectRoot = value;
			else if (std::string_view(args[i]) == "--ci-smoke-test") s_CiSmokeTest = true;
			else if (std::string_view(args[i]) == "--build") s_Build = true;
			else if (TakeValue(args, i, "--build-profile", value)) s_BuildProfile = value;
			else if (TakeValue(args, i, "--build-output", value)) s_BuildOutput = Path::ToUtf8(std::filesystem::absolute(Path::FromUtf8(value)));
			else if (TakeValue(args, i, "--scene", value)) s_Options.Scene = value;
			else if (TakeValue(args, i, "--screenshot", value)) s_Options.ScreenshotPath = value;
			else if (TakeValue(args, i, "--select", value)) s_Options.Select = value;
			else if (TakeValue(args, i, "--screenshot-after", value)) {
				if (!ParseSeconds(value, s_Options.ScreenshotAfter)) throw std::runtime_error("--screenshot-after: expected seconds, got '" + value + "'");
			}
			else if (TakeValue(args, i, "--exit-after", value)) {
				if (!ParseSeconds(value, s_Options.ExitAfter)) throw std::runtime_error("--exit-after: expected seconds, got '" + value + "'");
			}
		}
		// ScreenCapture puts relative paths in its own folder; the flag means the working directory.
		if (!s_Options.ScreenshotPath.empty())
			s_Options.ScreenshotPath = Path::ToUtf8(std::filesystem::absolute(Path::FromUtf8(s_Options.ScreenshotPath)));
	}
}

Application* Funke::CreateApplication() {
	Application::SetEditorHost(true);
	ParseArguments();
	// Every engine line from here on reaches the Log panel.
	s_Context.GetLogs().Attach();

	if (s_Options.ProjectRoot.empty()) {
		if (File::Exists(Path::Combine(Path::Current(), "project.json"))) s_Options.ProjectRoot = Path::Current();
		else FailToOpen("No project was chosen. Open one from the Funke Launcher, or pass --project <folder with project.json>.");
	}
	auto project = std::make_unique<FunkeProject>();
	std::string loadError;
	if (!FunkeProject::TryLoad(s_Options.ProjectRoot, *project, &loadError, !s_Build && !s_CiSmokeTest))
		FailToOpen("Could not open the project " + s_Options.ProjectRoot + "\n\n" + (loadError.empty() ? "Project validation failed" : loadError));
	if (s_Options.Scene.empty()) {
		s_Options.Scene = !project->StartupScene.empty() ? project->StartupScene : "SampleScene";
		if (!s_Build && !project->LastOpenedScene.empty() && (!s_CiSmokeTest || File::Exists(project->GetSceneFilePath(project->LastOpenedScene))))
			s_Options.Scene = project->LastOpenedScene;
	}
	if ((s_Build || s_CiSmokeTest) && !File::Exists(project->GetSceneFilePath(s_Options.Scene)))
		throw std::runtime_error("--scene: no scene file resolves for '" + s_Options.Scene + "' under Assets/");
	FNK_CORE_INFO_TAG("UIEditor", "Loaded project: {} ({})", project->Name, project->RootDirectory);
	// Assets stay writable (an editor, not a shipped game): the registry scans the folder instead of trusting a manifest.
	ProjectManager::SetCurrentProject(std::move(project), /*assetsImmutable=*/false);

	// Linked, not loaded: PackageHost runs OnLoad once with the package's registration owner, and skips the
	// package's DLL candidates by name, so the document API the shell calls is the one that was initialized.
	StaticPackages::Register({ "Funke.UI", nullptr, "Pkg.Funke.UI.Native", &FunkePackage_OnLoad, &FunkePackage_OnUnload });
	return new UIEditorApplication();
}

#include <EntryPoint.hpp>
