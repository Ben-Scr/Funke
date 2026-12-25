#include <Funke/Scripting.hpp>
#include <Audio/AudioManager.hpp>
#include "Core/Application.hpp"
#include "Hero.hpp"
#include "Hud.hpp"
#include "Monster.hpp"

#include <unordered_set>

using namespace Funke;
using namespace Keller;

namespace {
	constexpr int k_GoalFame = 8, k_HandMax = 6;
	const char* const k_Names[3] = { "Pola", "Ede", "Mox" };
	constexpr uint64_t k_Faces[3] = { Tex::Pola, Tex::Ede, Tex::Mox };
	constexpr uint32_t k_Tomato = 0xe2533a, k_Teal = 0x2fa79b, k_Mustard = 0xf2b134, k_Slate = 0x4b6c9e, k_Good = 0x9be36b, k_Bad = 0xff7a5c;
	const Vec3 k_HeroSpot{ -1.55f, 0, 0.5f }, k_FoeSpot{ 1.5f, 0, -0.5f }, k_HelpSpot{ -2.6f, 0, -0.45f };

	template <size_t N> const char* Pick(const char* const (&lines)[N]) { return lines[RandInt(0, static_cast<int>(N) - 1)]; }
	std::string Signed(int v) { return (v >= 0 ? "+" : "-") + std::to_string(std::abs(v)); }
}

// Sub-steps are coroutines of their own; the caller waits until the ticket it handed over is returned.
#define CALL(Routine, ...) do { const int ticket = ++m_Ticket; RunCoroutine(Routine(ticket __VA_OPT__(,) __VA_ARGS__)); co_await WaitUntil{ [this, ticket] { return m_Done.erase(ticket) > 0; } }; } while (false)
#define DONE_AT_EXIT(ticket) Returner returner{ m_Done, ticket }

class GameDirector : public NativeScript {
	struct Returner { std::unordered_set<int>& Done; int Ticket; ~Returner() { Done.insert(Ticket); } };
	struct Player { int Kind = 0, Fame = 0; std::array<int, 3> Gear{ 0, 0, 0 }; std::vector<int> Hand; bool Human = false; Vec3 Home{ 0.0f }; };
	struct DoorState { Entity Hinge = Entity::Null, Leaf = Entity::Null, Knob = Entity::Null; Vec3 Base{ 0.0f }, Inward{ 0.0f }; float Yaw = 0, Angle = 0, Speed = 0, Target = 0, Shake = 0; int Danger = 1; };
	struct Die { Entity Root = Entity::Null; Vec3 From{ 0.0f }, To{ 0.0f }, Face{ 0.0f }, Spin{ 0.0f }; float Age = 99; int Bounced = 0; };
	struct StarFly { Entity Root = Entity::Null; Vec3 From{ 0.0f }; int Player = 0; float Age = 0; };
	struct Fight { int Hero = 0, Helper = -1, Foe = 0, HeroMod = 0, FoeMod = 0, HeroDie = 0, FoeDie = 0; bool Active = false, Rolled = false, Fled = false; };
	enum class Fx { Dust, Spark, Smoke, Confetti, Magic, Count };

public:
	void Start() override;
	void Update() override;

private:
	// Set-up
	void BuildDoors();
	void BuildFx();
	void BuildExtras();
	void ResetMatch();
	// Rules
	int Strength(const Player& p) const { return 3 + p.Fame / 2 + p.Gear[0] + p.Gear[1] + p.Gear[2]; }
	int HeroTotal() const { return Strength(m_Players[m_Fight.Hero]) + (m_Fight.Helper >= 0 ? (Strength(m_Players[m_Fight.Helper]) + 1) / 2 : 0) + m_Fight.HeroMod + m_Fight.HeroDie; }
	int FoeTotal() const { return std::max(1, k_Monsters[m_Fight.Foe].Strength + m_Fight.FoeMod) + m_Fight.FoeDie; }
	int DrawCard(int player, int danger);
	void Refresh();
	void RefreshFight();
	void UseCard(int player, int index);
	// Flow
	Coroutine Main();
	Coroutine Match(int ticket);
	Coroutine Turn(int ticket, int player);
	Coroutine Meet(int ticket, int door);
	Coroutine PlayCard(int ticket, int player, int index);
	Coroutine Prepare(int ticket);
	Coroutine Meddle(int ticket);
	Coroutine Roll(int ticket, bool both);
	Coroutine LastChance(int ticket);
	Coroutine Win(int ticket);
	Coroutine Lose(int ticket);
	Coroutine Loot(int ticket, int player, int danger);
	Coroutine GiveStars(int ticket, int player, int amount, Vec3 from);
	Coroutine Chest(int ticket, int player, int door);
	Coroutine Trap(int ticket, int player, int door);
	Coroutine Victory(int ticket);
	// Presentation
	void Camera(const Vec3& pos, const Vec3& look, float halfWidth, float rate = 2.6f) { m_CamPos = pos; m_CamLook = look; m_CamHalf = halfWidth; m_CamRate = rate; }
	void Overview() { Camera({ 0, 3.9f, 8.8f }, { 0, 1.35f, -1.5f }, 5.0f, 2.2f); }
	void Shake(float amount) { m_Shake = std::max(m_Shake, amount); }
	void Burst(Fx fx, const Vec3& at, int count);
	void Sound(uint64_t id, float volume = 0.8f) { if (!m_Muted) AudioManager::PlayOneShot(AudioManager::LoadAudioByUUID(id), volume); }
	void Say(int player, const std::string& text, float seconds = 2.0f) { m_Hud.Say(m_Heroes[player].HeadPoint() + Vec3(0, 0.35f, 0), text, seconds); }
	void Throw(int die, const Vec3& from, const Vec3& to, int value);
	void EveryoneLook(const Vec3& at) { m_LookAt = at; m_LookFixed = true; }
	bool Took(int id) { if (m_Click != id) return false; m_Click = 0; return true; }

	void AdaptQuality(float dt);
	void UpdateCamera(float dt);
	void UpdateDoors(float dt);
	void UpdateDice(float dt);
	void UpdateStars(float dt);
	void UpdateExtras(float dt);

	Hud m_Hud;
	std::array<Player, 3> m_Players;
	std::array<Hero, 3> m_Heroes;
	Monster m_Monster;
	std::array<DoorState, 3> m_Doors;
	std::array<Die, 2> m_Dice;
	std::vector<StarFly> m_Stars;
	std::array<Entity, static_cast<size_t>(Fx::Count)> m_Fx{ Entity::Null, Entity::Null, Entity::Null, Entity::Null, Entity::Null };
	Fight m_Fight;
	std::unordered_set<int> m_Done;
	int m_Ticket = 0, m_Click = 0, m_Human = 0, m_Current = 0, m_Winner = -1, m_Picked = -1, m_Round = 0;
	bool m_Muted = false, m_Fast = false, m_LookFixed = false, m_MusicOn = false;
	Entity m_Camera = Entity::Null, m_ChestRoot = Entity::Null, m_ChestLid = Entity::Null, m_Bucket = Entity::Null, m_Mouse = Entity::Null, m_MouseTail = Entity::Null, m_Spider = Entity::Null, m_SpiderThread = Entity::Null, m_Turntable = Entity::Null;
	Vec3 m_CamPos{ 0, 3.9f, 8.8f }, m_CamLook{ 0, 1.35f, -1.5f }, m_Pos{ 0, 5.5f, 11 }, m_Look{ 0, 1.6f, -1.5f }, m_LookAt{ 0.0f };
	float m_CamHalf = 5, m_Half = 5, m_CamRate = 2, m_Shake = 0, m_Clock = 0, m_Timer = 0, m_ChestOpen = 0, m_ChestAim = 0, m_ChestShow = 0, m_ChestWant = 0, m_BucketAge = -1, m_MouseX = -9, m_MouseDir = 1, m_MouseWait = 4, m_LastStep = 0, m_FrameTime = 0, m_Settle = 5;
	int m_QualityDrop = 0;
};
REGISTER_SCRIPT(GameDirector)

// ---------------------------------------------------------------------------------------------- set-up

void GameDirector::Start() {
	Scene& s = *GetScene();
	m_Camera = s.GetEntity(Camera3DComponent::FindMain(s));
	const Vec3 homes[3] = { { -3.6f, 0, 1.5f }, { 3.4f, 0, 1.8f }, { 4.5f, 0, 0.3f } };
	for (int i = 0; i < 3; ++i) { m_Players[i].Kind = i; m_Players[i].Home = homes[i]; m_Heroes[i].Position = homes[i]; m_Heroes[i].Build(s, i); }
	BuildDoors(); BuildFx(); BuildExtras();
	m_Hud.Build(s, m_Camera);
	RunCoroutine(Main());
}

