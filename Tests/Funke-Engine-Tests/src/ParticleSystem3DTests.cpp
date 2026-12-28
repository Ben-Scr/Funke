#include <doctest/doctest.h>

#include "Collections/Gradient.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Jobs/JobSystem.hpp"
#include "Math/Random.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Particle3DUpdateSystem.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Json.hpp"
#include "Core/Application.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

using namespace Funke;

TEST_CASE("Parallel particles preserve serial integration, emission and expiry") {
	const int previousWorkers = JobSystem::GetWorkerCount();
	struct RestoreWorkers {
		int Count;
		~RestoreWorkers() { if (Count > 0) JobSystem::Reconfigure(Count); else JobSystem::Shutdown(); }
	} restore{ previousWorkers };
	for (bool modules : { false, true }) {
		ParticleSystem3DComponent initial3;
		initial3.MaxParticles = 40000;
		initial3.LifeTime = 0.15f;
		initial3.LifeTimeVariation = 0.5f;
		initial3.UseGravity = true;
		initial3.SimulationSpace = ParticleSpace3D::Local;
		initial3.Drag = 0.3f;
		initial3.AngularVelocity = 15.0f;
		initial3.ScaleOverLifetimeEnabled = modules;
		initial3.ColorOverLifetimeEnabled = modules;
		initial3.Play(); initial3.Emit(32769);
		ParticleSystem2DComponent initial2;
		initial2.RenderingSettings.MaxParticles = 40000;
		initial2.ParticleSettings.LifeTime = 0.15f;
		initial2.ParticleSettings.UseGravity = true;
		initial2.ParticleSettings.ScaleOverLifetime.Enabled = modules;
		initial2.ParticleSettings.ColorOverLifetime.Enabled = modules;
		initial2.Play(); initial2.Emit(32769);
		auto serial3 = initial3, parallel3 = initial3;
		auto serial2 = initial2, parallel2 = initial2;
		const auto world = glm::scale(glm::mat4(1.0f), glm::vec3(2.0f, 3.0f, 1.0f));
		for (float dt : { 0.01f, 0.1f, 0.2f }) {
			JobSystem::Shutdown();
			Random::SetSeed(42);
			serial3.Simulate(dt, world, ParticleQualityLevel::High);
			serial2.PreviewUpdate(dt);
			JobSystem::Reconfigure(4);
			Random::SetSeed(42);
			parallel3.Simulate(dt, world, ParticleQualityLevel::High);
			parallel2.PreviewUpdate(dt);
			REQUIRE(serial3.GetParticleCount() == parallel3.GetParticleCount());
			REQUIRE(serial2.GetParticles().size() == parallel2.GetParticles().size());
			for (size_t i = 0; i < serial3.GetParticleCount(); ++i) {
				const auto& a = serial3.GetParticles()[i]; const auto& b = parallel3.GetParticles()[i];
				CHECK((a.Position == b.Position)); CHECK((a.Velocity == b.Velocity));
				CHECK((a.LifeTime == b.LifeTime)); CHECK((a.Rotation == b.Rotation));
				CHECK((a.Size == b.Size)); CHECK((a.Color == b.Color));
			}
			for (size_t i = 0; i < serial2.GetParticles().size(); ++i) {
				const auto& a = serial2.GetParticles()[i]; const auto& b = parallel2.GetParticles()[i];
				CHECK((a.Transform.Position == b.Transform.Position)); CHECK((a.Velocity == b.Velocity));
				CHECK((a.Transform.Scale == b.Transform.Scale)); CHECK((a.Color == b.Color));
				CHECK((a.LifeTime == b.LifeTime));
			}
		}
	}
}

namespace {
	const glm::mat4 k_Identity(1.0f);

	ParticleSystem3DComponent MakeEmitter() {
		ParticleSystem3DComponent ps;
		ps.EmitOverTime = 10.0f;
		ps.LifeTime = 1.0f;
		ps.Speed = 2.0f;
		ps.Play();
		return ps;
	}
}

