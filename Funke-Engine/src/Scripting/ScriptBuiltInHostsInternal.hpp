#pragma once

// Shared by the C# host (ManagedScriptHost.cpp) and the native C++ host (NativeScriptLanguageHost.cpp). Engine-internal.

#include "Scripting/ScriptProcessTask.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	class NativeReloadState;
	class NativeScript;

	namespace ScriptSystemInternal {
		bool IsTaskRunning(const std::shared_ptr<ScriptSystemProcessTaskState>& task);
		// Detaches from a task that still runs, so shutdown never waits for a compiler.
		void AbandonTask(std::shared_ptr<ScriptSystemProcessTaskState>& task, std::string_view description);
		// True when a file below `targets` that matches `patterns` is newer than the artifact (or the artifact is missing).
		bool BuildArtifactIsStale(const std::vector<std::string>& targets, const std::vector<std::string>& patterns,
			const std::filesystem::path& artifactPath);
		void InitializeRegisteredGlobalSystems();

		// Defers watcher-triggered rebuilds while instances are torn down: loading a library meanwhile would race it.
		struct TeardownGuard {
			TeardownGuard();
			~TeardownGuard();
			TeardownGuard(const TeardownGuard&) = delete;
			TeardownGuard& operator=(const TeardownGuard&) = delete;
		};
		bool IsTeardownInProgress();
		void CountCompletedRebuild();

		void PrepareNativeObjectReload();
		// Null when the script stores nothing or its capture throws.
		std::shared_ptr<NativeReloadState> CaptureNativeReloadState(const NativeScript& script, const std::string& name);
		void RestoreNativeReloadState(NativeScript& script, const std::string& name, NativeReloadState& state);
		void RestoreNativeObjects();
	}
} // namespace Funke
