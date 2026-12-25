#include <Funke/Scripting.hpp>
#include "Monster.hpp"

namespace Keller {
	const MonsterInfo k_Monsters[k_MonsterCount] = {
		{ "Staubmops", 3, 1, 1, "Er haart. Überall hin.", "Alle niesen vor Rührung." },
		{ "Klops der Grausame", 4, 1, 1, "Lauwarm und sehr beleidigt.", "Mit Soße war er netter." },
		{ "Sockenwurm", 5, 1, 1, "Hier landen also die linken Socken!", "Endlich wieder ein Paar." },
		{ "Gurkengeist", 6, 1, 1, "Haltbar bis 1974. Sauer seit 1975.", "Deckel drauf, Ruhe im Keller." },
		{ "König Knolle", 7, 2, 1, "Er keimt vor Zorn.", "Heute gibt es Kartoffelpuffer." },
		{ "Fasskrabbe", 8, 2, 2, "Sie läuft seitwärts und denkt quer.", "Das Fass ist übergelaufen." },
		{ "Strickspinne Gisela", 10, 2, 2, "Acht Beine, acht Stricknadeln.", "Masche verloren, Kampf verloren." },
		{ "Waschbottich Willi", 11, 2, 2, "Schleudert mit 1200 Umdrehungen.", "Ganz schön eingegangen, der Willi." },
		{ "Kesseldrache Henriette", 13, 3, 3, "Unter Dampf seit vier Generationen.", "Der ganze Keller tobt!" },
	};

	Entity Monster::Swing(const Vec3& pos, const Vec3& rot, const Vec3& amp, float phase, float rate, Entity parent, const Vec3& lift) {
		Entity e = Joint(*m_Scene, parent == Entity::Null ? m_Body : parent, pos, rot);
		m_Limbs.push_back({ e, rot, amp, phase, rate, pos, lift });
		return e;
	}

	void Monster::Mouth(const Vec3& pos, float w, float h, int teeth, uint32_t inside) {
		m_MouthE = Joint(*m_Scene, m_Body, pos);
		P(m_MouthE, Mesh::Ball, Mat::Matte, inside, { 0, 0, 0 }, { w, h, 0.16f });
		for (int i = 0; i < teeth; ++i) {
			const float x = (i - (teeth - 1) * 0.5f) * w * 0.8f / teeth;
			P(m_MouthE, Mesh::Cone, Mat::Satin, 0xfff6e2, { x, h * 0.28f, 0.06f }, { w * 0.6f / teeth, h * 0.5f, 0.07f }, { 180, 0, 0 });
		}
	}

	void Monster::Spawn(Scene& scene, int kind, const Vec3& at) {
		Despawn();
		m_Scene = &scene; m_Kind = kind; Position = at; m_Size = 1; m_Shown = 0; m_Act = Act::Idle; m_Time = 0; m_Clock = 0; m_Travel = -1; m_LookYaw = 0; m_Base = 0; m_LimbClock = 0; m_MouthE = Entity::Null; m_Eyes = Eyes{};
		m_Root = Joint(scene, Entity::Null, at, { 0, Yaw, 0 }, Vec3(0.01f));
		m_Body = Joint(scene, m_Root, Vec3(0.0f));
		BuildKind();
	}

	void Monster::Despawn() {
		if (m_Root != Entity::Null) m_Root.Destroy();
		m_Root = Entity::Null; m_Limbs.clear();
	}

