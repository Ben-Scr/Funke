#include <Funke/Scripting.hpp>
#include "Hero.hpp"

namespace Keller {
	namespace {
		struct Look { uint32_t Skin, Shirt, Trousers, Shoes, Sleeve; };
		constexpr Look k_Looks[3] = {
			{ 0xf3c19a, 0xf2a92c, 0xf7efe0, 0x7a3b2e, 0xf2a92c },   // Pola Pfanne, the cook
			{ 0xe2a87c, 0xf0e2c4, 0x6d4f86, 0x3a3346, 0xf0e2c4 },   // Ede Eimer, the caretaker
			{ 0x9ccb70, 0x4b7f52, 0x6d5140, 0x9ccb70, 0x9ccb70 },   // Mox Moos, the mushroom gnome
		};
	}

	void Hero::Build(Scene& s, int kind) {
		m_Scene = &s;
		const Look& c = k_Looks[kind];
		m_Clock = Rand(0, 5);
		m_Root = Joint(s, Entity::Null, Position);
		m_Hips = Joint(s, m_Root, { 0, 0.52f, 0 });
		for (int i = 0; i < 2; ++i) {
			const float side = i ? -1.0f : 1.0f;
			Entity leg = Joint(s, m_Root, { side * 0.17f, 0.52f, 0 });
			Part(s, leg, Mesh::Limb, Mat::Matte, c.Trousers, { 0, 0.05f, 0 }, { 0.25f, 0.46f, 0.25f });
			Part(s, leg, Mesh::RBox, Mat::Satin, c.Shoes, { 0, -0.43f, 0.07f }, { 0.25f, 0.18f, 0.40f });
			(i ? m_LegR : m_LegL) = leg;
			Entity arm = Joint(s, m_Hips, { side * 0.33f, 0.56f, 0 });
			Part(s, arm, Mesh::Limb, Mat::Matte, c.Sleeve, { 0, 0.05f, 0 }, { 0.21f, 0.44f, 0.21f });
			Part(s, arm, Mesh::Ball, Mat::Matte, kind == 1 ? 0xf2d14b : c.Skin, { 0, -0.43f, 0 }, { 0.23f, 0.24f, 0.23f });
			(i ? m_ArmR : m_ArmL) = arm;
		}
		Part(s, m_Hips, Mesh::Bean, Mat::Matte, c.Shirt, { 0, 0.32f, 0 }, { 0.74f, 0.90f, 0.60f });
		m_Hand = Joint(s, m_ArmR, { 0, -0.43f, 0.03f });
		m_Head = Joint(s, m_Hips, { 0, 0.70f, 0 });
		Part(s, m_Head, Mesh::Ball, Mat::Matte, c.Skin, { 0, 0.31f, 0 }, { 0.74f, 0.70f, 0.68f });
		m_Eyes.Build(s, m_Head, { 0, 0.36f, 0.30f }, 0.25f, 0.092f);
		m_Mouth = Part(s, m_Head, Mesh::Ball, Mat::Matte, 0x5a1f2b, { 0, 0.15f, 0.30f }, { 0.17f, 0.05f, 0.08f }, {}, false);
		m_GearSpot = { Joint(s, m_Head, { 0, 0.56f, 0 }), Joint(s, m_Hand, { 0, 0, 0 }, { 90, 0, 0 }), Joint(s, m_Hips, { 0, 0.42f, -0.30f }) };
		m_OwnHat = Joint(s, m_Head, { 0, 0.54f, 0 });
		m_OwnTool = Joint(s, m_Hand, { 0, 0, 0 }, { 90, 0, 0 });
		if (kind == 0) BuildPola(s); else if (kind == 1) BuildEde(s); else BuildMox(s);
		m_Bucket = Joint(s, m_Head, { 0, 0.10f, 0 });
		Part(s, m_Bucket, Mesh::Bucket, Mat::Metal, 0x8f9db8, { 0, 0, 0 }, { 0.86f, 0.75f, 0.86f });
		m_Bucket.SetEnabled(false);
	}

