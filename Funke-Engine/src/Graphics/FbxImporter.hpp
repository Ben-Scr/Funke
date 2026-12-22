#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace Funke {
	struct MeshAsset;
	inline constexpr const char* k_FbxMeshExtension = ".fbx";

	// All external images go through the same rooted asset reader as glTF.
	using FbxExternalReader = std::function<bool(const std::string&, std::vector<uint8_t>&)>;
	FUNKE_API bool ParseFbx(std::span<const uint8_t> bytes, const FbxExternalReader& readExternal,
		MeshAsset& asset, std::string* error = nullptr);
}
