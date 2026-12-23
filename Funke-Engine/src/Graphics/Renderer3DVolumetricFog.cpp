#include "pch.hpp"

#include "Graphics/Renderer3D.hpp"

#if FUNKE_WITH_3D
#include "Graphics/Renderer3DInternal.hpp"
#include "Graphics/Shaders/LightProbeVolume.hpp"
#include "Graphics/Shaders/PostProcessing.hpp"
#include "Core/Log.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"

namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		// "Fog" in the WGSL below.
		struct FogUniforms {
			glm::mat4 InverseViewProjection{ 1.0f };  // camera-relative
			glm::vec4 Color{ 0.0f };      // linear rgb, w = anisotropy
			glm::vec4 Ambient{ 0.0f };    // linear rgb, w = density
			glm::vec4 Shape{ 0.0f };      // x = base height (relative), y = height falloff, z = distance, w = light intensity
			glm::vec4 Depth{ 0.0f };      // projection [2][2], [3][2], [2][3], [3][3]
			glm::vec4 Output{ 0.0f };     // x = 10 + tone mapping mode, y = 1 for an HDR scene, z = exposure, w = depth samples
			glm::vec4 Quality{ 0.0f };    // x = steps, y = samples per point/spot light
		};
		static_assert(sizeof(FogUniforms) == 160);

		constexpr const char* k_FogCommonWGSL = R"WGSL(
struct Fog {
	invViewProj: mat4x4<f32>,
	color: vec4<f32>,
	ambient: vec4<f32>,
	shape: vec4<f32>,
	depth: vec4<f32>,
	output: vec4<f32>,
	quality: vec4<f32>,
};
@group(FOG_GROUP) @binding(0) var fogDepth: texture_depth_2d;
@group(FOG_GROUP) @binding(1) var fogDepthMs: texture_depth_multisampled_2d;
@group(FOG_GROUP) @binding(2) var<uniform> fog: Fog;
@group(FOG_GROUP) @binding(3) var fogSource: texture_2d<f32>;
@group(FOG_GROUP) @binding(4) var fogScene: texture_2d<f32>;

@vertex
fn vs_fog(@builtin(vertex_index) index: u32) -> @builtin(position) vec4<f32> {
	let uv = vec2<f32>(f32((index << 1u) & 2u), f32(index & 2u));
	return vec4<f32>(uv * 2.0 - vec2<f32>(1.0), 0.0, 1.0);
}

fn fogDepthSize() -> vec2<i32> {
	if (fog.output.w > 1.5) { return vec2<i32>(textureDimensions(fogDepthMs)); }
	return vec2<i32>(textureDimensions(fogDepth));
}

fn fogLoadDepth(p: vec2<i32>) -> f32 {
	let q = clamp(p, vec2<i32>(0), fogDepthSize() - vec2<i32>(1));
	if (fog.output.w > 1.5) { return textureLoad(fogDepthMs, q, 0); }
	return textureLoad(fogDepth, q, 0);
}

// View depth, capped where the fog ends: everything behind that has the same fog.
fn fogViewDepth(d: f32) -> f32 {
	let z = (fog.depth.y - d * fog.depth.w) / (d * fog.depth.z - fog.depth.x);
	return clamp(-z, 0.01, fog.shape.z);
}

struct FogRay {
	eye: vec3<f32>,
	dir: vec3<f32>,
	len: f32,
};

// Through a pixel of the scene to what it shows, at most the fog's distance.
fn fogRay(pixel: vec2<f32>, depth: f32) -> FogRay {
	let uv = pixel / vec2<f32>(fogDepthSize());
	let ndc = vec2<f32>(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0);
	let nearPoint = fog.invViewProj * vec4<f32>(ndc, 0.0, 1.0);
	let endPoint = fog.invViewProj * vec4<f32>(ndc, min(depth, 0.99999), 1.0);
	var ray: FogRay;
	ray.eye = nearPoint.xyz / nearPoint.w;
	let toEnd = endPoint.xyz / endPoint.w - ray.eye;
	let reach = max(length(toEnd), 1e-4);
	ray.dir = toEnd / reach;
	ray.len = min(reach, fog.shape.z);
	return ray;
}

// Integral of the density's height profile over height: 1 up to the base, exponential above it.
fn fogColumn(y: f32) -> f32 {
	if (y <= 0.0) { return y; }
	return (1.0 - exp(-fog.shape.y * y)) / fog.shape.y;
}

