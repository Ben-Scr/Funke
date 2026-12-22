#include "pch.hpp"
#include "SceneSchema.hpp"

#include "Core/PackageHost.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <set>

// Component schemas come from the engine itself: every registered component is default-constructed on a scratch
// entity and written by the real serializer, so the keys and value types are the ones a save produces.
namespace Funke::Cli::SceneSchema {

	namespace {
		using Json::Value;

		Value Typed(std::string_view type) {
			Value schema = Value::MakeObject();
			schema.AddMember("type", std::string(type));
			return schema;
		}

		Value TypeUnion(std::initializer_list<const char*> types) {
			Value list = Value::MakeArray();
			for (const char* type : types) list.Append(std::string(type));
			Value schema = Value::MakeObject();
			schema.AddMember("type", std::move(list));
			return schema;
		}

		Value Described(Value schema, std::string description) {
			schema.AddMember("description", std::move(description));
			return schema;
		}

		// Ids are uint64 written as decimal strings; readers also take plain numbers.
		Value IdSchema(std::string description) {
			Value text = Typed("string");
			text.AddMember("pattern", std::string("^[0-9]+$"));
			Value options = Value::MakeArray();
			options.Append(std::move(text));
			options.Append(Typed("integer"));
			Value schema = Value::MakeObject();
			schema.AddMember("anyOf", std::move(options));
			return Described(std::move(schema), std::move(description));
		}

		// Nested objects stay open: some are maps whose keys depend on the content (names, paths, ids).
		Value FromValue(const Value& value, bool closeObject) {
			if (value.IsBool()) return Typed("boolean");
			if (value.IsNumber()) return Typed("number");
			if (value.IsString()) return Typed("string");
			if (value.IsArray()) {
				Value schema = Typed("array");
				const auto& items = value.GetArray();
				if (!items.empty() && !items.front().IsNull()) {
					bool sameType = std::all_of(items.begin(), items.end(), [&](const Value& item) {
						return (item.IsObject() && items.front().IsObject()) || (item.IsArray() && items.front().IsArray())
							|| (item.IsNumber() && items.front().IsNumber()) || (item.IsString() && items.front().IsString())
							|| (item.IsBool() && items.front().IsBool());
					});
					if (sameType) {
						Value item = items.front().IsObject() ? Typed("object") : FromValue(items.front(), false);
						schema.AddMember("items", std::move(item));
					}
				}
				return schema;
			}
			if (value.IsObject()) {
				Value schema = Typed("object");
				Value properties = Value::MakeObject();
				for (const auto& [key, member] : value.GetObject()) {
					if (!member.IsNull()) properties.AddMember(key, FromValue(member, false));
				}
				schema.AddMember("properties", std::move(properties));
				if (closeObject) schema.AddMember("additionalProperties", false);
				return schema;
			}
			return Value::MakeObject();
		}

		constexpr std::string_view k_ProbeKey = "$funkeSchemaProbe";

		// Collects the keys the loader looks up on objects carrying the probe key (the component under test or a copy).
		class ProbeRecorder final : public Json::KeyLookupRecorder {
		public:
			std::set<std::string> Keys;
			bool WasEnumerated = false;

			void Looked(const Value& object, std::string_view key) override {
				if (key != k_ProbeKey && IsProbe(object)) Keys.emplace(key);
			}
			void Enumerated(const Value& object) override {
				if (IsProbe(object)) WasEnumerated = true;
			}

		private:
			bool m_Inside = false;

			bool IsProbe(const Value& object) {
				if (m_Inside) return false;
				m_Inside = true;
				bool found = false;
				for (const auto& [key, member] : object.GetObject()) {
					if (key == k_ProbeKey) { found = true; break; }
				}
				m_Inside = false;
				return found;
			}
		};

		// Loads a one-entity scene whose component is `probe` and records what the reader asked for.
		void RecordReads(const std::string& componentKey, const Value& probe, ProbeRecorder& recorder) {
			Value component = probe.IsObject() ? probe : Value::MakeObject();
			component.AddMember(std::string(k_ProbeKey), true);
			Value entity = Value::MakeObject();
			entity.AddMember("uuid", std::string("1"));
			entity.AddMember("name", std::string("Schema"));
			entity.AddMember(componentKey, std::move(component));
			Value entities = Value::MakeArray();
			entities.Append(std::move(entity));
			Value root = Value::MakeObject();
			root.AddMember("version", 1);
			root.AddMember("entities", std::move(entities));
			auto scene = Scene::CreateDetachedScene("##SceneSchemaRead");
			const SceneSerializer::NewSceneLoadScope newScene(*scene);
			Json::SetKeyLookupRecorder(&recorder);
			try { (void)SceneSerializer::DeserializeScene(*scene, root, "funke schema"); }
			catch (...) {}
			Json::SetKeyLookupRecorder(nullptr);
		}

