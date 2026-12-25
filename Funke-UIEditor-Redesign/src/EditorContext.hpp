#pragma once
#include "Editor/SceneRecovery.hpp"
#include "Serialization/FileStamp.hpp"
#include <unordered_set>
#include "Graphics/RenderViewOptions.hpp"
#include "Editor/AnimationPreview.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Core/Log.hpp"
#include "Scene/EntityHandle.hpp"
#include "Serialization/Json.hpp"
#include "Undo/StructureEditCommand.hpp"
#include "Undo/AssetFileHistory.hpp"
#include "Undo/UndoStack.hpp"

#include <FunkeUI.hpp>

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Funke {
	class Scene;
}

namespace Funke::UIEditor {
	// The scene that hosts the editor UI; loaded after the edited scene, so its UI draws on top.
	inline constexpr const char* k_UISceneName = "Funke UI Editor";

	struct LogLine {
		std::string Text;
		Log::Level Level = Log::Level::Info;
		Log::Type Source = Log::Type::Core;
		// Seconds since the app started.
		float Time = 0;
		std::string SourceFile;
		int SourceLine = 0;
	};

	// Engine log lines in arrival order. Log::OnLog may fire on worker threads, so every access locks.
	class LogBuffer {
	public:
		explicit LogBuffer(size_t capacity = 2000) : m_Capacity(capacity) {}
		void Attach();
		void Detach();
		void Push(LogLine line);
		void Clear();
		// Bumps with every new line and with Clear, so panels rebuild only on change.
		uint64_t GetRevision() const;
		// The newest `max` lines (all when zero), oldest first.
		std::vector<LogLine> Snapshot(size_t max = 0) const;
		// Like the original overlay, start retaining game and console messages when first shown.
		std::vector<LogLine> GameSnapshot(uint64_t& revision);
		uint64_t GameRevision() const;
		// Lines seen per level since the last Clear, Trace to Critical.
		std::array<uint32_t, 5> GetCounts() const;

	private:
		mutable std::mutex m_Mutex;
		std::deque<LogLine> m_Lines, m_GameLines;
		bool m_CaptureGame = false;
		uint64_t m_GameRevision = 0;
		std::array<uint32_t, 5> m_Counts{};
		size_t m_Capacity;
		uint64_t m_Revision = 0;
		EventId m_Subscription{};
		bool m_Attached = false;
	};

	// A camera whose picture renders into a runtime texture for an Image widget.
	struct ViewTexture {
		Scene* Owner = nullptr;
		EntityHandle Camera = entt::null;
		bool Is3D = true;
		// TextureManager UUID; stays the same when the size changes.
		uint64_t Texture = 0;
		int Width = 0, Height = 0;
		bool IsValid() const { return Owner && Camera != entt::null && Texture; }
	};

	struct ProjectPaths {
		std::string Root, Assets, ProjectFile, SceneName, ScenePath;
	};

	// Where the Editor View looks in each mode, kept per scene for the session (also across shell rebuilds and Reload App).
	struct EditorViewPose {
		bool Has3D = false, Has2D = false, ShowGizmos = true;
		glm::vec3 Pivot{ 0 };
		float Distance = 10, Yaw = 0, Pitch = 0;
		glm::vec2 Center{ 0 };
		// Half the visible height in world units (Camera2D's orthographic size).
		float HalfHeight = 5;
	};