	void Hero::BuildPola(Scene& s) {
		Part(s, m_OwnHat, Mesh::Cyl, Mat::Matte, 0xffffff, { 0, 0.10f, 0 }, { 0.56f, 0.24f, 0.56f });
		for (int i = 0; i < 5; ++i) Part(s, m_OwnHat, Mesh::Ball, Mat::Matte, 0xffffff, { 0.19f * Sin(i / 5.0f), 0.31f, 0.19f * Sin(i / 5.0f + 0.25f) }, Vec3(0.40f, 0.34f, 0.40f));
		Part(s, m_Hips, Mesh::RBox, Mat::Matte, 0xfff6e6, { 0, 0.18f, 0.22f }, { 0.46f, 0.52f, 0.16f });
		Part(s, m_Hips, Mesh::Ring, Mat::Matte, 0xe2533a, { 0, 0.68f, 0 }, { 0.46f, 1.1f, 0.44f });
		Part(s, m_Head, Mesh::Ball, Mat::Matte, 0x8a3f22, { 0, 0.30f, -0.14f }, { 0.76f, 0.70f, 0.58f });
		for (float x : { -0.36f, 0.36f }) Part(s, m_Head, Mesh::Bean, Mat::Matte, 0x8a3f22, { x, 0.08f, -0.02f }, { 0.20f, 0.40f, 0.20f });
		Part(s, m_Head, Mesh::Ball, Mat::Matte, 0xea9f7d, { 0, 0.25f, 0.35f }, Vec3(0.11f));
		Part(s, m_OwnTool, Mesh::Cyl, Mat::Matte, 0x3a2a2a, { 0, 0.10f, 0 }, { 0.07f, 0.42f, 0.07f });
		Part(s, m_OwnTool, Mesh::Pan, Mat::Metal, 0x4c4a5c, { 0, 0.54f, 0 }, { 0.58f, 0.9f, 0.58f }, { 90, 0, 0 });
	}

	void Hero::BuildEde(Scene& s) {
		Part(s, m_OwnHat, Mesh::Bucket, Mat::Metal, 0xa9b6ca, { 0, -0.06f, 0 }, { 0.70f, 0.52f, 0.70f }, { -5, 0, 4 });
		Part(s, m_OwnHat, Mesh::Ring, Mat::Metal, 0x7d8aa3, { 0, 0.02f, 0.05f }, { 0.86f, 0.5f, 0.86f }, { 64, 0, 0 });
		Part(s, m_Hips, Mesh::Bean, Mat::Matte, 0x6d4f86, { 0, 0.18f, 0 }, { 0.79f, 0.66f, 0.65f });
		Part(s, m_Hips, Mesh::RBox, Mat::Matte, 0x6d4f86, { 0, 0.42f, 0.22f }, { 0.36f, 0.34f, 0.14f });
		for (float x : { -0.14f, 0.14f }) {
			Part(s, m_Hips, Mesh::RBox, Mat::Matte, 0x5a3f72, { x, 0.60f, 0.10f }, { 0.08f, 0.30f, 0.30f }, { -36, 0, 0 });
			Part(s, m_Hips, Mesh::Ball, Mat::Metal, 0xf2d14b, { x, 0.53f, 0.27f }, Vec3(0.07f));
		}
		Part(s, m_Head, Mesh::Ball, Mat::Matte, 0xc97a52, { 0, 0.26f, 0.36f }, { 0.17f, 0.16f, 0.16f });
		for (float x : { -0.10f, 0.10f }) Part(s, m_Head, Mesh::Bean, Mat::Matte, 0x3b2a26, { x, 0.17f, 0.34f }, { 0.13f, 0.26f, 0.12f }, { 0, 0, x > 0 ? -72.0f : 72.0f });
		Part(s, m_OwnTool, Mesh::Cyl, Mat::Wood, 0xd9a46a, { 0, 0.24f, 0 }, { 0.065f, 0.72f, 0.065f });
		Part(s, m_OwnTool, Mesh::Plunger, Mat::Satin, 0xd2452f, { 0, 0.92f, 0 }, { 0.40f, 0.85f, 0.40f }, { 180, 0, 0 });
	}

