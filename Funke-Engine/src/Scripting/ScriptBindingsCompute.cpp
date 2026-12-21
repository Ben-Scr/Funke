#include "pch.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Scripting/ScriptBindingGuard.hpp"

#include "Graphics/ComputeShader.hpp"

#include <string_view>

// RenderTexture, ComputeBuffer and ComputeShader for C# (Funke/Graphics/ComputeShader.cs). Core rather than Funke.3D:
// compute work has no scene dimension.
namespace Funke {
	namespace {
		uint64_t Funke_RenderTexture_Create(int width, int height, int format) {
			if (width <= 0 || height <= 0 || format < 0 || format > static_cast<int>(StorageTextureFormat::Rgba32Float)) {
				FNK_ERROR_TAG("Compute", "RenderTexture({}, {}, format {}): size must be positive, format R32Float, RGBA16Float or RGBA32Float",
					width, height, format);
				return 0;
			}
			return ComputeShaders::CreateStorageTexture(static_cast<uint32_t>(width), static_cast<uint32_t>(height),
				static_cast<StorageTextureFormat>(format));
		}

		int Funke_RenderTexture_GetInfo(uint64_t id, int* width, int* height, int* format) {
			uint32_t w = 0, h = 0;
			StorageTextureFormat f = StorageTextureFormat::Rgba16Float;
			if (!ComputeShaders::GetStorageTextureInfo(id, w, h, f)) return 0;
			if (width) *width = static_cast<int>(w);
			if (height) *height = static_cast<int>(h);
			if (format) *format = static_cast<int>(f);
			return 1;
		}

		uint64_t Funke_ComputeBuffer_Create(int count, int stride) {
			if (count <= 0 || stride <= 0) {
				FNK_ERROR_TAG("Compute", "ComputeBuffer({}, {}): count and stride must be positive", count, stride);
				return 0;
			}
			return ComputeShaders::CreateStorageBuffer(static_cast<uint32_t>(count), static_cast<uint32_t>(stride));
		}

		int Funke_ComputeBuffer_SetData(uint64_t id, const void* data, int64_t bytes, int64_t byteOffset) {
			if (bytes < 0 || byteOffset < 0) return 0;
			return ComputeShaders::WriteStorageBuffer(id, data, static_cast<uint64_t>(bytes), static_cast<uint64_t>(byteOffset)) ? 1 : 0;
		}

		void Funke_Compute_DestroyResource(uint64_t id) {
			ComputeShaders::DestroyResource(id);
		}

		uint64_t Funke_ComputeShader_Create(uint64_t shaderGuid) {
			return ComputeShaders::CreateInstance(shaderGuid);
		}

		void Funke_ComputeShader_Destroy(uint64_t instance) {
			ComputeShaders::DestroyInstance(instance);
		}

		int Funke_ComputeShader_SetProperty(uint64_t instance, const char* name, int type, const float* values, uint64_t resource) {
			if (!name || type < 0 || type > static_cast<int>(ShaderPropertyType::StorageBuffer)) return 0;
			return ComputeShaders::SetProperty(instance, name, static_cast<ShaderPropertyType>(type), values, resource) ? 1 : 0;
		}

		int Funke_ComputeShader_Dispatch(uint64_t instance, const char* kernel, int x, int y, int z) {
			if (x < 0 || y < 0 || z < 0) {
				FNK_ERROR_TAG("Compute", "Dispatch({}, {}, {}): workgroup counts cannot be negative", x, y, z);
				return 0;
			}
			return ComputeShaders::Dispatch(instance, kernel ? std::string_view(kernel) : std::string_view{},
				static_cast<uint32_t>(x), static_cast<uint32_t>(y), static_cast<uint32_t>(z)) ? 1 : 0;
		}

		int Funke_ComputeShader_GetKernelSize(uint64_t instance, const char* kernel, int* size) {
			uint32_t workgroup[3] = { 1, 1, 1 };
			if (!size || !ComputeShaders::GetKernelSize(instance, kernel ? std::string_view(kernel) : std::string_view{}, workgroup)) return 0;
			for (int i = 0; i < 3; ++i) size[i] = static_cast<int>(workgroup[i]);
			return 1;
		}
	}

	void PopulateComputeBindings(NativeBindings& b) {
		b.RenderTexture_Create = FNK_GUARDED_BINDING(Funke_RenderTexture_Create);
		b.RenderTexture_GetInfo = FNK_GUARDED_BINDING(Funke_RenderTexture_GetInfo);
		b.ComputeBuffer_Create = FNK_GUARDED_BINDING(Funke_ComputeBuffer_Create);
		b.ComputeBuffer_SetData = FNK_GUARDED_BINDING(Funke_ComputeBuffer_SetData);
		b.Compute_DestroyResource = FNK_GUARDED_BINDING(Funke_Compute_DestroyResource);
		b.ComputeShader_Create = FNK_GUARDED_BINDING(Funke_ComputeShader_Create);
		b.ComputeShader_Destroy = FNK_GUARDED_BINDING(Funke_ComputeShader_Destroy);
		b.ComputeShader_SetProperty = FNK_GUARDED_BINDING(Funke_ComputeShader_SetProperty);
		b.ComputeShader_Dispatch = FNK_GUARDED_BINDING(Funke_ComputeShader_Dispatch);
		b.ComputeShader_GetKernelSize = FNK_GUARDED_BINDING(Funke_ComputeShader_GetKernelSize);
	}

}
