#include <pch.hpp>
#include "Bridge/EditorSceneQuery.hpp"
#include "Bridge/EditorSceneEdit.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "DevTools/EditorBridge.hpp"
#include "Inspector/PropertyJson.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptComponentInspector.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Bridge/EditorBridgeHost.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <set>

namespace Funke {

	namespace {
		std::string String(const Json::Value& object, std::string_view key) {
			const auto* value = object.FindMember(key);
			return value ? value->AsStringOr() : std::string();
		}

		Json::Value Error(std::string_view code, std::string_view message) {
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("formatVersion", 1);
			result.AddMember("ok", false);
			result.AddMember("code", std::string(code));
			result.AddMember("error", std::string(message));
			return result;
		}

		// Asset paths inside the project are returned as Assets/..., the form agents pass back to prefab.instantiate.
		std::string ProjectRelative(std::string path) {
			if (const FunkeProject* project = ProjectManager::GetCurrentProject(); project && !path.empty()) {
				std::error_code error;
				const auto relative = std::filesystem::relative(Path::FromUtf8(path), Path::FromUtf8(project->RootDirectory), error);
				if (!error && !relative.empty() && *relative.begin() != "..") path = Path::ToUtf8(relative.generic_u8string());
			}
			return path;
		}

		// Null when the entity is not part of a prefab instance. Overrides are computed only on request (edit context).
		Json::Value PrefabSummary(Scene& scene, EntityHandle handle, bool withOverrides) {
			const uint64_t guid = static_cast<uint64_t>(scene.GetPrefabGUID(handle));
			if (scene.GetEntityOrigin(handle) != EntityOrigin::Prefab || guid == 0) return Json::Value();
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("guid", std::to_string(guid));
			result.AddMember("path", ProjectRelative(AssetRegistry::ResolvePath(guid)));
			const EntityHandle root = SceneSerializer::GetPrefabInstanceRoot(scene, handle);
			result.AddMember("instanceRootId", std::to_string(scene.GetEntityPersistentID(root != entt::null ? root : handle)));
			result.AddMember("isInstanceRoot", root == handle);
			if (withOverrides) {
				Json::Value overrides = Json::Value::MakeObject(), paths = Json::Value::MakeArray();
				if (SceneSerializer::ComputeInstanceOverrides(scene, handle, overrides) && overrides.IsObject())
					for (const auto& [overridePath, _] : overrides.GetMembers()) paths.Append(overridePath);
				result.AddMember("overrides", std::move(paths));
				result.AddMember("instanceHasOverrides", root != entt::null && SceneSerializer::HasPrefabInstanceOverrides(scene, root));
			}
			return result;
		}

		std::vector<const ComponentInfo*> Components() {
			std::vector<const ComponentInfo*> result;
			SceneManager::GetComponentRegistry().ForEachComponentInfo([&](auto, const ComponentInfo& info) {
				if (!info.serializedName.empty()) result.push_back(&info);
			});
			std::sort(result.begin(), result.end(), [](auto* a, auto* b) { return a->serializedName < b->serializedName; });
			return result;
		}

