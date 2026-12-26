#include <Funke/Scripting.hpp>
#include "Hero.hpp"

namespace Keller {
	namespace {
		struct Look { uint32_t Skin, Shirt, Trousers, Shoes, Sleeve, Hair, Cheek; };
		constexpr Look k_Looks[3] = {
			{ 0xf3c19a, 0xf2a92c, 0xf7efe0, 0x7a3b2e, 0xf2a92c, 0x7a3620, 0xf09a80 },   // Pola Pfanne, the cook
			{ 0xe2a87c, 0xf0e2c4, 0x6d4f86, 0x3a3346, 0xf0e2c4, 0x4b352e, 0xe08a68 },   // Ede Eimer, the caretaker
			{ 0x9ccb70, 0x4b7f52, 0x6d5140, 0x9ccb70, 0x9ccb70, 0x5a7a34, 0xc9b85a },   // Mox Moos, the mushroom gnome
		};
	}

	void Hero::Build(Scene& s, int kind) {
		m_Scene = &s; m_Kind = kind; m_LastPos = Position;
		const Look& c = k_Looks[kind];
		m_Clock = Rand(0, 5); m_NextFidget = Rand(2, 6);
		m_Shadow.Build(s);
		m_Root = Joint(s, Entity::Null, Position);
		m_Hips = Joint(s, m_Root, { 0, 0.52f, 0 });
		for (int i = 0; i < 2; ++i) {
			const float side = i ? -1.0f : 1.0f;
			Entity leg = Joint(s, m_Root, { side * 0.17f, 0.52f, 0 });
			Part(s, leg, Mesh::Limb, Mat::Cloth, c.Trousers, { 0, 0.05f, 0 }, { 0.27f, 0.31f, 0.27f });
			Entity shin = Joint(s, leg, { 0, -0.23f, 0 });
			Part(s, shin, Mesh::Ball, Mat::Cloth, c.Trousers, Vec3(0.0f), Vec3(0.225f));
			Part(s, shin, Mesh::Limb, Mat::Cloth, c.Trousers, { 0, 0.03f, 0 }, { 0.22f, 0.24f, 0.22f });
			Entity foot = Joint(s, shin, { 0, -0.20f, 0 });
			Part(s, foot, Mesh::Boot, kind == 2 ? Mat::Matte : Mat::Satin, c.Shoes, { 0, -0.015f, 0.07f }, { 0.26f, 0.17f, 0.40f });
			if (kind == 2) for (float x : { -0.07f, 0.0f, 0.07f }) Part(s, foot, Mesh::Ball, Mat::Matte, c.Shoes, { x, -0.03f, 0.26f - std::abs(x) * 0.3f }, Vec3(0.09f));
			else {
				Part(s, foot, Mesh::Boot, Mat::Matte, 0x2a1a22, { 0, -0.075f, 0.075f }, { 0.28f, 0.05f, 0.43f });
				Part(s, foot, Mesh::Cyl, Mat::Satin, c.Shoes, { 0, 0.05f, 0 }, { 0.23f, 0.12f, 0.23f });
				for (float z : { 0.10f, 0.17f }) Part(s, foot, Mesh::Bean, Mat::Matte, 0xfbefd5, { 0, 0.065f - z * 0.18f, z }, { 0.025f, 0.15f, 0.025f }, { 0, 0, 90 }, false);
			}
			(i ? m_LegR : m_LegL) = leg; (i ? m_ShinR : m_ShinL) = shin; (i ? m_FootR : m_FootL) = foot;

			Entity arm = Joint(s, m_Hips, { side * 0.32f, 0.57f, 0 });
			Part(s, arm, Mesh::Ball, Mat::Cloth, c.Sleeve, { 0, 0, 0 }, { 0.25f, 0.24f, 0.25f });
			Part(s, arm, Mesh::Limb, Mat::Cloth, c.Sleeve, { 0, 0.03f, 0 }, { 0.20f, 0.26f, 0.20f });
			Entity fore = Joint(s, arm, { 0, -0.21f, 0 });
			Part(s, fore, Mesh::Ball, kind == 2 ? Mat::Matte : Mat::Cloth, c.Sleeve, Vec3(0.0f), Vec3(0.175f));
			Part(s, fore, Mesh::Limb, Mat::Matte, kind == 0 ? c.Skin : c.Sleeve, { 0, 0.02f, 0 }, { 0.16f, 0.22f, 0.16f });
			if (kind != 2) Part(s, fore, Mesh::Hoop, Mat::Cloth, kind == 0 ? 0xffffff : 0xd9a441, { 0, kind == 0 ? -0.02f : -0.14f, 0 }, { 0.19f, 0.06f, 0.19f });
			const uint32_t glove = kind == 1 ? 0xf2d14b : c.Skin;
			Part(s, fore, Mesh::Ball, Mat::Matte, glove, { 0, -0.235f, 0 }, { 0.21f, 0.22f, 0.19f });
			Part(s, fore, Mesh::Bean, Mat::Matte, glove, { -side * 0.07f, -0.215f, 0.075f }, { 0.085f, 0.16f, 0.085f }, { 58, 0, side * 24 });
			for (float x : { -0.05f, 0.015f, 0.075f }) Part(s, fore, Mesh::Bean, Mat::Matte, glove, { side * x, -0.305f, 0.03f }, { 0.07f, 0.12f, 0.08f }, { 30, 0, 0 });
			(i ? m_ArmR : m_ArmL) = arm; (i ? m_ForeR : m_ForeL) = fore;
		}
		Part(s, m_Hips, Mesh::Bean, Mat::Cloth, c.Shirt, { 0, 0.32f, 0 }, { 0.74f, 0.90f, 0.60f });
		Part(s, m_Hips, Mesh::Ball, Mat::Cloth, c.Trousers, { 0, 0.02f, 0 }, { 0.58f, 0.34f, 0.50f });
		m_Hand = Joint(s, m_ForeR, { 0, -0.24f, 0.03f });
		m_Head = Joint(s, m_Hips, { 0, 0.70f, 0 });
		Part(s, m_Head, Mesh::Ball, Mat::Matte, c.Skin, { 0, 0.31f, 0 }, { 0.74f, 0.70f, 0.68f });
		Part(s, m_Head, Mesh::Ball, Mat::Matte, c.Skin, { 0, 0.17f, 0.06f }, { 0.60f, 0.42f, 0.56f });
		for (float x : { -0.22f, 0.22f }) Part(s, m_Head, Mesh::Ball, Mat::Matte, c.Cheek, { x, 0.21f, 0.255f }, { 0.15f, 0.10f, 0.07f }, { 0, x * 120, 0 }, false);
		m_Eyes.Build(s, m_Head, { 0, 0.37f, 0.295f }, 0.26f, 0.098f, 0xffffff, false, c.Hair);
		m_Mouth = Joint(s, m_Head, { 0, 0.135f, 0.335f }, { 8, 0, 0 });
		m_Smile = Part(s, m_Mouth, Mesh::Smile, Mat::Matte, 0x4a1626, { 0, 0, 0 }, { 0.19f, 0.15f, 0.12f }, {}, false);
		m_Grin = Joint(s, m_Mouth, Vec3(0.0f));
		Part(s, m_Grin, Mesh::Grin, Mat::Matte, 0x4a1626, { 0, 0, 0 }, { 0.22f, 0.20f, 0.10f }, {}, false);
		Part(s, m_Grin, Mesh::Ball, Mat::Satin, 0xff7d8f, { 0, -0.055f, 0.008f }, { 0.13f, 0.07f, 0.05f }, {}, false);
		Part(s, m_Grin, Mesh::RBox, Mat::Satin, 0xffffff, { 0, 0.022f, 0.010f }, { 0.15f, 0.035f, 0.04f }, {}, false);
		m_GearSpot = { Joint(s, m_Head, { 0, 0.56f, 0 }), Joint(s, m_Hand, { 0, 0, 0 }, { 66, 0, 46 }), Joint(s, m_Hips, { 0, 0.42f, -0.30f }) };
		m_OwnHat = Joint(s, m_GearSpot[0], { 0, -0.02f, 0 });
		m_OwnTool = Joint(s, m_GearSpot[1], Vec3(0.0f));
		if (kind == 0) BuildPola(s); else if (kind == 1) BuildEde(s); else BuildMox(s);
		m_Bucket = Joint(s, m_Head, { 0, 0.10f, 0 });
		Part(s, m_Bucket, Mesh::Bucket, Mat::Metal, 0x8f9db8, { 0, 0, 0 }, { 0.86f, 0.75f, 0.86f });
		m_Bucket.SetEnabled(false);
	}

