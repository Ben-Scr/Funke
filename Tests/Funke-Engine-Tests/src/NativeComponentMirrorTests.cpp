#include <doctest/doctest.h>
#include "Core/Application.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <typeindex>
#include <utility>
#include <vector>

using namespace Funke;

namespace {
	// Every built-in with a Funke.Native C# mirror. The C# suite validates each mirror against the same fixtures.
	const char* const k_MirroredComponents[] = {
		"Transform 2D", "Sprite Renderer", "Rect Transform 2D", "Image", "Physics Layer", "Animator",
		"Transform 3D", "Camera 3D", "Directional Light", "Point Light", "Spot Light", "Reflection Probe", "Light Probe Volume", "Planar Reflection",
		"Mesh Renderer", "Skinned Mesh Renderer", "Character Controller 3D", "Mesh Renderer 2D",
	};

	std::filesystem::path FixtureDirectory() {
		// gmake passes a relative __FILE__ ("src/..."), so walk up from it and from the working directory.
		const std::filesystem::path relative = std::filesystem::path("Tests") / "Fixtures" / "ComponentLayouts";
		for (auto directory : { std::filesystem::absolute(std::filesystem::path(__FILE__)).parent_path(), std::filesystem::current_path() }) {
			while (!directory.empty()) {
				if (std::filesystem::is_directory(directory / relative)) return directory / relative;
				const auto parent = directory.parent_path();
				if (parent == directory) break;
				directory = parent;
			}
		}
		return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "Fixtures" / "ComponentLayouts";
	}

	std::string ReadContract(const char* name) {
		const int size = ScriptBindings::GetComponentLayoutBuffer(name, nullptr, 0);
		if (size <= 0) return {};
		std::string buffer(static_cast<size_t>(size) + 1, '\0');
		ScriptBindings::GetComponentLayoutBuffer(name, buffer.data(), static_cast<int>(buffer.size()));
		buffer.resize(static_cast<size_t>(size));
		return buffer;
	}
}

TEST_CASE("Every Funke.Native mirror has a field contract that matches its checked-in fixture") {
	Application app;
	RegisterBuiltInComponents(SceneManager::GetComponentRegistry());
	// FUNKE_UPDATE_COMPONENT_LAYOUT_FIXTURES=1 rewrites the fixtures after an intended native layout change.
	const bool update = std::getenv("FUNKE_UPDATE_COMPONENT_LAYOUT_FIXTURES") != nullptr;
	for (const char* name : k_MirroredComponents) {
		CAPTURE(name);
		const std::string contract = ReadContract(name);
		REQUIRE_FALSE(contract.empty());
		const Json::Value parsed = Json::Parse(contract.c_str());
		CHECK_FALSE(parsed.FindMember("dynamic")->AsBoolOr(true));
		const uint64_t managedSize = parsed.FindMember("managedSize")->AsUInt64Or(0);
		CHECK(managedSize > 0);
		CHECK(managedSize <= parsed.FindMember("size")->AsUInt64Or(0));

		// Fields must be in order, inside the prefix and non-overlapping, so a mirror can declare them sequentially.
		uint64_t end = 0;
		const auto& fields = parsed.FindMember("fields")->GetArray();
		CHECK_FALSE(fields.empty());
		for (const auto& field : fields) {
			const uint64_t offset = field.FindMember("offset")->AsUInt64Or(0);
			const uint64_t fieldSize = field.FindMember("size")->AsUInt64Or(0);
			CAPTURE(field.FindMember("path")->AsStringOr());
			CHECK(offset >= end);
			CHECK(field.FindMember("type")->AsStringOr() != "unsupported");
			end = offset + fieldSize;
		}
		CHECK(end <= managedSize);

		// Command buffers add a mirror by its bytes, so the emplacer must take exactly the mirror's size.
		const ComponentInfo* info = nullptr;
		std::as_const(SceneManager::GetComponentRegistry()).ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& candidate) {
			if (candidate.displayName == name) info = &candidate;
		});
		REQUIRE(info != nullptr);
		CHECK(info->emplaceFromBytes != nullptr);
		CHECK(info->bytePayloadSize == managedSize);

		// The total size is left out: members behind the prefix (std::map, std::string) differ per standard library and build.
		Json::Value pinned = Json::Value::MakeObject();
		pinned.AddMember("version", parsed.FindMember("version")->AsUInt64Or(0));
		pinned.AddMember("dynamic", false);
		pinned.AddMember("managedSize", managedSize);
		pinned.AddMember("fields", *parsed.FindMember("fields"));
		std::string actual = Json::Stringify(pinned, true);
		std::erase(actual, '\r');
		while (!actual.empty() && actual.back() == '\n') actual.pop_back();

		const std::filesystem::path fixture = FixtureDirectory() / (std::string(name) + ".json");
		if (update) {
			std::filesystem::create_directories(fixture.parent_path());
			CHECK(File::WriteAllText(fixture.string(), actual + "\n"));
			continue;
		}
		REQUIRE(std::filesystem::exists(fixture));
		std::string expected = File::ReadAllText(fixture.string());
		// A checkout may have converted the fixture to CRLF.
		std::erase(expected, '\r');
		while (!expected.empty() && expected.back() == '\n') expected.pop_back();
		CHECK(actual == expected);
	}
}

