#pragma once
#include "InspectorExtras.hpp"
#include "AssetPlacement.hpp"
#include "CurvePlot.hpp"
#include "Gui/ParticleCurveEditing.hpp"
#include <optional>
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include <chrono>
#include <format>

namespace Funke::UIEditor {
	struct ParticleProperties {
		using System2D = ParticleSystem2DComponent;
		using System3D = ParticleSystem3DComponent;
		using Field = Kit::Property;
		using Type = Kit::PropertyType;
		using Clock = std::chrono::steady_clock;

		// Component storage differs, but both emitters use the same authoring data.
		struct Modules {
			bool& ScaleEnabled;
			Curve& Scale;
			bool& ColorEnabled;
			Gradient& Tint;
		};
		static Modules Edit(System2D& ps) {
			auto& p = ps.ParticleSettings;
			return { p.ScaleOverLifetime.Enabled, p.ScaleOverLifetime.Curve, p.ColorOverLifetime.Enabled, p.ColorOverLifetime.Gradient };
		}
		static Modules Edit(System3D& ps) {
			return { ps.ScaleOverLifetimeEnabled, ps.ScaleOverLifetime, ps.ColorOverLifetimeEnabled, ps.ColorOverLifetime };
		}

		int Section = -1, Preview = -1, TextureRow = -1, PlotRow = -1, RampRow = -1;
		uint64_t Texture = 0;
		size_t Burst = 0, Stop = 0;
		bool Alpha = false;
		CurvePlot Plot;
		Gradient Ramp;
		Key Drag = 0, LastClick = 0;
		Clock::time_point ClickTime{};
		Vec2 ClickPoint{};
		float StopOffset = 0;
		bool Moved = false, Snap = false;
		inline static std::optional<Curve> Clipboard;

		size_t StopCount() const { return Alpha ? Ramp.AlphaKeys.size() : Ramp.ColorKeys.size(); }
		void MoveStop(float t) {
			auto move = [&](auto& keys) {
				const float lo = Stop ? keys[Stop - 1].Position : 0;
				const float hi = Stop + 1 < keys.size() ? keys[Stop + 1].Position : 1;
				keys[Stop].Position = std::clamp(t, lo, std::max(lo, hi));
			};
			if (Alpha) move(Ramp.AlphaKeys);
			else move(Ramp.ColorKeys);
		}
		void AddStop(float t, bool alpha) {
			Alpha = alpha;
			auto insert = [&](auto& keys, auto key) {
				const auto it = std::lower_bound(keys.begin(), keys.end(), t, [](const auto& k, float x) { return k.Position < x; });
				Stop = size_t(it - keys.begin());
				keys.insert(it, key);
			};
			if (Alpha) insert(Ramp.AlphaKeys, Gradient::AlphaKey{ t, Ramp.EvaluateAlpha(t) });
			else {
				const auto c = Ramp.EvaluateRGB(t);
				insert(Ramp.ColorKeys, Gradient::ColorKey{ t, c.r, c.g, c.b });
			}
		}
		void DeleteStop() {
			if (StopCount() <= 1 || Stop >= StopCount()) return;
			if (Alpha) Ramp.AlphaKeys.erase(Ramp.AlphaKeys.begin() + Stop);
			else Ramp.ColorKeys.erase(Ramp.ColorKeys.begin() + Stop);
			Stop = std::min(Stop, StopCount() - 1);
		}

