#pragma once
#include "Cards.hpp"
#include "Rig.hpp"

namespace Keller {
	/// Ids a click can report. Cards are Card + index in the hand.
	namespace Ui { enum { None = 0, Door = 1, Action = 10, Card = 20, Hero = 30, Speed = 40, Mute = 41, Leave = 42 }; }

	struct FighterView { std::string Name, Detail; int Total = 0; };

	class Hud {
	public:
		void Build(Scene& scene, Entity camera);
		void Update(float dt);
		/// The id clicked this frame, or 0. Keys map to the same ids.
		int Clicked() const { return m_Clicked; }

		void SetPlayer(int slot, const std::string& name, uint64_t portrait, bool mine);
		void SetStats(int slot, int fame, int strength, int cards);
		void SetActive(int slot) { m_Active = slot; }
		void ShowPlayers(bool on) { m_PlayersOn = on; }
		void Banner(const std::string& title, const std::string& sub = "", uint32_t colour = 0xfbefd5);
		void HideBanner() { m_BannerOn = false; }
		void ShowFight(bool on) { if (on && !m_FightOn) m_VsAge = 0; m_FightOn = on; if (on) m_Shown = { -1, -1 }; }
		void SetFighters(const FighterView& hero, const FighterView& monster) { m_Fighters = { hero, monster }; }
		void ShowDoors(const std::array<int, 3>& danger, const std::array<Vec3, 3>& where);
		void HideDoors() { m_DoorsOn = false; }
		void SetHand(const std::vector<int>& cards);
		void SetPlayable(uint32_t mask) { m_Playable = mask; }
		void ShowHand(bool on) { m_HandOn = on; }
		void Actions(const std::vector<std::pair<std::string, uint32_t>>& actions);
		void SetTimer(float fraction) { m_Timer = fraction; }
		void Popup(const Vec3& world, const std::string& text, uint32_t colour, float size = 54);
		void Say(const Vec3& world, const std::string& text, float seconds = 2.0f);
		/// Shows a card large in the middle, then sends it to a world point.
		void FlyCard(int card, const Vec3& from, const Vec3& to, float hold = 0.8f);
		void ShowTitle(bool on) { m_TitleOn = on; }
		void SelectHero(int index) { m_Selected = index; }
		void SetSpeed(bool fast);
		void SetMuted(bool muted);
		void SetLeave(bool on, bool armed);
		Vec2 Project(const Vec3& world, bool* visible = nullptr) const;
		bool Portrait() const { return m_View.y > m_View.x * 1.05f; }

	private:
		struct Btn { Ref Root, Label; int Id = 0; float Hover = 0, Show = 0; bool On = false; Vec2 Pos{ 0.0f, 0.0f }; };
		struct Float { Entity Root = Entity::Null, Text = Entity::Null; Vec3 World{ 0.0f }; float Age = 99, Life = 1; bool Speech = false; };
		struct Flyer { int Card = -1; bool Open = false; Entity Root = Entity::Null; Vec3 From{ 0.0f }, To{ 0.0f }; float Age = 99, Hold = 0.8f; };

		Entity Rect(Entity parent, const Vec2& anchor, const Vec2& pos, const Vec2& size, const Vec2& pivot = Vec2(0.5f, 0.5f));
		Entity Img(Entity parent, uint64_t tex, const Vec2& anchor, const Vec2& pos, const Vec2& size, int order, const Color& color, float border = 0, float borderScale = 1);
		Entity Txt(Entity parent, const std::string& text, const Vec2& anchor, const Vec2& pos, const Vec2& size, float font, int order, const Color& color, TextAlignment align = TextAlignment::Center);
		Btn MakeButton(const std::string& text, int id, const Vec2& anchor, const Vec2& size, uint32_t colour, float font, int order);
		void SetText(Entity e, const std::string& text);
		void Show(Entity e, bool on);
		static void Place(Entity e, const Vec2& pos, float scale, float rot = 0);
		static void SetImage(Entity e, uint64_t tex);

		Scene* m_Scene = nullptr;
		Entity m_Camera = Entity::Null;
		Vec2 m_View{ 900, 1000 };
		int m_Clicked = 0, m_Active = -1, m_Selected = 0;
		float m_Clock = 0, m_Timer = 0;
		bool m_PlayersOn = false, m_BannerOn = false, m_FightOn = false, m_DoorsOn = false, m_HandOn = false, m_TitleOn = false;

		struct PlayerPanel { bool Mine = false; Ref Root, Frame, Edge, Face, Name, Info; std::array<Ref, 8> Stars; int Fame = 0; float Pop = 1, Slide = 0; };
		std::array<PlayerPanel, 3> m_Players;
		Entity m_Banner = Entity::Null, m_BannerTitle = Entity::Null, m_BannerSub = Entity::Null;
		float m_BannerShow = 0, m_BannerPop = 1;
		std::array<Ref, 2> m_FightRoot, m_FightName, m_FightTotal, m_FightDetail;
		std::array<FighterView, 2> m_Fighters;
		std::array<int, 2> m_Shown{ -1, -1 };
		std::array<float, 2> m_FightPop{ 1, 1 };
		float m_FightShow = 0, m_CountDelay = 0;
		std::array<Btn, 3> m_Doors, m_Actions, m_Heroes;
		std::array<std::array<Ref, 3>, 3> m_Lamps;
		std::array<Vec3, 3> m_DoorAt{ Vec3(0.0f), Vec3(0.0f), Vec3(0.0f) };
		std::array<Btn, 6> m_Cards;
		std::vector<int> m_Hand;
		uint32_t m_Playable = 0;
		float m_HandShow = 0;
		Btn m_Speed, m_Mute, m_Leave;
		Entity m_SoundIcon = Entity::Null, m_Vs = Entity::Null;
		float m_VsAge = 99;
		bool m_LeaveOn = false;
		Entity m_TimerBack = Entity::Null, m_TimerFill = Entity::Null;
		std::array<Float, 14> m_Floats;
		std::array<Flyer, 4> m_Flyers;
		Entity m_Title = Entity::Null, m_Logo = Entity::Null, m_TitleBox = Entity::Null, m_HeroText = Entity::Null, m_HeroName = Entity::Null, m_Rules = Entity::Null;
		float m_TitleShow = 0;
	};
}
