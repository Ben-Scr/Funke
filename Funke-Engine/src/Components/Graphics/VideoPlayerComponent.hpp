#pragma once
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"

#include <cstdint>

namespace Funke {
	enum class VideoRenderTarget { Auto, Image, SpriteRenderer, TextureOnly };

	struct FUNKE_API VideoPlayerComponent {
		uint64_t VideoAsset = 0;
		bool PlayOnAwake = true;
		bool Loop = false;
		float Volume = 1.0f;
		float PlaybackSpeed = 1.0f;
		VideoRenderTarget RenderTarget = VideoRenderTarget::Auto;
		EntityHandle Target = entt::null;
	};
}