TEST_CASE("ParticleSystem3D emits at its rate, carries the remainder and expires particles") {
	Random::SetSeed(1234);
	ParticleSystem3DComponent ps = MakeEmitter();

	ps.Simulate(0.25f, k_Identity);  // 2.5 -> 2
	CHECK(ps.GetParticleCount() == 2);
	ps.Simulate(0.25f, k_Identity);  // 2.5 + 0.5 carried -> 3
	CHECK(ps.GetParticleCount() == 5);

	ps.Stop();
	ps.Simulate(0.6f, k_Identity);
	CHECK(ps.GetParticleCount() == 3);  // the first two are 1.1 s old
	ps.Simulate(0.6f, k_Identity);
	CHECK(ps.GetParticleCount() == 0);
	CHECK(ps.IsSimulating());
	CHECK_FALSE(ps.IsEmitting());
}

TEST_CASE("ParticleSystem3D cone sprays upward inside the cone angle") {
	Random::SetSeed(42);
	ParticleSystem3DComponent ps = MakeEmitter();
	ps.Shape = ParticleShape3D::Cone;
	ps.ConeAngle = 30.0f;
	ps.Radius = 0.5f;
	ps.EmitOverTime = 1000.0f;
	ps.Simulate(0.1f, k_Identity);
	REQUIRE(ps.GetParticleCount() == 100);

	const float minCos = std::cos(glm::radians(30.0f)) - 1e-4f;
	for (const auto& p : ps.GetParticles()) {
		const glm::vec3 direction = glm::normalize(p.Velocity);
		CHECK(direction.y >= minCos);
		CHECK(glm::length(p.Velocity) == doctest::Approx(2.0f));
	}
}

TEST_CASE("ParticleSystem3D sphere surface emission lands on the radius and flies outward") {
	Random::SetSeed(7);
	ParticleSystem3DComponent ps = MakeEmitter();
	ps.Shape = ParticleShape3D::Sphere;
	ps.EmitFromSurface = true;
	ps.Radius = 2.0f;
	ps.Speed = 0.0f;
	ps.Emit(50);
	REQUIRE(ps.GetParticleCount() == 50);
	for (const auto& p : ps.GetParticles()) {
		CHECK(glm::length(p.Position) == doctest::Approx(2.0f).epsilon(1e-3));
	}
}

TEST_CASE("ParticleSystem3D world space bakes the emitter pose, local space follows it") {
	Random::SetSeed(99);
	const glm::mat4 moved = glm::translate(k_Identity, glm::vec3(10.0f, 0.0f, 0.0f));

	ParticleSystem3DComponent world = MakeEmitter();
	world.Shape = ParticleShape3D::Box;
	world.BoxSize = glm::vec3(0.0f);
	world.Speed = 0.0f;
	world.SimulationSpace = ParticleSpace3D::World;
	world.Simulate(0.1f, moved);
	REQUIRE(world.GetParticleCount() == 1);
	CHECK(world.GetParticles()[0].Position.x == doctest::Approx(10.0f));

	ParticleSystem3DComponent local = world;
	local.StopAndReset();
	local.SimulationSpace = ParticleSpace3D::Local;
	local.Play();
	local.Simulate(0.1f, moved);
	REQUIRE(local.GetParticleCount() == 1);
	CHECK(local.GetParticles()[0].Position.x == doctest::Approx(0.0f));
}

