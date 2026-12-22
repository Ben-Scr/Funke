#pragma once
#include <glm/vec4.hpp>

#include <cstdint>
#include <string_view>
#include <vector>

namespace Funke {

	// FNV-1a; the C# side hashes property names the same way (MaterialInstanceValues.cs).
	constexpr uint64_t HashShaderPropertyName(std::string_view name) {
		uint64_t hash = 14695981039346656037ull;
		for (const char c : name) hash = (hash ^ static_cast<uint8_t>(c)) * 1099511628211ull;
		return hash;
	}

	// Values for the `// @property instance` declarations of the shader this entity's MeshRenderer, SkinnedMeshRenderer
	// or Image draws with; properties without an entry use the material's value. Runtime state only: not registered, so
	// it is never saved, shown in the Inspector or copied to instances of the entity.
	struct MaterialInstanceValuesComponent {
		struct Entry {
			uint64_t Name = 0;
			glm::vec4 Value{ 0.0f };
		};
		std::vector<Entry> Entries;

		const Entry* Find(uint64_t name) const {
			for (const Entry& entry : Entries) if (entry.Name == name) return &entry;
			return nullptr;
		}
		void Set(uint64_t name, const glm::vec4& value) {
			for (Entry& entry : Entries) {
				if (entry.Name == name) { entry.Value = value; return; }
			}
			Entries.push_back({ name, value });
		}
		void Set(std::string_view name, const glm::vec4& value) { Set(HashShaderPropertyName(name), value); }
		void Reset(uint64_t name) { std::erase_if(Entries, [&](const Entry& entry) { return entry.Name == name; }); }
		void Reset(std::string_view name) { Reset(HashShaderPropertyName(name)); }
	};

}