	void Hero::BuildMox(Scene& s) {
		Part(s, m_OwnHat, Mesh::Shroom, Mat::Satin, 0xe2432f, { 0, -0.05f, 0 }, { 1.18f, 1.02f, 1.18f });
		const Vec3 dots[6] = { { 0, 0.40f, 0.12f }, { 0.36f, 0.22f, 0.26f }, { -0.38f, 0.20f, 0.22f }, { 0.12f, 0.19f, 0.47f }, { 0.34f, 0.24f, -0.26f }, { -0.26f, 0.27f, -0.30f } };
		for (const Vec3& d : dots) Part(s, m_OwnHat, Mesh::Ball, Mat::Satin, 0xfff3dd, d, Vec3(0.16f, 0.12f, 0.16f));
		for (float x : { -0.40f, 0.40f }) Part(s, m_Head, Mesh::Bean, Mat::Matte, 0x9ccb70, { x, 0.34f, -0.02f }, { 0.16f, 0.46f, 0.12f }, { 0, 0, x > 0 ? -66.0f : 66.0f });
		Part(s, m_Head, Mesh::Bean, Mat::Matte, 0x7fb356, { 0, 0.25f, 0.42f }, { 0.13f, 0.28f, 0.13f }, { 78, 0, 0 });
		Part(s, m_Hips, Mesh::Fuzz, Mat::Matte, 0x5f9a4c, { 0, 0.63f, 0 }, { 0.66f, 0.30f, 0.58f });
		Part(s, m_Hips, Mesh::Ring, Mat::Matte, 0x4a3426, { 0, 0.18f, 0 }, { 0.74f, 1.2f, 0.62f });
		Part(s, m_Hips, Mesh::RBox, Mat::Metal, 0xf2d14b, { 0, 0.18f, 0.32f }, { 0.13f, 0.12f, 0.06f });
		Part(s, m_OwnTool, Mesh::Cyl, Mat::Wood, 0xb98a5a, { 0, 0.22f, 0 }, { 0.06f, 0.95f, 0.06f });
		for (int i = 0; i < 7; ++i) Part(s, m_OwnTool, Mesh::Bean, Mat::Matte, i % 2 ? 0xe8e2d0 : 0xcfc6b2, { 0.09f * Sin(i / 7.0f), 0.80f, 0.09f * Sin(i / 7.0f + 0.25f) }, { 0.11f, 0.38f, 0.11f }, { 22 * Sin(i / 7.0f + 0.25f), 0, -22 * Sin(i / 7.0f) });
	}

