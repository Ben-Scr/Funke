#pragma once
#include "Rig.hpp"

namespace Keller {
	enum class Move { Idle, Kick, Attack, Hurt, Cheer, Sad, Down, Throw, Wave, Cower, Dance, Taunt, Think };

	/// Everything a hero's joints do in one moment. Moves write a target pose; the rig eases towards it,
	/// so any move can interrupt any other without a pop.
	struct Pose {
		float Y = 0, Z = 0, Lean = 0, Tilt = 0, Twist = 0, Squash = 1;
		float HeadP = 0, HeadY = 0, HeadR = 0;
		float ArmLP = 4, ArmLR = 14, ArmRP = 4, ArmRR = 14;   // pitch forward, roll outward
		float LegL = 0, LegR = 0, Mouth = 0.25f;
		static const std::array<float Pose::*, 16> k_All;
	};
	inline const std::array<float Pose::*, 16> Pose::k_All = { &Pose::Y, &Pose::Z, &Pose::Lean, &Pose::Tilt, &Pose::Twist, &Pose::Squash, &Pose::HeadP, &Pose::HeadY, &Pose::HeadR,
			&Pose::ArmLP, &Pose::ArmLR, &Pose::ArmRP, &Pose::ArmRR, &Pose::LegL, &Pose::LegR, &Pose::Mouth };

	class Hero {
	public:
		void Build(Scene& scene, int kind);
		void Update(float dt);
		void Play(Move move, float seconds = 0.0f) { m_Move = move; m_Time = 0; m_Length = seconds; }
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
		bool Stepped = false;     // true in the frame a foot touches the ground while walking

	private:
		void BuildPola(Scene& scene);
		void BuildEde(Scene& scene);
		void BuildMox(Scene& scene);
		Pose Target() const;

		Scene* m_Scene = nullptr;
		Entity m_Root = Entity::Null, m_Hips = Entity::Null, m_Head = Entity::Null, m_ArmL = Entity::Null, m_ArmR = Entity::Null, m_Hand = Entity::Null, m_LegL = Entity::Null, m_LegR = Entity::Null, m_Mouth = Entity::Null, m_Bucket = Entity::Null;
		std::array<Entity, 3> m_GearSpot{ Entity::Null, Entity::Null, Entity::Null }, m_Gear{ Entity::Null, Entity::Null, Entity::Null };
		Entity m_OwnHat = Entity::Null, m_OwnTool = Entity::Null;
		Eyes m_Eyes;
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
