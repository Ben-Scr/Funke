#pragma once
#include "Rig.hpp"

#include <functional>

namespace Keller {
	struct MonsterInfo { const char* Name; int Strength, Fame, Loot; const char* Entry; const char* Win; };
	inline constexpr int k_MonsterCount = 9;
	extern const MonsterInfo k_Monsters[k_MonsterCount];

	enum class Act { Idle, Attack, Hurt, Die, Taunt, Roar, Fidget };
	enum class Fx { Dust, Spark, Smoke, Confetti, Magic, Splinter, Fire, Bubble, Steam, Count };
	/// How a monster hits and what it does when bored. Fists all land 0.45 s after the attack starts.
	enum class Style { Pounce, Slam, Whip, Swoop, Swing, Scuttle, Drop, Spin, Fire };
	enum class Tick { Shake, Hop, Peer, Puff };

	/// A monster is a body plus a list of swinging limbs. Each kind only sets rhythm and amplitude,
	/// so every one of them bobs, waddles, floats or scuttles in its own way.
	class Monster {
	public:
		void Spawn(Scene& scene, int kind, const Vec3& at);
		void Despawn();
		void Update(float dt);
		void Play(Act act) { m_Act = act; m_Time = 0; m_NextTick = Rand(3.0f, 6.5f); }
		void Hit() { m_Flash.Hit(m_Root); m_Jelly.V -= 5.0f; }
		void HopTo(const Vec3& target, int hops, float seconds) { m_From = Position; m_To = target; m_Hops = hops; m_Travel = 0; m_TravelTime = seconds; }
		bool Arrived() const { return m_Travel < 0; }
		bool Alive() const { return m_Root != Entity::Null; }
		void Face(const Vec3& p) { m_FaceYaw = YawTo(Position, p); }
		void LookAt(const Vec3& p) { m_Look = p; }
		void Grow(float by) { m_Size += by; }
		Vec3 Center() const { return Position + Vec3(0, m_Height * 0.5f, 0); }
		Vec3 Top() const { return Position + Vec3(0, m_Height * m_Size + 0.3f, 0); }
		Vec3 Muzzle() const { return m_MuzzleE == Entity::Null ? Center() : T(m_MuzzleE).GetWorldPosition(); }
		int Kind() const { return m_Kind; }
		std::function<void(Fx, const Vec3&, int)> OnEmit;

		Vec3 Position{ 0.0f };
		float Yaw = 0;
		bool Landed = false;

	private:
		struct Limb { Entity E; Vec3 Rot, Amp; float Phase, Rate; Vec3 Pos, Lift; Vec3 Turn{ 0.0f }; };
		struct Vent { Entity At; Fx Kind; float Every, Next; };
		/// A joint that keeps turning, in degrees per second.
		Entity Turning(const Vec3& pos, const Vec3& perSecond, Entity parent = Entity::Null) { Entity e = Swing(pos, {}, {}, 0, 1, parent); m_Limbs.back().Turn = perSecond; return e; }
		void VentAt(const Vec3& pos, Fx kind, float every, Entity parent = Entity::Null) { m_Vents.push_back({ Joint(*m_Scene, parent == Entity::Null ? m_Body : parent, pos), kind, every, Rand(0, every) }); }
		Entity Swing(const Vec3& pos, const Vec3& rot, const Vec3& amp, float phase, float rate = 1, Entity parent = Entity::Null, const Vec3& lift = Vec3(0.0f));
		Entity P(Entity parent, uint64_t mesh, uint64_t mat, uint32_t rgb, const Vec3& pos, const Vec3& scale, const Vec3& rot = Vec3(0.0f)) { return Part(*m_Scene, parent, mesh, mat, rgb, pos, scale, rot); }
		void Mouth(const Vec3& pos, float w, float h, int teeth, uint32_t inside = 0x4a1626);
		void BuildKind();

		Scene* m_Scene = nullptr;
		int m_Kind = 0;
		Entity m_Root = Entity::Null, m_Body = Entity::Null, m_MouthE = Entity::Null, m_MuzzleE = Entity::Null;
		std::vector<Vent> m_Vents;
		Shadow m_Shadow;
		Flash m_Flash;
		Spring m_Jelly;
		Style m_Style = Style::Pounce;
		Tick m_Tick = Tick::Hop;
		float m_Width = 1.3f, m_NextTick = 3;
		std::vector<Limb> m_Limbs;
		Eyes m_Eyes;
		Act m_Act = Act::Idle;
		float m_Time = 0, m_Clock = 0, m_Travel = -1, m_TravelTime = 1, m_FaceYaw = 0, m_Size = 1, m_Shown = 0, m_Height = 1.5f, m_Base = 0;
		float m_Rate = 1, m_Bob = 0.05f, m_Sway = 3, m_Breath = 0.05f, m_LookYaw = 0, m_LimbClock = 0;
		int m_Hops = 1;
		Vec3 m_From{ 0.0f }, m_To{ 0.0f }, m_Look{ 0.0f };
	};
}
