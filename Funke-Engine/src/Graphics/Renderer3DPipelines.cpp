#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/SurfacePick3D.hpp"

namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		void SetAttribute(wgpu::VertexAttribute& attribute, wgpu::VertexFormat format, uint64_t offset, uint32_t location) {
			attribute.format = format;
			attribute.offset = offset;
			attribute.shaderLocation = location;
		}

		// Vertex streams of the "mesh" WGSL and custom mesh shaders: MeshVertex in slot 0, MeshInstance in slot 1.
		struct MeshVertexStreams {
			wgpu::VertexAttribute VertexAttributes[4] = {};
			wgpu::VertexAttribute InstanceAttributes[k_InstanceVec4Count + 1] = {};
			wgpu::VertexBufferLayout Buffers[2] = {};

			MeshVertexStreams() {
				SetAttribute(VertexAttributes[0], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Position), 0);
				SetAttribute(VertexAttributes[1], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Normal), 1);
				SetAttribute(VertexAttributes[2], wgpu::VertexFormat::Float32x2, offsetof(MeshVertex, UV), 2);
				SetAttribute(VertexAttributes[3], wgpu::VertexFormat::Float32x4, offsetof(MeshVertex, Tangent), 14);
				for (uint32_t i = 0; i < k_InstanceVec4Count; ++i) {
					SetAttribute(InstanceAttributes[i], wgpu::VertexFormat::Float32x4, static_cast<uint64_t>(i) * 16u, 3u + i);
				}
				Buffers[0].arrayStride = sizeof(MeshVertex);
				Buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
				Buffers[0].attributeCount = 4;
				Buffers[0].attributes = VertexAttributes;
				Buffers[1].arrayStride = sizeof(MeshInstance);
				Buffers[1].stepMode = wgpu::VertexStepMode::Instance;
				Buffers[1].attributeCount = k_InstanceVec4Count;
				Buffers[1].attributes = InstanceAttributes;
			}
			explicit MeshVertexStreams(const ShaderDescription& description) : MeshVertexStreams() {
				Buffers[1].attributeCount = FillCustomInstanceAttributes(InstanceAttributes, description);
			}
			// Buffers point into this object.
			MeshVertexStreams(const MeshVertexStreams&) = delete;
			MeshVertexStreams& operator=(const MeshVertexStreams&) = delete;
		};

		// More would take the processor cores the game needs on a phone.
		constexpr size_t k_MaxBackgroundPipelines = 2;

		// Cache key of a pipeline that draws into the scene target; variant tells apart pipelines of one kind.
		// Matches a pass with a depth attachment without testing or writing it.
		wgpu::DepthStencilState UntestedDepth() {
			wgpu::DepthStencilState state{};
			state.format = k_DepthFormat;
			state.depthWriteEnabled = wgpu::OptionalBool::False;
			state.depthCompare = wgpu::CompareFunction::Always;
			return state;
		}

		uint64_t ScenePipelineKey(wgpu::TextureFormat colorFormat, uint32_t sampleCount, uint64_t variant = 0) {
			return static_cast<uint64_t>(static_cast<uint32_t>(colorFormat)) | (static_cast<uint64_t>(sampleCount & 0xFFu) << 32)
				| (variant << 40);
		}
	}

	// Transparent: straight-alpha blending, depth tested but not written so later transparent surfaces still show.
	// BackFaces culls front faces; WeightedBlended renders fs_oit into the WeightedBlendedOit formats (colorFormat unused).
	wgpu::RenderPipeline Renderer3D::GpuState::GetMeshPipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool transparent, bool doubleSided,
		MeshPass meshPass) {
		const bool outline = meshPass == MeshPass::Outline;
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount, (transparent ? 1u : 0u) | (doubleSided ? 2u : 0u)
			| (static_cast<uint64_t>(meshPass) << 2));
		if (outline) {
			if (auto it = MeshPipelines.find(key); it != MeshPipelines.end()) return it->second;
		}
		else if (auto ready = FindLitPipeline(MeshPipelines, key, false)) return *ready;

		MeshVertexStreams streams;
		const bool solid = meshPass == MeshPass::Solid;
		if (solid) {
			streams.Buffers[0].attributeCount = 2;  // position and normal
			streams.Buffers[1].attributeCount = k_InstanceVec4Count - 1;  // no UV transform
		}
		const bool oit = meshPass == MeshPass::WeightedBlended;

		wgpu::BlendState blend{};
		blend.color.operation = wgpu::BlendOperation::Add;
		blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
		blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
		// Keeps the target's alpha opaque: the editor composites its viewport texture with ImGui.
		blend.alpha.operation = wgpu::BlendOperation::Add;
		blend.alpha.srcFactor = wgpu::BlendFactor::One;
		blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;
		if (transparent) colorTarget.blend = &blend;

		// Weighted blended: weighted sums add up; reveal keeps the product of (1 - alpha).
		wgpu::BlendState accumBlend{};
		accumBlend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::One };
		accumBlend.alpha = accumBlend.color;
		wgpu::BlendState revealBlend{};
		revealBlend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::Zero, wgpu::BlendFactor::OneMinusSrc };
		revealBlend.alpha = revealBlend.color;
		wgpu::ColorTargetState oitTargets[2] = {};
		oitTargets[0].format = WeightedBlendedOit::k_AccumFormat;
		oitTargets[0].writeMask = wgpu::ColorWriteMask::All;
		oitTargets[0].blend = &accumBlend;
		oitTargets[1].format = WeightedBlendedOit::k_RevealFormat;
		oitTargets[1].writeMask = wgpu::ColorWriteMask::All;
		oitTargets[1].blend = &revealBlend;

		wgpu::FragmentState fragment{};
		fragment.module = MeshModule;
		fragment.entryPoint = oit ? "fs_oit" : outline ? "fs_outline" : solid ? "fs_solid"
			: meshPass == MeshPass::Cutout ? "fs_cutout" : "fs_main";
		fragment.targetCount = oit ? 2 : 1;
		fragment.targets = oit ? oitTargets : &colorTarget;

		wgpu::DepthStencilState depth{};
		depth.format = k_DepthFormat;
		depth.depthWriteEnabled = !transparent && !outline;
		depth.depthCompare = outline ? wgpu::CompareFunction::LessEqual : wgpu::CompareFunction::Less;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = oit ? "renderer3d-mesh-oit-pipeline"
			: meshPass == MeshPass::BackFaces ? "renderer3d-mesh-backfaces-pipeline"
			: transparent ? "renderer3d-mesh-transparent-pipeline" : "renderer3d-mesh-pipeline";
		desc.layout = MeshPipelineLayout;
		desc.vertex.module = MeshModule;
		desc.vertex.entryPoint = solid ? "vs_solid" : "vs_main";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = streams.Buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.frontFace = wgpu::FrontFace::CCW;
		desc.primitive.cullMode = meshPass == MeshPass::BackFaces ? wgpu::CullMode::Front
			: doubleSided ? wgpu::CullMode::None : wgpu::CullMode::Back;
		desc.depthStencil = &depth;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;

		if (!outline) return CreateLitPipeline(MeshPipelines, key, desc, fragment, nullptr);
		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		if (pipeline) MeshPipelines.emplace(key, pipeline);
		return pipeline;
	}

	std::optional<wgpu::RenderPipeline> Renderer3D::GpuState::FindLitPipeline(const std::unordered_map<uint64_t, wgpu::RenderPipeline>& general,
		uint64_t key, bool custom) const {
		const auto found = general.find(key);
#if defined(FNK_PLATFORM_WEB)
		// Web validates the general custom pipeline once, without a background specialization.
		if (custom && found != general.end()) return found->second;
#endif
		if (Features != MeshFeature_All) {
			const auto special = FeaturePipelines.find({ key, Features, custom });
			if (special != FeaturePipelines.end() && special->second) return special->second;
			if (special == FeaturePipelines.end() && found != general.end() && found->second
				&& BackgroundPipelines.PendingCount() < k_MaxBackgroundPipelines) return std::nullopt;
		}
		if (found == general.end()) return std::nullopt;
		return found->second;
	}

	wgpu::RenderPipeline Renderer3D::GpuState::CreateLitPipeline(std::unordered_map<uint64_t, wgpu::RenderPipeline>& general, uint64_t key,
		const wgpu::RenderPipelineDescriptor& desc, wgpu::FragmentState& fragment, const CustomShaderProgram* program) {
		const wgpu::Device device = WebGPUBackend::GetDevice();
		const wgpu::ConstantEntry features{ .key = "fnk_features", .value = double(Features) };
		const FeaturePipelineKey featureKey{ key, Features, program != nullptr };
#if defined(FNK_PLATFORM_WEB)
		if (program) return CreateCustomPipeline(general, key, desc, *program);
#endif
		if (Features != MeshFeature_All && !FeaturePipelines.contains(featureKey)) {
			// Old shader versions and light setups leave entries behind; the live ones come back in the background.
			if (FeaturePipelines.size() > 512) FeaturePipelines.clear();
			fragment.constantCount = 1;
			fragment.constants = &features;
			const auto store = [this, featureKey](wgpu::RenderPipeline created, const std::string& error) {
				++g_PipelineCreations;
				if (!created) FNK_CORE_WARN_TAG("Renderer3D", "A mesh pipeline for the lighting paths {:#x} could not be created: {}", featureKey.Features, error);
				FeaturePipelines.insert_or_assign(featureKey, std::move(created));
			};
			if (const auto found = general.find(key); found != general.end()) {
				// Drawing with the general pipeline meanwhile looks the same, so the frame does not wait.
				if (BackgroundPipelines.Add(device, desc, store)) FeaturePipelines.emplace(featureKey, nullptr);
				return found->second;
			}
			if (Batch) {
				Batch->Add(device, desc, store);
				return nullptr;
			}
#if defined(FNK_PLATFORM_WEB)
			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
#else
			wgpu::RenderPipeline pipeline = program ? CustomShaderGpu::CreatePipeline(desc, *program) : device.CreateRenderPipeline(&desc);
#endif
			++g_PipelineCreations;
			FeaturePipelines.insert_or_assign(featureKey, pipeline);
			return pipeline;
		}
		if (Batch == &BackgroundPipelines) {
			// The program may be gone when this finishes.
			Batch->Add(device, desc, [&general, key](wgpu::RenderPipeline created, const std::string& error) {
				++g_PipelineCreations;
				if (!created) FNK_CORE_WARN_TAG("Renderer3D", "A mesh pipeline could not be created: {}", error);
				general.emplace(key, std::move(created));
			});
			return nullptr;
		}
		if (program) return CreateCustomPipeline(general, key, desc, *program);
		if (Batch) {
			Batch->Add(device, desc, [&general, key](wgpu::RenderPipeline created, const std::string& error) {
				++g_PipelineCreations;
				if (created) general.emplace(key, std::move(created));
				else FNK_CORE_ERROR_TAG("Renderer3D", "A mesh pipeline could not be created: {}", error);
			});
			return nullptr;
		}
		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		if (pipeline) general.emplace(key, pipeline);
		return pipeline;
	}

	// Editor wireframe: the mesh streams as black lines over MeshBuffers::WireIndices. Group 0 only.
	wgpu::RenderPipeline Renderer3D::GpuState::GetWirePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount) {
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount);
		if (auto it = WirePipelines.find(key); it != WirePipelines.end()) return it->second;
		if (!WirePipelineLayout) return nullptr;

		const MeshVertexStreams streams;

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;

		wgpu::FragmentState fragment{};
		fragment.module = MeshModule;
		fragment.entryPoint = "fs_wire";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::DepthStencilState depth{};
		depth.format = k_DepthFormat;
		depth.depthWriteEnabled = true;
		depth.depthCompare = wgpu::CompareFunction::LessEqual;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-wire-pipeline";
		desc.layout = WirePipelineLayout;
		desc.vertex.module = MeshModule;
		desc.vertex.entryPoint = "vs_wire";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = streams.Buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::LineList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.depthStencil = &depth;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;

		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		if (pipeline) WirePipelines.emplace(key, pipeline);
		return pipeline;
	}

	// User shader: same vertex streams as "mesh", group 0 = frame, group 1 = the shader's globals/properties/textures.
	wgpu::RenderPipeline Renderer3D::GpuState::GetCustomPipeline(wgpu::TextureFormat colorFormat, uint32_t sampleCount, const CustomShaderProgram& program, bool outline) {
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount, (program.Id << 1) | (outline ? 1u : 0u));
		if (outline) {
			if (auto it = CustomPipelines.find(key); it != CustomPipelines.end()) return it->second;
		}
		else if (auto ready = FindLitPipeline(CustomPipelines, key, true)) return *ready;
		// Recompiles leave old ids behind; rebuilding the few live ones is cheap.
		if (CustomPipelines.size() > 128) CustomPipelines.clear();

		const ShaderDescription& description = program.Description;
		wgpu::BindGroupLayout customLayout = CustomBindings.GetLayout(description);
		if (!customLayout) return nullptr;
		const wgpu::PipelineLayout layout = GetCustomColorPipelineLayout(description, customLayout);

		const MeshVertexStreams streams(description);

		const wgpu::BlendState blend = CustomShaderGpu::MakeBlendState(description.Blend);
		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;
		if (!outline && description.Blend != ShaderBlend::Opaque) colorTarget.blend = &blend;

		wgpu::FragmentState fragment{};
		fragment.module = program.Module;
		fragment.entryPoint = outline ? "fs_outline" : "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::DepthStencilState depth{};
		depth.format = k_DepthFormat;
		depth.depthWriteEnabled = description.DepthWrite && !outline;
		depth.depthCompare = outline ? wgpu::CompareFunction::LessEqual : wgpu::CompareFunction::Less;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-custom-pipeline";
		desc.layout = layout;
		desc.vertex.module = program.Module;
		desc.vertex.entryPoint = "vs_main";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = streams.Buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.frontFace = wgpu::FrontFace::CCW;
		desc.primitive.cullMode = CustomShaderGpu::ToCullMode(description.Cull);
		desc.depthStencil = &depth;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;

		if (layout) return outline ? CreateCustomPipeline(CustomPipelines, key, desc, program) : CreateLitPipeline(CustomPipelines, key, desc, fragment, &program);
		CustomPipelines.emplace(key, nullptr);
		return nullptr;
	}

	// Same vertex streams as the custom pipeline, depth only: the user's fn vertex runs for the shadow map too.
	wgpu::RenderPipeline Renderer3D::GpuState::GetCustomShadowPipeline(const CustomShaderProgram& program) {
		if (auto it = CustomShadowPipelines.find(program.Id); it != CustomShadowPipelines.end()) return it->second;
		if (CustomShadowPipelines.size() > 128) CustomShadowPipelines.clear();

		const ShaderDescription& description = program.Description;
		wgpu::BindGroupLayout customLayout = CustomBindings.GetLayout(description);
		if (!customLayout || !CustomShadowFrameLayout) return nullptr;
		wgpu::PipelineLayout layout;
		if (description.CutsOut) {
			// fn surface may read anything the color pass offers.
			layout = GetCustomColorPipelineLayout(description, customLayout);
		}
		else {
			wgpu::PipelineLayout& cached = CustomShadowPipelineLayouts[description.GetLayoutKey()];
			if (!cached) {
				const wgpu::BindGroupLayout layouts[2] = { CustomShadowFrameLayout, customLayout };
				cached = CreatePipelineLayout(WebGPUBackend::GetDevice(), layouts, 2, "renderer3d-custom-shadow-layout");
			}
			layout = cached;
		}

		wgpu::VertexAttribute vertexAttributes[3] = {};
		SetAttribute(vertexAttributes[0], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Position), 0);
		SetAttribute(vertexAttributes[1], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Normal), 1);
		SetAttribute(vertexAttributes[2], wgpu::VertexFormat::Float32x2, offsetof(MeshVertex, UV), 2);
		wgpu::VertexAttribute instanceAttributes[k_InstanceVec4Count + 1] = {};
		const uint32_t instanceAttributeCount = FillCustomInstanceAttributes(instanceAttributes, description);
		wgpu::VertexBufferLayout buffers[2] = {};
		buffers[0].arrayStride = sizeof(MeshVertex);
		buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
		buffers[0].attributeCount = 3;
		buffers[0].attributes = vertexAttributes;
		buffers[1].arrayStride = sizeof(MeshInstance);
		buffers[1].stepMode = wgpu::VertexStepMode::Instance;
		buffers[1].attributeCount = instanceAttributeCount;
		buffers[1].attributes = instanceAttributes;

		// Matches GetShadowPipeline.
		wgpu::DepthStencilState depth{};
		depth.format = k_ShadowFormat;
		depth.depthWriteEnabled = true;
		depth.depthCompare = wgpu::CompareFunction::Less;
		depth.depthBiasSlopeScale = 1.5f;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-custom-shadow-pipeline";
		desc.layout = layout;
		desc.vertex.module = program.Module;
		desc.vertex.entryPoint = description.CutsOut ? "vs_shadow_cutout" : "vs_shadow";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = buffers;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.depthStencil = &depth;
		desc.multisample.count = 1;
		desc.multisample.mask = 0xFFFFFFFF;
		wgpu::FragmentState fragment{};
		fragment.module = program.Module;
		fragment.entryPoint = "fs_shadow_cutout";
		if (description.CutsOut) desc.fragment = &fragment;

		if (layout) return CreateCustomPipeline(CustomShadowPipelines, program.Id, desc, program);
		CustomShadowPipelines.emplace(program.Id, nullptr);
		return nullptr;
	}

	// The custom pipeline for the surface pick's one-texel targets: same stages, culling and vertex streams, but
	// opaque output and depth writes even for blended shaders, so the readback holds the nearest drawn fragment.
	wgpu::RenderPipeline Renderer3D::GpuState::GetCustomPickPipeline(const CustomShaderProgram& program) {
		if (auto it = CustomPickPipelines.find(program.Id); it != CustomPickPipelines.end()) return it->second;

		const ShaderDescription& description = program.Description;
		wgpu::BindGroupLayout customLayout = CustomBindings.GetLayout(description);
		const wgpu::PipelineLayout layout = customLayout ? GetCustomColorPipelineLayout(description, customLayout) : nullptr;
		if (!layout) {
			CustomPickPipelines.emplace(program.Id, nullptr);
			return nullptr;
		}
		const MeshVertexStreams streams(description);
		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = SurfacePick3D::k_ColorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;
		wgpu::FragmentState fragment{};
		fragment.module = program.Module;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;
		wgpu::DepthStencilState depth{};
		depth.format = SurfacePick3D::k_DepthFormat;
		depth.depthWriteEnabled = true;
		depth.depthCompare = wgpu::CompareFunction::Less;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-custom-pick-pipeline";
		desc.layout = layout;
		desc.vertex.module = program.Module;
		desc.vertex.entryPoint = "vs_main";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = streams.Buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.frontFace = wgpu::FrontFace::CCW;
		desc.primitive.cullMode = CustomShaderGpu::ToCullMode(description.Cull);
		desc.depthStencil = &depth;
		desc.multisample.count = 1;
		desc.multisample.mask = 0xFFFFFFFF;

		++g_PipelineCreations;
		return CustomShaderGpu::CreateCachedPipeline(CustomPickPipelines, program.Id, desc, program);
	}

	wgpu::RenderPipeline Renderer3D::GpuState::CreateCustomPipeline(std::unordered_map<uint64_t, wgpu::RenderPipeline>& cache, uint64_t key,
		const wgpu::RenderPipelineDescriptor& desc, const CustomShaderProgram& program) {
		if (Batch) {
			Batch->Add(WebGPUBackend::GetDevice(), desc, [&cache, key, &program](wgpu::RenderPipeline created, const std::string& error) {
				++g_PipelineCreations;
				if (!created) CustomShaderGpu::LogPipelineError(program, error);
				cache.emplace(key, std::move(created));
			});
			return nullptr;
		}
		++g_PipelineCreations;
		return CustomShaderGpu::CreateCachedPipeline(cache, key, desc, program);
	}

	void Renderer3D::GpuState::PrepareFramePipelines(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool prepass,
		VolumetricFogState* fog, bool reflections) {
		if (!PipelineBatch::IsSupported()) return;
		BackgroundPipelines.Poll();
		PipelineBatch batch;
		Batch = &batch;
		const auto requestColor = [&](const FrameMaterial& material) {
			if (material.Program) {
				GetCustomPipeline(colorFormat, sampleCount, *material.Program);
				return;
			}
			const bool doubleSided = material.Value && material.Value->DoubleSided;
			if (material.WeightedBlended) GetMeshPipeline(device, colorFormat, sampleCount, true, doubleSided, MeshPass::WeightedBlended);
			else GetMeshPipeline(device, colorFormat, sampleCount, material.Transparent, doubleSided,
				material.Transparent ? MeshPass::Standard : material.Pass);
		};
		for (const FrameMaterial& material : FrameMaterials) {
			if (!material.ResourcesResolved) continue;
			requestColor(material);
			if (!material.Program) continue;
			const ShaderDescription& description = material.Program->Description;
			if (description.HasOwnShadowPass()) GetCustomShadowPipeline(*material.Program);
			if (prepass && description.DepthWrite && description.Blend == ShaderBlend::Opaque) GetCustomPrepassPipeline(device, *material.Program, false);
		}
		if (fog) fog->Ensure(device, FrameLayout, &batch);
		if (reflections && SsrPipelines.empty()) {
			const auto glossy = std::find_if(DrawItems.begin(), DrawItems.end(), [this](const DrawItem& item) {
				return item.Custom == 0 && !item.Transparent && IsScreenSpaceReflectionCandidate(Instances[item.Instance]); });
			if (glossy != DrawItems.end()) GetSsrPipeline(device, colorFormat, sampleCount, false);
		}
		batch.Finish();
		if (Features != MeshFeature_All) {
			// The general pipelines follow in the background, for the first frame with a light or shadow this view lacks.
			const uint32_t features = std::exchange(Features, MeshFeature_All);
			Batch = &BackgroundPipelines;
			for (const FrameMaterial& material : FrameMaterials) {
				if (BackgroundPipelines.PendingCount() >= k_MaxBackgroundPipelines) break;
				if (material.ResourcesResolved) requestColor(material);
			}
			Features = features;
		}
		Batch = nullptr;
	}

	// Pipeline and material group for each custom slot; a slot whose shader cannot draw switches to the fallback.
	void Renderer3D::GpuState::ResolveFrameCustoms(wgpu::TextureFormat colorFormat, uint32_t sampleCount) {
		for (FrameCustom& custom : FrameCustoms) {
			custom.ShadowPipeline = nullptr;
			for (int attempt = 0; attempt < 2 && custom.Program; ++attempt) {
				custom.Pipeline = GetCustomPipeline(colorFormat, sampleCount, *custom.Program);
				custom.Group = custom.Pipeline ? CustomBindings.GetGroup(custom.MaterialGuid, custom.Material, *custom.Program) : nullptr;
				if (custom.Pipeline && custom.Group) break;
				custom.Program = custom.Program->IsFallback ? nullptr : CustomShaderGpu::GetFallback(ShaderTarget::Mesh3D);
			}
			if (custom.Program && custom.Pipeline && custom.Group && custom.Program->Description.HasOwnShadowPass()) {
				custom.ShadowPipeline = GetCustomShadowPipeline(*custom.Program);
			}
		}
	}

	// Billboards: depth tested against the meshes but never written, so overlapping particles all show.
	// fx selects the lit/soft entry points with group 2; without it the plain unlit path is unchanged.
	wgpu::RenderPipeline Renderer3D::GpuState::GetParticlePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount,
		ParticleBlendMode3D blendMode, bool fx, bool mesh) {
		const bool additive = blendMode == ParticleBlendMode3D::Additive;
		if (fx && !ParticleFxPipelineLayout) return nullptr;
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount, (additive ? 1u : 0u) | (fx ? 2u : 0u) | (mesh ? 4u : 0u));
		if (auto it = ParticlePipelines.find(key); it != ParticlePipelines.end()) {
			return it->second;
		}

		wgpu::VertexAttribute attributes[4] = {};
		for (uint32_t i = 0; i < 3; ++i) {
			SetAttribute(attributes[i], wgpu::VertexFormat::Float32x4, static_cast<uint64_t>(i) * 16u, i);
		}
		SetAttribute(attributes[3], wgpu::VertexFormat::Float32, offsetof(ParticleInstance, Length), 3);
		wgpu::VertexAttribute geometry[3]{};
		SetAttribute(geometry[0], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Position), 4);
		SetAttribute(geometry[1], wgpu::VertexFormat::Float32x3, offsetof(MeshVertex, Normal), 5);
		SetAttribute(geometry[2], wgpu::VertexFormat::Float32x2, offsetof(MeshVertex, UV), 6);
		wgpu::VertexBufferLayout buffers[2]{};
		auto& buffer = buffers[0];
		buffers[1].arrayStride = sizeof(MeshVertex);
		buffers[1].stepMode = wgpu::VertexStepMode::Vertex;
		buffers[1].attributeCount = 3;
		buffers[1].attributes = geometry;
		buffer.arrayStride = sizeof(ParticleInstance);
		buffer.stepMode = wgpu::VertexStepMode::Instance;
		buffer.attributeCount = 4;
		buffer.attributes = attributes;

		wgpu::BlendState blend{};
		blend.color.operation = wgpu::BlendOperation::Add;
		blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
		blend.color.dstFactor = additive ? wgpu::BlendFactor::One : wgpu::BlendFactor::OneMinusSrcAlpha;
		// Keeps the target's alpha opaque: the editor composites its viewport texture with ImGui.
		blend.alpha.operation = wgpu::BlendOperation::Add;
		blend.alpha.srcFactor = additive ? wgpu::BlendFactor::Zero : wgpu::BlendFactor::One;
		blend.alpha.dstFactor = additive ? wgpu::BlendFactor::One : wgpu::BlendFactor::OneMinusSrcAlpha;

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.blend = &blend;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;

		wgpu::FragmentState fragment{};
		fragment.module = ParticleModule;
		fragment.entryPoint = fx ? "fs_fx" : "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::DepthStencilState depth{};
		depth.format = k_DepthFormat;
		depth.depthWriteEnabled = false;
		depth.depthCompare = wgpu::CompareFunction::Less;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = fx ? (additive ? "renderer3d-particle-fx-additive-pipeline" : "renderer3d-particle-fx-pipeline")
			: (additive ? "renderer3d-particle-additive-pipeline" : "renderer3d-particle-pipeline");
		desc.layout = fx ? ParticleFxPipelineLayout : ParticlePipelineLayout;
		desc.vertex.module = ParticleModule;
		desc.vertex.entryPoint = mesh ? (fx ? "vs_mesh_fx" : "vs_mesh") : (fx ? "vs_fx" : "vs_main");
		desc.vertex.bufferCount = mesh ? 2 : 1;
		desc.vertex.buffers = buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.depthStencil = &depth;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;

		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		if (pipeline) ParticlePipelines.emplace(key, pipeline);
		return pipeline;
	}

	wgpu::RenderPipeline Renderer3D::GpuState::GetShadowPipeline(wgpu::Device device, bool depthOnly) {
		auto& pipeline = depthOnly ? DepthShadowPipeline : ShadowPipeline;
		if (pipeline) return pipeline;

		MeshVertexStreams streams;
		if (depthOnly) {
			// Opaque depth needs just the position and four model columns.
			streams.Buffers[0].attributeCount = 1;
			streams.Buffers[1].attributeCount = 4;
		}

		wgpu::DepthStencilState depth{};
		depth.format = k_ShadowFormat;
		depth.depthWriteEnabled = true;
		depth.depthCompare = wgpu::CompareFunction::Less;
		depth.depthBiasSlopeScale = 1.5f;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = depthOnly ? "renderer3d-shadow-depth" : "renderer3d-shadow-pipeline";
		desc.layout = depthOnly ? DepthShadowLayout : ShadowPipelineLayout;
		desc.vertex.module = ShadowModule;
		desc.vertex.entryPoint = depthOnly ? "vs_depth" : "vs_main";
		desc.vertex.bufferCount = 2;
		desc.vertex.buffers = streams.Buffers;
		wgpu::FragmentState fragment{};
		fragment.module = ShadowModule; fragment.entryPoint = "fs_main";
		desc.fragment = depthOnly ? nullptr : &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		// Planes are single-sided; culling either face would drop them from the map.
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.depthStencil = &depth;
		desc.multisample.count = 1;
		desc.multisample.mask = 0xFFFFFFFF;

		pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		return pipeline;
	}

	wgpu::RenderPipeline Renderer3D::GpuState::GetSkyPipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool depthAttached) {
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount, depthAttached ? 1u : 0u);
		if (auto it = SkyPipelines.find(key); it != SkyPipelines.end()) {
			return it->second;
		}

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;

		wgpu::FragmentState fragment{};
		fragment.module = SkyModule;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-sky-pipeline";
		desc.layout = SkyPipelineLayout;
		desc.vertex.module = SkyModule;
		desc.vertex.entryPoint = "vs_main";
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;
		const wgpu::DepthStencilState depthState = UntestedDepth();
		if (depthAttached) desc.depthStencil = &depthState;

		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		if (pipeline) SkyPipelines.emplace(key, pipeline);
		return pipeline;
	}

	wgpu::RenderPipeline Renderer3D::GpuState::GetCustomSkyPipeline(wgpu::TextureFormat colorFormat, uint32_t sampleCount, const CustomShaderProgram& program,
		bool depthAttached) {
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount, (program.Id << 1) | (depthAttached ? 1u : 0u));
		if (auto it = CustomSkyPipelines.find(key); it != CustomSkyPipelines.end()) return it->second;
		if (CustomSkyPipelines.size() > 64) CustomSkyPipelines.clear();

		wgpu::BindGroupLayout customLayout = CustomBindings.GetLayout(program.Description);
		wgpu::PipelineLayout& layout = CustomSkyPipelineLayouts[program.Description.TextureCount];
		if (!layout && customLayout) {
			const wgpu::BindGroupLayout layouts[2] = { SkyLayout, customLayout };
			layout = CreatePipelineLayout(WebGPUBackend::GetDevice(), layouts, 2, "renderer3d-custom-sky-layout");
		}

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;

		wgpu::FragmentState fragment{};
		fragment.module = program.Module;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = "renderer3d-custom-sky-pipeline";
		desc.layout = layout;
		desc.vertex.module = program.Module;
		desc.vertex.entryPoint = "vs_main";
		desc.fragment = &fragment;
		desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;
		const wgpu::DepthStencilState depthState = UntestedDepth();
		if (depthAttached) desc.depthStencil = &depthState;

		if (!layout) return nullptr;
		++g_PipelineCreations;
		return CustomShaderGpu::CreateCachedPipeline(CustomSkyPipelines, key, desc, program);
	}

	wgpu::RenderPipeline Renderer3D::GpuState::GetLinePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool depthTested, bool grid) {
		const uint64_t key = ScenePipelineKey(colorFormat, sampleCount, (depthTested ? 1u : 0u) | (grid ? 2u : 0u));
		if (auto it = LinePipelines.find(key); it != LinePipelines.end()) {
			return it->second;
		}

		wgpu::VertexAttribute attributes[3] = {};
		SetAttribute(attributes[0], wgpu::VertexFormat::Float32x3, offsetof(PosColorVertex, x), 0);
		SetAttribute(attributes[1], wgpu::VertexFormat::Unorm8x4, offsetof(PosColorVertex, color), 1);
		if (grid) {
			SetAttribute(attributes[0], wgpu::VertexFormat::Float32x4, offsetof(GridInstance, CenterSpacing), 0);
			SetAttribute(attributes[1], wgpu::VertexFormat::Float32x4, offsetof(GridInstance, Color), 1);
			SetAttribute(attributes[2], wgpu::VertexFormat::Float32x4, offsetof(GridInstance, OriginExtent), 2);
		}

		wgpu::VertexBufferLayout buffer{};
		buffer.arrayStride = grid ? sizeof(GridInstance) : sizeof(PosColorVertex);
		buffer.stepMode = grid ? wgpu::VertexStepMode::Instance : wgpu::VertexStepMode::Vertex;
		buffer.attributeCount = grid ? 3 : 2;
		buffer.attributes = attributes;

		wgpu::BlendState blend{};
		blend.color.operation = wgpu::BlendOperation::Add;
		blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
		blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
		blend.alpha.operation = wgpu::BlendOperation::Add;
		blend.alpha.srcFactor = wgpu::BlendFactor::One;
		blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;

		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.blend = &blend;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;

		wgpu::FragmentState fragment{};
		fragment.module = grid ? GridModule : LineModule;
		fragment.entryPoint = "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;

		wgpu::DepthStencilState depth{};
		depth.format = k_DepthFormat;
		depth.depthWriteEnabled = false;
		depth.depthCompare = depthTested ? wgpu::CompareFunction::LessEqual : wgpu::CompareFunction::Always;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = grid ? "renderer3d-grid-pipeline" : "renderer3d-line-pipeline";
		desc.layout = LinePipelineLayout;
		desc.vertex.module = grid ? GridModule : LineModule;
		desc.vertex.entryPoint = "vs_main";
		desc.vertex.bufferCount = 1;
		desc.vertex.buffers = &buffer;
		desc.fragment = &fragment;
		desc.primitive.topology = grid ? wgpu::PrimitiveTopology::TriangleList : wgpu::PrimitiveTopology::LineList;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.depthStencil = &depth;
		desc.multisample.count = sampleCount;
		desc.multisample.mask = 0xFFFFFFFF;

		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc); ++g_PipelineCreations;
		if (pipeline) LinePipelines.emplace(key, pipeline);
		return pipeline;
	}
} // namespace Funke
