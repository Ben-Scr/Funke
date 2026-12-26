#include <Funke/Scripting.hpp>
#include "Graphics/TextureManager.hpp"
#include "Hud.hpp"

namespace Keller {
	namespace {
		constexpr uint32_t k_Ink = 0x1d1426, k_Cream = 0xfbefd5, k_Mustard = 0xf2b134, k_Plum = 0x3d2750;
		const Vec2 k_Mid{ 0.5f, 0.5f }, k_Top{ 0.5f, 1.0f }, k_Bottom{ 0.5f, 0.0f };
		const char* const k_HeroNames[3] = { "Pola Pfanne", "Ede Eimer", "Mox Moos" };
		const char* const k_HeroLines[3] = {
			"Kellerköchin. Brät alles, was nicht rechtzeitig wegläuft.",
			"Hausmeister a. D. Der Eimer bleibt auf. Immer.",
			"Pilzgnom mit Wischmopp. Wohnt hier. Leider.",
		};
	}

	Entity Hud::Rect(Entity parent, const Vec2& anchor, const Vec2& pos, const Vec2& size, const Vec2& pivot) {
		Entity e = m_Scene->CreateEmptyEntity();
		e.AddComponent<RectTransform2DComponent>();
		if (parent != Entity::Null) e.SetParent(parent);
		auto& r = e.GetComponent<RectTransform2DComponent>();
		r.AnchorMin = anchor; r.AnchorMax = anchor; r.Pivot = pivot; r.AnchoredPosition = pos; r.SizeDelta = size;
		return e;
	}
	Entity Hud::Img(Entity parent, uint64_t tex, const Vec2& anchor, const Vec2& pos, const Vec2& size, int order, const Color& color, float border, float borderScale) {
		Entity e = Rect(parent, anchor, pos, size);
		auto& i = e.AddComponent<ImageComponent>();
		i.TextureAssetId = UUID(tex); i.TextureHandle = TextureManager::LoadTextureByUUID(tex, Filter::Bilinear);
		i.Color = color; i.SortingOrder = static_cast<int16_t>(order);
		if (border > 0) { i.Type = ImageType::Sliced; i.BorderLeft = i.BorderRight = i.BorderTop = i.BorderBottom = border; i.BorderScale = borderScale; }
		return e;
	}
	Entity Hud::Txt(Entity parent, const std::string& text, const Vec2& anchor, const Vec2& pos, const Vec2& size, float font, int order, const Color& color, TextAlignment align) {
		Entity e = Rect(parent, anchor, pos, size);
		auto& t = e.AddComponent<TextRendererComponent>();
		t.Text = text; t.FontAssetId = UUID(FontId::LilitaOne); t.FontSize = font; t.Color = color; t.HAlign = align; t.VAlign = TextVerticalAlignment::Middle;
		t.SortingOrder = static_cast<int16_t>(order);
		return e;
	}
	void Hud::SetText(Entity e, const std::string& text) { auto& t = e.GetComponent<TextRendererComponent>(); if (t.Text != text) t.Text = text; }
	void Hud::Show(Entity e, bool on) { if (e.HasComponent<DisabledTag>() == on) e.SetEnabled(on); }
	void Hud::Place(Entity e, const Vec2& pos, float scale, float rot) {
		auto& r = e.GetComponent<RectTransform2DComponent>();
		r.AnchoredPosition = pos; r.LocalScale = Vec2(std::max(0.001f, scale), std::max(0.001f, scale)); r.LocalRotation = rot;
	}

	void Hud::SetImage(Entity e, uint64_t tex) { auto& img = e.GetComponent<ImageComponent>(); if (img.TextureAssetId == UUID(tex)) return; img.TextureAssetId = UUID(tex); img.TextureHandle = TextureManager::LoadTextureByUUID(tex, Filter::Bilinear); }

	Hud::Btn Hud::MakeButton(const std::string& text, int id, const Vec2& anchor, const Vec2& size, uint32_t colour, float font, int order) {
		Btn b; b.Id = id;
		b.Root = Img(Entity::Null, Tex::Button, anchor, { 0, 0 }, size, order, Hex(colour), 30, 0.7f);
		b.Root.AddComponent<InteractableComponent>();
		b.Label = Txt(b.Root, text, k_Mid, { 0, 4 }, size, font, order + 1, Hex(0xffffff));
		auto& t = b.Label.GetComponent<TextRendererComponent>(); t.OutlineWidth = 2; t.OutlineColor = Hex(k_Ink);
		b.Root.SetEnabled(false);
		return b;
	}