		template<class System>
		void Build(System& ps, InspectorExtras& extras, Kit::PropertySection& section, int index, int textureRow) {
			Section = index;
			Drag = 0;
			Preview = PlotRow = RampRow = -1;
			auto add = [&](std::string title, Type type, auto edit) -> Field& {
				return extras.Add(section, std::move(title), type, [edit](Entity& entity, const Field& p) {
					edit(entity.GetComponent<System>(), p);
				});
			};
			if constexpr (std::is_same_v<System, System2D>) {
				Texture = uint64_t(ps.GetTextureAssetId());
				TextureRow = textureRow;
				Preview = int(section.Rows.size());
				extras.Add(section, "Preview", Type::Graph, {}).Tooltip = "Drop a texture here";
			}

			if constexpr (std::is_same_v<System, System3D>) {
				if (ps.Simulation == ParticleSimulation3D::Gpu && !ps.RunsOnGpu())
					extras.Add(section, "GPU Simulation", Type::Label, {}).Text = "Unavailable here: runs on the CPU";
			}

			const auto bursts = ps.GetBursts();
			auto& header = add("Bursts", Type::Label, [this](System& ps, const Field&) {
				Burst = ps.GetBursts().size();
				ps.AddBurst({});
			});
			header.Text = bursts.empty() ? "None" : std::to_string(bursts.size());
			header.ActionLabel = "Add Burst";
			if (!bursts.empty()) {
				Burst = std::min(Burst, bursts.size() - 1);
				if (bursts.size() > 1) {
					auto& selected = extras.Add(section, "Burst", Type::Enum, {});
					extras.Select(Burst);
					for (size_t i = 0; i < bursts.size(); ++i)
						InspectorExtras::Choice(selected, std::format("Burst {}  ({} at {:g} s)", i + 1, bursts[i].Count, bursts[i].Interval), int(i), i == Burst);
				}
				auto& count = add("Count", Type::Int, [i = Burst](System& ps, const Field& p) {
					if (i < ps.GetBursts().size()) ps.GetBursts()[i].Count = uint32_t(std::clamp(double(p.Values[0]), 0., double(INT32_MAX)));
				});
				count.Step = 1;
				count.Values[0] = float(bursts[Burst].Count);
				add("Interval", Type::Float, [i = Burst](System& ps, const Field& p) {
					if (i < ps.GetBursts().size()) ps.GetBursts()[i].Interval = std::max(0.f, p.Values[0]);
				}).Values[0] = bursts[Burst].Interval;
				add("", Type::Label, [i = Burst](System& ps, const Field&) {
					if (i < ps.GetBursts().size()) ps.RemoveBurst(i);
				}).ActionLabel = "Remove Burst";
			}
			auto modules = Edit(ps);
			add("Scale over Lifetime", Type::Bool, [](System& ps, const Field& p) {
				Edit(ps).ScaleEnabled = p.Values[0] != 0;
			}).Values[0] = float(modules.ScaleEnabled);
			if (modules.ScaleEnabled) {
				Plot.Data = modules.Scale;
				if (Plot.Data.Keys.size() < 2) Plot.Data.Keys = Curve::DefaultKeys();
				Plot.Selected = std::clamp(Plot.Selected, 0, int(Plot.Data.Keys.size()) - 1);
				// Keep the scale graph stable at 0..2 with room to grab endpoint handles.
				Plot.Low = -.12f;
				Plot.High = 2.12f;
				PlotRow = int(section.Rows.size());
				add("Scale Curve", Type::Graph, [this](System& ps, const Field&) { Edit(ps).Scale = Plot.Data; })
					.Tooltip = "Drag points or handles. Double-click to add a point. Right-click for options.";
			}
			add("Color over Lifetime", Type::Bool, [](System& ps, const Field& p) {
				Edit(ps).ColorEnabled = p.Values[0] != 0;
			}).Values[0] = float(modules.ColorEnabled);
			if (!modules.ColorEnabled) return;
			Ramp = modules.Tint;
			if (Ramp.ColorKeys.empty()) Ramp.ColorKeys = Gradient::DefaultColorKeys();
			if (Ramp.AlphaKeys.empty()) Ramp.AlphaKeys = Gradient::DefaultAlphaKeys();
			Stop = std::min(Stop, StopCount() - 1);
			RampRow = int(section.Rows.size());
			auto gradient = [&](std::string name, Type type, auto change) -> Field& {
				return add(name, type, [this, change](System& ps, const Field& p) {
					change(p);
					Edit(ps).Tint = Ramp;
				});
			};
			gradient("Gradient", Type::Graph, [](const Field&) {}).Tooltip =
				"Alpha stops above, colors below. Double-click to add, drag to move, right-click for options.";
			if (Alpha) {
				auto& opacity = gradient("Opacity", Type::Slider, [this](const Field& p) { Ramp.AlphaKeys[Stop].Alpha = std::clamp(p.Values[0], 0.f, 1.f); });
				opacity.Max = 1;
				opacity.Values[0] = Ramp.AlphaKeys[Stop].Alpha;
			} else {
				auto& color = gradient("Stop Color", Type::Color, [this](const Field& p) {
					auto& k = Ramp.ColorKeys[Stop];
					k.R = p.Values[0]; k.G = p.Values[1]; k.B = p.Values[2];
				});
				const auto& k = Ramp.ColorKeys[Stop];
				color.Values[0] = k.R; color.Values[1] = k.G; color.Values[2] = k.B; color.Values[3] = 1;
			}
			auto& location = gradient("Location (%)", Type::Float, [this](const Field& p) { MoveStop(p.Values[0] * .01f); });
			location.Max = 100;
			location.Step = .5f;
			location.Values[0] = (Alpha ? Ramp.AlphaKeys[Stop].Position : Ramp.ColorKeys[Stop].Position) * 100;
			auto& remove = gradient("", Type::Label, [this](const Field&) { DeleteStop(); });
			remove.ActionLabel = "Delete Stop";
			remove.ReadOnly = StopCount() <= 1;
		}

