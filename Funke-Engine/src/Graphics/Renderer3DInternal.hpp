#pragma once

#include "Graphics/Renderer3D.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/Backend/PipelineBatch.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/FramebufferCache.hpp"
#include "Graphics/Frustum.hpp"
#include "Graphics/Lighting3D.hpp"
#include "Graphics/IdleCacheSweep.hpp"
#include "Graphics/Renderer3DUniforms.hpp"
#include "Graphics/Renderer3DGpuParticles.hpp"
#include "Graphics/Renderer3DScenePass.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/Shader.hpp"
#include "Graphics/Shaders/MeshFeatures.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Graphics/SkinningCompute.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureSampling.hpp"
#include "Graphics/WeightedBlendedOit.hpp"
#include "Profiling/GpuTimer.hpp"
#include <entt/container/dense_map.hpp>
#include <webgpu/webgpu_cpp.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <deque>
#include <atomic>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Funke {
	namespace Renderer3DDetail {
		extern std::atomic<size_t> g_PipelineCreations;

		constexpr wgpu::TextureFormat k_DepthFormat = wgpu::TextureFormat::Depth24PlusStencil8;
		constexpr wgpu::TextureFormat k_ShadowFormat = wgpu::TextureFormat::Depth32Float;
		// Frame mesh slots: the primitives first, then each custom mesh asset drawn this frame.
		constexpr size_t k_MeshTypeCount = k_PrimitiveMeshTypeCount;

		// Dense frame lookups keep their storage across passes. Mix all 64 bits because
		// texture handles pack the index in the high half and often share a generation.
		struct FrameKeyHash {
			size_t operator()(uint64_t value) const noexcept {
				value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
				value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
				return static_cast<size_t>(value ^ (value >> 31));
			}
		};

		template<typename Value>
		using FrameLookup = entt::dense_map<uint64_t, Value, FrameKeyHash>;

		template<typename Value>
		void ResetFrameLookup(FrameLookup<Value>& lookup) {
			const size_t previousSize = lookup.size();
			lookup.clear();
			// clear resets EnTT's bucket count; reserve restores it without reallocating.
			lookup.reserve(previousSize);
		}

		struct SkyUniforms {
			glm::mat4 InverseViewProjection;
			glm::vec4 Top;
			glm::vec4 Horizon;
			glm::vec4 Ground;
			glm::vec4 SunDirection;
			glm::vec4 SunColor;
			glm::vec4 Params;
		};
		static_assert(sizeof(SkyUniforms) == 160);

		// Must match the instance attributes (locations 3..13) of the "mesh" WGSL; the first 64 bytes also feed "shadow3d".
		struct MeshInstance {
			glm::vec4 Model[4];
			glm::vec4 Normal[3];
			glm::vec4 Color;
			glm::vec4 Emissive;
			glm::vec4 Surface;
			glm::vec4 UvTransform;
			// `@property instance` values of a custom shader; only pipelines of such shaders read it (location 15).
			glm::vec4 Custom;
		};
		static_assert(sizeof(MeshInstance) == 192);
		constexpr uint32_t k_InstanceVec4Count = 11;

		// The per-instance attributes of a custom shader's pipeline; returns their count.
		inline uint32_t FillCustomInstanceAttributes(wgpu::VertexAttribute (&out)[k_InstanceVec4Count + 1], const ShaderDescription& description) {
			const uint32_t count = k_InstanceVec4Count + (description.InstanceFloats > 0 ? 1 : 0);
			for (uint32_t i = 0; i < count; ++i) {
				out[i].format = wgpu::VertexFormat::Float32x4;
				out[i].offset = static_cast<uint64_t>(i) * 16u;
				out[i].shaderLocation = i < k_InstanceVec4Count ? 3u + i : k_MeshInstanceValuesLocation;
			}
			return count;
		}

		struct ParticleFrameUniforms {
			glm::mat4 ViewProjection;
			glm::vec4 CameraRight;
			glm::vec4 CameraUp;
			glm::vec4 Params;
		};
		static_assert(sizeof(ParticleFrameUniforms) == 112);

		// Group 2 of the lit/soft particle pipelines ("ParticleFx" in the "particle3d" WGSL).
		struct ParticleFxUniforms {
			glm::vec4 Ambient;
			glm::vec4 DepthParams;
			glm::vec4 Params;
		};
		static_assert(sizeof(ParticleFxUniforms) == 48);

		// Must match the instance attributes of the "particle3d" WGSL.
		struct ParticleInstance {
			glm::vec4 PositionSize;
			glm::vec4 Color;
			glm::vec4 Params;  // rotation, soft dot, soft fade distance, lit
			float Length;
		};
		static_assert(sizeof(ParticleInstance) == 52);

		struct ParticleBatch {
			uint32_t First;
			uint32_t Count;
			TextureHandle Texture;
			ParticleBlendMode3D Blend;
			float ViewDistanceSq;
			bool Fx = false;
			bool Soft = false;
			wgpu::Buffer Vertices;
			wgpu::Buffer Indices;
			uint32_t IndexCount = 0;
			uint32_t VertexCount = 0;
			bool Lit = false;
			// Set for a GPU-simulated system; Count is then only an estimate for the statistics.
			GpuParticles::Draw Gpu{};
		};

		// Mesh pipeline variants beyond opaque/transparent and culling.
		enum class MeshPass : uint8_t {
			Standard = 0,
			// Transparent, front faces culled: the first half of a SortedBackFacesFirst draw.
			BackFaces = 1,
			// fs_oit into the WeightedBlendedOit accumulation targets.
			WeightedBlended = 2,
			Outline = 3,
			Solid = 4,
			Cutout = 5
		};

		inline MeshPass ColorPass(MaterialSurface surface, const std::array<uint64_t, 5>& textures) {
			if (surface == MaterialSurface::Cutout) return MeshPass::Cutout;
			if (surface == MaterialSurface::Opaque && textures == std::array<uint64_t, 5>{}) return MeshPass::Solid;
			return MeshPass::Standard;
		}

		struct DrawItem {
			uint64_t Key;          // frame mesh slot << 40 | noShadow << 32 | texture slot
			uint32_t Instance;
			float ViewDistanceSq;  // sorts transparent items back to front
			bool Transparent;
			bool DepthOnlyShadow;
			MeshPass Pass;
			uint32_t Custom = 0;   // frame custom-material slot + 1; 0 = the standard shader
			uint8_t Cascades = 0;  // bit i: drawn into shadow cascade i
			bool WeightedBlended = false;  // transparent, drawn through WeightedBlendedOit instead of sorted
			uint8_t LocalTiles = 0;  // bit i: drawn into tile i of the point/spot shadow atlas
			bool Outlined = false;
			uint8_t Reflection = 0;  // `@reflection` materials: the scene's index in FrameReflectionGroups
		};

		// One custom-shaded material drawn this frame.
		struct FrameCustom {
			uint64_t MaterialGuid = 0;
			const Material* Material = nullptr;
			const CustomShaderProgram* Program = nullptr;
			wgpu::RenderPipeline Pipeline;
			wgpu::BindGroup Group;
			// Set when the shader has fn vertex or discards: the shadow pass then draws through its own entry points.
			wgpu::RenderPipeline ShadowPipeline;
		};

		struct SceneLighting {
			std::vector<Lighting3D::LightCandidate> Selected;
			glm::vec3 FlatAmbient{ 0.0f };
			int ShadowedLight = -1;
		};

		inline glm::vec4 ToVec4(const Color& c) { return { c.r, c.g, c.b, c.a }; }

		inline bool IsSrgbFormat(wgpu::TextureFormat format) {
			return format == wgpu::TextureFormat::BGRA8UnormSrgb || format == wgpu::TextureFormat::RGBA8UnormSrgb;
		}

		// GFX-019 transparency contracts of a standard-shader material (user shaders ignore them).
		inline bool DitheredShadow(const Material& m) {
			return m.Surface == MaterialSurface::Transparent && m.TransparentShadows == TransparentShadowMode::Dithered;
		}
		inline bool BackFacesFirst(const Material& m) {
			return m.Surface == MaterialSurface::Transparent && m.DoubleSided && m.Transparency == MaterialTransparency::SortedBackFacesFirst;
		}
		inline bool IsWeightedBlended(const Material& m) {
			return m.Surface == MaterialSurface::Transparent && m.Transparency == MaterialTransparency::WeightedBlended;
		}

		wgpu::Buffer CreateBufferWithData(wgpu::Device device, wgpu::BufferUsage usage, const void* data, size_t size, const char* label);
		std::vector<uint32_t> BuildWireIndices(const std::vector<uint32_t>& triangles);
		bool EnsureBuffer(wgpu::Device device, wgpu::Buffer& buffer, uint64_t& capacity, uint64_t needed, wgpu::BufferUsage usage, const char* label);
		wgpu::Buffer CreateUniformBuffer(wgpu::Device device, uint64_t size, const char* label);
		wgpu::BindGroupLayoutEntry UniformEntry(uint32_t binding, uint64_t size, wgpu::ShaderStage visibility);
		wgpu::BindGroupLayout CreateLayout(wgpu::Device device, const wgpu::BindGroupLayoutEntry* entries, size_t count, const char* label);
		wgpu::BindGroup CreateUniformBindGroup(wgpu::Device device, wgpu::BindGroupLayout layout, wgpu::Buffer buffer, uint64_t size, const char* label);
		wgpu::PipelineLayout CreatePipelineLayout(wgpu::Device device, const wgpu::BindGroupLayout* layouts, size_t count, const char* label);
		wgpu::Sampler CreateRepeatSampler(wgpu::Device device, wgpu::FilterMode filter, const char* label,
			const TextureSamplingQuality& sampling = {});
		SceneLighting CollectLights(std::span<Scene* const> scenes, const glm::vec3& cameraPosition,
			const FrustumPlanes& cameraFrustum, int maxLights, const glm::vec3& origin);
	}

	// The probes one RenderMeshes call captures, and the grid they belong to.
	struct Renderer3D::LightProbeCapture {
		std::vector<glm::dvec3> Positions;  // world
		std::vector<uint32_t> Slots;        // in LightVolumeBuffer
		glm::dmat3 Axes{ 1.0 };             // the faces look along the box
		glm::vec3 Cell{ 1.0f };             // probe spacing per axis
		float Reach = 0.0f;                 // half size of the captured box
		float FarPlane = 50.0f;
		float Blend = 1.0f;                 // share of the new capture
		bool Drawn = false;
	};

	struct VolumetricFogState;

	struct Renderer3D::GpuState {
		struct MeshBuffers {
			wgpu::Buffer Vertices;
			wgpu::Buffer Indices;
			uint32_t IndexCount = 0;
			uint32_t FirstIndex = 0;
			uint32_t VertexCount = 0;  // for the Tris/Verts statistics
			// LineList edges, built on the first wireframe draw.
			wgpu::Buffer WireIndices;
			uint32_t WireIndexCount = 0;
			uint64_t GeometryVersion = 0;
		};
		uint64_t NextGeometryVersion = Renderer3DDetail::k_MeshTypeCount;

		// The instance mirror covers transforms. These fields cover the remaining inputs
		// to opaque, undeformed shadow depth, including submesh ranges and atlas routing.
		struct ShadowCaster {
			uint64_t Geometry;
			uint32_t FirstIndex, IndexCount;
			uint8_t Cascades, LocalTiles;
			bool operator==(const ShadowCaster&) const = default;
		};
		struct ShadowHistory {
			bool Valid = false;
			size_t Cascades = 0, LocalTiles = 0;
			std::array<glm::mat4, Lighting3D::k_MaxShadowCascades> Sun;
			std::array<glm::mat4, Renderer3DDetail::k_LocalShadowTiles> Local;
			std::vector<ShadowCaster> Casters;
		} PreviousShadows;

		bool UploadInstances(const wgpu::Queue& queue);
		enum class ShadowAction { Render, RenderAndCache, Reuse };
		ShadowAction PrepareShadows(bool sameCasterModels, size_t sunCount, const Lighting3D::ShadowCascadeSet& cascades,
			size_t tileCount, const std::array<glm::mat4, Renderer3DDetail::k_LocalShadowTiles>& localMatrices);

		// Raw handles describe draw semantics without per-draw wrapper AddRef/Release traffic.
		// A finished bundle owns the referenced Dawn resources; its signature is never hash-only.
		struct BundleDraw {
			WGPURenderPipeline Pipeline = nullptr;
			WGPUBindGroup FrameGroup = nullptr;
			WGPUBindGroup MaterialGroup = nullptr;
			WGPUBuffer Vertices = nullptr;
			WGPUBuffer Indices = nullptr;
			uint32_t IndexCount = 0;
			uint32_t InstanceCount = 0;
			uint32_t FirstInstance = 0;
			uint32_t FirstIndex = 0;
			WGPUBindGroup ReflectionGroup = nullptr;  // group 3 of `@reflection` materials
			bool operator==(const BundleDraw&) const = default;
		};

		struct BundlePassKey {
			WGPUBuffer Instances = nullptr;
			wgpu::TextureFormat ColorFormat = wgpu::TextureFormat::Undefined;
			wgpu::TextureFormat DepthFormat = wgpu::TextureFormat::Undefined;
			uint32_t SampleCount = 1;
			bool operator==(const BundlePassKey&) const = default;
		};

		struct DirectDrawEncoder {
			WGPURenderPassEncoder Handle;
			void Pipeline(WGPURenderPipeline value) const { wgpuRenderPassEncoderSetPipeline(Handle, value); }
			void Group(uint32_t slot, WGPUBindGroup value) const { wgpuRenderPassEncoderSetBindGroup(Handle, slot, value, 0, nullptr); }
			void Vertex(uint32_t slot, WGPUBuffer value) const { wgpuRenderPassEncoderSetVertexBuffer(Handle, slot, value, 0, WGPU_WHOLE_SIZE); }
			void Index(WGPUBuffer value) const { wgpuRenderPassEncoderSetIndexBuffer(Handle, value, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE); }
			void Draw(const BundleDraw& value) const { wgpuRenderPassEncoderDrawIndexed(Handle, value.IndexCount, value.InstanceCount, value.FirstIndex, 0, value.FirstInstance); }
		};

		struct RecordedDrawEncoder {
			WGPURenderBundleEncoder Handle;
			void Pipeline(WGPURenderPipeline value) const { wgpuRenderBundleEncoderSetPipeline(Handle, value); }
			void Group(uint32_t slot, WGPUBindGroup value) const { wgpuRenderBundleEncoderSetBindGroup(Handle, slot, value, 0, nullptr); }
			void Vertex(uint32_t slot, WGPUBuffer value) const { wgpuRenderBundleEncoderSetVertexBuffer(Handle, slot, value, 0, WGPU_WHOLE_SIZE); }
			void Index(WGPUBuffer value) const { wgpuRenderBundleEncoderSetIndexBuffer(Handle, value, WGPUIndexFormat_Uint32, 0, WGPU_WHOLE_SIZE); }
			void Draw(const BundleDraw& value) const { wgpuRenderBundleEncoderDrawIndexed(Handle, value.IndexCount, value.InstanceCount, value.FirstIndex, 0, value.FirstInstance); }
		};

#if defined(__EMSCRIPTEN__) && !defined(__wasm64__)
		static void EncodeBundleDraws(const DirectDrawEncoder& encoder, const BundlePassKey& key, const std::vector<BundleDraw>& draws);
#endif

		template<class Encoder>
		static void EncodeBundleDraws(const Encoder& encoder, const BundlePassKey& key, const std::vector<BundleDraw>& draws) {
			WGPURenderPipeline pipeline = nullptr;
			WGPUBindGroup frameGroup = nullptr, materialGroup = nullptr, reflectionGroup = nullptr;
			WGPUBuffer vertices = nullptr, indices = nullptr;
			encoder.Vertex(1, key.Instances);
			for (const BundleDraw& draw : draws) {
				if (pipeline != draw.Pipeline) {
					encoder.Pipeline(draw.Pipeline);
					pipeline = draw.Pipeline;
					frameGroup = materialGroup = nullptr;
				}
				if (frameGroup != draw.FrameGroup) {
					encoder.Group(0, draw.FrameGroup);
					frameGroup = draw.FrameGroup;
				}
				// Depth-only shadows need no material group. Pipeline switches reset both bindings above.
				if (draw.MaterialGroup && materialGroup != draw.MaterialGroup) {
					encoder.Group(1, draw.MaterialGroup);
					materialGroup = draw.MaterialGroup;
				}
				if (draw.ReflectionGroup && reflectionGroup != draw.ReflectionGroup) {
					encoder.Group(3, draw.ReflectionGroup);
					reflectionGroup = draw.ReflectionGroup;
				}
				if (vertices != draw.Vertices) {
					encoder.Vertex(0, draw.Vertices);
					vertices = draw.Vertices;
				}
				if (indices != draw.Indices) {
					encoder.Index(draw.Indices);
					indices = draw.Indices;
				}
				encoder.Draw(draw);
			}
		}

		struct DrawBundleCache {
			static constexpr size_t k_MinDraws = 64;
			wgpu::RenderBundle Bundle;
			BundlePassKey Key;
			std::vector<BundleDraw> Signature;
			bool HaveSignature = false;
			bool Attempted = false;
			int64_t LastFrame = -1;

			void Reset() {
				Bundle = nullptr;
				Signature.clear();
				HaveSignature = false;
				Attempted = false;
				LastFrame = -1;
			}

			void Submit(wgpu::Device device, wgpu::RenderPassEncoder pass, const BundlePassKey& key,
				std::vector<BundleDraw>& draws, int64_t frame) {
				if (draws.size() < k_MinDraws) {
					Reset();
					if (!draws.empty()) EncodeBundleDraws(DirectDrawEncoder{ pass.Get() }, key, draws);
					return;
				}
				// Keep the old bundle alive during comparison: its references prevent handle-address reuse.
				const bool same = HaveSignature && Key == key && Signature == draws;
				if (!same) {
					Bundle = nullptr;
					Attempted = false;
				}
				// Two equal signatures on consecutive frames before recording. Failed attempts wait for a change.
				if (same && !Bundle && !Attempted && frame == LastFrame + 1) {
					Attempted = true;
					wgpu::RenderBundleEncoderDescriptor desc{};
					desc.label = "renderer3d-stable-draws";
					desc.colorFormatCount = key.ColorFormat == wgpu::TextureFormat::Undefined ? 0 : 1;
					desc.colorFormats = desc.colorFormatCount ? &key.ColorFormat : nullptr;
					desc.depthStencilFormat = key.DepthFormat;
					desc.sampleCount = key.SampleCount;
					wgpu::RenderBundleEncoder recorder = device.CreateRenderBundleEncoder(&desc);
					if (recorder) {
						EncodeBundleDraws(RecordedDrawEncoder{ recorder.Get() }, key, draws);
						Bundle = recorder.Finish();
					}
				}
				if (Bundle) pass.ExecuteBundles(1, &Bundle);
				else EncodeBundleDraws(DirectDrawEncoder{ pass.Get() }, key, draws);
				LastFrame = frame;
				if (!same) {
					Key = key;
					Signature.swap(draws);
					HaveSignature = true;
				}
			}
		};

		// One per shadow cascade: each draws its own subset with its own light matrix.
		std::array<DrawBundleCache, Lighting3D::k_MaxShadowCascades> ShadowDrawBundles;
		std::array<DrawBundleCache, Renderer3DDetail::k_LocalShadowTiles> LocalShadowDrawBundles;
		void ResetShadowBundles() {
			PreviousShadows.Valid = false;
			for (DrawBundleCache& bundle : ShadowDrawBundles) bundle.Reset();
			for (DrawBundleCache& bundle : LocalShadowDrawBundles) bundle.Reset();
		}
		DrawBundleCache ColorDrawBundle;
		std::vector<BundleDraw> ShadowBundleDraws;
		std::vector<BundleDraw> ColorBundleDraws;
		std::vector<BundleDraw> TransparentDirectDraws;
		std::vector<BundleDraw> OitDraws;
		WeightedBlendedOit Oit;
		// `@sceneInputs` surfaces: drawn last, far to near, in a pass of their own that reads a copy of the scene
		// colour and the scene depth through group 2 (Renderer3DSceneInputs.cpp).
		std::vector<BundleDraw> SceneInputDraws;
		// One of them writes depth (`@depthWrite true`): the pass then samples a copy, as an attachment being written cannot be read.
		bool SceneInputWritesDepth = false;
		// Two each: an Editor View beside a Game View would otherwise resize a single copy twice per frame.
		struct SceneCopy {
			wgpu::Texture Texture;
			wgpu::TextureView View;
			uint64_t LastUse = 0;

			bool Matches(uint32_t width, uint32_t height, wgpu::TextureFormat format, uint32_t samples) const {
				return View && Texture.GetWidth() == width && Texture.GetHeight() == height && Texture.GetFormat() == format
					&& Texture.GetSampleCount() == samples;
			}
		};
		std::array<SceneCopy, 2> SceneDepthCopies;
		uint64_t SceneCopyUses = 0;
		// The matching copy, or the least recently used one for the caller to recreate.
		SceneCopy& PickSceneCopy(std::array<SceneCopy, 2>& copies, uint32_t width, uint32_t height, wgpu::TextureFormat format,
			uint32_t samples) {
			SceneCopy* pick = copies[0].LastUse <= copies[1].LastUse ? &copies[0] : &copies[1];
			for (SceneCopy& copy : copies) if (copy.Matches(width, height, format, samples)) pick = &copy;
			pick->LastUse = ++SceneCopyUses;
			return *pick;
		}
		wgpu::BindGroupLayout SceneInputLayout;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> SceneInputPipelineLayouts;
		wgpu::Buffer SceneInputUniformBuffer;
		wgpu::Sampler SceneInputSampler;
		wgpu::Texture SceneInputDummyColor;
		wgpu::TextureView SceneInputDummyColorView;
		wgpu::Texture SceneInputDummyDepth;
		wgpu::Texture SceneInputDummyDepthMs;
		wgpu::TextureView SceneInputDummyDepthView;
		wgpu::TextureView SceneInputDummyDepthMsView;
		// Outline and pick passes bind this: they run the same fragment code without a captured scene.
		wgpu::BindGroup SceneInputDummyGroup;
		std::array<SceneCopy, 2> SceneColorCopies;
		wgpu::BindGroup SceneInputGroup;
		WGPUTextureView SceneInputGroupColor = nullptr;
		WGPUTextureView SceneInputGroupDepth = nullptr;
		bool SceneInputGroupMs = false;
		wgpu::ShaderModule SceneCopyModule;
		wgpu::BindGroupLayout SceneCopyLayout;
		wgpu::PipelineLayout SceneCopyPipelineLayout;
		std::unordered_map<uint32_t, wgpu::RenderPipeline> SceneCopyPipelines;
		bool SceneInputsReady = false;

		// Screen-space ambient occlusion (Renderer3DAmbientOcclusion.cpp): a half-resolution view depth/normal prepass of
		// the opaque draws, GTAO and a 4x4 bilateral blur into the texture group 0 binding 6 hands to the mesh shaders.
		struct AmbientOcclusionTargets {
			wgpu::Texture Depth, ViewDepth, Normal, Raw, Result;
			wgpu::TextureView DepthView, ViewDepthView, NormalView, RawView, ResultView;
			wgpu::BindGroup TraceGroup, BlurGroup;
			uint32_t Width = 0, Height = 0;
			uint64_t LastUse = 0;
		};
		struct AmbientOcclusionRequest {
			glm::mat4 RelativeView{ 1.0f };
			glm::mat4 ViewProjection{ 1.0f };
			glm::mat4 Projection{ 1.0f };
			AmbientOcclusionQualityLevel Quality = AmbientOcclusionQualityLevel::Off;
			float Radius = 1.0f;
			float Intensity = 1.0f;
			// Indirect diffuse light needs the depth/normal prepass even while Quality is Off.
			bool Prepass = false;
			// DrawItems [0, OpaqueEnd) are the opaque draws.
			size_t OpaqueEnd = 0;
			uint32_t TargetWidth = 0, TargetHeight = 0;
		};
		std::array<AmbientOcclusionTargets, 2> AoTargets;
		uint64_t AoUseCounter = 0;
		AmbientOcclusionTargets* AoPending = nullptr;
		AmbientOcclusionRequest AoRequest;
		wgpu::ShaderModule AoModule;
		wgpu::BindGroupLayout AoViewLayout, AoTraceLayout, AoBlurLayout;
		wgpu::PipelineLayout AoSolidPipelineLayout, AoCutoutPipelineLayout, AoTracePipelineLayout, AoBlurPipelineLayout;
		wgpu::Buffer AoViewBuffer, AoTraceBuffer;
		wgpu::BindGroup AoViewGroup;
		// Keyed by cutout | cull mode << 1 | probe faces << 8.
		std::unordered_map<uint32_t, wgpu::RenderPipeline> AoPrepassPipelines;
		// Custom Mesh3D shaders by program id (their vs_ao/fs_ao; bit 63: probe faces); failed creations stay cached as null.
		std::unordered_map<uint64_t, wgpu::RenderPipeline> AoCustomPipelines;
		wgpu::RenderPipeline AoTracePipeline, AoBlurPipeline;
		wgpu::Texture AoDummy;
		wgpu::TextureView AoDummyView;
		std::vector<BundleDraw> AoDraws;
		bool InitializeAmbientOcclusion(wgpu::Device device);
		void ReleaseAmbientOcclusionTargets();
		// Picks the targets for this view and fills frame.AmbientOcclusion*; returns the view group 0 binding 6 binds (the
		// dummy when AO is off or nothing opaque can take part). EncodeAmbientOcclusion then draws them.
		wgpu::TextureView PrepareAmbientOcclusion(wgpu::Device device, const AmbientOcclusionRequest& request,
			Renderer3DDetail::FrameUniforms& frame);
		// After skinning; frameGroup is the view's group 0, which custom shaders' vs_ao reads. Returns the draw calls issued.
		uint32_t EncodeAmbientOcclusion(wgpu::Device device, wgpu::CommandEncoder& encoder, const wgpu::BindGroup& frameGroup);
		// Consecutive opaque DrawItems one instanced draw covers; the hidden ones are left out.
		struct OpaqueBatch {
			const MeshBuffers* Buffers;
			uint32_t Slot, Custom;
			Renderer3DDetail::MeshPass Pass;
			uint32_t First, Count;
		};
		std::vector<OpaqueBatch> CollectOpaqueBatches(size_t opaqueEnd) const;
		// The view-depth/normal draws of batches; viewGroup holds the matrices of standard materials. probeFaces keeps back
		// faces of single-sided materials and writes their depth negative.
		wgpu::RenderPipeline GetCustomPrepassPipeline(wgpu::Device device, const CustomShaderProgram& program, bool probeFaces);
		void CollectPrepassDraws(wgpu::Device device, const std::vector<OpaqueBatch>& batches, const wgpu::BindGroup& frameGroup,
			const wgpu::BindGroup& viewGroup, bool probeFaces, std::vector<BundleDraw>& out);

		// Screen-space indirect diffuse light (Renderer3DIndirect.cpp): rays over the AO prepass pick up the previous
		// frame's lit colour, reprojected from a half-resolution history of it; a 4x4 and a wide bilateral blur give the
		// texture group 0 binding 11 hands to the mesh shaders. The opaque result of each view becomes the next history.
		struct IndirectTargets {
			wgpu::Texture History, Raw, Blurred, Result;
			wgpu::TextureView HistoryView, RawView, BlurredView, ResultView;
			wgpu::Buffer Uniforms;
			wgpu::BindGroup TraceGroup, BlurGroup, WideGroup, CaptureGroup;
			// AO prepass views the groups bind, and the colour the capture group reads.
			WGPUTextureView BoundDepth = nullptr, BoundCapture = nullptr;
			uint32_t Width = 0, Height = 0;
			// The history's view: camera-relative view-projection, render origin, camera position and forward.
			bool HistoryValid = false;
			glm::mat4 HistoryViewProjection{ 1.0f };
			glm::vec3 HistoryOrigin{ 0.0f }, HistoryCamera{ 0.0f }, HistoryForward{ 0.0f, 0.0f, -1.0f };
		};
		struct IndirectRequest {
			IndirectDiffuseQualityLevel Quality = IndirectDiffuseQualityLevel::Off;
			float Intensity = 1.0f;
			float Radius = 5.0f;
			glm::mat4 ViewProjection{ 1.0f };  // camera-relative
			glm::vec3 Origin{ 0.0f };          // render origin of the camera-relative space
			glm::vec3 Camera{ 0.0f };          // camera position, camera-relative space
		};
		// Index-aligned with AoTargets, whose prepass textures they read.
		std::array<IndirectTargets, 2> IndirectSets;
		IndirectTargets* IndirectPending = nullptr;
		IndirectTargets* IndirectCapturePending = nullptr;
		AmbientOcclusionTargets* IndirectPrepass = nullptr;
		IndirectRequest IndirectFrame;
		wgpu::ShaderModule IndirectModule;
		wgpu::BindGroupLayout IndirectLayout;
		wgpu::RenderPipeline IndirectTracePipeline, IndirectBlurPipeline, IndirectWidePipeline, IndirectCapturePipeline;
		wgpu::PipelineLayout IndirectPipelineLayout;
		wgpu::Texture IndirectDummy;
		wgpu::TextureView IndirectDummyView;
		// What group 0 binding 11 binds for the view being drawn; the dummy while off.
		wgpu::TextureView IndirectView;
		wgpu::TextureView FrameBindGroupIndirectView;
		bool InitializeIndirect(wgpu::Device device);
		void ReleaseIndirectTargets();
		// After PrepareAmbientOcclusion (whose request asked for the prepass): picks this view's set, fills
		// frame.IndirectDiffuse and IndirectView. EncodeIndirect then traces after EncodeAmbientOcclusion.
		void PrepareIndirect(wgpu::Device device, const IndirectRequest& request, Renderer3DDetail::FrameUniforms& frame);
		uint32_t EncodeIndirect(wgpu::Device device, wgpu::CommandEncoder& encoder, const Renderer3DDetail::FrameUniforms& frame);
		// After the opaque surfaces: stores their lit colour as the next frame's history. Needs a target that can be
		// sampled or resolved (not a single-sample swap chain); returns whether a pass was encoded.
		bool CaptureIndirectHistory(wgpu::Device device, wgpu::CommandEncoder& encoder, const WebGPUBackend::CurrentTargetInfo& target);

		// Planar reflections (Renderer3DReflections.cpp): each scene with a PlanarReflection is drawn mirrored at it into a
		// target of its own before the view's meshes; the scene's `@reflection` Mesh3D shaders read it through group 3.
		struct PlanarReflectionSlot {
			// Scene and image of the reflection rendered for the view being drawn; null otherwise.
			const Scene* Owner = nullptr;
			wgpu::TextureView View;
			float PlaneHeight = 0.0f;
			FramebufferCache<2> Targets;
			wgpu::Buffer UniformBuffer;
			wgpu::BindGroup Group;
			WGPUTextureView GroupView = nullptr;
			int LastFrame = 0;
		};
		std::deque<PlanarReflectionSlot> Reflections;
		// Slots in use for the view being drawn.
		size_t ReflectionCount = 0;
		void ClearReflections();
		// The scene's index in FrameReflectionGroups.
		uint8_t FindReflection(const Scene& scene) const;
		wgpu::BindGroupLayout ReflectionLayout;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> ReflectionPipelineLayouts;
		wgpu::Buffer ReflectionDummyUniformBuffer;
		wgpu::Sampler ReflectionSampler;
		wgpu::Texture ReflectionDummy;
		wgpu::TextureView ReflectionDummyView;
		// Outline and pick passes, and views without a reflection, bind this: hasReflection() is false.
		wgpu::BindGroup ReflectionDummyGroup;
		// Opaque `@reflection` draws, encoded directly after the opaque bundle with groups 2 and 3 bound.
		std::vector<BundleDraw> ReflectionDraws;
		// Group 3 of the view RenderMeshes is drawing: one per slot in use, then the placeholder for scenes without a
		// reflection. Empty when no frame material reads one.
		std::vector<wgpu::BindGroup> FrameReflectionGroups;
		// The mirrored pass keeps its own instance upload and opaque bundle, so neither pass re-uploads or re-records
		// because of the other.
		struct ViewDrawHistory {
			wgpu::Buffer InstanceBuffer;
			uint64_t InstanceCapacity = 0;
			std::vector<Renderer3DDetail::MeshInstance> InstanceUpload;
			DrawBundleCache ColorDrawBundle;
		} MirrorHistory;
		void SwapMirrorHistory() {
			std::swap(InstanceBuffer, MirrorHistory.InstanceBuffer);
			std::swap(InstanceCapacity, MirrorHistory.InstanceCapacity);
			std::swap(InstanceUpload, MirrorHistory.InstanceUpload);
			std::swap(ColorDrawBundle, MirrorHistory.ColorDrawBundle);
		}
		// The mirrored pass draws the shadow maps with the main view's cascades and lights; the main view's
		// RenderMeshes then skips its own shadow passes when its matrices match.
		struct SharedShadows {
			bool Valid = false;
			size_t SunCount = 0, LocalTiles = 0;
			std::array<glm::mat4, Lighting3D::k_MaxShadowCascades> Sun{};
			std::array<glm::mat4, Renderer3DDetail::k_LocalShadowTiles> Local{};
		} ReflectionShadows;
		// Which pass last drew the shadow maps: the shadow cache is only reused by the same one.
		bool ShadowsDrawnByMirror = false;
		bool MirrorPassActive = false;
		bool InitializeReflections(wgpu::Device device);
		// Group 0..1 for plain custom shaders, + 2 for `@sceneInputs`, + 2 and 3 for `@reflection`.
		wgpu::PipelineLayout GetCustomColorPipelineLayout(const ShaderDescription& description, const wgpu::BindGroupLayout& customLayout);
		// Fills FrameReflectionGroups and writes the uniforms they read. A mirrored pass only gets the placeholder.
		void PrepareReflectionGroups(wgpu::Device device, bool mirrored, uint32_t targetWidth, uint32_t targetHeight);
		wgpu::BindGroup PrepareReflectionGroup(wgpu::Device device, PlanarReflectionSlot& slot, uint32_t targetWidth, uint32_t targetHeight);

		// Screen-space reflections (Renderer3DScreenSpaceReflections.cpp): after the opaque pass, glossy standard-shader
		// draws run again through fs_ssr, which replaces their sky/environment reflection where a ray over the depth hits.
		std::vector<BundleDraw> SsrDraws;
		wgpu::ShaderModule SsrModule;
		bool SsrAttempted = false;
		wgpu::PipelineLayout SsrPipelineLayout;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> SsrPipelines;
		wgpu::Buffer SsrUniformBuffer;
		// One sample of a multisampled scene depth, which the rays march over.
		wgpu::RenderPipeline SsrDepthPipeline;
		std::array<SceneCopy, 2> SsrDepthCopies;
		wgpu::BindGroup SsrDepthGroup;
		WGPUTextureView SsrDepthGroupSource = nullptr;
		wgpu::TextureView ResolveSsrDepth(wgpu::Device device, wgpu::CommandEncoder& encoder, const wgpu::TextureView& depth, uint32_t width, uint32_t height);
		wgpu::BindGroup SsrGroup;
		WGPUTextureView SsrGroupColor = nullptr;
		WGPUTextureView SsrGroupDepth = nullptr;
		// Compiles the shader on first use, so projects without the effect never pay for it.
		bool EnsureScreenSpaceReflections(wgpu::Device device);
		wgpu::RenderPipeline GetSsrPipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool doubleSided);
		static bool IsScreenSpaceReflectionCandidate(const Renderer3DDetail::MeshInstance& instance);
		// Captures the opaque scene and draws SsrDraws against the read-only depth; returns the draw calls issued.
		uint32_t DrawScreenSpaceReflections(wgpu::Device device, wgpu::CommandEncoder& encoder, const WebGPUBackend::CurrentTargetInfo& target,
			const wgpu::TextureView& depthView, const glm::mat4& projection, ScreenSpaceReflectionsQualityLevel quality);

		// Image-based lighting (Renderer3DEnvironment.cpp): a camera's Environment Map or captured sky as a GGX-prefiltered
		// specular cube and an irradiance cube, bound at group 0 bindings 7-10. Captured again only when its inputs change.
		struct EnvironmentProbe {
			wgpu::Texture Source, Specular, Irradiance;
			wgpu::TextureView SourceCube, SpecularCube, IrradianceCube, SourceStorage;
			std::array<wgpu::TextureView, 6> SourceFaces;
			std::vector<wgpu::BindGroup> DownsampleGroups;  // mip i into mip i + 1
			std::vector<wgpu::BindGroup> SpecularGroups;    // specular mips 1..
			wgpu::BindGroup IrradianceGroup;
			uint64_t Key = 0;
			uint64_t LastUse = 0;
			std::chrono::steady_clock::time_point CapturedAt{};
			bool Captured = false;
		};
		// Created on first use. Captured skies stay in the first two, because a changing sky would fill every slot.
		static constexpr size_t k_SkyProbes = 2;
		std::array<EnvironmentProbe, 6> EnvironmentProbes;
		uint64_t EnvironmentUseCounter = 0;
		wgpu::BindGroupLayout EnvironmentPanoramaLayout, EnvironmentDownsampleLayout, EnvironmentConvolveLayout;
		wgpu::ComputePipeline EnvironmentPanoramaPipeline, EnvironmentDownsamplePipeline, EnvironmentSpecularPipeline,
			EnvironmentIrradiancePipeline;
		// Constant filter parameters: one per specular mip from 1, then the irradiance pass.
		std::vector<wgpu::Buffer> EnvironmentFilterBuffers;
		std::array<wgpu::Buffer, 6> EnvironmentSkyBuffers;
		std::array<wgpu::BindGroup, 6> EnvironmentSkyGroups;
		wgpu::Sampler EnvironmentSampler;
		wgpu::Texture EnvironmentDummy;
		wgpu::TextureView EnvironmentDummyView;
		wgpu::Buffer EnvironmentUniformBuffer;
		// This view's environment, set by PrepareEnvironment and written by RenderMeshes next to the frame uniforms.
		Renderer3DDetail::EnvironmentUniforms EnvironmentFrame{};
		wgpu::TextureView EnvironmentSpecularView, EnvironmentIrradianceView;
		wgpu::TextureView FrameBindGroupEnvironmentView;
		uint64_t EnvironmentCaptureSerial = UINT64_MAX;
		uint64_t EnvironmentFailedMap = 0;
		glm::vec3 EnvironmentSunDirection{ 0.0f, -1.0f, 0.0f };
		Color EnvironmentSunColor{ 1.0f, 1.0f, 1.0f, 1.0f };
		bool EnvironmentFiltersReady = false, EnvironmentFiltersChecked = false;
		// Waits for the filter pipelines started by InitializeEnvironment; false when they are unavailable.
		bool EnsureEnvironmentFilters();
		// Dummies, sampler and uniform buffer (the frame layout needs them); filter pipelines when the device has them.
		bool InitializeEnvironment(wgpu::Device device);
		void PrepareEnvironment(const Camera3DEnvironment& environment, std::span<Scene* const> lightScenes, const RenderViewOptions& options);
		bool CreateEnvironmentProbe(wgpu::Device device, EnvironmentProbe& probe);
		bool CaptureEnvironmentSky(wgpu::Device device, wgpu::CommandEncoder& encoder, EnvironmentProbe& probe,
			const Camera3DEnvironment& environment, const RenderViewOptions& options);
		bool FilterEnvironment(wgpu::Device device, wgpu::CommandEncoder& encoder, EnvironmentProbe& probe, uint64_t panoramaGuid);

		// Local reflection probes (Renderer3DReflectionProbes.cpp): each captured ReflectionProbeComponent owns one cube of
		// an array bound at group 0 binding 12, prefiltered like the environment. Shared by all views that show its scene.
		struct ReflectionProbeEntry {
			const Scene* Owner = nullptr;
			uint64_t SceneId = 0;
			EntityHandle Entity = entt::null;
			glm::dvec3 Position{ 0.0 };      // of the finished or running capture
			glm::dvec3 LastPosition{ 0.0 };  // seen last; a new place counts once the probe rests there
			uint32_t Request = 0;
			uint64_t LayerMask = 0;
			uint64_t TextureRevision = 0;    // assets that finish loading soon after the first capture repeat it
			size_t MeshCount = 0;
			int LastFrame = 0;
			int NextFace = 0;                // 1..5 while a sliced capture runs
			bool Captured = false;
			bool Used = false;
			std::chrono::steady_clock::time_point FirstSeen{}, CapturedAt{};
		};
		std::array<ReflectionProbeEntry, Renderer3DDetail::k_MaxReflectionProbes> ReflectionProbes;
		uint32_t ReflectionProbeCapacity = 0;
		wgpu::Texture ReflectionProbeCubes, ReflectionProbeSource, ReflectionProbeDummy;
		wgpu::TextureView ReflectionProbeView, ReflectionProbeDummyView, ReflectionProbeSourceCube;
		wgpu::TextureView FrameBindGroupProbeView;
		std::array<wgpu::TextureView, 6> ReflectionProbeSourceFaces;
		std::vector<wgpu::BindGroup> ReflectionProbeDownsampleGroups;
		std::vector<wgpu::Buffer> ReflectionProbeFilterBuffers;
		wgpu::ComputePipeline ReflectionProbeFacePipeline;
		FramebufferCache<1> ReflectionProbeTargets;
		int ReflectionProbeStepFrame = -1;
		int ReflectionProbeBusy = -1;        // entry whose faces ReflectionProbeSource holds
		bool ProbeCaptureActive = false;
		bool InitializeReflectionProbes(wgpu::Device device);
		bool EnsureReflectionProbeCubes(wgpu::Device device, uint32_t count);
		bool EnsureReflectionProbeSource(wgpu::Device device);
		void ReleaseReflectionProbeSource();
		bool FilterReflectionProbe(wgpu::Device device, uint32_t index);

		// Light probe volumes (Renderer3DLightProbeVolumes.cpp): each LightProbeVolumeComponent in use owns a range of the
		// probes in LightVolumeBuffer. Shared by all views that show its scene.
		struct LightVolumeEntry {
			const Scene* Owner = nullptr;
			uint64_t SceneId = 0;
			EntityHandle Entity = entt::null;
			glm::dvec3 Center{ 0.0 }, LastCenter{ 0.0 };  // of the capture; seen last
			glm::dmat3 Axes{ 1.0 }, LastAxes{ 1.0 };
			glm::vec3 HalfSize{ 0.0f };
			glm::ivec3 Counts{ 0 };
			uint32_t FirstProbe = 0, ProbeCount = 0;
			uint32_t NextProbe = 0;          // the running round continues here
			int RoundsLeft = 0;              // light bounces once more per round
			bool Settled = false;            // a full round finished since the grid was placed
			uint32_t Request = 0;
			uint64_t LayerMask = 0;
			float CaptureDistance = 0.0f;
			uint64_t TextureRevision = 0;
			size_t MeshCount = 0;
			int LastFrame = 0;
			bool Used = false;
			std::chrono::steady_clock::time_point FirstSeen{}, RoundStarted{};
		};
		// One of this view's volumes, lowest priority first; RenderMeshes makes it relative to its render origin.
		struct LightVolumeView {
			glm::dvec3 Center{ 0.0 };
			glm::dmat3 Axes{ 1.0 };
			Renderer3DDetail::GpuLightVolume Data;
		};
		std::array<LightVolumeEntry, Renderer3DDetail::k_MaxLightVolumes> LightVolumes;
		std::vector<LightVolumeView> LightVolumeViews;
		wgpu::Buffer LightVolumeBuffer, LightProbeFaceBuffer, LightProbeViewBuffer, LightProbeParamsBuffer;
		wgpu::BindGroup LightProbeViewGroup, LightProbeGroup;
		wgpu::BindGroupLayout LightProbeLayout;
		wgpu::ComputePipeline LightProbePipeline;
		WGPUTextureView LightProbeGroupEnvironment = nullptr;
		wgpu::Texture LightProbeColor, LightProbeDistance, LightProbeNormal, LightProbeDepth;
		wgpu::TextureView LightProbeColorArray, LightProbeDistanceArray, LightProbeNormalView, LightProbeDepthView;
		std::vector<wgpu::TextureView> LightProbeColorFaces, LightProbeDistanceFaces;
		// Boxes of Instances while light probes are captured; an infinite extent is never culled.
		struct LightProbeBox { glm::vec3 Center, Extent; };
		std::vector<LightProbeBox> LightProbeBounds;
		FramebufferCache<1> LightVolumeTargets;
		int LightVolumeStepFrame = -1;
		bool LightVolumesAttempted = false, LightVolumesTruncated = false, LightProbesActive = false;
		bool InitializeLightVolumes(wgpu::Device device);
		bool EnsureLightProbeCapture(wgpu::Device device);
		void ReleaseLightProbeCapture();
		void WriteLightVolumes(const wgpu::Queue& queue, const glm::vec3& origin);
		// Draws the opaque DrawItems into both face arrays, once per face of every probe. Returns the draw calls.
		uint32_t EncodeLightProbeFaces(wgpu::Device device, wgpu::CommandEncoder& encoder, const Renderer3DDetail::FrameUniforms& frame,
			const wgpu::BindGroup& frameGroup, const wgpu::TextureView& depth, size_t opaqueEnd, LightProbeCapture& capture);
		// Fills a new entry's probes from the scene's baked file (Renderer3DLightProbeBake.cpp).
		bool RestoreLightVolume(wgpu::Device device, const LightVolumeEntry& entry, float captureDistance);
		bool FilterLightProbes(wgpu::Device device, const LightProbeCapture& capture, const Camera3DEnvironment& environment);

		struct CustomMeshEntry {
			MeshBuffers Buffers;
			wgpu::Buffer SkinSource;
			// The model's morph deltas; null without targets. Replaced together with SkinSource.
			wgpu::Buffer MorphSource;
			uint32_t SkinRevision = 0;
			uint32_t Revision = 0;
			uint32_t WireRevision = 0;
			uint64_t VertexCapacity = 0;
			uint64_t IndexCapacity = 0;
			uint64_t WireIndexCapacity = 0;
			std::chrono::steady_clock::time_point LastUsed{};
			bool UsedSincePurge = false;
		};

		// One posed copy of an animated model per (scene, entity); re-skinned only when the pose or the model changed.
		struct SkinnedKey {
			const Scene* OwnerScene = nullptr;
			uint32_t Entity = 0;
			bool operator==(const SkinnedKey&) const = default;
		};
		struct SkinnedKeyHash {
			size_t operator()(const SkinnedKey& key) const noexcept {
				return std::hash<const void*>{}(key.OwnerScene) ^ (std::hash<uint32_t>{}(key.Entity) * 0x9e3779b97f4a7c15ULL);
			}
		};
		struct SkinnedEntry {
			MeshBuffers Buffers;
			uint64_t VertexCapacity = 0;
			wgpu::Buffer JointBuffer;
			wgpu::Buffer MorphBuffer;
			wgpu::Buffer SkinSource;
			wgpu::BindGroup SkinGroup;
			uint64_t JointCapacity = 0;
			uint64_t GroupVertexBytes = 0;
			uint64_t GroupJointBytes = 0;
			std::vector<glm::mat4> Joints;
			std::vector<float> MorphWeights;
			std::vector<MeshVertex> Vertices;
			SkeletalPoseRequest Pose;
			uint64_t Model = 0;
			uint32_t Revision = 0;
			glm::vec3 BoundsMin{ 0.0f };
			glm::vec3 BoundsMax{ 0.0f };
			bool Cullable = false;
			bool PoseValid = false;
			bool VerticesDirty = true;
			bool StorageOutput = false;
			std::chrono::steady_clock::time_point LastUsed{};
			bool UsedSincePurge = false;
		};
		struct SkinnedWork {
			const MeshAsset* Asset = nullptr;
			SkinnedEntry* Entry = nullptr;
		};
		struct PoseScratchData {
			std::vector<glm::mat4> Nodes;
			std::vector<NodePose> Current;
			std::vector<NodePose> Previous;
		};
		struct PoseWork {
			SkinnedEntry* Entry;
			const MeshAsset* Asset;
			uint64_t Model;
			SkeletalPoseRequest Pose;
		};
		struct SkinnedCandidate {
			Scene* Owner;
			EntityHandle Entity;
			const SkinnedMeshRendererComponent* Renderer;
			const MeshAsset* Asset;
			SkinnedEntry* Entry;
		};
		// World transforms of one scene's renderers, kept in the registry context and indexed by entity index. The
		// translation stays double, so an entry survives a moving render origin; WorldVersion tells when it is stale.
		struct RenderTransformCache {
			struct Entry {
				glm::dvec3 Translation{ 0.0 };
				glm::mat3 Basis{ 1.0f };
				glm::mat3 Normal{ 1.0f };
				EntityHandle Entity = entt::null;
				uint32_t Version = 0;
			};
			std::vector<Entry> Entries;
		};

		struct CachedMaterialGroup {
			wgpu::BindGroup Group;
			std::chrono::steady_clock::time_point LastUse{};
		};
		struct MaterialUniforms { glm::vec4 Params; glm::vec4 Flags; };
		struct ImportedTextures {
			uint32_t Revision = 0;
			std::vector<std::unique_ptr<Texture2D>> Values;
			std::chrono::steady_clock::time_point LastUse{};
		};
		struct TextureEntry {
			TextureHandle Handle;
			std::chrono::steady_clock::time_point LastAttempt{};
		};

		wgpu::ShaderModule MeshModule;
		wgpu::ShaderModule SkyModule;
		wgpu::ShaderModule ShadowModule;
		wgpu::ShaderModule LineModule;
		std::unique_ptr<Shader> GridShader;
		wgpu::ShaderModule GridModule;
		struct GridInstance {
			glm::vec4 CenterSpacing;
			glm::vec4 Color;
			glm::vec4 OriginExtent;
		};
		std::vector<GridInstance> Grids;
		wgpu::Buffer GridInstanceBuffer;
		uint64_t GridInstanceCapacity = 0;
		wgpu::ShaderModule ParticleModule;
		std::shared_ptr<Renderer3DDetail::GpuParticles> ParticleCompute;

		wgpu::BindGroupLayout FrameLayout;
		wgpu::BindGroupLayout MaterialLayout;
		wgpu::BindGroupLayout SkyLayout;
		wgpu::BindGroupLayout ShadowLayout;
		// Group 0 of custom shadow pipelines: the frame uniform only (the shadow map is the pass's attachment).
		wgpu::BindGroupLayout CustomShadowFrameLayout;
		// Per cascade. Cascade 0 reads the frame uniform; the others read a copy with their light matrix.
		std::array<wgpu::BindGroup, Lighting3D::k_MaxShadowCascades> CustomShadowFrameGroups;
		std::array<wgpu::Buffer, Lighting3D::k_MaxShadowCascades> CascadeFrameBuffers;
		// The same per point/spot shadow tile.
		std::array<wgpu::BindGroup, Renderer3DDetail::k_LocalShadowTiles> LocalCustomShadowFrameGroups;
		std::array<wgpu::Buffer, Renderer3DDetail::k_LocalShadowTiles> LocalFrameBuffers;
		// Group 0 for shaders that discard, cascades first, then tiles: the whole frame layout, as fn surface may read any
		// of it, with dummies for the shadow maps being drawn. Rebuilt when the environment probe changes.
		std::array<wgpu::BindGroup, Lighting3D::k_MaxShadowCascades + Renderer3DDetail::k_LocalShadowTiles> CutoutShadowFrameGroups;
		wgpu::TextureView CutoutShadowEnvironmentView;
		wgpu::TextureView CutoutShadowProbeView;
		wgpu::BindGroupLayout LineLayout;
		wgpu::PipelineLayout MeshPipelineLayout;
		wgpu::PipelineLayout SkyPipelineLayout;
		wgpu::PipelineLayout ShadowPipelineLayout;
		wgpu::PipelineLayout DepthShadowLayout;
		wgpu::PipelineLayout LinePipelineLayout;
		wgpu::PipelineLayout WirePipelineLayout;
		wgpu::BindGroupLayout ParticleLayout;
		wgpu::PipelineLayout ParticlePipelineLayout;
		wgpu::Buffer ParticleUniformBuffer;
		wgpu::BindGroup ParticleBindGroup;
		wgpu::Buffer ParticleInstanceBuffer;
		uint64_t ParticleInstanceCapacity = 0;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> ParticlePipelines;
		std::vector<Renderer3DDetail::ParticleInstance> ParticleInstances;
		std::vector<Renderer3DDetail::ParticleBatch> ParticleBatches;
		// One visible CPU-simulated system: culled, sorted and written to ParticleInstances on the job workers.
		struct ParticleJob {
			const ParticleSystem3DComponent* System = nullptr;
			glm::mat4 EmitterWorld{ 1.0f };
			float MeshRadius = 0.0f; // 0: billboards
			size_t Batch = 0;        // its entry in ParticleBatches
			std::vector<std::pair<float, uint32_t>> Order; // squared camera distance, particle
		};
		std::vector<ParticleJob> ParticleJobs; // only the first used ones of a frame; the rest keep their memory
		// Lit/soft particles: own light buffer (the mesh pass may not have run for this camera) and the scene depth.
		wgpu::BindGroupLayout ParticleFxLayout;
		wgpu::PipelineLayout ParticleFxPipelineLayout;
		wgpu::Buffer ParticleFxUniformBuffer;
		wgpu::Buffer ParticleLightBuffer;
		Renderer3DDetail::LightUniforms ParticleLightUpload{};
		wgpu::Texture ParticleDummyDepth;
		wgpu::Texture ParticleDummyDepthMs;
		wgpu::TextureView ParticleDummyDepthView;
		wgpu::TextureView ParticleDummyDepthMsView;
		wgpu::BindGroup ParticleFxBindGroup;
		wgpu::TextureView ParticleFxBindGroupDepth;
		bool ParticleFxBindGroupMs = false;
		wgpu::TextureView OwnDepthSampleView;

		wgpu::Buffer FrameUniformBuffer;
		wgpu::Buffer LightBuffer;
		wgpu::Buffer SkyUniformBuffer;
		std::array<wgpu::Buffer, Lighting3D::k_MaxShadowCascades> ShadowUniformBuffers;
		wgpu::Buffer LineUniformBuffer;
		wgpu::BindGroup FrameBindGroup;
		wgpu::TextureView FrameBindGroupShadowView;
		wgpu::TextureView FrameBindGroupAoView;
		wgpu::BindGroup SkyBindGroup;
		std::array<wgpu::BindGroup, Lighting3D::k_MaxShadowCascades> ShadowBindGroups;
		std::array<wgpu::Buffer, Renderer3DDetail::k_LocalShadowTiles> LocalShadowUniformBuffers;
		std::array<wgpu::BindGroup, Renderer3DDetail::k_LocalShadowTiles> LocalShadowBindGroups;
		wgpu::Buffer LocalShadowBuffer;
		wgpu::TextureView FrameBindGroupLocalView;
		wgpu::BindGroup LineBindGroup;

		wgpu::Sampler ShadowSampler;
		// Bilinear textures; Trilinear and Anisotropic ones also get the anisotropy setting. Both follow the texture quality.
		wgpu::Sampler LinearRepeatSampler;
		wgpu::Sampler AnisotropicRepeatSampler;
		wgpu::Sampler PointRepeatSampler;
		TextureQualityLevel SamplerTextureQuality = TextureQualityLevel::Full;
		AnisotropicFilteringLevel SamplerAnisotropy = AnisotropicFilteringLevel::Off;
		wgpu::Texture ShadowTexture;
		wgpu::TextureView ShadowView;
		uint32_t ShadowWidth = 0;
		uint32_t ShadowHeight = 0;
		wgpu::Texture DummyShadowTexture;
		wgpu::TextureView DummyShadowView;
		wgpu::Texture LocalShadowTexture;
		wgpu::TextureView LocalShadowView;
		uint32_t LocalShadowWidth = 0;
		uint32_t LocalShadowHeight = 0;

		wgpu::Buffer InstanceBuffer;
		uint64_t InstanceCapacity = 0;
		wgpu::Buffer LineVertexBuffer;
		uint64_t LineVertexCapacity = 0;

		std::array<MeshBuffers, Renderer3DDetail::k_MeshTypeCount> Meshes;
		std::array<glm::vec3, Renderer3DDetail::k_MeshTypeCount> MeshBoundsMin{};
		std::array<glm::vec3, Renderer3DDetail::k_MeshTypeCount> MeshBoundsMax{};
		struct LodKey {
			uint64_t SceneId, Camera;
			EntityHandle Entity;
			bool operator==(const LodKey&) const = default;
		};
		struct LodHash {
			size_t operator()(const LodKey& key) const noexcept {
				return std::hash<uint64_t>{}(key.SceneId ^ (key.Camera * 0x9e3779b97f4a7c15ULL) ^ static_cast<uint64_t>(key.Entity));
			}
		};
		struct LodState {
			bool Far = false;
			std::chrono::steady_clock::time_point LastUsed;
		};
		std::unordered_map<LodKey, LodState, LodHash> LodHistory;
		IdleCacheSweep LodSweep, MaterialSweep, TextureSweep;
		std::unordered_map<uint64_t, CustomMeshEntry> CustomMeshes;
		std::unordered_map<SkinnedKey, SkinnedEntry, SkinnedKeyHash> SkinnedMeshes;
		std::vector<PoseScratchData> PoseScratch;
		std::vector<PoseWork> PendingPoses;
		std::vector<SkinnedCandidate> SkinnedCandidates;
		std::vector<EntityHandle> StaleTransforms;
		std::vector<SkinnedWork> FrameSkinning;
		std::vector<SkinningCompute::Vertex> SkinSourceUpload;
		wgpu::BindGroupLayout SkinLayout;
		wgpu::ComputePipeline SkinPipeline;
		// Skinning plus morph targets; null on devices without a fourth storage buffer per stage.
		wgpu::BindGroupLayout MorphLayout;
		wgpu::ComputePipeline MorphPipeline;
		// Which of the two the open skinning pass has bound.
		bool SkinPassMorphs = false;
		bool MorphFallbackLogged = false;
		wgpu::Limits SkinLimits{};
		bool SkinPipelineAttempted = false;
		bool SkinDispatchLogged = false;
		std::optional<GpuPassTrace> SkinTrace;
		std::vector<const MeshBuffers*> FrameMeshes;
		Renderer3DDetail::FrameLookup<uint32_t> FrameMeshSlots;
		Renderer3DDetail::FrameLookup<const MeshAsset*> FrameMeshAssets;
		// Keyed by ScenePipelineKey: the MSAA scene target needs its own variants.
		std::unordered_map<uint64_t, wgpu::RenderPipeline> MeshPipelines;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> SkyPipelines;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> LinePipelines;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> WirePipelines;
		struct OutlineResources {
			wgpu::TextureView Mask;
			wgpu::TextureView Resolve;
			wgpu::BindGroup Group;
			wgpu::RenderPipeline Composite;
			uint32_t Width = 0, Height = 0, Samples = 0;
			wgpu::TextureFormat Format = wgpu::TextureFormat::Undefined;
			bool Prepare(wgpu::Device device, const WebGPUBackend::CurrentTargetInfo& target);
		} Outline;
		uint32_t DrawOutline(wgpu::Device device, wgpu::CommandEncoder encoder, const WebGPUBackend::CurrentTargetInfo& target,
			wgpu::TextureView depthView, wgpu::BindGroup frameGroup, const MeshOutline3D& selection);
		wgpu::RenderPipeline ShadowPipeline;
		wgpu::RenderPipeline DepthShadowPipeline;
		std::map<std::array<uint64_t, 14>, CachedMaterialGroup> MaterialGroups;
		std::unordered_map<uint64_t, ImportedTextures> ModelTextures;
		struct SubmeshBuffers { MeshBuffers Buffers; const MeshBuffers* Source; };
		std::deque<SubmeshBuffers> FrameSubmeshes;
		std::map<std::pair<size_t, uint32_t>, size_t> FrameSubmeshSlots;

		CustomMaterialBindings CustomBindings;
		std::vector<Renderer3DDetail::FrameCustom> FrameCustoms;
		// Material inputs are shared by all instances in this pass and refreshed on the next one.
		struct FrameMaterial {
			const Material* Value = nullptr;
			const CustomShaderProgram* Program = nullptr;
			uint64_t Guid = 0;
			glm::vec4 Color{ 1.0f };
			glm::vec4 Emissive{ 0.0f };
			glm::vec4 Surface{ 0.0f };
			glm::vec4 UvTransform{ 1.0f, 1.0f, 0.0f, 0.0f };
			glm::vec4 InstanceValues{ 0.0f };
			uint32_t TextureSlot = 0;
			Renderer3DDetail::MeshPass Pass = Renderer3DDetail::MeshPass::Standard;
			uint32_t Custom = 0;
			bool Transparent = false;
			bool WeightedBlended = false;
			bool ShadowOff = false;  // TransparentShadowMode::None
			bool ResourcesResolved = false;
		};
		std::vector<FrameMaterial> FrameMaterials;
		// Into FrameMaterials: asset materials by GUID, materials inside a model file by address.
		Renderer3DDetail::FrameLookup<uint32_t> FrameMaterialSlots, FrameImportedMaterialSlots;
		// A model's submeshes with their materials resolved for one set of overrides, shared by every renderer using both.
		struct FramePart {
			const ImportedMeshMaterial* Imported = nullptr;
			uint32_t Material = 0;
			uint32_t FirstIndex = 0;
			uint32_t IndexCount = 0;
			// FrameMeshes slot for the model's shared buffers; skinned copies have their own.
			uint32_t Slot = UINT32_MAX;
		};
		struct FramePartRange { uint32_t First = 0; uint32_t Count = 0; bool Deforms = false; };
		std::vector<FramePart> FrameParts;
		Renderer3DDetail::FrameLookup<FramePartRange> FramePartRanges;
		// By program id, color format and sample count; failed creations stay cached as null.
		std::unordered_map<uint64_t, wgpu::RenderPipeline> CustomPipelines;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> CustomPipelineLayouts;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> CustomShadowPipelines;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> CustomShadowPipelineLayouts;
		std::unordered_map<uint64_t, wgpu::RenderPipeline> CustomPickPipelines;
		// Surface-pick candidates of the current RenderMeshes call: instance index (into Instances), entity, and the
		// world box (with @displacement) that ranks them when there are more than one pick draws.
		struct PickCandidate { uint32_t Instance; EntityHandle Entity; glm::vec3 Center; glm::vec3 Extent; };
		std::vector<PickCandidate> PickCandidates;

		// Swap-chain passes have no depth attachment of their own.
		wgpu::Texture OwnDepthTexture;
		wgpu::TextureView OwnDepthView;
		uint32_t OwnDepthWidth = 0;
		uint32_t OwnDepthHeight = 0;

		// Loaded scene materials own these textures; cached handles can expire on a purge.
		std::unordered_map<uint64_t, TextureEntry> MaterialTextures;
		uint32_t TextureDestroyToken = 0;

		std::vector<Renderer3DDetail::MeshInstance> Instances;
		std::vector<Renderer3DDetail::DrawItem> DrawItems;
		// Input order is independent of DrawItems' batch order. Keep culled entities too:
		// a transform change can bring them back into the camera frustum.
		struct PrimitiveList {
			struct Input {
				EntityHandle Entity;
				uint32_t WorldVersion;
				uint32_t Instance;
				PrimitiveMeshType Mesh;
				bool Lit;
				glm::vec4 Tint;
			};
			std::vector<Input> Inputs;
			glm::mat4 ViewProjection{ 1.0f };
			glm::vec3 Origin{};
			uint64_t SceneId = 0;
			uint64_t Generation = 0;
			bool Valid = false;
		} Primitives;
		// Set for good once such a mesh shader was drawn (ShaderDescription::ReadsSunShadow).
		bool MeshesReadSunShadow = false;
		struct ItemGroup {
			uint64_t Pipeline, Key;
			uint32_t Id;
		};
		struct ItemRank {
			uint32_t Rank, Index;
		};
		// Orders the first count draw items by pipeline and key.
		void GroupOpaqueItems(size_t count);
		std::vector<ItemGroup> ItemGroups;
		std::vector<ItemRank> ItemRanks;
		std::vector<uint32_t> GroupTable, GroupOfItem;
		std::vector<Renderer3DDetail::DrawItem> OrderedItems;
		uint64_t MeshSubmitSerial = UINT64_MAX;
		uint64_t SkySubmitSerial = UINT64_MAX;
		uint64_t ParticleSubmitSerial = UINT64_MAX;
		uint64_t LineSubmitSerial = UINT64_MAX;
		std::vector<Renderer3DDetail::MeshInstance> InstanceUpload;
		// BackFacesFirst: a double-sided MaterialTransparency::SortedBackFacesFirst surface, drawn in two culled passes.
		struct StandardBinding { wgpu::BindGroup Group; bool DoubleSided = false; bool BackFacesFirst = false; };
		std::vector<StandardBinding> FrameTextures;
		Renderer3DDetail::FrameLookup<uint32_t> FrameTextureSlots;
		Renderer3DDetail::LightUniforms LightUpload{};

		// Skybox-target material shaders: group 0 is the gradient sky's block, group 1 the material's.
		std::unordered_map<uint64_t, wgpu::RenderPipeline> CustomSkyPipelines;
		std::unordered_map<uint32_t, wgpu::PipelineLayout> CustomSkyPipelineLayouts;

		wgpu::TextureView EnsureOwnDepth(wgpu::Device device, uint32_t width, uint32_t height);
		wgpu::TextureView GetOwnDepthSampleView();
		bool InitializeParticleFx(wgpu::Device device);
		bool InitializeSceneInputs(wgpu::Device device);
		// {frame, custom material, scene inputs}; null until InitializeSceneInputs succeeded.
		wgpu::PipelineLayout GetSceneInputPipelineLayout(uint32_t textureCount, const wgpu::BindGroupLayout& customLayout);
		// Copies (single sample) or resolves (MSAA) the colour drawn so far into a scene copy; null where the target
		// allows neither (the swap chain).
		// The pass collecting this view's draws, or null when they encode directly.
		MultisampledScenePass* ScenePass = nullptr;
		wgpu::TextureView CaptureSceneColor(wgpu::Device device, wgpu::CommandEncoder& encoder, const WebGPUBackend::CurrentTargetInfo& target);
		// Copies the depth drawn so far; null when the copy could not be created.
		wgpu::TextureView CaptureSceneDepth(wgpu::Device device, wgpu::CommandEncoder& encoder, const wgpu::Texture& source);
		// Captures the scene behind and draws SceneInputDraws; returns the draw calls issued.
		uint32_t DrawSceneInputs(wgpu::Device device, wgpu::CommandEncoder& encoder, const WebGPUBackend::CurrentTargetInfo& target,
			const wgpu::TextureView& depthView, const glm::mat4& relativeViewProjection);
		wgpu::BindGroup GetParticleFxBindGroup(wgpu::Device device, const wgpu::TextureView& sceneDepth, bool multisampled);
		wgpu::Texture CreateShadowTexture(wgpu::Device device, uint32_t width, uint32_t height, const char* label);
		wgpu::TextureView EnsureShadowMap(wgpu::Device device, uint32_t width, uint32_t height);
		wgpu::TextureView EnsureLocalShadowMap(wgpu::Device device, uint32_t width, uint32_t height);
		void ReleaseLocalShadowMap();
		void ReleaseShadowMap();
		wgpu::BindGroup GetFrameBindGroup(wgpu::Device device, wgpu::TextureView shadowView, wgpu::TextureView localShadowView,
			wgpu::TextureView ambientOcclusionView);
		wgpu::BindGroup CreateFrameBindGroup(wgpu::Device device, const wgpu::Buffer& frameBuffer, const wgpu::TextureView& shadowView,
			const wgpu::TextureView& localShadowView, const wgpu::TextureView& ambientOcclusionView, const wgpu::TextureView& indirectView);
		// index: cascade, or k_MaxShadowCascades + point/spot tile.
		wgpu::BindGroup GetCutoutShadowFrameGroup(wgpu::Device device, size_t index);
		void ApplyTextureSampling(wgpu::Device device, TextureQualityLevel quality, AnisotropicFilteringLevel anisotropy);
		const std::vector<std::unique_ptr<Texture2D>>& ResolveModelTextures(uint64_t guid, const MeshAsset& asset);
		wgpu::BindGroup GetMaterialBindGroup(wgpu::Device device, const std::array<uint64_t, 5>& textures, const Material& material);
		const MeshBuffers* ResolveCustomMesh(wgpu::Device device, uint64_t guid, const MeshAsset& asset, bool wireframe);
		SkinnedEntry& ResolveSkinnedPose(const SkinnedKey& key, const SkinnedMeshRendererComponent& renderer,
			const MeshAsset& asset, std::chrono::steady_clock::time_point now);
		void EvaluatePendingPoses();
		bool EnsureSkinPipeline(wgpu::Device device);
		bool SkinOnGpu(wgpu::Device device, wgpu::CommandEncoder encoder, wgpu::ComputePassEncoder& pass,
			SkinnedEntry& entry, const SkinnedMeshData& data);
		void UpdateSkinnedVertices(wgpu::Device device, wgpu::CommandEncoder encoder, wgpu::ComputePassEncoder& pass, const SkinnedWork& work);
		TextureHandle ResolveMaterialTexture(uint64_t textureGuid);

		// Started at initialization and awaited by the first view that uses them, so games without these effects never wait.
		// After the pipelines they fill: destroying them stores what is still compiling.
		PipelineBatch ScreenEffectPipelines, EnvironmentPipelines;

		// While set, the mesh and custom shader pipeline getters below start a missing pipeline in it and return null;
		// once it finished they return the pipeline.
		PipelineBatch* Batch = nullptr;
		// MeshFeature bits the mesh and custom pipeline getters below compile with: all of them, except while RenderMeshes
		// draws a view on a device that gains from leaving out what the view does not use.
		uint32_t Features = MeshFeature_All;
		bool SpecializesMeshes = false;
		struct FeaturePipelineKey {
			uint64_t Pipeline = 0;
			uint32_t Features = 0;
			bool Custom = false;
			bool operator==(const FeaturePipelineKey&) const = default;
		};
		struct FeaturePipelineKeyHash {
			size_t operator()(const FeaturePipelineKey& key) const noexcept {
				const Renderer3DDetail::FrameKeyHash hash;
				return hash(key.Pipeline ^ hash((uint64_t(key.Features) << 1) | uint64_t(key.Custom)));
			}
		};
		// Null while it compiles and when that failed: the general pipeline of MeshPipelines or CustomPipelines draws then.
		std::unordered_map<FeaturePipelineKey, wgpu::RenderPipeline, FeaturePipelineKeyHash> FeaturePipelines;
		// Compiled while the game runs, a few at a time. After the maps it fills.
		PipelineBatch BackgroundPipelines;
		// The pipeline that can draw key with Features now; nothing when CreateLitPipeline has work to do.
		std::optional<wgpu::RenderPipeline> FindLitPipeline(const std::unordered_map<uint64_t, wgpu::RenderPipeline>& general, uint64_t key, bool custom) const;
		// fragment is the one desc points to. program: null for the built-in shader.
		wgpu::RenderPipeline CreateLitPipeline(std::unordered_map<uint64_t, wgpu::RenderPipeline>& general, uint64_t key,
			const wgpu::RenderPipelineDescriptor& desc, wgpu::FragmentState& fragment, const CustomShaderProgram* program);
		wgpu::RenderPipeline CreateCustomPipeline(std::unordered_map<uint64_t, wgpu::RenderPipeline>& cache, uint64_t key,
			const wgpu::RenderPipelineDescriptor& desc, const CustomShaderProgram& program);
		// Creates the pipelines this frame's materials miss together, so a cold shader cache compiles them in parallel.
		// fog and reflections: set when this view draws volumetric fog or screen-space reflections.
		void PrepareFramePipelines(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool prepass,
			VolumetricFogState* fog, bool reflections);
		wgpu::RenderPipeline GetMeshPipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool transparent, bool doubleSided = false,
			Renderer3DDetail::MeshPass meshPass = Renderer3DDetail::MeshPass::Standard);
		wgpu::RenderPipeline GetWirePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount);
		wgpu::RenderPipeline GetCustomPipeline(wgpu::TextureFormat colorFormat, uint32_t sampleCount, const CustomShaderProgram& program, bool outline = false);
		wgpu::RenderPipeline GetCustomShadowPipeline(const CustomShaderProgram& program);
		wgpu::RenderPipeline GetCustomPickPipeline(const CustomShaderProgram& program);
		void ResolveFrameCustoms(wgpu::TextureFormat colorFormat, uint32_t sampleCount);
		wgpu::RenderPipeline GetParticlePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount,
			ParticleBlendMode3D blendMode, bool fx, bool mesh);
		wgpu::RenderPipeline GetShadowPipeline(wgpu::Device device, bool depthOnly);
		wgpu::RenderPipeline GetSkyPipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool depthAttached = false);
		wgpu::RenderPipeline GetCustomSkyPipeline(wgpu::TextureFormat colorFormat, uint32_t sampleCount, const CustomShaderProgram& program,
			bool depthAttached = false);
		wgpu::RenderPipeline GetLinePipeline(wgpu::Device device, wgpu::TextureFormat colorFormat, uint32_t sampleCount, bool depthTested, bool grid = false);
	};

	// Renderer3DVolumetricFog.cpp.
	struct VolumetricFogState {
		struct Pass {
			wgpu::BindGroup Group;
			std::array<WGPUTextureView, 4> Views{};
		};
		// Half resolution: rgb = scattered light, a = view depth. Traced, then blurred.
		FramebufferCache<> TraceTargets, BlurTargets, OutputTargets;
		wgpu::BindGroupLayout Layout;
		wgpu::RenderPipeline Trace, Blur, Composite;
		wgpu::Buffer Uniforms;
		wgpu::TextureView DummyColor;
		std::array<Pass, 3> Passes;
		Framebuffer* Result = nullptr;
		bool Attempted = false;
		bool Wanted = false;  // the active view has fog
		bool Traced = false;

		// True once everything exists. The first call creates it; with a batch the pipelines are there after its Finish.
		bool Ensure(wgpu::Device device, const wgpu::BindGroupLayout& frameLayout, PipelineBatch* batch = nullptr);
		wgpu::BindGroup GetGroup(wgpu::Device device, size_t pass, const std::array<wgpu::TextureView, 4>& views);
	};

	struct Renderer3D::VolumetricFogInput {
		const Renderer3DDetail::FrameUniforms& Frame;
		const wgpu::BindGroup& FrameGroup;
		const WebGPUBackend::CurrentTargetInfo& Target;
	};

	struct Renderer3D::PostProcessState {
		VolumetricFogState Fog;
		PostProcessor Processor;
		PostProcessScene SceneInputs;
		FramebufferCache<> SceneTargets;
		Framebuffer* SceneFbo = nullptr;
		// FXAA result when camera effects still follow it.
		FramebufferCache<> AntiAliasTargets;
		FramebufferCache<> EffectTargets;
		// MSAA4x draws into one of these.
		FramebufferCache<> MsaaTargets;
		WebGPUBackend::BoundTargetSnapshot Caller;
		// The snapshot has no view for the swap chain (acquired lazily); the effects write here.
		WebGPUBackend::CurrentTargetInfo CallerTarget;
		// Null when only anti-aliasing runs.
		const PostProcessing2DComponent* Settings = nullptr;
		// The multisampled target of this pass, resolved into SceneFbo (Intermediate) or straight into the caller.
		Framebuffer* Msaa = nullptr;
		MultisampledScenePass ScenePass;
		// Drawn once the view's mirror and probe captures are done: they reuse its buffers and would split the pass.
		struct QueuedSky { Camera3DView View; Scene* LightScene = nullptr; };
		std::optional<QueuedSky> Sky;
		// SceneFbo holds the scene for FXAA and the effects.
		bool Intermediate = false;
		bool AntiAlias = false;
		bool Active = false;
		bool InitFailed = false;
		uint32_t ViewportX = 0, ViewportY = 0, ViewportWidth = 0, ViewportHeight = 0;

		Framebuffer* AcquireMsaaTarget(int width, int height, TextureFormat format) {
			return MsaaTargets.Acquire({ width, height, format, GetMultisampleCount(AntiAliasingMode::MSAA4x), true });
		}
	};
} // namespace Funke
