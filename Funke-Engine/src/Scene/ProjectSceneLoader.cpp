#include "pch.hpp"
#include "Scene/ProjectSceneLoader.hpp"

#include "Core/Log.hpp"
#include "Core/Application.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/File.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace Funke::ProjectSceneLoader {
	namespace {
		enum class RequestKind { Load, LoadAdditive, Unload, Reload };

		struct SceneRequest {
			RequestKind Kind;
			std::string Name;
			bool operator==(const SceneRequest&) const = default;
		};

		bool s_InFixedStep = false;
		std::vector<SceneRequest> s_Requests;

		// The scripts and contacts still to run in this step hold entities of the current scenes.
		bool PutOff(RequestKind kind, const std::string& name) {
			if (!Application::IsMainThread() || !s_InFixedStep) return false;
			// An additive load removes nothing, so it only waits behind requests made before it.
			if (kind == RequestKind::LoadAdditive && s_Requests.empty()) return false;
			SceneRequest request{ kind, name };
			// Several contacts of one step often ask for the same scene; load it once.
			if (kind != RequestKind::LoadAdditive) std::erase(s_Requests, request);
			s_Requests.push_back(std::move(request));
			return true;
		}
	}

	static bool EnsureSceneDefinition(const std::string& name) {
		if (!Application::IsMainThread()) return false;
		if (name.empty()) {
			FNK_CORE_ERROR_TAG("SceneManager", "LoadScene called with an empty name");
			return false;
		}

		if (SceneManager::HasSceneDefinition(name)) return true;
		FunkeProject* project = ProjectManager::GetCurrentProject();

		// GetSceneFilePath also rejects traversal/control-byte names via IsValidSceneName.
		std::string scenePath;
		if (project) {
			scenePath = project->GetSceneFilePath(name);
		}
		const bool fileResolves = !scenePath.empty() && File::Exists(scenePath);

		if (!fileResolves) {
			FNK_CORE_ERROR_TAG("SceneManager",
				"LoadScene: no scene file resolves for '{}' and no definition is registered", name);
			return false;
		}

		SceneManager::RegisterScene(name).OnLoadFromFile(scenePath);
		return true;
	}

	uint64_t LoadAsync(const std::string& name, bool additive, SceneManager::SceneLoadCompletion completion) {
		if (!EnsureSceneDefinition(name)) return 0;
		return SceneManager::LoadSceneAsync(name, additive, std::move(completion));
	}

	uint64_t PreloadAsync(const std::string& name, SceneManager::SceneLoadCompletion completion) {
		if (!EnsureSceneDefinition(name)) return 0;
		return SceneManager::PreloadSceneAsync(name, std::move(completion));
	}

	bool Load(const std::string& name, bool additive) {
		if (!EnsureSceneDefinition(name)) return false;
		if (PutOff(additive ? RequestKind::LoadAdditive : RequestKind::Load, name)) return true;

		// LoadScene on a scene that is already loaded restarts it from disk (a single load would otherwise be a no-op).
		const bool restart = !additive && SceneManager::IsSceneLoaded(name);
		const SceneLoadResult loadResult = restart
			? SceneManager::TryRestartScene(name)
			: additive
				? SceneManager::TryLoadSceneAdditive(name)
				: SceneManager::TryLoadScene(name);
		auto scenePtr = loadResult.LoadedScene.lock();
		if (!loadResult || !scenePtr) {
			FNK_CORE_ERROR_TAG("SceneManager", "Failed to {} scene{} '{}': {}",
				restart ? "restart" : "load", additive ? " additively" : "", name, loadResult.Message);
			return false;
		}

		FNK_INFO_TAG("SceneManager", "{} scene{}: {}", restart ? "Restarted" : "Loaded", additive ? " additively" : "", name);
		return true;
	}

	void Unload(const std::string& name) {
		if (!PutOff(RequestKind::Unload, name)) SceneManager::UnloadScene(name);
	}

	bool Reload(const std::string& name) {
		if (SceneManager::IsSceneLoaded(name) && PutOff(RequestKind::Reload, name)) return true;
		return !SceneManager::ReloadScene(name).expired();
	}

	void BeginFixedStep() {
		s_InFixedStep = true;
	}

	void EndFixedStep() {
		s_InFixedStep = false;
		const std::vector<SceneRequest> requests = std::exchange(s_Requests, {});
		if (requests.empty() || !Application::GetIsPlaying()) return;
		ScriptEngine::SetScene(nullptr);
		for (const SceneRequest& request : requests) {
			FUNKE_TRY_CATCH_LOG({
				switch (request.Kind) {
				case RequestKind::Load: Load(request.Name, false); break;
				case RequestKind::LoadAdditive: Load(request.Name, true); break;
				case RequestKind::Unload: Unload(request.Name); break;
				case RequestKind::Reload: Reload(request.Name); break;
				}
			});
		}
	}

} // namespace Funke::ProjectSceneLoader
