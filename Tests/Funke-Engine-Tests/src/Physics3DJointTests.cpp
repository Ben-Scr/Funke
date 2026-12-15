#include <doctest/doctest.h>

#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <cmath>
#include <string>

using namespace Funke;

namespace {
	constexpr float k_Dt = 1.0f / 60.0f;

	Entity MakeBox(Scene& scene, const std::string& name, const Vec3& position, const Vec3& size, bool dynamic) {
		Entity entity = scene.CreateEmptyEntity();
		scene.GetRegistry().emplace_or_replace<NameComponent>(entity.GetHandle(), name);
		entity.AddComponent<Transform3DComponent>().Position = position;
		entity.AddComponent<BoxCollider3DComponent>().Size = size;
		if (dynamic) {
			auto& rb = entity.AddComponent<Rigidbody3DComponent>();
			rb.LinearDrag = 0.0f;
			rb.AngularDrag = 0.0f;
			rb.Interpolate = false;
		}
		return entity;
	}

	EntityHandle FindByName(Scene& scene, const std::string& name) {
		for (auto [entity, n] : scene.GetRegistry().view<NameComponent>().each()) {
			if (n.Name == name) return entity;
		}
		return entt::null;
	}

	void Run(Scene& scene, PhysicsWorld3D& world, int steps) {
		for (int i = 0; i < steps; ++i) {
			Transform3DHierarchySystem::Propagate(scene);
			world.Simulate(scene, k_Dt);
		}
	}

	Vec3 PositionOf(Entity entity) { return entity.GetComponent<Transform3DComponent>().Position; }

	// A 1 x 2 x 0.1 door at x = 0.5 hinged on its left edge (x = 0) around Y, attached to a static frame post.
	struct Door {
		Entity Frame;
		Entity Leaf;
	};

	Door MakeDoor(Scene& scene) {
		Door door{ MakeBox(scene, "Frame", { -0.3f, 0.0f, 0.0f }, { 0.1f, 2.0f, 0.1f }, false),
			MakeBox(scene, "Door", { 0.5f, 0.0f, 0.0f }, { 1.0f, 2.0f, 0.1f }, true) };
		auto& hinge = door.Leaf.AddComponent<HingeJoint3DComponent>();
		hinge.ConnectedBody = door.Frame.GetHandle();
		hinge.Anchor = { -0.5f, 0.0f, 0.0f };
		hinge.Axis = { 0.0f, 1.0f, 0.0f };
		return door;
	}

	// Spins the door around its hinge edge: angular velocity plus the matching velocity of its centre 0.5 m away.
	void SpinAroundHinge(PhysicsWorld3D& world, Entity leaf, float radiansPerSecond) {
		world.SetAngularVelocity(leaf.GetHandle(), { 0.0f, radiansPerSecond, 0.0f });
		world.SetLinearVelocity(leaf.GetHandle(), { 0.0f, 0.0f, -0.5f * radiansPerSecond });
	}

	// World position of the door's hinge edge, from its pose.
	Vec3 HingeEdge(Entity leaf) {
		return JointPointToWorld(leaf.GetComponent<Transform3DComponent>().WorldMatrix, { -0.5f, 0.0f, 0.0f });
	}
}