void GameDirector::BuildDoors() {
	Scene& s = *GetScene();
	const float c = std::cos(glm::radians(25.0f)), n = std::sin(glm::radians(25.0f));
	const Vec3 at[3] = { { -2.2f - 2.2f * c, 0, -4.6f + 2.2f * n }, { 0, 0, -4.6f }, { 2.2f + 2.2f * c, 0, -4.6f + 2.2f * n } };
	for (int i = 0; i < 3; ++i) {
		auto& d = m_Doors[i];
		d.Base = at[i]; d.Yaw = i == 0 ? 25.0f : i == 1 ? 0.0f : -25.0f;
		d.Inward = { std::sin(glm::radians(d.Yaw)), 0, std::cos(glm::radians(d.Yaw)) };
		Entity frame = Joint(s, Entity::Null, d.Base, { 0, d.Yaw, 0 });
		d.Hinge = Joint(s, frame, { -1.0f, 0, 0 });
		d.Leaf = Part(s, d.Hinge, Mesh::DoorLeaf, Mat::Wood, 0xc98f62, Vec3(0.0f), Vec3(1.0f));
		for (float y : { 0.62f, 1.95f }) { Part(s, d.Hinge, Mesh::Block, Mat::Metal, 0x4a4658, { 0.72f, y, 0.085f }, { 1.36f, 0.15f, 0.05f }); for (int k = 0; k < 4; ++k) Part(s, d.Hinge, Mesh::Ball, Mat::Metal, 0x8a86a0, { 0.2f + k * 0.36f, y, 0.115f }, Vec3(0.08f)); }
		d.Knob = Part(s, d.Hinge, Mesh::Ring, Mat::Metal, 0xf2c14e, { 1.72f, 1.32f, 0.13f }, { 0.28f, 0.9f, 0.28f }, { 90, 0, 0 });
	}
}

void GameDirector::BuildFx() {
	Scene& s = *GetScene();
	const auto make = [&](Fx fx) -> ParticleSystem3DComponent& {
		Entity e = Joint(s, Entity::Null, Vec3(0.0f)); m_Fx[static_cast<size_t>(fx)] = e;
		auto& p = e.AddComponent<ParticleSystem3DComponent>();
		p.EmitOverTime = 0; p.Shape = ParticleShape3D::Sphere; p.Texture = Tex::Glow; p.MaxParticles = 400; p.RandomRotation = true; p.Play();
		p.ColorOverLifetimeEnabled = true;
		p.ColorOverLifetime.ColorKeys = Gradient::DefaultColorKeys();
		p.ColorOverLifetime.AlphaKeys = { { 0.0f, 1.0f }, { 0.55f, 0.8f }, { 1.0f, 0.0f } };
		return p;
	};
	{ auto& p = make(Fx::Dust); p.LifeTime = 1.0f; p.LifeTimeVariation = 0.4f; p.Speed = 1.7f; p.SpeedVariation = 1.0f; p.Size = 0.55f; p.SizeVariation = 0.3f; p.Radius = 0.35f; p.Drag = 2.4f; p.Color = Hex(0xcdbba4, 0.55f); }
	{ auto& p = make(Fx::Spark); p.LifeTime = 0.45f; p.LifeTimeVariation = 0.2f; p.Speed = 6.5f; p.SpeedVariation = 3; p.Size = 0.17f; p.SizeVariation = 0.08f; p.Radius = 0.1f; p.UseGravity = true; p.Color = Hex(0xffd36b); p.BlendMode = ParticleBlendMode3D::Additive; }
	{ auto& p = make(Fx::Smoke); p.LifeTime = 1.3f; p.LifeTimeVariation = 0.5f; p.Speed = 2.1f; p.SpeedVariation = 1.3f; p.Size = 0.95f; p.SizeVariation = 0.4f; p.Radius = 0.5f; p.Drag = 2.2f; p.Color = Hex(0xc9b7e8, 0.6f); }
	{ auto& p = make(Fx::Confetti); p.LifeTime = 2.6f; p.LifeTimeVariation = 0.8f; p.Speed = 6.0f; p.SpeedVariation = 2.5f; p.Size = 0.12f; p.SizeVariation = 0.05f; p.Radius = 0.3f; p.UseGravity = true; p.Gravity = { 0, -4.2f, 0 }; p.Drag = 0.9f; p.Texture = 0; p.UseRandomColors = true; p.AngularVelocity = 5; }
	{ auto& p = make(Fx::Magic); p.LifeTime = 0.9f; p.LifeTimeVariation = 0.4f; p.Speed = 2.6f; p.SpeedVariation = 1.4f; p.Size = 0.24f; p.SizeVariation = 0.12f; p.Radius = 0.3f; p.Drag = 1.5f; p.Color = Hex(0xffd36b); p.BlendMode = ParticleBlendMode3D::Additive; }
}

void GameDirector::BuildExtras() {
	Scene& s = *GetScene();
	for (int i = 0; i < 2; ++i) { m_Dice[i].Root = Joint(s, Entity::Null, { 0, -5, 0 }); Part(s, m_Dice[i].Root, Mesh::RBox, Mat::Satin, i ? 0xb5303c : 0xfbefd5, Vec3(0.0f), Vec3(1.0f)); Part(s, m_Dice[i].Root, Mesh::Pips, Mat::Matte, i ? 0xfff6e2 : 0x1d1426, Vec3(0.0f), Vec3(1.0f), {}, false); m_Dice[i].Root.SetEnabled(false); }
	m_ChestRoot = Joint(s, Entity::Null, { 0, 0, 0 });
	Part(s, m_ChestRoot, Mesh::Block, Mat::Wood, 0xb97a4a, { 0, 0.32f, 0 }, { 1.2f, 0.64f, 0.8f });
	for (float x : { -0.46f, 0.46f }) Part(s, m_ChestRoot, Mesh::Block, Mat::Metal, 0xf2c14e, { x, 0.32f, 0 }, { 0.14f, 0.68f, 0.84f });
	Part(s, m_ChestRoot, Mesh::Ball, Mat::Glow, 0xffdf7a, { 0, 0.60f, 0 }, { 1.0f, 0.16f, 0.62f }, {}, false);
	m_ChestLid = Joint(s, m_ChestRoot, { 0, 0.66f, -0.38f });
	Part(s, m_ChestLid, Mesh::Barrel, Mat::Wood, 0xc98a56, { 0, 0.02f, 0.38f }, { 0.62f, 1.18f, 0.80f }, { 0, 0, 90 });
	for (float x : { -0.46f, 0.46f }) Part(s, m_ChestLid, Mesh::Hoop, Mat::Metal, 0xf2c14e, { x, 0.02f, 0.38f }, { 0.70f, 0.14f, 0.86f }, { 0, 0, 90 });
	Part(s, m_ChestLid, Mesh::RBox, Mat::Metal, 0xffd873, { 0, -0.04f, 0.80f }, { 0.22f, 0.26f, 0.10f });
	m_ChestRoot.SetEnabled(false);
	m_Bucket = Joint(s, Entity::Null, { 0, 6, 0 }); Part(s, m_Bucket, Mesh::Bucket, Mat::Metal, 0x8f9db8, Vec3(0.0f), { 0.86f, 0.75f, 0.86f }); m_Bucket.SetEnabled(false);

	m_Mouse = Joint(s, Entity::Null, { -9, 0, 3.2f }, {}, Vec3(0.8f));
	Part(s, m_Mouse, Mesh::Bean, Mat::Matte, 0xa9a2b8, { 0, 0.12f, 0 }, { 0.22f, 0.40f, 0.20f }, { 90, 0, 0 });
	for (float x : { -0.07f, 0.07f }) { Part(s, m_Mouse, Mesh::Ball, Mat::Matte, 0xf0a7bd, { x, 0.25f, 0.12f }, { 0.12f, 0.13f, 0.04f }); Part(s, m_Mouse, Mesh::Ball, Mat::Satin, 0x1d1426, { x * 0.7f, 0.17f, 0.20f }, Vec3(0.035f)); }
	m_MouseTail = Joint(s, m_Mouse, { 0, 0.1f, -0.18f }); Part(s, m_MouseTail, Mesh::Bean, Mat::Matte, 0xf0a7bd, { 0, 0, -0.18f }, { 0.035f, 0.42f, 0.035f }, { 90, 0, 0 });
	m_Spider = Joint(s, Entity::Null, { -2.2f, 4, -2.6f });
	Part(s, m_Spider, Mesh::Ball, Mat::Matte, 0x3a2a4a, Vec3(0.0f), Vec3(0.26f)); for (float x : { -0.05f, 0.05f }) Part(s, m_Spider, Mesh::Ball, Mat::Satin, 0xffffff, { x, 0.0f, 0.11f }, Vec3(0.08f), {}, false);
	for (int i = 0; i < 6; ++i) { const float x = i % 2 ? 1.0f : -1.0f; Part(s, m_Spider, Mesh::Bean, Mat::Matte, 0x3a2a4a, { x * 0.16f, 0.04f, (i / 2 - 1) * 0.08f }, { 0.03f, 0.24f, 0.03f }, { 0, 0, x * (50.0f + i * 5) }); }
	m_SpiderThread = Part(s, m_Spider, Mesh::Cyl, Mat::Matte, 0xcfc6dc, { 0, 2.1f, 0 }, { 0.012f, 4.0f, 0.012f }, {}, false);
}