		struct ComponentSchema {
			std::string Key;
			std::string DisplayName;
			Value Schema;
		};

		std::vector<ComponentSchema> CollectComponents(const std::set<std::string>& reserved) {
			std::vector<ComponentSchema> components;
			std::map<uint32_t, std::string> packageByOwner;
			for (const LoadedPackage& package : PackageHost::GetLoaded()) packageByOwner.emplace(package.OwnerId, package.Name);
			ComponentRegistry& registry = SceneManager::GetComponentRegistryOrBuiltIn();
			std::vector<const ComponentInfo*> infos;
			registry.ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) { infos.push_back(&info); });
			for (const ComponentInfo* info : infos) {
				if (info->serializedName.empty() || reserved.contains(info->serializedName) || !info->add) continue;
				auto scene = Scene::CreateDetachedScene("##SceneSchema");
				// An empty entity: CreateEntity's Transform2D would block every 3D component.
				Entity entity = scene->CreateEmptyEntity();
				if (!registry.AddWithDependencies(entity, *info)) continue;
				const Value value = SceneSerializer::SerializeComponent(*scene, entity.GetHandle(), info->serializedName);
				if (value.IsNull()) continue;
				ComponentSchema component{ info->serializedName, info->displayName, Value() };
				if (!value.IsObject()) {
					component.Schema = FromValue(value, false);
				}
				else {
					// Writers skip keys at their defaults, so the accepted keys are what the reader looks up, read
					// once with the defaults and once with an empty object (keys read only when others are absent).
					ProbeRecorder recorder;
					RecordReads(info->serializedName, value, recorder);
					RecordReads(info->serializedName, Value::MakeObject(), recorder);
					// Keys read only for other values of a small integer (a shape or mode switch).
					for (const auto& [key, member] : value.GetObject()) {
						if (!member.IsNumber()) continue;
						const double current = member.AsDoubleOr(0.0);
						if (current != static_cast<double>(static_cast<int>(current)) || current < 0.0 || current > 8.0) continue;
						for (int option = 0; option <= 5; ++option) {
							if (option == static_cast<int>(current)) continue;
							Value variant = value;
							variant.AddMember(key, option);
							RecordReads(info->serializedName, variant, recorder);
						}
					}
					component.Schema = FromValue(value, !recorder.WasEnumerated);
					Value& properties = *component.Schema.FindMember("properties");
					for (const std::string& key : recorder.Keys) {
						if (!properties.FindMember(key)) properties.AddMember(key, Value::MakeObject());
					}
				}
				std::string description = info->displayName + " component";
				if (!info->subcategory.empty()) description += " (" + info->subcategory + ")";
				if (const auto package = packageByOwner.find(info->ownerId); info->ownerId != 0 && package != packageByOwner.end()) {
					description += " from package " + package->second;
				}
				description += ". Keys and types as the engine writes them; omitted keys keep their defaults.";
				component.Schema.AddMember("description", std::move(description));
				components.push_back(std::move(component));
			}
			std::sort(components.begin(), components.end(), [](const ComponentSchema& a, const ComponentSchema& b) { return a.Key < b.Key; });
			return components;
		}

		Value ScriptsSchema() {
			Value entry = Typed("object");
			Value properties = Value::MakeObject();
			properties.AddMember("className", Described(Typed("string"), "Script class, namespace-qualified when it has one"));
			properties.AddMember("type", Described(Typed("string"), "\"Managed\" (C#), \"Native\" (C++) or \"Bolt\""));
			entry.AddMember("properties", std::move(properties));
			Value required = Value::MakeArray();
			required.Append(std::string("className"));
			entry.AddMember("required", std::move(required));
			Value schema = Typed("array");
			schema.AddMember("items", std::move(entry));
			return Described(std::move(schema), "Scripts attached to the entity, in execution order");
		}

		Value ScriptFieldsSchema() {
			Value field = Typed("object");
			Value properties = Value::MakeObject();
			properties.AddMember("name", Typed("string"));
			properties.AddMember("type", Described(Typed("string"), "Field type tag such as int, float, string, vector3, entity, dataasset:<Class>"));
			properties.AddMember("value", Described(Value::MakeObject(), "Scalar values are strings (\"9\", \"0,1,0\"); entity and asset references are uuid/GUID strings"));
			field.AddMember("properties", std::move(properties));
			Value required = Value::MakeArray();
			required.Append(std::string("name"));
			field.AddMember("required", std::move(required));
			Value list = Typed("array");
			list.AddMember("items", std::move(field));
			Value schema = Typed("object");
			schema.AddMember("additionalProperties", std::move(list));
			return Described(std::move(schema), "Saved Inspector values per script class name");
		}

		const std::set<std::string>& ReservedEntityKeys() {
			static const std::set<std::string> keys{
				"uuid", "name", "parentUuid", "childIndex", "disabled", "static", "deadly",
				"Scripts", "ScriptFields", "ManagedComponents", "ComponentOrder",
				"Origin", "SceneGUID", "PrefabGUID", "Overrides", "EntityOverrides", "PrefabRef", "sourceUuid", "RuntimeID" };
			return keys;
		}

		Value EntitySchema(const std::vector<ComponentSchema>& components) {
			Value properties = Value::MakeObject();
			properties.AddMember("uuid", IdSchema("Stable non-zero id, unique in the file. Always set it: references and parentUuid point at it"));
			properties.AddMember("name", Typed("string"));
			properties.AddMember("parentUuid", IdSchema("uuid of the parent entity; missing or unresolved = root"));
			properties.AddMember("childIndex", Described(Typed("integer"), "Order among siblings"));
			properties.AddMember("disabled", Described(Typed("boolean"), "true = inactive. There is no active key"));
			properties.AddMember("static", Typed("boolean"));
			properties.AddMember("deadly", Typed("boolean"));
			properties.AddMember("Scripts", ScriptsSchema());
			properties.AddMember("ScriptFields", ScriptFieldsSchema());
			properties.AddMember("ManagedComponents", Typed("array"));
			properties.AddMember("ComponentOrder", Typed("object"));
			properties.AddMember("Origin", Described(Typed("string"), "\"Prefab\" on a prefab instance root"));
			properties.AddMember("SceneGUID", IdSchema("Instance identity of a prefab instance"));
			properties.AddMember("PrefabGUID", IdSchema("GUID of the .prefab asset this entity instantiates (from its .meta)"));
			properties.AddMember("Overrides", Described(Typed("object"), "Prefab instance overrides: \"Component.key\" -> value"));
			properties.AddMember("EntityOverrides", Described(Typed("object"), "Overrides of prefab child entities, keyed by their uuid"));
			properties.AddMember("PrefabRef", Described(Typed("string"), "Base prefab of a variant (GUID or Assets-relative path)"));
			properties.AddMember("sourceUuid", IdSchema("Written by the editor for prefab children; do not author"));
			properties.AddMember("RuntimeID", IdSchema("Written by the editor; do not author"));
			for (const ComponentSchema& component : components) properties.AddMember(component.Key, component.Schema);

			Value schema = Typed("object");
			schema.AddMember("properties", std::move(properties));
			// Components of packages that were not loaded (no --project, or no loadable native build) stay open.
			schema.AddMember("additionalProperties", Described(Typed("object"),
				"A component of an optional package that was not loaded; built-in and loaded package components are listed by name"));
			return schema;
		}

		// Which package components the schema lists by name.
		std::string PackageCoverage() {
			std::string names;
			for (const LoadedPackage& package : PackageHost::GetLoaded()) names += (names.empty() ? "" : ", ") + package.Name;
			if (names.empty()) return "Components of optional packages are accepted as any object; `--project <dir>` lists the project's.";
			return "Includes the components of the loaded packages " + names + "; other package components are accepted as any object.";
		}

		Value Envelope(std::string_view kind, std::string title, std::string description) {
			Value schema = Value::MakeObject();
			schema.AddMember("$schema", std::string("https://json-schema.org/draft/2020-12/schema"));
			schema.AddMember("$id", "urn:funke:schema:" + std::string(kind));
			schema.AddMember("title", std::move(title));
			schema.AddMember("description", std::move(description));
			schema.AddMember("type", std::string("object"));
			return schema;
		}

		Value SystemsSchema() {
			Value object = Typed("object");
			Value properties = Value::MakeObject();
			properties.AddMember("className", Typed("string"));
			properties.AddMember("enabled", Typed("boolean"));
			Value fields = Typed("object");
			fields.AddMember("additionalProperties", Typed("string"));
			properties.AddMember("fields", Described(std::move(fields), "Field values as strings; any other type fails the whole scene"));
			object.AddMember("properties", std::move(properties));
			Value required = Value::MakeArray();
			required.Append(std::string("className"));
			object.AddMember("required", std::move(required));
			Value options = Value::MakeArray();
			options.Append(Described(Typed("string"), "SceneSystem class name"));
			options.Append(std::move(object));
			Value item = Value::MakeObject();
			item.AddMember("anyOf", std::move(options));
			Value schema = Typed("array");
			schema.AddMember("items", std::move(item));
			return Described(std::move(schema), "SceneSystems of the scene");
		}
	}

	bool IsEntityKey(std::string_view key) {
		return ReservedEntityKeys().contains(std::string(key));
	}

	const std::map<std::string, std::set<std::string>>& AcceptedComponentKeys() {
		static const std::map<std::string, std::set<std::string>> keys = [] {
			std::map<std::string, std::set<std::string>> result;
			for (const ComponentSchema& component : CollectComponents(ReservedEntityKeys())) {
				const Value* closed = component.Schema.FindMember("additionalProperties");
				const Value* properties = component.Schema.FindMember("properties");
				if (!closed || !closed->IsBool() || closed->AsBoolOr(true) || !properties) continue;
				auto& accepted = result[component.Key];
				for (const auto& [key, member] : properties->GetObject()) accepted.insert(key);
			}
			return result;
		}();
		return keys;
	}

	Value Build(std::string_view kind) {
		const std::vector<ComponentSchema> components = CollectComponents(ReservedEntityKeys());
		Value defs = Value::MakeObject();
		defs.AddMember("entity", EntitySchema(components));
		Value entityRef = Value::MakeObject();
		entityRef.AddMember("$ref", std::string("#/$defs/entity"));
		Value entities = Typed("array");
		entities.AddMember("items", entityRef);

		if (kind == "scene") {
			Value schema = Envelope(kind, "Funke scene (.scene, JSON)",
				"A scene file. Generated from the engine's component registry by `funke schema scene`. " + PackageCoverage()
				+ " JSON only: binary scenes start with FNKSCNB.");
			Value properties = Value::MakeObject();
			Value version = Described(Typed("integer"), "Format version; 2 and above are rejected");
			version.AddMember("minimum", 0);
			version.AddMember("maximum", 1);
			properties.AddMember("version", std::move(version));
			properties.AddMember("name", Described(Typed("string"), "Keep equal to the file name"));
			properties.AddMember("sceneId", IdSchema("Optional; omit in hand-written scenes"));
			properties.AddMember("systems", SystemsSchema());
			properties.AddMember("entities", Described(std::move(entities), "All entities of the scene, flat; hierarchy via parentUuid"));
			schema.AddMember("properties", std::move(properties));
			Value required = Value::MakeArray();
			required.Append(std::string("entities"));
			schema.AddMember("required", std::move(required));
			schema.AddMember("additionalProperties", false);
			schema.AddMember("$defs", std::move(defs));
			return schema;
		}

		Value schema = Envelope(kind, "Funke prefab (.prefab, JSON)",
			"A prefab file. Generated from the engine's component registry by `funke schema prefab`. The first entity in "
			"Entities is the root. " + PackageCoverage());
		Value properties = Value::MakeObject();
		properties.AddMember("version", Typed("integer"));
		Value type = Typed("string");
		Value types = Value::MakeArray();
		types.Append(std::string("Prefab"));
		type.AddMember("enum", std::move(types));
		properties.AddMember("type", std::move(type));
		properties.AddMember("Entities", Described(std::move(entities), "Root first, then its descendants; hierarchy via parentUuid"));
		properties.AddMember("AssetGUID", IdSchema("Older single-entity layout: the prefab's GUID"));
		properties.AddMember("Entity", Described(entityRef, "Older single-entity layout"));
		properties.AddMember("prefab", Described(entityRef, "Older single-entity layout"));
		schema.AddMember("properties", std::move(properties));
		Value anyOf = Value::MakeArray();
		for (const char* key : { "Entities", "Entity" }) {
			Value option = Value::MakeObject();
			Value required = Value::MakeArray();
			required.Append(std::string(key));
			option.AddMember("required", std::move(required));
			anyOf.Append(std::move(option));
		}
		schema.AddMember("anyOf", std::move(anyOf));
		schema.AddMember("additionalProperties", false);
		schema.AddMember("$defs", std::move(defs));
		return schema;
	}

} // namespace Funke::Cli::SceneSchema
