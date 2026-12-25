#include "PanelInput.hpp"
#include "Graphics/RenderSettings.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/WorldOrigin.hpp"
#include "EditorContext.hpp"
#include "Preferences.hpp"
#include "Gui/PrefabInspector.hpp"
#include "Serialization/FileStamp.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Editor/ViewportGizmos3D.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"

#include "Components/General/EntityMetaDataComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Editor/AnimationPathWatch.hpp"
#include "Editor/ApplicationEditorAccess.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Graphics/Renderer3D.hpp"
#if FUNKE_WITH_2D
#include "Graphics/Renderer2D.hpp"
#endif
#include "Gui/GuiRenderer.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/FunkeProjectInternal.hpp"
#include "Project/ProjectManager.hpp"
#include "Localization/GameLocalization.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Utils/Process.hpp"
#include "Video/VideoPlayerSystem.hpp"
#include "Video/VideoPlayers.hpp"
#if FUNKE_WITH_AUDIO
#include "Audio/AudioManager.hpp"
#include "Audio/AudioBuses.hpp"
#include "Audio/AudioStreams.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Systems/AudioUpdateSystem.hpp"
#endif
#if FUNKE_WITH_PHYSICS2D
#include "Physics/PhysicsSystem2D.hpp"
#endif
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Tags.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace Funke::UIEditor {
	static const Color k_PrefabCanvas(.13f, .21f, .32f, 1.f);

	struct EditorContext::PlaySession {
		struct Snapshot {
			std::string Name;
			Json::Value Content;
			bool Dirty = false;
			std::vector<uint64_t> Hidden;
			std::map<uint64_t, PendingScriptValues> Fields;
		};
		std::vector<Snapshot> Scenes;
		std::vector<uint64_t> Selection;
		uint64_t Primary = 0;
		bool SceneSelected = false;
		// The engine can unload or replace a scene between UI ticks. Keep the last owners
		// alive until the viewport and panel bindings have switched to the new instances.
		std::vector<std::shared_ptr<Scene>> Live;
	};

	void LogBuffer::Attach() {
		if (m_Attached) return;
		m_Subscription = Log::OnLog.Add([this](const Log::Entry& entry) {
			LogLine line;
			line.Text = entry.Message;
			line.Level = entry.Level;
			line.Source = entry.Source;
			line.SourceFile = entry.SourceFile;
			line.SourceLine = entry.SourceLine;
			line.Time = Time::GetRealtimeSinceStartup();
			Push(std::move(line));
		});
		m_Attached = true;
	}

	void LogBuffer::Detach() {
		if (!m_Attached) return;
		Log::OnLog.Remove(m_Subscription);
		m_Attached = false;
	}

	void LogBuffer::Push(LogLine line) {
		std::lock_guard lock(m_Mutex);
		const auto level = std::min<size_t>(size_t(line.Level), m_Counts.size() - 1);
		++m_Counts[level];
		if (m_CaptureGame && (line.Source == Log::Type::Client || line.Source == Log::Type::EditorConsole)) {
			m_GameLines.push_back(line);
			if (m_GameLines.size() > 256) m_GameLines.pop_front();
			++m_GameRevision;
		}
		m_Lines.push_back(std::move(line));
		while (m_Lines.size() > m_Capacity) m_Lines.pop_front();
		++m_Revision;
	}

	void LogBuffer::Clear() {
		std::lock_guard lock(m_Mutex);
		m_Lines.clear();
		m_GameLines.clear();
		++m_GameRevision;
		m_Counts = {};
		++m_Revision;
	}

	std::vector<LogLine> LogBuffer::GameSnapshot(uint64_t& revision) {
		std::lock_guard lock(m_Mutex);
		m_CaptureGame = true;
		revision = m_GameRevision;
		return { m_GameLines.begin(), m_GameLines.end() };
	}

	uint64_t LogBuffer::GameRevision() const {
		std::lock_guard lock(m_Mutex);
		return m_GameRevision;
	}

	uint64_t LogBuffer::GetRevision() const {
		std::lock_guard lock(m_Mutex);
		return m_Revision;
	}

	std::vector<LogLine> LogBuffer::Snapshot(size_t max) const {
		std::lock_guard lock(m_Mutex);
		const size_t count = max ? std::min(max, m_Lines.size()) : m_Lines.size();
		return { m_Lines.end() - std::ptrdiff_t(count), m_Lines.end() };
	}

	std::array<uint32_t, 5> LogBuffer::GetCounts() const {
		std::lock_guard lock(m_Mutex);
		return m_Counts;
	}

	bool EditorContext::Initialize(Scene& edited, Scene& ui, const ProjectPaths& paths) {
		// The UI scene outlives the edited scene. Keep its document, scroll positions and display scale.
		if (!m_Document) {
			m_Document = UI::Mount(ui);
			if (!m_Document) {
				FNK_CORE_ERROR_TAG("UIEditor", "Funke.UI could not mount the editor document; is the package loaded?");
				return false;
			}
			m_UIScene = &ui;
			m_UseAssetHistory = false;
			UI::SetScaling(*m_Document, { UI::ScaleMode::Display, 1 });
		}
		m_EditedScene = &edited;
		if (m_Paths.Assets != paths.Assets && !paths.Assets.empty()) m_AssetHistory.Initialize(Path::FromUtf8(paths.Assets));
		m_Paths = paths;
		m_SceneStamp = FileStamp::Read(paths.ScenePath);
		m_KeepLocalScene = false;
		m_PendingPrefabs.clear();
		// The game camera first: once the editor camera exists it would be the first screen camera FindMain returns.
		if (!AcquireGameCamera())
			FNK_CORE_WARN_TAG("UIEditor", "Scene '{}' has no enabled screen camera; the Game View stays empty.", edited.GetName());
		// Before the editor's own cameras exist: the scene's cameras decide the mode when the project has no choice.
		ResolveEditorViewMode();
		if (!CreateEditorCamera())
			FNK_CORE_WARN_TAG("UIEditor", "The editor camera could not render into a texture.");
		if (m_View2D && !CreateEditorCamera2D()) {
			FNK_CORE_WARN_TAG("UIEditor", "The 2D editor camera could not render into a texture; the Editor View stays 3D.");
			m_View2D = false;
		}
		ApplyEditorViewMode();
		// A newly opened scene starts clean, with its own history.
		m_History = UndoStack();
		m_EditHistory = UndoStack();
		m_Play.reset();
		m_Dirty = m_Playing = m_Paused = false;
		m_SelectedEntities.clear();
		++m_SceneRevision;
		++m_HistoryRevision;
		return true;
	}

	void EditorContext::Shutdown() {
		if (SceneOpenId()) SceneManager::CancelSceneLoad(SceneOpenId());
		ReleaseScene();
		m_Opening.reset();
		m_PendingScene.clear();
		if (m_Document) UI::Unmount(*m_Document);
		m_Document = nullptr;
		m_UIScene = nullptr;
	}

	void EditorContext::ReleaseScene(bool preserveOthers) {
		ClearRecovery();
		ClosePrefab();
		m_AnimationPreview.EndFrame();
		m_AnimationPreview.Reset();
		// Stop restores the edit-time camera and can acquire a different preview.
		if (m_Playing) StopPlay();
		if (!preserveOthers) {
			for (auto& [name, other] : m_Others) ReleaseOther(other);
			m_Others.clear();
		}
		if (m_EditedScene) {
			if (m_GameView.IsValid()) CameraTextures::Release(*m_GameView.Owner, m_GameView.Camera, m_GameView.Is3D);
			for (const ViewTexture& view : { m_EditorView3D, m_EditorView2D })
				if (view.IsValid()) CameraTextures::Release(*m_EditedScene, view.Camera, view.Is3D);
		}
		m_GameView = {};
		m_EditorView3D = m_EditorView2D = {};
		m_EditedScene = nullptr;
		m_SelectedAsset.clear();
		m_SelectedAssetCount = 0;
		++m_SelectionRevision;
		m_SceneSelected = false;
		m_Selection = entt::null;
		m_SelectedEntities.clear();
	}

	bool EditorContext::AcquireGameCamera() {
		Scene* scene = GetProjectScene();
		EntityHandle camera = entt::null;
		bool is3D = false;
		const auto choose = [&](Scene* candidate) {
			if (!candidate) return false;
			camera = EngineModules::IsActive(EngineModule::ThreeD) ? Camera3DComponent::FindMain(*candidate) : entt::null;
			is3D = camera != entt::null;
			if (!is3D && EngineModules::IsActive(EngineModule::TwoD)) camera = candidate->GetMainCameraEntity();
			if (camera == entt::null || IsEditorOnly(*candidate, camera)) { camera = entt::null; return false; }
			scene = candidate;
			return true;
		};
		if (!choose(scene) && (m_Playing || !m_Others.empty())) {
			for (auto* other : ProjectScenes())
				if (other != scene && choose(other)) break;
		}
		if (scene == m_GameView.Owner && camera == m_GameView.Camera && is3D == m_GameView.Is3D && m_GameView.IsValid()) return true;
		const int width = m_GameView.Width, height = m_GameView.Height;
		if (m_GameView.IsValid()) CameraTextures::Release(*m_GameView.Owner, m_GameView.Camera, m_GameView.Is3D);
		m_GameView = {};
		if (camera == entt::null) return false;
		m_GameView = { scene, camera, is3D };
		if (SurfaceWidth > 0) return ResizeGameView(SurfaceWidth, SurfaceHeight);
		return ResizeGameView(width > 0 ? width : 1280, height > 0 ? height : 720);
	}

	// Refreshing a live instance can rebuild the loaded registry from its serialized entities.
	// Editor cameras are runtime-only and a recycled handle may now belong to a game entity.
	void EditorContext::EnsureViewCameras() {
		const auto& registry = m_EditedScene->GetRegistry();
		bool changed = false;
		for (auto* view : { &m_EditorView2D, &m_EditorView3D }) {
			if (!view->IsValid()) continue;
			if (registry.valid(view->Camera) && m_EditedScene->GetEntityOrigin(view->Camera) == EntityOrigin::Runtime
				&& (view->Is3D ? registry.all_of<Camera3DComponent>(view->Camera) : registry.all_of<Camera2DComponent>(view->Camera))) continue;
			*view = {};
			changed = true;
		}
		AcquireGameCamera();
		if (!changed) return;
		if (!m_EditorView3D.IsValid()) CreateEditorCamera();
		if (m_View2D && !CreateEditorCamera2D()) m_View2D = false;
		ApplyEditorViewMode();
		NotifySceneChanged();
	}

	// A 2D camera already rendered sprites. A 3D camera needs them composited
	// over its meshes. Both cameras project screen UI onto the same XY plane.
	static void DrawEditorPlane(Scene& scene, const glm::mat4& vp, bool is3D, bool showUI) {
		auto* app = Application::GetInstance();
		if (!app) return;
		auto& registry = scene.GetRegistry();
#if FUNKE_WITH_2D
		if (auto* sprites = app->GetRenderer2D(); is3D && sprites && !registry.view<Transform2DComponent>().empty()) {
			const bool compose = sprites->IsComposingOverTarget();
			sprites->SetComposeOverTarget(true);
			const AABB everything{ Vec2{-1.e9f, -1.e9f}, Vec2{1.e9f, 1.e9f} };
			sprites->RenderSceneWithVP(scene, vp, everything);
			sprites->SetComposeOverTarget(compose);
		}
#endif
		// World-space canvases are already part of the 3D pass.
		if (auto* gui = app->GetGuiRenderer(); showUI && gui && !registry.view<RectTransform2DComponent>().empty())
			gui->RenderScene(scene, vp, GuiRenderer::ComputeWorldUIPixelScale(), false);
	}

	bool EditorContext::CreateEditorCamera() {
		Scene& scene = *m_EditedScene;
		auto& registry = scene.GetRegistry();
		// Runtime origin: not tracked as a scene edit; IsEditorOnly keeps it out of the panels.
		const EntityHandle entity = scene.CreateEntityHandle(EntityOrigin::Runtime);
		scene.AddComponent<NameComponent>(entity, "Editor Camera");
		scene.AddComponent<Transform3DComponent>(entity);
		auto& camera = scene.AddComponent<Camera3DComponent>(entity);
		if (!m_Prefab && m_GameView.Owner == &scene && m_GameView.Is3D && m_GameView.Camera != entt::null && registry.valid(m_GameView.Camera)) {
			// Share the scene's lighting and sky. The editor owns the projection and orbit.
			camera = registry.get<Camera3DComponent>(m_GameView.Camera);
			camera.Output = {};
		}
		if (m_Prefab) {
			camera.Background = CameraBackground::SolidColor;
			camera.ClearColor = k_PrefabCanvas;
		}
		camera.Projection = CameraProjection::Perspective;
		m_EditorView3D = { m_EditedScene, entity, true };
		if (!Resize(m_EditorView3D, 1280, 720)) return false;
		// The hierarchy's eye hides entities in this view only, as in the editor.
		CameraTextures::SetHideEditorHidden(scene, entity, true, true);
		CameraTextures::SetOutline3D(scene, entity, [this, &scene](MeshOutline3D& outline) {
			if (PendingSurfacePick && &scene == m_EditedScene) {
				if (auto* renderer = Application::GetInstance()->GetRenderer3D())
					renderer->RequestSurfacePick(scene, *PendingSurfacePick);
				PendingSurfacePick.reset();
			}
			m_MeshRoots.clear();
			outline.Tint = Color(1.f, .62f, .15f, 1.f);
			for (EntityHandle id : m_SelectedEntities) {
				if (Viewport3D::CollectMeshOutline(*m_EditedScene, id, outline)) m_MeshRoots.insert(id);
			}
		});
		CameraTextures::SetEditorPlane(scene, entity, true, [this, &scene](const glm::mat4& vp) {
			const bool ui = Preferences::Get().View3D.ShouldDrawScreenUI(true, IsPlaying());
			if (MultipleScenes()) for (auto* loaded : ProjectScenes()) DrawEditorPlane(*loaded, vp, true, ui);
			else DrawEditorPlane(scene, vp, true, ui);
		});
		CameraTextures::SetOverlay3D(scene, entity, [this](Renderer3D& renderer) {
			const auto& pose = GetViewPose();
			if (Preferences::Get().View3D.ShowGrid) {
				const int extent = int(std::ceil(std::max(100.f, pose.Distance * 8)));
				renderer.DrawGrid({ pose.Pivot.x, 0, pose.Pivot.z }, extent, 1, Color(.55f, .55f, .60f, .35f));
			}
			const auto& objects = m_EditedScene->GetRegistry();
			if (pose.ShowGizmos) {
				for (auto [id, lens, transform] : objects.view<const Camera3DComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
					if (id != m_EditorView3D.Camera)
						Viewport3D::DrawCameraMarker(renderer, transform.WorldMatrix, lens, GameViewAspect(), IsSelected(id));
				}
				for (auto [id, light, transform] : objects.view<const DirectionalLightComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each())
					Viewport3D::DrawLightMarker(renderer, transform.WorldMatrix);
				Viewport3D::DrawLightAndParticleMarkers(renderer, *m_EditedScene, [this](EntityHandle id) { return IsSelected(id); });
			}
			const Color selection(1.f, .62f, .15f, 1.f);
			for (EntityHandle id : m_SelectedEntities) {
				if (!objects.valid(id) || Viewport3D::DrawCanvasSelection(renderer, *m_EditedScene, id, selection)) continue;
				if (const auto* transform = objects.try_get<Transform3DComponent>(id))
					Viewport3D::DrawSelectionDetails(renderer, *m_EditedScene, id, *transform, m_MeshRoots.contains(id), selection);
			}
		});
		return true;
	}

	bool EditorContext::Resize(ViewTexture& view, int width, int height) {
		if (!view.Owner || view.Camera == entt::null) return false;
		width = &view == &m_GameView ? std::clamp(width, 1, 16384) : std::clamp(width, 16, 4096);
		height = &view == &m_GameView ? std::clamp(height, 1, 16384) : std::clamp(height, 16, 4096);
		if (view.Texture && view.Width == width && view.Height == height) return true;
		const uint64_t texture = &view == &m_GameView
			? CameraTextures::AcquirePreview(*view.Owner, view.Camera, view.Is3D, width, height, m_UIScene)
			: CameraTextures::Acquire(*view.Owner, view.Camera, view.Is3D, width, height);
		if (!texture) return false;
		view.Texture = texture;
		view.Width = width;
		view.Height = height;
		return true;
	}

	bool EditorContext::ResizeGameView(int width, int height) { return Resize(m_GameView, width, height); }
	bool EditorContext::ResizeEditorView(int width, int height) { return Resize(ActiveEditorView(), width, height); }

	bool EditorContext::FitViewToWidget(bool gameView, UI::Key widget) {
		if (!GetDocument()) return false;
		UI::Rect bounds;
		if (!GetDocument()->GetBounds(widget, bounds) || bounds.Width < 1 || bounds.Height < 1) return false;
		const float scale = GetUIScale();
		const int width = int(std::lround(bounds.Width * scale)), height = int(std::lround(bounds.Height * scale));
		if (gameView && SurfaceWidth > 0) return ResizeGameView(SurfaceWidth, SurfaceHeight);
		auto& view = gameView ? m_GameView : ActiveEditorView();
		// Within two pixels counts as the same size: rounding jitter must not reallocate the texture every frame.
		if (view.Texture && std::abs(view.Width - width) <= 2 && std::abs(view.Height - height) <= 2) return true;
		return Resize(view, width, height);
	}

	void EditorContext::SetViewShown(bool gameView, bool shown) {
		const auto& view = gameView ? m_GameView : ActiveEditorView();
		if (view.IsValid()) CameraTextures::SetUpdateMode(*view.Owner, view.Camera, view.Is3D,
			shown ? CameraTextures::UpdateMode::EveryFrame : CameraTextures::UpdateMode::OnDemand);
	}

	size_t EditorContext::GameEntityCount() const {
		if (!m_EditedScene) return 0;
		size_t count = m_EditedScene->GetEntityCount();
		for (const auto* view : { &m_EditorView2D, &m_EditorView3D })
			if (count && view->Owner == m_EditedScene && m_EditedScene->IsValid(view->Camera)) --count;
		return count;
	}

	bool EditorContext::IsEditorOnly(EntityHandle entity) const {
		return entity != entt::null && (entity == m_EditorView3D.Camera || entity == m_EditorView2D.Camera);
	}

	bool EditorContext::CanSwitchEditorView() const {
		return EngineModules::IsActive(EngineModule::TwoD) && EngineModules::IsActive(EngineModule::ThreeD);
	}

	// The project's saved toggle, else its modules, else the scene's cameras.
	void EditorContext::ResolveEditorViewMode() {
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		bool view3D = true;
		if (project) view3D = project->EditorView3D.value_or(project->PrefersThreeD());
		if (project && !project->EditorView3D && !project->PrefersThreeD() && CanSwitchEditorView()) {
			const auto& registry = m_EditedScene->GetRegistry();
			view3D = !registry.view<Camera3DComponent>().empty() && registry.view<Camera2DComponent>().empty();
		}
		if (!EngineModules::IsActive(EngineModule::ThreeD)) view3D = false;
		else if (!EngineModules::IsActive(EngineModule::TwoD)) view3D = true;
		m_View2D = !view3D;
	}

	// The 2D view's camera: a runtime Camera2D of the editor's own, with a neutral canvas independent of the game's clear color.
	bool EditorContext::CreateEditorCamera2D() {
		if (m_EditorView2D.IsValid()) return true;
		Scene& scene = *m_EditedScene;
		Entity entity = scene.CreateRuntimeEntity("Editor Camera 2D");
		auto& camera = entity.AddComponent<Camera2DComponent>();
		camera.SetClearColor(m_Prefab ? k_PrefabCanvas : Color(.18f, .18f, .20f, 1.f));
		m_EditorView2D = { m_EditedScene, entity.GetHandle(), false };
		if (!Resize(m_EditorView2D, 1280, 720)) {
			scene.DestroyEntity(entity.GetHandle());
			m_EditorView2D = {};
			return false;
		}
		CameraTextures::SetHideEditorHidden(scene, entity.GetHandle(), false, true);
		CameraTextures::SetEditorPlane(scene, entity.GetHandle(), false, [this, &scene](const glm::mat4& vp) {
			if (!Preferences::Get().View2D.ShowUI) return;
			if (MultipleScenes()) for (auto* loaded : ProjectScenes()) DrawEditorPlane(*loaded, vp, false, true);
			else DrawEditorPlane(scene, vp, false, true);
		});
		CameraTextures::SetEditorGizmos2D(scene, entity.GetHandle(), true);
		return true;
	}

	void EditorContext::SetDrawMode(CameraTextures::DrawMode mode) {
		m_DrawMode = mode;
		const auto& view = GetEditorView();
		if (view.IsValid()) CameraTextures::SetDrawMode(*view.Owner, view.Camera, view.Is3D, mode);
	}

	// Only the active editor camera renders; the other keeps its texture but is disabled.
	void EditorContext::ApplyEditorViewMode() {
		if (!m_EditedScene) return;
		SetDrawMode(m_DrawMode);
		for (const ViewTexture* view : { &m_EditorView3D, &m_EditorView2D }) {
			if (!view->IsValid() || !m_EditedScene->IsValid(view->Camera)) continue;
			const bool active = view == &ActiveEditorView();
			auto& registry = m_EditedScene->GetRegistry();
			if (active) registry.remove<DisabledTag>(view->Camera);
			else if (!registry.all_of<DisabledTag>(view->Camera)) registry.emplace<DisabledTag>(view->Camera);
		}
	}

	bool EditorContext::SetEditorView2D(bool view2D) {
		if (!CanSwitchEditorView() || !m_EditedScene) return false;
		if (view2D == m_View2D) return true;
		if (view2D && !CreateEditorCamera2D()) return false;
		const int width = ActiveEditorView().Width, height = ActiveEditorView().Height;
		m_View2D = view2D;
		Resize(ActiveEditorView(), width > 0 ? width : 1280, height > 0 ? height : 720);
		ApplyEditorViewMode();
		if (m_Prefab) return true;
		// The Funke editor keeps this choice in project.json.
		if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
			project->EditorView3D = !view2D;
			if (!project->Save()) FNK_CORE_WARN_TAG("UIEditor", "project.json could not be saved with the Editor View mode");
		}
		return true;
	}

	void EditorContext::SelectAsset(std::string path, size_t count) {
		// Do not open a second, independently writable Inspector copy of the active source.
		if (m_Prefab && count == 1 && Path::FromUtf8(path).lexically_normal() == Path::FromUtf8(EditPath()).lexically_normal()) {
			Select(PrefabRoot());
			return;
		}
		if (path.empty() && m_SelectedAsset.empty()) return;
		UseAssetHistory(true);
		if (path == m_SelectedAsset && count == m_SelectedAssetCount) return;
		m_Selection = entt::null;
		m_SelectedEntities.clear();
		m_SceneSelected = false;
		m_SelectedAsset = std::move(path);
		m_SelectedAssetCount = m_SelectedAsset.empty() ? 0 : count;
		++m_SelectionRevision;
	}

	void EditorContext::SelectScene() {
		if (m_Prefab) { Select(PrefabRoot()); return; }
		UseAssetHistory(false);
		if (!m_EditedScene || m_SceneSelected) return;
		m_Selection = entt::null;
		m_SelectedEntities.clear();
		m_SelectedAsset.clear();
		m_SelectedAssetCount = 0;
		m_SceneSelected = true;
		++m_SelectionRevision;
	}

	void EditorContext::Select(EntityHandle entity) {
		UseAssetHistory(false);
		if (IsEditorOnly(entity)) entity = entt::null;
		if (m_SelectedAsset.empty() && !m_SceneSelected && entity == m_Selection && m_SelectedEntities.size() == (entity == entt::null ? 0u : 1u)) return;
		m_SelectedAsset.clear();
		m_SelectedAssetCount = 0;
		m_SceneSelected = false;
		m_Selection = entity;
		m_SelectedEntities.clear();
		if (entity != entt::null) m_SelectedEntities.push_back(entity);
		++m_SelectionRevision;
	}

	void EditorContext::SetSelection(std::vector<EntityHandle> entities, EntityHandle primary) {
		UseAssetHistory(false);
		std::erase_if(entities, [this](EntityHandle e) { return e == entt::null || IsEditorOnly(e); });
		if (primary == entt::null || std::find(entities.begin(), entities.end(), primary) == entities.end())
			primary = entities.empty() ? entt::null : entities.back();
		if (m_SelectedAsset.empty() && !m_SceneSelected && entities == m_SelectedEntities && primary == m_Selection) return;
		m_SelectedAsset.clear();
		m_SelectedAssetCount = 0;
		m_SceneSelected = false;
		m_SelectedEntities = std::move(entities);
		m_Selection = primary;
		++m_SelectionRevision;
	}

	bool EditorContext::IsSelected(EntityHandle entity) const {
		return entity != entt::null && std::find(m_SelectedEntities.begin(), m_SelectedEntities.end(), entity) != m_SelectedEntities.end();
	}

	std::vector<uint64_t> EditorContext::SelectionIds(uint64_t& primary) const {
		std::vector<uint64_t> ids;
		primary = 0;
		if (!m_EditedScene) return ids;
		for (const EntityHandle entity : m_SelectedEntities)
			if (m_EditedScene->IsValid(entity)) ids.push_back(m_EditedScene->GetEntityPersistentID(entity));
		if (m_Selection != entt::null && m_EditedScene->IsValid(m_Selection)) primary = m_EditedScene->GetEntityPersistentID(m_Selection);
		return ids;
	}

	void EditorContext::ResolveAfterRebuild(const std::vector<uint64_t>& selection, uint64_t primary) {
		Scene& scene = *m_EditedScene;
		std::vector<EntityHandle> entities;
		EntityHandle primaryHandle = entt::null;
		for (const uint64_t id : selection) {
			EntityHandle handle = entt::null;
			if (id && scene.TryResolveEntityRef(id, handle) && scene.IsValid(handle)) {
				entities.push_back(handle);
				if (id == primary) primaryHandle = handle;
			}
		}
		m_SelectedEntities.clear();
		m_Selection = entt::null;
		if ((!m_SceneSelected && m_SelectedAsset.empty()) || !entities.empty()) SetSelection(std::move(entities), primaryHandle);
		++m_SelectionRevision;
		AcquireGameCamera();
		TransformHierarchySystem::Propagate(scene);
		Transform3DHierarchySystem::Propagate(scene);
		scene.MarkUIDirty();
	}

	std::vector<EntityHandle> EditorContext::EditableRoots() const {
		return m_EditedScene ? EditableRoots(*m_EditedScene) : std::vector<EntityHandle>{};
	}

	std::vector<EntityHandle> EditorContext::EditableRoots(Scene& scene) const {
		std::vector<EntityHandle> roots;
		auto& registry = scene.GetRegistry();
		for (const EntityHandle entity : registry.view<EntityHandle>()) {
			if (!registry.valid(entity) || IsEditorOnly(scene, entity)) continue;
			const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
			if (!hierarchy || hierarchy->Parent == entt::null || !registry.valid(hierarchy->Parent)) roots.push_back(entity);
		}
		return roots;
	}

	// Only the editing target changes. The project scene stays loaded for instance refreshes and Game View.
	struct EditorContext::PrefabEdit {
		std::shared_ptr<Scene> Source;
		std::string Path, Name;
		FileStamp Stamp;
		uint64_t RootId = 0;
		Scene* ProjectScene = nullptr;
		UndoStack SceneHistory;
		bool SceneDirty = false, View2D = false, KeepLocal = false;
		ViewTexture Camera2D, Camera3D;
		std::vector<uint64_t> Selection;
		uint64_t Primary = 0;
	};

	std::weak_ptr<Scene> EditorContext::PrefabSource() const {
		return m_Prefab ? m_Prefab->Source : std::weak_ptr<Scene>{};
	}

	bool EditorContext::MultipleScenes() const {
		if (m_Playing && m_Play) return m_Play->Live.size() > 1;
		return !m_Others.empty() && !m_Prefab;
	}

	std::vector<Scene*> EditorContext::ProjectScenes() const {
		std::vector<Scene*> scenes;
		for (size_t i = 0; i < SceneManager::GetLoadedSceneCount(); ++i) {
			auto* scene = SceneManager::GetLoadedSceneAt(i);
			if (scene && scene != m_UIScene && (m_Playing || scene == GetProjectScene() || m_Others.contains(scene->GetName())))
				scenes.push_back(scene);
		}
		return scenes;
	}

	bool EditorContext::IsEditorOnly(const Scene& scene, EntityHandle handle) const {
		if (&scene == m_EditedScene) return IsEditorOnly(handle);
		// Prefab refresh can reuse a previously allocated editor camera handle.
		if (!scene.IsValid(handle) || scene.GetEntityOrigin(handle) != EntityOrigin::Runtime) return false;
		if (m_Prefab && &scene == m_Prefab->ProjectScene) return handle == m_Prefab->Camera2D.Camera || handle == m_Prefab->Camera3D.Camera;
		const auto it = m_Others.find(scene.GetName());
		return it != m_Others.end() && (it->second.Camera2D.Camera == handle || it->second.Camera3D.Camera == handle);
	}

	UndoStack& EditorContext::SceneHistory(Scene& scene) {
		if (&scene == m_EditedScene) return m_History;
		if (m_Prefab && &scene == m_Prefab->ProjectScene) return m_Prefab->SceneHistory;
		return m_Others.at(scene.GetName()).History;
	}

	void EditorContext::BridgeChanged(Scene& scene) {
		if (&scene == m_EditedScene) {
			m_Dirty = true;
			EnsureViewCameras();
			UseAssetHistory(false);
		} else if (m_Prefab && &scene == m_Prefab->ProjectScene) m_Prefab->SceneDirty = true;
		else m_Others.at(scene.GetName()).Dirty = true;
		++m_SceneRevision;
		++m_HistoryRevision;
	}

	// Persistent references and linked history must resolve to one entity across the open scenes.
	static bool ValidateSceneIds(const std::vector<Scene*>& scenes, std::string* error) {
		std::unordered_set<uint64_t> sceneIds, entityIds;
		for (auto* scene : scenes) {
			if (!sceneIds.insert(uint64_t(scene->GetSceneId())).second) {
				if (error) *error = "Duplicate scene ID in " + scene->GetName();
				return false;
			}
			for (auto entity : scene->GetRegistry().view<UUIDComponent>()) {
				const auto id = scene->GetEntityPersistentID(entity);
				if (!id || !entityIds.insert(id).second) {
					if (error) *error = "Missing or duplicate persistent entity ID " + std::to_string(id) + " in " + scene->GetName();
					return false;
				}
			}
		}
		return true;
	}

	struct EditorContext::SceneOpen {
		uint64_t Id = 0;
		std::string Path;
		FileStamp Stamp;
		bool Reload = false, Inactive = false;
		uint64_t Primary = 0;
		std::vector<uint64_t> Selection;
		std::optional<SceneLoadResult> Result;
		// The engine can retire old instances just before the UI thread detaches their cameras.
		std::vector<std::shared_ptr<Scene>> Previous;
	};

	uint64_t EditorContext::SceneOpenId() const { return m_Opening ? m_Opening->Id : 0; }

	void EditorContext::RequestSceneLoad(std::string name, bool additive) {
		if (!m_PendingScene.empty() || m_Playing || m_Prefab) return;
		m_PendingScene = std::move(name);
		m_OpenAdditive = additive;
	}

	bool EditorContext::PumpSceneOpen() {
		if (m_PendingScene.empty()) return false;
		const std::string name = m_PendingScene;
		auto failed = [&](std::string reason) {
			if (m_Opening && m_Opening->Reload && m_Opening->Stamp.Exists)
				m_RejectedFiles[m_Opening->Path] = m_Opening->Stamp;
			m_SceneOpenError = "Cannot open " + name + ". " + reason;
			m_PendingScene.clear();
			m_Opening.reset();
			return false;
		};
		if (!m_Opening) {
			auto* project = ProjectManager::GetCurrentProject();
			if (!project || m_Playing || m_Prefab || name == k_UISceneName || !ProjectInternal::IsValidSceneName(name))
				return failed("Choose a project scene in Edit mode.");
			if (m_OpenAdditive && SceneManager::IsSceneLoaded(name)) return failed("Already loaded.");
			SettlePreview();
			auto open = m_Opening = std::make_shared<SceneOpen>();
			open->Inactive = m_Others.contains(name);
			open->Reload = open->Inactive || name == m_Paths.SceneName;
			if (open->Reload && !open->Inactive) open->Selection = SelectionIds(open->Primary);
			open->Path = open->Inactive ? m_Others.at(name).Path : open->Reload ? m_Paths.ScenePath : project->GetSceneFilePath(name);
			open->Stamp = FileStamp::Read(open->Path);
			if (!open->Stamp.Exists) return failed("Scene file not found.");
			for (auto* scene : ProjectScenes())
				if (auto owner = SceneManager::GetLoadedScene(scene->GetName()).lock()) open->Previous.push_back(owner);
			if (!SceneManager::HasSceneDefinition(name))
				SceneManager::RegisterScene(name).OnLoadFromFile(open->Path).WithoutDefaultCamera2D();
			const std::weak_ptr<SceneOpen> weak = open;
			open->Id = SceneManager::LoadSceneAsyncChecked(name, m_OpenAdditive,
				[weak, name, additive = m_OpenAdditive](Scene& scene) {
					const auto request = weak.lock();
					if (!request || FileStamp::Read(request->Path) != request->Stamp)
						throw std::runtime_error("File changed during loading.");
					if (scene.GetName() != name) throw std::runtime_error("Scene name differs from the filename.");
					std::vector<Scene*> scenes{ &scene };
					if (request->Reload || additive) for (const auto& other : request->Previous)
						if (other->GetName() != name) scenes.push_back(other.get());
					std::string error;
					if (!ValidateSceneIds(scenes, &error)) throw std::runtime_error(error);
				},
				[weak](uint64_t, const SceneLoadResult& result) {
					if (auto request = weak.lock()) request->Result = result;
				});
			if (!open->Id) return failed("The scene loader is unavailable.");
			FNK_CORE_INFO_TAG("UIEditor", "Loading scene '{}' asynchronously", name);
			return false;
		}

		auto open = m_Opening;
		if (!open->Result) return false;
		if (open->Result->Status == SceneLoadStatus::Cancelled) {
			if (open->Reload) m_RejectedFiles[open->Path] = open->Stamp;
			FNK_CORE_INFO_TAG("UIEditor", "Cancelled loading '{}'", name);
			m_Opening.reset();
			m_PendingScene.clear();
			return false;
		}
		auto scene = open->Result->LoadedScene.lock();
		if (!*open->Result || !scene) return failed(open->Result->Message);
		m_RejectedFiles.erase(open->Path);
		if (m_OpenAdditive || open->Inactive) {
			auto& state = m_Others[name];
			if (open->Inactive) {
				if (m_GameView.Owner && m_GameView.Owner == state.Owner.lock().get()) {
					CameraTextures::Release(*m_GameView.Owner, m_GameView.Camera, m_GameView.Is3D);
					m_GameView = {};
				}
				ReleaseOther(state);
				state.Camera2D = state.Camera3D = {};
				state.History = UndoStack();
				state.Dirty = state.KeepLocal = false;
				state.RecoveryFile.clear();
				state.RecoverySession = 0;
			}
			state.Path = open->Path;
			state.Stamp = open->Stamp;
			state.Owner = scene;
			++m_SceneRevision;
			++m_HistoryRevision;
		} else {
			auto paths = m_Paths;
			paths.SceneName = name;
			paths.ScenePath = open->Path;
			ReleaseScene(open->Reload);
			Initialize(*scene, *m_UIScene, paths);
			m_SceneStamp = open->Stamp;
			if (!open->Selection.empty()) SelectByIds(open->Selection, open->Primary);
		}
		SceneManager::MoveLoadedScene(k_UISceneName, SceneManager::GetLoadedSceneCount() - 1);
		SceneManager::SetActiveScene(*m_EditedScene);
		FNK_CORE_INFO_TAG("UIEditor", "{} scene '{}'", m_OpenAdditive ? "Added" : open->Reload ? "Reloaded" : "Opened", name);
		m_PendingScene.clear();
		m_Opening.reset();
		return true;
	}

	bool EditorContext::AddScene(const std::string& name, std::string& error) {
		const auto* project = ProjectManager::GetCurrentProject();
		if (!project || m_Playing || m_Prefab || name == k_UISceneName || !ProjectInternal::IsValidSceneName(name)) {
			error = "Choose a project scene in Edit mode.";
			return false;
		}
		if (SceneManager::IsSceneLoaded(name)) { error = name + " is already loaded."; return false; }
		const auto path = project->GetSceneFilePath(name);
		Json::Value root;
		if (path.empty() || !SceneSerializer::PrepareFile(path, root, &error) || !root.FindMember("name")
			|| root.FindMember("name")->AsStringOr() != name) {
			if (error.empty()) error = "Invalid scene file for " + name;
			return false;
		}
		if (!SceneManager::HasSceneDefinition(name)) SceneManager::RegisterScene(name).OnLoadFromFile(path).WithoutDefaultCamera2D();
		const auto result = SceneManager::TryLoadSceneAdditive(name);
		auto scene = SceneManager::GetLoadedScene(name).lock();
		if (!result || !scene) { error = "Cannot add " + name + ". " + result.Message; return false; }
		auto scenes = ProjectScenes();
		scenes.push_back(scene.get());
		if (!ValidateSceneIds(scenes, &error)) {
			SceneManager::UnloadScene(name);
			return false;
		}
		auto& state = m_Others[name];
		state.Owner = scene;
		state.Path = path;
		state.Stamp = FileStamp::Read(path);
		SceneManager::MoveLoadedScene(k_UISceneName, SceneManager::GetLoadedSceneCount() - 1);
		SceneManager::SetActiveScene(*m_EditedScene);
		++m_SceneRevision;
		return true;
	}

	bool EditorContext::ActivateScene(const std::string& name) {
		if (m_Prefab || m_Playing || !m_EditedScene) return false;
		if (name == m_Paths.SceneName) return true;
		auto it = m_Others.find(name);
		if (it == m_Others.end()) return false;
		auto next = it->second.Owner.lock();
		if (!next || !next->IsLoaded() || !SceneManager::SetActiveScene(*next)) return false;
		SettlePreview();
		m_AnimationPreview.Reset();
		OtherScene saved;
		saved.Owner = SceneManager::GetLoadedScene(m_Paths.SceneName);
		saved.Selection = SelectionIds(saved.Primary);
		const auto swapState = [this](OtherScene& state) {
			std::swap(state.Path, m_Paths.ScenePath);
			std::swap(state.Stamp, m_SceneStamp);
			std::swap(state.KeepLocal, m_KeepLocalScene);
			std::swap(state.Dirty, m_Dirty);
			std::swap(state.History, m_History);
			std::swap(state.Camera2D, m_EditorView2D);
			std::swap(state.Camera3D, m_EditorView3D);
			std::swap(state.RecoveryFile, m_RecoveryFile);
			std::swap(state.RecoveryStamp, m_RecoveryStamp);
			std::swap(state.RecoverySession, m_RecoverySession);
		};
		for (auto view : { m_EditorView2D, m_EditorView3D })
			if (view.IsValid() && m_EditedScene->IsValid(view.Camera)) m_EditedScene->GetRegistry().get_or_emplace<DisabledTag>(view.Camera);
		if (m_GameView.IsValid()) CameraTextures::Release(*m_GameView.Owner, m_GameView.Camera, m_GameView.Is3D);
		m_GameView = {};
		swapState(saved);
		m_Others.emplace(m_Paths.SceneName, std::move(saved));
		swapState(it->second);
		m_Dirty |= next->IsDirty();
		m_Paths.SceneName = next->GetName();
		m_EditedScene = next.get();
		m_Selection = entt::null;
		m_SelectedEntities.clear();
		m_SelectedAsset.clear();
		m_SelectedAssetCount = 0;
		m_SceneSelected = false;
		EnsureViewCameras();
		if (!m_EditorView3D.IsValid()) CreateEditorCamera();
		if (m_View2D && !CreateEditorCamera2D()) m_View2D = false;
		ApplyEditorViewMode();
		ResolveAfterRebuild(it->second.Selection, it->second.Primary);
		m_Others.erase(it);
		UseAssetHistory(false);
		++m_SceneRevision;
		++m_HistoryRevision;
		return true;
	}

	void EditorContext::ReleaseOther(OtherScene& state) {
		if (auto scene = state.Owner.lock()) {
			for (auto view : { state.Camera2D, state.Camera3D })
				if (view.IsValid()) CameraTextures::Release(*scene, view.Camera, view.Is3D);
		}
		std::error_code ec;
		if (!state.RecoveryFile.empty() && FileStamp::Read(state.RecoveryFile) == state.RecoveryStamp)
			std::filesystem::remove(Path::FromUtf8(state.RecoveryFile), ec);
	}

	bool EditorContext::RemoveScene(std::string name, std::string& error) {
		if (m_Playing || m_Prefab || m_Others.empty()) { error = "Keep at least one project scene open in Edit mode."; return false; }
		if (name == m_Paths.SceneName && !ActivateScene(m_Others.begin()->first)) { error = "Could not switch scenes."; return false; }
		auto it = m_Others.find(name);
		if (it == m_Others.end()) { error = "Unknown scene " + name; return false; }
		if (m_GameView.Owner && m_GameView.Owner->GetName() == name) {
			CameraTextures::Release(*m_GameView.Owner, m_GameView.Camera, m_GameView.Is3D);
			m_GameView = {};
		}
		SceneManager::UnloadScene(name);
		if (SceneManager::IsSceneLoaded(name)) { error = "Could not unload " + name; return false; }
		ReleaseOther(it->second);
		m_Others.erase(it);
		++m_SceneRevision;
		++m_HistoryRevision;
		return true;
	}

	bool EditorContext::MoveEntities(Scene& from, Scene& to, const std::vector<EntityHandle>& roots, EntityHandle parent, int index) {
		if (m_Playing || m_Prefab || &from == &to || roots.empty() || SceneHistory(from).NeedsRecovery() || SceneHistory(to).NeedsRecovery()) return false;
		SettlePreview();
		std::vector<EntityHandle> moved;
		auto command = SceneTransferCommand::Move(SceneManager::GetLoadedScene(from.GetName()).lock(),
			SceneManager::GetLoadedScene(to.GetName()).lock(), roots, parent, moved, index);
		if (!command) return false;
		SceneHistory(from).PushLinked(SceneHistory(to), std::move(command));
		BridgeChanged(from);
		BridgeChanged(to);
		ActivateScene(to.GetName());
		SetSelection(moved, moved.back());
		return true;
	}

	bool EditorContext::HasUnsavedScenes() const {
		if (m_Prefab ? m_Prefab->SceneDirty : m_Dirty) return true;
		for (const auto& [name, state] : m_Others)
			if (auto scene = state.Owner.lock(); scene && (state.Dirty || scene->IsDirty())) return true;
		return false;
	}

	bool EditorContext::SaveAll(std::string* error, std::vector<std::string>* saved) {
		if (m_Playing) { if (error) *error = "Stop Play mode before saving."; return false; }
		SettlePreview();
		// Check both sides of transfers before writing either scene.
		const bool dirty = m_Prefab ? m_Prefab->SceneDirty : m_Dirty;
		const auto& history = m_Prefab ? m_Prefab->SceneHistory : m_History;
		if (dirty && (history.NeedsRecovery() || FileStamp::Read(m_Paths.ScenePath) != m_SceneStamp)) {
			if (error) *error = "Resolve changes to " + m_Paths.SceneName + " before saving.";
			return false;
		}
		for (const auto& [name, state] : m_Others) {
			auto scene = state.Owner.lock();
			if (scene && !state.Dirty && !scene->IsDirty()) continue;
			if (!scene || state.History.NeedsRecovery() || FileStamp::Read(state.Path) != state.Stamp) {
				if (error) *error = "Activate " + name + " and resolve its changes before saving.";
				return false;
			}
		}
		for (auto& [name, state] : m_Others) {
			auto scene = state.Owner.lock();
			if (!scene || !(state.Dirty || scene->IsDirty())) continue;
			if (!SceneSerializer::SaveToFile(*scene, state.Path, false)) {
				if (error) *error = "Could not save " + name + ". Activate it to check for conflicts.";
				return false;
			}
			state.Stamp = FileStamp::Read(state.Path);
			state.Dirty = state.KeepLocal = false;
			std::error_code ec;
			if (!state.RecoveryFile.empty() && FileStamp::Read(state.RecoveryFile) == state.RecoveryStamp)
				std::filesystem::remove(Path::FromUtf8(state.RecoveryFile), ec);
			state.RecoveryFile.clear();
			if (saved) saved->push_back(name);
		}
		std::string reason;
		if (dirty && !SaveCurrent(reason)) { if (error) *error = reason; return false; }
		if (dirty && saved) saved->push_back(m_Paths.SceneName);
		NotifySceneChanged();
		return true;
	}

	bool EditorContext::PrepareAssetConversion(std::string& error) {
		auto current = [](const std::string& path, FileStamp stamp) {
			return FileStamp::Read(path) == stamp && !KnownFileStamps::HasChangedOnDisk(path);
		};
		if (!current(m_Paths.ScenePath, m_SceneStamp) || (m_Prefab && !current(m_Prefab->Path, m_Prefab->Stamp))
			|| std::any_of(m_Others.begin(), m_Others.end(), [&](const auto& pair) { return !current(pair.second.Path, pair.second.Stamp); })) {
			error = "Resolve external changes to open scenes and prefabs before converting assets.";
			return false;
		}
		if (m_Prefab && (m_Dirty || m_EditedScene->IsDirty()) && !SaveScene(&error)) return false;
		return SaveAll(&error);
	}

	void EditorContext::FinishAssetConversion() {
		// ConvertFileFormat records its own writes but leaves outstanding external changes visible.
		auto refresh = [](const std::string& path, FileStamp& stamp) {
			auto after = FileStamp::Read(path);
			if (after.Exists && !KnownFileStamps::HasChangedOnDisk(path)) stamp = after;
		};
		refresh(m_Paths.ScenePath, m_SceneStamp);
		if (m_Prefab) refresh(m_Prefab->Path, m_Prefab->Stamp);
		for (auto& [name, other] : m_Others) refresh(other.Path, other.Stamp);
		NotifySceneChanged();
	}

	bool EditorContext::CanMoveScene(const std::string& from, const std::string& to) const {
		if (m_Playing) return false;
		const auto oldName = Path::ToUtf8(Path::FromUtf8(from).stem());
		const auto newName = Path::ToUtf8(Path::FromUtf8(to).stem());
		if (!ProjectInternal::IsValidSceneName(newName) || newName == k_UISceneName) return false;
		if (oldName == m_Paths.SceneName && FileStamp::Read(from) != m_SceneStamp) return false;
		auto it = m_Others.find(oldName);
		if (it != m_Others.end() && FileStamp::Read(from) != it->second.Stamp) return false;
		return SceneManager::RetargetSceneFile(oldName, newName, to, true);
	}

	void EditorContext::AssetMoved(const std::string& from, const std::string& to) {
		const auto source = Path::FromUtf8(from), target = Path::FromUtf8(to);
		if (source.extension() == ".scene") {
			const auto oldName = Path::ToUtf8(source.stem()), newName = Path::ToUtf8(target.stem());
			if (!SceneManager::RetargetSceneFile(oldName, newName, to))
				throw std::runtime_error("Could not update the definition for " + oldName);
			KnownFileStamps::Forget(from);
			KnownFileStamps::Record(to);
			auto movePose = [&](const std::string& path) {
				auto pose = m_ViewPoses.extract(path);
				if (pose) m_ViewPoses.insert_or_assign(to, std::move(pose.mapped()));
			};
			if (oldName == m_Paths.SceneName) {
				movePose(m_Paths.ScenePath);
				m_Paths.ScenePath = to;
				m_Paths.SceneName = newName;
				m_SceneStamp = FileStamp::Read(to);
				SceneHistory(*GetProjectScene()).BindScene(SceneManager::GetLoadedScene(newName).lock());
				ClearRecovery();
			} else if (auto node = m_Others.extract(oldName); node) {
				auto& state = node.mapped();
				movePose(state.Path);
				state.Path = to;
				state.Stamp = FileStamp::Read(to);
				state.History.BindScene(state.Owner.lock());
				std::error_code ec;
				if (!state.RecoveryFile.empty() && FileStamp::Read(state.RecoveryFile) == state.RecoveryStamp)
					std::filesystem::remove(Path::FromUtf8(state.RecoveryFile), ec);
				state.RecoveryFile.clear();
				node.key() = newName;
				m_Others.insert(std::move(node));
			} else movePose(from);
			++m_SceneRevision;
			++m_HistoryRevision;
		}
		auto update = [&](std::string& path) {
			if (path.empty()) return;
			const auto relative = Path::FromUtf8(path).lexically_relative(source);
			if (relative.empty() || *relative.begin() == "..") return;
			path = Path::ToUtf8(relative == "." ? target : target / relative);
		};
		update(m_SelectedAsset);
		if (m_Prefab) {
			const auto previous = m_Prefab->Path;
			update(m_Prefab->Path);
			if (previous != m_Prefab->Path) {
				auto pose = m_ViewPoses.extract(previous);
				if (pose) m_ViewPoses.insert_or_assign(m_Prefab->Path, std::move(pose.mapped()));
				m_Prefab->Name = Path::ToUtf8(Path::FromUtf8(m_Prefab->Path).stem());
				++m_SceneRevision;
			}
		}
	}

	Scene* EditorContext::GetProjectScene() const { return m_Prefab ? m_Prefab->ProjectScene : m_EditedScene; }
	const std::string& EditorContext::EditPath() const { return m_Prefab ? m_Prefab->Path : m_Paths.ScenePath; }
	const std::string& EditorContext::EditName() const { return m_Prefab ? m_Prefab->Name : m_Paths.SceneName; }

	EntityHandle EditorContext::PrefabRoot() const {
		EntityHandle root = entt::null;
		if (m_Prefab) m_EditedScene->TryResolveEntityRef(m_Prefab->RootId, root);
		return root;
	}

	bool EditorContext::OpenPrefab(const std::string& path, std::string& error) {
		if (!m_EditedScene || m_Playing) { error = "Stop Play mode before editing a prefab."; return false; }
		auto edit = std::make_shared<PrefabEdit>();
		edit->Path = path;
		edit->Name = Path::ToUtf8(Path::FromUtf8(path).stem());
		edit->Stamp = FileStamp::Read(path);
		std::unique_ptr<Scene> source;
		const auto root = LoadPrefabSourceIntoDetachedScene(path, "##UIEditorPrefabMode", "UIEditor", source);
		edit->Source = std::move(source);
		if (root != entt::null && edit->Source) edit->RootId = edit->Source->GetEntityPersistentID(root);
		if (!edit->RootId) {
			error = "Could not load prefab " + path;
			return false;
		}

		SettlePreview();
		ClosePrefab();
		m_AnimationPreview.Reset();
		edit->ProjectScene = m_EditedScene;
		edit->Selection = SelectionIds(edit->Primary);
		edit->SceneHistory = std::move(m_History);
		edit->SceneDirty = m_Dirty;
		edit->View2D = m_View2D;
		edit->Camera2D = std::exchange(m_EditorView2D, {});
		edit->Camera3D = std::exchange(m_EditorView3D, {});
		for (const auto& view : { edit->Camera2D, edit->Camera3D })
			if (view.IsValid()) m_EditedScene->GetRegistry().get_or_emplace<DisabledTag>(view.Camera);

		m_Prefab = std::move(edit);
		m_EditedScene = m_Prefab->Source.get();
		m_History = UndoStack();
		m_Dirty = false;
		TransformHierarchySystem::Propagate(*m_EditedScene);
		Transform3DHierarchySystem::Propagate(*m_EditedScene);
		const auto& registry = m_EditedScene->GetRegistry();
		if (CanSwitchEditorView()) {
			if (registry.all_of<Transform3DComponent>(root)) m_View2D = false;
			else if (registry.any_of<Transform2DComponent, RectTransform2DComponent>(root)) m_View2D = true;
		}
		CreateEditorCamera();
		if (m_View2D && !CreateEditorCamera2D()) m_View2D = false;
		ApplyEditorViewMode();
		Select(root);
		++m_SelectionRevision;
		++m_SceneRevision;
		++m_HistoryRevision;
		return true;
	}

	void EditorContext::ClosePrefab() {
		if (!m_Prefab) return;
		SettlePreview();
		m_AnimationPreview.Reset();
		for (const auto& view : { m_EditorView2D, m_EditorView3D })
			if (view.IsValid()) CameraTextures::Release(*m_EditedScene, view.Camera, view.Is3D);
		Select(entt::null);
		auto edit = std::move(m_Prefab);
		m_EditedScene = edit->ProjectScene;
		m_History = std::move(edit->SceneHistory);
		m_Dirty = edit->SceneDirty;
		m_View2D = edit->View2D;
		m_EditorView2D = edit->Camera2D;
		m_EditorView3D = edit->Camera3D;
		EnsureViewCameras();
		ApplyEditorViewMode();
		ResolveAfterRebuild(edit->Selection, edit->Primary);
		++m_SceneRevision;
		++m_HistoryRevision;
	}

	std::optional<EditorContext::DiskChange> EditorContext::NextSceneChange() const {
		if (m_Prefab) return {};
		auto changed = [&](const std::string& name, const std::string& path, FileStamp before, bool dirty) -> std::optional<DiskChange> {
			const auto stamp = FileStamp::Read(path);
			if (path.empty() || stamp == before) return {};
			const auto rejected = m_RejectedFiles.find(path);
			if (rejected != m_RejectedFiles.end() && rejected->second == stamp) return {};
			return DiskChange{ name, path, stamp, dirty };
		};
		if (auto current = changed(m_Paths.SceneName, m_Paths.ScenePath, m_SceneStamp, m_Dirty || m_EditedScene->IsDirty())) return current;
		for (const auto& [name, state] : m_Others)
			if (auto owner = state.Owner.lock())
				if (auto next = changed(name, state.Path, state.Stamp, state.Dirty || owner->IsDirty())) return next;
		return {};
	}

	bool EditorContext::IsCurrentChange(const DiskChange& change) const {
		if (m_Playing || m_Prefab || FileStamp::Read(change.Path) != change.Stamp) return false;
		if (change.Name == m_Paths.SceneName) return m_Paths.ScenePath == change.Path && m_SceneStamp != change.Stamp;
		auto it = m_Others.find(change.Name);
		return it != m_Others.end() && it->second.Path == change.Path && it->second.Stamp != change.Stamp;
	}

	void EditorContext::KeepSceneLocal(const DiskChange& change) {
		if (!IsCurrentChange(change)) return;
		if (change.Name == m_Paths.SceneName) KeepLocal(change.Stamp);
		else {
			auto& state = m_Others.at(change.Name);
			state.Stamp = change.Stamp;
			state.KeepLocal = state.Dirty = true;
			if (auto scene = state.Owner.lock()) scene->MarkDirty();
			++m_SceneRevision;
		}
	}

	bool EditorContext::ChangedOnDisk() const {
		return !EditPath().empty() && FileStamp::Read(EditPath()) != (m_Prefab ? m_Prefab->Stamp : m_SceneStamp);
	}

	void EditorContext::KeepLocal(FileStamp stamp) {
		(m_Prefab ? m_Prefab->Stamp : m_SceneStamp) = stamp;
		(m_Prefab ? m_Prefab->KeepLocal : m_KeepLocalScene) = true;
		MarkSceneChanged();
	}

	bool EditorContext::AutoSavePaused() const {
		if (m_Prefab) return m_Prefab->KeepLocal;
		if (m_KeepLocalScene) return true;
		for (const auto& [name, state] : m_Others) if (state.KeepLocal) return true;
		return false;
	}

	void EditorContext::RefreshExternalPrefabs() {
		// Overrides are relative to the version the instances were created from, even across several disk writes.
		for (auto& change : SceneSerializer::TakeExternallyChangedPrefabs())
			m_PendingPrefabs.try_emplace(change.Path, PendingPrefab{ std::move(change.PreviousRoot) });
		for (auto it = m_PendingPrefabs.begin(); it != m_PendingPrefabs.end();) {
			const auto& path = it->first;
			auto& pending = it->second;
			const auto stamp = FileStamp::Read(path);
			if (!stamp.Exists || !pending.Baseline) { it = m_PendingPrefabs.erase(it); continue; }
			if (pending.FailedStamp == stamp) { ++it; continue; }

			SettlePreview();
			uint64_t primary = 0;
			const auto selection = SelectionIds(primary);
			size_t count = 0;
			const bool refreshed = RefreshPrefabInstancesFromDisk(path, *pending.Baseline, "PrefabSync", &count);
			if (!refreshed || count) {
				PrefabInstancesRefreshed(count);
				if (!m_Prefab) ResolveAfterRebuild(selection, primary);
			}
			if (!refreshed) {
				pending.FailedStamp = stamp;
				++it;
				continue;
			}
			if (count) FNK_CORE_INFO_TAG("PrefabSync", "Refreshed {} instance(s) of '{}' after an external change", count, path);
			it = m_PendingPrefabs.erase(it);
		}
	}

	void EditorContext::PrefabInstancesRefreshed(size_t count) {
		if (count) {
			if (m_Prefab) m_Prefab->SceneDirty = true;
			else m_Dirty = true;
		}
		// Rollback can rebuild the registry too, even when no changes were published.
		EnsureViewCameras();
		NotifySceneChanged();
	}

	bool EditorContext::OwnsRecovery(const std::string& path) const {
		return !path.empty() && path == m_RecoveryFile && FileStamp::Read(path) == m_RecoveryStamp;
	}

	void EditorContext::ClearRecovery() {
		m_RecoveryClock = 0;
		m_RecoverySession = 0;
		std::error_code ec;
		if (OwnsRecovery(m_RecoveryFile)) std::filesystem::remove(Path::FromUtf8(m_RecoveryFile), ec);
		m_RecoveryFile.clear();
	}

	SceneRecovery::SnapshotResult EditorContext::SnapshotRecovery(bool crashing) {
		constexpr auto store = SceneRecovery::Store::UIEditor;
		Scene* scene = GetProjectScene();
		const bool dirty = m_Prefab ? m_Prefab->SceneDirty : m_Dirty;
		const bool writable = scene && ProjectInternal::IsValidSceneName(scene->GetName());
		if (!m_RecoverySession || !OwnsRecovery(m_RecoveryFile)) m_RecoverySession = uint64_t(UUID());
		if (crashing) {
			// Shutdown releases the scene even if the last write fails.
			m_RecoveryFile.clear();
			m_AnimationPreview.EndFrame();
		}
		auto result = SceneRecovery::SnapshotDirtyScenes(store,
			writable && dirty && !m_Playing && !NeedsHistoryRecovery() ? scene : nullptr, m_RecoverySession);
		if (!crashing && !result.Saved.empty()) {
			m_RecoveryFile = Path::ToUtf8(result.EditedCopy);
			m_RecoveryStamp = FileStamp::Read(m_RecoveryFile);
		}
		for (auto& [name, state] : m_Others) {
			auto other = state.Owner.lock();
			if (crashing) state.RecoveryFile.clear();
			if (!other || m_Playing || !(state.Dirty || other->IsDirty()) || state.History.NeedsRecovery()) continue;
			if (!state.RecoverySession) state.RecoverySession = uint64_t(UUID());
			const auto snapshot = SceneRecovery::SnapshotDirtyScenes(store, other.get(), state.RecoverySession);
			if (!snapshot.Saved.empty()) {
				if (!crashing) {
					state.RecoveryFile = Path::ToUtf8(snapshot.EditedCopy);
					state.RecoveryStamp = FileStamp::Read(state.RecoveryFile);
				}
				result.Saved.push_back(name);
				std::erase(result.OlderCopies, name);
			} else if (snapshot.HasFailures()) {
				result.Failed.push_back(name);
				result.Error = snapshot.Error;
			}
		}
		return result;
	}

	bool EditorContext::SaveForBuild(std::string& error) {
		if (m_Prefab && m_Dirty && !SaveScene(&error)) return false;
		return SaveAll(&error);
	}

	bool EditorContext::SaveCurrent(std::string& error) {
		if (!m_Prefab) return SaveScene(&error);
		if (!m_Prefab->SceneDirty) return true;
		if (FileStamp::Read(m_Paths.ScenePath) != m_SceneStamp) {
			error = "Scene changed on disk. Return to the scene and resolve the conflict before building.";
			return false;
		}
		if (!SceneSerializer::SaveToFile(*m_Prefab->ProjectScene, m_Paths.ScenePath, false)) {
			error = "Could not save " + m_Paths.ScenePath;
			return false;
		}
		ClearRecovery();
		m_SceneStamp = FileStamp::Read(m_Paths.ScenePath);
		m_Prefab->SceneDirty = false;
		m_Prefab->ProjectScene->ClearDirty();
		return true;
	}

	bool EditorContext::SaveScene(std::string* error) {
		if (NeedsHistoryRecovery()) { if (error) *error = "Recover or reload the scene first."; return false; }
		if (m_Prefab) {
			SettlePreview();
			const auto root = PrefabRoot();
			if (root == entt::null || EditableRoots() != std::vector<EntityHandle>{ root }) {
				if (error) *error = "All prefab entities must belong to the original root.";
				return false;
			}
			if (ChangedOnDisk()) {
				if (error) *error = "Prefab changed on disk. Resolve the conflict before saving.";
				return false;
			}
			size_t refreshed = 0;
			const bool saved = SavePrefabSourceTransactionally(*m_EditedScene, root, EditPath(), "UIEditor", &refreshed);
			PrefabInstancesRefreshed(refreshed);
			if (!saved) {
				if (error) *error = "Could not publish prefab " + EditName() + ". Check the Log.";
				return false;
			}
			m_Prefab->Stamp = FileStamp::Read(EditPath());
			m_Prefab->KeepLocal = false;
			m_EditedScene->ClearDirty();
			m_Dirty = false;
			++m_SceneRevision;
			return true;
		}
		if (!m_EditedScene || m_Paths.ScenePath.empty()) { if (error) *error = "No scene file"; return false; }
		if (m_Playing) { if (error) *error = "Stop Play mode before saving"; return false; }
		if (ChangedOnDisk()) {
			if (error) *error = "Scene changed on disk. Resolve the conflict before saving.";
			return false;
		}
		SettlePreview();
		const bool saved = SceneSerializer::SaveToFile(*m_EditedScene, m_Paths.ScenePath, false);
		if (!saved) { if (error) *error = "The scene could not be written to " + m_Paths.ScenePath; return false; }
		ClearRecovery();
		m_SceneStamp = FileStamp::Read(m_Paths.ScenePath);
		m_KeepLocalScene = false;
		m_Dirty = false;
		m_EditedScene->ClearDirty();
		++m_SceneRevision;
		return true;
	}

	bool EditorContext::SaveSceneAs(const std::string& path, std::string* error) {
		if (NeedsHistoryRecovery()) { if (error) *error = "Recover or reload the scene first."; return false; }
		if (m_Prefab) { if (error) *error = "Return to the scene before using Save As."; return false; }
		if (!m_EditedScene) { if (error) *error = "No scene"; return false; }
		if (m_Playing) { if (error) *error = "Stop Play mode before saving"; return false; }
		SettlePreview();
		const std::filesystem::path file = Path::FromUtf8(path);
		const std::string name = Path::ToUtf8(file.stem());
		if (name.empty() || !ProjectInternal::IsValidSceneName(name)) { if (error) *error = "'" + name + "' is not a valid scene name"; return false; }
		Json::Value root = SceneSerializer::SerializeScene(*m_EditedScene);
		// The copy is a scene of its own: its name follows the file, and it gets a new scene ID.
		if (Json::Value* member = root.FindMember("name")) *member = Json::Value(name);
		if (Json::Value* member = root.FindMember("sceneId")) *member = Json::Value(std::to_string(uint64_t(UUID())));
		std::error_code code;
		std::filesystem::create_directories(file.parent_path(), code);
		const std::filesystem::path temp = file.string() + ".tmp";
		{
			std::ofstream out(temp, std::ios::binary | std::ios::trunc);
			out << Json::Stringify(root, true) << '\n';
			if (!out) { if (error) *error = "Could not write " + path; return false; }
		}
		std::filesystem::rename(temp, file, code);
		if (code) { if (error) *error = code.message(); return false; }
		return true;
	}

	void EditorContext::MarkSceneChanged() {
		++m_SceneRevision;
		if (m_Playing) return;
		m_Dirty = true;
		if (m_EditedScene) m_EditedScene->MarkDirty();
	}

	void EditorContext::Record(std::unique_ptr<EditCommand> command, bool sceneEdit) {
		if (!command) return;
		m_UseAssetHistory = false;
		m_History.Push(std::move(command));
		++m_HistoryRevision;
		if (sceneEdit) MarkSceneChanged();
		else NotifySceneChanged();
	}

	bool EditorContext::RecordStructure(std::string label, const std::vector<EntityHandle>& rootsBefore,
		const std::function<std::vector<EntityHandle>()>& edit) {
		if (!m_EditedScene) return false;
		SettlePreview();
		std::vector<EntityHandle> before;
		for (const EntityHandle e : rootsBefore)
			if (e != entt::null && m_EditedScene->IsValid(e) && !IsEditorOnly(e) && std::find(before.begin(), before.end(), e) == before.end()) before.push_back(e);
		std::unique_ptr<StructureEditRecorder> recorder;
		try { recorder = std::make_unique<StructureEditRecorder>(*m_EditedScene, before, label); }
		catch (const std::exception& e) {
			FNK_CORE_WARN_TAG("UIEditor", "'{}' runs without an undo step: {}", label, e.what());
		}
		const AnimationPathWatch animations(*m_EditedScene, before);
		std::vector<EntityHandle> after = edit();
		std::erase_if(after, [this](EntityHandle e) { return e == entt::null || !m_EditedScene->IsValid(e) || IsEditorOnly(e); });
		for (const std::string& problem : animations.Finish(*m_EditedScene, after)) FNK_CORE_WARN_TAG("Animation", "{}: {}", label, problem);
		// Empty subtree lists can still describe a root reorder. Finish also checks the order.
		if (!recorder) { MarkSceneChanged(); return false; }
		try {
			if (std::unique_ptr<EditCommand> command = recorder->Finish(*m_EditedScene, after)) { Record(std::move(command)); return true; }
		}
		catch (const std::exception& e) {
			MarkSceneChanged();
			FNK_CORE_WARN_TAG("UIEditor", "'{}' could not be recorded for undo: {}", label, e.what());
		}
		return false;
	}

	std::string EditorContext::HistoryLabel(bool redo) const {
		if (m_Playing) return {};
		if (m_UseAssetHistory) return redo ? m_AssetHistory.PeekRedoLabel() : m_AssetHistory.PeekUndoLabel();
		if (!m_EditedScene) return {};
		if (m_History.NeedsRecovery()) return "Recover scene";
		if (!CanStepScene(redo)) return {};
		return redo ? m_History.PeekRedoLabel() : m_History.PeekUndoLabel();
	}

	std::string EditorContext::StepHistory(bool redo) {
		m_HistoryError.clear();
		if (m_Playing) return {};
		++m_HistoryRevision;
		if (m_UseAssetHistory) {
			if (m_AssetHistoryBusy) {
				m_HistoryError = "The last asset change is still being saved for Undo. Try again in a moment.";
				return {};
			}
			try { return redo ? m_AssetHistory.Redo() : m_AssetHistory.Undo(); }
			catch (const std::exception& e) { m_HistoryError = e.what(); return {}; }
		}
		if (!m_EditedScene) return {};
		SettlePreview();
		uint64_t primary = 0;
		const auto selection = SelectionIds(primary);
		if (m_History.NeedsRecovery()) {
			if (!m_History.Recover(*m_EditedScene)) { m_HistoryError = m_History.GetLastError(); return {}; }
			ResolveAfterRebuild(selection, primary);
			MarkSceneChanged();
			m_HistoryError = "Scene recovered. The previous history was cleared.";
			return {};
		}
		const bool sceneEdit = redo ? m_History.PeekRedoChangesScene() : m_History.PeekUndoChangesScene();
		const auto label = redo ? m_History.Redo(*m_EditedScene) : m_History.Undo(*m_EditedScene);
		if (label.empty()) {
			m_HistoryError = m_History.GetLastError();
			// A failed structural step can roll back to the same IDs with different handles.
			if (!m_HistoryError.empty() && !m_History.NeedsRecovery()) {
				ResolveAfterRebuild(selection, primary);
				NotifySceneChanged();
			}
			return {};
		}
		if (sceneEdit) {
			ResolveAfterRebuild(selection, primary);
			MarkSceneChanged();
			if (label == "Move Entities Between Scenes" && primary && !m_Prefab && m_Selection == entt::null) {
				for (auto* other : ProjectScenes()) {
					EntityHandle handle = entt::null;
					if (other != m_EditedScene && other->TryResolveEntityRef(primary, handle) && ActivateScene(other->GetName())) {
						SelectByIds(selection, primary);
						break;
					}
				}
			}
		} else NotifySceneChanged();
		return label;
	}

	bool EditorContext::LaunchStandalone(std::string& error) {
		if (m_Prefab) { error = "Close Prefab Mode before launching."; return false; }
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project || !m_EditedScene) { error = "No project scene is open"; return false; }
		if (m_EditedScene->IsLifecycleSuspended()) { error = "The scene is suspended for recovery"; return false; }

		const auto editor = Path::FromUtf8(Path::ExecutableDir());