TEST_CASE("3D joints round-trip their settings and connected body through scene save/load") {
	auto scene = Scene::CreateDetachedScene("Joint3D RoundTrip");
	Door door = MakeDoor(*scene);
	auto& hinge = door.Leaf.GetComponent<HingeJoint3DComponent>();
	hinge.Axis = { 0.0f, 0.0f, 1.0f };
	hinge.EnableLimit = true;
	hinge.LowerAngle = -0.5f;
	hinge.UpperAngle = 1.25f;
	hinge.EnableMotor = true;
	hinge.MotorSpeed = 2.5f;
	hinge.MaxMotorTorque = 40.0f;
	hinge.CollideConnected = true;

	Entity bob = MakeBox(*scene, "Bob", { 3.0f, 0.0f, 0.0f }, Vec3(0.2f), true);
	auto& rope = bob.AddComponent<DistanceJoint3DComponent>();
	rope.ConnectedAnchor = { 3.0f, 4.0f, 0.5f };
	rope.AutoConfigureDistance = false;
	rope.MinDistance = 0.25f;
	rope.MaxDistance = 2.5f;
	rope.SpringFrequency = 3.0f;
	rope.SpringDamping = 0.5f;

	auto& glue = door.Frame.AddComponent<FixedJoint3DComponent>();
	glue.ConnectedBody = bob.GetHandle();
	glue.Anchor = { 0.1f, 0.2f, 0.3f };
	glue.AutoConfigureConnectedAnchor = false;
	glue.ConnectedAnchor = { -1.0f, 0.0f, 2.0f };

	const Json::Value saved = SceneSerializer::SerializeScene(*scene);
	auto loaded = Scene::CreateDetachedScene("Joint3D Loaded");
	REQUIRE(SceneSerializer::DeserializeScene(*loaded, saved));

	const EntityHandle frame = FindByName(*loaded, "Frame");
	const EntityHandle leaf = FindByName(*loaded, "Door");
	const EntityHandle loadedBob = FindByName(*loaded, "Bob");
	REQUIRE(frame != entt::null);
	REQUIRE(leaf != entt::null);
	REQUIRE(loadedBob != entt::null);

	const auto& h = loaded->GetComponent<HingeJoint3DComponent>(leaf);
	CHECK(h.ConnectedBody == frame);
	CHECK(h.Anchor.x == doctest::Approx(-0.5f));
	CHECK(h.Axis.z == doctest::Approx(1.0f));
	CHECK(h.EnableLimit);
	CHECK(h.LowerAngle == doctest::Approx(-0.5f));
	CHECK(h.UpperAngle == doctest::Approx(1.25f));
	CHECK(h.EnableMotor);
	CHECK(h.MotorSpeed == doctest::Approx(2.5f));
	CHECK(h.MaxMotorTorque == doctest::Approx(40.0f));
	CHECK(h.CollideConnected);

	const auto& d = loaded->GetComponent<DistanceJoint3DComponent>(loadedBob);
	CHECK(d.ConnectedBody == entt::null);
	CHECK_FALSE(d.AutoConfigureConnectedAnchor);
	CHECK(d.ConnectedAnchor.z == doctest::Approx(0.5f));
	CHECK_FALSE(d.AutoConfigureDistance);
	CHECK(d.MinDistance == doctest::Approx(0.25f));
	CHECK(d.MaxDistance == doctest::Approx(2.5f));
	CHECK(d.SpringFrequency == doctest::Approx(3.0f));
	CHECK(d.SpringDamping == doctest::Approx(0.5f));

	const auto& f = loaded->GetComponent<FixedJoint3DComponent>(frame);
	CHECK(f.ConnectedBody == loadedBob);
	CHECK(f.Anchor.z == doctest::Approx(0.3f));
	CHECK_FALSE(f.AutoConfigureConnectedAnchor);
	CHECK(f.ConnectedAnchor.x == doctest::Approx(-1.0f));

	// Missing keys fall back to the type defaults (Reset Component), not to the current values.
	Entity reset = loaded->CreateEmptyEntity();
	reset.AddComponent<Transform3DComponent>();
	reset.AddComponent<DistanceJoint3DComponent>().MinDistance = 9.0f;
	REQUIRE(SceneSerializer::DeserializeComponent(*loaded, reset.GetHandle(), "DistanceJoint3D", Json::Value::MakeObject()));
	CHECK(reset.GetComponent<DistanceJoint3DComponent>().MinDistance == doctest::Approx(0.0f));
	CHECK_FALSE(reset.GetComponent<DistanceJoint3DComponent>().AutoConfigureConnectedAnchor);
}

