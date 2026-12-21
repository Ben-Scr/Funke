#include "pch.hpp"
#include "Gui/GlassPass.hpp"

#include "Core/Log.hpp"
#include "Profiling/GpuTimer.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <numeric>
#include <vector>

namespace Funke::GlassPass {
	namespace {
		constexpr int k_MaxShapes = 8;
		// Uniform slots, three per cluster: horizontal blur, vertical blur, glass. Clusters drawn before the next submit
		// each keep their own slots, since queue writes land before the whole submit runs.
		constexpr uint64_t k_Slot = 1024;
		constexpr uint32_t k_Clusters = 32;

		constexpr const char* k_Shader = R"(
struct BlurParams { step: vec4f, info: vec4f };
struct Shape { geom: vec4f, look: vec4f, tint: vec4f, mask: vec4f, corners: vec4f, clip: vec4f };
struct Glass { frame: vec4f, area: vec4f, mode: vec4f, rows: array<vec4f, 4>, offset: vec4f, shapes: array<Shape, 8> };
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
@group(0) @binding(2) var<uniform> blur: BlurParams;
@group(0) @binding(3) var<uniform> glass: Glass;
@group(0) @binding(4) var mask0: texture_2d<f32>;
@group(0) @binding(5) var mask1: texture_2d<f32>;
@group(0) @binding(6) var mask2: texture_2d<f32>;
@group(0) @binding(7) var mask3: texture_2d<f32>;

struct FullOut { @builtin(position) pos: vec4f, @location(0) uv: vec2f };
@vertex fn vs_full(@builtin(vertex_index) i: u32) -> FullOut {
	let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
	var o: FullOut;
	o.pos = vec4f(p * 2.0 - 1.0, 0.0, 1.0);
	o.uv = vec2f(p.x, 1.0 - p.y);
	return o;
}
// 33 Gaussian taps along step.xy (uv per tap), sigma in taps.
@fragment fn fs_blur(in: FullOut) -> @location(0) vec4f {
	let sigma = max(blur.info.x, 0.001);
	var sum = vec4f(0.0);
	var total = 0.0;
	for (var i = -16; i <= 16; i++) {
		let x = f32(i);
		let w = exp(-x * x / (2.0 * sigma * sigma));
		sum += textureSampleLevel(src, smp, in.uv + blur.step.xy * x, 0.0) * w;
		total += w;
	}
	return sum / total;
}

struct GlassOut { @builtin(position) pos: vec4f };
@vertex fn vs_glass(@builtin(vertex_index) i: u32) -> GlassOut {
	var corners = array<vec2f, 6>(vec2f(0.0, 0.0), vec2f(1.0, 0.0), vec2f(0.0, 1.0), vec2f(0.0, 1.0), vec2f(1.0, 0.0), vec2f(1.0, 1.0));
	let px = mix(glass.area.xy, glass.area.zw, corners[i]);
	var o: GlassOut;
	o.pos = vec4f(px.x / glass.frame.x * 2.0 - 1.0, 1.0 - px.y / glass.frame.y * 2.0, 0.0, 1.0);
	return o;
}
fn box_field(p: vec2f, half: vec2f, r: f32) -> f32 {
	let q = abs(p) - half + vec2f(r);
	return length(max(q, vec2f(0.0))) + min(max(q.x, q.y), 0.0) - r;
}
// Corners of their own, clockwise from the top left (y down): the quadrant picks the radius.
fn corner_radius(p: vec2f, c: vec4f) -> f32 {
	return select(select(c.w, c.z, p.x > 0.0), select(c.x, c.y, p.x > 0.0), p.y < 0.0);
}
fn sample_mask(slot: f32, uv: vec2f) -> f32 {
	if (slot < 0.5) { return textureSampleLevel(mask0, smp, uv, 0.0).r; }
	if (slot < 1.5) { return textureSampleLevel(mask1, smp, uv, 0.0).r; }
	if (slot < 2.5) { return textureSampleLevel(mask2, smp, uv, 0.0).r; }
	return textureSampleLevel(mask3, smp, uv, 0.0).r;
}
// The shape cut to its own clip rectangle.
fn shape_field(i: i32, p: vec2f) -> f32 {
	let s = glass.shapes[i];
	let clip = box_field(p - (s.clip.xy + s.clip.zw) * 0.5, max((s.clip.zw - s.clip.xy) * 0.5, vec2f(0.0)), 0.0);
	return max(own_field(i, p), clip);
}
fn own_field(i: i32, p: vec2f) -> f32 {
	let s = glass.shapes[i];
	let d = p - s.geom.xy;
	let c = cos(s.look.y);
	let n = sin(s.look.y);
	let local = vec2f(c * d.x + n * d.y, -n * d.x + c * d.y);
	if (s.mask.x > 0.5) {
		// A distance field over the quad; outside the quad, at least the distance to the quad.
		let uv = local / max(s.geom.zw, vec2f(1.0)) * 0.5 + 0.5;
		let inside = (0.5 - sample_mask(s.mask.z, clamp(uv, vec2f(0.0), vec2f(1.0)))) * 2.0 * s.mask.y;
		return max(inside, box_field(local, s.geom.zw, 0.0));
	}
	let r = select(s.look.x, corner_radius(local, s.corners), s.corners.x >= 0.0);
	return box_field(local, s.geom.zw, min(r, min(s.geom.z, s.geom.w)));
}
// Polynomial smooth minimum: shapes closer than k bridge into one surface.
fn smooth_min(a: f32, b: f32, k: f32) -> f32 {
	let h = max(k - abs(a - b), 0.0) / k;
	return min(a, b) - h * h * k * 0.25;
}
fn field(p: vec2f) -> f32 {
	var d = shape_field(0, p);
	let count = i32(glass.frame.z);
	for (var i = 1; i < count; i++) { d = smooth_min(d, shape_field(i, p), glass.frame.w); }
	return d;
}
// A running border light: a bright head with a fading tail and glow, at an even speed around the outline.
fn sweep(p: vec2f) -> vec4f {
	let s = glass.shapes[0];
	let d = shape_field(0, p);
	let w = glass.rows[0].x;
	let band = clamp(0.5 - (abs(d + w * 0.5) - w * 0.5), 0.0, 1.0);
	let off = p - s.geom.xy;
	let c = cos(s.look.y);
	let n = sin(s.look.y);
	let q = vec2f(c * off.x + n * off.y, -n * off.x + c * off.y);
	let h = s.geom.zw;
	// Distance along the outline, clockwise from the top left corner.
	var t: f32;
	if (abs(q.x) - h.x > abs(q.y) - h.y) {
		t = select(4.0 * h.x + 3.0 * h.y - q.y, 2.0 * h.x + h.y + q.y, q.x > 0.0);
	} else {
		t = select(3.0 * h.x + 2.0 * h.y - q.x, h.x + q.x, q.y < 0.0);
	}
	let behind = fract(glass.mode.w - t / max(4.0 * (h.x + h.y), 1.0));
	// A long fading tail behind the head, and a short soft lead-in ahead of it.
	let head = max(pow(max(0.0, 1.0 - behind / 0.3), 2.2), smoothstep(0.975, 1.0, behind));
	let tail = glass.offset;
	let lit = s.tint;
	let ring = band * mix(tail.a, lit.a, head);
	let glow = exp(-abs(d + w * 0.5) / max(w * 3.0, 1.0)) * head * lit.a * 0.6;
	let alpha = max(ring, glow) * s.look.w;
	if (alpha <= 0.002) { discard; }
	let color = mix(lit.rgb, mix(tail.rgb, lit.rgb, head), clamp(ring / max(max(ring, glow), 1e-4), 0.0, 1.0));
	return vec4f(color, alpha);
}
@fragment fn fs_glass(in: GlassOut) -> @location(0) vec4f {
	let p = in.pos.xy;
	if (glass.mode.z > 0.5) { return sweep(p); }
	let d = field(p);
	let cover = clamp(0.5 - d, 0.0, 1.0);
	if (cover <= 0.0) { discard; }
	if (glass.mode.y > 0.5) {
		// A filter: what is drawn here, through the color matrix, within the shape.
		let c = textureSampleLevel(src, smp, p / glass.frame.xy, 0.0);
		let o = vec4f(dot(glass.rows[0], c), dot(glass.rows[1], c), dot(glass.rows[2], c), dot(glass.rows[3], c)) + glass.offset;
		return vec4f(clamp(o.rgb, vec3f(0.0), vec3f(1.0)), cover * glass.shapes[0].look.w);
	}
	// Distance-field shapes take their slope over a wider step, which evens out the field's small steps.
	let e = select(1.0, 2.0, glass.shapes[0].mask.x > 0.5);
	let grad = vec2f(field(p + vec2f(e, 0.0)) - field(p - vec2f(e, 0.0)), field(p + vec2f(0.0, e)) - field(p - vec2f(0.0, e)));
	let n = select(vec2f(0.0), normalize(grad), length(grad) > 1e-5);
	// Each shape's look counts by how near its own surface is, so melted shapes blend their tints.
	var tint = vec4f(0.0);
	var bendBy = 0.0;
	var opacity = 0.0;
	var weight = 0.0;
	let count = i32(glass.frame.z);
	for (var i = 0; i < count; i++) {
		let w = exp(-max(shape_field(i, p) - d, 0.0) / max(glass.frame.w * 0.5, 1.0));
		tint += glass.shapes[i].tint * w;
		bendBy += glass.shapes[i].look.z * w;
		opacity += glass.shapes[i].look.w * w;
		weight += w;
	}
	tint /= weight;
	bendBy /= weight;
	opacity /= weight;
	let depth = -d;
	// The lens: within twice the refraction of the edge, what is behind is pulled outwards, most at the rim.
	let edge = clamp(1.0 - depth / max(bendBy * 2.0, 1.0), 0.0, 1.0);
	let bend = bendBy * edge * edge;
	var color: vec3f;
	var alpha = cover * opacity;
	if (glass.mode.x > 0.5) {
		let uv = p / glass.frame.xy;
		let shift = -n * bend / glass.frame.xy;
		// Slight dispersion: blue bends a little more than red.
		color = vec3f(textureSampleLevel(src, smp, uv + shift, 0.0).r,
			textureSampleLevel(src, smp, uv + shift * 1.06, 0.0).g,
			textureSampleLevel(src, smp, uv + shift * 1.12, 0.0).b);
		let luma = dot(color, vec3f(0.299, 0.587, 0.114));
		color = mix(vec3f(luma), color, 1.2);
		color = mix(color, tint.rgb, tint.a);
	} else {
		color = mix(vec3f(1.0), tint.rgb, tint.a);
		alpha *= max(tint.a, 0.55);
	}
	// Light: a bright rim facing up-left, a dimmer one facing down-right, and a soft sheen along the bend.
	let rim = 1.0 - smoothstep(0.0, 2.0, depth);
	let key = max(dot(n, vec2f(-0.54, -0.84)), 0.0);
	let fill = max(dot(n, vec2f(0.54, 0.84)), 0.0);
	color += rim * (key * 0.6 + fill * 0.28) + edge * edge * edge * 0.07 * (0.4 + key);
	return vec4f(clamp(color, vec3f(0.0), vec3f(1.0)), alpha);
}
)";

