#pragma once
#include "Inspector/PropertyDescriptor.hpp"

#include <string>
#include <optional>
#include <vector>

namespace Funke {
	class Entity;

	// Authored fields of a C++ script class, as editor transactions see them: the value is the text saved in
	// ScriptComponent::PendingFieldValues (what scenes and undo snapshots store), mirrored into a live instance
	// only while the native host still owns it. Empty when the loaded script DLL lacks the class.
	std::vector<PropertyDescriptor> BuildNativeScriptFieldProperties(const std::string& className, std::optional<size_t> index = {});

	// The live instance of the entity's first native script of that class may hold runtime state no snapshot
	// can restore; a stale pointer (instance destroyed by a DLL unload) does not count.
	bool HasLiveNativeScript(const Entity& entity, const std::string& className);
}