TEST_CASE("ParticleSystem3D respects gravity, max particles, bursts and quality") {
	Random::SetSeed(5);
	SUBCASE("gravity accelerates downward") {
		ParticleSystem3DComponent ps = MakeEmitter();
		ps.Speed = 0.0f;
		ps.UseGravity = true;
		ps.Gravity = { 0.0f, -10.0f, 0.0f };
		ps.Emit(1);
		ps.Pause();
		ps.Play();
		ps.EmitOverTime = 0.0f;
		ps.Simulate(0.5f, k_Identity);
		REQUIRE(ps.GetParticleCount() == 1);
		CHECK(ps.GetParticles()[0].Velocity.y == doctest::Approx(-5.0f));
	}
	SUBCASE("max particles caps emission") {
		ParticleSystem3DComponent ps = MakeEmitter();
		ps.MaxParticles = 8;
		ps.EmitOverTime = 1000.0f;
		ps.Simulate(0.1f, k_Identity);
		CHECK(ps.GetParticleCount() == 8);
	}
	SUBCASE("a burst fires on the first update, then every interval") {
		ParticleSystem3DComponent ps = MakeEmitter();
		ps.EmitOverTime = 0.0f;
		ps.LifeTime = 10.0f;
		ps.AddBurst({ 20, 1.0f, 0.0f });
		ps.Simulate(0.1f, k_Identity);
		CHECK(ps.GetParticleCount() == 20);
		ps.Simulate(0.5f, k_Identity);
		CHECK(ps.GetParticleCount() == 20);
		ps.Simulate(0.5f, k_Identity);
		CHECK(ps.GetParticleCount() == 40);
	}
	SUBCASE("quality Off clears and Low thins out emission") {
		ParticleSystem3DComponent ps = MakeEmitter();
		ps.EmitOverTime = 100.0f;
		ps.Simulate(0.1f, k_Identity, ParticleQualityLevel::Low);
		CHECK(ps.GetParticleCount() == 2);  // 10 * 0.25, floored
		ps.Simulate(0.1f, k_Identity, ParticleQualityLevel::Off);
		CHECK(ps.GetParticleCount() == 0);
	}
	SUBCASE("Emit wakes a stopped system so the particles expire") {
		ParticleSystem3DComponent ps;
		ps.LifeTime = 0.5f;
		ps.Emit(3);
		CHECK(ps.IsSimulating());
		CHECK_FALSE(ps.IsEmitting());
		ps.Simulate(0.6f, k_Identity);
		CHECK(ps.GetParticleCount() == 0);
	}
}

