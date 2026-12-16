#pragma once

#include "Serialization/SceneSerializer.hpp"
#include "Serialization/Json.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke::SceneSerializerInternal {
	using Json::Value;

	struct PrefabDefinition {
		std::vector<Value> Entities;
	};

	struct PrefabReadSnapshot {
		PrefabDefinition Definition;
		std::unordered_map<uint64_t, const Value*> SourceById;
	};

	EntityOrigin EntityOriginFromString(const std::string& value);
	uint64_t GetPrefabSourceId(const Value& entityValue);
	uint64_t ResolvePrefabGuid(const Value& entityValue);
	bool ValidateEntityTreeSourceIds(const std::vector<Value>& entityValues, EntityOrigin origin, bool validateRefRemap);
	bool ReadPrefabDefinitionFromRoot(const Value& root, PrefabDefinition& outDefinition);
	std::unordered_map<uint64_t, const Value*> BuildSourceEntityMap(const PrefabDefinition& definition);

	bool ApplyOverridePath(Value& entityValue, const std::string& path, const Value& overrideValue);
	const Value* GetOverrideValueAtPath(const Value& entityValue, const std::string& path);
	bool ApplyEntityOverrides(PrefabDefinition& definition, const Value& instanceValue);

	bool LoadPrefabDefinition(Scene& scene, uint64_t prefabGuid, PrefabDefinition& outDefinition);
	// True when the definition holds a prefab instance of another prefab that still needs expanding.
	bool HasNestedPrefabInstances(const PrefabDefinition& definition);
	// Replaces nested prefab instance entries with the nested prefab's entities (recursively, overrides
	// applied, ids derived from the entry's uuid). A missing or circular one becomes a placeholder entity.
	bool ExpandNestedPrefabInstances(PrefabDefinition& definition, uint64_t ownerGuid);
	// Restores NestedPrefabLinkComponent / UnresolvedPrefabInstanceComponent from an expanded definition entity.
	void ReadNestedPrefabLink(Scene& scene, EntityHandle entity, const Value& sourceEntityValue);
	std::shared_ptr<const PrefabReadSnapshot> LoadPrefabReadSnapshot(Scene& scene, uint64_t prefabGuid);
	void PinPrefabInstanceChildIds(Scene& scene, EntityHandle root);
}