	void Hero::BuildPola(Scene& s) {
		// Chef's hat: band, pleats and a soft crown
		Part(s, m_OwnHat, Mesh::Cyl, Mat::Cloth, 0xffffff, { 0, 0.09f, 0 }, { 0.58f, 0.22f, 0.58f });
		Part(s, m_OwnHat, Mesh::Hoop, Mat::Cloth, 0xe2533a, { 0, 0.03f, 0 }, { 0.565f, 0.07f, 0.565f });
		for (int i = 0; i < 7; ++i) Part(s, m_OwnHat, Mesh::Ball, Mat::Cloth, i % 2 ? 0xffffff : 0xf4eee6, { 0.21f * Sin(i / 7.0f), 0.30f, 0.21f * Sin(i / 7.0f + 0.25f) }, Vec3(0.36f, 0.33f, 0.36f));
		Part(s, m_OwnHat, Mesh::Ball, Mat::Cloth, 0xffffff, { 0, 0.40f, 0 }, { 0.44f, 0.30f, 0.44f });
		// Apron with a pocket, bow and wooden spoon
		Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0xfff6e6, { 0, 0.40f, 0.215f }, { 0.36f, 0.34f, 0.14f }, { -9, 0, 0 });
		Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0xfff6e6, { 0, 0.08f, 0.235f }, { 0.52f, 0.40f, 0.14f }, { 5, 0, 0 });
		Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0xe2533a, { 0, 0.07f, 0.305f }, { 0.24f, 0.17f, 0.04f }, { 5, 0, 0 });
		Part(s, m_Hips, Mesh::Bean, Mat::Wood, 0xffd09a, { 0.06f, 0.19f, 0.31f }, { 0.07f, 0.16f, 0.04f }, { 0, 0, -10 });
		Part(s, m_Hips, Mesh::Hoop, Mat::Cloth, 0xffffff, { 0, 0.24f, 0 }, { 0.735f, 0.055f, 0.61f });
		{ Entity bow = Hang(m_Hips, { 0, 0.24f, -0.31f }, Vec3(0.0f), 1); for (float x : { -1.0f, 1.0f }) { Part(s, bow, Mesh::Bean, Mat::Cloth, 0xffffff, { x * 0.09f, 0.01f, -0.02f }, { 0.11f, 0.20f, 0.06f }, { 0, 0, x * 74 }); Part(s, bow, Mesh::RBox, Mat::Cloth, 0xffffff, { x * 0.05f, -0.12f, -0.02f }, { 0.06f, 0.22f, 0.03f }, { 0, 0, x * 12 }); } }
		// Scarf, hair and plaits
		Part(s, m_Hips, Mesh::Ring, Mat::Cloth, 0xe2533a, { 0, 0.68f, 0 }, { 0.46f, 1.2f, 0.44f });
		{ Entity knot = Hang(m_Hips, { 0.05f, 0.64f, 0.25f }, { -14, 0, 0 }, 0.8f); Part(s, knot, Mesh::Ball, Mat::Cloth, 0xe2533a, Vec3(0.0f), Vec3(0.10f)); for (float x : { -1.0f, 1.0f }) Part(s, knot, Mesh::Leaf, Mat::Cloth, 0xd2432c, { x * 0.02f, 0, 0.01f }, { 0.22f, 0.20f, 0.2f }, { 0, 0, 180 + x * 24 }); }
		Part(s, m_Head, Mesh::Ball, Mat::Cloth, 0x8a3f22, { 0, 0.32f, -0.12f }, { 0.78f, 0.72f, 0.60f });
		for (float x : { -0.27f, 0.27f }) Part(s, m_Head, Mesh::Ball, Mat::Cloth, 0x8a3f22, { x, 0.38f, 0.03f }, { 0.27f, 0.50f, 0.40f });
		for (float x : { -1.0f, 1.0f }) {
			Part(s, m_Head, Mesh::Bean, Mat::Cloth, 0x9a4a28, { x * 0.20f, 0.55f, 0.20f }, { 0.20f, 0.34f, 0.16f }, { 0, 0, x * 58 });
			Entity plait = Hang(m_Head, { x * 0.355f, 0.20f, -0.05f }, { 0, 0, x * 14 }, 1.5f);
			for (int k = 0; k < 4; ++k) Part(s, plait, Mesh::Ball, Mat::Cloth, k % 2 ? 0x8a3f22 : 0x9a4a28, { 0, -0.06f - k * 0.095f, 0 }, Vec3(0.17f - k * 0.013f, 0.14f, 0.16f - k * 0.013f));
			Part(s, plait, Mesh::Ring, Mat::Satin, 0x2fa79b, { 0, -0.40f, 0 }, { 0.11f, 1.0f, 0.11f }); Part(s, plait, Mesh::Bean, Mat::Cloth, 0x8a3f22, { 0, -0.47f, 0 }, { 0.12f, 0.17f, 0.12f });
		}
		Part(s, m_Head, Mesh::Ball, Mat::Matte, 0xea9f7d, { 0, 0.26f, 0.35f }, Vec3(0.12f, 0.11f, 0.11f));
		for (float x : { -0.19f, -0.24f, 0.20f, 0.25f }) Part(s, m_Head, Mesh::Ball, Mat::Matte, 0xc9825a, { x, 0.255f - std::abs(std::abs(x) - 0.21f), 0.296f - (std::abs(x) - 0.19f) * 0.5f }, Vec3(0.022f), {}, false);
		// Frying pan
		Part(s, m_OwnTool, Mesh::Bean, Mat::Wood, 0xc98a5a, { 0, 0.02f, 0 }, { 0.09f, 0.34f, 0.09f });
		Part(s, m_OwnTool, Mesh::Cyl, Mat::Metal, 0x4c4a5c, { 0, 0.22f, 0 }, { 0.055f, 0.24f, 0.055f });
		Part(s, m_OwnTool, Mesh::Pan, Mat::Metal, 0x4c4a5c, { 0, 0.58f, 0 }, { 0.60f, 0.95f, 0.60f }, { 90, 0, 0 });
		Part(s, m_OwnTool, Mesh::Ball, Mat::Satin, 0xffffff, { 0.02f, 0.58f, 0.02f }, { 0.34f, 0.30f, 0.03f }); Part(s, m_OwnTool, Mesh::Ball, Mat::Satin, 0xffb52e, { 0.04f, 0.60f, 0.045f }, { 0.14f, 0.14f, 0.07f });
	}

	void Hero::BuildEde(Scene& s) {
		// The bucket he never takes off, with a dent, a rim and a handle that swings
		Part(s, m_OwnHat, Mesh::Bucket, Mat::Metal, 0xa9b6ca, { 0, -0.06f, 0 }, { 0.72f, 0.54f, 0.72f }, { -5, 0, 4 });
		for (float y : { 0.10f, 0.30f }) Part(s, m_OwnHat, Mesh::Hoop, Mat::Metal, 0x8a97b0, { -0.012f - y * 0.04f, y, -0.01f - y * 0.06f }, { 0.755f - y * 0.29f, 0.035f, 0.755f - y * 0.29f }, { -5, 0, 4 });
		{ Entity handle = Hang(m_OwnHat, { 0, -0.02f, 0 }, { 66, 0, 0 }, 1.8f); Part(s, handle, Mesh::Ring, Mat::Metal, 0x6f7c95, Vec3(0.0f), { 0.86f, 0.45f, 0.86f }); Part(s, handle, Mesh::Cyl, Mat::Wood, 0xd9a46a, { 0, 0, 0.43f }, { 0.09f, 0.22f, 0.09f }, { 0, 0, 90 }); }
		for (float x : { -0.395f, 0.395f }) Part(s, m_OwnHat, Mesh::Ball, Mat::Metal, 0x6f7c95, { x, -0.02f, 0 }, Vec3(0.09f));
		// Dungarees: bib, straps, patch, belt and keys
		Part(s, m_Hips, Mesh::Bean, Mat::Cloth, 0x6d4f86, { 0, 0.18f, 0 }, { 0.79f, 0.66f, 0.65f });
		Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0x6d4f86, { 0, 0.42f, 0.22f }, { 0.38f, 0.34f, 0.14f }, { -8, 0, 0 });
		Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0x7d5f98, { 0, 0.40f, 0.292f }, { 0.22f, 0.17f, 0.04f }, { -8, 0, 0 });
		Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0xc98a5a, { 0.20f, 0.02f, 0.265f }, { 0.16f, 0.15f, 0.05f }, { 6, 34, 12 });
		for (float x : { -0.15f, 0.15f }) {
			Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0x5a3f72, { x, 0.61f, 0.10f }, { 0.08f, 0.30f, 0.30f }, { -36, 0, 0 });
			Part(s, m_Hips, Mesh::Cyl, Mat::Metal, 0xf2d14b, { x, 0.545f, 0.275f }, { 0.085f, 0.03f, 0.085f }, { 80, 0, 0 });
		}
		Part(s, m_Hips, Mesh::Hoop, Mat::Satin, 0x4a3426, { 0, 0.10f, 0 }, { 0.795f, 0.085f, 0.665f }); Part(s, m_Hips, Mesh::RBox, Mat::Metal, 0xf2d14b, { 0, 0.10f, 0.335f }, { 0.13f, 0.12f, 0.05f });
		{ Entity keys = Hang(m_Hips, { -0.33f, 0.08f, 0.17f }, { 0, -50, 0 }, 1.8f); Part(s, keys, Mesh::Ring, Mat::Metal, 0xd4dcea, { 0, -0.08f, 0 }, { 0.17f, 0.6f, 0.17f }, { 90, 0, 0 }); for (int k = -1; k < 2; ++k) { Part(s, keys, Mesh::Cyl, Mat::Metal, k ? 0xf2c14e : 0xd4dcea, { k * 0.05f, -0.23f, 0 }, { 0.026f, 0.18f, 0.026f }, { 0, 0, k * 16.0f }); Part(s, keys, Mesh::RBox, Mat::Metal, k ? 0xf2c14e : 0xd4dcea, { k * 0.075f + 0.02f, -0.30f, 0 }, { 0.06f, 0.04f, 0.02f }, { 0, 0, k * 16.0f }); } }
		// A nose with a past, a moustache with a future
		Part(s, m_Head, Mesh::Ball, Mat::Matte, 0xd0805a, { 0, 0.265f, 0.37f }, { 0.19f, 0.17f, 0.17f });
		for (float x : { -1.0f, 1.0f }) { Entity half = Hang(m_Head, { x * 0.02f, 0.185f, 0.37f }, { 0, x * 16, 0 }, 0.5f); Part(s, half, Mesh::Bean, Mat::Cloth, 0x4b352e, { x * 0.10f, -0.005f, 0 }, { 0.14f, 0.25f, 0.12f }, { 0, 0, -x * 76 }); Part(s, half, Mesh::Horn, Mat::Cloth, 0x4b352e, { x * 0.135f, 0.0f, 0 }, { x * 0.20f, 0.20f, 0.20f }, { 0, 0, -x * 46 }); }
		for (float x : { -0.36f, 0.36f }) Part(s, m_Head, Mesh::Ball, Mat::Matte, 0xe2a87c, { x, 0.27f, 0 }, { 0.10f, 0.18f, 0.14f });
		Part(s, m_Head, Mesh::Ball, Mat::Cloth, 0x4b352e, { 0, 0.22f, -0.10f }, { 0.74f, 0.44f, 0.56f });
		// Plunger
		Part(s, m_OwnTool, Mesh::Cyl, Mat::Wood, 0xffc98a, { 0, 0.24f, 0 }, { 0.07f, 0.74f, 0.07f }); Part(s, m_OwnTool, Mesh::Ball, Mat::Wood, 0xffc98a, { 0, -0.14f, 0 }, Vec3(0.10f));
		Part(s, m_OwnTool, Mesh::Plunger, Mat::Satin, 0xd2452f, { 0, 0.92f, 0 }, { 0.42f, 0.85f, 0.42f }, { 180, 0, 0 }); Part(s, m_OwnTool, Mesh::Ring, Mat::Satin, 0xb0341f, { 0, 0.905f, 0 }, { 0.41f, 0.7f, 0.41f });
	}

	void Hero::BuildMox(Scene& s) {
		// Fly agaric: cap, pale gills, raised dots and a young one growing on top
		Part(s, m_OwnHat, Mesh::Shroom, Mat::Satin, 0xe2432f, { 0, -0.05f, 0 }, { 1.22f, 1.04f, 1.22f });
		Part(s, m_OwnHat, Mesh::Cyl, Mat::Cloth, 0xf3dfbe, { 0, -0.05f, 0 }, { 1.04f, 0.05f, 1.04f });
		for (int i = 0; i < 16; ++i) Part(s, m_OwnHat, Mesh::Block, Mat::Cloth, 0xd9bf98, { 0.38f * Sin(i / 16.0f), -0.08f, 0.38f * Sin(i / 16.0f + 0.25f) }, { 0.02f, 0.05f, 0.26f }, { 0, i * 22.5f, 0 }, false);
		const Vec3 dots[8] = { { 0.02f, 0.43f, 0.10f }, { 0.36f, 0.24f, 0.28f }, { -0.40f, 0.21f, 0.24f }, { 0.10f, 0.21f, 0.50f }, { 0.36f, 0.26f, -0.28f }, { -0.28f, 0.30f, -0.30f }, { -0.20f, 0.36f, 0.20f }, { 0.55f, 0.10f, 0.02f } };
		for (int i = 0; i < 8; ++i) Part(s, m_OwnHat, Mesh::Ball, Mat::Cloth, 0xfff3dd, dots[i], Vec3(0.20f, 0.12f, 0.20f) * (i % 3 ? 0.85f : 1.0f));
		{ Entity kid = Hang(m_OwnHat, { -0.22f, 0.36f, -0.05f }, { 0, 0, 16 }, 1.3f); Part(s, kid, Mesh::Bean, Mat::Cloth, 0xf3dfbe, { 0, 0.07f, 0 }, { 0.07f, 0.18f, 0.07f }); Part(s, kid, Mesh::Shroom, Mat::Satin, 0xf07a3f, { 0, 0.12f, 0 }, Vec3(0.22f, 0.24f, 0.22f)); }
		for (float x : { -1.0f, 1.0f }) { Entity ear = Hang(m_Head, { x * 0.31f, 0.32f, -0.02f }, { 0, 0, -x * 66 }, 0.7f); Part(s, ear, Mesh::Bean, Mat::Matte, 0x9ccb70, { 0, 0.14f, 0 }, { 0.17f, 0.48f, 0.12f }); Part(s, ear, Mesh::Bean, Mat::Matte, 0xc98a9a, { 0, 0.11f, 0.04f }, { 0.09f, 0.30f, 0.06f }, {}, false); }
		Part(s, m_Head, Mesh::Bean, Mat::Matte, 0x86bb5c, { 0, 0.25f, 0.42f }, { 0.14f, 0.30f, 0.14f }, { 78, 0, 0 }); Part(s, m_Head, Mesh::Ball, Mat::Matte, 0x74a84c, { 0.05f, 0.30f, 0.45f }, Vec3(0.045f));
		for (int k = -1; k < 2; ++k) Part(s, m_Head, Mesh::Leaf, Mat::Cloth, 0x5f9a4c, { k * 0.09f, 0.05f, 0.24f }, { 0.26f, 0.22f, 0.3f }, { -16, 0, 180 + k * 20.0f });
		// Leaf collar, waistcoat, belt and a satchel
		for (int i = 0; i < 9; ++i) Part(s, m_Hips, Mesh::Leaf, Mat::Cloth, i % 2 ? 0x5f9a4c : 0x7fb356, { 0.20f * Sin(i / 9.0f), 0.67f, 0.18f * Sin(i / 9.0f + 0.25f) }, { 0.42f, 0.34f, 0.5f }, { 116, i * 40.0f, 0 });
		for (float x : { -1.0f, 1.0f }) Part(s, m_Hips, Mesh::RBox, Mat::Cloth, 0x8a5a34, { x * 0.20f, 0.36f, 0.20f }, { 0.22f, 0.46f, 0.16f }, { -6, x * 24, x * 6 });
		for (float y : { 0.28f, 0.42f }) Part(s, m_Hips, Mesh::Ball, Mat::Satin, 0xf2d14b, { 0.10f, y, 0.292f - (y - 0.28f) * 0.2f }, Vec3(0.055f));
		Part(s, m_Hips, Mesh::Hoop, Mat::Satin, 0x4a3426, { 0, 0.14f, 0 }, { 0.735f, 0.09f, 0.61f }); Part(s, m_Hips, Mesh::RBox, Mat::Metal, 0xf2d14b, { 0, 0.14f, 0.31f }, { 0.14f, 0.13f, 0.05f });
		{ Entity bag = Hang(m_Hips, { 0.34f, 0.16f, 0.06f }, { 0, 70, 0 }, 1.1f); Part(s, bag, Mesh::RBox, Mat::Cloth, 0xa5764a, { 0, -0.10f, 0 }, { 0.26f, 0.22f, 0.13f }); Part(s, bag, Mesh::RBox, Mat::Cloth, 0x8a5a34, { 0, -0.04f, 0.02f }, { 0.28f, 0.13f, 0.13f }); Part(s, bag, Mesh::Leaf, Mat::Cloth, 0x7fb356, { 0.05f, 0.0f, 0 }, Vec3(0.18f), { 0, 0, -14 }); }
		// Mop
		Part(s, m_OwnTool, Mesh::Cyl, Mat::Wood, 0xe6b071, { 0, 0.22f, 0 }, { 0.065f, 0.95f, 0.065f }); Part(s, m_OwnTool, Mesh::Cyl, Mat::Metal, 0x8f9db8, { 0, 0.68f, 0 }, { 0.15f, 0.10f, 0.15f });
		for (int i = 0; i < 9; ++i) { Entity lock = Hang(m_OwnTool, { 0.05f * Sin(i / 9.0f), 0.70f, 0.05f * Sin(i / 9.0f + 0.25f) }, { 24 * Sin(i / 9.0f + 0.25f), 0, -24 * Sin(i / 9.0f) }, 0.9f); Part(s, lock, Mesh::Bean, Mat::Cloth, i % 2 ? 0xe8e2d0 : 0xcfc6b2, { 0, 0.15f, 0 }, { 0.10f, 0.38f, 0.10f }); }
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
			Part(s, g, Mesh::Fuzz, Mat::Matte, 0x5ec4ec, { 0, 0.76f, 0 }, Vec3(0.40f, 0.44f, 0.40f)); Part(s, g, Mesh::Ball, Mat::Satin, 0xf4f1ea, { 0, -0.12f, 0 }, Vec3(0.11f)); Part(s, g, Mesh::Cyl, Mat::Satin, 0x2fa79b, { 0, 0.53f, 0 }, { 0.13f, 0.08f, 0.13f });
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
			for (float x : { -1.0f, 1.0f }) for (float y : { -1.0f, 1.0f }) { Part(s, g, Mesh::Ball, Mat::Cloth, 0xffd0de, { x * 0.31f, y * 0.31f, -0.08f }, Vec3(0.13f)); Part(s, g, Mesh::RBox, Mat::Cloth, 0xd97a97, { x * 0.16f, y * 0.16f, -0.205f }, { 0.30f, 0.025f, 0.02f }, { 0, 0, x * y * 45 }, false); }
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

	void Hero::Fidget(Pose& p, float t) const {
		const float in = Smooth(0, 0.3f, t) * (1 - Smooth(1.9f, 2.3f, t));
		if (m_Kind == 0) {            // Pola tosses the pan and watches it
			p.ArmRP = 4 + (62 + 26 * std::max(0.0f, Sin(t * 0.9f))) * in; p.ElbR = 20 + 40 * in; p.Tool = 360 * Smooth(0.55f, 1.15f, t); p.HeadP = (-16 + 14 * Sin(t * 0.9f)) * in; p.Raise = in; p.Mouth = 0.2f + 0.5f * in; p.ArmLR = 12 + 30 * in; p.ArmLP = 4 - 24 * in; p.ElbL = 20 + 75 * in;
		} else if (m_Kind == 1) {     // Ede twirls his moustache and checks the ceiling
			p.ArmLP = 4 + 112 * in; p.ArmLR = 12 - 34 * in; p.ElbL = 20 + (76 + 9 * Sin(t * 2.6f)) * in; p.HeadP = -10 * in; p.HeadR = 8 * in; p.HeadY = 22 * Sin(t * 0.45f) * in; p.Anger = 10 * in; p.Raise = 0.5f * in; p.Tilt = -4 * in; p.Lean = -4 * in;
		} else {                      // Mox sniffs the air, bouncing on his toes
			p.Y = 0.045f * std::abs(Sin(t * 1.6f)) * in; p.HeadP = (-20 + 5 * Sin(t * 3.2f)) * in; p.HeadY = 34 * Sin(t * 0.5f) * in; p.Lean = 7 * in; p.ArmLP = 4 - 24 * in; p.ArmLR = 12 + 26 * in; p.Raise = 0.8f * in; p.Wide = 1 - 0.35f * in; p.Squash = 1 + 0.03f * Sin(t * 3.2f) * in;
		}
	}

	Pose Hero::Target() const {
		Pose p;
		const float t = m_Time, c = m_Clock;
		// Breathing and shifting weight sit under everything else.
		const float breath = Sin(c * 0.36f), shift = Sin(c * 0.11f);
		p.Squash = 1.0f + 0.022f * breath; p.Tilt = 2.6f * shift; p.HeadR = 3.0f * Sin(c * 0.13f + 0.3f) - 1.6f * shift; p.HeadP = 1.5f * Sin(c * 0.36f + 0.12f);
		p.ArmLR = 13 + 3 * breath; p.ArmRR = p.ArmLR; p.ArmLP = 5 + 3 * Sin(c * 0.11f + 0.1f); p.ArmRP = 5 - 3 * shift; p.ElbL = 22 + 4 * breath; p.ElbR = 26 + 4 * breath;
		if (m_Walking) {
			const float s = Sin(m_WalkPhase), k = std::min(1.15f, m_Speed / 3.4f);
			p.LegL = 34 * s * k + 6; p.LegR = -34 * s * k + 6;
			// The knee folds while its leg swings forward and is straight when the heel lands.
			p.KneeL = 62 * k * std::max(0.0f, Sin(m_WalkPhase + 0.17f)) + 6; p.KneeR = 62 * k * std::max(0.0f, Sin(m_WalkPhase + 0.67f)) + 6;
			p.ArmLP = -38 * s * k; p.ArmRP = 38 * s * k; p.ElbL = 52 - 16 * s; p.ElbR = 52 + 16 * s;
			p.Y = 0.075f * std::abs(Sin(m_WalkPhase + 0.25f)) - 0.02f; p.Lean = 10 * k; p.Tilt = 5.5f * Sin(m_WalkPhase + 0.06f); p.Twist = 11 * s; p.HeadP = -7 + 3 * Sin(m_WalkPhase * 2); p.HeadR = -3 * Sin(m_WalkPhase);
			p.Squash = 1.0f + 0.045f * Sin(m_WalkPhase * 2 + 0.25f); p.Mouth = 0.3f;
			return p;
		}
		if (m_Hop >= 0) {
			const bool rise = m_Hop < 0.5f;
			p.ArmLP = rise ? 40 : 120; p.ArmRP = p.ArmLP; p.ArmLR = rise ? 40 : 66; p.ArmRR = p.ArmLR; p.ElbL = p.ElbR = 34; p.LegL = rise ? 52 : 24; p.KneeL = rise ? 84 : 16; p.LegR = rise ? 20 : 30; p.KneeR = rise ? 52 : 22; p.Lean = rise ? 14 : -6; p.Squash = m_Hop < 0.12f ? 0.80f : 1.10f; p.Mouth = 0.9f; p.Raise = 0.8f; p.Wide = 1.12f;
			return p;
		}
		switch (m_Move) {
		case Move::Kick: {
			const float wind = Smooth(0, 0.28f, t) * (1 - Smooth(0.30f, 0.37f, t)), hit = Smooth(0.30f, 0.37f, t) * (1 - Smooth(0.62f, 0.9f, t));
			p.LegR = -34 * wind + 98 * hit; p.KneeR = 96 * wind + 4 * hit; p.LegL = -8 * wind + 6 * hit; p.KneeL = 16 * wind; p.Y = -0.03f * wind + 0.03f * hit; p.Lean = 15 * wind - 30 * hit; p.Z = -0.10f * wind + 0.20f * hit; p.Twist = 20 * wind - 16 * hit;
			p.ArmLP = 50 * wind - 40 * hit; p.ArmRP = -46 * wind + 40 * hit; p.ArmLR = 24 + 46 * hit; p.ArmRR = p.ArmLR; p.ElbL = 60; p.ElbR = 60; p.Mouth = 0.2f + 1.1f * hit; p.HeadP = 16 * hit; p.Anger = 24;
			break;
		}
		case Move::Attack: {
			const float wind = Smooth(0, 0.30f, t) * (1 - Smooth(0.34f, 0.41f, t)), hit = Smooth(0.34f, 0.41f, t) * (1 - Smooth(0.70f, 1.0f, t)), over = Smooth(0.41f, 0.50f, t) * (1 - Smooth(0.70f, 1.0f, t));
			if (m_Variant) { p.ArmRP = 5 + 70 * wind + 84 * hit; p.ArmRR = 13 + 74 * wind - 62 * hit; p.Twist = -58 * wind + 52 * hit + 14 * over; p.ElbR = 70 * wind + 8 * hit; p.Lean = -8 * wind + 22 * hit; }
			else { p.ArmRP = 5 + 192 * wind + 40 * hit - 12 * over; p.ArmRR = 13 - 8 * hit; p.ElbR = 24 + 66 * wind - 18 * hit; p.Lean = -24 * wind + 36 * hit + 6 * over; p.Twist = -30 * wind + 26 * hit; }
			p.ArmLP = 36 * wind - 34 * hit; p.ArmLR = 20 + 28 * hit; p.ElbL = 46;
			p.Z = -0.22f * wind + 0.90f * hit; p.Y = -0.07f * wind + 0.46f * Smooth(0.22f, 0.35f, t) * (1 - Smooth(0.35f, 0.43f, t)) - 0.09f * over; p.LegL = 52 * hit; p.KneeL = 40 * hit; p.LegR = -30 * hit; p.KneeR = 24 * hit; p.Mouth = 0.3f + 1.2f * hit; p.Squash = 1 + 0.10f * wind - 0.12f * hit; p.Anger = 26; p.HeadP = 10 * wind - 14 * hit;
			break;
		}
		case Move::Hurt: {
			const float k = std::exp(-3.0f * t);
			p.Lean = -36 * k; p.Z = -0.55f * k; p.HeadP = -26 * k; p.ArmLP = 5 + 66 * k; p.ArmRP = p.ArmLP; p.ArmLR = 13 + 56 * k; p.ArmRR = p.ArmLR; p.ElbL = 22 + 40 * k; p.ElbR = p.ElbL; p.Mouth = 0.2f + 1.1f * k; p.Joy = 1 - 2 * k; p.Tilt = 14 * Sin(t * 3) * k; p.LegL = 34 * k; p.KneeL = 40 * k; p.Anger = -26 * k; p.Raise = k; p.Wide = 1 + 0.25f * k;
			break;
		}
		case Move::Cheer: {
			const float f = t * 1.15f, b = std::abs(Sin(f)), air = Smooth(0.25f, 0.7f, b);
			p.Y = 0.50f * b - 0.09f * (1 - Smooth(0, 0.3f, b)); p.ArmLP = 168; p.ArmRP = m_Variant ? 168 : 150 + 26 * Sin(t * 2.3f); p.ArmLR = 20 + 14 * Sin(t * 2.3f); p.ArmRR = p.ArmLR; p.ElbL = 12 + 46 * (1 - b); p.ElbR = p.ElbL; p.Squash = 0.88f + 0.20f * b; p.Mouth = 1.35f; p.HeadP = -14; p.Raise = 1; p.LegL = 34 * air; p.KneeL = 74 * air; p.LegR = 8 * air; p.KneeR = 60 * air; p.Twist = 14 * Sin(f * 0.5f);
			break;
		}
		case Move::Sad:
			p.HeadP = 30 + 3 * Sin(t * 0.7f); p.Lean = 17; p.ArmLP = 20 + 5 * Sin(t * 0.6f); p.ArmRP = 20 - 5 * Sin(t * 0.6f); p.ArmLR = 2; p.ArmRR = 2; p.ElbL = 4; p.ElbR = 4; p.Squash = 0.93f; p.Y = -0.03f; p.HeadY = 13 * Sin(t * 0.6f); p.Mouth = 0.1f; p.Joy = -1; p.Anger = -26; p.Wide = 0.7f;
			break;
		case Move::Down: {
			const float k = Smooth(0, 0.35f, t), bump = std::exp(-5 * std::max(0.0f, t - 0.33f)) * Sin((t - 0.33f) * 2.4f) * (t > 0.33f ? 1.0f : 0.0f);
			p.Lean = -86 * k + 12 * bump; p.Y = -0.28f * k + 0.10f * std::max(0.0f, bump); p.Z = -0.4f * k; p.LegL = 80 * k + 7 * Sin(t) + 20 * bump; p.LegR = 72 * k - 7 * Sin(t) + 26 * bump; p.KneeL = 24; p.KneeR = 40; p.ArmLR = 82 * k; p.ArmRR = 82 * k; p.ElbL = 14; p.ElbR = 30; p.Mouth = 0.7f; p.Joy = -1; p.HeadR = 8 * Sin(t * 0.8f); p.Anger = -20;
			break;
		}
		case Move::Throw: {
			const float wind = Smooth(0, 0.24f, t) * (1 - Smooth(0.28f, 0.35f, t)), hit = Smooth(0.28f, 0.35f, t) * (1 - Smooth(0.55f, 0.85f, t));
			p.ArmLP = 5 - 72 * wind + 96 * hit; p.ArmLR = 26; p.ElbL = 22 + 60 * wind - 14 * hit; p.Lean = -11 * wind + 18 * hit; p.Twist = 30 * wind - 26 * hit; p.Y = -0.05f * wind; p.LegL = 22 * hit; p.KneeL = 16 * hit; p.LegR = -14 * hit; p.Mouth = 0.3f + 0.7f * hit; p.Raise = 0.7f * hit;
			break;
		}
		case Move::Wave: p.ArmLP = 150; p.ArmLR = 26; p.ElbL = 26 + 34 * Sin(t * 1.8f); p.HeadR = 10 * Sin(t * 0.9f); p.Mouth = 0.9f; p.Raise = 0.8f; p.Y = 0.05f * std::abs(Sin(t * 0.9f)); p.Tilt = 5 * Sin(t * 0.9f); break;
		case Move::Cower: p.Squash = 0.90f; p.Y = -0.13f; p.Lean = 15; p.HeadP = 12; p.ArmLP = 112; p.ArmRP = 112; p.ArmLR = -4; p.ArmRR = -4; p.ElbL = 82; p.ElbR = 82; p.Tilt = 2.2f * Sin(t * 8.5f); p.Mouth = 0.5f; p.Joy = -1; p.Anger = -30; p.Raise = 0.8f; p.Wide = 1.2f; break;
		case Move::Dance: {
			const float b = Sin(t * 0.93f), h = std::abs(b), slow = Sin(t * 0.2325f);
			p.Tilt = 13 * b; p.Twist = 30 * Sin(t * 0.465f); p.ArmLP = 80 + 66 * b; p.ArmRP = 80 - 66 * b; p.ArmLR = 30 + 20 * slow; p.ArmRR = 30 - 20 * slow; p.ElbL = 52 - 34 * b; p.ElbR = 52 + 34 * b; p.Y = 0.13f * h - 0.05f; p.LegL = 30 * std::max(0.0f, b); p.KneeL = 62 * std::max(0.0f, b); p.LegR = 30 * std::max(0.0f, -b); p.KneeR = 62 * std::max(0.0f, -b); p.HeadR = -13 * b; p.HeadP = 6 * Sin(t * 1.86f); p.Squash = 0.95f + 0.10f * h; p.Mouth = 1.1f; p.Raise = 0.6f;
			break;
		}
		case Move::Taunt: p.ArmRP = 74; p.ArmRR = 24 + 16 * Sin(t * 2.4f); p.ElbR = 10; p.ArmLP = 20; p.ArmLR = 34; p.ElbL = 82; p.Lean = 14; p.HeadP = -10; p.HeadR = 10 * Sin(t * 1.2f); p.Y = 0.05f * std::abs(Sin(t * 1.2f)) - 0.02f; p.Mouth = 0.9f + 0.4f * Sin(t * 2.4f); p.Anger = 12; p.Raise = 0.4f; break;
		case Move::Think: p.ArmRP = 86; p.ArmRR = -20; p.ElbR = 102; p.HeadP = -9; p.HeadR = 12; p.HeadY = 10 * Sin(t * 0.4f); p.ArmLP = 44; p.ArmLR = -14; p.ElbL = 72; p.Mouth = 0.1f; p.Joy = 0; p.Raise = 0.9f; p.Anger = 6; break;
		case Move::Point: p.ArmLP = 96; p.ArmLR = 8; p.ElbL = 4; p.Lean = 12; p.LegL = 20; p.KneeL = 14; p.Mouth = 0.9f; p.Anger = 14; p.Twist = -14; break;
		case Move::Fidget: Fidget(p, t); break;
		default: break;
		}
		return p;
	}

	void Hero::Swing(float dt) {
		// Whatever hangs on a figure answers to how the figure speeds up, stops and turns.
		const Vec3 velocity = (Position - m_LastPos) / std::max(dt, 1e-4f); m_LastPos = Position;
		const float yaw = glm::radians(Yaw), leanRate = (m_Pose.Lean - m_LastLean) / std::max(dt, 1e-4f), twistRate = (m_Pose.Twist - m_LastTwist) / std::max(dt, 1e-4f);
		m_LastLean = m_Pose.Lean; m_LastTwist = m_Pose.Twist;
		m_Velocity = Damp(m_Velocity, velocity, 20, dt);
		const float forward = m_Velocity.x * std::sin(yaw) + m_Velocity.z * std::cos(yaw), side = m_Velocity.x * std::cos(yaw) - m_Velocity.z * std::sin(yaw);
		m_SwingP.Step(std::clamp(forward * 6.0f - m_Pose.Lean * 0.7f + leanRate * 0.05f, -60.0f, 60.0f), 130, 8, dt);
		m_SwingR.Step(std::clamp(-side * 6.0f - m_Pose.Tilt * 1.2f + twistRate * 0.05f, -60.0f, 60.0f), 130, 8, dt);
		for (const Dangle& d : m_Dangles) T(d.E).Rotation = d.Rest + Vec3(m_SwingP.X, 0, m_SwingR.X) * d.Gain;
		// Hats lag behind jumps: they press down on take-off and lift when the figure drops.
		const float height = Position.y + m_Pose.Y; m_HatY.Step(height, 420, 20, dt);
		auto& hat = T(m_GearSpot[0]); hat.Position.y = 0.56f + std::clamp((m_HatY.X - height) * 0.9f, -0.03f, 0.24f); hat.Rotation = { m_SwingP.X * -0.22f, 0, m_SwingR.X * -0.22f };
		T(m_GearSpot[2]).Rotation = { std::clamp(m_SwingP.X * 0.35f, -4.0f, 20.0f), 0, m_SwingR.X * 0.25f };
	}

	void Hero::Update(float dt) {
		m_Clock += dt; m_Time += dt; Stepped = false; Hopped = false;
		if (m_Length > 0 && m_Time > m_Length) { m_Move = Move::Idle; m_Length = 0; m_Time = 0; m_NextFidget = Rand(3.5f, 9.0f); }
		if (m_Move == Move::Idle && !m_Walking && m_Hop < 0 && (m_NextFidget -= dt) < 0) Play(Move::Fidget, 2.3f);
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
			Position = glm::mix(m_HopFrom, m_Target, k); Position.y = 1.05f * 4 * k * (1 - k);
			if (m_Hop >= 1) { m_Hop = -1; Position = m_Target; Hopped = true; m_SquashSpring.X = 0.72f; m_SquashSpring.V = 0; m_Pose.Y = -0.10f; }
		}
		if (!m_Walking && m_EndYaw < 900) Yaw += WrapAngle(m_EndYaw - Yaw) * (1 - std::exp(-9 * dt));

		Pose want = Target();
		float look = 0, lookUp = 0;
		if (m_HasLook && !m_Walking) { look = std::clamp(WrapAngle(YawTo(Position, m_Look) - Yaw), -62.0f, 62.0f); lookUp = std::clamp((m_Look.y - 1.5f) / std::max(1.0f, glm::length(m_Look - Position)), -0.6f, 0.6f); }
		m_LookYaw = Damp(m_LookYaw, look, 6, dt);
		want.HeadY += m_LookYaw * 0.68f; want.HeadP -= lookUp * 22; want.Twist += m_LookYaw * 0.12f;
		const bool quick = m_Move == Move::Kick || m_Move == Move::Attack || m_Move == Move::Hurt || m_Walking;
		const float rate = 1 - std::exp(-(quick ? 32.0f : 13.0f) * dt), tool = m_Pose.Tool;
		for (const auto part : Pose::k_All) m_Pose.*part += (want.*part - m_Pose.*part) * rate;
		m_Pose.Tool = want.Tool < 1 && tool > 180 ? 0 : m_Pose.Tool;   // a full turn ends where it began
		Swing(dt);

		const Pose& p = m_Pose;
		const float squash = m_SquashSpring.Step(p.Squash, 260, 15, dt);
		auto& root = T(m_Root); root.Position = Position; root.Rotation = { 0, Yaw, 0 };
		auto& hips = T(m_Hips); hips.Position = { 0, 0.52f + p.Y, p.Z }; hips.Rotation = { p.Lean, p.Twist, p.Tilt };
		const float wide = 1.0f / std::sqrt(std::clamp(squash, 0.5f, 1.6f)); hips.Scale = { wide, std::clamp(squash, 0.5f, 1.6f), wide };
		T(m_Head).Rotation = { p.HeadP - p.Lean * 0.5f, p.HeadY - p.Twist * 0.6f, p.HeadR - p.Tilt * 0.5f };
		T(m_ArmL).Rotation = { -p.ArmLP, 0, p.ArmLR }; T(m_ArmR).Rotation = { -p.ArmRP, 0, -p.ArmRR };
		T(m_ForeL).Rotation = { -p.ElbL, 0, 0 }; T(m_ForeR).Rotation = { -p.ElbR, 0, 0 };
		T(m_OwnTool).Rotation = { p.Tool, 0, 0 };
		// Sinking hips bend both knees so the feet stay on the ground.
		const bool lying = m_Move == Move::Down; const float bend = lying ? 0.0f : glm::degrees(std::acos(std::clamp(1.0f + std::min(0.0f, p.Y) / 0.43f, 0.5f, 1.0f)));
		const auto leg = [&](Entity thigh, Entity shin, Entity foot, float x, float pitch, float knee) {
			T(thigh).Position = { x, 0.52f + p.Y, p.Z * (lying ? 1.0f : 0.8f) }; T(thigh).Rotation = { -(pitch + bend), 0, x * 18 }; T(shin).Rotation = { knee + 2 * bend, 0, 0 };
			T(foot).Rotation = { lying ? -20.0f : (pitch - knee - bend) * 0.75f, 0, 0 };
		};
		leg(m_LegL, m_ShinL, m_FootL, 0.17f, p.LegL, p.KneeL); leg(m_LegR, m_ShinR, m_FootR, -0.17f, p.LegR, p.KneeR);
		const bool open = p.Mouth > 0.42f; const float laugh = std::clamp(p.Mouth, 0.3f, 1.4f);
		T(m_Smile).Scale = open ? Vec3(0.001f) : Vec3(0.19f, 0.15f * (std::abs(p.Joy) < 0.25f ? 0.25f : p.Joy), 0.12f);
		T(m_Grin).Scale = open ? Vec3(0.80f + 0.18f * laugh, 0.35f + 0.65f * laugh, 1) : Vec3(0.001f);
		m_Eyes.Update(dt, m_LookYaw / 45.0f, lookUp * 1.4f, m_Move == Move::Down, p.Anger, p.Raise, p.Wide);
		m_Shadow.Place(Position + Vec3(std::sin(glm::radians(Yaw)), 0, std::cos(glm::radians(Yaw))) * p.Z * (lying ? 1.8f : 0.8f), lying ? 1.5f : 1.15f, lying ? 1.5f : 1.05f, Position.y + std::max(0.0f, p.Y));
		m_Flash.Update(dt);
		if (m_GearPop < 1 && m_Gear[m_PopSlot] != Entity::Null) { m_GearPop = std::min(1.0f, m_GearPop + dt * 2.6f); T(m_Gear[m_PopSlot]).Scale = Vec3(std::max(0.01f, BackOut(m_GearPop))); }
	}
}
