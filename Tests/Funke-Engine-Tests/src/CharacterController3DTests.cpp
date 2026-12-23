#include <doctest/doctest.h>

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

using namespace Funke;

namespace {
	// Default project tick rate; every scenario runs on this physics step whatever the render rate.
	constexpr float k_Step = 1.0f / 50.0f;

	Entity Box(Scene& scene, const Vec3& position, const Vec3& size, const Vec3& rotation = Vec3(0.0f)) {
		Entity entity = scene.CreateEmptyEntity();
		auto& transform = entity.AddComponent<Transform3DComponent>();
		transform.Position = position;
		transform.Scale = size;
		transform.Rotation = rotation;
		entity.AddComponent<BoxCollider3DComponent>();
		return entity;
	}

	Entity Character(Scene& scene, const Vec3& feet) {
		Entity entity = scene.CreateEmptyEntity();
		entity.AddComponent<Transform3DComponent>().Position = feet;
		entity.AddComponent<CharacterController3DComponent>();
		return entity;
	}

	CharacterController3DComponent& Controller(Entity entity) { return entity.GetComponent<CharacterController3DComponent>(); }
	Vec3 Feet(Entity entity) { return entity.GetComponent<Transform3DComponent>().GetWorldPosition(); }

	// One fixed step the way PhysicsSystem3D::FixedUpdate runs it.
	void FixedStep(Scene& scene, PhysicsWorld3D& world) {
		Transform3DHierarchySystem::Propagate(scene);
		world.Simulate(scene, k_Step);
	}

	void Steps(Scene& scene, PhysicsWorld3D& world, int count, const std::function<void(int)>& beforeStep = {}) {
		for (int i = 0; i < count; ++i) {
			if (beforeStep) beforeStep(i);
			FixedStep(scene, world);
		}
	}

	// Drives `fixedSteps` physics steps from a render loop at `fps`, presenting the interpolated pose every frame.
	// perStep acts like a script's OnFixedUpdate, perFrame like its OnUpdate. Stops right after the last fixed step.
	void RenderLoop(Scene& scene, PhysicsWorld3D& world, double fps, int fixedSteps,
		const std::function<void(int)>& perStep, const std::function<void()>& perFrame) {
		double accumulator = 0.0;
		int done = 0;
		while (done < fixedSteps) {
			if (perFrame) perFrame();
			accumulator += 1.0 / fps;
			while (accumulator >= k_Step && done < fixedSteps) {
				if (perStep) perStep(done);
				FixedStep(scene, world);
				accumulator -= k_Step;
				++done;
			}
			world.Present(scene, static_cast<float>(std::min(accumulator / k_Step, 1.0)));
			Transform3DHierarchySystem::Propagate(scene);
		}
		world.Present(scene, 1.0f);
	}

	Scene& Course(std::shared_ptr<Scene>& holder) {
		holder = Scene::CreateDetachedScene("Character course");
		Scene& scene = *holder;
		Box(scene, { 0, -0.5f, 0 }, { 60, 1, 20 });
		// Stairs of 0.2 m rise and 0.4 m run starting at x = 4, landing at y = 1 from x = 6.
		for (int i = 0; i < 5; ++i) {
			const float top = 0.2f * static_cast<float>(i + 1);
			Box(scene, { 4.2f + 0.4f * static_cast<float>(i) + 4.0f, top * 0.5f, 0 }, { 8.0f, top, 4 });
		}
		return scene;
	}
}

TEST_CASE("Character controller 3D: falls, lands grounded and walks on flat ground") {
	auto scene = Scene::CreateDetachedScene("Character flat");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity player = Character(*scene, { 0, 1.0f, 0 });
	PhysicsWorld3D world;
	Steps(*scene, world, 60);
	CHECK(world.GetCharacterCount() == 1);
	CHECK(Controller(player).IsGrounded);
	CHECK(Feet(player).y == doctest::Approx(0.0f).epsilon(0.03));
	CHECK(Controller(player).GroundNormal.y == doctest::Approx(1.0f).epsilon(0.01));

	Controller(player).MoveVelocity = { 3.0f, 5.0f, 0.0f };
	Steps(*scene, world, 50);
	// The vertical part of the move is ignored.
	CHECK(Feet(player).x == doctest::Approx(3.0f).epsilon(0.03));
	CHECK(Feet(player).y == doctest::Approx(0.0f).epsilon(0.03));
	CHECK(Controller(player).Velocity.x == doctest::Approx(3.0f).epsilon(0.02));
	CHECK(Controller(player).IsGrounded);
}