		Json::Value PropertySchema(const PropertyDescriptor& property) {
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("path", property.Name);
			result.AddMember("displayName", property.DisplayName);
			result.AddMember("type", std::string(ToString(property.Type)));
			const bool supported = PropertyJson::IsSupported(property);
			result.AddMember("supported", supported);
			result.AddMember("readable", supported && static_cast<bool>(property.Get));
			result.AddMember("writable", supported && static_cast<bool>(property.Set) && !property.Metadata.ReadOnly);
			result.AddMember("conditional", static_cast<bool>(property.Metadata.EnabledIfFn));
			if (!supported) result.AddMember("reason", "unsupported_field_type");
			else if (property.Metadata.ReadOnly || !property.Set) result.AddMember("reason", "read_only_property");
			if (property.Metadata.HasClamp) {
				result.AddMember("minimum", property.Metadata.ClampMin);
				result.AddMember("maximum", property.Metadata.ClampMax);
			}
			if (property.Metadata.HasDragClamp) {
				result.AddMember("dragMinimum", property.Metadata.DragClampMin);
				result.AddMember("dragMaximum", property.Metadata.DragClampMax);
			}
			if (property.Metadata.Enum) {
				Json::Value options = Json::Value::MakeArray();
				for (const auto& option : property.Metadata.Enum->Options) {
					Json::Value item = Json::Value::MakeObject();
					item.AddMember("name", option.Name);
					item.AddMember("value", std::to_string(option.Value));
					options.Append(std::move(item));
				}
				result.AddMember("enumValues", std::move(options));
			}
			if (property.Metadata.ListItemType != PropertyType::None)
				result.AddMember("itemType", std::string(ToString(property.Metadata.ListItemType)));
			if (!property.Metadata.ListItemFields.empty()) {
				auto columns = Json::Value::MakeObject();
				for (const auto& column : property.Metadata.ListItemFields)
					columns.AddMember(column.Name, std::string(ToString(column.Type)));
				result.AddMember("itemFields", std::move(columns));
			}
			result.AddMember("componentType", property.Metadata.ComponentTypeName);
			result.AddMember("assetKind", static_cast<int>(property.Metadata.AssetKindFilter));
			result.AddMember("textureSlices", !property.Metadata.SuppressTextureSlices);
			Json::Value branches = Json::Value::MakeArray();
			for (const auto& branch : property.VariantBranches) {
				Json::Value item = Json::Value::MakeObject();
				item.AddMember("tag", std::to_string(branch.TagValue));
				Json::Value fields = Json::Value::MakeArray();
				for (const auto& nested : branch.Properties) fields.Append(PropertySchema(nested));
				item.AddMember("fields", std::move(fields));
				branches.Append(std::move(item));
			}
			result.AddMember("variants", std::move(branches));
			return result;
		}

		Json::Value ComponentSchema(const ComponentInfo& info, const std::vector<const ComponentInfo*>& all) {
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("component", info.serializedName);
			result.AddMember("displayName", info.displayName);
			result.AddMember("moduleActive", info.IsModuleActive());
			result.AddMember("customDrawer", info.drawInspector != nullptr);
			Json::Value dependencies = Json::Value::MakeArray(), conflicts = Json::Value::MakeArray();
			for (const auto* other : all) {
				if (std::find(info.dependsOn.begin(), info.dependsOn.end(), other->typeId) != info.dependsOn.end()) dependencies.Append(other->serializedName);
				if (std::find(info.conflictsWith.begin(), info.conflictsWith.end(), other->typeId) != info.conflictsWith.end()
					|| std::find(other->conflictsWith.begin(), other->conflictsWith.end(), info.typeId) != other->conflictsWith.end()) conflicts.Append(other->serializedName);
			}
			result.AddMember("dependencies", std::move(dependencies));
			result.AddMember("conflicts", std::move(conflicts));
			Json::Value fields = Json::Value::MakeArray();
			for (const auto& property : info.properties) fields.Append(PropertySchema(property));
			result.AddMember("fields", std::move(fields));
			const std::string signature = std::to_string(SceneManager::GetComponentRegistry().GetGeneration()) + ":"
				+ std::to_string(ScriptSystem::GetCompletedRebuildCount()) + ":" + Json::Stringify(result);
			result.AddMember("schemaRevision", std::to_string(detail::FnvHash64(signature)));
			return result;
		}

		Json::Value ReadProperties(Entity entity, const std::vector<PropertyDescriptor>& properties, std::string_view selected,
			bool& found, const std::string& prefix = {}) {
			Json::Value fields = Json::Value::MakeArray();
			for (const auto& property : properties) {
				const std::string path = prefix + property.Name;
				const bool include = selected.empty() || selected == path;
				PropertyValue value;
				std::string error;
				Json::Value encoded;
				bool readable = false;
				if (include || !property.VariantBranches.empty()) {
					if (!PropertyJson::IsSupported(property)) error = "unsupported_field_type";
					else if (!property.Get) error = "unreadable_property";
					else {
						value = property.Get(entity);
						readable = PropertyJson::Encode(property, value, encoded, error);
					}
				}
				if (include) {
					found = true;
					Json::Value field = PropertySchema(property);
					*field.FindMember("path") = Json::Value(path);
					field.AddMember("ok", readable);
					if (readable) field.AddMember("value", std::move(encoded));
					else field.AddMember("code", error);
					if (property.Metadata.EnabledIfFn && !property.Metadata.EnabledIfFn(entity)) {
						*field.FindMember("writable") = Json::Value(false);
						field.AddMember("disabledReason", "condition_not_met");
					}
					fields.Append(std::move(field));
				}
				if (readable) for (const auto& branch : property.VariantBranches) {
					if (value.IntValue != branch.TagValue) continue;
					auto nested = ReadProperties(entity, branch.Properties, selected, found, path + ".");
					for (auto& field : nested.GetArray()) fields.Append(std::move(field));
				}
			}
			return fields;
		}
	}

