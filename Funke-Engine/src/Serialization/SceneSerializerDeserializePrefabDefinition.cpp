#include "pch.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneSerializerDeserializeInternal.hpp"
#include "Serialization/SceneSerializerShared.hpp"
#include "Assets/AssetRegistry.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	using namespace SceneSerializerShared;
	using namespace SceneSerializerInternal;
	using Detail::RemoveObjectMember;

	namespace {
		std::vector<std::string> SplitOverridePath(const std::string& path) {
			std::vector<std::string> parts;
			size_t start = 0;
			while (start <= path.size()) {
				const size_t dot = path.find('.', start);
				parts.push_back(path.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
				if (dot == std::string::npos) {
					break;
				}
				start = dot + 1;
			}
			return parts;
		}

		bool ApplyScriptFieldOverride(Value& entityValue, const std::vector<std::string>& parts, const Value& overrideValue) {
			if (parts.size() != 2) {
				return false;
			}

			Value* scriptFields = entityValue.FindMember("ScriptFields");
			if (!scriptFields || !scriptFields->IsObject()) {
				return false;
			}

			Value* classFields = scriptFields->FindMember(parts[0]);
			if (!classFields || !classFields->IsArray()) {
				return false;
			}

			for (Value& fieldValue : classFields->GetArray()) {
				if (!fieldValue.IsObject() || GetStringMember(fieldValue, "name") != parts[1]) {
					continue;
				}

				fieldValue.AddMember("value", overrideValue);
				return true;
			}

			Value fieldValue = Value::MakeObject();
			fieldValue.AddMember("name", Value(parts[1]));
			fieldValue.AddMember("value", overrideValue);
			classFields->Append(std::move(fieldValue));
			return true;
		}

		EntityOrigin GetEntityTreeOrigin(const Value& entityValue, EntityOrigin defaultOrigin) {
			if (defaultOrigin != EntityOrigin::Scene) return defaultOrigin;
			const std::string origin = GetStringMember(entityValue, "Origin", "");
			if (!origin.empty() && EntityOriginFromString(origin) == EntityOrigin::Prefab
				&& GetUInt64Member(entityValue, "PrefabGUID", 0) != 0) {
				return EntityOrigin::Prefab;
			}
			return defaultOrigin;
		}

		void ApplyOverrides(Value& prefabEntityValue, const Value& instanceValue) {
			if (const Value* overrides = GetObjectMember(instanceValue, "Overrides")) {
				for (const auto& [path, overrideValue] : overrides->GetObject()) {
					ApplyOverridePath(prefabEntityValue, path, overrideValue);
				}
				return;
			}

			if (const Value* overrideArray = GetArrayMember(instanceValue, "Overrides")) {
				for (const Value& overrideEntry : overrideArray->GetArray()) {
					if (!overrideEntry.IsObject()) {
						continue;
					}

					const std::string componentName = GetStringMember(overrideEntry, "Component");
					const std::string fieldName = GetStringMember(overrideEntry, "Field");
					const Value* value = overrideEntry.FindMember("Value");
					if (componentName.empty() || fieldName.empty() || !value) {
						continue;
					}

					ApplyOverridePath(prefabEntityValue, componentName + "." + fieldName, *value);
				}
			}
		}
	}

	namespace SceneSerializerInternal {
		EntityOrigin EntityOriginFromString(const std::string& value) {
			if (value == "Scene" || value == "scene") {
				return EntityOrigin::Scene;
			}
			if (value == "Prefab" || value == "prefab") {
				return EntityOrigin::Prefab;
			}
			return EntityOrigin::Runtime;
		}

		uint64_t GetPrefabSourceId(const Value& entityValue) {
			return GetUInt64Member(entityValue, "uuid", 0);
		}

		uint64_t ResolvePrefabGuid(const Value& entityValue) {
			uint64_t prefabGuid = GetUInt64Member(entityValue, "PrefabGUID", 0);
			if (prefabGuid != 0) {
				return prefabGuid;
			}

			const std::string prefabRef = GetStringMember(entityValue, "PrefabRef");
			if (!prefabRef.empty()) {
				return AssetRegistry::GetOrCreateAssetUUID(prefabRef);
			}

			return 0;
		}

		bool ValidateEntityTreeSourceIds(
			const std::vector<Value>& entityValues,
			EntityOrigin origin,
			bool validateRefRemap) {
			std::unordered_set<uint64_t> hierarchyIds;
			std::unordered_set<uint64_t> refIds;
			hierarchyIds.reserve(entityValues.size());
			refIds.reserve(entityValues.size());

			for (const Value& entityValue : entityValues) {
				if (!entityValue.IsObject()) return false;
				const uint64_t sourceId = GetPrefabSourceId(entityValue);
				if (sourceId != 0 && !hierarchyIds.insert(sourceId).second) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Entity tree reuses source identity {}", sourceId);
					return false;
				}

				if (!validateRefRemap) continue;
				uint64_t refId = GetUInt64Member(entityValue, "sourceUuid", 0);
				if (refId == 0 && GetEntityTreeOrigin(entityValue, origin) == EntityOrigin::Prefab) {
					refId = sourceId;
				}
				if (refId != 0 && !refIds.insert(refId).second) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Entity tree reuses reference-remap identity {}", refId);
					return false;
				}
			}

			if (entityValues.size() > 1 && hierarchyIds.size() != entityValues.size()) {
				FNK_CORE_ERROR_TAG("SceneSerializer", "Multi-entity tree contains a missing source identity");
				return false;
			}
			for (const Value& entityValue : entityValues) {
				const uint64_t parentId = GetUInt64Member(entityValue, "parentUuid", 0);
				if (parentId != 0 && !hierarchyIds.contains(parentId)) {
					FNK_CORE_ERROR_TAG("SceneSerializer", "Entity tree references missing parent identity {}", parentId);
					return false;
				}
			}
			return true;
		}

		bool ReadPrefabDefinitionFromRoot(const Value& root, PrefabDefinition& outDefinition) {
			outDefinition.Entities.clear();
			if (!ValidateFormatVersion(root, "prefab data")) {
				return false;
			}

			if (const Value* entities = GetArrayMember(root, "Entities")) {
				for (const Value& entityValue : entities->GetArray()) {
					if (entityValue.IsObject()) {
						outDefinition.Entities.push_back(entityValue);
					}
				}
				if (!outDefinition.Entities.empty()) {
					return true;
				}
			}

			if (const Value* entityValue = GetObjectMember(root, "Entity")) {
				outDefinition.Entities.push_back(*entityValue);
				return true;
			}
			if (const Value* entityValue = GetObjectMember(root, "prefab")) {
				outDefinition.Entities.push_back(*entityValue);
				return true;
			}

			if (root.FindMember("Transform2D") || root.FindMember("Scripts") || root.FindMember("Name")) {
				outDefinition.Entities.push_back(root);
				return true;
			}

			return false;
		}

		bool ApplyOverridePath(Value& entityValue, const std::string& path, const Value& overrideValue) {
			if (path.empty()) {
				return false;
			}

			const std::vector<std::string> parts = SplitOverridePath(path);
			if (parts.empty()) {
				return false;
			}

			if (ApplyScriptFieldOverride(entityValue, parts, overrideValue)) {
				return true;
			}

			// A null top-level component override removes that inherited component.
			if (parts.size() == 1 && overrideValue.IsNull()) {
				RemoveObjectMember(entityValue, parts.front());
				return true;
			}
			Value* current = &entityValue;
			for (size_t i = 0; i + 1 < parts.size(); ++i) {
				if (!current->IsObject()) {
					return false;
				}

				Value* child = current->FindMember(parts[i]);
				if (!child) {
					child = &current->AddMember(parts[i], Value::MakeObject());
				}
				current = child;
			}

			current->AddMember(parts.back(), overrideValue);
			return true;
		}

		const Value* GetOverrideValueAtPath(const Value& entityValue, const std::string& path) {
			const std::vector<std::string> parts = SplitOverridePath(path);
			if (parts.empty()) {
				return nullptr;
			}

			if (parts.size() == 2) {
				if (const Value* scriptFields = GetObjectMember(entityValue, "ScriptFields")) {
					if (const Value* classFields = scriptFields->FindMember(parts[0]); classFields && classFields->IsArray()) {
						for (const Value& fieldValue : classFields->GetArray()) {
							if (!fieldValue.IsObject() || GetStringMember(fieldValue, "name") != parts[1]) {
								continue;
							}

							return fieldValue.FindMember("value");
						}
					}
				}
			}

			const Value* current = &entityValue;
			for (const std::string& part : parts) {
				if (!current->IsObject()) {
					return nullptr;
				}

				current = current->FindMember(part);
				if (!current) {
					return nullptr;
				}
			}
			return current;
		}

		bool ApplyEntityOverrides(PrefabDefinition& definition, const Value& instanceValue) {
			if (definition.Entities.empty()) {
				return true;
			}
			if (!ValidateEntityTreeSourceIds(definition.Entities, EntityOrigin::Prefab, false)) return false;

			// Flags written on the instance entry itself belong to its root, as on a plain entity; Overrides still win.
			for (const char* flag : { "disabled", "static", "deadly" }) {
				if (const Value* value = instanceValue.FindMember(flag); value && value->IsBool()) {
					ApplyOverridePath(definition.Entities.front(), flag, *value);
				}
			}
			// Backwards-compatible root override payload.
			ApplyOverrides(definition.Entities.front(), instanceValue);
			if (!ValidateEntityTreeSourceIds(definition.Entities, EntityOrigin::Prefab, false)) return false;

			const Value* entityOverrides = GetObjectMember(instanceValue, "EntityOverrides");
			if (!entityOverrides) {
				return true;
			}

			std::unordered_map<uint64_t, Value*> entitiesBySourceId;
			entitiesBySourceId.reserve(definition.Entities.size());
			for (Value& entityValue : definition.Entities) {
				const uint64_t sourceId = GetPrefabSourceId(entityValue);
				if (sourceId != 0) {
					entitiesBySourceId[sourceId] = &entityValue;
				}
			}

			for (const auto& [sourceIdText, overrides] : entityOverrides->GetObject()) {
				uint64_t sourceId = 0;
				try {
					sourceId = static_cast<uint64_t>(std::stoull(sourceIdText));
				}
				catch (...) {
					// Swallowed silently before — a corrupt prefab would lose its
					// override for that entity with no log line. Surface it so the
					// user knows something didn't apply.
					FNK_CORE_WARN_TAG("SceneSerializer", "Skipping entity override with invalid source-id key: '{}'", sourceIdText);
					continue;
				}

				auto targetIt = entitiesBySourceId.find(sourceId);
				if (targetIt == entitiesBySourceId.end() || !overrides.IsObject()) {
					continue;
				}

				Value wrapper = Value::MakeObject();
				wrapper.AddMember("Overrides", overrides);
				ApplyOverrides(*targetIt->second, wrapper);
			}
			return ValidateEntityTreeSourceIds(definition.Entities, EntityOrigin::Prefab, false);
		}

		std::unordered_map<uint64_t, const Value*> BuildSourceEntityMap(const PrefabDefinition& definition) {
			std::unordered_map<uint64_t, const Value*> bySourceId;
			bySourceId.reserve(definition.Entities.size());
			for (const Value& entityValue : definition.Entities) {
				const uint64_t sourceId = GetPrefabSourceId(entityValue);
				if (sourceId != 0) {
					bySourceId[sourceId] = &entityValue;
				}
			}
			return bySourceId;
		}
	}
} // namespace Funke
