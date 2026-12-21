#pragma once
#include "Panels.hpp"
#include "Inspector/CurveEncoding.hpp"
#include <algorithm>
#include <cmath>

namespace Funke::UIEditor {
	struct InspectorCurve {
		Key Id;
		Curve Data;
		std::function<bool()> Valid;
		std::function<const std::string&()> Read;
		std::string LastValue;
		std::function<void(const std::string&)> Save;
		float Width = 260, Low = 0, High = 1;
		int Selected = 0, Drag = -1;
		static constexpr float Height = 162;
		inline static std::optional<Curve> Clipboard;

		void Fit() {
			Low = 0;
			High = 1;
			for (const auto& k : Data.Keys) {
				Low = std::min({ Low, k.Pos.y, k.Pos.y + k.InTangent.y, k.Pos.y + k.OutTangent.y });
				High = std::max({ High, k.Pos.y, k.Pos.y + k.InTangent.y, k.Pos.y + k.OutTangent.y });
			}
			const float pad = (High - Low) * .15f;
			High += pad;
			Low -= pad;
		}

		void Open(std::function<const std::string&()> read, std::function<bool()> valid, std::function<void(const std::string&)> save) {
			Read = std::move(read);
			LastValue = Read();
			Data = CurveEncoding::DecodeCurve(LastValue);
			Valid = std::move(valid);
			Save = std::move(save);
			Selected = 0;
			Drag = -1;
			Fit();
		}

		void Update(UI::Document& doc, ShellHost& host) {
			if (!Valid) return;
			if (!Valid()) { Valid = {}; host.Invalidate(); return; }
			// Undo or a script may replace the curve while the graph is open.
			const auto& current = Read();
			if (current != LastValue) {
				LastValue = current;
				Data = CurveEncoding::DecodeCurve(current);
				Drag = -1;
				Selected = std::min(Selected, int(Data.Keys.size()) - 1);
				Fit();
				host.Invalidate();
			}
			UI::Rect b;
			if (doc.GetBounds(Id, b) && b.Width > 32 && Width != b.Width) { Width = b.Width; host.Invalidate(); }
		}

		Vec2 Pixel(Vec2 p) const { return { 10 + p.x * (Width - 20), Height * (High - p.y) / (High - Low) }; }
		Vec2 Point(int i, int handle) const {
			const auto& k = Data.Keys[size_t(i)];
			const auto offset = handle == 1 ? k.InTangent : handle == 2 ? k.OutTangent : Vec2{ 0, 0 };
			return Pixel({ k.Pos.x + offset.x, k.Pos.y + offset.y });
		}

		void Build(UI::WidgetTree& tree, Key parent, ShellHost& host) {
			if (!Valid || !Valid()) return;
			const auto& p = host.Palette();
			auto box = MakeWidget(Id, parent, UI::Kind::Stack);
			box.Height = Height;
			box.Options = UI::PointerEvents | UI::ClipChildren;
			box.Background = p.Surface;
			tree.Add(box);
			std::string graph, handles, points;
			auto mark = [](std::string& path, char op, Vec2 pos) {
				char buffer[64];
				std::snprintf(buffer, sizeof buffer, "%c%.2f %.2f", op, pos.x, pos.y);
				path += buffer;
			};
			for (int i = 0; i <= 160; ++i) {
				float t = i / 160.f;
				mark(graph, i ? 'L' : 'M', Pixel({ t, Data.Evaluate(t) }));
			}
			for (int i = 0; i < int(Data.Keys.size()); ++i) {
				const auto a = Point(i, 0);
				mark(points, 'M', { a.x - 3, a.y }); mark(points, 'L', { a.x + 3, a.y });
				if (i != Selected) continue;
				for (int h : { 1, 2 }) {
					if ((i == 0 && h == 1) || (i + 1 == int(Data.Keys.size()) && h == 2)) continue;
					const auto b = Point(i, h);
					mark(handles, 'M', a); mark(handles, 'L', b);
					mark(points, 'M', { b.x - 2, b.y }); mark(points, 'L', { b.x + 2, b.y });
				}
			}
			auto draw = [&](Key id, const std::string& path, float thickness, uint32_t color) {
				auto w = MakeWidget(id, Id, UI::Kind::Path);
				w.BorderColor = color;
				w.BorderWidth = thickness;
				w.Options = UI::ExcludeSemantics;
				tree.Add(w, path);
			};
			draw(Id + 1, graph, 2, p.Accent);
			draw(Id + 2, handles, 1, p.MutedText);
			draw(Id + 3, points, 6, p.Text);
			auto bar = MakeWidget(Id + 4, parent, UI::Kind::Row);
			bar.Height = 27;
			bar.Gap = 3;
			tree.Add(bar);
			Key key = Id + 5;
			for (auto label : { "Add", "Delete", "Copy", "Paste", "Reset", "Done" }) {
				auto b = MakeWidget(key++, bar.Id, UI::Kind::Button);
				b.Foreground = p.Text;
				b.Background = p.Surface;
				b.FontSize = 12;
				b.Radius = 4;
				if ((b.Id == Id + 6 && (Selected <= 0 || Selected + 1 >= int(Data.Keys.size()))) || (b.Id == Id + 8 && !Clipboard)) b.Options |= UI::Disabled;
				tree.Add(b, label);
			}
		}

