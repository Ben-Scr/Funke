#include "pch.hpp"
#include "Graphics/Mesh2DRenderer.hpp"

#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/MeshRenderer2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Log.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Mesh2D.hpp"
#include "Graphics/Renderer2DCollection.hpp"
#include "Graphics/SceneSurface2D.hpp"
#include "Graphics/SpriteResources.hpp"
#include "Graphics/TextureManager.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/Scene.hpp"

#include <glm/common.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>

namespace Funke::Mesh2DRenderer {

	namespace {
		constexpr const char* k_Mesh2DWGSL = R"WGSL(
struct Uniforms {
	viewProj: mat4x4<f32>,
};

@group(0) @binding(0) var<uniform> u: Uniforms;
@group(0) @binding(1) var t_albedo: texture_2d<f32>;
@group(0) @binding(2) var s_albedo: sampler;

struct VertexInput {
	@location(0) position: vec2<f32>,
	@location(1) uv: vec2<f32>,
	@location(2) color: vec4<f32>,
};

struct VertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) color: vec4<f32>,
	@location(1) uv: vec2<f32>,
};

@vertex
fn vs_main(in: VertexInput) -> VertexOutput {
	var out: VertexOutput;
	out.clip_position = u.viewProj * vec4<f32>(in.position, 0.0, 1.0);
	out.color = in.color;
	out.uv = in.uv;
	return out;
}

@fragment
fn fs_main(in: VertexOutput) -> @location(0) vec4<f32> {
	return textureSample(t_albedo, s_albedo, in.uv) * in.color;
}

@fragment
fn fs_wire_main(in: VertexOutput) -> @location(0) vec4<f32> {
	return vec4<f32>(0.0, 0.0, 0.0, 1.0);
}

// Surface pass: the mesh's marker instance (bound as instance data) carries the surface tag in i_data2.w.
struct SurfaceVertexOutput {
	@builtin(position) clip_position: vec4<f32>,
	@location(0) color: vec4<f32>,
	@location(1) uv: vec2<f32>,
	@location(2) @interpolate(flat) surface: f32,
};

@vertex
fn vs_surface(in: VertexInput, @location(3) marker: vec4<f32>) -> SurfaceVertexOutput {
	var out: SurfaceVertexOutput;
	out.clip_position = u.viewProj * vec4<f32>(in.position, 0.0, 1.0);
	out.color = in.color;
	out.uv = in.uv;
	out.surface = marker.w;
	return out;
}