	// What the editor panels share: the edited scene, the UI document drawn over the window, the game and editor
	// camera textures, the selection, the engine log and frame timing. Main thread only, except LogBuffer.
	class EditorContext {
	public:
		Scene* GetEditedScene() const { return m_EditedScene; }
		Scene* GetProjectScene() const;
		std::vector<Scene*> ProjectScenes() const;
		bool MultipleScenes() const;
		bool AddScene(const std::string& name, std::string& error);
		bool ActivateScene(const std::string& name);
		bool RemoveScene(std::string name, std::string& error);
		bool MoveEntities(Scene& from, Scene& to, const std::vector<EntityHandle>& roots, EntityHandle parent, int index);
		bool IsEditorOnly(const Scene& scene, EntityHandle handle) const;
		bool HasUnsavedScenes() const;
		bool SaveAll(std::string* error = nullptr, std::vector<std::string>* saved = nullptr);
		UndoStack& SceneHistory(Scene& scene);
		std::weak_ptr<Scene> PrefabSource() const;
		void BridgeChanged(Scene& scene);
		int SurfaceWidth = 0, SurfaceHeight = 0;
		bool IsEditingPrefab() const { return bool(m_Prefab); }
		bool OpenPrefab(const std::string& path, std::string& error);
		void ClosePrefab();
		EntityHandle PrefabRoot() const;
		const std::string& EditPath() const;
		const std::string& EditName() const;
		bool SaveForBuild(std::string& error);
		bool PrepareAssetConversion(std::string& error);
		void FinishAssetConversion();
		void PrefabInstancesRefreshed(size_t count);
		size_t GameEntityCount() const;
		// The empty scene that hosts the editor UI document, so the UI never belongs to the edited scene.
		Scene* GetUIScene() const { return m_UIScene; }
		UI::Document* GetDocument() const;
		const ProjectPaths& GetPaths() const { return m_Paths; }
		bool CanMoveScene(const std::string& from, const std::string& to) const;
		void AssetMoved(const std::string& from, const std::string& to);
		LogBuffer& GetLogs() { return m_Logs; }

		// Game View: the edited scene's main camera. Editor View: a free camera of the editor's own.
		const ViewTexture& GetGameView() const { return m_GameView; }
		// Arm the readback just before the editor camera draws, never on a game camera.
		std::optional<glm::vec2> PendingSurfacePick;
		std::string LastPick;
		const ViewTexture& GetEditorView() const { return m_View2D ? m_EditorView2D : m_EditorView3D; }
		// Resizes the view's texture to these pixels; the texture id stays the same. False without a camera.
		bool ResizeGameView(int width, int height);
		bool ResizeEditorView(int width, int height);
		// Sizes a view's texture to what the widget covers on screen (layout units times the document scale).
		bool FitViewToWidget(bool gameView, UI::Key widget);
		// A view behind another tab keeps its last picture instead of rendering it every frame.
		void SetViewShown(bool gameView, bool shown);
		// The editor's own entities in the edited scene (its free cameras): hidden from panels, never saved.
		bool IsEditorOnly(EntityHandle entity) const;
		// 2D or 3D Editor View, the Funke editor's rule and setting: project.json's editorView3D once toggled, else the
		// project's modules, else the scene (3D when a Camera3D films it and it has no Camera2D). The 2D view is a
		// Camera2D of the editor's own; GetEditorView returns the active camera.
		bool IsEditorView2D() const { return m_View2D; }
		// Switches the view and saves the choice to project.json; false when only one world module is active.
		bool SetEditorView2D(bool view2D);
		CameraTextures::DrawMode GetDrawMode() const { return m_DrawMode; }
		void SetDrawMode(CameraTextures::DrawMode mode);
		bool CanSwitchEditorView() const;
		// Camera markers follow the Game View preset, or the window when the aspect is free.
		float GameViewAspect() const;
		void SetGameViewAspect(float aspect) { m_GameViewAspect = aspect; }
		// The Editor View's camera poses of the open scene.
		EditorViewPose& GetViewPose() { return m_ViewPoses[EditPath()]; }

		// Application › Reload App: the host saves what survives (scene, selection, OS windows) and restarts the app.
		void RequestAppReload() { m_ReloadRequested = true; }
		bool TakeAppReloadRequest() { return std::exchange(m_ReloadRequested, false); }
		// Persistent IDs of the selection, the primary one in `primary`; SelectByIds picks them again (after a reload).
		std::vector<uint64_t> GetSelectionIds(uint64_t& primary) const { return SelectionIds(primary); }
		void SelectByIds(const std::vector<uint64_t>& ids, uint64_t primary) { ResolveAfterRebuild(ids, primary); }