fn fogDensity(y: f32) -> f32 {
	return fog.ambient.w * exp(-fog.shape.y * max(y - fog.shape.x, 0.0));
}

// How much light passes along the ray up to t.
fn fogTransmittance(y0: f32, slope: f32, t: f32) -> f32 {
	if (fog.shape.y <= 0.0) { return exp(-fog.ambient.w * t); }
	let start = y0 - fog.shape.x;
	if (abs(slope) < 1e-3) { return exp(-fogDensity(y0) * t); }
	return exp(-fog.ambient.w * max((fogColumn(start + slope * t) - fogColumn(start)) / slope, 0.0));
}
)WGSL";

		// Appended to BuiltInShaders::MeshWGSL(); reads its frame group.
		constexpr const char* k_FogTraceWGSL = R"WGSL(
// Henyey-Greenstein, scaled by PI like the surfaces' light.
fn fogPhase(mu: f32) -> f32 {
	let g = fog.color.w;
	return (1.0 - g * g) * 0.25 / pow(max(1.0 + g * g - 2.0 * g * mu, 1e-3), 1.5);
}

// The share of the air's light along the ray that comes from the shadowed sun. Same cascades as shadowFactor, one filtered
// tap; their distances are solved for the ray, so the steps in between need no choice.
fn fogSunLight(eye: vec3<f32>, ray: vec3<f32>, len: f32, steps: i32, jitter: f32, transmitted: f32) -> f32 {
	let dt = len / f32(steps);
	var before = 1.0;
	var sun = 0.0;
	// Constant along the ray, so out of the loop: the fog's height profile and the way through each cascade.
	let height = fog.shape.y;
	let begin = eye.y - fog.shape.x;
	let flat = height <= 0.0 || abs(ray.y) < 1e-3;
	let flatDensity = select(fogDensity(eye.y), fog.ambient.w, height <= 0.0);
	let firstColumn = fogColumn(begin);
	let columnScale = fog.ambient.w / select(ray.y, 1.0, flat);
	let toCamera = eye - frame.relativeCameraPos.xyz;
	let along = dot(toCamera, ray);
	let aside = dot(toCamera, toCamera) - along * along;
	let last = max(i32(frame.shadowParams.z) - 1, 0);
	let limit = frame.shadowParams.w;
	let fadeFrom = sqrt(max(limit * limit * 0.7225 - aside, 0.0)) - along;
	var i = 0;
	for (var cascade = 0; cascade <= last && i < steps; cascade++) {
		let range = select(frame.cascadeParams[cascade].z, limit, cascade == last);
		let until = sqrt(max(range * range - aside, 0.0)) - along;
		let toLight = frame.shadowMatrices[cascade];
		let bias = frame.cascadeParams[cascade].x;
		let e = (toLight * vec4<f32>(eye, 1.0)).xyz;
		let r = (toLight * vec4<f32>(ray, 0.0)).xyz;
		let lightEye = vec3<f32>(e.x * 0.5 + 0.5, 0.5 - e.y * 0.5, e.z - bias);
		let lightRay = vec3<f32>(r.x * 0.5, -0.5 * r.y, r.z);
		let rect = frame.cascadeRects[cascade];
		let rectDepth = 1.0 - bias;
		for (; i < steps; i++) {
			let t = (f32(i) + jitter) * dt;
			if (t >= until) { break; }
			let end = f32(i + 1) * dt;
			var after = 0.0;
			if (flat) { after = exp(-flatDensity * end); }
			else {
				let y = begin + ray.y * end;
				let column = select((1.0 - exp(-height * max(y, 0.0))) / height, y, y <= 0.0);
				after = exp(-max((column - firstColumn) * columnScale, 0.0));
			}
			let lp = lightEye + lightRay * t;
			var visible = 1.0;
			if (all(lp.xy >= rect.xy) && all(lp.xy <= rect.zw) && lp.z <= rectDepth) {
				visible = textureSampleCompareLevel(shadowMap, shadowSampler, lp.xy, lp.z);
			}
			if (t > fadeFrom) { visible = mix(visible, 1.0, smoothstep(limit * 0.85, limit, sqrt(max(aside + (along + t) * (along + t), 0.0)))); }
			sun += (before - after) * visible;
			before = after;
		}
	}
	// No shadows from here on.
	sun += before - transmitted;
	return sun;
}