TEST_CASE("Mesh_GetData reads geometry back and Mesh_CreateRuntimeCopy makes an independent runtime mesh") {
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	REQUIRE(bindings.Mesh_GetData != nullptr);
	REQUIRE(bindings.Mesh_CreateRuntimeCopy != nullptr);

	const uint64_t source = bindings.Mesh_CreateRuntime();
	const float positions[] = { 0, 0, 0, 0, 0, -1, 1, 0, 0 };
	const float uvs[] = { 0, 0, 1, 0, 0, 1 };
	const uint32_t indices[] = { 0, 2, 1 };
	REQUIRE(bindings.Mesh_SetData(source, positions, nullptr, uvs, 3, indices, 3) == 1);

	float readPositions[9] = {};
	float readNormals[9] = {};
	float readUvs[6] = {};
	uint32_t readIndices[3] = {};
	REQUIRE(bindings.Mesh_GetData(source, readPositions, readNormals, readUvs, 3, readIndices, 3) == 1);
	CHECK(readPositions[5] == doctest::Approx(-1.0f));
	CHECK(readUvs[2] == doctest::Approx(1.0f));
	CHECK(readNormals[1] == doctest::Approx(1.0f));
	CHECK(readIndices[1] == 2);

	// Null streams are skipped, and a short capacity copies only that many vertices.
	float firstPosition[3] = { 9, 9, 9 };
	CHECK(bindings.Mesh_GetData(source, firstPosition, nullptr, nullptr, 1, nullptr, 0) == 1);
	CHECK(firstPosition[2] == doctest::Approx(0.0f));
	CHECK(bindings.Mesh_GetData(12345, readPositions, nullptr, nullptr, 3, nullptr, 0) == 0);

	const uint64_t copy = bindings.Mesh_CreateRuntimeCopy(source);
	REQUIRE(copy != 0);
	CHECK(copy != source);
	CHECK(bindings.Mesh_IsRuntime(copy) == 1);
	const float moved[] = { 5, 0, 0, 0, 0, -1, 1, 0, 0 };
	REQUIRE(bindings.Mesh_SetData(copy, moved, nullptr, nullptr, 3, indices, 3) == 1);
	REQUIRE(bindings.Mesh_GetData(source, readPositions, nullptr, nullptr, 3, nullptr, 0) == 1);
	CHECK(readPositions[0] == doctest::Approx(0.0f));
	CHECK(MeshLibrary::Get(copy)->Data.Vertices[0].Position[0] == doctest::Approx(5.0f));

	CHECK(bindings.Mesh_CreateRuntimeCopy(12345) == 0);
	CHECK(bindings.Mesh_DestroyRuntime(copy) == 1);
	CHECK(bindings.Mesh_DestroyRuntime(source) == 1);
}
