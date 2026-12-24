#include "pch.hpp"
#include "Graphics/Renderer3DGpuParticles.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"
#include <bit>
#include <cstring>

namespace Funke::Renderer3DDetail {
	namespace {
		constexpr uint32_t k_Align = 256;           // dynamic uniform offsets
		constexpr uint32_t k_MinSlots = 256;        // also the block the sort handles inside one workgroup
		constexpr uint32_t k_MaxSlots = 1u << 21;
		constexpr uint32_t k_ParticleBytes = 64;
		constexpr uint32_t k_LookupSamples = 256;
		constexpr uint32_t k_LookupBytes = (k_LookupSamples + k_LookupSamples / 4) * 16;

		constexpr const char* k_ParticleStruct = R"WGSL(
struct Particle {
	position: vec3<f32>,
	life: f32,
	velocity: vec3<f32>,
	startLife: f32,
	color: vec4<f32>,
	size: f32,
	rotation: f32,
	spin: f32,
	unused: f32,
};
)WGSL";

		// Same rules as ParticleSystem3DComponent::EmitInternal and Simulate.
		constexpr const char* k_StepShader = R"WGSL(
struct Step {
	emitter: mat4x4<f32>,
	gravityDamping: vec4<f32>,
	boxHalfDelta: vec4<f32>,
	color: vec4<f32>,
	shape: vec4<f32>,
	life: vec4<f32>,
	misc: vec4<f32>,
	range: vec4<u32>,
	flags: vec4<u32>,
	originShift: vec4<f32>,
};
@group(0) @binding(0) var<uniform> step: Step;
@group(0) @binding(1) var<storage, read_write> particles: array<Particle>;

var<private> state: u32;
fn mixBits(v: u32) -> u32 {
	let s = v * 747796405u + 2891336453u;
	let w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
	return (w >> 22u) ^ w;
}
fn random() -> f32 {
	state = mixBits(state);
	return f32(state >> 8u) / 16777216.0;
}
fn vary(value: f32, amount: f32) -> f32 { return value * (1.0 + (random() * 2.0 - 1.0) * amount); }

fn born() -> Particle {
	var position = vec3<f32>(0.0);
	var direction = vec3<f32>(0.0, 1.0, 0.0);
	let surface = (step.flags.w & 2u) != 0u;
	let radius = step.shape.x;
	if (step.flags.z <= 1u) {
		let z = random() * 2.0 - 1.0;
		let phi = random() * 6.28318530718;
		let r = sqrt(max(0.0, 1.0 - z * z));
		direction = vec3<f32>(r * cos(phi), z, r * sin(phi));
		if (step.flags.z == 1u) { direction.y = abs(direction.y); }
		var reach = radius;
		if (!surface) { reach *= pow(random(), 1.0 / 3.0); }
		position = direction * reach;
	} else if (step.flags.z == 2u) {
		let phi = random() * 6.28318530718;
		var t = 1.0;
		if (!surface) { t = sqrt(random()); }
		position = vec3<f32>(cos(phi), 0.0, sin(phi)) * (radius * t);
		let tilt = step.shape.y * t;
		direction = vec3<f32>(sin(tilt) * cos(phi), cos(tilt), sin(tilt) * sin(phi));
	} else {
		position = (vec3<f32>(random(), random(), random()) * 2.0 - 1.0) * step.boxHalfDelta.xyz;
	}
	if ((step.flags.w & 1u) != 0u) {
		position = (step.emitter * vec4<f32>(position, 1.0)).xyz;
		let world = (step.emitter * vec4<f32>(direction, 0.0)).xyz;
		let size = length(world);
		direction = vec3<f32>(0.0, 1.0, 0.0);
		if (size > 1e-6) { direction = world / size; }
	}
	var p: Particle;
	p.position = position;
	p.velocity = direction * vary(step.shape.z, step.shape.w);
	p.startLife = max(vary(step.life.x, step.life.y), 0.001);
	p.life = p.startLife;
	p.size = max(vary(step.life.z, step.life.w), 0.0);
	p.spin = step.misc.x;
	if ((step.flags.w & 4u) != 0u) { p.rotation = random() * 360.0; }
	p.color = step.color;
	if ((step.flags.w & 8u) != 0u) { p.color = vec4<f32>(random(), random(), random(), 1.0); }
	return p;
}

@compute @workgroup_size(64)
fn simulate(@builtin(global_invocation_id) id: vec3<u32>) {
	if (id.x >= step.range.y) { return; }
	let index = step.range.x + id.x;
	let slot = index & step.flags.x;
	var delta = step.boxHalfDelta.w;
	var p: Particle;
	if (index - step.range.z < step.range.w) {
		state = mixBits(index ^ mixBits(step.flags.y));
		p = born();
		if (step.misc.y > 0.5) { delta *= random(); }
	} else {
		p = particles[slot];
		if (p.life <= 0.0) { return; }
		p.position += step.originShift.xyz;
	}
	p.velocity = (p.velocity + step.gravityDamping.xyz * delta) * step.gravityDamping.w;
	p.position += p.velocity * delta;
	p.rotation += p.spin * delta;
	p.life -= delta;
	particles[slot] = p;
}
)WGSL";

		constexpr const char* k_ViewShader = R"WGSL(