TEST_CASE("ParticleSystem3D lifetime modules scale and tint over normalized age") {
	Random::SetSeed(3);
	ParticleSystem3DComponent ps = MakeEmitter();
	ps.EmitOverTime = 0.0f;
	ps.Size = 2.0f;
	ps.LifeTime = 1.0f;
	ps.ScaleOverLifetimeEnabled = true;
	ps.ScaleOverLifetime.Keys = { { { 0.0f, 1.0f }, { -0.2f, 0.0f }, { 0.2f, 0.0f } }, { { 1.0f, 0.0f }, { -0.2f, 0.0f }, { 0.2f, 0.0f } } };
	ps.ColorOverLifetimeEnabled = true;
	ps.ColorOverLifetime.AlphaKeys = { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
	ps.Emit(1);
	ps.Simulate(0.5f, k_Identity);
	REQUIRE(ps.GetParticleCount() == 1);
	const auto& p = ps.GetParticles()[0];
	CHECK(p.Size < 2.0f);
	CHECK(p.Size > 0.0f);
	CHECK(p.Color.a == doctest::Approx(0.5f));
}

TEST_CASE("ParticleSystem3D round-trips through the component registry and resets from {}") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("ParticleSystem3D");
	REQUIRE(info);
	CHECK(info->displayName == "Particle System 3D");
	auto scene = Scene::CreateDetachedScene("Particles3DSerialization");

	Entity source = scene->CreateEmptyEntity();
	auto& ps = source.AddComponent<ParticleSystem3DComponent>();
	ps.PlayOnAwake = false;
	ps.LifeTime = 3.5f;
	ps.SpeedVariation = 0.25f;
	ps.Size = 0.75f;
	ps.RandomRotation = true;
	ps.UseGravity = true;
	ps.Gravity = { 1.0f, -2.0f, 3.0f };
	ps.Drag = 0.4f;
	ps.EmitOverTime = 42.5f;
	ps.SimulationSpace = ParticleSpace3D::Local;
	ps.Shape = ParticleShape3D::Box;
	ps.BoxSize = { 2.0f, 3.0f, 4.0f };
	ps.ScaleOverLifetimeEnabled = true;
	ps.ColorOverLifetimeEnabled = true;
	ps.ColorOverLifetime.AlphaKeys = { { 0.0f, 1.0f }, { 1.0f, 0.0f } };
	ps.Texture = 18446744073709551533ull;
	ps.Color = Color(0.1f, 0.2f, 0.3f, 0.4f);
	ps.BlendMode = ParticleBlendMode3D::Additive;
	ps.Lit = true;
	ps.SoftFadeDistance = 0.6f;
	ps.RenderMode = ParticleRenderMode3D::Mesh;
	ps.ParticleMesh = 18446744073709551557ull;
	ps.StretchSeconds = 0.45f;
	ps.MaxParticles = 321;
	ps.AddBurst({ 7, 0.5f, 0.0f });
	ps.Collision = ParticleCollision3D::Physics;
	ps.PlaneNormal = { 1.0f, 0.0f, 0.0f };
	ps.Bounce = 0.7f;
	ps.DieOnCollision = true;
	ps.MaxCollisionQueries = 99;
	ps.OnDeath = { scene->CreateEmptyEntity().GetHandle(), 12 };

	const Json::Value json = info->serialize(source);
	CHECK(json.FindMember("texture")->IsString());

	Entity target = scene->CreateEmptyEntity();
	target.AddComponent<ParticleSystem3DComponent>();
	info->deserialize(target, Json::Parse(Json::Stringify(json)));
	const auto& loaded = target.GetComponent<ParticleSystem3DComponent>();
	CHECK_FALSE(loaded.PlayOnAwake);
	CHECK(loaded.LifeTime == doctest::Approx(3.5f));
	CHECK(loaded.SpeedVariation == doctest::Approx(0.25f));
	CHECK(loaded.Size == doctest::Approx(0.75f));
	CHECK(loaded.RandomRotation);
	CHECK(loaded.UseGravity);
	CHECK(loaded.Gravity.z == doctest::Approx(3.0f));
	CHECK(loaded.Drag == doctest::Approx(0.4f));
	CHECK(loaded.EmitOverTime == doctest::Approx(42.5f));
	CHECK(loaded.SimulationSpace == ParticleSpace3D::Local);
	CHECK(loaded.Shape == ParticleShape3D::Box);
	CHECK(loaded.BoxSize.y == doctest::Approx(3.0f));
	CHECK(loaded.ScaleOverLifetimeEnabled);
	CHECK(loaded.ColorOverLifetimeEnabled);
	REQUIRE(loaded.ColorOverLifetime.AlphaKeys.size() == 2);
	CHECK(loaded.ColorOverLifetime.AlphaKeys[1].Alpha == doctest::Approx(0.0f));
	CHECK(loaded.Texture == ps.Texture);
	CHECK(loaded.Color.b == doctest::Approx(0.3f));
	CHECK(loaded.BlendMode == ParticleBlendMode3D::Additive);
	CHECK(loaded.Lit);
	CHECK(loaded.RenderMode == ParticleRenderMode3D::Mesh);
	CHECK(loaded.ParticleMesh == 18446744073709551557ull);
	CHECK(loaded.StretchSeconds == doctest::Approx(0.45f));
	CHECK(loaded.SoftFadeDistance == doctest::Approx(0.6f));
	CHECK(loaded.MaxParticles == 321);
	CHECK(loaded.Collision == ParticleCollision3D::Physics);
	CHECK(loaded.PlaneNormal.x == 1.0f);
	CHECK(loaded.Bounce == doctest::Approx(0.7f));
	CHECK(loaded.DieOnCollision);
	CHECK(loaded.MaxCollisionQueries == 99);
	CHECK(loaded.OnDeath.Target == source.GetComponent<ParticleSystem3DComponent>().OnDeath.Target);
	CHECK(loaded.OnDeath.Count == 12);
	CHECK((loaded.OnBirth.Target == entt::null));
	REQUIRE(loaded.GetBursts().size() == 1);
	CHECK(loaded.GetBursts()[0].Count == 7);
	CHECK(loaded.GetBursts()[0].Interval == doctest::Approx(0.5f));

	// Reset Component deserializes {}: every field returns to its default.
	info->deserialize(target, Json::Parse("{}"));
	const ParticleSystem3DComponent defaults;
	const auto& reset = target.GetComponent<ParticleSystem3DComponent>();
	CHECK(reset.PlayOnAwake == defaults.PlayOnAwake);
	CHECK(reset.Shape == defaults.Shape);
	CHECK(reset.Texture == 0);
	CHECK(reset.MaxParticles == defaults.MaxParticles);
	// Older scenes without the keys keep the plain unlit, hard path.
	CHECK_FALSE(reset.Lit);
	CHECK(reset.RenderMode == ParticleRenderMode3D::Billboard);
	CHECK(reset.ParticleMesh == 0);
	CHECK(reset.SoftFadeDistance == 0.0f);
	CHECK(reset.GetBursts().empty());
	CHECK(reset.Collision == ParticleCollision3D::Off);
	CHECK_FALSE(reset.HasSubEmitters());
	CHECK(reset.ColorOverLifetime.AlphaKeys.size() == defaults.ColorOverLifetime.AlphaKeys.size());

	// Out-of-range enums fall back instead of producing invalid values.
	info->deserialize(target, Json::Parse(R"({"shape":99,"blendMode":-1,"softFadeDistance":-2})"));
	CHECK(target.GetComponent<ParticleSystem3DComponent>().Shape == defaults.Shape);
	CHECK(target.GetComponent<ParticleSystem3DComponent>().SoftFadeDistance == 0.0f);
	CHECK(target.GetComponent<ParticleSystem3DComponent>().BlendMode == defaults.BlendMode);
}