void GameDirector::ResetMatch() {
	const Vec3 homes[3] = { { -3.6f, 0, 1.5f }, { 3.4f, 0, 1.8f }, { 4.5f, 0, 0.3f } };
	int seat = 1;
	for (int i = 0; i < 3; ++i) {
		auto& p = m_Players[i]; p.Fame = 0; p.Gear = { 0, 0, 0 }; p.Hand.clear(); p.Human = i == m_Human;
		p.Home = homes[p.Human ? 0 : seat++];
		for (int slot = 0; slot < 3; ++slot) m_Heroes[i].Equip(slot, 0);
		const int slot = RandInt(0, 2); p.Gear[slot] = 1; m_Heroes[i].Equip(slot, 1);
		for (int c = 0; c < 3; ++c) p.Hand.push_back(c == 0 ? (Chance(0.5f) ? Senf : Brause) : RandInt(0, k_TrickCount - 1));
		m_Hud.SetPlayer(i, p.Human ? std::string(k_Names[i]) + " (du)" : k_Names[i], k_Faces[i], 0);
		m_Heroes[i].Play(Move::Idle); m_Heroes[i].WalkTo(p.Home, 4.2f, YawTo(p.Home, { 0, 0, -0.5f }));
	}
	m_Winner = -1; m_Round = 0; m_Fight = {};
	Refresh();
}

// ---------------------------------------------------------------------------------------------- rules

void GameDirector::Refresh() {
	for (int i = 0; i < 3; ++i) m_Hud.SetStats(i, m_Players[i].Fame, Strength(m_Players[i]), static_cast<int>(m_Players[i].Hand.size()));
	m_Hud.SetHand(m_Players[m_Human].Hand);
}

void GameDirector::RefreshFight() {
	const auto& p = m_Players[m_Fight.Hero]; const auto& foe = k_Monsters[m_Fight.Foe];
	FighterView a, b;
	a.Name = k_Names[m_Fight.Hero]; a.Total = HeroTotal(); a.Detail = "Kraft " + std::to_string(Strength(p));
	if (m_Fight.Helper >= 0) { a.Name += std::string(" & ") + k_Names[m_Fight.Helper]; a.Detail += "  Hilfe +" + std::to_string((Strength(m_Players[m_Fight.Helper]) + 1) / 2); }
	if (m_Fight.HeroMod) a.Detail += "  Karten " + Signed(m_Fight.HeroMod);
	if (m_Fight.HeroDie) a.Detail += "  Wurf +" + std::to_string(m_Fight.HeroDie);
	b.Name = foe.Name; b.Total = FoeTotal(); b.Detail = "Kraft " + std::to_string(foe.Strength);
	if (m_Fight.FoeMod) b.Detail += "  Karten " + Signed(m_Fight.FoeMod);
	if (m_Fight.FoeDie) b.Detail += "  Wurf +" + std::to_string(m_Fight.FoeDie);
	m_Hud.SetFighters(a, b);
}

int GameDirector::DrawCard(int player, int danger) {
	const auto& p = m_Players[player];
	if (Chance(0.55f)) {
		// Gear only comes up when it beats what the hero wears, so every find is worth a cheer.
		std::vector<int> options;
		for (int slot = 0; slot < 3; ++slot) for (int tier = p.Gear[slot] + 1; tier <= std::min(3, danger + 1); ++tier) for (int k = 0; k < 4 - (tier - p.Gear[slot]); ++k) options.push_back(k_FirstGear + slot * 3 + tier - 1);
		if (!options.empty()) return options[RandInt(0, static_cast<int>(options.size()) - 1)];
	}
	constexpr int weights[k_TrickCount] = { 5, 4, 2, 3, 3, 2, 3, 3 };
	int roll = RandInt(0, 24);
	for (int i = 0; i < k_TrickCount; ++i) { if (roll < weights[i]) return i; roll -= weights[i]; }
	return Senf;
}

void GameDirector::UseCard(int player, int index) {
	auto& hand = m_Players[player].Hand;
	if (index >= 0 && index < static_cast<int>(hand.size())) hand.erase(hand.begin() + index);
	Refresh();
}

// ---------------------------------------------------------------------------------------------- flow

Coroutine GameDirector::Main() {
	for (;;) {
		// Title: the three heroes show off in front of the camera until one is chosen.
		m_Hud.ShowPlayers(false); m_Hud.HideBanner(); m_Hud.ShowHand(false); m_Hud.SetActive(-1); m_Hud.ShowTitle(true); m_Hud.SelectHero(m_Human);
		m_Monster.Despawn(); m_LookFixed = false;
		for (int i = 0; i < 3; ++i) { m_Heroes[i].ShowBucket(false); m_Heroes[i].Play(Move::Idle); m_Heroes[i].WalkTo({ (i - 1) * 1.7f, 0, i == 1 ? 1.6f : 1.3f }, 4.5f, (i - 1) * 9.0f); }
		Camera({ 0, 1.75f, 6.7f }, { 0, 1.0f, 0 }, 3.1f, 1.6f);
		m_Hud.Actions({ { "Los geht's!", k_Tomato } });
		m_Click = 0; float next = 1.2f; int shown = -1;
		for (bool chosen = false; !chosen;) {
			for (int i = 0; i < 3; ++i) if (Took(Ui::Hero + i)) { m_Human = i; m_Hud.SelectHero(i); Sound(Snd::Click); shown = -1; }
			if (shown != m_Human) { shown = m_Human; for (int i = 0; i < 3; ++i) m_Heroes[i].Play(i == m_Human ? Move::Dance : Move::Idle); next = 3.0f; }
			if ((next -= Time::GetDeltaTime()) < 0) { next = Rand(1.8f, 3.4f); const int i = RandInt(0, 2); const Move moves[4] = { Move::Wave, Move::Attack, Move::Taunt, Move::Cheer }; if (i != m_Human) m_Heroes[i].Play(moves[RandInt(0, 3)], 1.7f); }
			if (Took(Ui::Action)) { chosen = true; Sound(Snd::Fanfare, 0.6f); m_Heroes[m_Human].Play(Move::Cheer, 1.4f); Burst(Fx::Confetti, m_Heroes[m_Human].HeadPoint(), 60); }
			co_await WaitForNextFrame{};
		}
		m_Hud.Actions({}); m_Hud.ShowTitle(false);
		co_await WaitForSeconds{ 0.9f };
		CALL(Match);
		CALL(Victory);
	}
}

Coroutine GameDirector::Match(int ticket) {
	DONE_AT_EXIT(ticket);
	ResetMatch(); Overview(); m_Hud.ShowPlayers(true); m_Hud.ShowHand(true); m_Hud.SetPlayable(0);
	Sound(Snd::Card);
	co_await WaitUntil{ [this] { return m_Heroes[0].Arrived() && m_Heroes[1].Arrived() && m_Heroes[2].Arrived(); } };
	for (int player = m_Human; m_Winner < 0; player = (player + 1) % 3) {
		CALL(Turn, player);
		if (m_Players[player].Fame >= k_GoalFame) m_Winner = player;
		++m_Round;
	}
}

