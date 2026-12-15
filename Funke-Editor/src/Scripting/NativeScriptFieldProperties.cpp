#include <pch.hpp>
#include "Scripting/NativeScriptFieldProperties.hpp"

#include "Scripting/ScriptFieldLists.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"

#include <stdexcept>

namespace Funke {
	namespace {
		// By value: Entity is a handle, and a const one only yields a const ScriptComponent.
		ScriptInstance* FindNative(Entity entity, const std::string& className, std::optional<size_t> index = {}) {
			if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>()) return nullptr;
			auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
			if (index) {
				if (*index >= scripts.size()) return nullptr;
				auto& script = scripts[*index];
				return script.GetType() == ScriptType::Native && script.GetClassName() == className ? &script : nullptr;
			}
			for (auto& script : scripts) {
				if (script.GetType() == ScriptType::Native && script.GetClassName() == className) return &script;
			}
			return nullptr;
		}

		NativeScript* LiveInstance(const ScriptInstance& script) {
			NativeScript* native = script.GetNativePtr();
			return ScriptSystem::GetNativeHost().IsLiveInstance(native) ? native : nullptr;
		}
	}

	bool HasLiveNativeScript(const Entity& entity, const std::string& className) {
		const ScriptInstance* script = FindNative(entity, className);
		return script && LiveInstance(*script);
	}

	std::vector<PropertyDescriptor> BuildNativeScriptFieldProperties(const std::string& className, std::optional<size_t> index) {
		std::vector<PropertyDescriptor> result;
		auto& host = ScriptSystem::GetNativeHost();
		if (!host.IsLoaded() || !host.HasClass(className)) return result;
		const auto fields = host.GetFieldDefinitions(className);
		for (const auto& field : fields) {
			PropertyDescriptor descriptor;
			descriptor.Name = field.Name;
			descriptor.DisplayName = field.DisplayName;
			descriptor.Type = field.Type;
			descriptor.Metadata.ReadOnly = field.ReadOnly;
			descriptor.Metadata.Tooltip = field.Tooltip;
			descriptor.Metadata.HasClamp = field.HasClamp;
			descriptor.Metadata.ClampMin = field.ClampMin;
			descriptor.Metadata.ClampMax = field.ClampMax;
			descriptor.Metadata.Enum = field.Enum;
			descriptor.Metadata.ComponentTypeName = field.ComponentType;
			descriptor.Metadata.HeaderContent = field.Header;
			descriptor.Metadata.HeaderSize = field.HeaderSize;
			descriptor.Metadata.HasSpace = field.Space > 0;
			descriptor.Metadata.SpaceHeight = field.Space;
			descriptor.Metadata.ListItemType = field.ItemType;
			for (const auto& [name, type] : field.ItemFields) {
				PropertyMetadata::ListItemField item;
				item.Name = item.DisplayName = name;
				item.Type = type;
				descriptor.Metadata.ListItemFields.push_back(std::move(item));
			}
			const auto schema = descriptor.Metadata.ListItemFields;
			const std::string key = className + "." + field.Name;
			descriptor.Get = [className, index, key, schema, item = field.ItemType, name = field.Name, fallback = field.DefaultValue, type = field.Type](const Entity& entity) {
				std::string value = fallback;
				if (const ScriptInstance* script = FindNative(entity, className, index)) {
					const auto& pending = entity.GetComponent<ScriptComponent>().PendingFieldValues;
					if (const auto saved = pending.find(key); saved != pending.end()) value = saved->second;
					if (NativeScript* native = LiveInstance(*script)) ScriptSystem::GetNativeHost().GetFieldValue(native, name, value);
				}
				if (type == PropertyType::List) return ScriptFieldLists::MakeListPropertyValue(value, item, schema);
				return PropertyValue::FromString(type, value);
			};
			if (!field.ReadOnly) {
				descriptor.Set = [className, index, key, schema, component = field.ComponentType, name = field.Name](Entity& entity, const PropertyValue& value) {
					ScriptInstance* script = FindNative(entity, className, index);
					if (!script) throw std::runtime_error("Native script '" + className + "' is not attached");
					const auto text = value.Type == PropertyType::List ? ScriptFieldLists::EncodeScriptList(value.ListValue, schema) : value.ToString();
					if (NativeScript* native = LiveInstance(*script); native && !ScriptSystem::GetNativeHost().SetFieldValue(native, name, text))
						throw std::runtime_error("Native script '" + className + "' refused field '" + name + "'");
					auto& scripts = entity.GetComponent<ScriptComponent>();
					scripts.PendingFieldValues[key] = text;
					if (index && entity.GetScene()) entity.GetScene()->MarkDirty();
					if (value.Type == PropertyType::EntityRef) scripts.PendingFieldMetadata[key] = R"({"type":"entity"})";
					if (value.Type == PropertyType::ComponentRef) {
						auto meta = Json::Value::MakeObject();
						meta.AddMember("type", "component:" + component);
						scripts.PendingFieldMetadata[key] = Json::Stringify(meta);
					}
				};
			}
			result.push_back(std::move(descriptor));
		}
		for (size_t i = 0; i < fields.size(); ++i) {
			if (fields[i].EnabledIfField.empty()) continue;
			for (const auto& gate : result) {
				if (gate.Name != fields[i].EnabledIfField) continue;
				result[i].Metadata.EnabledIfFn = [get = gate.Get, expected = fields[i].EnabledIfValue](const Entity& e) {
					return get(e).ToString() == expected;
				};
				break;
			}
		}
		return result;
	}
}