	Entity BuildGear(Scene& s, Entity parent, int slot, int tier) {
		Entity g = Joint(s, parent, Vec3(0.0f));
		switch (slot * 10 + tier) {
		case 1:   // colander
			Part(s, g, Mesh::Dome, Mat::Metal, 0xc3cede, { 0, -0.10f, 0 }, { 0.80f, 0.80f, 0.80f });
			for (float x : { -0.48f, 0.48f }) Part(s, g, Mesh::Ring, Mat::Metal, 0x8fa0ba, { x, -0.07f, 0 }, { 0.20f, 0.6f, 0.26f });
			for (int i = 0; i < 12; ++i) Part(s, g, Mesh::Ball, Mat::Matte, 0x2c2638, { 0.335f * Sin(i / 12.0f), 0.13f, 0.335f * Sin(i / 12.0f + 0.25f) }, Vec3(0.055f), {}, false);
			break;
		case 2:   // flower pot
			Part(s, g, Mesh::Pot, Mat::Matte, 0xd0693a, { 0, 0.46f, 0 }, { 0.80f, 0.64f, 0.80f }, { 180, 0, 0 });
			for (int i = 0; i < 3; ++i) {
				Entity stem = Joint(s, g, { 0, 0.44f, 0 }, { -10, i * 120.0f, 22 });
				Part(s, stem, Mesh::Cyl, Mat::Matte, 0x5fae4e, { 0, 0.14f, 0 }, { 0.035f, 0.30f, 0.035f });
				for (int k = 0; k < 5; ++k) Part(s, stem, Mesh::Ball, Mat::Satin, i == 0 ? 0xff6f52 : i == 1 ? 0xf0a7bd : 0xf2d14b, { 0.075f * Sin(k / 5.0f), 0.30f, 0.075f * Sin(k / 5.0f + 0.25f) }, { 0.10f, 0.05f, 0.10f });
				Part(s, stem, Mesh::Ball, Mat::Satin, 0xfff0a8, { 0, 0.32f, 0 }, Vec3(0.07f));
			}
			break;
		case 3:   // candle crown
			Part(s, g, Mesh::Crown, Mat::Metal, 0xffc93c, { 0, -0.02f, 0 }, { 0.70f, 0.44f, 0.70f });
			for (int i = 0; i < 5; ++i) {
				const Vec3 p{ 0.29f * Sin(i / 5.0f), 0, 0.29f * Sin(i / 5.0f + 0.25f) };
				Part(s, g, Mesh::Cyl, Mat::Satin, 0xfff3dd, p + Vec3(0, 0.22f, 0), { 0.07f, 0.24f, 0.07f });
				Part(s, g, Mesh::Bean, Mat::Glow, 0xffc24a, p + Vec3(0, 0.41f, 0), { 0.08f, 0.16f, 0.08f }, {}, false);
			}
			{ Entity l = Joint(s, g, { 0, 0.6f, 0 }); auto& p = l.AddComponent<PointLightComponent>(); p.Color = Hex(0xffb45a); p.Intensity = 2.2f; p.Range = 3.2f; }
			break;
		case 11:  // toilet brush
			Part(s, g, Mesh::Cyl, Mat::Satin, 0xf4f1ea, { 0, 0.26f, 0 }, { 0.06f, 0.75f, 0.06f });
			Part(s, g, Mesh::Fuzz, Mat::Matte, 0x5ec4ec, { 0, 0.76f, 0 }, Vec3(0.40f, 0.44f, 0.40f));
			break;
		case 12:  // rolling pin
			Part(s, g, Mesh::Cyl, Mat::Wood, 0xffc98a, { 0, 0.52f, 0 }, { 0.24f, 0.66f, 0.24f });
			for (float y : { 0.06f, 0.98f }) Part(s, g, Mesh::Bean, Mat::Matte, 0xb9763a, { 0, y, 0 }, { 0.11f, 0.30f, 0.11f });
			break;
		case 13:  // giant fork
			Part(s, g, Mesh::Cyl, Mat::Metal, 0xd4dcea, { 0, 0.36f, 0 }, { 0.075f, 1.10f, 0.075f });
			Part(s, g, Mesh::RBox, Mat::Metal, 0xd4dcea, { 0, 0.98f, 0 }, { 0.42f, 0.18f, 0.09f });
			for (int i = 0; i < 4; ++i) Part(s, g, Mesh::Cone, Mat::Metal, 0xe6ecf6, { -0.165f + 0.11f * i, 1.24f, 0 }, { 0.075f, 0.46f, 0.075f });
			break;
		case 21:  // pillow armour
			Part(s, g, Mesh::RBox, Mat::Matte, 0xf0a7bd, { 0, 0, -0.08f }, { 0.66f, 0.66f, 0.26f }, { 0, 0, 8 });
			Part(s, g, Mesh::Ball, Mat::Satin, 0xf2d14b, { 0, 0, -0.21f }, Vec3(0.09f));
			break;
		case 22:  // lid shield
			Part(s, g, Mesh::Lid, Mat::Metal, 0xb9c6da, { 0, 0, -0.04f }, { 0.86f, 0.62f, 0.86f }, { -90, 0, 0 });
			Part(s, g, Mesh::Ball, Mat::Satin, 0xe2432f, { 0, 0, -0.25f }, Vec3(0.13f));
			break;
		case 23:  // pipe rockets
			for (float x : { -0.19f, 0.19f }) {
				Part(s, g, Mesh::Cyl, Mat::Metal, 0xd08a4e, { x, 0, -0.12f }, { 0.25f, 0.62f, 0.25f });
				Part(s, g, Mesh::Cone, Mat::Satin, 0xe2432f, { x, 0.44f, -0.12f }, { 0.26f, 0.28f, 0.26f });
				Part(s, g, Mesh::Plunger, Mat::Metal, 0x5a5668, { x, -0.44f, -0.12f }, { 0.25f, 0.42f, 0.25f });
				Part(s, g, Mesh::Bean, Mat::Glow, 0xffa63d, { x, -0.50f, -0.12f }, { 0.13f, 0.26f, 0.13f }, { 180, 0, 0 }, false);
			}
			Part(s, g, Mesh::RBox, Mat::Matte, 0x4a3426, { 0, 0.04f, -0.02f }, { 0.62f, 0.10f, 0.12f });
			break;
		default: break;
		}
		return g;
	}

