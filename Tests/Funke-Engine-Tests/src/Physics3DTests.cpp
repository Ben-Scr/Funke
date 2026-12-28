#include "Project/ProjectManager.hpp"
#include <doctest/doctest.h>

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <vector>
#include <filesystem>
#include "Serialization/File.hpp"
#include <cmath>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <sstream>

using namespace Funke;

TEST_CASE("Backlog signed mesh scaling preserves asymmetric surfaces directly and under a parent") {
	PrimitiveMeshData data;
	auto fixture = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
		/ "Fixtures/PhysicsReflection/asymmetric.obj";
	if (fixture.is_relative() && !std::filesystem::exists(fixture)) fixture = std::filesystem::path("Tests") / fixture;
	REQUIRE(MeshLibrary::LoadFromFile(fixture.string(), data));
	const uint64_t mesh = MeshLibrary::CreateRuntime();
	struct Cleanup { uint64_t Mesh; ~Cleanup() { MeshLibrary::DestroyRuntime(Mesh); } } cleanup{mesh};
	REQUIRE(MeshLibrary::SetRuntimeData(mesh, std::move(data)));
	for (int axis = 0; axis < 3; ++axis) for (bool parentScale : {false, true}) for (bool dynamic : {false, true}) {
		CAPTURE(axis);
		CAPTURE(parentScale);
		CAPTURE(dynamic);
		auto scene = Scene::CreateDetachedScene("Mesh reflection");
		auto parent = scene->CreateEmptyEntity();
		parent.AddComponent<Transform3DComponent>();
		auto entity = scene->CreateEmptyEntity();
		entity.AddComponent<Transform3DComponent>();
		entity.SetParent(parent);
		Vec3 scale(1.0f);
		scale[axis] = -1.0f;
		(parentScale ? parent : entity).GetComponent<Transform3DComponent>().Scale = scale;
		entity.AddComponent<MeshRendererComponent>().CustomMesh = mesh;
		entity.AddComponent<MeshCollider3DComponent>();
		if (dynamic) entity.AddComponent<Rigidbody3DComponent>();
		PhysicsWorld3D world;
		world.SetGravity(Vec3(0));
		Transform3DHierarchySystem::Propagate(*scene);
		world.SyncFromScene(*scene, 1.0f / 60.0f);
		Vec3 origin = Vec3(0.5f, 0.75f, 1.0f) * scale;
		origin[axis] = -10.0f;
		Vec3 direction(0);
		direction[axis] = 1.0f;
		RaycastHit3D hit;
		REQUIRE(world.Raycast(origin, direction, 20, hit));
		CHECK(hit.Entity == entity.GetHandle());
		const float expected[] = {-1.0f, -1.5f, -2.0f};
		CHECK(hit.Point[axis] == doctest::Approx(expected[axis]).epsilon(0.02));
		CHECK(glm::dot(hit.Normal, direction) < 0);
	}
}

namespace {
	constexpr float k_Dt = 1.0f / 60.0f;

	Entity CreateBox(Scene& scene, const Vec3& position, const Vec3& scale = Vec3(1.0f)) {
		Entity entity = scene.CreateEmptyEntity();
		auto& transform = entity.AddComponent<Transform3DComponent>();
		transform.Position = position;
		transform.Scale = scale;
		entity.AddComponent<BoxCollider3DComponent>();
		return entity;
	}

	struct ContactLog {
		std::vector<std::pair<Collision3D, CollisionPhase3D>> Events;

		bool Has(CollisionPhase3D phase, EntityHandle a, EntityHandle b, bool trigger) const {
			for (const auto& [collision, p] : Events) {
				const bool pairMatches = (collision.EntityA == a && collision.EntityB == b) || (collision.EntityA == b && collision.EntityB == a);
				if (p == phase && pairMatches && collision.IsTrigger == trigger) return true;
			}
			return false;
		}
	};

	void Run(Scene& scene, PhysicsWorld3D& world, int steps, ContactLog* log = nullptr) {
		for (int i = 0; i < steps; ++i) {
			Transform3DHierarchySystem::Propagate(scene);
			world.Simulate(scene, k_Dt);
			world.DispatchContacts([log](const Collision3D& collision, CollisionPhase3D phase) {
				if (log) log->Events.emplace_back(collision, phase);
			});
		}
	}
}

TEST_CASE("Physics3D: a contact reports the relative velocity from before the impact") {
	bool continuous = false;
	float speed = 5.0f;
	SUBCASE("discrete") {}
	SUBCASE("continuous, crossing the target within one step") { continuous = true; speed = 200.0f; }
	auto scene = Scene::CreateDetachedScene("Impact speed");
	Entity target = CreateBox(*scene, Vec3(0.0f), { 0.2f, 4.0f, 4.0f });
	Entity bullet = CreateBox(*scene, { -3.0f, 0.0f, 0.0f });
	auto& body = bullet.AddComponent<Rigidbody3DComponent>();
	body.GravityScale = 0.0f;
	body.LinearDrag = 0.0f;
	body.ContinuousCollision = continuous;
	PhysicsWorld3D world;
	Run(*scene, world, 1);
	world.SetLinearVelocity(bullet.GetHandle(), { speed, 0.0f, 0.0f });
	ContactLog log;
	Run(*scene, world, 60, &log);
	REQUIRE(log.Has(CollisionPhase3D::Enter, bullet.GetHandle(), target.GetHandle(), false));
	for (const auto& [collision, phase] : log.Events) {
		const float bMinusA = collision.EntityA == bullet.GetHandle() ? -speed : speed;
		CHECK(collision.RelativeVelocity.x == doctest::Approx(bMinusA).epsilon(0.02)); // Stay and Exit repeat it.
	}
}

TEST_CASE("Physics3D: settled sleeping roots skip pose work and still observe teleports") {
	auto scene = Scene::CreateDetachedScene("Sleeping Pose Cache");
	Entity box = CreateBox(*scene, { 2.0f, 3.0f, 0.0f });
	box.AddComponent<Rigidbody3DComponent>();
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f));
	Run(*scene, world, 1);
	world.Sleep(box.GetHandle());
	Run(*scene, world, 1);
	Run(*scene, world, 1);
	CHECK(world.IsSleeping(box.GetHandle()));
	CHECK(world.GetLastSyncStats().SleepingPoseReadsSkipped == 1);
	CHECK(world.GetLastSyncStats().PoseWrites == 0);
	world.Present(*scene, 0.5f);
	CHECK(world.GetLastSyncStats().PoseWrites == 0);
	CHECK(box.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(2.0f));

	box.GetComponent<Transform3DComponent>().Position.x = 12.0f;
	Run(*scene, world, 1);
	CHECK(box.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx(12.0f));
	CHECK(world.GetLastSyncStats().PoseWrites == 1);
}