		// The primary selection (the inspector's entity); GetSelectedEntities holds it and the rest of a multi-selection.
		EntityHandle GetSelection() const { return m_Selection; }
		const std::vector<EntityHandle>& GetSelectedEntities() const { return m_SelectedEntities; }
		bool IsSelected(EntityHandle entity) const;
		void Select(EntityHandle entity);
		void SelectScene();
		void SelectAsset(std::string path, size_t count = 1);
		const std::string& SelectedAsset() const { return m_SelectedAsset; }
		size_t SelectedAssetCount() const { return m_SelectedAssetCount; }
		bool IsSceneSelected() const { return m_SceneSelected; }
		// Several entities; primary must be one of them (null picks the last).
		void SetSelection(std::vector<EntityHandle> entities, EntityHandle primary = entt::null);
		uint64_t GetSelectionRevision() const { return m_SelectionRevision; }
		// Bumped when entities are created, destroyed or renamed through the editor, and when the scene changes.
		uint64_t GetSceneRevision() const { return m_SceneRevision; }
		// An edit changed the scene: panels refresh and the scene counts as unsaved.
		void MarkSceneChanged();
		// Panels refresh, but the scene file is unaffected (editor-only state such as the hierarchy's eye).
		void NotifySceneChanged() { ++m_SceneRevision; }
		// Reference fields use the file under the pointer. Scene drops use all selected files.
		const std::string& DraggedSlice() const { return m_DraggedSlice; }
		const std::string& GetDraggedAsset() const { return m_DraggedAsset; }
		const std::vector<std::string>& GetDraggedAssets() const { return m_DraggedAssets; }
		void SetDraggedAsset(std::string path, std::vector<std::string> files = {}, std::string slice = {}) {
			m_DraggedSlice = std::move(slice);
			m_DraggedAsset = std::move(path);
			m_DraggedAssets = std::move(files);
		}

		// Unsaved edits since the scene was opened or saved. Play mode changes never count.
		bool ChangedOnDisk() const;
		void KeepLocal(FileStamp stamp);
		bool AutoSavePaused() const;
		void RefreshExternalPrefabs();
		bool IsDirty() const { return m_Dirty; }
		void MarkDirty() { m_Dirty = true; }
		// Writes the edited scene to its file (or to `path`, a new scene file under Assets, renamed to its stem).
		// The editor's own entities are runtime entities, which the serializer never writes.
		bool SaveScene(std::string* error = nullptr);
		bool SaveSceneAs(const std::string& path, std::string* error = nullptr);

		// Undo history of the edited scene: commands are recorded after their change was applied. Steps that change
		// only asset files (an animation clip) pass sceneEdit false, so the scene does not count as unsaved.
		void Record(std::unique_ptr<EditCommand> command, bool sceneEdit = true);
		// Snapshots the subtrees of rootsBefore, runs edit (which returns the roots it left, such as new entities)
		// and records the difference as one step. Descendants of another listed root count once.
		bool RecordStructure(std::string label, const std::vector<EntityHandle>& rootsBefore,
			const std::function<std::vector<EntityHandle>()>& edit);
		// The label of the step that ran, empty when nothing could be undone (GetUndoError says why).
		bool CanStepScene(bool redo, std::string* reason = nullptr) const {
			return !m_Playing && m_EditedScene && (redo ? m_History.CanRedo(reason) : m_History.CanUndo(reason));
		}
		bool NeedsHistoryRecovery() const { return m_History.NeedsRecovery(); }
		std::string Undo() { return StepHistory(false); }
		std::string Redo() { return StepHistory(true); }
		std::string UndoLabel() const { return HistoryLabel(false); }
		std::string RedoLabel() const { return HistoryLabel(true); }
		const std::string& GetUndoError() const { return m_HistoryError; }
		bool UsingAssetHistory() const { return m_UseAssetHistory; }
		void UseAssetHistory(bool active) {
			if (active != m_UseAssetHistory) { m_UseAssetHistory = active; ++m_HistoryRevision; }
		}
		AssetFileHistory& AssetHistory() { return m_AssetHistory; }
		void AssetEditRecorded() { m_UseAssetHistory = true; ++m_HistoryRevision; }
		// While a copy is running, Undo would step back past the edit the user just made.
		void SetAssetHistoryBusy(bool busy) { if (busy != m_AssetHistoryBusy) { m_AssetHistoryBusy = busy; ++m_HistoryRevision; } }
		uint64_t GetHistoryRevision() const { return m_HistoryRevision; }

