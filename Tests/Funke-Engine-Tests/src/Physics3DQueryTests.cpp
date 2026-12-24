#include <doctest/doctest.h>

#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <array>
#include <cmath>
#include <limits>
#include <vector>

using namespace Funke;

namespace {
	constexpr float k_QueryDt = 1.0f / 60.0f;

	Entity MakeBox(Scene& scene, const Vec3& position, const Vec3& scale = Vec3(1.0f), const Vec3& rotation = Vec3(0.0f)) {
		Entity entity = scene.CreateEmptyEntity();
		auto& transform = entity.AddComponent<Transform3DComponent>();
		transform.Position = position;
		transform.Scale = scale;
		transform.Rotation = rotation;
		entity.AddComponent<BoxCollider3DComponent>();
		return entity;
	}

	void SyncWorld(Scene& scene, PhysicsWorld3D& world) {
		Transform3DHierarchySystem::Propagate(scene);
		world.SyncFromScene(scene, k_QueryDt);
	}

	bool NearVec(const Vec3& a, const Vec3& b, float eps = 0.02f) {
		return std::abs(a.x - b.x) <= eps && std::abs(a.y - b.y) <= eps && std::abs(a.z - b.z) <= eps;
	}
}

TEST_CASE("Physics3D queries: sphere, capsule and box casts stop at a thin wall") {
	auto scene = Scene::CreateDetachedScene("Query thin wall");
	// 2 cm thick wall whose front face is at z = 4.99.
	Entity wall = MakeBox(*scene, { 0.0f, 0.0f, 5.0f }, { 4.0f, 4.0f, 0.02f });
	PhysicsWorld3D world;
	SyncWorld(*scene, world);

	RaycastHit3D hit;
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 0, 1 }, 100.0f, hit));
	CHECK(hit.Entity == wall.GetHandle());
	CHECK(hit.Distance == doctest::Approx(4.49f).epsilon(0.01));
	CHECK(hit.Point.z == doctest::Approx(4.99f).epsilon(0.01));
	CHECK(NearVec(hit.Normal, { 0, 0, -1 }));

	// A single long cast (far beyond the wall) must not tunnel through it.
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 0, 0, -500 }, 0.1f), { 0, 0, 1 }, 1000.0f, hit));
	CHECK(hit.Entity == wall.GetHandle());
	CHECK(hit.Distance == doctest::Approx(504.89f).epsilon(0.001));

	// Horizontal capsule (end spheres at x = +-1) and a rotated box stop at the same face.
	REQUIRE(world.ShapeCast(QueryShape3D::Capsule({ -1, 0, 0 }, { 1, 0, 0 }, 0.25f), { 0, 0, 1 }, 100.0f, hit));
	CHECK(hit.Distance == doctest::Approx(4.74f).epsilon(0.01));
	const glm::quat yaw45 = glm::angleAxis(glm::radians(45.0f), Vec3(0, 1, 0));
	REQUIRE(world.ShapeCast(QueryShape3D::Box(Vec3(0.0f), Vec3(0.5f), yaw45), { 0, 0, 1 }, 100.0f, hit));
	// The box's leading edge reaches sqrt(2) * 0.5 ahead of its centre.
	CHECK(hit.Distance == doctest::Approx(4.99f - 0.7071f).epsilon(0.01));
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 0, -1 }, 100.0f, hit));
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 0, 1 }, 4.0f, hit));
}

TEST_CASE("Physics3D queries: casts against a slope report its surface normal") {
	auto scene = Scene::CreateDetachedScene("Query slope");
	// 30 degree ramp: a flat box rolled about Z; its top normal is (-sin 30, cos 30, 0).
	Entity ramp = MakeBox(*scene, Vec3(0.0f), { 10.0f, 1.0f, 10.0f }, { 0.0f, 0.0f, 30.0f });
	PhysicsWorld3D world;
	SyncWorld(*scene, world);
	const Vec3 normal(-0.5f, 0.8660254f, 0.0f);

	RaycastHit3D hit;
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 0, 5, 0 }, 0.5f), { 0, -1, 0 }, 20.0f, hit));
	CHECK(hit.Entity == ramp.GetHandle());
	CHECK(NearVec(hit.Normal, normal));
	// Distance from the ramp's top plane (offset 0.5 along the normal) to the sphere centre, minus the radius, along -Y.
	const float expected = (glm::dot(Vec3(0, 5, 0), normal) - 0.5f - 0.5f) / normal.y;
	CHECK(hit.Distance == doctest::Approx(expected).epsilon(0.01));
	CHECK(std::abs(glm::dot(hit.Point, normal) - 0.5f) < 0.02f);

	REQUIRE(world.ShapeCast(QueryShape3D::Capsule({ 0, 5, 0 }, { 0, 6, 0 }, 0.4f), { 0, -1, 0 }, 20.0f, hit));
	CHECK(NearVec(hit.Normal, normal));
	REQUIRE(world.Raycast({ 0, 5, 0 }, { 0, -1, 0 }, 20.0f, hit, PhysicsQueryFilter3D{}));
	CHECK(NearVec(hit.Normal, normal));
}

