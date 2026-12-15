#include <pch.hpp>
#include "Bridge/EditorSceneEdit.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Inspector/PropertyJson.hpp"
#include "Inspector/PropertyValidation.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptComponentInspector.hpp"
#include "Scripting/NativeScriptFieldProperties.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Undo/StructureEditCommand.hpp"
#include "Undo/UndoStack.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>

namespace Funke::EditorSceneEdit {
	 namespace {
		std::string Text(const Json::Value& object, std::string_view key) {
			const auto* value = object.FindMember(key);
			return value ? value->AsStringOr() : std::string();
		}
		Json::Value Fail(std::string code, std::string message, size_t index) {
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("ok", false);
			result.AddMember("code", std::move(code));
			result.AddMember("error", std::move(message));
			result.AddMember("operationIndex", static_cast<uint64_t>(index));
			return result;
		}
		// Package and C# (dynamic) components take part only through their ComponentRestoreContract.
		std::string RestorationRefusal(const ComponentInfo& info) {
			if (info.IsBoltStruct()) return "Bolt struct component '" + info.serializedName + "' has no transactional restoration path";
			if (info.restoreContract.Version != 0) return {};
			if (info.isDynamic) return "C# component '" + info.serializedName + "' cannot be restored: "
				+ (info.restoreContract.Unsupported.empty() ? std::string("its byte layout is unknown") : info.restoreContract.Unsupported);
			if (info.ownerId != 0)
				return "Package component '" + info.serializedName + "' does not declare a restore contract (Package::SetRestoreContract)";
			return {};
		}
		std::string Key(const Json::Value* reference) {
			if (!reference || !reference->IsObject()) return {};
			const std::string local = Text(*reference, "localId"), id = Text(*reference, "id");
			if (!local.empty() && !id.empty()) return {};
			return local.empty() ? id : "@" + local;
		}
		struct PlannedEntity {
			Entity Existing = Entity::Null;
			std::string Parent;
			std::vector<const ComponentInfo*> Components;
			bool Deleted = false;
			std::set<std::string> Scripts;
			bool Instantiated = false;
		};
		struct Operation {
			std::string Kind, EntityKey, ParentKey, Name, Component, Property;
			std::string ReferenceKey;
			// Prefab operations: the instance root's key and, for a field revert, the override path.
			std::string InstanceKey, OverridePath;
			uint64_t PrefabGuid = 0;
			PropertyValue Value;
			bool NativeScript = false;
			int Sibling = -1;
		};
		// A decimal GUID or a project-relative (or absolute) .prefab path.
		uint64_t ResolvePrefabGuid(const std::string& value) {
			if (value.empty()) return 0;
			uint64_t guid = 0;
			if (std::all_of(value.begin(), value.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) {
				try { guid = std::stoull(value); }
				catch (...) { return 0; }
			}
			else {
				std::filesystem::path path = Path::FromUtf8(value);
				if (path.is_relative()) {
					const FunkeProject* project = ProjectManager::GetCurrentProject();
					if (!project) return 0;
					path = Path::FromUtf8(project->RootDirectory) / path;
				}
				guid = AssetRegistry::GetGUID(Path::ToUtf8(path.lexically_normal()));
			}
			return guid != 0 && AssetRegistry::GetKind(guid) == AssetKind::Prefab ? guid : 0;
		}
		// Components of the prefab's root entity, so later operations in the batch can edit the new instance.
		bool PrefabRootComponents(uint64_t guid, const ComponentRegistry& registry, std::vector<const ComponentInfo*>& out) {
			Json::Value source;
			if (!SceneSerializer::ResolvePrefabSource(guid, source) || !source.IsObject()) return false;
			const Json::Value* root = nullptr;
			if (const auto* list = source.FindMember("Entities"); list && list->IsArray() && !list->GetArray().empty()) root = &list->GetArray().front();
			else if (const auto* single = source.FindMember("Entity"); single && single->IsObject()) root = single;
			if (!root || !root->IsObject()) return false;
			for (const auto& [name, _] : root->GetMembers()) {
				if (const auto* info = registry.FindBySerializedName(name); info && std::find(out.begin(), out.end(), info) == out.end()) out.push_back(info);
			}
			return true;
		}
		// True when key is root or below it in the planned hierarchy.
		bool IsWithin(const std::map<std::string, PlannedEntity>& entities, std::string key, const std::string& root) {
			for (int depth = 0; !key.empty() && depth < 100000; ++depth) {
				if (key == root) return true;
				const auto found = entities.find(key);
				if (found == entities.end()) return false;
				key = found->second.Parent;
			}
			return false;
		}
		std::vector<EntityHandle> Roots(Scene& scene) {
			std::vector<EntityHandle> result;
			for (auto handle : scene.GetRegistry().view<EntityMetaDataComponent>()) if (!scene.GetEntity(handle).HasParent()) result.push_back(handle);
			return result;
		}
		const PropertyDescriptor* FindProperty(const std::vector<PropertyDescriptor>& properties, std::string_view path, const Entity* entity = nullptr) {
			for (const auto& property : properties) {
				if (property.Name == path) return &property;
				const std::string prefix = property.Name + ".";
				if (!entity || !entity->IsValid() || !property.Get || !path.starts_with(prefix)) continue;
				if (property.Metadata.EnabledIfFn && !property.Metadata.EnabledIfFn(*entity)) return nullptr;
				const auto tag = property.Get(*entity).IntValue;
				for (const auto& branch : property.VariantBranches) if (branch.TagValue == tag)
					return FindProperty(branch.Properties, path.substr(prefix.size()), entity);
			}
			return nullptr;
		}
		bool HasNativeScript(const Entity& entity, const std::string& className) {
			if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>()) return false;
			const auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
			return std::any_of(scripts.begin(), scripts.end(), [&](const auto& script) { return script.GetType() == ScriptType::Native && script.GetClassName() == className; });
		}
		PropertyDescriptor ResolveProperty(Entity entity, const std::string& component, const std::string& path) {
			if (component.starts_with("script:") && HasNativeScript(entity, component.substr(7))) {
				const auto properties = BuildNativeScriptFieldProperties(component.substr(7));
				if (const auto* property = FindProperty(properties, path)) return *property;
			}
			else if (component.starts_with("script:")) {
				for (const auto& section : GetScriptInspectionProperties(entity)) if (section.Name == component) {
					if (const auto* property = FindProperty(section.Properties, path)) return *property;
				}
			}
			else if (const auto* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName(component)) {
				if (const auto* property = FindProperty(info->properties, path, &entity)) return *property;
			}
			throw std::runtime_error("Property descriptor is no longer available");
		}
		void Reorder(Scene& scene, Entity entity, Entity parent, int index) {
			entity.SetParent(parent);
			if (index < 0) return;
			if (parent.IsValid()) {
				auto& children = parent.GetComponent<HierarchyComponent>().Children;
				std::erase(children, entity.GetHandle());
				children.insert(children.begin() + std::min(static_cast<size_t>(index), children.size()), entity.GetHandle());
			}
			else {
				auto roots = Roots(scene);
				std::reverse(roots.begin(), roots.end());
				std::erase(roots, entity.GetHandle());
				roots.insert(roots.begin() + std::min(static_cast<size_t>(index), roots.size()), entity.GetHandle());
				std::map<EntityHandle, size_t> positions;
				for (size_t i = 0; i < roots.size(); ++i) positions[roots[i]] = i;
				for (auto handle : scene.GetRegistry().view<EntityMetaDataComponent>()) positions.try_emplace(handle, positions.size());
				scene.GetRegistry().storage<EntityHandle>().sort([&](auto a, auto b) { return positions.at(a) > positions.at(b); });
			}
			scene.MarkHierarchyStructureDirty();
		}
	}

