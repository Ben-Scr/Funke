#include <Funke/Scripting.hpp>
#include <Audio/AudioManager.hpp>
#include "Core/Application.hpp"
#include "Effects.hpp"
#include "Hero.hpp"
#include "Hud.hpp"
#include "Monster.hpp"
#include "Net.hpp"
#ifdef KELLER_DEV
#include <emscripten.h>
#endif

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
#define CALL(Routine, ...) do { const int ticket = ++m_Ticket; m_Running.push_back(RunCoroutine(Routine(ticket __VA_OPT__(,) __VA_ARGS__))); co_await WaitUntil{ [this, ticket] { return m_Done.erase(ticket) > 0; } }; } while (false)
#define DONE_AT_EXIT(ticket) Returner returner{ m_Done, ticket }

class GameDirector : public NativeScript {
	struct Returner { std::unordered_set<int>& Done; int Ticket; ~Returner() { Done.insert(Ticket); } };
	struct Player { int Kind = 0, Fame = 0; std::array<int, 3> Gear{ 0, 0, 0 }; std::vector<int> Hand; bool Human = false; std::string Name; Vec3 Home{ 0.0f }; };
	struct DoorState { Entity Hinge = Entity::Null, Leaf = Entity::Null, Knob = Entity::Null; Vec3 Base{ 0.0f }, Inward{ 0.0f }; float Yaw = 0, Angle = 0, Speed = 0, Target = 0, Shake = 0; int Danger = 1; };
	struct Die { Entity Root = Entity::Null; Vec3 From{ 0.0f }, To{ 0.0f }, Face{ 0.0f }, Spin{ 0.0f }; float Age = 99; int Bounced = 0; };
	struct StarFly { Entity Root = Entity::Null; Vec3 From{ 0.0f }; int Player = 0; float Age = 0; };
	struct Fight { int Hero = 0, Helper = -1, Foe = 0, HeroMod = 0, FoeMod = 0, HeroDie = 0, FoeDie = 0; bool Active = false, Rolled = false, Fled = false; };
	/// One decision a person has to take. Cards is a mask over the hand; Seconds 0 waits as long as it takes.
	struct Question { int Player = 0; std::string Title, Sub, Others; uint32_t Cards = 0; std::vector<std::pair<std::string, uint32_t>> Actions; bool Doors = false; float Seconds = 0; };

public:
	void Start() override;
	void Update() override;

private:
	// Set-up
	void BuildDoors();
	void BuildLook();
	void BuildExtras();
	void ResetMatch();
	/// Draws that decide the match. Every page of an online match draws the same ones, so nothing cosmetic may use them.
	int Luck(int a, int b) { return a + static_cast<int>(m_Luck() % static_cast<uint32_t>(b - a + 1)); }
	bool Lucky(float p) { return Luck(0, 9999) < static_cast<int>(p * 10000); }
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
#ifdef KELLER_DEV
	Coroutine Showroom();
#endif
	/// Leaves the answer in m_Answer: a Ui id, or -1 when the seat is empty and the computer has to decide.
	Coroutine Ask(int ticket, Question q);
	Coroutine Recruit(int ticket, int player);
	void Abort();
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
	void Burst(Fx fx, const Vec3& at, int count) { m_Effects.Burst(fx, at, count); }
	/// Freezes the picture for a blink, so a blow has weight; slow motion can follow.
	void Impact(float stop, float slow = 0) { m_HitStop = stop; m_SlowMo = slow; m_Punch = 1; }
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
	void UpdateTime(float real);

	Hud m_Hud;
	std::array<Player, 3> m_Players;
	std::array<Hero, 3> m_Heroes;
	Monster m_Monster;
	std::array<DoorState, 3> m_Doors;
	std::array<Die, 2> m_Dice;
	std::vector<StarFly> m_Stars;
	Effects m_Effects;
	std::array<Ref, 3> m_DoorLights;
	Ref m_Marker;
	std::mt19937 m_Luck;
	std::vector<uint64_t> m_Running;
	std::array<int, 3> m_SeatOf{ 0, 1, 2 };
	int m_Decision = 0, m_Answer = -1, m_First = 0;
	bool m_Online = false, m_InMatch = false;
	float m_HitStop = 0, m_SlowMo = 0, m_Punch = 0, m_LeaveArmed = 0, m_MarkerShow = 0;
	Fight m_Fight;
	std::unordered_set<int> m_Done;
	int m_Ticket = 0, m_Click = 0, m_Human = 0, m_Current = 0, m_Winner = -1, m_Picked = -1, m_Round = 0;
	bool m_Muted = false, m_Fast = false, m_LookFixed = false, m_MusicOn = false;
	Entity m_Camera = Entity::Null, m_ChestRoot = Entity::Null, m_ChestLid = Entity::Null, m_Bucket = Entity::Null, m_Mouse = Entity::Null, m_MouseTail = Entity::Null, m_Spider = Entity::Null, m_SpiderThread = Entity::Null, m_Turntable = Entity::Null;
	Vec3 m_CamPos{ 0, 3.9f, 8.8f }, m_CamLook{ 0, 1.35f, -1.5f }, m_Pos{ 0, 5.5f, 11 }, m_Look{ 0, 1.6f, -1.5f }, m_LookAt{ 0.0f };
	float m_CamHalf = 5, m_Half = 5, m_CamRate = 2, m_Shake = 0, m_Clock = 0, m_Timer = 0, m_ChestOpen = 0, m_ChestAim = 0, m_ChestShow = 0, m_ChestWant = 0, m_BucketAge = -1, m_MouseX = -9, m_MouseDir = 1, m_MouseWait = 4, m_LastStep = 0, m_FrameTime = 0, m_Settle = 5;
	int m_QualityDrop = 0;
	float m_SlowTime = 0;
	GraphicsSettings m_FullQuality;
};
REGISTER_SCRIPT(GameDirector)

// ---------------------------------------------------------------------------------------------- set-up

