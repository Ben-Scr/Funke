#pragma once
// Building blocks for jointed toy figures: joints are empty entities, visible parts hang below them.
#include <Funke/Scripting.hpp>
#include "Core/Window.hpp"
#include "AssetIds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <string>
#include <vector>

namespace Keller {
	using namespace Funke;

	inline constexpr float k_Pi = 3.14159265f;
	inline float Sin(float turns) { return std::sin(turns * 2.0f * k_Pi); }
	inline float Damp(float from, float to, float rate, float dt) { return to + (from - to) * std::exp(-rate * dt); }
	inline Vec3 Damp(const Vec3& from, const Vec3& to, float rate, float dt) { return to + (from - to) * std::exp(-rate * dt); }
	inline float Smooth(float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
	/// Overshoots its target once, for anything that should land with a bounce.
	inline float BackOut(float x) { x = std::clamp(x, 0.0f, 1.0f) - 1.0f; return 1.0f + 2.7f * x * x * x + 1.7f * x * x; }
	inline float YawTo(const Vec3& from, const Vec3& to) { return glm::degrees(std::atan2(to.x - from.x, to.z - from.z)); }
	inline float WrapAngle(float a) { return a - 360.0f * std::floor((a + 180.0f) / 360.0f); }

	inline Color Hex(uint32_t rgb, float a = 1.0f) {
		return Color(((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, a);
	}

	inline std::mt19937& Rng() { static std::mt19937 rng{ std::random_device{}() }; return rng; }
	inline float Rand(float a, float b) { return std::uniform_real_distribution<float>(a, b)(Rng()); }
	inline int RandInt(int a, int b) { return std::uniform_int_distribution<int>(a, b)(Rng()); }
	inline bool Chance(float p) { return Rand(0.0f, 1.0f) < p; }

	/// An entity handle that starts out empty, for members and arrays.
	struct Ref : Entity { Ref() : Entity(Entity::Null) {} Ref(const Entity& e) : Entity(e) {} };

	inline Transform3DComponent& T(Entity e) { return e.GetComponent<Transform3DComponent>(); }

	inline Entity Joint(Scene& scene, Entity parent, const Vec3& pos, const Vec3& rot = Vec3(0.0f), const Vec3& scale = Vec3(1.0f)) {
		Entity e = scene.CreateRuntimeEntity();
		if (!e.HasComponent<Transform3DComponent>()) e.AddComponent<Transform3DComponent>();
		if (parent != Entity::Null) e.SetParent(parent);
		auto& t = T(e);
		t.Position = pos; t.Rotation = rot; t.Scale = scale;
		return e;
	}

	inline Entity Part(Scene& scene, Entity parent, uint64_t mesh, uint64_t material, uint32_t rgb, const Vec3& pos, const Vec3& scale,
		const Vec3& rot = Vec3(0.0f), bool shadow = true) {
		Entity e = Joint(scene, parent, pos, rot, scale);
		auto& r = e.AddComponent<MeshRendererComponent>();
		r.CustomMesh = mesh; r.Material = material; r.Color = Hex(rgb); r.CastShadows = shadow;
		return e;
	}

	/// Two eyes that blink together and look around with their pupils.
	struct Eyes {
		Entity Root = Entity::Null;
		std::array<Entity, 2> Pupils{ Entity::Null, Entity::Null };
		float Radius = 0.1f, Next = 1.0f, Blink = 1.0f;

		void Build(Scene& scene, Entity head, const Vec3& pos, float gap, float radius, uint32_t white = 0xffffff, bool angry = false) {
			Radius = radius;
			Root = Joint(scene, head, pos);
			for (int i = 0; i < 2; ++i) {
				const float side = i ? 1.0f : -1.0f;
				Part(scene, Root, Mesh::Ball, Mat::Satin, white, { side * gap * 0.5f, 0, 0 }, Vec3(radius * 2, radius * 2.1f, radius * 1.5f), {}, false);
				Pupils[i] = Part(scene, Root, Mesh::Ball, Mat::Satin, 0x1d1426, { side * gap * 0.5f, 0, radius * 0.55f }, Vec3(radius * 0.95f, radius * 1.05f, radius * 0.7f), {}, false);
				if (angry) Part(scene, Root, Mesh::RBox, Mat::Matte, 0x2a1a30, { side * gap * 0.55f, radius * 1.15f, radius * 0.4f }, Vec3(radius * 2.1f, radius * 0.55f, radius * 0.7f), { 0, 0, side * 22.0f }, false);
			}
			Next = Rand(0.5f, 4.0f);
		}
		void Update(float dt, float lookX, bool shut) {
			Next -= dt;
			if (Next < 0.0f) { Next = Chance(0.2f) ? 0.22f : Rand(1.6f, 4.8f); Blink = 0.0f; }
			Blink = std::min(1.0f, Blink + dt * 8.0f);
			T(Root).Scale.y = shut ? Damp(T(Root).Scale.y, 0.12f, 18, dt) : std::max(0.1f, std::abs(Blink * 2.0f - 1.0f));
			const float shift = std::clamp(lookX, -1.0f, 1.0f) * Radius * 0.38f;
			T(Pupils[0]).Position.x += shift - Shift;
			T(Pupils[1]).Position.x += shift - Shift;
			Shift = shift;
		}
		float Shift = 0.0f;
	};
}