		// Play mode: the scene is snapshot, simulated with its systems
		// and restored on Stop. Edits made while playing are discarded with it.
		bool IsPlaying() const { return m_Playing; }
		bool IsPaused() const { return m_Paused; }
		bool LaunchStandalone(std::string& error);
		bool StartPlay(std::string* error = nullptr);
		bool RefreshPlayScenes();
		void StopPlay();
		void SetPaused(bool paused);
		// Runs one frame of the simulation while paused.
		void Step();
		uint64_t GetPlayRevision() const { return m_PlayRevision; }
		// Opens another scene of the project (or reloads this one) after the frame; the host rebuilds the shell.
		void RequestSceneLoad(std::string sceneName, bool additive = false);
		bool PumpSceneOpen();
		uint64_t SceneOpenId() const;
		const std::string& OpeningScene() const { return m_PendingScene; }
		std::string TakeSceneOpenError() { return std::exchange(m_SceneOpenError, {}); }
		struct DiskChange {
			std::string Name, Path;
			FileStamp Stamp;
			bool Dirty = false;
		};
		std::optional<DiskChange> NextSceneChange() const;
		bool IsCurrentChange(const DiskChange& change) const;
		void KeepSceneLocal(const DiskChange& change);

		// The Animation panel's clip preview and edit-mode Animators: the host poses the scene with BeginFrame before the
		// panels update and puts the authored values back with EndFrame once the views rendered. SettlePreview does that
		// early, before anything reads the scene as authored (saving, the play snapshot, structure undo steps).
		AnimationPreview& GetAnimationPreview() { return m_AnimationPreview; }
		void SettlePreview() { m_AnimationPreview.EndFrame(); }

		// Smoothed over about half a second.
		float GetFps() const { return m_Fps; }
		// Nobody interacts with the editor in Edit mode, so it redraws less often.
		bool IsIdle() const { return m_Idle; }
		void SetIdle(bool idle) { m_Idle = idle; }
		float GetFrameMs() const { return m_FrameMs; }
		uint64_t GetFrame() const { return m_Frame; }

		// Host side (UIEditorLayer).
		bool Initialize(Scene& edited, Scene& ui, const ProjectPaths& paths);
		void ReleaseScene(bool preserveOthers = false);
		SceneRecovery::SnapshotResult SnapshotRecovery(bool crashing = false);
		bool OwnsRecovery(const std::string& path) const;
		void Shutdown();
		void Tick(float unscaledDelta);
		bool IsInitialized() const { return m_Document && m_EditedScene; }
		float GetUIScale() const;

	private:
		void EnsureViewCameras();
		bool CreateEditorCamera();
		bool CreateEditorCamera2D();
		ViewTexture& ActiveEditorView() { return m_View2D ? m_EditorView2D : m_EditorView3D; }
		void ApplyEditorViewMode();
		void ResolveEditorViewMode();
		bool AcquireGameCamera();
		// Entities can be rebuilt (undo, Stop) with new handles: resolve the selection by persistent ID and refresh the game camera.
		void ResolveAfterRebuild(const std::vector<uint64_t>& selection, uint64_t primary);
		std::vector<uint64_t> SelectionIds(uint64_t& primary) const;
		std::vector<EntityHandle> EditableRoots() const;
		bool Resize(ViewTexture& view, int width, int height);

