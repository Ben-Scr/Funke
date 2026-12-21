#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace Funke {
	inline std::string SceneHierarchyTooltip(std::string_view scene, std::size_t count) {
		return std::string(scene) + "\n" + std::to_string(count) + (count == 1 ? " entity" : " entities");
	}
}
