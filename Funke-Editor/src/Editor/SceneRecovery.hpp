#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace Funke {
	// Crash recovery for unsaved scene edits. Copies of dirty scenes are kept in
	// <project>/.funke/Recovery and never touch the user's scene files until the
	// user explicitly restores them on the next start.
	namespace SceneRecovery {
		struct PendingScene {
			std::string SceneName;
			std::filesystem::path RecoveryFile;
			std::string ScenePath; // where the scene lives in the project (may not exist yet)
		};

		struct SnapshotResult {
			// Set when nothing was attempted (no project, Play mode); the folder is left as it was.
			std::string SkipReason;
			std::vector<std::string> Saved;
			// Dirty scenes whose copy could not be written; Error says why for the whole call when one cause applies.
			std::vector<std::string> Failed;
			std::string Error;
			// Scenes not saved by this call whose earlier copy is still in the folder.
			std::vector<std::string> OlderCopies;

			bool HasFailures() const { return !Failed.empty(); }
		};

		// Mirrors the recovery folder to the currently loaded, dirty, edit-mode scenes.
		// A scene whose write fails keeps its previous copy.
		SnapshotResult SnapshotDirtyScenes();
		// Text for the crash dialog: what was kept, what was not, and what will be offered on the next start.
		std::string DescribeCrashSnapshot(const SnapshotResult& result);
		std::vector<PendingScene> FindPending();
		// Copies each recovery file over its scene (keeping a .bak of the previous file) and clears the folder.
		bool RestoreAll(const std::vector<PendingScene>& pending, std::string* outError = nullptr);
		void DiscardAll();
	}
}
