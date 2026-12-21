#include "pch.hpp"
#include "Video/VideoPlayerSystem.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif
#include "Components/Graphics/VideoPlayerComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Graphics/TextureManager.hpp"
#include "Scene/Scene.hpp"
#include "Video/VideoPlayers.hpp"

#include <algorithm>
#include <cmath>

namespace Funke {
	namespace {
		TextureHandle* Output(entt::registry& registry, EntityHandle target, bool sprite) {
			if (!registry.valid(target)) return nullptr;
			if (!sprite) {
				if (auto* image = registry.try_get<ImageComponent>(target)) return &image->Video.Handle;
			}
#if FUNKE_WITH_2D
			else if (auto* renderer = registry.try_get<SpriteRendererComponent>(target)) return &renderer->Video.Handle;
#endif
			return nullptr;
		}

		void MarkDirty(Scene& scene, EntityHandle target, bool sprite) {
			if (sprite) scene.MarkStaticRenderDataDirtyIfStatic(scene.GetRegistry(), target);
			else scene.MarkUIDirty();
		}
	}

	void VideoPlayerSystem::Awake(Scene& scene) {
		m_Scene = &scene;
		auto& registry = scene.GetRegistry();
		registry.on_destroy<VideoPlayerComponent>().connect<&VideoPlayerSystem::OnRemoved>(this);
		registry.on_construct<DisabledTag>().connect<&VideoPlayerSystem::OnRemoved>(this);
	}

	void VideoPlayerSystem::OnRemoved(entt::registry&, EntityHandle owner) {
		Release(*m_Scene, owner);
	}

	void VideoPlayerSystem::Unbind(Scene& scene, Playback& playback) {
		if (playback.Target == entt::null) return;
		auto* slot = Output(scene.GetRegistry(), playback.Target, playback.Sprite);
		if (slot && *slot == playback.Bound) {
			*slot = {};
			MarkDirty(scene, playback.Target, playback.Sprite);
		}
		playback.Target = entt::null;
	}

	void VideoPlayerSystem::Bind(Scene& scene, Playback& playback, EntityHandle owner, const VideoPlayerComponent& settings) {
		auto& registry = scene.GetRegistry();
		const auto target = settings.Target == entt::null ? owner : settings.Target;
		const bool sprite = settings.RenderTarget == VideoRenderTarget::SpriteRenderer
			|| (settings.RenderTarget == VideoRenderTarget::Auto && !Output(registry, target, false));
		auto* slot = settings.RenderTarget == VideoRenderTarget::TextureOnly ? nullptr : Output(registry, target, sprite);
		if (!slot || playback.Target != target || playback.Sprite != sprite) Unbind(scene, playback);
		if (!slot || !VideoPlayers::HasFrame(playback.Id)) return;
		if (playback.Target == target && *slot == playback.Bound) return;

		// One owner per renderer. A second player can bind once the first releases it.
		if (slot->IsValid()) return;
		const auto texture = TextureManager::GetRuntimeTextureHandle(VideoPlayers::GetTexture(playback.Id));
		if (!texture.IsValid()) return;
		playback.Target = target;
		playback.Sprite = sprite;
		playback.Bound = texture;
		*slot = texture;
		MarkDirty(scene, target, sprite);
	}

	uint32_t VideoPlayerSystem::Sync(Scene& scene, EntityHandle owner, const VideoPlayerComponent& settings) {
		if (!settings.VideoAsset) {
			Release(scene, owner);
			return 0;
		}
		auto& playback = m_Players[owner];
		const bool open = playback.Asset != settings.VideoAsset || (playback.Id && !VideoPlayers::IsValid(playback.Id));
		if (open) {
			Unbind(scene, playback);
			VideoPlayers::Close(playback.Id);
			playback.Asset = settings.VideoAsset;
			const auto path = AssetRegistry::ResolvePath(playback.Asset);
			playback.Id = path.empty() ? 0 : VideoPlayers::Open(path);
			if (playback.Id && !VideoPlayers::GetTexture(playback.Id)) {
				VideoPlayers::Close(playback.Id);
				playback.Id = 0;
			}
		}

		// Remember failed opens until the asset changes, avoiding a decoder retry every frame.
		const auto id = playback.Id;
		if (!id) return 0;
		const float volume = std::isfinite(settings.Volume) ? std::clamp(settings.Volume, 0.0f, 1.0f) : 1.0f;
		const float speed = std::isfinite(settings.PlaybackSpeed)
			? std::clamp(settings.PlaybackSpeed, VideoPlayers::MinPlaybackSpeed, VideoPlayers::MaxPlaybackSpeed) : 1.0f;
		if (VideoPlayers::GetVolume(id) != volume) VideoPlayers::SetVolume(id, volume);
		if (VideoPlayers::GetPlaybackSpeed(id) != speed) VideoPlayers::SetPlaybackSpeed(id, speed);
		if (VideoPlayers::IsLooping(id) != settings.Loop) VideoPlayers::SetLooping(id, settings.Loop);
		if (open && settings.PlayOnAwake) VideoPlayers::Play(id);
		Bind(scene, playback, owner, settings);
		return id;
	}

	uint32_t VideoPlayerSystem::Prepare(Scene& scene, EntityHandle owner) {
		auto& registry = scene.GetRegistry();
		if (!IsEnabled() || !Application::GetIsPlaying() || scene.IsDetached() || scene.IsLifecycleSuspended()
			|| !registry.valid(owner) || registry.all_of<DisabledTag>(owner)) return 0;
		auto* settings = registry.try_get<VideoPlayerComponent>(owner);
		return settings ? Sync(scene, owner, *settings) : 0;
	}

	void VideoPlayerSystem::Update(Scene& scene) {
		if (!Application::GetIsPlaying() || scene.IsDetached() || scene.IsLifecycleSuspended()) return;
		auto view = scene.GetRegistry().view<VideoPlayerComponent>(entt::exclude<DisabledTag>);
		for (auto [owner, settings] : view.each()) Sync(scene, owner, settings);
	}

	void VideoPlayerSystem::Release(Scene& scene, EntityHandle owner) {
		auto it = m_Players.find(owner);
		if (it == m_Players.end()) return;
		Unbind(scene, it->second);
		VideoPlayers::Close(it->second.Id);
		m_Players.erase(it);
	}

	void VideoPlayerSystem::StopAll(Scene& scene) {
		while (!m_Players.empty()) Release(scene, m_Players.begin()->first);
	}

	void VideoPlayerSystem::OnDisable(Scene& scene) {
		StopAll(scene);
	}

	void VideoPlayerSystem::OnDestroy(Scene& scene) {
		auto& registry = scene.GetRegistry();
		registry.on_destroy<VideoPlayerComponent>().disconnect<&VideoPlayerSystem::OnRemoved>(this);
		registry.on_construct<DisabledTag>().disconnect<&VideoPlayerSystem::OnRemoved>(this);
		StopAll(scene);
		m_Scene = nullptr;
	}
}