void GameDirector::Start() {
	Scene& s = *GetScene();
	m_Camera = s.GetEntity(Camera3DComponent::FindMain(s));
	const Vec3 homes[3] = { { -3.6f, 0, 1.5f }, { 3.4f, 0, 1.8f }, { 4.5f, 0, 0.3f } };
	for (int i = 0; i < 3; ++i) { m_Players[i].Kind = i; m_Players[i].Home = homes[i]; m_Heroes[i].Position = homes[i]; m_Heroes[i].Build(s, i); }
	m_Effects.Build(s); BuildDoors(); BuildLook(); BuildExtras();
	m_Monster.OnEmit = [this](Fx fx, const Vec3& at, int count) { m_Effects.Burst(fx, at, count); };
	m_Luck.seed(std::random_device{}());
	m_Hud.Build(s, m_Camera);
#ifdef KELLER_DEV
	if (EM_ASM_INT({ return window.kShow ? 1 : 0; })) { RunCoroutine(Showroom()); return; }
#endif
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

void GameDirector::BuildLook() {
	Scene& s = *GetScene();
	for (int i = 0; i < 3; ++i) { m_DoorLights[i] = Joint(s, Entity::Null, m_Doors[i].Base - m_Doors[i].Inward * 0.5f + Vec3(0, 1.3f, 0)); auto& l = m_DoorLights[i].AddComponent<PointLightComponent>(); l.Color = Hex(0xa06cff); l.Intensity = 0; l.Range = 5.5f; }
	m_Marker = Part(s, Entity::Null, Mesh::Quad, Mat::Marker, 0xffd36b, { 0, 0.03f, 0 }, Vec3(0.01f), {}, false);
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
		auto& p = m_Players[i]; p.Fame = 0; p.Gear = { 0, 0, 0 }; p.Hand.clear();
		p.Home = homes[i == m_Human ? 0 : seat++];
		for (int slot = 0; slot < 3; ++slot) m_Heroes[i].Equip(slot, 0);
		const int slot = Luck(0, 2); p.Gear[slot] = 1; m_Heroes[i].Equip(slot, 1);
		for (int c = 0; c < 3; ++c) p.Hand.push_back(c == 0 ? (Lucky(0.5f) ? Senf : Brause) : Luck(0, k_TrickCount - 1));
		m_Hud.SetPlayer(i, i == m_Human && !m_Online ? p.Name + " (du)" : p.Name, k_Faces[i], i == m_Human);
		m_Heroes[i].Play(Move::Idle); m_Heroes[i].WalkTo(p.Home, 4.2f, YawTo(p.Home, { 0, 0, -0.5f }));
	}
	m_Winner = -1; m_Round = 0; m_Fight = {}; m_Decision = 0;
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
	a.Name = p.Name; a.Total = HeroTotal(); a.Detail = "Kraft " + std::to_string(Strength(p));
	if (m_Fight.Helper >= 0) { a.Name += " & " + m_Players[m_Fight.Helper].Name; a.Detail += "  Hilfe +" + std::to_string((Strength(m_Players[m_Fight.Helper]) + 1) / 2); }
	if (m_Fight.HeroMod) a.Detail += "  Karten " + Signed(m_Fight.HeroMod);
	if (m_Fight.HeroDie) a.Detail += "  Wurf +" + std::to_string(m_Fight.HeroDie);
	b.Name = foe.Name; b.Total = FoeTotal(); b.Detail = "Kraft " + std::to_string(foe.Strength);
	if (m_Fight.FoeMod) b.Detail += "  Karten " + Signed(m_Fight.FoeMod);
	if (m_Fight.FoeDie) b.Detail += "  Wurf +" + std::to_string(m_Fight.FoeDie);
	m_Hud.SetFighters(a, b);
}

int GameDirector::DrawCard(int player, int danger) {
	const auto& p = m_Players[player];
	if (Lucky(0.55f)) {
		// Gear only comes up when it beats what the hero wears, so every find is worth a cheer.
		std::vector<int> options;
		for (int slot = 0; slot < 3; ++slot) for (int tier = p.Gear[slot] + 1; tier <= std::min(3, danger + 1); ++tier) for (int k = 0; k < 4 - (tier - p.Gear[slot]); ++k) options.push_back(k_FirstGear + slot * 3 + tier - 1);
		if (!options.empty()) return options[Luck(0, static_cast<int>(options.size()) - 1)];
	}
	constexpr int weights[k_TrickCount] = { 5, 4, 2, 3, 3, 2, 3, 3 };
	int roll = Luck(0, 24);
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
	bool lobby = false;
	for (;;) {
		// Title: the three heroes show off in front of the camera until one is chosen.
		m_InMatch = m_Online = false;
		m_Hud.ShowPlayers(false); m_Hud.HideBanner(); m_Hud.ShowHand(false); m_Hud.SetActive(-1); m_Hud.ShowTitle(true); m_Hud.SelectHero(m_Human);
		m_Monster.Despawn(); m_LookFixed = false;
		for (int i = 0; i < 3; ++i) { m_Heroes[i].ShowBucket(false); m_Heroes[i].Play(Move::Idle); m_Heroes[i].WalkTo({ (i - 1) * 1.7f, 0, i == 1 ? 1.6f : 1.3f }, 4.5f, (i - 1) * 9.0f); }
		Camera({ 0, 1.75f, 6.7f }, { 0, 1.0f, 0 }, 3.1f, 1.6f);
		if (Net::Available()) m_Hud.Actions({ { "Los geht's!", k_Tomato }, { "Mit Freunden", k_Teal } }); else m_Hud.Actions({ { "Los geht's!", k_Tomato } });
		if (lobby) Net::OpenLobby();
		m_Click = 0; float next = 1.2f; int shown = -1; Net::MatchStart start;
		for (bool chosen = false; !chosen;) {
			if (Net::LobbyOpen()) m_Click = 0;
			for (int i = 0; i < 3; ++i) if (Took(Ui::Hero + i)) { m_Human = i; m_Hud.SelectHero(i); Sound(Snd::Click); shown = -1; Burst(Fx::Magic, m_Heroes[i].Position + Vec3(0, 0.3f, 0.2f), 16); }
			if (shown != m_Human) { shown = m_Human; for (int i = 0; i < 3; ++i) m_Heroes[i].Play(i == m_Human ? Move::Dance : Move::Idle); next = 3.0f; }
			if ((next -= Time::GetDeltaTime()) < 0) { next = Rand(1.8f, 3.4f); const int i = RandInt(0, 2); const Move moves[4] = { Move::Wave, Move::Attack, Move::Taunt, Move::Cheer }; if (i != m_Human) m_Heroes[i].Play(moves[RandInt(0, 3)], 1.7f); }
			if (Took(Ui::Action + 1)) { Sound(Snd::Click); Net::OpenLobby(); }
			if (Net::TakeMatch(start)) chosen = m_Online = true;
			else if (Took(Ui::Action)) chosen = true;
			co_await WaitForNextFrame{};
		}
		for (int i = 0; i < 3; ++i) { m_Players[i].Human = i == m_Human; m_Players[i].Name = k_Names[i]; }
		m_First = m_Human;
		if (m_Online) {
			m_Luck.seed(start.Seed); m_Human = start.Seats[start.Mine].Hero; m_First = start.Seats[0].Hero;
			for (int seat = 0; seat < 3; ++seat) { auto& p = m_Players[start.Seats[seat].Hero]; m_SeatOf[start.Seats[seat].Hero] = seat; p.Human = start.Seats[seat].Human; if (p.Human) p.Name = start.Seats[seat].Name; }
		}
		Sound(Snd::Fanfare, 0.6f); m_Heroes[m_Human].Play(Move::Cheer, 1.4f); Burst(Fx::Confetti, m_Heroes[m_Human].HeadPoint(), 60);
		m_Hud.Actions({}); m_Hud.ShowTitle(false); m_InMatch = true;
		co_await WaitForSeconds{ 0.9f };
		CALL(Match);
		CALL(Victory);
		lobby = m_Online;
		if (m_Online) Net::EndMatch();
		m_Running.clear();
	}
}