	void Hud::Build(Scene& scene, Entity camera) {
		m_Scene = &scene; m_Camera = camera;
		for (int i = 0; i < 3; ++i) {
			auto& p = m_Players[i];
			p.Root = Rect(Entity::Null, k_Top, { -298.0f + 298 * i, 200 }, { 288, 112 });
			p.Edge = Img(p.Root, Tex::Panel, k_Mid, { 0, 0 }, { 300, 124 }, 9, Hex(k_Mustard, 0), 20, 1);
			p.Frame = Img(p.Root, Tex::Panel, k_Mid, { 0, 0 }, { 288, 112 }, 10, Hex(k_Plum), 20, 1);
			p.Face = Img(p.Root, Tex::Pola, k_Mid, { -92, 4 }, { 104, 104 }, 12, Hex(0xffffff));
			p.Name = Txt(p.Root, "", k_Mid, { 48, 30 }, { 180, 30 }, 25, 13, Hex(k_Cream), TextAlignment::Left);
			for (int s = 0; s < 8; ++s) p.Stars[s] = Img(p.Root, Tex::StarOff, k_Mid, { -28.0f + 22 * s, 1 }, { 24, 24 }, 13, Hex(0xffffff));
			p.Info = Txt(p.Root, "", k_Mid, { 48, -30 }, { 180, 28 }, 21, 13, Hex(k_Mustard), TextAlignment::Left);
		}
		m_Banner = Img(Entity::Null, Tex::Panel, k_Top, { 0, -180 }, { 640, 104 }, 20, Hex(k_Ink, 0.93f), 20, 1);
		m_BannerTitle = Txt(m_Banner, "", k_Mid, { 0, 18 }, { 620, 50 }, 42, 21, Hex(k_Cream));
		m_BannerSub = Txt(m_Banner, "", k_Mid, { 0, -24 }, { 620, 34 }, 23, 21, Hex(0xcbb8dc));
		for (int i = 0; i < 2; ++i) {
			m_FightRoot[i] = Img(Entity::Null, Tex::Panel, k_Top, { i ? 226.0f : -226.0f, -318 }, { 330, 150 }, 20, Hex(i ? 0x7c2b33 : 0x1f6660, 0.95f), 20, 1);
			m_FightName[i] = Txt(m_FightRoot[i], "", k_Mid, { 0, 53 }, { 320, 30 }, 23, 21, Hex(k_Cream));
			m_FightTotal[i] = Txt(m_FightRoot[i], "0", k_Mid, { 0, 4 }, { 200, 80 }, 78, 21, Hex(0xffffff));
			auto& t = m_FightTotal[i].GetComponent<TextRendererComponent>(); t.OutlineWidth = 3; t.OutlineColor = Hex(k_Ink);
			m_FightDetail[i] = Txt(m_FightRoot[i], "", k_Mid, { 0, -54 }, { 320, 26 }, 19, 21, Hex(k_Cream));
		}
		for (int i = 0; i < 3; ++i) {
			m_Doors[i] = MakeButton("", Ui::Door + i, k_Mid, { 190, 84 }, 0x4b7f52, 24, 14);
			for (int l = 0; l < 3; ++l) m_Lamps[i][l] = Img(m_Doors[i].Root, Tex::Lamp, k_Mid, { -44.0f + 44 * l, 6 }, { 38, 50 }, 15, Hex(0xffffff));
			m_Actions[i] = MakeButton("", Ui::Action + i, k_Bottom, { 264, 88 }, 0xe2533a, 31, 40);
			m_Heroes[i] = MakeButton("", Ui::Hero + i, k_Bottom, { 190, 190 }, k_Plum, 24, 40);
			const uint64_t faces[3] = { Tex::Pola, Tex::Ede, Tex::Mox };
			Img(m_Heroes[i].Root, faces[i], k_Mid, { 0, 8 }, { 160, 160 }, 41, Hex(0xffffff));
		}
		for (int i = 0; i < 6; ++i) {
			auto& c = m_Cards[i]; c.Id = Ui::Card + i;
			c.Root = Img(Entity::Null, CardTex::Back, k_Bottom, { 0, -200 }, { 150, 208 }, 30 + i, Hex(0xffffff));
			c.Root.AddComponent<InteractableComponent>(); c.Label = Entity::Null; c.Root.SetEnabled(false);
		}
		m_Speed = MakeButton("1x", Ui::Speed, { 0, 0 }, { 84, 70 }, k_Plum, 27, 44);
		m_Mute = MakeButton("", Ui::Mute, { 1, 0 }, { 84, 70 }, k_Plum, 24, 44);
		m_SoundIcon = Img(m_Mute.Root, Tex::SoundOn, k_Mid, { 0, 4 }, { 46, 46 }, 45, Hex(0xffffff));
		m_Leave = MakeButton("Raus", Ui::Leave, { 0, 0 }, { 118, 70 }, k_Plum, 24, 44);
		m_Vs = Txt(Entity::Null, "VS", k_Top, { 0, -318 }, { 300, 160 }, 120, 23, Hex(k_Mustard)); { auto& t = m_Vs.GetComponent<TextRendererComponent>(); t.OutlineWidth = 5; t.OutlineColor = Hex(k_Ink); } m_Vs.SetEnabled(false);
		m_TimerBack = Img(Entity::Null, Tex::Panel, k_Bottom, { 0, 350 }, { 420, 26 }, 40, Hex(k_Ink, 0.9f), 20, 0.5f);
		m_TimerFill = Img(m_TimerBack, Tex::Panel, k_Mid, { 0, 0 }, { 410, 16 }, 41, Hex(k_Mustard), 20, 0.35f);
		m_TimerBack.SetEnabled(false);
		for (size_t i = 0; i < m_Floats.size(); ++i) {
			auto& f = m_Floats[i]; f.Speech = i >= 10;
			f.Root = f.Speech ? Img(Entity::Null, Tex::Panel, k_Mid, { 0, 0 }, { 260, 62 }, 24, Hex(k_Cream), 20, 0.8f) : Rect(Entity::Null, k_Mid, { 0, 0 }, { 400, 90 });
			f.Text = Txt(f.Root, "", k_Mid, { 0, 0 }, { 700, 80 }, f.Speech ? 25.0f : 54.0f, 26, Hex(f.Speech ? k_Ink : 0xffffff));
			if (!f.Speech) { auto& t = f.Text.GetComponent<TextRendererComponent>(); t.OutlineWidth = 3; t.OutlineColor = Hex(k_Ink); }
			f.Root.SetEnabled(false);
		}
		for (auto& f : m_Flyers) { f.Root = Img(Entity::Null, CardTex::Back, k_Mid, { 0, 0 }, { 260, 360 }, 60, Hex(0xffffff)); f.Root.SetEnabled(false); }
		m_Logo = Img(Entity::Null, Tex::Logo, k_Top, { 0, -150 }, { 720, 240 }, 41, Hex(0xffffff));
		m_TitleBox = Img(Entity::Null, Tex::Panel, k_Bottom, { 0, 156 }, { 850, 128 }, 38, Hex(k_Ink, 0.93f), 20, 1);
		m_HeroName = Txt(m_TitleBox, "", k_Mid, { 0, 38 }, { 830, 40 }, 34, 39, Hex(k_Mustard));
		m_HeroText = Txt(m_TitleBox, "", k_Mid, { 0, 2 }, { 830, 34 }, 25, 39, Hex(k_Cream));
		m_Rules = Txt(m_TitleBox, "Türen eintreten, Viecher verhauen, Kram anziehen. Wer zuerst 8 Sterne hat, gewinnt.", k_Mid, { 0, -36 }, { 830, 30 }, 21, 39, Hex(0xcbb8dc));
		for (Entity e : std::initializer_list<Ref>{ m_Logo, m_TitleBox, m_Banner, m_FightRoot[0], m_FightRoot[1] }) e.SetEnabled(false);
	}

