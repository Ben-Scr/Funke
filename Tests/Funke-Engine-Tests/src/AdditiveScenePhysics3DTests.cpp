#include <doctest/doctest.h>

#include "Components/General/Transform3DComponent.hpp"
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
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Funke;

namespace {
	constexpr float k_Step = 1.0f / 50.0f;

	Entity Box(Scene& scene, const Vec3& position, const Vec3& size) {
		Entity entity = scene.CreateEmptyEntity();
		auto& transform = entity.AddComponent<Transform3DComponent>();
		transform.Position = position;
		transform.Scale = size;
		entity.AddComponent<BoxCollider3DComponent>();
		return entity;
	}

	// The top of the floor is y = 0; it covers a 10 m square starting at x.
	Entity Floor(Scene& scene, float x) { return Box(scene, { x + 5.0f, -0.5f, 0.0f }, { 10.0f, 1.0f, 10.0f }); }

	Entity Ball(Scene& scene, const Vec3& position) {
		Entity entity = scene.CreateEmptyEntity();
		entity.AddComponent<Transform3DComponent>().Position = position;
		entity.AddComponent<SphereCollider3DComponent>();
		entity.AddComponent<Rigidbody3DComponent>();
		return entity;
	}

	Vec3 PositionOf(Entity entity) { return entity.GetComponent<Transform3DComponent>().GetWorldPosition(); }

	// Two scenes in the common simulation, stepped together the way PhysicsSystem3D does it.
	struct TwoScenes {
		std::shared_ptr<Scene> A = Scene::CreateDetachedScene("A");
		std::shared_ptr<Scene> B = Scene::CreateDetachedScene("B");
		std::optional<PhysicsWorld3D> WorldA{ std::in_place, PhysicsSimulation3D::Common };
		std::optional<PhysicsWorld3D> WorldB{ std::in_place, PhysicsSimulation3D::Common };
		std::vector<std::pair<Collision3D, CollisionPhase3D>> Events;

		void Step(int count = 1) {
			for (int i = 0; i < count; ++i) {
				std::vector<std::pair<PhysicsWorld3D*, Scene*>> worlds;
				if (WorldA) worlds.emplace_back(&*WorldA, A.get());
				if (WorldB) worlds.emplace_back(&*WorldB, B.get());
				for (const auto& [world, scene] : worlds) Transform3DHierarchySystem::Propagate(*scene);
				PhysicsWorld3D::SimulateTogether(worlds, k_Step);
				worlds.front().first->DispatchContacts([this](const Collision3D& collision, CollisionPhase3D phase) {
					Events.emplace_back(collision, phase);
				});
			}
		}

		int Count(CollisionPhase3D phase) const {
			int count = 0;
			for (const auto& event : Events) count += event.second == phase ? 1 : 0;
			return count;
		}
	};

	class AdditivePhysicsApplication final : public Application {
	public:
		explicit AdditivePhysicsApplication(std::function<void(Scene&)> test) : m_Test(std::move(test)) {}
		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config = ApplicationConfig::Headless();
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Player").WithoutDefaultCamera2D().SetAsStartupScene();
			SceneManager::RegisterScene("Chunk 0").WithoutDefaultCamera2D();
			SceneManager::RegisterScene("Chunk 1").WithoutDefaultCamera2D();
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
			Application::SetIsPlaying(true);
			m_Test(*scene);
		}
	private:
		std::function<void(Scene&)> m_Test;
	};
}

TEST_CASE("A 3D character walks from one scene's floor onto another's") {
	TwoScenes scenes;
	Floor(*scenes.A, 0.0f);
	Floor(*scenes.B, 10.0f);
	Entity player = scenes.A->CreateEmptyEntity();
	player.AddComponent<Transform3DComponent>().Position = { 8.0f, 0.1f, 0.0f };
	auto& controller = player.AddComponent<CharacterController3DComponent>();
	scenes.Step(10);
	REQUIRE(controller.IsGrounded);
	float lowest = 1.0f, highest = -1.0f;
	bool grounded = true;
	for (int i = 0; i < 100; ++i) {
		player.GetComponent<CharacterController3DComponent>().MoveVelocity = { 2.0f, 0.0f, 0.0f };
		scenes.Step();
		grounded &= player.GetComponent<CharacterController3DComponent>().IsGrounded;
		lowest = std::min(lowest, PositionOf(player).y);
		highest = std::max(highest, PositionOf(player).y);
	}
	CHECK(PositionOf(player).x == doctest::Approx(12.0f).epsilon(0.02));
	CHECK(grounded);
	CHECK(highest - lowest < 0.02f);
}