TEST_CASE("ParticleSystem3D depends on Transform3D and conflicts with ParticleSystem2D") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("ParticleSystem3D");
	REQUIRE(info);
	const ComponentInfo* transform = registry.FindBySerializedName("Transform3D");
	const ComponentInfo* particles2D = registry.FindBySerializedName("ParticleSystem2D");
	REQUIRE(transform);
	REQUIRE(particles2D);
	auto contains = [](const auto& list, const auto& id) { return std::find(list.begin(), list.end(), id) != list.end(); };
	CHECK(contains(info->dependsOn, transform->typeId));
	CHECK(contains(info->conflictsWith, particles2D->typeId));
}

TEST_CASE("ParticleSystem3D Emit binding uses the emitter pose a script just set, including parents") {
	Application app;
	auto scene = Scene::CreateDetachedScene("Emit Binding");
	Entity parent = scene->CreateEntity("Parent");
	parent.AddComponent<Transform3DComponent>().Position = { 0.0f, 5.0f, 0.0f };
	Entity emitter = scene->CreateEntity("Emitter");
	emitter.AddComponent<Transform3DComponent>();
	emitter.SetParent(parent);
	auto& ps = emitter.AddComponent<ParticleSystem3DComponent>();
	ps.Shape = ParticleShape3D::Box;
	ps.BoxSize = glm::vec3(0.0f);
	ps.Speed = 0.0f;
	ps.SimulationSpace = ParticleSpace3D::World;
	ps.Simulate(0.0f, k_Identity);
	const uint64_t emitterId = scene->GetEntityPersistentID(emitter.GetHandle());
	ScriptEngine::SetScene(scene.get());

	NativeBindings b{};
	ScriptBindings::PopulateNativeBindings(b);
	REQUIRE(b.ParticleSystem3D_Emit != nullptr);
	// Moved after the last Simulate, like a script does right before Emit; WorldMatrix is still stale here.
	emitter.GetComponent<Transform3DComponent>().Position = { 3.0f, 0.0f, 0.0f };
	b.ParticleSystem3D_Emit(emitterId, 1);
	ScriptEngine::SetScene(nullptr);

	const auto& emitted = emitter.GetComponent<ParticleSystem3DComponent>();
	REQUIRE(emitted.GetParticleCount() == 1);
	CHECK(emitted.GetParticles()[0].Position.x == doctest::Approx(3.0f));
	CHECK(emitted.GetParticles()[0].Position.y == doctest::Approx(5.0f));
}

