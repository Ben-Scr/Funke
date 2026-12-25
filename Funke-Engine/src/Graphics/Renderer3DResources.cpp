#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Graphics/TextureManager.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Profiling/Profiler.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include <cstring>
#include "Graphics/ImageProcessing.hpp"

namespace Funke {
	using namespace Renderer3DDetail;

	namespace Renderer3DDetail {
		wgpu::Buffer CreateBufferWithData(wgpu::Device device, wgpu::BufferUsage usage, const void* data, size_t size, const char* label) {
			wgpu::BufferDescriptor desc{};
			desc.size = (size + 3) & ~size_t(3);
			desc.usage = usage;
			desc.mappedAtCreation = true;
			desc.label = label;
			wgpu::Buffer buffer = device.CreateBuffer(&desc);
			if (!buffer) return nullptr;
			std::memcpy(buffer.GetMappedRange(), data, size);
			buffer.Unmap();
			return buffer;
		}

		// LineList indices for the editor wireframe: the three edges of every triangle. Shared edges draw twice.
		std::vector<uint32_t> BuildWireIndices(const std::vector<uint32_t>& triangles) {
			std::vector<uint32_t> lines;
			lines.reserve(triangles.size() * 2);
			for (size_t i = 0; i + 2 < triangles.size(); i += 3) {
				const uint32_t a = triangles[i], b = triangles[i + 1], c = triangles[i + 2];
				lines.insert(lines.end(), { a, b, b, c, c, a });
			}
			return lines;
		}

		bool EnsureBuffer(wgpu::Device device, wgpu::Buffer& buffer, uint64_t& capacity, uint64_t needed, wgpu::BufferUsage usage, const char* label) {
			if (buffer && capacity >= needed) return true;
			uint64_t newCapacity = capacity > 0 ? capacity : 4096;
			while (newCapacity < needed) newCapacity *= 2;
			newCapacity = std::min<uint64_t>(newCapacity, WebGPUBackend::GetMaxBufferSize());
			if (newCapacity < needed) return false;

			wgpu::BufferDescriptor desc{};
			desc.size = newCapacity;
			desc.usage = usage | wgpu::BufferUsage::CopyDst;
			desc.label = label;
			wgpu::Buffer created = device.CreateBuffer(&desc);
			if (!created) return false;
			buffer = std::move(created);
			capacity = newCapacity;
			return true;
		}

		wgpu::Buffer CreateUniformBuffer(wgpu::Device device, uint64_t size, const char* label) {
			wgpu::Buffer buffer;
			uint64_t capacity = 0;
			EnsureBuffer(device, buffer, capacity, size, wgpu::BufferUsage::Uniform, label);
			return buffer;
		}

		wgpu::BindGroupLayoutEntry UniformEntry(uint32_t binding, uint64_t size, wgpu::ShaderStage visibility) {
			wgpu::BindGroupLayoutEntry entry{};
			entry.binding = binding;
			entry.visibility = visibility;
			entry.buffer.type = wgpu::BufferBindingType::Uniform;
			entry.buffer.minBindingSize = size;
			return entry;
		}

		wgpu::BindGroupLayout CreateLayout(wgpu::Device device, const wgpu::BindGroupLayoutEntry* entries, size_t count, const char* label) {
			wgpu::BindGroupLayoutDescriptor desc{};
			desc.entryCount = count;
			desc.entries = entries;
			desc.label = label;
			return device.CreateBindGroupLayout(&desc);
		}

		wgpu::BindGroup CreateUniformBindGroup(wgpu::Device device, wgpu::BindGroupLayout layout, wgpu::Buffer buffer, uint64_t size, const char* label) {
			wgpu::BindGroupEntry entry{};
			entry.binding = 0;
			entry.buffer = buffer;
			entry.size = size;

			wgpu::BindGroupDescriptor desc{};
			desc.layout = layout;
			desc.entryCount = 1;
			desc.entries = &entry;
			desc.label = label;
			return device.CreateBindGroup(&desc);
		}

		wgpu::PipelineLayout CreatePipelineLayout(wgpu::Device device, const wgpu::BindGroupLayout* layouts, size_t count, const char* label) {
			wgpu::PipelineLayoutDescriptor desc{};
			desc.bindGroupLayoutCount = count;
			desc.bindGroupLayouts = layouts;
			desc.label = label;
			return device.CreatePipelineLayout(&desc);
		}

		// sampling: texture quality and anisotropy; linear filtering only (the point sampler keeps every mip and no anisotropy).
		wgpu::Sampler CreateRepeatSampler(wgpu::Device device, wgpu::FilterMode filter, const char* label,
			const TextureSamplingQuality& sampling) {
			wgpu::SamplerDescriptor desc{};
			desc.addressModeU = wgpu::AddressMode::Repeat;
			desc.addressModeV = wgpu::AddressMode::Repeat;
			desc.addressModeW = wgpu::AddressMode::Repeat;
			desc.magFilter = filter;
			desc.minFilter = filter;
			desc.mipmapFilter = filter == wgpu::FilterMode::Linear ? wgpu::MipmapFilterMode::Linear : wgpu::MipmapFilterMode::Nearest;
			const bool linear = filter == wgpu::FilterMode::Linear;
			desc.lodMinClamp = linear ? sampling.LodMinClamp : 0.0f;
			desc.maxAnisotropy = linear ? std::max<uint16_t>(sampling.MaxAnisotropy, 1) : 1;
			desc.label = label;
			return device.CreateSampler(&desc);
		}
	}