TEST_CASE("Physics3D queries: starting overlaps are distance 0 hits ahead of farther ones") {
	auto scene = Scene::CreateDetachedScene("Query start overlap");
	Entity inside = MakeBox(*scene, Vec3(0.0f), Vec3(2.0f));
	Entity farBox = MakeBox(*scene, { 0, 0, 6 });
	PhysicsWorld3D world;
	SyncWorld(*scene, world);

	// Moving away from the box it starts in still reports it (direction does not matter).
	for (const Vec3 direction : { Vec3(0, 0, 1), Vec3(0, 0, -1), Vec3(0, 1, 0) }) {
		CAPTURE(direction.y);
		CAPTURE(direction.z);
		RaycastHit3D hit;
		REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 0.2f, 0, 0 }, 0.5f), direction, 10.0f, hit));
		CHECK(hit.Entity == inside.GetHandle());
		CHECK(hit.Distance == 0.0f);
		CHECK(glm::length(hit.Normal) == doctest::Approx(1.0f).epsilon(0.01));
	}

	std::array<RaycastHit3D, 4> hits{};
	REQUIRE(world.ShapeCastAll(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 0, 1 }, 10.0f, hits) == 2);
	CHECK(hits[0].Entity == inside.GetHandle());
	CHECK(hits[0].Distance == 0.0f);
	CHECK(hits[1].Entity == farBox.GetHandle());
	CHECK(hits[1].Distance == doctest::Approx(5.0f).epsilon(0.01));

	// Ignoring the containing body exposes the farther one; a ray from inside a solid box hits it at 0.
	PhysicsQueryFilter3D filter;
	filter.IgnoreEntity = inside.GetHandle();
	RaycastHit3D hit;
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 0, 1 }, 10.0f, hit, filter));
	CHECK(hit.Entity == farBox.GetHandle());
	REQUIRE(world.Raycast(Vec3(0.0f), { 0, 0, 1 }, 10.0f, hit, PhysicsQueryFilter3D{}));
	CHECK(hit.Entity == inside.GetHandle());
	CHECK(hit.Distance == 0.0f);
}

TEST_CASE("Physics3D queries: multi-hit results are ordered, one per collider, and report overflow") {
	auto scene = Scene::CreateDetachedScene("Query ordering");
	std::vector<Entity> boxes;
	// Created far-to-near so the ordering cannot come from creation order.
	for (int i = 0; i < 5; ++i) boxes.push_back(MakeBox(*scene, { 0, 0, 10.0f - 2.0f * static_cast<float>(i) }));
	PhysicsWorld3D world;
	SyncWorld(*scene, world);

	std::array<RaycastHit3D, 8> all{};
	REQUIRE(world.RaycastAll({ 0, 0, -5 }, { 0, 0, 1 }, 50.0f, all) == 5);
	for (int i = 0; i < 5; ++i) {
		CAPTURE(i);
		CHECK(all[i].Entity == boxes[4 - i].GetHandle());
		// Entry faces only, one per box (no exit hits).
		CHECK(all[i].Distance == doctest::Approx(6.5f + 2.0f * static_cast<float>(i)).epsilon(0.01));
	}

	std::array<RaycastHit3D, 2> few{};
	CHECK(world.RaycastAll({ 0, 0, -5 }, { 0, 0, 1 }, 50.0f, few) == 5);
	CHECK(few[0].Entity == boxes[4].GetHandle());
	CHECK(few[1].Entity == boxes[3].GetHandle());
	CHECK(world.RaycastAll({ 0, 0, -5 }, { 0, 0, 1 }, 50.0f, std::span<RaycastHit3D>()) == 5);

	CHECK(world.ShapeCastAll(QueryShape3D::Sphere({ 0, 0, -5 }, 0.25f), { 0, 0, 1 }, 50.0f, few) == 5);
	CHECK(few[0].Entity == boxes[4].GetHandle());
	CHECK(few[0].Distance < few[1].Distance);

	std::array<EntityHandle, 2> overlaps{};
	CHECK(world.Overlap(QueryShape3D::Box({ 0, 0, 6 }, { 0.5f, 0.5f, 5.0f }), overlaps) == 5);
	CHECK(entt::to_integral(overlaps[0]) < entt::to_integral(overlaps[1]));
}