TEST_CASE("Large-coordinate physics records float resolution contact stability and slow motion") {
	std::ostringstream csv;
	csv << "offset,float_step,authored_millimeter_step,settled_y_min,settled_y_max,slow_motion_x,contact_events\n" << std::setprecision(10);
	for (float offset : { 0.0f, 1000.0f, 10000.0f, 100000.0f, 1000000.0f, 10000000.0f }) {
		CAPTURE(offset);
		auto scene = Scene::CreateDetachedScene("Coordinate precision");
		CreateBox(*scene, { offset, -0.5f, 0 }, { 10, 1, 10 });
		auto box = CreateBox(*scene, { offset, 3, 0 });
		box.AddComponent<Rigidbody3DComponent>();
		PhysicsWorld3D world;
		ContactLog contacts;
		Run(*scene, world, 180, &contacts);
		float minimum = std::numeric_limits<float>::max(), maximum = std::numeric_limits<float>::lowest();
		for (int frame = 0; frame < 120; ++frame) {
			Run(*scene, world, 1, &contacts);
			const float y = box.GetComponent<Transform3DComponent>().Position.y;
			CHECK(std::isfinite(y));
			minimum = std::min(minimum, y);
			maximum = std::max(maximum, y);
		}
		const float before = box.GetComponent<Transform3DComponent>().Position.x;
		world.SetLinearVelocity(box.GetHandle(), { 0.1f, 0, 0 });
		Run(*scene, world, 60, &contacts);
		const float moved = box.GetComponent<Transform3DComponent>().Position.x - before;
		csv << offset << ',' << std::nextafter(offset, std::numeric_limits<float>::infinity()) - offset << ','
			<< (offset + 0.001f) - offset << ',' << minimum << ',' << maximum << ',' << moved << ',' << contacts.Events.size() << '\n';
		if (offset == 0) {
			CHECK(minimum > 0.45f);
			CHECK(maximum < 0.55f);
			CHECK_FALSE(contacts.Events.empty());
		}
	}
	if (const char* report = std::getenv("FUNKE_TEST_PRECISION_REPORT")) CHECK(File::WriteAllText(report, csv.str()));
}

TEST_CASE("Physics3D: small transform edits reach bodies at any distance from the origin") {
	for (float offset : { 0.0f, 1000.0f, 10000.0f }) {
		for (float delta : { 0.01f, 0.5f }) {
			for (int motion = 0; motion < 3; ++motion) {
				CAPTURE(offset);
				CAPTURE(delta);
				CAPTURE(motion); // 0 static, 1 kinematic, 2 dynamic
				auto scene = Scene::CreateDetachedScene("Small edits far away");
				Entity box = CreateBox(*scene, { offset, 0.0f, 0.0f });
				if (motion > 0) {
					auto& rigidbody = box.AddComponent<Rigidbody3DComponent>();
					rigidbody.Type = motion == 1 ? BodyType::Kinematic : BodyType::Dynamic;
					rigidbody.GravityScale = 0.0f;
					rigidbody.Interpolate = false;
				}
				PhysicsWorld3D world;
				Run(*scene, world, 2);
				CHECK(world.GetLastSyncStats().ExternalPoseChanges == 0);

				box.GetComponent<Transform3DComponent>().Position.x = offset + delta;
				const float expected = box.GetComponent<Transform3DComponent>().Position.x;
				Run(*scene, world, 1);
				CHECK(world.GetLastSyncStats().ExternalPoseChanges == 1);
				// The body follows instead of a dynamic writeback pulling the transform back.
				CHECK(box.GetComponent<Transform3DComponent>().GetWorldPosition().x == expected);
				RaycastHit3D hit;
				REQUIRE(world.Raycast({ offset + 5.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, 10.0f, hit));
				CHECK(std::abs(hit.Point.x - (expected + 0.5f)) < 0.003f);
				Run(*scene, world, 2);
				CHECK(world.GetLastSyncStats().ExternalPoseChanges == 0);
			}
		}
	}
}

TEST_CASE("Physics3D: moving, rotating and scaled hierarchies far from the origin never read as outside edits") {
	for (float offset : { 0.0f, 1000.0f, 10000.0f }) {
		CAPTURE(offset);
		auto scene = Scene::CreateDetachedScene("Hierarchy rounding far away");
		CreateBox(*scene, { offset, -0.5f, 0.0f }, { 40.0f, 1.0f, 40.0f });
		Entity parent = CreateBox(*scene, { offset, 3.0f, 0.0f }, Vec3(2.0f));
		parent.GetComponent<Transform3DComponent>().Rotation = { 10.0f, 30.0f, 0.0f };
		Entity middle = scene->CreateEmptyEntity();
		middle.AddComponent<Transform3DComponent>().Scale = Vec3(0.5f, 0.75f, 0.5f);
		middle.SetParent(parent);
		Entity falling = CreateBox(*scene, { 3.0f, 1.0f, 0.0f }, { 1.5f, 0.75f, 2.0f });
		falling.SetParent(middle);
		Entity floating = CreateBox(*scene, { -3.0f, 2.0f, 1.0f });
		floating.SetParent(middle);
		Entity fixed = CreateBox(*scene, { 0.0f, 4.0f, 3.0f });
		fixed.SetParent(middle);
		for (Entity entity : { parent, falling, floating }) entity.AddComponent<Rigidbody3DComponent>().AngularDrag = 0.0f;
		parent.GetComponent<Rigidbody3DComponent>().GravityScale = 0.0f;
		floating.GetComponent<Rigidbody3DComponent>().GravityScale = 0.0f;
		floating.GetComponent<Rigidbody3DComponent>().Interpolate = false;
		PhysicsWorld3D world;
		Transform3DHierarchySystem::Propagate(*scene);
		world.SyncFromScene(*scene, k_Dt);
		world.SetLinearVelocity(parent.GetHandle(), { 3.0f, 0.0f, 1.0f });
		world.SetAngularVelocity(parent.GetHandle(), { 0.0f, 1.5f, 0.0f });
		world.SetAngularVelocity(floating.GetHandle(), { 0.7f, 0.0f, 0.4f });
		size_t outsideEdits = 0;
		size_t presentSkips = 0;
		for (int step = 0; step < 180; ++step) {
			Run(*scene, world, 1);
			outsideEdits += world.GetLastSyncStats().ExternalPoseChanges;
			for (float alpha : { 0.25f, 0.6f, 0.9f }) {
				world.Present(*scene, alpha);
				Transform3DHierarchySystem::Propagate(*scene);
			}
			presentSkips += world.GetLastSyncStats().PresentSkips;
		}
		CHECK(outsideEdits == 0);
		CHECK(presentSkips == 0);
	}
}

TEST_CASE("Physics3D: wake and sleep between writebacks preserves the final pose") {
	auto scene = Scene::CreateDetachedScene("Transient Body Activation");
	Entity box = CreateBox(*scene, { 2.0f, 3.0f, 0.0f });
	auto& rigidbody = box.AddComponent<Rigidbody3DComponent>();
	rigidbody.LinearDrag = 0.0f;
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f));
	Run(*scene, world, 1);
	world.Sleep(box.GetHandle());
	Run(*scene, world, 2);
	REQUIRE(world.IsSleeping(box.GetHandle()));
	REQUIRE(world.GetLastSyncStats().SleepingPoseReadsSkipped == 1);

	world.SyncFromScene(*scene, k_Dt);
	world.WakeUp(box.GetHandle());
	world.SetLinearVelocity(box.GetHandle(), { 6.0f, 0.0f, 0.0f });
	world.Step(k_Dt);
	SUBCASE("Explicit sleep before writeback") {
		world.Sleep(box.GetHandle());
	}
	SUBCASE("Jolt sleeps the body before writeback") {
		world.SetLinearVelocity(box.GetHandle(), Vec3(0.0f));
		for (int i = 0; i < 120 && !world.IsSleeping(box.GetHandle()); ++i) world.Step(k_Dt);
	}
	REQUIRE(world.IsSleeping(box.GetHandle()));
	world.WriteBackToScene(*scene);
	const float expectedX = 2.0f + 6.0f * k_Dt;
	CHECK(box.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(expectedX));
	CHECK(world.GetLastSyncStats().SleepingPoseReadsSkipped == 0);
	CHECK(world.GetLastSyncStats().PoseWrites == 1);
	world.Present(*scene, 0.5f);
	CHECK(box.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(expectedX));

	Run(*scene, world, 1);
	CHECK(world.GetLastSyncStats().SleepingPoseReadsSkipped == 1);
	CHECK(world.GetLastSyncStats().PoseWrites == 0);
}

