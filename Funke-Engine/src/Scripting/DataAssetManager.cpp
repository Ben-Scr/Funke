#include "pch.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializerStorage.hpp"
#if FUNKE_WITH_APPLICATION
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Core/Application.hpp"
#endif
#include "Core/Log.hpp"

#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Funke {

	namespace {
		constexpr int k_DataAssetVersion = 1;

		std::mutex s_Mutex;
		using FieldList = std::vector<std::pair<std::string, std::string>>;
		struct LoadedAsset {
			std::string Type;
			FieldList Defaults;
		};
		std::unordered_map<uint64_t, LoadedAsset> s_Loaded;

		// The editor writes in the project's "Asset format" setting; a standalone
		// runtime always writes binary. Reads auto-detect either way.
		SceneSerializationFormat ResolveFormat() {
#if !FUNKE_WITH_APPLICATION
			return SceneSerializationFormat::Binary;
#else
			if (!Application::IsEditor())
				return SceneSerializationFormat::Binary;
			if (FunkeProject* project = ProjectManager::GetCurrentProject())
				return project->AssetSerializationFormat == FunkeProject::ProjectAssetSerializationFormat::Binary
					? SceneSerializationFormat::Binary
					: SceneSerializationFormat::Json;
			return SceneSerializationFormat::Json;
#endif
		}

		bool ReadDocument(const std::string& path, std::string& outType, FieldList* outFields) {
			// ReadRootFromFile auto-detects JSON vs the binary container.
			std::string error;
			Json::Value root;
			if (!SceneSerializerStorage::ReadRootFromFile(path, root, &error) || !root.IsObject()) {
				FNK_CORE_ERROR_TAG("DataAsset", "Read failed for '{}': {}", path, error);
				return false;
			}

			if (const Json::Value* type = root.FindMember("type"))
				outType = type->AsStringOr("");
			if (outType.empty())
				return false;

			const auto* fields = root.FindMember("fields");
			if (!fields) return true;
			if (!fields->IsObject()) {
				FNK_CORE_ERROR_TAG("DataAsset", "Expected a fields object in '{}'", path);
				return false;
			}
			for (const auto& [name, value] : fields->GetObject()) {
				if (!value.IsString()) {
					FNK_CORE_ERROR_TAG("DataAsset", "Expected a string for field '{}' in '{}'", name, path);
					return false;
				}
				if (outFields) outFields->emplace_back(name, value.AsStringOr());
			}
			return true;
		}

		bool ReadFile(uint64_t guid, std::string& outType, FieldList& outFields) {
			const std::string path = AssetRegistry::ResolvePath(guid);
			if (path.empty()) return false;
			KnownFileStamps::Record(path);
			return ReadDocument(path, outType, &outFields);
		}

		void MarkLoaded(uint64_t guid, const std::string& type) {
			// Capture constructor values before replay, including fields absent from a new file.
			LoadedAsset asset{ type, {} };
			Json::Value fields;
			const char* json = ScriptEngine::GetDataAssetFields(guid);
			if (json && Json::TryParseUnique(json, fields) && fields.IsArray()) {
				for (const auto& field : fields.GetArray()) {
					const auto* name = field.FindMember("name");
					const auto* value = field.FindMember("value");
					if (name && name->IsString() && value && value->IsString())
						asset.Defaults.emplace_back(name->AsStringOr(), value->AsStringOr());
				}
			}
			std::lock_guard<std::mutex> lock(s_Mutex);
			s_Loaded.emplace(guid, std::move(asset));
		}

		void ReplayFields(uint64_t guid, const FieldList& fields) {
			for (const auto& [name, value] : fields)
				ScriptEngine::SetDataAssetField(guid, name.c_str(), value.c_str());
		}

		// Create the managed instance and replay its fields. The guid is marked loaded
		// *before* the replay so a field that references this same asset (directly or
		// through a cycle) resolves to the live instance instead of recursing forever.
		bool Instantiate(uint64_t guid) {
			std::string type;
			FieldList fields;
			if (!ReadFile(guid, type, fields))
				return false;
			if (!ScriptEngine::DataAssetClassExists(type))
				return false; // type not available yet (no user assembly, or renamed/removed)
			if (ScriptEngine::CreateDataAssetInstance(type, guid) == 0)
				return false;

			MarkLoaded(guid, type);
			ReplayFields(guid, fields);
			return true;
		}
	}

	bool DataAssetManager::Load(uint64_t guid) {
		if (guid == 0)
			return false;
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			if (s_Loaded.find(guid) != s_Loaded.end())
				return true;
		}
		return Instantiate(guid);
	}

	void DataAssetManager::Unload(uint64_t guid) {
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			if (s_Loaded.erase(guid) == 0)
				return;
		}
		ScriptEngine::DestroyDataAssetInstance(guid);
	}

	void DataAssetManager::DropAll() {
		std::lock_guard<std::mutex> lock(s_Mutex);
		s_Loaded.clear();
	}

	void DataAssetManager::ReloadAll() {
		std::vector<uint64_t> guids;
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			guids.reserve(s_Loaded.size());
			for (const auto& [guid, type] : s_Loaded)
				guids.push_back(guid);
			// The assembly swap discarded the instances. Publish only successful replacements.
			s_Loaded.clear();
		}

		struct Pending { uint64_t Guid; std::string Type; FieldList Fields; };
		std::vector<Pending> pending;
		pending.reserve(guids.size());

		for (uint64_t guid : guids) {
			Pending p;
			p.Guid = guid;
			if (ReadFile(guid, p.Type, p.Fields) && ScriptEngine::DataAssetClassExists(p.Type)
				&& ScriptEngine::CreateDataAssetInstance(p.Type, guid) != 0) {
				MarkLoaded(guid, p.Type);
				pending.push_back(std::move(p));
			}
		}

		// Replay after all instances exist so references between assets can resolve.
		for (const Pending& p : pending)
			ReplayFields(p.Guid, p.Fields);
	}

	size_t DataAssetManager::ReloadChangedFromDisk() {
		std::vector<std::pair<uint64_t, std::string>> loaded;
		{
			std::lock_guard<std::mutex> lock(s_Mutex);
			loaded.reserve(s_Loaded.size());
			for (const auto& [guid, asset] : s_Loaded) loaded.emplace_back(guid, asset.Type);
		}

		size_t reloaded = 0;
		for (const auto& [guid, loadedType] : loaded) {
			const std::string path = AssetRegistry::ResolvePath(guid);
			if (path.empty() || !KnownFileStamps::HasChangedOnDisk(path))
				continue;

			std::string type;
			FieldList fields;
			// A half-written file fails to parse; keep the live instance, the write's completion re-triggers.
			if (!ReadFile(guid, type, fields))
				continue;

			if (type == loadedType) {
				// Undo and external edits can remove fields. Preserve the instance held by scripts.
				FieldList defaults;
				{
					std::lock_guard<std::mutex> lock(s_Mutex);
					const auto it = s_Loaded.find(guid);
					if (it == s_Loaded.end()) continue;
					defaults = it->second.Defaults;
				}
				for (auto& field : defaults)
					if (std::none_of(fields.begin(), fields.end(), [&](const auto& f) { return f.first == field.first; }))
						fields.emplace_back(std::move(field));
				ReplayFields(guid, fields);
			}
			else {
				Unload(guid);
				if (!Instantiate(guid))
					continue;
			}
			++reloaded;
		}
		return reloaded;
	}

	const char* DataAssetManager::GetFields(uint64_t guid) {
		return Load(guid) ? ScriptEngine::GetDataAssetFields(guid) : nullptr;
	}

	void DataAssetManager::SetField(uint64_t guid, const std::string& fieldName, const std::string& value) {
		if (!Load(guid)) return;
		ScriptEngine::SetDataAssetField(guid, fieldName.c_str(), value.c_str());
	}

	std::string DataAssetManager::GetTypeName(uint64_t guid) {
		std::lock_guard<std::mutex> lock(s_Mutex);
		auto it = s_Loaded.find(guid);
		return it != s_Loaded.end() ? it->second.Type : std::string();
	}

	bool DataAssetManager::Save(uint64_t guid) {
		const std::string path = AssetRegistry::ResolvePath(guid);
		if (path.empty() || !Load(guid))
			return false;

		// A rejected external edit leaves the previous instance live. Check the file even before the next reload.
		std::string diskType;
		if (!ReadDocument(path, diskType, nullptr) || diskType != GetTypeName(guid))
			return false;

		// GetDataAssetFields returns the inspector field array [{name,type,value,...}];
		// persist only the name->value pairs (metadata comes from the class attributes).
		const char* fieldsJson = ScriptEngine::GetDataAssetFields(guid);
		Json::Value parsed;
		if (!fieldsJson || !Json::TryParseUnique(fieldsJson, parsed) || !parsed.IsArray()) {
			FNK_CORE_ERROR_TAG("DataAsset", "Could not read live fields for '{}'", path);
			return false;
		}

		Json::Value root = Json::Value::MakeObject();
		root.AddMember("version", Json::Value(k_DataAssetVersion));
		root.AddMember("type", Json::Value(diskType));

		Json::Value fields = Json::Value::MakeObject();
		for (const Json::Value& field : parsed.GetArray()) {
			const Json::Value* key = field.FindMember("name");
			const Json::Value* value = field.FindMember("value");
			const std::string name = key ? key->AsStringOr() : std::string();
			if (name.empty() || fields.FindMember(name) || !value || !value->IsString()) {
				FNK_CORE_ERROR_TAG("DataAsset", "Invalid live field for '{}'", path);
				return false;
			}
			fields.AddMember(name, *value);
		}
		root.AddMember("fields", std::move(fields));

		if (!SceneSerializerStorage::WriteRootToFile(path, root, ResolveFormat())) {
			FNK_CORE_ERROR_TAG("DataAsset", "Failed to write '{}'", path);
			return false;
		}
		KnownFileStamps::Record(path);
		return true;
	}

	uint64_t DataAssetManager::Create(const std::string& path, const std::string& typeName) {
		Json::Value root = Json::Value::MakeObject();
		root.AddMember("version", Json::Value(k_DataAssetVersion));
		root.AddMember("type", Json::Value(typeName));
		root.AddMember("fields", Json::Value::MakeObject());

		if (!SceneSerializerStorage::WriteRootToFile(path, root, ResolveFormat())) {
			FNK_CORE_ERROR_TAG("DataAsset", "Failed to write new data asset '{}'", path);
			return 0;
		}
		KnownFileStamps::Record(path);

		// Mints (and persists, via .meta) a stable GUID for the new file.
		return AssetRegistry::GetOrCreateAssetUUID(path);
	}

}

namespace Funke {
    size_t DataAssetManager::GetLoadedCount() {
        std::lock_guard<std::mutex> lock(s_Mutex);
        return s_Loaded.size();
    }
}
