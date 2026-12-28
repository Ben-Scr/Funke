#include <doctest/doctest.h>

#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Core/Application.hpp"
#include "Physics/Physics2D.hpp"
#include "Physics/PhysicsSystem2D.hpp"
#include "Physics3D/PhysicsSystem3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <array>
#include <functional>
#include <utility>
#include <vector>

using namespace Funke;

namespace {
	class PhysicsBatchApplication final : public Application {
	public:
		explicit PhysicsBatchApplication(std::function<void(Scene&)> test) : m_Test(std::move(test)) {}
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
			SceneManager::RegisterScene("Physics Batch").WithoutDefaultCamera2D().SetAsStartupScene();
		}
		void Start() override {
			struct Restore {
				~Restore() {
					ScriptEngine::SetScene(nullptr);
					Application::SetIsPlaying(false);
					Application::Quit();
				}
			} restore;
			Scene* scene = SceneManager::GetActiveScene();
			REQUIRE(scene != nullptr);
			ScriptEngine::SetScene(scene);
			m_Test(*scene);
		}
	private:
		std::function<void(Scene&)> m_Test;
	};
}

TEST_CASE("Ordered Rigidbody2D teleports keep the broad phase shallow and immediately queryable") {
	PhysicsBatchApplication app([](Scene& scene) {
		Application::SetIsPlaying(false);
		PhysicsSystem2D physics;
		std::vector<Entity> bodies;
		for (int i = 0; i < 2048; ++i) {
			auto entity = scene.CreateEntity("Box");
			entity.GetComponent<Transform2DComponent>().SetPosition({ 2.0f * i, 0.0f });
			entity.AddComponent<Rigidbody2DComponent>().SetGravityScale(0.0f);
			entity.AddComponent<BoxCollider2DComponent>();
			bodies.push_back(entity);
		}
		for (int i = 0; i < 120; ++i) physics.FixedUpdate(1.0f / 60);
		const auto& world = PhysicsSystem2D::GetMainPhysicsWorld();
		const int initialHeight = world.GetResourceCounts().treeHeight;
		REQUIRE(initialHeight > 0);
		for (int tick = 1; tick <= 15; ++tick) {
			for (int i = 0; i < 2048; ++i)
				bodies[i].GetComponent<Transform2DComponent>().SetPosition({ 2.0f * i, float(tick & 1) });
			physics.Update();
		}
		// Check the index structure instead of depending on host timing.
		CHECK(world.GetResourceCounts().treeHeight < 4 * initialHeight);
		for (int i = 0; i < 2048; ++i) {
			const auto hit = Physics2D::Raycast({ 2.0f * i, 2.0f }, { 0, -1 }, 1.0f);
			REQUIRE(hit);
			CHECK(hit->entity == bodies[i].GetHandle());
			CHECK(hit->scene == &scene);
			CHECK_FALSE(bodies[i].GetComponent<Rigidbody2DComponent>().IsAwake());
		}
		physics.FixedUpdate(1.0f / 60);
		CHECK(world.GetResourceCounts().contactCount == 0);
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Collider2D contact event bindings toggle registerContacts on live colliders") {
	PhysicsBatchApplication app([](Scene& scene) {
		Application::SetIsPlaying(false);
		PhysicsSystem2D physics;
		Entity boxEntity = scene.CreateEntity("Box");
		auto& box = boxEntity.AddComponent<BoxCollider2DComponent>();
		boxEntity.AddComponent<Rigidbody2DComponent>().SetGravityScale(0.0f);
		Entity circleEntity = scene.CreateEntity("Circle");
		auto& circle = circleEntity.AddComponent<CircleCollider2DComponent>();
		Entity plain = scene.CreateEntity("No collider");
		REQUIRE_FALSE(box.CanRegisterContacts());

		NativeBindings bindings{};
		ScriptBindings::PopulateNativeBindings(bindings);
		REQUIRE(bindings.Collider2D_GetContactEvents != nullptr);
		REQUIRE(bindings.Collider2D_SetContactEvents != nullptr);

		const uint64_t boxId = scene.GetEntityPersistentID(boxEntity.GetHandle());
		const uint64_t circleId = scene.GetEntityPersistentID(circleEntity.GetHandle());
		const uint64_t plainId = scene.GetEntityPersistentID(plain.GetHandle());
		constexpr int k_Box = 0, k_Circle = 1;

		CHECK(bindings.Collider2D_GetContactEvents(boxId, k_Box) == 0);
		bindings.Collider2D_SetContactEvents(boxId, k_Box, 1);
		CHECK(bindings.Collider2D_GetContactEvents(boxId, k_Box) == 1);
		CHECK(box.CanRegisterContacts());
		CHECK_FALSE(circle.CanRegisterContacts());

		bindings.Collider2D_SetContactEvents(circleId, k_Circle, 1);
		CHECK(circle.CanRegisterContacts());
		// Toggling the sensor rebuilds the shape; the flag must survive the rebuild.
		circle.SetSensor(true, scene);
		circle.SetSensor(false, scene);
		CHECK(circle.CanRegisterContacts());
		bindings.Collider2D_SetContactEvents(boxId, k_Box, 0);
		CHECK(bindings.Collider2D_GetContactEvents(boxId, k_Box) == 0);
		CHECK_FALSE(box.CanRegisterContacts());

		// The kind must match the attached collider; missing entities and colliders read as off and ignore writes.
		CHECK(bindings.Collider2D_GetContactEvents(circleId, k_Box) == 0);
		bindings.Collider2D_SetContactEvents(plainId, k_Box, 1);
		CHECK(bindings.Collider2D_GetContactEvents(plainId, k_Box) == 0);
		CHECK(bindings.Collider2D_GetContactEvents(0, k_Box) == 0);
		bindings.Collider2D_SetContactEvents(0, k_Circle, 1);
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Rigidbody2D batch bindings read and drive many bodies in one call") {
	PhysicsBatchApplication app([](Scene& scene) {
		Application::SetIsPlaying(false);
		PhysicsSystem2D physics;
		Entity a = scene.CreateEntity("A");
		a.GetComponent<Transform2DComponent>().SetPosition({ 1.0f, 2.0f });
		a.AddComponent<CircleCollider2DComponent>();
		auto& bodyA = a.AddComponent<Rigidbody2DComponent>();
		Entity b = scene.CreateEntity("B");
		b.GetComponent<Transform2DComponent>().SetPosition({ -3.0f, 4.0f });
		b.AddComponent<CircleCollider2DComponent>();
		auto& bodyB = b.AddComponent<Rigidbody2DComponent>();
		bodyA.SetGravityScale(0.0f);
		bodyB.SetGravityScale(0.0f);
		Entity plain = scene.CreateEntity("No body");
		REQUIRE(bodyA.IsValid());
		REQUIRE(bodyB.IsValid());

		NativeBindings bindings{};
		ScriptBindings::PopulateNativeBindings(bindings);
		REQUIRE(bindings.Rigidbody2D_ReadBatch != nullptr);
		REQUIRE(bindings.Rigidbody2D_WriteBatch != nullptr);

		const std::array<uint64_t, 4> ids = { scene.GetEntityPersistentID(a.GetHandle()), 0,
			scene.GetEntityPersistentID(plain.GetHandle()), scene.GetEntityPersistentID(b.GetHandle()) };
		const std::array<float, 8> velocities = { 1.5f, -2.0f, 9.0f, 9.0f, 9.0f, 9.0f, -4.0f, 0.5f };
		CHECK(bindings.Rigidbody2D_WriteBatch(ids.data(), 4, 0, velocities.data(), 1) == 2);
		CHECK(bodyA.GetVelocity().x == doctest::Approx(1.5f));
		CHECK(bodyA.GetVelocity().y == doctest::Approx(-2.0f));
		CHECK(bodyB.GetVelocity().x == doctest::Approx(-4.0f));
		CHECK(bodyB.GetVelocity().y == doctest::Approx(0.5f));

		std::array<float, 8> read{};
		std::array<float, 8> positions{};
		read.fill(7.0f);
		positions.fill(7.0f);
		CHECK(bindings.Rigidbody2D_ReadBatch(ids.data(), 4, nullptr, read.data()) == 2);
		CHECK(read[0] == doctest::Approx(1.5f));
		CHECK(read[1] == doctest::Approx(-2.0f));
		// Ids without a live body read zero.
		CHECK(read[2] == 0.0f);
		CHECK(read[5] == 0.0f);
		CHECK(read[6] == doctest::Approx(-4.0f));
		CHECK(read[7] == doctest::Approx(0.5f));

		// Both outputs in one pass.
		read.fill(7.0f);
		CHECK(bindings.Rigidbody2D_ReadBatch(ids.data(), 4, positions.data(), read.data()) == 2);
		CHECK(positions[0] == doctest::Approx(1.0f));
		CHECK(positions[1] == doctest::Approx(2.0f));
		CHECK(positions[2] == 0.0f);
		CHECK(positions[6] == doctest::Approx(-3.0f));
		CHECK(positions[7] == doctest::Approx(4.0f));
		CHECK(read[6] == doctest::Approx(-4.0f));

		// Impulses change velocity by impulse / mass.
		const float massA = bodyA.GetMass();
		REQUIRE(massA > 0.0f);
		const std::array<float, 8> impulses = { massA, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
		CHECK(bindings.Rigidbody2D_WriteBatch(ids.data(), 4, 1, impulses.data(), 1) == 2);
		CHECK(bodyA.GetVelocity().x == doctest::Approx(2.5f));
		CHECK(bodyB.GetVelocity().x == doctest::Approx(-4.0f));

		// Forces act over the next step.
		const std::array<float, 8> forces = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 60.0f * bodyB.GetMass() };
		CHECK(bindings.Rigidbody2D_WriteBatch(ids.data(), 4, 2, forces.data(), 1) == 2);
		physics.FixedUpdate(1.0f / 60.0f);
		CHECK(bodyB.GetVelocity().y == doctest::Approx(1.5f).epsilon(0.02));

		CHECK(bindings.Rigidbody2D_ReadBatch(ids.data(), 4, nullptr, nullptr) == 0);
		CHECK(bindings.Rigidbody2D_WriteBatch(ids.data(), 4, 3, velocities.data(), 1) == 0);
		CHECK(bindings.Rigidbody2D_ReadBatch(nullptr, 4, positions.data(), read.data()) == 0);
		CHECK(bindings.Rigidbody2D_ReadBatch(ids.data(), 0, positions.data(), read.data()) == 0);
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Rigidbody3D scalar and batch calls skip disabled owners even before the next step") {
	PhysicsBatchApplication app([](Scene& scene) {
		Application::SetIsPlaying(true);
		NativeBindings bindings{};
		ScriptBindings::PopulateNativeBindings(bindings);
		auto spawn = [&] {
			Entity entity = scene.CreateEmptyEntity();
			entity.AddComponent<Transform3DComponent>();
			entity.AddComponent<Rigidbody3DComponent>();
			return entity;
		};
		auto first = spawn();
		const auto id = scene.GetEntityPersistentID(first.GetHandle());
		bindings.Rigidbody3D_SetVelocity(id, 0, 1, 2, 3);
		first.SetEnabled(false);
		float x = 1, y = 1, z = 1;
		bindings.Rigidbody3D_GetVelocity(id, 0, &x, &y, &z);
		CHECK(x == 0);
		CHECK(y == 0);
		CHECK(z == 0);
		bindings.Rigidbody3D_SetVelocity(id, 0, 7, 8, 9);
		bindings.Rigidbody3D_AddForce(id, 0, static_cast<int>(ForceMode3D::VelocityChange), 3, 0, 0, 0, 0, 0);
		first.SetEnabled(true);
		bindings.Rigidbody3D_GetVelocity(id, 0, &x, &y, &z);
		CHECK(x == doctest::Approx(1));
		first.SetEnabled(false);
		auto second = spawn();
		const uint64_t ids[] = { id, scene.GetEntityPersistentID(second.GetHandle()) };
		const float velocities[] = { 2, 0, 0, 4, 0, 0 };
		CHECK(bindings.Rigidbody3D_WriteBatch(ids, 2, 0, 0, velocities) == 1);
		float read[6]{};
		CHECK(bindings.Rigidbody3D_ReadBatch(ids, 2, nullptr, read, nullptr) == 1);
		CHECK(read[0] == 0);
		CHECK(read[3] == doctest::Approx(4));
		first.SetEnabled(true);
		CHECK(bindings.Rigidbody3D_WriteBatch(ids, 2, 0, 0, velocities) == 2);
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Rigidbody3D batch bindings read and drive many bodies in one call") {
	PhysicsBatchApplication app([](Scene& scene) {
		Application::SetIsPlaying(true);
		std::vector<Entity> bodies;
		for (int i = 0; i < 3; ++i) {
			bodies.push_back(scene.CreateEmptyEntity());
			bodies[i].AddComponent<Transform3DComponent>().Position = { static_cast<float>(i) * 3.0f, 5.0f, 1.0f };
			bodies[i].AddComponent<BoxCollider3DComponent>();
			bodies[i].AddComponent<Rigidbody3DComponent>().GravityScale = 0.0f;
		}
		Entity plain = scene.CreateEmptyEntity();
		plain.AddComponent<Transform3DComponent>();

		// Bodies start from the world matrices, which the transform pass fills every frame.
		Transform3DHierarchySystem::Propagate(scene);
		PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(scene);
		REQUIRE(world != nullptr);
		NativeBindings bindings{};
		ScriptBindings::PopulateNativeBindings(bindings);
		REQUIRE(bindings.Rigidbody3D_ReadBatch != nullptr);
		REQUIRE(bindings.Rigidbody3D_WriteBatch != nullptr);

		const std::array<uint64_t, 5> ids = { scene.GetEntityPersistentID(bodies[0].GetHandle()), 0,
			scene.GetEntityPersistentID(plain.GetHandle()), scene.GetEntityPersistentID(bodies[1].GetHandle()),
			scene.GetEntityPersistentID(bodies[2].GetHandle()) };
		const std::array<float, 15> velocities = { 1, 2, 3, 9, 9, 9, 9, 9, 9, 4, 5, 6, -1, 0, 2 };
		// The first write creates the bodies (one sync for the whole batch).
		CHECK(bindings.Rigidbody3D_WriteBatch(ids.data(), 5, 0, 0, velocities.data()) == 3);
		CHECK(world->GetBodyCount() == 3);
		CHECK(world->GetLinearVelocity(bodies[1].GetHandle()).y == doctest::Approx(5.0f));

		std::array<float, 15> read{};
		std::array<float, 15> positions{};
		read.fill(7.0f);
		CHECK(bindings.Rigidbody3D_ReadBatch(ids.data(), 5, nullptr, read.data(), nullptr) == 3);
		CHECK(read[0] == doctest::Approx(1.0f));
		CHECK(read[2] == doctest::Approx(3.0f));
		CHECK(read[3] == 0.0f);
		CHECK(read[8] == 0.0f);
		CHECK(read[10] == doctest::Approx(5.0f));
		CHECK(read[14] == doctest::Approx(2.0f));

		CHECK(bindings.Rigidbody3D_ReadBatch(ids.data(), 5, positions.data(), nullptr, nullptr) == 3);
		CHECK(positions[0] == doctest::Approx(0.0f));
		CHECK(positions[1] == doctest::Approx(5.0f));
		CHECK(positions[9] == doctest::Approx(3.0f));
		CHECK(positions[12] == doctest::Approx(6.0f));
		CHECK(positions[14] == doctest::Approx(1.0f));

		const std::array<float, 15> spins = { 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0 };
		CHECK(bindings.Rigidbody3D_WriteBatch(ids.data(), 5, 1, 0, spins.data()) == 3);
		// All three outputs in one pass.
		std::array<float, 15> linear{};
		CHECK(bindings.Rigidbody3D_ReadBatch(ids.data(), 5, positions.data(), linear.data(), read.data()) == 3);
		CHECK(read[1] == doctest::Approx(1.0f));
		CHECK(read[11] == doctest::Approx(2.0f));
		CHECK(linear[10] == doctest::Approx(5.0f));
		CHECK(positions[12] == doctest::Approx(6.0f));

		// VelocityChange adds the value to the velocity whatever the mass.
		const std::array<float, 15> kicks = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 };
		CHECK(bindings.Rigidbody3D_WriteBatch(ids.data(), 5, 2, static_cast<int>(ForceMode3D::VelocityChange), kicks.data()) == 3);
		CHECK(world->GetLinearVelocity(bodies[1].GetHandle()).y == doctest::Approx(6.0f));

		CHECK(bindings.Rigidbody3D_WriteBatch(ids.data(), 5, 2, 7, kicks.data()) == 0);
		CHECK(bindings.Rigidbody3D_ReadBatch(ids.data(), 5, nullptr, nullptr, nullptr) == 0);
		CHECK(bindings.Rigidbody3D_WriteBatch(ids.data(), 5, 3, 0, kicks.data()) == 0);
	});
	CHECK(app.Run() == 0);
}
