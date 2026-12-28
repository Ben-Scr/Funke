#include <doctest/doctest.h>

#include "Components/General/Transform2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Core/Application.hpp"
#include "Physics/Box2DWorld.hpp"
#include "Physics/CompoundColliders2D.hpp"
#include "Physics/Physics2D.hpp"
#include "Physics/PhysicsSystem2D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Systems/TransformHierarchySystem.hpp"

#include <cmath>
#include <functional>
#include <utility>
#include <vector>

using namespace Funke;

namespace {
	class CompoundPhysicsApplication final : public Application {
	public:
		explicit CompoundPhysicsApplication(std::function<void(Scene&)> test) : m_Test(std::move(test)) {}
		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config = ApplicationConfig::Headless();
			config.EnablePhysics2D = true;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Compound Physics").WithoutDefaultCamera2D().SetAsStartupScene();
		}
		void Start() override {
			struct QuitOnExit { ~QuitOnExit() { Application::Quit(); } } quit;
			Scene* scene = SceneManager::GetActiveScene();
			REQUIRE(scene != nullptr);
			m_Test(*scene);
		}
	private:
		std::function<void(Scene&)> m_Test;
	};

	constexpr float k_Step = 1.0f / 60.0f;
	constexpr float k_Pi = 3.14159265358979f;

	int ShapeCount() { return PhysicsSystem2D::GetMainPhysicsWorld().GetResourceCounts().shapeCount; }
	int BodyCount() { return PhysicsSystem2D::GetMainPhysicsWorld().GetResourceCounts().bodyCount; }

	Entity MakeChild(Scene& scene, Entity parent, const char* name, Vec2 localPosition) {
		Entity child = scene.CreateEntity(name);
		child.SetParent(parent);
		child.GetComponent<Transform2DComponent>().SetPosition(localPosition);
		return child;
	}

	// A dynamic owner at the origin with a 1x1 box on itself and Compound Children on.
	Entity MakeOwner(Scene& scene, bool compound, Vec2 position = { 0.0f, 0.0f }) {
		Entity owner = scene.CreateEntity("Owner");
		owner.GetComponent<Transform2DComponent>().SetPosition(position);
		TransformHierarchySystem::Propagate(scene);
		auto& rigidbody = owner.AddComponent<Rigidbody2DComponent>();
		rigidbody.SetCompoundChildren(compound);
		owner.AddComponent<BoxCollider2DComponent>();
		return owner;
	}

	bool SameBody(const Collider2D& collider, const Rigidbody2DComponent& rigidbody) {
		return B2_ID_EQUALS(collider.m_BodyId, rigidbody.GetBodyHandle());
	}
}

