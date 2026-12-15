#pragma once
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace Funke {
	class Scene;

	// Per-scene hooks for packages whose components need runtime state (physics bodies,
	// caches) next to the registry. Called for every scene, detached ones included, so
	// each hook checks Scene::IsDetached / IsLifecycleSuspended itself.
	struct SceneExtension {
		std::string Name;
		// The scene was constructed: connect registry signals here.
		void (*OnSceneCreated)(Scene& scene) = nullptr;
		// Runtime component state is (re)built for components that already exist,
		// e.g. after a staged load resumes or a play-mode copy is made.
		void (*OnRuntimeStateInitialized)(Scene& scene) = nullptr;
		// The scene is being unloaded or destroyed: drop everything keyed by it and
		// disconnect registry signals. May be called more than once per scene.
		void (*OnSceneDestroyed)(Scene& scene) = nullptr;
		void (*OnEntityEnabledChanged)(Scene& scene, EntityHandle entity, bool enabled) = nullptr;
	};

	namespace SceneExtensions {
		enum class EditorAction { CanUndo, CanRedo, Undo, Redo, Save };

		// Main-thread editor service. A swap exchanges staged data with one entity's component.
		// The editor may call it again to roll back if recording the change fails.
		struct EditorAccess {
			void* Host = nullptr;
			Scene* (*Context)(void*, EntityHandle& selected, uint64_t& widget) = nullptr;
			bool (*Apply)(void*, Scene&, EntityHandle, const char* label, void (*swap)(void*), void* data) = nullptr;
			bool (*Run)(void*, Scene&, EditorAction) = nullptr;
		};
		FUNKE_API EditorAccess& Editor();

		// Replaces an extension with the same Name and applies OnSceneCreated and
		// OnRuntimeStateInitialized to the scenes that are already loaded.
		FUNKE_API void Register(SceneExtension extension);
		// Runs OnSceneDestroyed for the loaded scenes, then forgets the extension.
		FUNKE_API void Unregister(std::string_view name);

		void NotifySceneCreated(Scene& scene);
		void NotifyEntityEnabledChanged(Scene& scene, EntityHandle entity, bool enabled);
		void NotifyRuntimeStateInitialized(Scene& scene);
		void NotifySceneDestroyed(Scene& scene);
	}
}
