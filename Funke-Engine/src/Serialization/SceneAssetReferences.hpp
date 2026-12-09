#pragma once
#include "Serialization/Json.hpp"
#include <cstdint>
#include <vector>

namespace Funke::SceneAssetReferences {
	// Every integer-looking id stored under a key that names an asset reference in a parsed scene or
	// prefab; speculative (non-assets included), for prefetching. Engine-internal.
	void CollectAssetIdCandidates(const Json::Value& value, std::vector<uint64_t>& ids, bool assetField = false);
}
