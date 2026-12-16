#include <doctest/doctest.h>

#include "Core/EngineModules.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Physics/ContactEventDiagnostics.hpp"
#include "Scene/Scene.hpp"

using namespace Funke;

TEST_CASE("Collision callbacks are reported as unreachable only when no collider reports contacts")
{
	auto scene = Scene::CreateDetachedScene("Contact Event Diagnostics");
	Entity player = scene->CreateEntity("Player");
	Entity wall = scene->CreateEntity("Wall");
	Entity empty = scene->CreateEntity("No Collider");
	auto& playerCollider = player.AddComponent<BoxCollider2DComponent>();
	auto& wallCollider = wall.AddComponent<CircleCollider2DComponent>();
	REQUIRE_FALSE(playerCollider.CanRegisterContacts());
	REQUIRE_FALSE(wallCollider.CanRegisterContacts());

	CHECK(ContactEventDiagnostics::CollisionCallbacksCannotFire(*scene, player.GetHandle()));
	// Without a collider the script may sit on a compound body or use another shape type: stay quiet.
	CHECK_FALSE(ContactEventDiagnostics::CollisionCallbacksCannotFire(*scene, empty.GetHandle()));

	// The other side's flag is enough for Box2D to report the contact.
	wallCollider.SetRegisterContacts(true);
	CHECK_FALSE(ContactEventDiagnostics::CollisionCallbacksCannotFire(*scene, player.GetHandle()));

	wallCollider.SetRegisterContacts(false);
	playerCollider.SetRegisterContacts(true);
	CHECK_FALSE(ContactEventDiagnostics::CollisionCallbacksCannotFire(*scene, player.GetHandle()));
}
#endif