TEST_CASE("HingeJoint3D: a door swings around its hinge edge, stops at its limits and the motor drives it") {
	auto scene = Scene::CreateDetachedScene("Door Hinge");
	Door door = MakeDoor(*scene);
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f, -9.81f, 0.0f));
	Run(*scene, world, 1);
	REQUIRE(world.GetJointCount() == 1);
	JointState3D state;
	REQUIRE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));
	CHECK(state.Angle == doctest::Approx(0.0f).epsilon(0.01));

	SUBCASE("free swing keeps the edge on the axis and the door upright") {
		SpinAroundHinge(world, door.Leaf, 2.0f);
		Run(*scene, world, 30);
		REQUIRE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));
		CHECK(std::abs(state.Angle) == doctest::Approx(1.0f).epsilon(0.1));     // 2 rad/s for 0.5 s                        // it actually turned
		CHECK(glm::length(HingeEdge(door.Leaf)) < 0.02f);            // hinge edge stays at the origin
		CHECK(PositionOf(door.Leaf).y == doctest::Approx(0.0f).epsilon(0.02)); // gravity does not pull it off the hinge
	}

	SUBCASE("limits clamp the swing") {
		auto& hinge = door.Leaf.GetComponent<HingeJoint3DComponent>();
		hinge.EnableLimit = true;
		hinge.LowerAngle = -0.5f;
		hinge.UpperAngle = 0.5f;
		Run(*scene, world, 1);
		world.SetAngularVelocity(door.Leaf.GetHandle(), { 0.0f, 6.0f, 0.0f });
		Run(*scene, world, 60);
		REQUIRE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));
		CHECK(std::abs(state.Angle) <= 0.55f);
		CHECK(world.GetJointCount() == 1);                           // a live change, no rebuild needed
	}

	SUBCASE("velocity motor turns the door at MotorSpeed") {
		auto& hinge = door.Leaf.GetComponent<HingeJoint3DComponent>();
		hinge.EnableMotor = true;
		hinge.MotorSpeed = 1.0f;
		hinge.MaxMotorTorque = 500.0f;
		Run(*scene, world, 30);
		REQUIRE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));
		CHECK(state.AngularSpeed == doctest::Approx(1.0f).epsilon(0.05));
		CHECK(state.Angle == doctest::Approx(30.0f * k_Dt).epsilon(0.2));
	}
}

TEST_CASE("FixedJoint3D holds a body against gravity and glues two falling bodies together") {
	auto scene = Scene::CreateDetachedScene("Fixed Joint");
	Entity held = MakeBox(*scene, "Held", { 0.0f, 5.0f, 0.0f }, Vec3(1.0f), true);
	held.AddComponent<FixedJoint3DComponent>();                     // to the world
	Entity a = MakeBox(*scene, "A", { 5.0f, 5.0f, 0.0f }, Vec3(1.0f), true);
	Entity b = MakeBox(*scene, "B", { 6.5f, 5.0f, 0.0f }, Vec3(1.0f), true);
	b.AddComponent<FixedJoint3DComponent>().ConnectedBody = a.GetHandle();
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f, -9.81f, 0.0f));
	world.SetAngularVelocity(a.GetHandle(), { 0.0f, 0.0f, 1.5f });
	Run(*scene, world, 60);
	CHECK(world.GetJointCount() == 2);
	CHECK(PositionOf(held).y == doctest::Approx(5.0f).epsilon(0.01));
	JointState3D state;
	REQUIRE(world.GetJointState(held.GetHandle(), JointKind3D::Fixed, state));
	CHECK(state.ReactionForce.y == doctest::Approx(9.81f).epsilon(0.1));   // carries the 1 kg body's weight
	CHECK(PositionOf(a).y < 1.0f);                                         // the pair fell together
	CHECK(glm::distance(PositionOf(a), PositionOf(b)) == doctest::Approx(1.5f).epsilon(0.02));
}