	void Hero::Equip(int slot, int tier) {
		if (m_Gear[slot] != Entity::Null) m_Gear[slot].Destroy();
		m_Gear[slot] = Entity::Null;
		if (slot == 0) m_OwnHat.SetEnabled(tier == 0);
		if (slot == 1) m_OwnTool.SetEnabled(tier == 0);
		if (tier > 0) { m_Gear[slot] = BuildGear(*m_Scene, m_GearSpot[slot], slot, tier); m_PopSlot = slot; m_GearPop = 0; }
	}

	void Hero::ShowBucket(bool on) { m_Bucket.SetEnabled(on); }

	Pose Hero::Target() const {
		Pose p;
		const float t = m_Time, c = m_Clock;
		// Breathing and shifting weight sit under everything else.
		p.Squash = 1.0f + 0.018f * Sin(c * 0.42f);
		p.Tilt = 1.8f * Sin(c * 0.17f);
		p.HeadR = 3.0f * Sin(c * 0.13f + 0.3f);
		p.ArmLR = 15 + 3 * Sin(c * 0.42f + 0.1f); p.ArmRR = p.ArmLR;
		if (m_Walking) {
			const float s = Sin(m_WalkPhase), k = std::min(1.0f, m_Speed / 3.4f);
			p.LegL = 40 * s * k; p.LegR = -40 * s * k; p.ArmLP = -42 * s * k; p.ArmRP = 42 * s * k;
			p.Y = 0.09f * std::abs(Sin(m_WalkPhase + 0.25f)); p.Lean = 9 * k; p.Tilt = 5 * Sin(m_WalkPhase); p.Twist = 9 * s; p.HeadP = -5;
			p.Squash = 1.0f + 0.05f * Sin(m_WalkPhase * 2 + 0.25f);
			return p;
		}
		if (m_Hop >= 0) {
			p.ArmLP = 60; p.ArmRP = 60; p.ArmLR = 70; p.ArmRR = 70; p.LegL = 32; p.LegR = -24; p.Squash = m_Hop < 0.15f ? 0.85f : 1.12f; p.Mouth = 0.8f;
			return p;
		}
		switch (m_Move) {
		case Move::Kick: {
			const float wind = Smooth(0, 0.28f, t) * (1 - Smooth(0.30f, 0.38f, t)), hit = Smooth(0.30f, 0.38f, t) * (1 - Smooth(0.62f, 0.9f, t));
			p.LegR = -45 * wind + 105 * hit; p.Lean = 12 * wind - 26 * hit; p.Z = 0.24f * hit; p.ArmLP = 30 * wind - 50 * hit; p.ArmRP = -30 * wind + 40 * hit; p.ArmLR = 20 + 40 * hit; p.ArmRR = p.ArmLR; p.Mouth = 0.3f + hit; p.HeadP = 14 * hit;
			break;
		}
		case Move::Attack: {
			const float wind = Smooth(0, 0.30f, t) * (1 - Smooth(0.34f, 0.42f, t)), hit = Smooth(0.34f, 0.42f, t) * (1 - Smooth(0.72f, 1.0f, t));
			p.ArmRP = 4 + 205 * wind + 46 * hit; p.ArmRR = 14 - 8 * hit; p.ArmLP = -30 * wind + 30 * hit; p.Lean = -20 * wind + 32 * hit; p.Twist = -28 * wind + 24 * hit;
			p.Z = -0.18f * wind + 0.85f * hit; p.Y = 0.42f * Smooth(0.2f, 0.36f, t) * (1 - Smooth(0.36f, 0.46f, t)); p.LegL = 34 * hit; p.LegR = -34 * hit; p.Mouth = 0.4f + hit; p.Squash = 1 + 0.12f * wind - 0.12f * hit;
			break;
		}
		case Move::Hurt: {
			const float k = std::exp(-3.2f * t);
			p.Lean = -34 * k; p.Z = -0.55f * k; p.HeadP = -24 * k; p.ArmLP = 70 * k; p.ArmRP = 70 * k; p.ArmLR = 60 * k; p.ArmRR = 60 * k; p.Mouth = 1.2f * k; p.Tilt = 14 * Sin(t * 3) * k; p.LegL = 28 * k;
			break;
		}
		case Move::Cheer: {
			const float b = std::abs(Sin(t * 1.15f));
			p.Y = 0.46f * b; p.ArmLP = 172; p.ArmRP = 172; p.ArmLR = 22 + 14 * Sin(t * 2.3f); p.ArmRR = p.ArmLR; p.Squash = 0.88f + 0.22f * b; p.Mouth = 1.3f; p.HeadP = -14; p.LegL = 18 * b; p.LegR = -18 * b;
			break;
		}
		case Move::Sad:
			p.HeadP = 32 + 3 * Sin(t * 0.7f); p.Lean = 15; p.ArmLP = 14; p.ArmRP = 14; p.ArmLR = 3; p.ArmRR = 3; p.Squash = 0.93f; p.HeadY = 12 * Sin(t * 0.6f); p.Mouth = 0.1f;
			break;
		case Move::Down: {
			const float k = Smooth(0, 0.35f, t);
			p.Lean = -86 * k; p.Y = -0.28f * k; p.Z = -0.4f * k; p.LegL = 80 * k + 6 * Sin(t); p.LegR = 72 * k - 6 * Sin(t); p.ArmLR = 80 * k; p.ArmRR = 80 * k; p.Mouth = 0.6f;
			break;
		}
		case Move::Throw: {
			const float wind = Smooth(0, 0.24f, t) * (1 - Smooth(0.28f, 0.36f, t)), hit = Smooth(0.28f, 0.36f, t) * (1 - Smooth(0.55f, 0.85f, t));
			p.ArmLP = -70 * wind + 110 * hit; p.ArmLR = 26; p.Lean = -9 * wind + 16 * hit; p.Twist = 26 * wind - 22 * hit; p.Mouth = 0.4f + 0.6f * hit;
			break;
		}
		case Move::Wave: p.ArmLP = 160; p.ArmLR = 24 + 22 * Sin(t * 1.8f); p.HeadR = 9 * Sin(t * 0.9f); p.Mouth = 0.9f; p.Y = 0.05f * std::abs(Sin(t * 0.9f)); break;
		case Move::Cower: p.Squash = 0.80f; p.Lean = 13; p.HeadP = 10; p.ArmLP = 128; p.ArmRP = 128; p.ArmLR = -6; p.ArmRR = -6; p.Tilt = 2.4f * Sin(t * 8.5f); p.Mouth = 0.5f; break;
		case Move::Dance: {
			const float b = Sin(t * 0.93f);
			p.Tilt = 14 * b; p.Twist = 26 * Sin(t * 0.465f); p.ArmLP = 88 + 72 * b; p.ArmRP = 88 - 72 * b; p.ArmLR = 34; p.ArmRR = 34; p.Y = 0.16f * std::abs(b); p.LegL = 26 * b; p.LegR = -26 * b; p.HeadR = -13 * b; p.Squash = 0.94f + 0.12f * std::abs(b); p.Mouth = 1.1f;
			break;
		}
		case Move::Taunt: p.ArmRP = 74; p.ArmRR = 24 + 16 * Sin(t * 2.4f); p.Lean = 13; p.HeadP = -9; p.HeadR = 9 * Sin(t * 1.2f); p.Mouth = 0.9f + 0.4f * Sin(t * 2.4f); break;
		case Move::Think: p.ArmRP = 118; p.ArmRR = -16; p.HeadP = -10; p.HeadR = 11; p.ArmLP = 34; p.ArmLR = -4; p.Mouth = 0.1f; break;
		default: break;
		}
		return p;
	}

