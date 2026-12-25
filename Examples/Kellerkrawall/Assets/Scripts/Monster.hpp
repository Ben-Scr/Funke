#pragma once
#include "Rig.hpp"

namespace Keller {
	struct MonsterInfo { const char* Name; int Strength, Fame, Loot; const char* Entry; const char* Win; };
	inline constexpr int k_MonsterCount = 9;
	extern const MonsterInfo k_Monsters[k_MonsterCount];

	enum class Act { Idle, Attack, Hurt, Die, Taunt, Roar };

	/// A monster is a body plus a list of swinging limbs. Each kind only sets rhythm and amplitude,
	/// so every one of them bobs, waddles, floats or scuttles in its own way.
	class Monster {
	public:
		void Spawn(Scene& scene, int kind, const Vec3& at);
		void Despawn();
		void Update(float dt);
		void Play(Act act) { m_Act = act; m_Time = 0; }
		void HopTo(const Vec3& target, int hops, float seconds) { m_From = Position; m_To = target; m_Hops = hops; m_Travel = 0; m_TravelTime = seconds; }
		bool Arrived() const { return m_Travel < 0; }
		bool Alive() const { return m_Root != Entity::Null; }
		void Face(const Vec3& p) { m_FaceYaw = YawTo(Position, p); }
		void LookAt(const Vec3& p) { m_Look = p; }
		void Grow(float by) { m_Size += by; }
		Vec3 Center() const { return Position + Vec3(0, m_Height * 0.5f, 0); }
		Vec3 Top() const { return Position + Vec3(0, m_Height * m_Size + 0.3f, 0); }
		int Kind() const { return m_Kind; }

		Vec3 Position{ 0.0f };
		float Yaw = 0;
		bool Landed = false;

	private:
		struct Limb { Entity E; Vec3 Rot, Amp; float Phase, Rate; Vec3 Pos, Lift; };
		Entity Swing(const Vec3& pos, const Vec3& rot, const Vec3& amp, float phase, float rate = 1, Entity parent = Entity::Null, const Vec3& lift = Vec3(0.0f));
		Entity P(Entity parent, uint64_t mesh, uint64_t mat, uint32_t rgb, const Vec3& pos, const Vec3& scale, const Vec3& rot = Vec3(0.0f)) { return Part(*m_Scene, parent, mesh, mat, rgb, pos, scale, rot); }
		void Mouth(const Vec3& pos, float w, float h, int teeth, uint32_t inside = 0x4a1626);
		void BuildKind();

		Scene* m_Scene = nullptr;
		int m_Kind = 0;
		Entity m_Root = Entity::Null, m_Body = Entity::Null, m_MouthE = Entity::Null;
		std::vector<Limb> m_Limbs;
		Eyes m_Eyes;
		Act m_Act = Act::Idle;
		float m_Time = 0, m_Clock = 0, m_Travel = -1, m_TravelTime = 1, m_FaceYaw = 0, m_Size = 1, m_Shown = 0, m_Height = 1.5f, m_Base = 0;
		float m_Rate = 1, m_Bob = 0.05f, m_Sway = 3, m_Breath = 0.05f, m_LookYaw = 0, m_LimbClock = 0;
		int m_Hops = 1;
		Vec3 m_From{ 0.0f }, m_To{ 0.0f }, m_Look{ 0.0f };
	};
}
