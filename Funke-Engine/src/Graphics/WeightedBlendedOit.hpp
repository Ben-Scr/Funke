#pragma once

#include <webgpu/webgpu_cpp.h>

#include <array>
#include <cstdint>
#include <unordered_map>

namespace Funke {

	// Weighted blended order-independent transparency (McGuire & Bavoil 2013) for Renderer3D materials with
	// MaterialTransparency::WeightedBlended. Renderer3D draws those surfaces with the mesh shader's fs_oit into
	// these targets, depth tested against the scene depth; Composite then blends the weighted average over the scene.
	// Engine-internal, main thread.
	class WeightedBlendedOit {
	public:
		static constexpr wgpu::TextureFormat k_AccumFormat = wgpu::TextureFormat::RGBA16Float;
		static constexpr wgpu::TextureFormat k_RevealFormat = wgpu::TextureFormat::R8Unorm;

		struct Targets {
			// Render attachments; multisampled when SampleCount > 1, then resolved into the *Resolve views.
			wgpu::TextureView Accum;
			wgpu::TextureView Reveal;
			wgpu::TextureView AccumResolve;
			wgpu::TextureView RevealResolve;
			wgpu::BindGroup CompositeGroup;
			std::array<wgpu::Texture, 4> Textures;
			uint32_t Width = 0;
			uint32_t Height = 0;
			uint32_t SampleCount = 0;
			uint64_t Bytes = 0;
			uint64_t LastUse = 0;
		};

		// Accumulation targets for a scene target of this size and sample count; nullptr on failure.
		const Targets* Acquire(wgpu::Device device, uint32_t width, uint32_t height, uint32_t sampleCount);
		// Color attachments of the accumulation pass: accum cleared to 0, reveal to 1.
		void FillAttachments(const Targets& targets, wgpu::RenderPassColorAttachment (&out)[2]) const;
		// Blends the accumulated layers over colorView (straight alpha); applies the cached viewport.
		void Composite(wgpu::Device device, wgpu::CommandEncoder encoder, const Targets& targets,
			wgpu::TextureView colorView, wgpu::TextureFormat colorFormat, uint32_t sampleCount);
		// GPU memory of all cached targets.
		uint64_t GetTargetBytes() const;
		void Shutdown();

	private:
		bool EnsureShared(wgpu::Device device);
		wgpu::RenderPipeline GetCompositePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount);

		wgpu::ShaderModule m_Module;
		wgpu::BindGroupLayout m_Layout;
		wgpu::PipelineLayout m_PipelineLayout;
		bool m_SharedAttempted = false;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> m_Pipelines;
		// Two slots: the editor renders its Scene and Game views at different sizes in one frame.
		std::array<Targets, 2> m_Slots{};
		uint64_t m_Use = 0;
	};

}
