#include "pch.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"

#include "Graphics/ParticleQualityPolicy.hpp"
#include "Math/Random.hpp"
#include "Jobs/ParallelFor.hpp"

#if FUNKE_WITH_APPLICATION
#include "Core/Application.hpp"
#endif

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace Funke {
	namespace {
		std::atomic<uint32_t> g_GpuSlotLimit{ 0 };
		// Updates kept for a system nobody draws (a minimized window). Beyond it pairs are folded into one.
		constexpr size_t k_MaxGpuSteps = 64;

		ParticleQualityLevel GetActiveParticleQuality() {
#if FUNKE_WITH_APPLICATION
			if (const Application* application = Application::GetInstance()) {
				return application->GetEffectiveGraphicsSettings().ParticleQuality;
			}
#endif
			return ParticleQualityLevel::High;
		}

		float Vary(float value, float variation) {
			const float v = std::clamp(variation, 0.0f, 1.0f);
			return v > 0.0f ? value * (1.0f + Random::NextFloat(-v, v)) : value;
		}

		Vec3 RandomUnitVector() {
			const float z = Random::NextFloat(-1.0f, 1.0f);
			const float phi = Random::NextFloat(glm::two_pi<float>());
			const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
			return { r * std::cos(phi), z, r * std::sin(phi) };
		}
	}

	void ParticleSystem3DComponent::ResetSimulation() {
		m_Particles.clear();
		m_Events.clear();
		m_NextQuery = 0;
		m_Gpu.Steps.clear();
		m_Gpu.Cohorts.clear();
		m_Gpu.Tail = m_Gpu.Head;
		m_EmitAccumulator = 0.0f;
		for (Burst& burst : m_Bursts) {
			burst.TimeUntilNext = 0.0f;
		}
	}

	void ParticleSystem3DComponent::Emit(size_t count) {
		const ParticleQualityLevel quality = GetActiveParticleQuality();
		// Emitted particles must move and expire even while the system is stopped.
		m_IsSimulating = true;
		SyncSimulationMode();
		EmitInternal(ParticleQualityPolicy::ScaleCount(count, quality), quality);
	}

	void ParticleSystem3DComponent::Simulate(float deltaTime, const glm::mat4& emitterWorld, ParticleQualityLevel quality,
		const ParticleCollisionQuery3D* query) {
		m_EmitterWorld = emitterWorld;
		SyncSimulationMode();
		m_EventLimit = static_cast<size_t>(static_cast<float>(k_MaxEventsPerUpdate) * ParticleQualityPolicy::Density(quality));
		if (quality == ParticleQualityLevel::Off) {
			m_Particles.clear();
			m_Events.clear();
			RetireGpu(0);
			m_EmitAccumulator = 0.0f;
			return;
		}

		const uint32_t maxParticles = ParticleQualityPolicy::EffectiveLimit(MaxParticles, quality);
		if (m_Particles.size() > maxParticles) {
			m_Particles.erase(m_Particles.begin(), m_Particles.begin() + static_cast<std::ptrdiff_t>(m_Particles.size() - maxParticles));
		}
		RetireGpu(maxParticles);
		if (deltaTime <= 0.0f) return;

		if (m_IsEmitting) {
			const float toEmit = std::max(EmitOverTime, 0.0f) * ParticleQualityPolicy::Density(quality) * deltaTime + m_EmitAccumulator;
			const float whole = std::floor(toEmit);
			m_EmitAccumulator = toEmit - whole;
			EmitInternal(static_cast<size_t>(whole), quality);

			for (Burst& burst : m_Bursts) {
				// Starts at 0, so a burst fires on the first update after Play, then every Interval.
				burst.TimeUntilNext -= deltaTime;
				if (burst.TimeUntilNext <= 0.0f) {
					EmitInternal(ParticleQualityPolicy::ScaleCount(burst.Count, quality), quality);
					burst.TimeUntilNext = std::max(burst.Interval, 0.001f);
				}
			}
		}

		if (!m_IsSimulating) return;

		Vec3 gravity(0.0f);
		if (UseGravity) {
			gravity = Gravity;
			// Gravity is authored in world space; local-space particles need it in emitter axes.
			const glm::mat3 basis(emitterWorld);
			if (SimulationSpace == ParticleSpace3D::Local && std::abs(glm::determinant(basis)) > 1e-12f) {
				gravity = glm::inverse(basis) * Gravity;
			}
		}
		const float damping = std::max(0.0f, 1.0f - std::max(Drag, 0.0f) * deltaTime);
		if (m_Gpu.Active) {
			SimulateGpu(deltaTime, gravity, damping);
			return;
		}
		auto integrate = [&](size_t begin, size_t end) {
			for (Particle& particle : std::span(m_Particles).subspan(begin, end - begin)) {
				particle.Velocity = (particle.Velocity + gravity * deltaTime) * damping;
				particle.Position += particle.Velocity * deltaTime;
				particle.Rotation += particle.AngularVelocity * deltaTime;
				particle.LifeTime -= deltaTime;

				if (ScaleOverLifetimeEnabled || ColorOverLifetimeEnabled) {
					const float age01 = particle.StartLifeTime > 0.0f
						? std::clamp(1.0f - particle.LifeTime / particle.StartLifeTime, 0.0f, 1.0f)
						: 1.0f;
					if (ScaleOverLifetimeEnabled) {
						particle.Size = particle.StartSize * ScaleOverLifetime.Evaluate(age01);
					}
					if (ColorOverLifetimeEnabled) {
						particle.Color = particle.StartColor * ColorOverLifetime.Evaluate(age01);
					}
				}
			}

		};
		const int workers = JobSystem::GetWorkerCount();
		const size_t threshold = ScaleOverLifetimeEnabled || ColorOverLifetimeEnabled ? 8192 : 32768;
		if (JobSystem::CanParallelize(ParallelWorkload::Particles) && m_Particles.size() >= threshold) {
			const size_t grain = std::max<size_t>(2048, (m_Particles.size() + workers * 2 - 1) / (workers * 2));
			ParallelFor(0, m_Particles.size(), integrate, grain);
		} else {
			integrate(0, m_Particles.size());
		}

		if (Collision != ParticleCollision3D::Off) Collide(gravity, deltaTime, quality, query);

		if (OnDeath.Target != entt::null) {
			const bool local = SimulationSpace == ParticleSpace3D::Local;
			for (const Particle& particle : m_Particles) {
				if (particle.LifeTime > 0.0f) continue;
				Raise(ParticleEvent3D::Death, particle, local ? Vec3(m_EmitterWorld * glm::vec4(particle.Position, 1.0f)) : particle.Position,
					local ? glm::mat3(m_EmitterWorld) * particle.Velocity : particle.Velocity);
			}
		}
		m_Particles.erase(std::remove_if(m_Particles.begin(), m_Particles.end(),
			[](const Particle& p) { return p.LifeTime <= 0.0f; }), m_Particles.end());
	}

	void ParticleSystem3DComponent::Raise(ParticleEvent3D event, const Particle& particle, const Vec3& position, const Vec3& direction) {
		if (GetSubEmitter(event).Target == entt::null || particle.Generation >= k_MaxSubEmitterGeneration || m_Events.size() >= m_EventLimit) return;
		const float length = glm::length(direction);
		m_Events.push_back({ event, particle.Generation, position, length > 1e-6f ? direction / length : Vec3(0.0f, 1.0f, 0.0f), particle.Color });
	}

	void ParticleSystem3DComponent::Collide(const Vec3& gravity, float deltaTime, ParticleQualityLevel quality, const ParticleCollisionQuery3D* query) {
		const size_t count = m_Particles.size();
		if (count == 0) return;
		const bool local = SimulationSpace == ParticleSpace3D::Local;
		const glm::mat3 basis = local ? glm::mat3(m_EmitterWorld) : glm::mat3(1.0f);
		if (local && std::abs(glm::determinant(basis)) <= 1e-12f) return;
		const glm::mat3 inverseBasis = local ? glm::inverse(basis) : basis;
		const Vec3 origin = local ? Vec3(m_EmitterWorld[3]) : Vec3(0.0f);
		// Below this speed a particle rests: gravity alone rebuilds it every update.
		const float restSpeed = glm::length(basis * gravity) * deltaTime * 2.0f + 1e-3f;

		auto respond = [&](Particle& particle, const Vec3& position, const Vec3& velocity, const Vec3& normal) {
			const float into = glm::dot(velocity, normal);
			Vec3 reflected = velocity;
			if (into < 0.0f) {
				const float away = -into * std::clamp(Bounce, 0.0f, 1.0f);
				reflected = (velocity - normal * into) * (1.0f - std::clamp(Friction, 0.0f, 1.0f)) + normal * (away > restSpeed ? away : 0.0f);
			}
			particle.Position = inverseBasis * (position - origin);
			particle.Velocity = inverseBasis * reflected;
			if (!std::exchange(particle.Touching, true)) Raise(ParticleEvent3D::Collision, particle, position, normal);
			if (DieOnCollision) particle.LifeTime = 0.0f;
		};

		if (Collision == ParticleCollision3D::Plane) {
			const float length = glm::length(PlaneNormal);
			if (length <= 1e-6f) return;
			const Vec3 normal = PlaneNormal / length;
			for (Particle& particle : m_Particles) {
				if (particle.LifeTime <= 0.0f) continue;
				const Vec3 position = basis * particle.Position + origin;
				const float depth = glm::dot(position - PlanePoint, normal) - particle.Size * CollisionRadius;
				if (depth > 0.0f) {
					if (depth > particle.Size * 0.01f) particle.Touching = false;
					continue;
				}
				respond(particle, position - normal * depth, basis * particle.Velocity, normal);
			}
			return;
		}

		if (!query || !query->Cast) return;
		size_t budget = std::min<size_t>(count, static_cast<size_t>(std::ceil(static_cast<float>(MaxCollisionQueries) * ParticleQualityPolicy::Density(quality))));
		if (query->Remaining) budget = std::min<size_t>(budget, *query->Remaining);
		if (m_NextQuery >= count) m_NextQuery = 0;
		size_t used = 0;
		for (size_t visited = 0; visited < count && used < budget; ++visited) {
			Particle& particle = m_Particles[m_NextQuery];
			m_NextQuery = m_NextQuery + 1 == count ? 0 : m_NextQuery + 1;
			const Vec3 position = basis * particle.Position + origin;
			const Vec3 move = position - particle.Tested;
			const float distance = glm::length(move);
			if (distance <= 1e-6f) continue;
			const float radius = std::max(particle.Size * CollisionRadius, 1e-3f);
			++used;
			ParticleHit3D hit;
			if (query->Cast(query->User, particle.Tested, position + move * (radius / distance), hit)) {
				respond(particle, hit.Point + hit.Normal * radius, basis * particle.Velocity, hit.Normal);
				particle.Tested = basis * particle.Position + origin;
			}
			else {
				particle.Touching = false;
				particle.Tested = position;
			}
		}
		if (query->Remaining) *query->Remaining -= static_cast<uint32_t>(used);
	}

	void ParticleSystem3DComponent::EmitFromEvent(const ParticleEventRecord3D& event, size_t count, ParticleQualityLevel quality) {
		if (quality == ParticleQualityLevel::Off || count == 0) return;
		m_IsSubEmitter = true;
		m_IsSimulating = true;
		SyncSimulationMode();
		const Vec3 up = event.Direction;
		const Vec3 side = glm::normalize(glm::cross(std::abs(up.y) < 0.99f ? Vec3(0.0f, 1.0f, 0.0f) : Vec3(1.0f, 0.0f, 0.0f), up));
		const glm::mat4 pose(glm::vec4(side, 0.0f), glm::vec4(up, 0.0f), glm::vec4(glm::cross(side, up), 0.0f), glm::vec4(event.Position, 1.0f));

		const glm::mat4 emitter = std::exchange(m_EmitterWorld, pose);
		const size_t first = m_Particles.size();
		EmitInternal(ParticleQualityPolicy::ScaleCount(count, quality), quality, static_cast<uint8_t>(event.Generation + 1));
		m_EmitterWorld = emitter;
		if (SimulationSpace != ParticleSpace3D::Local || std::abs(glm::determinant(glm::mat3(emitter))) <= 1e-12f) return;
		// EmitInternal left them relative to the event's pose.
		const glm::mat4 toLocal = glm::inverse(emitter) * pose;
		for (Particle& particle : std::span(m_Particles).subspan(first)) {
			particle.Position = Vec3(toLocal * glm::vec4(particle.Position, 1.0f));
			particle.Velocity = glm::mat3(toLocal) * particle.Velocity;
		}
	}

	uint32_t ParticleSystem3DComponent::GetGpuSlotLimit() noexcept { return g_GpuSlotLimit.load(std::memory_order_relaxed); }
	void ParticleSystem3DComponent::SetGpuSlotLimit(uint32_t slots) noexcept { g_GpuSlotLimit.store(slots, std::memory_order_relaxed); }

	void ParticleSystem3DComponent::SyncSimulationMode() {
		const bool gpu = RunsOnGpu();
		if (gpu == m_Gpu.Active) return;
		m_Particles.clear();
		m_Gpu = {};
		m_Gpu.Active = gpu;
		if (gpu) m_Gpu.Token = std::make_shared<uint32_t>(static_cast<uint32_t>(Random::NextFloat() * 4294967040.0f));
	}

	float ParticleSystem3DComponent::GpuCohort::Survival() const {
		if (Age < LifeMin) return 1.0f;
		return Age < LifeMax ? (LifeMax - Age) / (LifeMax - LifeMin) : 0.0f;
	}

	size_t ParticleSystem3DComponent::EstimateGpuAlive() const noexcept {
		double alive = 0.0;
		for (const GpuCohort& cohort : m_Gpu.Cohorts) alive += cohort.Count * static_cast<double>(cohort.Survival());
		return static_cast<size_t>(alive + 0.5);
	}

	// Drops the oldest particles until about maxParticles are left.
	void ParticleSystem3DComponent::RetireGpu(uint32_t maxParticles) {
		if (!m_Gpu.Active || m_Gpu.Cohorts.empty()) return;
		if (maxParticles == 0) {
			m_Gpu.Steps.clear();
			m_Gpu.Cohorts.clear();
			m_Gpu.Tail = m_Gpu.Head;
			return;
		}
		double excess = static_cast<double>(EstimateGpuAlive()) - maxParticles;
		auto cohort = m_Gpu.Cohorts.begin();
		while (excess >= 1.0 && cohort != m_Gpu.Cohorts.end()) {
			const double survival = cohort->Survival();
			const uint32_t dropped = survival > 0.0
				? static_cast<uint32_t>(std::min<double>(cohort->Count, std::ceil(excess / survival))) : cohort->Count;
			excess -= dropped * survival;
			cohort->Count -= dropped;
			m_Gpu.Tail += dropped;
			if (cohort->Count != 0) break;
			++cohort;
		}
		m_Gpu.Cohorts.erase(m_Gpu.Cohorts.begin(), cohort);
	}

	void ParticleSystem3DComponent::EmitGpu(size_t count, uint32_t maxParticles) {
		const size_t alive = EstimateGpuAlive();
		if (count == 0 || alive >= maxParticles) return;
		count = std::min<size_t>(count, maxParticles - alive);
		const uint32_t room = GetGpuSlotLimit() - GetGpuSpan();
		if (count > room) {
			static bool s_Logged = false;
			if (!std::exchange(s_Logged, true)) {
				FNK_CORE_WARN_TAG("ParticleSystem3D", "A GPU particle system reached this device's limit of {} slots; it emits fewer particles", GetGpuSlotLimit());
			}
			count = room;
			if (count == 0) return;
		}

		ParticleGpuStep born;
		born.Emitter = m_EmitterWorld;
		born.BoxHalfDelta = glm::vec4(glm::abs(BoxSize) * 0.5f, 0.0f);
		born.Color = { Color.r, Color.g, Color.b, Color.a };
		born.Shape = { std::max(Radius, 0.0f), glm::radians(std::clamp(ConeAngle, 0.0f, 89.9f)), Speed, std::clamp(SpeedVariation, 0.0f, 1.0f) };
		born.Life = { LifeTime, std::clamp(LifeTimeVariation, 0.0f, 1.0f), Size, std::clamp(SizeVariation, 0.0f, 1.0f) };
		born.Misc = { AngularVelocity, 0.0f, 0.0f, 0.0f };
		born.Flags = { 0u, *m_Gpu.Token, static_cast<uint32_t>(Shape),
			(SimulationSpace == ParticleSpace3D::World ? ParticleGpuStep::World : 0u) | (EmitFromSurface ? ParticleGpuStep::Surface : 0u)
			| (RandomRotation ? ParticleGpuStep::RandomRotation : 0u) | (UseRandomColors ? ParticleGpuStep::RandomColors : 0u) };
		const uint32_t births = static_cast<uint32_t>(count);
		born.Range.z = m_Gpu.Head;

		// Bursts and script calls within one frame share a step.
		ParticleGpuStep* step = !m_Gpu.Steps.empty() && m_Gpu.Steps.back().BoxHalfDelta.w == 0.0f ? &m_Gpu.Steps.back() : nullptr;
		if (step) {
			ParticleGpuStep same = *step;
			same.Range = born.Range;
			if (std::memcmp(&same, &born, sizeof(born)) != 0) step = nullptr;
		}
		if (!step) step = &m_Gpu.Steps.emplace_back(born);
		m_Gpu.Head += births;
		step->Range.w += births;
		step->Range.x = m_Gpu.Tail;
		step->Range.y = GetGpuSpan();

		const float lifeMin = std::max(LifeTime * (1.0f - born.Life.y), 0.001f);
		const float lifeMax = std::max(LifeTime * (1.0f + born.Life.y), 0.001f);
		if (!m_Gpu.Cohorts.empty()) {
			GpuCohort& last = m_Gpu.Cohorts.back();
			// Bounds the list for long-lived particles; the count then lags by under a percent of the life time.
			if (last.LifeMin == lifeMin && last.LifeMax == lifeMax && last.Open <= lifeMax / 128.0f) {
				last.Count += births;
				last.Age = 0.0f;
				return;
			}
		}
		m_Gpu.Cohorts.push_back({ births, 0.0f, 0.0f, lifeMin, lifeMax });
	}

	void ParticleSystem3DComponent::ShiftOrigin(const glm::dvec3& delta) {
		const auto moved = [&delta](const Vec3& position) { return Vec3(glm::dvec3(position) - delta); };
		m_EmitterWorld[3] = glm::vec4(moved(Vec3(m_EmitterWorld[3])), 1.0f);
		for (ParticleEventRecord3D& event : m_Events) event.Position = moved(event.Position);
		if (SimulationSpace != ParticleSpace3D::World) return;
		for (Particle& particle : m_Particles) {
			particle.Position = moved(particle.Position);
			particle.Tested = moved(particle.Tested);
		}
		if (m_Gpu.Head == m_Gpu.Tail) return;
		// A step of its own: the steps before it still hold births at the old coordinates.
		ParticleGpuStep& step = m_Gpu.Steps.emplace_back();
		step.OriginShift = glm::vec4(-Vec3(delta), 0.0f);
		step.Range = { m_Gpu.Tail, GetGpuSpan(), m_Gpu.Head, 0u };
		FoldGpuSteps();
	}

	void ParticleSystem3DComponent::SimulateGpu(float deltaTime, const Vec3& gravity, float damping) {
		if (m_Gpu.Head == m_Gpu.Tail) return;
		std::vector<ParticleGpuStep>& steps = m_Gpu.Steps;
		if (steps.empty() || steps.back().BoxHalfDelta.w != 0.0f) steps.emplace_back();
		ParticleGpuStep& step = steps.back();
		step.GravityDamping = glm::vec4(gravity, damping);
		step.BoxHalfDelta.w = deltaTime;
		step.Range.x = m_Gpu.Tail;
		step.Range.y = GetGpuSpan();

		size_t expired = 0;
		for (GpuCohort& cohort : m_Gpu.Cohorts) {
			cohort.Age += deltaTime;
			cohort.Open += deltaTime;
		}
		while (expired < m_Gpu.Cohorts.size() && m_Gpu.Cohorts[expired].Survival() <= 0.0f) m_Gpu.Tail += m_Gpu.Cohorts[expired++].Count;
		m_Gpu.Cohorts.erase(m_Gpu.Cohorts.begin(), m_Gpu.Cohorts.begin() + static_cast<std::ptrdiff_t>(expired));

		FoldGpuSteps();
	}

	// Updates the renderer has not run (a system out of view) are merged in pairs, so the list stays short.
	void ParticleSystem3DComponent::FoldGpuSteps() {
		std::vector<ParticleGpuStep>& steps = m_Gpu.Steps;
		if (steps.size() <= k_MaxGpuSteps) return;
		size_t kept = 0;
		for (size_t i = 0; i < steps.size(); i += 2) {
			if (i + 1 == steps.size()) {
				steps[kept++] = steps[i];
				break;
			}
			const ParticleGpuStep& first = steps[i];
			const ParticleGpuStep& second = steps[i + 1];
			ParticleGpuStep folded = second.Range.w != 0 ? second : first;
			folded.GravityDamping = second.GravityDamping;
			folded.GravityDamping.w *= first.GravityDamping.w;
			folded.BoxHalfDelta.w = first.BoxHalfDelta.w + second.BoxHalfDelta.w;
			folded.Misc.y = 1.0f;
			// The shader does not shift the births of a step; those of the first one are moved here.
			folded.OriginShift = first.OriginShift + second.OriginShift;
			if (second.Range.w == 0 && (first.Flags.w & ParticleGpuStep::World) != 0) folded.Emitter[3] += second.OriginShift;
			if (first.Range.w != 0) {
				folded.Range.z = first.Range.z;
				folded.Range.w = first.Range.w + second.Range.w;
			}
			const uint32_t end = second.Range.x + second.Range.y;
			folded.Range.y = std::min(end - first.Range.x, GetGpuSlotLimit());
			folded.Range.x = end - folded.Range.y;
			steps[kept++] = folded;
		}
		steps.resize(kept);
	}

	void ParticleSystem3DComponent::EmitInternal(size_t count, ParticleQualityLevel quality, uint8_t generation) {
		const uint32_t maxParticles = ParticleQualityPolicy::EffectiveLimit(MaxParticles, quality);
		if (m_Gpu.Active) {
			EmitGpu(count, maxParticles);
			return;
		}
		if (count == 0 || m_Particles.size() >= maxParticles) return;
		count = std::min<size_t>(count, maxParticles - m_Particles.size());
		// Grows by at least half: an exact size would copy every particle on each emission.
		if (const size_t needed = m_Particles.size() + count; needed > m_Particles.capacity())
			m_Particles.reserve(std::min<size_t>(std::max(needed, m_Particles.capacity() * 3 / 2), maxParticles));

		const float radius = std::max(Radius, 0.0f);
		const float coneAngle = glm::radians(std::clamp(ConeAngle, 0.0f, 89.9f));
		const glm::mat3 basis(m_EmitterWorld);
		const bool world = SimulationSpace == ParticleSpace3D::World;

		for (size_t i = 0; i < count; ++i) {
			Vec3 position(0.0f);
			Vec3 direction(0.0f, 1.0f, 0.0f);
			switch (Shape) {
				case ParticleShape3D::Sphere:
				case ParticleShape3D::Hemisphere: {
					direction = RandomUnitVector();
					if (Shape == ParticleShape3D::Hemisphere) direction.y = std::abs(direction.y);
					// cbrt keeps the volume density uniform.
					position = direction * (EmitFromSurface ? radius : radius * std::cbrt(Random::NextFloat()));
					break;
				}
				case ParticleShape3D::Cone: {
					const float phi = Random::NextFloat(glm::two_pi<float>());
					const float t = EmitFromSurface ? 1.0f : std::sqrt(Random::NextFloat());
					position = Vec3(std::cos(phi), 0.0f, std::sin(phi)) * (radius * t);
					// Particles further out lean further, so the spray fills the cone like Unity's cone shape.
					const float tilt = coneAngle * t;
					direction = { std::sin(tilt) * std::cos(phi), std::cos(tilt), std::sin(tilt) * std::sin(phi) };
					break;
				}
				case ParticleShape3D::Box: {
					const Vec3 half = glm::abs(BoxSize) * 0.5f;
					position = {
						half.x > 0.0f ? Random::NextFloat(-half.x, half.x) : 0.0f,
						half.y > 0.0f ? Random::NextFloat(-half.y, half.y) : 0.0f,
						half.z > 0.0f ? Random::NextFloat(-half.z, half.z) : 0.0f,
					};
					break;
				}
			}

			if (world) {
				position = Vec3(m_EmitterWorld * glm::vec4(position, 1.0f));
				const Vec3 worldDirection = basis * direction;
				const float length = glm::length(worldDirection);
				direction = length > 1e-6f ? worldDirection / length : Vec3(0.0f, 1.0f, 0.0f);
			}

			Particle particle;
			particle.Position = position;
			particle.Velocity = direction * Vary(Speed, SpeedVariation);
			particle.StartLifeTime = std::max(Vary(LifeTime, LifeTimeVariation), 0.001f);
			particle.LifeTime = particle.StartLifeTime;
			particle.StartSize = std::max(Vary(Size, SizeVariation), 0.0f);
			particle.Size = particle.StartSize;
			particle.Rotation = RandomRotation ? Random::NextFloat(360.0f) : 0.0f;
			particle.AngularVelocity = AngularVelocity;
			particle.StartColor = UseRandomColors ? Random::NextColor() : Color;
			particle.Color = particle.StartColor;
			if (ScaleOverLifetimeEnabled) particle.Size = particle.StartSize * ScaleOverLifetime.Evaluate(0.0f);
			if (ColorOverLifetimeEnabled) particle.Color = particle.StartColor * ColorOverLifetime.Evaluate(0.0f);
			particle.Generation = generation;
			particle.Tested = world ? particle.Position : Vec3(m_EmitterWorld * glm::vec4(particle.Position, 1.0f));
			if (OnBirth.Target != entt::null) Raise(ParticleEvent3D::Birth, particle, particle.Tested, world ? particle.Velocity : basis * particle.Velocity);
			m_Particles.push_back(particle);
		}
	}

}
