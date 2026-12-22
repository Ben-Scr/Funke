#pragma once

#include "Scripting/ScriptProcessTask.hpp"
#include <filesystem>
#include <memory>
#include <string>

namespace Funke {
	class NativeReloadState;
	class NativeScript;
	class Scene;

	namespace ScriptSystemInternal {
		std::filesystem::path NormalizeNativePath(std::filesystem::path path);
		bool IsTaskRunning(const std::shared_ptr<ScriptSystemProcessTaskState>& task);
		void CreateAndAwakeManagedSceneScripts(Scene& scene);
		void ClearCreatedManagedInstances();
		void PrepareNativeObjectReload();
		// Null when the script stores nothing or its capture throws.
		std::shared_ptr<NativeReloadState> CaptureNativeReloadState(const NativeScript& script, const std::string& name);
		void RestoreNativeReloadState(NativeScript& script, const std::string& name, NativeReloadState& state);
		void RestoreNativeObjects();
	}
} // namespace Funke