		void Draw(UI::WidgetTree& tree, const Kit::PropertyGrid& grid, size_t first, Key id) const {
			using namespace UI;
			if (Section < 0 || !grid.Sections[Section].Expanded) return;
			for (auto& w : tree.MutableNodes().subspan(first)) {
				const auto resize = [&](int row, float h) {
					if (row < 0) return;
					if (w.Id == grid.RowKey(Section, row) || w.Id == grid.EditorKey(Section, row)) w.Height = h;
					if (w.Id == grid.FieldKey(Section, row)) w.Height = h - 2;
				};
				resize(Preview, 98);
				resize(PlotRow, 132);
				if (Preview >= 0 && w.Id == grid.FieldKey(Section, Preview)) {
					w.Options |= DropTarget;
					w.DragGroup = k_AssetDragGroup;
				}
			}
			if (PlotRow >= 0) {
				for (int line = 0; line < 5; ++line) {
					auto w = MakeWidget(id++, grid.FieldKey(Section, PlotRow), Kind::Box);
					w.Height = 1;
					w.AlignY = (.12f + line * .5f) / 2.24f;
					w.Background = (grid.MutedTextColor & 0xffffff00u) | (line == 2 ? 80u : 36u);
					w.Options = ExcludeSemantics;
					tree.Add(w);
				}
			}
			if (Preview >= 0) {
				auto image = MakeWidget(id++, grid.FieldKey(Section, Preview), Texture ? Kind::Image : Kind::Text);
				image.Fit = ImageFit::Contain;
				image.Texture = Texture;
				image.Options = ExcludeSemantics;
				image.Foreground = grid.MutedTextColor;
				image.Align = TextAlign::Center;
				image.FontSize = 14;
				tree.Add(image, Texture ? "" : "Drop texture");
			}
			if (RampRow < 0) return;
			const Key canvas = grid.FieldKey(Section, RampRow);
			auto strip = MakeWidget(id++, canvas, Kind::Row);
			strip.Height = 32;
			strip.AlignY = .5f;
			strip.Padding = 7;
			strip.Options = ExcludeSemantics;
			tree.Add(strip);
			// A segment ends wherever either channel changes its interpolation slope.
			std::vector<float> stops{ 0, 1 };
			for (const auto& k : Ramp.ColorKeys) stops.push_back(k.Position);
			for (const auto& k : Ramp.AlphaKeys) stops.push_back(k.Position);
			std::sort(stops.begin(), stops.end());
			for (size_t i = 1; i < stops.size(); ++i) {
				if (stops[i] <= stops[i - 1]) continue;
				auto band = MakeWidget(id++, strip.Id, Kind::Box);
				band.Weight = stops[i] - stops[i - 1];
				band.Background = Ramp.Evaluate(stops[i - 1]).RGBA32();
				band.BackgroundEnd = std::max(1u, Ramp.Evaluate(stops[i]).RGBA32());
				band.Style = AlphaPreview;
				band.Options = ExcludeSemantics;
				tree.Add(band);
			}
			auto marker = [&](bool alpha, size_t index, float t, Color c) {
				auto w = MakeWidget(id++, canvas, Kind::Box);
				w.Width = w.Height = 14;
				w.AlignX = t;
				w.AlignY = alpha ? .1f : .9f;
				w.Background = c.RGBA32();
				w.BorderColor = alpha == Alpha && index == Stop ? grid.AccentColor : grid.MutedTextColor;
				w.BorderWidth = alpha == Alpha && index == Stop ? 3.f : 1.f;
				w.Radius = 3;
				w.Options = ExcludeSemantics;
				tree.Add(w);
			};
			size_t i = 0;
			for (const auto& a : Ramp.AlphaKeys) marker(true, i++, a.Position, { a.Alpha, a.Alpha, a.Alpha });
			i = 0;
			for (const auto& c : Ramp.ColorKeys) marker(false, i++, c.Position, { c.R, c.G, c.B });
		}

