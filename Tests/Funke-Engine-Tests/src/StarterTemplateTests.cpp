#include <doctest/doctest.h>

#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"

using namespace Funke;

// The starter scene is hand-written JSON; this guards it against serializer key drift.
TEST_CASE("New-project starter scene has no entities") {
	auto scene = Scene::CreateDetachedScene("Starter");
	REQUIRE(SceneSerializer::DeserializeScene(*scene, ProjectTooling::BuildStarterScene("SampleScene")));

	CHECK(scene->GetEntityCount() == 0);
}

TEST_CASE("A newly created scene starts with a camera, and a light in 3D") {
	auto scene2D = Scene::CreateDetachedScene("Default2D");
	REQUIRE(SceneSerializer::DeserializeScene(*scene2D, ProjectTooling::BuildDefaultScene("NewScene", false)));
	CHECK(scene2D->GetEntityCount() == 1);
	CHECK(scene2D->GetRegistry().view<Camera2DComponent>().size() == 1);

	auto scene3D = Scene::CreateDetachedScene("Default3D");
	REQUIRE(SceneSerializer::DeserializeScene(*scene3D, ProjectTooling::BuildDefaultScene("NewScene", true)));
	CHECK(scene3D->GetEntityCount() == 2);
	CHECK(scene3D->GetRegistry().view<Camera3DComponent>().size() == 1);
	CHECK(scene3D->GetRegistry().view<DirectionalLightComponent>().size() == 1);
}