TEST_CASE("DistanceJoint3D swings a rope pendulum within its length and a rope only stops at MaxDistance") {
	auto scene = Scene::CreateDetachedScene("Distance Joint");
	const Vec3 pivot{ 0.0f, 5.0f, 0.0f };
	Entity pendulum = MakeBox(*scene, "Pendulum", { 2.0f, 5.0f, 0.0f }, Vec3(0.2f), true);
	pendulum.AddComponent<DistanceJoint3DComponent>().ConnectedAnchor = pivot;       // world point, measured 2 m
	Entity drop = MakeBox(*scene, "Drop", { 10.0f, 4.0f, 0.0f }, Vec3(0.2f), true);
	auto& rope = drop.AddComponent<DistanceJoint3DComponent>();
	rope.ConnectedAnchor = { 10.0f, 5.0f, 0.0f };
	rope.AutoConfigureDistance = false;
	rope.MaxDistance = 2.0f;
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f, -9.81f, 0.0f));
	float maxStretch = 0.0f;
	for (int i = 0; i < 50; ++i) {
		Run(*scene, world, 1);
		maxStretch = std::max(maxStretch, glm::distance(PositionOf(pendulum), pivot));
	}
	CHECK(maxStretch < 2.03f);
	CHECK(PositionOf(pendulum).y < 4.0f);                                         // swung down
	JointState3D state;
	REQUIRE(world.GetJointState(pendulum.GetHandle(), JointKind3D::Distance, state));
	CHECK(state.CurrentDistance == doctest::Approx(2.0f).epsilon(0.02));
	CHECK(PositionOf(drop).y == doctest::Approx(3.0f).epsilon(0.02));             // fell 1 m slack, then held

	// A rod (Min = Max) keeps its length when pushed inwards.
	rope.MinDistance = 2.0f;
	Run(*scene, world, 1);
	world.SetLinearVelocity(drop.GetHandle(), { 0.0f, 8.0f, 0.0f });
	Run(*scene, world, 10);
	CHECK(glm::distance(PositionOf(drop), Vec3(10.0f, 5.0f, 0.0f)) == doctest::Approx(2.0f).epsilon(0.03));
}