fn fogLocalVisibility(light: Light, p: vec3<f32>) -> f32 {
	var tile = i32(light.spot.z);
	if (light.directionType.w < 1.5) { tile += pointShadowFace(p - light.positionRange.xyz); }
	let rect = localShadows.rects[tile];
	let lp = localShadows.matrices[tile] * vec4<f32>(p, 1.0);
	if (lp.w <= 0.0) { return 1.0; }
	let ndc = lp.xyz / lp.w;
	let uv = vec2<f32>(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
	if (uv.x < rect.x || uv.x > rect.z || uv.y < rect.y || uv.y > rect.w || ndc.z > 1.0) { return 1.0; }
	return textureSampleCompareLevel(localShadowMap, shadowSampler, uv, ndc.z);
}

@fragment
fn fs_trace(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let texel = vec2<i32>(position.xy);
	let pixel = texel * 2;
	let depth = fogLoadDepth(pixel);
	let through = fogRay(vec2<f32>(pixel) + vec2<f32>(0.5), depth);
	let eye = through.eye;
	let ray = through.dir;
	let len = through.len;

	// 16 offsets that fs_blur averages again.
	var order = array<f32, 16>(0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);
	let jitter = (order[(texel.x & 3) + (texel.y & 3) * 4] + 0.5) / 16.0;

	let count = min(u32(frame.params.x), MAX_LIGHTS);
	let shadowed = i32(frame.params.w);
	let transmitted = fogTransmittance(eye.y, ray.y, len);
	var sun = 0.0;
	if (shadowed >= 0) { sun = fogSunLight(eye, ray, len, i32(fog.quality.x), jitter, transmitted); }

	var light = fog.ambient.rgb * (1.0 - transmitted);
	let samples = i32(fog.quality.y);
	for (var i = 0u; i < count; i++) {
		let source = lights.items[i];
		if (source.directionType.w < 0.5) {
			let amount = select(1.0 - transmitted, sun, i32(i) == shadowed);
			light += source.radiance.rgb * (amount * fogPhase(dot(ray, -source.directionType.xyz)) * fog.shape.w);
			continue;
		}
		// Only the part of the ray inside the light's range, sampled evenly by the angle seen from the light, where
		// most of its glow is.
		let q = source.positionRange.xyz - eye;
		let nearest = dot(q, ray);
		let rangeSq = source.positionRange.w * source.positionRange.w;
		let offsetSq = max(dot(q, q) - nearest * nearest, 0.0);
		if (offsetSq >= rangeSq) { continue; }
		let half = sqrt(rangeSq - offsetSq);
		let start = max(nearest - half, 0.0);
		let end = min(nearest + half, len);
		if (end <= start) { continue; }
		let d = max(sqrt(offsetSq), 0.05);
		let from_angle = atan((start - nearest) / d);
		let to_angle = atan((end - nearest) / d);
		var glow = 0.0;
		for (var k = 0; k < samples; k++) {
			let offset = d * tan(mix(from_angle, to_angle, (f32(k) + jitter) / f32(samples)));
			let t = nearest + offset;
			let p = eye + ray * t;
			let toLight = source.positionRange.xyz - p;
			let distanceSq = dot(toLight, toLight);
			let l = toLight * inverseSqrt(max(distanceSq, 1e-8));
			var amount = pointAttenuation(distanceSq, rangeSq);
			if (source.directionType.w > 1.5) {
				let cone = clamp((dot(-l, source.directionType.xyz) - source.spot.y) / max(source.spot.x - source.spot.y, 1e-4), 0.0, 1.0);
				amount *= cone * cone;
			}
			if (amount <= 0.0) { continue; }
			if (source.spot.z >= 0.0) { amount *= fogLocalVisibility(source, p); }
			glow += amount * fogPhase(dot(ray, l)) * fogDensity(p.y) * fogTransmittance(eye.y, ray.y, t) * (d * d + offset * offset) / d;
		}
		light += source.radiance.rgb * (glow * (to_angle - from_angle) / f32(samples) * fog.shape.w);
	}
	return vec4<f32>(light * fog.color.rgb, fogViewDepth(depth));
}
)WGSL";

		constexpr const char* k_FogCompositeWGSL = R"WGSL(
