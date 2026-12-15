#pragma once
#include "Scene/EntityHandle.hpp"
#include "Serialization/Json.hpp"
#include <functional>

namespace Funke {
	class Scene;
	class UndoStack;
	namespace EditorSceneEdit {
		Json::Value Apply(Scene& scene, UndoStack& history, const Json::Value& request, const std::function<void()>& beforeApply = {});
		// Turns the whole prefab instance containing entity into scene entities; nested instances of other prefabs stay instances.
		// Records no undo step. Returns false when entity is not part of a prefab instance.
		bool UnpackPrefabInstance(Scene& scene, EntityHandle entity);
	}
}