TEST_CASE("Physics3D queries: compound bodies return child colliders and filter by owner") {
	auto scene = Scene::CreateDetachedScene("Query compound");
	Entity owner = scene->CreateEmptyEntity();
	owner.AddComponent<Transform3DComponent>().Position = { 0, 0, 5 };
	owner.AddComponent<Rigidbody3DComponent>().Type = BodyType::Kinematic;
	owner.SetLayer(4);
	Entity front = MakeBox(*scene, { 0, 0, -1 });
	front.SetParent(owner);
	Entity back = scene->CreateEmptyEntity();
	back.AddComponent<Transform3DComponent>().Position = { 0, 0, 1 };
	back.AddComponent<SphereCollider3DComponent>().Radius = 0.5f;
	back.SetParent(owner);
	Entity other = MakeBox(*scene, { 0, 0, 10 });
	PhysicsWorld3D world;
	SyncWorld(*scene, world);
	REQUIRE(world.GetBodyCount() == 2);

	std::array<RaycastHit3D, 4> hits{};
	REQUIRE(world.RaycastAll(Vec3(0.0f), { 0, 0, 1 }, 20.0f, hits) == 3);
	CHECK(hits[0].Entity == front.GetHandle());
	CHECK(hits[1].Entity == back.GetHandle());
	CHECK(hits[2].Entity == other.GetHandle());
	REQUIRE(world.ShapeCastAll(QueryShape3D::Sphere(Vec3(0.0f), 0.2f), { 0, 0, 1 }, 20.0f, hits) == 3);
	CHECK(hits[0].Entity == front.GetHandle());
	CHECK(hits[1].Entity == back.GetHandle());

	PhysicsQueryFilter3D layer4;
	layer4.LayerMask = 4;
	CHECK(world.RaycastAll(Vec3(0.0f), { 0, 0, 1 }, 20.0f, hits, layer4) == 2);

	// Ignoring any collider entity of the compound skips the whole body.
	PhysicsQueryFilter3D ignoreChild;
	ignoreChild.IgnoreEntity = back.GetHandle();
	RaycastHit3D hit;
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.2f), { 0, 0, 1 }, 20.0f, hit, ignoreChild));
	CHECK(hit.Entity == other.GetHandle());

	std::array<EntityHandle, 4> overlaps{};
	REQUIRE(world.Overlap(QueryShape3D::Sphere({ 0, 0, 5 }, 2.0f), overlaps) == 2);
	CHECK(((overlaps[0] == front.GetHandle() && overlaps[1] == back.GetHandle())
		|| (overlaps[0] == back.GetHandle() && overlaps[1] == front.GetHandle())));
	CHECK(world.Overlap(QueryShape3D::Sphere({ 0, 0, 5 }, 2.0f), overlaps, ignoreChild) == 0);
}