	Json::Value Apply(Scene& scene, UndoStack& history, const Json::Value& request, const std::function<void()>& beforeApply) {
		const auto* operations = request.FindMember("operations");
		if (!operations || !operations->IsArray() || operations->GetArray().empty() || operations->GetArray().size() > 128) return Fail("invalid_arguments", "Expected 1 to 128 operations", 0);
		const auto* dry = request.FindMember("dryRun");
		if (dry && !dry->IsBool()) return Fail("invalid_arguments", "dryRun must be a boolean", 0);
		const bool dryRun = dry && dry->AsBoolOr(false);
		if (operations->GetArray().size() == 1 && Text(operations->GetArray()[0], "op") == "history.recover") {
			if (!dryRun && !history.Recover(scene)) return Fail("recovery_failed", history.GetLastError(), 0);
			Json::Value recovered = Json::Value::MakeObject();
			recovered.AddMember("ok", true); recovered.AddMember("dryRun", dryRun);
			recovered.AddMember("recoveryRequired", history.NeedsRecovery());
			return recovered;
		}
		if (history.NeedsRecovery()) return Fail("recovery_required", history.RecoveryReason(), 0);
		const uint64_t validatedRevision = scene.GetRevision();
		const uint64_t validatedSchema = SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration();
		// Native field descriptors come from the loaded script DLL; a load or unload invalidates the plan.
		const uint64_t validatedNative = ScriptSystem::GetNativeHost().GetLoadGeneration();
		for (const auto& expected : {std::pair{"expectedRevision", validatedRevision}, std::pair{"expectedSchema", validatedSchema}}) {
			if (const auto* value = request.FindMember(expected.first)) {
				const bool matches = value->IsString() ? value->AsStringOr() == std::to_string(expected.second)
					: value->IsNumber() && *value == Json::Value(expected.second);
				if (!matches)
					return Fail("revision_conflict", "Scene or component schema changed since validation", 0);
			}
		}
		if (operations->GetArray().size() == 1) {
			const std::string op = Text(operations->GetArray()[0], "op");
			if (op == "history.undo" || op == "history.redo") {
				if (!dryRun && beforeApply) beforeApply();
				const bool redo = op == "history.redo";
				const bool available = redo ? history.CanRedo() : history.CanUndo();
				Json::Value result = Json::Value::MakeObject();
				result.AddMember("ok", true);
				result.AddMember("changed", available && !dryRun);
				result.AddMember("dryRun", dryRun);
				if (available && !dryRun) {
					const std::string label = redo ? history.Redo(scene) : history.Undo(scene);
					if (label.empty()) {
						const std::string& code = history.GetLastErrorCode();
						auto failed = Fail(code.empty() ? "history_failed" : code, history.GetLastError().empty()
							? "History restoration failed; inspect the scene before continuing" : history.GetLastError(), 0);
						failed.AddMember("recoveryRequired", history.NeedsRecovery());
						if (history.NeedsRecovery()) failed.AddMember("recovery", "Fix the cause, then send history.recover to restore the state before this step");
						else if (!code.empty()) failed.AddMember("recovery", "The scene is unchanged and the step stays in the history; retry after fixing the cause (for a package: load it with the recorded restore contract)");
						return failed;
					}
					result.AddMember("label", label);
				}
				return result;
			}
		}
		auto& registry = SceneManager::GetComponentRegistryOrBuiltIn();
		std::map<std::string, PlannedEntity> entities;
		for (auto handle : scene.GetRegistry().view<EntityMetaDataComponent>()) {
			Entity entity = scene.GetEntity(handle);
			const Entity parent = entity.GetParent();
			PlannedEntity planned{ entity, parent.IsValid() ? std::to_string(scene.GetEntityPersistentID(parent.GetHandle())) : std::string(), {}, false, {} };
			registry.ForEachComponentInfo([&](auto, const ComponentInfo& info) { if (info.has && info.has(entity)) planned.Components.push_back(&info); });
			if (entity.HasComponent<ScriptComponent>()) for (const auto& script : entity.GetComponent<ScriptComponent>().Scripts) planned.Scripts.insert("script:" + script.GetClassName());
			entities.emplace(std::to_string(scene.GetEntityPersistentID(handle)), std::move(planned));
		}
		std::vector<Operation> plan;
		// A revert replaces the instance's entities, so later operations can't address them in this batch.
		std::set<std::string> replacedInstances, unpackedInstances;
		auto inReplaced = [&](const std::string& key) {
			return !key.empty() && std::any_of(replacedInstances.begin(), replacedInstances.end(), [&](const std::string& root) { return IsWithin(entities, key, root); });
		};
		size_t index = 0;
		for (const auto& raw : operations->GetArray()) {
			Operation operation;
			operation.Kind = Text(raw, "op");
			operation.EntityKey = Key(raw.FindMember("entity"));
			operation.Component = Text(raw, "component");
			if (operation.Kind == "entity.create" || operation.Kind == "prefab.instantiate") {
				const std::string local = Text(raw, "localId");
				operation.EntityKey = "@" + local;
				operation.Name = Text(raw, "name");
				if (local.empty() || local.size() > 128 || operation.Name.size() > 4096 || entities.contains(operation.EntityKey)) return Fail("invalid_local_id", "localId must be unique and nonempty", index);
				PlannedEntity planned;
				if (operation.Kind == "prefab.instantiate") {
					operation.PrefabGuid = ResolvePrefabGuid(Text(raw, "prefab"));
					if (operation.PrefabGuid == 0) return Fail("prefab_not_found", "Expected \"prefab\": the GUID or project path of a prefab asset", index);
					if (!PrefabRootComponents(operation.PrefabGuid, registry, planned.Components)) return Fail("prefab_not_found", "The prefab could not be read", index);
					planned.Instantiated = true;
				}
				entities.emplace(operation.EntityKey, std::move(planned));
			}
			else {
				auto found = entities.find(operation.EntityKey);
				if (found == entities.end() || found->second.Deleted) return Fail("entity_not_found", "Unknown or deleted entity in batch", index);
				if (inReplaced(operation.EntityKey)) return Fail("unsupported_operation", "This prefab instance is reverted earlier in the batch; change it in a separate batch", index);
				auto& entity = found->second;
				if (operation.Kind == "prefab.revert" || operation.Kind == "prefab.unpack") {
					if (entity.Instantiated) operation.InstanceKey = operation.EntityKey;
					else if (entity.Existing.IsValid() && scene.GetEntityOrigin(entity.Existing.GetHandle()) == EntityOrigin::Prefab
						&& static_cast<uint64_t>(scene.GetPrefabGUID(entity.Existing.GetHandle())) != 0) {
						const EntityHandle root = SceneSerializer::GetPrefabInstanceRoot(scene, entity.Existing.GetHandle());
						operation.InstanceKey = std::to_string(scene.GetEntityPersistentID(root != entt::null ? root : entity.Existing.GetHandle()));
					}
					if (operation.InstanceKey.empty() || unpackedInstances.contains(operation.InstanceKey)) return Fail("not_prefab_instance", "Entity is not part of a prefab instance", index);
					if (operation.Kind == "prefab.unpack") unpackedInstances.insert(operation.InstanceKey);
					else {
						if (entity.Instantiated) return Fail("unsupported_operation", "An instance created in this batch has no overrides to revert", index);
						if (const auto* path = raw.FindMember("path")) {
							operation.OverridePath = path->AsStringOr();
							if (!path->IsString() || operation.OverridePath.empty() || operation.OverridePath.size() > 4096) return Fail("invalid_arguments", "path must be an override path from inspect", index);
							// The override list is read from the scene as it is now.
							if (std::any_of(plan.begin(), plan.end(), [&](const auto& previous) { return IsWithin(entities, previous.EntityKey, operation.InstanceKey); }))
								return Fail("unsupported_operation", "Reverting one override requires a separate batch after earlier changes to this prefab instance", index);
							Json::Value overrides = Json::Value::MakeObject();
							if (!SceneSerializer::ComputeInstanceOverrides(scene, entity.Existing.GetHandle(), overrides) || !overrides.FindMember(operation.OverridePath))
								return Fail("override_not_found", "The entity has no override at this path; inspect lists them under prefab.overrides", index);
						}
						replacedInstances.insert(operation.InstanceKey);
					}
				}
				else if (operation.Kind == "entity.rename") {
					operation.Name = Text(raw, "name");
					if (operation.Name.size() > 4096 || !raw.FindMember("name") || !raw.FindMember("name")->IsString()) return Fail("invalid_arguments", "Expected a name string of at most 4096 bytes", index);
				}
				else if (operation.Kind == "entity.delete") {
					entity.Deleted = true;
					bool changed;
					do {
						changed = false;
						for (auto& [key, child] : entities) if (!child.Deleted && !child.Parent.empty() && entities.at(child.Parent).Deleted) { child.Deleted = true; changed = true; }
					} while (changed);
				}
				else if (operation.Kind == "entity.parent") {
					operation.ParentKey = Key(raw.FindMember("parent"));
					if (!operation.ParentKey.empty() && (!entities.contains(operation.ParentKey) || entities.at(operation.ParentKey).Deleted)) return Fail("entity_not_found", "Unknown parent", index);
					for (std::string ancestor = operation.ParentKey; !ancestor.empty(); ancestor = entities.at(ancestor).Parent) {
						if (ancestor == operation.EntityKey) return Fail("hierarchy_cycle", "Cannot parent an entity to its descendant", index);
					}
					if (const auto* sibling = raw.FindMember("siblingIndex")) {
						const double value = sibling->AsDoubleOr(-1);
						if (!sibling->IsNumber() || value < 0 || value > 1000000 || std::floor(value) != value) return Fail("invalid_arguments", "Invalid siblingIndex", index);
						operation.Sibling = static_cast<int>(value);
					}
					entity.Parent = operation.ParentKey;
				}
				else if (operation.Kind == "component.add" || operation.Kind == "component.remove") {
					if (operation.Component.starts_with("script:")) {
						if (operation.Kind == "component.add") {
							const std::string className = operation.Component.substr(7);
							if (GetScriptClassProperties(className).empty()) {
								// Only the class and its authored field text are restored; the loaded DLL must know the class.
								auto& host = ScriptSystem::GetNativeHost();
								if (!host.IsLoaded() || !host.HasClass(className)) return Fail("unsupported_operation", "Expected an inspectable managed script class or a C++ script class of the loaded native library", index);
								operation.NativeScript = true;
							}
							entity.Scripts.insert(operation.Component);
						}
						else if (entity.Scripts.erase(operation.Component) == 0) return Fail("component_not_found", "Script is not attached", index);
						plan.push_back(std::move(operation));
						++index;
						continue;
					}
					const auto* info = registry.FindBySerializedName(operation.Component);
					if (!info) return Fail("component_not_found", "Unknown registered component", index);
					static const std::set<std::string> legacyNames{ "RectTransform2D", "name", "TextRenderer", "Image", "AudioSource", "Rigidbody2D", "BoxCollider2D", "CircleCollider2D", "PolygonCollider2D" };
					const bool legacySerialization = legacyNames.contains(operation.Component);
					if (const auto refusal = RestorationRefusal(*info); !refusal.empty()) return Fail("unsupported_operation", refusal, index);
					if (!legacySerialization && !info->serializeArchive && (!info->serialize || !info->deserialize)) return Fail("unsupported_operation", "Component does not have a supported built-in restoration path", index);
					if (operation.Kind == "component.add") {
						std::vector<uint32_t> additions;
						std::string error;
						if (!registry.PlanAddition(*info, entity.Components, additions, error)) return Fail("component_conflict", error, index);
						for (auto id : additions) {
							const auto* dependency = registry.GetByTypeId(id);
							if (std::find(entity.Components.begin(), entity.Components.end(), dependency) == entity.Components.end()) entity.Components.push_back(dependency);
						}
					}
					else {
						if (!info->remove || std::find(entity.Components.begin(), entity.Components.end(), info) == entity.Components.end()) return Fail("component_not_found", "Component is not present", index);
						for (const auto* dependent : entity.Components) if (dependent != info && std::find(dependent->dependsOn.begin(), dependent->dependsOn.end(), info->typeId) != dependent->dependsOn.end()) return Fail("component_required", "Another component requires this component", index);
						std::erase(entity.Components, info);
					}
				}
				else if (operation.Kind == "property.set") {
					operation.Property = Text(raw, "property");
					PropertyDescriptor descriptor;
					if (operation.Component.starts_with("script:")) {
						if (!entity.Scripts.contains(operation.Component)) return Fail("component_not_found", "Script is not present in the planned state", index);
						try {
							if (entity.Existing.IsValid() && entity.Existing.HasComponent<ScriptComponent>() && entity.Existing.GetComponent<ScriptComponent>().HasScript(operation.Component.substr(7))) descriptor = ResolveProperty(entity.Existing, operation.Component, operation.Property);
							else {
								auto properties = GetScriptClassProperties(operation.Component.substr(7));
								if (properties.empty()) properties = BuildNativeScriptFieldProperties(operation.Component.substr(7));
								const auto* property = FindProperty(properties, operation.Property);
								if (!property) return Fail("property_not_found", "Unknown script field", index);
								descriptor = *property;
							}
						}
						catch (...) { return Fail("property_not_found", "Unknown script field", index); }
					}
					else {
						const auto* info = registry.FindBySerializedName(operation.Component);
						if (!info || std::find(entity.Components.begin(), entity.Components.end(), info) == entity.Components.end()) return Fail("component_not_found", "Component is not present in the planned state", index);
						if (const auto refusal = RestorationRefusal(*info); !refusal.empty()) return Fail("unsupported_operation", refusal, index);
						const bool nested = operation.Property.find('.') != std::string::npos;
						if (nested && std::any_of(plan.begin(), plan.end(), [&](const auto& previous) { return previous.EntityKey == operation.EntityKey; })) return Fail("unsupported_operation", "Variant fields require a separate batch after earlier changes to this entity", index);
						const auto* property = FindProperty(info->properties, operation.Property, &entity.Existing);
						if (!property) return Fail("property_not_found", "Unknown property or inactive variant", index);
						descriptor = *property;
					}
					const auto* value = raw.FindMember("value");
					Json::Value resolved;
					if (value && value->FindMember("localId")) {
						if (descriptor.Type != PropertyType::EntityRef && descriptor.Type != PropertyType::ComponentRef) return Fail("invalid_reference_type", "localId requires an entity or component reference", index);
						operation.ReferenceKey = "@" + Text(*value, "localId");
						if (!entities.contains(operation.ReferenceKey) || entities.at(operation.ReferenceKey).Deleted) return Fail("invalid_reference", "Unknown local reference", index);
						resolved = *value;
						resolved.AddMember("id", "0");
						value = &resolved;
					}
					if (descriptor.Metadata.EnabledIfFn && std::any_of(plan.begin(), plan.end(), [&](const auto& previous) { return previous.EntityKey == operation.EntityKey; })) return Fail("unsupported_operation", "Conditional fields require a separate batch after earlier changes to this entity", index);
					std::string error;
					if (!value || !PropertyJson::Decode(descriptor, *value, operation.Value, error)) return Fail(error.empty() ? "invalid_value" : error, "Invalid property value", index);
					if (!operation.ReferenceKey.empty() && operation.Value.Type == PropertyType::ComponentRef) {
						const auto& target = entities.at(operation.ReferenceKey);
						const auto found = std::find_if(target.Components.begin(), target.Components.end(), [&](const auto* component) { return component->serializedName == operation.Value.StringValue || component->displayName == operation.Value.StringValue; });
						if (found == target.Components.end()) return Fail("invalid_reference", "Local target lacks the requested component", index);
						if (!descriptor.Metadata.ComponentTypeName.empty() && descriptor.Metadata.ComponentTypeName != (*found)->serializedName && descriptor.Metadata.ComponentTypeName != (*found)->displayName) return Fail("invalid_reference_type", "Local target has the wrong component type", index);
					}
					if (!descriptor.Set || descriptor.Metadata.ReadOnly) return Fail("read_only", "Property is read-only", index);
					if (!PropertyValidation::Validate(entity.Existing.IsValid() ? &entity.Existing : nullptr, descriptor, operation.Value, error)) return Fail(error, "Property validation failed", index);
				}
				else return Fail("unsupported_operation", "Unknown operation", index);
			}
			if (inReplaced(operation.ParentKey) || inReplaced(operation.ReferenceKey))
				return Fail("unsupported_operation", "This prefab instance is reverted earlier in the batch; reference it in a separate batch", index);
			plan.push_back(std::move(operation));
			++index;
		}
		Json::Value result = Json::Value::MakeObject();
		for (const auto& operation : plan) {
			if (!operation.ReferenceKey.empty() && entities.at(operation.ReferenceKey).Deleted) return Fail("invalid_reference", "Referenced entity is deleted by this batch", 0);
			if ((operation.Value.Type == PropertyType::EntityRef && operation.Value.StringValue != "prefab") || operation.Value.Type == PropertyType::ComponentRef) {
				const auto target = entities.find(std::to_string(operation.Value.UIntValue));
				if (target != entities.end() && target->second.Deleted) return Fail("invalid_reference", "Referenced entity is deleted by this batch", 0);
			}
		}
		std::set<std::string> affected;
		for (const auto& operation : plan) for (const auto& key : { operation.EntityKey, operation.ParentKey }) {
			const auto found = entities.find(key);
			if (found == entities.end() || !found->second.Existing.IsValid()) continue;
			Entity root = found->second.Existing;
			while (root.HasParent()) root = root.GetParent();
			affected.insert(std::to_string(scene.GetEntityPersistentID(root.GetHandle())));
		}
		std::vector<EntityHandle> roots;
		size_t snapshotBytes = 0;
		for (const auto& key : affected) {
			const auto root = entities.at(key).Existing.GetHandle();
			const auto snapshot = EntitySubtreeSnapshot::Capture(scene, root);
			for (const auto& value : snapshot.Entities) snapshotBytes += Json::Stringify(value).size();
			if (snapshotBytes > 16 * 1024 * 1024) return Fail("batch_limit_exceeded", "Affected subtrees exceed the 16 MiB transaction snapshot limit", 0);
			for (const auto id : snapshot.EntityIds) {
				const auto& entity = entities.at(std::to_string(id));
				for (const auto* info : entity.Components) if (const auto refusal = RestorationRefusal(*info); !refusal.empty())
					return Fail("unsupported_operation", "An affected subtree cannot be restored: " + refusal, 0);
				if (entity.Existing.HasComponent<ScriptComponent>()) for (const auto& script : entity.Existing.GetComponent<ScriptComponent>().Scripts)
					if (script.GetType() == ScriptType::Native && HasLiveNativeScript(entity.Existing, script.GetClassName()))
						return Fail("unsupported_operation", "Native script '" + script.GetClassName() + "' has a live instance whose runtime state cannot be restored; edit it outside Play mode", 0);
			}
			// Rollback and undo restore this snapshot; refuse now rather than after the change.
			try { snapshot.CheckRestorable(); }
			catch (const RestoreError& error) { return Fail(error.Code(), error.what(), 0); }
			roots.push_back(root);
		}
		result.AddMember("ok", true);
		result.AddMember("dryRun", dryRun);
		result.AddMember("operations", static_cast<uint64_t>(plan.size()));
		result.AddMember("validatedRevision", validatedRevision);
		result.AddMember("validatedSchema", validatedSchema);
		if (dryRun) return result;
		if (beforeApply) beforeApply();
		if (scene.GetRevision() != validatedRevision || SceneManager::GetComponentRegistryOrBuiltIn().GetGeneration() != validatedSchema
			|| ScriptSystem::GetNativeHost().GetLoadGeneration() != validatedNative)
			return Fail("revision_conflict", "Scene, component schema or native script library changed before commit", 0);
		const bool dirty = scene.IsDirty(), uiDirty = scene.IsUIDirty();
		StructureEditRecorder recorder(scene, roots, "Agent scene batch");
		std::map<std::string, Entity> actual;
		for (const auto& [key, entity] : entities) if (entity.Existing.IsValid()) actual.emplace(key, entity.Existing);
		auto afterRoots = [&]() {
			std::vector<EntityHandle> handles;
			for (const auto& [key, entity] : actual) if ((affected.contains(key) || key.starts_with("@")) && entity.IsValid()) handles.push_back(entity.GetHandle());
			return handles;
		};
		Json::Value created = Json::Value::MakeObject();
		std::vector<EntityHandle> instantiated;
		index = 0;
		try {
			for (const auto& operation : plan) {
				if (operation.Kind == "entity.create") {
					Entity entity = scene.CreateEmptyEntity();
					entity.AddComponent<NameComponent>(operation.Name);
					actual.insert_or_assign(operation.EntityKey, entity);
					created.AddMember(operation.EntityKey.substr(1), std::to_string(scene.GetEntityPersistentID(entity.GetHandle())));
				}
				else if (operation.Kind == "prefab.instantiate") {
					const EntityHandle root = SceneSerializer::InstantiatePrefab(scene, operation.PrefabGuid);
					if (root == entt::null || !scene.IsValid(root)) throw std::runtime_error("Prefab instantiation failed (see the editor log)");
					Entity entity = scene.GetEntity(root);
					actual.insert_or_assign(operation.EntityKey, entity);
					instantiated.push_back(root);
					if (!operation.Name.empty()) {
						if (!entity.HasComponent<NameComponent>()) entity.AddComponent<NameComponent>(operation.Name);
						else entity.GetComponent<NameComponent>().Name = operation.Name;
					}
					created.AddMember(operation.EntityKey.substr(1), std::to_string(scene.GetEntityPersistentID(root)));
				}
				else {
					Entity entity = actual.at(operation.EntityKey);
					if (!entity.IsValid()) throw std::runtime_error("Entity disappeared during application");
					if (operation.Kind == "entity.delete") scene.DestroyEntity(entity);
					else if (operation.Kind == "entity.rename") {
						if (!entity.HasComponent<NameComponent>()) entity.AddComponent<NameComponent>(operation.Name);
						else entity.GetComponent<NameComponent>().Name = operation.Name;
					}
					else if (operation.Kind == "entity.parent") Reorder(scene, entity, operation.ParentKey.empty() ? Entity::Null : actual.at(operation.ParentKey), operation.Sibling);
					else if (operation.Kind == "prefab.revert") {
						// Same engine path as the Inspector's Revert All / Revert field; the replacement keeps the persistent ID.
						const EntityHandle replacement = SceneSerializer::RevertPrefabInstanceOverride(scene, entity.GetHandle(), operation.OverridePath);
						if (replacement == entt::null || !scene.IsValid(replacement)) throw std::runtime_error("Prefab revert failed (see the editor log)");
						actual.insert_or_assign(operation.OverridePath.empty() ? operation.InstanceKey : operation.EntityKey, scene.GetEntity(replacement));
					}
					else if (operation.Kind == "prefab.unpack") {
						if (!UnpackPrefabInstance(scene, entity.GetHandle())) throw std::runtime_error("Prefab unpack failed");
					}
					else if (operation.Kind == "component.add") {
						if (operation.Component.starts_with("script:")) {
							if (!entity.HasComponent<ScriptComponent>()) entity.AddComponent<ScriptComponent>();
							entity.GetComponent<ScriptComponent>().AddScript(operation.Component.substr(7), operation.NativeScript ? ScriptType::Native : ScriptType::Managed);
						}
						else {
							const auto* info = registry.FindBySerializedName(operation.Component);
							// A C# component also needs its entry in the script list, which scene files and snapshots save it from.
							const bool added = info && (info->isDynamic ? ScriptBindings::AddComponent(entity, *info) : registry.AddWithDependencies(entity, *info));
							if (!added) throw std::runtime_error("Component addition failed");
						}
					}
					else if (operation.Kind == "component.remove") {
						if (operation.Component.starts_with("script:")) {
							auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
							const auto found = std::find_if(scripts.begin(), scripts.end(), [&](const auto& script) { return script.GetClassName() == operation.Component.substr(7); });
							if (found == scripts.end()) throw std::runtime_error("Script disappeared");
							if (!ScriptSystem::RemoveScript(entity, static_cast<size_t>(found - scripts.begin()))) throw std::runtime_error("Script removal failed");
						}
						else {
						const auto* info = registry.FindBySerializedName(operation.Component);
						if (!info || !info->remove) throw std::runtime_error("Component descriptor disappeared");
						if (info->isDynamic) ScriptBindings::RemoveComponent(entity, *info, false);
						else info->remove(entity);
						if (info->has(entity)) throw std::runtime_error("Component removal failed");
						}
					}
					else {
						const auto descriptor = ResolveProperty(entity, operation.Component, operation.Property);
						PropertyValue value = operation.Value;
						if (!operation.ReferenceKey.empty()) value.UIntValue = scene.GetEntityPersistentID(actual.at(operation.ReferenceKey).GetHandle());
						std::string error;
						if (!PropertyValidation::Validate(&entity, descriptor, value, error)) throw std::runtime_error(error);
						descriptor.Set(entity, value);
						if (!descriptor.Get || descriptor.Get(entity) != value) throw std::runtime_error("Setter did not retain the requested value");
					}
				}
				scene.MarkDirty();
				++index;
			}
			// A prefab's contents are only known once instantiated; redo must be able to rebuild them exactly.
			for (const EntityHandle root : instantiated) {
				if (!scene.IsValid(root)) continue;
				const auto snapshot = EntitySubtreeSnapshot::Capture(scene, root);
				for (const auto id : snapshot.EntityIds) {
					EntityHandle handle = entt::null;
					if (!scene.TryResolveEntityRef(id, handle)) continue;
					const Entity member = scene.GetEntity(handle);
					std::string refusal;
					registry.ForEachComponentInfo([&](auto, const ComponentInfo& info) {
						if (refusal.empty() && info.has && info.has(member)) refusal = RestorationRefusal(info);
					});
					if (!refusal.empty()) throw std::runtime_error("The prefab cannot be instantiated undoably: " + refusal);
				}
				snapshot.CheckRestorable();
			}
			roots = afterRoots();
			auto command = recorder.Finish(scene, roots);
			result.AddMember("changed", command != nullptr);
			if (command) history.Push(std::move(command));
			else { if (!dirty) scene.ClearDirty(); if (!uiDirty) scene.ClearUIDirty(); }
			result.AddMember("created", std::move(created));
			return result;
		}
		catch (const std::exception& error) {
			std::unique_ptr<EditCommand> rollback;
			try {
				roots = afterRoots();
				rollback = recorder.Finish(scene, roots);
				if (rollback) rollback->Undo(scene);
				if (!dirty) scene.ClearDirty();
				if (!uiDirty) scene.ClearUIDirty();
				return Fail("apply_failed", error.what(), index);
			}
			catch (const std::exception& rollbackError) {
				history.RequireRecovery(std::move(rollback), std::string("Apply failed: ") + error.what() + "; scene recovery required: " + rollbackError.what());
				auto failed = Fail("rollback_failed", std::string(error.what()) + "; recovery failed: " + rollbackError.what(), index);
				failed.AddMember("recoveryRequired", true);
				failed.AddMember("recovery", "Fix the cause, then send history.recover to restore the state before this batch");
				return failed;
			}
		}
	}

