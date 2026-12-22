#pragma once
#include "Graphics/Text/TextRenderer.hpp"
#include "Graphics/TextureHandle.hpp"

#include <webgpu/webgpu_cpp.h>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Funke {
	struct ScissorPx { uint32_t X = 0, Y = 0, W = 0, H = 0; bool Valid = false; };

	// Text draws that a caller records into a render pass of its own, next to its other draws. The buffers live as
	// long as the batch, so a caller whose text did not change can record the same runs again without an upload.
	struct TextBatch {
		struct BindGroupKey {
			unsigned AtlasId = 0;
			uint64_t MaskPoolId = 0;
			bool operator==(const BindGroupKey&) const = default;
		};
		struct BindGroupKeyHash {
			size_t operator()(const BindGroupKey& key) const noexcept {
				const uint64_t mixed = static_cast<uint64_t>(key.AtlasId)
					^ (key.MaskPoolId + 0x9e3779b97f4a7c15ull
						+ (static_cast<uint64_t>(key.AtlasId) << 6)
						+ (static_cast<uint64_t>(key.AtlasId) >> 2));
				return static_cast<size_t>(mixed);
			}
		};
		// Views/sampler are kept so a recycled atlas id or mask pool slot is detected and rebuilt.
		struct CachedBindGroup {
			wgpu::BindGroup   Group;
			wgpu::TextureView AtlasView;
			wgpu::TextureView MaskView;
			wgpu::Sampler     MaskSampler;
		};
		struct Run {
			unsigned AtlasId = 0;
			TextureHandle MaskTextureHandle{};
			int      SortingLayer = 0;
			int16_t  SortingOrder = 0;
			bool     HasClip = false;
			Vec2     ClipMin{};
			Vec2     ClipMax{};
			size_t   VertexStart = 0;
			size_t   VertexCount = 0;
			// What it covers (x0, y0, x1, y1) in the commands' units, within its clip.
			glm::vec4 Box{ 0.0f };
			// Null when there is nothing to draw: the atlas is gone or the clip is outside the target.
			wgpu::BindGroup Group;
			// Set with HasClip.
			ScissorPx Scissor{};
		};

		wgpu::Buffer IndexBuffer;
		wgpu::Buffer VertexBuffer;
		uint32_t     VertexBufferCapacityBytes = 0;
		wgpu::Buffer UniformBuffer;
		std::unordered_map<BindGroupKey, CachedBindGroup, BindGroupKeyHash> BindGroups;
		wgpu::RenderPipeline Pipeline;
		std::vector<TextVertex> Vertices;
		std::vector<Run> Runs;
	};
}