struct View {
	emitter: mat4x4<f32>,
	origin: vec4<f32>,
	camera: vec4<f32>,
	right: vec4<f32>,
	up: vec4<f32>,
	extent: vec4<f32>,
	planes: array<vec4<f32>, 6>,
	look: vec4<f32>,
	range: vec4<u32>,
	flags: vec4<u32>,
};
struct Lookup {
	color: array<vec4<f32>, 256>,
	scale: array<vec4<f32>, 64>,
};
struct Key { distance: f32, index: u32 };
@group(0) @binding(0) var<uniform> view: View;
@group(0) @binding(1) var<uniform> lookup: Lookup;
@group(0) @binding(2) var<storage, read> particles: array<Particle>;
@group(0) @binding(3) var<storage, read_write> keys: array<Key>;
@group(0) @binding(4) var<storage, read_write> arguments: array<atomic<u32>>;
@group(0) @binding(5) var<storage, read_write> instances: array<f32>;

fn age(p: Particle) -> f32 { return clamp(1.0 - p.life / p.startLife, 0.0, 1.0) * 255.0; }
fn scaleAt(i: u32) -> f32 { return lookup.scale[i / 4u][i % 4u]; }
fn sizeOf(p: Particle) -> f32 {
	if ((view.flags.x & 4u) == 0u) { return p.size; }
	let t = age(p);
	let i = min(u32(t), 254u);
	return p.size * mix(scaleAt(i), scaleAt(i + 1u), t - f32(i));
}
fn colorOf(p: Particle) -> vec4<f32> {
	if ((view.flags.x & 8u) == 0u) { return p.color; }
	let t = age(p);
	let i = min(u32(t), 254u);
	return p.color * mix(lookup.color[i], lookup.color[i + 1u], t - f32(i));
}
fn place(p: Particle) -> vec3<f32> {
	if ((view.flags.x & 1u) != 0u) { return (view.emitter * vec4<f32>(p.position, 1.0)).xyz; }
	return p.position - view.origin.xyz;
}
fn screenVelocity(p: Particle) -> vec2<f32> {
	var v = p.velocity;
	if ((view.flags.x & 1u) != 0u) { v = (view.emitter * vec4<f32>(v, 0.0)).xyz; }
	return vec2<f32>(dot(v, view.right.xyz), dot(v, view.up.xyz));
}
fn visible(p: Particle, position: vec3<f32>) -> bool {
	let size = sizeOf(p);
	if (p.life <= 0.0 || size <= 0.0 || colorOf(p).a <= 0.0) { return false; }
	var extent = view.extent.xyz * size;
	if ((view.flags.x & 2u) != 0u) { extent += vec3<f32>(0.5 * view.origin.w * length(screenVelocity(p))); }
	for (var i = 0u; i < 6u; i++) {
		let plane = view.planes[i];
		if (dot(plane.xyz, position) + plane.w < -dot(abs(plane.xyz), extent)) { return false; }
	}
	return true;
}

