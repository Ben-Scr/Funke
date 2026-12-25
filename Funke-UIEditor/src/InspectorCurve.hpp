#pragma once
#include "Panels.hpp"
#include "Preferences.hpp"
#include "Gui/UIWindow.hpp"
#include "CurvePlot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <optional>

namespace Funke::UIEditor {
	class InspectorCurve {
	public:
		~InspectorCurve() { Close(); }

		void Close() {
			if (m_Document) UI::CloseWindow(*m_Document);
			m_Document = nullptr;
			m_Read = {};
			m_Save = {};
		}

		using Read = std::function<const std::string*()>;
		using Save = std::function<void(const std::string&)>;

		void Open(std::string title, Read read, Save save, ShellHost& host) {
			if (!read()) return;
			if (!m_Document) {
				UI::WindowOptions options;
				options.Title = "Graph Editor";
				options.Width = 800;
				options.Height = 520;
				options.MinWidth = 500;
				options.MinHeight = 300;
				options.CustomTitleBar = true;
				options.Background = host.Palette().Background;
				m_Document = UI::OpenWindow(options);
				if (!m_Document) { host.ShowStatus("Could not open Graph Editor", StatusTone::Error); return; }
			}
			m_Title = std::move(title);
			m_Asset = !host.Context().SelectedAsset().empty();
			m_Read = std::move(read);
			m_Save = std::move(save);
			m_LastValue = *m_Read();
			m_Plot.Selected = 0;
			m_Plot.Load(m_LastValue);
			m_Rebuild = true;
			UI::GetWindow(*m_Document)->Focus();
			Build(host.Palette());
		}

		// Dev console input for the separate window, in normalized plot coordinates.
		bool Command(std::string_view command) {
			if (!m_Document) return false;
			if (command == "add") return m_Document->Perform(Add, UI::Action::Activate);
			if (command == "done") return m_Document->Perform(Done, UI::Action::Activate);
			const auto space = command.find(' ');
			if (space == std::string_view::npos) return false;
			const auto verb = command.substr(0, space);
			if (verb != "down" && verb != "move" && verb != "up") return false;
			UI::Rect area{};
			float x = 0, y = 0;
			if (!m_Document->GetBounds(Canvas, area) || std::sscanf(std::string(command.substr(space + 1)).c_str(), "%f %f", &x, &y) != 2) return false;
			const auto phase = verb == "down" ? UI::Contact::Begin : verb == "move" ? UI::Contact::Move : UI::Contact::End;
			if (!std::isfinite(x) || !std::isfinite(y)) return false;
			m_Document->Touch(1, phase, area.X + x * area.Width, area.Y + y * area.Height);
			return true;
		}