		struct PrefabEdit;
		std::shared_ptr<PrefabEdit> m_Prefab;
		struct OtherScene {
			std::weak_ptr<Scene> Owner;
			std::string Path;
			FileStamp Stamp;
			bool Dirty = false, KeepLocal = false;
			UndoStack History;
			ViewTexture Camera2D, Camera3D;
			std::vector<uint64_t> Selection;
			uint64_t Primary = 0;
			std::string RecoveryFile;
			FileStamp RecoveryStamp;
			uint64_t RecoverySession = 0;
		};
		std::map<std::string, OtherScene> m_Others;
		void ReleaseOther(OtherScene& other);
		bool SaveCurrent(std::string& error);
		std::vector<EntityHandle> EditableRoots(Scene& scene) const;
		Scene* m_EditedScene = nullptr;
		Scene* m_UIScene = nullptr;
		UI::Document* m_Document = nullptr;
		ProjectPaths m_Paths;
		FileStamp m_SceneStamp;
		bool m_KeepLocalScene = false;
		struct PendingPrefab {
			std::shared_ptr<const Json::Value> Baseline;
			FileStamp FailedStamp;
		};
		std::map<std::string, PendingPrefab> m_PendingPrefabs;
		void ClearRecovery();
		std::string m_RecoveryFile;
		FileStamp m_RecoveryStamp;
		uint64_t m_RecoverySession = 0;
		float m_RecoveryClock = 0;
		struct SceneOpen;
		std::shared_ptr<SceneOpen> m_Opening;
		bool m_OpenAdditive = false;
		std::string m_PendingScene, m_SceneOpenError, m_DraggedAsset, m_DraggedSlice;
		std::map<std::string, FileStamp> m_RejectedFiles;
		std::vector<std::string> m_DraggedAssets;
		LogBuffer m_Logs;
		AnimationPreview m_AnimationPreview;
		// The inactive one of the two editor cameras is disabled, so it does not render.
		ViewTexture m_GameView, m_EditorView3D, m_EditorView2D;
		CameraTextures::DrawMode m_DrawMode = CameraTextures::DrawMode::Default;
		float m_GameViewAspect = 0;
		bool m_View2D = false, m_ReloadRequested = false;
		std::map<std::string, EditorViewPose> m_ViewPoses;
		EntityHandle m_Selection = entt::null;
		std::string m_SelectedAsset;
		size_t m_SelectedAssetCount = 0;
		bool m_SceneSelected = false;
		std::vector<EntityHandle> m_SelectedEntities;
		std::unordered_set<EntityHandle> m_MeshRoots;
		uint64_t m_SelectionRevision = 0, m_SceneRevision = 0, m_Frame = 0, m_HistoryRevision = 0, m_PlayRevision = 0;
		std::string StepHistory(bool redo);
		std::string HistoryLabel(bool redo) const;
		std::string m_HistoryError;
		bool m_UseAssetHistory = false;
		bool m_AssetHistoryBusy = false;
		AssetFileHistory m_AssetHistory;
		UndoStack m_History;
		struct PlaySession;
		std::shared_ptr<PlaySession> m_Play;
		UndoStack m_EditHistory;
		std::vector<std::pair<std::weak_ptr<Scene>, EntityHandle>> m_PausedAudio;
		bool m_Dirty = false, m_Playing = false, m_Paused = false;
		int m_StepFrames = 0;
		bool m_Idle = false;
		float m_Fps = 0, m_FrameMs = 0, m_FpsTime = 0;
		uint32_t m_FpsFrames = 0;
	};
}
