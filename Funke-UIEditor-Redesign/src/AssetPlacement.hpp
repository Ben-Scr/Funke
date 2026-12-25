#pragma once

#include "Scene/EntityHandle.hpp"
#include <filesystem>
#include <vector>

namespace Funke { struct ComponentInfo; class Entity; class Scene; }
namespace Funke::EditorScriptDiscovery { struct ScriptEntry; }

namespace Funke::UIEditor {
	class ShellHost;
	namespace Gizmo { struct Ray; }

	inline constexpr unsigned k_AssetDragGroup = 0xA55E;

	void CollectCSharpFile(const std::filesystem::path& path, std::vector<EditorScriptDiscovery::ScriptEntry>& entries);
	enum class ScriptTarget { Entity, Scene };
	void CollectDroppedScripts(const std::filesystem::path& path, ScriptTarget target, std::vector<EditorScriptDiscovery::ScriptEntry>& entries);
	// The registered component of a C# IComponent or Bolt struct; null for scripts and for mirrors of engine components.
	const ComponentInfo* FindDynamicComponent(const EditorScriptDiscovery::ScriptEntry& entry);
	bool HasScriptEntry(const Entity& entity, const EditorScriptDiscovery::ScriptEntry& entry);
	bool AttachScriptEntry(Entity entity, Scene& scene, const EditorScriptDiscovery::ScriptEntry& entry);
	// Attaches the dragged scripts to target as one undo step. False when something else is being dragged.
	bool AttachDroppedScripts(ShellHost& host, EntityHandle target);
	bool PlaceAssets(ShellHost& host, EntityHandle parent, const Gizmo::Ray* ray = nullptr);
}