		void Update(ShellHost& host) {
			if (!m_Document) return;
			auto* window = UI::GetWindow(*m_Document);
			const auto* current = m_Read();
			if (!window || !current || window->TakeCloseRequest()) { Close(); return; }
			if (*current != m_LastValue) {
				m_LastValue = *current;
				m_Plot.Load(m_LastValue);
				m_Rebuild = true;
			}
			if (Preferences::Revision() != m_Style) m_Rebuild = true;
			if (window->IsFocused()) {
				if (window->GetKeyDown(KeyCode::Esc)) {
					if (m_Plot.Drag < 0) { Close(); return; }
					m_Plot.Load(m_LastValue);
					m_Rebuild = true;
				}
				if (m_Plot.Drag < 0) {
					const bool ctrl = window->GetKey(KeyCode::LeftControl) || window->GetKey(KeyCode::RightControl);
					const bool shift = window->GetKey(KeyCode::LeftShift) || window->GetKey(KeyCode::RightShift);
					if (ctrl && (window->GetKeyDown(KeyCode::Z) || window->GetKeyDown(KeyCode::Y))) {
						host.Context().UseAssetHistory(m_Asset);
						host.RunCommand(shift || window->GetKeyDown(KeyCode::Y) ? "redo" : "undo");
						return;
					}
					if (window->GetKeyDown(KeyCode::Delete)) Action(Remove);
				}
			}
			UI::Rect area{};
			m_Document->GetBounds(Canvas, area);
			std::array<UI::Event, 64> events;
			while (const size_t count = m_Document->Poll(events)) {
				for (size_t i = 0; i < count; ++i) {
					const auto& e = events[i];
					if (e.Type == UI::EventType::Click) {
						if (e.Id == Done || e.Id == Dismiss) { Close(); return; }
						Action(e.Id);
					}
					if (e.Id != Canvas || area.Width <= 18 || area.Height <= 0) continue;
					const Vec2 mouse{ e.X - area.X, e.Y - area.Y };
					if (e.Type == UI::EventType::PointerDown && m_Document->ClaimPointer(Canvas)) {
						m_Plot.Begin(mouse, { area.Width, area.Height }, true);
						m_Rebuild = true;
					} else if (e.Type == UI::EventType::PointerMove && m_Plot.Drag >= 0) {
						m_Plot.Move(mouse, { area.Width, area.Height });
						m_Redraw = true;
					} else if (e.Type == UI::EventType::PointerUp && m_Plot.Drag >= 0) {
						m_Plot.Drag = -1;
						if (m_Plot.Changed) Commit();
					}
				}
			}
			if (m_Rebuild) Build(host.Palette());
			if (area.Width > 18 && area.Height > 0 && (m_Redraw || area.Width != m_Size.x || area.Height != m_Size.y))
				Draw(area);
		}

	private:
		enum : Key { Root = 1, Bar, Title, Dismiss, Body, Canvas, Grid, CurveLine, Handles, Points, Active,
			Tools, Add, Remove, Copy, Paste, Reset, Done, CloseIcon };

		void Commit() {
			m_Plot.Fit();
			m_Rebuild = true;
			const auto encoded = CurveEncoding::EncodeCurve(m_Plot.Data);
			if (encoded == m_LastValue || !m_Read()) return;
			m_LastValue = encoded;
			m_Save(encoded);
		}

		void Action(Key key) {
			auto& keys = m_Plot.Data.Keys;
			int& index = m_Plot.Selected;
			if (key == Copy) { m_Clipboard = m_Plot.Data; m_Rebuild = true; return; }
			if (key == Add) {
				m_Plot.Add();
			} else if (key == Remove && index > 0 && index + 1 < int(keys.size())) {
				keys.erase(keys.begin() + index);
				--index;
			} else if (key == Paste && m_Clipboard) {
				m_Plot.Data = *m_Clipboard;
				index = 0;
			} else if (key == Reset) {
				m_Plot.Data = {};
				index = 0;
			} else return;
			Commit();
		}

