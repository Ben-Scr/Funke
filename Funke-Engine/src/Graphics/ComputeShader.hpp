#pragma once
#include "Core/Export.hpp"
#include "Graphics/CustomShader.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	// The limits a shader is checked against: WebGPU's portable defaults (what every desktop, Android and Web device
	// guarantees) unless a device reports its own.
	struct ComputeLimits {
		uint32_t MaxWorkgroupSizeX = 256;
		uint32_t MaxWorkgroupSizeY = 256;
		uint32_t MaxWorkgroupSizeZ = 64;
		uint32_t MaxInvocationsPerWorkgroup = 256;
		uint32_t MaxWorkgroupsPerDimension = 65535;
		uint32_t MaxStorageTexturesPerStage = 4;
		uint32_t MaxStorageBuffersPerStage = 8;
		uint64_t MaxStorageBufferBindingSize = 134217728;
		uint32_t MaxTextureDimension2D = 8192;
		uint32_t MaxSampledTexturesPerStage = 16;
		uint32_t MaxSamplersPerStage = 16;

		static ComputeLimits FromDevice(const wgpu::Limits& limits);
	};

	// Bytes of one array<T> element for the WGSL types a ComputeBuffer can be checked against; 0 for user structs.
	FUNKE_API uint32_t GetStorageElementSize(std::string_view wgslType);
	FUNKE_API const char* StorageTextureFormatToString(StorageTextureFormat format);
	FUNKE_API const char* StorageAccessToString(StorageAccess access);

	// Finds the `@compute @workgroup_size(x, y, z) fn <name>` entry points of comment-stripped code.
	FUNKE_API void ParseComputeKernels(std::string_view strippedCode, ShaderParseResult& result);
	// Storage bindings and workgroup sizes against device limits (or the portable defaults).
	FUNKE_API std::vector<ShaderDiagnostic> ValidateComputeLimits(const ShaderDescription& description, const ComputeLimits& limits);
	// Group 0: globals (0), params (1), texture/sampler pairs (2 + 2 * slot), storage resources (32 + 2 * slot).
	FUNKE_API ComposedShader ComposeComputeShader(const ShaderDescription& description, std::string_view userSource);

	// GPU compute for user `// @target Compute` shaders: storage textures and buffers owned by scripts, and the queue
	// of dispatches the engine records into the frame before any scene is rendered (main thread).
#if defined(FNK_PLATFORM_WEB)
	struct CustomShaderProgram;
#endif
	namespace ComputeShaders {
#if defined(FNK_PLATFORM_WEB)
		bool PrepareWebPipelines(const CustomShaderProgram& program);
#endif
		// Returns 0 and logs why on failure (unsupported size or format, no GPU device).
		FUNKE_API uint64_t CreateStorageTexture(uint32_t width, uint32_t height, StorageTextureFormat format);
		FUNKE_API uint64_t CreateStorageBuffer(uint32_t count, uint32_t stride);
		// Drops the resource; draws and dispatches already recorded keep it alive until the GPU is done.
		FUNKE_API void DestroyResource(uint64_t id);
		FUNKE_API bool GetStorageTextureInfo(uint64_t id, uint32_t& width, uint32_t& height, StorageTextureFormat& format);
		FUNKE_API bool GetStorageBufferInfo(uint64_t id, uint32_t& count, uint32_t& stride);
		// Queued GPU upload; lands before the next recorded dispatch or draw.
		FUNKE_API bool WriteStorageBuffer(uint64_t id, const void* data, uint64_t bytes, uint64_t byteOffset);

		// Parameter state of one script-side ComputeShader object; 0 for an unknown shader GUID.
		FUNKE_API uint64_t CreateInstance(uint64_t shaderGuid);
		FUNKE_API void DestroyInstance(uint64_t instance);
		// type is a ShaderPropertyType; resource is a texture GUID, RenderTexture or ComputeBuffer id. False (logged)
		// when the shader declares the name with another type or the resource does not fit the declaration.
		FUNKE_API bool SetProperty(uint64_t instance, std::string_view name, ShaderPropertyType type, const float* values, uint64_t resource);
		// Queues kernel (empty = the first @compute entry point) with the given workgroup counts. False (logged) when
		// the shader is not compiled, the kernel is unknown, a storage property is unset or a limit is exceeded.
		FUNKE_API bool Dispatch(uint64_t instance, std::string_view kernel, uint32_t x, uint32_t y, uint32_t z);
		// Workgroup size of the kernel (empty = first); false while the shader has not parsed.
		FUNKE_API bool GetKernelSize(uint64_t instance, std::string_view kernel, uint32_t outSize[3]);

		// Records every queued dispatch, in call order, into one compute pass of the frame encoder. The engine calls it
		// after the scene update and before any camera renders, so draws of the same frame read the results.
		FUNKE_API void FlushPendingDispatches();
		FUNKE_API size_t GetPendingCount();
		// Dispatches recorded by the last flush.
		FUNKE_API uint32_t GetLastFlushCount();

		// For CustomMaterialBindings: the view or buffer of a resource, or null when the id is not a live resource.
		wgpu::TextureView GetStorageTextureView(uint64_t id, StorageTextureFormat* outFormat = nullptr);
		wgpu::Buffer GetStorageBuffer(uint64_t id, uint64_t* outSize = nullptr, uint32_t* outStride = nullptr);
		// Zero-filled stand-ins for unassigned Mesh3D storage properties.
		wgpu::TextureView GetPlaceholderTextureView(StorageTextureFormat format);
		wgpu::Buffer GetPlaceholderBuffer(uint64_t* outSize = nullptr);

#if !defined(FNK_PLATFORM_WEB)
		// Tries to create every kernel's pipeline (`funke validate`); pipeline errors become diagnostics.
		bool ValidatePipelines(const wgpu::Instance& instance, const wgpu::Device& device, const ShaderDescription& description,
			const wgpu::ShaderModule& module, std::vector<ShaderDiagnostic>& outDiagnostics);
#endif

		// Script-created resources and parameter states die with the play session that made them.
		FUNKE_API void DestroyAllRuntime();
		// Programs were recompiled or released: drop pipelines and bind groups.
		void ReleasePipelines();
		// Before the device goes away.
		FUNKE_API void Shutdown();
	}

}