		struct BlurUniform { float Step[4]; float Info[4]; };
		struct ShapeUniform { float Geom[4]; float Look[4]; float Tint[4]; float Mask[4]; float Corners[4]; float Clip[4]; };
		struct GlassUniform { float Target[4]; float Area[4]; float Mode[4]; float Rows[16]; float Offset[4]; ShapeUniform Shapes[k_MaxShapes]; };
		constexpr int k_MaxMasks = 4;
		static_assert(sizeof(GlassUniform) <= k_Slot);

		struct State {
			bool Failed = false;
			wgpu::ShaderModule Shader;
			wgpu::BindGroupLayout Layout;
			wgpu::PipelineLayout PipelineLayout;
			std::map<std::pair<int, uint32_t>, wgpu::RenderPipeline> Glass;
			std::map<int, wgpu::RenderPipeline> Blur;
			wgpu::Sampler Linear;
			wgpu::Buffer Uniforms;
			wgpu::Texture Copy, HalfA, HalfB, Blank;
			wgpu::TextureView CopyView, HalfAView, HalfBView, BlankView;
			uint32_t Width = 0, Height = 0;
			wgpu::TextureFormat Format = wgpu::TextureFormat::Undefined;
			uint32_t Cursor = 0;
			uint64_t Serial = ~0ull;
			std::map<uint64_t, wgpu::BindGroup> Groups;
			// The other target size of the frame (a camera texture with screen UI next to the screen), so alternating
			// sizes do not reallocate the copies every pass.
			struct Spare {
				wgpu::Texture Copy, HalfA, HalfB;
				wgpu::TextureView CopyView, HalfAView, HalfBView;
				uint32_t Width = 0, Height = 0;
				wgpu::TextureFormat Format = wgpu::TextureFormat::Undefined;
				std::map<uint64_t, wgpu::BindGroup> Groups;
			} Other;
		};
		std::unique_ptr<State> s_State;