TEST_CASE("Physics3D: a dynamic box falls and rests on a static ground box") {
	auto scene = Scene::CreateDetachedScene("Physics3DFall");
	Entity ground = CreateBox(*scene, { 0.0f, 0.0f, 0.0f }, { 10.0f, 1.0f, 10.0f });
	Entity box = CreateBox(*scene, { 0.0f, 3.0f, 0.0f });
	box.AddComponent<Rigidbody3DComponent>();

	PhysicsWorld3D world;
	ContactLog log;
	Run(*scene, world, 180, &log);

	CHECK(world.GetBodyCount() == 2);
	// Ground top is y = 0.5, the box's half height 0.5.
	CHECK(box.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(1.0f).epsilon(0.03));
	CHECK(log.Has(CollisionPhase3D::Enter, box.GetHandle(), ground.GetHandle(), false));
	CHECK(log.Has(CollisionPhase3D::Stay, box.GetHandle(), ground.GetHandle(), false));
	CHECK_FALSE(log.Has(CollisionPhase3D::Exit, box.GetHandle(), ground.GetHandle(), false));

	// Falling asleep must not read as separation; removing the box does, for the ground's side.
	CHECK(world.IsSleeping(box.GetHandle()));
	log.Events.clear();
	box.RemoveComponent<Rigidbody3DComponent>();
	box.RemoveComponent<BoxCollider3DComponent>();
	Run(*scene, world, 1, &log);
	CHECK(world.GetBodyCount() == 1);
	bool groundSawExit = false;
	for (const auto& [collision, phase] : log.Events) {
		groundSawExit = groundSawExit || (phase == CollisionPhase3D::Exit
			&& (collision.EntityA == ground.GetHandle() || collision.EntityB == ground.GetHandle()));
	}
	CHECK(groundSawExit);
}

