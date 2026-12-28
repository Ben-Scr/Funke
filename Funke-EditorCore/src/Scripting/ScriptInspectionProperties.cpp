#include <pch.hpp>
#include <algorithm>
#include "Scripting/ScriptComponentInspector.hpp"
#include "Scripting/NativeScriptFieldProperties.hpp"
#include "Scripting/ScriptFieldDescriptors.hpp"

namespace Funke {
	std::vector<PropertyDescriptor> GetSceneSystemProperties(Scene& scene, const std::string& className) {
		std::vector<PropertyDescriptor> result;
		for (auto& field : ReadSceneSystemFields(scene, className))
			result.push_back(BuildSceneSystemFieldDescriptor(std::move(field), className));
		return result;
	}

	std::vector<PropertyDescriptor> GetDataAssetProperties(uint64_t guid, bool& writeFailed) {
		std::vector<PropertyDescriptor> result;
		const char* fields = DataAssetManager::GetFields(guid);
		if (fields && *fields)
			for (const auto& record : ParseEditorFields(fields)) result.push_back(BuildDataAssetFieldDescriptor(record, guid, writeFailed));
		return result;
	}

	std::vector<PropertyDescriptor> GetScriptClassProperties(const std::string& className) {
		std::vector<PropertyDescriptor> result;
		const auto& callbacks = ScriptEngine::GetCallbacks();
		if (!callbacks.GetClassFieldDefs) return result;
		const char* json = callbacks.GetClassFieldDefs(("schema:" + className).c_str());
		if (!json || !*json) return result;
		const auto records = ParseEditorFields(json);
		auto values = std::make_shared<ScriptFieldValueMap>();
		for (const auto& record : records) result.push_back(BuildScriptFieldDescriptor(record, className, 0, false, false, values, records));
		return result;
	}

	std::vector<ScriptInspectionProperties> GetScriptInspectionProperties(const Entity& entity) {
		// The scene bridge cannot inspect live managed component instances.
		auto sections = GetScriptInspectionProperties(std::span(&entity, 1));
		if (Application::GetIsPlaying()) {
			for (auto& section : sections) if (section.Name.starts_with("managed:"))
				for (auto& descriptor : section.Properties) descriptor.Get = {};
		}
		return sections;
	}

	std::vector<ScriptInspectionProperties> GetScriptInspectionProperties(std::span<const Entity> entities) {
		std::vector<ScriptInspectionProperties> result;
		if (entities.empty()) return result;
		for (const Entity& target : entities) if (!target.HasComponent<ScriptComponent>()) return result;
		const Entity& entity = entities.front();
		const auto componentValues = [&](const std::string& owner, const std::vector<EditorFieldRecord>& records) {
			auto values = std::make_shared<ScriptFieldValueMap>();
			for (const Entity& target : entities) {
				const auto& pending = target.GetComponent<ScriptComponent>().PendingFieldValues;
				auto& bucket = (*values)[static_cast<uint32_t>(target.GetHandle())];
				for (const auto& record : records) {
					const auto it = pending.find(owner + "." + record.Name);
					bucket[record.Name] = it != pending.end() ? it->second : record.Value;
				}
			}
			return values;
		};
		const auto& scripts = entity.GetComponent<ScriptComponent>();
		const auto& callbacks = ScriptEngine::GetCallbacks();
		for (size_t index = 0; index < scripts.Scripts.size(); ++index) {
			const auto& script = scripts.Scripts[index];
			const std::string className = script.GetClassName();
			// Script setters address a slot, so a shared row must refer to the same script on every target.
			if (!std::all_of(entities.begin(), entities.end(), [&](const Entity& target) {
				const auto& list = target.GetComponent<ScriptComponent>().Scripts;
				return index < list.size() && list[index].GetType() == script.GetType() && list[index].GetClassName() == className;
			})) continue;
			ScriptInspectionProperties section{ "script:" + className, {} };
			if (script.GetType() == ScriptType::Native) {
				section.Properties = BuildNativeScriptFieldProperties(className);
			}
			else if (script.GetType() == ScriptType::Bolt) {
				section.Properties = BoltFieldDescriptors(entities, className, index);
			}
			else if (CanBeManagedScript(script.GetType())) {
				const char* json = script.HasManagedInstance() && callbacks.GetScriptFields
					? callbacks.GetScriptFields(static_cast<int32_t>(script.GetGCHandle()))
					: callbacks.GetClassFieldDefs ? callbacks.GetClassFieldDefs(className.c_str()) : nullptr;
				if (json && *json) {
					auto records = ParseEditorFields(json);
					auto values = ReadScriptValues(entities, script, index, records);
					for (const auto& record : records) section.Properties.push_back(BuildScriptFieldDescriptor(
						record, className, index, true, Application::GetIsPlaying(), values, records));
				}
			}
			result.push_back(std::move(section));
		}
		for (const auto& className : scripts.ManagedComponents) {
			if (!std::all_of(entities.begin(), entities.end(), [&](const Entity& target) {
				return target.GetComponent<ScriptComponent>().HasManagedComponent(className);
			})) continue;
			ScriptInspectionProperties section{ "managed:" + className, {} };
			const char* json = callbacks.GetClassFieldDefs ? callbacks.GetClassFieldDefs(className.c_str()) : nullptr;
			if (json && *json) {
				auto records = ParseEditorFields(json);
				auto values = componentValues(className, records);
				for (const auto& record : records)
					section.Properties.push_back(BuildManagedComponentFieldDescriptor(record, className, values, records));
			}
			result.push_back(std::move(section));
		}
		return result;
	}
}