	void Hero::Update(float dt) {
		m_Clock += dt; m_Time += dt; Stepped = false;
		if (m_Length > 0 && m_Time > m_Length) { m_Move = Move::Idle; m_Length = 0; m_Time = 0; }
		if (m_Walking) {
			Vec3 to = m_Target - Position; to.y = 0;
			const float dist = glm::length(to), step = m_Speed * dt;
			const float before = m_WalkPhase;
			m_WalkPhase += dt * (0.75f + m_Speed * 0.36f);
			Stepped = std::floor(before * 2) != std::floor(m_WalkPhase * 2);
			if (dist <= step) { Position = m_Target; m_Walking = false; if (m_EndYaw > 900) m_EndYaw = Yaw; }
			else { Position += to / dist * step; Yaw += WrapAngle(YawTo(Position, m_Target) - Yaw) * (1 - std::exp(-12 * dt)); }
		}
		else if (m_Hop >= 0) {
			m_Hop += dt / m_HopTime;
			const float k = std::min(m_Hop, 1.0f);
			Position = glm::mix(m_HopFrom, m_Target, k); Position.y = 1.0f * 4 * k * (1 - k);
			if (m_Hop >= 1) { m_Hop = -1; Position = m_Target; Stepped = true; m_Pose.Squash = 0.72f; }
		}
		if (!m_Walking && m_EndYaw < 900) Yaw += WrapAngle(m_EndYaw - Yaw) * (1 - std::exp(-9 * dt));

		Pose want = Target();
		float look = 0;
		if (m_HasLook && !m_Walking) look = std::clamp(WrapAngle(YawTo(Position, m_Look) - Yaw), -62.0f, 62.0f);
		m_LookYaw = Damp(m_LookYaw, look, 6, dt);
		want.HeadY += m_LookYaw * 0.72f;
		const bool quick = m_Move == Move::Kick || m_Move == Move::Attack || m_Move == Move::Hurt || m_Walking;
		const float rate = 1 - std::exp(-(quick ? 30.0f : 13.0f) * dt);
		for (const auto part : Pose::k_All) m_Pose.*part += (want.*part - m_Pose.*part) * rate;

		const Pose& p = m_Pose;
		auto& root = T(m_Root); root.Position = Position; root.Rotation = { 0, Yaw, 0 };
		auto& hips = T(m_Hips); hips.Position = { 0, 0.52f + p.Y, p.Z }; hips.Rotation = { p.Lean, p.Twist, p.Tilt };
		const float wide = 1.0f / std::sqrt(std::max(0.4f, p.Squash)); hips.Scale = { wide, p.Squash, wide };
		T(m_Head).Rotation = { p.HeadP - p.Lean * 0.5f, p.HeadY - p.Twist * 0.6f, p.HeadR - p.Tilt * 0.5f };
		T(m_ArmL).Rotation = { -p.ArmLP, 0, p.ArmLR }; T(m_ArmR).Rotation = { -p.ArmRP, 0, -p.ArmRR };
		T(m_LegL).Position = { 0.17f, 0.52f + p.Y, p.Z }; T(m_LegR).Position = { -0.17f, 0.52f + p.Y, p.Z };
		T(m_LegL).Rotation = { -p.LegL, 0, 0 }; T(m_LegR).Rotation = { -p.LegR, 0, 0 };
		T(m_Mouth).Scale = { 0.17f - 0.03f * std::min(p.Mouth, 1.2f), 0.035f + 0.12f * std::max(0.0f, p.Mouth), 0.08f };
		m_Eyes.Update(dt, m_LookYaw / 45.0f, m_Move == Move::Down);
		if (m_GearPop < 1 && m_Gear[m_PopSlot] != Entity::Null) { m_GearPop = std::min(1.0f, m_GearPop + dt * 2.6f); T(m_Gear[m_PopSlot]).Scale = Vec3(std::max(0.01f, BackOut(m_GearPop))); }
	}
}
