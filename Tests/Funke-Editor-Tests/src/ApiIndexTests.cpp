#include <doctest/doctest.h>
#include "../../../Funke-CLI/src/Commands/ApiIndex.hpp"

#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <filesystem>

using namespace Funke;
using namespace Funke::Cli;

namespace {
	constexpr std::string_view k_Fixture = R"json({
"formatVersion": 1,
"assembly": "Funke-ScriptCore",
"version": "1.0.0",
"types": [
{"name":"Component","fullName":"Funke.Component","namespace":"Funke","kind":"class","signature":"public abstract class Component","members":[
 {"name":"Component","kind":"constructor","signature":"protected Component()"},
 {"name":"Entity","kind":"property","signature":"public Entity? Entity { get; }","summary":"The entity this component sits on."}
]},
{"name":"Transform2D","fullName":"Funke.Transform2D","namespace":"Funke","kind":"class","signature":"public class Transform2D : Component","base":"Funke.Component","members":[
 {"name":"Position","kind":"property","signature":"public Vector2 Position { get; set; }","summary":"World-space position."},
 {"name":"Translate","kind":"method","signature":"public void Translate(Vector2 delta)","params":{"delta":"World units."}},
 {"name":"OldMove","kind":"method","signature":"public void OldMove()","obsolete":"Use Translate."}
]},
{"name":"NativeList<T>","fullName":"Funke.Collections.Native.NativeList<T>","namespace":"Funke.Collections.Native","kind":"class","signature":"public sealed class NativeList<T> : IDisposable where T : unmanaged","members":[]},
{"name":"Random","fullName":"Funke.Random","namespace":"Funke","kind":"class","signature":"public static class Random","members":[
 {"name":"Range","kind":"method","signature":"public static float Range(float min, float max)","static":true}
]},
{"name":"Random","fullName":"Funke.Jobs.Random","namespace":"Funke.Jobs","kind":"struct","signature":"public struct Random","members":[]},
{"name":"KeyCode","fullName":"Funke.KeyCode","namespace":"Funke","kind":"enum","signature":"public enum KeyCode","members":[
 {"name":"Space","kind":"value","signature":"Space = 32"}
]}
]
})json";

	ApiIndex::Index LoadFixture() {
		ApiIndex::Index index;
		std::string error;
		REQUIRE_MESSAGE(ApiIndex::Parse(k_Fixture, index, error), error);
		return index;
	}
}

TEST_CASE("API index parses types, members and docs") {
	const ApiIndex::Index index = LoadFixture();
	CHECK(index.Assembly == "Funke-ScriptCore");
	REQUIRE(index.Types.size() == 6);
	const ApiIndex::Type& transform = index.Types[1];
	CHECK(transform.Base == "Funke.Component");
	REQUIRE(transform.Members.size() == 3);
	CHECK(transform.Members[0].Summary == "World-space position.");
	REQUIRE(transform.Members[1].Params.size() == 1);
	CHECK(transform.Members[1].Params[0].first == "delta");
	CHECK(transform.Members[2].Obsolete == "Use Translate.");
	CHECK(index.Types[3].Members[0].Static);
}

TEST_CASE("API index rejects other formats instead of guessing") {
	ApiIndex::Index index;
	std::string error;
	CHECK_FALSE(ApiIndex::Parse(R"({"formatVersion":2,"types":[]})", index, error));
	CHECK(error.find("format 2") != std::string::npos);
	CHECK_FALSE(ApiIndex::Parse(R"({"types":[]})", index, error));
	CHECK_FALSE(ApiIndex::Parse("not json", index, error));
}

TEST_CASE("API search ranks names over signatures and honours the kind filter") {
	const ApiIndex::Index index = LoadFixture();

	std::size_t total = 0;
	std::vector<ApiIndex::Hit> hits = ApiIndex::Search(index, "position", {}, 10, &total);
	REQUIRE(hits.size() == 1);
	CHECK(total == 1);
	CHECK(hits[0].Owner->Name == "Transform2D");
	REQUIRE(hits[0].Entry);
	CHECK(hits[0].Entry->Name == "Position");

	// Qualified, case-insensitive.
	hits = ApiIndex::Search(index, "transform2d.translate", {}, 10);
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].Entry->Name == "Translate");

	// "Random" names two types and appears in no member name: both types, the type before any member.
	hits = ApiIndex::Search(index, "random", {}, 10);
	REQUIRE(hits.size() >= 2);
	CHECK_FALSE(hits[0].Entry);
	CHECK_FALSE(hits[1].Entry);

	hits = ApiIndex::Search(index, "random", "method", 10);
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].Entry->Name == "Range");

	// Every word has to match.
	CHECK(ApiIndex::Search(index, "position rigidbody", {}, 10).empty());
	CHECK(ApiIndex::Search(index, "world position", {}, 10).size() == 1);

	// "enum" covers the values too; a Unity name that does not exist finds nothing.
	hits = ApiIndex::Search(index, "space", "enum", 10);
	REQUIRE(hits.size() == 1);
	CHECK(hits[0].Entry->Kind == "value");
	CHECK(ApiIndex::Search(index, "GetComponentInChildren", {}, 10).empty());

	// A limit trims the list, not the count.
	hits = ApiIndex::Search(index, "public", {}, 2, &total);
	CHECK(hits.size() == 2);
	CHECK(total > 2);
}