@fragment
fn fs_surface(in: SurfaceVertexOutput) -> FnkSurfaceOutput {
	return fnk_surfaceOutput(textureSample(t_albedo, s_albedo, in.uv) * in.color, in.surface, true);
}
)WGSL";

		// Vertices are written in world space with the component color already applied.
		struct GpuVertex {
			float Position[2];
			float UV[2];
			float Color[4];
		};
		static_assert(sizeof(GpuVertex) == 32);

		struct DrawRange {
			uint32_t FirstIndex = 0;
			uint32_t IndexCount = 0;
			uint32_t FirstWireIndex = 0;
			uint32_t WireIndexCount = 0;
		};

		// Marker draw indices sit between terrain (0x40000000) and particles (0x80000000).
		constexpr uint32_t k_MeshDrawIndexBase = 0x60000000u;

		std::vector<GpuVertex> g_Vertices;
		std::vector<uint32_t> g_Indices;
		std::vector<DrawRange> g_Draws;
		uint32_t g_NextDrawIndex = k_MeshDrawIndexBase;
		bool g_Wireframe = false;

		wgpu::Buffer g_VertexBuffer;
		uint64_t g_VertexCapacity = 0;
		wgpu::Buffer g_IndexBuffer;
		uint64_t g_IndexCapacity = 0;
		// Frame-encoder submit that last read the buffers; rewriting them before it ends would change earlier passes.
		uint64_t g_UsedSubmitSerial = UINT64_MAX;

		wgpu::ShaderModule g_Module;
		bool g_ModuleFailed = false;
		std::unordered_map<uint32_t, wgpu::RenderPipeline> g_Pipelines;
		std::unordered_map<uint64_t, TextureHandle> g_Textures;

		TextureHandle ResolveTexture(uint64_t assetId) {
			// No texture: plain white, so vertex colours show (an empty handle drew nothing at all).
			if (assetId == 0) return TextureManager::GetDefaultTexture(DefaultTexture::Pixel);
			TextureHandle& handle = g_Textures[assetId];
			// The texture's .meta decides filter and wrap.
			if (!TextureManager::IsValid(handle)) handle = TextureManager::LoadTextureByUUID(assetId, Filter::Default);
			return handle;
		}

		bool EnsureBuffer(wgpu::Device device, wgpu::Buffer& buffer, uint64_t& capacity, uint64_t neededBytes,
			wgpu::BufferUsage usage, const char* label)
		{
			if (buffer && capacity >= neededBytes) return true;
			if (neededBytes > WebGPUBackend::GetMaxBufferSize()) {
				static bool s_Logged = false;
				if (!std::exchange(s_Logged, true)) {
					FNK_CORE_ERROR_TAG("Renderer2D", "2D meshes need {} bytes, over the GPU buffer limit", neededBytes);
				}
				return false;
			}
			uint64_t newCapacity = std::max<uint64_t>(capacity, 4096);
			while (newCapacity < neededBytes) newCapacity *= 2;
			newCapacity = std::min<uint64_t>(newCapacity, WebGPUBackend::GetMaxBufferSize());
			wgpu::BufferDescriptor desc{};
			desc.size = (newCapacity + 3) & ~uint64_t(3);
			desc.usage = usage | wgpu::BufferUsage::CopyDst;
			desc.label = label;
			buffer = device.CreateBuffer(&desc);
			capacity = buffer ? desc.size : 0;
			return static_cast<bool>(buffer);
		}

		bool EnsureModule(wgpu::Device device) {
			if (g_Module) return true;
			if (g_ModuleFailed) return false;
			const std::string code = std::string(SceneSurface2D::k_SurfaceWGSL) + k_Mesh2DWGSL;
			wgpu::ShaderSourceWGSL source{};
			source.code = code.c_str();
			wgpu::ShaderModuleDescriptor desc{};
			desc.nextInChain = &source;
			desc.label = "mesh2d-shader";
			g_Module = device.CreateShaderModule(&desc);
			std::string error;
			if (!WebGPUBackend::ShaderModuleCompiled(g_Module, &error)) {
				FNK_CORE_ERROR_TAG("Renderer2D", "2D mesh shader failed to compile: {}", error);
				g_Module = nullptr;
				g_ModuleFailed = true;
				return false;
			}
			return true;
		}
	}

	void BeginCollect() {
		g_Vertices.clear();
		g_Indices.clear();
		g_Draws.clear();
		g_NextDrawIndex = k_MeshDrawIndexBase;
	}

	void Collect(Scene& scene, const AABB& viewportAABB, std::vector<Instance44>& outInstances) {
		auto& registry = scene.GetRegistry();
		const Renderer2DDetail::SurfaceTagReader surfaceTags(scene);
		auto view = registry.view<MeshRenderer2DComponent, Transform2DComponent>(entt::exclude<DisabledTag>);
		for (auto entity : view) {
			// Counted before culling so equal-order meshes keep their order as the camera moves.
			const uint32_t drawIndex = g_NextDrawIndex++;
			if (EditorVisibility::IsHidden(registry, entity)) continue;
			const auto& renderer = view.get<MeshRenderer2DComponent>(entity);
			if (renderer.Mesh == 0 || renderer.Color.a <= 0.0f) continue;
			const Mesh2DData* mesh = Mesh2DLibrary::Get(renderer.Mesh);
			if (!mesh || mesh->Indices.empty()) continue;
			const auto& transform = view.get<Transform2DComponent>(entity);

			const Vec2 corners[4] = {
				transform.TransformPoint(mesh->BoundsMin),
				transform.TransformPoint(Vec2{ mesh->BoundsMax.x, mesh->BoundsMin.y }),
				transform.TransformPoint(mesh->BoundsMax),
				transform.TransformPoint(Vec2{ mesh->BoundsMin.x, mesh->BoundsMax.y }),
			};
			AABB bounds{ corners[0], corners[0] };
			for (const Vec2& c : corners) {
				bounds.Min = glm::min(bounds.Min, c);
				bounds.Max = glm::max(bounds.Max, c);
			}
			if (!std::isfinite(bounds.Min.x) || !std::isfinite(bounds.Min.y)
				|| !std::isfinite(bounds.Max.x) || !std::isfinite(bounds.Max.y)
				|| !AABB::Intersects(viewportAABB, bounds)) {
				continue;
			}

			const uint32_t baseVertex = static_cast<uint32_t>(g_Vertices.size());
			const Color& tint = renderer.Color;
			g_Vertices.reserve(g_Vertices.size() + mesh->Vertices.size());
			for (const Mesh2DVertex& v : mesh->Vertices) {
				const Vec2 world = transform.TransformPoint(v.Position);
				g_Vertices.push_back({ { world.x, world.y }, { v.UV.x, v.UV.y },
					{ v.Color.r * tint.r, v.Color.g * tint.g, v.Color.b * tint.b, v.Color.a * tint.a } });
			}
			DrawRange range;
			range.FirstIndex = static_cast<uint32_t>(g_Indices.size());
			range.IndexCount = static_cast<uint32_t>(mesh->Indices.size());
			g_Indices.reserve(g_Indices.size() + mesh->Indices.size());
			for (uint32_t index : mesh->Indices) g_Indices.push_back(baseVertex + index);
			g_Draws.push_back(range);

			Instance44 marker(0.5f * (bounds.Min + bounds.Max), Vec2{ 0.0f, 0.0f }, 0.0f, Color{ 0.0f, 0.0f, 0.0f, 0.0f },
				ResolveTexture(renderer.Texture), renderer.SortingOrder, renderer.SortingLayer, drawIndex);
			marker.Mesh2DDraw = static_cast<uint32_t>(g_Draws.size());
			marker.SurfaceTag = surfaceTags(entity);
			outInstances.push_back(marker);
		}
	}

	bool HasDraws() {
		return !g_Draws.empty();
	}

	bool Upload(wgpu::Device device, wgpu::Queue queue, bool wireframe) {
		if (g_Draws.empty()) return true;
		g_Wireframe = wireframe;
		if (wireframe) {
			// Three edges per triangle, appended after the triangle list.
			for (DrawRange& draw : g_Draws) {
				draw.FirstWireIndex = static_cast<uint32_t>(g_Indices.size());
				for (uint32_t k = draw.FirstIndex; k + 2 < draw.FirstIndex + draw.IndexCount; k += 3) {
					const uint32_t a = g_Indices[k], b = g_Indices[k + 1], c = g_Indices[k + 2];
					g_Indices.insert(g_Indices.end(), { a, b, b, c, c, a });
				}
				draw.WireIndexCount = static_cast<uint32_t>(g_Indices.size()) - draw.FirstWireIndex;
			}
		}
		const uint64_t vertexBytes = g_Vertices.size() * sizeof(GpuVertex);
		const uint64_t indexBytes = g_Indices.size() * sizeof(uint32_t);
		if (g_UsedSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
		if (!EnsureBuffer(device, g_VertexBuffer, g_VertexCapacity, vertexBytes, wgpu::BufferUsage::Vertex, "mesh2d-vbo")
			|| !EnsureBuffer(device, g_IndexBuffer, g_IndexCapacity, indexBytes, wgpu::BufferUsage::Index, "mesh2d-ibo")) {
			g_Draws.clear();
			return false;
		}
		queue.WriteBuffer(g_VertexBuffer, 0, g_Vertices.data(), vertexBytes);
		queue.WriteBuffer(g_IndexBuffer, 0, g_Indices.data(), indexBytes);
		return true;
	}

	wgpu::RenderPipeline GetPipeline(wgpu::TextureFormat colorFormat, bool hasDepth, bool wireframe, SceneSurface2D::Targets targets) {
		if (wireframe) targets = SceneSurface2D::Targets::None;
		const bool surface = targets != SceneSurface2D::Targets::None;
		const uint32_t key = (static_cast<uint32_t>(colorFormat) << 4) | (hasDepth ? 1u : 0u) | (wireframe ? 2u : 0u) | (static_cast<uint32_t>(targets) << 2);
		if (auto it = g_Pipelines.find(key); it != g_Pipelines.end()) return it->second;
		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::PipelineLayout layout = WebGPUSpriteResources::GetPipelineLayout();
		if (!device || !layout || !EnsureModule(device)) return nullptr;

		wgpu::VertexAttribute attributes[3] = {};
		attributes[0].format = wgpu::VertexFormat::Float32x2;
		attributes[0].offset = offsetof(GpuVertex, Position);
		attributes[0].shaderLocation = 0;
		attributes[1].format = wgpu::VertexFormat::Float32x2;
		attributes[1].offset = offsetof(GpuVertex, UV);
		attributes[1].shaderLocation = 1;
		attributes[2].format = wgpu::VertexFormat::Float32x4;
		attributes[2].offset = offsetof(GpuVertex, Color);
		attributes[2].shaderLocation = 2;
		wgpu::VertexBufferLayout buffers[2] = {};
		buffers[0].arrayStride = sizeof(GpuVertex);
		buffers[0].stepMode = wgpu::VertexStepMode::Vertex;
		buffers[0].attributeCount = 3;
		buffers[0].attributes = attributes;
		wgpu::VertexAttribute markerAttribute{};
		markerAttribute.format = wgpu::VertexFormat::Float32x4;
		markerAttribute.offset = offsetof(WebGPUSpriteResources::SpriteInstance, Rot);
		markerAttribute.shaderLocation = 3;
		buffers[1].arrayStride = sizeof(WebGPUSpriteResources::SpriteInstance);
		buffers[1].stepMode = wgpu::VertexStepMode::Instance;
		buffers[1].attributeCount = 1;
		buffers[1].attributes = &markerAttribute;

		// Same blending and depth state as the sprite pipeline, so meshes layer exactly like sprites.
		wgpu::BlendState blend{};
		blend.color.srcFactor = wgpu::BlendFactor::SrcAlpha;
		blend.color.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
		blend.color.operation = wgpu::BlendOperation::Add;
		blend.alpha.srcFactor = wgpu::BlendFactor::One;
		blend.alpha.dstFactor = wgpu::BlendFactor::OneMinusSrcAlpha;
		blend.alpha.operation = wgpu::BlendOperation::Add;
		wgpu::ColorTargetState colorTarget{};
		colorTarget.format = colorFormat;
		colorTarget.blend = wireframe ? nullptr : &blend;
		colorTarget.writeMask = wgpu::ColorWriteMask::All;

		wgpu::FragmentState fragment{};
		fragment.module = g_Module;
		fragment.entryPoint = wireframe ? "fs_wire_main" : "fs_main";
		fragment.targetCount = 1;
		fragment.targets = &colorTarget;
		wgpu::ColorTargetState surfaceTargets[SceneSurface2D::k_MaxColorTargets];
		if (surface) {
			WebGPUSpriteResources::MakeSurfaceTargets(&blend, surfaceTargets);
			surfaceTargets[0].format = colorFormat;
			fragment.entryPoint = "fs_surface";
			fragment.targetCount = SceneSurface2D::ColorTargetCount(targets);
			fragment.targets = surfaceTargets;
		}

		wgpu::DepthStencilState depth{};
		depth.format = wgpu::TextureFormat::Depth24PlusStencil8;
		depth.depthWriteEnabled = false;
		depth.depthCompare = wgpu::CompareFunction::Always;

		wgpu::RenderPipelineDescriptor desc{};
		desc.label = wireframe ? "mesh2d-wire-pipeline" : "mesh2d-pipeline";
		desc.layout = layout;
		desc.vertex.module = g_Module;
		desc.vertex.entryPoint = surface ? "vs_surface" : "vs_main";
		desc.vertex.bufferCount = surface ? 2 : 1;
		desc.vertex.buffers = buffers;
		desc.fragment = &fragment;
		desc.primitive.topology = wireframe ? wgpu::PrimitiveTopology::LineList : wgpu::PrimitiveTopology::TriangleList;
		desc.primitive.frontFace = wgpu::FrontFace::CCW;
		desc.primitive.cullMode = wgpu::CullMode::None;
		desc.depthStencil = hasDepth ? &depth : nullptr;
		desc.multisample.count = 1;
		desc.multisample.mask = 0xFFFFFFFF;

		wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&desc);
		if (!pipeline) {
			FNK_CORE_ERROR_TAG("Renderer2D", "Failed to create the 2D mesh pipeline for color format {}", static_cast<int>(colorFormat));
			return nullptr;
		}
		g_Pipelines.emplace(key, pipeline);
		return pipeline;
	}

	void Draw(wgpu::RenderPassEncoder& pass, uint32_t drawIndex, uint32_t markerInstance) {
		if (drawIndex >= g_Draws.size() || !g_VertexBuffer || !g_IndexBuffer) return;
		const DrawRange& draw = g_Draws[drawIndex];
		const uint32_t first = g_Wireframe ? draw.FirstWireIndex : draw.FirstIndex;
		const uint32_t count = g_Wireframe ? draw.WireIndexCount : draw.IndexCount;
		if (count == 0) return;
		pass.SetVertexBuffer(0, g_VertexBuffer);
		pass.SetIndexBuffer(g_IndexBuffer, wgpu::IndexFormat::Uint32);
		pass.DrawIndexed(count, 1, first, 0, markerInstance);
		g_UsedSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
	}

	void Shutdown() {
		BeginCollect();
		g_Pipelines.clear();
		g_Module = nullptr;
		g_ModuleFailed = false;
		g_VertexBuffer = nullptr;
		g_VertexCapacity = 0;
		g_IndexBuffer = nullptr;
		g_IndexCapacity = 0;
		g_UsedSubmitSerial = UINT64_MAX;
		g_Textures.clear();
	}

}
