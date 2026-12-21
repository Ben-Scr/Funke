#pragma once
#include "Graphics/TextureHandle.hpp"
#include "Scene/EntityHandle.hpp"
#include "Scene/SceneSystem.hpp"

#include <entt/entity/fwd.hpp>
#include <unordered_map>

namespace Funke {
	struct VideoPlayerComponent;

	class FUNKE_API VideoPlayerSystem final : public SceneSystem {
	public:
		void Awake(Scene& scene) override;
		void Update(Scene& scene) override;
		void OnDisable(Scene& scene) override;
		void OnDestroy(Scene& scene) override;

		// Returns a borrowed VideoPlayers id for Play, Pause, Stop, Seek or GetTexture.
		// Valid until the asset changes, the owner is disabled/removed or play ends.
		uint32_t Prepare(Scene& scene, EntityHandle owner);
		void StopAll(Scene& scene);

	private:
		struct Playback {
			uint64_t Asset = 0;
			uint32_t Id = 0;
			EntityHandle Target = entt::null;
			bool Sprite = false;
			TextureHandle Bound;
		};

		void OnRemoved(entt::registry& registry, EntityHandle owner);
		void Release(Scene& scene, EntityHandle owner);
		void Unbind(Scene& scene, Playback& playback);
		void Bind(Scene& scene, Playback& playback, EntityHandle owner, const VideoPlayerComponent& settings);
		uint32_t Sync(Scene& scene, EntityHandle owner, const VideoPlayerComponent& settings);

		Scene* m_Scene = nullptr;
		std::unordered_map<EntityHandle, Playback> m_Players;
	};
}
