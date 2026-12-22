#pragma once

#include <cstdint>

// Backend-neutral rendering enums. MUST NOT include backend headers — translation happens in Backend/WebGPUApi.cpp.

namespace Funke {

	enum class PolygonMode : uint8_t {
		Filled = 0,
		Wireframe,
	};

	enum class ClearFlags : uint32_t {
		None  = 0,
		Color = 1u << 0,
		Depth = 1u << 1,
		Stencil = 1u << 2,
	};

	constexpr ClearFlags operator|(ClearFlags a, ClearFlags b) noexcept {
		return static_cast<ClearFlags>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b));
	}
	constexpr ClearFlags operator&(ClearFlags a, ClearFlags b) noexcept {
		return static_cast<ClearFlags>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b));
	}
	constexpr bool HasFlag(ClearFlags value, ClearFlags flag) noexcept {
		return (static_cast<uint32_t>(value) & static_cast<uint32_t>(flag)) != 0;
	}

	enum class TextureFormat : uint8_t {
		RGBA8 = 0,
		R8,
		Depth24Stencil8,
		RGBA16F,
		BGRA8,  // the usual swap-chain format
		RG16F,
	};

	enum class TextureFilter : uint8_t {
		Nearest = 0,
		Linear,
	};

} // namespace Funke
