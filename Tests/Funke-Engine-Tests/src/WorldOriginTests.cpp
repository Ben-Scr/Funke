#include <doctest/doctest.h>

#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Components/Physics3D/Joint3DComponents.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Physics3D/PhysicsSystem3D.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/WorldOrigin.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

using namespace Funke;

namespace {
	// Two powers of two keep every coordinate of the test exact on both sides of the shift.
	const glm::dvec3 k_Far{ 65536.0, 0.0, -32768.0 };

	Entity At(Scene& scene, const Vec3& nearPosition) {
		Entity entity = scene.CreateEmptyEntity();
		entity.AddComponent<Transform3DComponent>().Position = Vec3(k_Far + glm::dvec3(nearPosition));
		return entity;
	}

	Entity Floor(Scene& scene, float x) {
		Entity floor = At(scene, { x, -0.5f, 0.0f });
		floor.GetComponent<Transform3DComponent>().Scale = { 20.0f, 1.0f, 20.0f };
		floor.AddComponent<BoxCollider3DComponent>();
		return floor;
	}

	Entity Body(Scene& scene, const Vec3& nearPosition, float gravityScale) {
		Entity body = At(scene, nearPosition);
		body.AddComponent<BoxCollider3DComponent>();
		auto& rigidbody = body.AddComponent<Rigidbody3DComponent>();
		rigidbody.GravityScale = gravityScale;
		rigidbody.LinearDrag = 0.0f;
		return body;
	}

	Vec3 PositionOf(Entity entity) { return entity.GetComponent<Transform3DComponent>().GetWorldPosition(); }

	void CheckNear(const Vec3& actual, const Vec3& expected, float tolerance = 0.01f) {
		for (int axis = 0; axis < 3; ++axis) CHECK(std::abs(actual[axis] - expected[axis]) <= tolerance);
	}

	struct PlayModeApplication final : Application {
		explicit PlayModeApplication(std::function<void(Scene&)> test) : Test(std::move(test)) {}
		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config = ApplicationConfig::Headless();
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Main").WithoutDefaultCamera2D().SetAsStartupScene();
			SceneManager::RegisterScene("Chunk").WithoutDefaultCamera2D();
		}
		void Start() override {
			struct Restore {
				~Restore() {
					ScriptEngine::SetScene(nullptr);
					WorldOrigin::Reset();
					Application::SetIsPlaying(false);
					Application::Quit();
				}
			} restore;
			Scene* scene = SceneManager::GetActiveScene();
			REQUIRE(scene != nullptr);
			ScriptEngine::SetScene(scene);
			Application::SetIsPlaying(true);
			Test(*scene);
		}
		std::function<void(Scene&)> Test;
	};
}

