#include "EditorContext.hpp"
#include "Preferences.hpp"
#include "Gui/PrefabInspector.hpp"
#include "Serialization/FileStamp.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Editor/Viewport3D.hpp"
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
#include "Audio/AudioStreams.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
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
		m_PlaySnapshot.reset();
		m_Dirty = m_Playing = m_Paused = false;
		m_SelectedEntities.clear();
		++m_SceneRevision;
		++m_HistoryRevision;
		return true;
	}

	void EditorContext::Shutdown() {
		ReleaseScene();
		if (m_Document) UI::Unmount(*m_Document);
		m_Document = nullptr;
		m_UIScene = nullptr;
	}

	void EditorContext::ReleaseScene() {
		ClosePrefab();
		m_AnimationPreview.EndFrame();
		m_AnimationPreview.Reset();
		// Stop restores the edit-time camera and can acquire a different preview.
		if (m_Playing) StopPlay();
		if (m_EditedScene) {
			if (m_GameView.IsValid()) CameraTextures::Release(*m_EditedScene, m_GameView.Camera, m_GameView.Is3D);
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
		EntityHandle camera = EngineModules::IsActive(EngineModule::ThreeD) ? Camera3DComponent::FindMain(*scene) : entt::null;
		const bool is3D = camera != entt::null;
		if (!is3D && EngineModules::IsActive(EngineModule::TwoD)) camera = scene->GetMainCameraEntity();
		if (!m_Prefab && IsEditorOnly(camera)) camera = entt::null;
		if (camera == m_GameView.Camera && is3D == m_GameView.Is3D && m_GameView.IsValid()) return true;
		const int width = m_GameView.Width, height = m_GameView.Height;
		if (m_GameView.IsValid())
			CameraTextures::Release(*scene, m_GameView.Camera, m_GameView.Is3D);
		m_GameView = {};
		if (camera == entt::null) return false;
		m_GameView = { scene, camera, is3D };
		return Resize(m_GameView, width > 0 ? width : 1280, height > 0 ? height : 720);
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
		if (!m_Prefab && m_GameView.Is3D && m_GameView.Camera != entt::null && registry.valid(m_GameView.Camera)) {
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
		CameraTextures::SetOutline3D(scene, entity, [this](MeshOutline3D& outline) {
			if (m_SelectedEntities.empty()) return;
			outline.Tint = Color(1.f, .62f, .15f, 1.f);
			const auto& objects = m_EditedScene->GetRegistry();
			// A model or prefab root can own several meshes. Render them as one silhouette.
			std::vector<EntityHandle> pending = m_SelectedEntities;
			std::unordered_set<EntityHandle> visited;
			while (!pending.empty()) {
				const EntityHandle id = pending.back();
				pending.pop_back();
				if (!objects.valid(id) || objects.any_of<DisabledTag, EditorHiddenTag>(id) || !visited.insert(id).second) continue;
				if (objects.all_of<Transform3DComponent>(id) && objects.any_of<MeshRendererComponent, SkinnedMeshRendererComponent>(id))
					outline.Entities.insert(id);
				if (const auto* hierarchy = objects.try_get<HierarchyComponent>(id))
					pending.insert(pending.end(), hierarchy->Children.begin(), hierarchy->Children.end());
			}
		});
		CameraTextures::SetEditorPlane(scene, entity, true, [this, &scene](const glm::mat4& vp) { DrawEditorPlane(scene, vp, true, ShowUI && (!IsPlaying() || ShowScreenUIInPlay)); });
		CameraTextures::SetOverlay3D(scene, entity, [this](Renderer3D& renderer) {
			const auto& pose = GetViewPose();
			if (Preferences::Get().ShowGrid3D) {
				const int extent = int(std::ceil(std::max(100.f, pose.Distance * 8)));
				renderer.DrawGrid({ pose.Pivot.x, 0, pose.Pivot.z }, extent, 1, Color(.55f, .55f, .60f, .35f));
			}
			if (!pose.ShowGizmos) return;
			const auto& objects = m_EditedScene->GetRegistry();
			for (auto [id, lens, transform] : objects.view<const Camera3DComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each()) {
				if (id != m_EditorView3D.Camera)
					Viewport3D::DrawCameraMarker(renderer, transform.WorldMatrix, lens, GameViewAspect(), IsSelected(id));
			}
			for (auto [id, light, transform] : objects.view<const DirectionalLightComponent, const Transform3DComponent>(entt::exclude<EditorHiddenTag>).each())
				Viewport3D::DrawLightMarker(renderer, transform.WorldMatrix);
		});
		return true;
	}

	bool EditorContext::Resize(ViewTexture& view, int width, int height) {
		if (!view.Owner || view.Camera == entt::null) return false;
		width = std::clamp(width, 16, 4096);
		height = std::clamp(height, 16, 4096);
		if (view.Texture && view.Width == width && view.Height == height) return true;
		const uint64_t texture = &view == &m_GameView
			? CameraTextures::AcquirePreview(*view.Owner, view.Camera, view.Is3D, width, height)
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
		if (!m_Document) return false;
		UI::Rect bounds;
		if (!m_Document->GetBounds(widget, bounds) || bounds.Width < 1 || bounds.Height < 1) return false;
		const float scale = GetUIScale();
		const int width = int(std::lround(bounds.Width * scale)), height = int(std::lround(bounds.Height * scale));
		auto& view = gameView ? m_GameView : ActiveEditorView();
		// Within two pixels counts as the same size: rounding jitter must not reallocate the texture every frame.
		if (view.Texture && std::abs(view.Width - width) <= 2 && std::abs(view.Height - height) <= 2) return true;
		return Resize(view, width, height);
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

	// ImGuiEditorLayer::ResolveEditorViewMode: the project's saved toggle, else its modules, else the scene's cameras.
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
		CameraTextures::SetEditorPlane(scene, entity.GetHandle(), false, [this, &scene](const glm::mat4& vp) { DrawEditorPlane(scene, vp, false, ShowUI); });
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
		std::vector<EntityHandle> roots;
		if (!m_EditedScene) return roots;
		auto& registry = m_EditedScene->GetRegistry();
		for (const EntityHandle entity : registry.view<EntityHandle>()) {
			if (!registry.valid(entity) || IsEditorOnly(entity)) continue;
			const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
			if (!hierarchy || hierarchy->Parent == entt::null || !registry.valid(hierarchy->Parent)) roots.push_back(entity);
		}
		return roots;
	}

	// Only the editing target changes. The project scene stays loaded for instance refreshes and Game View.
	struct EditorContext::PrefabEdit {
		std::unique_ptr<Scene> Source;
		std::string Path, Name;
		FileStamp Stamp;
		uint64_t RootId = 0;
		Scene* ProjectScene = nullptr;
		UndoStack SceneHistory;
		bool SceneDirty = false, View2D = false;
		ViewTexture Camera2D, Camera3D;
		std::vector<uint64_t> Selection;
		uint64_t Primary = 0;
	};

	void EditorContext::AssetMoved(const std::string& from, const std::string& to) {
		auto update = [&](std::string& path, std::string& name) {
			if (path.empty()) return;
			const auto relative = Path::FromUtf8(path).lexically_relative(Path::FromUtf8(from));
			if (relative.empty() || *relative.begin() == "..") return;
			const auto target = relative == "." ? Path::FromUtf8(to) : Path::FromUtf8(to) / relative;
			auto pose = m_ViewPoses.extract(path);
			path = Path::ToUtf8(target);
			name = Path::ToUtf8(target.stem());
			if (pose) m_ViewPoses.insert_or_assign(path, std::move(pose.mapped()));
			++m_SceneRevision;
			++m_HistoryRevision;
		};
		update(m_Paths.ScenePath, m_Paths.SceneName);
		if (m_Prefab) update(m_Prefab->Path, m_Prefab->Name);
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
		const auto root = LoadPrefabSourceIntoDetachedScene(path, "##UIEditorPrefabMode", "UIEditor", edit->Source);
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

	void EditorContext::PrefabInstancesRefreshed(size_t count) {
		if (count) {
			if (m_Prefab) m_Prefab->SceneDirty = true;
			else m_Dirty = true;
		}
		// Rollback can rebuild the registry too, even when no changes were published.
		EnsureViewCameras();
		NotifySceneChanged();
	}

	bool EditorContext::SaveForBuild(std::string& error) {
		if (IsDirty() && !SaveScene(&error)) return false;
		if (!m_Prefab || !m_Prefab->SceneDirty) return true;
		if (!SceneSerializer::SaveToFile(*m_Prefab->ProjectScene, m_Paths.ScenePath, false)) {
			error = "Could not save " + m_Paths.ScenePath;
			return false;
		}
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
			if (FileStamp::Read(EditPath()) != m_Prefab->Stamp) {
				if (error) *error = "Prefab changed on disk. Reopen it before saving.";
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
			m_EditedScene->ClearDirty();
			m_Dirty = false;
			++m_SceneRevision;
			return true;
		}
		if (!m_EditedScene || m_Paths.ScenePath.empty()) { if (error) *error = "No scene file"; return false; }
		if (m_Playing) { if (error) *error = "Stop Play mode before saving"; return false; }
		SettlePreview();
		const bool saved = SceneSerializer::SaveToFile(*m_EditedScene, m_Paths.ScenePath, false);
		if (!saved) { if (error) *error = "The scene could not be written to " + m_Paths.ScenePath; return false; }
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
		std::vector<EntityHandle> after = edit();
		std::erase_if(after, [this](EntityHandle e) { return e == entt::null || !m_EditedScene->IsValid(e) || IsEditorOnly(e); });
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
		auto runtime = editor.parent_path() / "Funke-Runtime" / executable;
		if (!std::filesystem::is_regular_file(runtime, ec)) runtime = editor / executable;
		if (!std::filesystem::is_regular_file(runtime, ec)) {
			error = "Funke-Runtime was not found. Build the Runtime target first.";
			return false;
		}

		// Only the edited scene belongs to the project. The other scene hosts the editor UI.
		std::unordered_set<uint64_t> ids;
		for (EntityHandle entity : m_EditedScene->GetRegistry().view<UUIDComponent>()) {
			const auto id = m_EditedScene->GetEntityPersistentID(entity);
			if (!id || !ids.insert(id).second) {
				error = "The scene contains a missing or duplicate persistent entity ID";
				return false;
			}
		}

		const std::string previous = project->LastOpenedScene;
		if (!m_Playing) {
			if (IsDirty() && !SaveScene(&error)) return false;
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
		Scene& scene = *m_EditedScene;
		SettlePreview();
		if (Preferences::Get().ResetRegisteredStateOnPlay && !ScriptEngine::ResetRegisteredPlayState()) {
			if (error) *error = "Registered game state could not be reset";
			return false;
		}
		try {
			const std::vector<EntityHandle> roots = EditableRoots();
			m_PlaySnapshot = std::make_unique<StructureEditRecorder>(scene, roots, "Play");
		}
		catch (const std::exception& e) {
			if (error) *error = std::string("The scene could not be snapshot: ") + e.what();
			m_PlaySnapshot.reset();
			return false;
		}
		uint64_t primary = 0;
		m_PlaySelection = SelectionIds(primary);
		m_PlaySelection.push_back(primary);
		// Edits while playing are thrown away with the play state, so they go to a history of their own.
		m_EditHistory = std::move(m_History);
		m_History = UndoStack();
		m_PlayDirty = m_Dirty;
		m_Playing = true;
		m_Paused = false;
		m_StepFrames = 0;
		ApplicationEditorAccess::SetPlaymodePaused(false);
		Application::SetIsPlaying(true);
		ApplicationEditorAccess::MarkGameStart();
		scene.StartManagedSceneSystemsForPlayMode();
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
			Time::SetFixedDeltaTime(project->GetFixedDeltaTimeSeconds());
			ProjectManager::ApplyPhysicsDefaults();
		}
#if FUNKE_WITH_PHYSICS2D
		if (PhysicsSystem2D::IsInitialized()) PhysicsSystem2D::WakeAllBodies();
#endif
		auto& registry = scene.GetRegistry();
#if FUNKE_WITH_AUDIO
		for (auto [entity, audio] : registry.view<AudioSourceComponent>(entt::exclude<DisabledTag>).each()) audio.PlayOnAwakeIfEnabled();
#endif
		for (auto [entity, particles] : registry.view<ParticleSystem3DComponent>(entt::exclude<DisabledTag>).each()) particles.PlayOnAwakeIfEnabled();
		++m_PlayRevision;
		++m_HistoryRevision;
		return true;
	}

	void EditorContext::StopPlay() {
		if (!m_Playing) return;
		if (!ScriptEngine::PrepareResourceRelease(true)) {
			FNK_CORE_WARN_TAG("UIEditor", "Stop deferred while script jobs are running");
			return;
		}
		struct ResumeScriptScope {
			~ResumeScriptScope() { ScriptEngine::ResumeResourceScope(true); }
		} resume;
		m_EditedScene->ResetManagedSceneSystemsForReload();
		for (auto* host : ScriptHosts::All()) host->TeardownScene(*m_EditedScene);
		m_Playing = m_Paused = false;
		m_StepFrames = 0;
		ApplicationEditorAccess::SetPlaymodePaused(false);
		Application::SetIsPlaying(false);
		if (auto* video = m_EditedScene->GetSystem<VideoPlayerSystem>()) video->StopAll(*m_EditedScene);
		VideoPlayers::CloseAll();
#if FUNKE_WITH_AUDIO
		AudioStreams::CloseAll();
		for (auto [entity, audio] : m_EditedScene->GetRegistry().view<AudioSourceComponent>().each()) audio.Stop();
#endif
		// The recorder compares the roots now with the ones at Play; undoing that difference restores the scene.
		m_HistoryError.clear();
		std::unique_ptr<EditCommand> restore;
		try {
			restore = m_PlaySnapshot->Finish(*m_EditedScene, EditableRoots());
			if (restore) restore->Undo(*m_EditedScene);
			m_History = std::move(m_EditHistory);
			m_Dirty = m_PlayDirty;
			if (!m_Dirty) m_EditedScene->ClearDirty();
		}
		catch (const std::exception& e) {
			// A failed Stop can leave play-time entities in the scene. Only the snapshot can restore edit mode.
			m_History = UndoStack();
			m_HistoryError = restore ? "Play snapshot restore failed. Fix the issue in the Log and use Undo to retry."
				: "Play snapshot unavailable. Reload the scene from disk.";
			m_History.RequireRecovery(std::move(restore), m_HistoryError);
			m_Dirty = true;
			FNK_CORE_ERROR_TAG("UIEditor", "Stop could not restore the scene from its Play snapshot: {}", e.what());
		}
		m_PlaySnapshot.reset();
		m_EditHistory = UndoStack();
		if (m_EditedScene) {
			const uint64_t primary = m_PlaySelection.empty() ? 0 : m_PlaySelection.back();
			if (!m_PlaySelection.empty()) m_PlaySelection.pop_back();
			ResolveAfterRebuild(m_PlaySelection, primary);
		}
		m_PlaySelection.clear();
		++m_SceneRevision;
		++m_PlayRevision;
		++m_HistoryRevision;
	}

	void EditorContext::SetPaused(bool paused) {
		if (!m_Playing) return;
		m_Paused = paused;
		m_StepFrames = 0;
		ApplicationEditorAccess::SetPlaymodePaused(paused);
		++m_PlayRevision;
	}

	void EditorContext::Step() {
		if (!m_Playing) return;
		m_Paused = true;
		// Unpaused for exactly one engine frame: the scenes update after the layers, and Tick pauses again next frame.
		ApplicationEditorAccess::SetPlaymodePaused(false);
		m_StepFrames = 1;
		++m_PlayRevision;
	}

	float EditorContext::GameViewAspect() const {
		if (m_GameViewAspect > 0) return m_GameViewAspect;
		const auto* window = Application::GetWindow();
		return window && window->GetHeight() > 0 ? float(window->GetWidth()) / window->GetHeight() : 16.f / 9;
	}

	float EditorContext::GetUIScale() const {
		return m_Document ? UI::GetScale(*m_Document) : 1.0f;
	}

	void EditorContext::Tick(float unscaledDelta) {
		++m_Frame;
		if (m_StepFrames > 0 && --m_StepFrames == 0) ApplicationEditorAccess::SetPlaymodePaused(true);
		if (m_EditedScene) {
			// Creation, deletion, disabling and Play-mode scripts can all change the main camera.
			EnsureViewCameras();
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