	EditorSceneQuery::EditorSceneQuery() : m_SessionId(EditorBridge::GenerateToken()) {}

	std::string EditorSceneQuery::SchemaRevision() const {
		const auto all = Components();
		std::string signature;
		for (const auto* info : all) signature += String(ComponentSchema(*info, all), "schemaRevision") + ":";
		return std::to_string(detail::FnvHash64(signature));
	}

	void EditorSceneQuery::Sync(EditorBridgeHost& editor) {
		EditorBridgeHost::BridgePrefabEdit edit = editor.GetBridgePrefabEdit();
		m_PrefabScene = std::move(edit.EditScene);
		m_PrefabPath = std::move(edit.Path);
		m_PrefabRoot = edit.Root;
		m_PrefabDirty = edit.Dirty;
		m_Host = &editor;
		m_AutoSavePrefabs = editor.BridgeAutoSavePrefabs();
		Refresh();
	}

	bool EditorSceneQuery::IsPrefabScene(const std::weak_ptr<Scene>& scene) const {
		return !m_PrefabScene.expired() && !scene.owner_before(m_PrefabScene) && !m_PrefabScene.owner_before(scene);
	}

	void EditorSceneQuery::Refresh() {
		const bool playing = Application::GetIsPlaying();
		auto loaded = SceneManager::GetLoadedScenes();
		if (m_Host) std::erase_if(loaded, [&](const auto& weak) { return weak.lock().get() == m_Host->BridgeOverlay(); });
		if (!m_PrefabScene.expired()) loaded.push_back(m_PrefabScene);
		for (auto it = m_Instances.begin(); it != m_Instances.end();) {
			const bool present = std::any_of(loaded.begin(), loaded.end(), [&](const auto& weak) {
				return !weak.owner_before(it->first) && !it->first.owner_before(weak);
			});
			if (it->first.expired() || !present) it = m_Instances.erase(it);
			else {
				const auto generation = it->first.lock()->GetContentGeneration();
				if (playing != m_Playing || generation != it->second.ContentGeneration) it->second.Generation = std::to_string(m_NextId++);
				it->second.ContentGeneration = generation;
				++it;
			}
		}
		m_Playing = playing;
		for (const auto& weak : loaded) {
			if (!weak.expired() && !m_Instances.contains(weak)) {
				const std::string id = std::to_string(m_NextId++);
				m_Instances.emplace(weak, Instance{ id, id, weak.lock()->GetContentGeneration() });
			}
		}
	}

	Json::Value EditorSceneQuery::Describe(Scene& scene, const Instance& instance) const {
		Json::Value result = Json::Value::MakeObject();
		result.AddMember("formatVersion", 1);
		result.AddMember("ok", true);
		result.AddMember("editorSessionId", m_SessionId);
		result.AddMember("sceneId", instance.Id);
		result.AddMember("sceneInstanceId", instance.Generation);
		result.AddMember("context", m_Playing ? "runtime" : "edit");
		const auto prefabScene = m_PrefabScene.lock();
		const bool prefabMode = prefabScene && prefabScene.get() == &scene;
		result.AddMember("kind", prefabMode ? "prefab" : "scene");
		result.AddMember("name", prefabMode ? Path::ToUtf8(Path::FromUtf8(m_PrefabPath).stem()) : scene.GetName());
		if (prefabMode) {
			result.AddMember("prefab", ProjectRelative(m_PrefabPath));
			result.AddMember("rootId", scene.IsValid(m_PrefabRoot) ? std::to_string(scene.GetEntityPersistentID(m_PrefabRoot)) : std::string("0"));
		}
		result.AddMember("revision", std::to_string(scene.GetRevision()));
		result.AddMember("schemaRevision", SchemaRevision());
		result.AddMember("dirty", scene.IsDirty());
		result.AddMember("frame", std::to_string(Time::GetFrameCount()));
		result.AddMember("gameTime", static_cast<double>(Time::GetTimeSinceStartup()));
		result.AddMember("consistency", "single_response");
		return result;
	}