	wgpu::TextureView Renderer3D::GpuState::EnsureOwnDepth(wgpu::Device device, uint32_t width, uint32_t height) {
		if (OwnDepthView && OwnDepthWidth == width && OwnDepthHeight == height) {
			return OwnDepthView;
		}
		wgpu::TextureDescriptor desc{};
		desc.size = { width, height, 1 };
		desc.format = k_DepthFormat;
		// Soft particles sample it, @sceneInputs surfaces that write depth copy it.
		desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopySrc;
		desc.label = "renderer3d-depth";
		OwnDepthTexture = device.CreateTexture(&desc);
		OwnDepthView = OwnDepthTexture ? OwnDepthTexture.CreateView() : nullptr;
		OwnDepthSampleView = nullptr;
		OwnDepthWidth = OwnDepthView ? width : 0;
		OwnDepthHeight = OwnDepthView ? height : 0;
		return OwnDepthView;
	}

	wgpu::TextureView Renderer3D::GpuState::GetOwnDepthSampleView() {
		if (!OwnDepthSampleView && OwnDepthTexture) {
			wgpu::TextureViewDescriptor desc{};
			desc.aspect = wgpu::TextureAspect::DepthOnly;
			OwnDepthSampleView = OwnDepthTexture.CreateView(&desc);
		}
		return OwnDepthSampleView;
	}

