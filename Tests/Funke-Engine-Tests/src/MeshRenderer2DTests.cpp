#include <doctest/doctest.h>

#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/MeshRenderer2DComponent.hpp"
#include "Core/Application.hpp"
#include "Graphics/Mesh2D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <type_traits>
#include <vector>

using namespace Funke;

namespace {
	std::vector<Mesh2DVertex> Triangle() {
		std::vector<Mesh2DVertex> vertices(3);
		vertices[0].Position = { -1.0f, -0.5f };
		vertices[1].Position = { 2.0f, 0.0f };
		vertices[2].Position = { 0.0f, 3.0f };
		vertices[2].Color = Color{ 1.0f, 0.0f, 0.0f, 0.5f };
		return vertices;
	}
}

TEST_CASE("Mesh2DLibrary stores geometry, bounds and rejects bad indices")
{
	const uint64_t id = Mesh2DLibrary::Create();
	REQUIRE(Mesh2DLibrary::IsLive(id));
	CHECK(Mesh2DLibrary::Create() != id);

	const uint32_t emptyRevision = Mesh2DLibrary::Get(id)->Revision;
	REQUIRE(Mesh2DLibrary::SetData(id, Triangle(), { 0, 1, 2, 2, 1 }));
	const Mesh2DData* mesh = Mesh2DLibrary::Get(id);
	REQUIRE(mesh);
	CHECK(mesh->Vertices.size() == 3);
	// The trailing partial triangle is dropped.
	CHECK(mesh->Indices.size() == 3);
	CHECK(mesh->Revision != emptyRevision);
	CHECK(mesh->BoundsMin.x == doctest::Approx(-1.0f));
	CHECK(mesh->BoundsMin.y == doctest::Approx(-0.5f));
	CHECK(mesh->BoundsMax.x == doctest::Approx(2.0f));
	CHECK(mesh->BoundsMax.y == doctest::Approx(3.0f));
	CHECK(mesh->Vertices[2].Color.a == doctest::Approx(0.5f));

	CHECK_FALSE(Mesh2DLibrary::SetData(id, Triangle(), { 0, 1, 3 }));
	CHECK(Mesh2DLibrary::Get(id)->Indices.size() == 3);

	CHECK(Mesh2DLibrary::Destroy(id));
	CHECK_FALSE(Mesh2DLibrary::IsLive(id));
	CHECK(Mesh2DLibrary::Get(id) == nullptr);
	CHECK_FALSE(Mesh2DLibrary::SetData(id, Triangle(), { 0, 1, 2 }));
	CHECK_FALSE(Mesh2DLibrary::Destroy(id));
}

TEST_CASE("MeshRenderer2D is plain data and round-trips everything but the runtime mesh")
{
	static_assert(std::is_trivially_copyable_v<MeshRenderer2DComponent> && std::is_trivially_destructible_v<MeshRenderer2DComponent>,
		"NativeMeshRenderer2D mirrors the whole struct; heap members would break the byte emplacer.");

	auto scene = Scene::CreateDetachedScene("MeshRenderer2D RoundTrip");
	Entity e = scene->CreateEntity("Shape");
	e.AddComponent<Transform2DComponent>();
	auto& renderer = e.AddComponent<MeshRenderer2DComponent>();
	renderer.Mesh = Mesh2DLibrary::Create();
	renderer.Texture = 1234567890123ull;
	renderer.Color = Color{ 0.5f, 0.25f, 1.0f, 0.75f };
	renderer.SortingLayer = 3;
	renderer.SortingOrder = -7;

	const Json::Value value = SceneSerializer::SerializeEntityFull(*scene, e.GetHandle());
	const EntityHandle clone = SceneSerializer::DeserializeEntityFromValue(*scene, value);
	REQUIRE(clone != entt::null);
	const auto& c = scene->GetComponent<MeshRenderer2DComponent>(clone);
	CHECK(c.Mesh == 0);
	CHECK(c.Texture == 1234567890123ull);
	CHECK(c.Color.g == doctest::Approx(0.25f));
	CHECK(c.Color.a == doctest::Approx(0.75f));
	CHECK(c.SortingLayer == 3);
	CHECK(c.SortingOrder == -7);
	Mesh2DLibrary::Destroy(renderer.Mesh);
}

TEST_CASE("Mesh2D script bindings write and read back positions, UVs and colors")
{
	Application app;
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	REQUIRE(bindings.Mesh2D_Create != nullptr);
	REQUIRE(bindings.Mesh2D_CreateCopy != nullptr);

	const uint64_t id = bindings.Mesh2D_Create();
	const float positions[] = { 0.0f, 0.0f, 4.0f, 0.0f, 4.0f, 2.0f, 0.0f, 2.0f };
	const float uvs[] = { 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f };
	const uint32_t indices[] = { 0, 1, 2, 0, 2, 3 };
	REQUIRE(bindings.Mesh2D_SetData(id, positions, uvs, nullptr, 4, indices, 6) == 1);
	CHECK(bindings.Mesh2D_SetData(id, positions, nullptr, nullptr, 4, indices, 5) == 1);
	REQUIRE(bindings.Mesh2D_SetData(id, positions, uvs, nullptr, 4, indices, 6) == 1);
	const uint32_t badIndices[] = { 0, 1, 4 };
	CHECK(bindings.Mesh2D_SetData(id, positions, nullptr, nullptr, 4, badIndices, 3) == 0);

	float info[6] = {};
	REQUIRE(bindings.Mesh2D_GetInfo(id, info, 6) == 1);
	CHECK(info[0] == doctest::Approx(4.0f));
	CHECK(info[1] == doctest::Approx(2.0f));
	CHECK(info[4] == doctest::Approx(4.0f));
	CHECK(info[5] == doctest::Approx(2.0f));

	const uint64_t copy = bindings.Mesh2D_CreateCopy(id);
	REQUIRE(copy != 0);
	CHECK(copy != id);
	float readUvs[8] = {};
	float readColors[16] = {};
	uint32_t readIndices[6] = {};
	REQUIRE(bindings.Mesh2D_GetData(copy, nullptr, readUvs, readColors, 4, readIndices, 6) == 1);
	CHECK(readUvs[1] == doctest::Approx(1.0f));
	CHECK(readUvs[4] == doctest::Approx(1.0f));
	// Null colors are white.
	CHECK(readColors[15] == doctest::Approx(1.0f));
	CHECK(readIndices[5] == 3);

	CHECK(bindings.Mesh2D_Destroy(id) == 1);
	CHECK(bindings.Mesh2D_GetInfo(id, nullptr, 0) == 0);
	CHECK(bindings.Mesh2D_CreateCopy(id) == 0);
	CHECK(bindings.Mesh2D_Destroy(copy) == 1);
}