TEST_CASE("A group edit commits compound mass and inertia before the next physics step")
{
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity owner = MakeOwner(scene, true);
		auto& body = owner.GetComponent<Rigidbody2DComponent>();
		body.SetGravityScale(0.0f);
		Entity group = MakeChild(scene, owner, "Group", { 0, 0 });
		Entity box = MakeChild(scene, group, "Box", { 2, 0 });
		box.AddComponent<BoxCollider2DComponent>().SetDensity(2.0f);
		MakeChild(scene, group, "Circle", { 0, 3 }).AddComponent<CircleCollider2DComponent>();
		MakeChild(scene, group, "Polygon", { -2, 0 }).AddComponent<PolygonCollider2DComponent>();
		PhysicsSystem2D physics;
		for (int i = 0; i < 120; ++i) physics.FixedUpdate(k_Step);
		REQUIRE_FALSE(body.IsAwake());
		const float before = body.GetMass();
		group.GetComponent<Transform2DComponent>().SetScale({ 2.0f, 2.0f });
		CompoundColliders2D::Refresh(scene);
		CHECK_FALSE(body.IsAwake());
		CHECK(body.GetMass() > before);
		const auto verifyMass = [&] {
			const auto mass = body.GetMass();
			const auto inertia = body.GetInertia();
			const auto center = body.GetLocalCenterOfMass();
			const bool pinned = body.IsMassOverridden();
			body.ResetMass();
			if (pinned) body.SetMass(mass);
			CHECK(body.GetMass() == mass);
			CHECK(body.GetInertia() == inertia);
			CHECK(body.GetLocalCenterOfMass().x == center.x);
			CHECK(body.GetLocalCenterOfMass().y == center.y);
		};
		verifyMass();
		body.SetMass(7.0f);
		group.GetComponent<Transform2DComponent>().SetPosition({ 1, 3 });
		CompoundColliders2D::Refresh(scene);
		CHECK(body.GetMass() == 7.0f);
		verifyMass();

		body.SetAngularVelocity(2.0f);
		const auto center = body.GetWorldCenterOfMass();
		const auto velocity = body.GetVelocity();
		group.GetComponent<Transform2DComponent>().SetPosition({ 3, 5 });
		CompoundColliders2D::Refresh(scene);
		const auto shift = body.GetWorldCenterOfMass() - center;
		CHECK(body.GetVelocity().x == doctest::Approx(velocity.x - 2.0f * shift.y));
		CHECK(body.GetVelocity().y == doctest::Approx(velocity.y + 2.0f * shift.x));
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Moving a compound group transfers child densities and restores immediate shape edits")
{
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity first = MakeOwner(scene, true);
		Entity second = MakeOwner(scene, true, { 10, 0 });
		Entity group = MakeChild(scene, first, "Group", { 0, 0 });
		Entity right = MakeChild(scene, group, "Right", { 2, 0 });
		right.AddComponent<BoxCollider2DComponent>().SetDensity(3.0f);
		MakeChild(scene, group, "Left", { -2, 0 }).AddComponent<BoxCollider2DComponent>();
		auto& a = first.GetComponent<Rigidbody2DComponent>();
		auto& b = second.GetComponent<Rigidbody2DComponent>();
		REQUIRE(a.GetMass() == doctest::Approx(5.0f));
		group.SetParent(second);
		CompoundColliders2D::Refresh(scene);
		CHECK(a.GetMass() == doctest::Approx(1.0f));
		CHECK(b.GetMass() == doctest::Approx(5.0f));
		CHECK(b.GetLocalCenterOfMass().x == doctest::Approx(0.8f));
		auto& box = right.GetComponent<BoxCollider2DComponent>();
		CHECK(SameBody(box, b));
		box.SetScale({ 2, 1 }, scene);
		CHECK(b.GetMass() == doctest::Approx(8.0f));
		b.SetCompoundChildren(false);
		CompoundColliders2D::Refresh(scene);
		CHECK(b.GetMass() == doctest::Approx(1.0f));
		CHECK_FALSE(box.IsCompoundPart());
		b.SetCompoundChildren(true);
		CompoundColliders2D::Refresh(scene);
		CHECK(b.GetMass() == doctest::Approx(8.0f));
		CHECK(SameBody(box, b));
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Compound ownership changes preserve the order of mass overrides and density edits") {
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity owner = MakeOwner(scene, false);
		auto& body = owner.GetComponent<Rigidbody2DComponent>();
		body.SetMass(7.0f);
		Entity child = MakeChild(scene, owner, "Box", { 3, 0 });
		auto& box = child.AddComponent<BoxCollider2DComponent>();
		box.SetScale({ 2, 1 }, scene);
		box.SetCenter({ 1, 0 }, scene);

		// Compare a batched attachment with the immediate path for this same shape.
		for (float density : { 1.0f, 4.0f }) {
			box.SetDensity(density);
			body.SetCompoundChildren(true);
			CompoundColliders2D::Rehome(scene, child.GetHandle());
			REQUIRE(SameBody(box, body));
			const auto mass = body.GetMass();
			const auto inertia = body.GetInertia();
			const auto center = body.GetLocalCenterOfMass();

			body.SetCompoundChildren(false);
			CompoundColliders2D::Refresh(scene);
			CHECK(body.GetMass() == 7.0f);
			CHECK_FALSE(box.IsCompoundPart());
			body.SetCompoundChildren(true);
			CompoundColliders2D::Refresh(scene);
			REQUIRE(SameBody(box, body));
			CHECK(body.IsMassOverridden());
			CHECK(body.GetMass() == mass);
			CHECK(body.GetInertia() == inertia);
			CHECK(body.GetLocalCenterOfMass().x == center.x);
			CHECK(body.GetLocalCenterOfMass().y == center.y);
			CHECK(box.GetDensity() == density);
			const auto hit = Physics2D::Raycast({ 4, 5 }, { 0, -1 }, 10);
			REQUIRE(hit.has_value());
			CHECK(hit->collider == child.GetHandle());
			CHECK(hit->point.y == doctest::Approx(0.5f));

			body.SetCompoundChildren(false);
			CompoundColliders2D::Refresh(scene);
		}
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Attaching a sensor to a spinning compound owner preserves its geometry and updates velocity") {
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity owner = MakeOwner(scene, false);
		auto& body = owner.GetComponent<Rigidbody2DComponent>();
		Entity child = MakeChild(scene, owner, "Sensor", { 2, 0 });
		auto& circle = child.AddComponent<CircleCollider2DComponent>();
		circle.SetRadius(1.25f, scene);
		circle.SetCenter({ 1, 0 }, scene);
		circle.SetFriction(0.75f);
		circle.SetDensity(2);
		circle.SetSensor(true, scene);
		body.SetAngularVelocity(2.5f);
		const auto before = body.GetWorldCenterOfMass();
		body.SetCompoundChildren(true);
		CompoundColliders2D::Refresh(scene);
		REQUIRE(SameBody(circle, body));
		CHECK(circle.IsSensor());
		CHECK(circle.GetRadius() == doctest::Approx(1.25f));
		CHECK(circle.GetFriction() == doctest::Approx(0.75f));
		CHECK(circle.GetDensity() == 2);
		const float partMass = k_Pi * 1.25f * 1.25f * 2;
		CHECK(body.GetMass() == doctest::Approx(1 + partMass));
		CHECK(body.GetLocalCenterOfMass().x == doctest::Approx(3 * partMass / (1 + partMass)));
		const auto shift = body.GetWorldCenterOfMass() - before;
		CHECK(body.GetVelocity().y == doctest::Approx(2.5f * shift.x));
		CHECK(body.GetAngularVelocity() == doctest::Approx(2.5f));
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Compound Children puts child colliders on the owner's body with their pose, mass and sensor")
{
	CompoundPhysicsApplication app([](Scene& scene) {
		const int bodies = BodyCount();
		Entity owner = MakeOwner(scene, true);
		auto& rigidbody = owner.GetComponent<Rigidbody2DComponent>();
		rigidbody.SetGravityScale(0.0f);

		Entity right = MakeChild(scene, owner, "Right", { 2.0f, 0.0f });
		auto& box = right.AddComponent<BoxCollider2DComponent>();
		// Rotated a quarter turn and scaled 2x: the circle's radius doubles, its offset turns with it.
		Entity top = MakeChild(scene, owner, "Top", { 0.0f, 3.0f });
		top.GetComponent<Transform2DComponent>().SetRotation(k_Pi * 0.5f);
		top.GetComponent<Transform2DComponent>().SetScale({ 2.0f, 2.0f });
		auto& circle = top.AddComponent<CircleCollider2DComponent>();
		circle.SetCenter({ 1.0f, 0.0f }, scene);
		Entity trigger = MakeChild(scene, owner, "Trigger", { -3.0f, 0.0f });
		auto& sensor = trigger.AddComponent<BoxCollider2DComponent>();
		sensor.SetSensor(true, scene);
		CompoundColliders2D::Refresh(scene);

		CHECK(BodyCount() == bodies + 1);
		REQUIRE(box.IsCompoundPart());
		REQUIRE(circle.IsCompoundPart());
		REQUIRE(sensor.IsCompoundPart());
		CHECK(SameBody(box, rigidbody));
		CHECK(SameBody(circle, rigidbody));
		CHECK(SameBody(sensor, rigidbody));
		CHECK(box.m_CompoundOwner == owner.GetHandle());
		CHECK(sensor.IsSensor());

		// Mass: 1 (own box) + 1 (child box) + 1 (the sensor box; Box2D sensors keep their density) + pi * 1^2
		// (circle of radius 0.5 * 2).
		const float expectedMass = 3.0f + k_Pi;
		CHECK(rigidbody.GetMass() == doctest::Approx(expectedMass).epsilon(0.01));
		// Offsets are meters, not scaled: the circle sits at (0, 3) + rotate90((1, 0)) = (0, 4).
		const Vec2 center = rigidbody.GetLocalCenterOfMass();
		CHECK(center.x == doctest::Approx((2.0f - 3.0f) / expectedMass).epsilon(0.01));
		CHECK(center.y == doctest::Approx(4.0f * k_Pi / expectedMass).epsilon(0.01));
		CHECK(circle.GetRadius() == doctest::Approx(1.0f));
		CHECK(circle.GetCenter().x == doctest::Approx(1.0f));
		CHECK(box.GetScale().x == doctest::Approx(1.0f));

		// A ray down onto the right box reports the owner's body and the child's collider.
		const auto hit = Physics2D::Raycast({ 2.0f, 10.0f }, { 0.0f, -1.0f }, 20.0f);
		REQUIRE(hit.has_value());
		CHECK(hit->entity == owner.GetHandle());
		CHECK(hit->collider == right.GetHandle());
		CHECK(hit->point.y == doctest::Approx(0.5f));
		const auto hitTop = Physics2D::Raycast({ 0.0f, 10.0f }, { 0.0f, -1.0f }, 20.0f);
		REQUIRE(hitTop.has_value());
		CHECK(hitTop->collider == top.GetHandle());
		CHECK(hitTop->point.y == doctest::Approx(5.0f));
		const auto hitOwn = Physics2D::Raycast({ 0.0f, -10.0f }, { 0.0f, 1.0f }, 20.0f);
		REQUIRE(hitOwn.has_value());
		CHECK(hitOwn->collider == owner.GetHandle());

		// The whole compound moves as one body.
		PhysicsSystem2D physics;
		rigidbody.SetVelocity({ 1.0f, 0.0f });
		for (int i = 0; i < 60; ++i) physics.FixedUpdate(k_Step);
		const auto moved = Physics2D::Raycast({ 2.0f + rigidbody.GetPosition().x, 10.0f }, { 0.0f, -1.0f }, 20.0f);
		REQUIRE(moved.has_value());
		CHECK(rigidbody.GetPosition().x > 0.5f);
		CHECK(moved->collider == right.GetHandle());
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Compound contacts name the owner body and the concrete child collider")
{
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity ground = scene.CreateEntity("Ground");
		ground.GetComponent<Transform2DComponent>().SetPosition({ 0.0f, -5.0f });
		ground.GetComponent<Transform2DComponent>().SetScale({ 20.0f, 1.0f });
		TransformHierarchySystem::Propagate(scene);
		auto& groundCollider = ground.AddComponent<BoxCollider2DComponent>();
		groundCollider.SetRegisterContacts(true);

		Entity owner = MakeOwner(scene, true, { 0.0f, 0.0f });
		Entity foot = MakeChild(scene, owner, "Foot", { 0.0f, -2.0f });
		foot.AddComponent<CircleCollider2DComponent>();

		std::vector<Collision2D> hits;
		groundCollider.OnCollisionEnter([&](const Collision2D& collision) { hits.push_back(collision); });

		PhysicsSystem2D physics;
		for (int i = 0; i < 120 && hits.empty(); ++i) physics.FixedUpdate(k_Step);
		REQUIRE(hits.size() == 1);
		const Collision2D& hit = hits.front();
		const bool groundIsA = hit.entityA == ground.GetHandle();
		CHECK((groundIsA ? hit.entityB : hit.entityA) == owner.GetHandle());
		CHECK((groundIsA ? hit.colliderB : hit.colliderA) == foot.GetHandle());
		CHECK((groundIsA ? hit.colliderA : hit.colliderB) == ground.GetHandle());
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Without Compound Children child colliders stay separate bodies and old scenes load unchanged")
{
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity owner = MakeOwner(scene, false);
		Entity child = MakeChild(scene, owner, "Child", { 2.0f, 0.0f });
		auto& box = child.AddComponent<BoxCollider2DComponent>();
		CompoundColliders2D::Refresh(scene);
		const auto& rigidbody = owner.GetComponent<Rigidbody2DComponent>();
		CHECK_FALSE(box.IsCompoundPart());
		CHECK_FALSE(SameBody(box, rigidbody));
		CHECK(box.IsValid());
		CHECK(rigidbody.GetMass() == doctest::Approx(1.0f).epsilon(0.01));

		// The key is written only when on, and a file without it loads with the flag off.
		Json::Value saved = SceneSerializer::SerializeComponent(scene, owner.GetHandle(), "Rigidbody2D");
		CHECK(saved.FindMember("compoundChildren") == nullptr);
		Entity loaded = scene.CreateEntity("Loaded");
		loaded.AddComponent<Rigidbody2DComponent>();
		REQUIRE(SceneSerializer::DeserializeComponent(scene, loaded.GetHandle(), "Rigidbody2D", saved));
		CHECK_FALSE(loaded.GetComponent<Rigidbody2DComponent>().GetCompoundChildren());

		owner.GetComponent<Rigidbody2DComponent>().SetCompoundChildren(true);
		saved = SceneSerializer::SerializeComponent(scene, owner.GetHandle(), "Rigidbody2D");
		CHECK(saved.FindMember("compoundChildren") != nullptr);
		Entity copy = scene.CreateEntity("Copy");
		copy.AddComponent<Rigidbody2DComponent>();
		REQUIRE(SceneSerializer::DeserializeComponent(scene, copy.GetHandle(), "Rigidbody2D", saved));
		CHECK(copy.GetComponent<Rigidbody2DComponent>().GetCompoundChildren());

		// Turning the flag on joins the existing child body; off again splits it.
		CompoundColliders2D::Refresh(scene);
		CHECK(box.IsCompoundPart());
		CHECK(SameBody(box, owner.GetComponent<Rigidbody2DComponent>()));
		owner.GetComponent<Rigidbody2DComponent>().SetCompoundChildren(false);
		CompoundColliders2D::Refresh(scene);
		CHECK_FALSE(box.IsCompoundPart());
		CHECK(box.IsValid());
		CHECK(owner.GetComponent<Rigidbody2DComponent>().GetMass() == doctest::Approx(1.0f).epsilon(0.01));
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Compound parts follow reparenting, scale, shape edits, own rigidbodies and removal")
{
	CompoundPhysicsApplication app([](Scene& scene) {
		Entity owner = MakeOwner(scene, true);
		auto& rigidbody = owner.GetComponent<Rigidbody2DComponent>();
		Entity child = MakeChild(scene, owner, "Child", { 2.0f, 0.0f });
		child.AddComponent<BoxCollider2DComponent>();
		Entity grandchild = MakeChild(scene, child, "Grandchild", { 0.0f, 2.0f });
		grandchild.AddComponent<PolygonCollider2DComponent>();
		CompoundColliders2D::Refresh(scene);
		const int shapes = ShapeCount();
		auto* box = &child.GetComponent<BoxCollider2DComponent>();
		auto& polygon = grandchild.GetComponent<PolygonCollider2DComponent>();
		REQUIRE(box->IsCompoundPart());
		REQUIRE(polygon.IsCompoundPart());
		CHECK(polygon.m_FramePosition.x == doctest::Approx(2.0f));
		CHECK(polygon.m_FramePosition.y == doctest::Approx(2.0f));
		const float massWithParts = rigidbody.GetMass();

		// Scaling the owner moves and grows the parts in its frame.
		owner.GetComponent<Transform2DComponent>().SetScale({ 2.0f, 2.0f });
		CompoundColliders2D::Refresh(scene);
		CHECK(box->m_FramePosition.x == doctest::Approx(4.0f));
		CHECK(box->GetScale().x == doctest::Approx(2.0f));
		CHECK(rigidbody.GetMass() > massWithParts);
		owner.GetComponent<Transform2DComponent>().SetScale({ 1.0f, 1.0f });
		CompoundColliders2D::Refresh(scene);
		CHECK(rigidbody.GetMass() == doctest::Approx(massWithParts).epsilon(0.01));

		// Shape edits rebuild the part in place.
		box->SetScale({ 2.0f, 1.0f }, scene);
		CHECK(rigidbody.GetMass() == doctest::Approx(massWithParts + 1.0f).epsilon(0.01));
		const auto edgeHit = Physics2D::Raycast({ 2.9f, 10.0f }, { 0.0f, -1.0f }, 20.0f);
		REQUIRE(edgeHit.has_value());
		CHECK(edgeHit->collider == child.GetHandle());
		box->SetScale({ 1.0f, 1.0f }, scene);

		// Reparented away from the owner: a separate static body, the owner loses the shapes.
		Entity outside = scene.CreateEntity("Outside");
		child.SetParent(outside);
		CompoundColliders2D::Refresh(scene);
		box = &child.GetComponent<BoxCollider2DComponent>();
		CHECK_FALSE(box->IsCompoundPart());
		CHECK_FALSE(polygon.IsCompoundPart());
		CHECK(box->IsValid());
		CHECK(rigidbody.GetMass() == doctest::Approx(1.0f).epsilon(0.01));
		child.SetParent(owner);
		CompoundColliders2D::Refresh(scene);
		CHECK(box->IsCompoundPart());
		CHECK(rigidbody.GetMass() == doctest::Approx(massWithParts).epsilon(0.01));
		CHECK(ShapeCount() == shapes);

		// A child with its own Rigidbody2D is its own body and collects nothing for the owner.
		auto& childBody = child.AddComponent<Rigidbody2DComponent>();
		CompoundColliders2D::Refresh(scene);
		CHECK_FALSE(box->IsCompoundPart());
		CHECK(SameBody(*box, childBody));
		CHECK_FALSE(polygon.IsCompoundPart());
		child.RemoveComponent<Rigidbody2DComponent>();
		CompoundColliders2D::Refresh(scene);
		CHECK(box->IsCompoundPart());
		CHECK(polygon.IsCompoundPart());
		CHECK(ShapeCount() == shapes);

		// Removing one collider removes just its shape and mass.
		grandchild.RemoveComponent<PolygonCollider2DComponent>();
		CHECK(ShapeCount() < shapes);
		CHECK(rigidbody.GetMass() == doctest::Approx(2.0f).epsilon(0.01));
		CHECK(rigidbody.IsValid());

		// Removing the owner's Rigidbody2D hands the child a static body of its own.
		owner.RemoveComponent<Rigidbody2DComponent>();
		CompoundColliders2D::Refresh(scene);
		CHECK_FALSE(box->IsCompoundPart());
		CHECK(box->IsValid());
		const auto hit = Physics2D::Raycast({ 2.0f, 10.0f }, { 0.0f, -1.0f }, 20.0f);
		REQUIRE(hit.has_value());
		CHECK(hit->entity == child.GetHandle());
		CHECK(hit->collider == child.GetHandle());

		// Destroying a part's entity leaves the owner intact.
		owner.AddComponent<Rigidbody2DComponent>().SetCompoundChildren(true);
		CompoundColliders2D::Refresh(scene);
		REQUIRE(box->IsCompoundPart());
		scene.DestroyEntity(child);
		CompoundColliders2D::Refresh(scene);
		CHECK(owner.GetComponent<Rigidbody2DComponent>().IsValid());
		CHECK(owner.GetComponent<Rigidbody2DComponent>().GetMass() == doctest::Approx(1.0f).epsilon(0.01));
	});
	CHECK(app.Run() == 0);
}