		Vec2 LastSize{};
		void Update(UI::Document& doc, Kit::PropertyGrid& grid) {
			if (PlotRow < 0 || Plot.Selected >= int(Plot.Data.Keys.size())) return;
			UI::Rect b{};
			if (!doc.GetBounds(grid.FieldKey(Section, PlotRow), b) || b.Width <= 18 || b.Height <= 0) return;
			const Vec2 size{ b.Width, b.Height };
			auto& path = grid.Sections[Section].Rows[PlotRow].Text;
			if (!path.empty() && LastSize.x == size.x && LastSize.y == size.y && !Drag) return;
			LastSize = size;
			path = Plot.Path(size, true);
			const auto& k = Plot.Data.Keys[Plot.Selected];
			auto handle = [&](Vec2 delta) {
				const auto p = Plot.Pixel(k.Pos + delta, size);
				CurvePlot::Mark(path, 'M', Plot.Pixel(k.Pos, size));
				CurvePlot::Mark(path, 'L', p);
				CurvePlot::Mark(path, 'M', p - Vec2{ 3, 3 });
				CurvePlot::Mark(path, 'L', p + Vec2{ 3, -3 });
				CurvePlot::Mark(path, 'L', p + Vec2{ 3, 3 });
				CurvePlot::Mark(path, 'L', p + Vec2{ -3, 3 });
				path += 'Z';
			};
			if (Plot.Selected > 0) handle(k.InTangent);
			if (Plot.Selected + 1 < int(Plot.Data.Keys.size())) handle(k.OutTangent);
			doc.SetText(grid.GraphPathKey(Section, PlotRow), path);
		}

		void InsertPoint(Vec2 mouse, Vec2 size) {
			const float x = (mouse.x - 9) / (size.x - 18);
			const int index = ParticleCurveEditing::Insert(Plot.Data, Snap ? ParticleCurveEditing::Snap(x) : x);
			if (index >= 0) Plot.Selected = index;
		}

		void MovePoint(Vec2 mouse, Vec2 size) {
			const int i = Plot.Selected;
			auto& keys = Plot.Data.Keys;
			auto& k = keys[i];
			if (Plot.Drag == 0) {
				Plot.Move(mouse, size);
				if (Snap) k.Pos = { ParticleCurveEditing::Snap(k.Pos.x), ParticleCurveEditing::Snap(k.Pos.y) };
				k.Pos.y = std::clamp(k.Pos.y, 0.f, 2.f);
				if (i && i + 1 < int(keys.size())) {
					const float lo = keys[i - 1].Pos.x + .001f;
					const float hi = keys[i + 1].Pos.x - .001f;
					k.Pos.x = lo <= hi ? std::clamp(k.Pos.x, lo, hi) : (lo + hi) * .5f;
				}
			} else {
				const auto d = mouse - Plot.Pixel(k.Pos, size);
				ParticleCurveEditing::AlignTangents(Plot.Data, i, Plot.Drag == 1,
					{ d.x / (size.x - 18), -d.y * (Plot.High - Plot.Low) / size.y }, Snap);
			}
		}

		int HitStop(Vec2 mouse, Vec2 size, bool alpha) const {
			auto hit = [&](const auto& keys) {
				int result = -1;
				float best = 10;
				for (size_t i = 0; i < keys.size(); ++i) {
					const float dx = std::abs(mouse.x - 7 - (size.x - 14) * keys[i].Position);
					if (dx < best) { result = int(i); best = dx; }
				}
				return result;
			};
			return alpha ? hit(Ramp.AlphaKeys) : hit(Ramp.ColorKeys);
		}

