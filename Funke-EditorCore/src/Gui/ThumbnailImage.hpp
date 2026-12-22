#pragma once

#include "Graphics/Framebuffer.hpp"
#include "Graphics/TextureManager.hpp"

#include <utility>
#include <vector>

namespace Funke {

	enum class ThumbnailOutput { TextureView, RuntimeTexture };

	// ImGui samples the framebuffer directly. Funke.UI needs a runtime texture UUID.
	// Keep only the resource used by the requesting browser, for the lifetime of its cache entry.
	class ThumbnailImage {
	public:
		ThumbnailImage() = default;
		~ThumbnailImage() { Clear(); }
		ThumbnailImage(const ThumbnailImage&) = delete;
		ThumbnailImage& operator=(const ThumbnailImage&) = delete;

		uint64_t Id() const { return m_Texture ? m_Texture : m_Buffer.GetColorTextureBackendId(); }

		void Set(Framebuffer&& buffer, ThumbnailOutput output) {
			if (output == ThumbnailOutput::TextureView) {
				m_Buffer = std::move(buffer);
				return;
			}
			if (!m_Texture) {
				const int width = buffer.GetWidth(), height = buffer.GetHeight();
				const std::vector<uint8_t> blank(size_t(width) * height * 4);
				m_Texture = TextureManager::CreateRuntimeTexture(width, height, blank.data(), Filter::Bilinear);
			}
			if (m_Texture && !buffer.CopyToRuntimeTexture(m_Texture)) Clear();
		}

		void Clear() {
			if (m_Texture) TextureManager::DestroyRuntimeTexture(std::exchange(m_Texture, 0));
			m_Buffer = Framebuffer{};
		}

	private:
		Framebuffer m_Buffer;
		uint64_t m_Texture = 0;
	};
}
