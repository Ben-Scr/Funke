#include "pch.hpp"
#include "Systems/Particle3DUpdateSystem.hpp"

#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#if FUNKE_WITH_PHYSICS3D
#include "Physics3D/PhysicsSystem3D.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#endif

namespace Funke {
	namespace {
		// Rays per update and scene, whatever the systems ask for.
		constexpr uint32_t k_MaxCollisionQueriesPerScene = 2048;

#if FUNKE_WITH_PHYSICS3D
		struct CastContext {
			const PhysicsWorld3D* World = nullptr;
			PhysicsQueryFilter3D Filter;
		};

		bool CastParticle(void* user, const Vec3& from, const Vec3& to, ParticleHit3D& out) {
			const auto& context = *static_cast<const CastContext*>(user);
			const Vec3 move = to - from;
			const float distance = glm::length(move);
			RaycastHit3D hit;
			if (!context.World->Raycast(from, move / distance, distance, hit, context.Filter)) return false;
			out = { hit.Point, hit.Normal };
			return true;
		}
#endif

		void DispatchEvents(entt::registry& registry, ParticleQualityLevel quality) {
			std::vector<ParticleEventRecord3D> events;
			for (const EntityHandle entity : registry.view<ParticleSystem3DComponent>(entt::exclude<DisabledTag>)) {
				auto& source = registry.get<ParticleSystem3DComponent>(entity);
				if (source.GetEvents().empty()) continue;
				source.TakeEvents(events);
				for (const ParticleEventRecord3D& event : events) {
					const auto& sub = source.GetSubEmitter(event.Event);
					if (sub.Target == entt::null || !registry.valid(sub.Target) || registry.all_of<DisabledTag>(sub.Target)) continue;
					if (auto* target = registry.try_get<ParticleSystem3DComponent>(sub.Target)) target->EmitFromEvent(event, sub.Count, quality);
				}
			}
		}
	}

	void Particle3DUpdateSystem::Awake(Scene& scene) {
		if (!Application::GetIsPlaying()) {
			return;
		}
		for (auto [entity, particleSystem] : scene.GetRegistry().view<ParticleSystem3DComponent>(entt::exclude<DisabledTag>).each()) {
			particleSystem.PlayOnAwakeIfEnabled();
		}
	}

	void Particle3DUpdateSystem::Update(Scene& scene) {
		const Application* application = Application::GetInstance();
		if (!application) return;
		Step(scene, Time::GetDeltaTime(), application->GetEffectiveGraphicsSettings().ParticleQuality);
	}

	void Particle3DUpdateSystem::Step(Scene& scene, float dt, ParticleQualityLevel quality) {
		auto& registry = scene.GetRegistry();
		auto view = registry.view<ParticleSystem3DComponent>(entt::exclude<DisabledTag>);
		if (view.begin() == view.end()) return;

		FUNKE_PROFILE_SCOPE("Particle3DUpdate");
		const glm::mat4 identity(1.0f);
		uint32_t remaining = k_MaxCollisionQueriesPerScene;
		ParticleCollisionQuery3D query;
		query.Remaining = &remaining;
#if FUNKE_WITH_PHYSICS3D
		CastContext context;
		context.World = PhysicsSystem3D::FindQueryWorld(scene);
		context.Filter.IgnoreScene = &scene;
		if (context.World) {
			query.Cast = &CastParticle;
			query.User = &context;
		}
#endif
		for (auto [entity, particleSystem] : view.each()) {
			const auto* transform = registry.try_get<Transform3DComponent>(entity);
#if FUNKE_WITH_PHYSICS3D
			context.Filter.IgnoreEntity = entity;
#endif
			particleSystem.Simulate(dt, transform ? transform->WorldMatrix : identity, quality, &query);
		}
		DispatchEvents(registry, quality);
	}
}
