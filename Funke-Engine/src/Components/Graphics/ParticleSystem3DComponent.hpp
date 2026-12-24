#pragma once
#include "Core/Export.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Collections/Color.hpp"
#include "Collections/Curve.hpp"
#include "Collections/Gradient.hpp"
#include "Collections/Vec2.hpp"
#include "Scene/EntityHandle.hpp"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace Funke {

	// Cone and Hemisphere open along the emitter's local +Y; Box emits along local +Y.
	enum class ParticleShape3D : uint8_t {
		Sphere,
		Hemisphere,
		Cone,
		Box
	};

	enum class ParticleSpace3D : uint8_t {
		Local,
		World
	};

	enum class ParticleBlendMode3D : uint8_t {
		Alpha,
		Additive
	};

	enum class ParticleRenderMode3D : uint8_t { Billboard, StretchedBillboard, Mesh };
	enum class ParticleSimulation3D : uint8_t { Cpu, Gpu };

	enum class ParticleCollision3D : uint8_t { Off, Plane, Physics };
	enum class ParticleEvent3D : uint8_t { Birth, Collision, Death };

	struct ParticleHit3D {
		Vec3 Point{ 0.0f };
		Vec3 Normal{ 0.0f, 1.0f, 0.0f };
	};

	// Lets the owner answer Physics collisions; the component itself knows neither scene nor physics.
	struct ParticleCollisionQuery3D {
		bool (*Cast)(void* user, const Vec3& from, const Vec3& to, ParticleHit3D& hit) = nullptr;
		void* User = nullptr;
		// Rays left for every system that shares this query in the current update.
		uint32_t* Remaining = nullptr;
	};

	// World space. The owner hands it to the sub-emitter named for its event.
	struct ParticleEventRecord3D {
		ParticleEvent3D Event = ParticleEvent3D::Birth;
		uint8_t Generation = 0;
		Vec3 Position{ 0.0f };
		// Surface normal for Collision, else the direction of flight.
		Vec3 Direction{ 0.0f, 1.0f, 0.0f };
		Funke::Color Color{ Funke::Color::White() };
	};

	// One update of a GPU-simulated system; uploaded as is (the "Step" uniform of Renderer3DGpuParticles.cpp).
	// Particles have a running index; its low bits are the slot in the pool, a ring from oldest to newest.
	struct ParticleGpuStep {
		glm::mat4 Emitter{ 1.0f };
		glm::vec4 GravityDamping{ 0.0f, 0.0f, 0.0f, 1.0f };
		glm::vec4 BoxHalfDelta{ 0.0f };                       // w = seconds
		glm::vec4 Color{ 1.0f };
		glm::vec4 Shape{ 0.0f };                              // radius, cone half angle (radians), speed, speed variation
		glm::vec4 Life{ 0.0f };                               // life time, variation, size, variation
		glm::vec4 Misc{ 0.0f };                               // angular velocity, 1 = spread the births over the step
		glm::uvec4 Range{ 0u };                               // first particle, count, first born, born count
		glm::uvec4 Flags{ 0u };                               // slot mask (set by the renderer), seed, shape, bits below
		glm::vec4 OriginShift{ 0.0f };                        // moves the particles that already exist, before anything else
		enum Bits : uint32_t { World = 1, Surface = 2, RandomRotation = 4, RandomColors = 8 };
	};
	static_assert(sizeof(ParticleGpuStep) == 208);

	struct Particle3D {
		// World space, or emitter-local when SimulationSpace is Local.
		Vec3 Position{ 0.0f };
		Vec3 Velocity{ 0.0f };
		Funke::Color Color{ Funke::Color::White() };
		Funke::Color StartColor{ Funke::Color::White() };
		float Size = 1.0f;
		float StartSize = 1.0f;
		// Degrees around the view axis.
		float Rotation = 0.0f;
		float AngularVelocity = 0.0f;
		float LifeTime = 1.0f;
		float StartLifeTime = 1.0f;
		// Where the last Physics ray ended, so a particle that waits for its turn cannot pass through a wall.
		Vec3 Tested{ 0.0f };
		// How many sub-emitters led to this particle.
		uint8_t Generation = 0;
		// Touching since the last collision event: resting on a surface is one event, not one per update.
		bool Touching = false;
	};

	// Holds no scene pointers: the caller passes the emitter's world matrix to Simulate, so value copies stay valid.
	class FUNKE_API ParticleSystem3DComponent {
	public:
		using Particle = Particle3D;

		struct Burst {
			uint32_t Count{ 10 };
			float Interval{ 1.0f };
			float TimeUntilNext{ 0.0f };
		};

		bool PlayOnAwake = true;

		float LifeTime = 2.0f;
		float Speed = 2.0f;
		float Size = 0.25f;
		// Fractions in [0, 1]: each particle draws its value from base * (1 +- variation).
		float LifeTimeVariation = 0.0f;
		float SpeedVariation = 0.0f;
		float SizeVariation = 0.0f;
		bool RandomRotation = false;
		// Degrees per second around the view axis.
		float AngularVelocity = 0.0f;
		bool UseGravity = false;
		Vec3 Gravity{ 0.0f, -9.81f, 0.0f };
		// Fraction of velocity lost per second.
		float Drag = 0.0f;
		bool UseRandomColors = false;

		// Particles per second.
		float EmitOverTime = 10.0f;
		ParticleSpace3D SimulationSpace = ParticleSpace3D::World;

		ParticleShape3D Shape = ParticleShape3D::Cone;
		// Sphere/Hemisphere radius, or the cone's base radius.
		float Radius = 0.25f;
		// Half angle in degrees.
		float ConeAngle = 25.0f;
		Vec3 BoxSize{ 1.0f, 1.0f, 1.0f };
		// Sphere/Hemisphere: emit from the shell only; Cone: from the base circle's edge only.
		bool EmitFromSurface = false;

		bool ScaleOverLifetimeEnabled = false;
		Curve ScaleOverLifetime;
		// Multiplies each particle's start color over its normalized age; a white gradient is a no-op.
		bool ColorOverLifetimeEnabled = false;
		Gradient ColorOverLifetime;

		// Texture asset GUID; 0 draws soft round dots.
		uint64_t Texture = 0;
		Funke::Color Color{ Funke::Color::White() };
		ParticleBlendMode3D BlendMode = ParticleBlendMode3D::Alpha;
		// Shades with the scene's ambient, directional, point and spot lights (per billboard corner, no shadows).
		bool Lit = false;
		// World distance in front of opaque geometry over which particles fade out; 0 keeps hard intersections.
		float SoftFadeDistance = 0.0f;
		ParticleRenderMode3D RenderMode = ParticleRenderMode3D::Billboard;
		float StretchSeconds = 0.1f;
		uint64_t ParticleMesh = 0;
		uint32_t MaxParticles = 1000;
		// Gpu keeps the particles in GPU buffers and never touches them one by one on the CPU. Every setting works in both;
		// devices without compute simulate on the CPU.
		ParticleSimulation3D Simulation = ParticleSimulation3D::Cpu;

		// Collisions and sub-emitters need every particle on the CPU, so either one turns GPU simulation off.
		ParticleCollision3D Collision = ParticleCollision3D::Off;
		// Plane mode, world space: particles stay on the side the normal points to.
		Vec3 PlanePoint{ 0.0f };
		Vec3 PlaneNormal{ 0.0f, 1.0f, 0.0f };
		// Fraction of the speed into the surface that is kept, and of the speed along it that is lost, per hit.
		float Bounce = 0.4f;
		float Friction = 0.1f;
		// Collision radius as a fraction of the particle's size.
		float CollisionRadius = 0.5f;
		bool DieOnCollision = false;
		// Rays per update in Physics mode, scaled by the particle quality. Particles take turns beyond it.
		uint32_t MaxCollisionQueries = 256;

		// Each names another entity whose Particle System 3D emits when a particle here is born, collides or dies.
		struct SubEmitter {
			EntityHandle Target = entt::null;
			uint32_t Count = 1;
		};
		SubEmitter OnBirth;
		SubEmitter OnCollision;
		SubEmitter OnDeath;

		// Particles of this generation raise no events, so chains and cycles of sub-emitters end.
		static constexpr uint8_t k_MaxSubEmitterGeneration = 3;
		// Events per update at High quality; more are dropped.
		static constexpr size_t k_MaxEventsPerUpdate = 256;

		void Play() { m_IsEmitting = true; m_IsSimulating = true; }
		// Freezes emission and simulation; live particles stay visible.
		void Pause() { m_IsEmitting = false; m_IsSimulating = false; }
		// Stops emission; live particles keep simulating until they expire.
		void Stop() { m_IsEmitting = false; }
		void StopAndReset() { m_IsEmitting = false; m_IsSimulating = false; ResetSimulation(); }
		void Restart() { ResetSimulation(); Play(); }
		void PlayOnAwakeIfEnabled() { if (PlayOnAwake) Play(); }

		bool IsEmitting() const { return m_IsEmitting; }
		bool IsSimulating() const { return m_IsSimulating; }
		bool IsPlaying() const { return m_IsEmitting; }

		// Emits immediately from the emitter pose of the last Simulate (or SetEmitterWorld), even while stopped.
		void Emit(size_t count);
		void SetEmitterWorld(const glm::mat4& emitterWorld) { m_EmitterWorld = emitterWorld; }
		// The world origin moved by delta (WorldOrigin): particles in world space keep their place in the world.
		void ShiftOrigin(const glm::dvec3& delta);

		// Advances emission and simulation by deltaTime; emitterWorld is the entity's Transform3D world matrix.
		void Simulate(float deltaTime, const glm::mat4& emitterWorld, ParticleQualityLevel quality = ParticleQualityLevel::High,
			const ParticleCollisionQuery3D* query = nullptr);
		// Emits at a parent particle's event, with local +Y along its direction.
		void EmitFromEvent(const ParticleEventRecord3D& event, size_t count, ParticleQualityLevel quality = ParticleQualityLevel::High);
		std::span<const ParticleEventRecord3D> GetEvents() const noexcept { return m_Events; }
		// Swaps the pending events out; events raised while they are handled wait for the next call.
		void TakeEvents(std::vector<ParticleEventRecord3D>& out) noexcept { out.clear(); m_Events.swap(out); }
		const SubEmitter& GetSubEmitter(ParticleEvent3D event) const noexcept {
			return event == ParticleEvent3D::Birth ? OnBirth : event == ParticleEvent3D::Collision ? OnCollision : OnDeath;
		}
		bool HasSubEmitters() const noexcept { return OnBirth.Target != entt::null || OnCollision.Target != entt::null || OnDeath.Target != entt::null; }

		void AddBurst(const Burst& burst) { m_Bursts.push_back(burst); }
		void RemoveBurst(size_t index) { if (index < m_Bursts.size()) m_Bursts.erase(m_Bursts.begin() + static_cast<std::ptrdiff_t>(index)); }
		void ClearBursts() { m_Bursts.clear(); }
		std::span<Burst> GetBursts() noexcept { return m_Bursts; }
		std::span<const Burst> GetBursts() const noexcept { return m_Bursts; }

		// Empty while the GPU simulates.
		std::span<const Particle> GetParticles() const noexcept { return m_Particles; }
		// An estimate from the emitted life times while the GPU simulates; exact without life time variation.
		size_t GetParticleCount() const noexcept { return m_Gpu.Active ? EstimateGpuAlive() : m_Particles.size(); }

		bool RunsOnGpu() const noexcept { 
			return Simulation == ParticleSimulation3D::Gpu && Collision == ParticleCollision3D::Off && !m_IsSubEmitter && !HasSubEmitters()
				&& GetGpuSlotLimit() != 0;
		}
		// Power of two; 0 = no GPU simulation on this device. Set by the renderer.
		static uint32_t GetGpuSlotLimit() noexcept;
		static void SetGpuSlotLimit(uint32_t slots) noexcept;

		// For the renderer: updates it has not run yet, and the running indices that may still be alive.
		std::span<const ParticleGpuStep> GetGpuSteps() const noexcept { return m_Gpu.Steps; }
		void ClearGpuSteps() const noexcept { m_Gpu.Steps.clear(); }
		uint32_t GetGpuFirst() const noexcept { return m_Gpu.Tail; }
		uint32_t GetGpuSpan() const noexcept { return m_Gpu.Head - m_Gpu.Tail; }
		// Identifies the pool; expires with the component.
		const std::shared_ptr<uint32_t>& GetGpuToken() const noexcept { return m_Gpu.Token; }

	private:
		// Particles born together. Life times are spread evenly between the two bounds.
		struct GpuCohort {
			uint32_t Count = 0;
			float Age = 0.0f;      // of the youngest
			float Open = 0.0f;     // how long it has been collecting births
			float LifeMin = 0.0f;
			float LifeMax = 0.0f;
			float Survival() const;
		};
		// A copied component starts with an empty pool: two systems must not write the same one.
		struct GpuSimulation {
			GpuSimulation() = default;
			GpuSimulation(const GpuSimulation&) {}
			GpuSimulation& operator=(const GpuSimulation& other) { if (this != &other) *this = GpuSimulation{}; return *this; }
			GpuSimulation(GpuSimulation&&) noexcept = default;
			GpuSimulation& operator=(GpuSimulation&&) noexcept = default;

			std::shared_ptr<uint32_t> Token;
			mutable std::vector<ParticleGpuStep> Steps;
			std::vector<GpuCohort> Cohorts;
			uint32_t Head = 0;
			uint32_t Tail = 0;
			bool Active = false;
		};
		size_t EstimateGpuAlive() const noexcept;
		void EmitGpu(size_t count, uint32_t maxParticles);
		void SimulateGpu(float deltaTime, const Vec3& gravity, float damping);
		void FoldGpuSteps();
		void RetireGpu(uint32_t maxParticles);
		void SyncSimulationMode();

		void EmitInternal(size_t count, ParticleQualityLevel quality, uint8_t generation = 0);
		void Collide(const Vec3& gravity, float deltaTime, ParticleQualityLevel quality, const ParticleCollisionQuery3D* query);
		void Raise(ParticleEvent3D event, const Particle& particle, const Vec3& position, const Vec3& direction);
		void ResetSimulation();

		std::vector<Particle> m_Particles;
		std::vector<Burst> m_Bursts;
		GpuSimulation m_Gpu;
		std::vector<ParticleEventRecord3D> m_Events;
		size_t m_EventLimit = k_MaxEventsPerUpdate;
		size_t m_NextQuery = 0;
		glm::mat4 m_EmitterWorld{ 1.0f };
		float m_EmitAccumulator = 0.0f;
		bool m_IsEmitting = false;
		bool m_IsSimulating = false;
		bool m_IsSubEmitter = false;
	};

}