	Vec2 Hud::Project(const Vec3& world, bool* visible) const {
		Entity cam = m_Camera;
		glm::vec3 out(0.0f);
		const auto* vp = Window::GetMainViewport();
		const glm::vec2 size(static_cast<float>(vp->GetWidth()), static_cast<float>(vp->GetHeight()));
		auto& t = cam.GetComponent<Transform3DComponent>();
		const glm::mat4 m = glm::translate(glm::mat4(1.0f), t.Position) * glm::rotate(glm::mat4(1.0f), glm::radians(t.Rotation.y), glm::vec3(0, 1, 0)) * glm::rotate(glm::mat4(1.0f), glm::radians(t.Rotation.x), glm::vec3(1, 0, 0));
		const bool ok = Camera3DComponent::WorldToScreenPoint(m, cam.GetComponent<Camera3DComponent>(), world, size, out);
		if (visible) *visible = ok;
		return Vec2((out.x / size.x - 0.5f) * m_View.x, (0.5f - out.y / size.y) * m_View.y);
	}

	void Hud::SetPlayer(int i, const std::string& name, uint64_t portrait, bool mine) {
		auto& p = m_Players[i]; p.Mine = mine;
		SetText(p.Name, name);
		int glyphs = 0; for (char c : name) glyphs += (c & 0xC0) != 0x80;
		p.Name.GetComponent<TextRendererComponent>().FontSize = std::min(25.0f, 315.0f / std::max(1, glyphs));
		auto& img = p.Face.GetComponent<ImageComponent>(); img.TextureAssetId = UUID(portrait); img.TextureHandle = TextureManager::LoadTextureByUUID(portrait, Filter::Bilinear);
		p.Fame = -1;
	}
	void Hud::SetStats(int i, int fame, int strength, int cards) {
		auto& p = m_Players[i];
		if (p.Fame != fame) {
			for (int s = 0; s < 8; ++s) { auto& img = p.Stars[s].GetComponent<ImageComponent>(); const uint64_t id = s < fame ? Tex::Star : Tex::StarOff; img.TextureAssetId = UUID(id); img.TextureHandle = TextureManager::LoadTextureByUUID(id, Filter::Bilinear); }
			if (p.Fame >= 0) p.Pop = 0;
			p.Fame = fame;
		}
		SetText(p.Info, "Kraft " + std::to_string(strength) + "   Karten " + std::to_string(cards));
	}
	void Hud::Banner(const std::string& title, const std::string& sub, uint32_t colour) {
		SetText(m_BannerTitle, title); SetText(m_BannerSub, sub); m_BannerTitle.GetComponent<TextRendererComponent>().Color = Hex(colour);
		m_BannerTitle.GetComponent<RectTransform2DComponent>().AnchoredPosition.y = sub.empty() ? 0.0f : 18.0f;
		m_BannerOn = true; m_BannerPop = 0;
	}
	void Hud::ShowDoors(const std::array<int, 3>& danger, const std::array<Vec3, 3>& where) {
		m_DoorsOn = true; m_DoorAt = where;
		constexpr uint32_t colours[3] = { 0x3f8f5a, 0xc98a22, 0xb5303c };
		for (int i = 0; i < 3; ++i) {
			m_Doors[i].Root.GetComponent<ImageComponent>().Color = Hex(colours[danger[i] - 1]);
			for (int l = 0; l < 3; ++l) m_Lamps[i][l].GetComponent<ImageComponent>().Color = l < danger[i] ? Hex(0xffffff) : Color(0.1f, 0.05f, 0.1f, 0.45f);
		}
	}
	void Hud::SetHand(const std::vector<int>& cards) {
		m_Hand = cards;
		for (size_t i = 0; i < m_Cards.size(); ++i) {
			const bool on = i < cards.size();
			if (on) { auto& img = m_Cards[i].Root.GetComponent<ImageComponent>(); const uint64_t id = k_Cards[cards[i]].Texture; img.TextureAssetId = UUID(id); img.TextureHandle = TextureManager::LoadTextureByUUID(id, Filter::Bilinear); }
			m_Cards[i].On = on;
		}
	}
	void Hud::Actions(const std::vector<std::pair<std::string, uint32_t>>& actions) {
		for (size_t i = 0; i < 3; ++i) {
			m_Actions[i].On = i < actions.size();
			if (!m_Actions[i].On) continue;
			SetText(m_Actions[i].Label, actions[i].first); m_Actions[i].Root.GetComponent<ImageComponent>().Color = Hex(actions[i].second);
			m_Actions[i].Pos.x = (static_cast<float>(i) - (static_cast<float>(actions.size()) - 1) * 0.5f) * 284.0f;
		}
	}
	void Hud::Popup(const Vec3& world, const std::string& text, uint32_t colour, float size) {
		Float* f = &m_Floats[0];
		for (int i = 0; i < 10; ++i) if (m_Floats[i].Age > f->Age) f = &m_Floats[i];
		f->World = world; f->Age = 0; f->Life = 1.5f;
		SetText(f->Text, text); auto& t = f->Text.GetComponent<TextRendererComponent>(); t.Color = Hex(colour); t.FontSize = size;
	}
	void Hud::Say(const Vec3& world, const std::string& text, float seconds) {
		Float* f = &m_Floats[10];
		for (int i = 10; i < 14; ++i) if (m_Floats[i].Age > f->Age) f = &m_Floats[i];
		f->World = world; f->Age = 0; f->Life = seconds; SetText(f->Text, text);
		int glyphs = 0; for (char c : text) glyphs += (c & 0xC0) != 0x80;
		f->Root.GetComponent<RectTransform2DComponent>().SizeDelta.x = 44.0f + glyphs * 12.6f;
	}
	void Hud::FlyCard(int card, const Vec3& from, const Vec3& to, float hold) {
		Flyer* f = &m_Flyers[0];
		for (auto& other : m_Flyers) if (other.Age > f->Age) f = &other;
		// Cards arrive face down and turn over in the middle of the screen; a rival's secret stays one.
		f->From = from; f->To = to; f->Age = 0; f->Hold = hold; f->Card = card; f->Open = false; SetImage(f->Root, CardTex::Back);
	}
	void Hud::SetSpeed(bool fast) { SetText(m_Speed.Label, fast ? "2x" : "1x"); }
	void Hud::SetMuted(bool muted) { SetImage(m_SoundIcon, muted ? Tex::SoundOff : Tex::SoundOn); }
	void Hud::SetLeave(bool on, bool armed) { m_LeaveOn = on; SetText(m_Leave.Label, armed ? "Echt?" : "Raus"); auto& c = m_Leave.Root.GetComponent<ImageComponent>().Color; const float a = c.a; c = Hex(armed ? 0xe2533a : k_Plum); c.a = a; }