// Back to the title in the middle of a match. The others play on; the computer takes the empty seat.
void GameDirector::Abort() {
	for (const uint64_t id : m_Running) StopCoroutine(id);
	m_Running.clear(); m_Done.clear();
	if (m_Online) Net::LeaveRoom();
	for (auto& star : m_Stars) star.Root.Destroy();
	m_Stars.clear();
	for (auto& d : m_Doors) d.Target = 0;
	for (auto& d : m_Dice) { d.Age = 99; d.Root.SetEnabled(false); }
	m_ChestRoot.SetEnabled(false); m_Bucket.SetEnabled(false); m_BucketAge = -1; m_Fight = {};
	m_Hud.ShowFight(false); m_Hud.HideDoors(); m_Hud.SetPlayable(0); m_Hud.SetTimer(0);
	m_Running.push_back(RunCoroutine(Main()));
}

Coroutine GameDirector::Ask(int ticket, Question q) {
	DONE_AT_EXIT(ticket);
	const int index = m_Decision++; const bool mine = q.Player == m_Human;
	if (m_Online) Net::Waiting(index, m_SeatOf[q.Player]);
	m_Answer = -1; m_Click = 0;
	if (mine) { m_Hud.Banner(q.Title, q.Sub, k_Mustard); m_Hud.SetPlayable(q.Cards); m_Hud.Actions(q.Actions); Sound(Snd::Card, 0.5f); }
	else m_Hud.Banner(m_Players[q.Player].Name + " überlegt …", q.Others);
	const auto allowed = [&q](int id) { return (q.Doors && id >= Ui::Door && id < Ui::Door + 3) || (id >= Ui::Action && id < Ui::Action + static_cast<int>(q.Actions.size())) || (id >= Ui::Card && id < Ui::Card + 6 && (q.Cards >> (id - Ui::Card) & 1)); };
	const auto close = [&] { m_Hud.SetTimer(0); m_Hud.Actions({}); m_Hud.SetPlayable(0); };
	bool sent = false; float left = q.Seconds;
	for (;;) {
		if (m_Online) if (const int code = Net::Value(index); code >= 0) { const int id = code - 'A'; m_Answer = code != '!' && allowed(id) ? id : -1; break; }
		if (mine && !sent) {
			int pick = 0;
			for (int id = Ui::Door; id < Ui::Card + 6 && !pick; ++id) if (allowed(id) && Took(id)) pick = id;
			// Whoever lets the clock run out takes the last, quiet option.
			if (q.Seconds > 0) { left -= std::min(Time::GetUnscaledDeltaTime(), 0.1f); m_Hud.SetTimer(std::max(0.0f, left) / q.Seconds); if (left <= 0 && !pick) pick = Ui::Action + static_cast<int>(q.Actions.size()) - 1; }
			if (pick) { Sound(Snd::Click); close(); if (!m_Online) { m_Answer = pick; break; } Net::Propose(index, 'A' + pick); sent = true; }
		}
		co_await WaitForNextFrame{};
	}
	close();
}

Coroutine GameDirector::Match(int ticket) {
	DONE_AT_EXIT(ticket);
	ResetMatch(); Overview(); m_Hud.ShowPlayers(true); m_Hud.ShowHand(true); m_Hud.SetPlayable(0);
	Sound(Snd::Card);
	co_await WaitUntil{ [this] { return m_Heroes[0].Arrived() && m_Heroes[1].Arrived() && m_Heroes[2].Arrived(); } };
	for (int player = m_First; m_Winner < 0; player = (player + 1) % 3) {
		CALL(Turn, player);
		if (m_Players[player].Fame >= k_GoalFame) m_Winner = player;
		++m_Round;
		uint32_t hash = 2166136261u; const auto mix = [&hash](int v) { hash = (hash ^ static_cast<uint32_t>(v)) * 16777619u; };
		for (const auto& p : m_Players) { mix(p.Fame); for (int g : p.Gear) mix(g); for (int c : p.Hand) mix(c + 100); }
		if (m_Online) Net::Check(m_Round, static_cast<int>(hash));
	}
}

