#pragma once

#include "Project/FunkeProject.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Funke {
	// Keep the project's order and enabled flags. New scene names follow registry order.
	inline bool ReconcileBuildScenes(std::vector<FunkeProject::BuildSceneEntry>& scenes,
		const std::vector<std::string>& diskScenes) {
		std::unordered_map<std::string_view, bool> listed;
		listed.reserve(diskScenes.size());
		for (const auto& name : diskScenes) listed.emplace(name, false);

		const auto removed = std::erase_if(scenes, [&](const auto& entry) {
			const auto it = listed.find(entry.Name);
			if (it == listed.end()) return true;
			it->second = true;
			return false;
		});
		const size_t kept = scenes.size();
		for (const auto& name : diskScenes) {
			bool& present = listed.at(name);
			if (present) continue;
			scenes.push_back({ name, true });
			present = true;
		}
		return removed != 0 || kept != scenes.size();
	}
}