Coroutine GameDirector::Turn(int ticket, int player) {
	DONE_AT_EXIT(ticket);
	auto& p = m_Players[player]; auto& hero = m_Heroes[player];
	Print("TURN ", m_Round, " ", k_Names[player], " Sterne ", m_Players[0].Fame, "/", m_Players[1].Fame, "/", m_Players[2].Fame, " Kraft ", Strength(p));
	m_Current = player; m_Hud.SetActive(player); m_LookFixed = false; Overview();
	std::array<int, 3> danger; std::array<Vec3, 3> signs;
	const int late = std::min(2, std::max({ m_Players[0].Fame, m_Players[1].Fame, m_Players[2].Fame }) / 3);
	for (int i = 0; i < 3; ++i) danger[i] = std::clamp(1 + i + (late > 0 && Chance(0.35f) ? 1 : 0), 1, 3);
	std::shuffle(danger.begin(), danger.end(), Rng());
	constexpr uint32_t wood[3] = { 0xa9b978, 0xd9a35a, 0xc9685a };
	for (int i = 0; i < 3; ++i) { m_Doors[i].Danger = danger[i]; m_Doors[i].Leaf.GetComponent<MeshRendererComponent>().Color = Hex(wood[danger[i] - 1]); signs[i] = m_Doors[i].Base + m_Doors[i].Inward * 0.3f + Vec3(0, 2.75f, 0); }
	m_Hud.SetPlayable(0); m_Click = 0;
	int choice = -1;
	if (p.Human) {
		m_Hud.Banner("Du bist dran!", "Welche Tür trittst du ein? Mehr Lampen: fiesere Viecher, fettere Beute.", k_Mustard);
		Sound(Snd::Card, 0.5f); hero.Play(Move::Wave, 1.4f); m_Hud.ShowDoors(danger, signs);
		while (choice < 0) {
			for (int i = 0; i < 3; ++i) if (Took(Ui::Door + i)) choice = i;
			co_await WaitForNextFrame{};
		}
		Sound(Snd::Click); m_Hud.HideDoors();
	}
	else {
		m_Hud.Banner(std::string(k_Names[player]) + " ist dran", "Mal sehen, welche Tür es trifft.");
		m_Hud.ShowDoors(danger, signs); hero.Play(Move::Think, 1.3f);
		co_await WaitForSeconds{ 1.3f };
		const int power = Strength(p); const int want = power >= 11 ? 3 : power >= 6 ? (Chance(0.8f) ? 2 : 1) : Chance(0.85f) ? 1 : 2;
		int best = 99; for (int i = 0; i < 3; ++i) if (std::abs(danger[i] - want) < best) { best = std::abs(danger[i] - want); choice = i; }
		m_Hud.HideDoors();
	}
	auto& d = m_Doors[choice];
	const Vec3 front = d.Base + d.Inward * 1.35f;
	m_Hud.HideBanner(); EveryoneLook(d.Base + Vec3(0, 1.2f, 0));
	hero.WalkTo(front, 4.4f, d.Yaw + 180.0f);
	{ const Vec3 side{ d.Inward.z, 0, -d.Inward.x }; Camera(d.Base + d.Inward * 5.4f + side * (choice == 0 ? 1.6f : -1.6f) + Vec3(0, 2.1f, 0), d.Base + d.Inward * 0.6f + Vec3(0, 1.35f, 0), 2.0f, 2.3f); }
	co_await WaitUntil{ [&hero] { return hero.Arrived(); } };
	co_await WaitForSeconds{ 0.25f };
	for (int i = 0; i < 3; ++i) if (i != player && Chance(0.6f)) m_Heroes[i].Play(Move::Cower, 1.6f);
	hero.Play(Move::Kick, 0.95f); Sound(Snd::Whoosh, 0.4f);
	co_await WaitForSeconds{ 0.33f };
	d.Speed = 760; d.Target = 104; Shake(0.30f); Sound(Snd::Kick, 1.0f); Sound(Snd::Creak, 0.5f);
	Burst(Fx::Dust, d.Base + Vec3(0, 0.4f, 0) + d.Inward * 0.2f, 26); Burst(Fx::Spark, d.Base + Vec3(0, 1.1f, 0) + d.Inward * 0.15f, 12);
	m_Hud.Popup(d.Base + Vec3(0, 1.9f, 0), "RUMMS!", k_Mustard, 76);
	co_await WaitForSeconds{ 0.75f };

	const float fate = Rand(0, 1);
	if (fate < 0.74f || m_Round < 2) CALL(Meet, choice);
	else if (fate < 0.89f) CALL(Chest, player, choice);
	else CALL(Trap, player, choice);

	m_Hud.ShowFight(false); m_Hud.HideBanner(); m_Hud.Actions({}); m_Hud.SetPlayable(0); m_Hud.SetTimer(0);
	d.Target = 0; Sound(Snd::Creak, 0.35f);
	m_LookFixed = false; Overview();
	if (p.Fame >= k_GoalFame) co_return;
	const Vec3 middle{ 0, 0, -0.5f };
	hero.WalkTo(p.Home, 4.4f, YawTo(p.Home, middle));
	if (m_Fight.Helper >= 0) { auto& h = m_Players[m_Fight.Helper]; m_Heroes[m_Fight.Helper].WalkTo(h.Home, 4.4f, YawTo(h.Home, middle)); }
	m_Fight = {};
	co_await WaitUntil{ [this] { return m_Heroes[0].Arrived() && m_Heroes[1].Arrived() && m_Heroes[2].Arrived(); } };
	co_await WaitForSeconds{ 0.25f };
}

Coroutine GameDirector::Meet(int ticket, int door) {
	DONE_AT_EXIT(ticket);
	auto& d = m_Doors[door]; auto& hero = m_Heroes[m_Current];
	m_Fight = {}; m_Fight.Hero = m_Current; m_Fight.Active = true;
	m_Fight.Foe = (d.Danger - 1) * 3 + RandInt(0, 2);
	if (m_Fight.Foe == k_MonsterCount - 1 && m_Players[m_Current].Fame < 2) m_Fight.Foe = RandInt(6, 7);
	const auto& info = k_Monsters[m_Fight.Foe];
	m_Monster.Yaw = d.Yaw; m_Monster.Spawn(*GetScene(), m_Fight.Foe, d.Base - d.Inward * 1.3f); m_Monster.Face(d.Base + d.Inward * 9.0f); m_Monster.LookAt(hero.HeadPoint());
	Sound(Snd::Squeak, 0.5f); hero.Play(Move::Hurt, 0.7f);
	co_await WaitForSeconds{ 0.35f };
	hero.HopTo(k_HeroSpot, YawTo(k_HeroSpot, k_FoeSpot), 0.6f); Sound(Snd::Whoosh, 0.4f);
	m_Monster.HopTo(k_FoeSpot, 4, 1.15f);
	Camera({ 0.7f, 1.9f, 5.0f }, { 0.35f, 1.05f, -0.4f }, 2.5f, 3.0f);
	EveryoneLook(k_FoeSpot + Vec3(0, 1, 0));
	co_await WaitUntil{ [this] { return m_Monster.Arrived(); } };
	m_Monster.Face(k_HeroSpot); hero.Face(k_FoeSpot);
	m_Hud.Banner(info.Name, info.Entry, k_Bad);
	m_Monster.Play(d.Danger == 3 ? Act::Roar : Act::Taunt); Sound(d.Danger >= 2 ? Snd::Roar : Snd::Squeak, 0.8f); if (d.Danger == 3) Shake(0.22f);
	for (int i = 0; i < 3; ++i) if (d.Danger == 3) m_Heroes[i].Play(Move::Cower, 1.3f);
	co_await WaitForSeconds{ 1.7f };
	Camera({ 0, 2.35f, 6.0f }, { 0, 1.15f, -0.2f }, 3.1f, 2.6f);
	RefreshFight(); m_Hud.ShowFight(true); Sound(Snd::Card, 0.5f);
	m_Hud.Banner(std::string(info.Name), "Beute " + std::to_string(info.Loot) + "   Sterne " + std::to_string(info.Fame) + "   Patzer: " + (d.Danger == 1 ? "eine Karte weg" : "ein Stern weg"), k_Bad);
	co_await WaitForSeconds{ 0.6f };
	CALL(Prepare);
	if (!m_Fight.Fled) CALL(Meddle);
	if (!m_Fight.Fled) {
		CALL(Roll, true);
		if (HeroTotal() < FoeTotal()) CALL(LastChance);
	}
	m_Hud.Actions({}); m_Hud.SetPlayable(0);
	if (m_Fight.Fled) {
		Sound(Snd::Poof); Burst(Fx::Smoke, hero.Position + Vec3(0, 0.8f, 0), 60); Say(m_Current, "Ich war nie hier!");
		m_Hud.Banner("Weg isser!", "Rauchbohne: keine Beute, aber auch keine Beulen."); hero.WalkTo(m_Players[m_Current].Home, 7.0f);
		co_await WaitForSeconds{ 0.8f }; m_Monster.Play(Act::Taunt); co_await WaitForSeconds{ 1.4f };
	}
	else if (HeroTotal() >= FoeTotal()) CALL(Win);
	else CALL(Lose);
	if (m_Monster.Alive()) {
		// Whatever is still standing shuffles back behind its door.
		m_Monster.Face(d.Base); m_Monster.HopTo(d.Base - d.Inward * 1.5f, 4, 1.0f);
		co_await WaitUntil{ [this] { return m_Monster.Arrived(); } };
		m_Monster.Despawn();
	}
	m_Fight.Active = false;
}

Coroutine GameDirector::PlayCard(int ticket, int player, int index) {
	DONE_AT_EXIT(ticket);
	const int card = m_Players[player].Hand[index];
	m_Hud.SetPlayable(0); UseCard(player, index);
	auto& who = m_Heroes[player];
	const bool foe = IsSabotage(card) || card == Kaese; const Vec3 target = card == Socke || card == Rauch || !foe ? m_Heroes[m_Fight.Hero].HeadPoint() : m_Monster.Center();
	who.Play(Move::Throw, 0.9f); Sound(Snd::Card);
	m_Hud.FlyCard(card, player == m_Human ? who.HeadPoint() + Vec3(0, -2, 0) : who.HeadPoint(), target, 0.75f);
	co_await WaitForSeconds{ 1.45f };
	Sound(Snd::Whoosh, 0.5f); Burst(foe ? Fx::Smoke : Fx::Magic, target, foe ? 14 : 34);
	const int power = k_Cards[card].Power;
	if (IsSabotage(card)) { m_Fight.FoeMod += power; m_Monster.Grow(0.12f); m_Monster.Play(Act::Roar); Sound(Snd::Roar, 0.5f); m_Hud.Popup(m_Monster.Top(), "+" + std::to_string(power), k_Bad, 70); }
	else if (card == Kaese) { m_Fight.FoeMod -= power; m_Monster.Grow(-0.10f); m_Monster.Play(Act::Hurt); Sound(Snd::Bonk, 0.6f); m_Hud.Popup(m_Monster.Top(), "-" + std::to_string(power), k_Good, 70); }
	else if (card == Rauch) m_Fight.Fled = true;
	else if (card != Socke) { m_Fight.HeroMod += power; m_Heroes[m_Fight.Hero].Play(Move::Cheer, 0.9f); Sound(Snd::Loot, 0.45f); m_Hud.Popup(m_Heroes[m_Fight.Hero].HeadPoint(), "+" + std::to_string(power), k_Good, 70); }
	RefreshFight();
	if (card == Socke) CALL(Roll, false);
	co_await WaitForSeconds{ 0.55f };
}

