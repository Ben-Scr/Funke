#pragma once
#include "Rig.hpp"

namespace Keller {
	enum class Move { Idle, Kick, Attack, Hurt, Cheer, Sad, Down, Throw, Wave, Cower, Dance, Taunt, Think, Fidget, Point };

	/// Everything a hero's joints do in one moment. Moves write a target pose; the rig eases towards it,
	/// so any move can interrupt any other without a pop.
	struct Pose {
		float Y = 0, Z = 0, Lean = 0, Tilt = 0, Twist = 0, Squash = 1;
		float HeadP = 0, HeadY = 0, HeadR = 0;
		float ArmLP = 4, ArmLR = 12, ArmRP = 4, ArmRR = 12;   // pitch forward, roll outward
		float ElbL = 20, ElbR = 20, KneeL = 0, KneeR = 0;
		float LegL = 0, LegR = 0, Mouth = 0.2f, Joy = 1, Anger = 0, Raise = 0, Wide = 1, Tool = 0;
		static const std::array<float Pose::*, 25> k_All;
	};
	inline const std::array<float Pose::*, 25> Pose::k_All = { &Pose::Y, &Pose::Z, &Pose::Lean, &Pose::Tilt, &Pose::Twist, &Pose::Squash, &Pose::HeadP, &Pose::HeadY, &Pose::HeadR,
			&Pose::ArmLP, &Pose::ArmLR, &Pose::ArmRP, &Pose::ArmRR, &Pose::ElbL, &Pose::ElbR, &Pose::KneeL, &Pose::KneeR, &Pose::LegL, &Pose::LegR, &Pose::Mouth, &Pose::Joy, &Pose::Anger, &Pose::Raise, &Pose::Wide, &Pose::Tool };

	class Hero {
	public:
		void Build(Scene& scene, int kind);
		void Update(float dt);
		void Play(Move move, float seconds = 0.0f) { m_Move = move; m_Time = 0; m_Length = seconds; m_Variant = RandInt(0, 1); m_NextFidget = Rand(3.5f, 9.0f); }
		void Hit() { m_Flash.Hit(m_Root); }
		Move Current() const { return m_Move; }
		void WalkTo(const Vec3& target, float speed = 3.4f, float faceYaw = 999.0f) { m_Target = target; m_Speed = speed; m_EndYaw = faceYaw; m_Walking = true; }
		void HopTo(const Vec3& target, float faceYaw, float seconds = 0.45f) { m_HopFrom = Position; m_Target = target; m_EndYaw = faceYaw; m_Hop = 0; m_HopTime = seconds; m_Walking = false; }
		bool Arrived() const { return !m_Walking && m_Hop < 0; }
		void Face(const Vec3& p) { m_EndYaw = YawTo(Position, p); }
		void FaceYaw(float yaw) { m_EndYaw = yaw; }
		void LookAt(const Vec3& p) { m_Look = p; m_HasLook = true; }
		void Equip(int slot, int tier);
		void ShowBucket(bool on);
		Vec3 HeadPoint() const { return Position + Vec3(0, 2.05f, 0); }
		Vec3 HandPoint() const { return m_Hand == Entity::Null ? Position : T(m_Hand).GetWorldPosition(); }

		Vec3 Position{ 0.0f };
		float Yaw = 0;
		bool Stepped = false, Hopped = false;     // true in the frame a foot touches the ground while walking

	private:
		void BuildPola(Scene& scene);
		void BuildEde(Scene& scene);
		void BuildMox(Scene& scene);
		Pose Target() const;

		Scene* m_Scene = nullptr;
		Entity m_Root = Entity::Null, m_Hips = Entity::Null, m_Head = Entity::Null, m_ArmL = Entity::Null, m_ArmR = Entity::Null, m_Hand = Entity::Null, m_LegL = Entity::Null, m_LegR = Entity::Null, m_ForeL = Entity::Null, m_ForeR = Entity::Null, m_ShinL = Entity::Null, m_ShinR = Entity::Null, m_FootL = Entity::Null, m_FootR = Entity::Null, m_Mouth = Entity::Null, m_Smile = Entity::Null, m_Grin = Entity::Null, m_Bucket = Entity::Null;
		std::array<Entity, 3> m_GearSpot{ Entity::Null, Entity::Null, Entity::Null }, m_Gear{ Entity::Null, Entity::Null, Entity::Null };
		Entity m_OwnHat = Entity::Null, m_OwnTool = Entity::Null;
		struct Dangle { Entity E; Vec3 Rest; float Gain; };
		std::vector<Dangle> m_Dangles;
		Entity Hang(Entity parent, const Vec3& pos, const Vec3& rest, float gain) { Entity e = Joint(*m_Scene, parent, pos, rest); m_Dangles.push_back({ e, rest, gain }); return e; }
		void Fidget(Pose& p, float t) const;
		void Swing(float dt);

		Eyes m_Eyes;
		Shadow m_Shadow;
		Flash m_Flash;
		Spring m_SquashSpring, m_SwingP, m_SwingR, m_HatY, m_ToolSwing;
		Vec3 m_LastPos{ 0.0f }, m_Velocity{ 0.0f };
		float m_LastLean = 0, m_LastTwist = 0, m_NextFidget = 5;
		int m_Kind = 0, m_Variant = 0;
		Pose m_Pose;
		Move m_Move = Move::Idle;
		float m_Time = 0, m_Length = 0, m_Clock = 0, m_WalkPhase = 0, m_Speed = 3, m_EndYaw = 999, m_Hop = -1, m_HopTime = 0.45f, m_LookYaw = 0, m_GearPop = 1;
		int m_PopSlot = 0;
		bool m_Walking = false, m_HasLook = false;
		Vec3 m_Target{ 0.0f }, m_HopFrom{ 0.0f }, m_Look{ 0.0f };
	};

	/// Builds the 3D model of a gear card. Slot 0 head, 1 hand, 2 back; tier 1 to 3.
	Entity BuildGear(Scene& scene, Entity parent, int slot, int tier);
}