#ifdef FNK_PLATFORM_WINDOWS
		constexpr const char* executable = "Funke-Runtime.exe";
#else
		constexpr const char* executable = "Funke-Runtime";
#endif
		std::error_code ec;
		// The player beside the editor comes from the same build; one from another build refuses the scripts compiled here.
		auto runtime = editor / executable;
		if (!std::filesystem::is_regular_file(runtime, ec)) runtime = editor.parent_path() / "Funke-Runtime" / executable;
		if (!std::filesystem::is_regular_file(runtime, ec)) {
			error = "Funke-Runtime was not found. Build the Runtime target first.";
			return false;
		}

		if (!ValidateSceneIds(ProjectScenes(), &error)) return false;

		const std::string previous = project->LastOpenedScene;
		if (!m_Playing) {
			if (!SaveAll(&error)) return false;
			if (!std::filesystem::is_regular_file(Path::FromUtf8(m_Paths.ScenePath), ec)) {
				error = "Scene file is missing: " + m_Paths.ScenePath;
				return false;
			}
			project->LastOpenedScene = m_Paths.SceneName;
		}
		if (!project->Save()) {
			project->LastOpenedScene = previous;
			error = "Could not save project.json";
			return false;
		}

		unsigned long pid = 0;
		if (!Process::LaunchDetachedChecked({ Path::ToUtf8(runtime), "--project=" + project->RootDirectory },
			runtime.parent_path(), pid, error)) {
			if (error.empty()) error = "Failed to start " + Path::ToUtf8(runtime);
			return false;
		}
		FNK_CORE_INFO_TAG("UIEditor", "Launched '{}' for '{}' (PID {})", Path::ToUtf8(runtime), project->Name, pid);
		return true;
	}

	bool EditorContext::StartPlay(std::string* error) {
		if (NeedsHistoryRecovery()) { if (error) *error = "Recover or reload the scene first."; return false; }
		if (m_Prefab) { if (error) *error = "Close Prefab Mode before playing."; return false; }
		if (m_Playing) return true;
		if (!m_EditedScene) { if (error) *error = "No scene"; return false; }
		SettlePreview();
		const auto scenes = ProjectScenes();
		if (!ValidateSceneIds(scenes, error)) return false;
		auto session = std::make_shared<PlaySession>();
		try {
			for (auto* scene : scenes) {
				const auto& name = scene->GetName();
				auto owner = SceneManager::GetLoadedScene(name).lock();
				if (owner.get() != scene || scene->IsPersistent() || scene->IsLifecycleSuspended() || SceneHistory(*scene).NeedsRecovery())
					throw std::runtime_error("Cannot snapshot " + name);
				session->Live.push_back(owner);
				auto& snapshot = session->Scenes.emplace_back();
				snapshot.Name = name;
				snapshot.Dirty = scene->IsDirty() || (scene == m_EditedScene ? m_Dirty : m_Others.at(name).Dirty);
				snapshot.Content = SceneSerializer::SerializeScene(*scene);
				for (auto handle : scene->GetRegistry().view<EditorHiddenTag>())
					snapshot.Hidden.push_back(scene->GetEntityPersistentID(handle));
				for (auto [handle, script] : scene->GetRegistry().view<ScriptComponent>().each())
					if (!script.PendingFieldValues.empty())
						snapshot.Fields.emplace(scene->GetEntityPersistentID(handle), script.PendingFieldValues);
			}
		} catch (const std::exception& e) {
			if (error) *error = std::string("Could not capture the edit scenes. ") + e.what();
			return false;
		}
		if (Preferences::Get().ResetRegisteredStateOnPlay && !ScriptEngine::ResetRegisteredPlayState()) {
			if (error) *error = "Registered game state could not be reset";
			return false;
		}
		session->Selection = SelectionIds(session->Primary);
		session->SceneSelected = m_SceneSelected;
		for (const auto& owner : session->Live) {
			SceneHistory(*owner).BindScene(owner);
			owner->ClearDirty();
		}
		m_Play = std::move(session);
		m_EditHistory = std::move(m_History);
		m_History = UndoStack();
		m_HistoryError.clear();
		GameLocalization::SetPreviewLanguage({});
		m_Playing = true;
		m_Paused = false;
		m_StepFrames = 0;
		ApplicationEditorAccess::SetPlaymodePaused(false);
		Application::SetIsPlaying(true);
		ApplicationEditorAccess::MarkGameStart();
		for (auto* loaded : ProjectScenes()) loaded->StartManagedSceneSystemsForPlayMode();
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
			Time::SetFixedDeltaTime(project->GetFixedDeltaTimeSeconds());
			ProjectManager::ApplyPhysicsDefaults();
		}