Coroutine GameDirector::Prepare(int ticket) {
	DONE_AT_EXIT(ticket);
	const int player = m_Fight.Hero; auto& p = m_Players[player];
	if (!p.Human) {
		// Bots top up until the odds look fair and only then ask for company.
		for (int guard = 0; guard < 2 && HeroTotal() < FoeTotal(); ++guard) {
			int pick = -1; for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) if (IsBoost(p.Hand[i]) && (pick < 0 || k_Cards[p.Hand[i]].Power < k_Cards[p.Hand[pick]].Power)) pick = i;
			if (pick < 0) break;
			CALL(PlayCard, player, pick);
		}
		if (FoeTotal() - HeroTotal() >= 2) for (int i = 0; i < 3; ++i) if (i != player && !m_Players[i].Human && m_Fight.Helper < 0 && Chance(0.6f)) {
			Say(player, "Hilfst du mir?"); co_await WaitForSeconds{ 0.9f };
			Say(i, "Für eine Karte? Klar!"); m_Fight.Helper = i; m_Heroes[i].HopTo(k_HelpSpot, YawTo(k_HelpSpot, k_FoeSpot), 0.7f); Sound(Snd::Whoosh, 0.5f);
			co_await WaitForSeconds{ 0.8f }; RefreshFight(); Burst(Fx::Dust, k_HelpSpot, 10); co_await WaitForSeconds{ 0.5f };
		}
		co_return;
	}
	bool asked = false; m_Click = 0;
	for (;;) {
		uint32_t mask = 0;
		for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) if (IsBoost(p.Hand[i]) || p.Hand[i] == Rauch) mask |= 1u << i;
		m_Hud.SetPlayable(mask);
		if (asked) m_Hud.Actions({ { "Krawall!", k_Tomato } }); else m_Hud.Actions({ { "Krawall!", k_Tomato }, { "Hilfe rufen", k_Teal } });
		int card = -1; bool go = false, help = false;
		while (card < 0 && !go && !help) {
			for (int i = 0; i < 6; ++i) if (Took(Ui::Card + i)) card = i;
			go = Took(Ui::Action); if (!asked) help = Took(Ui::Action + 1);
			co_await WaitForNextFrame{};
		}
		m_Hud.Actions({});
		if (go) { Sound(Snd::Click); break; }
		if (help) {
			asked = true; Sound(Snd::Click); Say(player, "Wer hilft? Gibt eine Karte!"); m_Heroes[player].Play(Move::Wave, 1.1f);
			co_await WaitForSeconds{ 1.0f };
			int best = -1; for (int i = 0; i < 3; ++i) if (i != player && (best < 0 || Strength(m_Players[i]) > Strength(m_Players[best]))) best = i;
			if (p.Fame + k_Monsters[m_Fight.Foe].Fame >= k_GoalFame) {
				static const char* const no[] = { "Damit du gewinnst? Träum weiter!", "Nö. Mir ist gerade der Arm eingeschlafen." };
				for (int i = 0; i < 3; ++i) if (i != player) m_Heroes[i].Play(Move::Taunt, 1.5f);
				Say(best, Pick(no), 2.2f); Sound(Snd::Lose, 0.35f); co_await WaitForSeconds{ 1.5f };
			}
			else {
				static const char* const yes[] = { "Na gut. Aber ich will Beute!", "Platz da, jetzt komme ich!", "Für eine Karte? Immer!" };
				Say(best, Pick(yes)); m_Fight.Helper = best; m_Heroes[best].HopTo(k_HelpSpot, YawTo(k_HelpSpot, k_FoeSpot), 0.75f); Sound(Snd::Whoosh, 0.5f);
				co_await WaitForSeconds{ 0.85f };
				Burst(Fx::Dust, k_HelpSpot, 12); Sound(Snd::Loot, 0.4f); RefreshFight(); m_Hud.Popup(m_Heroes[best].HeadPoint(), "+" + std::to_string((Strength(m_Players[best]) + 1) / 2), k_Good, 64);
				co_await WaitForSeconds{ 0.5f };
			}
		}
		if (card >= 0) { CALL(PlayCard, player, card); if (m_Fight.Fled) break; }
	}
	m_Hud.Actions({}); m_Hud.SetPlayable(0);
}

Coroutine GameDirector::Meddle(int ticket) {
	DONE_AT_EXIT(ticket);
	const int attacker = m_Fight.Hero;
	for (int i = 0; i < 3; ++i) {
		auto& p = m_Players[i];
		if (i == attacker || i == m_Fight.Helper) continue;
		if (!p.Human) {
			const bool threat = m_Players[attacker].Fame + k_Monsters[m_Fight.Foe].Fame >= k_GoalFame, tempting = HeroTotal() >= FoeTotal();
			for (int c = 0; c < static_cast<int>(p.Hand.size()); ++c) if (IsSabotage(p.Hand[c]) && (threat || (tempting && Chance(0.16f + 0.05f * m_Players[attacker].Fame)))) {
				static const char* const lines[] = { "Hoppla, ausgerutscht!", "Ist nicht persönlich. Doch.", "Hier, noch ein bisschen Würze!" };
				Say(i, Pick(lines)); CALL(PlayCard, i, c);
				break;
			}
			continue;
		}
		uint32_t mask = 0; for (int c = 0; c < static_cast<int>(p.Hand.size()); ++c) if (IsSabotage(p.Hand[c])) mask |= 1u << c;
		if (!mask) continue;
		m_Click = 0; m_Hud.SetPlayable(mask); m_Hud.Actions({ { "Zuschauen", k_Slate } });
		m_Hud.Banner("Dazwischenfunken?", std::string("Spiel eine Gemeinheit und mach es ") + k_Names[attacker] + " schwer.", k_Mustard);
		int card = -1; bool pass = false;
		for (float left = 7.0f; left > 0 && card < 0 && !pass; left -= Time::GetUnscaledDeltaTime()) {
			m_Hud.SetTimer(left / 7.0f);
			for (int c = 0; c < 6; ++c) if (Took(Ui::Card + c)) card = c;
			pass = Took(Ui::Action);
			co_await WaitForNextFrame{};
		}
		m_Hud.SetTimer(0); m_Hud.Actions({}); m_Hud.SetPlayable(0); m_Hud.Banner(k_Monsters[m_Fight.Foe].Name, k_Monsters[m_Fight.Foe].Entry, k_Bad);
		if (card >= 0) { m_Heroes[i].Play(Move::Taunt, 1.0f); CALL(PlayCard, i, card); Say(attacker, "He! Das war gemein!"); }
	}
}

void GameDirector::Throw(int index, const Vec3& from, const Vec3& to, int value) {
	constexpr float faces[6][3] = { { 0, 0, 0 }, { -90, 0, 0 }, { 0, 0, 90 }, { 0, 0, -90 }, { 90, 0, 0 }, { 180, 0, 0 } };
	auto& d = m_Dice[index]; d.From = from; d.To = to; d.Age = 0; d.Bounced = 0; d.Face = { faces[value - 1][0], faces[value - 1][1], faces[value - 1][2] };
	d.Spin = { Rand(500, 900), Rand(300, 700), Rand(500, 900) }; d.Root.SetEnabled(true);
}

Coroutine GameDirector::Roll(int ticket, bool both) {
	DONE_AT_EXIT(ticket);
	auto& hero = m_Heroes[m_Fight.Hero];
	Camera({ 0, 2.9f, 5.6f }, { 0, 0.75f, 0.5f }, 2.9f, 3.4f);
	const int mine = RandInt(1, 6), theirs = both ? RandInt(1, 6) : m_Fight.FoeDie;
	hero.Play(Move::Throw, 0.9f); if (both) m_Monster.Play(Act::Taunt);
	co_await WaitForSeconds{ 0.3f };
	Sound(Snd::Dice, 0.9f);
	Throw(0, hero.Position + Vec3(0.4f, 1.2f, 0.3f), { -0.75f, 0.27f, 1.75f }, mine);
	if (both) Throw(1, m_Monster.Position + Vec3(-0.3f, 1.2f, 0.4f), { 0.75f, 0.27f, 1.55f }, theirs);
	co_await WaitForSeconds{ 1.25f };
	m_Fight.HeroDie = mine; m_Fight.FoeDie = theirs; m_Fight.Rolled = true; RefreshFight();
	m_Hud.Popup({ -0.75f, 0.8f, 1.75f }, "+" + std::to_string(mine), 0xffffff, 66); if (both) m_Hud.Popup({ 0.75f, 0.8f, 1.55f }, "+" + std::to_string(theirs), 0xffb3a5, 66);
	Sound(mine >= 5 ? Snd::Star : mine == 1 ? Snd::Squeak : Snd::Click, 0.6f);
	if (mine == 6) { Burst(Fx::Magic, { -0.75f, 0.5f, 1.75f }, 30); hero.Play(Move::Cheer, 0.9f); }
	co_await WaitForSeconds{ 1.05f };
	Camera({ 0, 2.35f, 6.0f }, { 0, 1.15f, -0.2f }, 3.1f, 2.6f);
}