	bool UnpackPrefabInstance(Scene& scene, EntityHandle entity) {
		if (!scene.IsValid(entity) || !scene.HasComponent<PrefabInstanceComponent>(entity)) return false;
		const EntityHandle root = SceneSerializer::GetPrefabInstanceRoot(scene, entity);
		const EntityHandle start = root != entt::null ? root : entity;
		const uint64_t prefabGuid = static_cast<uint64_t>(scene.GetPrefabGUID(start));
		bool unpacked = false;
		std::vector<EntityHandle> stack{ start };
		while (!stack.empty()) {
			const EntityHandle current = stack.back();
			stack.pop_back();
			// A child with another GUID is a nested instance of its own and stays one.
			if (!scene.IsValid(current) || scene.GetEntityOrigin(current) != EntityOrigin::Prefab
				|| static_cast<uint64_t>(scene.GetPrefabGUID(current)) != prefabGuid) continue;
			if (scene.HasComponent<HierarchyComponent>(current))
				for (EntityHandle child : scene.GetComponent<HierarchyComponent>(current).Children) stack.push_back(child);
			// Keep the persistent ID: without a scene GUID each entity got a random one, and references saved with the old ID broke on reload.
			scene.SetEntityMetaData(current, EntityOrigin::Scene, AssetGUID(0), AssetGUID(scene.GetEntityPersistentID(current)));
			unpacked = true;
		}
		if (unpacked) scene.MarkDirty();
		return unpacked;
	}
}
