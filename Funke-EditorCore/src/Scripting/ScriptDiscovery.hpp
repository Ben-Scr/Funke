#pragma once

#include "Scripting/ScriptType.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Funke::EditorScriptDiscovery {

	struct ScriptEntry {
		std::string ClassName;
		std::filesystem::path Path;
		std::string Extension;
		ScriptType Type = ScriptType::Unknown;
		// Mutually exclusive: managed (: Component, via ScriptComponent) vs native-backed (: IComponent, via ComponentRegistry). Attach paths differ, so the popup must distinguish them.
		bool IsManagedComponent = false;
		bool IsNativeComponent = false;
		std::string NativeName;
		bool IsSceneSystem = false;
		bool IsGlobalSystem = false;
		// Assembly (Pkg.*) of a class that ships in a package; those have no Path.
		std::string Package;

		bool IsPackage() const { return !Package.empty(); }
	};

	// Presentation only: keep the canonical identity for lookups and saved data.
	std::string ClassDisplayName(const std::string& className);

	// C# IComponent structs register with their "type:" identity as display name; strip it for presentation only.
	inline std::string TypeDisplayName(std::string_view name)
	{
		return std::string(name.starts_with("type:") ? name.substr(5) : name);
	}

	// ImGui label showing TypeDisplayName while keeping the identity as the ID.
	inline std::string TypeDisplayLabel(const std::string& name)
	{
		return name.starts_with("type:") ? TypeDisplayName(name) + "##" + name : name;
	}

	inline constexpr const char* ScriptIconName(ScriptType type)
	{
		if (type == ScriptType::Bolt) return "script_bolt";
		return type == ScriptType::Native ? "script_cpp" : "script";
	}

	std::string MenuLabel(const ScriptEntry& entry);
	// ImGui id that stays unique for entries without a file.
	std::string EntryId(const ScriptEntry& entry);
	// "Funke.Networking.NetworkObject" -> "NetworkObject".
	std::string ShortClassName(const std::string& className);
	// "Pkg.Funke.Networking" -> "Funke.Networking".
	std::string PackageDisplayName(const std::string& assembly);
	bool IsNativeScriptBootstrapFile(const std::filesystem::path& path);
	bool IsCSharpScriptExtension(const std::string& extension);
	bool IsNativeScriptSourceExtension(const std::string& extension);
	bool IsValidRegisteredScriptToken(const std::string& token);
	std::string BuildBoltScriptSource(const std::string& className);
	enum class CSharpTemplate { Entity, SceneSystem, GlobalSystem, Empty, Component, NativeComponent, DataAsset };
	std::string BuildCSharpScriptSource(const std::string& className, CSharpTemplate kind);
	enum class NativeTemplate { Entity, SceneSystem, GlobalSystem, DataAsset, Component, EditorWindow, Empty };
	std::string BuildNativeScriptSource(const std::string& className, NativeTemplate kind = NativeTemplate::Entity);
	std::string SanitizeIdentifier(const std::string& input, const std::string& fallback);
	bool ContainsScriptEntry(
		const std::vector<ScriptEntry>& entries,
		const std::string& className,
		ScriptType type);
	void AppendScriptEntry(
		std::vector<ScriptEntry>& entries,
		const std::string& className,
		const std::filesystem::path& path,
		const std::string& extension,
		ScriptType type,
		bool isManagedComponent = false,
		bool isNativeComponent = false,
		std::string nativeName = {},
		bool isSceneSystem = false,
		bool isGlobalSystem = false);
	std::string ReadSourceWithoutWhitespace(const std::filesystem::path& filePath);
	bool SourceHasBaseClass(const std::string& compactSource, std::string_view baseClassName);
	bool SourceLooksLikeManagedComponent(const std::filesystem::path& filePath);
	// Must use raw source, not whitespace-stripped: interior spaces in attribute string literals would be collapsed and never match the C++ display name.
	std::string ExtractNativeComponentAttributeName(const std::filesystem::path& filePath);
	std::string NativeSourceWithoutCommentsAndLiterals(const std::string& source);
	std::vector<std::string> ExtractRegisteredNativeDataAssets(const std::filesystem::path& filePath);
	std::vector<std::string> ExtractRegisteredNativeScriptClasses(const std::filesystem::path& filePath);
	void CollectScriptFile(const std::filesystem::path& filePath, std::vector<ScriptEntry>& entries);
	void CollectScriptFiles(const std::filesystem::path& directory, std::vector<ScriptEntry>& entries);
	void SortScriptEntries(std::vector<ScriptEntry>& entries);
	// Parses the managed GetPackageScriptTypes JSON; names the project scan already found are skipped.
	void AppendPackageScriptEntries(const std::string& json, std::vector<ScriptEntry>& entries);
	void MarkDirty();
	uint64_t GetSourceRevision();
	void AppendCompiledProjectScriptEntries(const char* json, std::vector<ScriptEntry>& entries);
	void AppendCompiledProjectScripts(std::vector<ScriptEntry>& entries);
	void CollectProjectScriptEntries(std::vector<ScriptEntry>& entries);

} // namespace Funke::EditorScriptDiscovery