TEST_CASE("3D contacts across scenes name both scenes and end when one scene goes away") {
	TwoScenes scenes;
	Entity ball = Ball(*scenes.A, { 5.0f, 0.6f, 0.0f });
	Entity floor = Floor(*scenes.B, 0.0f);
	scenes.Step(20);
	// Debug drawing asks every scene; the shared pair must not appear twice.
	int pairs = 0;
	scenes.WorldA->ForEachActiveContact([&](const Vec3&, const Vec3&, bool) { ++pairs; });
	scenes.WorldB->ForEachActiveContact([&](const Vec3&, const Vec3&, bool) { ++pairs; });
	CHECK(pairs == 1);

	scenes.Step(180);
	CHECK(PositionOf(ball).y == doctest::Approx(0.5f).epsilon(0.05));
	REQUIRE(scenes.Count(CollisionPhase3D::Enter) == 1);
	const Collision3D enter = scenes.Events.front().first;
	const bool ballIsA = enter.SceneA == scenes.A.get();
	CHECK((ballIsA ? enter.SceneB : enter.SceneA) == scenes.B.get());
	CHECK((ballIsA ? enter.EntityA : enter.EntityB) == ball.GetHandle());
	CHECK((ballIsA ? enter.EntityB : enter.EntityA) == floor.GetHandle());
	// Both entities have the same handle value: only the scene tells them apart.
	CHECK(ball.GetHandle() == floor.GetHandle());
	CHECK(scenes.WorldA->IsSleeping(ball.GetHandle()));

	scenes.Events.clear();
	scenes.WorldB.reset();
	scenes.Step(25);
	REQUIRE(scenes.Count(CollisionPhase3D::Exit) == 1);
	const Collision3D exit = scenes.Events.front().first;
	CHECK((exit.SceneA == nullptr || exit.SceneB == nullptr));
	CHECK((exit.SceneA == scenes.A.get() || exit.SceneB == scenes.A.get()));
	// The sleeping ball woke up and fell: nothing of the unloaded floor is left.
	CHECK(PositionOf(ball).y < -0.5f);
	RaycastHit3D hit;
	CHECK_FALSE(scenes.WorldA->Raycast({ 2.0f, 5.0f, 0.0f }, { 0.0f, -1.0f, 0.0f }, 20.0f, hit));
}

TEST_CASE("3D queries from one scene see every scene's colliders and keep equal handles apart") {
	TwoScenes scenes;
	Entity a = Box(*scenes.A, { 0.0f, 0.0f, 5.0f }, Vec3(1.0f));
	Entity b = Box(*scenes.B, { 0.0f, 0.0f, 8.0f }, Vec3(1.0f));
	scenes.Step();
	REQUIRE(a.GetHandle() == b.GetHandle());

	std::array<RaycastHit3D, 4> hits;
	REQUIRE(scenes.WorldA->RaycastAll(Vec3(0.0f), { 0, 0, 1 }, 20.0f, hits) == 2);
	CHECK(hits[0].OwningScene == scenes.A.get());
	CHECK(hits[1].OwningScene == scenes.B.get());
	REQUIRE(scenes.WorldB->ShapeCastAll(QueryShape3D::Sphere(Vec3(0.0f), 0.2f), { 0, 0, 1 }, 20.0f, hits) == 2);
	CHECK(hits[0].OwningScene == scenes.A.get());
	CHECK(hits[1].OwningScene == scenes.B.get());

	std::array<OverlapHit3D, 4> overlaps;
	REQUIRE(scenes.WorldB->Overlap(QueryShape3D::Sphere({ 0, 0, 6.5f }, 3.0f), overlaps) == 2);
	CHECK(overlaps[0].OwningScene == scenes.A.get());
	CHECK(overlaps[1].OwningScene == scenes.B.get());

	PhysicsQueryFilter3D filter;
	filter.IgnoreEntity = a.GetHandle();
	RaycastHit3D hit;
	REQUIRE(scenes.WorldA->Raycast(Vec3(0.0f), { 0, 0, 1 }, 20.0f, hit, filter));
	CHECK(hit.OwningScene == scenes.B.get());
	filter.IgnoreScene = scenes.B.get();
	REQUIRE(scenes.WorldA->Raycast(Vec3(0.0f), { 0, 0, 1 }, 20.0f, hit, filter));
	CHECK(hit.OwningScene == scenes.A.get());
	CHECK(scenes.WorldA->RaycastAll(Vec3(0.0f), { 0, 0, 1 }, 20.0f, hits, filter) == 1);
}

TEST_CASE("3D joints that ignore their connected body keep doing so when another scene's joints change") {
	TwoScenes scenes;
	const auto overlappingPair = [](Scene& scene, float x) {
		std::pair<Entity, Entity> pair{ Ball(scene, { x, 0.0f, 0.0f }), Ball(scene, { x + 0.5f, 0.0f, 0.0f }) };
		for (Entity ball : { pair.first, pair.second }) ball.GetComponent<Rigidbody3DComponent>().GravityScale = 0.0f;
		pair.first.AddComponent<FixedJoint3DComponent>().ConnectedBody = pair.second.GetHandle();
		return pair;
	};
	const auto a = overlappingPair(*scenes.A, 0.0f);
	auto b = overlappingPair(*scenes.B, 10.0f);
	scenes.Step(5);
	CHECK(scenes.WorldA->GetJointCount() == 1);
	CHECK(scenes.WorldB->GetJointCount() == 1);
	b.first.RemoveComponent<FixedJoint3DComponent>();
	scenes.Step(50);
	CHECK(PositionOf(a.second).x - PositionOf(a.first).x == doctest::Approx(0.5f).epsilon(0.02));
	CHECK(PositionOf(b.second).x - PositionOf(b.first).x > 0.9f);
	scenes.WorldB.reset();
	scenes.Step(50);
	CHECK(PositionOf(a.second).x - PositionOf(a.first).x == doctest::Approx(0.5f).epsilon(0.02));
	CHECK(scenes.WorldA->GetBodyCount() == 2);
}

