#pragma once

#include "Graphics/Framebuffer.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace Funke {

	struct FramebufferDescription {
		int Width = 0;
		int Height = 0;
		TextureFormat Format = TextureFormat::RGBA16F;
		uint32_t Samples = 1;
		bool Depth = false;

		bool operator==(const FramebufferDescription&) const = default;
	};

	// Reuses render targets between views of different sizes. Reallocating them every frame stalls the driver, so the
	// capacity covers an editor or game with several cameras; sizes nobody asks for any more are released.
	template<size_t Capacity = 4, typename TTarget = Framebuffer>
	class FramebufferCache {
		static_assert(Capacity > 0);
	public:
		// Acquisitions without a use before a target is released, such as the sizes a window had while it was dragged.
		static constexpr uint64_t k_IdleAcquisitions = 256;

		TTarget* Acquire(const FramebufferDescription& description) {
			if (description.Width <= 0 || description.Height <= 0) return nullptr;
			for (auto& entry : m_Entries) {
				if (entry.Value.IsValid() && entry.Description == description) {
					entry.LastUse = ++m_UseCounter;
					ReleaseIdle();
					return &entry.Value;
				}
			}
			auto& entry = *std::min_element(m_Entries.begin(), m_Entries.end(),
				[](const Entry& a, const Entry& b) { return a.LastUse < b.LastUse; });
			if (!entry.Value.Recreate(description.Width, description.Height, description.Format,
				TextureFilter::Linear, description.Samples, description.Depth)) {
				entry.LastUse = 0;
				return nullptr;
			}
			entry.Description = description;
			entry.LastUse = ++m_UseCounter;
			return &entry.Value;
		}

		void Clear() {
			for (auto& entry : m_Entries) {
				entry.Value.Destroy();
				entry.LastUse = 0;
			}
			m_UseCounter = 0;
		}

	private:
		void ReleaseIdle() {
			for (auto& entry : m_Entries) {
				if (entry.LastUse == 0 || m_UseCounter - entry.LastUse <= k_IdleAcquisitions) continue;
				entry.Value.Destroy();
				entry.LastUse = 0;
			}
		}

		struct Entry {
			TTarget Value;
			FramebufferDescription Description;
			uint64_t LastUse = 0;
		};
		std::array<Entry, Capacity> m_Entries;
		uint64_t m_UseCounter = 0;
	};

}