	Json::Value EditorSceneQuery::Execute(std::string_view command, const Json::Value& args) {
		Refresh();
		if (!args.IsObject() || Json::Stringify(args).size() > 32768) return Error("invalid_arguments", "Expected an object of at most 32768 bytes");
		if (command == "apply-status") {
			if (String(args, "editorSessionId") != m_SessionId) return Error("stale_editor_session", "Query the current scene state");
			const auto found = m_Requests.find(String(args, "requestId"));
			if (found == m_Requests.end()) return Error("outcome_unknown", "Request outcome is not known in this editor session");
			if (std::chrono::steady_clock::now() - found->second.Completed > std::chrono::minutes(10)) return Error("outcome_expired", "Result retention expired; query the current scene state");
			return found->second.Result;
		}
		if (command == "scenes") {
			Json::Value result = Json::Value::MakeObject(), scenes = Json::Value::MakeArray();
			result.AddMember("formatVersion", 1);
			result.AddMember("ok", true);
			for (const auto& [weak, instance] : m_Instances) if (const auto scene = weak.lock()) scenes.Append(Describe(*scene, instance));
			result.AddMember("scenes", std::move(scenes));
			return result;
		}
		const auto all = Components();
		const std::string component = String(args, "component");
		const ComponentInfo* info = nullptr;
		if (!component.empty()) {
			for (const auto* candidate : all) if (candidate->serializedName == component) info = candidate;
		}
		if (command == "schema" && !component.starts_with("script:") && !component.starts_with("managed:")) {
			if (!info) return Error("component_not_found", "Use the serialized component name from entities");
			Json::Value result = ComponentSchema(*info, all);
			result.AddMember("formatVersion", 1);
			result.AddMember("ok", true);
			return result;
		}
		const std::string sceneId = String(args, "sceneId");
		for (const auto& [weak, instance] : m_Instances) {
			if (instance.Id != sceneId) continue;
			const auto scene = weak.lock();
			if (!scene) break;
			if ((!String(args, "editorSessionId").empty() && String(args, "editorSessionId") != m_SessionId)
				|| (!String(args, "sceneInstanceId").empty() && String(args, "sceneInstanceId") != instance.Generation)) {
				return Error("stale_scene_instance", "Query scenes again after an editor restart, scene reload or Play/Stop");
			}
			if (!String(args, "context").empty() && String(args, "context") != (m_Playing ? "runtime" : "edit")) {
				return Error("context_mismatch", "Requested scene context is not loaded");
			}
			Json::Value result = Describe(*scene, instance);
			std::vector<std::pair<uint64_t, Entity>> entities;
			for (auto handle : scene->GetRegistry().view<EntityMetaDataComponent>()) {
				if (m_Host && m_Host->BridgeHidden(*scene, handle)) continue;
				entities.emplace_back(scene->GetEntityPersistentID(handle), scene->GetEntity(handle));
			}
			std::sort(entities.begin(), entities.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
			if (command == "entities") {
				if (!component.empty() && !info) return Error("component_not_found", "Unknown component filter");
				int limit = 100;
				if (const auto* requested = args.FindMember("limit")) {
					const double n = requested->AsDoubleOr(-1);
					if (!requested->IsNumber() || n < 1 || n > 500 || std::floor(n) != n) return Error("invalid_arguments", "limit must be an integer from 1 to 500");
					limit = static_cast<int>(n);
				}
				const std::string cursor = String(args, "cursor");
				const std::string query = String(args, "name") + "|" + component + "|" + String(args, "parentId");
				const std::string prefix = m_SessionId + ":" + instance.Generation + ":" + std::to_string(scene->GetRevision()) + ":"
					+ std::to_string(detail::FnvHash64(query)) + ":";
				uint64_t after = 0;
				if (!cursor.empty()) {
					if (!cursor.starts_with(prefix)) return Error("stale_cursor", "Scene or query changed; restart pagination");
					const auto suffix = std::string_view(cursor).substr(prefix.size());
					const auto parsed = std::from_chars(suffix.data(), suffix.data() + suffix.size(), after);
					if (parsed.ec != std::errc{} || parsed.ptr != suffix.data() + suffix.size()) return Error("invalid_cursor", "Invalid cursor");
				}
				Json::Value rows = Json::Value::MakeArray();
				uint64_t last = 0;
				bool more = false;
				for (auto& [id, entity] : entities) {
					if (id <= after) continue;
					if (!String(args, "name").empty() && entity.GetName().find(String(args, "name")) == std::string::npos) continue;
					if (info && (!info->has || !info->has(entity))) continue;
					const Entity parent = entity.GetParent();
					const std::string parentId = parent.IsValid() ? std::to_string(scene->GetEntityPersistentID(parent.GetHandle())) : "0";
					if (!String(args, "parentId").empty() && parentId != String(args, "parentId")) continue;
					if (rows.GetArray().size() >= static_cast<size_t>(limit)) { more = true; break; }
					Json::Value row = Json::Value::MakeObject(), components = Json::Value::MakeArray();
					row.AddMember("id", std::to_string(id));
					row.AddMember("name", entity.GetName());
					row.AddMember("parentId", parentId);
					for (const auto* type : all) if (type->has && type->has(entity)) components.Append(type->serializedName);
					if (entity.HasComponent<ScriptComponent>()) for (const auto& script : entity.GetComponent<ScriptComponent>().Scripts) components.Append("script:" + script.GetClassName());
					if (entity.HasComponent<ScriptComponent>()) for (const auto& name : entity.GetComponent<ScriptComponent>().ManagedComponents) components.Append("managed:" + name);
					row.AddMember("components", std::move(components));
					if (Json::Value prefab = PrefabSummary(*scene, entity.GetHandle(), false); !prefab.IsNull()) row.AddMember("prefab", std::move(prefab));
					rows.Append(std::move(row));
					last = id;
				}
				result.AddMember("entities", std::move(rows));
				result.AddMember("nextCursor", more ? prefix + std::to_string(last) : std::string());
				return result;
			}
			if (command == "inspect" || command == "schema") {
				for (auto& [id, entity] : entities) {
					if (std::to_string(id) != String(args, "entityId")) continue;
					result.AddMember("entityId", std::to_string(id));
					Json::Value components = Json::Value::MakeArray();
					bool found = false, propertyFound = String(args, "property").empty();
					for (const auto* type : all) {
						if (!component.empty() && type->serializedName != component) continue;
						if (!type->has || !type->has(entity)) continue;
						found = true;
						Json::Value data = ComponentSchema(*type, all);
						data.AddMember("values", ReadProperties(entity, type->properties, String(args, "property"), propertyFound));
						components.Append(std::move(data));
					}
					for (auto& script : GetScriptInspectionProperties(entity)) {
						if (!component.empty() && script.Name != component) continue;
						found = true;
						Json::Value data = Json::Value::MakeObject();
						data.AddMember("component", script.Name);
						Json::Value fields = Json::Value::MakeArray();
						for (const auto& property : script.Properties) fields.Append(PropertySchema(property));
						data.AddMember("fields", std::move(fields));
						data.AddMember("schemaRevision", std::to_string(detail::FnvHash64(Json::Stringify(data)
							+ ":" + std::to_string(ScriptSystem::GetCompletedRebuildCount()))));
						data.AddMember("values", ReadProperties(entity, script.Properties, String(args, "property"), propertyFound));
						components.Append(std::move(data));
					}
					if (!found) return Error("component_not_found", "Component is not present on this entity");
					if (!propertyFound) return Error("property_not_found", "Property path is unknown or its variant is inactive");
					for (auto& data : components.GetArray()) for (auto& field : data.FindMember("values")->GetArray()) {
						if (m_Playing) {
							*field.FindMember("writable") = Json::Value(false);
							field.AddMember("contextReadOnly", true);
						}
						if (!String(args, "property").empty() && !field.FindMember("ok")->AsBoolOr(false)) {
							return Error(String(field, "code"), "Requested field cannot be read");
						}
					}
					result.AddMember("components", std::move(components));
					if (command == "inspect") {
						if (Json::Value prefab = PrefabSummary(*scene, entity.GetHandle(), !m_Playing); !prefab.IsNull()) result.AddMember("prefab", std::move(prefab));
					}
					if (Json::Stringify(result).size() > 1024 * 1024) return Error("query_limit_exceeded", "Select one component or property");
					return result;
				}
				return Error("entity_not_found", "Entity ID is not present in this scene");
			}
		}
		return Error("scene_not_found", "Pass an explicit sceneId from scenes");
	}

	Json::Value EditorSceneQuery::Apply(const Json::Value& args, EditorBridgeHost& editor) {
		Refresh();
		const auto* target = args.FindMember("target");
		if (!target || !target->IsObject() || String(*target, "editorSessionId") != m_SessionId) return Error("stale_editor_session", "Pass the current editorSessionId");
		const auto* version = args.FindMember("schemaVersion");
		if (!version || !version->IsNumber() || version->AsDoubleOr(0) != 1) return Error("invalid_format_version", "schemaVersion must be 1");
		const std::string id = String(args, "requestId");
		const std::string payload = Json::Stringify(args);
		if (id.empty() || id.size() > 128 || payload.size() > 1024 * 1024) return Error("invalid_arguments", "Expected a requestId of 1..128 bytes and a batch below 1 MiB");
		if (auto prior = m_Requests.find(id); prior != m_Requests.end()) {
			if (prior->second.Payload != payload) return Error("request_id_conflict", "This requestId already belongs to different content");
			if (std::chrono::steady_clock::now() - prior->second.Completed > std::chrono::minutes(10)) return Error("outcome_expired", "Result retention expired; do not automatically repeat the mutation");
			return prior->second.Result;
		}
		if (m_Requests.size() >= 4096) return Error("request_limit_exceeded", "This editor session has reached its 4096 mutation request limit");
		if (m_RequestBytes + payload.size() + 65536 > 32 * 1024 * 1024) return Error("request_limit_exceeded", "Mutation result retention has reached 32 MiB; start a new editor session");
		if (m_Playing || editor.IsPlayModeEntryPending() || String(*target, "context") != "edit") return Error("read_only_context", "Authoring requires Edit mode");
		for (const auto& [weak, instance] : m_Instances) {
			if (instance.Id != String(*target, "sceneId")) continue;
			const auto scene = weak.lock();
			if (!scene || String(*target, "sceneInstanceId") != instance.Generation) return Error("stale_scene_instance", "Query scenes again");
			if (String(args, "expectedRevision") != std::to_string(scene->GetRevision())) return Error("revision_conflict", "Scene changed since the query");
			if (String(args, "expectedSchemaRevision") != SchemaRevision()) return Error("schema_changed", "Query the schema again");
			if (IsPrefabScene(weak)) {
				// A prefab can't contain itself; the loader would refuse the saved file.
				const uint64_t edited = AssetRegistry::GetGUID(m_PrefabPath);
				if (const auto* operations = args.FindMember("operations"); operations && operations->IsArray() && edited != 0) {
					for (const auto& operation : operations->GetArray()) {
						if (String(operation, "op") == "prefab.instantiate" && EditorSceneEdit::ResolvePrefabGuid(String(operation, "prefab")) == edited)
							return Error("prefab_cycle", "A prefab can't contain an instance of itself");
					}
				}
			}
			const std::string before = std::to_string(scene->GetRevision());
			Json::Value result = EditorSceneEdit::Apply(*scene, editor.GetBridgeUndoStack(*scene), args,
				[&]() { editor.PrepareBridgeMutation(*scene); },
				[&](EntityHandle handle) { return editor.BridgeHidden(*scene, handle); });
			result.AddMember("formatVersion", 1);
			result.AddMember("requestId", id);
			if (before != std::to_string(scene->GetRevision())) editor.BridgeDidMutate(*scene);
			result.AddMember("revisionBefore", before);
			result.AddMember("revisionAfter", std::to_string(scene->GetRevision()));
			m_Requests.emplace(id, RequestResult{ payload, result, std::chrono::steady_clock::now() });
			m_RequestBytes += payload.size() + Json::Stringify(result).size();
			return result;
		}
		return Error("scene_not_found", "Query scenes again");
	}

	Json::Value EditorSceneQuery::PrefabApply(const Json::Value& args, EditorBridgeHost& editor) {
		Refresh();
		if (!String(args, "editorSessionId").empty() && String(args, "editorSessionId") != m_SessionId) return Error("stale_editor_session", "Pass the current editorSessionId");
		if (m_Playing || editor.IsPlayModeEntryPending()) return Error("read_only_context", "Applying to a prefab requires Edit mode");
		for (const auto& [weak, instance] : m_Instances) {
			if (instance.Id != String(args, "sceneId")) continue;
			const auto scene = weak.lock();
			if (!scene || (!String(args, "sceneInstanceId").empty() && String(args, "sceneInstanceId") != instance.Generation)) return Error("stale_scene_instance", "Query scenes again");
			if (!String(args, "expectedRevision").empty() && String(args, "expectedRevision") != std::to_string(scene->GetRevision())) return Error("revision_conflict", "Scene changed since the query");
			uint64_t id = 0;
			const std::string text = String(args, "entityId");
			const auto parsed = std::from_chars(text.data(), text.data() + text.size(), id);
			EntityHandle handle = entt::null;
			if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || !scene->TryResolveEntityRef(id, handle) || !scene->IsValid(handle) || editor.BridgeHidden(*scene, handle))
				return Error("entity_not_found", "Entity ID is not present in this scene");
			bool changed = false;
			std::string prefabPath, error;
			if (!editor.BridgeApplyPrefab(*scene, handle, changed, prefabPath, error)) return Error("apply_failed", error);
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("formatVersion", 1);
			result.AddMember("ok", true);
			result.AddMember("changed", changed);
			result.AddMember("prefab", ProjectRelative(prefabPath));
			result.AddMember("revisionAfter", std::to_string(scene->GetRevision()));
			return result;
		}
		return Error("scene_not_found", "Pass an explicit sceneId from scenes");
	}