TEST_CASE("3D gravity is common to the scenes of one simulation and separate from an isolated world") {
	TwoScenes scenes;
	Entity ball = Ball(*scenes.B, Vec3(0.0f));
	Box(*scenes.A, { 50.0f, 0.0f, 0.0f }, Vec3(1.0f));
	PhysicsWorld3D isolated;
	const float before = isolated.GetGravity().y;
	scenes.WorldA->SetGravity({ 0.0f, 3.0f, 0.0f });
	CHECK(scenes.WorldB->GetGravity().y == doctest::Approx(3.0f));
	CHECK(isolated.GetGravity().y == doctest::Approx(before));
	scenes.Step(50);
	// One step per tick, whatever the number of scenes: v = g * t.
	CHECK(scenes.WorldB->GetLinearVelocity(ball.GetHandle()).y == doctest::Approx(3.0f).epsilon(0.05));
	CHECK(PositionOf(ball).y == doctest::Approx(1.5f).epsilon(0.05));
	RaycastHit3D hit;
	CHECK_FALSE(isolated.Raycast({ 50.0f, 5.0f, 0.0f }, { 0, -1, 0 }, 20.0f, hit));
}

TEST_CASE("Loaded scenes share 3D physics: walking across chunks, script queries and unloading") {
	AdditivePhysicsApplication app([](Scene& playerScene) {
		std::array<std::shared_ptr<Scene>, 2> chunks;
		std::vector<Entity> floors;
		for (int i = 0; i < 2; ++i) {
			chunks[i] = SceneManager::LoadSceneAdditive("Chunk " + std::to_string(i)).lock();
			REQUIRE(chunks[i] != nullptr);
			floors.push_back(Floor(*chunks[i], 10.0f * static_cast<float>(i)));
			Transform3DHierarchySystem::Propagate(*chunks[i]);
		}
		NativeBindings bindings{};
		ScriptBindings::PopulateNativeBindings(bindings);
		const auto groundBelow = [&](float x) {
			uint64_t entity = 0;
			std::array<float, 7> values{};
			return bindings.Physics3D_Raycast(x, 5.0f, 0.0f, 0.0f, -1.0f, 0.0f, 20.0f, &entity, values.data(), 7) ? entity : 0;
		};
		// The active scene has no physics component yet: its queries reach the chunks all the same.
		REQUIRE(PhysicsSystem3D::FindWorld(playerScene) == nullptr);
		PhysicsSystem3D::FixedUpdateLoadedScenes();
		CHECK(groundBelow(5.0f) == chunks[0]->GetEntityPersistentID(floors[0].GetHandle()));
		CHECK(groundBelow(15.0f) == chunks[1]->GetEntityPersistentID(floors[1].GetHandle()));

		Entity player = playerScene.CreateEmptyEntity();
		player.AddComponent<Transform3DComponent>().Position = { 9.0f, 0.1f, 0.0f };
		player.AddComponent<CharacterController3DComponent>();
		for (int i = 0; i < 10; ++i) PhysicsSystem3D::FixedUpdateLoadedScenes();
		REQUIRE(player.GetComponent<CharacterController3DComponent>().IsGrounded);
		const float dt = Time::GetUnscaledFixedDeltaTime();
		const int steps = static_cast<int>(std::lround(2.0f / (2.0f * dt)));
		bool grounded = true;
		for (int i = 0; i < steps; ++i) {
			player.GetComponent<CharacterController3DComponent>().MoveVelocity = { 2.0f, 0.0f, 0.0f };
			PhysicsSystem3D::FixedUpdateLoadedScenes();
			grounded &= player.GetComponent<CharacterController3DComponent>().IsGrounded;
		}
		CHECK(grounded);
		CHECK(PositionOf(player).x == doctest::Approx(11.0f).epsilon(0.02));

		chunks[0].reset();
		SceneManager::UnloadScene("Chunk 0");
		CHECK(groundBelow(5.0f) == 0);
		CHECK(groundBelow(15.0f) == chunks[1]->GetEntityPersistentID(floors[1].GetHandle()));
		PhysicsSystem3D::FixedUpdateLoadedScenes();
		CHECK(groundBelow(5.0f) == 0);
		CHECK(player.GetComponent<CharacterController3DComponent>().IsGrounded);

		chunks[1].reset();
		SceneManager::UnloadScene("Chunk 1");
		for (int i = 0; i < 10; ++i) PhysicsSystem3D::FixedUpdateLoadedScenes();
		CHECK_FALSE(player.GetComponent<CharacterController3DComponent>().IsGrounded);
		CHECK(PositionOf(player).y < 0.0f);
	});
	CHECK(app.Run() == 0);
}