TEST_CASE("Moving the world origin changes no velocity, contact, joint, sleep state or drawn pose") {
	PlayModeApplication app([](Scene& scene) {
		Floor(scene, 0.0f);
		Entity resting = Body(scene, { -4.0f, 0.5f, 0.0f }, 1.0f);
		Entity flying = Body(scene, { 0.0f, 6.0f, 0.0f }, 0.0f);
		Entity hanging = Body(scene, { 4.0f, 3.0f, 0.0f }, 1.0f);
		auto& rope = hanging.AddComponent<DistanceJoint3DComponent>();
		rope.ConnectedAnchor = Vec3(k_Far + glm::dvec3(4.0, 5.0, 0.0));
		rope.AutoConfigureDistance = false;
		rope.MinDistance = 0.0f;
		rope.MaxDistance = 2.0f;
		Entity glued = Body(scene, { 7.0f, 3.0f, 0.0f }, 1.0f);
		glued.AddComponent<FixedJoint3DComponent>();
		Entity player = At(scene, { -7.0f, 0.1f, 3.0f });
		player.AddComponent<CharacterController3DComponent>();
		Entity child = scene.CreateEmptyEntity();
		child.AddComponent<Transform3DComponent>().Position = { 0.0f, 1.0f, 0.0f };
		child.SetParent(flying);

		PhysicsSystem3D::FixedUpdateLoadedScenes();
		PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(scene, false);
		REQUIRE(world != nullptr);
		world->SetLinearVelocity(flying.GetHandle(), { 2.0f, 0.0f, 0.0f });
		for (int i = 0; i < 200; ++i) PhysicsSystem3D::FixedUpdateLoadedScenes();
		REQUIRE(world->IsSleeping(resting.GetHandle()));
		REQUIRE(player.GetComponent<CharacterController3DComponent>().IsGrounded);
		// A drawn pose between two steps, as at any frame.
		world->Present(scene, 0.5f);
		Transform3DHierarchySystem::Propagate(scene);

		const std::vector<Entity> all{ resting, flying, hanging, glued, player, child };
		std::vector<Vec3> before;
		for (Entity entity : all) before.push_back(PositionOf(entity));
		int contactsBefore = 0;
		world->ForEachActiveContact([&](const Vec3&, const Vec3&, bool) { ++contactsBefore; });

		REQUIRE(WorldOrigin::Request(k_Far));
		CHECK((WorldOrigin::Get() == glm::dvec3(0.0)));   // not before the frame's safe point
		REQUIRE(WorldOrigin::ApplyPending());
		CHECK((WorldOrigin::Get() == k_Far));

		for (size_t i = 0; i < all.size(); ++i) CheckNear(PositionOf(all[i]), Vec3(glm::dvec3(before[i]) - k_Far));
		CheckNear(child.GetComponent<Transform3DComponent>().Position, { 0.0f, 1.0f, 0.0f }, 0.0f);
		CHECK(world->IsSleeping(resting.GetHandle()));
		CHECK(world->GetLinearVelocity(flying.GetHandle()).x == doctest::Approx(2.0f).epsilon(0.001));
		int contactsAfter = 0;
		world->ForEachActiveContact([&](const Vec3& point, const Vec3&, bool) {
			++contactsAfter;
			CHECK(std::abs(point.x) < 20.0f);
		});
		CHECK(contactsAfter == contactsBefore);

		// The same drawn pose again, then the next steps: nobody jumps, falls, wakes or strains a joint.
		const Vec3 drawn = PositionOf(flying);
		world->Present(scene, 0.5f);
		CheckNear(PositionOf(flying), drawn);
		const float dt = Time::GetUnscaledFixedDeltaTime();
		for (int i = 0; i < 10; ++i) {
			PhysicsSystem3D::FixedUpdateLoadedScenes();
			CHECK(player.GetComponent<CharacterController3DComponent>().IsGrounded);
			CHECK(world->IsSleeping(resting.GetHandle()));
		}
		CHECK(world->GetPosition(flying.GetHandle()).x - drawn.x == doctest::Approx(2.0f * dt * 10.5f).epsilon(0.05));
		CheckNear(PositionOf(hanging), { 4.0f, 3.0f, 0.0f }, 0.05f);
		CheckNear(PositionOf(glued), { 7.0f, 3.0f, 0.0f }, 0.05f);
		CHECK(world->GetJointCount() == 2);
		RaycastHit3D hit;
		CHECK(world->Raycast({ -4.0f, 5.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 10.0f, hit));
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Slow motion stays exact at every distance the precision investigation measured") {
	PlayModeApplication app([](Scene& scene) {
		// Content authored on whole units, which a float still holds at ten million.
		const float distances[] = { 1'000.0f, 10'000.0f, 100'000.0f, 1'000'000.0f, 10'000'000.0f };
		for (const float distance : distances) {
			Entity slow = scene.CreateEmptyEntity();
			slow.AddComponent<Transform3DComponent>().Position = Vec3(glm::dvec3(distance, 5.0, 0.0) - WorldOrigin::Get());
			slow.AddComponent<BoxCollider3DComponent>();
			auto& rigidbody = slow.AddComponent<Rigidbody3DComponent>();
			rigidbody.GravityScale = 0.0f;
			rigidbody.LinearDrag = 0.0f;
			PhysicsSystem3D::FixedUpdateLoadedScenes();
			REQUIRE(WorldOrigin::Request({ distance, 0.0, 0.0 }));
			REQUIRE(WorldOrigin::ApplyPending());
			PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(scene, false);
			REQUIRE(world != nullptr);
			// Without the shift a step of 0.2 mm vanishes from 10,000 units on.
			world->SetLinearVelocity(slow.GetHandle(), { 0.01f, 0.0f, 0.0f });
			for (int i = 0; i < 10; ++i) PhysicsSystem3D::FixedUpdateLoadedScenes();
			const double moved = WorldOrigin::ToGlobal(world->GetPosition(slow.GetHandle())).x - distance;
			CHECK(moved == doctest::Approx(0.1 * Time::GetUnscaledFixedDeltaTime()).epsilon(0.02));
			scene.DestroyEntity(slow);
		}
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Scenes loaded after a shift join the moved coordinates") {
	PlayModeApplication app([](Scene& scene) {
		Entity marker = At(scene, { 1.0f, 0.0f, 0.0f });
		REQUIRE(WorldOrigin::Request(k_Far));
		REQUIRE(WorldOrigin::ApplyPending());
		CheckNear(PositionOf(marker), { 1.0f, 0.0f, 0.0f });

		// What a scene file holds: global coordinates.
		auto content = Scene::CreateDetachedScene("Content");
		Entity authored = At(*content, { 3.0f, 2.0f, 0.0f });
		WorldOrigin::AdoptScene(*content);
		CheckNear(authored.GetComponent<Transform3DComponent>().Position, { 3.0f, 2.0f, 0.0f });
		WorldOrigin::ReleaseScene(*content);
		CheckNear(authored.GetComponent<Transform3DComponent>().Position, Vec3(k_Far + glm::dvec3(3.0, 2.0, 0.0)));

		// Additive content keeps the origin, both scenes move together, a new game world starts at zero.
		auto chunk = SceneManager::LoadSceneAdditive("Chunk").lock();
		REQUIRE(chunk != nullptr);
		CHECK((WorldOrigin::Get() == k_Far));
		Entity inChunk = chunk->CreateEmptyEntity();
		inChunk.AddComponent<Transform3DComponent>().Position = { 5.0f, 0.0f, 0.0f };
		REQUIRE(WorldOrigin::Request(k_Far + glm::dvec3(4.0, 0.0, 0.0)));
		REQUIRE(WorldOrigin::ApplyPending());
		CheckNear(PositionOf(marker), { -3.0f, 0.0f, 0.0f });
		CheckNear(PositionOf(inChunk), { 1.0f, 0.0f, 0.0f });
		chunk.reset();
		SceneManager::UnloadScene("Chunk");
		REQUIRE(SceneManager::LoadScene("Chunk").lock() != nullptr);
		CHECK((WorldOrigin::Get() == glm::dvec3(0.0)));
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("An invalid world origin is refused and changes nothing") {
	CHECK_FALSE(WorldOrigin::Request(k_Far));   // not playing
	PlayModeApplication app([](Scene& scene) {
		Entity marker = At(scene, { 1.0f, 0.0f, 0.0f });
		int notified = 0;
		const auto listener = WorldOrigin::AddListener([&](const WorldOriginShift&) { ++notified; });
		const uint32_t epoch = WorldOrigin::GetEpoch();
		CHECK_FALSE(WorldOrigin::Request({ std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0 }));
		CHECK_FALSE(WorldOrigin::Request({ 0.0, std::numeric_limits<double>::infinity(), 0.0 }));
		CHECK_FALSE(WorldOrigin::Request({ 0.0, 0.0, WorldOrigin::k_MaxCoordinate * 2.0 }));
		CHECK_FALSE(WorldOrigin::ApplyPending());
		CHECK(WorldOrigin::GetEpoch() == epoch);
		CHECK((marker.GetComponent<Transform3DComponent>().Position == Vec3(k_Far + glm::dvec3(1.0, 0.0, 0.0))));

		// The last request of a frame counts; fractions are rounded away.
		CHECK(WorldOrigin::Request({ 10.0, 0.0, 0.0 }));
		CHECK(WorldOrigin::Request({ 20.4, 0.0, 0.0 }));
		CHECK(WorldOrigin::ApplyPending());
		CHECK((WorldOrigin::Get() == glm::dvec3(20.0, 0.0, 0.0)));
		CHECK(notified == 1);
		CHECK((WorldOrigin::ToGlobal(marker.GetComponent<Transform3DComponent>().Position) == k_Far + glm::dvec3(1.0, 0.0, 0.0)));
		WorldOrigin::RemoveListener(listener);
	});
	CHECK(app.Run() == 0);
}

TEST_CASE("Particles in world space follow the world origin on the CPU and the GPU") {
	using PS = ParticleSystem3DComponent;
	const glm::mat4 emitter(1.0f);
	for (const ParticleSpace3D space : { ParticleSpace3D::World, ParticleSpace3D::Local }) {
		PS particles;
		particles.SimulationSpace = space;
		particles.LifeTime = 5.0f;
		particles.Emit(8);
		REQUIRE(particles.GetParticles().size() == 8);
		const Vec3 before = particles.GetParticles()[3].Position;
		particles.ShiftOrigin({ 100.0, 0.0, 0.0 });
		const float expected = space == ParticleSpace3D::World ? before.x - 100.0f : before.x;
		CHECK(particles.GetParticles()[3].Position.x == doctest::Approx(expected));
	}

	const uint32_t limitBefore = PS::GetGpuSlotLimit();
	PS::SetGpuSlotLimit(1u << 14);
	PS gpu;
	gpu.Simulation = ParticleSimulation3D::Gpu;
	gpu.SimulationSpace = ParticleSpace3D::World;
	gpu.LifeTime = 60.0f;
	gpu.EmitOverTime = 100.0f;
	gpu.Play();
	gpu.Simulate(0.1f, emitter);
	REQUIRE(gpu.RunsOnGpu());
	// Every update is followed by a shift; folding the list must not lose or repeat one.
	const int shifts = 100;
	for (int i = 0; i < shifts; ++i) {
		gpu.ShiftOrigin({ 1.0, 0.0, 0.0 });
		gpu.Simulate(0.01f, emitter);
	}
	float total = 0.0f;
	for (const ParticleGpuStep& step : gpu.GetGpuSteps()) total += step.OriginShift.x;
	CHECK(gpu.GetGpuSteps().size() <= 64);
	CHECK(total == doctest::Approx(-float(shifts)));
	PS::SetGpuSlotLimit(limitBefore);
}