	bool Renderer3D::GpuState::InitializeParticleFx(wgpu::Device device) {
		wgpu::BindGroupLayoutEntry entries[4] = {
			UniformEntry(0, sizeof(ParticleFxUniforms), wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment),
			UniformEntry(1, sizeof(LightUniforms), wgpu::ShaderStage::Vertex),
			{}, {},
		};
		for (uint32_t i = 2; i < 4; ++i) {
			entries[i].binding = i;
			entries[i].visibility = wgpu::ShaderStage::Fragment;
			entries[i].texture.sampleType = wgpu::TextureSampleType::Depth;
			entries[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[i].texture.multisampled = i == 3;
		}
		ParticleFxLayout = CreateLayout(device, entries, 4, "renderer3d-particle-fx-bgl");
		if (!ParticleFxLayout) return false;
		const wgpu::BindGroupLayout layouts[3] = { ParticleLayout, MaterialLayout, ParticleFxLayout };
		ParticleFxPipelineLayout = CreatePipelineLayout(device, layouts, 3, "renderer3d-particle-fx-layout");
		ParticleFxUniformBuffer = CreateUniformBuffer(device, sizeof(ParticleFxUniforms), "renderer3d-particle-fx-ubo");
		ParticleLightBuffer = CreateUniformBuffer(device, sizeof(LightUniforms), "renderer3d-particle-lights-ubo");

		// Placeholders for the depth binding the frame doesn't use; multisampled textures need a render attachment usage.
		wgpu::TextureDescriptor desc{};
		desc.size = { 1, 1, 1 };
		desc.format = wgpu::TextureFormat::Depth32Float;
		desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment;
		desc.label = "renderer3d-particle-depth-dummy";
		ParticleDummyDepth = device.CreateTexture(&desc);
		desc.sampleCount = 4;
		desc.label = "renderer3d-particle-depth-dummy-ms";
		ParticleDummyDepthMs = device.CreateTexture(&desc);
		ParticleDummyDepthView = ParticleDummyDepth ? ParticleDummyDepth.CreateView() : nullptr;
		ParticleDummyDepthMsView = ParticleDummyDepthMs ? ParticleDummyDepthMs.CreateView() : nullptr;

		if (!ParticleFxPipelineLayout || !ParticleFxUniformBuffer || !ParticleLightBuffer
			|| !ParticleDummyDepthView || !ParticleDummyDepthMsView) {
			ParticleFxPipelineLayout = nullptr;
			return false;
		}
		return true;
	}

	// sceneDepth null binds the dummies; the shader then skips the soft fade.
	wgpu::BindGroup Renderer3D::GpuState::GetParticleFxBindGroup(wgpu::Device device, const wgpu::TextureView& sceneDepth, bool multisampled) {
		if (ParticleFxBindGroup && ParticleFxBindGroupDepth.Get() == sceneDepth.Get() && ParticleFxBindGroupMs == multisampled) {
			return ParticleFxBindGroup;
		}
		wgpu::BindGroupEntry entries[4] = {};
		entries[0].binding = 0;
		entries[0].buffer = ParticleFxUniformBuffer;
		entries[0].size = sizeof(ParticleFxUniforms);
		entries[1].binding = 1;
		entries[1].buffer = ParticleLightBuffer;
		entries[1].size = sizeof(LightUniforms);
		entries[2].binding = 2;
		entries[2].textureView = sceneDepth && !multisampled ? sceneDepth : ParticleDummyDepthView;
		entries[3].binding = 3;
		entries[3].textureView = sceneDepth && multisampled ? sceneDepth : ParticleDummyDepthMsView;
		wgpu::BindGroupDescriptor desc{};
		desc.label = "renderer3d-particle-fx-bg";
		desc.layout = ParticleFxLayout;
		desc.entryCount = 4;
		desc.entries = entries;
		ParticleFxBindGroup = device.CreateBindGroup(&desc);
		ParticleFxBindGroupDepth = ParticleFxBindGroup ? sceneDepth : nullptr;
		ParticleFxBindGroupMs = multisampled;
		return ParticleFxBindGroup;
	}

	wgpu::Texture Renderer3D::GpuState::CreateShadowTexture(wgpu::Device device, uint32_t width, uint32_t height, const char* label) {
		wgpu::TextureDescriptor desc{};
		desc.size = { width, height, 1 };
		desc.format = k_ShadowFormat;
		desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::TextureBinding;
		desc.label = label;
		return device.CreateTexture(&desc);
	}

	// The atlas of every cascade's map (Lighting3D::ShadowAtlasLayout).
	wgpu::TextureView Renderer3D::GpuState::EnsureShadowMap(wgpu::Device device, uint32_t width, uint32_t height) {
		if (ShadowView && ShadowWidth == width && ShadowHeight == height) return ShadowView;
		PreviousShadows.Valid = false;
		ShadowTexture = CreateShadowTexture(device, width, height, "renderer3d-shadow-map");
		ShadowView = ShadowTexture ? ShadowTexture.CreateView() : nullptr;
		ShadowWidth = ShadowView ? width : 0;
		ShadowHeight = ShadowView ? height : 0;
		return ShadowView;
	}

	// The point/spot atlas (Lighting3D::GetLocalShadowAtlasLayout); kept while its size holds, so tiles are reused.
	wgpu::TextureView Renderer3D::GpuState::EnsureLocalShadowMap(wgpu::Device device, uint32_t width, uint32_t height) {
		if (LocalShadowView && LocalShadowWidth == width && LocalShadowHeight == height) return LocalShadowView;
		PreviousShadows.Valid = false;
		LocalShadowTexture = CreateShadowTexture(device, width, height, "renderer3d-local-shadow-map");
		LocalShadowView = LocalShadowTexture ? LocalShadowTexture.CreateView() : nullptr;
		LocalShadowWidth = LocalShadowView ? width : 0;
		LocalShadowHeight = LocalShadowView ? height : 0;
		return LocalShadowView;
	}

	void Renderer3D::GpuState::ReleaseLocalShadowMap() {
		PreviousShadows.Valid = false;
		LocalShadowView = nullptr;
		LocalShadowTexture = nullptr;
		LocalShadowWidth = LocalShadowHeight = 0;
	}

	void Renderer3D::GpuState::ReleaseShadowMap() {
		PreviousShadows.Valid = false;
		ShadowView = nullptr;
		ShadowTexture = nullptr;
		ShadowWidth = ShadowHeight = 0;
	}

	wgpu::BindGroup Renderer3D::GpuState::GetFrameBindGroup(wgpu::Device device, wgpu::TextureView shadowView, wgpu::TextureView localShadowView,
		wgpu::TextureView ambientOcclusionView) {
		if (!ambientOcclusionView) ambientOcclusionView = AoDummyView;
		const wgpu::TextureView indirectView = IndirectView ? IndirectView : IndirectDummyView;
		const wgpu::TextureView probeView = ReflectionProbeView ? ReflectionProbeView : ReflectionProbeDummyView;
		if (FrameBindGroup && FrameBindGroupProbeView.Get() == probeView.Get() && FrameBindGroupShadowView.Get() == shadowView.Get()
			&& FrameBindGroupLocalView.Get() == localShadowView.Get() && FrameBindGroupAoView.Get() == ambientOcclusionView.Get()
			&& FrameBindGroupEnvironmentView.Get() == EnvironmentSpecularView.Get()
			&& FrameBindGroupIndirectView.Get() == indirectView.Get()) return FrameBindGroup;
		if (!ambientOcclusionView || !indirectView) return nullptr;
		FrameBindGroup = CreateFrameBindGroup(device, FrameUniformBuffer, shadowView, localShadowView, ambientOcclusionView, indirectView);
		FrameBindGroupShadowView = FrameBindGroup ? shadowView : nullptr;
		FrameBindGroupLocalView = FrameBindGroup ? localShadowView : nullptr;
		FrameBindGroupAoView = FrameBindGroup ? ambientOcclusionView : nullptr;
		FrameBindGroupEnvironmentView = FrameBindGroup ? EnvironmentSpecularView : nullptr;
		FrameBindGroupIndirectView = FrameBindGroup ? indirectView : nullptr;
		FrameBindGroupProbeView = FrameBindGroup ? probeView : nullptr;
		return FrameBindGroup;
	}

	wgpu::BindGroup Renderer3D::GpuState::GetCutoutShadowFrameGroup(wgpu::Device device, size_t index) {
		if (CutoutShadowEnvironmentView.Get() != EnvironmentSpecularView.Get() || CutoutShadowProbeView.Get() != ReflectionProbeView.Get()) {
			CutoutShadowFrameGroups.fill(nullptr);
			CutoutShadowEnvironmentView = EnvironmentSpecularView;
			CutoutShadowProbeView = ReflectionProbeView;
		}
		wgpu::BindGroup& group = CutoutShadowFrameGroups[index];
		if (!group) {
			constexpr size_t cascades = Lighting3D::k_MaxShadowCascades;
			const wgpu::Buffer& buffer = index == 0 ? FrameUniformBuffer
				: index < cascades ? CascadeFrameBuffers[index] : LocalFrameBuffers[index - cascades];
			if (buffer) group = CreateFrameBindGroup(device, buffer, DummyShadowView, DummyShadowView, AoDummyView, IndirectDummyView);
		}
		return group;
	}

	wgpu::BindGroup Renderer3D::GpuState::CreateFrameBindGroup(wgpu::Device device, const wgpu::Buffer& frameBuffer, const wgpu::TextureView& shadowView,
		const wgpu::TextureView& localShadowView, const wgpu::TextureView& ambientOcclusionView, const wgpu::TextureView& indirectView) {
		wgpu::BindGroupEntry entries[14] = {};
		entries[0].binding = 0;
		entries[0].buffer = frameBuffer;
		entries[0].size = sizeof(FrameUniforms);
		entries[1].binding = 1;
		entries[1].buffer = LightBuffer;
		entries[1].size = sizeof(LightUniforms);
		entries[2].binding = 2;
		entries[2].textureView = shadowView;
		entries[3].binding = 3;
		entries[3].sampler = ShadowSampler;
		entries[4].binding = 4;
		entries[4].buffer = LocalShadowBuffer;
		entries[4].size = sizeof(LocalShadowUniforms);
		entries[5].binding = 5;
		entries[5].textureView = localShadowView;
		entries[6].binding = 6;
		entries[6].textureView = ambientOcclusionView;
		// A probe's irradiance cube always comes with its specular cube, so the specular view keys the group.
		entries[7].binding = 7;
		entries[7].textureView = EnvironmentSpecularView;
		entries[8].binding = 8;
		entries[8].textureView = EnvironmentIrradianceView;
		entries[9].binding = 9;
		entries[9].sampler = EnvironmentSampler;
		entries[10].binding = 10;
		entries[10].buffer = EnvironmentUniformBuffer;
		entries[10].size = sizeof(EnvironmentUniforms);
		entries[11].binding = 11;
		entries[11].textureView = indirectView;
		entries[12].binding = 12;
		entries[12].textureView = ReflectionProbeView ? ReflectionProbeView : ReflectionProbeDummyView;
		entries[13].binding = 13;
		entries[13].buffer = LightVolumeBuffer;
		entries[13].size = k_LightVolumeBufferSize;

		wgpu::BindGroupDescriptor desc{};
		desc.layout = FrameLayout;
		desc.entryCount = 14;
		desc.entries = entries;
		desc.label = "renderer3d-frame-bg";
		return device.CreateBindGroup(&desc);
	}

	// Rebuilds the linear samplers when the texture settings changed; cached material groups still hold the old ones.
	void Renderer3D::GpuState::ApplyTextureSampling(wgpu::Device device, TextureQualityLevel quality, AnisotropicFilteringLevel anisotropy) {
		if (LinearRepeatSampler && quality == SamplerTextureQuality && anisotropy == SamplerAnisotropy) return;
		LinearRepeatSampler = CreateRepeatSampler(device, wgpu::FilterMode::Linear, "renderer3d-linear-repeat",
			ResolveTextureSampling(Filter::Bilinear, quality, anisotropy));
		AnisotropicRepeatSampler = CreateRepeatSampler(device, wgpu::FilterMode::Linear, "renderer3d-anisotropic-repeat",
			ResolveTextureSampling(Filter::Anisotropic, quality, anisotropy));
		SamplerTextureQuality = quality;
		SamplerAnisotropy = anisotropy;
		MaterialGroups.clear();
	}

	const std::vector<std::unique_ptr<Texture2D>>& Renderer3D::GpuState::ResolveModelTextures(uint64_t guid, const MeshAsset& asset) {
		auto& cached = ModelTextures[guid];
		cached.LastUse = std::chrono::steady_clock::now();
		if (cached.Revision != asset.Revision) {
			// Cached groups and bundles own texture views too: retire all owners on a model reload.
			MaterialGroups.clear(); ResetShadowBundles(); ColorDrawBundle.Reset();
			cached.Values.clear();
			cached.Values.resize(asset.Textures.size());
			for (size_t i = 0; i < asset.Textures.size(); ++i) {
				const auto& source = asset.Textures[i];
				if (!source.Image) continue;
				auto texture = std::make_unique<Texture2D>();
				texture->SetSampler(source.Filtering, source.WrapU, source.WrapV);
				if (texture->LoadFromImage(*source.Image, "glTF:" + std::to_string(guid) + ":" + std::to_string(i), true, false, false))
					cached.Values[i] = std::move(texture);
			}
			cached.Revision = asset.Revision;
		}
		return cached.Values;
	}

	wgpu::BindGroup Renderer3D::GpuState::GetMaterialBindGroup(wgpu::Device device, const std::array<uint64_t, 5>& textures, const Material& material) {
		auto* white = TextureManager::GetTexture(TextureManager::GetDefaultTexture(DefaultTexture::Pixel));
		if (!white) return nullptr;
		std::array<WebGPUBackend::TextureLookup, 5> lookups;
		std::array<uint64_t, 14> key{};
		uint32_t textureMask = 0;
		wgpu::BindGroupEntry entries[11] = {};
		for (size_t i = 0; i < textures.size(); ++i) {
			lookups[i] = WebGPUBackend::LookupTexture2D(textures[i]);
			if (lookups[i].Valid) textureMask |= 1u << i;
			if (!lookups[i].Valid) lookups[i] = WebGPUBackend::LookupTexture2D(white->GetHandle());
			if (!lookups[i].Valid) return nullptr;
			const auto sampler = lookups[i].SceneSampler ? lookups[i].SceneSampler : lookups[i].Sampler;
			key[i * 2] = reinterpret_cast<uintptr_t>(lookups[i].View.Get());
			key[i * 2 + 1] = reinterpret_cast<uintptr_t>(sampler.Get());
			entries[i * 2].binding = static_cast<uint32_t>(i * 2);
			entries[i * 2].textureView = lookups[i].View;
			entries[i * 2 + 1].binding = static_cast<uint32_t>(i * 2 + 1);
			entries[i * 2 + 1].sampler = sampler;
		}
		const MaterialUniforms uniforms{
			{ material.AlphaCutoff, (textureMask & 2u) ? material.NormalScale : 0.0f, material.OcclusionStrength, static_cast<float>(textureMask) },
			{ material.LinearColorFactors ? 1.0f : 0.0f, material.DoubleSided ? 1.0f : 0.0f, DitheredShadow(material) ? 1.0f : 0.0f, 0.0f } };
		key[10] = std::bit_cast<uint32_t>(uniforms.Params.x);
		key[11] = std::bit_cast<uint32_t>(uniforms.Params.y);
		key[12] = std::bit_cast<uint32_t>(uniforms.Params.z);
		// Back-face order shares the group with StandardBinding, so it is part of the key too.
		key[13] = (material.LinearColorFactors ? 1u : 0u) | (material.DoubleSided ? 2u : 0u)
			| (DitheredShadow(material) ? 4u : 0u) | (BackFacesFirst(material) ? 8u : 0u) | (textureMask << 4);
		const auto now = std::chrono::steady_clock::now();
		if (auto it = MaterialGroups.find(key); it != MaterialGroups.end()) {
			it->second.LastUse = now;
			return it->second.Group;
		}
		auto buffer = CreateBufferWithData(device, wgpu::BufferUsage::Uniform, &uniforms, sizeof(uniforms), "renderer3d-material-options");
		entries[10].binding = 10; entries[10].buffer = buffer; entries[10].size = sizeof(uniforms);
		wgpu::BindGroupDescriptor desc{};
		desc.layout = MaterialLayout; desc.entryCount = 11; desc.entries = entries;
		desc.label = "renderer3d-material-bg";
		auto group = device.CreateBindGroup(&desc);
		if (group) MaterialGroups.emplace(key, CachedMaterialGroup{ group, now });
		return group;
	}

	const Renderer3D::GpuState::MeshBuffers* Renderer3D::GpuState::ResolveCustomMesh(wgpu::Device device, uint64_t guid, const MeshAsset& asset, bool wireframe) {
		CustomMeshEntry& entry = CustomMeshes[guid];
		entry.LastUsed = std::chrono::steady_clock::now();
		entry.UsedSincePurge = true;
		if (wireframe && entry.WireRevision != asset.Revision) {
			const std::vector<uint32_t> lines = BuildWireIndices(asset.Data.Indices);
			const uint64_t lineBytes = lines.size() * sizeof(uint32_t);
			bool uploaded = false;
			if (IsRuntimeMeshGuid(guid)) {
				uploaded = EnsureBuffer(device, entry.Buffers.WireIndices, entry.WireIndexCapacity, lineBytes, wgpu::BufferUsage::Index, "renderer3d-runtime-mesh-wire-ib");
				if (uploaded) device.GetQueue().WriteBuffer(entry.Buffers.WireIndices, 0, lines.data(), lineBytes);
			}
			else {
				entry.Buffers.WireIndices = CreateBufferWithData(device, wgpu::BufferUsage::Index, lines.data(), lineBytes, "renderer3d-custom-mesh-wire-ib");
				uploaded = static_cast<bool>(entry.Buffers.WireIndices);
			}
			entry.Buffers.WireIndexCount = uploaded ? static_cast<uint32_t>(lines.size()) : 0;
			entry.WireRevision = asset.Revision;
		}
		if (entry.Revision != asset.Revision) {
			const PrimitiveMeshData& data = asset.Data;
			const uint64_t vertexBytes = data.Vertices.size() * sizeof(MeshVertex);
			const uint64_t indexBytes = data.Indices.size() * sizeof(uint32_t);
			if (IsRuntimeMeshGuid(guid)) {
				// Runtime meshes typically change every frame: grow-only buffers rewritten in place instead of reallocated.
				if (!EnsureBuffer(device, entry.Buffers.Vertices, entry.VertexCapacity, vertexBytes, wgpu::BufferUsage::Vertex, "renderer3d-runtime-mesh-vb")
					|| !EnsureBuffer(device, entry.Buffers.Indices, entry.IndexCapacity, indexBytes, wgpu::BufferUsage::Index, "renderer3d-runtime-mesh-ib")) {
					return nullptr;
				}
				wgpu::Queue queue = device.GetQueue();
				queue.WriteBuffer(entry.Buffers.Vertices, 0, data.Vertices.data(), vertexBytes);
				queue.WriteBuffer(entry.Buffers.Indices, 0, data.Indices.data(), indexBytes);
			}
			else {
				entry.Buffers.Vertices = CreateBufferWithData(device, wgpu::BufferUsage::Vertex, data.Vertices.data(), vertexBytes, "renderer3d-custom-mesh-vb");
				entry.Buffers.Indices = CreateBufferWithData(device, wgpu::BufferUsage::Index, data.Indices.data(), indexBytes, "renderer3d-custom-mesh-ib");
			}
			// Runtime meshes can rewrite the same GPU buffers in place.
			entry.Buffers.GeometryVersion = ++NextGeometryVersion;
			entry.Buffers.IndexCount = static_cast<uint32_t>(data.Indices.size());
			entry.Buffers.VertexCount = static_cast<uint32_t>(data.Vertices.size());
			entry.Revision = asset.Revision;
		}
		return entry.Buffers.Vertices && entry.Buffers.Indices ? &entry.Buffers : nullptr;
	}

	Renderer3D::GpuState::SkinnedEntry& Renderer3D::GpuState::ResolveSkinnedPose(const SkinnedKey& key, const SkinnedMeshRendererComponent& renderer,
		const MeshAsset& asset, std::chrono::steady_clock::time_point now) {
		SkinnedEntry& entry = SkinnedMeshes[key];
		entry.LastUsed = now;
		entry.UsedSincePurge = true;
		const SkinnedMeshData& data = *asset.Skin;
		const SkeletalPoseRequest pose = SkinnedMeshAnimationSystem::GetDrawnPose(renderer, data);
		if (!entry.PoseValid || entry.Model != renderer.Model || entry.Revision != asset.Revision || !(entry.Pose == pose)) {
			PendingPoses.push_back({ &entry, &asset, renderer.Model, pose });
		}
		entry.Buffers.VertexCount = static_cast<uint32_t>(data.BindVertices.size());
		return entry;
	}

	void Renderer3D::GpuState::EvaluatePendingPoses() {
		if (PendingPoses.empty()) return;
		const bool parallel = PendingPoses.size() >= 64 && JobSystem::CanParallelize(ParallelWorkload::SkeletalPoses);
		const size_t grain = parallel ? 32 : PendingPoses.size();
		const size_t chunks = (PendingPoses.size() + grain - 1) / grain;
		if (PoseScratch.size() < chunks) PoseScratch.resize(chunks);
		auto evaluate = [&](size_t chunk) {
			auto& scratch = PoseScratch[chunk];
			const size_t end = std::min((chunk + 1) * grain, PendingPoses.size());
			for (size_t i = chunk * grain; i < end; ++i) {
				const auto& work = PendingPoses[i];
				auto& entry = *work.Entry;
				const auto& asset = *work.Asset;
				const auto& data = *asset.Skin;
				FUNKE_PROFILE_SCOPE("Renderer3D.SkinningPose");
				if (!SkeletalAnimation::FindNodeMatrices(asset.Skin, work.Pose, scratch.Nodes)) {
					SkeletalAnimation::EvaluatePose(data, work.Pose, scratch.Nodes, scratch.Current, scratch.Previous);
					// Scripts that read a bone next frame, before the pose moves on.
					SkeletalAnimation::StoreNodeMatrices(asset.Skin, work.Pose, scratch.Nodes);
				}
				SkeletalAnimation::ComputeJointMatrices(data, scratch.Nodes, entry.Joints);
				SkeletalAnimation::EvaluateMorphWeights(data, work.Pose, entry.MorphWeights);
				entry.Cullable = SkeletalAnimation::PosedBounds(data, entry.Joints, entry.BoundsMin, entry.BoundsMax, entry.MorphWeights);
				if (!entry.Cullable) {
					entry.BoundsMin = asset.BoundsMin;
					entry.BoundsMax = asset.BoundsMax;
				}
				entry.Model = work.Model;
				entry.Revision = asset.Revision;
				entry.Pose = work.Pose;
				entry.PoseValid = true;
				entry.VerticesDirty = true;
			}
		};
		if (parallel) ParallelFor(0, chunks, evaluate, 1);
		else evaluate(0);
	}

	bool Renderer3D::GpuState::EnsureSkinPipeline(wgpu::Device device) {
		if (SkinPipelineAttempted) return static_cast<bool>(SkinPipeline);
		SkinPipelineAttempted = true;
		if (const char* fallback = std::getenv("FUNKE_REFERENCE_CPU_SKINNING"); fallback && std::strcmp(fallback, "1") == 0)
			return false;
		if (device.GetLimits(&SkinLimits) != wgpu::Status::Success || SkinLimits.maxStorageBuffersPerShaderStage < 3
			|| SkinLimits.maxComputeInvocationsPerWorkgroup < SkinningCompute::k_WorkgroupSize
			|| SkinLimits.maxComputeWorkgroupSizeX < SkinningCompute::k_WorkgroupSize) return false;
		wgpu::BindGroupLayoutEntry entries[5]{};
		for (uint32_t i = 0; i < 5; ++i) {
			entries[i].binding = i;
			entries[i].visibility = wgpu::ShaderStage::Compute;
			entries[i].buffer.type = i == 2 ? wgpu::BufferBindingType::Storage
				: i == 4 ? wgpu::BufferBindingType::Uniform : wgpu::BufferBindingType::ReadOnlyStorage;
		}
		auto create = [&](const char* code, size_t bindings, const char* label, wgpu::BindGroupLayout& layout, wgpu::ComputePipeline& pipeline) {
			wgpu::ShaderSourceWGSL source{};
			source.code = code;
			wgpu::ShaderModuleDescriptor moduleDesc{};
			moduleDesc.nextInChain = &source;
			moduleDesc.label = label;
			const wgpu::ShaderModule module = device.CreateShaderModule(&moduleDesc);
			if (!WebGPUBackend::ShaderModuleCompiled(module)) return;
			layout = CreateLayout(device, entries, bindings, label);
			wgpu::PipelineLayoutDescriptor layoutDesc{};
			layoutDesc.bindGroupLayoutCount = 1;
			layoutDesc.bindGroupLayouts = &layout;
			wgpu::ComputePipelineDescriptor desc{};
			desc.layout = device.CreatePipelineLayout(&layoutDesc);
			desc.compute.module = module;
			desc.compute.entryPoint = "skin";
			desc.label = label;
			pipeline = device.CreateComputePipeline(&desc); ++g_PipelineCreations;
		};
		create(SkinningCompute::k_Shader, 3, "renderer3d-skinning", SkinLayout, SkinPipeline);
		if (SkinPipeline && SkinLimits.maxStorageBuffersPerShaderStage >= 4 && SkinLimits.maxUniformBufferBindingSize >= SkinningCompute::k_MorphWeightBytes) {
			create(SkinningCompute::MorphShader().c_str(), 5, "renderer3d-morph-skinning", MorphLayout, MorphPipeline);
		}
		return static_cast<bool>(SkinPipeline);
	}

	bool Renderer3D::GpuState::SkinOnGpu(wgpu::Device device, wgpu::CommandEncoder encoder, wgpu::ComputePassEncoder& pass,
		SkinnedEntry& entry, const SkinnedMeshData& data) {
		if (!EnsureSkinPipeline(device) || !SkinningCompute::FitsLimits(data.BindVertices.size(), entry.Joints.size(),
			SkinLimits.maxStorageBufferBindingSize, SkinLimits.maxBufferSize, SkinLimits.maxComputeWorkgroupsPerDimension)) return false;
		const bool morphs = !data.MorphDeltas.empty();
		if (morphs && (!MorphPipeline || !SkinningCompute::MorphsFitLimits(data, SkinLimits.maxStorageBufferBindingSize, SkinLimits.maxBufferSize))) {
			if (!MorphFallbackLogged) {
				MorphFallbackLogged = true;
				FNK_CORE_WARN_TAG("Renderer3D", "Morph targets run on the CPU: {} deltas do not fit this device's compute limits", data.MorphDeltas.size());
			}
			return false;
		}
		CustomMeshEntry& model = CustomMeshes[entry.Model];
		if (!model.SkinSource || model.SkinRevision != entry.Revision) {
			if (!SkinningCompute::PackVertices(data, SkinSourceUpload)) return false;
			model.SkinSource = CreateBufferWithData(device, wgpu::BufferUsage::Storage, SkinSourceUpload.data(),
				SkinSourceUpload.size() * sizeof(SkinningCompute::Vertex), "renderer3d-skinning-source");
			model.MorphSource = morphs ? CreateBufferWithData(device, wgpu::BufferUsage::Storage, data.MorphDeltas.data(),
				data.MorphDeltas.size() * sizeof(MorphDelta), "renderer3d-morph-deltas") : nullptr;
			model.SkinRevision = entry.Revision;
		}
		if (!model.SkinSource || (morphs && !model.MorphSource)) return false;
		const uint64_t vertexBytes = data.BindVertices.size() * sizeof(MeshVertex);
		const uint64_t jointBytes = entry.Joints.size() * sizeof(glm::mat4);
		if (!entry.StorageOutput) {
			entry.Buffers.Vertices = nullptr;
			entry.VertexCapacity = 0;
			entry.SkinGroup = nullptr;
		}
		const auto oldVertices = entry.Buffers.Vertices.Get();
		const auto oldJoints = entry.JointBuffer.Get();
		if (!EnsureBuffer(device, entry.Buffers.Vertices, entry.VertexCapacity, vertexBytes,
			wgpu::BufferUsage::Vertex | wgpu::BufferUsage::Storage, "renderer3d-skinned-vb")
			|| !EnsureBuffer(device, entry.JointBuffer, entry.JointCapacity, jointBytes, wgpu::BufferUsage::Storage, "renderer3d-skinning-joints")) return false;
		if (morphs && !entry.MorphBuffer) {
			wgpu::BufferDescriptor weights{};
			weights.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
			weights.size = SkinningCompute::k_MorphWeightBytes;
			weights.label = "renderer3d-morph-weights";
			entry.MorphBuffer = device.CreateBuffer(&weights);
			if (!entry.MorphBuffer) return false;
			entry.SkinGroup = nullptr;
		}
		entry.StorageOutput = true;
		if (!entry.SkinGroup || entry.SkinSource.Get() != model.SkinSource.Get() || oldVertices != entry.Buffers.Vertices.Get()
			|| oldJoints != entry.JointBuffer.Get() || entry.GroupVertexBytes != vertexBytes || entry.GroupJointBytes != jointBytes) {
			wgpu::BindGroupEntry bindings[5]{};
			bindings[0].buffer = model.SkinSource;
			bindings[0].size = data.BindVertices.size() * sizeof(SkinningCompute::Vertex);
			bindings[1].buffer = entry.JointBuffer;
			bindings[1].size = jointBytes;
			bindings[2].buffer = entry.Buffers.Vertices;
			bindings[2].size = vertexBytes;
			if (morphs) {
				bindings[3].buffer = model.MorphSource;
				bindings[3].size = data.MorphDeltas.size() * sizeof(MorphDelta);
				bindings[4].buffer = entry.MorphBuffer;
				bindings[4].size = SkinningCompute::k_MorphWeightBytes;
			}
			for (uint32_t i = 0; i < 5; ++i) bindings[i].binding = i;
			wgpu::BindGroupDescriptor desc{};
			desc.layout = morphs ? MorphLayout : SkinLayout;
			desc.entries = bindings;
			desc.entryCount = morphs ? 5 : 3;
			desc.label = "renderer3d-skinning";
			entry.SkinGroup = device.CreateBindGroup(&desc);
			entry.SkinSource = model.SkinSource;
			entry.GroupVertexBytes = vertexBytes;
			entry.GroupJointBytes = jointBytes;
		}
		if (!entry.SkinGroup) return false;
		// Palettes belong to entities: queued uploads cannot overwrite another dispatch's pose.
		device.GetQueue().WriteBuffer(entry.JointBuffer, 0, entry.Joints.data(), jointBytes);
		FUNKE_PROFILE_VALUE("Renderer3D.JointUploadBytes", float(jointBytes));
		if (morphs) device.GetQueue().WriteBuffer(entry.MorphBuffer, 0, entry.MorphWeights.data(), entry.MorphWeights.size() * sizeof(float));
		if (!pass) {
			wgpu::ComputePassDescriptor desc{};
			desc.label = "renderer3d-skinning";
			SkinTrace.emplace(encoder, desc);
			pass = encoder.BeginComputePass(&desc);
			pass.SetPipeline(morphs ? MorphPipeline : SkinPipeline);
			SkinPassMorphs = morphs;
		}
		else if (SkinPassMorphs != morphs) {
			pass.SetPipeline(morphs ? MorphPipeline : SkinPipeline);
			SkinPassMorphs = morphs;
		}
		pass.SetBindGroup(0, entry.SkinGroup);
		pass.DispatchWorkgroups(static_cast<uint32_t>((data.BindVertices.size() + SkinningCompute::k_WorkgroupSize - 1) / SkinningCompute::k_WorkgroupSize));
		if (!SkinDispatchLogged) {
			FNK_CORE_INFO_TAG("Renderer3D", "GPU skinning active (compute, {} vertices in first dispatch)", data.BindVertices.size());
			SkinDispatchLogged = true;
		}
		return true;
	}

	void Renderer3D::GpuState::UpdateSkinnedVertices(wgpu::Device device, wgpu::CommandEncoder encoder, wgpu::ComputePassEncoder& pass, const SkinnedWork& work) {
		SkinnedEntry& entry = *work.Entry;
		if (!entry.VerticesDirty && entry.Buffers.Vertices) return;
		const SkinnedMeshData& data = *work.Asset->Skin;
		if (!SkinOnGpu(device, encoder, pass, entry, data)) {
			FUNKE_PROFILE_SCOPE("Renderer3D.SkinningFallback");
			SkeletalAnimation::SkinVertices(data, entry.Joints, entry.Vertices, entry.MorphWeights);
			const uint64_t bytes = entry.Vertices.size() * sizeof(MeshVertex);
			const auto oldVertices = entry.Buffers.Vertices.Get();
			if (bytes == 0 || !EnsureBuffer(device, entry.Buffers.Vertices, entry.VertexCapacity, bytes, wgpu::BufferUsage::Vertex, "renderer3d-skinned-vb")) {
				entry.Buffers.Vertices = nullptr;
				entry.VertexCapacity = 0;
				entry.StorageOutput = false;
				return;
			}
			if (entry.Buffers.Vertices.Get() != oldVertices) {
				entry.StorageOutput = false;
				entry.SkinGroup = nullptr;
			}
			device.GetQueue().WriteBuffer(entry.Buffers.Vertices, 0, entry.Vertices.data(), bytes);
		}
		entry.VerticesDirty = false;
	}

	TextureHandle Renderer3D::GpuState::ResolveMaterialTexture(uint64_t textureGuid) {
		if (textureGuid == 0) return TextureHandle{};
		TextureEntry& entry = MaterialTextures[textureGuid];
		if (TextureManager::IsValid(entry.Handle)) return entry.Handle;
		const auto now = std::chrono::steady_clock::now();
		// Missing textures are retried once a second instead of hitting the disk every frame.
		if (entry.LastAttempt != std::chrono::steady_clock::time_point{} && now - entry.LastAttempt < std::chrono::seconds(1)) {
			return TextureHandle{};
		}
		entry.LastAttempt = now;
		entry.Handle = TextureManager::LoadTextureByUUID(textureGuid, Filter::Bilinear, Wrap::Repeat, Wrap::Repeat);
		return entry.Handle;
	}
} // namespace Funke