TEST_CASE("Physics3D: raycasts hit the nearest non-trigger collider") {
	auto scene = Scene::CreateDetachedScene("Physics3DRaycast");
	Entity ground = CreateBox(*scene, { 0.0f, 0.0f, 0.0f }, { 10.0f, 1.0f, 10.0f });
	Entity trigger = scene->CreateEmptyEntity();
	trigger.AddComponent<Transform3DComponent>().Position = { 3.0f, 3.0f, 0.0f };
	trigger.AddComponent<SphereCollider3DComponent>().IsTrigger = true;

	PhysicsWorld3D world;
	Run(*scene, world, 1);

	RaycastHit3D hit;
	REQUIRE(world.Raycast({ 3.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 100.0f, hit));
	CHECK(hit.Entity == ground.GetHandle());
	CHECK(hit.Point.y == doctest::Approx(0.5f).epsilon(0.01));
	CHECK(hit.Normal.y == doctest::Approx(1.0f).epsilon(0.01));
	CHECK(hit.Distance == doctest::Approx(9.5f).epsilon(0.01));
	CHECK_FALSE(world.Raycast({ 3.0f, 10.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, 100.0f, hit));

	// Moving a static collider's Transform3D moves its body.
	ground.GetComponent<Transform3DComponent>().Position = { 0.0f, -2.0f, 0.0f };
	Run(*scene, world, 1);
	REQUIRE(world.Raycast({ 3.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 100.0f, hit));
	CHECK(hit.Point.y == doctest::Approx(-1.5f).epsilon(0.01));
}

TEST_CASE("Physics3D: triggers report overlaps without stopping bodies") {
	auto scene = Scene::CreateDetachedScene("Physics3DTrigger");
	Entity zone = CreateBox(*scene, { 0.0f, 0.0f, 0.0f }, { 4.0f, 1.0f, 4.0f });
	zone.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
	Entity ball = scene->CreateEmptyEntity();
	ball.AddComponent<Transform3DComponent>().Position = { 0.0f, 2.0f, 0.0f };
	ball.AddComponent<SphereCollider3DComponent>();
	ball.AddComponent<Rigidbody3DComponent>();

	PhysicsWorld3D world;
	ContactLog log;
	Run(*scene, world, 120, &log);

	CHECK(log.Has(CollisionPhase3D::Enter, ball.GetHandle(), zone.GetHandle(), true));
	CHECK(log.Has(CollisionPhase3D::Exit, ball.GetHandle(), zone.GetHandle(), true));
	CHECK(ball.GetComponent<Transform3DComponent>().Position.y < -1.0f);
}

TEST_CASE("Physics3D: child colliders join their Rigidbody3D ancestor's body") {
	auto scene = Scene::CreateDetachedScene("Physics3DCompound");
	CreateBox(*scene, { 0.0f, 0.0f, 0.0f }, { 10.0f, 1.0f, 10.0f });
	Entity body = scene->CreateEmptyEntity();
	body.AddComponent<Transform3DComponent>().Position = { 0.0f, 3.0f, 0.0f };
	body.AddComponent<Rigidbody3DComponent>();
	Entity child = CreateBox(*scene, { 0.0f, -1.0f, 0.0f });
	child.SetParent(body);
	Entity capsule = scene->CreateEmptyEntity();
	capsule.AddComponent<Transform3DComponent>().Position = { 0.0f, 0.0f, 0.0f };
	capsule.AddComponent<CapsuleCollider3DComponent>().Height = 1.0f;
	capsule.SetParent(body);

	PhysicsWorld3D world;
	Run(*scene, world, 1);
	CHECK(world.GetBodyCount() == 2);
	CHECK(world.FindBodyOwner(*scene, child.GetHandle()) == body.GetHandle());

	Run(*scene, world, 180);
	// The child box (half height 0.5, one unit below the body) rests on the ground top at 0.5.
	CHECK(body.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(2.0f).epsilon(0.03));
	CHECK(child.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(-1.0f));

	// Removing the rigidbody turns the colliders into separate static bodies.
	body.RemoveComponent<Rigidbody3DComponent>();
	Run(*scene, world, 1);
	CHECK(world.GetBodyCount() == 3);
}

// Opt in because the fixture fills the real Jolt body pool.
TEST_CASE("Physics3D: shared capacity retries deferred bodies after another scene releases a slot" * doctest::skip()) {
	auto full = Scene::CreateDetachedScene("Full");
	auto waiting = Scene::CreateDetachedScene("Waiting");
	PhysicsWorld3D fill(PhysicsSimulation3D::Common);
	PhysicsWorld3D overflow(PhysicsSimulation3D::Common);
	constexpr int capacity = 65536;
	const auto first = CreateBox(*full, Vec3(0)).GetHandle();
	for (int i = 1; i < capacity; ++i)
		CreateBox(*full, Vec3(float(i % 256) * 2, 0, float(i / 256) * 2));
	Transform3DHierarchySystem::Propagate(*full);
	fill.SyncFromScene(*full, k_Dt);
	REQUIRE(fill.GetBodyCount() == capacity);

	const auto a = CreateBox(*waiting, Vec3(0, 5, 0)).GetHandle();
	const auto b = CreateBox(*waiting, Vec3(2, 5, 0)).GetHandle();
	Transform3DHierarchySystem::Propagate(*waiting);
	overflow.SyncFromScene(*waiting, k_Dt);
	REQUIRE(overflow.GetBodyCount() == 0);
	overflow.SyncFromScene(*waiting, k_Dt);
	CHECK(overflow.GetBodyCount() == 0);
	full->GetRegistry().emplace<DisabledTag>(first);
	fill.SyncFromScene(*full, k_Dt);
	REQUIRE(fill.GetBodyCount() == capacity - 1);
	for (int i = 0; i < 1000; ++i)
		REQUIRE_FALSE(overflow.EnsureBody(*waiting, i % 2 ? a : b));
	overflow.SyncFromScene(*waiting, k_Dt);
	REQUIRE(overflow.GetBodyCount() == 1);

	// Replacing a live body must still work when all other slots are taken.
	const auto live = overflow.HasBody(a) ? a : b;
	waiting->GetRegistry().get<BoxCollider3DComponent>(live).Size = Vec3(3);
	overflow.SyncFromScene(*waiting, k_Dt);
	CHECK(overflow.HasBody(live));
	CHECK(overflow.GetBodyCount() == 1);
}

TEST_CASE("Physics3D: missing and disabled bodies do not trigger scene synchronization") {
	auto scene = Scene::CreateDetachedScene("Disabled bodies");
	auto parent = CreateBox(*scene, Vec3(0));
	auto child = CreateBox(*scene, Vec3(2, 0, 0));
	child.AddComponent<Rigidbody3DComponent>();
	child.SetParent(parent);
	parent.SetEnabled(false);
	auto active = CreateBox(*scene, Vec3(4, 0, 0));
	auto plain = scene->CreateEmptyEntity();
	plain.AddComponent<Transform3DComponent>();
	PhysicsWorld3D world;
	Transform3DHierarchySystem::Propagate(*scene);
	world.SyncFromScene(*scene, k_Dt);
	REQUIRE(world.GetLastSyncStats().BodyDescriptionsRebuilt == 1);
	// Any intervening sync would reset the stats and create the new body's record.
	auto fresh = CreateBox(*scene, Vec3(6, 0, 0));
	fresh.AddComponent<Rigidbody3DComponent>();
	for (int i = 0; i < 1000; ++i) {
		CHECK_FALSE(world.EnsureBody(*scene, child.GetHandle()));
		CHECK_FALSE(world.EnsureBody(*scene, parent.GetHandle()));
		CHECK_FALSE(world.EnsureBody(*scene, plain.GetHandle()));
	}
	CHECK(world.GetLastSyncStats().BodyDescriptionsRebuilt == 1);
	CHECK_FALSE(world.HasBody(fresh.GetHandle()));
	REQUIRE(world.EnsureBody(*scene, fresh.GetHandle()));
	parent.SetEnabled(true);
	REQUIRE(world.EnsureBody(*scene, child.GetHandle()));
	child.SetEnabled(false);
	CHECK_FALSE(world.EnsureBody(*scene, child.GetHandle()));
	child.SetEnabled(true);
	CHECK(world.EnsureBody(*scene, child.GetHandle()));
	CHECK(world.HasBody(active.GetHandle()));
}

TEST_CASE("Physics3D: forces, velocities and body rebuilds") {
	auto scene = Scene::CreateDetachedScene("Physics3DForces");
	Entity ball = scene->CreateEmptyEntity();
	ball.AddComponent<Transform3DComponent>();
	ball.AddComponent<SphereCollider3DComponent>();
	auto& rigidbody = ball.AddComponent<Rigidbody3DComponent>();
	rigidbody.GravityScale = 0.0f;
	rigidbody.LinearDrag = 0.0f;
	rigidbody.Mass = 2.0f;

	PhysicsWorld3D world;
	REQUIRE(world.EnsureBody(*scene, ball.GetHandle()));
	world.AddForce(ball.GetHandle(), { 4.0f, 0.0f, 0.0f }, ForceMode3D::Impulse);
	CHECK(world.GetLinearVelocity(ball.GetHandle()).x == doctest::Approx(2.0f));
	world.AddForce(ball.GetHandle(), { 0.0f, 0.0f, 3.0f }, ForceMode3D::VelocityChange);
	CHECK(world.GetLinearVelocity(ball.GetHandle()).z == doctest::Approx(3.0f));

	Run(*scene, world, 60);
	CHECK(ball.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(2.0f).epsilon(0.02));

	// An inspector edit rebuilds the body but keeps its velocity.
	ball.GetComponent<SphereCollider3DComponent>().Radius = 1.0f;
	Run(*scene, world, 1);
	CHECK(world.GetLinearVelocity(ball.GetHandle()).x == doctest::Approx(2.0f));

	ball.GetComponent<Rigidbody3DComponent>().FreezePositionX = true;
	Run(*scene, world, 30);
	CHECK(world.GetLinearVelocity(ball.GetHandle()).x == doctest::Approx(0.0f));
}

TEST_CASE("Physics3D: seams between boxes of one compound body barely lift a fast ball") {
	auto scene = Scene::CreateDetachedScene("Physics3DSeams");
	// Separate static boxes throw a ball rolling at 12 m/s ~10 cm up at every seam. As children of one static
	// body they form a compound, whose internal edges enhanced internal edge removal mostly ignores. Fully
	// seamless rolling needs a welded MeshCollider3D surface (shared triangle edges).
	Entity course = scene->CreateEmptyEntity();
	course.AddComponent<Transform3DComponent>();
	course.AddComponent<Rigidbody3DComponent>().Type = BodyType::Static;
	for (int i = 0; i < 12; ++i) {
		CreateBox(*scene, { 0.0f, -0.5f, -2.0f * static_cast<float>(i) }, { 4.0f, 1.0f, 2.0f }).SetParent(course);
	}
	Entity ball = scene->CreateEmptyEntity();
	ball.AddComponent<Transform3DComponent>().Position = { 0.0f, 0.5f, -0.5f }; // on the first box, not its edge
	ball.AddComponent<SphereCollider3DComponent>();
	auto& rigidbody = ball.AddComponent<Rigidbody3DComponent>();
	rigidbody.LinearDrag = 0.0f;

	PhysicsWorld3D world;
	REQUIRE(world.EnsureBody(*scene, ball.GetHandle()));
	// Already rolling (no slip), so friction doesn't have to spin it up first.
	world.SetLinearVelocity(ball.GetHandle(), { 0.0f, 0.0f, -12.0f });
	world.SetAngularVelocity(ball.GetHandle(), { -24.0f, 0.0f, 0.0f });
	float highest = 0.0f;
	for (int step = 0; step < 100; ++step) {
		Run(*scene, world, 1);
		highest = std::max(highest, ball.GetComponent<Transform3DComponent>().Position.y);
	}
	CHECK(ball.GetComponent<Transform3DComponent>().Position.z < -18.0f); // crossed the seams at speed
	CHECK(highest < 0.56f);
	CHECK(world.GetLinearVelocity(ball.GetHandle()).z < -11.0f);
}

TEST_CASE("Physics3D: interpolation blends between steps without reading as a teleport") {
	auto scene = Scene::CreateDetachedScene("Physics3DInterpolation");
	Entity ball = scene->CreateEmptyEntity();
	ball.AddComponent<Transform3DComponent>();
	ball.AddComponent<SphereCollider3DComponent>();
	auto& rigidbody = ball.AddComponent<Rigidbody3DComponent>();
	rigidbody.GravityScale = 0.0f;
	rigidbody.LinearDrag = 0.0f;

	PhysicsWorld3D world;
	REQUIRE(world.EnsureBody(*scene, ball.GetHandle()));
	world.SetLinearVelocity(ball.GetHandle(), { 6.0f, 0.0f, 0.0f });
	Run(*scene, world, 2);
	const float stepDistance = 6.0f * k_Dt;
	CHECK(ball.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(2.0f * stepDistance).epsilon(0.01));

	world.Present(*scene, 0.5f);
	CHECK(ball.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(1.5f * stepDistance).epsilon(0.01));

	// The blended pose must not be mistaken for a script move (which would teleport the body back).
	Run(*scene, world, 1);
	CHECK(ball.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(3.0f * stepDistance).epsilon(0.01));
	CHECK(world.GetLinearVelocity(ball.GetHandle()).x == doctest::Approx(6.0f));

	// A real script move still teleports.
	ball.GetComponent<Transform3DComponent>().Position = { 0.0f, 5.0f, 0.0f };
	Run(*scene, world, 1);
	CHECK(ball.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(5.0f).epsilon(0.01));
}

TEST_CASE("Physics3D: components register after the 3D slice and round-trip through JSON") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);

	const ComponentInfo* transform3D = registry.FindBySerializedName("Transform3D");
	REQUIRE(transform3D);
	for (const char* name : { "Rigidbody3D", "BoxCollider3D", "SphereCollider3D", "CapsuleCollider3D", "MeshCollider3D" }) {
		CAPTURE(name);
		const ComponentInfo* info = registry.FindBySerializedName(name);
		REQUIRE(info);
		CHECK(info->serialize);
		CHECK(info->deserialize);
		CHECK(info->typeIdU32 > transform3D->typeIdU32);
	}

	auto scene = Scene::CreateDetachedScene("Physics3DSerialize");
	Entity entity = scene->CreateEmptyEntity();
	entity.AddComponent<Transform3DComponent>();
	auto& capsule = entity.AddComponent<CapsuleCollider3DComponent>();
	capsule.Radius = 0.25f;
	capsule.Height = 3.0f;
	capsule.Direction = CapsuleAxis::Z;
	capsule.Center = { 1.0f, 2.0f, 3.0f };
	capsule.IsTrigger = true;
	auto& rigidbody = entity.AddComponent<Rigidbody3DComponent>();
	rigidbody.Type = BodyType::Kinematic;
	rigidbody.Mass = 7.5f;
	rigidbody.FreezeRotationY = true;

	const ComponentInfo* capsuleInfo = registry.FindBySerializedName("CapsuleCollider3D");
	const ComponentInfo* rigidbodyInfo = registry.FindBySerializedName("Rigidbody3D");
	const Json::Value capsuleJson = capsuleInfo->serialize(entity);
	const Json::Value rigidbodyJson = rigidbodyInfo->serialize(entity);
	capsule = CapsuleCollider3DComponent{};
	rigidbody = Rigidbody3DComponent{};
	capsuleInfo->deserialize(entity, capsuleJson);
	rigidbodyInfo->deserialize(entity, rigidbodyJson);

	const auto& restoredCapsule = entity.GetComponent<CapsuleCollider3DComponent>();
	CHECK(restoredCapsule.Radius == doctest::Approx(0.25f));
	CHECK(restoredCapsule.Height == doctest::Approx(3.0f));
	CHECK(restoredCapsule.Direction == CapsuleAxis::Z);
	CHECK(restoredCapsule.Center.z == doctest::Approx(3.0f));
	CHECK(restoredCapsule.IsTrigger);
	const auto& restoredBody = entity.GetComponent<Rigidbody3DComponent>();
	CHECK(restoredBody.Type == BodyType::Kinematic);
	CHECK(restoredBody.Mass == doctest::Approx(7.5f));
	CHECK(restoredBody.FreezeRotationY);
	CHECK_FALSE(restoredBody.FreezeRotationX);
}

TEST_CASE("Physics3D: unchanged compounds reuse ownership and descriptions") {
	auto scene = Scene::CreateDetachedScene("Physics3DSyncCache");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<Transform3DComponent>();
	root.AddComponent<Rigidbody3DComponent>().Type = BodyType::Static;
	std::vector<Entity> children;
	for (int i = 0; i < 96; ++i) {
		Entity child = CreateBox(*scene, { static_cast<float>(i) * 2.0f, 0.0f, 0.0f });
		child.SetParent(root);
		children.push_back(child);
		CreateBox(*scene, { static_cast<float>(i) * 2.0f, 0.0f, -10.0f });
	}
	PhysicsWorld3D world;
	auto sync = [&] {
		Transform3DHierarchySystem::Propagate(*scene);
		world.SyncFromScene(*scene, k_Dt);
		return world.GetLastSyncStats();
	};
	CHECK(sync().BodyDescriptionsRebuilt == 97);
	for (int step = 0; step < 3; ++step) {
		const auto stats = sync();
		CHECK(stats.OwnerSearches == 0);
		CHECK(stats.OwnerFramesRecomputed == 0);
		CHECK(stats.ColliderPosesRecomputed == 0);
		CHECK(stats.BodyDescriptionsRebuilt == 0);
		CHECK(stats.CompoundSorts == 0);
	}
	children[10].GetComponent<BoxCollider3DComponent>().Size.y = 3.0f;
	const auto edited = sync();
	CHECK(edited.OwnerSearches == 0);
	CHECK(edited.ColliderPosesRecomputed == 0);
	CHECK(edited.BodyDescriptionsRebuilt == 1);
	CHECK(edited.CompoundSorts == 1);
	RaycastHit3D hit;
	REQUIRE(world.Raycast({ 20.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f, hit));
	CHECK(hit.Entity == children[10].GetHandle());
	CHECK(hit.Point.y == doctest::Approx(1.5f));
	CHECK(sync().BodyDescriptionsRebuilt == 0);
}

TEST_CASE("Physics3D: moving compounds reuse shapes and direct child edits refresh them") {
	auto scene = Scene::CreateDetachedScene("Physics3DMovingCache");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<Transform3DComponent>();
	root.AddComponent<Rigidbody3DComponent>().Type = BodyType::Static;
	Entity child = CreateBox(*scene, { 2.0f, 0.0f, 0.0f });
	child.SetParent(root);
	Entity other = CreateBox(*scene, { -2.0f, 0.0f, 0.0f });
	other.SetParent(root);
	PhysicsWorld3D world;
	auto sync = [&] {
		Transform3DHierarchySystem::Propagate(*scene);
		world.SyncFromScene(*scene, k_Dt);
		return world.GetLastSyncStats();
	};
	sync();
	auto& transform = root.GetComponent<Transform3DComponent>();
	transform.Position = { 10.0f, 3.0f, 2.0f };
	transform.Rotation.y = 37.0f;
	const auto moved = sync();
	CHECK(moved.OwnerSearches == 0);
	CHECK(moved.OwnerFramesRecomputed == 1);
	CHECK(moved.ColliderPosesRecomputed == 0);
	CHECK(moved.BodyDescriptionsRebuilt == 0);
	CHECK(moved.CompoundSorts == 0);
	child.GetComponent<Transform3DComponent>().Position.y = 4.0f;
	const auto childEdited = sync();
	CHECK(childEdited.ColliderPosesRecomputed == 1);
	CHECK(childEdited.BodyDescriptionsRebuilt == 1);
	transform.Scale = { 2.0f, 3.0f, 4.0f };
	CHECK(sync().ColliderPosesRecomputed == 2);
	const Vec3 childWorld = Vec3(child.GetComponent<Transform3DComponent>().WorldMatrix[3]);
	RaycastHit3D hit;
	REQUIRE(world.Raycast(childWorld + Vec3(0.0f, 10.0f, 0.0f), { 0.0f, -1.0f, 0.0f }, 20.0f, hit));
	CHECK(hit.Entity == child.GetHandle());
	CHECK(hit.Point.y == doctest::Approx(childWorld.y + 1.5f));
}

TEST_CASE("Physics3D: cached owners detect raw parent and eligibility edits") {
	auto scene = Scene::CreateDetachedScene("Physics3DOwnerCache");
	Entity first = scene->CreateEmptyEntity();
	first.AddComponent<Transform3DComponent>();
	first.AddComponent<Rigidbody3DComponent>().Type = BodyType::Static;
	Entity second = scene->CreateEmptyEntity();
	second.AddComponent<Transform3DComponent>();
	second.AddComponent<Rigidbody3DComponent>().Type = BodyType::Static;
	scene->GetRegistry().emplace<HierarchyComponent>(second.GetHandle());
	CHECK(second.GetComponent<HierarchyComponent>().Parent == entt::null);
	Entity child = CreateBox(*scene, { 0.0f, 0.0f, 0.0f });
	child.SetParent(first);
	PhysicsWorld3D world;
	auto sync = [&] {
		Transform3DHierarchySystem::Propagate(*scene);
		world.SyncFromScene(*scene, k_Dt);
	};
	sync();
	first.GetComponent<HierarchyComponent>().Children.clear();
	second.GetComponent<HierarchyComponent>().Children.push_back(child.GetHandle());
	child.GetComponent<HierarchyComponent>().Parent = second.GetHandle();
	sync();
	CHECK(world.GetLastSyncStats().OwnerSearches == 1);
	CHECK(world.GetLastSyncStats().BodyDescriptionsRebuilt == 2);
	CHECK(world.FindBodyOwner(*scene, child.GetHandle()) == second.GetHandle());
	second.AddComponent<DisabledTag>();
	sync();
	CHECK(world.FindBodyOwner(*scene, child.GetHandle()) == child.GetHandle());
	CHECK(child.HasComponent<InheritedDisabledTag>());
	CHECK(world.GetBodyCount() == 1);
	second.RemoveComponent<DisabledTag>();
	sync();
	CHECK_FALSE(child.HasComponent<InheritedDisabledTag>());
	CHECK(world.FindBodyOwner(*scene, child.GetHandle()) == second.GetHandle());
	CHECK(world.GetBodyCount() == 2);
	second.RemoveComponent<Transform3DComponent>();
	sync();
	CHECK(world.FindBodyOwner(*scene, child.GetHandle()) == child.GetHandle());
	second.AddComponent<Transform3DComponent>();
	sync();
	CHECK(world.FindBodyOwner(*scene, child.GetHandle()) == second.GetHandle());
	const EntityHandle oldHandle = child.GetHandle();
	scene->DestroyEntity(oldHandle);
	Entity replacement = CreateBox(*scene, { 7.0f, 0.0f, 0.0f });
	replacement.SetParent(first);
	sync();
	CHECK(world.FindBodyOwner(*scene, replacement.GetHandle()) == first.GetHandle());
	CHECK(world.GetBodyCount() == 2);
	RaycastHit3D hit;
	REQUIRE(world.Raycast({ 7.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f, hit));
	CHECK(hit.Entity == replacement.GetHandle());
}

TEST_CASE("Physics3D: mesh cache detects runtime revisions and renderer selection") {
	auto scene = Scene::CreateDetachedScene("Physics3DMeshCache");
	Entity entity = scene->CreateEmptyEntity();
	entity.AddComponent<Transform3DComponent>();
	const uint64_t mesh = MeshLibrary::CreateRuntime();
	REQUIRE(MeshLibrary::SetRuntimeData(mesh, BuildPrimitiveMesh(PrimitiveMeshType::Cube)));
	entity.AddComponent<MeshRendererComponent>().CustomMesh = mesh;
	entity.AddComponent<MeshCollider3DComponent>();
	PhysicsWorld3D world;
	Transform3DHierarchySystem::Propagate(*scene);
	world.SyncFromScene(*scene, k_Dt);
	world.SyncFromScene(*scene, k_Dt);
	CHECK(world.GetLastSyncStats().BodyDescriptionsRebuilt == 0);
	auto enlarged = BuildPrimitiveMesh(PrimitiveMeshType::Cube);
	for (auto& vertex : enlarged.Vertices) vertex.Position[1] *= 4.0f;
	REQUIRE(MeshLibrary::SetRuntimeData(mesh, std::move(enlarged)));
	world.SyncFromScene(*scene, k_Dt);
	CHECK(world.GetLastSyncStats().BodyDescriptionsRebuilt == 1);
	RaycastHit3D hit;
	REQUIRE(world.Raycast({ 0.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f, hit));
	CHECK(hit.Point.y == doctest::Approx(2.0f));
	entity.GetComponent<MeshCollider3DComponent>().UseMeshRenderer = false;
	world.SyncFromScene(*scene, k_Dt);
	CHECK(world.GetLastSyncStats().BodyDescriptionsRebuilt == 1);
	REQUIRE(world.Raycast({ 0.0f, 10.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f, hit));
	CHECK(hit.Point.y == doctest::Approx(0.5f));
	CHECK(MeshLibrary::DestroyRuntime(mesh));
}

TEST_CASE("Physics3D: independent child bodies retain their world pose under moving ancestors") {
	for (bool childCreatedFirst : { false, true }) {
		for (bool childSleeping : { false, true }) {
			CAPTURE(childCreatedFirst);
			CAPTURE(childSleeping);
			auto scene = Scene::CreateDetachedScene("Physics3DIndependentChild");
			Entity first = CreateBox(*scene, Vec3(0.0f));
			Entity second = CreateBox(*scene, Vec3(0.0f));
			Entity parent = childCreatedFirst ? second : first;
			Entity child = childCreatedFirst ? first : second;
			child.GetComponent<Transform3DComponent>().Position.x = 10.0f;
			Entity middle = scene->CreateEmptyEntity();
			middle.AddComponent<Transform3DComponent>();
			middle.SetParent(parent);
			child.SetParent(middle);
			for (Entity entity : { parent, child }) {
				auto& rigidbody = entity.AddComponent<Rigidbody3DComponent>();
				rigidbody.GravityScale = 0.0f;
				rigidbody.LinearDrag = 0.0f;
				rigidbody.Interpolate = false;
			}

			PhysicsWorld3D world;
			Transform3DHierarchySystem::Propagate(*scene);
			world.SyncFromScene(*scene, k_Dt);
			REQUIRE(world.GetBodyCount() == 2);
			world.SetLinearVelocity(parent.GetHandle(), { 6.0f, 0.0f, 0.0f });
			if (childSleeping) world.Sleep(child.GetHandle());
			for (int step = 1; step <= 3; ++step) {
				world.Step(k_Dt);
				world.WriteBackToScene(*scene);
				Transform3DHierarchySystem::Propagate(*scene);
				const float parentX = 6.0f * k_Dt * static_cast<float>(step);
				CHECK(parent.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx(parentX));
				CHECK(child.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx(10.0f));
				CHECK(child.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(10.0f - parentX));
				if (childSleeping) CHECK(world.IsSleeping(child.GetHandle()));
				world.SyncFromScene(*scene, k_Dt);
				RaycastHit3D hit;
				REQUIRE(world.Raycast({ 12.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, 3.0f, hit));
				CHECK(hit.Entity == child.GetHandle());
				CHECK(hit.Point.x == doctest::Approx(10.5f));
			}
		}
	}
}

TEST_CASE("Physics3D: interpolation preserves independent child bodies through intermediate transforms") {
	for (bool childCreatedFirst : { false, true }) {
		for (bool childInterpolates : { false, true }) {
			CAPTURE(childCreatedFirst);
			CAPTURE(childInterpolates);
			auto scene = Scene::CreateDetachedScene("Physics3DIndependentChildInterpolation");
			Entity first = CreateBox(*scene, Vec3(0.0f));
			Entity second = CreateBox(*scene, Vec3(0.0f));
			Entity parent = childCreatedFirst ? second : first;
			Entity child = childCreatedFirst ? first : second;
			child.GetComponent<Transform3DComponent>().Position.x = 10.0f;
			Entity middle = scene->CreateEmptyEntity();
			middle.AddComponent<Transform3DComponent>();
			middle.SetParent(parent);
			child.SetParent(middle);
			for (Entity entity : { parent, child }) {
				auto& rigidbody = entity.AddComponent<Rigidbody3DComponent>();
				rigidbody.GravityScale = 0.0f;
				rigidbody.LinearDrag = 0.0f;
			}
			child.GetComponent<Rigidbody3DComponent>().Interpolate = childInterpolates;

			PhysicsWorld3D world;
			Transform3DHierarchySystem::Propagate(*scene);
			world.SyncFromScene(*scene, k_Dt);
			world.SetLinearVelocity(parent.GetHandle(), { 6.0f, 0.0f, 0.0f });
			Run(*scene, world, 2);
			Transform3DHierarchySystem::Propagate(*scene);
			for (float alpha : { 0.5f, 0.75f }) {
				world.Present(*scene, alpha);
				Transform3DHierarchySystem::Propagate(*scene);
				CHECK(parent.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx((1.0f + alpha) * 6.0f * k_Dt));
				CHECK(child.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx(10.0f));
			}
			Run(*scene, world, 1);
			Transform3DHierarchySystem::Propagate(*scene);
			CHECK(parent.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx(18.0f * k_Dt));
			CHECK(child.GetComponent<Transform3DComponent>().GetWorldPosition().x == doctest::Approx(10.0f));
			CHECK(world.GetLinearVelocity(child.GetHandle()).x == doctest::Approx(0.0f));
		}
	}
}

TEST_CASE("Physics3D: independent child bodies preserve rotation and scale under rotating ancestors") {
	auto scene = Scene::CreateDetachedScene("Physics3DIndependentChildRotation");
	Entity parent = CreateBox(*scene, Vec3(0.0f), Vec3(2.0f));
	parent.GetComponent<Transform3DComponent>().Rotation.y = 30.0f;
	Entity middle = scene->CreateEmptyEntity();
	middle.AddComponent<Transform3DComponent>().Scale = Vec3(0.5f);
	middle.SetParent(parent);
	const Vec3 childScale{ 1.5f, 0.75f, 2.0f };
	Entity child = CreateBox(*scene, { 10.0f, 0.0f, 0.0f }, childScale);
	child.SetParent(middle);
	for (Entity entity : { parent, child }) {
		auto& rigidbody = entity.AddComponent<Rigidbody3DComponent>();
		rigidbody.GravityScale = 0.0f;
		rigidbody.LinearDrag = 0.0f;
		rigidbody.AngularDrag = 0.0f;
	}
	child.GetComponent<Rigidbody3DComponent>().Interpolate = false;
	Transform3DHierarchySystem::Propagate(*scene);
	const glm::mat4 initialWorld = child.GetComponent<Transform3DComponent>().WorldMatrix;
	PhysicsWorld3D world;
	world.SyncFromScene(*scene, k_Dt);
	world.SetLinearVelocity(parent.GetHandle(), { 6.0f, 0.0f, 0.0f });
	world.SetAngularVelocity(parent.GetHandle(), { 0.0f, 1.0f, 0.0f });
	Run(*scene, world, 2);
	Transform3DHierarchySystem::Propagate(*scene);
	world.Present(*scene, 0.5f);
	Transform3DHierarchySystem::Propagate(*scene);
	const auto& transform = child.GetComponent<Transform3DComponent>();
	for (int column = 0; column < 4; ++column) {
		for (int row = 0; row < 4; ++row) {
			CHECK(transform.WorldMatrix[column][row] == doctest::Approx(initialWorld[column][row]).epsilon(1e-4));
		}
	}
	CHECK((transform.Scale == childScale));
	parent.GetComponent<Transform3DComponent>().Position.x += 5.0f;
	Transform3DHierarchySystem::Propagate(*scene);
	const Vec3 editedParentPosition = parent.GetComponent<Transform3DComponent>().Position;
	const Vec3 editedChildPosition = child.GetComponent<Transform3DComponent>().Position;
	world.Present(*scene, 0.75f);
	CHECK((parent.GetComponent<Transform3DComponent>().Position == editedParentPosition));
	CHECK((child.GetComponent<Transform3DComponent>().Position == editedChildPosition));
}


TEST_CASE("Physics layers: live matrix and entity membership filter 3D triggers") {
    const bool temporaryProject = !ProjectManager::HasProject();
    if (temporaryProject) ProjectManager::SetCurrentProject(std::make_unique<FunkeProject>());
    auto& settings = ProjectManager::GetCurrentProject()->PhysicsLayers;
    struct Restore {
        PhysicsLayerSettings Saved;
        bool Temporary;
        ~Restore() { if (Temporary) ProjectManager::SetCurrentProject(nullptr); else ProjectManager::GetCurrentProject()->PhysicsLayers = Saved; }
    } restore{settings, temporaryProject};
    settings.SetCollision(1, 2, false);
    auto scene = Scene::CreateDetachedScene("Layer matrix 3D");
    auto a = CreateBox(*scene, Vec3(0));
    a.SetLayer(2);
    a.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
    a.AddComponent<Rigidbody3DComponent>();
    auto b = CreateBox(*scene, Vec3(0));
    b.SetLayer(4);
    PhysicsWorld3D world;
    world.SetGravity(Vec3(0));
    ContactLog log;
    Run(*scene, world, 3, &log);
    CHECK_FALSE(log.Has(CollisionPhase3D::Enter, a.GetHandle(), b.GetHandle(), true));
    settings.SetCollision(1, 2, true);
    Run(*scene, world, 3, &log);
    CHECK(log.Has(CollisionPhase3D::Enter, a.GetHandle(), b.GetHandle(), true));
    log.Events.clear();
    settings.SetCollision(1, 2, false);
    Run(*scene, world, 3, &log);
    CHECK(log.Has(CollisionPhase3D::Exit, a.GetHandle(), b.GetHandle(), true));
    log.Events.clear();
    a.SetLayer(8);
    Run(*scene, world, 3, &log);
    CHECK(log.Has(CollisionPhase3D::Enter, a.GetHandle(), b.GetHandle(), true));
}

TEST_CASE("Physics defaults: new 3D worlds use the saved project gravity") {
    const bool temporaryProject = !ProjectManager::HasProject();
    if (temporaryProject) ProjectManager::SetCurrentProject(std::make_unique<FunkeProject>());
    auto& project = *ProjectManager::GetCurrentProject();
    struct Restore {
        Vec3 Saved;
        bool Temporary;
        ~Restore() { if (Temporary) ProjectManager::SetCurrentProject(nullptr); else ProjectManager::GetCurrentProject()->PhysicsGravity3D = Saved; }
    } restore{project.PhysicsGravity3D, temporaryProject};
    project.PhysicsGravity3D = {1, -2, 3};
    PhysicsWorld3D world;
    CHECK((world.GetGravity() == project.PhysicsGravity3D));
    world.SetGravity(Vec3(0));
    CHECK((world.GetGravity() == Vec3(0)));
    PhysicsWorld3D nextScene;
    CHECK((nextScene.GetGravity() == project.PhysicsGravity3D));
}

TEST_CASE("Physics layers: raycasts skip excluded nearer bodies and observe membership changes") {
    auto scene = Scene::CreateDetachedScene("Ray layer mask");
    auto nearBody = CreateBox(*scene, {0, 0, 2});
    nearBody.SetLayer(2);
    auto farBody = CreateBox(*scene, {0, 0, 5});
    farBody.SetLayer(4);
    PhysicsWorld3D world;
    Transform3DHierarchySystem::Propagate(*scene);
    world.SyncFromScene(*scene, k_Dt);
    RaycastHit3D hit;
    REQUIRE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 4));
    CHECK(hit.Entity == farBody.GetHandle());
    CHECK_FALSE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 0));
    nearBody.SetLayer(4);
    world.SyncFromScene(*scene, k_Dt);
    REQUIRE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 4));
    CHECK(hit.Entity == nearBody.GetHandle());
    nearBody.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
    world.SyncFromScene(*scene, k_Dt);
    REQUIRE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 4));
    CHECK(hit.Entity == farBody.GetHandle());
    REQUIRE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 4, true));
    CHECK(hit.Entity == nearBody.GetHandle());
}