		bool Handle(ShellHost& host, UI::Document& doc, Kit::PropertyGrid& grid, const UI::Event& e, auto commit, auto reload, auto drop, auto valid) {
			using UI::EventType;
			if (Preview >= 0 && e.Id == grid.FieldKey(Section, Preview)) {
				if (e.Type == EventType::Drop && TextureRow >= 0) drop(TextureRow);
				return true;
			}
			const bool curve = PlotRow >= 0 && e.Id == grid.FieldKey(Section, PlotRow);
			if (!curve && (RampRow < 0 || e.Id != grid.FieldKey(Section, RampRow))) return false;
			const int row = curve ? PlotRow : RampRow;
			UI::Rect b{};
			if (!doc.GetBounds(e.Id, b) || b.Width <= 18 || b.Height <= 0) return false;
			const Vec2 mouse{ e.X - b.X, e.Y - b.Y }, size{ b.Width, b.Height };
			const bool alpha = mouse.y < size.y * .5f - 9;
			const float t = std::clamp((mouse.x - 7) / (size.x - 14), 0.f, 1.f);
			if (e.Type == EventType::PointerDown || e.Type == EventType::ContextMenu) {
				if (curve) Plot.Begin(mouse, size, true);
				const int hit = curve ? Plot.Drag : std::abs(mouse.y - size.y * .5f) < 10 ? -1 : HitStop(mouse, size, alpha);
				if (!curve && hit >= 0) {
					Stop = size_t(hit);
					Alpha = alpha;
					StopOffset = t - (alpha ? Ramp.AlphaKeys[Stop].Position : Ramp.ColorKeys[Stop].Position);
				}
				if (e.Type == EventType::ContextMenu) {
					std::vector<Kit::MenuItem> menu;
					if (curve) {
						menu.emplace_back("Add point", [=, this] { InsertPoint(mouse, size); commit(row); });
						menu.emplace_back("Delete point", [=, this] {
							Plot.Data.Keys.erase(Plot.Data.Keys.begin() + Plot.Selected);
							commit(row);
						}).Enabled = hit == 0 && Plot.Selected > 0 && Plot.Selected + 1 < int(Plot.Data.Keys.size());
						menu.emplace_back("Copy values", [this] { Clipboard = Plot.Data; });
						menu.emplace_back("Paste values", [=, this] { Plot.Data = *Clipboard; commit(row); }).Enabled = Clipboard.has_value();
						menu.emplace_back("Restore Defaults", [=, this] { Plot.Data.Keys = Curve::DefaultKeys(); commit(row); });
					} else {
						menu.emplace_back("Add color stop", [=, this] { AddStop(t, false); commit(row); });
						menu.emplace_back("Add alpha stop", [=, this] { AddStop(t, true); commit(row); });
						menu.emplace_back("Delete stop", [=, this] { DeleteStop(); commit(row); }).Enabled = StopCount() > 1;
						menu.emplace_back("Restore Defaults", [=, this] { Ramp = {}; commit(row); });
					}
					for (auto& item : menu) {
						item.Invoked = [valid, invoke = std::move(item.Invoked)] { if (valid()) invoke(); };
					}
					host.OpenContextMenu(std::move(menu), e.X, e.Y);
					return true;
				}
				const auto now = Clock::now();
				if (LastClick == e.Id && now - ClickTime < std::chrono::milliseconds(420)
					&& std::hypot(mouse.x - ClickPoint.x, mouse.y - ClickPoint.y) < 6 && hit < 0) {
					LastClick = 0;
					if (curve) InsertPoint(mouse, size);
					else AddStop(t, alpha);
					commit(row);
					return true;
				}
				LastClick = e.Id;
				ClickPoint = mouse;
				ClickTime = now;
				Moved = false;
				if (hit >= 0 && doc.ClaimPointer(e.Id)) Drag = e.Id;
			} else if (Drag == e.Id && e.Type == EventType::PointerMove) {
				if (curve) MovePoint(mouse, size);
				else { MoveStop(t - StopOffset); host.Invalidate(); }
				Moved = true;
			} else if (Drag == e.Id && (e.Type == EventType::PointerUp || e.Type == EventType::Cancel)) {
				Drag = 0;
				if (Moved && e.Type == EventType::PointerUp) commit(row);
				else reload();
			}
			return true;
		}
	};
}
