#pragma once
#include "Audio/AudioSpatial.hpp"
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"
#include "Scene/SceneSystem.hpp"

#include <entt/entity/fwd.hpp>
#include <glm/vec3.hpp>

#include <span>

namespace Funke {
	class AudioSourceComponent;

	// Plays AudioSources on awake, and keeps spatial audio in place: the listener on the main camera, spatial sources on
	// their entities.
	class FUNKE_API AudioUpdateSystem : public SceneSystem {
	public:
		void Start(Scene& scene) override;
		void Update(Scene& scene) override;

		// The main Camera3D of the loaded scenes (the one the game renders through), else the main Camera2D at z 0.
		// False without a camera; outListener keeps its velocity.
		static bool FindListener(Scene& scene, AudioListenerState& outListener);
		// Copies the entity's world position (Transform3D, or Transform2D at z 0) into the source; dt > 0 also
		// derives its velocity for the doppler effect.
		static void SyncPosition(const entt::registry& registry, EntityHandle entity, AudioSourceComponent& source, float dt);
		// Starts a PlayOnAwake source at its entity's position. Every awake path (scene start, spawn, enable) goes through it.
		static void PlayOnAwake(const entt::registry& registry, EntityHandle entity, AudioSourceComponent& source);

		// The world origin moved by delta (WorldOrigin): listener, sources and playing sounds follow without a doppler shift.
		static void ShiftOrigin(std::span<Scene* const> scenes, const glm::dvec3& delta);

	private:
		void StartPlayOnAwake(Scene& scene);
	};
}