TEST_CASE("ParticleSystem2D Emit spawns and simulates while emission is stopped") {
	auto scene = Scene::CreateDetachedScene("Particles2DEmit");
	Entity entity = scene->CreateEntity("Emitter");
	auto& particles = entity.AddComponent<ParticleSystem2DComponent>();
	particles.ParticleSettings.LifeTime = 2.0f;
	particles.ParticleSettings.Speed = 5.0f;
	REQUIRE_FALSE(particles.IsEmitting());

	particles.Emit(5);
	REQUIRE(particles.GetParticles().size() == 5);
	const Vec2 before = particles.GetParticles()[0].Transform.Position;
	particles.PreviewUpdate(0.1f);
	CHECK(particles.GetParticles().size() == 5);
	CHECK(glm::length(particles.GetParticles()[0].Transform.Position - before) > 0.4f);
	CHECK_FALSE(particles.IsEmitting());
}

TEST_CASE("ParticleSystem2D rate over distance emits along the path the emitter moved") {
	auto scene = Scene::CreateDetachedScene("Particles2DDistance");
	Entity entity = scene->CreateEntity("Emitter");
	auto& particles = entity.AddComponent<ParticleSystem2DComponent>();
	particles.ParticleSettings.LifeTime = 5.0f;
	particles.ParticleSettings.Speed = 0.0f;
	particles.EmissionSettings.EmitOverTime = 0;
	particles.EmissionSettings.RateOverDistance = 10;
	particles.Shape = ParticleSystem2DComponent::CircleParams{ 0.0001f };
	particles.Play();

	particles.PreviewUpdate(0.016f);  // first update only records the position
	CHECK(particles.GetParticles().empty());

	entity.GetComponent<Transform2DComponent>().Position = Vec2(2.0f, 0.0f);
	particles.PreviewUpdate(0.016f);
	REQUIRE(particles.GetParticles().size() == 20);
	float minX = 10.0f, maxX = -10.0f;
	for (const auto& particle : particles.GetParticles()) {
		minX = std::min(minX, particle.Transform.Position.x);
		maxX = std::max(maxX, particle.Transform.Position.x);
	}
	CHECK(minX < 0.2f);
	CHECK(maxX > 1.9f);

	// Moving while stopped leaves no trail on the next Play.
	particles.Stop();
	particles.PreviewUpdate(0.016f);
	entity.GetComponent<Transform2DComponent>().Position = Vec2(10.0f, 0.0f);
	particles.Play();
	particles.PreviewUpdate(0.016f);
	CHECK(particles.GetParticles().size() == 20);
}

namespace {
	// One particle at the emitter with an exact velocity: a point-sized shape and no variation.
	ParticleSystem3DComponent OneFallingParticle(float speed) {
		ParticleSystem3DComponent ps;
		ps.EmitOverTime = 0.0f;
		ps.LifeTime = 100.0f;
		ps.LifeTimeVariation = ps.SpeedVariation = ps.SizeVariation = 0.0f;
		ps.Shape = ParticleShape3D::Cone;
		ps.Radius = 0.0f;
		ps.ConeAngle = 0.0f;
		ps.Speed = -speed; // the cone opens along +Y
		ps.Size = 0.2f;
		ps.UseGravity = false;
		ps.SimulationSpace = ParticleSpace3D::World;
		return ps;
	}