	std::vector<std::string> EditorSceneQuery::EntitiesOutsidePrefabRoot() const {
		std::vector<std::string> names;
		const auto scene = m_PrefabScene.lock();
		if (!scene) return names;
		for (auto handle : scene->GetRegistry().view<EntityMetaDataComponent>()) {
			if (m_Host && m_Host->BridgeHidden(*scene, handle)) continue;
			const Entity entity = scene->GetEntity(handle);
			if (handle != m_PrefabRoot && !entity.HasParent()) names.push_back(entity.GetName());
		}
		std::sort(names.begin(), names.end());
		return names;
	}

	Json::Value EditorSceneQuery::PrefabStatus() {
		Json::Value result = Json::Value::MakeObject();
		for (const auto& [weak, instance] : m_Instances) {
			if (!IsPrefabScene(weak)) continue;
			if (const auto scene = weak.lock()) result = Describe(*scene, instance);
		}
		if (!result.FindMember("ok")) {
			result.AddMember("formatVersion", 1);
			result.AddMember("ok", true);
			result.AddMember("editorSessionId", m_SessionId);
			result.AddMember("prefabMode", false);
			return result;
		}
		result.AddMember("prefabMode", true);
		result.AddMember("guid", std::to_string(AssetRegistry::GetGUID(m_PrefabPath)));
		*result.FindMember("dirty") = Json::Value(m_PrefabDirty);
		// Auto Save Prefabs (on by default) writes each change in the next frames, so dirty rarely stays true.
		result.AddMember("autoSave", m_AutoSavePrefabs);
		Json::Value outside = Json::Value::MakeArray();
		for (const std::string& name : EntitiesOutsidePrefabRoot()) outside.Append(name);
		result.AddMember("entitiesOutsideRoot", std::move(outside));
		return result;
	}

