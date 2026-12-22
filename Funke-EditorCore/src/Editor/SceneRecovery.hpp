#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Funke {
	class Scene;
	// Crash recovery for unsaved scene edits. Copies of dirty scenes are kept in
	// <project>/.funke/Recovery and never touch the user's scene files until the
	// user explicitly restores them on the next start.
	namespace SceneRecovery {
		// Editors can have the same project open at the same time.
		enum class Store { Editor, UIEditor };
		std::filesystem::path RecoveryDirectory(Store store = Store::Editor);

		struct PendingScene {
			std::string SceneName;
			std::filesystem::path RecoveryFile;
			std::string ScenePath; // where the scene lives in the project (may not exist yet)
		};

		struct SnapshotResult {
			// Set when nothing was attempted (no project, Play mode); the folder is left as it was.
			std::string SkipReason;
			std::vector<std::string> Saved;
			std::filesystem::path EditedCopy; // single-scene UIEditor session
			// Dirty scenes whose copy could not be written; Error says why for the whole call when one cause applies.
			std::vector<std::string> Failed;
			std::string Error;
			// Scenes not saved by this call whose earlier copy is still in the folder.
			std::vector<std::string> OlderCopies;

			bool HasFailures() const { return !Failed.empty(); }
		};

		// Mirrors the recovery folder to the currently loaded, dirty, edit-mode scenes.
		// A scene whose write fails keeps its previous copy.
		// UIEditor also loads a UI scene. Only snapshot its explicitly supplied project scene.
		SnapshotResult SnapshotDirtyScenes(Store store = Store::Editor, const Scene* edited = nullptr, uint64_t session = 0);
		// Text for the crash dialog: what was kept, what was not, and what will be offered on the next start.
		std::string DescribeCrashSnapshot(const SnapshotResult& result);
		std::vector<PendingScene> FindPending(Store store = Store::Editor);
		// Copies each recovery file over its scene (keeping a .bak of the previous file) and removes the restored copies.
		bool RestoreAll(const std::vector<PendingScene>& pending, std::string* outError = nullptr);
		void DiscardAll();
	}
}