#if FUNKE_WITH_PHYSICS2D
		if (PhysicsSystem2D::IsInitialized()) PhysicsSystem2D::WakeAllBodies();
#endif
		for (auto* loaded : ProjectScenes()) {
			auto& registry = loaded->GetRegistry();
#if FUNKE_WITH_AUDIO
			for (auto [entity, audio] : registry.view<AudioSourceComponent>(entt::exclude<DisabledTag>).each()) AudioUpdateSystem::PlayOnAwake(registry, entity, audio);
#endif
			for (auto [entity, particles] : registry.view<ParticleSystem3DComponent>(entt::exclude<DisabledTag>).each()) particles.PlayOnAwakeIfEnabled();
		}
		++m_PlayRevision;
		++m_HistoryRevision;
		return true;
	}

	bool EditorContext::RefreshPlayScenes() {
		if (!m_Playing || !m_Play) return false;
		std::vector<std::shared_ptr<Scene>> live;
		for (auto& weak : SceneManager::GetLoadedScenes())
			if (auto scene = weak.lock(); scene && scene.get() != m_UIScene && scene->IsLoaded())
				live.push_back(std::move(scene));
		auto* active = SceneManager::GetActiveScene();
		if (!active || active == m_UIScene) active = live.empty() ? nullptr : live.front().get();
		if (!active) return false; // Keep the last (now empty) owner alive until Stop or the next load.
		if (active == m_EditedScene && live == m_Play->Live) return false;
		SettlePreview();
		m_AnimationPreview.Reset();
		if (m_GameView.IsValid()) CameraTextures::Release(*m_GameView.Owner, m_GameView.Camera, m_GameView.Is3D);
		m_GameView = {};
		if (active != m_EditedScene) {
			for (auto view : { m_EditorView2D, m_EditorView3D }) {
				if (!view.IsValid()) continue;
				CameraTextures::Release(*view.Owner, view.Camera, view.Is3D);
				if (view.Owner->IsValid(view.Camera) && view.Owner->GetEntityOrigin(view.Camera) == EntityOrigin::Runtime)
					view.Owner->DestroyEntity(view.Camera);
			}
			m_EditorView2D = m_EditorView3D = {};
			m_EditedScene = active;
			Select(entt::null);
			auto it = m_Others.find(active->GetName());
			if (it != m_Others.end() && it->second.Owner.lock().get() == active) {
				m_EditorView2D = std::exchange(it->second.Camera2D, {});
				m_EditorView3D = std::exchange(it->second.Camera3D, {});
			}
			EnsureViewCameras();
			if (!m_EditorView3D.IsValid()) CreateEditorCamera();
			if (m_View2D && !CreateEditorCamera2D()) m_View2D = false;
			ApplyEditorViewMode();
		}
		m_Play->Live = std::move(live);
		SceneManager::MoveLoadedScene(k_UISceneName, SceneManager::GetLoadedSceneCount() - 1);
		AcquireGameCamera();
		++m_SceneRevision;
		return true;
	}

	void EditorContext::StopPlay() {
		if (!m_Playing || !m_Play) return;
		m_HistoryError.clear();
		if (!ScriptEngine::PrepareResourceRelease(true)) {
			m_HistoryError = "Scripts are still busy. Try stopping Play again.";
			return;
		}
		struct ResumeScriptScope {
			~ResumeScriptScope() { ScriptEngine::ResumeResourceScope(true); }
		} resume;
		SettlePreview();
		m_AnimationPreview.Reset();
		std::vector<std::shared_ptr<Scene>> live, staged;
		for (const auto& weak : SceneManager::GetLoadedScenes())
			if (auto scene = weak.lock(); scene && scene.get() != m_UIScene) live.push_back(std::move(scene));
		auto* previous = SceneManager::GetActiveScene();
		Application::SetIsPlaying(false);
		auto abort = [&](std::string reason) {
			for (const auto& replacement : staged)
				SceneManager::ReleaseLoadedSceneInstance(replacement, false, false);
			Application::SetIsPlaying(true);
			for (const auto& scene : live) {
				if (!scene->IsLifecycleSuspended()) continue;
				if (!SceneManager::RollbackLoadedSceneRecovery(scene) || !SceneManager::ActivateSuspendedScene(scene)
					|| !SceneManager::CommitSuspendedSceneActivation(scene)) reason += " Could not resume " + scene->GetName();
			}
			if (previous && previous->IsLoaded()) SceneManager::SetActiveScene(*previous);
			m_HistoryError = std::move(reason);
			FNK_CORE_ERROR_TAG("PlayMode", "{}", m_HistoryError);
		};
		// Edit state the serialized snapshot does not hold.
		auto restoreExtras = [](Scene& scene, const auto& snapshot) {
			for (const auto& [id, fields] : snapshot.Fields) {
				EntityHandle handle;
				if (scene.TryResolveEntityRef(id, handle))
					if (auto* script = scene.GetRegistry().try_get<ScriptComponent>(handle))
						for (const auto& [key, value] : fields) script->PendingFieldValues[key] = value;
			}
			for (auto id : snapshot.Hidden) {
				EntityHandle handle;
				if (scene.TryResolveEntityRef(id, handle)) scene.GetRegistry().get_or_emplace<EditorHiddenTag>(handle);
			}
		};
		// Suspended copies do not run lifecycle code while live instances still own the same IDs.
		std::shared_ptr<Scene> active;
		try {
			std::vector<Scene*> restored;
			for (const auto& snapshot : m_Play->Scenes) {
				auto result = SceneManager::StageSceneSnapshot(snapshot.Name, snapshot.Content);
				auto scene = result.LoadedScene.lock();
				if (!result || !scene) { abort("Cannot restore " + snapshot.Name + ". " + result.Message); return; }
				staged.push_back(scene);
				if (scene->GetName() != snapshot.Name) { abort("Unexpected scene name in Play snapshot."); return; }
				restored.push_back(scene.get());
				if (snapshot.Name == m_Paths.SceneName) active = scene;
				restoreExtras(*scene, snapshot);
			}
			std::string error;
			if (!active || !ValidateSceneIds(restored, &error)) { abort(active ? error : "Missing active edit scene."); return; }
		} catch (const std::exception& e) { abort(e.what()); return; }

		Application::SetIsPlaying(true);
		for (const auto& scene : live)
			if (!SceneManager::SuspendLoadedSceneForRelease(scene)) { abort("Could not suspend " + scene->GetName()); return; }

		// From here on keep the restored content for inspection even if a lifecycle callback fails.
		m_Playing = m_Paused = false;
		m_StepFrames = 0;
		ApplicationEditorAccess::SetPlaymodePaused(false);
		Application::SetIsPlaying(false);
		SceneManager::CancelPendingSceneLoads();
		for (auto view : { m_EditorView2D, m_EditorView3D, m_GameView })
			if (view.IsValid()) CameraTextures::Release(*view.Owner, view.Camera, view.Is3D);
		m_GameView = m_EditorView2D = m_EditorView3D = {};
		for (auto& [name, other] : m_Others) {
			if (auto scene = other.Owner.lock()) {
				for (auto view : { other.Camera2D, other.Camera3D })
					if (view.IsValid()) CameraTextures::Release(*scene, view.Camera, view.Is3D);
			}
			other.Camera2D = other.Camera3D = {};
		}
		for (const auto& scene : live)
			if (!SceneManager::ReleaseLoadedSceneInstance(scene, false, false) && scene->IsLoaded())
				m_HistoryError = "Could not release " + scene->GetName();
		m_EditedScene = active.get();
		m_PausedAudio.clear();
		VideoPlayers::CloseAll();
#if FUNKE_WITH_AUDIO
		AudioStreams::CloseAll();
		AudioManager::StopAllOneShots();
		WorldOrigin::Reset();
		AudioBuses::DestroyAll();
#endif
		try {
			ScriptEngine::OnPlayModeExited();
			Time::SetTimeScale(1.f);
			if (const auto* project = ProjectManager::GetCurrentProject()) {
				Time::SetFixedDeltaTime(project->GetFixedDeltaTimeSeconds());
				ProjectManager::ApplyPhysicsDefaults();
				RenderSettings::Apply(project->Graphics);
			}
		} catch (const std::exception& e) { m_HistoryError = e.what(); }
		SceneManager::MoveLoadedScene(k_UISceneName, SceneManager::GetLoadedSceneCount() - 1);
		for (size_t i = 0; i < staged.size(); ++i) {
			const auto& scene = staged[i];
			if (!m_HistoryError.empty()) break;
			if (!SceneManager::ActivateSuspendedScene(scene, false,
				std::shared_ptr<const Json::Value>(m_Play, &m_Play->Scenes[i].Content))) m_HistoryError = "Could not activate " + scene->GetName();
		}
		if (m_HistoryError.empty() && !SceneManager::SetActiveScene(*active)) m_HistoryError = "Could not restore the active scene.";
		if (!m_HistoryError.empty()) {
			for (auto it = staged.rbegin(); it != staged.rend(); ++it)
				if (!(*it)->IsLifecycleSuspended()) SceneManager::ResuspendSceneForRecovery(*it);
			// The rollback restores the plain snapshot.
			for (size_t i = 0; i < staged.size(); ++i) restoreExtras(*staged[i], m_Play->Scenes[i]);
			SceneManager::SetActiveSuspendedSceneForRecovery(active);
		} else {
			for (const auto& scene : staged)
				if (!SceneManager::CommitSuspendedSceneActivation(scene)) m_HistoryError = "Could not commit " + scene->GetName();
		}
		m_History = std::move(m_EditHistory);
		for (size_t i = 0; i < staged.size(); ++i) {
			const auto& scene = staged[i];
			const auto& snapshot = m_Play->Scenes[i];
			if (scene == active) m_Dirty = snapshot.Dirty;
			else {
				auto& state = m_Others.at(snapshot.Name);
				state.Owner = scene;
				state.Dirty = snapshot.Dirty;
			}
			auto& history = SceneHistory(*scene);
			history.BindScene(scene);
			if (!m_HistoryError.empty()) history.RequireRecovery({}, m_HistoryError + ". Reload the scene before editing.");
			if (snapshot.Dirty) scene->MarkDirty();
			else scene->ClearDirty();
		}
		AcquireGameCamera();
		CreateEditorCamera();
		if (m_View2D && !CreateEditorCamera2D()) m_View2D = false;
		ApplyEditorViewMode();
		Select(entt::null);
		ResolveAfterRebuild(m_Play->Selection, m_Play->Primary);
		if (m_Play->SceneSelected) SelectScene();
		m_Play.reset();
		++m_SceneRevision;
		++m_PlayRevision;
		++m_HistoryRevision;
	}

	void EditorContext::SetPaused(bool paused) {
		if (!m_Playing) return;
#if FUNKE_WITH_AUDIO
		if (paused && !m_Paused) {
			for (auto* scene : ProjectScenes()) {
				for (auto [entity, audio] : scene->GetRegistry().view<AudioSourceComponent>().each()) {
					if (!audio.IsPlaying()) continue;
					audio.Pause();
					m_PausedAudio.emplace_back(SceneManager::GetLoadedScene(scene->GetName()), entity);
				}
			}
		} else if (!paused) {
			for (const auto& [owner, entity] : m_PausedAudio) {
				if (auto scene = owner.lock(); scene && scene->IsValid(entity)) {
					auto* audio = scene->GetRegistry().try_get<AudioSourceComponent>(entity);
					if (audio && audio->IsPaused()) audio->Resume();
				}
			}
			m_PausedAudio.clear();
		}
#endif
		m_Paused = paused;
		m_StepFrames = 0;
		ApplicationEditorAccess::SetPlaymodePaused(paused);
		++m_PlayRevision;
	}

	void EditorContext::Step() {
		if (!m_Playing) return;
		SetPaused(true);
		// Unpaused for exactly one engine frame: the scenes update after the layers, and Tick pauses again next frame.
		ApplicationEditorAccess::SetPlaymodePaused(false);
		m_StepFrames = 1;
		++m_PlayRevision;
	}

	float EditorContext::GameViewAspect() const {
		if (SurfaceWidth > 0 && SurfaceHeight > 0) return float(SurfaceWidth) / SurfaceHeight;
		if (m_GameViewAspect > 0) return m_GameViewAspect;
		const auto* window = Application::GetWindow();
		return window && window->GetHeight() > 0 ? float(window->GetWidth()) / window->GetHeight() : 16.f / 9;
	}

	UI::Document* EditorContext::GetDocument() const {
		return PanelInput::Document ? PanelInput::Document : m_Document;
	}

	float EditorContext::GetUIScale() const {
		return GetDocument() ? UI::GetScale(*GetDocument()) : 1.0f;
	}

	void EditorContext::Tick(float unscaledDelta) {
		++m_Frame;
		// Before BeginFrame temporarily poses animated entities for the viewport.
		if (!m_Playing && HasUnsavedScenes() && (m_RecoveryClock += unscaledDelta) >= 30.f) {
			m_RecoveryClock = 0;
			const auto snapshot = SnapshotRecovery();
			if (snapshot.HasFailures()) FNK_CORE_ERROR_TAG("SceneRecovery", "{}", snapshot.Error);
		}
		if (m_StepFrames > 0 && --m_StepFrames == 0) ApplicationEditorAccess::SetPlaymodePaused(true);
		if (m_EditedScene) {
			// Creation, deletion, disabling and Play-mode scripts can all change the main camera.
			if (!m_Playing || m_EditedScene->IsLoaded()) EnsureViewCameras();
			const size_t before = m_SelectedEntities.size();
			std::erase_if(m_SelectedEntities, [this](EntityHandle e) { return !m_EditedScene->IsValid(e); });
			if (m_SelectedEntities.size() != before) ++m_SelectionRevision;
		}
		if (m_Selection != entt::null && (!m_EditedScene || !m_EditedScene->IsValid(m_Selection))) {
			m_Selection = m_SelectedEntities.empty() ? entt::null : m_SelectedEntities.back();
			++m_SelectionRevision;
		}
		m_FpsTime += unscaledDelta;
		++m_FpsFrames;
		if (m_FpsTime >= .5f) {
			m_Fps = float(m_FpsFrames) / m_FpsTime;
			m_FrameMs = 1000.0f * m_FpsTime / float(m_FpsFrames);
			m_FpsTime = 0;
			m_FpsFrames = 0;
		}
	}
}
