#include <doctest/doctest.h>
#include "../../../Funke-CLI/src/Commands/SchemaCatalog.hpp"

#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

using namespace Funke;
using namespace Funke::Cli;

// Fixtures are validated against the schemas by scripts/dev/CheckSchemas.py; this guards what `funke schema` serves.
TEST_CASE("Every schema kind has a well-formed draft 2020-12 file, and every file a kind") {
	const std::filesystem::path exeDir = Path::FromUtf8(Path::ExecutableDir());
	std::filesystem::path directory;
	for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_Entries) {
		const std::filesystem::path path = SchemaCatalog::Locate(exeDir, entry.Kind);
		REQUIRE_MESSAGE(!path.empty(), std::string(entry.Kind));
		directory = path.parent_path();

		Json::Value schema;
		std::string error;
		REQUIRE_MESSAGE(Json::TryParse(File::ReadAllText(Path::ToUtf8(path)), schema, &error), (std::string(entry.Kind) + ": " + error));
		REQUIRE(schema.IsObject());
		const Json::Value* dialect = schema.FindMember("$schema");
		const Json::Value* id = schema.FindMember("$id");
		REQUIRE(dialect);
		REQUIRE(id);
		CHECK(dialect->AsStringOr() == "https://json-schema.org/draft/2020-12/schema");
		CHECK(id->AsStringOr() == "urn:funke:schema:" + std::string(entry.Kind));
		CHECK(schema.FindMember("title"));
		CHECK(schema.FindMember("description"));
	}

	std::size_t files = 0;
	std::error_code ec;
	for (const auto& file : std::filesystem::directory_iterator(directory, ec)) {
		if (file.path().filename().string().ends_with(".schema.json")) ++files;
	}
	CHECK(files == SchemaCatalog::k_Entries.size());
	CHECK_FALSE(SchemaCatalog::Find("scene"));
}
