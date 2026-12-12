#include <pch.hpp>
#include "Scripting/NativeScriptFieldProperties.hpp"

#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptSystem.hpp"

#include <stdexcept>

namespace Funke {
	namespace {
		// By value: Entity is a handle, and a const one only yields a const ScriptComponent.
		ScriptInstance* FindNative(Entity entity, const std::string& className) {
			if (!entity.IsValid() || !entity.HasComponent<ScriptComponent>()) return nullptr;
			for (auto& script : entity.GetComponent<ScriptComponent>().Scripts) {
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

	std::vector<PropertyDescriptor> BuildNativeScriptFieldProperties(const std::string& className) {
		std::vector<PropertyDescriptor> result;
		auto& host = ScriptSystem::GetNativeHost();
		if (!host.IsLoaded() || !host.HasClass(className)) return result;
		for (const auto& field : host.GetFieldDefinitions(className)) {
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
			const std::string key = className + "." + field.Name;
			descriptor.Get = [className, key, name = field.Name, fallback = field.DefaultValue, type = field.Type](const Entity& entity) {
				std::string value = fallback;
				if (const ScriptInstance* script = FindNative(entity, className)) {
					const auto& pending = entity.GetComponent<ScriptComponent>().PendingFieldValues;
					if (const auto saved = pending.find(key); saved != pending.end()) value = saved->second;
					if (NativeScript* native = LiveInstance(*script)) ScriptSystem::GetNativeHost().GetFieldValue(native, name, value);
				}
				return PropertyValue::FromString(type, value);
			};
			if (!field.ReadOnly) {
				descriptor.Set = [className, key, name = field.Name](Entity& entity, const PropertyValue& value) {
					ScriptInstance* script = FindNative(entity, className);
					if (!script) throw std::runtime_error("Native script '" + className + "' is not attached");
					const std::string text = value.ToString();
					if (NativeScript* native = LiveInstance(*script); native && !ScriptSystem::GetNativeHost().SetFieldValue(native, name, text))
						throw std::runtime_error("Native script '" + className + "' refused field '" + name + "'");
					entity.GetComponent<ScriptComponent>().PendingFieldValues[key] = text;
				};
			}
			result.push_back(std::move(descriptor));
		}
		return result;
	}
}
