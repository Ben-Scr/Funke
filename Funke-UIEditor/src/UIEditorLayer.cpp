#include "PackageInspector.hpp"
#include "Editor/EditorRestart.hpp"
#include "UIEditorLayer.hpp"

#include "Components/General/NameComponent.hpp"
#include "BuildWindow.hpp"
#include "SettingsWindow.hpp"

#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Input.hpp"
#include "Editor/ApplicationEditorAccess.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "DevTools/RunAutomation.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/Path.hpp"
#include "Systems/UIFocusSystem.hpp"

#include <array>

namespace Funke::UIEditor {
	ReloadState& GetReloadState() {
		static ReloadState state;
		return state;
	}

	UIEditorLayer::UIEditorLayer(EditorContext& context, LaunchOptions options)
		: Layer("UIEditor"), m_Context(context), m_Options(std::move(options)) {
		const ReloadState& reload = GetReloadState();
		if (reload.Pending) {
			m_Options.Scene = reload.Scene;
			m_Options.Select.clear();
			m_Clock = reload.Clock;
			m_CaptureDoneAt = reload.CaptureDoneAt;
			m_ScreenshotRequested = reload.ScreenshotRequested;
		}
	}

	// The document covers the whole window, so the edited scenes only render into the panels' camera textures.
	void UIEditorLayer::OnAttach(Application& app) {
		if (auto* sprites = app.GetRenderer2D()) sprites->SetSkipBeginFrameRender(true);
		if (auto* meshes = app.GetRenderer3D()) meshes->SetSkipBeginFrameRender(true);
		if (auto* gui = app.GetGuiRenderer())
			gui->SetFrameSceneFilter([](const Scene& scene) { return scene.GetName() == k_UISceneName; });
	}

	bool UIEditorLayer::TryInitialize() {
		if (!Application::IsStartupLoadComplete()) return false;
		const bool recovered = !m_Shell && m_Options.RecoveredScene && !m_Options.RecoveredScene->empty();
		if (recovered) {
			const auto& fresh = *m_Options.RecoveredScene;
			const auto target = ProjectManager::GetCurrentProject()->GetSceneFilePath(fresh);
			// Play restoration stages snapshots by definition name, and a later reload must use the new path.
			if (!SceneManager::RetargetSceneFile(m_Options.Scene, fresh, target) && !SceneManager::HasSceneDefinition(fresh))
				SceneManager::RegisterScene(fresh).OnLoadFromFile(target).WithoutDefaultCamera2D();
			m_Options.Scene = fresh;
		}
		const auto edited = SceneManager::GetLoadedScene(m_Options.Scene).lock();
		const auto ui = SceneManager::GetLoadedScene(k_UISceneName).lock();
		if (!edited || !ui || !edited->IsLoaded() || !ui->IsLoaded()) return false;

		ProjectPaths paths;
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
			paths.Root = project->RootDirectory;
			paths.Assets = project->AssetsDirectory;
			paths.ProjectFile = Path::Combine(project->RootDirectory, "project.json");
			paths.ScenePath = project->GetSceneFilePath(m_Options.Scene);
		}
		paths.SceneName = m_Options.Scene;
		if (!m_Context.Initialize(*edited, *ui, paths)) return false;
		// Keep the new scene unsaved until an explicit save. An external file appearing here must be a conflict.
		if (recovered) m_Context.KeepLocal({});
		// The editor document always uses the main window, even while game input is confined to a viewport.
		ui->DisableSystem<UIFocusSystem>();

