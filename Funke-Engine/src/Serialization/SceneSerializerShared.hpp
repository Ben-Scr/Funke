#pragma once

#include "Core/Export.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Audio/AudioManager.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Core/Log.hpp"
#include "Core/UUID.hpp"
#include "Graphics/TextureManager.hpp"
#include "Scene/EntityHandle.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializerStorage.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	class Scene;
}

namespace Funke::SceneSerializerInternal {
	inline constexpr int k_SceneFormatVersion = 1;
	inline constexpr float k_MinScaleAxis = 0.0001f;
}

namespace Funke::Detail {
	// A reduced runtime may inspect these scenes, but cannot safely rewrite their missing component data.
	struct UnavailableModuleData { std::string Component; };
	void RequireSerializableModules(const Scene& scene);

	Json::Value SerializeEntity(Scene& scene, EntityHandle entity);
	// Same root and typed reference remapping as SerializePrefabSource, without writing child payloads.
	FUNKE_API Json::Value SerializePrefabSourceRoot(Scene& scene, EntityHandle root);
	void RemapWrittenScriptEntityReferences(Json::Value& fieldsByClass);

	bool JsonEquivalent(const Json::Value& a, const Json::Value& b);
	void BuildOverridePatch(
		const Json::Value& prefabValue,
		const Json::Value& instanceValue,
		const std::string& prefix,
		Json::Value& overrides);

	// Strip identity / origin / asset-GUID fields from a serialized entity. Used by
	// SceneSerializer (clipboard/prefab save) and SceneSerializerDeserializePrefab (prefab
	// override diff) to compare structurally; both TUs call these single definitions.
	void RemoveObjectMember(Json::Value& value, std::string_view key);
	void RemoveEntityIdentityMembers(Json::Value& value);
	// Same as RemoveEntityIdentityMembers but keeps "uuid" (the template's source id).
	void RemovePrefabRuntimeIdentityMembers(Json::Value& value);

	// After a same-content rewrite (format conversion): keeps the cached prefab parse current
	// unless an external edit was already pending (`before` no longer matches the cache).
	void RestampCachedPrefabRoot(const std::string& path, const FileStamp& before);

	// Persistent id of a prefab instance's child, and the id a nested prefab's entity gets inside its owner
	// prefab: both must be reproducible from (instance id, source id) so saves and reloads agree.
	inline uint64_t DerivePrefabChildPersistentId(uint64_t instanceId, uint64_t sourceId) {
		uint64_t z = instanceId ^ (sourceId * 0x9E3779B97F4A7C15ull);
		z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
		z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
		z ^= z >> 31;
		return z != 0 ? z : 1;
	}

	// Keys an expanded prefab definition uses to carry NestedPrefabLinkComponent; never written to files.
	inline constexpr std::string_view k_NestedPrefabGuidKey = "NestedPrefabGUID";
	inline constexpr std::string_view k_NestedSourceEntityIdKey = "NestedSourceEntityId";
	inline constexpr std::string_view k_NestedInstanceIdKey = "NestedInstanceId";
}

namespace Funke::SceneSerializerShared {
	using Json::Value;