Coroutine GameDirector::Turn(int ticket, int player) {
	DONE_AT_EXIT(ticket);
	auto& p = m_Players[player]; auto& hero = m_Heroes[player];
	Print("TURN ", m_Round, " ", k_Names[player], " Sterne ", m_Players[0].Fame, "/", m_Players[1].Fame, "/", m_Players[2].Fame, " Kraft ", Strength(p));
	m_Current = player; m_Hud.SetActive(player); m_LookFixed = false; Overview();
	std::array<int, 3> danger; std::array<Vec3, 3> signs;
	const int late = std::min(2, std::max({ m_Players[0].Fame, m_Players[1].Fame, m_Players[2].Fame }) / 3);
	for (int i = 0; i < 3; ++i) danger[i] = std::clamp(1 + i + (late > 0 && Lucky(0.35f) ? 1 : 0), 1, 3);
	for (int i = 2; i > 0; --i) std::swap(danger[i], danger[Luck(0, i)]);
	constexpr uint32_t wood[3] = { 0xa9b978, 0xd9a35a, 0xc9685a };
	for (int i = 0; i < 3; ++i) { m_Doors[i].Danger = danger[i]; m_Doors[i].Leaf.GetComponent<MeshRendererComponent>().Color = Hex(wood[danger[i] - 1]); signs[i] = m_Doors[i].Base + m_Doors[i].Inward * 0.3f + Vec3(0, 2.75f, 0); }
	m_Hud.SetPlayable(0); m_Click = 0; m_Hud.ShowDoors(danger, signs);
	hero.Play(player == m_Human ? Move::Wave : Move::Think, 1.4f);
	int choice = -1;
	if (p.Human) {
		Question q; q.Player = player; q.Doors = true; q.Title = "Du bist dran!"; q.Sub = "Welche Tür trittst du ein? Mehr Lampen: fiesere Viecher, fettere Beute."; q.Others = "Welche Tür wird es wohl?";
		CALL(Ask, q);
		if (m_Answer >= 0) choice = m_Answer - Ui::Door;
	}
	if (choice < 0) {
		m_Hud.Banner(p.Name + " ist dran", "Mal sehen, welche Tür es trifft.");
		co_await WaitForSeconds{ 1.3f };
		const int power = Strength(p); const int want = power >= 11 ? 3 : power >= 6 ? (Lucky(0.8f) ? 2 : 1) : Lucky(0.85f) ? 1 : 2;
		int best = 99; for (int i = 0; i < 3; ++i) if (std::abs(danger[i] - want) < best) { best = std::abs(danger[i] - want); choice = i; }
	}
	m_Hud.HideDoors();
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
	Impact(0.07f);
	m_Effects.Jet(Fx::Splinter, d.Base + Vec3(0, 1.0f, 0) + d.Inward * 0.15f, d.Inward * 0.7f + Vec3(0, 0.8f, 0), 14); m_Effects.Jet(Fx::Splinter, d.Base + Vec3(0, 1.0f, 0) - d.Inward * 0.2f, -d.Inward + Vec3(0, 0.5f, 0), 10);
	m_Effects.Ring(d.Base + Vec3(0, 1.05f, 0) + d.Inward * 0.25f, 1.7f, 0xffe2a8, 0.4f, true, d.Yaw); m_Effects.Light(d.Base + d.Inward * 0.8f + Vec3(0, 1.2f, 0), 0xffd08a, 14, 0.3f);
	d.Speed = 760; d.Target = 104; Shake(0.30f); Sound(Snd::Kick, 1.0f); Sound(Snd::Creak, 0.5f);
	Burst(Fx::Dust, d.Base + Vec3(0, 0.4f, 0) + d.Inward * 0.2f, 26); Burst(Fx::Spark, d.Base + Vec3(0, 1.1f, 0) + d.Inward * 0.15f, 12);
	m_Hud.Popup(d.Base + Vec3(0, 1.9f, 0), "RUMMS!", k_Mustard, 76);
	co_await WaitForSeconds{ 0.75f };

	const float fate = Luck(0, 9999) / 10000.0f;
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
	m_Fight.Foe = (d.Danger - 1) * 3 + Luck(0, 2);
	if (m_Fight.Foe == k_MonsterCount - 1 && m_Players[m_Current].Fame < 2) m_Fight.Foe = Luck(6, 7);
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
	m_Hud.Banner(info.Name, info.Entry, k_Bad); m_Effects.Ring(k_FoeSpot, 1.2f + 0.5f * d.Danger, 0xe8d6c0, 0.6f);
	if (d.Danger >= 2) Camera({ 1.0f, 1.35f, 3.7f }, { 1.35f, 1.15f, -0.5f }, 1.9f, 4.0f);
	m_Monster.Play(d.Danger == 3 ? Act::Roar : Act::Taunt); Sound(d.Danger >= 2 ? Snd::Roar : Snd::Squeak, 0.8f); if (d.Danger == 3) Shake(0.22f);
	for (int i = 0; i < 3; ++i) if (d.Danger == 3) m_Heroes[i].Play(Move::Cower, 1.3f);
	co_await WaitForSeconds{ 0.45f };
	if (d.Danger >= 2) { m_Effects.Ring(m_Monster.Center(), 2.6f, k_Bad, 0.5f, true, 0); m_Punch = 0.8f; }
	co_await WaitForSeconds{ 1.25f };
	Camera({ 0, 2.35f, 6.0f }, { 0, 1.15f, -0.2f }, 3.1f, 2.6f);
	RefreshFight(); m_Hud.ShowFight(true); Sound(Snd::Card, 0.5f); Sound(Snd::Hit, 0.4f);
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
		Sound(Snd::Poof); Burst(Fx::Smoke, hero.Position + Vec3(0, 0.8f, 0), 60); m_Effects.Ring(hero.Position, 2.0f, 0xc9b7e8, 0.6f); Say(m_Current, "Ich war nie hier!");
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
	if (index < 0 || index >= static_cast<int>(m_Players[player].Hand.size())) co_return;
	const int card = m_Players[player].Hand[index];
	m_Hud.SetPlayable(0); UseCard(player, index);
	auto& who = m_Heroes[player];
	const bool foe = IsSabotage(card) || card == Kaese; const Vec3 target = card == Socke || card == Rauch || !foe ? m_Heroes[m_Fight.Hero].HeadPoint() : m_Monster.Center();
	who.Play(Move::Throw, 0.9f); Sound(Snd::Card);
	m_Hud.FlyCard(card, player == m_Human ? who.HeadPoint() + Vec3(0, -2, 0) : who.HeadPoint(), target, 0.75f);
	co_await WaitForSeconds{ 1.45f };
	Sound(Snd::Whoosh, 0.5f); Burst(foe ? Fx::Smoke : Fx::Magic, target, foe ? 14 : 34);
	const int power = k_Cards[card].Power;
	m_Effects.Ring(foe ? m_Monster.Position : m_Heroes[m_Fight.Hero].Position, 1.5f, IsSabotage(card) ? 0xb070e0 : card == Kaese ? 0xb8d84a : 0xffd36b, 0.5f); m_Effects.Light(target + Vec3(0, 0.3f, 0.8f), IsSabotage(card) ? 0xb060ff : 0xffd36b, 7, 0.45f);
	if (IsSabotage(card)) { m_Fight.FoeMod += power; m_Monster.Grow(0.12f); m_Monster.Play(Act::Roar); Sound(Snd::Roar, 0.5f); m_Hud.Popup(m_Monster.Top(), "+" + std::to_string(power), k_Bad, 70); }
	else if (card == Kaese) { m_Fight.FoeMod -= power; m_Monster.Grow(-0.10f); m_Monster.Play(Act::Hurt); m_Monster.Hit(); Sound(Snd::Bonk, 0.6f); m_Hud.Popup(m_Monster.Top(), "-" + std::to_string(power), k_Good, 70); }
	else if (card == Rauch) m_Fight.Fled = true;
	else if (card != Socke) { m_Fight.HeroMod += power; m_Effects.Beam(m_Heroes[m_Fight.Hero].Position, 0xffd36b, 1.3f, 0.9f, 0.5f); m_Heroes[m_Fight.Hero].Play(Move::Cheer, 0.9f); Sound(Snd::Loot, 0.45f); m_Hud.Popup(m_Heroes[m_Fight.Hero].HeadPoint(), "+" + std::to_string(power), k_Good, 70); }
	RefreshFight();
	if (card == Socke) CALL(Roll, false);
	co_await WaitForSeconds{ 0.55f };
}

Coroutine GameDirector::Prepare(int ticket) {
	DONE_AT_EXIT(ticket);
	const int player = m_Fight.Hero; auto& p = m_Players[player]; const auto& info = k_Monsters[m_Fight.Foe];
	for (bool asked = false; p.Human;) {
		Question q; q.Player = player; q.Title = info.Name; q.Others = "Karten, Hilfe oder gleich Krawall?";
		q.Sub = "Beute " + std::to_string(info.Loot) + "   Sterne " + std::to_string(info.Fame) + "   Patzer: " + (m_Fight.Foe < 3 ? "eine Karte weg" : "ein Stern weg");
		for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) if (IsBoost(p.Hand[i]) || p.Hand[i] == Rauch) q.Cards |= 1u << i;
		q.Actions = { { "Krawall!", k_Tomato } }; if (!asked) q.Actions.push_back({ "Hilfe rufen", k_Teal });
		CALL(Ask, q);
		if (m_Answer < 0) break;
		if (m_Answer == Ui::Action) co_return;
		if (m_Answer == Ui::Action + 1) { asked = true; CALL(Recruit, player); continue; }
		CALL(PlayCard, player, m_Answer - Ui::Card);
		if (m_Fight.Fled) co_return;
	}
	// The computer tops up until the odds look fair and only then asks for company.
	for (int guard = 0; guard < 2 && HeroTotal() < FoeTotal(); ++guard) {
		int pick = -1; for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) if (IsBoost(p.Hand[i]) && (pick < 0 || k_Cards[p.Hand[i]].Power < k_Cards[p.Hand[pick]].Power)) pick = i;
		if (pick < 0) break;
		CALL(PlayCard, player, pick);
	}
	if (FoeTotal() - HeroTotal() >= 2 && m_Fight.Helper < 0) CALL(Recruit, player);
}