		void SwapSized(State& s) {
			auto& o = s.Other;
			std::swap(s.Copy, o.Copy); std::swap(s.HalfA, o.HalfA); std::swap(s.HalfB, o.HalfB);
			std::swap(s.CopyView, o.CopyView); std::swap(s.HalfAView, o.HalfAView); std::swap(s.HalfBView, o.HalfBView);
			std::swap(s.Width, o.Width); std::swap(s.Height, o.Height); std::swap(s.Format, o.Format);
			std::swap(s.Groups, o.Groups);
		}

		bool Ensure(const wgpu::Device& device) {
			if (!s_State) s_State = std::make_unique<State>();
			auto& s = *s_State;
			if (s.Failed) return false;
			if (s.Shader) return true;
			wgpu::ShaderSourceWGSL source{};
			source.code = k_Shader;
			wgpu::ShaderModuleDescriptor shaderDesc{};
			shaderDesc.nextInChain = &source;
			shaderDesc.label = "ui-glass";
			s.Shader = device.CreateShaderModule(&shaderDesc);
			std::string error;
			if (!WebGPUBackend::ShaderModuleCompiled(s.Shader, &error)) {
				FNK_CORE_ERROR_TAG("GlassPass", "Shader failed: {}", error);
				s.Failed = true;
				return false;
			}
			wgpu::BindGroupLayoutEntry entries[4 + k_MaxMasks]{};
			for (int m = 0; m < k_MaxMasks; ++m) {
				entries[4 + m].binding = 4 + m;
				entries[4 + m].visibility = wgpu::ShaderStage::Fragment;
				entries[4 + m].texture.sampleType = wgpu::TextureSampleType::Float;
				entries[4 + m].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			}
			entries[0].binding = 0;
			entries[0].visibility = wgpu::ShaderStage::Fragment;
			entries[0].texture.sampleType = wgpu::TextureSampleType::Float;
			entries[0].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[1].binding = 1;
			entries[1].visibility = wgpu::ShaderStage::Fragment;
			entries[1].sampler.type = wgpu::SamplerBindingType::Filtering;
			for (int i = 2; i < 4; ++i) {
				entries[i].binding = i;
				entries[i].visibility = wgpu::ShaderStage::Vertex | wgpu::ShaderStage::Fragment;
				entries[i].buffer.type = wgpu::BufferBindingType::Uniform;
			}
			wgpu::BindGroupLayoutDescriptor layoutDesc{};
			layoutDesc.entryCount = 4 + k_MaxMasks;
			layoutDesc.entries = entries;
			s.Layout = device.CreateBindGroupLayout(&layoutDesc);
			wgpu::PipelineLayoutDescriptor pipelineLayoutDesc{};
			pipelineLayoutDesc.bindGroupLayoutCount = 1;
			pipelineLayoutDesc.bindGroupLayouts = &s.Layout;
			s.PipelineLayout = device.CreatePipelineLayout(&pipelineLayoutDesc);
			wgpu::SamplerDescriptor samplerDesc{};
			samplerDesc.magFilter = wgpu::FilterMode::Linear;
			samplerDesc.minFilter = wgpu::FilterMode::Linear;
			samplerDesc.addressModeU = samplerDesc.addressModeV = wgpu::AddressMode::ClampToEdge;
			s.Linear = device.CreateSampler(&samplerDesc);
			wgpu::BufferDescriptor bufferDesc{};
			bufferDesc.size = k_Slot * 3 * k_Clusters;
			bufferDesc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
			s.Uniforms = device.CreateBuffer(&bufferDesc);
			wgpu::TextureDescriptor blankDesc{};
			blankDesc.size = { 1, 1, 1 };
			blankDesc.format = wgpu::TextureFormat::RGBA8Unorm;
			blankDesc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
			s.Blank = device.CreateTexture(&blankDesc);
			s.BlankView = s.Blank.CreateView();
			return s.Layout && s.PipelineLayout && s.Uniforms && s.BlankView;
		}