	void Monster::BuildKind() {
		Scene& s = *m_Scene;
		m_Rate = 1; m_Bob = 0.05f; m_Sway = 3; m_Breath = 0.05f;
		switch (m_Kind) {
		case 0: {   // dust pug
			m_Height = 1.15f; m_Rate = 1.6f; m_Bob = 0.09f;
			P(m_Body, Mesh::Ball, Mat::Matte, 0xa79db8, { 0, 0.56f, 0 }, { 1.0f, 0.84f, 1.08f });
			for (int i = 0; i < 13; ++i) { const float a = i * 0.382f, y = -0.75f + i * 0.125f, r = std::sqrt(std::max(0.05f, 1 - y * y)); P(m_Body, Mesh::Ball, Mat::Matte, i % 3 ? 0xa79db8 : 0xb9b0c8, { 0.44f * r * Sin(a), 0.58f + 0.36f * y, -0.08f + 0.46f * r * Sin(a + 0.25f) * (Sin(a + 0.25f) > 0 ? 0.62f : 1.0f) }, Vec3(0.46f - 0.02f * (i % 4))); }
			P(m_Body, Mesh::Dumpling, Mat::Matte, 0xd9cfe0, { 0, 0.52f, 0.50f }, { 0.56f, 0.42f, 0.36f });
			P(m_Body, Mesh::Ball, Mat::Satin, 0x2a2233, { 0, 0.62f, 0.68f }, { 0.17f, 0.12f, 0.12f });
			m_Eyes.Build(s, m_Body, { 0, 0.76f, 0.54f }, 0.42f, 0.13f);
			Entity tongue = Swing({ 0, 0.42f, 0.66f }, { 20, 0, 0 }, { 16, 0, 9 }, 0, 2.2f); P(tongue, Mesh::RBox, Mat::Satin, 0xff7d8f, { 0, -0.10f, 0.02f }, { 0.17f, 0.28f, 0.06f });
			for (float x : { -1.0f, 1.0f }) { Entity ear = Swing({ x * 0.38f, 0.94f, 0.22f }, { 0, 0, -x * 26 }, { 9, 0, 12 }, x * 0.1f, 2); P(ear, Mesh::Bean, Mat::Matte, 0x7d7291, { 0, -0.12f, 0 }, { 0.24f, 0.38f, 0.16f }); }
			for (int i = 0; i < 4; ++i) { Entity leg = Swing({ i % 2 ? 0.3f : -0.3f, 0.26f, i < 2 ? 0.26f : -0.28f }, {}, { 22, 0, 0 }, i % 3 ? 0.5f : 0.0f, 2); P(leg, Mesh::Ball, Mat::Matte, 0x7d7291, { 0, -0.14f, 0.03f }, { 0.24f, 0.24f, 0.30f }); }
			Entity tail = Swing({ 0, 0.8f, -0.55f }, { -30, 0, 0 }, { 0, 0, 38 }, 0, 3); P(tail, Mesh::Ball, Mat::Matte, 0xc7bdd4, { 0, 0.16f, 0 }, Vec3(0.30f, 0.36f, 0.30f));
			break;
		}
		case 1: {   // dumpling
			m_Height = 1.4f; m_Breath = 0.09f; m_Bob = 0.03f; m_Rate = 1.1f;
			P(m_Body, Mesh::Dumpling, Mat::Matte, 0xf0ddb4, { 0, 0.78f, 0 }, { 1.38f, 1.38f, 1.3f });
			P(m_Body, Mesh::Dumpling, Mat::Satin, 0x8a4a22, { 0, 1.16f, 0 }, { 1.14f, 0.68f, 1.08f });
			for (float x : { -0.44f, 0.1f, 0.5f }) P(m_Body, Mesh::Bean, Mat::Satin, 0x8a4a22, { x, 0.94f, 0.42f - std::abs(x) * 0.3f }, { 0.20f, 0.52f, 0.20f });
			for (int i = 0; i < 3; ++i) { Entity leaf = Swing({ -0.05f + i * 0.07f, 1.42f, 0 }, { 0, i * 120.0f, 34 }, { 6, 0, 10 }, i * 0.2f); P(leaf, Mesh::Bean, Mat::Satin, 0x58a84a, { 0, 0.16f, 0 }, { 0.17f, 0.40f, 0.05f }); }
			m_Eyes.Build(s, m_Body, { 0, 0.90f, 0.58f }, 0.38f, 0.13f, 0xffffff, true); Mouth({ 0, 0.54f, 0.56f }, 0.46f, 0.26f, 3);
			for (float x : { -1.0f, 1.0f }) {
				Entity arm = Swing({ x * 0.62f, 0.74f, 0.1f }, { -20, 0, x * 34 }, { 14, 0, 12 }, x * 0.25f); P(arm, Mesh::Limb, Mat::Matte, 0xe8d2a4, { 0, 0, 0 }, { 0.20f, 0.42f, 0.20f }); P(arm, Mesh::Ball, Mat::Matte, 0xf0ddb4, { 0, -0.42f, 0 }, Vec3(0.26f));
				Entity foot = Swing({ x * 0.30f, 0.2f, 0.06f }, {}, { 20, 0, 0 }, x > 0 ? 0.5f : 0); P(foot, Mesh::RBox, Mat::Matte, 0xd9bf8a, { 0, -0.11f, 0.08f }, { 0.32f, 0.19f, 0.44f });
			}
			break;
		}
		case 2: {   // sock worm: nested joints make the wave travel up the body
			m_Height = 1.9f; m_Rate = 0.9f; m_Sway = 5;
			Entity j = Swing({ 0, 0.12f, -0.15f }, { -18, 0, 0 }, { 6, 0, 12 }, 0);
			for (int i = 0; i < 7; ++i) {
				P(j, Mesh::Ball, Mat::Matte, i % 2 ? 0xfbefd5 : 0x2fa79b, { 0, 0.05f, 0 }, { 0.62f - i * 0.012f, 0.42f, 0.62f - i * 0.012f });
				if (i < 6) j = Swing({ 0, 0.235f, 0 }, { i < 3 ? -7.0f : 13.0f, 0, 0 }, { 5, 0, 10 }, -0.11f * (i + 1), 1, j);
			}
			P(j, Mesh::Bean, Mat::Matte, 0x2fa79b, { 0, 0.14f, 0.26f }, { 0.66f, 0.96f, 0.56f }, { 84, 0, 0 });
			P(j, Mesh::Ball, Mat::Matte, 0xe2533a, { 0, 0.16f, 0.62f }, { 0.50f, 0.42f, 0.32f });
			Entity jaw = Swing({ 0, 0.02f, 0.18f }, { 16, 0, 0 }, { 13, 0, 0 }, 0, 2, j); P(jaw, Mesh::Bean, Mat::Matte, 0x248a80, { 0, -0.03f, 0.26f }, { 0.50f, 0.66f, 0.22f }, { 90, 0, 0 });
			Entity tongue = Swing({ 0, 0.05f, 0.56f }, { 0, 0, 0 }, { 12, 24, 0 }, 0, 3, j); P(tongue, Mesh::RBox, Mat::Satin, 0xff7d8f, { 0, 0, 0.2f }, { 0.13f, 0.04f, 0.42f });
			for (float x : { -0.16f, 0.16f }) P(j, Mesh::Ball, Mat::Satin, 0xf2b134, { x, 0.42f, 0.24f }, Vec3(0.30f));
			m_Eyes.Build(s, j, { 0, 0.44f, 0.36f }, 0.32f, 0.11f);
			P(m_Body, Mesh::Ball, Mat::Matte, 0xe2533a, { 0, 0.14f, -0.42f }, { 0.60f, 0.28f, 0.74f });
			break;
		}
		case 3: {   // pickle ghost
			m_Height = 1.9f; m_Base = 0.42f; m_Bob = 0.15f; m_Rate = 0.6f; m_Sway = 7;
			Entity g = Swing({ 0, 0.62f, 0 }, {}, { 5, 14, 5 }, 0.2f);
			P(g, Mesh::Bean, Mat::Satin, 0x6ea83a, { 0, 0.02f, 0 }, { 0.62f, 1.05f, 0.58f });
			for (int i = 0; i < 9; ++i) P(g, Mesh::Ball, Mat::Satin, 0x4f8428, { 0.27f * Sin(i * 0.38f), -0.30f + i * 0.075f, 0.27f * Sin(i * 0.38f + 0.25f) }, Vec3(0.08f));
			m_Eyes.Build(s, g, { 0, 0.18f, 0.22f }, 0.26f, 0.105f, 0xf6ffd8, true);
			P(g, Mesh::Ball, Mat::Matte, 0x2a3d14, { 0, -0.07f, 0.27f }, { 0.20f, 0.16f, 0.08f });
			P(m_Body, Mesh::Jar, Mat::Glass, 0xa8f0b0, { 0, 0.62f, 0 }, { 1.12f, 1.30f, 1.12f });
			Entity lid = Swing({ 0, 1.30f, 0 }, {}, { 6, 0, 8 }, 0, 2.5f, Entity::Null, { 0, 0.05f, 0 }); P(lid, Mesh::Cyl, Mat::Metal, 0xf2b134, { 0, 0.05f, 0 }, { 0.92f, 0.16f, 0.92f });
			P(m_Body, Mesh::RBox, Mat::Matte, 0xfbefd5, { 0, 0.38f, 0.50f }, { 0.52f, 0.26f, 0.10f });
			for (int i = 0; i < 5; ++i) { Entity w = Swing({ 0.28f * Sin(i / 5.0f), 0.02f, 0.28f * Sin(i / 5.0f + 0.25f) }, {}, { 16, 0, 16 }, i * 0.2f, 1.5f); P(w, Mesh::Cone, Mat::Glow, 0x8fe07a, { 0, -0.18f, 0 }, { 0.22f, 0.44f, 0.22f }, { 180, 0, 0 }); }
			for (float x : { -1.0f, 1.0f }) { Entity arm = Swing({ x * 0.56f, 0.72f, 0.1f }, { -70, 0, x * 22 }, { 18, 0, 10 }, x * 0.25f); P(arm, Mesh::Limb, Mat::Satin, 0x6ea83a, {}, { 0.16f, 0.46f, 0.16f }); P(arm, Mesh::Ball, Mat::Satin, 0x86c24a, { 0, -0.46f, 0 }, Vec3(0.22f)); }
			{ Entity l = Joint(s, m_Body, { 0, 0.6f, 0.2f }); auto& pl = l.AddComponent<PointLightComponent>(); pl.Color = Hex(0x9dff7a); pl.Intensity = 3; pl.Range = 3.4f; }
			break;
		}
		case 4: {   // potato king
			m_Height = 1.95f; m_Sway = 6; m_Rate = 0.8f; m_Breath = 0.06f;
			P(m_Body, Mesh::Potato, Mat::Matte, 0xc8995a, { 0, 0.88f, 0 }, { 1.18f, 1.22f, 1.02f });
			P(m_Body, Mesh::Crown, Mat::Metal, 0xffc93c, { 0, 1.52f, 0 }, { 0.62f, 0.58f, 0.62f }, { -6, 0, 8 });
			m_Eyes.Build(s, m_Body, { 0.03f, 1.10f, 0.45f }, 0.34f, 0.12f, 0xffffff, true); Mouth({ 0, 0.74f, 0.50f }, 0.42f, 0.22f, 4);
			for (int i = 0; i < 6; ++i) { const float a = 0.12f + i * 0.155f; Entity sp = Swing({ 0.48f * Sin(a), 0.55f + (i % 3) * 0.28f, 0.42f * Sin(a + 0.25f) }, { 40 * Sin(a + 0.25f), 0, -40 * Sin(a) }, { 9, 0, 9 }, i * 0.17f, 1.4f); P(sp, Mesh::Bean, Mat::Satin, 0xd8e08a, { 0, 0.09f, 0 }, { 0.10f, 0.28f, 0.10f }); P(sp, Mesh::Ball, Mat::Satin, 0xb06fc0, { 0, 0.22f, 0 }, Vec3(0.09f)); }
			Entity cape = Swing({ 0, 1.16f, -0.36f }, { 14, 0, 0 }, { 8, 0, 4 }, 0.3f); P(cape, Mesh::RBox, Mat::Matte, 0xb5283c, { 0, -0.44f, -0.06f }, { 1.02f, 1.0f, 0.10f }); P(cape, Mesh::RBox, Mat::Matte, 0xfff3dd, { 0, -0.90f, -0.06f }, { 1.06f, 0.14f, 0.14f });
			for (float x : { -1.0f, 1.0f }) {
				Entity arm = Swing({ x * 0.54f, 0.98f, 0.08f }, { x > 0 ? -20.0f : -62.0f, 0, x * 30 }, { 12, 0, 8 }, x * 0.25f); P(arm, Mesh::Limb, Mat::Matte, 0xb88748, {}, { 0.18f, 0.52f, 0.18f }); P(arm, Mesh::Ball, Mat::Matte, 0xc8995a, { 0, -0.52f, 0 }, Vec3(0.24f));
				if (x < 0) { P(arm, Mesh::Cyl, Mat::Metal, 0xffc93c, { 0, -0.52f, 0.12f }, { 0.07f, 0.95f, 0.07f }, { 90, 0, 0 }); P(arm, Mesh::Ball, Mat::Satin, 0xe2533a, { 0, -0.52f, 0.64f }, Vec3(0.20f)); }
				Entity foot = Swing({ x * 0.26f, 0.26f, 0 }, {}, { 18, 0, 0 }, x > 0 ? 0.5f : 0); P(foot, Mesh::RBox, Mat::Matte, 0x9a6f3a, { 0, -0.16f, 0.10f }, { 0.30f, 0.20f, 0.46f });
			}
			break;
		}
		case 5: {   // barrel crab
			m_Height = 1.7f; m_Rate = 1.7f; m_Sway = 4; m_Bob = 0.06f;
			P(m_Body, Mesh::Barrel, Mat::Wood, 0xd09a68, { 0, 0.84f, -0.05f }, { 1.12f, 1.35f, 1.12f }, { 0, 0, 90 });
			for (float x : { -0.42f, 0.42f }) P(m_Body, Mesh::Hoop, Mat::Metal, 0x5f6478, { x, 0.84f, -0.05f }, { 1.06f, 0.10f, 1.06f }, { 0, 0, 90 });
			for (float x : { -1.0f, 1.0f }) {
				Entity stalk = Swing({ x * 0.24f, 1.30f, 0.26f }, { 10, 0, -x * 12 }, { 5, 0, 10 }, x * 0.15f); P(stalk, Mesh::Cyl, Mat::Satin, 0xe0603a, { 0, 0.14f, 0 }, { 0.09f, 0.36f, 0.09f }); P(stalk, Mesh::Ball, Mat::Satin, 0xe0603a, { 0, 0.36f, 0 }, Vec3(0.29f));
				P(stalk, Mesh::Ball, Mat::Satin, 0xffffff, { 0, 0.37f, 0.07f }, Vec3(0.24f)); P(stalk, Mesh::Ball, Mat::Satin, 0x1d1426, { 0, 0.37f, 0.16f }, Vec3(0.11f));
				for (int i = 0; i < 3; ++i) { Entity leg = Swing({ x * 0.44f, 0.66f, 0.30f - i * 0.32f }, { 0, -x * (i - 1) * 24.0f, x * 58 }, { 0, 16, 16 }, i * 0.33f + (x > 0 ? 0.5f : 0), 2); P(leg, Mesh::Limb, Mat::Satin, 0xe0603a, {}, { 0.16f, 0.48f, 0.16f }); Entity shin = Joint(s, leg, { 0, -0.44f, 0 }, { 0, 0, -x * 62 }); P(shin, Mesh::Cone, Mat::Satin, 0xc24a2a, { 0, -0.20f, 0 }, { 0.15f, 0.50f, 0.15f }, { 180, 0, 0 }); }
				Entity claw = Swing({ x * 0.62f, 0.86f, 0.40f }, { -78, x * 12, x * 26 }, { 14, 0, 14 }, x * 0.25f); P(claw, Mesh::Limb, Mat::Satin, 0xe0603a, {}, { 0.20f, 0.46f, 0.20f });
				Entity a = Swing({ 0, -0.46f, 0 }, { 0, 0, 14 }, { 0, 0, 17 }, 0, 3, claw), b = Swing({ 0, -0.46f, 0 }, { 0, 0, -14 }, { 0, 0, -17 }, 0, 3, claw);
				P(a, Mesh::Bean, Mat::Satin, 0xff7a4e, { 0.09f, -0.22f, 0 }, { 0.27f, 0.58f, 0.27f }, { 180, 0, 0 }); P(b, Mesh::Bean, Mat::Satin, 0xff7a4e, { -0.09f, -0.18f, 0 }, { 0.20f, 0.48f, 0.22f }, { 180, 0, 0 });
			}
			Mouth({ 0, 0.78f, 0.52f }, 0.56f, 0.28f, 5);
			break;
		}
		case 6: {   // knitting spider
			m_Height = 1.9f; m_Rate = 1.2f; m_Bob = 0.10f; m_Sway = 4;
			P(m_Body, Mesh::Ball, Mat::Matte, 0x5b3a78, { 0, 1.02f, -0.42f }, { 1.20f, 1.10f, 1.25f });
			for (int i = 0; i < 3; ++i) P(m_Body, Mesh::Ring, Mat::Matte, i % 2 ? 0xf0a7bd : 0xf2b134, { 0, 1.02f, -0.72f + i * 0.30f }, { 1.10f + (i == 1) * 0.10f, 1.4f, 1.04f + (i == 1) * 0.10f }, { 90, 0, 0 });
			P(m_Body, Mesh::Ball, Mat::Matte, 0x7a4f9e, { 0, 0.96f, 0.36f }, { 0.84f, 0.78f, 0.74f });
			P(m_Body, Mesh::Dome, Mat::Matte, 0xe2533a, { 0, 1.20f, 0.32f }, { 0.78f, 0.60f, 0.72f }); P(m_Body, Mesh::Fuzz, Mat::Matte, 0xfff3dd, { 0, 1.56f, 0.32f }, Vec3(0.30f));
			m_Eyes.Build(s, m_Body, { 0, 1.02f, 0.66f }, 0.32f, 0.13f);
			for (float x : { -0.17f, 0.17f }) P(m_Body, Mesh::Ring, Mat::Metal, 0xf2d14b, { x, 1.02f, 0.80f }, { 0.33f, 0.5f, 0.33f }, { 90, 0, 0 });
			for (float x : { -0.09f, 0.09f }) P(m_Body, Mesh::Cone, Mat::Satin, 0xfff6e2, { x, 0.68f, 0.66f }, { 0.09f, 0.22f, 0.09f }, { 180, 0, 0 });
			for (int i = 0; i < 6; ++i) {
				const float x = i < 3 ? 1.0f : -1.0f; const int k = i % 3;
				Entity leg = Swing({ x * 0.34f, 1.0f, 0.16f - k * 0.26f }, { 0, -x * (k - 1) * 32.0f, x * 118 }, { 0, 10, 9 }, k * 0.33f + (x > 0 ? 0.5f : 0), 1.6f);
				P(leg, Mesh::Limb, Mat::Matte, 0x4a2f63, {}, { 0.13f, 0.66f, 0.13f }); Entity shin = Joint(s, leg, { 0, -0.62f, 0 }, { 0, 0, -x * 104 }); P(shin, Mesh::Limb, Mat::Matte, 0x7a4f9e, {}, { 0.11f, 1.20f, 0.11f }); P(shin, Mesh::Ball, Mat::Matte, 0xf0a7bd, { 0, -1.16f, 0 }, Vec3(0.17f));
			}
			for (float x : { -1.0f, 1.0f }) { Entity arm = Swing({ x * 0.30f, 0.84f, 0.52f }, { -64, x * -14, x * 10 }, { 20, 0, 14 }, x * 0.25f, 2.6f); P(arm, Mesh::Limb, Mat::Matte, 0x7a4f9e, {}, { 0.12f, 0.46f, 0.12f }); P(arm, Mesh::Cyl, Mat::Metal, 0xd4dcea, { 0, -0.46f, 0.16f }, { 0.04f, 0.80f, 0.04f }, { 62, 0, x * 26 }); }
			P(m_Body, Mesh::RBox, Mat::Matte, 0xf2b134, { 0, 0.44f, 0.94f }, { 0.36f, 0.36f, 0.05f }); P(m_Body, Mesh::Ball, Mat::Matte, 0xf2b134, { 0.62f, 0.18f - 0.0f, 0.78f }, Vec3(0.36f));
			break;
		}
		case 7: {   // wash tub
			m_Height = 1.9f; m_Rate = 2.2f; m_Bob = 0.05f; m_Sway = 5; m_Breath = 0.03f;
			P(m_Body, Mesh::Pot, Mat::Metal, 0x7fa9cf, { 0, 0.30f, 0 }, { 1.42f, 1.15f, 1.42f });
			for (float y : { 0.50f, 0.82f }) P(m_Body, Mesh::Hoop, Mat::Metal, 0x5a7ea3, { 0, y, 0 }, { 1.18f + y * 0.12f, 0.08f, 1.18f + y * 0.12f });
			Entity drum = Swing({ 0, 1.20f, 0 }, {}, { 0, 60, 0 }, 0, 0.5f);
			for (int i = 0; i < 9; ++i) P(drum, Mesh::Ball, Mat::Satin, i % 3 ? 0xffffff : 0xdff2ff, { 0.40f * Sin(i / 9.0f), (i % 2) * 0.12f, 0.40f * Sin(i / 9.0f + 0.25f) }, Vec3(0.44f + (i % 3) * 0.06f));
			P(drum, Mesh::RBox, Mat::Matte, 0xe2533a, { 0.18f, 0.24f, 0.10f }, { 0.50f, 0.12f, 0.36f }, { 14, 30, 22 }); P(drum, Mesh::RBox, Mat::Matte, 0xf2b134, { -0.24f, 0.22f, -0.1f }, { 0.44f, 0.12f, 0.36f }, { -10, 70, -18 });
			m_Eyes.Build(s, m_Body, { 0, 0.88f, 0.62f }, 0.40f, 0.14f, 0xffffff, true); Mouth({ 0, 0.54f, 0.56f }, 0.56f, 0.20f, 6, 0x23364d);
			for (float x : { -1.0f, 1.0f }) {
				Entity arm = Swing({ x * 0.70f, 0.92f, 0 }, { -40, 0, x * 30 }, { 26, 0, 14 }, x * 0.25f); P(arm, Mesh::Limb, Mat::Satin, 0x9fb8cf, {}, { 0.15f, 0.60f, 0.15f }); P(arm, Mesh::RBox, Mat::Wood, 0xffd09a, { 0, -0.74f, 0.05f }, { 0.36f, 0.46f, 0.12f });
				Entity foot = Swing({ x * 0.32f, 0.30f, 0 }, {}, { 22, 0, 0 }, x > 0 ? 0.5f : 0); P(foot, Mesh::Cyl, Mat::Metal, 0x5a7ea3, { 0, -0.10f, 0 }, { 0.15f, 0.26f, 0.15f }); P(foot, Mesh::Ball, Mat::Metal, 0x3f5a78, { 0, -0.22f, 0.05f }, { 0.30f, 0.18f, 0.36f });
			}
			break;
		}
		default: {  // boiler dragon
			m_Height = 2.6f; m_Rate = 0.7f; m_Sway = 3; m_Breath = 0.05f; m_Bob = 0.06f;
			P(m_Body, Mesh::Barrel, Mat::Metal, 0x9e4634, { 0, 1.06f, 0 }, { 1.52f, 1.75f, 1.45f });
			for (float y : { 0.48f, 1.64f }) P(m_Body, Mesh::Hoop, Mat::Metal, 0xd9a441, { 0, y, 0 }, { 1.36f, 0.13f, 1.30f });
			P(m_Body, Mesh::Ring, Mat::Metal, 0x3a3344, { 0, 0.92f, 0.70f }, { 0.86f, 1.6f, 0.86f }, { 90, 0, 0 }); P(m_Body, Mesh::Ball, Mat::Glow, 0xff8a2a, { 0, 0.92f, 0.66f }, { 0.76f, 0.76f, 0.20f });
			for (int i = 0; i < 4; ++i) P(m_Body, Mesh::Cyl, Mat::Metal, 0x3a3344, { -0.24f + i * 0.16f, 0.92f, 0.78f }, { 0.06f, 0.76f, 0.06f });
			Entity neck = Swing({ 0, 1.86f, 0.18f }, { 22, 0, 0 }, { 6, 12, 4 }, 0); P(neck, Mesh::Cyl, Mat::Metal, 0xb9583f, { 0, 0.16f, 0 }, { 0.46f, 0.50f, 0.46f }); P(neck, Mesh::Hoop, Mat::Metal, 0xd9a441, { 0, 0.32f, 0 }, { 0.52f, 0.10f, 0.52f });
			Entity head = Swing({ 0, 0.52f, 0.10f }, { -18, 0, 0 }, { 5, 0, 5 }, 0.2f, 1, neck); P(head, Mesh::RBox, Mat::Metal, 0xb9583f, { 0, 0.10f, 0.10f }, { 0.78f, 0.56f, 0.72f }); P(head, Mesh::RBox, Mat::Metal, 0xc96a4c, { 0, 0.04f, 0.56f }, { 0.60f, 0.30f, 0.52f });
			Entity jaw = Swing({ 0, -0.10f, 0.20f }, { 14, 0, 0 }, { 12, 0, 0 }, 0, 1.5f, head); P(jaw, Mesh::RBox, Mat::Metal, 0x8a3a2a, { 0, -0.05f, 0.34f }, { 0.54f, 0.16f, 0.66f }); P(jaw, Mesh::Ball, Mat::Glow, 0xffa63d, { 0, 0.04f, 0.26f }, { 0.40f, 0.10f, 0.50f });
			for (int i = 0; i < 4; ++i) P(head, Mesh::Cone, Mat::Satin, 0xfff6e2, { -0.21f + i * 0.14f, -0.13f, 0.76f }, { 0.09f, 0.16f, 0.09f }, { 180, 0, 0 });
			m_Eyes.Build(s, head, { 0, 0.32f, 0.40f }, 0.40f, 0.13f, 0xffe27a, true);
			for (float x : { -1.0f, 1.0f }) {
				P(head, Mesh::Cone, Mat::Metal, 0xd9a441, { x * 0.32f, 0.50f, -0.12f }, { 0.17f, 0.46f, 0.17f }, { -30, 0, -x * 22 }); P(head, Mesh::Cyl, Mat::Metal, 0x3a3344, { x * 0.15f, 0.20f, 0.74f }, { 0.12f, 0.10f, 0.12f });
				Entity wing = Swing({ x * 0.60f, 1.52f, -0.36f }, { 0, x * 26, x * 50 }, { 0, 12, 22 }, 0, 1.4f); for (int k = 0; k < 4; ++k) P(wing, Mesh::RBox, Mat::Metal, k % 2 ? 0xd9a441 : 0xc0894a, { x * (0.22f + k * 0.21f), 0.16f - k * 0.05f, 0 }, { 0.17f, 0.96f - k * 0.17f, 0.07f });
				Entity arm = Swing({ x * 0.66f, 1.22f, 0.26f }, { -48, 0, x * 24 }, { 14, 0, 9 }, x * 0.25f); P(arm, Mesh::Limb, Mat::Metal, 0xb9583f, {}, { 0.23f, 0.62f, 0.23f }); for (int k = -1; k < 2; ++k) P(arm, Mesh::Cone, Mat::Metal, 0xd9a441, { k * 0.10f, -0.72f, 0 }, { 0.10f, 0.26f, 0.10f }, { 180, 0, k * 14.0f });
				Entity foot = Swing({ x * 0.42f, 0.30f, 0.06f }, {}, { 12, 0, 0 }, x > 0 ? 0.5f : 0); P(foot, Mesh::RBox, Mat::Metal, 0x8a3a2a, { 0, -0.15f, 0.12f }, { 0.44f, 0.30f, 0.66f });
			}
			Entity tail = m_Body; for (int i = 0; i < 5; ++i) { tail = Swing(i ? Vec3(0, 0, -0.32f) : Vec3(0, 0.40f, -0.62f), { i ? 9.0f : -12.0f, 0, 0 }, { 0, 15, 0 }, -0.12f * i, 1, tail); P(tail, Mesh::Ball, Mat::Metal, i % 2 ? 0xd9a441 : 0x9e4634, { 0, 0, -0.12f }, Vec3(0.44f - i * 0.06f)); }
			P(m_Body, Mesh::Cyl, Mat::Metal, 0x3a3344, { 0.36f, 2.05f, -0.30f }, { 0.22f, 0.56f, 0.22f });
			{ Entity l = Joint(s, m_Body, { 0, 1.0f, 1.2f }); auto& pl = l.AddComponent<PointLightComponent>(); pl.Color = Hex(0xff7a2a); pl.Intensity = 6; pl.Range = 5; }
			break;
		}
		}
	}