TEST_CASE("3D joints rebuild after spawn, load and body recreation and report invalid partners instead of crashing") {
	auto scene = Scene::CreateDetachedScene("Joint Lifecycle");
	Door door = MakeDoor(*scene);
	PhysicsWorld3D world;
	world.SetGravity(Vec3(0.0f));
	Run(*scene, world, 1);
	REQUIRE(world.GetJointCount() == 1);
	JointState3D state;

	SUBCASE("spawn: a clone gets its own constraint") {
		const Json::Value value = SceneSerializer::SerializeEntityFull(*scene, door.Leaf.GetHandle());
		const EntityHandle clone = SceneSerializer::DeserializeEntityFromValue(*scene, value);
		REQUIRE(clone != entt::null);
		CHECK(scene->GetComponent<HingeJoint3DComponent>(clone).ConnectedBody == door.Frame.GetHandle());
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 2);
		CHECK(world.GetJointState(clone, JointKind3D::Hinge, state));
		scene->DestroyEntity(clone);
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 1);
	}

	SUBCASE("load: a scene loaded from JSON builds its joints in a fresh world") {
		const Json::Value saved = SceneSerializer::SerializeScene(*scene);
		auto loaded = Scene::CreateDetachedScene("Joint Lifecycle Loaded");
		REQUIRE(SceneSerializer::DeserializeScene(*loaded, saved));
		PhysicsWorld3D loadedWorld;
		loadedWorld.SetGravity(Vec3(0.0f));
		Run(*loaded, loadedWorld, 1);
		CHECK(loadedWorld.GetJointCount() == 1);
		const EntityHandle leaf = FindByName(*loaded, "Door");
		loadedWorld.SetAngularVelocity(leaf, { 0.0f, 2.0f, 0.0f });
		Run(*loaded, loadedWorld, 30);
		CHECK(glm::length(HingeEdge(loaded->GetEntity(leaf))) < 0.02f);
	}

	SUBCASE("body rebuild: resizing the door's collider recreates its body and the hinge follows") {
		door.Leaf.GetComponent<BoxCollider3DComponent>().Size = { 1.0f, 2.0f, 0.2f };
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 1);
		SpinAroundHinge(world, door.Leaf, 2.0f);
		Run(*scene, world, 30);
		REQUIRE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));
		CHECK(std::abs(state.Angle) == doctest::Approx(1.0f).epsilon(0.1));     // 2 rad/s for 0.5 s
		CHECK(glm::length(HingeEdge(door.Leaf)) < 0.02f);
	}

	SUBCASE("structural change: a new anchor rebuilds the constraint") {
		door.Leaf.GetComponent<HingeJoint3DComponent>().Anchor = { 0.5f, 0.0f, 0.0f };
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 1);
		REQUIRE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));
		CHECK(state.AnchorA.x == doctest::Approx(1.0f).epsilon(0.01));
	}

	SUBCASE("invalid partners deactivate the joint and recover") {
		auto& hinge = door.Leaf.GetComponent<HingeJoint3DComponent>();
		Entity loose = scene->CreateEmptyEntity();
		loose.AddComponent<Transform3DComponent>();                      // no body
		hinge.ConnectedBody = loose.GetHandle();
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 0);
		CHECK_FALSE(world.GetJointState(door.Leaf.GetHandle(), JointKind3D::Hinge, state));

		hinge.ConnectedBody = door.Leaf.GetHandle();                     // itself
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 0);

		hinge.ConnectedBody = door.Frame.GetHandle();
		door.Frame.SetEnabled(false);
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 0);
		door.Frame.SetEnabled(true);
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 1);
	}

	SUBCASE("destroying the connected body removes the constraint and keeps stepping") {
		door.Frame.Destroy();
		Run(*scene, world, 3);
		CHECK(world.GetJointCount() == 0);
		CHECK(scene->IsValid(door.Leaf.GetHandle()));
	}

	SUBCASE("removing the component or the joint's own body removes the constraint") {
		door.Leaf.RemoveComponent<HingeJoint3DComponent>();
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 0);
		door.Leaf.AddComponent<HingeJoint3DComponent>().ConnectedBody = door.Frame.GetHandle();
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 1);
		door.Leaf.Destroy();
		Run(*scene, world, 1);
		CHECK(world.GetJointCount() == 0);
	}

	Run(*scene, world, 5);
}

TEST_CASE("3D joints keep the jointed bodies from colliding unless Collide Connected is on") {
	for (const bool collide : { false, true }) {
		CAPTURE(collide);
		auto scene = Scene::CreateDetachedScene("Collide Connected");
		// Overlapping boxes: without the filter Jolt pushes them apart along the distance joint's free directions.
		Entity a = MakeBox(*scene, "A", { 0.0f, 0.0f, 0.0f }, Vec3(1.0f), true);
		Entity b = MakeBox(*scene, "B", { 0.5f, 0.0f, 0.0f }, Vec3(1.0f), true);
		auto& joint = b.AddComponent<DistanceJoint3DComponent>();
		joint.ConnectedBody = a.GetHandle();
		joint.MaxDistance = 5.0f;
		joint.AutoConfigureDistance = false;
		joint.CollideConnected = collide;
		PhysicsWorld3D world;
		world.SetGravity(Vec3(0.0f));
		Run(*scene, world, 30);
		const float separation = glm::distance(PositionOf(a), PositionOf(b));
		if (collide) CHECK(separation > 0.9f);
		else CHECK(separation == doctest::Approx(0.5f).epsilon(0.01));
	}
}
