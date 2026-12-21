// Standalone native CPU benchmark. See NativePerformance.md for the build and scope.
#include "FunkeUIKit.hpp"
#include "../../../Funke-UIEditor/src/HierarchyChanges.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/Tags.hpp"
#include "Scene/EditorVisibility.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <source_location>
#include <string>
#include <vector>

using namespace Funke::UI;
using Funke::EntityHandle;
using Funke::HierarchyComponent;
using Funke::NameComponent;

static uint64_t s_Allocations, s_Bytes;

void* operator new(size_t size) {
	++s_Allocations;
	s_Bytes += size;
	if (void* p = std::malloc(size ? size : 1)) return p;
	throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

namespace {
	using Clock = std::chrono::steady_clock;
	constexpr float k_Step = 1.f / 60;

	void Check(bool ok, std::source_location at = std::source_location::current()) {
		if (!ok) {
			std::fprintf(stderr, "Benchmark check failed at line %u\n", at.line());
			std::exit(1);
		}
	}

	struct Run {
		int Count;
		Document Doc;
		WidgetTree Ui;
		size_t Draws = 0;

		void Frame(Input input = {}, float width = 1920, float height = 1080) {
			Doc.Layout(width, height);
			Doc.Update(input, k_Step);
			Draws = Doc.Paint().size();
		}

		Stats Measure(const char* name, auto work) {
			int iteration = 0;
			auto batch = [&](int n) {
				const auto start = Clock::now();
				for (int i = 0; i < n; ++i) work((++iteration & 1) != 0);
				return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
			};
			// Prime lazy caches before sizing batches, especially for sub-microsecond frames.
			batch(2);
			int n = 1;
			while (batch(n) < .25 && n < 16384) n *= 2;
			std::array<double, 21> times;
			const Stats before = Doc.GetStats();
			const uint64_t allocs = s_Allocations, bytes = s_Bytes;
			for (double& t : times) t = batch(n) / n;
			const double ops = double(times.size()) * n;
			const auto after = Doc.GetStats();
			const Stats delta{ after.Layouts - before.Layouts, after.Paints - before.Paints, after.Patches - before.Patches };
			Check(after.DroppedEvents == before.DroppedEvents);
			std::sort(times.begin(), times.end());
			std::printf("%s,%d,%zu,%zu,%d,%.7f,%.7f,%.7f,%.2f,%.2f,%.2f,%.2f,%.0f\n",
				name, Count, Ui.Count(), Draws, n, times.front(), times[10], times[19],
				delta.Layouts / ops, delta.Paints / ops, delta.Patches / ops,
				(s_Allocations - allocs) / ops, (s_Bytes - bytes) / ops);
			std::fflush(stdout);
			return delta;
		}
	};

	struct Hierarchy : Run {
		entt::registry Registry;
		std::vector<EntityHandle> Entities;
		Kit::TreeView Tree{ 100 };
		bool Dirty = true;

		// A fixed 64-bit persistent ID per entity keeps key lengths reproducible.
		static std::string Id(EntityHandle e) {
			return std::to_string(1000000000000000000ull + entt::to_integral(e));
		}

		explicit Hierarchy(int count, int chain = 0) : Run{ count } {
			Tree.RowHeight = 24;
			Tree.FontSize = 15.5f;
			Tree.IconSize = 17;
			Tree.ShowGuides = false;
			Tree.Changed = [&] { Dirty = true; };
			for (int i = 0; i < count; ++i) {
				const auto e = Registry.create();
				Entities.push_back(e);
				const bool tail = chain && (i + 1) % chain == 0;
				Registry.emplace<NameComponent>(e, tail ? "Target" : "Entity " + std::to_string(i));
				auto& h = Registry.emplace<HierarchyComponent>(e);
				if (chain ? i % chain != 0 : i != 0) {
					h.Parent = Entities[chain ? i - 1 : (i - 1) / 8];
					Registry.get<HierarchyComponent>(h.Parent).Children.push_back(e);
				}
			}
			Rebuild(Entities);
			Show();
			Check(Tree.VisibleCount() == size_t(count + 1) && Ui.Count() < 500 && Draws > 0);
		}

		void Show() {
			for (int i = 0; Dirty && i < 4; ++i) {
				Dirty = false;
				Ui.Clear();
				Ui.Add({ .Id = 1 });
				Tree.Build(Ui, 1);
				Check(Ui.Submit(Doc));
				Doc.Layout(420, 720);
				Tree.Update(Doc, k_Step);
			}
			Check(!Dirty);
			Frame({}, 420, 720);
		}

		Funke::UIEditor::HierarchyChanges Changes;
		bool Scan() {
			return Changes.Scan(Registry, [](auto) { return true; },
				[](auto e) { return 1000000000000000000ull + entt::to_integral(e); });
		}
		void ApplyChanges() {
			Check(Changes.Apply(Registry, Tree, "scene", [](auto) { return true; }, Id, [&](auto& node, auto e) {
				node.Label = Registry.get<NameComponent>(e).Name;
				node.Tag = uint64_t(entt::to_integral(e));
				node.Glyph = Kit::Icon::Image(1);
				node.Dimmed = Registry.any_of<Funke::DisabledTag, Funke::InheritedDisabledTag>(e);
			}));
			Show();
		}

		void Rebuild(const std::vector<EntityHandle>& order) {
			Changes.Rebuild(Registry, Tree, order, [&]() -> Kit::TreeNode& { return Tree.Add("scene", "Scene"); },
				[](auto) { return true; }, [](auto e) { return 1000000000000000000ull + entt::to_integral(e); },
				[&](auto& node, auto e) {
					node.Label = Registry.get<NameComponent>(e).Name;
					node.Tag = uint64_t(entt::to_integral(e));
					node.Glyph = Kit::Icon::Image(1);
					node.Dimmed = Registry.any_of<Funke::DisabledTag, Funke::InheritedDisabledTag>(e);
				});
			Check(Tree.Count() == size_t(Count + 1));
		}

		void Cases() {
			const auto first = Id(Entities.front()), last = Id(Entities.back());
			Check(Scan() && Changes.Structural);
			Measure("tree.scan", [&](bool) { Check(!Scan()); });
			Measure("tree.rename_sync", [&](bool flip) {
				Registry.get<NameComponent>(Entities.back()).Name = flip ? "Renamed A" : "Renamed B";
				Check(Scan() && !Changes.Structural && Changes.Edited.size() == 1);
				ApplyChanges();
			});
			Check(Tree.Find(last)->Label == Registry.get<NameComponent>(Entities.back()).Name);
			auto& leaf = Registry.get<HierarchyComponent>(Entities.back());
			const auto original = leaf.Parent;
			Measure("tree.reparent_sync", [&](bool flip) {
				const auto target = flip ? Entities[1] : original;
				std::erase(Registry.get<HierarchyComponent>(leaf.Parent).Children, Entities.back());
				leaf.Parent = target;
				Registry.get<HierarchyComponent>(target).Children.push_back(Entities.back());
				Check(Scan() && !Changes.Structural);
				ApplyChanges();
				Check(Tree.Find(last)->Parent->Tag == uint64_t(entt::to_integral(target)));
			});
			if (leaf.Parent != original) {
				std::erase(Registry.get<HierarchyComponent>(leaf.Parent).Children, Entities.back());
				leaf.Parent = original;
				Registry.get<HierarchyComponent>(original).Children.push_back(Entities.back());
				Check(Scan());
				ApplyChanges();
			}
			Measure("tree.insert_remove_sync", [&](bool) {
				const auto e = Registry.create();
				Registry.emplace<NameComponent>(e, "Added");
				Registry.emplace<HierarchyComponent>(e).Parent = original;
				auto& children = Registry.get<HierarchyComponent>(original).Children;
				children.push_back(e);
				Check(Scan() && Changes.Added == e);
				ApplyChanges();
				Check(Tree.Find(Id(e)) && Tree.Count() == Entities.size() + 2);
				children.pop_back();
				Registry.destroy(e);
				Check(Scan() && Changes.Removed);
				ApplyChanges();
				Check(!Tree.Find(Id(e)) && Tree.Count() == Entities.size() + 1);
			});
			Measure("tree.clear_add", [&](bool) { Rebuild(Entities); });
			Measure("tree.full_sync", [&](bool) {
				Changes.Invalidate();
				Check(Scan() && Changes.Structural);
				Rebuild(Changes.Order);
				Show();
				Check(Tree.VisibleCount() == size_t(Count + 1));
			});
			auto& children = Registry.get<HierarchyComponent>(Entities.front()).Children;
			const auto originalFirst = children.front();
			Measure("tree.rebuild_reordered", [&](bool) {
				std::reverse(children.begin(), children.end());
				Rebuild(Entities);
				Check(Tree.Find(first)->Children.front()->Tag == uint64_t(entt::to_integral(children.front())));
			});
			if (children.front() != originalFirst) {
				std::reverse(children.begin(), children.end());
				Rebuild(Entities);
			}
			Show();
			Measure("tree.cached_rows", [&](bool) { Tree.Refresh(); Show(); });
			Measure("tree.rename_row", [&](bool flip) {
				Tree.Find(last)->Label = flip ? "Changed A" : "Changed B";
				Tree.Refresh();
				Show();
			});
			Measure("tree.rename_visible", [&](bool flip) {
				Tree.Find(first)->Label = flip ? "Object A" : "Object B";
				Tree.Refresh();
				Show();
			});
			Measure("tree.rename_percent", [&](bool flip) {
				for (int i = 0; i < Count; i += 100)
					Tree.Find(Id(Entities[i]))->Label = flip ? "Edited A" : "Edited B";
				Tree.Refresh();
				Show();
			});
			Measure("tree.select", [&](bool flip) { Tree.Select(flip ? first : last); Show(); });
			Measure("tree.reveal", [&](bool flip) { Tree.Reveal(flip ? last : first); Show(); });
			Tree.Reveal(first);
			Show();
			Tree.ClearSelection();
			const auto parent = Id(Registry.get<HierarchyComponent>(Entities.back()).Parent);
			Measure("tree.reparent", [&](bool flip) {
				Check(Tree.Move(last, flip ? first : parent, 0));
				Show();
			});
			Measure("tree.remove_add", [&](bool) {
				Check(Tree.Remove(last));
				Tree.Add(last, "Reinserted", parent, Kit::Icon::Image(1));
				Show();
			});
			Measure("tree.collapse_expand", [&](bool) {
				Tree.CollapseAll();
				Show();
				Check(Tree.VisibleCount() == 1);
				Tree.ExpandAll();
				Show();
				Check(Tree.VisibleCount() == size_t(Count + 1));
			});
			Measure("tree.filter_none", [&](bool flip) {
				Tree.SetFilter(flip ? "absent" : "missing");
				Show();
				Check(Tree.VisibleCount() == 0);
			});
			Measure("tree.filter_many", [&](bool flip) { Tree.SetFilter(flip ? "Entity" : "Entit"); Show(); });
		}
	};

	void Selection(int count) {
		Hierarchy h(count);
		h.Measure("tree.restore_selection", [&](bool) {
			h.Tree.ClearSelection();
			for (auto e : h.Entities) h.Tree.Select(Hierarchy::Id(e), true);
			h.Show();
		});
		Check(h.Tree.SelectedKeys().size() == size_t(count));
		h.Measure("tree.bulk_selection", [&](bool) {
			std::vector<std::string> keys;
			keys.reserve(h.Entities.size());
			for (auto e : h.Entities) keys.push_back(Hierarchy::Id(e));
			h.Tree.SelectKeys(keys);
			h.Show();
		});
		Check(h.Tree.SelectedKeys().size() == size_t(count));
		Check(h.Doc.SetFocus(h.Tree.RowKey(1)));
		Kit::Keys keys;
		keys.Hold(Kit::KeyCode::LeftControl).Press(Kit::KeyCode::A);
		h.Measure("tree.ctrl_a", [&](bool) {
			h.Tree.ClearSelection();
			Check(h.Tree.HandleKeys(h.Doc, keys));
			h.Show();
		});
		Check(h.Tree.SelectedKeys().size() == size_t(count + 1));
	}

	void Filter(int depth) {
		Hierarchy h(8192, depth);
		const auto name = "tree.match_tail_depth_" + std::to_string(depth);
		h.Measure(name.c_str(), [&](bool flip) {
			h.Tree.SetFilter(flip ? "Target" : "Targe");
			h.Show();
			Check(h.Tree.VisibleCount() == 8193);
		});
	}

	struct Surface : Run {
		explicit Surface(int count) : Run{ count } {}

		void Populate(Kind kind, bool automatic = false) {
			Ui.Clear();
			Ui.Add({ .Id = 1 });
			for (int i = 0; i < Count; ++i) {
				Widget w{ .Id = Key(i + 2), .Parent = 1, .Type = kind, .Width = automatic ? -1.f : 11.f,
					.Height = 5, .X = float(i % 150 * 12), .Y = float(i / 150 * 5), .Value = .5f };
				Ui.Add(w, kind == Kind::Text ? "A" : "");
			}
		}

		void Submit() {
			Check(Ui.Submit(Doc));
			Frame();
			Check(Draws > 0);
		}

		void Cases() {
			Populate(Kind::Progress);
			Submit();
			Check(Draws == 2 * size_t(Count));
			auto stats = Measure("doc.idle", [&](bool) { Frame(); });
			Check(!stats.Layouts && !stats.Paints);
			auto patch = [&](const char* name, int step) {
				auto delta = Measure(name, [&](bool flip) {
					for (int i = 0; i < Count; i += step) Check(Doc.SetValue(i + 2, flip ? .25f : .75f));
					Frame();
				});
				Check(delta.Patches && !delta.Layouts && !delta.Paints);
			};
			patch("doc.patch_one", Count);
			patch("doc.patch_percent", 100);
			patch("doc.patch_all", 1);
			Submit();
			Measure("doc.resubmit_same", [&](bool) { Submit(); });
			Measure("doc.resubmit_value", [&](bool flip) { Ui.MutableNodes().back().Value = flip ? .25f : .75f; Submit(); });
			Measure("doc.author_same", [&](bool) { Populate(Kind::Progress); Submit(); });
			Measure("doc.style_first", [&](bool flip) { Ui.MutableNodes()[1].Accent = flip ? 0xabcdefff : 0x123456ff; Submit(); });
			Measure("doc.style_last", [&](bool flip) { Ui.MutableNodes().back().Accent = flip ? 0xabcdefff : 0x123456ff; Submit(); });
			Measure("doc.style_last_submit_only", [&](bool flip) {
				Ui.MutableNodes().back().Accent = flip ? 0xfedcbaff : 0x654321ff;
				Check(Ui.Submit(Doc));
			});
			Frame();
			Measure("doc.append_remove", [&](bool flip) {
				Check(Doc.Submit(Ui.Nodes().first(Ui.Count() - size_t(flip)), Ui.Labels()));
				Frame();
			});
			Submit();
			Measure("doc.move_leaf", [&](bool flip) { Check(Doc.SetGeometry(2, { flip ? 1.f : 0.f, 0, 11, 5 })); Frame(); });
			Measure("doc.resize", [&](bool flip) { Frame({}, flip ? 1921.f : 1920.f); });
			Measure("doc.move_resize", [&](bool flip) {
				Check(Doc.SetGeometry(2, { flip ? 1.f : 0.f, 0, 11, 5 }));
				Frame({}, flip ? 1921.f : 1920.f);
				Check(Doc.Paint().front().Bounds.X == (flip ? 1.f : 0.f));
			});
			Measure("doc.theme", [&](bool flip) { Check(Doc.SetTheme({ .Accent = flip ? 0x123456ff : 0xabcdefff })); Frame(); });
			Measure("doc.semantics", [&](bool) { Check(Doc.Semantics().size() >= size_t(Count)); });
			Frame();
			// A fast patch can process more than 60 seconds of simulated time during calibration.
			Check(Doc.Animate(2, { .To = { .X = 12 }, .Duration = 3600 }));
			stats = Measure("doc.animate_one", [&](bool) { Frame(); });
			Check(stats.Patches || (stats.Layouts && stats.Paints));
			Pose pose;
			Check(Doc.GetPose(2, pose) && pose.X > 0 && pose.X < 12);
			Doc.StopAnimation(2, true);
			Populate(Kind::Text);
			Submit();
			stats = Measure("doc.fixed_text", [&](bool flip) { Check(Doc.SetText(2, flip ? "B" : "A")); Frame(); });
			Check(stats.Patches && !stats.Paints);
			Populate(Kind::Text, true);
			Submit();
			stats = Measure("doc.auto_text", [&](bool flip) { Check(Doc.SetText(2, flip ? "AB" : "A")); Frame(); });
			Check(stats.Patches || (stats.Layouts && stats.Paints));
			Populate(Kind::Button);
			Submit();
			Check(Doc.HitTest(2, 2) == 2);
			Measure("doc.pointer_miss", [&](bool flip) { Frame({ flip ? 1890.f : 1891.f, 2 }); });
			Measure("doc.hover_change", [&](bool flip) { Frame({ flip ? 2.f : 14.f, 2 }); });
			Check(Doc.Hovered() == 2 || Doc.Hovered() == 3);
			Frame();
			Measure("doc.button_resize", [&](bool flip) { Frame({}, flip ? 1921.f : 1920.f); });
			for (auto& w : Ui.MutableNodes()) w.ZIndex = int(w.Id % 8);
			Submit();
			Measure("doc.z_resize", [&](bool flip) { Frame({}, flip ? 1921.f : 1920.f); });
			Frame();
			Measure("doc.clip_resize", [&](bool flip) {
				Frame({}, flip ? 1440.f : 1920.f);
				Check(flip ? Draws < size_t(Count) : Draws == size_t(Count));
			});
			Frame();
			Measure("doc.theme_palette", [&](bool flip) {
				Check(Doc.SetTheme(flip ? Theme{ .Surface = 0xeeeeeeff, .Foreground = 0x112233ff, .Accent = 0x003366ff } : Theme{}));
				Frame();
				Check(Doc.Paint().front().Color == (flip ? 0xeeeeeeff : Theme{}.Surface));
			});
			Populate(Kind::Text, true);
			Submit();
			Measure("doc.theme_font", [&](bool flip) {
				Check(Doc.SetTheme({ .FontSize = flip ? 15.f : 18.f }));
				Frame();
				Check(Doc.Paint().front().FontSize == (flip ? 15.f : 18.f));
			});
			Populate(Kind::Progress);
			for (auto& w : Ui.MutableNodes()) if (w.Parent) { w.Width = 0; w.WidthPercent = .5f; }
			Submit();
			Measure("doc.flex_resize", [&](bool flip) {
				Frame({}, flip ? 2000.f : 1920.f);
				Check(std::abs(Doc.Paint().front().Bounds.Width - (flip ? 10.f : 9.6f)) < .001f);
			});
		}

		void Scroll(bool windowed) {
			auto build = [&](float offset) {
				Ui.Clear();
				Widget scroll{ .Id = 1, .Type = Kind::Scroll, .Height = 1080 };
				auto row = [](WidgetTree& ui, uint32_t, Widget w) { w.Type = Kind::Button; ui.Add(w, "Item"); };
				if (windowed) Ui.VirtualList(scroll, 2, 3, Count, 24, offset, row);
				else {
					Ui.Add(scroll);
					Ui.Add({ .Id = 2, .Parent = 1, .Height = Count * 24.f });
					for (int i = 0; i < Count; ++i)
						row(Ui, i, { .Id = Key(i + 3), .Parent = 2, .Height = 24, .Y = i * 24.f });
				}
				Check(Ui.Submit(Doc));
			};
			build(0);
			Frame();
			Measure(windowed ? "list.virtual_scroll" : "list.full_scroll", [&](bool flip) {
				const float offset = flip ? 240.f : 264.f;
				if (windowed) build(offset);
				Check(Doc.SetScroll(1, offset));
				Frame();
				Check(Doc.HitTest(50, 10) == (flip ? 13 : 14));
			});
		}
	};

}

int main() {
	std::puts("case,count,widgets,draws,batch,min_ms,median_ms,p95_ms,layouts,paints,patches,allocations,bytes");
	for (int n : { 1000, 10000, 50000 }) Hierarchy(n).Cases();
	for (int n : { 1000, 2500, 5000, 10000, 20000 }) Selection(n);
	for (int depth : { 8, 32, 128 }) Filter(depth);
	for (int n : { 1000, 10000, 30000 }) {
		Surface(n).Cases();
		Surface(n).Scroll(false);
		Surface(n).Scroll(true);
	}
}