		wgpu::RenderPipeline Pipeline(const wgpu::Device& device, bool glass, wgpu::TextureFormat format, uint32_t samples) {
			auto& s = *s_State;
			auto& slot = glass ? s.Glass[{ int(format), samples }] : s.Blur[int(format)];
			if (slot) return slot;
			wgpu::BlendState blend{};
			blend.color = { wgpu::BlendOperation::Add, wgpu::BlendFactor::SrcAlpha, wgpu::BlendFactor::OneMinusSrcAlpha };
			blend.alpha = { wgpu::BlendOperation::Add, wgpu::BlendFactor::One, wgpu::BlendFactor::OneMinusSrcAlpha };
			wgpu::ColorTargetState color{};
			color.format = format;
			color.blend = glass ? &blend : nullptr;
			color.writeMask = wgpu::ColorWriteMask::All;
			wgpu::FragmentState fragment{};
			fragment.module = s.Shader;
			fragment.entryPoint = glass ? "fs_glass" : "fs_blur";
			fragment.targetCount = 1;
			fragment.targets = &color;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = glass ? "ui-glass" : "ui-glass-blur";
			desc.layout = s.PipelineLayout;
			desc.vertex.module = s.Shader;
			desc.vertex.entryPoint = glass ? "vs_glass" : "vs_full";
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.multisample.count = samples;
			slot = device.CreateRenderPipeline(&desc);
			return slot;
		}

