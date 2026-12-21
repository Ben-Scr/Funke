#pragma once
#include "Graphics/TextureHandle.hpp"

namespace Funke {
	// Borrowed from a scene player. ECS moves transfer the binding, copies start unbound.
	struct VideoTexture {
		TextureHandle Handle;

		VideoTexture() = default;
		VideoTexture(VideoTexture&&) = default;
		VideoTexture& operator=(VideoTexture&&) = default;
		VideoTexture(const VideoTexture&) {}
		VideoTexture& operator=(const VideoTexture&) {
			Handle = {};
			return *this;
		}
	};
}