@fragment
fn fs_blur(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let texel = vec2<i32>(position.xy);
	let limit = vec2<i32>(textureDimensions(fogSource)) - vec2<i32>(1);
	let center = textureLoad(fogSource, texel, 0);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var y = -2; y < 2; y++) {
		for (var x = -2; x < 2; x++) {
			let near = textureLoad(fogSource, clamp(texel + vec2<i32>(x, y), vec2<i32>(0), limit), 0);
			let w = max(1.0 - abs(near.a - center.a) / (0.1 * center.a), 0.0);
			sum += near.rgb * w;
			weight += w;
		}
	}
	return vec4<f32>(sum / max(weight, 1.0), center.a);
}

fn fogEncode(radiance: vec3<f32>) -> vec3<f32> {
	let shown = postToDisplay(radiance, fog.output.x);
	let white = postWhite(fog.output.x);
	if (fog.output.y < 0.5 || (fog.output.x > 10.5 && fog.output.x < 11.5)) { return shown; }
	// HDR scene: above display white, a multiple of it.
	if (all(radiance <= vec3<f32>(white))) { return shown; }
	let above = 1.055 * pow(max(radiance / white, vec3<f32>(1.0)), vec3<f32>(1.0 / 2.4)) - vec3<f32>(0.055);
	return select(shown, above, radiance > vec3<f32>(white));
}

// rgb = light the air adds in front of a surface at this depth, a = how much of the surface shows through.
fn fogInFront(position: vec2<f32>, raw: f32) -> vec4<f32> {
	let limit = vec2<i32>(textureDimensions(fogSource)) - vec2<i32>(1);
	let depth = fogViewDepth(raw);
	let through = fogRay(position, raw);
	// The blur averages texels i-2..i+1, traced at the first of their four pixels: texel i is centred at i - 0.25.
	let at = position * 0.5 + vec2<f32>(0.25);
	let base = vec2<i32>(floor(at));
	let f = fract(at);
	var sum = vec3<f32>(0.0);
	var weight = 0.0;
	for (var i = 0; i < 4; i++) {
		let corner = vec2<i32>(i & 1, i >> 1u);
		let near = textureLoad(fogSource, clamp(base + corner, vec2<i32>(0), limit), 0);
		let gap = abs(near.a - depth) / depth;
		let side = mix(vec2<f32>(1.0) - f, f, vec2<f32>(corner));
		let w = side.x * side.y * max(1.0 - gap / 0.1, 0.0);
		sum += near.rgb * w;
		weight += w;
	}
	let transmitted = fogTransmittance(through.eye.y, through.dir.y, through.len);
	if (weight > 0.01) { return vec4<f32>(sum / weight, transmitted); }
	// Nothing traced at this depth next to the pixel (a thin branch, a gap between leaves): the light of the closest depth
	// around it, for the air in front of this one.
	var smallest = 1e9;
	var closest = depth;
	var found = vec2<i32>(0);
	for (var y = -2; y < 4; y++) {
		for (var x = -2; x < 4; x++) {
			let near = textureLoad(fogSource, clamp(base + vec2<i32>(x, y), vec2<i32>(0), limit), 0).a;
			let gap = abs(near - depth);
			if (gap < smallest) { smallest = gap; found = vec2<i32>(x, y); closest = near; }
		}
	}
	let light = textureLoad(fogSource, clamp(base + found, vec2<i32>(0), limit), 0).rgb;
	let other = fogTransmittance(through.eye.y, through.dir.y, through.len * closest / depth);
	return vec4<f32>(light * clamp((1.0 - transmitted) / max(1.0 - other, 1e-4), 0.0, 4.0), transmitted);
}

fn fogApply(shown: vec3<f32>, air: vec4<f32>) -> vec3<f32> {
	let light = air.rgb * fog.output.z;
	if (air.a > 0.9999 && max(light.r, max(light.g, light.b)) < 1e-4) { return shown; }
	return fogEncode(postToRadiance(shown, fog.output.x) * air.a + light);
}