		bool EnsureTextures(const wgpu::Device& device, uint32_t width, uint32_t height, wgpu::TextureFormat format) {
			auto& s = *s_State;
			if (s.Copy && s.Width == width && s.Height == height && s.Format == format) return true;
			SwapSized(s);
			if (s.Copy && s.Width == width && s.Height == height && s.Format == format) return true;
			wgpu::TextureDescriptor desc{};
			desc.size = { width, height, 1 };
			desc.format = format;
			// Render attachment too: multisampled targets resolve into it.
			desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst | wgpu::TextureUsage::RenderAttachment;
			desc.label = "ui-glass-copy";
			s.Copy = device.CreateTexture(&desc);
			desc.size = { std::max(1u, width / 2), std::max(1u, height / 2), 1 };
			desc.usage = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::RenderAttachment;
			desc.label = "ui-glass-blur";
			s.HalfA = device.CreateTexture(&desc);
			s.HalfB = device.CreateTexture(&desc);
			if (!s.Copy || !s.HalfA || !s.HalfB) { s.Copy = {}; return false; }
			s.Groups.clear();
			s.CopyView = s.Copy.CreateView();
			s.HalfAView = s.HalfA.CreateView();
			s.HalfBView = s.HalfB.CreateView();
			s.Width = width;
			s.Height = height;
			s.Format = format;
			return true;
		}

		enum class Source : uint64_t { Copy, HalfA, HalfB, Blank };
		using Masks = std::array<wgpu::TextureView, k_MaxMasks>;
		wgpu::BindGroup Group(const wgpu::Device& device, Source from, uint64_t blurSlot, uint64_t glassSlot, const Masks& masks = {}) {
			auto& s = *s_State;
			wgpu::BindGroup fresh;
			// Groups with masks of their own are made per draw; the rest are kept.
			const bool masked = std::any_of(masks.begin(), masks.end(), [](const auto& m) { return bool(m); });
			auto& cached = masked ? fresh : s.Groups[uint64_t(from) << 32 | blurSlot << 16 | glassSlot];
			if (cached) return cached;
			const wgpu::TextureView& view = from == Source::Copy ? s.CopyView : from == Source::HalfA ? s.HalfAView
				: from == Source::HalfB ? s.HalfBView : s.BlankView;
			wgpu::BindGroupEntry entries[4 + k_MaxMasks]{};
			for (int m = 0; m < k_MaxMasks; ++m) {
				entries[4 + m].binding = 4 + m;
				entries[4 + m].textureView = masks[m] ? masks[m] : s.BlankView;
			}
			entries[0].binding = 0;
			entries[0].textureView = view;
			entries[1].binding = 1;
			entries[1].sampler = s.Linear;
			entries[2].binding = 2;
			entries[2].buffer = s.Uniforms;
			entries[2].offset = blurSlot * k_Slot;
			entries[2].size = sizeof(BlurUniform);
			entries[3].binding = 3;
			entries[3].buffer = s.Uniforms;
			entries[3].offset = glassSlot * k_Slot;
			entries[3].size = sizeof(GlassUniform);
			wgpu::BindGroupDescriptor desc{};
			desc.layout = s.Layout;
			desc.entryCount = 4 + k_MaxMasks;
			desc.entries = entries;
			cached = device.CreateBindGroup(&desc);
			return cached;
		}

		struct Box { float X0, Y0, X1, Y1; };
		Box Extent(const Shape& shape, float grow = 0) {
			const float c = std::abs(std::cos(shape.Rotation)), n = std::abs(std::sin(shape.Rotation));
			const float hx = c * shape.Half.x + n * shape.Half.y + grow, hy = n * shape.Half.x + c * shape.Half.y + grow;
			return { shape.Center.x - hx, shape.Center.y - hy, shape.Center.x + hx, shape.Center.y + hy };
		}

		Box Bounds(std::span<const Shape> shapes, float grow) {
			Box area{ 1e30f, 1e30f, -1e30f, -1e30f };
			for (const auto& shape : shapes) {
				const Box e = Extent(shape, grow);
				area = { std::min(area.X0, e.X0), std::min(area.Y0, e.Y0), std::max(area.X1, e.X1), std::max(area.Y1, e.Y1) };
			}
			return area;
		}
		float MaxBlur(std::span<const Shape> shapes) { float m = 0; for (const auto& s : shapes) m = std::max(m, s.Blur); return m; }
		float MaxReach(std::span<const Shape> shapes) { float m = 0; for (const auto& s : shapes) m = std::max(m, s.Refraction); return m; }
		// Margin of the backdrop a glass shape can see past its box: the lens reach and the blur's spread.
		float Margin(float reach, float blurPx) { return reach * 1.2f + blurPx * 3 + 4; }

		uint64_t TakeSlots() {
			auto& s = *s_State;
			if (s.Serial != WebGPUBackend::GetFrameSubmitSerial()) { s.Serial = WebGPUBackend::GetFrameSubmitSerial(); s.Cursor = 0; }
			if (s.Cursor == k_Clusters) {
				WebGPUBackend::FlushCommands();
				s.Serial = WebGPUBackend::GetFrameSubmitSerial();
				s.Cursor = 0;
			}
			return uint64_t(s.Cursor++) * 3;
		}