	void Hud::Update(float dt) {
		m_Clock += dt; m_Clicked = 0;
		const auto* vp = Window::GetMainViewport();
		const float w = static_cast<float>(std::max(1, vp->GetWidth())), h = static_cast<float>(std::max(1, vp->GetHeight()));
		const float scale = std::min(w / 900.0f, h / 1000.0f);
		m_View = { w / scale, h / scale };
		const bool portrait = Portrait();

		// Buttons: one shared feel for hover, press and appearing.
		auto button = [&](Btn& b, bool on, const Vec2& pos, float grow = 1.0f) {
			b.Show = Damp(b.Show, on ? 1.0f : 0.0f, on ? 13.0f : 22.0f, dt);
			const bool visible = b.Show > 0.02f;
			Show(b.Root, visible);
			if (!visible) return;
			const auto& in = b.Root.GetComponent<InteractableComponent>();
			if (on && in.IsClicked) m_Clicked = b.Id;
			b.Hover = Damp(b.Hover, on && in.IsPressed ? -0.7f : on && in.IsHovered ? 1.0f : 0.0f, 18, dt);
			Place(b.Root, pos, (0.4f + 0.6f * b.Show + 0.07f * b.Hover) * grow, 0.02f * b.Hover);
			auto& c = b.Root.GetComponent<ImageComponent>().Color; c.a = std::min(1.0f, b.Show * 1.4f);
		};

		for (int i = 0; i < 3; ++i) {
			auto& p = m_Players[i];
			p.Slide = Damp(p.Slide, m_PlayersOn ? 1.0f : 0.0f, 6.0f - i, dt); p.Pop = std::min(1.0f, p.Pop + dt * 2);
			const bool active = i == m_Active;
			Place(p.Root, { -298.0f + 298 * i, 80.0f - 148 * p.Slide }, 1.0f + (active ? 0.03f : 0.0f) + 0.12f * std::sin(p.Pop * k_Pi));
			auto& c = p.Frame.GetComponent<ImageComponent>().Color; const Color want = active ? Hex(0x8a4fae) : Hex(k_Plum);
			c.r = Damp(c.r, want.r, 8, dt); c.g = Damp(c.g, want.g, 8, dt); c.b = Damp(c.b, want.b, 8, dt);
			{ auto& e = p.Edge.GetComponent<ImageComponent>().Color; e = active ? Hex(k_Mustard) : Hex(0x7de0d3); e.a = active ? 0.75f + 0.25f * Sin(m_Clock * 0.8f) : p.Mine ? 0.8f : 0.0f; }
			Place(p.Face, { -92, 4 + (active ? 5 * std::abs(Sin(m_Clock * 0.8f)) : 0.0f) }, 1, active ? 0.05f * Sin(m_Clock * 0.8f) : 0.0f);
		}
		m_BannerShow = Damp(m_BannerShow, m_BannerOn ? 1.0f : 0.0f, 14, dt); m_BannerPop = std::min(1.0f, m_BannerPop + dt * 3.4f);
		Show(m_Banner, m_BannerShow > 0.02f);
		Place(m_Banner, { 0, -186 }, m_BannerShow * (0.8f + 0.2f * BackOut(m_BannerPop)), 0.02f * std::sin(m_BannerPop * 2 * k_Pi) * (1 - m_BannerPop));

		m_FightShow = Damp(m_FightShow, m_FightOn ? 1.0f : 0.0f, 11, dt); m_CountDelay -= dt;
		for (int i = 0; i < 2; ++i) {
			Show(m_FightRoot[i], m_FightShow > 0.02f);
			const float side = i ? 1.0f : -1.0f;
			// Wide screens have room beside the banner, which keeps the fighters' heads free.
			const bool wide = m_View.x > 1250;
			Place(m_FightRoot[i], { side * ((wide ? std::min(530.0f, m_View.x * 0.5f - 176) : 226.0f) + 900 * (1 - m_FightShow)), wide ? -206.0f : -322.0f }, 1, side * -0.02f);
			m_FightPop[i] = std::min(1.0f, m_FightPop[i] + dt * 5);
			if (m_Shown[i] < 0) m_Shown[i] = m_Fighters[i].Total;
			if (m_Shown[i] != m_Fighters[i].Total && m_CountDelay <= 0) { m_Shown[i] += m_Shown[i] < m_Fighters[i].Total ? 1 : -1; m_FightPop[i] = 0; if (i) m_CountDelay = 0.07f; }
			SetText(m_FightTotal[i], std::to_string(std::max(0, m_Shown[i]))); SetText(m_FightName[i], m_Fighters[i].Name); SetText(m_FightDetail[i], m_Fighters[i].Detail);
			Place(m_FightTotal[i], { 0, 4 }, 1.0f + 0.28f * std::sin(m_FightPop[i] * k_Pi));
		}
		// "VS" slams in between the two fighters and leaves again.
		m_VsAge += dt; const bool versus = m_VsAge < 1.15f; Show(m_Vs, versus);
		if (versus) { const float in = Smooth(0.12f, 0.34f, m_VsAge), out = Smooth(0.85f, 1.15f, m_VsAge); Place(m_Vs, { 0, -430 }, in <= 0 ? 0 : (2.6f - 1.6f * in + 0.10f * Sin(m_VsAge * 5) * std::exp(-6 * std::max(0.0f, m_VsAge - 0.34f))) * (1 - out), -0.10f + 0.5f * (1 - in)); m_Vs.GetComponent<TextRendererComponent>().Color.a = in * (1 - out); }
		for (int i = 0; i < 3; ++i) { Vec2 at = Project(m_DoorAt[i]) + Vec2(0, 5 * Sin(m_Clock * 0.6f + i * 0.33f)); at.x = std::clamp(at.x, -m_View.x * 0.5f + 118, m_View.x * 0.5f - 118); button(m_Doors[i], m_DoorsOn, at, portrait ? 1.12f : 1.0f); }

		// The hand: a fan that lifts the hovered card.
		m_HandShow = Damp(m_HandShow, m_HandOn ? 1.0f : 0.0f, 9, dt);
		const int count = static_cast<int>(m_Hand.size()); int hovered = -1;
		const float cardScale = portrait ? 1.22f : 1.0f, spread = std::min(124.0f * cardScale, (portrait ? 700.0f : 640.0f) / std::max(1, count));
		for (int i = 0; i < 6; ++i) if (m_Cards[i].On && m_HandShow > 0.5f && !m_Cards[i].Root.HasComponent<DisabledTag>() && m_Cards[i].Root.GetComponent<InteractableComponent>().IsHovered) hovered = i;
		for (int i = 0; i < 6; ++i) {
			auto& c = m_Cards[i];
			Show(c.Root, c.On && m_HandShow > 0.03f);
			if (!c.On || m_HandShow <= 0.03f) { c.Show = 0; c.Pos = { 0, -260 }; continue; }
			const bool playable = m_Playable >> i & 1;
			const float k = i - (count - 1) * 0.5f;
			c.Hover = Damp(c.Hover, hovered == i ? 1.0f : 0.0f, 16, dt);
			const Vec2 want{ k * spread + (hovered >= 0 && hovered != i ? (i < hovered ? -14.0f : 14.0f) : 0.0f), (portrait ? 236.0f : 92.0f) - k * k * 5.0f + (playable ? 14 + 5 * Sin(m_Clock * 0.7f + i * 0.15f) : -12.0f) + (portrait ? 74 : 54) * c.Hover - 420 * (1 - m_HandShow) };
			c.Pos.x = Damp(c.Pos.x, want.x, 13, dt); c.Pos.y = Damp(c.Pos.y, want.y, 13, dt);
			Place(c.Root, c.Pos, cardScale * (1 + (portrait ? 0.34f : 0.24f) * c.Hover), -k * 0.055f * (1 - c.Hover));
			auto& img = c.Root.GetComponent<ImageComponent>(); img.SortingOrder = static_cast<int16_t>(30 + i + (hovered == i ? 12 : 0));
			const float lit = playable || m_Playable == 0 ? 1.0f : 0.48f; img.Color.r = Damp(img.Color.r, lit, 10, dt); img.Color.g = img.Color.r; img.Color.b = img.Color.r;
			if (playable && c.Root.GetComponent<InteractableComponent>().IsClicked) m_Clicked = c.Id;
		}
		const float actionY = m_TitleOn ? (portrait ? 300.0f : 84.0f) : !m_HandOn ? (portrait ? 330.0f : 70.0f) : portrait ? 458.0f : 290.0f;
		const bool stacked = m_TitleOn && !portrait && m_Actions[1].On;
		for (int i = 0; i < 3; ++i) { auto& a = m_Actions[i]; button(a, a.On, stacked ? Vec2(430, i ? 40.0f : 116.0f) : Vec2(m_TitleOn && !portrait ? 440.0f : a.Pos.x, actionY), portrait ? 1.05f : stacked ? 0.84f : 1.0f); }
		const float pad = 58;
		button(m_Speed, m_PlayersOn, { pad, 54 }); button(m_Mute, true, { -pad, 54 }); button(m_Leave, m_LeaveOn, { pad + 112, 54 });
		const bool timed = m_Timer > 0; Show(m_TimerBack, timed);
		if (timed) { Place(m_TimerBack, { 0, actionY + 66 }, 1); auto& r = m_TimerFill.GetComponent<RectTransform2DComponent>(); r.SizeDelta.x = std::max(16.0f, 410 * m_Timer); }

		for (auto& f : m_Floats) {
			f.Age += dt; const bool on = f.Age < f.Life; Show(f.Root, on);
			if (!on) continue;
			const float in = BackOut(f.Age * (f.Speech ? 5.0f : 4.0f)), out = 1 - Smooth(f.Life - 0.3f, f.Life, f.Age);
			Vec2 p = Project(f.World) + Vec2(0, f.Speech ? 24 + 3 * Sin(f.Age) : 95 * (1 - std::exp(-2.4f * f.Age)));
			const float half = f.Speech ? f.Root.GetComponent<RectTransform2DComponent>().SizeDelta.x * 0.5f + 8 : 100.0f;
			p.x = std::clamp(p.x, -m_View.x * 0.5f + half, m_View.x * 0.5f - half);
			p.y = std::min(p.y, m_View.y * 0.5f - (f.Speech ? 290.0f : 170.0f));
			Place(f.Root, p, in * out, f.Speech ? 0.0f : 0.05f * Sin(f.Age * 2) * out);
		}
		for (auto& f : m_Flyers) {
			f.Age += dt; const float total = 0.38f + f.Hold + 0.42f; const bool on = f.Age < total; Show(f.Root, on);
			if (!on) continue;
			const float in = Smooth(0, 0.38f, f.Age), out = Smooth(0.38f + f.Hold, total, f.Age); const Vec2 mid{ 0, portrait ? -40.0f : -30.0f };
			const Vec2 a = Project(f.From), b = Project(f.To); const Vec2 p = glm::mix(glm::mix(a, mid, in), b, out * out);
			Place(f.Root, p + Vec2(0, 90 * in * (1 - in) * 4), (0.12f + 0.98f * in) * (1 - 0.90f * out), 0.5f * (1 - in) + 0.7f * out + 0.03f * Sin(f.Age));
			const float turn = f.Card < 0 ? 0.0f : Smooth(0.20f, 0.52f, f.Age);
			if (turn > 0.5f && !f.Open) { f.Open = true; SetImage(f.Root, k_Cards[f.Card].Texture); }
			f.Root.GetComponent<RectTransform2DComponent>().LocalScale.x *= std::max(0.03f, std::abs(std::cos(turn * k_Pi)));
		}

		m_TitleShow = Damp(m_TitleShow, m_TitleOn ? 1.0f : 0.0f, 7, dt);
		const bool title = m_TitleShow > 0.02f; Show(m_Logo, title); Show(m_TitleBox, title);
		if (title) {
			Place(m_Logo, { 0, (portrait ? -230.0f : -140.0f) + 420 * (1 - m_TitleShow) + 6 * Sin(m_Clock * 0.25f) }, (portrait ? 1.16f : 1.0f) * (1 + 0.012f * Sin(m_Clock * 0.5f)), 0.012f * Sin(m_Clock * 0.17f));
			Place(m_TitleBox, { portrait ? 0.0f : -150.0f, (portrait ? 450.0f : 84.0f) - 700 * (1 - m_TitleShow) }, 1);
			SetText(m_HeroName, k_HeroNames[m_Selected]); SetText(m_HeroText, k_HeroLines[m_Selected]);
		}
		for (int i = 0; i < 3; ++i) {
			button(m_Heroes[i], m_TitleOn, { (i - 1) * (portrait ? 230.0f : 452.0f), (portrait ? 616.0f : 214.0f) + (i == m_Selected ? 10.0f : 0.0f) }, (portrait ? 0.92f : 0.60f) * (i == m_Selected ? 1.12f : 0.94f));
			auto& c = m_Heroes[i].Root.GetComponent<ImageComponent>().Color; const float a = c.a; c = Hex(i == m_Selected ? k_Mustard : k_Plum); c.a = a;
		}

		// Keys mirror the visible choices.
		if (!m_Clicked) {
			const KeyCode digits[6] = { KeyCode::Alpha1, KeyCode::Alpha2, KeyCode::Alpha3, KeyCode::Alpha4, KeyCode::Alpha5, KeyCode::Alpha6 };
			for (int i = 0; i < 6; ++i) if (Input::GetKeyDown(digits[i])) {
				if (m_DoorsOn && i < 3) m_Clicked = Ui::Door + i;
				else if (m_TitleOn && i < 3) m_Clicked = Ui::Hero + i;
				else if (m_Playable >> i & 1) m_Clicked = Ui::Card + i;
			}
			if (Input::GetKeyDown(KeyCode::Space) && m_Actions[0].On) m_Clicked = Ui::Action;
			if (Input::GetKeyDown(KeyCode::Enter) && m_Actions[1].On) m_Clicked = Ui::Action + 1;
		}
	}
}