Coroutine GameDirector::LastChance(int ticket) {
	DONE_AT_EXIT(ticket);
	const int player = m_Fight.Hero; auto& p = m_Players[player];
	if (!p.Human) {
		for (int guard = 0; guard < 4 && !m_Fight.Fled && HeroTotal() < FoeTotal(); ++guard) {
			const int gap = FoeTotal() - HeroTotal(); int sum = 0, pick = -1, sock = -1, smoke = -1;
			for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) { if (IsBoost(p.Hand[i])) { sum += k_Cards[p.Hand[i]].Power; if (pick < 0 || k_Cards[p.Hand[i]].Power > k_Cards[p.Hand[pick]].Power) pick = i; } if (p.Hand[i] == Socke) sock = i; if (p.Hand[i] == Rauch) smoke = i; }
			const int use = sum >= gap ? pick : sock >= 0 && m_Fight.HeroDie <= 3 ? sock : smoke;
			if (use < 0) break;
			CALL(PlayCard, player, use);
		}
		co_return;
	}
	m_Click = 0;
	while (!m_Fight.Fled && HeroTotal() < FoeTotal()) {
		uint32_t mask = 0; for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) if (!IsSabotage(p.Hand[i])) mask |= 1u << i;
		if (!mask) break;
		const int gap = FoeTotal() - HeroTotal();
		m_Hud.Banner("Nachlegen!", "Dir fehlen " + std::to_string(gap) + ". Spiel eine Karte oder steck es ein.", k_Mustard);
		m_Hud.SetPlayable(mask); m_Hud.Actions({ { "Einstecken", k_Slate } });
		int card = -1; bool take = false;
		while (card < 0 && !take) { for (int i = 0; i < 6; ++i) if (Took(Ui::Card + i)) card = i; take = Took(Ui::Action); co_await WaitForNextFrame{}; }
		m_Hud.Actions({}); m_Hud.SetPlayable(0);
		if (take) break;
		CALL(PlayCard, player, card);
	}
}

Coroutine GameDirector::Win(int ticket) {
	DONE_AT_EXIT(ticket);
	const int player = m_Fight.Hero; auto& hero = m_Heroes[player]; const auto& info = k_Monsters[m_Fight.Foe];
	const int danger = m_Fight.Foe / 3 + 1;
	m_Hud.HideBanner();
	Camera({ -0.7f, 1.7f, 4.8f }, { -0.05f, 1.0f, -0.2f }, 2.75f, 3.6f);
	for (int hit = 0; hit < 2; ++hit) {
		auto& striker = hit == 0 && m_Fight.Helper >= 0 ? m_Heroes[m_Fight.Helper] : hero;
		striker.Play(Move::Attack, 1.05f); Sound(Snd::Whoosh, 0.6f);
		co_await WaitForSeconds{ 0.40f };
		Sound(Snd::Hit, 1.0f); Shake(hit ? 0.34f : 0.2f); Burst(Fx::Spark, m_Monster.Center() + Vec3(-0.4f, 0.1f, 0.4f), 24); Burst(Fx::Dust, m_Monster.Position, 10);
		static const char* const words[] = { "ZACK!", "BONG!", "PATSCH!", "KLONK!" };
		m_Hud.Popup(m_Monster.Top(), Pick(words), k_Mustard, 72);
		m_Monster.Play(hit ? Act::Die : Act::Hurt);
		co_await WaitForSeconds{ hit ? 0.62f : 0.72f };
	}
	Sound(Snd::Poof, 1.0f); Burst(Fx::Smoke, m_Monster.Center(), 46); Burst(Fx::Magic, m_Monster.Center(), 40);
	co_await WaitForSeconds{ 0.22f };
	const Vec3 at = m_Monster.Center(); m_Monster.Despawn();
	m_Hud.ShowFight(false); m_Hud.Banner("Sieg!", info.Win, k_Good);
	for (int i = 0; i < 3; ++i) if (i != player && i != m_Fight.Helper) m_Heroes[i].Play(m_Players[player].Fame + info.Fame >= k_GoalFame ? Move::Sad : Move::Idle, 2.0f);
	hero.Play(Move::Cheer, 2.4f); if (m_Fight.Helper >= 0) m_Heroes[m_Fight.Helper].Play(Move::Cheer, 2.4f);
	CALL(GiveStars, player, info.Fame, at);
	if (m_Players[player].Fame >= k_GoalFame) co_return;
	for (int i = 0; i < info.Loot; ++i) CALL(Loot, player, danger);
	if (m_Fight.Helper >= 0) CALL(Loot, m_Fight.Helper, danger);
}

Coroutine GameDirector::GiveStars(int ticket, int player, int amount, Vec3 from) {
	DONE_AT_EXIT(ticket);
	for (int i = 0; i < amount; ++i) {
		StarFly f; f.Root = Part(*GetScene(), Entity::Null, Mesh::Star, Mat::Satin, 0xffc93c, from, Vec3(0.01f)); f.From = from; f.Player = player; m_Stars.push_back(f);
		Sound(Snd::Whoosh, 0.35f);
		co_await WaitForSeconds{ 0.35f };
	}
	co_await WaitUntil{ [this] { return m_Stars.empty(); } };
	co_await WaitForSeconds{ 0.35f };
}

Coroutine GameDirector::Loot(int ticket, int player, int danger) {
	DONE_AT_EXIT(ticket);
	auto& p = m_Players[player]; auto& hero = m_Heroes[player];
	const int card = DrawCard(player, danger);
	const bool secret = !p.Human && !IsGear(card);
	Sound(Snd::Loot, 0.7f);
	m_Hud.Banner(secret ? std::string(k_Names[player]) + " zieht eine Karte" : std::string(k_Cards[card].Name) + "!", secret ? "Was da wohl drauf ist?" : IsGear(card) ? std::string(p.Human ? "Du ziehst es" : k_Names[player] + std::string(" zieht es")) + " gleich an: Kraft +" + std::to_string(GearTier(card) - p.Gear[GearSlot(card)]) : "Wandert in deine Hand.", k_Mustard);
	m_Hud.FlyCard(secret ? -1 : card, k_FoeSpot + Vec3(0, 0.6f, 0), p.Human && !IsGear(card) ? hero.HeadPoint() + Vec3(0, -2.4f, 0) : hero.HeadPoint(), 1.0f);
	co_await WaitForSeconds{ 1.7f };
	if (IsGear(card)) {
		p.Gear[GearSlot(card)] = GearTier(card); hero.Equip(GearSlot(card), GearTier(card)); hero.Play(Move::Cheer, 1.2f);
		Burst(Fx::Magic, hero.HeadPoint() + Vec3(0, -0.5f, 0), 40); Sound(Snd::Star, 0.7f); m_Hud.Popup(hero.HeadPoint(), "Schick!", k_Good, 60);
	}
	else {
		if (static_cast<int>(p.Hand.size()) >= k_HandMax) p.Hand.erase(p.Hand.begin());
		p.Hand.push_back(card); Sound(Snd::Card, 0.6f);
	}
	Refresh();
	co_await WaitForSeconds{ 0.6f };
}

Coroutine GameDirector::Lose(int ticket) {
	DONE_AT_EXIT(ticket);
	const int player = m_Fight.Hero; auto& p = m_Players[player]; auto& hero = m_Heroes[player];
	const int danger = m_Fight.Foe / 3 + 1;
	m_Hud.HideBanner();
	Camera({ 0.7f, 1.7f, 4.8f }, { -0.45f, 0.95f, -0.1f }, 3.1f, 3.6f);
	m_Monster.Play(Act::Attack); Sound(Snd::Roar, 0.6f); hero.Play(Move::Cower, 0.6f);
	co_await WaitForSeconds{ 0.45f };
	Sound(Snd::Bonk, 1.0f); Sound(Snd::Hit, 0.7f); Shake(0.36f); Burst(Fx::Spark, hero.Position + Vec3(0.3f, 1, 0.2f), 24); m_Hud.Popup(hero.HeadPoint(), "AUA!", k_Bad, 80);
	hero.Play(Move::Down); if (m_Fight.Helper >= 0) m_Heroes[m_Fight.Helper].Play(Move::Hurt, 1.0f);
	Burst(Fx::Dust, hero.Position, 16);
	co_await WaitForSeconds{ 0.8f };
	m_Monster.Play(Act::Taunt); Sound(Snd::Lose, 0.7f); m_Hud.ShowFight(false);
	for (int i = 0; i < 3; ++i) if (i != player && i != m_Fight.Helper) { m_Heroes[i].Play(Move::Taunt, 2.0f); if (Chance(0.55f)) { static const char* const lines[] = { "Ha! Voll auf die Nase!", "Das gibt eine Beule.", "Ich hätte gewonnen.", "Nochmal, nochmal!" }; Say(i, Pick(lines)); } }
	std::string sub = "Glück im Unglück: nichts zu verlieren.";
	if (danger == 1 && !p.Hand.empty()) { const int c = RandInt(0, static_cast<int>(p.Hand.size()) - 1); const int card = p.Hand[c]; m_Hud.FlyCard(p.Human ? card : -1, hero.HeadPoint(), m_Monster.Center(), 0.6f); UseCard(player, c); sub = std::string(k_Names[player]) + " verliert eine Karte."; }
	else if (danger > 1 && p.Fame > 0) { --p.Fame; Refresh(); m_Hud.Popup(hero.Position + Vec3(0, 1.2f, 0), "-1 Stern", k_Bad, 58); sub = std::string(k_Names[player]) + " verliert einen Stern."; }
	m_Hud.Banner("Autsch!", sub, k_Bad);
	co_await WaitForSeconds{ 1.9f };
	hero.Play(Move::Sad, 1.4f); Burst(Fx::Dust, hero.Position, 8);
	co_await WaitForSeconds{ 0.8f };
}

