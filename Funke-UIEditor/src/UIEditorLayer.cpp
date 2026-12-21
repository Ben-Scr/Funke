#include "UIEditorLayer.hpp"

#include "Components/General/NameComponent.hpp"
#include "BuildWindow.hpp"
#include "SettingsWindow.hpp"

#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Input.hpp"
#include "Editor/ApplicationEditorAccess.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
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

	bool UIEditorLayer::TryInitialize() {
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
		// The editor document always uses the main window, even while game input is confined to a viewport.
		ui->DisableSystem<UIFocusSystem>();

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
		// The UI canvas consumes positioned file drops. Release the application's parallel, unpositioned list.
		app.TakePendingFileDrops();
		(void)deltaSeconds;
		// Switch between frames so the document gets the new camera textures before it paints.
		if (std::string scene = m_Context.TakeSceneLoadRequest(); !scene.empty()) SwitchScene(scene);
		if (!m_Context.IsInitialized() && !TryInitialize()) return;
		const float delta = Time::GetUnscaledDeltaTime();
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
		RunAutomation(delta);
		if (m_Context.TakeAppReloadRequest()) ReloadApp();
	}

	// Reload App: everything is torn down and started again on fresh layers (Application::Reload), keeping the window.
	// The scene was saved or its changes discarded first; it opens again from its file, with the selection by persistent
	// ID, the dock layout and theme from their files and the OS windows that were open.
	void UIEditorLayer::ReloadApp() {
		ReloadState& reload = GetReloadState();
		reload.Pending = true;
		++reload.Count;
		reload.Scene = m_Options.Scene;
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
		Application::Reload();
	}

	void UIEditorLayer::OnPreRender(Application& app) {
		(void)app;
		// Gameplay used the Game View image coordinates. The editor overlay spans the whole window.
		Window::ClearUIRegion();
		if (m_Context.IsInitialized()) m_Context.GetAnimationPreview().EndFrame();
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
		window->SetSystemCursor(shape);
	}

	// Replace only the edited scene. The same name restarts it from its file.
	void UIEditorLayer::SwitchScene(const std::string& name) {
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		const std::string path = project ? project->GetSceneFilePath(name) : std::string();
		if (path.empty() || !File::Exists(path)) {
			FNK_CORE_WARN_TAG("UIEditor", "No scene file for '{}'", name);
			return;
		}
		m_Context.ReleaseScene();
		if (!SceneManager::HasSceneDefinition(name))
			SceneManager::RegisterScene(name).OnLoadFromFile(path).WithoutDefaultCamera2D();
		const SceneLoadResult result = name == m_Options.Scene ? SceneManager::TryRestartScene(name) : SceneManager::TryLoadScene(name);
		if (!result) {
			FNK_CORE_ERROR_TAG("UIEditor", "Scene '{}' did not load: {}", name, result.Message);
			if (name == m_Options.Scene) return;
			SceneManager::TryLoadScene(m_Options.Scene);
			return;
		}
		m_Options.Scene = name;
		// The edited scene draws first, so the editor UI stays on top.
		SceneManager::MoveLoadedScene(name, 0);
		SceneManager::SetActiveScene(name);
		FNK_CORE_INFO_TAG("UIEditor", "Opened scene '{}'", name);
	}

	void UIEditorLayer::Shutdown() {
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
