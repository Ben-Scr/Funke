#pragma once

#include "Collections/Ids.hpp"

#include <string>

namespace Funke {

	struct PrefabInstanceComponent {
		AssetGUID PrefabGUID = AssetGUID(0);
		uint64_t SourceEntityId = 0;
	};

	// Placeholder for a scene prefab instance whose prefab could not be loaded (deleted, renamed, GUID changed).
	// Holds the instance's serialized JSON so a save writes it back unchanged. Internal: not in the component registry.
	struct UnresolvedPrefabInstanceComponent {
		std::string InstanceJson;
	};

	// On entities a prefab instance nested in another prefab expanded into: the nested prefab, the entity's id
	// inside it and the nested instance's id in the owning prefab. Saving the owner writes the group back as one
	// instance entry instead of copies. Internal: not in the component registry.
	struct NestedPrefabLinkComponent {
		AssetGUID PrefabGUID = AssetGUID(0);
		uint64_t SourceEntityId = 0;
		uint64_t InstanceId = 0;
	};

}
