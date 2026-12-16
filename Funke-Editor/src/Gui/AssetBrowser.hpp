#pragma once
#include "Assets/TextureMeta.hpp"
#include "Undo/AssetFileHistory.hpp"
#include "Gui/AssetRenameInput.hpp"
#include "Gui/AssetPathList.hpp"
#include "Gui/PrefabThumbnailCache.hpp"
#include "Gui/AssetPreview3DCache.hpp"
#include "Gui/ThumbnailCache.hpp"
#include "Scene/EntityHandle.hpp"
#include "Serialization/Directory.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	class Scene;

	class AssetBrowser {
	public:
		void Initialize(const std::string& rootDirectory);
		void Shutdown();
		void Render();
		void RequestRefresh() { m_NeedsRefresh = true; }
		bool UsesAssetHistory() const { return m_AssetHistoryContext; }
		bool CanUndoAssets() const { return !IsImportingAssets() && !IsDeleting() && m_RenamePath.empty() && m_FileHistory.CanUndo(); }
		bool CanRedoAssets() const { return !IsImportingAssets() && !IsDeleting() && m_RenamePath.empty() && m_FileHistory.CanRedo(); }
		std::string UndoRedoAssets(bool redo);
		static void RequestRevealAsset(const std::string& path);
		// Uses the same routing as double-clicking an asset (including folders).
		void OpenAssetPath(const std::string& path);
		// Writes entity and its subtree to prefabPath (which must be free) and links them as its instance; one asset undo step.
		bool CreatePrefabFromEntity(Scene& scene, EntityHandle entity, const std::filesystem::path& prefabPath);
		// Writes an empty-override variant of the prefab at basePath to target (which must be free); one asset undo step.
		bool CreatePrefabVariantFile(const std::string& basePath, const std::filesystem::path& target);

		// Drop every cached thumbnail. Called by the editor's hot-reload
		// callback after image files on disk change so the asset-tile
		// previews re-fetch from the updated files on the next frame.
		// Prefab previews re-render too: they bake the changed textures in.
		void InvalidateAllThumbnails() {
			m_Thumbnails.Clear();
			m_PrefabThumbnails.MarkAllStale();
			m_Asset3DThumbnails.MarkAllStale();
		}

		// Drop one cached thumbnail (keyed by absolute path) so its tile re-creates
		// with fresh import settings next frame — e.g. after the inspector changes
		// a texture's Filter Mode (the thumbnail bakes its filter at creation).
		void InvalidateThumbnail(const std::string& absolutePath) {
			m_Thumbnails.Invalidate(absolutePath);
			m_PrefabThumbnails.Invalidate(absolutePath);
			m_Asset3DThumbnails.Invalidate(absolutePath);
		}

		void InvalidateRenderedThumbnails() {
			m_PrefabThumbnails.MarkAllStale();
			m_Asset3DThumbnails.MarkAllStale();
		}

		/// Returns true when the user is currently naming a new script (rename in progress).
		bool IsCreatingScript() const { return m_PendingScriptType != PendingScriptType::None; }
		bool BeginRenameSelected();

		std::string TakePendingSceneLoad() {
			std::string p = std::move(m_PendingSceneLoad);
			m_PendingSceneLoad.clear();
			return p;
		}

		std::string TakePendingPrefabEdit() {
			std::string p = std::move(m_PendingPrefabEdit);
			m_PendingPrefabEdit.clear();
			return p;
		}

		std::string TakePending3DPreview() { return std::exchange(m_Pending3DPreview, {}); }

		// .anim / .animctrl the user opened; the layer shows it in the Animation / Animator window.
		std::string TakePendingAnimationOpen() {
			std::string p = std::move(m_PendingAnimationOpen);
			m_PendingAnimationOpen.clear();
			return p;
		}

		/// Call this when external files are dropped onto the window.
		void OnExternalFileDrop(const std::vector<std::string>& paths);
		bool IsImportingAssets() const { return m_ImportActive.load(std::memory_order_acquire); }
		bool IsDeleting() const { return m_DeleteActive.load(std::memory_order_acquire); }
		bool ConsumeAssetWatcherImportRefreshSuppression() {
			return m_SuppressNextAssetWatcherRefresh.exchange(false, std::memory_order_acq_rel);
		}

		/// Returns the currently selected asset path (empty if none).
		const std::string& GetSelectedPath() const { return m_SelectedPath; }
		void ClearSelection() {
			m_AssetHistoryContext = false;
			ClearAssetSelection();
		}
		bool TakeSelectionActivated() {
			const bool activated = m_SelectionActivated;
			m_SelectionActivated = false;
			return activated;
		}

	private:
		std::shared_ptr<AssetFileHistory::Change> BeginFileEdit(const std::vector<std::string>& paths, const char* label);
		void FinishFileEdit(const std::shared_ptr<AssetFileHistory::Change>& change);
		AssetFileHistory m_FileHistory;
		bool m_ClearHistoryThumbnails = false;
		bool m_AssetHistoryContext = false;
		std::shared_ptr<AssetFileHistory::Change> m_DeleteFileEdit;
		void NavigateTo(const std::string& directory);
		void NavigateUp();
		void Refresh();
		void PumpExternalAssetImport();
		void StartExternalAssetImport(std::vector<std::string> paths, std::string destinationDirectory);
		void RunExternalAssetImport(std::vector<std::string> paths, std::string destinationDirectory);
		void ConsumeFinishedExternalAssetImport();
		void ProcessPendingImportedAssetRegistrations();
		void UpdateExternalAssetImportProgressWindow();
		// Async asset deletion (mirrors the import worker above): big folders / large
		// assets are removed on a worker thread so the editor never blocks, with a
		// grace-period Win32 progress popup. See AssetBrowserDeletion.cpp.
		void PumpAssetDeletion();
		void StartAssetDeletion(std::vector<std::string> paths);
		void RunAssetDeletion();
		void ConsumeAndApplyFinishedAssetDeletion();
		void UpdateAssetDeletionProgressWindow();
		void QueueSearchRebuild();
		void PumpSearchRebuild();
		void StartSearchWorker(std::string query);
		void RunSearchWorker(std::string rootDirectory, std::string query);

		struct FolderTreeEntry {
			std::string Path;
			std::string Name;
			std::string Key; // normalized Path, compared against the current directory
		};

		void RenderFolderTree();
		void RenderFolderTreeNode(const std::string& path, const std::string& label, const std::string& key, bool isRoot);
		void RenderFolderTreeSplitter(float treeWidth, float availableWidth);
		const std::vector<FolderTreeEntry>& GetFolderTreeChildren(const std::string& path);

		void RenderBreadcrumb();
		void RenderSearchBar();
		void RebuildSearchResults();
		void RenderGrid();
		void RenderAssetTile(const DirectoryEntry& entry, int index);

		void RenderGridContextMenu();
		void RenderItemContextMenu(const DirectoryEntry& entry, int index);

		void HandleDragSource(const DirectoryEntry& entry);
		void HandleDropTarget(const DirectoryEntry& entry);
#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS)
		void PrepareExternalFileDrag(const DirectoryEntry& entry);
		void ClearExternalFileDrag();
		void MaybeStartExternalFileDrag();
#endif

		// Emits ASSET_SPRITE_SLICE drag payload (not a plain texture drag) so drop targets can distinguish slice vs full-texture drops.
		void RenderSliceTile(const DirectoryEntry& parentEntry,
			const SpriteSlice& slice, int sliceIndex, int tileIndex);

		void RebuildSliceCache();
		void PumpSliceCache();

		void ChooseCreationPath(std::filesystem::path preferredPath,
			std::function<void(const std::filesystem::path& finalPath)> doCreate);
		void CreateAssetWithCollisionCheck(
			std::filesystem::path preferredPath,
			std::function<void(const std::filesystem::path& finalPath)> doCreate);

		void RenderCreationCollisionPrompt();

		// Confirmation dialog before deleting selected assets, gated by
		// EditorPreferences::GetConfirmOnDeleteAsset().
		void RenderDeleteConfirmationPrompt();

		// .scene files embed their displayed name; a byte-copy via Duplicate /
		// Paste leaves it stale and the hierarchy keeps showing the source name.
		void SyncSceneEmbeddedNameIfNeeded(const std::filesystem::path& copiedPath);

		bool TryCreatePrefabFromHierarchyDrop(const struct ImGuiPayload* payload, const std::string& targetDirectory);
		void OpenAssetExternal(const DirectoryEntry& entry);
		void RevealAssetInExplorer(const std::string& path);
		bool RevealAssetInBrowser(const std::string& path);

		void ClearAssetSelection();
		void ResetBoxSelection(bool restoreSelection = false);
		bool IsPathSelected(const std::string& path) const;
		bool IsPathInCutClipboard(const std::string& path) const;
		std::vector<std::string> GetSelectedPaths() const;
		void SetSingleSelection(const std::string& path, int index);
		void ToggleSelection(const std::string& path, int index);
		void SelectRange(int index);
		void HandleAssetShortcuts();
		void CopySelectedAssets(bool cut);
		void PasteAssets();
		void DuplicateSelectedAssets();
		// User-facing delete entry point: opens the confirmation dialog when
		// enabled in preferences, otherwise deletes immediately.
		void RequestDeleteSelectedAssets();
		void DeleteSelectedAssets();

		void DeleteEntry(const std::string& path);
		void RenameEntry(const std::string& path, const std::string& newName);
		void CopyPathToClipboard(const std::string& path);
		void CreateFolder(const std::string& parentDir);
		void CreateScript(const std::string& parentDir);
		void CreateBoltScript(const std::string& parentDir);
		enum class PendingScriptType;
		void CreateCppScript(const std::string& parentDir, PendingScriptType kind);
		void CreateManagedCSharpComponent(const std::string& parentDir);
		void CreateNativeCSharpComponent(const std::string& parentDir);
		void CreateSceneSystem(const std::string& parentDir);
		void CreateGlobalSystem(const std::string& parentDir);
		void CreateEmptyScript(const std::string& parentDir);
		void CreateDataAssetScript(const std::string& parentDir);
		void CreateScene(const std::string& parentDir);
		void CreateDataAsset(const std::string& parentDir, const std::string& typeName);
		void CreateMaterial(const std::string& parentDir);
		void CreateAnimationAsset(const std::string& parentDir, bool controller);
		void CreatePrefabVariant(const std::string& basePath);
		void CreateEntityPrefab(const std::string& parentDir, EntityHandle sourceEntity = entt::null);
		void CreateDefaultTexture(const std::string& parentDir,
			const std::string& sourceFile, const std::string& displayName);
		void CreateFile(const std::string& parentDir, const std::string& baseName,
			const std::string& extension, const std::string& defaultContent);

		void BeginRename(const std::string& path, const std::string& currentName);
		void CommitRename();
		void CancelRename();
		bool IsRenamingEntry(const std::string& path) const;

		std::string m_RootDirectory;
		std::string m_CurrentDirectory;
		std::vector<DirectoryEntry> m_Entries;
		std::vector<std::string> m_VisibleEntryPaths;
		struct GridTile { int EntryIndex = -1; int SliceIndex = -1; };
		std::vector<GridTile> m_GridTiles;
		std::unordered_map<std::string, int> m_GridPathToTile;
		const std::vector<DirectoryEntry>* m_GridSource = nullptr;
		bool m_GridDirty = true;
		std::string m_SelectedPath;
		AssetPathList m_SelectedPaths;
		int m_LastSelectionIndex = -1;
		struct BoxSelection {
			uint32_t ActiveId = 0;
			bool Active = false;
			bool Additive = false;
			bool Toggle = false;
			float StartX = 0.0f;
			float StartY = 0.0f;
			std::vector<std::string> InitialPaths;
			std::string InitialPath;
			int InitialIndex = -1;
		};
		BoxSelection m_BoxSelection;
		std::string m_PressedPath;
		std::string m_PendingScrollToPath;
#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS)
		std::vector<std::string> m_ExternalDragPaths;
		int m_ExternalDragStartScreenX = 0;
		int m_ExternalDragStartScreenY = 0;
		void* m_ExternalDragCaptureWindow = nullptr;
#endif
		bool m_SelectionActivated = false;
		bool m_NeedsRefresh = true;
		bool m_SkipRegistrySyncOnNextRefresh = false;

		bool m_IsRenaming = false;
		std::string m_RenamePath;
		char m_RenameBuffer[256]{};
		AssetRenameInput m_RenameInput;

		// Asset search filter (case-insensitive substring on file name). When
		// non-empty the grid shows m_SearchResults — matches from the whole
		// Assets/ tree — instead of the current folder. Rebuilt only on query
		// change / refresh, never per frame.
		char m_SearchBuffer[256]{};
		std::vector<DirectoryEntry> m_SearchResults;
		bool m_SearchTruncated = false;
		std::atomic_bool m_SearchWorkerActive{ false };
		std::mutex m_SearchMutex;
		std::thread m_SearchThread;
		bool m_SearchWorkerFinished = false;
		bool m_SearchWorkerTruncated = false;
		std::string m_SearchWorkerQuery;
		std::string m_QueuedSearchQuery;
		std::vector<DirectoryEntry> m_SearchWorkerResults;

		static constexpr float k_MinTileSize = 48.0f;
		static constexpr float k_MaxTileSize = 128.0f;
		float m_TileSize = 80.0f;
		float m_TilePadding = 8.0f;

		// Left folder tree. Subdirectory listings are cached per path and dropped on Refresh(),
		// so the tree only touches the filesystem when the grid does.
		float m_PreferredTreeWidthEm = 12.0f;
		std::unordered_map<std::string, std::vector<FolderTreeEntry>> m_FolderTreeChildren;
		bool m_FolderTreeDirty = true;
		std::string m_FolderTreeCurrentKey;       // normalized m_CurrentDirectory, cached per frame
		std::string m_FolderTreeRevealedDirectory; // last directory the tree expanded/scrolled to
		bool m_FolderTreeRevealPending = false;

		bool m_ItemRightClicked = false;
		std::string m_PendingSceneLoad;
		std::string m_PendingPrefabEdit;
		std::string m_Pending3DPreview;
		std::string m_PendingAnimationOpen;
		AssetPathList m_AssetClipboardPaths;
		bool m_AssetClipboardCut = false;

		// Deferred script creation - boilerplate/project script is written after rename is committed.
		enum class PendingScriptType { None, CSharp, CSharpEmpty, CSharpComponent, CSharpNativeComponent, CSharpSceneSystem, CSharpGlobalSystem, CSharpDataAsset, Bolt, Cpp, CppSceneSystem, CppGlobalSystem, CppDataAsset, CppComponent, CppWindow, CppEmpty, EntityPrefab };
		PendingScriptType m_PendingScriptType = PendingScriptType::None;
		std::string m_PendingScriptDir;  // parent directory for the new script
		EntityHandle m_PendingPrefabSourceEntity = entt::null;

		ThumbnailCache m_Thumbnails;
		PrefabThumbnailCache m_PrefabThumbnails;
		AssetPreview3DCache m_Asset3DThumbnails;

		std::unordered_map<std::string, std::vector<SpriteSlice>> m_SliceCache;
		size_t m_NextSliceEntry = 0;
		std::unordered_set<std::string> m_ExpandedTextures;

		struct PendingCreationPrompt {
			std::filesystem::path PreferredPath;
			std::string DisplayName;
			std::function<void(const std::filesystem::path&)> DoCreate;
		};
		std::unique_ptr<PendingCreationPrompt> m_PendingCreationPrompt;
		// Set by CreateAssetWithCollisionCheck when it stores a pending
		// request; drained on the next RenderCreationCollisionPrompt frame
		// to call ImGui::OpenPopup exactly once.
		bool m_OpenCreationPromptThisFrame = false;

		// Pending asset-deletion confirmation. Paths are captured when the
		// user requests a delete; the prompt opens once and deletes them on
		// confirm. Drained by RenderDeleteConfirmationPrompt.
		std::vector<std::string> m_PendingDeletePaths;
		bool m_OpenDeletePromptThisFrame = false;

		// Paths whose thumbnails need invalidating. Filled by DeleteEntry,
		// drained at the top of the NEXT frame's Render(). Destroying a
		// Texture2D synchronously inside Render() while ImGui has already
		// recorded an Image draw command for that texture leaves the wgpu
		// backend with a dangling WGPUTextureView pointer at the end-of-
		// frame dispatch — the imgui_impl_wgpu draw walks pcmd->TexID, casts
		// it back to WGPUTextureView, and calls wgpuDeviceCreateBindGroup;
		// freed pointer = native crash. Deferring one frame lets the prior
		// frame's draw dispatch complete first.
		std::vector<std::string> m_PendingThumbnailInvalidates;

		std::atomic_bool m_ImportActive{ false };
		std::atomic_bool m_SuppressNextAssetWatcherRefresh{ false };
		std::mutex m_ImportMutex;
		std::thread m_ImportThread;
		bool m_ImportWorkerFinished = false;
		bool m_ImportResultsConsumed = true;
		bool m_ImportProgressWindowVisible = false;
		std::string m_ImportDestinationDirectory;
		std::string m_ImportCurrentItem;
		std::uintmax_t m_ImportTotalBytes = 0;
		std::uintmax_t m_ImportCopiedBytes = 0;
		std::size_t m_ImportTotalRootItems = 0;
		std::size_t m_ImportProcessedRootItems = 0;
		std::size_t m_ImportImportedRootCount = 0;
		std::vector<std::string> m_ImportImportedRootPaths;
		std::vector<std::string> m_ImportImportedAssetPaths;
		std::vector<std::string> m_ImportErrors;

		std::vector<std::string> m_PendingImportedAssetRegistrations;
		std::vector<std::string> m_PendingImportRootPaths;
		std::size_t m_PendingImportedAssetRegistrationIndex = 0;
		std::size_t m_PendingImportRootCount = 0;
		std::string m_PendingImportDestinationDirectory;

		// --- Async asset deletion -------------------------------------------------
		// The worker only touches the filesystem (AssetRegistry / SceneManager hold
		// unsynchronized global state); all registry/scene/selection bookkeeping runs
		// on the main thread in the pump once the worker reports success.
		struct DeleteRootInfo {
			std::string Path;
			bool IsDirectory = false;
			std::string NativeMirrorPath; // resolved on the main thread (source must exist); worker removes it
			std::string SceneStem;        // non-empty for a .scene root; pump calls UnregisterScene
		};

		std::atomic_bool m_DeleteActive{ false };
		std::thread m_DeleteThread;
		std::mutex m_DeleteMutex;
		bool m_DeleteWorkerFinished = false;        // guarded by m_DeleteMutex
		bool m_DeleteResultsConsumed = true;        // guarded by m_DeleteMutex
		bool m_DeleteProgressWindowVisible = false; // main thread only
		std::chrono::steady_clock::time_point m_DeleteStartTime{}; // main thread only; gates the grace period
		std::atomic<std::size_t> m_DeleteTotalEntries{ 0 };
		std::atomic<std::size_t> m_DeleteProcessedEntries{ 0 };
		std::string m_DeleteCurrentItem;            // guarded by m_DeleteMutex
		std::vector<DeleteRootInfo> m_DeleteRoots;  // main thread fills at Start; worker + pump read it
		std::vector<std::string> m_DeleteForgetAssetPaths; // guarded by m_DeleteMutex; consumed by pump
		std::vector<std::string> m_DeleteSucceededRoots;   // guarded by m_DeleteMutex; consumed by pump
		std::vector<std::string> m_DeleteErrors;           // guarded by m_DeleteMutex; consumed by pump
	};

}