Coroutine GameDirector::Recruit(int ticket, int player) {
	DONE_AT_EXIT(ticket);
	const auto& p = m_Players[player];
	Say(player, "Wer hilft? Gibt eine Karte!"); m_Heroes[player].Play(Move::Wave, 1.1f);
	co_await WaitForSeconds{ 1.0f };
	std::array<int, 2> order{ (player + 1) % 3, (player + 2) % 3 };
	if (Strength(m_Players[order[1]]) > Strength(m_Players[order[0]])) std::swap(order[0], order[1]);
	const bool threat = p.Fame + k_Monsters[m_Fight.Foe].Fame >= k_GoalFame;
	for (const int i : order) {
		bool yes = false, open = true;
		if (m_Players[i].Human) {
			Question q; q.Player = i; q.Seconds = 12; q.Title = p.Name + " braucht Hilfe!"; q.Sub = threat ? "Vorsicht: Mit diesem Sieg gewinnt " + p.Name + " die Partie." : "Kämpfst du mit? Bei einem Sieg bekommst du eine Karte."; q.Others = "Hilfst du oder hilfst du nicht?";
			q.Actions = { { "Klar!", k_Teal }, { "Nö", k_Slate } };
			CALL(Ask, q);
			if (m_Answer >= 0) { yes = m_Answer == Ui::Action; open = false; }
			m_Hud.HideBanner();
		}
		if (open) yes = !threat && (p.Human || Lucky(0.6f));
		if (!yes) {
			static const char* const no[] = { "Damit du gewinnst? Träum weiter!", "Nö. Mir ist gerade der Arm eingeschlafen." };
			m_Heroes[i].Play(Move::Taunt, 1.5f); Say(i, no[threat ? 0 : 1], 2.0f); Sound(Snd::Lose, 0.35f); co_await WaitForSeconds{ 1.3f };
			continue;
		}
		static const char* const lines[] = { "Na gut. Aber ich will Beute!", "Platz da, jetzt komme ich!", "Für eine Karte? Immer!" };
		Say(i, Pick(lines)); m_Fight.Helper = i; m_Heroes[i].HopTo(k_HelpSpot, YawTo(k_HelpSpot, k_FoeSpot), 0.75f); Sound(Snd::Whoosh, 0.5f);
		co_await WaitForSeconds{ 0.85f };
		Burst(Fx::Dust, k_HelpSpot, 12); m_Effects.Ring(k_HelpSpot, 1.4f, 0x9be36b, 0.5f); Sound(Snd::Loot, 0.4f); RefreshFight(); m_Hud.Popup(m_Heroes[i].HeadPoint(), "+" + std::to_string((Strength(m_Players[i]) + 1) / 2), k_Good, 64);
		co_await WaitForSeconds{ 0.5f };
		co_return;
	}
}