		if (auto& reload = GetReloadState(); reload.Pending) {
			for (const auto& name : reload.Scenes) {
				std::string error;
				if (name != paths.SceneName && !m_Context.AddScene(name, error)) FNK_CORE_ERROR_TAG("UIEditor", "{}", error);
			}
			for (size_t i = 0; i < reload.Scenes.size(); ++i) SceneManager::MoveLoadedScene(reload.Scenes[i], i);
		}
		if (m_Shell) m_Shell->OnSceneLoaded();
		else {
			m_Shell = CreateEditorShell();
			m_Shell->Initialize(m_Context);
		}
		if (!m_Options.Select.empty()) {
			auto& registry = edited->GetRegistry();
			for (auto [entity, name] : registry.view<NameComponent>().each()) {
				if (name.Name != m_Options.Select || m_Context.IsEditorOnly(entity)) continue;
				m_Context.Select(entity);
				FNK_CORE_INFO_TAG("UIEditor", "--select: selected '{}'", name.Name);
				break;
			}
			if (m_Context.GetSelection() == entt::null)
				FNK_CORE_WARN_TAG("UIEditor", "--select: no entity named '{}'", m_Options.Select);
			m_Options.Select.clear();
		}
		ReloadState& reload = GetReloadState();
		if (reload.Pending) {
			// After Reload App: the same selection and the OS windows that were open.
			reload.Pending = false;
			m_Context.SelectByIds(reload.Selection, reload.Primary);
			for (const std::string& command : reload.Windows) m_Shell->RunCommand(command);
			FNK_CORE_INFO_TAG("UIEditor", "App reloaded ({}): scene '{}', {} selected, {} windows reopened, {:.1f} MiB in use", reload.Count,
				m_Options.Scene, m_Context.GetSelectedEntities().size(), reload.Windows.size(), Platform::GetProcessMemoryMiB());
		}
		FNK_CORE_INFO_TAG("UIEditor", "Editing '{}' of '{}' (edit mode, scripts not running)", m_Options.Scene, paths.Root);
		return true;
	}

	void UIEditorLayer::FeedInput() {
		Scene* scene = m_Context.GetUIScene();
		const auto* viewport = Window::GetMainViewport();
		if (!scene || !viewport) return;
		const Vec2 mouse = Input::GetMousePosition();
		const bool shift = Input::GetKey(KeyCode::LeftShift) || Input::GetKey(KeyCode::RightShift);
		const bool tab = Input::GetKeyDown(KeyCode::Tab);
		ScreenInput frame{ float(viewport->GetWidth()), float(viewport->GetHeight()), mouse.x, mouse.y,
			Input::ScrollValue(), Time::GetUnscaledDeltaTime(), true,
			Input::GetMouseDown(MouseButton::Left), Input::GetMouse(MouseButton::Left), Input::GetMouseUp(MouseButton::Left),
			tab && !shift, tab && shift, Input::GetKeyDown(KeyCode::Left), Input::GetKeyDown(KeyCode::Right),
			Input::GetKeyDown(KeyCode::Enter) || Input::GetKeyDown(KeyCode::KpEnter), Input::GetKeyDown(KeyCode::Esc) };
		for (ScreenOverlay* overlay : ScreenOverlay::All(*scene)) {
			overlay->Update(frame);
			if (overlay->PointerCaptured) {
				frame.X = frame.Y = -1;
				frame.Down = false;
				frame.Wheel = 0;
			}
			if (overlay->NavigationCaptured)
				frame.Next = frame.Previous = frame.Left = frame.Right = frame.Activate = frame.Cancel = false;
		}
	}

	void UIEditorLayer::RunAutomation(float deltaSeconds) {
		m_Clock += deltaSeconds;
		if (!m_Options.ScreenshotPath.empty() && !m_ScreenshotRequested && m_Clock >= m_Options.ScreenshotAfter) {
			ScreenCapture::Request(m_Options.ScreenshotPath);
			m_ScreenshotRequested = true;
			FNK_CORE_INFO_TAG("UIEditor", "Screenshot requested: {}", m_Options.ScreenshotPath);
		}
		if (m_ScreenshotRequested && m_CaptureDoneAt < 0 && !ScreenCapture::HasPending()) m_CaptureDoneAt = m_Clock;
		const bool exitDue = m_Options.ExitAfter >= 0
			? m_Clock >= m_Options.ExitAfter && (!m_ScreenshotRequested || m_CaptureDoneAt >= 0)
			: m_CaptureDoneAt >= 0 && m_Clock >= m_CaptureDoneAt + .5f;
		if (exitDue && !m_QuitRequested) {
			m_QuitRequested = true;
			ScreenCapture::WaitForWrites();
			Application::Quit();
		}
	}

	void UIEditorLayer::OnUpdate(Application& app, float deltaSeconds) {
		// The editor document receives window coordinates, including when a captured game
		// pointer was mapped to the game surface during the platform input pump.
		Window::ClearUIRegion();
		// The UI canvas consumes positioned file drops. Release the application's parallel, unpositioned list.
		app.TakePendingFileDrops();
		(void)deltaSeconds;
		// Switch between frames so the document gets the new camera textures before it paints.
		// Tree callbacks may change the active document. Reset panel bindings only after the event queue drained.
		if (m_Context.IsInitialized() && m_Options.Scene != m_Context.GetPaths().SceneName) {
			m_Options.Scene = m_Context.GetPaths().SceneName;
			m_Shell->OnSceneLoaded(true);
		}
		if (!m_Context.IsInitialized() && !TryInitialize()) return;
		if (PackageInspector::Active()) {
			if (Application::IsQuitRequested()) {
				Application::CancelQuit();
				PackageInspector::Close();
			}
			// The package overlay owns input until it closes. Do not replay clicks into the document.
			if (auto* document = m_Context.GetDocument()) {
				std::array<UI::Event, 64> ignored;
				while (document->Poll(ignored) == ignored.size()) {}
			}
			RunAutomation(Time::GetUnscaledDeltaTime());
			return;
		}
		if (m_Context.PumpSceneOpen()) {
			m_Options.Scene = m_Context.GetPaths().SceneName;
			m_Shell->OnSceneLoaded();
		}
		const float delta = Time::GetUnscaledDeltaTime();
		if (m_Context.RefreshPlayScenes()) m_Shell->OnSceneLoaded();
		m_Context.Tick(delta);
		// Poses the previewed clip (and edit-mode Animators) for this frame's panels and views; OnPreRender undoes it.
		m_Context.GetAnimationPreview().BeginFrame(m_Context.GetEditedScene());
		m_Shell->Update(m_Context, delta);
		FeedInput();
		if (UI::Document* document = m_Context.GetDocument()) {
			std::array<UI::Event, 64> events;
			while (const size_t count = document->Poll(events)) {
				for (size_t i = 0; i < count; ++i) m_Shell->OnEvent(m_Context, events[i]);
				if (count < events.size()) break;
			}
		}
		m_Shell->AfterEvents(m_Context);
		ApplyCursor();
		UpdateProjectThumbnail();
		RunAutomation(delta);
		UpdateIdle(app);
		if (m_Context.TakeAppReloadRequest()) ReloadApp();
	}

	// Reload App: everything is torn down and started again on fresh layers (Application::Reload), keeping the window.
	// The scene was saved or its changes discarded first; it opens again from its file, with the selection by persistent
	// ID, the dock layout and theme from their files and the OS windows that were open.
	void UIEditorLayer::ReloadApp() {
		ReloadState& reload = GetReloadState();
		reload.Pending = true;
		++reload.Count;
		reload.Scene = m_Context.GetPaths().SceneName;
		reload.Scenes.clear();
		for (auto* scene : m_Context.ProjectScenes()) reload.Scenes.push_back(scene->GetName());
		reload.Selection = m_Context.GetSelectionIds(reload.Primary);
		reload.Windows.clear();
		if (SettingsWindows::IsOpen(SettingsWindows::Kind::ProjectSettings)) reload.Windows.push_back("window.projectsettings");
		if (SettingsWindows::IsOpen(SettingsWindows::Kind::Preferences)) reload.Windows.push_back("window.preferences");
		if (SettingsWindows::IsOpen(SettingsWindows::Kind::Packages)) reload.Windows.push_back("window.packages");
		if (BuildWindows::IsOpen(BuildWindows::Kind::Build)) reload.Windows.push_back("window.build");
		if (BuildWindows::IsOpen(BuildWindows::Kind::Profiles)) reload.Windows.push_back("window.buildprofiles");
		reload.Clock = m_Clock;
		reload.CaptureDoneAt = m_CaptureDoneAt;
		reload.ScreenshotRequested = m_ScreenshotRequested;
		FNK_CORE_INFO_TAG("UIEditor", "Reloading the app ({:.1f} MiB in use)", Platform::GetProcessMemoryMiB());
		// A backend change also needs a fresh graphics device.
		if (EditorRestart::GetPendingKind() == EditorRestart::Kind::Restart) Application::Restart();
		else Application::Reload();
		EditorRestart::Clear();
	}

	void UIEditorLayer::OnPreRender(Application& app) {
		(void)app;
		// Gameplay used the Game View image coordinates. The editor overlay spans the whole window.
		m_GameRegion = Window::GetUIRegion();
		Window::ClearUIRegion();
		if (m_Context.IsInitialized()) m_Context.GetAnimationPreview().EndFrame();
	}

	void UIEditorLayer::OnPostRender(Application&) {
		// SDL relative motion is processed before the next layer update. Keep its lock point
		// on the Game View crosshair while the mouse is captured.
		auto* window = Application::GetWindow();
		if (window && window->GetAppliedCursorMode() && m_GameRegion.IsActive())
			Window::SetUIRegion(m_GameRegion);
	}

	// Edit mode shows the same picture until someone acts, so redrawing at the display's rate only heats the machine.
	// Any event ends the wait at once. VSync off means someone measures or wants every frame.
	void UIEditorLayer::UpdateIdle(Application& app) {
		constexpr double k_IdleAfterSeconds = 3.0;
		constexpr int k_FocusedWaitMs = 28, k_UnfocusedWaitMs = 60;
		const Window* window = Application::GetWindow();
		const bool held = Input::GetAnyKey() || Input::GetMouse(MouseButton::Left) || Input::GetMouse(MouseButton::Right)
			|| Input::GetMouse(MouseButton::Middle);
		const bool idle = window && window->IsVsync() && !m_Context.IsPlaying() && !held && !Funke::RunAutomation::IsActive()
			&& m_Options.ScreenshotPath.empty() && Window::GetSecondsSinceUserEvent() > k_IdleAfterSeconds;
		m_Context.SetIdle(idle);
		if (idle) app.RequestIdleWait(Window::IsAnyWindowFocused() ? k_FocusedWaitMs : k_UnfocusedWaitMs);
	}

	// Shows the OS shape the editor document asks for: resize arrows over dividers and window edges, a text beam over fields.
	void UIEditorLayer::ApplyCursor() {
		Window* window = Application::GetWindow();
		const UI::Document* document = m_Context.GetDocument();
		if (!window || !document) return;
		SystemCursor shape = SystemCursor::None;
		switch (document->GetCursor()) {
		case UI::Cursor::Text: shape = SystemCursor::Text; break;
		case UI::Cursor::Pointer: shape = SystemCursor::Pointer; break;
		case UI::Cursor::ResizeHorizontal: shape = SystemCursor::ResizeHorizontal; break;
		case UI::Cursor::ResizeVertical: shape = SystemCursor::ResizeVertical; break;
		case UI::Cursor::ResizeDiagonal: shape = SystemCursor::ResizeDiagonal; break;
		case UI::Cursor::ResizeAntiDiagonal: shape = SystemCursor::ResizeAntiDiagonal; break;
		case UI::Cursor::Move: shape = SystemCursor::Move; break;
		case UI::Cursor::NotAllowed: shape = SystemCursor::NotAllowed; break;
		default: break;
		}
		if (window->GetAppliedCursorMode() != 0) shape = SystemCursor::None;
		if (window->GetSystemCursor() != shape) {
			window->SetSystemCursor(shape);
			window->RefreshCursor();
		}
	}

	// Replace only the edited scene. The same name restarts it from its file.
	bool UIEditorLayer::SwitchScene(const std::string& name) {
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		const std::string path = project ? project->GetSceneFilePath(name) : std::string();
		Json::Value root;
		std::string error;
		if (path.empty() || name == k_UISceneName || !SceneSerializer::PrepareFile(path, root, &error)
			|| !root.FindMember("name") || root.FindMember("name")->AsStringOr() != name) {
			FNK_CORE_WARN_TAG("UIEditor", "Cannot open scene '{}': {}", name, error);
			return false;
		}
		const bool reload = m_Context.IsInitialized() && name == m_Context.GetPaths().SceneName;
		size_t position = 0;
		if (reload) for (auto* scene : m_Context.ProjectScenes()) {
			if (scene == m_Context.GetProjectScene()) break;
			++position;
		}
		m_Context.ReleaseScene(reload);
		if (!SceneManager::HasSceneDefinition(name))
			SceneManager::RegisterScene(name).OnLoadFromFile(path).WithoutDefaultCamera2D();
		const SceneLoadResult result = reload ? SceneManager::TryRestartScene(name) : SceneManager::TryLoadScene(name);
		if (!result) {
			FNK_CORE_ERROR_TAG("UIEditor", "Scene '{}' did not load: {}", name, result.Message);
			if (!reload) SceneManager::TryLoadScene(m_Options.Scene);
			return false;
		}
		m_Options.Scene = name;
		// The edited scene draws first, so the editor UI stays on top.
		SceneManager::MoveLoadedScene(name, position);
		SceneManager::SetActiveScene(name);
		FNK_CORE_INFO_TAG("UIEditor", "Opened scene '{}'", name);
		return true;
	}

	void UIEditorLayer::Shutdown() {
		PackageInspector::Close();
		if (auto* window = Application::GetWindow()) {
			window->SetCursorMode(0);
			window->SetCursorModeSuspended(false);
			window->SetGameCursorEnabled(false);
			window->SetSystemCursor(SystemCursor::None);
			window->RefreshCursor();
		}
		Window::ClearUIRegion();
		ApplicationEditorAccess::SetGameInputEnabled(true);
		if (m_Shell) m_Shell->Shutdown(m_Context);
		m_Shell.reset();
		m_Context.Shutdown();
	}

	void UIEditorLayer::OnDetach(Application& app) {
		(void)app;
		Shutdown();
	}
}