		// Copies (or, on a multisampled target, resolves) what is drawn so far under `area` and blurs it; returns
		// which texture the glass reads.
		Source Prepare(const WebGPUBackend::CurrentTargetInfo& target, Box area, float blurPx, float reach, uint64_t base) {
			const auto device = WebGPUBackend::GetDevice();
			auto& s = *s_State;
			const bool multisampled = target.SampleCount > 1;
			if (!(multisampled || target.CopySource) || !EnsureTextures(device, target.Width, target.Height, target.ColorFormat)) return Source::Blank;
			auto encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return Source::Blank;
			const float width = float(target.Width), height = float(target.Height), margin = Margin(reach, blurPx);
			const uint32_t x0 = uint32_t(std::clamp(std::floor(area.X0 - margin), 0.f, width));
			const uint32_t y0 = uint32_t(std::clamp(std::floor(area.Y0 - margin), 0.f, height));
			const uint32_t x1 = uint32_t(std::clamp(std::ceil(area.X1 + margin), 0.f, width));
			const uint32_t y1 = uint32_t(std::clamp(std::ceil(area.Y1 + margin), 0.f, height));
			if (x1 <= x0 || y1 <= y0) return Source::Blank;
			if (multisampled) {
				// Multisampled targets cannot be copied; an empty pass resolves them into the copy instead.
				wgpu::RenderPassColorAttachment color{};
				color.view = target.ColorView;
				color.resolveTarget = s.CopyView;
				color.loadOp = wgpu::LoadOp::Load;
				color.storeOp = wgpu::StoreOp::Store;
				color.depthSlice = wgpu::kDepthSliceUndefined;
				wgpu::RenderPassDescriptor desc{};
				desc.label = "ui-glass-resolve";
				desc.colorAttachmentCount = 1;
				desc.colorAttachments = &color;
				encoder.BeginRenderPass(&desc).End();
			} else {
				wgpu::TexelCopyTextureInfo from{};
				from.texture = target.CopySource;
				from.origin = { x0, y0, 0 };
				wgpu::TexelCopyTextureInfo to{};
				to.texture = s.Copy;
				to.origin = { x0, y0, 0 };
				const wgpu::Extent3D extent{ x1 - x0, y1 - y0, 1 };
				encoder.CopyTextureToTexture(&from, &to, &extent);
			}
			if (blurPx <= .5f) return Source::Copy;
			// Horizontal at half resolution from the copy, then vertical; sigma is half the blur radius.
			auto queue = WebGPUBackend::GetQueue();
			const float sigma = blurPx * .5f;
			const float spacing = std::max(1.f, sigma * 2.5f / 16);
			BlurUniform h{}, v{};
			h.Step[0] = spacing / width;
			h.Info[0] = sigma / spacing;
			v.Step[1] = spacing / height;
			v.Info[0] = sigma / spacing;
			queue.WriteBuffer(s.Uniforms, base * k_Slot, &h, sizeof(h));
			queue.WriteBuffer(s.Uniforms, (base + 1) * k_Slot, &v, sizeof(v));
			const uint32_t hw = std::max(1u, target.Width / 2), hh = std::max(1u, target.Height / 2);
			const uint32_t sx0 = std::min(x0 / 2, hw), sy0 = std::min(y0 / 2, hh);
			const uint32_t sx1 = std::min((x1 + 1) / 2, hw), sy1 = std::min((y1 + 1) / 2, hh);
			auto pass = [&](const wgpu::TextureView& output, Source input, uint64_t slot, const char* label) {
				wgpu::RenderPassColorAttachment color{};
				color.view = output;
				color.loadOp = wgpu::LoadOp::Load;
				color.storeOp = wgpu::StoreOp::Store;
				color.depthSlice = wgpu::kDepthSliceUndefined;
				wgpu::RenderPassDescriptor desc{};
				desc.label = label;
				desc.colorAttachmentCount = 1;
				desc.colorAttachments = &color;
				GpuPassTrace trace(encoder, desc);
				auto rp = encoder.BeginRenderPass(&desc);
				rp.SetPipeline(Pipeline(device, false, target.ColorFormat, 1));
				rp.SetBindGroup(0, Group(device, input, slot, base + 2));
				if (sx1 > sx0 && sy1 > sy0) rp.SetScissorRect(sx0, sy0, sx1 - sx0, sy1 - sy0);
				rp.Draw(3);
				rp.End();
				trace.Resolve();
			};
			pass(s.HalfAView, Source::Copy, base, "ui-glass-blur-x");
			pass(s.HalfBView, Source::HalfA, base + 1, "ui-glass-blur-y");
			return Source::HalfB;
		}