		bool Handle(UI::Document& doc, const UI::Event& e, ShellHost& host) {
			if (e.Id < Id || e.Id > Id + 10 || !Valid || !Valid()) return false;
			auto& keys = Data.Keys;
			if (e.Id == Id && e.Type == UI::EventType::PointerDown && doc.ClaimPointer(Id)) {
				UI::Rect b;
				if (!doc.GetBounds(Id, b)) return true;
				float nearest = 14;
				int target = Selected;
				Drag = -1;
				for (int i = 0; i < int(keys.size()); ++i) for (int h = 0; h <= (i == Selected ? 2 : 0); ++h) {
					const auto pos = Point(i, h);
					const float d = std::hypot(e.X - b.X - pos.x, e.Y - b.Y - pos.y);
					if (d < nearest) { nearest = d; target = i; Drag = h; }
				}
				Selected = target;
			} else if (Drag >= 0 && e.Type == UI::EventType::PointerMove) {
				UI::Rect b;
				if (!doc.GetBounds(Id, b)) return true;
				const float x = (e.X - b.X - 10) / (Width - 20);
				const float y = High - (e.Y - b.Y) * (High - Low) / Height;
				auto& k = keys[Selected];
				if (!Drag) {
					if (Selected && Selected + 1 < int(keys.size())) k.Pos.x = std::clamp(x, keys[Selected - 1].Pos.x, keys[Selected + 1].Pos.x);
					k.Pos.y = y;
				} else if (Drag == 1) k.InTangent = { std::min(0.f, x - k.Pos.x), y - k.Pos.y };
				else k.OutTangent = { std::max(0.f, x - k.Pos.x), y - k.Pos.y };
			} else if (Drag >= 0 && e.Type == UI::EventType::PointerUp) {
				Drag = -1;
				Save(CurveEncoding::EncodeCurve(Data));
				Fit();
			} else if (e.Type == UI::EventType::Click) {
				if (e.Id == Id + 10) Valid = {};
				else if (e.Id == Id + 7) Clipboard = Data;
				else {
					if (e.Id == Id + 5) {
						const int at = std::min(Selected + 1, int(keys.size()) - 1);
						float t = (keys[at - 1].Pos.x + keys[at].Pos.x) * .5f;
						keys.insert(keys.begin() + at, Curve::Key{ Vec2{ t, Data.Evaluate(t) } });
						Selected = at;
					} else if (e.Id == Id + 6 && Selected > 0 && Selected + 1 < int(keys.size())) keys.erase(keys.begin() + Selected--);
					else if (e.Id == Id + 8 && Clipboard) { Data = *Clipboard; Selected = 0; }
					else if (e.Id == Id + 9) { Data = {}; Selected = 0; }
					else return true;
					Fit();
					Save(CurveEncoding::EncodeCurve(Data));
				}
			}
			host.Invalidate();
			return true;
		}
	};
}
