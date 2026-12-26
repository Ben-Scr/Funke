#pragma once
#include "Monster.hpp"

namespace Keller {
	/// Particles, shock rings, light flashes and light shafts. Everything is pooled and fades out by itself.
	class Effects {
	public:
		void Build(Scene& scene);
		void Update(float dt);
		void Burst(Fx fx, const Vec3& at, int count);
		/// A spray along a direction, for fire and splinters.
		void Jet(Fx fx, const Vec3& at, const Vec3& direction, int count);
		/// A ring that races outwards. It lies on the floor, or faces a yaw when upright.
		void Ring(const Vec3& at, float radius, uint32_t rgb, float seconds = 0.5f, bool upright = false, float yaw = 0);
		void Light(const Vec3& at, uint32_t rgb, float intensity, float seconds = 0.3f);
		void Beam(const Vec3& at, uint32_t rgb, float width, float seconds, float strength = 0.7f);

	private:
		struct Pulse { Ref E; Vec3 At{ 0.0f }; float Age = 99, Life = 1, Size = 1, Strength = 1; };
		template <size_t N> static Pulse& Oldest(std::array<Pulse, N>& pool) { return *std::max_element(pool.begin(), pool.end(), [](const Pulse& a, const Pulse& b) { return a.Age / a.Life < b.Age / b.Life; }); }
		std::array<Ref, static_cast<size_t>(Fx::Count)> m_Fx;
		std::array<Pulse, 8> m_Rings;
		std::array<Pulse, 3> m_Lights;
		std::array<Pulse, 4> m_Beams;
	};
}