@compute @workgroup_size(64)
fn cull(@builtin(global_invocation_id) id: vec3<u32>) {
	let sorted = view.range.w != 0u;
	if (id.x >= max(view.range.y, view.range.w)) { return; }
	var key = Key(-1.0, id.x);
	var slot = id.x;
	if (id.x < view.range.y) {
		let source = (view.range.x + id.x) & view.range.z;
		let p = particles[source];
		let position = place(p);
		if (visible(p, position)) {
			let toCamera = position - view.camera.xyz;
			key = Key(dot(toCamera, toCamera), source);
			let count = atomicAdd(&arguments[1], 1u);
			if (!sorted) { slot = count; }
		} else if (!sorted) { return; }
	}
	keys[slot] = key;
}

@compute @workgroup_size(64)
fn build(@builtin(global_invocation_id) id: vec3<u32>) {
	if (id.x >= atomicLoad(&arguments[1])) { return; }
	let p = particles[keys[id.x].index];
	let position = place(p);
	let size = sizeOf(p);
	let color = colorOf(p);
	var angle = radians(p.rotation);
	var edge = size;
	if ((view.flags.x & 2u) != 0u) {
		let v = screenVelocity(p);
		let speed = length(v);
		if (speed > 1e-5 && view.origin.w > 0.0) {
			angle = atan2(-v.x, v.y);
			edge += view.origin.w * speed;
		}
	}
	let o = id.x * 13u;
	instances[o] = position.x;
	instances[o + 1u] = position.y;
	instances[o + 2u] = position.z;
	instances[o + 3u] = size;
	instances[o + 4u] = color.r;
	instances[o + 5u] = color.g;
	instances[o + 6u] = color.b;
	instances[o + 7u] = color.a;
	instances[o + 8u] = angle;
	instances[o + 9u] = view.look.x;
	instances[o + 10u] = view.look.y;
	instances[o + 11u] = view.look.z;
	instances[o + 12u] = edge;
}
)WGSL";

		// Bitonic, farthest first; equal distances keep a fixed order so they do not flicker. Blocks of 256 stay in workgroup memory.
		constexpr const char* k_SortShader = R"WGSL(
struct Key { distance: f32, index: u32 };
struct Level { size: u32, a: u32, b: u32, c: u32 };
@group(0) @binding(0) var<uniform> level: Level;
@group(0) @binding(1) var<storage, read_write> keys: array<Key>;
var<workgroup> block: array<Key, 256>;