TEST_CASE("Physics layers: masked sphere overlaps respect triggers and changed membership") {
    auto scene = Scene::CreateDetachedScene("Overlap mask");
    auto box = CreateBox(*scene, Vec3(0));
    box.SetLayer(4);
    PhysicsWorld3D world;
    Transform3DHierarchySystem::Propagate(*scene);
    world.SyncFromScene(*scene, k_Dt);
    CHECK(world.CheckSphere(Vec3(0), 1, 4));
    CHECK_FALSE(world.CheckSphere(Vec3(0), 1, 2));
    CHECK_FALSE(world.CheckSphere(Vec3(4), 1, 4));
    CHECK_FALSE(world.CheckSphere(Vec3(0), -1, 4));
    box.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
    world.SyncFromScene(*scene, k_Dt);
    CHECK_FALSE(world.CheckSphere(Vec3(0), 1, 4));
    CHECK(world.CheckSphere(Vec3(0), 1, 4, true));
    box.SetLayer(2);
    world.SyncFromScene(*scene, k_Dt);
    CHECK_FALSE(world.CheckSphere(Vec3(0), 1, 4, true));
}

TEST_CASE("Physics layers: compound queries use owner membership and return the child collider") {
    auto scene = Scene::CreateDetachedScene("Compound query mask");
    Entity owner = scene->CreateEmptyEntity();
    owner.AddComponent<Transform3DComponent>();
    owner.AddComponent<Rigidbody3DComponent>().GravityScale = 0;
    owner.SetLayer(4);
    auto child = CreateBox(*scene, {0, 0, 3});
    child.SetLayer(2);
    child.SetParent(owner);
    PhysicsWorld3D world;
    Transform3DHierarchySystem::Propagate(*scene);
    world.SyncFromScene(*scene, k_Dt);
    CHECK(world.GetBodyCount() == 1);
    RaycastHit3D hit;
    REQUIRE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 4));
    CHECK(hit.Entity == child.GetHandle());
    CHECK_FALSE(world.Raycast(Vec3(0), {0, 0, 1}, 10, hit, 2));
    CHECK(world.CheckSphere({0, 0, 3}, 1, 4));
    CHECK_FALSE(world.CheckSphere({0, 0, 3}, 1, 2));
    owner.SetLayer(2);
    world.SyncFromScene(*scene, k_Dt);
    CHECK_FALSE(world.CheckSphere({0, 0, 3}, 1, 4));
    CHECK(world.CheckSphere({0, 0, 3}, 1, 2));
}

