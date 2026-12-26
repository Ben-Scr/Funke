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

	/// A damped spring for everything that trails behind: hats, plaits, keys, cloth.
	struct Spring {
		float X = 0, V = 0;
		float Step(float target, float stiffness, float damping, float dt) {
			for (float left = dt; left > 0; left -= 1 / 120.0f) { const float h = std::min(left, 1 / 120.0f); V += ((target - X) * stiffness - V * damping) * h; X += V * h; }
			return X;
		}
	};

	/// The soft dark spot below a figure. It shrinks and pales as the figure leaves the ground.
	struct Shadow {
		Entity E = Entity::Null;
		void Build(Scene& scene) { E = Part(scene, Entity::Null, Mesh::Quad, Mat::Shade, 0x07030d, Vec3(0.0f), Vec3(1.0f), {}, false); }
		void Place(const Vec3& at, float width, float depth, float height, float strength = 0.62f) {
			const float k = 1.0f / (1.0f + std::max(0.0f, height) * 1.3f);
			auto& t = T(E); t.Position = { at.x, 0.02f, at.z }; t.Scale = { std::max(0.01f, width * (0.7f + 0.3f * k)), 1, std::max(0.01f, depth * (0.7f + 0.3f * k)) };
			E.GetComponent<MeshRendererComponent>().Color.a = strength * k;
		}
	};

	/// Turns every part of a figure white for a moment. The toy shader reads colours above 2 as "flash".
	struct Flash {
		std::vector<Entity> Parts;
		float Left = 0;
		void Collect(Entity root) { if (root.HasComponent<MeshRendererComponent>()) Parts.push_back(root); for (const EntityHandle child : root.GetChildren()) Collect(root.GetScene()->GetEntity(child)); }
		void Hit(Entity root, float seconds = 0.09f) { if (Left > 0) return; Parts.clear(); Collect(root); for (Entity e : Parts) Shift(e, 2.0f); Left = seconds; }
		void Update(float dt) { if (Left <= 0 || (Left -= dt) > 0) return; for (Entity e : Parts) if (e.IsValid()) Shift(e, -2.0f); Parts.clear(); }
		static void Shift(Entity e, float by) { auto& c = e.GetComponent<MeshRendererComponent>().Color; c.r += by; c.g += by; c.b += by; }
	};

	/// Two eyes that blink together, follow what matters and carry the brows.
	struct Eyes {
		Entity Root = Entity::Null;
		std::array<Entity, 2> Balls{ Entity::Null, Entity::Null }, Pupils{ Entity::Null, Entity::Null }, Brows{ Entity::Null, Entity::Null };
		float Radius = 0.1f, Gap = 0.2f, Next = 1.0f, Blink = 1.0f, LookX = 0, LookY = 0, Wide = 1, Anger = 0, Raise = 0, BaseAnger = 0;
		Vec2 Dart{ 0.0f, 0.0f };

		void Build(Scene& scene, Entity head, const Vec3& pos, float gap, float radius, uint32_t white = 0xffffff, bool angry = false, uint32_t brow = 0x2a1a30) {
			Radius = radius; Gap = gap; BaseAnger = angry ? 22.0f : 0.0f; Anger = BaseAnger;
			Root = Joint(scene, head, pos);
			for (int i = 0; i < 2; ++i) {
				const float side = i ? 1.0f : -1.0f;
				Balls[i] = Joint(scene, Root, { side * gap * 0.5f, 0, 0 });
				Part(scene, Balls[i], Mesh::Ball, Mat::Satin, white, Vec3(0.0f), Vec3(radius * 2, radius * 2.15f, radius * 1.5f), {}, false);
				Pupils[i] = Joint(scene, Balls[i], { 0, 0, radius * 0.52f });
				Part(scene, Pupils[i], Mesh::Ball, Mat::Satin, 0x1d1426, Vec3(0.0f), Vec3(radius * 1.08f, radius * 1.22f, radius * 0.7f), {}, false);
				Part(scene, Pupils[i], Mesh::Ball, Mat::Glow, 0xffffff, { radius * 0.20f, radius * 0.28f, radius * 0.27f }, Vec3(radius * 0.34f, radius * 0.38f, radius * 0.16f), {}, false);
				Brows[i] = Part(scene, Root, Mesh::Bean, Mat::Cloth, brow, Vec3(0.0f), Vec3(radius * 0.55f, radius * 2.1f, radius * 0.6f), {}, false);
			}
			Next = Rand(0.5f, 4.0f);
		}
		/// Look runs from -1 to 1. Anger tilts the brows inwards (minus: worried), raise lifts them.
		void Update(float dt, float lookX, float lookY, bool shut, float anger = 0, float raise = 0, float wide = 1) {
			Next -= dt;
			if (Next < 0.0f) { Next = Chance(0.2f) ? 0.22f : Rand(1.4f, 4.4f); Blink = 0.0f; if (Chance(0.5f)) Dart = { Rand(-0.35f, 0.35f), Rand(-0.25f, 0.25f) }; }
			Blink = std::min(1.0f, Blink + dt * 7.5f);
			LookX = Damp(LookX, std::clamp(lookX + Dart.x, -1.0f, 1.0f), 16, dt); LookY = Damp(LookY, std::clamp(lookY + Dart.y, -1.0f, 1.0f), 16, dt);
			Wide = Damp(Wide, wide, 14, dt); Anger = Damp(Anger, BaseAnger + anger, 12, dt); Raise = Damp(Raise, raise, 12, dt);
			const float lid = shut ? 0.10f : std::max(0.08f, std::abs(Blink * 2.0f - 1.0f)) * Wide;
			for (int i = 0; i < 2; ++i) {
				const float side = i ? 1.0f : -1.0f;
				auto& ball = T(Balls[i]); ball.Scale = { 0.9f + 0.1f * Wide, shut ? Damp(ball.Scale.y, lid, 18, dt) : lid, 1 };
				T(Pupils[i]).Position = { LookX * Radius * 0.44f, LookY * Radius * 0.42f, Radius * 0.52f };
				auto& brow = T(Brows[i]); brow.Position = { side * Gap * 0.53f, Radius * (1.32f + 0.30f * Raise - 0.012f * std::max(0.0f, Anger)), Radius * 0.55f }; brow.Rotation = { 0, 0, 90 + side * (Anger - 7) };
			}
		}
	};
}
