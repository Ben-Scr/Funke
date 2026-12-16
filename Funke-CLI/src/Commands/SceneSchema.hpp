#pragma once
#include "Serialization/Json.hpp"

#include <map>
#include <set>
#include <string>
#include <string_view>

namespace Funke::Cli::SceneSchema {

	// kind is "scene" or "prefab". Lists the components of the registry at call time: built-ins and loaded packages.
	Json::Value Build(std::string_view kind);

	// Registered component (built-in, plus those of packages loaded by ProjectPackages) -> every key its reader
	// accepts. Components whose reader enumerates its object (and so takes any key) are left out. Computed once, so
	// load the packages first.
	const std::map<std::string, std::set<std::string>>& AcceptedComponentKeys();

	// uuid, name, parentUuid, Scripts, prefab-instance keys and the other keys the entity reader looks up.
	bool IsEntityKey(std::string_view key);

} // namespace Funke::Cli::SceneSchema
