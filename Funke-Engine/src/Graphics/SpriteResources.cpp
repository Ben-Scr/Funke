#include "pch.hpp"
#include "Graphics/SpriteResources.hpp"

#include "Core/Log.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/SceneSurface2D.hpp"
#include "Graphics/Shader.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <unordered_map>
#include <utility>

// =============================================================================
// WebGPUSpriteResources — implementation. See header for design rationale.
// =============================================================================

namespace Funke::WebGPUSpriteResources {

	namespace {
		// Unit quad in [-0.5, 0.5]². The WGSL sprite shader uses
		// `a_position.xy + 0.5` -> UV mapping (with the Y flip baked
		// into the shader, not the geometry).
		struct QuadVertex {
			float X, Y, Z;
		};
		constexpr QuadVertex k_QuadVerts[] = {
			{ -0.5f, -0.5f, 0.0f },
			{  0.5f, -0.5f, 0.0f },
			{  0.5f,  0.5f, 0.0f },
			{ -0.5f,  0.5f, 0.0f },
		};
		constexpr uint16_t k_QuadIndices[] = { 0, 1, 2, 0, 2, 3 };
		constexpr uint16_t k_QuadWireIndices[] = { 0, 1, 1, 2, 2, 0, 0, 2, 2, 3, 3, 0 };

		uint32_t MakePipelineKey(wgpu::TextureFormat fmt, bool hasDepth, SpritePipelineMode mode, bool depthTest, uint32_t sampleCount,
			SceneSurface2D::Targets surface, SpriteStream stream) {
			return (static_cast<uint32_t>(fmt) << 8) | (stream == SpriteStream::Plain ? 1u << 27 : 0u) | (static_cast<uint32_t>(surface) << 6) | (sampleCount << 3) | (depthTest ? 4u : 0u)
				| (hasDepth ? 1u : 0u)
				| (mode == SpritePipelineMode::Wireframe ? 2u : 0u)
				| (static_cast<uint32_t>(mode) << 28);
		}

		struct Resources {
			std::unique_ptr<Shader> SpriteShader;       // owns the wgpu::ShaderModule via Shader::~Shader
			wgpu::ShaderModule      SpriteModule;       // cached fast-path; same handle Shader holds
			wgpu::Buffer            QuadVertexBuffer;
			wgpu::Buffer            QuadIndexBuffer;
			wgpu::Buffer            QuadWireIndexBuffer;
			wgpu::Buffer            UnmaskedBuffer;
			wgpu::BindGroupLayout   BindGroupLayout;
			wgpu::PipelineLayout    PipelineLayout;
			std::unordered_map<uint32_t, wgpu::RenderPipeline> PipelineCache;
		};

		int        g_RefCount = 0;
		bool       g_Ready    = false;
		Resources  g_Res;

		// ── Helpers ─────────────────────────────────────────────────────────