	struct Floor {
		int Casts = 0;
		static bool Cast(void* user, const Vec3& from, const Vec3& to, ParticleHit3D& hit) {
			++static_cast<Floor*>(user)->Casts;
			if (from.y < 0.0f || to.y > 0.0f) return false;
			hit = { from + (to - from) * (from.y / (from.y - to.y)), Vec3(0.0f, 1.0f, 0.0f) };
			return true;
		}
	};

	Entity AddSystem(Scene& scene, ParticleSystem3DComponent component) {
		Entity entity = scene.CreateEmptyEntity();
		entity.AddComponent<Transform3DComponent>();
		entity.AddComponent<ParticleSystem3DComponent>() = std::move(component);
		return entity;
	}
}

TEST_CASE("ParticleSystem3D collisions bounce, rest and kill on a plane in both spaces") {
	const glm::mat4 high = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f));
	for (ParticleSpace3D space : { ParticleSpace3D::World, ParticleSpace3D::Local }) {
		ParticleSystem3DComponent ps = OneFallingParticle(100.0f);
		ps.SimulationSpace = space;
		ps.Collision = ParticleCollision3D::Plane;
		ps.Bounce = 0.5f;
		const float offset = space == ParticleSpace3D::Local ? 5.0f : 0.0f;
		ps.Simulate(0.0f, high);
		ps.SetEmitterWorld(high);
		ps.Emit(1);
		ps.Simulate(0.1f, high); // 10 units in one step from 5 above the plane
		REQUIRE(ps.GetParticleCount() == 1);
		CHECK(ps.GetParticles()[0].Position.y + offset == doctest::Approx(0.1f));
		CHECK(ps.GetParticles()[0].Velocity.y == doctest::Approx(50.0f));

		ps.DieOnCollision = true;
		ps.PlanePoint.y = 100.0f; // now below the plane
		ps.Simulate(0.01f, high);
		CHECK(ps.GetParticleCount() == 0);
	}

	// Resting on the ground is one contact, not one per update.
	ParticleSystem3DComponent ps = OneFallingParticle(1.0f);
	ps.UseGravity = true;
	ps.Collision = ParticleCollision3D::Plane;
	ps.OnCollision = { EntityHandle(1), 1 };
	ps.Bounce = 0.0f;
	ps.SetEmitterWorld(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.2f, 0.0f)));
	ps.Emit(1);
	for (int i = 0; i < 120; ++i) ps.Simulate(1.0f / 60.0f, glm::mat4(1.0f));
	CHECK(ps.GetEvents().size() == 1);
	CHECK(ps.GetParticles()[0].Position.y == doctest::Approx(0.1f));
}

TEST_CASE("ParticleSystem3D ray collisions keep to their budget and still stop every fast particle") {
	const glm::mat4 high = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 5.0f, 0.0f));
	ParticleSystem3DComponent ps = OneFallingParticle(200.0f);
	ps.Collision = ParticleCollision3D::Physics;
	ps.MaxCollisionQueries = 10;
	ps.DieOnCollision = true;
	ps.SetEmitterWorld(high);
	ps.Emit(40);
	Floor floor;
	uint32_t remaining = 1000;
	ParticleCollisionQuery3D query{ &Floor::Cast, &floor, &remaining };
	// Every particle is far below the floor after one step; those that waited are caught from where they were last tested.
	for (size_t left : { 30u, 20u, 10u, 0u }) {
		floor.Casts = 0;
		ps.Simulate(0.1f, high, ParticleQualityLevel::High, &query);
		CHECK(floor.Casts == 10);
		CHECK(ps.GetParticleCount() == left);
	}
	CHECK(remaining == 960);

	ps.Emit(40);
	remaining = 3; // what other systems left of the scene's budget
	floor.Casts = 0;
	ps.Simulate(0.1f, high, ParticleQualityLevel::High, &query);
	CHECK(floor.Casts == 3);
	remaining = 1000;
	floor.Casts = 0;
	ps.Simulate(0.1f, high, ParticleQualityLevel::Medium, &query);
	CHECK(floor.Casts == 5);
}