	inline bool ValidateFormatVersion(const Value& root, std::string_view source) {
		if (!root.IsObject()) return false;
		const Value* version = root.FindMember("version");
		if (!version) return true;
		const double value = version->AsDoubleOr(-1.0);
		if (!version->IsNumber() || !std::isfinite(value) || value < 0.0
			|| value > SceneSerializerInternal::k_SceneFormatVersion || std::floor(value) != value) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "{} has unsupported format version {} (supported: 0 through {})",
				source, Json::Stringify(*version), SceneSerializerInternal::k_SceneFormatVersion);
			return false;
		}
		return true;
	}

	inline bool CanReplaceSerializedFile(const std::string& path) {
		if (!File::Exists(path)) return true;
		Value previous;
		std::string error;
		if (!SceneSerializerStorage::ReadRootFromFile(path, previous, &error)) {
			FNK_CORE_ERROR_TAG("SceneSerializer", "Cannot safely replace {}: {}", path, error);
			return false;
		}
		return ValidateFormatVersion(previous, path);
	}

	// BoxCollider2D gained exact localSizeX/Y keys after some prefab assets were authored.
	// Prefab override diffs compare a live instance against the raw .prefab file, so when
	// the prefab source predates those keys, exclude them from the comparison — otherwise
	// every instance of an older prefab with a box collider would report as overridden.
	inline void NormalizeLegacyColliderKeysForDiff(const Value& source, Value& current) {
		const Value* sourceCollider = source.FindMember("BoxCollider2D");
		Value* currentCollider = current.FindMember("BoxCollider2D");
		if (!sourceCollider || !sourceCollider->IsObject() || !currentCollider || !currentCollider->IsObject()) {
			return;
		}
		if (sourceCollider->FindMember("localSizeX")) {
			return;
		}
		Detail::RemoveObjectMember(*currentCollider, "localSizeX");
		Detail::RemoveObjectMember(*currentCollider, "localSizeY");
	}

	inline float GetFloatMember(const Value& object, std::string_view key, float fallback = 0.0f) {
		const Value* value = object.FindMember(key);
		return value ? static_cast<float>(value->AsDoubleOr(fallback)) : fallback;
	}

	inline int GetIntMember(const Value& object, std::string_view key, int fallback = 0) {
		const Value* value = object.FindMember(key);
		return value ? value->AsIntOr(fallback) : fallback;
	}

	inline uint64_t GetUInt64Member(const Value& object, std::string_view key, uint64_t fallback = 0) {
		const Value* value = object.FindMember(key);
		if (!value) {
			return fallback;
		}

		if (value->IsString()) {
			const std::string valueStr = value->AsStringOr();
			std::size_t parseEnd = 0;
			try {
				const uint64_t parsed = static_cast<uint64_t>(std::stoull(valueStr, &parseEnd));
				// Full-parse check: reject trailing garbage ("123abc" -> 123). A
				// partially-parsed GUID/id is worse than the fallback because it
				// silently resolves to the WRONG asset instead of warning.
				if (parseEnd == valueStr.size()) {
					return parsed;
				}
			}
			catch (...) {
				// non-numeric / overflow: handled by the shared warn+fallback below
			}
			const std::string memberName(key);
			FNK_CORE_WARN_TAG(
				"Serialization",
				"Failed to parse uint64 member '{}' (value: '{}')",
				memberName,
				valueStr);
			return fallback;
		}

		return value->AsUInt64Or(fallback);
	}

	inline bool GetBoolMember(const Value& object, std::string_view key, bool fallback = false) {
		const Value* value = object.FindMember(key);
		return value ? value->AsBoolOr(fallback) : fallback;
	}

	inline std::string GetStringMember(const Value& object, std::string_view key, const std::string& fallback = {}) {
		const Value* value = object.FindMember(key);
		return value ? value->AsStringOr(fallback) : fallback;
	}

	inline const Value* GetObjectMember(const Value& object, std::string_view key) {
		const Value* value = object.FindMember(key);
		return value && value->IsObject() ? value : nullptr;
	}

	inline const Value* GetArrayMember(const Value& object, std::string_view key) {
		const Value* value = object.FindMember(key);
		return value && value->IsArray() ? value : nullptr;
	}

	inline bool IsUnsignedIntegerString(const std::string& value) {
		if (value.empty()) {
			return false;
		}

		return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
			return std::isdigit(ch) != 0;
		});
	}

	inline std::string NormalizeScriptAssetValue(std::string_view fieldType, const std::string& value) {
		const bool isAssetField = fieldType == "texture" || fieldType == "audio" || fieldType == "material" || fieldType == "mesh"
			|| fieldType == "animationclip" || fieldType == "animatorcontroller";
		if (!isAssetField || value.empty() || IsUnsignedIntegerString(value)) {
			return value;
		}

		const uint64_t assetId = AssetRegistry::GetOrCreateAssetUUID(value);
		return assetId != 0 ? std::to_string(assetId) : value;
	}

	inline TextureHandle LoadTextureFromValue(
		const Value& object,
		std::string_view assetKey,
		std::string_view pathKey,
		Filter filter = Filter::Point,
		Wrap u = Wrap::Clamp,
		Wrap v = Wrap::Clamp,
		UUID* outAssetId = nullptr) {
		uint64_t assetId = GetUInt64Member(object, assetKey, 0);
		if (assetId != 0) {
			TextureHandle handle = TextureManager::LoadTextureByUUID(assetId, filter, u, v);
			if (handle.IsValid()) {
				if (outAssetId) {
					*outAssetId = UUID(assetId);
				}
				return handle;
			}

			if (outAssetId) {
				*outAssetId = UUID(assetId);
			}
		}

		const std::string path = GetStringMember(object, pathKey);
		if (path.empty()) {
			if (outAssetId && assetId == 0) {
				*outAssetId = UUID(0);
			}
			return TextureHandle::Invalid();
		}

		TextureHandle handle = TextureManager::LoadTexture(path, filter, u, v);
		if (handle.IsValid()) {
			assetId = TextureManager::GetTextureAssetUUID(handle);
			if (outAssetId) {
				*outAssetId = UUID(assetId);
			}
		}
		else if (outAssetId) {
			*outAssetId = UUID(0);
		}

		return handle;
	}

	inline AudioHandle LoadAudioFromValue(const Value& object, std::string_view assetKey, std::string_view pathKey, UUID* outAssetId = nullptr) {
		uint64_t assetId = GetUInt64Member(object, assetKey, 0);
		if (assetId != 0) {
			if (outAssetId) {
				*outAssetId = UUID(assetId);
			}
			AudioHandle handle = AudioManager::LoadAudioByUUID(assetId);
			if (handle.IsValid()) {
				return handle;
			}
		}

		const std::string path = GetStringMember(object, pathKey);
		if (path.empty()) {
			if (outAssetId && assetId == 0) {
				*outAssetId = UUID(0);
			}
			return AudioHandle();
		}

		AudioHandle handle = AudioManager::LoadAudio(path);
		if (handle.IsValid()) {
			assetId = AudioManager::GetAudioAssetUUID(handle);
			if (outAssetId) {
				*outAssetId = UUID(assetId);
			}
		}
		else if (outAssetId && assetId == 0) {
			*outAssetId = UUID(0);
		}

		return handle;
	}

	// AudioSource spatial keys, only when changed: an older prefab without them would otherwise show every
	// instance as overridden.
	inline void WriteAudioSpatial(Value& audioValue, const AudioSourceComponent& source) {
		const AudioSpatialSettings defaults{};
		const AudioSpatialSettings& s = source.GetSpatialSettings();
		if (source.IsSpatial()) audioValue.AddMember("spatial", Value(true));
		if (s.MinDistance != defaults.MinDistance) audioValue.AddMember("minDistance", Value(s.MinDistance));
		if (s.MaxDistance != defaults.MaxDistance) audioValue.AddMember("maxDistance", Value(s.MaxDistance));
		if (s.Rolloff != defaults.Rolloff) audioValue.AddMember("rolloff", Value(static_cast<int>(s.Rolloff)));
		if (s.Panning != defaults.Panning) audioValue.AddMember("panning", Value(s.Panning));
		if (s.DopplerLevel != defaults.DopplerLevel) audioValue.AddMember("dopplerLevel", Value(s.DopplerLevel));
		if (s.Hrtf) audioValue.AddMember("hrtf", Value(true));
	}

	inline void ReadAudioSpatial(const Value& audioValue, AudioSourceComponent& source) {
		const AudioSpatialSettings defaults{};
		AudioSpatialSettings s;
		s.MinDistance = GetFloatMember(audioValue, "minDistance", defaults.MinDistance);
		s.MaxDistance = GetFloatMember(audioValue, "maxDistance", defaults.MaxDistance);
		const int rolloff = GetIntMember(audioValue, "rolloff", static_cast<int>(defaults.Rolloff));
		s.Rolloff = rolloff >= 0 && rolloff <= static_cast<int>(AudioRolloff::Linear) ? static_cast<AudioRolloff>(rolloff) : defaults.Rolloff;
		s.Panning = GetFloatMember(audioValue, "panning", defaults.Panning);
		s.DopplerLevel = GetFloatMember(audioValue, "dopplerLevel", defaults.DopplerLevel);
		s.Hrtf = GetBoolMember(audioValue, "hrtf", defaults.Hrtf);
		source.SetSpatialSettings(s);
		source.SetSpatial(GetBoolMember(audioValue, "spatial", false));
	}

	inline std::string ValueToFieldString(const Value& value) {
		if (value.IsString()) {
			return value.AsStringOr();
		}
		if (value.IsBool()) {
			return value.AsBoolOr(false) ? "true" : "false";
		}
		if (value.IsNumber()) {
			std::ostringstream stream;
			stream.precision(15);
			stream << value.AsDoubleOr(0.0);
			return stream.str();
		}
		if (value.IsNull()) {
			return {};
		}
		return Json::Stringify(value, false);
	}

	// A prefab instance written into a prefab's Entities array: Origin Prefab plus a prefab reference and only
	// instance keys. An entity that also carries component data is a plain entity tagged by hand and loads as one.
	inline bool IsNestedPrefabInstanceEntry(const Value& entityValue) {
		if (!entityValue.IsObject()) return false;
		const std::string origin = GetStringMember(entityValue, "Origin");
		if (origin != "Prefab" && origin != "prefab") return false;
		if (!entityValue.FindMember("PrefabGUID") && !entityValue.FindMember("PrefabRef")) return false;
		static constexpr std::string_view k_InstanceKeys[] = {
			"uuid", "parentUuid", "name", "Origin", "PrefabGUID", "PrefabRef", "Overrides", "EntityOverrides",
			"childIndex", "disabled", "static", "deadly", "SourceEntityId", "sourceUuid", "SceneGUID", "RuntimeID", "EntityID" };
		for (const auto& [key, member] : entityValue.GetMembers()) {
			(void)member;
			if (std::find(std::begin(k_InstanceKeys), std::end(k_InstanceKeys), key) == std::end(k_InstanceKeys)) return false;
		}
		return true;
	}
}
