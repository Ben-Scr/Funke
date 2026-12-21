#pragma once

#include "Scene/EntityHandle.hpp"
#include <filesystem>
#include <vector>

namespace Funke::EditorScriptDiscovery { struct ScriptEntry; }

namespace Funke::UIEditor {
	class ShellHost;
	namespace Gizmo { struct Ray; }

	inline constexpr unsigned k_AssetDragGroup = 0xA55E;

	void CollectCSharpFile(const std::filesystem::path& path, std::vector<EditorScriptDiscovery::ScriptEntry>& entries);
	enum class ScriptTarget { Entity, Scene };
	void CollectDroppedScripts(const std::filesystem::path& path, ScriptTarget target, std::vector<EditorScriptDiscovery::ScriptEntry>& entries);
	bool PlaceAssets(ShellHost& host, EntityHandle parent, const Gizmo::Ray* ray = nullptr);
}