	void Monster::Update(float dt) {
		Landed = false;
		if (!Alive()) return;
		m_Clock += dt; m_Time += dt;
		m_Shown = std::min(1.0f, m_Shown + dt * 3.2f);
		float y = m_Base + m_Bob * std::abs(Sin(m_Clock * m_Rate * 0.5f)) * (m_Base > 0 ? 0 : 1) + (m_Base > 0 ? m_Bob * Sin(m_Clock * m_Rate) : 0), z = 0, lean = 0, tilt = m_Sway * Sin(m_Clock * m_Rate * 0.5f), twist = 0;
		float squash = 1 + m_Breath * Sin(m_Clock * m_Rate), busy = 1, mouth = 0.75f + 0.25f * Sin(m_Clock * m_Rate), size = m_Size * BackOut(m_Shown);
		if (m_Travel >= 0) {
			const float before = m_Travel; m_Travel += dt / m_TravelTime;
			const float k = std::min(1.0f, m_Travel), h = k * m_Hops, f = h - std::floor(h);
			Landed = std::floor(before * m_Hops) != std::floor(m_Travel * m_Hops);
			Position = glm::mix(m_From, m_To, Smooth(0, 1, k));
			y += 4 * f * (1 - f) * 0.62f; squash *= 0.80f + 0.42f * Smooth(0, 0.35f, std::min(f, 1 - f) * 1.4f); busy = 2.4f; lean = 9;
			if (m_Travel >= 1) { m_Travel = -1; Position = m_To; }
		}
		const float t = m_Time;
		switch (m_Act) {
		case Act::Attack: {
			const float wind = Smooth(0, 0.34f, t) * (1 - Smooth(0.38f, 0.46f, t)), hit = Smooth(0.38f, 0.46f, t) * (1 - Smooth(0.75f, 1.1f, t));
			lean = -24 * wind + 30 * hit; z = -0.42f * wind + 1.35f * hit; y += 0.55f * Smooth(0.28f, 0.42f, t) * (1 - Smooth(0.42f, 0.52f, t)); squash *= 1 - 0.16f * wind + 0.12f * hit; mouth = 0.8f + 1.1f * hit; busy = 2;
			if (t > 1.15f) m_Act = Act::Idle;
			break;
		}
		case Act::Hurt: {
			const float k = std::exp(-4 * t); z = -0.5f * k; lean = -26 * k; squash *= 1 - 0.30f * k * std::cos(t * 24); tilt += 18 * Sin(t * 4) * k; mouth = 1 + k; busy = 3;
			if (t > 0.9f) m_Act = Act::Idle;
			break;
		}
		case Act::Die: {
			const float k = Smooth(0, 0.75f, t); twist = 720 * k * k; y += 1.1f * Smooth(0, 0.5f, t) * (1 - Smooth(0.5f, 0.8f, t)); size *= std::max(0.01f, 1 - Smooth(0.35f, 0.80f, t)); busy = 4; mouth = 1.8f;
			break;
		}
		case Act::Taunt: {
			const float b = std::abs(Sin(t * 1.3f)); y += 0.34f * b; squash *= 0.90f + 0.18f * b; tilt += 12 * Sin(t * 1.3f); mouth = 1.6f; busy = 2.2f;
			if (t > 1.9f) m_Act = Act::Idle;
			break;
		}
		case Act::Roar: {
			const float k = Smooth(0, 0.25f, t) * (1 - Smooth(0.9f, 1.25f, t)); lean = -18 * k; squash *= 1 + 0.16f * k; tilt += 3 * Sin(t * 13) * k; mouth = 1 + 1.3f * k; busy = 1 + 2 * k;
			if (t > 1.3f) m_Act = Act::Idle;
			break;
		}
		default: break;
		}
		Yaw += WrapAngle(m_FaceYaw - Yaw) * (1 - std::exp(-7 * dt));
		m_LookYaw = Damp(m_LookYaw, std::clamp(WrapAngle(YawTo(Position, m_Look) - Yaw), -50.0f, 50.0f), 5, dt);
		auto& root = T(m_Root); root.Position = Position; root.Rotation = { 0, Yaw, 0 }; root.Scale = Vec3(std::max(0.01f, size));
		auto& body = T(m_Body); body.Position = { 0, y, z }; body.Rotation = { lean, twist + m_LookYaw * 0.25f, tilt };
		const float wide = 1 / std::sqrt(std::max(0.3f, squash)); body.Scale = { wide, squash, wide };
		m_LimbClock += dt * m_Rate * busy;
		for (const Limb& l : m_Limbs) {
			const float w = Sin(m_LimbClock * l.Rate + l.Phase);
			auto& lt = T(l.E); lt.Rotation = l.Rot + l.Amp * w; lt.Position = l.Pos + l.Lift * std::max(0.0f, w);
		}
		if (m_MouthE != Entity::Null) T(m_MouthE).Scale = { 1, std::max(0.2f, mouth), 1 };
		if (m_Eyes.Root != Entity::Null) m_Eyes.Update(dt, m_LookYaw / 35.0f, m_Act == Act::Die);
	}
}