Coroutine GameDirector::Chest(int ticket, int player, int door) {
	DONE_AT_EXIT(ticket);
	auto& d = m_Doors[door]; auto& hero = m_Heroes[player];
	const Vec3 at = d.Base + d.Inward * 0.95f; T(m_ChestRoot).Position = at; T(m_ChestRoot).Rotation = { 0, d.Yaw, 0 };
	hero.WalkTo(d.Base + d.Inward * 2.4f, 3.0f, d.Yaw + 180);
	m_ChestShow = 0; m_ChestWant = 1; m_ChestOpen = m_ChestAim = 0; m_ChestRoot.SetEnabled(true); Sound(Snd::Whoosh, 0.5f);
	m_Hud.Banner("Eine Schatzkiste!", "Kein Gebrüll, kein Geruch. Verdächtig nett.", k_Mustard);
	co_await WaitForSeconds{ 1.1f };
	Burst(Fx::Dust, at, 14); hero.Play(Move::Think, 0.8f);
	co_await WaitForSeconds{ 0.8f };
	m_ChestAim = 1; Sound(Snd::Creak, 0.7f); Sound(Snd::Fanfare, 0.55f); hero.Play(Move::Cheer, 2.0f);
	co_await WaitForSeconds{ 0.25f };
	Burst(Fx::Magic, at + Vec3(0, 0.9f, 0), 70); Burst(Fx::Confetti, at + Vec3(0, 0.9f, 0), 40);
	co_await WaitForSeconds{ 0.8f };
	for (int i = 0; i < 2; ++i) CALL(Loot, player, d.Danger);
	m_ChestWant = 0; co_await WaitForSeconds{ 0.4f };
	m_ChestRoot.SetEnabled(false);
}

Coroutine GameDirector::Trap(int ticket, int player, int door) {
	DONE_AT_EXIT(ticket);
	auto& d = m_Doors[door]; auto& hero = m_Heroes[player]; auto& p = m_Players[player];
	hero.Play(Move::Think, 1.4f); m_Hud.Banner("Hm. Leer.", "Riecht nach nassem Putzlappen.");
	co_await WaitForSeconds{ 1.5f };
	Sound(Snd::Squeak, 0.7f); m_BucketAge = 0; m_Bucket.SetEnabled(true); T(m_Bucket).Position = hero.Position + Vec3(0, 5, 0);
	co_await WaitUntil{ [this] { return m_BucketAge < 0; } };
	m_Bucket.SetEnabled(false); hero.ShowBucket(true); hero.Play(Move::Hurt, 0.9f); Sound(Snd::Bonk, 1.0f); Shake(0.3f); Burst(Fx::Dust, hero.HeadPoint(), 22); m_Hud.Popup(hero.HeadPoint(), "KLONK!", k_Mustard, 80);
	for (int i = 0; i < 3; ++i) if (i != player) { m_Heroes[i].Play(Move::Taunt, 2.4f); Say(i, i % 2 ? "Der alte Eimertrick!" : "Hihihi!"); }
	co_await WaitForSeconds{ 0.8f };
	std::string sub = "Zum Glück war die Hand schon leer.";
	if (!p.Hand.empty()) { const int c = RandInt(0, static_cast<int>(p.Hand.size()) - 1); m_Hud.FlyCard(p.Human ? p.Hand[c] : -1, hero.HeadPoint(), d.Base + Vec3(0, 0.5f, 0), 0.6f); UseCard(player, c); sub = "Vor Schreck fällt eine Karte in den Gully."; }
	m_Hud.Banner("Eimerfalle!", sub, k_Bad); Sound(Snd::Lose, 0.5f);
	co_await WaitForSeconds{ 1.9f };
	hero.ShowBucket(false); hero.Play(Move::Sad, 0.9f); Sound(Snd::Bonk, 0.4f);
	co_await WaitForSeconds{ 0.7f };
}

Coroutine GameDirector::Victory(int ticket) {
	DONE_AT_EXIT(ticket);
	auto& hero = m_Heroes[m_Winner];
	Print("MATCH won by ", k_Names[m_Winner], " in round ", m_Round);
	m_Hud.ShowHand(false); m_Hud.ShowFight(false); m_LookFixed = false;
	hero.WalkTo({ 0, 0, 1.4f }, 4.4f, 0);
	int side = -1; for (int i = 0; i < 3; ++i) if (i != m_Winner) { m_Heroes[i].WalkTo({ side * 1.75f, 0, 0.5f }, 4.6f, -side * 14.0f); side = 1; }
	Camera({ 0, 1.8f, 6.4f }, { 0, 1.35f, 0.4f }, 2.7f, 1.9f);
	co_await WaitUntil{ [&hero] { return hero.Arrived(); } };
	Sound(Snd::Fanfare, 1.0f);
	const bool human = m_Players[m_Winner].Human;
	m_Hud.Banner(human ? "Du bist Kellerkönig!" : std::string(k_Names[m_Winner]) + " gewinnt!", human ? "8 Sterne! Der Keller gehört dir. Miete kommt monatlich." : "8 Sterne! Der Keller fordert eine Revanche.", k_Mustard);
	m_Hud.Actions({ { "Nochmal!", k_Tomato } }); m_Click = 0; hero.Play(Move::Dance);
	for (int i = 0; i < 3; ++i) if (i != m_Winner) m_Heroes[i].Play(Chance(0.5f) ? Move::Sad : Move::Wave);
	float next = 0; bool again = false;
	while (!again) {
		if ((next -= Time::GetDeltaTime()) < 0) { next = Rand(0.5f, 1.1f); Burst(Fx::Confetti, { Rand(-2.4f, 2.4f), Rand(2.4f, 3.4f), Rand(-0.5f, 1.5f) }, 34); if (Chance(0.4f)) Sound(Snd::Poof, 0.25f); }
		again = Took(Ui::Action);
		co_await WaitForNextFrame{};
	}
	Sound(Snd::Click); m_Hud.Actions({}); m_Hud.HideBanner();
}

// ---------------------------------------------------------------------------------------------- presentation

void GameDirector::Burst(Fx fx, const Vec3& at, int count) {
	Entity e = m_Fx[static_cast<size_t>(fx)];
	T(e).Position = at;
	auto& p = e.GetComponent<ParticleSystem3DComponent>();
	p.SetEmitterWorld(glm::translate(glm::mat4(1.0f), at)); p.Emit(static_cast<size_t>(count));
}

// Weak phones and laptops shed the costly extras first and sharpness last.
void GameDirector::AdaptQuality(float dt) {
	m_FrameTime = Damp(m_FrameTime, std::min(dt, 0.2f), 1.2f, std::min(dt, 0.2f));
	if ((m_Settle -= dt) > 0 || m_QualityDrop >= 3 || m_FrameTime < 1 / 38.0f) return;
	auto* app = Application::GetInstance();
	auto settings = app->GetRequestedGraphicsSettings();
	if (m_QualityDrop == 0) settings.AntiAliasing = AntiAliasingMode::Off;
	else if (m_QualityDrop == 1) { settings.RenderScale = 0.75f; settings.ShadowQuality = ShadowQualityLevel::Low; }
	else { settings.RenderScale = 0.55f; settings.ShadowQuality = ShadowQualityLevel::Off; }
	app->ApplyGraphicsSettings(settings);
	++m_QualityDrop; m_Settle = 4;
}

void GameDirector::UpdateCamera(float dt) {
	m_Pos = Damp(m_Pos, m_CamPos, m_CamRate, dt); m_Look = Damp(m_Look, m_CamLook, m_CamRate * 1.25f, dt); m_Half = Damp(m_Half, m_CamHalf, m_CamRate, dt);
	m_Shake = Damp(m_Shake, 0, 7, dt);
	const auto* vp = Window::GetMainViewport();
	const float aspect = static_cast<float>(std::max(1, vp->GetWidth())) / static_cast<float>(std::max(1, vp->GetHeight()));
	auto& cam = m_Camera.GetComponent<Camera3DComponent>();
	cam.FieldOfView = 46.0f + 12.0f * (1 - Smooth(0.5f, 1.2f, aspect));
	// Narrow screens step back until the framed width fits.
	const Vec3 back = m_Pos - m_Look; const float dist = glm::length(back), need = m_Half * (aspect < 0.95f ? 0.88f : 1.0f) / (std::tan(glm::radians(cam.FieldOfView * 0.5f)) * aspect);
	const float k = std::max(1.0f, need / dist);
	Vec3 pos = m_Look + back * k + Vec3(0.07f * Sin(m_Clock * 0.07f), 0.05f * Sin(m_Clock * 0.11f), 0);
	Vec3 look = m_Look;
	// Portrait has height to spare, so the action moves down towards the middle of the screen.
	if (aspect < 0.95f) { look.y += 0.05f * dist * k; }
	pos += Vec3(std::sin(m_Clock * 61), std::sin(m_Clock * 73 + 1), 0) * m_Shake * 0.45f;
	const Vec3 dir = glm::normalize(look - pos);
	auto& t = T(m_Camera); t.Position = pos;
	t.Rotation = { glm::degrees(std::asin(std::clamp(dir.y, -1.0f, 1.0f))), glm::degrees(std::atan2(-dir.x, -dir.z)), m_Shake * 4 * std::sin(m_Clock * 53) };
}