Coroutine GameDirector::Meddle(int ticket) {
	DONE_AT_EXIT(ticket);
	const int attacker = m_Fight.Hero;
	for (int i = 0; i < 3; ++i) {
		auto& p = m_Players[i];
		if (i == attacker || i == m_Fight.Helper) continue;
		uint32_t mask = 0; for (int c = 0; c < static_cast<int>(p.Hand.size()); ++c) if (IsSabotage(p.Hand[c])) mask |= 1u << c;
		if (!mask) continue;
		int card = -1;
		if (p.Human) {
			Question q; q.Player = i; q.Seconds = 7; q.Cards = mask; q.Actions = { { "Zuschauen", k_Slate } }; q.Title = "Dazwischenfunken?"; q.Sub = "Spiel eine Gemeinheit und mach es " + m_Players[attacker].Name + " schwer."; q.Others = "Da heckt jemand etwas aus.";
			CALL(Ask, q);
			m_Hud.Banner(k_Monsters[m_Fight.Foe].Name, k_Monsters[m_Fight.Foe].Entry, k_Bad);
			if (m_Answer == Ui::Action) continue;
			if (m_Answer >= 0) { card = m_Answer - Ui::Card; m_Heroes[i].Play(Move::Taunt, 1.0f); CALL(PlayCard, i, card); Say(attacker, "He! Das war gemein!"); continue; }
		}
		const bool threat = m_Players[attacker].Fame + k_Monsters[m_Fight.Foe].Fame >= k_GoalFame, tempting = HeroTotal() >= FoeTotal();
		for (int c = 0; c < static_cast<int>(p.Hand.size()) && card < 0; ++c) if ((mask >> c & 1) && (threat || (tempting && Lucky(0.16f + 0.05f * m_Players[attacker].Fame)))) card = c;
		if (card < 0) continue;
		static const char* const lines[] = { "Hoppla, ausgerutscht!", "Ist nicht persönlich. Doch.", "Hier, noch ein bisschen Würze!" };
		Say(i, Pick(lines)); CALL(PlayCard, i, card);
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
	const int mine = Luck(1, 6), theirs = both ? Luck(1, 6) : m_Fight.FoeDie;
	hero.Play(Move::Throw, 0.9f); if (both) m_Monster.Play(Act::Taunt);
	co_await WaitForSeconds{ 0.3f };
	Sound(Snd::Dice, 0.9f);
	Throw(0, hero.Position + Vec3(0.4f, 1.2f, 0.3f), { -0.75f, 0.27f, 1.75f }, mine);
	if (both) Throw(1, m_Monster.Position + Vec3(-0.3f, 1.2f, 0.4f), { 0.75f, 0.27f, 1.55f }, theirs);
	co_await WaitForSeconds{ 1.25f };
	m_Fight.HeroDie = mine; m_Fight.FoeDie = theirs; m_Fight.Rolled = true; RefreshFight();
	m_Hud.Popup({ -0.75f, 0.8f, 1.75f }, "+" + std::to_string(mine), 0xffffff, 66); if (both) m_Hud.Popup({ 0.75f, 0.8f, 1.55f }, "+" + std::to_string(theirs), 0xffb3a5, 66);
	Sound(mine >= 5 ? Snd::Star : mine == 1 ? Snd::Squeak : Snd::Click, 0.6f);
	if (mine == 6) { Burst(Fx::Magic, { -0.75f, 0.5f, 1.75f }, 30); m_Effects.Ring({ -0.75f, 0, 1.75f }, 1.4f, 0xffd36b, 0.6f); m_Effects.Light({ -0.75f, 0.9f, 1.75f }, 0xffd36b, 8, 0.6f); hero.Play(Move::Cheer, 0.9f); }
	co_await WaitForSeconds{ 1.05f };
	Camera({ 0, 2.35f, 6.0f }, { 0, 1.15f, -0.2f }, 3.1f, 2.6f);
}

Coroutine GameDirector::LastChance(int ticket) {
	DONE_AT_EXIT(ticket);
	const int player = m_Fight.Hero; auto& p = m_Players[player];
	while (p.Human && !m_Fight.Fled && HeroTotal() < FoeTotal()) {
		Question q; q.Player = player; for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) if (!IsSabotage(p.Hand[i])) q.Cards |= 1u << i;
		if (!q.Cards) co_return;
		q.Title = "Nachlegen!"; q.Sub = "Dir fehlen " + std::to_string(FoeTotal() - HeroTotal()) + ". Spiel eine Karte oder steck es ein."; q.Others = "Es fehlen noch " + std::to_string(FoeTotal() - HeroTotal()) + ".";
		q.Actions = { { "Einstecken", k_Slate } };
		CALL(Ask, q);
		if (m_Answer < 0) break;
		if (m_Answer == Ui::Action) co_return;
		CALL(PlayCard, player, m_Answer - Ui::Card);
	}
	for (int guard = 0; guard < 4 && !m_Fight.Fled && HeroTotal() < FoeTotal(); ++guard) {
		const int gap = FoeTotal() - HeroTotal(); int sum = 0, pick = -1, sock = -1, smoke = -1;
		for (int i = 0; i < static_cast<int>(p.Hand.size()); ++i) { if (IsBoost(p.Hand[i])) { sum += k_Cards[p.Hand[i]].Power; if (pick < 0 || k_Cards[p.Hand[i]].Power > k_Cards[p.Hand[pick]].Power) pick = i; } if (p.Hand[i] == Socke) sock = i; if (p.Hand[i] == Rauch) smoke = i; }
		const int use = sum >= gap ? pick : sock >= 0 && m_Fight.HeroDie <= 3 ? sock : smoke;
		if (use < 0) break;
		CALL(PlayCard, player, use);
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
		m_Monster.Hit(); Impact(hit ? 0.13f : 0.08f, hit ? 0.35f : 0.0f); m_Effects.Ring(m_Monster.Center() + Vec3(-0.3f, 0, 0.7f), hit ? 1.9f : 1.3f, 0xfff0c0, 0.35f, true, 0); m_Effects.Light(m_Monster.Center() + Vec3(-0.6f, 0.2f, 1.2f), 0xfff0c0, hit ? 16.0f : 10.0f, 0.25f);
		Sound(Snd::Hit, 1.0f); Shake(hit ? 0.34f : 0.2f); Burst(Fx::Spark, m_Monster.Center() + Vec3(-0.4f, 0.1f, 0.4f), 24); Burst(Fx::Dust, m_Monster.Position, 10);
		static const char* const words[] = { "ZACK!", "BONG!", "PATSCH!", "KLONK!" };
		m_Hud.Popup(m_Monster.Top(), Pick(words), k_Mustard, 72);
		m_Monster.Play(hit ? Act::Die : Act::Hurt);
		co_await WaitForSeconds{ hit ? 0.70f : 0.72f };
	}
	Sound(Snd::Poof, 1.0f); Burst(Fx::Smoke, m_Monster.Center(), 46); Burst(Fx::Magic, m_Monster.Center(), 40); m_Effects.Ring(m_Monster.Position, 2.8f, 0xc9b7e8, 0.7f); m_Effects.Light(m_Monster.Center(), 0xd0a8ff, 14, 0.5f);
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
	const bool secret = player != m_Human && !IsGear(card);
	Sound(Snd::Loot, 0.7f);
	m_Hud.Banner(secret ? p.Name + " zieht eine Karte" : std::string(k_Cards[card].Name) + "!", secret ? "Was da wohl drauf ist?" : IsGear(card) ? (player == m_Human ? "Du ziehst es" : p.Name + " zieht es") + " gleich an: Kraft +" + std::to_string(GearTier(card) - p.Gear[GearSlot(card)]) : "Wandert in deine Hand.", k_Mustard);
	m_Hud.FlyCard(secret ? -1 : card, k_FoeSpot + Vec3(0, 0.6f, 0), player == m_Human && !IsGear(card) ? hero.HeadPoint() + Vec3(0, -2.4f, 0) : hero.HeadPoint(), 1.0f);
	co_await WaitForSeconds{ 1.7f };
	if (IsGear(card)) {
		p.Gear[GearSlot(card)] = GearTier(card); hero.Equip(GearSlot(card), GearTier(card)); hero.Play(Move::Cheer, 1.2f);
		m_Effects.Beam(hero.Position, 0xffe2a0, 1.7f, 1.3f); m_Effects.Ring(hero.Position, 1.7f, 0xffd36b, 0.6f); m_Effects.Light(hero.Position + Vec3(0, 1.4f, 1.2f), 0xffe2a0, 7, 0.8f);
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
	if (m_Monster.Kind() == k_MonsterCount - 1) {
		// Henriette does not touch anybody. She does not have to.
		co_await WaitForSeconds{ 0.36f };
		m_Effects.Light(k_HeroSpot + Vec3(0.8f, 1.2f, 0.6f), 0xff8a2a, 16, 0.9f); Sound(Snd::Whoosh, 0.9f);
		for (int k = 0; k < 7; ++k) { const Vec3 from = m_Monster.Muzzle(); m_Effects.Jet(Fx::Fire, from, hero.Position + Vec3(0, 0.9f, 0) - from, 16); co_await WaitForSeconds{ 0.045f }; }
		Burst(Fx::Smoke, hero.Position + Vec3(0, 1.0f, 0), 14);
	}
	else co_await WaitForSeconds{ 0.45f };
	hero.Hit(); Impact(0.10f); m_Effects.Ring(hero.Position + Vec3(0, 1.0f, 0.6f), 1.6f, 0xff9a7a, 0.35f, true, 0); m_Effects.Light(hero.Position + Vec3(0.4f, 1.2f, 1.2f), 0xffb090, 12, 0.25f);
	Sound(Snd::Bonk, 1.0f); Sound(Snd::Hit, 0.7f); Shake(0.36f); Burst(Fx::Spark, hero.Position + Vec3(0.3f, 1, 0.2f), 24); m_Hud.Popup(hero.HeadPoint(), "AUA!", k_Bad, 80);
	hero.Play(Move::Down); if (m_Fight.Helper >= 0) m_Heroes[m_Fight.Helper].Play(Move::Hurt, 1.0f);
	Burst(Fx::Dust, hero.Position, 16);
	co_await WaitForSeconds{ 0.8f };
	m_Monster.Play(Act::Taunt); Sound(Snd::Lose, 0.7f); m_Hud.ShowFight(false);
	for (int i = 0; i < 3; ++i) if (i != player && i != m_Fight.Helper) { m_Heroes[i].Play(Move::Taunt, 2.0f); if (Chance(0.55f)) { static const char* const lines[] = { "Ha! Voll auf die Nase!", "Das gibt eine Beule.", "Ich hätte gewonnen.", "Nochmal, nochmal!" }; Say(i, Pick(lines)); } }
	std::string sub = "Glück im Unglück: nichts zu verlieren.";
	if (danger == 1 && !p.Hand.empty()) { const int c = Luck(0, static_cast<int>(p.Hand.size()) - 1); const int card = p.Hand[c]; m_Hud.FlyCard(player == m_Human ? card : -1, hero.HeadPoint(), m_Monster.Center(), 0.6f); UseCard(player, c); sub = p.Name + " verliert eine Karte."; }
	else if (danger > 1 && p.Fame > 0) { --p.Fame; Refresh(); m_Hud.Popup(hero.Position + Vec3(0, 1.2f, 0), "-1 Stern", k_Bad, 58); sub = p.Name + " verliert einen Stern."; }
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
	m_Effects.Beam(at, 0xffdf7a, 1.8f, 2.4f, 0.8f); m_Effects.Ring(at, 2.4f, 0xffdf7a, 0.7f); m_Effects.Light(at + Vec3(0, 1.3f, 0) + d.Inward, 0xffd36b, 12, 1.6f);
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
	m_Bucket.SetEnabled(false); hero.ShowBucket(true); hero.Play(Move::Hurt, 0.9f); Impact(0.09f); m_Effects.Ring(hero.Position, 1.6f, 0xe8d6c0, 0.5f); Sound(Snd::Bonk, 1.0f); Shake(0.3f); Burst(Fx::Dust, hero.HeadPoint(), 22); m_Hud.Popup(hero.HeadPoint(), "KLONK!", k_Mustard, 80);
	for (int i = 0; i < 3; ++i) if (i != player) { m_Heroes[i].Play(Move::Taunt, 2.4f); Say(i, i % 2 ? "Der alte Eimertrick!" : "Hihihi!"); }
	co_await WaitForSeconds{ 0.8f };
	std::string sub = "Zum Glück war die Hand schon leer.";
	if (!p.Hand.empty()) { const int c = Luck(0, static_cast<int>(p.Hand.size()) - 1); m_Hud.FlyCard(player == m_Human ? p.Hand[c] : -1, hero.HeadPoint(), d.Base + Vec3(0, 0.5f, 0), 0.6f); UseCard(player, c); sub = "Vor Schreck fällt eine Karte in den Gully."; }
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
	const bool human = m_Winner == m_Human;
	m_Hud.Banner(human ? "Du bist Kellerkönig!" : m_Players[m_Winner].Name + " gewinnt!", human ? "8 Sterne! Der Keller gehört dir. Miete kommt monatlich." : "8 Sterne! Das schreit nach einer Revanche.", k_Mustard);
	m_Hud.Actions({ { m_Online ? "Zum Raum" : "Nochmal!", k_Tomato } }); m_Click = 0; hero.Play(Move::Dance);
	for (int i = 0; i < 3; ++i) if (i != m_Winner) m_Heroes[i].Play(Chance(0.5f) ? Move::Sad : Move::Wave);
	float next = 0, sweep = 0, wait = 30; bool again = false;
	m_Effects.Ring({ 0, 0, 1.4f }, 3.2f, 0xffd36b, 0.9f); m_Effects.Light({ 0, 2.2f, 3.0f }, 0xffe2a0, 12, 1.4f);
	// The others in the room cannot start again before everybody is back.
	while (!again && (!m_Online || (wait -= Time::GetUnscaledDeltaTime()) > 0)) {
		if ((sweep -= Time::GetDeltaTime()) < 0) { sweep = 1.1f; m_Effects.Beam({ 0, 0, 1.4f }, 0xffd98a, 2.4f, 2.4f, 0.55f); Burst(Fx::Magic, { Rand(-0.9f, 0.9f), 0.4f, 1.4f }, 8); }
		if ((next -= Time::GetDeltaTime()) < 0) { next = Rand(0.5f, 1.1f); Burst(Fx::Confetti, { Rand(-2.4f, 2.4f), Rand(2.4f, 3.4f), Rand(-0.5f, 1.5f) }, 34); if (Chance(0.4f)) Sound(Snd::Poof, 0.25f); }
		again = Took(Ui::Action);
		co_await WaitForNextFrame{};
	}
	Sound(Snd::Click); m_Hud.Actions({}); m_Hud.HideBanner();
}

// ---------------------------------------------------------------------------------------------- presentation

// Weak phones and laptops shed the costly extras first and sharpness last.
void GameDirector::AdaptQuality(float dt) {
	m_FrameTime = Damp(m_FrameTime, std::min(dt, 0.2f), 1.2f, std::min(dt, 0.2f));
	if ((m_Settle -= dt) > 0 || m_QualityDrop >= 3 || m_FrameTime < 1 / 38.0f) return;
	auto* app = Application::GetInstance();
	auto settings = app->GetRequestedGraphicsSettings();
	// Phones in low-power mode show exactly 30 frames whatever is drawn, so less quality would gain nothing.
	const auto capped = [](float time) { return std::abs(time - 1 / 30.0f) < 0.0012f; };
	if (m_QualityDrop == 1 && capped(m_SlowTime) && capped(m_FrameTime)) { app->ApplyGraphicsSettings(m_FullQuality); m_QualityDrop = 3; return; }
	if (m_QualityDrop == 0) { m_FullQuality = settings; m_SlowTime = m_FrameTime; settings.AmbientOcclusion = AmbientOcclusionQualityLevel::Off; settings.SoftShadows = SoftShadowsQualityLevel::Off; settings.AntiAliasing = AntiAliasingMode::Off; }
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
	m_Punch = Damp(m_Punch, 0, 9, dt);
	const float fov = 46.0f + 12.0f * (1 - Smooth(0.5f, 1.2f, aspect)); cam.FieldOfView = fov - 4.5f * m_Punch;
	// Narrow screens step back until the framed width fits.
	const Vec3 back = m_Pos - m_Look; const float dist = glm::length(back), need = m_Half * (aspect < 0.95f ? 0.95f : 1.0f) / (std::tan(glm::radians(fov * 0.5f)) * aspect);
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
		m_DoorLights[&d - m_Doors.data()].GetComponent<PointLightComponent>().Intensity = 11 * std::clamp(d.Angle / 80, 0.0f, 1.0f) * (1 + 0.12f * Sin(m_Clock * 0.7f));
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
		if (Chance(dt * 45)) Burst(Fx::Magic, p, 1);
		auto& t = T(s.Root); t.Position = p; t.Rotation = { 0, s.Age * 400, 12 * Sin(s.Age) }; t.Scale = Vec3(0.55f * std::max(0.02f, BackOut(s.Age * 2.5f)));
		if (s.Age > 1.27f) {
			const int player = s.Player; s.Root.Destroy(); m_Stars.erase(m_Stars.begin() + static_cast<std::ptrdiff_t>(i));
			m_Players[player].Fame = std::min(k_GoalFame, m_Players[player].Fame + 1); Refresh();
			Sound(Snd::Star, 0.9f); Burst(Fx::Magic, to, 36); m_Effects.Ring(m_Heroes[player].Position, 1.5f, 0xffd36b, 0.55f); m_Effects.Light(to + Vec3(0, 0, 0.8f), 0xffd36b, 8, 0.5f); m_Heroes[player].Play(Move::Cheer, 1.2f); m_Hud.Popup(to, "+1 Stern", k_Mustard, 62);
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

void GameDirector::UpdateTime(float real) {
	m_HitStop -= real; if (m_HitStop <= 0) m_SlowMo -= real;
	// A page that fell behind the others (a sleeping tab, a slow phone) hurries until it has caught up.
	const int behind = m_Online && m_InMatch ? Net::Count() - m_Decision : 0;
	const float pace = (m_Fast ? 2.0f : 1.0f) * (behind >= 2 ? 4.0f : behind == 1 ? 1.5f : 1.0f);
	Time::SetTimeScale(m_HitStop > 0 ? 0.04f : m_SlowMo > 0 ? 0.35f * pace : pace);
}

void GameDirector::Update() {
	const float dt = std::min(Time::GetDeltaTime(), 0.05f * Time::GetTimeScale()), real = std::min(Time::GetUnscaledDeltaTime(), 0.05f);
	m_Clock += dt;
	AdaptQuality(Time::GetUnscaledDeltaTime()); UpdateTime(real);
	m_Hud.Update(real);
	const int click = m_Hud.Clicked();
	if (click && !m_MusicOn) {
		// Browsers only allow sound after the first click.
		m_MusicOn = true; auto& a = GetOrAddComponent<AudioSourceComponent>(); a.SetAudioHandle(AudioManager::LoadAudioByUUID(Snd::Music), UUID(Snd::Music)); a.SetLoop(true); a.SetVolume(m_Muted ? 0.0f : 0.30f); a.Play();
	}
	if (click == Ui::Speed) { m_Fast = !m_Fast; m_Hud.SetSpeed(m_Fast); Sound(Snd::Click); }
	else if (click == Ui::Mute) { m_Muted = !m_Muted; m_Hud.SetMuted(m_Muted); if (auto* a = TryGetComponent<AudioSourceComponent>()) a->SetVolume(m_Muted ? 0.0f : 0.30f); }
	else if (click == Ui::Leave) { Sound(Snd::Click); if (m_LeaveArmed > 0) { m_LeaveArmed = 0; Abort(); } else m_LeaveArmed = 3; }
	else if (click) m_Click = click;
	m_LeaveArmed -= real; m_Hud.SetLeave(m_InMatch, m_LeaveArmed > 0);

	const Vec3 focus = m_LookFixed ? (m_Monster.Alive() ? m_Monster.Center() : m_LookAt) : m_Pos;
	for (int i = 0; i < 3; ++i) {
		auto& h = m_Heroes[i];
		h.LookAt(m_LookFixed || i == m_Current ? focus : m_Heroes[m_Current].HeadPoint());
		h.Update(dt);
		if (h.Hopped) { m_Effects.Ring(h.Position, 1.1f, 0xe8d6c0, 0.4f); Burst(Fx::Dust, h.Position, 8); Sound(Snd::Step, 0.5f); }
		if (h.Stepped && m_Clock - m_LastStep > 0.09f) { m_LastStep = m_Clock; Sound(Snd::Step, 0.28f); Burst(Fx::Dust, h.Position + Vec3(0, 0.05f, 0), 2); }
	}
	m_Monster.LookAt(m_Fight.Active ? m_Heroes[m_Fight.Hero].HeadPoint() : m_Pos);
	m_Monster.Update(dt);
	if (m_Monster.Landed) { const bool heavy = m_Monster.Kind() >= 6; Sound(heavy ? Snd::Boom : Snd::Step, heavy ? 0.5f : 0.6f); Shake(heavy ? 0.16f : 0.04f); Burst(Fx::Dust, m_Monster.Position, heavy ? 12 : 5); if (heavy) m_Effects.Ring(m_Monster.Position, 1.9f, 0xe8d6c0, 0.45f); }
	// The turning ring under whoever is on.
	m_MarkerShow = Damp(m_MarkerShow, m_InMatch && m_Winner < 0 && m_Current >= 0 ? 1.0f : 0.0f, 6, dt);
	{ constexpr uint32_t colours[3] = { 0xffb84a, 0x7fb4ff, 0x8fdc7a }; auto& t = T(m_Marker); const Vec3 at = m_Heroes[std::max(0, m_Current)].Position; t.Position = { at.x, 0.03f, at.z }; t.Scale = Vec3(std::max(0.01f, 1.75f * m_MarkerShow * (1 + 0.04f * Sin(m_Clock * 0.8f)))); m_Marker.GetComponent<MeshRendererComponent>().Color = Hex(colours[std::max(0, m_Current)], 0.75f * m_MarkerShow); }
	m_Effects.Update(dt); UpdateDoors(dt); UpdateDice(dt); UpdateStars(dt); UpdateExtras(dt); UpdateCamera(real);
}

#ifdef KELLER_DEV
// Development only: puts one figure in front of the camera, chosen by the page through window.kShow.
Coroutine GameDirector::Showroom() {
	const auto value = [](int i) { return EM_ASM_INT({ return window.kShow[$0] || 0; }, i); };
	int kind = -1, act = -1, gear = -1; m_Hud.ShowTitle(false);
	for (;;) {
		if (kind != value(0)) {
			kind = value(0); act = -1; m_Monster.Despawn();
			for (int i = 0; i < 3; ++i) { m_Heroes[i].Position = { i == kind ? 0.0f : 60.0f, 0, 0.6f }; m_Heroes[i].WalkTo(m_Heroes[i].Position, 1, 0); }
			if (kind >= 10) { m_Monster.Yaw = 0; m_Monster.Spawn(*GetScene(), kind - 10, { 0, 0, 0.6f }); }
		}
		const float yaw = static_cast<float>(value(2)), far = kind >= 10 ? 4.4f : 3.3f;
		m_Monster.Face(m_Monster.Position + Vec3(std::sin(glm::radians(yaw)), 0, std::cos(glm::radians(yaw)))); if (kind < 3) m_Heroes[kind].FaceYaw(yaw);
		if (value(4)) Overview(); else Camera({ 0, 1.5f, 0.6f + far }, { 0, kind >= 10 ? 1.1f : 1.0f, 0.6f }, 1.0f, 30);
		if (kind < 3 && gear != value(3)) { gear = value(3); for (int slot = 0; slot < 3; ++slot) m_Heroes[kind].Equip(slot, gear); }
		if (act != value(1)) { act = value(1); if (kind >= 10) m_Monster.Play(static_cast<Act>(act)); else m_Heroes[kind].Play(static_cast<Move>(act)); }
		EveryoneLook(m_Pos); m_Current = std::min(kind, 2);
		co_await WaitForNextFrame{};
	}
}
#endif
