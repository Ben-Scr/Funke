#include "pch.hpp"
#include "Graphics/ComputeShader.hpp"

#include "Core/Time.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Backend/WebValidation.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace Funke {
	namespace {
		constexpr const char* k_ComputePrelude = R"WGSL(
struct FnkComputeGlobals {
	time: f32,
	deltaTime: f32,
	frame: f32,
	fnk_pad0: f32,
};

@group(0) @binding(0) var<uniform> globals: FnkComputeGlobals;

fn srgbToLinear(c: vec3<f32>) -> vec3<f32> {
	let x = max(c, vec3<f32>(0.0));
	let lo = x / 12.92;
	let hi = pow((x + vec3<f32>(0.055)) / 1.055, vec3<f32>(2.4));
	return select(hi, lo, x <= vec3<f32>(0.04045));
}

fn linearToSrgb(c: vec3<f32>) -> vec3<f32> {
	let x = max(c, vec3<f32>(0.0));
	let lo = x * 12.92;
	let hi = 1.055 * pow(x, vec3<f32>(1.0 / 2.4)) - vec3<f32>(0.055);
	return select(hi, lo, x <= vec3<f32>(0.0031308));
}
)WGSL";

		struct ComputeGlobals {
			float Time = 0.0f;
			float DeltaTime = 0.0f;
			float Frame = 0.0f;
			float Padding = 0.0f;
		};

		// Above this, a script dispatches without frames being rendered (minimized, paused engine): drop, don't grow.
		constexpr size_t k_MaxPendingDispatches = 4096;

		bool IsIdentifierChar(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

		int LineAt(std::string_view text, size_t offset) {
			return 1 + static_cast<int>(std::count(text.begin(), text.begin() + static_cast<std::ptrdiff_t>(std::min(offset, text.size())), '\n'));
		}

		std::string FromStringView(wgpu::StringView view) {
			if (!view.data) return {};
			return std::string(view.data, view.length == WGPU_STRLEN ? std::strlen(view.data) : view.length);
		}

		wgpu::TextureFormat ToWgpuFormat(StorageTextureFormat format) {
			switch (format) {
				case StorageTextureFormat::R32Float: return wgpu::TextureFormat::R32Float;
				case StorageTextureFormat::Rgba16Float: return wgpu::TextureFormat::RGBA16Float;
				case StorageTextureFormat::Rgba32Float: return wgpu::TextureFormat::RGBA32Float;
			}
			return wgpu::TextureFormat::RGBA16Float;
		}

		wgpu::StorageTextureAccess ToWgpuAccess(StorageAccess access) {
			switch (access) {
				case StorageAccess::Read: return wgpu::StorageTextureAccess::ReadOnly;
				case StorageAccess::Write: return wgpu::StorageTextureAccess::WriteOnly;
				case StorageAccess::ReadWrite: return wgpu::StorageTextureAccess::ReadWrite;
			}
			return wgpu::StorageTextureAccess::WriteOnly;
		}

		const char* WgslAccess(StorageAccess access) {
			switch (access) {
				case StorageAccess::Read: return "read";
				case StorageAccess::Write: return "write";
				case StorageAccess::ReadWrite: return "read_write";
			}
			return "write";
		}

		bool IsStorage(ShaderPropertyType type) {
			return type == ShaderPropertyType::StorageTexture || type == ShaderPropertyType::StorageBuffer;
		}

#if !defined(FNK_PLATFORM_WEB)
		// Runs work inside a validation error scope and returns the message, empty when it succeeded.
		template <typename Work>
		std::string CaptureValidationError(const wgpu::Instance& instance, const wgpu::Device& device, Work&& work) {
			device.PushErrorScope(wgpu::ErrorFilter::Validation);
			work();
			std::string error;
			wgpu::Future future = device.PopErrorScope(wgpu::CallbackMode::WaitAnyOnly,
				[&error](wgpu::PopErrorScopeStatus status, wgpu::ErrorType type, wgpu::StringView message) {
					if (status == wgpu::PopErrorScopeStatus::Success && type != wgpu::ErrorType::NoError) {
						error = FromStringView(message);
						if (error.empty()) error = "validation error";
					}
				});
			if (instance) {
				wgpu::FutureWaitInfo wait{ future };
				instance.WaitAny(1, &wait, UINT64_MAX);
			}
			return error;
		}
#endif

		// Group 0 of a Compute shader, in ComposeComputeShader's binding order.
		wgpu::BindGroupLayout CreateComputeLayout(const wgpu::Device& device, const ShaderDescription& description) {
			std::vector<wgpu::BindGroupLayoutEntry> entries;
			const wgpu::ShaderStage stage = wgpu::ShaderStage::Compute;
			wgpu::BindGroupLayoutEntry& globals = entries.emplace_back();
			globals.binding = 0;
			globals.visibility = stage;
			globals.buffer.type = wgpu::BufferBindingType::Uniform;
			globals.buffer.minBindingSize = sizeof(ComputeGlobals);
			wgpu::BindGroupLayoutEntry& params = entries.emplace_back();
			params.binding = 1;
			params.visibility = stage;
			params.buffer.type = wgpu::BufferBindingType::Uniform;
			// Every dispatch reads its own slice of one per-frame buffer.
			params.buffer.hasDynamicOffset = true;
			for (const ShaderProperty& property : description.Properties) {
				if (property.Type == ShaderPropertyType::Texture) {
					wgpu::BindGroupLayoutEntry& texture = entries.emplace_back();
					texture.binding = k_CustomShaderFirstTextureBinding + property.TextureSlot * 2;
					texture.visibility = stage;
					texture.texture.sampleType = wgpu::TextureSampleType::Float;
					texture.texture.viewDimension = wgpu::TextureViewDimension::e2D;
					wgpu::BindGroupLayoutEntry& sampler = entries.emplace_back();
					sampler.binding = texture.binding + 1;
					sampler.visibility = stage;
					sampler.sampler.type = wgpu::SamplerBindingType::Filtering;
				}
				else if (property.Type == ShaderPropertyType::StorageTexture) {
					wgpu::BindGroupLayoutEntry& texture = entries.emplace_back();
					texture.binding = k_CustomShaderFirstStorageBinding + property.StorageSlot * 2;
					texture.visibility = stage;
					texture.storageTexture.access = ToWgpuAccess(property.Access);
					texture.storageTexture.format = ToWgpuFormat(property.StorageFormat);
					texture.storageTexture.viewDimension = wgpu::TextureViewDimension::e2D;
				}
				else if (property.Type == ShaderPropertyType::StorageBuffer) {
					wgpu::BindGroupLayoutEntry& buffer = entries.emplace_back();
					buffer.binding = k_CustomShaderFirstStorageBinding + property.StorageSlot * 2;
					buffer.visibility = stage;
					buffer.buffer.type = property.Access == StorageAccess::Read
						? wgpu::BufferBindingType::ReadOnlyStorage : wgpu::BufferBindingType::Storage;
				}
			}
			wgpu::BindGroupLayoutDescriptor desc{};
			desc.entryCount = entries.size();
			desc.entries = entries.data();
			desc.label = "compute-shader-bgl";
			return device.CreateBindGroupLayout(&desc);
		}

		wgpu::ComputePipeline CreateComputePipeline(const wgpu::Device& device, const wgpu::PipelineLayout& layout,
			const wgpu::ShaderModule& module, const std::string& kernel) {
			wgpu::ComputePipelineDescriptor desc{};
			desc.label = "compute-shader";
			desc.layout = layout;
			desc.compute.module = module;
			desc.compute.entryPoint = kernel.c_str();
			return device.CreateComputePipeline(&desc);
		}

		wgpu::PipelineLayout CreatePipelineLayout(const wgpu::Device& device, const wgpu::BindGroupLayout& layout) {
			wgpu::PipelineLayoutDescriptor desc{};
			desc.bindGroupLayoutCount = 1;
			desc.bindGroupLayouts = &layout;
			desc.label = "compute-shader-layout";
			return device.CreatePipelineLayout(&desc);
		}

		struct TextureResource {
			wgpu::Texture Texture;
			wgpu::TextureView View;
			uint32_t Width = 0;
			uint32_t Height = 0;
			StorageTextureFormat Format = StorageTextureFormat::Rgba16Float;
		};

		struct BufferResource {
			wgpu::Buffer Buffer;
			uint64_t Size = 0;
			uint32_t Count = 0;
			uint32_t Stride = 0;
		};

		struct InstanceState {
			uint64_t ShaderGuid = 0;
			// Only Properties is used: the compute parameters share the material property storage and packing.
			Material Values;
			std::unordered_set<std::string> Reported;
		};

		struct PendingDispatch {
			uint64_t ShaderGuid = 0;
			uint64_t ProgramId = 0;
			std::string Kernel;
			uint32_t Groups[3] = { 1, 1, 1 };
			std::vector<uint8_t> Params;
			// Resource bindings; they hold the views and buffers alive until the pass is recorded.
			std::vector<wgpu::BindGroupEntry> Entries;
		};

		struct State {
			std::unordered_map<uint64_t, TextureResource> Textures;
			std::unordered_map<uint64_t, BufferResource> Buffers;
			std::unordered_map<uint64_t, InstanceState> Instances;
			uint64_t NextId = 1;
			std::vector<PendingDispatch> Pending;
			uint32_t LastFlushCount = 0;
			uint64_t LastFlushSerial = UINT64_MAX;
			bool LoggedDrop = false;

			bool LimitsQueried = false;
			ComputeLimits Limits;
			uint32_t UniformAlignment = 256;

			std::unordered_map<uint32_t, wgpu::BindGroupLayout> Layouts;
			std::unordered_map<uint32_t, wgpu::PipelineLayout> PipelineLayouts;
			std::unordered_map<std::string, wgpu::ComputePipeline> Pipelines;
			std::unordered_set<std::string> FailedPipelines;
#if defined(FNK_PLATFORM_WEB)
			std::unordered_map<std::string, std::shared_ptr<WebValidation>> Validating;
#endif
			wgpu::Buffer Globals;
			wgpu::Buffer ParamRing;
			uint64_t ParamRingSize = 0;
			std::vector<uint8_t> ParamScratch;
			wgpu::TextureView Placeholders[3];
			wgpu::Buffer PlaceholderBuffer;
			std::unordered_map<uint64_t, TextureHandle> SampledTextures;
			uint64_t DefaultTextures[4] = {};
		};

		State& S() {
			static State s_State;
			return s_State;
		}

		bool EnsureLimits() {
			State& s = S();
			if (s.LimitsQueried) return true;
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return false;
			wgpu::Limits limits{};
			if (device.GetLimits(&limits) != wgpu::Status::Success) return false;
			s.Limits = ComputeLimits::FromDevice(limits);
			s.UniformAlignment = std::max(limits.minUniformBufferOffsetAlignment, 16u);
			s.LimitsQueried = true;
			return true;
		}

		std::string ShaderName(uint64_t guid) {
			std::string path = CustomShaderLibrary::GetPath(guid);
			std::replace(path.begin(), path.end(), '\\', '/');
			const size_t assets = path.rfind("/Assets/");
			if (assets != std::string::npos) return path.substr(assets + 1);
			return path.empty() ? "compute shader " + std::to_string(guid) : path;
		}

		// Each problem of an instance is logged once, not every frame the script repeats the call.
		void ReportOnce(InstanceState& instance, const std::string& message) {
			if (instance.Reported.insert(message).second) FNK_ERROR_TAG("Compute", "{}: {}", ShaderName(instance.ShaderGuid), message);
		}

		TextureHandle ResolveSampledTexture(uint64_t guid, ShaderDefaultTexture fallback) {
			State& s = S();
			if (guid != 0) {
				TextureHandle& handle = s.SampledTextures[guid];
				if (!TextureManager::IsValid(handle)) handle = TextureManager::LoadTextureByUUID(guid, Filter::Bilinear, Wrap::Repeat, Wrap::Repeat);
				if (TextureManager::IsValid(handle)) return handle;
			}
			if (fallback == ShaderDefaultTexture::White) return TextureManager::GetDefaultTexture(DefaultTexture::Pixel);
			uint64_t& runtime = s.DefaultTextures[static_cast<size_t>(fallback)];
			if (runtime == 0) {
				uint8_t rgba[4] = { 0, 0, 0, 255 };
				if (fallback == ShaderDefaultTexture::Gray) rgba[0] = rgba[1] = rgba[2] = 128;
				if (fallback == ShaderDefaultTexture::Normal) { rgba[0] = 128; rgba[1] = 128; rgba[2] = 255; }
				runtime = TextureManager::CreateRuntimeTexture(1, 1, rgba, Filter::Bilinear, Wrap::Repeat, Wrap::Repeat);
			}
			const TextureHandle handle = runtime != 0 ? TextureManager::LoadTextureByUUID(runtime, Filter::Bilinear, Wrap::Repeat, Wrap::Repeat) : TextureHandle{};
			return TextureManager::IsValid(handle) ? handle : TextureManager::GetDefaultTexture(DefaultTexture::Pixel);
		}

		wgpu::BindGroupLayout GetLayout(const ShaderDescription& description) {
			State& s = S();
			const uint32_t key = description.GetLayoutKey();
			if (auto it = s.Layouts.find(key); it != s.Layouts.end()) return it->second;
			wgpu::BindGroupLayout layout = CreateComputeLayout(WebGPUBackend::GetDevice(), description);
			if (layout) s.Layouts.emplace(key, layout);
			return layout;
		}

		wgpu::ComputePipeline GetPipeline(const CustomShaderProgram& program, const std::string& kernel) {
			State& s = S();
			const std::string key = std::to_string(program.Id) + ":" + kernel;
#if defined(FNK_PLATFORM_WEB)
			if (auto it = s.Validating.find(key); it != s.Validating.end()) {
				if (!it->second->Complete) return nullptr;
				if (!it->second->Error.empty()) {
					FNK_ERROR_TAG("Compute", "{}: kernel '{}': {}", ShaderName(program.Guid), kernel, it->second->Error);
					s.FailedPipelines.insert(key);
					s.Pipelines.erase(key);
				}
				s.Validating.erase(it);
			}
#endif
			if (auto it = s.Pipelines.find(key); it != s.Pipelines.end()) return it->second;
			if (s.FailedPipelines.count(key)) return nullptr;
			const wgpu::Device device = WebGPUBackend::GetDevice();
			const wgpu::BindGroupLayout layout = GetLayout(program.Description);
			if (!layout) return nullptr;
			wgpu::PipelineLayout& pipelineLayout = s.PipelineLayouts[program.Description.GetLayoutKey()];
			if (!pipelineLayout) pipelineLayout = CreatePipelineLayout(device, layout);
#if defined(FNK_PLATFORM_WEB)
			device.PushErrorScope(wgpu::ErrorFilter::Validation);
			s.Pipelines.emplace(key, CreateComputePipeline(device, pipelineLayout, program.Module, kernel));
			s.Validating.emplace(key, WebValidation::End(device));
			return nullptr;
#else
			wgpu::ComputePipeline pipeline;
			const std::string error = CaptureValidationError(WebGPUBackend::GetInstance(), device,
				[&] { pipeline = CreateComputePipeline(device, pipelineLayout, program.Module, kernel); });
			if (!pipeline || !error.empty()) {
				FNK_ERROR_TAG("Compute", "{}: kernel '{}' could not be created: {}", ShaderName(program.Guid), kernel,
					error.empty() ? "unknown error" : error);
				s.FailedPipelines.insert(key);
				return nullptr;
			}
			s.Pipelines.emplace(key, pipeline);
			return pipeline;
#endif
		}

		uint64_t AlignUp(uint64_t value, uint64_t alignment) {
			return (value + alignment - 1) / alignment * alignment;
		}
	}

	ComputeLimits ComputeLimits::FromDevice(const wgpu::Limits& limits) {
		ComputeLimits result;
		result.MaxWorkgroupSizeX = limits.maxComputeWorkgroupSizeX;
		result.MaxWorkgroupSizeY = limits.maxComputeWorkgroupSizeY;
		result.MaxWorkgroupSizeZ = limits.maxComputeWorkgroupSizeZ;
		result.MaxInvocationsPerWorkgroup = limits.maxComputeInvocationsPerWorkgroup;
		result.MaxWorkgroupsPerDimension = limits.maxComputeWorkgroupsPerDimension;
		result.MaxStorageTexturesPerStage = limits.maxStorageTexturesPerShaderStage;
		// The slot the light probe volumes take on top is not for user shaders.
		result.MaxStorageBuffersPerStage = limits.maxStorageBuffersPerShaderStage - (WebGPUBackend::UsesStorageLightVolumes() ? 1u : 0u);
		result.MaxStorageBufferBindingSize = limits.maxStorageBufferBindingSize;
		result.MaxTextureDimension2D = limits.maxTextureDimension2D;
		result.MaxSampledTexturesPerStage = limits.maxSampledTexturesPerShaderStage;
		result.MaxSamplersPerStage = limits.maxSamplersPerShaderStage;
		return result;
	}

	uint32_t GetStorageElementSize(std::string_view type) {
		static const std::unordered_map<std::string_view, uint32_t> s_Sizes = {
			{ "f32", 4 }, { "i32", 4 }, { "u32", 4 },
			{ "vec2<f32>", 8 }, { "vec2<i32>", 8 }, { "vec2<u32>", 8 }, { "vec2f", 8 }, { "vec2i", 8 }, { "vec2u", 8 },
			// array<vec3<T>> has a 16-byte stride.
			{ "vec3<f32>", 16 }, { "vec3<i32>", 16 }, { "vec3<u32>", 16 }, { "vec3f", 16 }, { "vec3i", 16 }, { "vec3u", 16 },
			{ "vec4<f32>", 16 }, { "vec4<i32>", 16 }, { "vec4<u32>", 16 }, { "vec4f", 16 }, { "vec4i", 16 }, { "vec4u", 16 },
			{ "mat2x2<f32>", 16 }, { "mat2x2f", 16 }, { "mat3x3<f32>", 48 }, { "mat3x3f", 48 }, { "mat4x4<f32>", 64 }, { "mat4x4f", 64 },
		};
		const auto it = s_Sizes.find(type);
		return it != s_Sizes.end() ? it->second : 0;
	}

	const char* StorageTextureFormatToString(StorageTextureFormat format) {
		switch (format) {
			case StorageTextureFormat::R32Float: return "r32float";
			case StorageTextureFormat::Rgba16Float: return "rgba16float";
			case StorageTextureFormat::Rgba32Float: return "rgba32float";
		}
		return "rgba16float";
	}

	const char* StorageAccessToString(StorageAccess access) {
		return WgslAccess(access);
	}

	void ParseComputeKernels(std::string_view code, ShaderParseResult& result) {
		auto error = [&](int line, std::string message) { result.Diagnostics.push_back({ line, std::move(message), true }); };
		ShaderDescription& description = result.Description;
		size_t pos = 0;
		while ((pos = code.find("@compute", pos)) != std::string_view::npos) {
			const size_t end = pos + 8;
			if (end < code.size() && IsIdentifierChar(code[end])) { pos = end; continue; }
			// The attributes of this function: from the previous declaration's end to its `fn`.
			size_t fnPos = end;
			while ((fnPos = code.find("fn", fnPos)) != std::string_view::npos) {
				const bool token = !IsIdentifierChar(code[fnPos - 1]) && fnPos + 2 < code.size() && std::isspace(static_cast<unsigned char>(code[fnPos + 2]));
				if (token) break;
				fnPos += 2;
			}
			const int line = LineAt(code, pos);
			if (fnPos == std::string_view::npos) {
				error(line, "@compute must be followed by a function");
				break;
			}
			size_t spanStart = code.find_last_of(";}", pos);
			spanStart = spanStart == std::string_view::npos ? 0 : spanStart + 1;
			const std::string_view attributes = code.substr(spanStart, fnPos - spanStart);

			size_t nameBegin = fnPos + 2;
			while (nameBegin < code.size() && std::isspace(static_cast<unsigned char>(code[nameBegin]))) ++nameBegin;
			size_t nameEnd = nameBegin;
			while (nameEnd < code.size() && IsIdentifierChar(code[nameEnd])) ++nameEnd;
			ComputeKernel kernel;
			kernel.Name = std::string(code.substr(nameBegin, nameEnd - nameBegin));
			kernel.Line = line;
			pos = nameEnd;

			const size_t sizePos = attributes.find("@workgroup_size");
			const size_t open = sizePos == std::string_view::npos ? std::string_view::npos : attributes.find('(', sizePos);
			const size_t close = open == std::string_view::npos ? std::string_view::npos : attributes.find(')', open);
			if (close == std::string_view::npos) {
				error(line, "kernel '" + kernel.Name + "' needs @workgroup_size(x[, y[, z]])");
				continue;
			}
			std::string_view arguments = attributes.substr(open + 1, close - open - 1);
			int index = 0;
			bool valid = true;
			while (valid) {
				const size_t comma = arguments.find(',');
				std::string_view argument = StringHelper::TrimView(arguments.substr(0, comma));
				if (!argument.empty() && (argument.back() == 'u' || argument.back() == 'i')) argument.remove_suffix(1);
				uint32_t value = 0;
				const auto parsed = std::from_chars(argument.data(), argument.data() + argument.size(), value);
				if (argument.empty() && comma == std::string_view::npos && index > 0) break;
				if (index >= 3 || parsed.ec != std::errc() || parsed.ptr != argument.data() + argument.size() || value == 0) {
					error(line, "@workgroup_size of '" + kernel.Name + "' must be 1 to 3 positive integer literals, e.g. @workgroup_size(8, 8, 1)");
					valid = false;
					break;
				}
				kernel.WorkgroupSize[index++] = value;
				if (comma == std::string_view::npos) break;
				arguments.remove_prefix(comma + 1);
			}
			if (valid) description.Kernels.push_back(std::move(kernel));
		}
		if (description.Kernels.empty() && !result.HasErrors()) {
			error(0, "a Compute shader needs an entry point: `@compute @workgroup_size(8, 8, 1) fn main(@builtin(global_invocation_id) id: vec3<u32>) { ... }`");
		}
		// Portable limits first: a shader that only runs on big desktop GPUs is reported where it is written.
		const auto limits = ValidateComputeLimits(description, ComputeLimits{});
		result.Diagnostics.insert(result.Diagnostics.end(), limits.begin(), limits.end());
	}

	std::vector<ShaderDiagnostic> ValidateComputeLimits(const ShaderDescription& description, const ComputeLimits& limits) {
		std::vector<ShaderDiagnostic> diagnostics;
		auto error = [&](int line, std::string message) { diagnostics.push_back({ line, std::move(message), true }); };
		const bool compute = description.Target == ShaderTarget::Compute;
		if (compute) {
			for (const ComputeKernel& kernel : description.Kernels) {
				const uint32_t* size = kernel.WorkgroupSize;
				const uint64_t invocations = static_cast<uint64_t>(size[0]) * size[1] * size[2];
				if (size[0] > limits.MaxWorkgroupSizeX || size[1] > limits.MaxWorkgroupSizeY || size[2] > limits.MaxWorkgroupSizeZ
					|| invocations > limits.MaxInvocationsPerWorkgroup) {
					error(kernel.Line, "@workgroup_size(" + std::to_string(size[0]) + ", " + std::to_string(size[1]) + ", " + std::to_string(size[2])
						+ ") of '" + kernel.Name + "' exceeds the limit of " + std::to_string(limits.MaxWorkgroupSizeX) + " x "
						+ std::to_string(limits.MaxWorkgroupSizeY) + " x " + std::to_string(limits.MaxWorkgroupSizeZ) + " and "
						+ std::to_string(limits.MaxInvocationsPerWorkgroup) + " invocations per workgroup");
				}
			}
		}
		auto lineOfStorage = [&](ShaderPropertyType type, uint32_t index) {
			uint32_t seen = 0;
			for (const ShaderProperty& property : description.Properties) {
				if (property.Type == type && seen++ == index) return property.Line;
			}
			return 0;
		};
		if (compute && description.StorageTextureCount > limits.MaxStorageTexturesPerStage) {
			error(lineOfStorage(ShaderPropertyType::StorageTexture, limits.MaxStorageTexturesPerStage), "a Compute shader can bind "
				+ std::to_string(limits.MaxStorageTexturesPerStage) + " storage textures on this device (found "
				+ std::to_string(description.StorageTextureCount) + ")");
		}
		if (description.StorageBufferCount > limits.MaxStorageBuffersPerStage) {
			error(lineOfStorage(ShaderPropertyType::StorageBuffer, limits.MaxStorageBuffersPerStage), std::string("a ")
				+ ShaderTargetToString(description.Target) + " shader can bind " + std::to_string(limits.MaxStorageBuffersPerStage)
				+ " storage buffers per stage on this device (found " + std::to_string(description.StorageBufferCount) + ")");
		}
		if (description.Target == ShaderTarget::Mesh3D && description.StorageTextureCount > 0) {
			// Sampled like texture properties, next to the shadow maps (and the scene inputs and the reflection).
			const uint32_t reservedTextures = 2 + (description.ReadsScene ? 3u : 0u) + (description.ReadsReflection ? 1u : 0u);
			const uint32_t reservedSamplers = 1 + (description.ReadsScene ? 1u : 0u) + (description.ReadsReflection ? 1u : 0u);
			const uint32_t textures = reservedTextures + description.TextureCount + description.StorageTextureCount;
			const uint32_t samplers = reservedSamplers + description.TextureCount + description.StorageTextureCount;
			if (textures > limits.MaxSampledTexturesPerStage || samplers > limits.MaxSamplersPerStage) {
				error(lineOfStorage(ShaderPropertyType::StorageTexture, 0), "texture and storageTexture properties need "
					+ std::to_string(textures) + " textures / " + std::to_string(samplers) + " samplers per stage with the engine's own; the device provides "
					+ std::to_string(limits.MaxSampledTexturesPerStage) + " / " + std::to_string(limits.MaxSamplersPerStage));
			}
		}
		return diagnostics;
	}

	ComposedShader ComposeComputeShader(const ShaderDescription& description, std::string_view userSource) {
		std::string prelude = "// Generated by Funke from a Compute shader; the user source follows the prelude verbatim.\n";
		prelude += k_ComputePrelude;
		prelude += "\nstruct ComputeParams {\n";
		bool anyValue = false;
		for (const ShaderProperty& property : description.Properties) {
			if (property.GetComponentCount() == 0) continue;
			const int components = property.GetComponentCount();
			prelude += "\t" + property.Name + ": " + (components == 1 ? "f32" : "vec" + std::to_string(components) + "<f32>") + ",\n";
			anyValue = true;
		}
		if (!anyValue) prelude += "\tfnk_unused: vec4<f32>,\n";
		prelude += "};\n\n@group(0) @binding(1) var<uniform> params: ComputeParams;\n";
		for (const ShaderProperty& property : description.Properties) {
			if (property.Type == ShaderPropertyType::Texture) {
				const uint32_t binding = k_CustomShaderFirstTextureBinding + property.TextureSlot * 2;
				prelude += "@group(0) @binding(" + std::to_string(binding) + ") var " + property.Name + ": texture_2d<f32>;\n";
				prelude += "@group(0) @binding(" + std::to_string(binding + 1) + ") var " + property.Name + "Sampler: sampler;\n";
			}
			else if (property.Type == ShaderPropertyType::StorageTexture) {
				const uint32_t binding = k_CustomShaderFirstStorageBinding + property.StorageSlot * 2;
				prelude += "@group(0) @binding(" + std::to_string(binding) + ") var " + property.Name + ": texture_storage_2d<"
					+ StorageTextureFormatToString(property.StorageFormat) + ", " + WgslAccess(property.Access) + ">;\n";
			}
			else if (property.Type == ShaderPropertyType::StorageBuffer) {
				const uint32_t binding = k_CustomShaderFirstStorageBinding + property.StorageSlot * 2;
				prelude += "@group(0) @binding(" + std::to_string(binding) + ") var<storage, " + WgslAccess(property.Access) + "> "
					+ property.Name + ": array<" + property.ElementType + ">;\n";
			}
		}
		prelude += "// ---- user source ----\n";

		ComposedShader composed;
		composed.UserLineOffset = static_cast<int>(std::count(prelude.begin(), prelude.end(), '\n'));
		composed.UserLineCount = static_cast<int>(std::count(userSource.begin(), userSource.end(), '\n')) + 1;
		composed.Wgsl.reserve(prelude.size() + userSource.size() + 2);
		composed.Wgsl += prelude;
		composed.Wgsl.append(userSource.data(), userSource.size());
		composed.Wgsl += "\n";
		return composed;
	}

	namespace ComputeShaders {
#if defined(FNK_PLATFORM_WEB)
		bool PrepareWebPipelines(const CustomShaderProgram& program) {
			for (const auto& kernel : program.Description.Kernels) GetPipeline(program, kernel.Name);
			return !S().Validating.empty();
		}
#endif
		uint64_t CreateStorageTexture(uint32_t width, uint32_t height, StorageTextureFormat format) {
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device || !EnsureLimits()) {
				FNK_ERROR_TAG("Compute", "RenderTexture: no GPU device");
				return 0;
			}
			State& s = S();
			if (width == 0 || height == 0 || width > s.Limits.MaxTextureDimension2D || height > s.Limits.MaxTextureDimension2D) {
				FNK_ERROR_TAG("Compute", "RenderTexture {}x{}: each side must be 1..{} on this device", width, height, s.Limits.MaxTextureDimension2D);
				return 0;
			}
			if (static_cast<int>(format) < 0 || static_cast<int>(format) > static_cast<int>(StorageTextureFormat::Rgba32Float)) {
				FNK_ERROR_TAG("Compute", "RenderTexture: unsupported format {} (R32Float, RGBA16Float, RGBA32Float)", static_cast<int>(format));
				return 0;
			}
			wgpu::TextureDescriptor desc{};
			desc.label = "compute-render-texture";
			desc.size = { width, height, 1 };
			desc.format = ToWgpuFormat(format);
			desc.usage = wgpu::TextureUsage::StorageBinding | wgpu::TextureUsage::TextureBinding
				| wgpu::TextureUsage::CopySrc | wgpu::TextureUsage::CopyDst;
			TextureResource resource;
			resource.Texture = device.CreateTexture(&desc);
			if (!resource.Texture) return 0;
			resource.View = resource.Texture.CreateView();
			resource.Width = width;
			resource.Height = height;
			resource.Format = format;
			const uint64_t id = s.NextId++;
			s.Textures.emplace(id, std::move(resource));
			return id;
		}

		uint64_t CreateStorageBuffer(uint32_t count, uint32_t stride) {
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device || !EnsureLimits()) {
				FNK_ERROR_TAG("Compute", "ComputeBuffer: no GPU device");
				return 0;
			}
			State& s = S();
			const uint64_t size = static_cast<uint64_t>(count) * stride;
			const uint64_t limit = std::min<uint64_t>(s.Limits.MaxStorageBufferBindingSize, WebGPUBackend::GetMaxBufferSize());
			if (count == 0 || stride == 0 || stride % 4 != 0 || size > limit) {
				FNK_ERROR_TAG("Compute", "ComputeBuffer({}, {}): count must be > 0, stride a multiple of 4 and the size at most {} bytes",
					count, stride, limit);
				return 0;
			}
			wgpu::BufferDescriptor desc{};
			desc.label = "compute-buffer";
			desc.size = size;
			desc.usage = wgpu::BufferUsage::Storage | wgpu::BufferUsage::CopyDst | wgpu::BufferUsage::CopySrc;
			BufferResource resource;
			resource.Buffer = device.CreateBuffer(&desc);
			if (!resource.Buffer) return 0;
			resource.Size = size;
			resource.Count = count;
			resource.Stride = stride;
			const uint64_t id = s.NextId++;
			s.Buffers.emplace(id, std::move(resource));
			return id;
		}

		void DestroyResource(uint64_t id) {
			State& s = S();
			s.Textures.erase(id);
			s.Buffers.erase(id);
		}

		bool GetStorageTextureInfo(uint64_t id, uint32_t& width, uint32_t& height, StorageTextureFormat& format) {
			const auto it = S().Textures.find(id);
			if (it == S().Textures.end()) return false;
			width = it->second.Width;
			height = it->second.Height;
			format = it->second.Format;
			return true;
		}

		bool GetStorageBufferInfo(uint64_t id, uint32_t& count, uint32_t& stride) {
			const auto it = S().Buffers.find(id);
			if (it == S().Buffers.end()) return false;
			count = it->second.Count;
			stride = it->second.Stride;
			return true;
		}

		bool WriteStorageBuffer(uint64_t id, const void* data, uint64_t bytes, uint64_t byteOffset) {
			const auto it = S().Buffers.find(id);
			if (it == S().Buffers.end() || (!data && bytes != 0)) return false;
			if (bytes % 4 != 0 || byteOffset % 4 != 0 || byteOffset + bytes > it->second.Size) {
				FNK_ERROR_TAG("Compute", "ComputeBuffer.SetData: {} bytes at offset {} do not fit the {}-byte buffer (sizes and offsets are multiples of 4)",
					bytes, byteOffset, it->second.Size);
				return false;
			}
			if (bytes != 0) WebGPUBackend::GetQueue().WriteBuffer(it->second.Buffer, byteOffset, data, bytes);
			return true;
		}

		uint64_t CreateInstance(uint64_t shaderGuid) {
			if (shaderGuid == 0) return 0;
			State& s = S();
			const uint64_t id = s.NextId++;
			s.Instances[id].ShaderGuid = shaderGuid;
			// Loads and parses now, so header errors reach the Console when the script starts.
			CustomShaderLibrary::GetDescription(shaderGuid);
			return id;
		}

		void DestroyInstance(uint64_t instance) {
			S().Instances.erase(instance);
		}

		bool SetProperty(uint64_t instanceId, std::string_view name, ShaderPropertyType type, const float* values, uint64_t resource) {
			State& s = S();
			const auto it = s.Instances.find(instanceId);
			if (it == s.Instances.end() || name.empty()) return false;
			InstanceState& instance = it->second;
			MaterialPropertyValue value;
			value.Type = type;
			if (values) value.Value = glm::vec4(values[0], values[1], values[2], values[3]);
			value.Texture = resource;
			const ShaderDescription* description = CustomShaderLibrary::GetDescription(instance.ShaderGuid);
			if (description) {
				const ShaderProperty* declared = description->FindProperty(name);
				if (!declared) {
					ReportOnce(instance, "no property '" + std::string(name) + "'");
					return false;
				}
				const bool declaredResource = declared->GetComponentCount() == 0;
				const bool givenResource = type == ShaderPropertyType::Texture || IsStorage(type);
				const bool numbersMatch = !declaredResource && !givenResource
					&& (declared->Type != ShaderPropertyType::Color || type == ShaderPropertyType::Vec4 || type == ShaderPropertyType::Color);
				if (!numbersMatch && !(declaredResource && declared->Type == type)) {
					ReportOnce(instance, "'" + std::string(name) + "' is a " + ShaderPropertyTypeToString(declared->Type)
						+ " property; it cannot take a " + ShaderPropertyTypeToString(type));
					return false;
				}
				if (declared->Type == ShaderPropertyType::StorageTexture && resource != 0) {
					const auto texture = s.Textures.find(resource);
					if (texture == s.Textures.end()) {
						ReportOnce(instance, "'" + std::string(name) + "': the RenderTexture was destroyed");
						return false;
					}
					if (texture->second.Format != declared->StorageFormat) {
						ReportOnce(instance, "'" + std::string(name) + "' is declared " + StorageTextureFormatToString(declared->StorageFormat)
							+ " but the RenderTexture is " + StorageTextureFormatToString(texture->second.Format));
						return false;
					}
				}
				if (declared->Type == ShaderPropertyType::StorageBuffer && resource != 0) {
					const auto buffer = s.Buffers.find(resource);
					if (buffer == s.Buffers.end()) {
						ReportOnce(instance, "'" + std::string(name) + "': the ComputeBuffer was destroyed");
						return false;
					}
					if (declared->ElementSize != 0 && buffer->second.Stride != declared->ElementSize) {
						ReportOnce(instance, "'" + std::string(name) + "' holds " + declared->ElementType + " (" + std::to_string(declared->ElementSize)
							+ " bytes) but the ComputeBuffer stride is " + std::to_string(buffer->second.Stride));
						return false;
					}
				}
				value.Type = declared->Type;
				if (declared->HasRange) value.Value = glm::clamp(value.Value, glm::vec4(declared->Min), glm::vec4(declared->Max));
			}
			instance.Values.Properties[std::string(name)] = value;
			return true;
		}

		bool GetKernelSize(uint64_t instanceId, std::string_view kernel, uint32_t outSize[3]) {
			const auto it = S().Instances.find(instanceId);
			if (it == S().Instances.end()) return false;
			const ShaderDescription* description = CustomShaderLibrary::GetDescription(it->second.ShaderGuid);
			const ComputeKernel* found = description ? description->FindKernel(kernel) : nullptr;
			if (!found) return false;
			std::copy_n(found->WorkgroupSize, 3, outSize);
			return true;
		}

		bool Dispatch(uint64_t instanceId, std::string_view kernelName, uint32_t x, uint32_t y, uint32_t z) {
			State& s = S();
			const auto it = s.Instances.find(instanceId);
			if (it == s.Instances.end()) return false;
			InstanceState& instance = it->second;
			if (!WebGPUBackend::IsInitialized() || WebGPUBackend::IsDeviceLost() || !EnsureLimits()) {
				ReportOnce(instance, "no GPU device; the dispatch is skipped");
				return false;
			}
			if (x == 0 || y == 0 || z == 0) return true;
			const CustomShaderProgram* program = CustomShaderGpu::GetProgram(instance.ShaderGuid, ShaderTarget::Compute);
			if (!program || program->IsFallback || program->Description.Target != ShaderTarget::Compute) {
				ReportOnce(instance, "not a compiled `// @target Compute` shader (see the errors above); nothing is dispatched");
				return false;
			}
			const ShaderDescription& description = program->Description;
			const ComputeKernel* kernel = description.FindKernel(kernelName);
			if (!kernel) {
				std::string names;
				for (const ComputeKernel& k : description.Kernels) names += (names.empty() ? "" : ", ") + k.Name;
				ReportOnce(instance, "no kernel '" + std::string(kernelName) + "' (kernels: " + names + ")");
				return false;
			}
#if defined(FNK_PLATFORM_WEB)
			if (!GetPipeline(*program, kernel->Name)) {
				ReportOnce(instance, "compute pipeline is not ready or failed validation");
				return false;
			}
#endif
			const uint32_t maxGroups = s.Limits.MaxWorkgroupsPerDimension;
			if (x > maxGroups || y > maxGroups || z > maxGroups) {
				ReportOnce(instance, "Dispatch(" + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z)
					+ ") exceeds " + std::to_string(maxGroups) + " workgroups per dimension");
				return false;
			}
			if (s.Pending.size() >= k_MaxPendingDispatches) {
				if (!s.LoggedDrop) FNK_WARN_TAG("Compute", "More than {} dispatches queued without a rendered frame; dropping new ones", k_MaxPendingDispatches);
				s.LoggedDrop = true;
				return false;
			}

			PendingDispatch dispatch;
			dispatch.ShaderGuid = instance.ShaderGuid;
			dispatch.ProgramId = program->Id;
			dispatch.Kernel = kernel->Name;
			dispatch.Groups[0] = x;
			dispatch.Groups[1] = y;
			dispatch.Groups[2] = z;
			PackMaterialProperties(instance.Values, description, dispatch.Params);
			struct Writable { const void* Handle; const ShaderProperty* Property; };
			std::vector<Writable> bound;
			for (const ShaderProperty& property : description.Properties) {
				const MaterialPropertyValue value = ResolveMaterialProperty(instance.Values, property);
				if (property.Type == ShaderPropertyType::Texture) {
					const TextureHandle handle = ResolveSampledTexture(value.Texture, property.DefaultTexture);
					Texture2D* texture = TextureManager::GetTexture(handle);
					const auto lookup = texture && texture->IsValid() ? WebGPUBackend::LookupTexture2D(texture->GetHandle()) : WebGPUBackend::TextureLookup{};
					if (!lookup.Valid || !lookup.View || !lookup.Sampler) {
						ReportOnce(instance, "texture '" + property.Name + "' is not loaded yet; the dispatch is skipped");
						return false;
					}
					wgpu::BindGroupEntry& view = dispatch.Entries.emplace_back();
					view.binding = k_CustomShaderFirstTextureBinding + property.TextureSlot * 2;
					view.textureView = lookup.View;
					wgpu::BindGroupEntry& sampler = dispatch.Entries.emplace_back();
					sampler.binding = view.binding + 1;
					sampler.sampler = lookup.Sampler;
					continue;
				}
				if (!IsStorage(property.Type)) continue;
				const uint32_t binding = k_CustomShaderFirstStorageBinding + property.StorageSlot * 2;
				const void* handle = nullptr;
				if (property.Type == ShaderPropertyType::StorageTexture) {
					const auto texture = s.Textures.find(value.Texture);
					if (texture == s.Textures.end() || texture->second.Format != property.StorageFormat) {
						ReportOnce(instance, "storageTexture '" + property.Name + "' has no " + StorageTextureFormatToString(property.StorageFormat)
							+ " RenderTexture (SetTexture); the dispatch is skipped");
						return false;
					}
					wgpu::BindGroupEntry& entry = dispatch.Entries.emplace_back();
					entry.binding = binding;
					entry.textureView = texture->second.View;
					handle = texture->second.Texture.Get();
				}
				else {
					const auto buffer = s.Buffers.find(value.Texture);
					if (buffer == s.Buffers.end() || (property.ElementSize != 0 && buffer->second.Stride != property.ElementSize)) {
						ReportOnce(instance, "buffer '" + property.Name + "' has no ComputeBuffer of " + property.ElementType
							+ " (SetBuffer); the dispatch is skipped");
						return false;
					}
					wgpu::BindGroupEntry& entry = dispatch.Entries.emplace_back();
					entry.binding = binding;
					entry.buffer = buffer->second.Buffer;
					entry.size = buffer->second.Size;
					handle = buffer->second.Buffer.Get();
				}
				// WebGPU rejects a resource that one binding writes while another binds it too; it would drop the frame.
				for (const Writable& other : bound) {
					if (other.Handle == handle && (other.Property->Access != StorageAccess::Read || property.Access != StorageAccess::Read)) {
						ReportOnce(instance, "'" + other.Property->Name + "' and '" + property.Name
							+ "' use the same resource while one writes it; use two (ping-pong); the dispatch is skipped");
						return false;
					}
				}
				bound.push_back({ handle, &property });
			}
			s.Pending.push_back(std::move(dispatch));
			return true;
		}

		size_t GetPendingCount() {
			return S().Pending.size();
		}

		uint32_t GetLastFlushCount() {
			return S().LastFlushCount;
		}

		void FlushPendingDispatches() {
			State& s = S();
			if (s.Pending.empty()) return;
			std::vector<PendingDispatch> pending;
			pending.swap(s.Pending);
			s.LoggedDrop = false;
			if (!WebGPUBackend::IsInitialized() || WebGPUBackend::IsDeviceLost() || !EnsureLimits()) return;
			FUNKE_PROFILE_SCOPE("ComputeShaders.Flush");
			const wgpu::Device device = WebGPUBackend::GetDevice();
			// The parameter buffer is rewritten per flush; a second flush before the submit would overwrite the first.
			if (s.LastFlushSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
			wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
			if (!encoder) return;

			if (!s.Globals) {
				wgpu::BufferDescriptor desc{};
				desc.label = "compute-globals";
				desc.size = sizeof(ComputeGlobals);
				desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
				s.Globals = device.CreateBuffer(&desc);
			}
			ComputeGlobals globals;
			globals.Time = Time::GetElapsedTime();
			globals.DeltaTime = Time::GetUnscaledDeltaTime();
			globals.Frame = static_cast<float>(Time::GetFrameCount());
			WebGPUBackend::GetQueue().WriteBuffer(s.Globals, 0, &globals, sizeof(globals));

			std::vector<uint64_t> offsets(pending.size());
			uint64_t total = 0;
			for (size_t i = 0; i < pending.size(); ++i) {
				offsets[i] = total;
				total = AlignUp(total + pending[i].Params.size(), s.UniformAlignment);
			}
			if (total > s.ParamRingSize) {
				wgpu::BufferDescriptor desc{};
				desc.label = "compute-params";
				desc.size = std::max<uint64_t>(AlignUp(total * 2, s.UniformAlignment), 4096);
				desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
				s.ParamRing = device.CreateBuffer(&desc);
				s.ParamRingSize = s.ParamRing ? desc.size : 0;
			}
			if (!s.ParamRing || !s.Globals) return;
			s.ParamScratch.assign(total, 0);
			for (size_t i = 0; i < pending.size(); ++i) {
				std::memcpy(s.ParamScratch.data() + offsets[i], pending[i].Params.data(), pending[i].Params.size());
			}
			WebGPUBackend::GetQueue().WriteBuffer(s.ParamRing, 0, s.ParamScratch.data(), total);

			wgpu::ComputePassDescriptor passDesc{};
			passDesc.label = "compute-shaders";
			GpuPassTrace trace(encoder, passDesc);
			wgpu::ComputePassEncoder pass = encoder.BeginComputePass(&passDesc);
			uint32_t recorded = 0;
			for (size_t i = 0; i < pending.size(); ++i) {
				PendingDispatch& dispatch = pending[i];
				const CustomShaderProgram* program = CustomShaderGpu::GetProgram(dispatch.ShaderGuid, ShaderTarget::Compute);
				// Recompiled between Dispatch and the flush: the recorded bindings may not fit the new version.
				if (!program || program->Id != dispatch.ProgramId) continue;
				const wgpu::ComputePipeline pipeline = GetPipeline(*program, dispatch.Kernel);
				const wgpu::BindGroupLayout layout = GetLayout(program->Description);
				if (!pipeline || !layout) continue;
				std::vector<wgpu::BindGroupEntry> entries(2);
				entries[0].binding = 0;
				entries[0].buffer = s.Globals;
				entries[0].size = sizeof(ComputeGlobals);
				entries[1].binding = 1;
				entries[1].buffer = s.ParamRing;
				entries[1].size = dispatch.Params.size();
				entries.insert(entries.end(), dispatch.Entries.begin(), dispatch.Entries.end());
				wgpu::BindGroupDescriptor groupDesc{};
				groupDesc.label = "compute-shader-bg";
				groupDesc.layout = layout;
				groupDesc.entryCount = entries.size();
				groupDesc.entries = entries.data();
				const wgpu::BindGroup group = device.CreateBindGroup(&groupDesc);
				if (!group) continue;
				const uint32_t offset = static_cast<uint32_t>(offsets[i]);
				pass.SetPipeline(pipeline);
				pass.SetBindGroup(0, group, 1, &offset);
				pass.DispatchWorkgroups(dispatch.Groups[0], dispatch.Groups[1], dispatch.Groups[2]);
				++recorded;
			}
			pass.End();
			trace.Resolve();
			s.LastFlushSerial = WebGPUBackend::GetFrameSubmitSerial();
			s.LastFlushCount = recorded;
			FUNKE_PROFILE_VALUE("ComputeShaders.Dispatches", float(recorded));
		}

		wgpu::TextureView GetStorageTextureView(uint64_t id, StorageTextureFormat* outFormat) {
			const auto it = S().Textures.find(id);
			if (it == S().Textures.end()) return nullptr;
			if (outFormat) *outFormat = it->second.Format;
			return it->second.View;
		}

		wgpu::Buffer GetStorageBuffer(uint64_t id, uint64_t* outSize, uint32_t* outStride) {
			const auto it = S().Buffers.find(id);
			if (it == S().Buffers.end()) return nullptr;
			if (outSize) *outSize = it->second.Size;
			if (outStride) *outStride = it->second.Stride;
			return it->second.Buffer;
		}

		wgpu::TextureView GetPlaceholderTextureView(StorageTextureFormat format) {
			State& s = S();
			wgpu::TextureView& view = s.Placeholders[static_cast<size_t>(format)];
			if (view) return view;
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return nullptr;
			wgpu::TextureDescriptor desc{};
			desc.label = "compute-placeholder-texture";
			desc.size = { 1, 1, 1 };
			desc.format = ToWgpuFormat(format);
			desc.usage = wgpu::TextureUsage::TextureBinding;
			wgpu::Texture texture = device.CreateTexture(&desc);
			if (texture) view = texture.CreateView();
			return view;
		}

		wgpu::Buffer GetPlaceholderBuffer(uint64_t* outSize) {
			// Large enough for one element of any struct a shader is likely to declare.
			constexpr uint64_t k_Size = 4096;
			State& s = S();
			if (!s.PlaceholderBuffer) {
				wgpu::Device device = WebGPUBackend::GetDevice();
				if (!device) return nullptr;
				wgpu::BufferDescriptor desc{};
				desc.label = "compute-placeholder-buffer";
				desc.size = k_Size;
				desc.usage = wgpu::BufferUsage::Storage;
				s.PlaceholderBuffer = device.CreateBuffer(&desc);
			}
			if (outSize) *outSize = k_Size;
			return s.PlaceholderBuffer;
		}

#if !defined(FNK_PLATFORM_WEB)
		bool ValidatePipelines(const wgpu::Instance& instance, const wgpu::Device& device, const ShaderDescription& description,
			const wgpu::ShaderModule& module, std::vector<ShaderDiagnostic>& outDiagnostics) {
			wgpu::BindGroupLayout layout;
			wgpu::PipelineLayout pipelineLayout;
			std::string error = CaptureValidationError(instance, device, [&] {
				layout = CreateComputeLayout(device, description);
				pipelineLayout = CreatePipelineLayout(device, layout);
			});
			if (!error.empty()) {
				outDiagnostics.push_back({ 0, "the resource bindings are not supported by this device: " + error, true });
				return false;
			}
			bool valid = true;
			for (const ComputeKernel& kernel : description.Kernels) {
				error = CaptureValidationError(instance, device, [&] { CreateComputePipeline(device, pipelineLayout, module, kernel.Name); });
				if (!error.empty()) {
					outDiagnostics.push_back({ kernel.Line, "kernel '" + kernel.Name + "' cannot be created: " + error, true });
					valid = false;
				}
			}
			return valid;
		}
#endif

		void DestroyAllRuntime() {
			State& s = S();
			s.Textures.clear();
			s.Buffers.clear();
			s.Instances.clear();
			s.Pending.clear();
		}

		void ReleasePipelines() {
			State& s = S();
			s.Pipelines.clear();
			s.FailedPipelines.clear();
#if defined(FNK_PLATFORM_WEB)
			s.Validating.clear();
#endif
			s.PipelineLayouts.clear();
			s.Layouts.clear();
		}

		void Shutdown() {
			// Runtime textures die with the TextureManager.
			S() = State{};
		}
	}

}