@fragment
fn fs_composite(@builtin(position) position: vec4<f32>) -> @location(0) vec4<f32> {
	let pixel = vec2<i32>(position.xy);
	let scene = textureLoad(fogScene, pixel, 0);
	let raw = fogLoadDepth(pixel);
	// The resolved colour of an edge mixes near and far samples, so its fog does too: averaged as display colour,
	// like the resolve, or the brighter side would take the whole pixel.
	var raws = vec4<f32>(raw);
	var samples = 1;
	if (fog.output.w > 1.5) {
		let depth = fogViewDepth(raw);
		let others = vec3<f32>(textureLoad(fogDepthMs, pixel, 1), textureLoad(fogDepthMs, pixel, 2), textureLoad(fogDepthMs, pixel, 3));
		let gaps = abs(vec3<f32>(fogViewDepth(others.x), fogViewDepth(others.y), fogViewDepth(others.z)) - depth);
		if (max(gaps.x, max(gaps.y, gaps.z)) > 0.05 * depth) { raws = vec4<f32>(raw, others); samples = 4; }
	}
	var color = vec3<f32>(0.0);
	for (var i = 0; i < samples; i++) {
		color += fogApply(scene.rgb, fogInFront(position.xy, raws.x));
		raws = raws.yzwx;
	}
	color /= f32(samples);
	if (all(color == scene.rgb)) { return scene; }
	// Half a display step of noise keeps dark gradients free of bands.
	let noise = fract(52.9829189 * fract(dot(position.xy, vec2<f32>(0.06711056, 0.00583715)))) - 0.5;
	return vec4<f32>(max(color + vec3<f32>(noise / 255.0), vec3<f32>(0.0)), scene.a);
}
)WGSL";

		std::string WithGroup(const char* group) {
			std::string source = k_FogCommonWGSL;
			for (size_t at = 0; (at = source.find("FOG_GROUP", at)) != std::string::npos;) source.replace(at, 9, group);
			return source;
		}

		wgpu::TextureView ColorView(const Framebuffer& framebuffer) {
			const auto look = WebGPUBackend::LookupFramebufferByFboId(framebuffer.GetBackendId());
			return look.Valid ? look.ColorView : nullptr;
		}

		void DrawFogPass(wgpu::CommandEncoder& encoder, const char* label, const wgpu::TextureView& output, const wgpu::RenderPipeline& pipeline,
			const wgpu::BindGroup* frameGroup, const wgpu::BindGroup& group) {
			wgpu::RenderPassColorAttachment color{};
			color.view = output;
			color.loadOp = wgpu::LoadOp::Clear;
			color.storeOp = wgpu::StoreOp::Store;
			color.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 1.0 };
			color.depthSlice = wgpu::kDepthSliceUndefined;
			wgpu::RenderPassDescriptor desc{};
			desc.label = label;
			desc.colorAttachmentCount = 1;
			desc.colorAttachments = &color;
			GpuPassTrace passTrace(encoder, desc);
			wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&desc);
			pass.SetPipeline(pipeline);
			if (frameGroup) pass.SetBindGroup(0, *frameGroup);
			pass.SetBindGroup(frameGroup ? 1 : 0, group);
			pass.Draw(3);
			pass.End();
			passTrace.Resolve();
		}
	}

	bool VolumetricFogState::Ensure(wgpu::Device device, const wgpu::BindGroupLayout& frameLayout, PipelineBatch* batch) {
		if (Attempted) return Trace && Blur && Composite && Uniforms && DummyColor;
		Attempted = true;
		wgpu::BindGroupLayoutEntry entries[5]{};
		for (uint32_t i = 0; i < 5; ++i) {
			entries[i].binding = i;
			entries[i].visibility = wgpu::ShaderStage::Fragment;
			if (i == 2) {
				entries[i].buffer.type = wgpu::BufferBindingType::Uniform;
				entries[i].buffer.minBindingSize = sizeof(FogUniforms);
				continue;
			}
			entries[i].texture.sampleType = i < 2 ? wgpu::TextureSampleType::Depth : wgpu::TextureSampleType::UnfilterableFloat;
			entries[i].texture.viewDimension = wgpu::TextureViewDimension::e2D;
			entries[i].texture.multisampled = i == 1;
		}
		wgpu::BindGroupLayoutDescriptor layoutDesc{};
		layoutDesc.label = "renderer3d-fog-bgl";
		layoutDesc.entryCount = 5;
		layoutDesc.entries = entries;
		Layout = device.CreateBindGroupLayout(&layoutDesc);
		Uniforms = CreateUniformBuffer(device, sizeof(FogUniforms), "renderer3d-fog-ubo");

		wgpu::TextureDescriptor dummy{};
		dummy.size = { 1, 1, 1 };
		dummy.format = wgpu::TextureFormat::RGBA16Float;
		dummy.usage = wgpu::TextureUsage::TextureBinding;
		dummy.label = "renderer3d-fog-dummy";
		if (const wgpu::Texture texture = device.CreateTexture(&dummy)) DummyColor = texture.CreateView();

		auto compile = [&](const std::string& source, const char* label) {
			wgpu::ShaderSourceWGSL wgsl{};
			wgsl.code = source.c_str();
			wgpu::ShaderModuleDescriptor desc{};
			desc.nextInChain = &wgsl;
			desc.label = label;
			wgpu::ShaderModule module = device.CreateShaderModule(&desc);
			std::string error;
			if (WebGPUBackend::ShaderModuleCompiled(module, &error)) return module;
			FNK_CORE_WARN_TAG("Renderer3D", "The volumetric fog shader did not compile; Volumetric Fog has no effect: {}", error);
			return wgpu::ShaderModule{};
		};
		const wgpu::ShaderModule trace = compile(WebGPUBackend::AdaptMeshWGSL(BuiltInShaders::MeshWGSL() + WithGroup("1") + k_FogTraceWGSL), "renderer3d-fog-trace");
		const wgpu::ShaderModule composite = compile(std::string(BuiltInShaders::k_PostToneCurveWGSL) + WithGroup("0") + k_FogCompositeWGSL,
			"renderer3d-fog-composite");
		if (!Layout || !trace || !composite) return false;
		PipelineBatch own;
		PipelineBatch& pipelines = batch ? *batch : own;
		auto pipeline = [&](const wgpu::ShaderModule& module, const char* entry, bool withFrame, wgpu::RenderPipeline& out) {
			const wgpu::BindGroupLayout layouts[2] = { withFrame ? frameLayout : Layout, Layout };
			wgpu::ColorTargetState target{};
			target.format = wgpu::TextureFormat::RGBA16Float;
			target.writeMask = wgpu::ColorWriteMask::All;
			wgpu::FragmentState fragment{};
			fragment.module = module;
			fragment.entryPoint = entry;
			fragment.targetCount = 1;
			fragment.targets = &target;
			wgpu::RenderPipelineDescriptor desc{};
			desc.label = entry;
			desc.layout = CreatePipelineLayout(device, layouts, withFrame ? 2 : 1, "renderer3d-fog-layout");
			desc.vertex.module = module;
			desc.vertex.entryPoint = "vs_fog";
			desc.fragment = &fragment;
			desc.primitive.topology = wgpu::PrimitiveTopology::TriangleList;
			desc.multisample.count = 1;
			desc.multisample.mask = 0xFFFFFFFF;
			pipelines.Add(device, desc, out);
		};
		pipeline(trace, "fs_trace", true, Trace);
		pipeline(composite, "fs_blur", false, Blur);
		pipeline(composite, "fs_composite", false, Composite);
		own.Finish();
		return Trace && Blur && Composite && Uniforms && DummyColor;
	}

	wgpu::BindGroup VolumetricFogState::GetGroup(wgpu::Device device, size_t pass, const std::array<wgpu::TextureView, 4>& views) {
		Pass& cached = Passes[pass];
		const std::array<WGPUTextureView, 4> key{ views[0].Get(), views[1].Get(), views[2].Get(), views[3].Get() };
		if (cached.Group && cached.Views == key) return cached.Group;
		wgpu::BindGroupEntry entries[5]{};
		for (uint32_t i = 0; i < 5; ++i) {
			entries[i].binding = i;
			if (i != 2) entries[i].textureView = views[i < 2 ? i : i - 1];
		}
		entries[2].buffer = Uniforms;
		entries[2].size = sizeof(FogUniforms);
		wgpu::BindGroupDescriptor desc{};
		desc.label = "renderer3d-fog-bg";
		desc.layout = Layout;
		desc.entryCount = 5;
		desc.entries = entries;
		cached.Group = device.CreateBindGroup(&desc);
		cached.Views = key;
		return cached.Group;
	}

	void Renderer3D::TraceVolumetricFog(const Camera3DView& view, const VolumetricFogInput& input) {
		if (!m_PostProcess || !m_PostProcess->Active || !m_PostProcess->Fog.Wanted) return;
		VolumetricFogState& fog = m_PostProcess->Fog;
		// With several loaded scenes the fog takes the light of the last one that has lights.
		if (fog.Traced && input.Frame.Params.x < 0.5f) return;
		FUNKE_PROFILE_SCOPE("Renderer3D.VolumetricFog");
		const wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!device || !encoder || !fog.Ensure(device, m_Gpu->FrameLayout)) return;
		const auto& target = input.Target;
		const wgpu::TextureView depth = target.HasDepth ? WebGPUBackend::LookupFramebufferDepthSampleViewForAttachment(target.DepthView) : nullptr;
		if (!depth || !m_Gpu->SceneInputDummyDepthView || !m_Gpu->SceneInputDummyDepthMsView) return;
		const FramebufferDescription half{ static_cast<int>(target.Width + 1) / 2, static_cast<int>(target.Height + 1) / 2 };
		Framebuffer* traced = fog.TraceTargets.Acquire(half);
		Framebuffer* blurred = fog.BlurTargets.Acquire(half);
		if (!traced || !blurred) return;

		const Camera3DEnvironment& environment = view.Environment;
		const bool high = m_Settings.VolumetricFog == VolumetricFogQualityLevel::High;
		const glm::vec3 origin = view.RenderOrigin();
		glm::vec3 ambient = glm::vec3(input.Frame.Ambient) + glm::vec3(input.Frame.SkyHorizon) * input.Frame.Ambient.w;
		FogUniforms uniforms;
		uniforms.InverseViewProjection = glm::inverse(view.Projection * view.RelativeView(origin));
		uniforms.Color = glm::vec4(Lighting3D::SrgbToLinear(environment.VolumetricFogColor), environment.VolumetricAnisotropy);
		uniforms.Ambient = glm::vec4(ambient * environment.VolumetricAmbient, environment.VolumetricDensity);
		uniforms.Shape = glm::vec4(environment.VolumetricHeight - origin.y, environment.VolumetricHeightFalloff,
			std::max(environment.VolumetricDistance, 1.0f), environment.VolumetricLightIntensity);
		uniforms.Depth = glm::vec4(view.Projection[2][2], view.Projection[3][2], view.Projection[2][3], view.Projection[3][3]);
		uniforms.Output = glm::vec4(10.0f + static_cast<float>(m_Settings.ToneMapping),
			m_PostProcess->SceneInputs.HdrToneMapping > 0.0f ? 1.0f : 0.0f, m_Settings.Exposure, static_cast<float>(target.SampleCount));
		uniforms.Quality = glm::vec4(high ? 32.0f : 16.0f, high ? 8.0f : 4.0f, 0.0f, 0.0f);
		// The mesh pass flushed before writing its own uniforms, so an earlier view's fog is already submitted.
		device.GetQueue().WriteBuffer(fog.Uniforms, 0, &uniforms, sizeof(uniforms));

		const bool multisampled = target.SampleCount > 1;
		const wgpu::TextureView single = multisampled ? m_Gpu->SceneInputDummyDepthView : depth;
		const wgpu::TextureView multiple = multisampled ? depth : m_Gpu->SceneInputDummyDepthMsView;
		const wgpu::BindGroup traceGroup = fog.GetGroup(device, 0, { single, multiple, fog.DummyColor, fog.DummyColor });
		const wgpu::BindGroup blurGroup = fog.GetGroup(device, 1, { single, multiple, ColorView(*traced), fog.DummyColor });
		if (!traceGroup || !blurGroup) return;
		DrawFogPass(encoder, "renderer3d-fog-trace", ColorView(*traced), fog.Trace, &input.FrameGroup, traceGroup);
		DrawFogPass(encoder, "renderer3d-fog-blur", ColorView(*blurred), fog.Blur, nullptr, blurGroup);
		m_DrawCalls += 2;
		fog.Result = blurred;
		fog.Traced = true;
	}

	const Framebuffer* Renderer3D::CompositeVolumetricFog(const Framebuffer& source) {
		VolumetricFogState& fog = m_PostProcess->Fog;
		if (!fog.Traced || !fog.Result) return &source;
		const PostProcessScene& scene = m_PostProcess->SceneInputs;
		const wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		Framebuffer* output = fog.OutputTargets.Acquire({ source.GetWidth(), source.GetHeight() });
		if (!device || !encoder || !output || !scene.Depth) return &source;
		const bool multisampled = scene.Samples > 1;
		const wgpu::BindGroup group = fog.GetGroup(device, 2, { multisampled ? m_Gpu->SceneInputDummyDepthView : scene.Depth,
			multisampled ? scene.Depth : m_Gpu->SceneInputDummyDepthMsView, ColorView(*fog.Result), ColorView(source) });
		if (!group) return &source;
		DrawFogPass(encoder, "renderer3d-fog-composite", ColorView(*output), fog.Composite, nullptr, group);
		++m_DrawCalls;
		return output;
	}
}
#endif