TEST_CASE("API search lists obsolete members after current ones") {
	const ApiIndex::Index index = LoadFixture();
	const std::vector<ApiIndex::Hit> hits = ApiIndex::Search(index, "void", "method", 10);
	REQUIRE(hits.size() == 2);
	CHECK(hits[0].Entry->Name == "Translate");
	CHECK(hits[1].Entry->Name == "OldMove");
}

TEST_CASE("API type lookup accepts short, full and generic names") {
	const ApiIndex::Index index = LoadFixture();
	CHECK(ApiIndex::FindTypes(index, "Transform2D").size() == 1);
	CHECK(ApiIndex::FindTypes(index, "transform2d").size() == 1);
	CHECK(ApiIndex::FindTypes(index, "Funke.Transform2D").size() == 1);
	CHECK(ApiIndex::FindTypes(index, "NativeList").size() == 1);
	CHECK(ApiIndex::FindTypes(index, "NativeList<T>").size() == 1);
	CHECK(ApiIndex::FindTypes(index, "Random").size() == 2);
	CHECK(ApiIndex::FindTypes(index, "Funke.Jobs.Random").size() == 1);
	CHECK(ApiIndex::FindTypes(index, "Rigidbody").empty());

	const std::vector<const ApiIndex::Type*> bases = ApiIndex::BaseChain(index, index.Types[1]);
	REQUIRE(bases.size() == 1);
	CHECK(bases[0]->FullName == "Funke.Component");
}

// The index the build generated, when this checkout has one: guards the generator's contract with the CLI.
TEST_CASE("Generated ScriptCore API index is complete and hides the interop layer") {
	const std::filesystem::path path = Path::FromUtf8(Path::ExecutableDir()).parent_path() / "Funke-ScriptCore"
		/ std::string(ApiIndex::k_FileName);
	std::error_code error;
	if (!std::filesystem::is_regular_file(path, error)) {
		MESSAGE("skipped: no generated index at " << Path::ToUtf8(path));
		return;
	}

	ApiIndex::Index index;
	std::string parseError;
	REQUIRE_MESSAGE(ApiIndex::Parse(File::ReadAllText(Path::ToUtf8(path)), index, parseError), parseError);
	CHECK(index.Types.size() > 100);

	for (const ApiIndex::Type& type : index.Types) {
		CHECK_MESSAGE(type.Namespace.find("Interop") == std::string::npos, type.FullName);
		CHECK_MESSAGE(type.Namespace.find("Internal") == std::string::npos, type.FullName);
		CHECK_MESSAGE(type.Name != "InternalCalls", type.FullName);
		CHECK_MESSAGE(!type.Signature.empty(), type.FullName);
	}

	// Undocumented members are exactly what the XML doc file lacks.
	const std::vector<const ApiIndex::Type*> transform = ApiIndex::FindTypes(index, "Transform2D");
	REQUIRE(transform.size() == 1);
	const auto hasMember = [](const ApiIndex::Type& type, std::string_view name, std::string_view kind) {
		for (const ApiIndex::Member& member : type.Members) {
			if (member.Name == name && member.Kind == kind) return true;
		}
		return false;
	};
	CHECK(hasMember(*transform[0], "Position", "property"));
	CHECK(hasMember(*transform[0], "LocalRotation", "property"));

	const std::vector<const ApiIndex::Type*> script = ApiIndex::FindTypes(index, "EntityScript");
	REQUIRE(script.size() == 1);
	CHECK(hasMember(*script[0], "OnUpdate", "method"));
	CHECK(hasMember(*script[0], "OnCollisionEnter2D", "method"));
	CHECK_FALSE(ApiIndex::BaseChain(index, *script[0]).empty());

	const std::vector<const ApiIndex::Type*> keys = ApiIndex::FindTypes(index, "KeyCode");
	REQUIRE(keys.size() == 1);
	CHECK(keys[0]->Kind == "enum");
	CHECK(hasMember(*keys[0], "Space", "value"));
}
