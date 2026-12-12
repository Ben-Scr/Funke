#include <pch.hpp>
#include "Gui/HierarchyDragData.hpp"

#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"

namespace Funke {

	Scene* ResolveHierarchyPayloadScene(const HierarchyDragData& data) {
		Scene* resolved = nullptr;
		if (data.SourceSceneId != 0) {
			SceneManager::ForeachLoadedScene([&](Scene& scene) {
				if (!resolved && static_cast<uint64_t>(scene.GetSceneId()) == data.SourceSceneId) {
					resolved = &scene;
				}
			});
		}
		return resolved ? resolved : SceneManager::GetActiveScene();
	}

}
