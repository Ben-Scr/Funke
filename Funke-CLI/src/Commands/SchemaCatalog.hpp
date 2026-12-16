#pragma once
#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// JSON Schemas (draft 2020-12) of the files agents and scripts write by hand. The .schema.json files in
// Funke-CLI/schemas are the source; they ship in a "schemas" folder next to funke.
namespace Funke::Cli::SchemaCatalog {

	struct Entry {
		std::string_view Kind;
		std::string_view Summary;
	};

	constexpr std::array k_Entries{
		Entry{ "test-suite", "Suite for `funke test`: steps with waitUntil, assert, input, screenshot and exec" },
		Entry{ "input-script", "Timed input for `funke run --input-script`, `funke editor input` and test suites" },
		Entry{ "editor-apply", "Batch for `funke editor apply --file`: transactional scene edits" },
		Entry{ "material", "A .material asset: standard PBR fields or custom shader properties" },
	};

	// Built by funke from the engine's component registry instead of read from a file.
	constexpr std::array k_GeneratedEntries{
		Entry{ "scene", "A .scene file in JSON: entities, every built-in component with its keys and types, systems" },
		Entry{ "prefab", "A .prefab file in JSON: the same entity and component rules as scenes" },
	};

	inline bool IsGenerated(std::string_view kind) {
		for (const Entry& entry : k_GeneratedEntries) {
			if (entry.Kind == kind) return true;
		}
		return false;
	}

	inline const Entry* Find(std::string_view kind) {
		for (const Entry& entry : k_Entries) {
			if (entry.Kind == kind) return &entry;
		}
		return nullptr;
	}

	inline std::string FileName(std::string_view kind) { return std::string(kind) + ".schema.json"; }

	// SDK bundle (next to the exe), then a source checkout (bin/<cfg>/Funke-CLI/ -> Funke-CLI/schemas).
	inline std::vector<std::filesystem::path> Directories(const std::filesystem::path& exeDir) {
		return {
			exeDir / "schemas",
			exeDir / "EngineSDK" / "schemas",
			exeDir.parent_path().parent_path().parent_path() / "Funke-CLI" / "schemas" };
	}

	inline std::filesystem::path Locate(const std::filesystem::path& exeDir, std::string_view kind) {
		std::error_code error;
		for (const std::filesystem::path& directory : Directories(exeDir)) {
			const std::filesystem::path candidate = directory / FileName(kind);
			if (std::filesystem::is_regular_file(candidate, error)) return candidate.lexically_normal();
		}
		return {};
	}

} // namespace Funke::Cli::SchemaCatalog