TEST_CASE("ParticleSystem3D sub-emitters fire once per event, end in cycles and survive a missing target") {
	auto scene = Scene::CreateDetachedScene("SubEmitters");
	auto step = [&](float dt) { Particle3DUpdateSystem::Step(*scene, dt, ParticleQualityLevel::High); };

	ParticleSystem3DComponent quiet = OneFallingParticle(0.0f);
	Entity target = AddSystem(*scene, quiet);
	ParticleSystem3DComponent rocket = OneFallingParticle(0.0f);
	rocket.LifeTime = 0.05f;
	rocket.OnBirth = { target.GetHandle(), 1 };
	rocket.OnDeath = { target.GetHandle(), 10 };
	Entity source = AddSystem(*scene, rocket);
	auto particles = [](Entity entity) { return entity.GetComponent<ParticleSystem3DComponent>().GetParticleCount(); };

	source.GetComponent<ParticleSystem3DComponent>().Emit(2);
	step(0.01f);
	CHECK(particles(target) == 2);
	step(0.1f);
	CHECK(particles(source) == 0);
	CHECK(particles(target) == 22);
	step(0.1f);
	CHECK(particles(target) == 22);

	// Stopping and clearing drops what was raised but not handed over; playing again starts clean.
	source.GetComponent<ParticleSystem3DComponent>().Emit(2);
	source.GetComponent<ParticleSystem3DComponent>().StopAndReset();
	step(0.01f);
	CHECK(particles(target) == 22);
	source.GetComponent<ParticleSystem3DComponent>().Play();
	source.GetComponent<ParticleSystem3DComponent>().Emit(1);
	step(0.01f);
	CHECK(particles(target) == 23);

	// A disabled target gets nothing, a destroyed one is ignored.
	target.AddComponent<DisabledTag>();
	source.GetComponent<ParticleSystem3DComponent>().Emit(1);
	step(0.01f);
	CHECK(particles(target) == 23);
	scene->GetRegistry().destroy(target.GetHandle());
	source.GetComponent<ParticleSystem3DComponent>().Emit(1);
	step(0.1f);
	CHECK(particles(source) == 0);

	// Two systems that spawn each other: 1 + 2 + 4 + 8, then the chain ends.
	Entity a = AddSystem(*scene, quiet), b = AddSystem(*scene, quiet);
	a.GetComponent<ParticleSystem3DComponent>().OnBirth = { b.GetHandle(), 2 };
	b.GetComponent<ParticleSystem3DComponent>().OnBirth = { a.GetHandle(), 2 };
	a.GetComponent<ParticleSystem3DComponent>().Emit(1);
	for (int i = 0; i < 12; ++i) step(0.01f);
	CHECK(particles(a) + particles(b) == 15);
}

TEST_CASE("Gradient interpolates distinct short spans and handles coincident keys") {
	Gradient gradient;
	gradient.ColorKeys = { { 0, 0, 1, 0 }, { 8e-7f, 1, 0, 1 }, { 1, 1, 0, 1 } };
	gradient.AlphaKeys = { { 0, 0 }, { 8e-7f, 1 }, { 1, 1 } };
	const auto middle = gradient.Evaluate(4e-7f);
	CHECK(middle.r == 0.5f);
	CHECK(middle.g == 0.5f);
	CHECK(middle.b == 0.5f);
	CHECK(middle.a == 0.5f);
	CHECK(gradient.EvaluateRGB(8e-7f).r == 1.0f);
	CHECK(gradient.EvaluateAlpha(8e-7f) == 1.0f);
	gradient.ColorKeys[1].Position = gradient.AlphaKeys[1].Position = 0.0f;
	CHECK(gradient.EvaluateRGB(0).r == 0.0f);
	CHECK(gradient.EvaluateAlpha(0) == 0.0f);
	CHECK(gradient.EvaluateRGB(4e-7f).r == 1.0f);
	CHECK(gradient.EvaluateAlpha(4e-7f) == 1.0f);
}