TEST_CASE("Character controller 3D: jumping follows gravity and lands again") {
	auto scene = Scene::CreateDetachedScene("Character jump");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity player = Character(*scene, Vec3(0.0f));
	PhysicsWorld3D world;
	world.SetGravity({ 0, -10, 0 });
	Steps(*scene, world, 10);
	REQUIRE(Controller(player).IsGrounded);
	Controller(player).PendingJumpSpeed = 5.0f;
	float peak = 0.0f;
	int airborne = 0;
	Steps(*scene, world, 80, [&](int) {
		peak = std::max(peak, Feet(player).y);
		if (!Controller(player).IsGrounded) ++airborne;
	});
	// v^2 / 2g = 1.25 m; flight time 2 v / g = 1 s = 50 steps.
	CHECK(peak == doctest::Approx(1.25f).epsilon(0.06));
	CHECK(airborne == doctest::Approx(50).epsilon(0.08));
	CHECK(Controller(player).IsGrounded);
	CHECK(Feet(player).y == doctest::Approx(0.0f).epsilon(0.03));
	CHECK(Controller(player).PendingJumpSpeed == 0.0f);
}

TEST_CASE("Character controller 3D: climbs stairs below StepHeight and is stopped, not stuck, by a higher step") {
	std::shared_ptr<Scene> holder;
	Scene& scene = Course(holder);
	Entity player = Character(scene, { 0, 0, 0 });
	PhysicsWorld3D world;
	Steps(scene, world, 10);
	Controller(player).MoveVelocity = { 3.0f, 0, 0 };
	Steps(scene, world, 175);
	// Up the 0.2 m steps onto the 1 m landing and on to the right.
	CHECK(Feet(player).x > 9.0f);
	CHECK(Feet(player).y == doctest::Approx(1.0f).epsilon(0.03));
	CHECK(Controller(player).IsGrounded);

	auto wallScene = Scene::CreateDetachedScene("Character high step");
	Box(*wallScene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	// 0.5 m ledge: above the default 0.3 m StepHeight.
	Box(*wallScene, { 7, 0.25f, 0 }, { 6, 0.5f, 10 });
	Entity blocked = Character(*wallScene, { 0, 0, 0 });
	PhysicsWorld3D wallWorld;
	Steps(*wallScene, wallWorld, 10);
	Controller(blocked).MoveVelocity = { 3.0f, 0, 0 };
	Steps(*wallScene, wallWorld, 100);
	CHECK(Feet(blocked).x == doctest::Approx(4.0f - 0.4f).epsilon(0.02));
	CHECK(Feet(blocked).y == doctest::Approx(0.0f).epsilon(0.03));
	// Walking away from the edge works at once.
	Controller(blocked).MoveVelocity = { -3.0f, 0, 0 };
	Steps(*wallScene, wallWorld, 25);
	CHECK(Feet(blocked).x == doctest::Approx(3.6f - 1.5f).epsilon(0.03));
	// Along the ledge face (sliding, not catching).
	Controller(blocked).MoveVelocity = { 3.0f, 0, 3.0f };
	Steps(*wallScene, wallWorld, 50);
	CHECK(Feet(blocked).z > 2.5f);
	CHECK(Feet(blocked).x < 3.61f);
}

TEST_CASE("Character controller 3D: crosses tile seams and walks off ledges without catching") {
	auto scene = Scene::CreateDetachedScene("Character edges");
	// Twelve separate 1 m floor tiles, every other one 5 mm higher (a sloppy level seam), then a 0.5 m drop.
	for (int i = 0; i < 12; ++i) Box(*scene, { static_cast<float>(i), (i % 2) ? -0.495f : -0.5f, 0 }, { 1, 1, 4 });
	Box(*scene, { 20, -1.0f, 0 }, { 16, 1, 4 });
	Entity player = Character(*scene, { 0, 0, 0 });
	PhysicsWorld3D world;
	Steps(*scene, world, 10);
	Controller(player).MoveVelocity = { 3.0f, 0, 0 };
	float slowest = 100.0f;
	Steps(*scene, world, 100, [&](int i) {
		if (i > 2 && Feet(player).x < 10.5f) slowest = std::min(slowest, Controller(player).Velocity.x);
	});
	CHECK(slowest > 2.7f);
	// Off the last tile at x = 11.5, down 0.5 m and on at full speed.
	CHECK(Feet(player).x == doctest::Approx(6.0f).epsilon(0.03));
	Steps(*scene, world, 150);
	CHECK(Feet(player).x == doctest::Approx(6.0f + 9.0f).epsilon(0.02));
	CHECK(Feet(player).y == doctest::Approx(-0.5f).epsilon(0.05));
	CHECK(Controller(player).IsGrounded);
}

TEST_CASE("Character controller 3D: walks up a gentle slope, not up a slope steeper than MaxSlope") {
	auto scene = Scene::CreateDetachedScene("Character slopes");
	Box(*scene, { 0, -0.5f, 0 }, { 80, 1, 80 });
	// 20 degree ramp rising toward +x and a 60 degree one rising toward -x.
	Box(*scene, { 8, 0, 0 }, { 10, 0.5f, 6 }, { 0, 0, 20 });
	Box(*scene, { -8, 0, 0 }, { 10, 0.5f, 6 }, { 0, 0, -60 });
	Entity walker = Character(*scene, { 5, 0, 0 });
	Entity climber = Character(*scene, { -5, 0, 0 });
	PhysicsWorld3D world;
	Steps(*scene, world, 10);
	Controller(walker).MoveVelocity = { 2.0f, 0, 0 };
	Controller(climber).MoveVelocity = { -2.0f, 0, 0 };
	float climberPeak = 0.0f;
	Steps(*scene, world, 150, [&](int) { climberPeak = std::max(climberPeak, Feet(climber).y); });
	CHECK(Feet(walker).y > 1.0f);
	CHECK(Controller(walker).IsGrounded);
	CHECK(Controller(walker).GroundNormal.y == doctest::Approx(std::cos(glm::radians(20.0f))).epsilon(0.02));
	CHECK(climberPeak < 0.35f);
	// Stopped at the foot of the steep ramp (its top surface meets the floor at x = -7.71).
	CHECK(Feet(climber).x > -7.75f);
	CHECK(Feet(climber).x < -7.0f);
}

TEST_CASE("Character controller 3D: low ceilings block entry and end a jump instead of pinning it") {
	auto scene = Scene::CreateDetachedScene("Character ceilings");
	Box(*scene, { 0, -0.5f, 0 }, { 60, 1, 60 });
	// Tunnel too low for the 1.8 m capsule (1.6 m clearance) and a roomy one (2.1 m).
	Box(*scene, { 5, 1.6f + 0.25f, 0 }, { 4, 0.5f, 6 });
	Box(*scene, { -5, 2.1f + 0.25f, 0 }, { 4, 0.5f, 6 });
	Entity low = Character(*scene, { 0, 0, 0 });
	Entity high = Character(*scene, { -1, 0, 0 });
	PhysicsWorld3D world;
	world.SetGravity({ 0, -10, 0 });
	Steps(*scene, world, 10);
	Controller(low).MoveVelocity = { 2, 0, 0 };
	Controller(high).MoveVelocity = { -2, 0, 0 };
	Steps(*scene, world, 100);
	// The rounded top cap meets the ceiling's lower edge (0.2 m above the cap centre) at x = 3 - sqrt(0.4^2 - 0.2^2).
	CHECK(Feet(low).x == doctest::Approx(3.0f - 0.3464f - 0.02f).epsilon(0.01));
	CHECK(Feet(high).x == doctest::Approx(-5.0f).epsilon(0.02));
	CHECK(Controller(high).IsGrounded);

	// Jumping at 8 m/s under the 2.1 m ceiling: the head stops at once and the character lands within the
	// time a 0.3 m hop takes, instead of staying pinned for v / g = 0.8 s.
	Controller(high).MoveVelocity = Vec3(0.0f);
	Steps(*scene, world, 5);
	REQUIRE(Controller(high).IsGrounded);
	Controller(high).PendingJumpSpeed = 8.0f;
	float peak = 0.0f;
	int landedAfter = -1;
	Steps(*scene, world, 60, [&](int i) {
		peak = std::max(peak, Feet(high).y);
		if (landedAfter < 0 && i > 2 && Controller(high).IsGrounded) landedAfter = i;
	});
	CHECK(peak < 2.1f - 1.8f + 0.03f);
	REQUIRE(landedAfter > 0);
	CHECK(landedAfter < 20);
}

TEST_CASE("Character controller 3D: rides a kinematic moving platform") {
	auto scene = Scene::CreateDetachedScene("Character platform");
	Box(*scene, { 0, -5, 0 }, { 80, 1, 80 });
	Entity platform = Box(*scene, { 0, -0.25f, 0 }, { 4, 0.5f, 4 });
	platform.AddComponent<Rigidbody3DComponent>().Type = BodyType::Kinematic;
	Entity rider = Character(*scene, { 0, 0.05f, 0 });
	PhysicsWorld3D world;
	Steps(*scene, world, 10);
	REQUIRE(Controller(rider).IsGrounded);
	const Vec3 start = Feet(rider);
	// 1.5 m/s along +x and 0.5 m/s up, as a script moving the platform's Transform3D each fixed step would.
	Steps(*scene, world, 50, [&](int) {
		platform.GetComponent<Transform3DComponent>().Position += Vec3(1.5f, 0.5f, 0.0f) * k_Step;
	});
	const Vec3 moved = Feet(rider) - start;
	CHECK(moved.x == doctest::Approx(1.5f).epsilon(0.06));
	CHECK(moved.y == doctest::Approx(0.5f).epsilon(0.08));
	CHECK(Controller(rider).IsGrounded);
	// Stopping the platform leaves the rider standing on it.
	Steps(*scene, world, 20);
	CHECK(Controller(rider).IsGrounded);
	CHECK(Feet(rider).y == doctest::Approx(platform.GetComponent<Transform3DComponent>().Position.y + 0.25f).epsilon(0.03));
}

TEST_CASE("Character controller 3D: spawning inside geometry pushes it out") {
	auto scene = Scene::CreateDetachedScene("Character overlap");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Box(*scene, { 3, 1, 0 }, { 1, 2, 4 });
	// Feet 0.3 m inside the floor, and a second one half inside the wall (wall face at x = 2.5).
	Entity sunk = Character(*scene, { 0, -0.3f, 0 });
	Entity walled = Character(*scene, { 2.6f, 0, 0 });
	PhysicsWorld3D world;
	Steps(*scene, world, 30);
	CHECK(Feet(sunk).y == doctest::Approx(0.0f).epsilon(0.03));
	CHECK(Controller(sunk).IsGrounded);
	CHECK(glm::length(Controller(sunk).Velocity) < 0.5f);
	const float pushed = Feet(walled).x;
	CHECK((pushed < 2.5f - 0.39f || pushed > 3.5f + 0.39f));
	CHECK(Feet(walled).y < 0.5f);
}

TEST_CASE("Character controller 3D: the same physics rate gives the same path at any render frame rate") {
	Vec3 reference(0.0f);
	bool groundedReference = false;
	for (double fps : { 24.0, 50.0, 60.0, 144.0, 240.0 }) {
		CAPTURE(fps);
		std::shared_ptr<Scene> holder;
		Scene& scene = Course(holder);
		Entity player = Character(scene, { 0, 0.5f, 0 });
		PhysicsWorld3D world;
		// Fixed-step input: walk, jump once at step 20, turn at step 120. The render-frame callback re-applies the
		// current walk velocity as an OnUpdate script would; Move persists, so that must not change the path.
		bool jumped = false;
		Vec3 walk(4.0f, 0.0f, 0.5f);
		RenderLoop(scene, world, fps, 200, [&](int step) {
			auto& controller = Controller(player);
			if (step == 120) walk = Vec3(1.0f, 0.0f, -1.0f);
			controller.MoveVelocity = walk;
			if (step == 20) {
				REQUIRE(controller.IsGrounded);
				controller.PendingJumpSpeed = 4.0f;
				jumped = true;
			}
		}, [&] { Controller(player).MoveVelocity = walk; });
		CHECK(jumped);
		const Vec3 end = Feet(player);
		if (fps == 24.0) {
			reference = end;
			groundedReference = Controller(player).IsGrounded;
			CHECK(end.x > 9.0f);
			CHECK(end.y == doctest::Approx(1.0f).epsilon(0.03));
			continue;
		}
		CHECK(end.x == doctest::Approx(reference.x).epsilon(1e-4));
		CHECK(end.y == doctest::Approx(reference.y).epsilon(1e-4));
		CHECK(end.z == doctest::Approx(reference.z).epsilon(1e-4));
		CHECK(Controller(player).IsGrounded == groundedReference);
	}
}

TEST_CASE("Character controller 3D: small transform edits teleport at any distance and walking never reads as one") {
	for (float offset : { 0.0f, 1000.0f, 10000.0f }) {
		for (float delta : { 0.01f, 0.5f }) {
			CAPTURE(offset);
			CAPTURE(delta);
			auto scene = Scene::CreateDetachedScene("Character far away");
			Box(*scene, { offset, -0.5f, 0 }, { 40, 1, 40 });
			Entity player = Character(*scene, { offset, 0.05f, 0 });
			PhysicsWorld3D world;
			Steps(*scene, world, 40);
			REQUIRE(Controller(player).IsGrounded);

			// Walking with interpolation at a render rate above the tick rate.
			Controller(player).MoveVelocity = { 2.0f, 0.0f, 1.0f };
			size_t outsideEdits = 0;
			size_t presentSkips = 0;
			double accumulator = 0.0;
			for (int done = 0; done < 100;) {
				accumulator += 1.0 / 144.0;
				while (accumulator >= k_Step && done < 100) {
					FixedStep(*scene, world);
					outsideEdits += world.GetLastSyncStats().ExternalPoseChanges;
					accumulator -= k_Step;
					++done;
				}
				world.Present(*scene, static_cast<float>(accumulator / k_Step));
				Transform3DHierarchySystem::Propagate(*scene);
			}
			presentSkips = world.GetLastSyncStats().PresentSkips;
			CHECK(outsideEdits == 0);
			CHECK(presentSkips == 0);

			Controller(player).MoveVelocity = Vec3(0.0f);
			world.Present(*scene, 1.0f);
			Steps(*scene, world, 5);
			auto& transform = player.GetComponent<Transform3DComponent>();
			const float target = transform.Position.x + delta;
			transform.Position.x = target;
			const float expected = transform.Position.x;
			FixedStep(*scene, world);
			CHECK(world.GetLastSyncStats().ExternalPoseChanges == 1);
			CHECK(std::abs(Feet(player).x - expected) < 1e-3f);
		}
	}
}

TEST_CASE("Character controller 3D: lifecycle, teleports, own child colliders and layers") {
	auto scene = Scene::CreateDetachedScene("Character lifecycle");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity player = Character(*scene, Vec3(0.0f));
	// A solid child collider (a carried crate) must not block its own controller.
	Entity crate = Box(*scene, { 0.6f, 1.0f, 0 }, Vec3(0.5f));
	crate.SetParent(player);
	PhysicsWorld3D world;
	Steps(*scene, world, 10);
	Controller(player).MoveVelocity = { 2, 0, 0 };
	Steps(*scene, world, 25);
	CHECK(Feet(player).x == doctest::Approx(1.0f).epsilon(0.05));

	// Setting the Transform3D teleports it.
	player.GetComponent<Transform3DComponent>().Position = { -10, 3, 5 };
	Controller(player).MoveVelocity = Vec3(0.0f);
	FixedStep(*scene, world);
	CHECK(Feet(player).x == doctest::Approx(-10.0f));
	CHECK(Feet(player).z == doctest::Approx(5.0f));
	CHECK(Feet(player).y < 3.0f);
	CHECK(Feet(player).y > 2.9f);

	// Ignores colliders on a layer the character's layer does not collide with: here the matrix is the
	// default (all), so only trigger exclusion is observable: a trigger box does not stop it.
	Entity zone = Box(*scene, { -8, 1, 5 }, { 1, 2, 4 });
	zone.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
	Steps(*scene, world, 60);
	Controller(player).MoveVelocity = { 4, 0, 0 };
	Steps(*scene, world, 50);
	CHECK(Feet(player).x > -7.0f);

	player.SetEnabled(false);
	FixedStep(*scene, world);
	CHECK(world.GetCharacterCount() == 0);
	player.SetEnabled(true);
	FixedStep(*scene, world);
	CHECK(world.GetCharacterCount() == 1);
	scene->DestroyEntity(player);
	FixedStep(*scene, world);
	CHECK(world.GetCharacterCount() == 0);
}

TEST_CASE("Character controller 3D: collides only with layers in its collision-matrix row") {
	const bool temporaryProject = !ProjectManager::HasProject();
	if (temporaryProject) ProjectManager::SetCurrentProject(std::make_unique<FunkeProject>());
	auto& settings = ProjectManager::GetCurrentProject()->PhysicsLayers;
	struct Restore {
		PhysicsLayerSettings Saved;
		bool Temporary;
		~Restore() { if (Temporary) ProjectManager::SetCurrentProject(nullptr); else ProjectManager::GetCurrentProject()->PhysicsLayers = Saved; }
	} restore{ settings, temporaryProject };
	settings.SetCollision(1, 2, false);

	auto scene = Scene::CreateDetachedScene("Character layers");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity ghostWall = Box(*scene, { 3, 1, 0 }, { 0.5f, 2, 6 });
	ghostWall.SetLayer(4);
	Entity solidWall = Box(*scene, { 3, 1, 8 }, { 0.5f, 2, 6 });
	Entity ghost = Character(*scene, Vec3(0.0f));
	ghost.SetLayer(2);
	Entity walker = Character(*scene, { 0, 0, 8 });
	PhysicsWorld3D world;
	Steps(*scene, world, 10);
	Controller(ghost).MoveVelocity = { 3, 0, 0 };
	Controller(walker).MoveVelocity = { 3, 0, 0 };
	Steps(*scene, world, 100);
	// Layer index 1 (mask 2) does not collide with index 2 (mask 4): it walks through that wall (6 m in 2 s).
	CHECK(Feet(ghost).x == doctest::Approx(6.0f).epsilon(0.02));
	CHECK(Feet(walker).x < 2.75f - 0.39f);
	(void)solidWall;
}

namespace {
	struct PairEvents {
		int Enter = 0, Stay = 0, Exit = 0;
	};

	// Trigger and collision events between two entities since the last call.
	std::pair<PairEvents, PairEvents> TakeEvents(PhysicsWorld3D& world, Entity a, Entity b) {
		std::pair<PairEvents, PairEvents> result;
		world.DispatchContacts([&](const Collision3D& hit, CollisionPhase3D phase) {
			const EntityHandle first = a.GetHandle(), second = b.GetHandle();
			if (!((hit.EntityA == first && hit.EntityB == second) || (hit.EntityA == second && hit.EntityB == first))) return;
			PairEvents& events = hit.IsTrigger ? result.first : result.second;
			++(phase == CollisionPhase3D::Enter ? events.Enter : phase == CollisionPhase3D::Stay ? events.Stay : events.Exit);
		});
		return result;
	}
}

TEST_CASE("Character controller 3D: a trigger reports the velocity the character walks in with") {
	auto scene = Scene::CreateDetachedScene("Character trigger speed");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity player = Character(*scene, Vec3(0.0f));
	Controller(player).HasBody = true;
	Entity zone = Box(*scene, { 2.0f, 1.0f, 0 }, Vec3(1.0f));
	zone.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
	PhysicsWorld3D world;
	Steps(*scene, world, 60, [&](int) { Controller(player).MoveVelocity = { 3.0f, 0.0f, 0.0f }; });
	int enters = 0;
	world.DispatchContacts([&](const Collision3D& hit, CollisionPhase3D phase) {
		if (phase != CollisionPhase3D::Enter || !hit.IsTrigger) return;
		++enters;
		CHECK(hit.RelativeVelocity.x == doctest::Approx(hit.EntityB == player.GetHandle() ? 3.0f : -3.0f).epsilon(0.02));
	});
	CHECK(enters == 1);
}

TEST_CASE("Character controller 3D: a body makes it visible to queries, triggers and other controllers") {
	auto scene = Scene::CreateDetachedScene("Character body");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity player = Character(*scene, Vec3(0.0f));
	Entity head = Box(*scene, { 0, 1.6f, 0 }, Vec3(0.4f));
	head.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
	head.SetParent(player);
	Entity zone = Box(*scene, { 3, 1, 0 }, { 1, 2, 2 });
	zone.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
	PhysicsWorld3D world;
	Steps(*scene, world, 10);

	RaycastHit3D hit;
	CHECK_FALSE(world.Raycast({ 0, 1, 5 }, { 0, 0, -1 }, 10.0f, hit));

	Controller(player).HasBody = true;
	Steps(*scene, world, 2);
	REQUIRE(world.Raycast({ 0, 1, 5 }, { 0, 0, -1 }, 10.0f, hit));
	CHECK(hit.Entity == player.GetHandle());
	CHECK(hit.Distance == doctest::Approx(4.6f).epsilon(0.01));
	PhysicsQueryFilter3D ignore;
	ignore.IgnoreEntity = player.GetHandle();
	CHECK_FALSE(world.Raycast({ 0, 1, 5 }, { 0, 0, -1 }, 10.0f, hit, ignore));
	const size_t bodies = world.GetBodyCount();
	CHECK(bodies == 3);

	// Its own hit zone never reports it; a trigger in the way reports entering and leaving.
	CHECK(TakeEvents(world, player, head).first.Enter == 0);
	Controller(player).MoveVelocity = { 4, 0, 0 };
	Steps(*scene, world, 40);
	auto [trigger, collision] = TakeEvents(world, player, zone);
	CHECK(trigger.Enter == 1);
	CHECK(trigger.Stay > 5);
	CHECK(trigger.Exit == 0);
	CHECK(collision.Enter == 0);
	Steps(*scene, world, 30);
	CHECK(TakeEvents(world, player, zone).first.Exit == 1);

	// Two bodies block each other, without one there is nothing to walk into.
	Controller(player).MoveVelocity = Vec3(0.0f);
	player.GetComponent<Transform3DComponent>().Position = { -10, 0, 0 };
	Entity other = Character(*scene, { -7, 0, 0 });
	Controller(other).HasBody = true;
	Steps(*scene, world, 5);
	Controller(player).MoveVelocity = { 3, 0, 0 };
	Steps(*scene, world, 100);
	CHECK(Feet(player).x < -7.0f - 0.79f);
	CHECK(Feet(player).x > -7.0f - 0.9f);
	CHECK(Feet(other).x == doctest::Approx(-7.0f));
	Controller(other).HasBody = false;
	Steps(*scene, world, 50);
	CHECK(Feet(player).x > -6.0f);

	// Disabling it inside a trigger ends the overlap and removes the body.
	Controller(player).MoveVelocity = Vec3(0.0f);
	player.GetComponent<Transform3DComponent>().Position = { 3, 0, 0 };
	Steps(*scene, world, 3);
	CHECK(TakeEvents(world, player, zone).first.Enter == 1);
	player.SetEnabled(false);
	FixedStep(*scene, world);
	CHECK_FALSE(world.Raycast({ 3, 1, 5 }, { 0, 0, -1 }, 10.0f, hit));
}

TEST_CASE("Character controller 3D: push strength decides whether dynamic bodies move, and bodies land on it") {
	auto scene = Scene::CreateDetachedScene("Character pushing");
	Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	const auto crate = [&](const Vec3& position) {
		Entity entity = Box(*scene, position, Vec3(1.0f));
		entity.AddComponent<Rigidbody3DComponent>().Mass = 10.0f;
		return entity;
	};
	Entity weak = Character(*scene, { 0, 0, -5 }), strong = Character(*scene, { 0, 0, 5 }), still = Character(*scene, { -8, 0, 0 });
	Entity blocked = crate({ 2, 0.5f, -5 }), pushed = crate({ 2, 0.5f, 5 }), falling = crate({ -8, 4, 0 });
	Controller(weak).HasBody = Controller(strong).HasBody = Controller(still).HasBody = true;
	Controller(strong).PushStrength = 200.0f;
	PhysicsWorld3D world;
	Steps(*scene, world, 25);
	Controller(weak).MoveVelocity = Controller(strong).MoveVelocity = { 2, 0, 0 };
	Steps(*scene, world, 100);
	CHECK(Feet(blocked).x == doctest::Approx(2.0f).epsilon(0.01));
	CHECK(Feet(weak).x < 1.11f);
	CHECK(Feet(pushed).x > 3.0f);
	CHECK(Feet(strong).x > 2.0f);
	// A crate dropped on a controller hits it instead of the floor below.
	CHECK(TakeEvents(world, still, falling).second.Enter >= 1);
	CHECK(Feet(still).x == doctest::Approx(-8.0f).epsilon(0.01));
}

TEST_CASE("Rigidbody 3D: trigger colliders beside solid ones report separately and follow the body") {
	auto scene = Scene::CreateDetachedScene("Mixed colliders");
	Entity floor = Box(*scene, { 0, -0.5f, 0 }, { 40, 1, 40 });
	Entity body = Box(*scene, { 0, 3, 0 }, Vec3(1.0f));
	body.AddComponent<Rigidbody3DComponent>();
	// A wide sensor around the solid box.
	auto& sense = body.AddComponent<SphereCollider3DComponent>();
	sense.Radius = 2.0f;
	sense.IsTrigger = true;
	Entity marker = Box(*scene, { 1.5f, 0.5f, 0 }, Vec3(0.5f));
	PhysicsWorld3D world;
	Steps(*scene, world, 100);
	auto floorEvents = std::pair<PairEvents, PairEvents>{};
	int markerTriggers = 0, markerCollisions = 0;
	world.DispatchContacts([&](const Collision3D& hit, CollisionPhase3D phase) {
		if (phase != CollisionPhase3D::Enter) return;
		const auto touches = [&](Entity e) { return hit.EntityA == e.GetHandle() || hit.EntityB == e.GetHandle(); };
		CHECK(hit.EntityA != hit.EntityB);
		if (touches(floor)) ++(hit.IsTrigger ? floorEvents.first : floorEvents.second).Enter;
		if (touches(marker)) ++(hit.IsTrigger ? markerTriggers : markerCollisions);
	});
	CHECK(floorEvents.first.Enter == 1);
	CHECK(floorEvents.second.Enter == 1);
	CHECK(markerTriggers == 1);
	CHECK(markerCollisions == 0);
	// The sensor did not hold the body up.
	CHECK(Feet(body).y == doctest::Approx(0.5f).epsilon(0.05));

	// The sensor sits on the moved body: a ray above the box sees it only with triggers included.
	RaycastHit3D hit;
	CHECK_FALSE(world.Raycast({ 0, 1.8f, 10 }, { 0, 0, -1 }, 20.0f, hit, ~uint64_t(0), false));
	REQUIRE(world.Raycast({ 0, 1.8f, 10 }, { 0, 0, -1 }, 20.0f, hit, ~uint64_t(0), true));
	CHECK(hit.Entity == body.GetHandle());

	body.GetComponent<Transform3DComponent>().Position = { -10, 0.5f, 0 };
	Steps(*scene, world, 5);
	int exits = 0;
	world.DispatchContacts([&](const Collision3D& event, CollisionPhase3D phase) {
		if (phase == CollisionPhase3D::Exit && event.IsTrigger && (event.EntityA == marker.GetHandle() || event.EntityB == marker.GetHandle())) ++exits;
	});
	CHECK(exits == 1);
	CHECK_FALSE(world.Raycast({ 0, 1.8f, 10 }, { 0, 0, -1 }, 20.0f, hit, ~uint64_t(0), true));
	CHECK(world.Raycast({ -10, 1.8f, 10 }, { 0, 0, -1 }, 20.0f, hit, ~uint64_t(0), true));
}

TEST_CASE("Character controller 3D: registers with serialization and copies settings to clones") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("CharacterController3D");
	REQUIRE(info);
	CHECK(info->displayName == "Character Controller 3D");

	auto scene = Scene::CreateDetachedScene("Character serialize");
	Entity entity = Character(*scene, Vec3(0.0f));
	auto& c = Controller(entity);
	c.Radius = 0.3f;
	c.Height = 1.5f;
	c.Center = { 0, 0.75f, 0.1f };
	c.MaxSlope = 30.0f;
	c.StepHeight = 0.45f;
	c.SkinWidth = 0.05f;
	c.GravityScale = 2.0f;
	c.Interpolate = false;
	c.HasBody = true;
	c.PushStrength = 120.0f;
	c.MoveVelocity = { 1, 0, 0 };
	c.IsGrounded = true;
	const Json::Value json = info->serialize(entity);
	CHECK(json.FindMember("moveVelocity") == nullptr);
	CHECK(json.FindMember("isGrounded") == nullptr);
	c = CharacterController3DComponent{};
	info->deserialize(entity, json);
	const auto& restored = Controller(entity);
	CHECK(restored.Radius == doctest::Approx(0.3f));
	CHECK(restored.Height == doctest::Approx(1.5f));
	CHECK(restored.Center.z == doctest::Approx(0.1f));
	CHECK(restored.MaxSlope == doctest::Approx(30.0f));
	CHECK(restored.StepHeight == doctest::Approx(0.45f));
	CHECK(restored.SkinWidth == doctest::Approx(0.05f));
	CHECK(restored.GravityScale == doctest::Approx(2.0f));
	CHECK_FALSE(restored.Interpolate);
	CHECK(restored.HasBody);
	CHECK(restored.PushStrength == doctest::Approx(120.0f));
	CHECK_FALSE(restored.IsGrounded);

	// Missing keys fall back to type defaults (Reset Component).
	info->deserialize(entity, Json::Value::MakeObject());
	CHECK(Controller(entity).Radius == doctest::Approx(CharacterController3DComponent{}.Radius));

	Entity clone = scene->CreateEmptyEntity();
	clone.AddComponent<Transform3DComponent>();
	Controller(entity).StepHeight = 0.7f;
	REQUIRE(info->copyTo);
	info->copyTo(entity, clone);
	CHECK(Controller(clone).StepHeight == doctest::Approx(0.7f));

	// Conflicts with bodies and colliders on the same entity.
	const ComponentInfo* rigidbody = registry.FindBySerializedName("Rigidbody3D");
	REQUIRE(rigidbody);
	CHECK(std::find(info->conflictsWith.begin(), info->conflictsWith.end(), rigidbody->typeId) != info->conflictsWith.end());
}
