#pragma once

#include "Scripting/ScriptProcessTask.hpp"
#include <filesystem>

namespace Funke {
	class Scene;

	namespace ScriptSystemInternal {
		std::filesystem::path NormalizeNativePath(std::filesystem::path path);
		bool IsTaskRunning(const std::shared_ptr<ScriptSystemProcessTaskState>& task);
		void CreateAndAwakeManagedSceneScripts(Scene& scene);
		void ClearCreatedManagedInstances();
		void PrepareNativeObjectReload();
		void RestoreNativeObjects();
	}
} // namespace Funke