		void DrawShapes(const WebGPUBackend::CurrentTargetInfo& target, std::span<const Shape> shapes, const Scissor& scissor,
			float smoothing, Source from, uint64_t base) {
			const auto device = WebGPUBackend::GetDevice();
			auto& s = *s_State;
			// A sweep glows past its outline.
			Box area = Bounds(shapes, shapes[0].Sweep ? shapes[0].SweepWidth * 9 + 4 : 2.f);
			area = { std::max(area.X0, float(scissor.X)), std::max(area.Y0, float(scissor.Y)),
				std::min(area.X1, float(scissor.X + scissor.Width)), std::min(area.Y1, float(scissor.Y + scissor.Height)) };
			if (area.X1 <= area.X0 || area.Y1 <= area.Y0) return;
			auto encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return;
			GlassUniform glass{};
			glass.Target[0] = float(target.Width);
			glass.Target[1] = float(target.Height);
			glass.Target[2] = float(shapes.size());
			glass.Target[3] = std::max(smoothing, 1.f);
			glass.Area[0] = std::floor(area.X0); glass.Area[1] = std::floor(area.Y0);
			glass.Area[2] = std::ceil(area.X1); glass.Area[3] = std::ceil(area.Y1);
			glass.Mode[0] = from == Source::Blank ? 0.f : 1.f;
			// A filter cluster holds one shape; its matrix changes what is drawn there.
			glass.Mode[1] = shapes[0].Filter ? 1.f : 0.f;
			glass.Mode[2] = shapes[0].Sweep ? 1.f : 0.f;
			glass.Mode[3] = shapes[0].SweepPhase;
			for (int r = 0; r < 4; ++r) {
				for (int c = 0; c < 4; ++c) glass.Rows[r * 4 + c] = shapes[0].Matrix[r * 5 + c];
				glass.Offset[r] = shapes[0].Matrix[r * 5 + 4];
			}
			if (shapes[0].Sweep) {
				// The sweep's width and its tail color ride in the matrix slots it does not use.
				glass.Rows[0] = shapes[0].SweepWidth;
				std::memcpy(glass.Offset, &shapes[0].SweepTail, sizeof(glass.Offset));
			}
			// Up to four distance-field masks, one slot per distinct texture.
			Masks masks{};
			auto slotOf = [&](const wgpu::TextureView& view) {
				for (int m = 0; m < k_MaxMasks; ++m) if (masks[m].Get() == view.Get()) return m;
				for (int m = 0; m < k_MaxMasks; ++m) if (!masks[m]) { masks[m] = view; return m; }
				return 0;
			};
			for (size_t i = 0; i < shapes.size(); ++i) {
				const auto& shape = shapes[i];
				auto& u = glass.Shapes[i];
				u.Geom[0] = shape.Center.x; u.Geom[1] = shape.Center.y; u.Geom[2] = shape.Half.x; u.Geom[3] = shape.Half.y;
				u.Look[0] = shape.Corner; u.Look[1] = shape.Rotation; u.Look[2] = shape.Refraction; u.Look[3] = shape.Opacity;
				std::memcpy(u.Tint, &shape.Tint, sizeof(u.Tint));
				for (int k = 0; k < 4; ++k) u.Clip[k] = shape.Clip[k];
				u.Mask[0] = shape.Mask ? 1.f : 0.f;
				u.Mask[1] = shape.MaskRange;
				u.Mask[2] = shape.Mask ? float(slotOf(shape.Mask)) : 0.f;
				std::memcpy(u.Corners, &shape.Corners, sizeof(u.Corners));
			}
			WebGPUBackend::GetQueue().WriteBuffer(s.Uniforms, (base + 2) * k_Slot, &glass, sizeof(glass));
			wgpu::RenderPassColorAttachment color{};
			color.view = target.ColorView;
			color.loadOp = wgpu::LoadOp::Load;
			color.storeOp = wgpu::StoreOp::Store;
			color.depthSlice = wgpu::kDepthSliceUndefined;
			wgpu::RenderPassDescriptor desc{};
			desc.label = "ui-glass";
			desc.colorAttachmentCount = 1;
			desc.colorAttachments = &color;
			GpuPassTrace trace(encoder, desc);
			auto rp = encoder.BeginRenderPass(&desc);
			rp.SetPipeline(Pipeline(device, true, target.ColorFormat, std::max(1u, target.SampleCount)));
			rp.SetBindGroup(0, Group(device, from, base, base + 2, masks));
			const uint32_t ax = uint32_t(glass.Area[0]), ay = uint32_t(glass.Area[1]);
			rp.SetScissorRect(ax, ay, std::min(uint32_t(glass.Area[2]), target.Width) - ax, std::min(uint32_t(glass.Area[3]), target.Height) - ay);
			rp.Draw(6);
			rp.End();
			trace.Resolve();
			if (target.IsSwapChain) WebGPUBackend::MarkSwapChainRendered();
		}
	}

	void Draw(const WebGPUBackend::CurrentTargetInfo& target, std::span<const Shape> shapes, const Scissor& scissor) {
		if (shapes.empty() || !target.Valid || !target.Width || !target.Height) return;
		const auto device = WebGPUBackend::GetDevice();
		if (!device || !Ensure(device)) return;
		// Shapes within the smoothing distance of each other melt; each cluster is drawn as one surface.
		std::vector<int> parent(shapes.size());
		std::iota(parent.begin(), parent.end(), 0);
		auto root = [&](int i) { while (parent[i] != i) i = parent[i] = parent[parent[i]]; return i; };
		float smoothing = 0;
		for (const auto& shape : shapes) smoothing = std::max(smoothing, std::max(12.f, shape.Refraction * 1.5f));
		// Filters never merge; glass shapes from distance fields melt like boxes do.
		for (size_t i = 0; i < shapes.size(); ++i) {
			if (!shapes[i].Merge || shapes[i].Filter || shapes[i].Sweep) continue;
			const Box a = Extent(shapes[i], smoothing * .5f);
			for (size_t j = i + 1; j < shapes.size(); ++j) {
				if (!shapes[j].Merge || shapes[j].Filter || shapes[j].Sweep) continue;
				const Box b = Extent(shapes[j], smoothing * .5f);
				if (a.X0 < b.X1 && b.X0 < a.X1 && a.Y0 < b.Y1 && b.Y0 < a.Y1) parent[root(int(j))] = root(int(i));
			}
		}
		std::vector<std::vector<Shape>> clusters;
		std::vector<char> done(shapes.size(), 0);
		for (size_t i = 0; i < shapes.size(); ++i) {
			if (done[i]) continue;
			const int r = root(int(i));
			clusters.emplace_back();
			for (size_t j = i; j < shapes.size(); ++j) {
				if (done[j] || root(int(j)) != r) continue;
				done[j] = 1;
				// A cluster holds eight shapes and four distinct masks.
				auto masksIn = [](const std::vector<Shape>& c) {
					std::vector<WGPUTextureView> seen;
					for (const auto& s : c) if (s.Mask && std::find(seen.begin(), seen.end(), s.Mask.Get()) == seen.end()) seen.push_back(s.Mask.Get());
					return seen.size();
				};
				if (clusters.back().size() == k_MaxShapes || (shapes[j].Mask && masksIn(clusters.back()) == k_MaxMasks)) clusters.emplace_back();
				clusters.back().push_back(shapes[j]);
			}
		}
		// Clusters that cannot see each other and blur alike share one copy and one blur: a list of glass rows costs
		// two passes plus one per row instead of three per row.
		for (size_t i = 0; i < clusters.size();) {
			const float blurPx = MaxBlur(clusters[i]);
			// Sweeps read nothing and are drawn one by one.
			if (clusters[i][0].Sweep) {
				DrawShapes(target, clusters[i], scissor, smoothing, Source::Blank, TakeSlots());
				++i;
				continue;
			}
			// Filters read what is drawn so far and are drawn one by one.
			if (clusters[i][0].Filter) {
				const uint64_t base = TakeSlots();
				const Box area = Bounds(clusters[i], 2);
				const Source from = Prepare(target, area, blurPx, 0, base);
				DrawShapes(target, clusters[i], scissor, smoothing, from == Source::Blank ? Source::Blank : from, base);
				++i;
				continue;
			}
			size_t end = i + 1;
			while (end < clusters.size() && end - i < k_Clusters - 1 && std::abs(MaxBlur(clusters[end]) - blurPx) < .5f) {
				const Box view = Bounds(clusters[end], Margin(MaxReach(clusters[end]), blurPx));
				bool sees = false;
				for (size_t k = i; k < end && !sees; ++k) {
					const Box shape = Bounds(clusters[k], 2);
					sees = view.X0 < shape.X1 && shape.X0 < view.X1 && view.Y0 < shape.Y1 && shape.Y0 < view.Y1;
				}
				if (sees) break;
				++end;
			}
			Box area{ 1e30f, 1e30f, -1e30f, -1e30f };
			float reach = 0;
			for (size_t k = i; k < end; ++k) {
				const Box b = Bounds(clusters[k], 2);
				area = { std::min(area.X0, b.X0), std::min(area.Y0, b.Y0), std::max(area.X1, b.X1), std::max(area.Y1, b.Y1) };
				reach = std::max(reach, MaxReach(clusters[k]));
			}
			area = { std::max(area.X0, float(scissor.X)), std::max(area.Y0, float(scissor.Y)),
				std::min(area.X1, float(scissor.X + scissor.Width)), std::min(area.Y1, float(scissor.Y + scissor.Height)) };
			if (area.X1 > area.X0 && area.Y1 > area.Y0) {
				const uint64_t base = TakeSlots();
				const Source from = Prepare(target, area, blurPx, reach, base);
				for (size_t k = i; k < end; ++k) DrawShapes(target, clusters[k], scissor, smoothing, from, k == i ? base : TakeSlots());
			}
			i = end;
		}
	}

	void Shutdown() { s_State.reset(); }
}
