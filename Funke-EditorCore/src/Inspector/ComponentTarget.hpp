#pragma once

#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"

namespace Funke::ComponentTarget {
	inline const ComponentInfo* FindComponentByDisplayName(const std::string& displayName) {
		const ComponentInfo* found = nullptr;
		SceneManager::GetComponentRegistry().ForEachComponentInfo(
			[&](const std::type_index&, const ComponentInfo& info) {
				if (!found && info.category == ComponentCategory::Component && (info.displayName == displayName || info.serializedName == displayName)) {
					found = &info;
				}
			});
		return found;
	}

	inline bool Matches(Entity entity, const std::string& displayName) {
		if (const ComponentInfo* info = FindComponentByDisplayName(displayName)) return info->has && info->has(entity);
		if (!entity.HasComponent<ScriptComponent>()) return false;
		if (displayName.starts_with("cpp:")) {
			return entity.GetComponent<ScriptComponent>().HasScript(displayName.substr(4), ScriptType::Native);
		}
		if (displayName.starts_with("type:")) {
			auto& scripts = entity.GetComponent<ScriptComponent>();
			scripts.MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
			// C# fields can reference managed components and C# scripts (EntityScript) alike.
			return scripts.HasManagedComponent(displayName) || scripts.HasScript(displayName, ScriptType::Managed);
		}
		const auto identity = BoltScriptHost::ComponentIdentity(displayName);
		return !identity.empty() && entity.GetComponent<ScriptComponent>().HasScript(identity,ScriptType::Bolt);
	}
}
