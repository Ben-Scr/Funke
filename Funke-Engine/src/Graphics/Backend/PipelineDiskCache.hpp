#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace Funke {

	// Persists Dawn's blob cache (compiled shaders and pipelines) under LocalAppData/Funke/ShaderCache, so a
	// restart skips WGSL translation and the D3D/Vulkan/Metal shader compiler. Without it every launch paid
	// for the same compiles again (0.4-0.9 s in a 3D game or the editor, mostly as first-frame hitches).
	// Set FUNKE_NO_SHADER_CACHE=1 to bypass it. Dawn calls Load/Store from any thread.
	class PipelineDiskCache {
	public:
		// Resolves and creates the cache folder; false when caching is off or the folder is unusable.
		static bool Initialize();
		static bool IsEnabled();
		static const std::string& GetDirectory();

		// Dawn protocol: Load first asks for the size (value == nullptr), then copies the bytes.
		static size_t Load(const void* key, size_t keySize, void* value, size_t valueSize, void* userdata);
		static void Store(const void* key, size_t keySize, const void* value, size_t valueSize, void* userdata);

		struct Stats {
			uint64_t Hits = 0;
			uint64_t Misses = 0;
			uint64_t Stores = 0;
		};
		static Stats GetStats();
	};
}
