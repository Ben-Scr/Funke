#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Tags.hpp"
#include "Graphics/Shaders/EnvironmentLighting.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>
#include <stb_image.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>

namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		// Capture budget: a 128 texel cube with a full mip chain as the filter source, six prefiltered specular mips
		// (128 .. 4, roughness 0 .. 1) and a 32 texel irradiance cube: about 2.2 MB of RGBA16Float.
		constexpr uint32_t k_FaceSize = 128;
		constexpr uint32_t k_SourceMips = 8;
		constexpr uint32_t k_SpecularMips = 6;
		constexpr uint32_t k_IrradianceSize = 32;
		constexpr uint32_t k_SpecularSamples = 64;
		constexpr uint32_t k_IrradianceSamples = 128;
		// Panoramas are reduced to this width before upload; the 128 texel faces need no more.
		constexpr int k_MaxPanoramaWidth = 1024;
		constexpr wgpu::TextureFormat k_Format = wgpu::TextureFormat::RGBA16Float;

		struct FilterUniforms { glm::vec4 Params; };

		struct Hasher {
			uint64_t Value = 0xcbf29ce484222325ULL;
			void Bytes(const void* data, size_t size) {
				const auto* bytes = static_cast<const uint8_t*>(data);
				for (size_t i = 0; i < size; ++i) Value = (Value ^ bytes[i]) * 0x100000001b3ULL;
			}
			template<typename T> void Add(const T& value) { Bytes(&value, sizeof(value)); }
		};

		wgpu::ShaderModule CreateModule(wgpu::Device device, const char* kernel, const char* label) {
			const std::string code = std::string(BuiltInShaders::k_EnvironmentCommonWGSL) + kernel;
			wgpu::ShaderSourceWGSL source{};
			source.code = code.c_str();
			wgpu::ShaderModuleDescriptor desc{};
			desc.nextInChain = &source;
			desc.label = label;
			wgpu::ShaderModule module = device.CreateShaderModule(&desc);
			return WebGPUBackend::ShaderModuleCompiled(module) ? module : nullptr;
		}

		void AddKernel(PipelineBatch& batch, wgpu::Device device, wgpu::ShaderModule module, wgpu::BindGroupLayout layout,
			const char* entry, const char* label, wgpu::ComputePipeline& out) {
			if (!module || !layout) return;
			wgpu::PipelineLayout pipelineLayout = CreatePipelineLayout(device, &layout, 1, label);
			if (!pipelineLayout) return;
			wgpu::ComputePipelineDescriptor desc{};
			desc.label = label;
			desc.layout = pipelineLayout;
			desc.compute.module = module;
			desc.compute.entryPoint = entry;
			++g_PipelineCreations;
			batch.Add(device, desc, out);
		}

		wgpu::BindGroupLayoutEntry ComputeTextureEntry(uint32_t binding, wgpu::TextureSampleType type, wgpu::TextureViewDimension dimension) {
			wgpu::BindGroupLayoutEntry entry{};
			entry.binding = binding;
			entry.visibility = wgpu::ShaderStage::Compute;
			entry.texture.sampleType = type;
			entry.texture.viewDimension = dimension;
			return entry;
		}

		wgpu::BindGroupLayoutEntry ComputeSamplerEntry(uint32_t binding) {
			wgpu::BindGroupLayoutEntry entry{};
			entry.binding = binding;
			entry.visibility = wgpu::ShaderStage::Compute;
			entry.sampler.type = wgpu::SamplerBindingType::Filtering;
			return entry;
		}

		wgpu::BindGroupLayoutEntry ComputeStorageEntry(uint32_t binding) {
			wgpu::BindGroupLayoutEntry entry{};
			entry.binding = binding;
			entry.visibility = wgpu::ShaderStage::Compute;
			entry.storageTexture.access = wgpu::StorageTextureAccess::WriteOnly;
			entry.storageTexture.format = k_Format;
			entry.storageTexture.viewDimension = wgpu::TextureViewDimension::e2DArray;
			return entry;
		}

		wgpu::TextureView CreateView(const wgpu::Texture& texture, wgpu::TextureViewDimension dimension, uint32_t mip, uint32_t mipCount,
			uint32_t layer, uint32_t layerCount) {
			wgpu::TextureViewDescriptor desc{};
			desc.format = k_Format;
			desc.dimension = dimension;
			desc.baseMipLevel = mip;
			desc.mipLevelCount = mipCount;
			desc.baseArrayLayer = layer;
			desc.arrayLayerCount = layerCount;
			return texture.CreateView(&desc);
		}

		wgpu::BindGroup CreateGroup(wgpu::Device device, wgpu::BindGroupLayout layout, const wgpu::BindGroupEntry* entries, size_t count,
			const char* label) {
			wgpu::BindGroupDescriptor desc{};
			desc.layout = layout;
			desc.entryCount = count;
			desc.entries = entries;
			desc.label = label;
			return device.CreateBindGroup(&desc);
		}

		// Face basis for the sky passes: the pixel at ndc (x, y) looks along F + x * S - y * T, matching the cube
		// sampling rules (row 0 of a face is its top). The sky shaders turn ndc into a direction with inverseViewProj:
		// near point (d, 1), far point (d, 0.5), so far - near = d.
		glm::mat4 FaceInverseViewProjection(int face) {
			static constexpr float k_Basis[6][9] = {
				{ 1, 0, 0,   0, 0, -1,   0, -1, 0 },
				{ -1, 0, 0,  0, 0, 1,    0, -1, 0 },
				{ 0, 1, 0,   1, 0, 0,    0, 0, 1 },
				{ 0, -1, 0,  1, 0, 0,    0, 0, -1 },
				{ 0, 0, 1,   1, 0, 0,    0, -1, 0 },
				{ 0, 0, -1,  -1, 0, 0,   0, -1, 0 },
			};
			const float* b = k_Basis[face];
			glm::mat4 m(0.0f);
			m[0] = glm::vec4(b[3], b[4], b[5], 0.0f);
			m[1] = glm::vec4(-b[6], -b[7], -b[8], 0.0f);
			m[2] = glm::vec4(0.0f, 0.0f, 0.0f, -0.5f);
			m[3] = glm::vec4(b[0], b[1], b[2], 1.0f);
			return m;
		}

		// The sun RenderSky draws: the first enabled DirectionalLight.
		bool FindSun(std::span<Scene* const> scenes, glm::vec3& outDirection, Color& outColor) {
			for (const Scene* scene : scenes) {
				const entt::registry& registry = scene->GetRegistry();
				const auto view = registry.view<const DirectionalLightComponent, const Transform3DComponent>(entt::exclude<DisabledTag>);
				for (EntityHandle entity : view) {
					const glm::vec3 forward = -glm::vec3(Transform3DHierarchySystem::ComputeWorldMatrix(registry, entity)[2]);
					if (glm::dot(forward, forward) <= 1e-8f) return false;
					outDirection = glm::normalize(forward);
					outColor = view.get<const DirectionalLightComponent>(entity).Color;
					return true;
				}
			}
			return false;
		}

		float SrgbToLinear(float c) {
			return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
		}

		// Linear RGBA16F texels of an equirectangular image, box-reduced to k_MaxPanoramaWidth.
		struct Panorama {
			int Width = 0, Height = 0;
			std::vector<uint16_t> Texels;
		};

		bool LoadPanorama(uint64_t guid, Panorama& out) {
			const std::string path = AssetRegistry::ResolvePath(guid);
			if (path.empty()) return false;
			const std::vector<uint8_t> bytes = File::ReadAllBytes(path);
			if (bytes.empty()) return false;
			int width = 0, height = 0, channels = 0;
			std::vector<float> rgba;
			const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
			const int size = static_cast<int>(bytes.size());
			if (stbi_is_hdr_from_memory(data, size)) {
				float* pixels = stbi_loadf_from_memory(data, size, &width, &height, &channels, 4);
				if (!pixels) return false;
				rgba.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
				stbi_image_free(pixels);
			}
			else {
				stbi_uc* pixels = stbi_load_from_memory(data, size, &width, &height, &channels, 4);
				if (!pixels) return false;
				float lut[256];
				for (int i = 0; i < 256; ++i) lut[i] = SrgbToLinear(static_cast<float>(i) / 255.0f);
				rgba.resize(static_cast<size_t>(width) * height * 4);
				for (size_t i = 0; i < rgba.size(); ++i) rgba[i] = (i & 3) == 3 ? 1.0f : lut[pixels[i]];
				stbi_image_free(pixels);
			}
			if (width <= 0 || height <= 0) return false;
			const int factor = std::max(1, (width + k_MaxPanoramaWidth - 1) / k_MaxPanoramaWidth);
			out.Width = std::max(1, width / factor);
			out.Height = std::max(1, height / factor);
			out.Texels.resize(static_cast<size_t>(out.Width) * out.Height * 4);
			const float scale = 1.0f / static_cast<float>(factor * factor);
			for (int y = 0; y < out.Height; ++y) {
				for (int x = 0; x < out.Width; ++x) {
					glm::vec3 sum(0.0f);
					for (int sy = 0; sy < factor; ++sy) {
						const float* row = rgba.data() + (static_cast<size_t>(std::min(y * factor + sy, height - 1)) * width) * 4;
						for (int sx = 0; sx < factor; ++sx) {
							const float* p = row + static_cast<size_t>(std::min(x * factor + sx, width - 1)) * 4;
							// Half floats top out at 65504; the sun in an HDR capture can exceed it.
							sum += glm::min(glm::vec3(p[0], p[1], p[2]), glm::vec3(60000.0f));
						}
					}
					uint16_t* texel = out.Texels.data() + (static_cast<size_t>(y) * out.Width + x) * 4;
					const glm::vec3 c = glm::max(sum * scale, glm::vec3(0.0f));
					texel[0] = static_cast<uint16_t>(glm::packHalf1x16(c.r));
					texel[1] = static_cast<uint16_t>(glm::packHalf1x16(c.g));
					texel[2] = static_cast<uint16_t>(glm::packHalf1x16(c.b));
					texel[3] = static_cast<uint16_t>(glm::packHalf1x16(1.0f));
				}
			}
			return true;
		}
	}

	bool Renderer3D::GpuState::InitializeEnvironment(wgpu::Device device) {
		{
			wgpu::TextureDescriptor desc{};
			desc.size = { 1, 1, 6 };
			desc.format = k_Format;
			desc.usage = wgpu::TextureUsage::TextureBinding;
			desc.label = "renderer3d-environment-dummy";
			EnvironmentDummy = device.CreateTexture(&desc);
			EnvironmentDummyView = EnvironmentDummy ? CreateView(EnvironmentDummy, wgpu::TextureViewDimension::Cube, 0, 1, 0, 6) : nullptr;
		}
		{
			wgpu::SamplerDescriptor desc{};
			desc.addressModeU = desc.addressModeV = desc.addressModeW = wgpu::AddressMode::ClampToEdge;
			desc.magFilter = desc.minFilter = wgpu::FilterMode::Linear;
			desc.mipmapFilter = wgpu::MipmapFilterMode::Linear;
			desc.label = "renderer3d-environment-sampler";
			EnvironmentSampler = device.CreateSampler(&desc);
		}
		EnvironmentUniformBuffer = CreateUniformBuffer(device, sizeof(EnvironmentUniforms), "renderer3d-environment-ubo");
		EnvironmentSpecularView = EnvironmentDummyView;
		EnvironmentIrradianceView = EnvironmentDummyView;
		if (!EnvironmentDummyView || !EnvironmentSampler || !EnvironmentUniformBuffer) return false;

		for (size_t i = 0; i < EnvironmentSkyBuffers.size(); ++i) {
			EnvironmentSkyBuffers[i] = CreateUniformBuffer(device, sizeof(SkyUniforms), "renderer3d-environment-sky-ubo");
			if (EnvironmentSkyBuffers[i] && SkyLayout) {
				EnvironmentSkyGroups[i] = CreateUniformBindGroup(device, SkyLayout, EnvironmentSkyBuffers[i], sizeof(SkyUniforms),
					"renderer3d-environment-sky-bg");
			}
		}

		const wgpu::BindGroupLayoutEntry panoramaEntries[3] = {
			ComputeTextureEntry(0, wgpu::TextureSampleType::Float, wgpu::TextureViewDimension::e2D), ComputeSamplerEntry(1), ComputeStorageEntry(2) };
		const wgpu::BindGroupLayoutEntry downsampleEntries[2] = {
			ComputeTextureEntry(0, wgpu::TextureSampleType::UnfilterableFloat, wgpu::TextureViewDimension::e2DArray), ComputeStorageEntry(1) };
		const wgpu::BindGroupLayoutEntry convolveEntries[4] = {
			ComputeTextureEntry(0, wgpu::TextureSampleType::Float, wgpu::TextureViewDimension::Cube), ComputeSamplerEntry(1), ComputeStorageEntry(2),
			UniformEntry(3, sizeof(FilterUniforms), wgpu::ShaderStage::Compute) };
		EnvironmentPanoramaLayout = CreateLayout(device, panoramaEntries, 3, "renderer3d-environment-panorama-bgl");
		EnvironmentDownsampleLayout = CreateLayout(device, downsampleEntries, 2, "renderer3d-environment-downsample-bgl");
		EnvironmentConvolveLayout = CreateLayout(device, convolveEntries, 4, "renderer3d-environment-convolve-bgl");
		const wgpu::ShaderModule panorama = CreateModule(device, BuiltInShaders::k_EnvironmentPanoramaWGSL, "renderer3d-environment-panorama");
		const wgpu::ShaderModule downsample = CreateModule(device, BuiltInShaders::k_EnvironmentDownsampleWGSL, "renderer3d-environment-downsample");
		const wgpu::ShaderModule convolve = CreateModule(device, BuiltInShaders::k_EnvironmentConvolveWGSL, "renderer3d-environment-convolve");
		AddKernel(EnvironmentPipelines, device, panorama, EnvironmentPanoramaLayout, "cs_panorama", "renderer3d-environment-panorama", EnvironmentPanoramaPipeline);
		AddKernel(EnvironmentPipelines, device, downsample, EnvironmentDownsampleLayout, "cs_downsample", "renderer3d-environment-downsample", EnvironmentDownsamplePipeline);
		AddKernel(EnvironmentPipelines, device, convolve, EnvironmentConvolveLayout, "cs_specular", "renderer3d-environment-specular", EnvironmentSpecularPipeline);
		AddKernel(EnvironmentPipelines, device, convolve, EnvironmentConvolveLayout, "cs_irradiance", "renderer3d-environment-irradiance", EnvironmentIrradiancePipeline);

		EnvironmentFilterBuffers.clear();
		for (uint32_t mip = 1; mip < k_SpecularMips; ++mip) {
			const FilterUniforms filter{ glm::vec4(static_cast<float>(mip) / static_cast<float>(k_SpecularMips - 1),
				static_cast<float>(k_FaceSize), static_cast<float>(k_SpecularSamples), static_cast<float>(k_FaceSize >> mip)) };
			EnvironmentFilterBuffers.push_back(CreateBufferWithData(device, wgpu::BufferUsage::Uniform, &filter, sizeof(filter),
				"renderer3d-environment-filter-ubo"));
		}
		const FilterUniforms irradiance{ glm::vec4(1.0f, static_cast<float>(k_FaceSize), static_cast<float>(k_IrradianceSamples),
			static_cast<float>(k_IrradianceSize)) };
		EnvironmentFilterBuffers.push_back(CreateBufferWithData(device, wgpu::BufferUsage::Uniform, &irradiance, sizeof(irradiance),
			"renderer3d-environment-filter-ubo"));

		return true;
	}

	bool Renderer3D::GpuState::EnsureEnvironmentFilters() {
		if (EnvironmentFiltersChecked) return EnvironmentFiltersReady;
		EnvironmentFiltersChecked = true;
		EnvironmentPipelines.Finish();
		EnvironmentFiltersReady = EnvironmentPanoramaPipeline && EnvironmentDownsamplePipeline && EnvironmentSpecularPipeline
			&& EnvironmentIrradiancePipeline
			&& std::all_of(EnvironmentFilterBuffers.begin(), EnvironmentFilterBuffers.end(), [](const wgpu::Buffer& b) { return static_cast<bool>(b); })
			&& std::all_of(EnvironmentSkyGroups.begin(), EnvironmentSkyGroups.end(), [](const wgpu::BindGroup& g) { return static_cast<bool>(g); });
		if (!EnvironmentFiltersReady) {
			FNK_CORE_WARN_TAG("Renderer3D", "Environment lighting filters unavailable; cameras keep the sky gradient ambient");
		}
		return EnvironmentFiltersReady;
	}

	bool Renderer3D::GpuState::CreateEnvironmentProbe(wgpu::Device device, EnvironmentProbe& probe) {
		probe = {};
		wgpu::TextureDescriptor desc{};
		desc.format = k_Format;
		desc.dimension = wgpu::TextureDimension::e2D;
		desc.size = { k_FaceSize, k_FaceSize, 6 };
		desc.mipLevelCount = k_SourceMips;
		desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::StorageBinding
			| wgpu::TextureUsage::CopySrc;
		desc.label = "renderer3d-environment-source";
		probe.Source = device.CreateTexture(&desc);
		desc.mipLevelCount = k_SpecularMips;
		desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::StorageBinding | wgpu::TextureUsage::CopyDst;
		desc.label = "renderer3d-environment-specular";
		probe.Specular = device.CreateTexture(&desc);
		desc.size = { k_IrradianceSize, k_IrradianceSize, 6 };
		desc.mipLevelCount = 1;
		desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::StorageBinding;
		desc.label = "renderer3d-environment-irradiance";
		probe.Irradiance = device.CreateTexture(&desc);
		if (!probe.Source || !probe.Specular || !probe.Irradiance) {
			probe = {};
			return false;
		}

		using Dimension = wgpu::TextureViewDimension;
		probe.SourceCube = CreateView(probe.Source, Dimension::Cube, 0, k_SourceMips, 0, 6);
		probe.SpecularCube = CreateView(probe.Specular, Dimension::Cube, 0, k_SpecularMips, 0, 6);
		probe.IrradianceCube = CreateView(probe.Irradiance, Dimension::Cube, 0, 1, 0, 6);
		probe.SourceStorage = CreateView(probe.Source, Dimension::e2DArray, 0, 1, 0, 6);
		for (uint32_t face = 0; face < 6; ++face) probe.SourceFaces[face] = CreateView(probe.Source, Dimension::e2D, 0, 1, face, 1);

		for (uint32_t mip = 1; mip < k_SourceMips; ++mip) {
			const wgpu::BindGroupEntry entries[2] = {
				{ .binding = 0, .textureView = CreateView(probe.Source, Dimension::e2DArray, mip - 1, 1, 0, 6) },
				{ .binding = 1, .textureView = CreateView(probe.Source, Dimension::e2DArray, mip, 1, 0, 6) },
			};
			probe.DownsampleGroups.push_back(CreateGroup(device, EnvironmentDownsampleLayout, entries, 2, "renderer3d-environment-downsample-bg"));
		}
		for (uint32_t mip = 1; mip < k_SpecularMips; ++mip) {
			const wgpu::Buffer& filter = EnvironmentFilterBuffers[mip - 1];
			const wgpu::BindGroupEntry entries[4] = {
				{ .binding = 0, .textureView = probe.SourceCube },
				{ .binding = 1, .sampler = EnvironmentSampler },
				{ .binding = 2, .textureView = CreateView(probe.Specular, Dimension::e2DArray, mip, 1, 0, 6) },
				{ .binding = 3, .buffer = filter, .size = sizeof(FilterUniforms) },
			};
			probe.SpecularGroups.push_back(CreateGroup(device, EnvironmentConvolveLayout, entries, 4, "renderer3d-environment-specular-bg"));
		}
		const wgpu::BindGroupEntry irradianceEntries[4] = {
			{ .binding = 0, .textureView = probe.SourceCube },
			{ .binding = 1, .sampler = EnvironmentSampler },
			{ .binding = 2, .textureView = CreateView(probe.Irradiance, Dimension::e2DArray, 0, 1, 0, 6) },
			{ .binding = 3, .buffer = EnvironmentFilterBuffers.back(), .size = sizeof(FilterUniforms) },
		};
		probe.IrradianceGroup = CreateGroup(device, EnvironmentConvolveLayout, irradianceEntries, 4, "renderer3d-environment-irradiance-bg");
		const bool valid = probe.SourceCube && probe.SpecularCube && probe.IrradianceCube && probe.SourceStorage && probe.IrradianceGroup
			&& std::all_of(probe.DownsampleGroups.begin(), probe.DownsampleGroups.end(), [](const wgpu::BindGroup& g) { return static_cast<bool>(g); })
			&& std::all_of(probe.SpecularGroups.begin(), probe.SpecularGroups.end(), [](const wgpu::BindGroup& g) { return static_cast<bool>(g); });
		if (!valid) probe = {};
		return valid;
	}

	bool Renderer3D::GpuState::CaptureEnvironmentSky(wgpu::Device device, wgpu::CommandEncoder& encoder, EnvironmentProbe& probe,
		const Camera3DEnvironment& environment, const RenderViewOptions& options) {
		// Same choice as RenderSky: the Skybox Material when it draws, else the gradient.
		wgpu::RenderPipeline pipeline;
		wgpu::BindGroup customGroup;
		if (environment.SkyboxMaterial != 0) {
			const Material* material = MaterialLibrary::Get(environment.SkyboxMaterial);
			const CustomShaderProgram* program = material && material->Shader != 0 && options.AllowsShader(material->Shader)
				? CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::Skybox) : nullptr;
			if (program && !program->IsFallback && CustomBindings.IsInitialized()) {
				pipeline = GetCustomSkyPipeline(k_Format, 1, *program);
				customGroup = pipeline ? CustomBindings.GetGroup(environment.SkyboxMaterial, material, *program) : nullptr;
				if (!customGroup) pipeline = nullptr;
			}
		}
		if (!pipeline) {
			customGroup = nullptr;
			pipeline = GetSkyPipeline(device, k_Format, 1);
		}
		if (!pipeline) return false;

		const glm::vec3 lightDirection = EnvironmentSunDirection;
		const Color lightColor = EnvironmentSunColor;
		if (customGroup) {
			const glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 10.0f);
			CustomBindings.WriteGlobals(CustomMaterialBindings::MakeGlobals(glm::mat4(1.0f), projection, glm::vec3(0.0f),
				k_FaceSize, k_FaceSize));
		}
		wgpu::Queue queue = WebGPUBackend::GetQueue();
		for (int face = 0; face < 6; ++face) {
			SkyUniforms sky{};
			sky.InverseViewProjection = FaceInverseViewProjection(face);
			sky.Top = ToVec4(environment.SkyTop);
			sky.Horizon = ToVec4(environment.SkyHorizon);
			sky.Ground = ToVec4(environment.SkyGround);
			const float sunRadius = glm::radians(std::clamp(environment.SunSize, 0.0f, 45.0f));
			sky.SunDirection = glm::vec4(-lightDirection, std::cos(sunRadius));
			// The disc stays out: the Directional Light's own specular highlight already stands for it.
			sky.SunColor = glm::vec4(glm::mix(glm::vec3(lightColor.r, lightColor.g, lightColor.b), glm::vec3(1.0f), 0.6f), 0.0f);
			// Linear output, as for an sRGB target.
			sky.Params = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
			queue.WriteBuffer(EnvironmentSkyBuffers[face], 0, &sky, sizeof(sky));

			wgpu::RenderPassColorAttachment color{};
			color.view = probe.SourceFaces[face];
			color.loadOp = wgpu::LoadOp::Clear;
			color.storeOp = wgpu::StoreOp::Store;
			color.depthSlice = wgpu::kDepthSliceUndefined;
			wgpu::RenderPassDescriptor desc{};
			desc.label = "renderer3d-environment-sky";
			desc.colorAttachmentCount = 1;
			desc.colorAttachments = &color;
			GpuPassTrace passTrace(encoder, desc);
			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, EnvironmentSkyGroups[face]);
			if (customGroup) pass.SetBindGroup(k_CustomShaderGroup, customGroup);
			pass.Draw(3);
			pass.End();
			passTrace.Resolve();
		}
		return true;
	}

	bool Renderer3D::GpuState::FilterEnvironment(wgpu::Device device, wgpu::CommandEncoder& encoder, EnvironmentProbe& probe,
		uint64_t panoramaGuid) {
		wgpu::BindGroup panoramaGroup;
		if (panoramaGuid != 0) {
			const auto started = std::chrono::steady_clock::now();
			Panorama panorama;
			if (!LoadPanorama(panoramaGuid, panorama)) return false;
			wgpu::TextureDescriptor desc{};
			desc.format = k_Format;
			desc.size = { static_cast<uint32_t>(panorama.Width), static_cast<uint32_t>(panorama.Height), 1 };
			desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
			desc.label = "renderer3d-environment-panorama";
			// Released with the bind group once the commands ran; only the filtered cubes are kept.
			wgpu::Texture texture = device.CreateTexture(&desc);
			if (!texture) return false;
			wgpu::TexelCopyTextureInfo destination{};
			destination.texture = texture;
			wgpu::TexelCopyBufferLayout layout{};
			layout.bytesPerRow = static_cast<uint32_t>(panorama.Width) * 8;
			layout.rowsPerImage = static_cast<uint32_t>(panorama.Height);
			WebGPUBackend::GetQueue().WriteTexture(&destination, panorama.Texels.data(), panorama.Texels.size() * sizeof(uint16_t), &layout, &desc.size);
			const wgpu::BindGroupEntry entries[3] = {
				{ .binding = 0, .textureView = texture.CreateView() },
				{ .binding = 1, .sampler = EnvironmentSampler },
				{ .binding = 2, .textureView = probe.SourceStorage },
			};
			panoramaGroup = CreateGroup(device, EnvironmentPanoramaLayout, entries, 3, "renderer3d-environment-panorama-bg");
			if (!panoramaGroup) return false;
			FNK_CORE_INFO_TAG("Renderer3D", "Environment map {} loaded ({} x {} after reduction) in {:.1f} ms", panoramaGuid,
				panorama.Width, panorama.Height,
				std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
		}

		auto groups = [](uint32_t size) { return (size + 7) / 8; };
		wgpu::ComputePassDescriptor passDesc{};
		passDesc.label = "renderer3d-environment-filter";
		GpuPassTrace passTrace(encoder, passDesc);
		wgpu::ComputePassEncoder pass = encoder.BeginComputePass(&passDesc);
		if (panoramaGroup) {
			pass.SetPipeline(EnvironmentPanoramaPipeline);
			pass.SetBindGroup(0, panoramaGroup);
			pass.DispatchWorkgroups(groups(k_FaceSize), groups(k_FaceSize), 6);
		}
		pass.SetPipeline(EnvironmentDownsamplePipeline);
		for (uint32_t mip = 1; mip < k_SourceMips; ++mip) {
			pass.SetBindGroup(0, probe.DownsampleGroups[mip - 1]);
			pass.DispatchWorkgroups(groups(k_FaceSize >> mip), groups(k_FaceSize >> mip), 6);
		}
		pass.SetPipeline(EnvironmentSpecularPipeline);
		for (uint32_t mip = 1; mip < k_SpecularMips; ++mip) {
			pass.SetBindGroup(0, probe.SpecularGroups[mip - 1]);
			pass.DispatchWorkgroups(groups(k_FaceSize >> mip), groups(k_FaceSize >> mip), 6);
		}
		pass.SetPipeline(EnvironmentIrradiancePipeline);
		pass.SetBindGroup(0, probe.IrradianceGroup);
		pass.DispatchWorkgroups(groups(k_IrradianceSize), groups(k_IrradianceSize), 6);
		pass.End();
		passTrace.Resolve();

		// Roughness 0 is the capture itself.
		wgpu::TexelCopyTextureInfo source{};
		source.texture = probe.Source;
		wgpu::TexelCopyTextureInfo destination{};
		destination.texture = probe.Specular;
		const wgpu::Extent3D extent{ k_FaceSize, k_FaceSize, 6 };
		encoder.CopyTextureToTexture(&source, &destination, &extent);
		return true;
	}

	void Renderer3D::GpuState::PrepareEnvironment(const Camera3DEnvironment& environment, std::span<Scene* const> lightScenes,
		const RenderViewOptions& options) {
		EnvironmentFrame = {};
		EnvironmentSpecularView = EnvironmentDummyView;
		EnvironmentIrradianceView = EnvironmentDummyView;
		const bool skySource = environment.Background == CameraBackground::Skybox && options.Skybox;
		uint64_t map = environment.EnvironmentMap;
		if (map == EnvironmentFailedMap) map = 0;
		if (!environment.EnvironmentLighting || !EnsureEnvironmentFilters() || (map == 0 && !skySource)) return;
		FUNKE_PROFILE_SCOPE("Renderer3D.Environment");
		// Without a Directional Light the last sun stays, so nothing recaptures.
		FindSun(lightScenes, EnvironmentSunDirection, EnvironmentSunColor);

		// Everything the captured image depends on; a change recaptures.
		Hasher hash;
		hash.Add(map);
		if (map == 0) {
			hash.Add(environment.SkyTop);
			hash.Add(environment.SkyHorizon);
			hash.Add(environment.SkyGround);
			if (environment.SkyboxMaterial != 0) {
				hash.Add(environment.SkyboxMaterial);
				const Material* material = MaterialLibrary::Get(environment.SkyboxMaterial);
				const CustomShaderProgram* program = material && material->Shader != 0 && options.AllowsShader(material->Shader)
					? CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::Skybox) : nullptr;
				if (program) {
					hash.Add(program->Id);
					std::vector<uint8_t> properties;
					PackMaterialProperties(*material, program->Description, properties);
					hash.Bytes(properties.data(), properties.size());
					// A new group means a texture finished loading.
					if (CustomBindings.IsInitialized()) {
						const WGPUBindGroup group = CustomBindings.GetGroup(environment.SkyboxMaterial, material, *program).Get();
						hash.Add(group);
					}
					for (const auto& [name, value] : material->Properties) hash.Add(value.Texture);
				}
				// Custom skies can follow the sun (scattering); the gradient ignores it while its disc is left out.
				hash.Add(glm::round(EnvironmentSunDirection * 2000.0f));
				hash.Add(EnvironmentSunColor);
				hash.Add(environment.SunSize);
			}
		}
		const uint64_t key = hash.Value | 1;
		const auto now = std::chrono::steady_clock::now();

		EnvironmentProbe* probe = nullptr;
		for (EnvironmentProbe& candidate : EnvironmentProbes) {
			if (candidate.Captured && candidate.Key == key) probe = &candidate;
		}
		// Maps don't change on their own: only a captured sky refreshes on the interval.
		const bool due = probe && map == 0 && environment.EnvironmentRefreshInterval > 0.0f
			&& std::chrono::duration<float>(now - probe->CapturedAt).count() >= environment.EnvironmentRefreshInterval;
		if (!probe || due) {
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return;
			if (!probe) {
				const auto last = map != 0 ? EnvironmentProbes.end() : EnvironmentProbes.begin() + k_SkyProbes;
				probe = &*std::min_element(EnvironmentProbes.begin(), last,
					[](const EnvironmentProbe& a, const EnvironmentProbe& b) { return a.LastUse < b.LastUse; });
				if (!probe->Source && !CreateEnvironmentProbe(device, *probe)) return;
				probe->Captured = false;
			}
			// The six sky uniform buffers are written through the queue: a second capture in one submit needs a flush.
			const bool customSky = map == 0 && environment.SkyboxMaterial != 0;
			if (EnvironmentCaptureSerial == WebGPUBackend::GetFrameSubmitSerial()
				|| (customSky && CustomBindings.AreGlobalsInUse())) WebGPUBackend::FlushCommands();
			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return;
			bool captured = map != 0 || CaptureEnvironmentSky(device, encoder, *probe, environment, options);
			captured = captured && FilterEnvironment(device, encoder, *probe, map);
			if (!captured && map != 0) {
				FNK_CORE_WARN_TAG("Renderer3D", "Environment map {} could not be read as an image; the camera's sky is used instead", map);
				EnvironmentFailedMap = map;
			}
			EnvironmentCaptureSerial = WebGPUBackend::GetFrameSubmitSerial();
			// The globals buffer is shared with the mesh pass, which writes its own before drawing.
			if (customSky) WebGPUBackend::FlushCommands();
			if (!captured) return;
			probe->Key = key;
			probe->CapturedAt = now;
			probe->Captured = true;
		}
		probe->LastUse = ++EnvironmentUseCounter;
		EnvironmentSpecularView = probe->SpecularCube;
		EnvironmentIrradianceView = probe->IrradianceCube;
		const float rotation = map != 0 ? glm::radians(environment.EnvironmentRotation) : 0.0f;
		EnvironmentFrame.Params = glm::vec4(1.0f, std::max(environment.EnvironmentIntensity, 0.0f), static_cast<float>(k_SpecularMips - 1), 0.0f);
		EnvironmentFrame.Rotation = glm::vec4(std::cos(rotation), std::sin(rotation), 0.0f, 0.0f);
	}
} // namespace Funke