		wgpu::Buffer CreateInitialisedBuffer(wgpu::Device device, wgpu::BufferUsage usage,
			const void* data, size_t byteSize, const char* label)
		{
			wgpu::BufferDescriptor desc{};
			desc.size  = byteSize;
			desc.usage = usage;
			desc.mappedAtCreation = true;
			desc.label = label;
			wgpu::Buffer buf = device.CreateBuffer(&desc);
			if (!buf) return nullptr;
			void* mapped = buf.GetMappedRange();
			if (!mapped) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources",
					"GetMappedRange returned null for '{}'", label);
				return nullptr;
			}
			std::memcpy(mapped, data, byteSize);
			buf.Unmap();
			return buf;
		}

		wgpu::BindGroupLayout CreateSpriteBindGroupLayout(wgpu::Device device) {
			wgpu::BindGroupLayoutEntry entries[5] = {};

			// Binding 0: viewProj uniform (mat4x4<f32>).
			entries[0].binding    = 0;
			entries[0].visibility = wgpu::ShaderStage::Vertex;
			entries[0].buffer.type           = wgpu::BufferBindingType::Uniform;
			entries[0].buffer.hasDynamicOffset = false;
			entries[0].buffer.minBindingSize = 64;  // mat4x4<f32> = 64 bytes

			// Binding 1: t_albedo (sampled texture).
			entries[1].binding    = 1;
			entries[1].visibility = wgpu::ShaderStage::Fragment;
			entries[1].texture.sampleType    = wgpu::TextureSampleType::Float;
			entries[1].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[1].texture.multisampled  = false;

			// Binding 2: s_albedo (sampler).
			entries[2].binding    = 2;
			entries[2].visibility = wgpu::ShaderStage::Fragment;
			entries[2].sampler.type = wgpu::SamplerBindingType::Filtering;

			// Binding 3/4: optional UI mask texture. Unmasked draws bind the
			// default white texture and keep the per-instance mask flag off.
			entries[3].binding    = 3;
			entries[3].visibility = wgpu::ShaderStage::Fragment;
			entries[3].texture.sampleType    = wgpu::TextureSampleType::Float;
			entries[3].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[3].texture.multisampled  = false;

			entries[4].binding    = 4;
			entries[4].visibility = wgpu::ShaderStage::Fragment;
			entries[4].sampler.type = wgpu::SamplerBindingType::Filtering;

			wgpu::BindGroupLayoutDescriptor desc{};
			desc.entryCount = 5;
			desc.entries    = entries;
			desc.label      = "sprite-bindgroup-layout";
			return device.CreateBindGroupLayout(&desc);
		}

		wgpu::PipelineLayout CreateSpritePipelineLayout(wgpu::Device device,
			wgpu::BindGroupLayout bgl)
		{
			wgpu::BindGroupLayout bgls[1] = { bgl };
			wgpu::PipelineLayoutDescriptor desc{};
			desc.bindGroupLayoutCount = 1;
			desc.bindGroupLayouts     = bgls;
			desc.label                = "sprite-pipeline-layout";
			return device.CreatePipelineLayout(&desc);
		}

		wgpu::RenderPipeline CreateSpritePipeline(wgpu::Device device,
			wgpu::ShaderModule module, wgpu::PipelineLayout layout,
			wgpu::TextureFormat colorFormat, bool hasDepth, SpritePipelineMode mode, bool depthTest, uint32_t sampleCount,
			SceneSurface2D::Targets surface, SpriteStream stream)
		{
			const bool plain = stream == SpriteStream::Plain;
			static_assert(offsetof(SpriteInstance, Uv) == offsetof(PlainSpriteInstance, Uv) && offsetof(SpriteInstance, MaskRect) == sizeof(PlainSpriteInstance));
			wgpu::VertexAttribute vertexAttrs[1] = {};
			vertexAttrs[0].format         = wgpu::VertexFormat::Float32x3;
			vertexAttrs[0].offset         = 0;
			vertexAttrs[0].shaderLocation = 0;

			wgpu::VertexAttribute instanceAttrs[8] = {};
			instanceAttrs[0].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[0].offset         = 0;
			instanceAttrs[0].shaderLocation = 1;
			instanceAttrs[1].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[1].offset         = 16;
			instanceAttrs[1].shaderLocation = 2;
			instanceAttrs[2].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[2].offset         = 32;
			instanceAttrs[2].shaderLocation = 3;
			instanceAttrs[3].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[3].offset         = 48;
			instanceAttrs[3].shaderLocation = 4;
			instanceAttrs[4].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[4].offset         = 64;
			instanceAttrs[4].shaderLocation = 5;
			instanceAttrs[5].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[5].offset         = 80;
			instanceAttrs[5].shaderLocation = 6;
			instanceAttrs[6].format         = wgpu::VertexFormat::Float32x4;
			instanceAttrs[6].offset         = 96;
			instanceAttrs[6].shaderLocation = 7;
			instanceAttrs[7].format         = wgpu::VertexFormat::Uint32x4;
			instanceAttrs[7].offset         = offsetof(SpriteInstance, MaskSlice);
			instanceAttrs[7].shaderLocation = 8;

			wgpu::VertexBufferLayout buffers[2] = {};
			buffers[0].arrayStride    = sizeof(QuadVertex);
			buffers[0].stepMode       = wgpu::VertexStepMode::Vertex;
			buffers[0].attributeCount = 1;
			buffers[0].attributes     = vertexAttrs;

			buffers[1].arrayStride    = plain ? sizeof(PlainSpriteInstance) : sizeof(SpriteInstance);
			buffers[1].stepMode       = wgpu::VertexStepMode::Instance;
			buffers[1].attributeCount = plain ? 4 : 8;
			buffers[1].attributes     = instanceAttrs;

			// Alpha-blended colour target — engine default for sprites and UI.
			wgpu::BlendState blend{};
			blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
			blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.color.operation = wgpu::BlendOperation::Add;
			blend.alpha.srcFactor = wgpu::BlendFactor::One;
			blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			blend.alpha.operation = wgpu::BlendOperation::Add;

			// Blend modes take premultiplied color (fs_premul): add, multiply (dst * src) and screen (1 - (1-src)(1-dst)).
			const bool premul = mode == SpritePipelineMode::Additive || mode == SpritePipelineMode::Multiply || mode == SpritePipelineMode::Screen
				|| mode == SpritePipelineMode::Lighten;
			if (mode == SpritePipelineMode::Additive) {
				blend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::One };
				blend.alpha = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Zero, wgpu::BlendFactor::One };
			} else if (mode == SpritePipelineMode::Multiply) {
				blend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Dst, wgpu::BlendFactor::OneMinusSrcAlpha };
				blend.alpha = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Zero, wgpu::BlendFactor::One };
			} else if (mode == SpritePipelineMode::Screen) {
				blend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrc };
				blend.alpha = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Zero, wgpu::BlendFactor::One };
			} else if (mode == SpritePipelineMode::Darken || mode == SpritePipelineMode::Lighten) {
				// Min and max ignore the factors: darken takes white where transparent (fs_darken), lighten black.
				blend.color = { mode == SpritePipelineMode::Darken ? wgpu::BlendOperation::Min : wgpu::BlendOperation::Max,
					wgpu::BlendFactor::One, wgpu::BlendFactor::One };
				blend.alpha = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Zero, wgpu::BlendFactor::One };
			}

			wgpu::ColorTargetState colorTarget{};
			colorTarget.format    = colorFormat;
			// Wireframe MUST use nullptr blend: a forced (0,0,0,1) line blended against the filled pass would mask out nearby sprites via dst*0.
			colorTarget.blend     = mode == SpritePipelineMode::Wireframe ? nullptr : &blend;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			// fs_wire_main returns solid opaque black; mutating the shared instance buffer at submit time aliased filled-pass data and rendered entire sprites black.
			wgpu::FragmentState fragState{};
			fragState.module        = module;
			fragState.entryPoint    = mode == SpritePipelineMode::Wireframe ? "fs_wire_main" : premul ? "fs_premul"
				: mode == SpritePipelineMode::Darken ? "fs_darken" : plain ? "fs_plain" : "fs_main";
			FNK_CORE_ASSERT(!plain || mode == SpritePipelineMode::Filled || mode == SpritePipelineMode::Wireframe,
				FunkeErrorCode::InvalidArgument, "Blend modes have no plain sprite shader");
			fragState.targetCount   = 1;
			fragState.targets       = &colorTarget;
			wgpu::ColorTargetState surfaceTargets[SceneSurface2D::k_MaxColorTargets];
			if (surface != SceneSurface2D::Targets::None && mode == SpritePipelineMode::Filled) {
				MakeSurfaceTargets(&blend, surfaceTargets);
				surfaceTargets[0].format = colorFormat;
				fragState.entryPoint  = surface == SceneSurface2D::Targets::TagsAndNormals ? "fs_surface_normals"
					: plain ? "fs_surface_plain" : "fs_surface";
				fragState.targetCount = SceneSurface2D::ColorTargetCount(surface);
				fragState.targets     = surfaceTargets;
			}

			wgpu::PrimitiveState prim{};
			prim.topology         = mode == SpritePipelineMode::Wireframe
				? wgpu::PrimitiveTopology::LineList
				: wgpu::PrimitiveTopology::TriangleList;
			prim.stripIndexFormat = wgpu::IndexFormat::Undefined;
			prim.frontFace        = wgpu::FrontFace::CCW;
			prim.cullMode         = wgpu::CullMode::None;  // 2D quads, no culling

			wgpu::DepthStencilState depthState{};
			if (hasDepth) {
				depthState.format            = wgpu::TextureFormat::Depth24PlusStencil8;
				depthState.depthWriteEnabled = false;  // sprites don't write depth
				depthState.depthCompare      = depthTest ? wgpu::CompareFunction::LessEqual : wgpu::CompareFunction::Always;
				// Stencil left at defaults (Always / Keep) — no stencil work in Stage 4.
			}

			wgpu::RenderPipelineDescriptor desc{};
			desc.label  = mode == SpritePipelineMode::Wireframe ? "sprite-wire-pipeline" : "sprite-pipeline";
			desc.layout = layout;

			desc.vertex.module      = module;
			desc.vertex.entryPoint  = plain ? "vs_plain" : "vs_main";
			desc.vertex.bufferCount = 2;
			desc.vertex.buffers     = buffers;

			desc.fragment = &fragState;
			desc.primitive = prim;
			desc.depthStencil = hasDepth ? &depthState : nullptr;

			desc.multisample.count = sampleCount;
			desc.multisample.mask  = 0xFFFFFFFF;

			return device.CreateRenderPipeline(&desc);
		}

		// ── Build / destroy --------------------------------------------------
		bool BuildResources() {
			if (!WebGPUBackend::IsInitialized()) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources",
					"Acquire called before WebGPU backend initialized");
				return false;
			}
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return false;

			// Shader — passes "SpriteShader.vs" -> stem "sprite",
			// resolved by Shader.cpp via its built-in WGSL registry.
			g_Res.SpriteShader = std::make_unique<Shader>(
				std::string("FunkeAssets/Shaders/SpriteShader.vs"),
				std::string("FunkeAssets/Shaders/SpriteShader.fs"));
			if (!g_Res.SpriteShader || !g_Res.SpriteShader->IsValid()) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources",
					"Sprite shader failed to load — sprite + UI submit paths disabled");
				return false;
			}
			const auto lookup = WebGPUBackend::LookupShader(g_Res.SpriteShader->GetHandle());
			if (!lookup.Valid) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources",
					"Sprite shader has no module in WebGPUBackend pool");
				return false;
			}
			g_Res.SpriteModule = lookup.Module;

			g_Res.QuadVertexBuffer = CreateInitialisedBuffer(
				device, wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst,
				k_QuadVerts, sizeof(k_QuadVerts), "sprite-quad-vbo");
			if (!g_Res.QuadVertexBuffer) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources", "Failed to create quad VBO");
				return false;
			}

			g_Res.QuadIndexBuffer = CreateInitialisedBuffer(
				device, wgpu::BufferUsage::Index | wgpu::BufferUsage::CopyDst,
				k_QuadIndices, sizeof(k_QuadIndices), "sprite-quad-ibo");
			if (!g_Res.QuadIndexBuffer) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources", "Failed to create quad IBO");
				return false;
			}

			g_Res.QuadWireIndexBuffer = CreateInitialisedBuffer(
				device, wgpu::BufferUsage::Index | wgpu::BufferUsage::CopyDst,
				k_QuadWireIndices, sizeof(k_QuadWireIndices), "sprite-quad-wire-ibo");
			if (!g_Res.QuadWireIndexBuffer) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources", "Failed to create quad wire IBO");
				return false;
			}

			static constexpr float k_Unmasked[16] = { 0, 0, 0, 0,  0, 0, 1, 0,  0, 0, 1, 1,  0, 0, 0, 0 };
			static_assert(sizeof(k_Unmasked) == sizeof(SpriteInstance) - sizeof(PlainSpriteInstance));
			g_Res.UnmaskedBuffer = CreateInitialisedBuffer(device, wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst,
				k_Unmasked, sizeof(k_Unmasked), "sprite-unmasked-vbo");
			if (!g_Res.UnmaskedBuffer) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources", "Failed to create the unmasked sprite buffer");
				return false;
			}

			g_Res.BindGroupLayout = CreateSpriteBindGroupLayout(device);
			if (!g_Res.BindGroupLayout) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources", "Failed to create bind group layout");
				return false;
			}
			g_Res.PipelineLayout = CreateSpritePipelineLayout(device, g_Res.BindGroupLayout);
			if (!g_Res.PipelineLayout) {
				FNK_CORE_ERROR_TAG("WebGPUSpriteResources", "Failed to create pipeline layout");
				return false;
			}

			return true;
		}

		void DestroyResources() {
			g_Res.PipelineCache.clear();
			g_Res.PipelineLayout    = nullptr;
			g_Res.BindGroupLayout   = nullptr;
			g_Res.UnmaskedBuffer    = nullptr;
			g_Res.QuadWireIndexBuffer = nullptr;
			g_Res.QuadIndexBuffer   = nullptr;
			g_Res.QuadVertexBuffer  = nullptr;
			g_Res.SpriteModule      = nullptr;
			g_Res.SpriteShader.reset();
		}
	}

	// ── Public API ──────────────────────────────────────────────────────────

	bool Acquire() {
		if (g_RefCount++ == 0) {
			g_Ready = BuildResources();
			if (!g_Ready) {
				DestroyResources();
				--g_RefCount;
			}
		}
		return g_Ready;
	}

	void Release() {
		if (g_RefCount == 0) return;
		if (--g_RefCount == 0) {
			DestroyResources();
			g_Ready = false;
		}
	}

	bool IsReady() { return g_Ready; }

	wgpu::ShaderModule    GetSpriteModule()    { return g_Res.SpriteModule; }
	wgpu::Buffer          GetQuadVertexBuffer(){ return g_Res.QuadVertexBuffer; }
	wgpu::Buffer          GetQuadIndexBuffer(SpritePipelineMode mode) {
		return mode == SpritePipelineMode::Wireframe ? g_Res.QuadWireIndexBuffer : g_Res.QuadIndexBuffer;
	}
	std::uint32_t GetQuadIndexCount(SpritePipelineMode mode) {
		return mode == SpritePipelineMode::Wireframe
			? static_cast<std::uint32_t>(std::size(k_QuadWireIndices))
			: static_cast<std::uint32_t>(std::size(k_QuadIndices));
	}
	wgpu::Buffer          GetUnmaskedBuffer()  { return g_Res.UnmaskedBuffer; }
	wgpu::BindGroupLayout GetBindGroupLayout() { return g_Res.BindGroupLayout; }
	wgpu::PipelineLayout  GetPipelineLayout()  { return g_Res.PipelineLayout; }

	void MakeSurfaceTargets(const wgpu::BlendState* blend, wgpu::ColorTargetState (&targets)[SceneSurface2D::k_MaxColorTargets]) {
		// Blend states must outlive pipeline creation; these never change.
		static const wgpu::BlendState s_Replace = [] {
			wgpu::BlendState state{};
			state.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
			state.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			state.color.operation = wgpu::BlendOperation::Add;
			state.alpha.srcFactor = wgpu::BlendFactor::One;
			state.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
			state.alpha.operation = wgpu::BlendOperation::Add;
			return state;
		}();
		targets[0] = {};
		targets[0].blend = blend;
		targets[0].writeMask = wgpu::ColorWriteMask::All;
		targets[1] = targets[0];
		static_assert(SceneSurface2D::k_EmissionFormat == TextureFormat::RGBA16F && SceneSurface2D::k_GroupsFormat == TextureFormat::RGBA8
			&& SceneSurface2D::k_NormalFormat == TextureFormat::RG16F);
		targets[1].format = wgpu::TextureFormat::RGBA16Float;
		targets[2] = {};
		targets[2].format = wgpu::TextureFormat::RGBA8Unorm;
		targets[2].blend = &s_Replace;
		targets[2].writeMask = wgpu::ColorWriteMask::All;
		targets[3] = targets[2];
		targets[3].format = wgpu::TextureFormat::RG16Float;
	}

	wgpu::RenderPipeline GetSpritePipeline(wgpu::TextureFormat colorFormat, bool hasDepth, SpritePipelineMode mode, bool depthTest, uint32_t sampleCount,
		SceneSurface2D::Targets surface, SpriteStream stream) {
		if (!g_Ready) return nullptr;

		const uint32_t key = MakePipelineKey(colorFormat, hasDepth, mode, depthTest, sampleCount, surface, stream);
		auto it = g_Res.PipelineCache.find(key);
		if (it != g_Res.PipelineCache.end()) return it->second;

		wgpu::Device device = WebGPUBackend::GetDevice();
		if (!device) return nullptr;

		wgpu::RenderPipeline pipeline = CreateSpritePipeline(
			device, g_Res.SpriteModule, g_Res.PipelineLayout, colorFormat, hasDepth, mode, depthTest, sampleCount, surface, stream);
		if (!pipeline) {
			FNK_CORE_ERROR_TAG("WebGPUSpriteResources",
				"Failed to create pipeline for color format {} (hasDepth={})",
				static_cast<int>(colorFormat), hasDepth);
			return nullptr;
		}
		g_Res.PipelineCache.emplace(key, pipeline);
		return pipeline;
	}

	std::vector<SpriteTextureMask>& WorldTextureMasks() {
		static std::vector<SpriteTextureMask> masks;
		return masks;
	}

	namespace {
	template <class Gpu>
	void EncodeQuad(const Instance44& src, Gpu& dst) {
		// Copy packed fields as units. MSVC otherwise emits a scalar load/store per float.
		static_assert(sizeof(Vec2) == sizeof(dst.Pos) && sizeof(Color) == sizeof(dst.Color));
		static_assert(offsetof(SpriteUVRect, IsFullTexture) == sizeof(dst.Uv));
		std::memcpy(dst.Pos, &src.Position, sizeof(dst.Pos));
		std::memcpy(dst.Scale, &src.Scale, sizeof(dst.Scale));
		std::memcpy(dst.Color, &src.Color, sizeof(dst.Color));
		// Raw radians forwarded to GPU so the shader computes sin/cos per-vertex; removed the per-instance std::sin+std::cos pair that dominated this hot loop.
		dst.Rot[0] = src.Rotation;
		dst.Rot[1] = src.Shear;
		dst.Rot[2] = src.UvShear;
		// Negative: 1 marks a UI arc. A float holds every 24-bit tag exactly.
		dst.Rot[3] = -static_cast<float>(src.SurfaceTag & SceneSurface2D::k_MaxTag);
		std::memcpy(dst.Uv, &src.UvRect, sizeof(dst.Uv));
	}

	void ClearMask(SpriteInstance& dst);

	void EncodeMask(const SpriteTextureMask& mask, SpriteInstance& dst) {
		const float width = mask.RectMax.x - mask.RectMin.x;
		const float height = mask.RectMax.y - mask.RectMin.y;
		if (width <= 0.0f || height <= 0.0f) {
			ClearMask(dst);
			return;
		}
		dst.MaskRect[0] = mask.RectMin.x;
		dst.MaskRect[1] = mask.RectMin.y;
		dst.MaskRect[2] = 1.0f / width;
		dst.MaskRect[3] = 1.0f / height;
		dst.MaskRot[0] = mask.Pivot.x;
		dst.MaskRot[1] = mask.Pivot.y;
		dst.MaskRot[2] = std::cos(-mask.Rotation);
		dst.MaskRot[3] = std::sin(-mask.Rotation);
		std::memcpy(dst.MaskUv, &mask.UvRect, sizeof(dst.MaskUv));
		std::memcpy(dst.MaskSlice, mask.Slice.Packed, sizeof(dst.MaskSlice));
	}

	void ClearMask(SpriteInstance& dst) {
		static constexpr float identityRotation[] = { 0, 0, 1, 0 };
		static constexpr float fullTexture[] = { 0, 0, 1, 1 };
		std::memset(dst.MaskRect, 0, sizeof(dst.MaskRect));
		std::memcpy(dst.MaskRot, identityRotation, sizeof(dst.MaskRot));
		std::memcpy(dst.MaskUv, fullTexture, sizeof(dst.MaskUv));
		std::memset(dst.MaskSlice, 0, sizeof(dst.MaskSlice));
	}
	}

	void EncodeInstance44(const Instance44& src, PlainSpriteInstance& dst) {
		EncodeQuad(src, dst);
	}

	void EncodeInstance44(const Instance44& src, SpriteInstance& dst) {
		EncodeQuad(src, dst);
		if (const SpriteTextureMask* mask = FindWorldTextureMask(src)) {
			EncodeMask(*mask, dst);
			return;
		}
		ClearMask(dst);
		dst.MaskSlice[0] = src.HasNormalMap ? 1u : 0u;
	}

	void EncodeInstance44(const GuiInstance& src, SpriteInstance& dst) {
		EncodeQuad(src, dst);
		if (src.Arc.HalfWidth > 0.0f) {
			// Arcs have no texture: the UV and shear slots carry their shape. A float holds 24 bits exactly.
			dst.Rot[1] = static_cast<float>(src.Arc.EndColor >> 8);
			dst.Rot[2] = std::round(static_cast<float>(src.Arc.EndColor & 255u) * src.Arc.EndAlpha) + std::clamp(src.Arc.Lead, 0.0f, 0.999f);
			dst.Rot[3] = 1.0f;
			dst.Uv[0] = src.Arc.Radius;
			dst.Uv[1] = src.Arc.HalfWidth;
			dst.Uv[2] = src.Arc.Sweep;
			dst.Uv[3] = src.Arc.Span;
		}
		if (src.HasTextureMask) {
			EncodeMask({ src.MaskTextureHandle, src.MaskUvRect, src.MaskRectMin, src.MaskRectMax, src.MaskPivot, src.MaskRotation, src.MaskSlice }, dst);
			return;
		}
		ClearMask(dst);
	}

}  // namespace Funke::WebGPUSpriteResources
