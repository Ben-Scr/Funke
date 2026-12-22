#pragma once
#include "Scene/EntityHandle.hpp"
#include "Serialization/Json.hpp"
#include <cstdint>
#include <functional>
#include <string>

namespace Funke {
	class Scene;
	class UndoStack;
	namespace EditorSceneEdit {
		Json::Value Apply(Scene& scene, UndoStack& history, const Json::Value& request, const std::function<void()>& beforeApply = {},
			const std::function<bool(EntityHandle)>& hidden = {});
		// Turns the whole prefab instance containing entity into scene entities; nested instances of other prefabs stay instances.
		// Records no undo step. Returns false when entity is not part of a prefab instance.
		bool UnpackPrefabInstance(Scene& scene, EntityHandle entity);
		// A decimal GUID or a project-relative (or absolute) .prefab path; 0 when it names no prefab asset.
		uint64_t ResolvePrefabGuid(const std::string& value);
	}
}
