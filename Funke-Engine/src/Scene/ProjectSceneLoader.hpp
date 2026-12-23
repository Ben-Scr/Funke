#pragma once
#include "Core/Export.hpp"
#include "Scene/SceneManager.hpp"

#include <string>

namespace Funke::ProjectSceneLoader {

	// Loads a scene of the current project by name (registering a file-backed definition on first use).
	// A non-additive load of an already loaded scene restarts it from disk. Logs and returns false on failure.
	// During a fixed step, whatever removes entities waits for its end; the result then only says whether the scene is known.
	FUNKE_API bool Load(const std::string& sceneName, bool additive);
	FUNKE_API void Unload(const std::string& sceneName);
	FUNKE_API bool Reload(const std::string& sceneName);

	// Scripts and contact callbacks of one fixed step run between these two. EndFixedStep carries out what was put off.
	FUNKE_API void BeginFixedStep();
	FUNKE_API void EndFixedStep();

	FUNKE_API uint64_t LoadAsync(const std::string& sceneName, bool additive, SceneManager::SceneLoadCompletion completion = {});
	FUNKE_API uint64_t PreloadAsync(const std::string& sceneName, SceneManager::SceneLoadCompletion completion = {});

} // namespace Funke::ProjectSceneLoader