void GameDirector::UpdateDoors(float dt) {
	for (auto& d : m_Doors) {
		for (float left = dt; left > 0; left -= 1 / 120.0f) { const float step = std::min(left, 1 / 120.0f); d.Speed += ((d.Target - d.Angle) * 90 - d.Speed * 7.5f) * step; d.Angle += d.Speed * step; }
		if (d.Angle > 118) { d.Angle = 118; d.Speed *= -0.45f; }
		if (d.Angle < 0) { d.Angle = 0; if (d.Speed < -60) { Sound(Snd::Bonk, 0.25f); Shake(0.06f); } d.Speed *= -0.25f; }
		T(d.Hinge).Rotation = { 0, d.Angle, 0 };
		T(d.Knob).Rotation = { 90, 0, std::clamp(d.Speed * 0.12f, -50.0f, 50.0f) };
	}
}

void GameDirector::UpdateDice(float dt) {
	for (auto& d : m_Dice) {
		if (d.Age > 50) continue;
		d.Age += dt;
		const float k = std::min(1.0f, d.Age / 1.05f), left = (1 - k) * (1 - k);
		Vec3 p = glm::mix(d.From, d.To, 1 - left);
		// Three shrinking hops after the first drop.
		const float edges[5] = { 0, 0.34f, 0.64f, 0.84f, 1.0f }, heights[4] = { 0.7f, 0.55f, 0.24f, 0.08f };
		for (int i = 0; i < 4; ++i) if (k >= edges[i] && k <= edges[i + 1]) { const float f = (k - edges[i]) / (edges[i + 1] - edges[i]); p.y = (i == 0 ? glm::mix(d.From.y, d.To.y, f * f) : d.To.y) + heights[i] * 4 * f * (1 - f); if (i > d.Bounced) { d.Bounced = i; Burst(Fx::Dust, p, 3); } }
		const float gone = 1 - Smooth(2.6f, 3.0f, d.Age), size = 0.54f * std::max(0.01f, std::min(1.0f, d.Age * 7) * gone);
		auto& t = T(d.Root); t.Position = p; t.Rotation = d.Face + d.Spin * left; t.Scale = Vec3(size);
		if (d.Age > 3.1f) { d.Age = 99; d.Root.SetEnabled(false); }
	}
}

void GameDirector::UpdateStars(float dt) {
	for (size_t i = 0; i < m_Stars.size();) {
		auto& s = m_Stars[i]; s.Age += dt;
		const float k = Smooth(0.35f, 1.25f, s.Age); const Vec3 to = m_Heroes[s.Player].HeadPoint();
		Vec3 p = glm::mix(s.From + Vec3(0, 0.7f * BackOut(s.Age * 2.2f), 0), to, k); p.y += 1.1f * 4 * k * (1 - k) * 0.6f;
		auto& t = T(s.Root); t.Position = p; t.Rotation = { 0, s.Age * 400, 12 * Sin(s.Age) }; t.Scale = Vec3(0.55f * std::max(0.02f, BackOut(s.Age * 2.5f)));
		if (s.Age > 1.27f) {
			const int player = s.Player; s.Root.Destroy(); m_Stars.erase(m_Stars.begin() + static_cast<std::ptrdiff_t>(i));
			m_Players[player].Fame = std::min(k_GoalFame, m_Players[player].Fame + 1); Refresh();
			Sound(Snd::Star, 0.9f); Burst(Fx::Magic, to, 36); m_Hud.Popup(to, "+1 Stern", k_Mustard, 62);
			continue;
		}
		++i;
	}
}

void GameDirector::UpdateExtras(float dt) {
	if (m_ChestRoot.HasComponent<Transform3DComponent>()) {
		m_ChestShow = std::clamp(m_ChestShow + (m_ChestWant > 0 ? dt * 2.2f : -dt * 4), 0.0f, 1.0f); m_ChestOpen = std::min(m_ChestAim, m_ChestOpen + dt * 2.2f);
		auto& t = T(m_ChestRoot); t.Scale = Vec3(std::max(0.01f, BackOut(m_ChestShow))); t.Position.y = 1.6f * (1 - m_ChestShow) * (1 - m_ChestShow);
		T(m_ChestLid).Rotation = { -112 * BackOut(m_ChestOpen), 0, 0 };
	}
	if (m_BucketAge >= 0) {
		m_BucketAge += dt; const Vec3 head = m_Heroes[m_Current].Position + Vec3(0, 1.35f, 0); const float y = 5.0f - 9.0f * m_BucketAge * m_BucketAge;
		auto& t = T(m_Bucket); t.Position = head + Vec3(0, std::max(0.0f, y), 0); t.Rotation = { 0, m_BucketAge * 300, 14 * Sin(m_BucketAge * 2) };
		if (y <= 0) m_BucketAge = -1;
	}
	// A mouse that dashes along the front wall and stops to sniff.
	m_MouseWait -= dt; const bool sniff = m_MouseWait > 0;
	auto& m = T(m_Mouse);
	if (!sniff) { m_MouseX += m_MouseDir * dt * 3.0f; if (std::abs(m_MouseX) > 8) { m_MouseDir = m_MouseX > 0 ? -1.0f : 1.0f; m_MouseX = std::clamp(m_MouseX, -8.0f, 8.0f); m_MouseWait = Rand(7, 15); } else if (Chance(dt * 0.35f)) m_MouseWait = Rand(0.7f, 2.0f); }
	m.Position = { m_MouseX, sniff ? 0.0f : 0.05f * std::abs(Sin(m_Clock * 5)), -2.4f + 0.10f * m_MouseX * m_MouseX * 0.55f }; m.Rotation = { sniff ? -16 + 5 * Sin(m_Clock * 2.6f) : 0.0f, m_MouseDir * 90, 0 };
	T(m_MouseTail).Rotation = { 12, 34 * Sin(m_Clock * (sniff ? 0.8f : 4)), 0 };
	const float drop = 3.35f + 0.45f * Sin(m_Clock * 0.06f); auto& s = T(m_Spider); s.Position = { -2.2f + 0.06f * Sin(m_Clock * 0.2f), drop, -3.6f }; s.Rotation = { 0, 24 * Sin(m_Clock * 0.11f), 7 * Sin(m_Clock * 0.2f) };
}

void GameDirector::Update() {
	const float dt = std::min(Time::GetDeltaTime(), 0.05f * Time::GetTimeScale()), real = std::min(Time::GetUnscaledDeltaTime(), 0.05f);
	m_Clock += dt;
	AdaptQuality(Time::GetUnscaledDeltaTime());
	m_Hud.Update(real);
	const int click = m_Hud.Clicked();
	if (click && !m_MusicOn) {
		// Browsers only allow sound after the first click.
		m_MusicOn = true; auto& a = GetOrAddComponent<AudioSourceComponent>(); a.SetAudioHandle(AudioManager::LoadAudioByUUID(Snd::Music), UUID(Snd::Music)); a.SetLoop(true); a.SetVolume(m_Muted ? 0.0f : 0.30f); a.Play();
	}
	if (click == Ui::Speed) { m_Fast = !m_Fast; Time::SetTimeScale(m_Fast ? 2.0f : 1.0f); m_Hud.SetSpeed(m_Fast); Sound(Snd::Click); }
	else if (click == Ui::Mute) { m_Muted = !m_Muted; m_Hud.SetMuted(m_Muted); if (auto* a = TryGetComponent<AudioSourceComponent>()) a->SetVolume(m_Muted ? 0.0f : 0.30f); }
	else if (click) m_Click = click;

	const Vec3 focus = m_LookFixed ? (m_Monster.Alive() ? m_Monster.Center() : m_LookAt) : m_Pos;
	for (int i = 0; i < 3; ++i) {
		auto& h = m_Heroes[i];
		h.LookAt(m_LookFixed || i == m_Current ? focus : m_Heroes[m_Current].HeadPoint());
		h.Update(dt);
		if (h.Stepped && m_Clock - m_LastStep > 0.09f) { m_LastStep = m_Clock; Sound(Snd::Step, 0.28f); Burst(Fx::Dust, h.Position + Vec3(0, 0.05f, 0), 2); }
	}
	m_Monster.LookAt(m_Fight.Active ? m_Heroes[m_Fight.Hero].HeadPoint() : m_Pos);
	m_Monster.Update(dt);
	if (m_Monster.Landed) { const bool heavy = m_Monster.Kind() >= 6; Sound(heavy ? Snd::Boom : Snd::Step, heavy ? 0.5f : 0.6f); Shake(heavy ? 0.16f : 0.04f); Burst(Fx::Dust, m_Monster.Position, heavy ? 12 : 5); }
	UpdateDoors(dt); UpdateDice(dt); UpdateStars(dt); UpdateExtras(dt); UpdateCamera(real);
}
