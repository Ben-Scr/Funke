#pragma once
#include "Serialization/Json.hpp"

#include <map>
#include <set>
#include <string>
#include <string_view>

namespace Funke::Cli::SceneSchema {

	// kind is "scene" or "prefab".
	Json::Value Build(std::string_view kind);

	// Built-in component -> every key its reader accepts. Components whose reader enumerates its object (and so
	// takes any key) are left out. Computed once.
	const std::map<std::string, std::set<std::string>>& AcceptedComponentKeys();

	// uuid, name, parentUuid, Scripts, prefab-instance keys and the other keys the entity reader looks up.
	bool IsEntityKey(std::string_view key);

} // namespace Funke::Cli::SceneSchema
