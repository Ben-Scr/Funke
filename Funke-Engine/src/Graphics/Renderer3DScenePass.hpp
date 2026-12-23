#pragma once

#include "Collections/Color.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"

#include <cstdint>
#include <functional>
#include <vector>

namespace Funke {
	/// Collects a view's draws into its multisampled target and encodes them as one render pass that resolves and
	/// discards the samples. Tile-based GPUs then never move the 4x colour and depth through memory. Whatever reads
	/// or draws into the target outside this class first gets the queued draws encoded with their contents stored.
	class MultisampledScenePass {
	public:
		using Draw = std::function<void(const wgpu::RenderPassEncoder&)>;
		enum class Reads : uint8_t {
			None,
			// The target's own depth, which makes it a read-only attachment.
			Depth = 1 << 0,
			// The colour copy a Flush made.
			ColorCopy = 1 << 1
		};

		// The first encoded pass clears the target. beforeUse runs before anything else draws into it.
		void Begin(const WebGPUBackend::CurrentTargetInfo& target, const Color& clearColor, std::function<void()> beforeUse);
		bool Covers(const WebGPUBackend::CurrentTargetInfo& target) const {
			return m_Target.ColorView && m_Target.ColorView.Get() == target.ColorView.Get();
		}
		// Runs later: everything the draw reads must stay unchanged until the next command submit.
		void Add(const char* label, Draw draw, Reads reads = Reads::None);
		// Encodes the queued draws and stores the samples for a pass that needs them. colorCopy also gets the resolved colour.
		void Flush(const wgpu::TextureView& colorCopy = nullptr);
		// Ends the view. keepDepth: a later pass samples the multisampled depth.
		void Resolve(const wgpu::TextureView& destination, bool keepDepth);

	private:
		struct QueuedDraw {
			const char* Label = nullptr;
			Draw Encode;
			uint32_t X = 0, Y = 0, Width = 0, Height = 0;
			bool HasViewport = false;
			Reads Read = Reads::None;
		};
		void Encode(const wgpu::TextureView& resolve, bool keepColor, bool keepDepth);

		WebGPUBackend::CurrentTargetInfo m_Target;
		std::vector<QueuedDraw> m_Draws;
		Color m_ClearColor;
		bool m_Clear = false;
		bool m_ReadOnlyDepth = false;
	};

	constexpr MultisampledScenePass::Reads operator|(MultisampledScenePass::Reads a, MultisampledScenePass::Reads b) {
		return static_cast<MultisampledScenePass::Reads>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
	}
	constexpr bool Has(MultisampledScenePass::Reads value, MultisampledScenePass::Reads flag) {
		return (static_cast<uint8_t>(value) & static_cast<uint8_t>(flag)) != 0;
	}
} // namespace Funke