fn wrong(a: Key, b: Key) -> bool { return a.distance < b.distance || (a.distance == b.distance && a.index > b.index); }
fn exchange(a: u32, b: u32) {
	let x = keys[a];
	let y = keys[b];
	if (wrong(x, y)) { keys[a] = y; keys[b] = x; }
}
fn exchangeLocal(a: u32, b: u32) {
	let x = block[a];
	let y = block[b];
	if (wrong(x, y)) { block[a] = y; block[b] = x; }
}
@compute @workgroup_size(128)
fn flip(@builtin(global_invocation_id) id: vec3<u32>) {
	let half = level.size / 2u;
	let start = id.x / half * level.size;
	let i = id.x % half;
	exchange(start + i, start + level.size - 1u - i);
}
@compute @workgroup_size(128)
fn disperse(@builtin(global_invocation_id) id: vec3<u32>) {
	let half = level.size / 2u;
	let a = id.x / half * level.size + id.x % half;
	exchange(a, a + half);
}
fn disperseLocal(size: u32, t: u32) {
	let half = size / 2u;
	let a = t / half * size + t % half;
	exchangeLocal(a, a + half);
}
@compute @workgroup_size(128)
fn sortBlock(@builtin(local_invocation_index) t: u32, @builtin(workgroup_id) group: vec3<u32>) {
	let base = group.x * 256u;
	block[t * 2u] = keys[base + t * 2u];
	block[t * 2u + 1u] = keys[base + t * 2u + 1u];
	for (var size = 2u; size <= 256u; size *= 2u) {
		workgroupBarrier();
		let half = size / 2u;
		let start = t / half * size;
		exchangeLocal(start + t % half, start + size - 1u - t % half);
		for (var s = half; s >= 2u; s /= 2u) {
			workgroupBarrier();
			disperseLocal(s, t);
		}
	}
	workgroupBarrier();
	keys[base + t * 2u] = block[t * 2u];
	keys[base + t * 2u + 1u] = block[t * 2u + 1u];
}
@compute @workgroup_size(128)
fn mergeBlock(@builtin(local_invocation_index) t: u32, @builtin(workgroup_id) group: vec3<u32>) {
	let base = group.x * 256u;
	block[t * 2u] = keys[base + t * 2u];
	block[t * 2u + 1u] = keys[base + t * 2u + 1u];
	for (var s = 256u; s >= 2u; s /= 2u) {
		workgroupBarrier();
		disperseLocal(s, t);
	}
	workgroupBarrier();
	keys[base + t * 2u] = block[t * 2u];
	keys[base + t * 2u + 1u] = block[t * 2u + 1u];
}
)WGSL";
		static_assert(sizeof(GpuParticles::View) == 64 + 5 * 16 + 6 * 16 + 3 * 16);

		wgpu::Buffer MakeBuffer(wgpu::Device device, uint64_t bytes, wgpu::BufferUsage usage, const char* label) {
			wgpu::BufferDescriptor desc{};
			desc.size = bytes;
			desc.usage = usage;
			desc.label = label;
			return device.CreateBuffer(&desc);
		}

		bool SameCurve(const Curve& a, const Curve& b) {
			static_assert(sizeof(Curve::Key) == 6 * sizeof(float));
			return a.Keys.size() == b.Keys.size() && (a.Keys.empty() || std::memcmp(a.Keys.data(), b.Keys.data(), a.Keys.size() * sizeof(Curve::Key)) == 0);
		}
		bool SameGradient(const Gradient& a, const Gradient& b) {
			auto same = [](const auto& x, const auto& y) {
				return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), x.size() * sizeof(x[0])) == 0);
			};
			return same(a.ColorKeys, b.ColorKeys) && same(a.AlphaKeys, b.AlphaKeys);
		}
	}

	std::shared_ptr<GpuParticles> GpuParticles::Acquire(wgpu::Device device) {
		static std::weak_ptr<GpuParticles> s_Shared;
		if (auto shared = s_Shared.lock(); shared && shared->m_Device.Get() == device.Get()) return shared;
		if (const char* off = std::getenv("FUNKE_REFERENCE_CPU_PARTICLES"); off && std::strcmp(off, "1") == 0) return nullptr;
		wgpu::Limits limits{};
		if (!device || device.GetLimits(&limits) != wgpu::Status::Success || limits.maxStorageBuffersPerShaderStage < 4
			|| limits.maxComputeInvocationsPerWorkgroup < 128 || limits.maxComputeWorkgroupSizeX < 128
			|| limits.minUniformBufferOffsetAlignment > k_Align) return nullptr;
		const uint64_t bytes = std::min(limits.maxStorageBufferBindingSize, limits.maxBufferSize);
		const uint64_t slots = std::min<uint64_t>({ bytes / k_ParticleBytes, uint64_t(limits.maxComputeWorkgroupsPerDimension) * 64, k_MaxSlots });
		if (slots < k_MinSlots) return nullptr;
		auto shared = std::make_shared<GpuParticles>();
		shared->m_Device = device;
		s_Shared = shared;
		ParticleSystem3DComponent::SetGpuSlotLimit(std::bit_floor(static_cast<uint32_t>(slots)));
		return shared;
	}

	GpuParticles::~GpuParticles() { ParticleSystem3DComponent::SetGpuSlotLimit(0); }

	void GpuParticles::Disable(const char* reason) {
		if (ParticleSystem3DComponent::GetGpuSlotLimit() != 0) FNK_CORE_WARN_TAG("Renderer3D", "GPU particles run on the CPU from now on: {}", reason);
		ParticleSystem3DComponent::SetGpuSlotLimit(0);
	}

	bool GpuParticles::EnsurePipelines() {
		if (m_PipelinesTried) return m_Ready;
		m_PipelinesTried = true;
		wgpu::BindGroupLayoutEntry entries[6]{};
		auto entry = [&](uint32_t binding, wgpu::BufferBindingType type, bool dynamic, uint64_t minSize = 0) {
			entries[binding] = {};
			entries[binding].binding = binding;
			entries[binding].visibility = wgpu::ShaderStage::Compute;
			entries[binding].buffer.type = type;
			entries[binding].buffer.hasDynamicOffset = dynamic;
			entries[binding].buffer.minBindingSize = minSize;
		};
		auto module = [&](const std::string& code, const char* label) {
			wgpu::ShaderSourceWGSL source{};
			source.code = code.c_str();
			wgpu::ShaderModuleDescriptor desc{};
			desc.nextInChain = &source;
			desc.label = label;
			wgpu::ShaderModule result = m_Device.CreateShaderModule(&desc);
			return WebGPUBackend::ShaderModuleCompiled(result) ? result : wgpu::ShaderModule{};
		};
		auto pipeline = [&](const wgpu::ShaderModule& shader, const wgpu::BindGroupLayout& layout, const char* entryPoint, const char* label) {
			if (!shader || !layout) return wgpu::ComputePipeline{};
			wgpu::ComputePipelineDescriptor desc{};
			desc.layout = CreatePipelineLayout(m_Device, &layout, 1, label);
			desc.compute.module = shader;
			desc.compute.entryPoint = entryPoint;
			desc.label = label;
			++g_PipelineCreations;
			return m_Device.CreateComputePipeline(&desc);
		};
		using Type = wgpu::BufferBindingType;
		entry(0, Type::Uniform, true, sizeof(ParticleGpuStep));
		entry(1, Type::Storage, false);
		m_StepLayout = CreateLayout(m_Device, entries, 2, "gpu-particles-step");
		entry(0, Type::Uniform, true, 16);
		m_SortLayout = CreateLayout(m_Device, entries, 2, "gpu-particles-sort");
		entry(0, Type::Uniform, true, sizeof(View));
		entry(1, Type::Uniform, false, k_LookupBytes);
		entry(2, Type::ReadOnlyStorage, false);
		for (uint32_t i = 3; i < 6; ++i) entry(i, Type::Storage, false);
		m_ViewLayout = CreateLayout(m_Device, entries, 6, "gpu-particles-view");

		const auto step = module(std::string(k_ParticleStruct) + k_StepShader, "gpu-particles-step");
		const auto view = module(std::string(k_ParticleStruct) + k_ViewShader, "gpu-particles-view");
		const auto sort = module(k_SortShader, "gpu-particles-sort");
		m_Simulate = pipeline(step, m_StepLayout, "simulate", "gpu-particles-simulate");
		m_Cull = pipeline(view, m_ViewLayout, "cull", "gpu-particles-cull");
		m_Build = pipeline(view, m_ViewLayout, "build", "gpu-particles-build");
		m_SortLocal = pipeline(sort, m_SortLayout, "sortBlock", "gpu-particles-sort-block");
		m_SortFlip = pipeline(sort, m_SortLayout, "flip", "gpu-particles-sort-flip");
		m_SortDisperse = pipeline(sort, m_SortLayout, "disperse", "gpu-particles-sort-disperse");
		m_SortMerge = pipeline(sort, m_SortLayout, "mergeBlock", "gpu-particles-sort-merge");

		// One block per power of two, picked by dynamic offset.
		std::vector<uint8_t> levels(22 * k_Align);
		for (uint32_t i = 0; i < 22; ++i) {
			const uint32_t size = 1u << i;
			std::memcpy(levels.data() + i * k_Align, &size, sizeof(size));
		}
		m_SortLevels = MakeBuffer(m_Device, levels.size(), wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst, "gpu-particles-sort-levels");
		if (m_SortLevels) m_Device.GetQueue().WriteBuffer(m_SortLevels, 0, levels.data(), levels.size());
		m_Ready = m_Simulate && m_Cull && m_Build && m_SortLocal && m_SortFlip && m_SortDisperse && m_SortMerge && m_SortLevels;
		if (!m_Ready) Disable("the compute pipelines could not be created");
		return m_Ready;
	}

	void GpuParticles::Begin() {
		if (m_SubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
		m_Jobs.clear();
		m_Copies.clear();
		m_UploadBytes.clear();
		std::erase_if(m_Pools, [](const auto& item) { return item.second.Owner.expired(); });
	}

	uint32_t GpuParticles::Push(const void* data, size_t bytes) {
		const size_t offset = m_UploadBytes.size();
		m_UploadBytes.resize(offset + ((bytes + k_Align - 1) & ~size_t(k_Align - 1)));
		std::memcpy(m_UploadBytes.data() + offset, data, bytes);
		return static_cast<uint32_t>(offset);
	}

	GpuParticles::Pool* GpuParticles::Find(const ParticleSystem3DComponent& system) {
		const auto& token = system.GetGpuToken();
		if (!token || !EnsurePipelines()) return nullptr;
		Pool& pool = m_Pools[token.get()];
		if (pool.Owner.expired()) {
			pool = {};
			pool.Owner = token;
		}
		return &pool;
	}

	bool GpuParticles::Reserve(Pool& pool, uint32_t first, uint32_t count, uint32_t slots) {
		slots = std::bit_ceil(std::max(slots, k_MinSlots));
		if (pool.Slots >= slots) return true;
		using Usage = wgpu::BufferUsage;
		wgpu::Buffer particles = MakeBuffer(m_Device, uint64_t(slots) * k_ParticleBytes, Usage::Storage | Usage::CopyDst | Usage::CopySrc, "gpu-particles-pool");
		wgpu::Buffer keys = MakeBuffer(m_Device, uint64_t(slots) * 8, Usage::Storage, "gpu-particles-keys");
		wgpu::Buffer instances = MakeBuffer(m_Device, uint64_t(slots) * sizeof(ParticleInstance), Usage::Storage | Usage::Vertex, "gpu-particles-instances");
		if (!pool.Arguments) pool.Arguments = MakeBuffer(m_Device, 20, Usage::Storage | Usage::Indirect | Usage::CopyDst, "gpu-particles-draw");
		if (!pool.Lookup) pool.Lookup = MakeBuffer(m_Device, k_LookupBytes, Usage::Uniform | Usage::CopyDst, "gpu-particles-lookup");
		if (!particles || !keys || !instances || !pool.Arguments || !pool.Lookup) {
			Disable("a particle buffer could not be created");
			return false;
		}
		// The ring wraps elsewhere in the larger pool.
		if (pool.Particles) {
			count = std::min(count, pool.Slots);
			while (count > 0) {
				const uint32_t from = first & (pool.Slots - 1), to = first & (slots - 1);
				const uint32_t run = std::min({ count, pool.Slots - from, slots - to });
				m_Copies.push_back({ pool.Particles, particles, uint64_t(from) * k_ParticleBytes, uint64_t(to) * k_ParticleBytes, uint64_t(run) * k_ParticleBytes });
				first += run;
				count -= run;
			}
		}
		pool.Particles = std::move(particles);
		pool.Keys = std::move(keys);
		pool.Instances = std::move(instances);
		pool.Slots = slots;
		pool.StepGroup = pool.ViewGroup = pool.SortGroup = nullptr;
		return true;
	}

	bool GpuParticles::Advance(const ParticleSystem3DComponent& system) {
		const auto steps = system.GetGpuSteps();
		if (steps.empty()) return true;
		Pool* pool = Find(system);
		if (!pool) return false;
		uint32_t slots = 0;
		for (const ParticleGpuStep& step : steps) slots = std::max(slots, step.Range.y);
		const ParticleGpuStep& oldest = steps.front();
		const uint32_t survivors = oldest.Range.w != 0 ? oldest.Range.z - oldest.Range.x : oldest.Range.y;
		if (!Reserve(*pool, oldest.Range.x, survivors, slots)) return false;
		for (ParticleGpuStep step : steps) {
			step.Flags.x = pool->Slots - 1;
			m_Jobs.push_back({ pool, Push(&step, sizeof(step)), step.Range.y, 0, true });
		}
		system.ClearGpuSteps();
		return true;
	}

	void GpuParticles::UpdateLookup(Pool& pool, const ParticleSystem3DComponent& system) {
		if (pool.LookupValid && SameCurve(pool.Scale, system.ScaleOverLifetime) && SameGradient(pool.Color, system.ColorOverLifetime)) return;
		pool.Scale = system.ScaleOverLifetime;
		pool.Color = system.ColorOverLifetime;
		pool.LookupValid = true;
		std::array<float, k_LookupBytes / sizeof(float)> values{};
		for (uint32_t i = 0; i < k_LookupSamples; ++i) {
			const float t = static_cast<float>(i) / (k_LookupSamples - 1);
			const Color color = pool.Color.Evaluate(t);
			float* out = values.data() + i * 4;
			out[0] = color.r; out[1] = color.g; out[2] = color.b; out[3] = color.a;
			values[k_LookupSamples * 4 + i] = pool.Scale.Evaluate(t);
		}
		m_Device.GetQueue().WriteBuffer(pool.Lookup, 0, values.data(), k_LookupBytes);
	}

	bool GpuParticles::Show(const ParticleSystem3DComponent& system, View view, uint32_t indexCount, Draw& out) {
		const uint32_t count = system.GetGpuSpan();
		if (count == 0) return false;
		Pool* pool = Find(system);
		// Without a pool (a new renderer) the old particles are gone; new ones appear with the next update.
		if (!pool || pool->Slots < count) return false;
		UpdateLookup(*pool, system);
		const uint32_t sorted = system.BlendMode == ParticleBlendMode3D::Alpha ? std::bit_ceil(std::max(count, k_MinSlots)) : 0;
		view.Range = { system.GetGpuFirst(), count, pool->Slots - 1, sorted };
		view.Flags.x |= (system.ScaleOverLifetimeEnabled ? View::Scale : 0u) | (system.ColorOverLifetimeEnabled ? View::Color : 0u);
		m_Jobs.push_back({ pool, Push(&view, sizeof(view)), count, sorted, false });
		// vertex or index count, instance count (counted by the cull pass), offsets
		const uint32_t arguments[5] = { indexCount ? indexCount : 6u, 0, 0, 0, 0 };
		m_Device.GetQueue().WriteBuffer(pool->Arguments, 0, arguments, sizeof(arguments));
		out = { pool->Instances, pool->Arguments };
		return true;
	}

	bool GpuParticles::EnsureGroups(Pool& pool) {
		if (pool.StepGroup && pool.GroupUpload.Get() == m_Upload.Get()) return true;
		auto group = [&](const wgpu::BindGroupLayout& layout, std::initializer_list<std::pair<wgpu::Buffer, uint64_t>> buffers, const char* label) {
			std::array<wgpu::BindGroupEntry, 6> entries{};
			uint32_t i = 0;
			for (const auto& [buffer, size] : buffers) {
				entries[i].binding = i;
				entries[i].buffer = buffer;
				entries[i++].size = size;
			}
			wgpu::BindGroupDescriptor desc{};
			desc.layout = layout;
			desc.entries = entries.data();
			desc.entryCount = i;
			desc.label = label;
			return m_Device.CreateBindGroup(&desc);
		};
		const uint64_t particles = uint64_t(pool.Slots) * k_ParticleBytes, keys = uint64_t(pool.Slots) * 8;
		pool.StepGroup = group(m_StepLayout, { { m_Upload, sizeof(ParticleGpuStep) }, { pool.Particles, particles } }, "gpu-particles-step");
		pool.SortGroup = group(m_SortLayout, { { m_SortLevels, 16 }, { pool.Keys, keys } }, "gpu-particles-sort");
		pool.ViewGroup = group(m_ViewLayout, { { m_Upload, sizeof(View) }, { pool.Lookup, k_LookupBytes }, { pool.Particles, particles }, { pool.Keys, keys },
			{ pool.Arguments, 20 }, { pool.Instances, uint64_t(pool.Slots) * sizeof(ParticleInstance) } }, "gpu-particles-view");
		pool.GroupUpload = m_Upload;
		return pool.StepGroup && pool.SortGroup && pool.ViewGroup;
	}

	void GpuParticles::Execute(wgpu::CommandEncoder encoder) {
		if (m_Jobs.empty()) return;
		FUNKE_PROFILE_SCOPE("Renderer3D.GpuParticles");
		if (!EnsureBuffer(m_Device, m_Upload, m_UploadCapacity, m_UploadBytes.size(), wgpu::BufferUsage::Uniform, "gpu-particles-uniforms")) {
			Disable("the update buffer could not be created");
			return;
		}
		m_Device.GetQueue().WriteBuffer(m_Upload, 0, m_UploadBytes.data(), m_UploadBytes.size());
		m_SubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
		for (const Copy& copy : m_Copies) encoder.CopyBufferToBuffer(copy.From, copy.FromOffset, copy.To, copy.ToOffset, copy.Bytes);

		wgpu::ComputePassDescriptor desc{};
		desc.label = "renderer3d-gpu-particles";
		GpuPassTrace trace(encoder, desc);
		wgpu::ComputePassEncoder pass = encoder.BeginComputePass(&desc);
		auto run = [&](const wgpu::ComputePipeline& pipeline, const wgpu::BindGroup& group, uint32_t offset, uint32_t groups) {
			pass.SetPipeline(pipeline);
			pass.SetBindGroup(0, group, 1, &offset);
			pass.DispatchWorkgroups(groups);
		};
		for (const Job& job : m_Jobs) {
			Pool& pool = *job.Target;
			if (!EnsureGroups(pool)) continue;
			if (job.Step) {
				run(m_Simulate, pool.StepGroup, job.Offset, (job.Count + 63) / 64);
				continue;
			}
			run(m_Cull, pool.ViewGroup, job.Offset, (std::max(job.Count, job.Sorted) + 63) / 64);
			if (job.Sorted) {
				run(m_SortLocal, pool.SortGroup, 0, job.Sorted / 256);
				for (uint32_t size = 512, level = 9; size <= job.Sorted; size *= 2, ++level) {
					run(m_SortFlip, pool.SortGroup, level * k_Align, job.Sorted / 256);
					for (uint32_t inner = level - 1; inner > 8; --inner) run(m_SortDisperse, pool.SortGroup, inner * k_Align, job.Sorted / 256);
					run(m_SortMerge, pool.SortGroup, 0, job.Sorted / 256);
				}
			}
			run(m_Build, pool.ViewGroup, job.Offset, (job.Count + 63) / 64);
		}
		pass.End();
		trace.Resolve();
		m_Jobs.clear();
		m_Copies.clear();
	}

	bool GpuParticles::Read(const ParticleSystem3DComponent& system, std::vector<ParticleSystem3DComponent::Particle>& out) {
		out.clear();
#if defined(FNK_PLATFORM_WEB)
		(void)system;
		return false;
#else
		const auto it = m_Pools.find(system.GetGpuToken().get());
		if (it == m_Pools.end() || !it->second.Particles) return false;
		const Pool& pool = it->second;
		WebGPUBackend::FlushCommands();
		const uint64_t bytes = uint64_t(pool.Slots) * k_ParticleBytes;
		wgpu::Buffer staging = MakeBuffer(m_Device, bytes, wgpu::BufferUsage::MapRead | wgpu::BufferUsage::CopyDst, "gpu-particles-read");
		if (!staging) return false;
		wgpu::CommandEncoder encoder = m_Device.CreateCommandEncoder();
		encoder.CopyBufferToBuffer(pool.Particles, 0, staging, 0, bytes);
		const wgpu::CommandBuffer commands = encoder.Finish();
		m_Device.GetQueue().Submit(1, &commands);
		bool mapped = false;
		wgpu::FutureWaitInfo wait{ staging.MapAsync(wgpu::MapMode::Read, 0, bytes, wgpu::CallbackMode::WaitAnyOnly,
			[&mapped](wgpu::MapAsyncStatus status, wgpu::StringView) { mapped = status == wgpu::MapAsyncStatus::Success; }) };
		WebGPUBackend::GetInstance().WaitAny(1, &wait, UINT64_MAX);
		const auto* data = mapped ? static_cast<const float*>(staging.GetConstMappedRange(0, bytes)) : nullptr;
		if (!data) return false;
		for (uint32_t i = 0; i < system.GetGpuSpan(); ++i) {
			const float* p = data + size_t((system.GetGpuFirst() + i) & (pool.Slots - 1)) * (k_ParticleBytes / sizeof(float));
			if (p[3] <= 0.0f) continue;
			auto& particle = out.emplace_back();
			particle.Position = { p[0], p[1], p[2] };
			particle.LifeTime = p[3];
			particle.Velocity = { p[4], p[5], p[6] };
			particle.StartLifeTime = p[7];
			particle.Color = particle.StartColor = Color(p[8], p[9], p[10], p[11]);
			particle.Size = particle.StartSize = p[12];
			particle.Rotation = p[13];
			particle.AngularVelocity = p[14];
			const float age = std::clamp(1.0f - particle.LifeTime / particle.StartLifeTime, 0.0f, 1.0f);
			if (system.ScaleOverLifetimeEnabled) particle.Size *= system.ScaleOverLifetime.Evaluate(age);
			if (system.ColorOverLifetimeEnabled) particle.Color = particle.StartColor * system.ColorOverLifetime.Evaluate(age);
		}
		staging.Unmap();
		return true;
#endif
	}
}
