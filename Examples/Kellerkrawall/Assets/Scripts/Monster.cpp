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
		P(m_MouthE, Mesh::Ball, Mat::Satin, 0xe0566a, { 0, -h * 0.26f, 0.045f }, { w * 0.58f, h * 0.42f, 0.10f });
		P(m_MouthE, Mesh::Ball, Mat::Matte, inside, { 0, 0, 0 }, { w, h, 0.16f });
		for (int i = 0; i < teeth; ++i) {
			const float x = (i - (teeth - 1) * 0.5f) * w * 0.8f / teeth;
			P(m_MouthE, Mesh::Cone, Mat::Satin, 0xfff6e2, { x, h * 0.28f, 0.06f }, { w * 0.6f / teeth, h * 0.5f, 0.07f }, { 180, 0, 0 });
		}
	}

	void Monster::Spawn(Scene& scene, int kind, const Vec3& at) {
		Despawn();
		m_Scene = &scene; m_Kind = kind; Position = at; m_Size = 1; m_Shown = 0; m_Act = Act::Idle; m_Time = 0; m_Clock = 0; m_Travel = -1; m_LookYaw = 0; m_Base = 0; m_LimbClock = 0; m_MouthE = m_MuzzleE = Entity::Null; m_Eyes = Eyes{}; m_Jelly = { 1, 0 }; m_NextTick = Rand(3, 6);
		m_Root = Joint(scene, Entity::Null, at, { 0, Yaw, 0 }, Vec3(0.01f));
		m_Body = Joint(scene, m_Root, Vec3(0.0f));
		BuildKind();
		if (m_MuzzleE == Entity::Null) m_MuzzleE = m_MouthE;
		m_Shadow.Build(scene);
	}

	void Monster::Despawn() {
		if (m_Root != Entity::Null) { m_Root.Destroy(); m_Shadow.E.Destroy(); }
		m_Root = Entity::Null; m_Limbs.clear(); m_Vents.clear(); m_Flash = {};
	}

	void Monster::BuildKind() {
		Scene& s = *m_Scene;
		m_Rate = 1; m_Bob = 0.05f; m_Sway = 3; m_Breath = 0.05f;
		constexpr float widths[k_MonsterCount] = { 1.7f, 1.9f, 1.3f, 1.3f, 1.8f, 2.3f, 2.9f, 2.1f, 2.8f };
		constexpr Tick ticks[k_MonsterCount] = { Tick::Shake, Tick::Hop, Tick::Peer, Tick::Peer, Tick::Hop, Tick::Peer, Tick::Hop, Tick::Shake, Tick::Puff };
		m_Width = widths[m_Kind]; m_Style = static_cast<Style>(m_Kind); m_Tick = ticks[m_Kind];
		switch (m_Kind) {
		case 0: {   // dust pug
			m_Height = 1.15f; m_Rate = 1.6f; m_Bob = 0.09f;
			P(m_Body, Mesh::Ball, Mat::Cloth, 0xa79db8, { 0, 0.56f, 0 }, { 1.0f, 0.84f, 1.08f });
			for (int i = 0; i < 13; ++i) { const float a = i * 0.382f, y = -0.75f + i * 0.125f, r = std::sqrt(std::max(0.05f, 1 - y * y)); P(m_Body, Mesh::Ball, Mat::Cloth, i % 3 ? 0xa79db8 : 0xb9b0c8, { 0.44f * r * Sin(a), 0.58f + 0.36f * y, -0.08f + 0.46f * r * Sin(a + 0.25f) * (Sin(a + 0.25f) > 0 ? 0.62f : 1.0f) }, Vec3(0.46f - 0.02f * (i % 4))); }
			P(m_Body, Mesh::Dumpling, Mat::Matte, 0xd9cfe0, { 0, 0.52f, 0.50f }, { 0.56f, 0.42f, 0.36f });
			P(m_Body, Mesh::Ball, Mat::Satin, 0x2a2233, { 0, 0.62f, 0.68f }, { 0.17f, 0.12f, 0.12f });
			m_Eyes.Build(s, m_Body, { 0, 0.76f, 0.54f }, 0.42f, 0.13f);
			Entity tongue = Swing({ 0, 0.42f, 0.66f }, { 20, 0, 0 }, { 16, 0, 9 }, 0, 2.2f); P(tongue, Mesh::RBox, Mat::Satin, 0xff7d8f, { 0, -0.10f, 0.02f }, { 0.17f, 0.28f, 0.06f });
			for (float x : { -1.0f, 1.0f }) { Entity ear = Swing({ x * 0.38f, 0.94f, 0.22f }, { 0, 0, -x * 26 }, { 9, 0, 12 }, x * 0.1f, 2); P(ear, Mesh::Bean, Mat::Cloth, 0x7d7291, { 0, -0.12f, 0 }, { 0.24f, 0.38f, 0.16f }); }
			for (int i = 0; i < 4; ++i) { Entity leg = Swing({ i % 2 ? 0.3f : -0.3f, 0.26f, i < 2 ? 0.26f : -0.28f }, {}, { 22, 0, 0 }, i % 3 ? 0.5f : 0.0f, 2); P(leg, Mesh::Ball, Mat::Cloth, 0x7d7291, { 0, -0.14f, 0.03f }, { 0.24f, 0.24f, 0.30f }); }
			Entity tail = Swing({ 0, 0.8f, -0.55f }, { -30, 0, 0 }, { 0, 0, 38 }, 0, 3); P(tail, Mesh::Ball, Mat::Cloth, 0xc7bdd4, { 0, 0.16f, 0 }, Vec3(0.30f, 0.36f, 0.30f));
			for (float y : { 0.0f, 0.055f }) P(m_Body, Mesh::Bean, Mat::Cloth, 0x8d82a1, { 0, 0.93f + y, 0.44f - y * 0.8f }, { 0.05f, 0.30f - y * 2, 0.05f }, { 0, 0, 90 });
			for (float x : { -1.0f, 1.0f }) { P(m_Body, Mesh::Ball, Mat::Cloth, 0xe8e0ee, { x * 0.13f, 0.50f, 0.64f }, { 0.27f, 0.22f, 0.20f }); for (int k = -1; k < 2; ++k) P(m_Body, Mesh::Bean, Mat::Matte, 0x5a4f6e, { x * 0.33f, 0.52f + k * 0.045f, 0.66f }, { 0.012f, 0.26f, 0.012f }, { 0, x * 20, x * (90 - k * 16.0f) }); }
			P(m_Body, Mesh::Ring, Mat::Satin, 0x2fa79b, { 0, 0.40f, 0.26f }, { 0.72f, 0.9f, 0.62f }, { 34, 0, 0 });
			{ Entity bell = Swing({ 0, 0.25f, 0.56f }, {}, { 12, 0, 20 }, 0.2f, 2.4f); P(bell, Mesh::Ball, Mat::Metal, 0xffc93c, { 0, -0.05f, 0 }, Vec3(0.15f)); P(bell, Mesh::Block, Mat::Matte, 0x5a3f12, { 0, -0.09f, 0.04f }, { 0.10f, 0.018f, 0.08f }); }
			{ Entity orbit = Turning({ 0, 0.42f, 0 }, { 0, 62, 0 }); for (int k = 0; k < 3; ++k) { Entity bunny = Swing({ 0.92f * Sin(k / 3.0f), 0, 0.92f * Sin(k / 3.0f + 0.25f) }, {}, { 20, 0, 30 }, k * 0.3f, 1, orbit, { 0, 0.22f, 0 }); P(bunny, Mesh::Fuzz, Mat::Cloth, 0xc7bdd4, Vec3(0.0f), Vec3(0.17f)); for (float x : { -0.03f, 0.03f }) P(bunny, Mesh::Ball, Mat::Satin, 0x1d1426, { x, 0.02f, 0.08f }, Vec3(0.03f)); } }
			VentAt({ 0, 0.3f, -0.3f }, Fx::Dust, 0.55f);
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
			for (int k = 0; k < 7; ++k) P(m_Body, Mesh::Ball, Mat::Satin, k % 3 ? 0x7fc05a : 0xf08a3a, { 0.60f * Sin(k * 0.23f + 0.05f), 0.50f + (k % 3) * 0.16f, 0.58f * Sin(k * 0.23f + 0.30f) }, Vec3(0.12f));
			{ Entity drip = Swing({ 0.30f, 0.86f, 0.52f }, {}, {}, 0, 0.6f, Entity::Null, { 0, -0.13f, 0.03f }); P(drip, Mesh::Bean, Mat::Satin, 0x8a4a22, { 0, 0, 0 }, { 0.13f, 0.30f, 0.12f }); }
			{ Entity fork = Swing({ 0.42f, 1.30f, -0.18f }, { -14, 0, -32 }, { 3, 0, 5 }, 0.3f, 2); P(fork, Mesh::Cyl, Mat::Metal, 0xd4dcea, { 0, 0.42f, 0 }, { 0.055f, 0.66f, 0.055f }); P(fork, Mesh::Bean, Mat::Metal, 0xd4dcea, { 0, 0.80f, 0 }, { 0.11f, 0.26f, 0.06f }); P(fork, Mesh::RBox, Mat::Metal, 0xd4dcea, { 0, 0.10f, 0 }, { 0.20f, 0.09f, 0.05f }); }
			P(m_Body, Mesh::Ball, Mat::Matte, 0xe8b98a, { -0.40f, 0.70f, 0.50f }, { 0.20f, 0.13f, 0.08f }, { 0, -34, 0 }); P(m_Body, Mesh::Ball, Mat::Matte, 0xe8b98a, { 0.40f, 0.70f, 0.50f }, { 0.20f, 0.13f, 0.08f }, { 0, 34, 0 });
			VentAt({ 0, 1.6f, 0 }, Fx::Steam, 0.35f);
			break;
		}
		case 2: {   // sock worm: nested joints make the wave travel up the body
			m_Height = 1.9f; m_Rate = 0.9f; m_Sway = 5;
			Entity j = Swing({ 0, 0.12f, -0.15f }, { -18, 0, 0 }, { 6, 0, 12 }, 0);
			for (int i = 0; i < 7; ++i) {
				P(j, Mesh::Ball, Mat::Cloth, i % 2 ? 0xfbefd5 : 0x2fa79b, { 0, 0.05f, 0 }, { 0.62f - i * 0.012f, 0.42f, 0.62f - i * 0.012f });
				if (i < 6) j = Swing({ 0, 0.235f, 0 }, { i < 3 ? -7.0f : 13.0f, 0, 0 }, { 5, 0, 10 }, -0.11f * (i + 1), 1, j);
			}
			P(j, Mesh::Bean, Mat::Cloth, 0x2fa79b, { 0, 0.14f, 0.26f }, { 0.66f, 0.96f, 0.56f }, { 84, 0, 0 });
			P(j, Mesh::Ball, Mat::Cloth, 0xe2533a, { 0, 0.16f, 0.62f }, { 0.50f, 0.42f, 0.32f });
			Entity jaw = Swing({ 0, 0.02f, 0.18f }, { 16, 0, 0 }, { 13, 0, 0 }, 0, 2, j); P(jaw, Mesh::Bean, Mat::Cloth, 0x248a80, { 0, -0.03f, 0.26f }, { 0.50f, 0.66f, 0.22f }, { 90, 0, 0 });
			Entity tongue = Swing({ 0, -0.07f, 0.44f }, { 0, 0, 0 }, { 12, 24, 0 }, 0, 3, j); P(tongue, Mesh::RBox, Mat::Satin, 0xff7d8f, { 0, 0, 0.2f }, { 0.13f, 0.04f, 0.42f });
			for (float x : { -0.16f, 0.16f }) P(j, Mesh::Ball, Mat::Satin, 0xf2b134, { x, 0.42f, 0.24f }, Vec3(0.30f));
			m_Eyes.Build(s, j, { 0, 0.44f, 0.36f }, 0.32f, 0.11f);
			P(m_Body, Mesh::Ball, Mat::Cloth, 0xe2533a, { 0, 0.14f, -0.42f }, { 0.60f, 0.28f, 0.74f });
			for (float y : { 0.26f, 0.36f, 0.46f }) P(m_Body, Mesh::Hoop, Mat::Cloth, y > 0.3f && y < 0.4f ? 0xf2b134 : 0xe2533a, { 0, y - 0.10f, -0.15f }, { 0.74f - y * 0.1f, 0.10f, 0.74f - y * 0.1f });
			P(j, Mesh::RBox, Mat::Cloth, 0xf2b134, { 0.22f, 0.36f, 0.02f }, { 0.20f, 0.05f, 0.22f }, { 0, 16, -34 });
			for (int k = -1; k < 2; ++k) P(j, Mesh::Bean, Mat::Cloth, 0x1d1426, { 0.24f + k * 0.045f, 0.375f - k * 0.034f, 0.02f }, { 0.018f, 0.10f, 0.018f }, { 90, 16, 0 });
			{ Entity thread = Swing({ -0.20f, 0.30f, -0.10f }, { -40, 0, 50 }, { 14, 0, 22 }, 0.1f, 2, j); P(thread, Mesh::Bean, Mat::Cloth, 0xe2533a, { 0, 0.15f, 0 }, { 0.03f, 0.36f, 0.03f }); P(thread, Mesh::Ball, Mat::Cloth, 0xe2533a, { 0, 0.34f, 0 }, Vec3(0.09f)); }
			for (float x : { -1.0f, 1.0f }) P(j, Mesh::RBox, Mat::Wood, 0xffd09a, { -0.34f + x * 0.028f, 0.20f, -0.02f }, { 0.045f, 0.34f, 0.09f }, { 0, 0, 24 + x * 6 });
			for (float x : { -0.10f, 0.10f }) P(j, Mesh::Cone, Mat::Satin, 0xfff6e2, { x, 0.02f, 0.66f }, { 0.09f, 0.15f, 0.09f }, { 180, 0, 0 });
			m_MuzzleE = tongue;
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
			P(m_Body, Mesh::RBox, Mat::Matte, 0xfbefd5, { 0, 0.20f, 0.50f }, { 0.52f, 0.26f, 0.10f });
			for (int i = 0; i < 5; ++i) { Entity w = Swing({ 0.28f * Sin(i / 5.0f), 0.02f, 0.28f * Sin(i / 5.0f + 0.25f) }, {}, { 16, 0, 16 }, i * 0.2f, 1.5f); P(w, Mesh::Cone, Mat::Glow, 0x8fe07a, { 0, -0.18f, 0 }, { 0.22f, 0.44f, 0.22f }, { 180, 0, 0 }); }
			for (float x : { -1.0f, 1.0f }) { Entity arm = Swing({ x * 0.56f, 0.72f, 0.1f }, { -70, 0, x * 22 }, { 18, 0, 10 }, x * 0.25f); P(arm, Mesh::Limb, Mat::Satin, 0x6ea83a, {}, { 0.16f, 0.46f, 0.16f }); P(arm, Mesh::Ball, Mat::Satin, 0x86c24a, { 0, -0.46f, 0 }, Vec3(0.22f)); }
			{ Entity l = Joint(s, m_Body, { 0, 0.6f, 0.2f }); auto& pl = l.AddComponent<PointLightComponent>(); pl.Color = Hex(0x9dff7a); pl.Intensity = 3; pl.Range = 3.4f; }
			{ Entity dill = Swing({ -0.24f, 0.28f, -0.22f }, { 0, 0, 14 }, { 6, 0, 12 }, 0.3f); for (int k = 0; k < 4; ++k) P(dill, Mesh::Leaf, Mat::Cloth, 0x3f7a2a, { 0, k * 0.16f, 0 }, { 0.22f, 0.30f, 0.5f }, { 0, k * 80.0f, k % 2 ? 34.0f : -34.0f }); }
			for (int k = 0; k < 3; ++k) { Entity ring = Swing({ 0.33f * Sin(k * 0.31f), 0.24f + k * 0.26f, 0.33f * Sin(k * 0.31f + 0.25f) }, { 60, k * 50.0f, 0 }, { 24, 18, 0 }, k * 0.3f, 0.7f, Entity::Null, { 0, 0.09f, 0 }); P(ring, Mesh::Ring, Mat::Satin, 0xf3e6f2, Vec3(0.0f), { 0.20f, 0.5f, 0.20f }); }
			for (int k = 0; k < 6; ++k) { Entity b = Swing({ 0.36f * Sin(k * 0.17f), 0.16f, 0.36f * Sin(k * 0.17f + 0.25f) }, {}, {}, k * 0.17f, 0.8f, Entity::Null, { 0, 0.85f, 0 }); P(b, Mesh::Ball, Mat::Glow, 0xb8f09a, Vec3(0.0f), Vec3(0.035f + 0.012f * (k % 3))); }
			P(m_Body, Mesh::RBox, Mat::Cloth, 0x3f7a2a, { 0, 0.26f, 0.545f }, { 0.46f, 0.07f, 0.03f }); for (int k = 0; k < 3; ++k) P(m_Body, Mesh::Bean, Mat::Satin, 0x6ea83a, { -0.13f + k * 0.13f, 0.17f, 0.555f }, { 0.07f, 0.13f, 0.04f }, { 0, 0, 24 });
			P(lid, Mesh::Hoop, Mat::Metal, 0xd8932a, { 0, 0.02f, 0 }, { 0.96f, 0.06f, 0.96f });
			VentAt({ 0, 1.42f, 0 }, Fx::Bubble, 0.5f); VentAt({ 0, -0.1f, 0 }, Fx::Magic, 0.4f);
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
			for (int k = 0; k < 9; ++k) P(m_Body, Mesh::Ball, Mat::Matte, 0xa87a3f, { 0.55f * Sin(k * 0.21f + 0.1f), 0.52f + (k * 5 % 9) * 0.085f, 0.46f * Sin(k * 0.21f + 0.35f) }, { 0.10f, 0.07f, 0.10f });
			for (float x : { -1.0f, 1.0f }) { P(m_Body, Mesh::Horn, Mat::Cloth, 0x6e4a24, { x * 0.05f, 0.90f, 0.53f }, { x * 0.34f, 0.30f, 0.30f }, { 0, x * 20, -x * 96 }); }
			P(m_Body, Mesh::Ball, Mat::Matte, 0xb98242, { 0, 0.96f, 0.54f }, { 0.20f, 0.17f, 0.16f });
			P(m_Body, Mesh::Hoop, Mat::Satin, 0x4a2a1a, { 0, 0.50f, 0 }, { 1.10f, 0.12f, 0.96f }); P(m_Body, Mesh::RBox, Mat::Metal, 0xffc93c, { 0, 0.50f, 0.485f }, { 0.24f, 0.18f, 0.06f });
			for (int k = 0; k < 5; ++k) P(cape, Mesh::Bean, Mat::Cloth, 0x1d1426, { -0.42f + k * 0.21f, -0.90f, -0.145f }, { 0.04f, 0.10f, 0.03f });
			P(cape, Mesh::Bean, Mat::Cloth, 0xfff3dd, { 0, 0.04f, 0 }, { 0.22f, 1.0f, 0.24f }, { 0, 0, 90 });
			P(m_Body, Mesh::Star, Mat::Metal, 0xffc93c, { 0.30f, 0.72f, 0.46f }, Vec3(0.20f), { 0, 24, 0 }); P(m_Body, Mesh::RBox, Mat::Cloth, 0xe2533a, { 0.30f, 0.86f, 0.44f }, { 0.09f, 0.14f, 0.03f }, { -8, 24, 0 });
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
			for (int k = 0; k < 5; ++k) P(m_Body, Mesh::RBox, Mat::Wood, k % 2 ? 0xb98452 : 0xdba876, { 0, 0.84f + 0.565f * Sin(0.02f + k * 0.075f - 0.12f), -0.05f + 0.565f * Sin(0.27f + k * 0.075f - 0.12f) }, { 0.72f, 0.15f, 0.04f }, { -(k * 27.0f - 36.0f), 0, 0 });
			P(m_Body, Mesh::Cyl, Mat::Metal, 0xf2c14e, { -0.02f, 1.16f, 0.48f }, { 0.11f, 0.26f, 0.11f }, { 58, 0, 0 }); P(m_Body, Mesh::RBox, Mat::Metal, 0xf2c14e, { -0.02f, 1.30f, 0.48f }, { 0.24f, 0.05f, 0.07f });
			{ Entity drop = Swing({ -0.02f, 1.08f, 0.62f }, {}, {}, 0, 0.7f, Entity::Null, { 0, -0.24f, 0.04f }); P(drop, Mesh::Ball, Mat::Satin, 0x8fd0ef, Vec3(0.0f), { 0.07f, 0.10f, 0.07f }); }
			for (int k = 0; k < 4; ++k) { Entity weed = Swing({ -0.34f + k * 0.24f, 1.38f, -0.10f - (k % 2) * 0.14f }, { -10, k * 70.0f, 0 }, { 12, 0, 16 }, k * 0.2f); P(weed, Mesh::Leaf, Mat::Cloth, k % 2 ? 0x3f8f5a : 0x5fae4e, Vec3(0.0f), { 0.36f, 0.44f, 0.6f }); }
			for (int k = 0; k < 4; ++k) P(m_Body, Mesh::Dome, Mat::Matte, 0xe8dcc6, { -0.50f + k * 0.34f, 1.22f - (k % 2) * 0.12f, -0.44f + (k % 2) * 0.06f }, { 0.16f, 0.16f, 0.16f }, { -40, 0, 0 });
			VentAt({ 0, 0.7f, 0.62f }, Fx::Bubble, 0.45f);
			break;
		}
		case 6: {   // knitting spider
			m_Height = 1.9f; m_Rate = 1.2f; m_Bob = 0.10f; m_Sway = 4;
			P(m_Body, Mesh::Ball, Mat::Cloth, 0x5b3a78, { 0, 1.02f, -0.42f }, { 1.20f, 1.10f, 1.25f });
			for (int i = 0; i < 3; ++i) P(m_Body, Mesh::Ring, Mat::Matte, i % 2 ? 0xf0a7bd : 0xf2b134, { 0, 1.02f, -0.72f + i * 0.30f }, { 1.10f + (i == 1) * 0.10f, 1.4f, 1.04f + (i == 1) * 0.10f }, { 90, 0, 0 });
			P(m_Body, Mesh::Ball, Mat::Matte, 0x7a4f9e, { 0, 0.96f, 0.36f }, { 0.84f, 0.78f, 0.74f });
			P(m_Body, Mesh::Dome, Mat::Cloth, 0xe2533a, { 0, 1.20f, 0.32f }, { 0.78f, 0.60f, 0.72f }); P(m_Body, Mesh::Fuzz, Mat::Cloth, 0xfff3dd, { 0, 1.56f, 0.32f }, Vec3(0.30f));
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
			for (float x : { -0.25f, 0.25f }) P(m_Body, Mesh::Ball, Mat::Matte, 0xc07ac0, { x, 0.86f, 0.66f }, { 0.16f, 0.11f, 0.08f }, { 0, x * 130, 0 });
			for (float x : { -1.0f, 1.0f }) { P(m_Body, Mesh::Cyl, Mat::Metal, 0xd4dcea, { 0, 1.60f, 0.32f }, { 0.035f, 0.78f, 0.035f }, { 0, 0, x * 48 }); P(m_Body, Mesh::Ball, Mat::Satin, 0xe2533a, { x * -0.29f, 1.86f, 0.32f }, Vec3(0.09f)); }
			for (int k = 0; k < 9; ++k) P(m_Body, Mesh::Ball, Mat::Satin, 0xfff6e2, { 0.36f * Sin(k * 0.055f - 0.22f), 0.66f - 0.10f * Sin(k * 0.055f + 0.03f), 0.38f + 0.33f * Sin(k * 0.055f + 0.03f) }, Vec3(0.075f));
			P(m_Body, Mesh::Bean, Mat::Cloth, 0xf2b134, { 0.42f, 0.30f, 0.87f }, { 0.022f, 0.52f, 0.022f }, { 0, 14, 66 });
			for (int k = 0; k < 4; ++k) P(m_Body, Mesh::Bean, Mat::Cloth, k % 2 ? 0xf2b134 : 0xe2533a, { 0, 0.32f + k * 0.08f, 0.955f }, { 0.05f, 0.36f, 0.05f }, { 0, 0, 90 });
			{ Entity ball = Turning({ 0.62f, 0.18f, 0.78f }, { 140, 60, 0 }); for (int k = 0; k < 3; ++k) P(ball, Mesh::Ring, Mat::Cloth, 0xd8932a, Vec3(0.0f), { 0.33f, 0.8f, 0.33f }, { k * 60.0f, 0, k * 50.0f }); }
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
			P(m_Body, Mesh::RBox, Mat::Metal, 0xbfd6ea, { 0, 0.40f, 0.60f }, { 0.52f, 0.05f, 0.10f }); for (int k = 0; k < 4; ++k) P(m_Body, Mesh::Ball, Mat::Metal, 0x3f5a78, { -0.36f + k * 0.24f, 0.50f, 0.60f }, Vec3(0.055f));
			P(m_Body, Mesh::Cyl, Mat::Metal, 0xf2c14e, { 0.56f, 1.24f, -0.34f }, { 0.12f, 0.50f, 0.12f }); P(m_Body, Mesh::Cyl, Mat::Metal, 0xf2c14e, { 0.44f, 1.48f, -0.22f }, { 0.11f, 0.38f, 0.11f }, { 90, -46, 0 }); { Entity knob = Turning({ 0.56f, 1.56f, -0.34f }, { 0, 90, 0 }); for (float r : { 0.0f, 90.0f }) P(knob, Mesh::RBox, Mat::Metal, 0xe2533a, Vec3(0.0f), { 0.28f, 0.06f, 0.07f }, { 0, r, 0 }); }
			{ Entity sock = Swing({ -0.62f, 1.16f, 0.36f }, { 0, -50, 0 }, { 10, 0, 12 }, 0.2f, 0.8f); P(sock, Mesh::Bean, Mat::Cloth, 0x2fa79b, { 0, -0.18f, 0.04f }, { 0.15f, 0.40f, 0.10f }); P(sock, Mesh::Bean, Mat::Cloth, 0x2fa79b, { 0.06f, -0.36f, 0.04f }, { 0.14f, 0.26f, 0.10f }, { 0, 0, 74 }); P(sock, Mesh::RBox, Mat::Wood, 0xffd09a, { 0, 0.02f, 0.05f }, { 0.06f, 0.17f, 0.09f }); }
			{ Entity duck = Swing({ -0.02f, 0.34f, 0.24f }, {}, { 6, 0, 12 }, 0.1f, 2, drum, { 0, 0.06f, 0 }); P(duck, Mesh::Ball, Mat::Satin, 0xffd23c, Vec3(0.0f), { 0.28f, 0.20f, 0.34f }); P(duck, Mesh::Ball, Mat::Satin, 0xffd23c, { 0, 0.17f, 0.08f }, Vec3(0.19f)); P(duck, Mesh::Cone, Mat::Satin, 0xf07a3f, { 0, 0.16f, 0.20f }, { 0.09f, 0.10f, 0.06f }, { 90, 0, 0 }); for (float x : { -0.05f, 0.05f }) P(duck, Mesh::Ball, Mat::Satin, 0x1d1426, { x, 0.21f, 0.155f }, Vec3(0.03f)); }
			VentAt({ 0, 1.4f, 0 }, Fx::Bubble, 0.16f);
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
			for (float x : { -0.7f, -0.35f, 0.0f, 0.35f, 0.7f }) for (float y : { 0.48f, 1.64f }) P(m_Body, Mesh::Ball, Mat::Metal, 0xffe08a, { 0.68f * std::sin(x * 1.3f), y, 0.66f * std::cos(x * 1.3f) }, Vec3(0.085f));
			for (int k = 0; k < 5; ++k) { Entity flame = Swing({ -0.24f + k * 0.12f, 0.72f, 0.69f }, {}, { 0, 0, 14 }, k * 0.23f, 5, Entity::Null, { 0, 0.09f, 0 }); P(flame, Mesh::Bean, Mat::Glow, k % 2 ? 0xffc24a : 0xffe58a, { 0, 0.06f, 0 }, { 0.12f, 0.28f + 0.10f * (k % 3), 0.05f }); }
			P(m_Body, Mesh::Cyl, Mat::Metal, 0xf2c14e, { -0.30f, 1.40f, 0.63f }, { 0.34f, 0.08f, 0.34f }, { 82, -24, 0 }); P(m_Body, Mesh::Cyl, Mat::Matte, 0xfff6e2, { -0.315f, 1.41f, 0.665f }, { 0.28f, 0.05f, 0.28f }, { 82, -24, 0 });
			{ Entity needle = Swing({ -0.33f, 1.40f, 0.705f }, { -8, -24, -40 }, { 0, 0, 34 }, 0, 2.6f); P(needle, Mesh::RBox, Mat::Matte, 0xe2533a, { 0, 0.05f, 0 }, { 0.025f, 0.13f, 0.015f }); }
			for (int k = 0; k < 2; ++k) { Entity cog = Turning({ 0.80f, 0.86f + k * 0.40f, 0.10f - k * 0.12f }, { k ? -90.0f : 90.0f, 0, 0 }); P(cog, Mesh::Gear, Mat::Metal, k ? 0xd4dcea : 0xf2c14e, Vec3(0.0f), Vec3(0.44f, 0.44f, 0.5f), { 0, 90, 0 }); P(cog, Mesh::Ball, Mat::Metal, 0x3a3344, { 0.06f, 0, 0 }, Vec3(0.13f)); }
			for (float x : { -1.0f, 1.0f }) P(m_Body, Mesh::Cyl, Mat::Metal, 0xc98a56, { x * 0.52f, 1.66f, -0.34f }, { 0.13f, 0.90f, 0.13f }, { -12, 0, x * 10 });
			P(m_Body, Mesh::Hoop, Mat::Metal, 0xd9a441, { 0.36f, 2.32f, -0.30f }, { 0.28f, 0.09f, 0.28f });
			for (int k = 0; k < 4; ++k) P(neck, Mesh::Cone, Mat::Metal, 0xd9a441, { 0, 0.06f + k * 0.16f, -0.26f }, { 0.13f, 0.24f, 0.10f }, { -58, 0, 0 });
			m_MuzzleE = Joint(s, head, { 0, 0.0f, 0.86f });
			VentAt({ 0.36f, 2.42f, -0.30f }, Fx::Steam, 0.12f); for (float x : { -0.15f, 0.15f }) VentAt({ x, 0.22f, 0.84f }, Fx::Steam, 0.8f, head);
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
		const bool floats = m_Base > 0;
		float x = 0, y = m_Base + (floats ? m_Bob * Sin(m_Clock * m_Rate) : m_Bob * std::abs(Sin(m_Clock * m_Rate * 0.5f))), z = 0, lean = 0, tilt = m_Sway * Sin(m_Clock * m_Rate * 0.5f), twist = 0;
		float squash = 1 + m_Breath * Sin(m_Clock * m_Rate), busy = 1, mouth = 0.75f + 0.25f * Sin(m_Clock * m_Rate), size = m_Size * BackOut(m_Shown), anger = 0, raise = 0, wide = 1;
		if (m_Act == Act::Idle && m_Travel < 0 && (m_NextTick -= dt) < 0) Play(Act::Fidget);
		if (m_Travel >= 0) {
			const float before = m_Travel; m_Travel += dt / m_TravelTime;
			const float k = std::min(1.0f, m_Travel), h = k * m_Hops, f = h - std::floor(h);
			Landed = std::floor(before * m_Hops) != std::floor(m_Travel * m_Hops);
			Position = glm::mix(m_From, m_To, Smooth(0, 1, k));
			y += 4 * f * (1 - f) * 0.62f; squash *= 0.86f + 0.30f * Smooth(0, 0.35f, std::min(f, 1 - f) * 1.4f); busy = 2.4f; lean = 9; tilt += 7 * Sin(h * 0.5f); raise = 0.5f;
			if (Landed) m_Jelly.V -= 3.4f;
			if (m_Travel >= 1) { m_Travel = -1; Position = m_To; }
		}
		const float t = m_Time;
		switch (m_Act) {
		case Act::Attack: {
			const float wind = Smooth(0, 0.32f, t) * (1 - Smooth(0.36f, 0.45f, t)), hit = Smooth(0.36f, 0.45f, t) * (1 - Smooth(0.75f, 1.1f, t)), air = Smooth(0.16f, 0.36f, t) * (1 - Smooth(0.38f, 0.46f, t));
			anger = 24; mouth = 0.8f + 1.1f * hit; busy = 2; squash *= 1 - 0.14f * wind + 0.10f * hit;
			switch (m_Style) {
			case Style::Slam:    z = 1.15f * std::max(air * 0.7f, hit); y += 1.25f * air; squash *= 1 + 0.18f * air - 0.36f * hit * (1 - Smooth(0.5f, 0.7f, t)); lean = 14 * hit; break;
			case Style::Whip:    lean = -34 * wind + 46 * hit; twist = -60 * wind + 34 * hit; z = -0.3f * wind + 0.75f * hit; squash *= 1 + 0.22f * hit; break;
			case Style::Swoop:   z = -0.7f * wind + 1.5f * hit; y += 0.75f * wind - 0.25f * hit; twist = 360 * Smooth(0.30f, 0.62f, t); lean = -16 * wind + 34 * hit; busy = 4; break;
			case Style::Swing:   lean = -14 * wind + 24 * hit; twist = -56 * wind + 46 * hit; z = -0.2f * wind + 1.05f * hit; break;
			case Style::Scuttle: x = 0.55f * wind - 0.35f * hit; z = 1.15f * hit; tilt += -14 * wind + 12 * hit; twist = 24 * wind; busy = 5; break;
			case Style::Drop:    y += 2.3f * air; z = 1.2f * std::max(air, hit); lean = 26 * air; squash *= 1 - 0.20f * hit * (1 - Smooth(0.5f, 0.7f, t)); busy = 3; break;
			case Style::Spin:    twist = 1080 * Smooth(0.05f, 0.95f, t); z = -0.2f * wind + 1.2f * hit; tilt += 10 * Sin(t * 5); busy = 4; break;
			case Style::Fire:    lean = -20 * wind + 20 * hit; z = -0.25f * wind + 0.35f * hit; y += 0.16f * wind; mouth = 0.6f + 1.6f * hit; tilt += 2 * Sin(t * 14) * hit; break;
			default:             lean = -24 * wind + 30 * hit; z = -0.42f * wind + 1.35f * hit; y += 0.55f * air; break;
			}
			if (t > 1.15f) m_Act = Act::Idle;
			break;
		}
		case Act::Hurt: {
			const float k = std::exp(-4 * t); z = -0.6f * k; lean = -28 * k; tilt += 20 * Sin(t * 4) * k; twist = 26 * Sin(t * 2.6f) * k; mouth = 1 + k; busy = 3; anger = -30 * k; raise = k; wide = 1 + 0.35f * k;
			if (t > 0.9f) m_Act = Act::Idle;
			break;
		}
		case Act::Die: {
			// Up, a beat of realisation, then a spin into nothing.
			const float up = Smooth(0, 0.30f, t), k = Smooth(0.26f, 0.80f, t); twist = 900 * k * k; y += 1.15f * up; z = -0.7f * up; lean = -22 * up; size *= std::max(0.01f, (1 + 0.14f * up) * (1 - Smooth(0.42f, 0.82f, t))); busy = 4; mouth = 1.8f; anger = -34; raise = 1.2f; wide = 1.4f;
			break;
		}
		case Act::Taunt: {
			const float b = std::abs(Sin(t * 1.3f)); y += 0.34f * b; squash *= 0.92f + 0.14f * b; tilt += 13 * Sin(t * 1.3f); twist = 14 * Sin(t * 0.65f); mouth = 1.6f; busy = 2.2f; anger = 10; raise = 0.6f * b;
			if (t > 1.9f) m_Act = Act::Idle;
			break;
		}
		case Act::Roar: {
			const float in = Smooth(0, 0.22f, t) * (1 - Smooth(0.22f, 0.34f, t)), k = Smooth(0.22f, 0.36f, t) * (1 - Smooth(0.95f, 1.3f, t)); lean = -20 * in + 13 * k; squash *= 1 - 0.14f * in + 0.16f * k; z = -0.15f * in + 0.25f * k; tilt += 3 * Sin(t * 13) * k; mouth = 0.6f + 1.8f * k; busy = 1 + 2 * k; anger = 26 * k; wide = 1 + 0.2f * k;
			if (t > 1.35f) m_Act = Act::Idle;
			break;
		}
		case Act::Fidget: {
			const float k = Smooth(0, 0.2f, t) * (1 - Smooth(0.9f, 1.3f, t));
			switch (m_Tick) {
			case Tick::Shake: twist = 22 * Sin(t * 6.5f) * k; tilt += 6 * Sin(t * 6.5f + 0.2f) * k; busy = 1 + 4 * k; if (OnEmit && t < 0.9f && Chance(dt * 9)) OnEmit(m_Kind == 7 ? Fx::Bubble : Fx::Dust, Center(), 2); break;
			case Tick::Hop: { const float b = std::abs(Sin(t * 1.54f)) * (t < 1.3f ? 1.0f : 0.0f); y += 0.26f * b; squash *= 0.93f + 0.13f * b; raise = k; mouth = 1 + 0.5f * k; break; }
			case Tick::Peer: lean = 12 * k; twist = 30 * Sin(t * 0.77f) * k; raise = 0.9f * k; wide = 1 + 0.15f * k; anger = -8 * k; break;
			case Tick::Puff: lean = -9 * k; squash *= 1 + 0.08f * Sin(t * 3) * k; mouth = 0.7f + k; if (OnEmit && t < 0.9f && Chance(dt * 16)) OnEmit(Fx::Steam, Muzzle(), 2); break;
			}
			if (t > 1.3f) m_Act = Act::Idle;
			break;
		}
		default: break;
		}
		Yaw += WrapAngle(m_FaceYaw - Yaw) * (1 - std::exp(-7 * dt));
		m_LookYaw = Damp(m_LookYaw, std::clamp(WrapAngle(YawTo(Position, m_Look) - Yaw), -50.0f, 50.0f), 5, dt);
		// Bodies wobble after every landing and every hit.
		const float jelly = std::clamp(m_Jelly.Step(1, 240, m_Kind == 1 || m_Kind == 3 ? 7.0f : 11.0f, dt), 0.6f, 1.4f); squash = std::max(0.4f, squash * jelly);
		auto& root = T(m_Root); root.Position = Position; root.Rotation = { 0, Yaw, 0 }; root.Scale = Vec3(std::max(0.01f, size));
		auto& body = T(m_Body); body.Position = { x, y, z }; body.Rotation = { lean, twist + m_LookYaw * 0.25f, tilt };
		const float thick = 1 / std::sqrt(squash); body.Scale = { thick, squash, thick };
		m_LimbClock += dt * m_Rate * busy;
		for (Limb& l : m_Limbs) {
			const float w = Sin(m_LimbClock * l.Rate + l.Phase);
			l.Rot += l.Turn * (dt * busy);
			auto& lt = T(l.E); lt.Rotation = l.Rot + l.Amp * w; lt.Position = l.Pos + l.Lift * std::max(0.0f, w);
		}
		if (m_MouthE != Entity::Null) T(m_MouthE).Scale = { 0.9f + 0.1f * mouth, std::max(0.2f, mouth), 1 };
		if (m_Eyes.Root != Entity::Null) m_Eyes.Update(dt, m_LookYaw / 35.0f, 0, false, anger, raise, wide);
		const float yaw = glm::radians(Yaw);
		m_Shadow.Place(Position + Vec3(std::sin(yaw) * z + std::cos(yaw) * x, 0, std::cos(yaw) * z - std::sin(yaw) * x), m_Width * size, m_Width * 0.86f * size, y - m_Base * 0.5f);
		m_Flash.Update(dt);
		if (OnEmit) for (Vent& v : m_Vents) if ((v.Next -= dt) < 0) { v.Next = v.Every * Rand(0.7f, 1.3f); OnEmit(v.Kind, T(v.At).GetWorldPosition(), 1); }
	}
}