TEST_CASE("3D bodies follow entities that come, go, change owner and move between syncs") {
	auto scene = Scene::CreateDetachedScene("Physics3DBodyChurn");
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f));
	std::vector<Entity> boxes;
	for (int i = 0; i < 40; ++i) boxes.push_back(CreateBox(*scene, { i * 3.0f, 0.0f, 0.0f }));
	Run(*scene, world, 2);
	CHECK(world.GetBodyCount() == 40);

	// Destroyed and created in one step: the new entity may reuse the old slot.
	for (int i = 0; i < 10; ++i) scene->DestroyEntity(boxes[i]);
	Entity moving = CreateBox(*scene, { 0.0f, 50.0f, 0.0f });
	moving.AddComponent<Rigidbody3DComponent>();
	Run(*scene, world, 1);
	CHECK(world.GetBodyCount() == 31);
	world.SetLinearVelocity(moving.GetHandle(), { 0.0f, 6.0f, 0.0f });
	Run(*scene, world, 60);
	CHECK(moving.GetComponent<Transform3DComponent>().Position.y > 54.0f);

	// A second collider kind on the same body, then a rebuild that keeps the velocity.
	moving.AddComponent<SphereCollider3DComponent>();
	const float before = moving.GetComponent<Transform3DComponent>().Position.y;
	Run(*scene, world, 30);
	CHECK(world.GetBodyCount() == 31);
	CHECK(moving.GetComponent<Transform3DComponent>().Position.y > before + 2.0f);

	// A static body moved by a script is hit where it is now.
	boxes[20].GetComponent<Transform3DComponent>().Position = { 0.0f, 0.0f, 80.0f };
	Run(*scene, world, 1);
	RaycastHit3D hit;
	REQUIRE(world.Raycast({ 0.0f, 0.0f, 100.0f }, { 0.0f, 0.0f, -1.0f }, 30.0f, hit));
	CHECK(hit.Entity == boxes[20].GetHandle());

	for (int i = 10; i < 40; ++i) boxes[i].RemoveComponent<BoxCollider3DComponent>();
	Run(*scene, world, 1);
	CHECK(world.GetBodyCount() == 1);
	for (int i = 10; i < 40; ++i) boxes[i].AddComponent<BoxCollider3DComponent>();
	Run(*scene, world, 1);
	CHECK(world.GetBodyCount() == 31);
}