		void Build(const Kit::Palette& p) {
			using UI::Kind;
			m_Style = Preferences::Revision();
			m_Document->SetTheme(p.ToTheme(), p.Popup, p.Shadow);
			m_Document->SetFlatControls(!p.IsGlass());
			UI::SetScaling(*m_Document, { UI::ScaleMode::Display, float(Preferences::Get().EditorFontZoomPercent) / 100 });
			UI::WidgetTree tree;
			auto root = MakeWidget(Root, 0, Kind::Column);
			root.Background = p.Background;
			tree.Add(root);
			auto bar = MakeWidget(Bar, Root, Kind::Row);
			bar.Height = 32;
			bar.Background = p.Panel;
			tree.Add(bar);
			auto title = MakeLabel(Title, Bar, p.Text, 15);
			title.Padding = 12;
			title.Width = 0;
			title.AlignY = .5f;
			title.Overflow = UI::TextOverflow::Ellipsis;
			tree.Add(title, "Graph Editor   /   " + m_Title);
			auto close = MakeWidget(Dismiss, Bar, Kind::Button);
			close.Options = UI::TitleBarButton;
			close.Width = 40;
			close.BorderWidth = -1;
			close.Background = 1;
			tree.Add(close, {}, "Close");
			Kit::AddIcon(tree, CloseIcon, Dismiss, Kit::Icons::Close, 14, p.Text);
			auto body = MakeWidget(Body, Root, Kind::Column);
			body.Padding = 14;
			body.Gap = 10;
			tree.Add(body);
			auto canvas = MakeWidget(Canvas, Body, Kind::Stack);
			canvas.Options = UI::PointerEvents | UI::ClipChildren;
			canvas.Background = p.Surface;
			canvas.Radius = 4;
			tree.Add(canvas, {}, m_Title);
			auto path = [&](Key id, float width, uint32_t color) {
				auto w = MakeWidget(id, Canvas, Kind::Path);
				w.BorderColor = color;
				w.BorderWidth = width;
				w.Options = UI::ExcludeSemantics;
				tree.Add(w);
			};
			path(Grid, 1, (p.MutedText & 0xffffff00u) | 48);
			path(CurveLine, 2, p.Accent);
			path(Handles, 1, p.MutedText);
			path(Points, 6, p.Text);
			path(Active, 9, p.Accent);
			auto tools = MakeWidget(Tools, Body, Kind::Row);
			tools.Height = 32;
			tools.Gap = 6;
			tree.Add(tools);
			auto button = [&](Key id, const char* text, bool disabled = false) {
				auto b = MakeWidget(id, Tools, Kind::Button);
				b.Foreground = id == Done ? 0xffffffffu : p.Text;
				b.Background = id == Done ? p.Accent : p.Surface;
				b.FontSize = 14;
				b.Radius = 4;
				b.BorderWidth = -1;
				if (disabled) b.Options |= UI::Disabled;
				tree.Add(b, text);
			};
			button(Add, "Add");
			button(Remove, "Delete", m_Plot.Selected <= 0 || m_Plot.Selected + 1 >= int(m_Plot.Data.Keys.size()));
			button(Copy, "Copy");
			button(Paste, "Paste", !m_Clipboard);
			button(Reset, "Reset");
			button(Done, "Done");
			Preferences::ApplyEditorFont(tree);
			tree.Submit(*m_Document);
			m_Rebuild = false;
			m_Redraw = true;
		}

		void Draw(UI::Rect area) {
			m_Size = { area.Width, area.Height };
			std::string grid, handles, points, active;
			auto line = [](std::string& path, Vec2 a, Vec2 b) {
				CurvePlot::Mark(path, 'M', a);
				CurvePlot::Mark(path, 'L', b);
			};
			for (int i = 0; i <= 10; ++i) {
				const float x = 9 + (area.Width - 18) * i / 10;
				line(grid, { x, 0 }, { x, area.Height });
			}
			for (int i = 1; i < 8; ++i) {
				const float y = area.Height * i / 8;
				line(grid, { 0, y }, { area.Width, y });
			}
			const auto& keys = m_Plot.Data.Keys;
			for (int i = 0; i < int(keys.size()); ++i) {
				const auto& k = keys[i];
				const auto a = m_Plot.Pixel(k.Pos, m_Size);
				line(i == m_Plot.Selected ? active : points, { a.x - 1, a.y }, { a.x + 1, a.y });
				if (i != m_Plot.Selected) continue;
				auto handle = [&](Vec2 offset) {
					const auto b = m_Plot.Pixel(k.Pos + offset, m_Size);
					line(handles, a, b);
					line(points, { b.x - 1, b.y }, { b.x + 1, b.y });
				};
				if (i > 0) handle(k.InTangent);
				if (i + 1 < int(keys.size())) handle(k.OutTangent);
			}
			m_Document->SetText(Grid, grid);
			m_Document->SetText(CurveLine, m_Plot.Path(m_Size, false));
			m_Document->SetText(Handles, handles);
			m_Document->SetText(Points, points);
			m_Document->SetText(Active, active);
			m_Redraw = false;
		}

		UI::Document* m_Document = nullptr;
		CurvePlot m_Plot;
		std::optional<Curve> m_Clipboard;
		Read m_Read;
		Save m_Save;
		std::string m_Title, m_LastValue;
		Vec2 m_Size{};
		uint64_t m_Style = 0;
		bool m_Rebuild = false, m_Redraw = false, m_Asset = false;
	};
}