	Json::Value EditorSceneQuery::Prefab(std::string_view command, const Json::Value& args, EditorBridgeHost& editor) {
		Sync(editor);
		if (!args.IsObject()) return Error("invalid_arguments", "Expected an object");
		if (!String(args, "editorSessionId").empty() && String(args, "editorSessionId") != m_SessionId) return Error("stale_editor_session", "Pass the current editorSessionId");
		const bool save = args.FindMember("save") && args.FindMember("save")->AsBoolOr(false);
		const bool discard = args.FindMember("discard") && args.FindMember("discard")->AsBoolOr(false);
		std::string error;
		auto refuseOutsideRoot = [&]() -> std::string {
			const auto outside = EntitiesOutsidePrefabRoot();
			if (outside.empty()) return {};
			std::string list;
			for (const std::string& name : outside) list += (list.empty() ? "" : ", ") + name;
			return "Saving would drop entities outside the prefab root (" + list + "); parent them under rootId or delete them";
		};

		if (command == "prefab-status") return PrefabStatus();
		if (command == "prefab-open") {
			const uint64_t guid = EditorSceneEdit::ResolvePrefabGuid(String(args, "prefab"));
			const std::string path = guid != 0 ? AssetRegistry::ResolvePath(guid) : std::string();
			if (path.empty()) return Error("prefab_not_found", "Expected \"prefab\": the GUID or project path of a prefab asset");
			if (m_Playing || editor.IsPlayModeEntryPending()) return Error("read_only_context", "Prefab Mode from the bridge requires Edit mode");
			if (!m_PrefabScene.expired() && m_PrefabPath != path) {
				if (m_PrefabDirty && !save && !discard) return Error("unsaved_changes", "Prefab Mode has unsaved changes to " + ProjectRelative(m_PrefabPath) + "; pass --save or --discard");
				if (m_PrefabDirty && save) if (std::string refused = refuseOutsideRoot(); !refused.empty()) return Error("entities_outside_root", refused);
			}
			if (!editor.BridgeOpenPrefab(path, save, discard, error)) return Error("open_failed", error);
			Sync(editor);
			return PrefabStatus();
		}
		if (command == "prefab-save" || command == "prefab-close") {
			if (m_PrefabScene.expired()) {
				if (command == "prefab-close") return PrefabStatus();
				return Error("not_in_prefab_mode", "Open a prefab first (funke editor prefab open <prefab>)");
			}
			if (command == "prefab-close" && m_PrefabDirty && !save && !discard)
				return Error("unsaved_changes", "Prefab Mode has unsaved changes to " + ProjectRelative(m_PrefabPath) + "; pass --save or --discard");
			const bool writes = command == "prefab-save" || (save && m_PrefabDirty);
			if (writes) if (std::string refused = refuseOutsideRoot(); !refused.empty()) return Error("entities_outside_root", refused);
			const std::string path = ProjectRelative(m_PrefabPath);
			const bool ok = command == "prefab-save" ? editor.BridgeSavePrefab(error) : editor.BridgeClosePrefab(save, discard, error);
			if (!ok) return Error("save_failed", error);
			Sync(editor);
			Json::Value result = PrefabStatus();
			result.AddMember(command == "prefab-save" ? "saved" : "closed", path);
			if (command == "prefab-close") result.AddMember("savedChanges", writes);
			return result;
		}
		if (command == "prefab-variant") {
			const uint64_t guid = EditorSceneEdit::ResolvePrefabGuid(String(args, "prefab"));
			const std::string base = guid != 0 ? AssetRegistry::ResolvePath(guid) : std::string();
			if (base.empty()) return Error("prefab_not_found", "Expected \"prefab\": the GUID or project path of the base prefab");
			std::string created;
			if (!editor.BridgeCreatePrefabVariant(base, String(args, "path"), created, error)) return Error("create_failed", error);
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("formatVersion", 1);
			result.AddMember("ok", true);
			result.AddMember("prefab", ProjectRelative(created));
			result.AddMember("guid", std::to_string(AssetRegistry::GetGUID(created)));
			result.AddMember("base", ProjectRelative(base));
			return result;
		}
		if (command == "prefab-create") {
			if (m_Playing || editor.IsPlayModeEntryPending()) return Error("read_only_context", "Creating a prefab requires Edit mode");
			for (const auto& [weak, instance] : m_Instances) {
				if (instance.Id != String(args, "sceneId")) continue;
				const auto scene = weak.lock();
				if (!scene || (!String(args, "sceneInstanceId").empty() && String(args, "sceneInstanceId") != instance.Generation)) return Error("stale_scene_instance", "Query scenes again");
				if (!String(args, "expectedRevision").empty() && String(args, "expectedRevision") != std::to_string(scene->GetRevision())) return Error("revision_conflict", "Scene changed since the query");
				uint64_t id = 0;
				const std::string text = String(args, "entityId");
				const auto parsed = std::from_chars(text.data(), text.data() + text.size(), id);
				EntityHandle handle = entt::null;
				if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || !scene->TryResolveEntityRef(id, handle) || !scene->IsValid(handle) || editor.BridgeHidden(*scene, handle))
					return Error("entity_not_found", "Entity ID is not present in this scene");
				if (IsPrefabScene(weak) && handle == m_PrefabRoot) return Error("invalid_arguments", "The root of the open prefab is that prefab already; pick a child");
				std::string created;
				if (!editor.BridgeCreatePrefab(*scene, handle, String(args, "path"), created, error)) return Error("create_failed", error);
				Json::Value result = Json::Value::MakeObject();
				result.AddMember("formatVersion", 1);
				result.AddMember("ok", true);
				result.AddMember("prefab", ProjectRelative(created));
				result.AddMember("guid", std::to_string(AssetRegistry::GetGUID(created)));
				result.AddMember("entityId", std::to_string(scene->GetEntityPersistentID(handle)));
				result.AddMember("revisionAfter", std::to_string(scene->GetRevision()));
				return result;
			}
			return Error("scene_not_found", "Pass an explicit sceneId from scenes");
		}
		return Error("invalid_arguments", "Unknown prefab command");
	}
}