TEST_CASE("Physics3D queries: overlaps by shape, triggers, mesh colliders and invalid input") {
	auto scene = Scene::CreateDetachedScene("Query overlaps");
	Entity solid = MakeBox(*scene, Vec3(0.0f));
	Entity trigger = MakeBox(*scene, { 3, 0, 0 });
	trigger.GetComponent<BoxCollider3DComponent>().IsTrigger = true;
	Entity plane = scene->CreateEmptyEntity();
	plane.AddComponent<Transform3DComponent>().Position = { 0, -3, 0 };
	plane.GetComponent<Transform3DComponent>().Scale = Vec3(20.0f);
	auto& mesh = plane.AddComponent<MeshCollider3DComponent>();
	mesh.UseMeshRenderer = false;
	mesh.Mesh = PrimitiveMeshType::Plane;
	PhysicsWorld3D world;
	SyncWorld(*scene, world);

	std::array<EntityHandle, 4> found{};
	CHECK(world.Overlap(QueryShape3D::Sphere({ 0.7f, 0, 0 }, 0.3f), found) == 1);
	CHECK(found[0] == solid.GetHandle());
	CHECK(world.Overlap(QueryShape3D::Sphere({ 1.0f, 0, 0 }, 0.3f), found) == 0);
	CHECK(world.Overlap(QueryShape3D::Box({ 1.5f, 0, 0 }, { 1.2f, 0.2f, 0.2f }), found) == 1);
	PhysicsQueryFilter3D withTriggers;
	withTriggers.IncludeTriggers = true;
	CHECK(world.Overlap(QueryShape3D::Box({ 1.5f, 0, 0 }, { 1.2f, 0.2f, 0.2f }), found, withTriggers) == 2);
	CHECK(world.Overlap(QueryShape3D::Capsule({ 0, -2, 0 }, { 0, 2, 0 }, 0.1f), found) == 1);
	// A capsule lying on the (double-sided) mesh plane, and casts reaching it from either side.
	CHECK(world.Overlap(QueryShape3D::Capsule({ 5, -3.05f, 0 }, { 6, -3.05f, 0 }, 0.1f), found) == 1);
	CHECK(found[0] == plane.GetHandle());
	RaycastHit3D hit;
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 5, 0, 0 }, 0.25f), { 0, -1, 0 }, 10.0f, hit));
	CHECK(hit.Entity == plane.GetHandle());
	CHECK(hit.Distance == doctest::Approx(2.75f).epsilon(0.01));
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 5, -6, 0 }, 0.25f), { 0, 1, 0 }, 10.0f, hit));
	CHECK(hit.Entity == plane.GetHandle());
	CHECK(hit.Distance == doctest::Approx(2.75f).epsilon(0.01));

	// Triggers are skipped by casts unless asked for.
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 3, 5, 0 }, 0.25f), { 0, -1, 0 }, 10.0f, hit));
	CHECK(hit.Entity == plane.GetHandle());
	REQUIRE(world.ShapeCast(QueryShape3D::Sphere({ 3, 5, 0 }, 0.25f), { 0, -1, 0 }, 10.0f, hit, withTriggers));
	CHECK(hit.Entity == trigger.GetHandle());

	const float nan = std::numeric_limits<float>::quiet_NaN();
	PhysicsQueryFilter3D none;
	none.LayerMask = 0;
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), Vec3(0.0f), 10.0f, hit));
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), -1.0f), { 0, 1, 0 }, 10.0f, hit));
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(nan), 0.5f), { 0, 1, 0 }, 10.0f, hit));
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 1, 0 }, nan, hit));
	CHECK_FALSE(world.ShapeCast(QueryShape3D::Sphere(Vec3(0.0f), 0.5f), { 0, 1, 0 }, 10.0f, hit, none));
	CHECK(world.Overlap(QueryShape3D::Box(Vec3(0.0f), { 1, 0, 1 }), found) == 0);
	CHECK(world.Overlap(QueryShape3D::Sphere(Vec3(0.0f), 1.0f), found, none) == 0);
	CHECK(world.RaycastAll(Vec3(nan), { 0, 1, 0 }, 10.0f, std::span<RaycastHit3D>()) == 0);
}

TEST_CASE("Physics3D: colliders of the same mesh keep their own entity, size and winding") {
	auto scene = Scene::CreateDetachedScene("Shared mesh shapes");
	std::vector<Entity> entities;
	const auto add = [&](float x, const Vec3& scale, bool convex) {
		Entity entity = scene->CreateEmptyEntity();
		auto& transform = entity.AddComponent<Transform3DComponent>();
		transform.Position = { x, 0, 0 };
		transform.Scale = scale;
		auto& mesh = entity.AddComponent<MeshCollider3DComponent>();
		mesh.UseMeshRenderer = false;
		mesh.Mesh = PrimitiveMeshType::Cube;
		mesh.Convex = convex;
		entities.push_back(entity);
	};
	for (const bool convex : { false, true }) {
		add(convex ? 30.0f : 0.0f, Vec3(1.0f), convex);
		add(convex ? 35.0f : 5.0f, Vec3(1.0f), convex);
		add(convex ? 40.0f : 10.0f, { 1.0f, 3.0f, 1.0f }, convex);
		add(convex ? 45.0f : 15.0f, { -1.0f, 3.0f, 1.0f }, convex);
	}
	// The second world copies every shape the first one built.
	for (int pass = 0; pass < 2; ++pass) {
		PhysicsWorld3D world;
		SyncWorld(*scene, world);
		for (Entity entity : entities) {
			const auto& transform = entity.GetComponent<Transform3DComponent>();
			RaycastHit3D hit;
			REQUIRE(world.Raycast(transform.Position + Vec3(0.1f, 10.0f, 0.1f), { 0, -1, 0 }, 20.0f, hit));
			CHECK(hit.Entity == entity.GetHandle());
			CHECK(hit.Point.y == doctest::Approx(transform.Scale.y * 0.5f).epsilon(0.01));
			CHECK(hit.Normal.y == doctest::Approx(1.0f).epsilon(0.01));
		}
	}
}
