#include "KitInternal.hpp"
#include <cctype>
#include <memory>

namespace Funke::UI::Kit {
	using namespace Detail;
	using UI::Key;

	namespace {
		struct Area {
			int Number = 0;
			virtual ~Area() = default;
		};
		struct Group : Area {
			std::vector<std::string> Tabs;
			int Active = 0;
			// Tabs that do not fit the tab bar; its overflow menu lists them.
			std::vector<std::string> Hidden;
			TabFit Fit;
		};
		struct Branch : Area {
			bool Horizontal = false;
			std::vector<std::shared_ptr<Area>> Children;
			std::vector<float> Weights;
		};
		using AreaPtr = std::shared_ptr<Area>;
		using GroupPtr = std::shared_ptr<Group>;
		struct Window {
			GroupPtr G;
			float X = 0, Y = 0, Width = 0, Height = 0;
		};
		using WindowPtr = std::shared_ptr<Window>;
		enum class ZoneKind : uint8_t { Side, Tab, Bar, Outer, Float };
		// How close to a group's edge, as a share of its size, a drag has to be to split that side off.
		constexpr float k_EdgeShare = .28f;
		struct Zone {
			ZoneKind Kind = ZoneKind::Float;
			GroupPtr G;
			DockSide Side = DockSide::Center;
			int Tab = 0;
		};
		// Where a closed panel was, to open it there again.
		struct Place {
			bool Valid = false;
			std::string Neighbor;
			// Every panel of the area beside it, and its own share of the split.
			std::vector<std::string> Beside;
			float Share = .5f;
			DockSide Side = DockSide::Center;
			int Index = 0;
			bool Floating = false;
			float X = 0, Y = 0, Width = 0, Height = 0;
		};
		enum Edge : uint8_t { EdgeLeft = 1, EdgeRight = 2, EdgeTop = 4, EdgeBottom = 8 };

		GroupPtr AsGroup(const AreaPtr& a) { return std::dynamic_pointer_cast<Group>(a); }
		std::shared_ptr<Branch> AsBranch(const AreaPtr& a) { return std::dynamic_pointer_cast<Branch>(a); }
		bool HasTab(const Group& g, std::string_view key) { return std::find(g.Tabs.begin(), g.Tabs.end(), key) != g.Tabs.end(); }
		int IndexOf(const Group& g, std::string_view key) {
			const auto it = std::find(g.Tabs.begin(), g.Tabs.end(), key);
			return it == g.Tabs.end() ? -1 : int(it - g.Tabs.begin());
		}
		GroupPtr NewGroup(std::string_view key) {
			auto g = std::make_shared<Group>();
			g->Tabs.emplace_back(key);
			return g;
		}
		void Renumber(const AreaPtr& node, int& number) {
			node->Number = ++number;
			if (auto b = AsBranch(node)) for (auto& c : b->Children) Renumber(c, number);
		}
		GroupPtr FindIn(const AreaPtr& node, std::string_view key) {
			if (auto g = AsGroup(node)) return HasTab(*g, key) ? g : nullptr;
			if (auto b = AsBranch(node))
				for (auto& c : b->Children) if (auto found = FindIn(c, key)) return found;
			return nullptr;
		}
		bool ContainsArea(const AreaPtr& node, const Area* target) {
			if (node.get() == target) return true;
			if (auto b = AsBranch(node)) for (auto& c : b->Children) if (ContainsArea(c, target)) return true;
			return false;
		}
		void CollectTabs(const AreaPtr& node, std::vector<std::string>& tabs) {
			if (auto g = AsGroup(node)) tabs.insert(tabs.end(), g->Tabs.begin(), g->Tabs.end());
			else if (auto b = AsBranch(node)) for (auto& c : b->Children) CollectTabs(c, tabs);
		}
		std::vector<std::string> SortedTabs(const AreaPtr& node) {
			std::vector<std::string> tabs;
			CollectTabs(node, tabs);
			std::sort(tabs.begin(), tabs.end());
			return tabs;
		}
		// The area that holds exactly these panels.
		AreaPtr FindArea(const AreaPtr& node, const std::vector<std::string>& tabs) {
			if (SortedTabs(node) == tabs) return node;
			if (auto b = AsBranch(node)) for (auto& c : b->Children) if (auto found = FindArea(c, tabs)) return found;
			return nullptr;
		}
		GroupPtr FirstGroup(const AreaPtr& node) {
			if (auto g = AsGroup(node)) return g;
			return FirstGroup(AsBranch(node)->Children[0]);
		}
		std::shared_ptr<Branch> ParentOf(const std::shared_ptr<Branch>& branch, const Area* child) {
			for (auto& c : branch->Children) if (c.get() == child) return branch;
			for (auto& c : branch->Children)
				if (auto inner = AsBranch(c)) if (auto found = ParentOf(inner, child)) return found;
			return nullptr;
		}
		AreaPtr Wrap(const AreaPtr& node, const GroupPtr& added, DockSide side, float share) {
			const bool before = side == DockSide::Left || side == DockSide::Top;
			auto branch = std::make_shared<Branch>();
			branch->Horizontal = side == DockSide::Left || side == DockSide::Right;
			branch->Children = { before ? AreaPtr(added) : node, before ? node : AreaPtr(added) };
			branch->Weights = { before ? share : 1 - share, before ? 1 - share : share };
			return branch;
		}
		AreaPtr Replace(const AreaPtr& node, const Area* target, const std::function<AreaPtr(const AreaPtr&)>& make) {
			if (node.get() == target) return make(node);
			auto branch = AsBranch(node);
			if (!branch) return node;
			for (size_t i = 0; i < branch->Children.size(); ++i) {
				if (branch->Children[i].get() != target) { branch->Children[i] = Replace(branch->Children[i], target, make); continue; }
				auto made = make(branch->Children[i]);
				// Same direction: the new group becomes a sibling sharing the target's space.
				auto inner = AsBranch(made);
				if (inner && inner->Horizontal == branch->Horizontal) {
					const float weight = branch->Weights[i];
					branch->Children.erase(branch->Children.begin() + ptrdiff_t(i));
					branch->Weights.erase(branch->Weights.begin() + ptrdiff_t(i));
					branch->Children.insert(branch->Children.begin() + ptrdiff_t(i), inner->Children.begin(), inner->Children.end());
					for (size_t j = 0; j < inner->Weights.size(); ++j) branch->Weights.insert(branch->Weights.begin() + ptrdiff_t(i + j), inner->Weights[j] * weight);
				} else branch->Children[i] = made;
				break;
			}
			return branch;
		}
		bool Take(Group& g, std::string_view key) {
			const int index = IndexOf(g, key);
			if (index < 0) return false;
			g.Tabs.erase(g.Tabs.begin() + index);
			std::erase(g.Hidden, std::string(key));
			if (g.Active > index || g.Active >= int(g.Tabs.size())) g.Active = std::max(0, g.Active - 1);
			return true;
		}
		AreaPtr Without(const AreaPtr& node, std::string_view key, const Group* keep) {
			if (auto g = AsGroup(node)) {
				if (g.get() != keep) Take(*g, key);
				return g->Tabs.empty() ? nullptr : node;
			}
			auto branch = AsBranch(node);
			for (size_t i = branch->Children.size(); i-- > 0;) {
				auto child = Without(branch->Children[i], key, keep);
				if (!child) {
					branch->Children.erase(branch->Children.begin() + ptrdiff_t(i));
					branch->Weights.erase(branch->Weights.begin() + ptrdiff_t(i));
				} else branch->Children[i] = child;
			}
			if (branch->Children.empty()) return nullptr;
			if (branch->Children.size() == 1) return branch->Children[0];
			return node;
		}
		void WriteArea(std::string& text, const AreaPtr& node) {
			if (auto g = AsGroup(node)) {
				text += '[';
				for (size_t i = 0; i < g->Tabs.size(); ++i) { if (i) text += ','; text += g->Tabs[i]; }
				text += '|';
				text += std::to_string(g->Active);
				text += ']';
				return;
			}
			auto b = AsBranch(node);
			text += b->Horizontal ? "H(" : "V(";
			for (size_t i = 0; i < b->Children.size(); ++i) {
				if (i) text += ',';
				AppendNumber(text, b->Weights[i], 4);
				text += ':';
				WriteArea(text, b->Children[i]);
			}
			text += ')';
		}
		struct Reader {
			std::string_view Text;
			size_t At = 0;
			bool Expect(std::string_view token) {
				if (Text.substr(At, token.size()) != token) return false;
				At += token.size();
				return true;
			}
			bool Number(float& value) {
				const size_t start = At;
				while (At < Text.size() && (std::isdigit(static_cast<unsigned char>(Text[At])) || Text[At] == '.' || Text[At] == '-' || Text[At] == 'e' || Text[At] == 'E' || Text[At] == '+')) ++At;
				return ParseNumber(Text.substr(start, At - start), value);
			}
			AreaPtr Read(int depth = 0) {
				if (At >= Text.size() || depth > 64) return nullptr;
				if (Text[At] == '[') {
					const size_t end = Text.find(']', At), bar = Text.find('|', At);
					if (end == std::string_view::npos || bar == std::string_view::npos || bar > end) return nullptr;
					auto g = std::make_shared<Group>();
					std::string_view tabs = Text.substr(At + 1, bar - At - 1);
					while (!tabs.empty()) {
						const size_t comma = tabs.find(',');
						const auto key = tabs.substr(0, comma);
						if (!key.empty()) g->Tabs.emplace_back(key);
						if (comma == std::string_view::npos) break;
						tabs.remove_prefix(comma + 1);
					}
					const auto active = Text.substr(bar + 1, end - bar - 1);
					auto [p, error] = std::from_chars(active.data(), active.data() + active.size(), g->Active);
					if (error != std::errc{} || p != active.data() + active.size()) return nullptr;
					At = end + 1;
					return g;
				}
				if ((Text[At] != 'H' && Text[At] != 'V') || At + 1 >= Text.size() || Text[At + 1] != '(') return nullptr;
				auto b = std::make_shared<Branch>();
				b->Horizontal = Text[At] == 'H';
				At += 2;
				while (true) {
					float weight;
					if (!Number(weight) || !Expect(":")) return nullptr;
					auto child = Read(depth + 1);
					if (!child) return nullptr;
					b->Weights.push_back(std::max(weight, 1e-3f));
					b->Children.push_back(child);
					if (At < Text.size() && Text[At] == ',') { ++At; continue; }
					if (!Expect(")")) return nullptr;
					break;
				}
				return b;
			}
		};
	}

	struct DockSpace::Impl {
		DockSpace& Self;
		explicit Impl(DockSpace& self) : Self(self) {}
		Key Next = 0;
		std::unordered_map<std::string, Key> Keys;
		std::vector<std::unique_ptr<Panel>> Panels;
		std::vector<WindowPtr> Windows;
		std::unordered_map<std::string, Place> Closed;
		// The width each tab last had, and the size it wants.
		std::unordered_map<std::string, float> TabWidths;
		std::unordered_map<std::string, TabSize> TabSizes;
		AreaPtr Root;
		GroupPtr Focus;
		std::string Dragging;
		float DragWidth = 420, DragHeight = 300, LastDragX = 0, LastDragY = 0;
		float AreaWidth = 1920, AreaHeight = 1080;
		Key Hover = 0;
		Zone Hovered;
		GroupPtr Pointed;
		// Where a drop on the group under the pointer lands without aiming at a target: the side nearest the pointer.
		Zone Implicit;
		bool HasImplicit = false, FreeDrop = false;
		WindowPtr Torn;
		float DragGrabX = 0, DragGrabY = 0;
		// In-strip moves preview an order without changing the saved layout until release.
		GroupPtr Strip, Settling;
		uint32_t LiftColor = 0;
		int Landing = 0;
		float Lift = 0, SettleTime = 0;
		static constexpr float k_TabGap = 2, k_Lead = 3;
		// Room above flat tabs, so a tab belongs to the panel under it and never to the bar above the dock.
		static constexpr float k_TabInset = 4;
		Place Origin;
		std::unordered_map<const Group*, Rect> Bodies;
		std::unordered_map<Key, std::pair<GroupPtr, int>> Tabs;
		std::unordered_map<Key, std::string> Closers;
		std::unordered_map<Key, WindowPtr> WindowClosers, Movers, Frames;
		std::unordered_map<Key, GroupPtr> Overflows;
		std::unordered_map<Key, Zone> Zones;
		std::unordered_map<Key, GroupPtr> Bodies_;
		std::unordered_map<Key, std::shared_ptr<Branch>> Splits;
		std::unordered_map<Key, std::pair<WindowPtr, int>> Grips;
		std::vector<std::pair<GroupPtr, WindowPtr>> Built;
		Key AreaKey = 0, FloatDrop = 0;
		WindowPtr Moving, Resizing;
		int ResizeEdges = 0, Loads = 0;
		float GrabX = 0, GrabY = 0;
		Rect GrabRect;
		std::string Scratch, MenuText;
		std::vector<TabSize> Sizes;
		std::vector<int> HiddenTabs;

		Key K(std::string_view name) {
			Scratch.assign(name);
			if (auto it = Keys.find(Scratch); it != Keys.end()) return it->second;
			if (Next - Self.m_First >= k_Range) throw std::length_error("Funke.UI.Kit: the dock ran out of its 65536 widget keys");
			return Keys.emplace(Scratch, Next++).first->second;
		}
		template<class... T> Key KF(T&&... parts) {
			std::string name;
			(Append(name, parts), ...);
			return K(name);
		}
		static void Append(std::string& out, std::string_view s) { out += s; }
		static void Append(std::string& out, const char* s) { out += s; }
		static void Append(std::string& out, const std::string& s) { out += s; }
		static void Append(std::string& out, int n) { out += std::to_string(n); }

		Panel* Find(std::string_view key) const {
			for (auto& p : Panels) if (p->Key == key) return p.get();
			return nullptr;
		}
		Panel& Get(std::string_view key) const {
			auto* p = Find(key);
			if (!p) throw std::invalid_argument("Funke.UI.Kit: no dock panel with that key; add it with AddPanel first");
			return *p;
		}
		bool Movable(std::string_view key) const {
			if (Self.Locked || Self.m_ReadOnly || key.empty()) return false;
			auto* p = Find(key);
			return p && p->Movable;
		}
		bool CanFloat(std::string_view key) const { return Movable(key) && Self.AllowFloating && Find(key)->Floatable; }
		WindowPtr WindowOf(const Group* g) const {
			for (auto& w : Windows) if (w->G.get() == g) return w;
			return nullptr;
		}
		GroupPtr Locate(std::string_view key) const {
			for (auto& w : Windows) if (HasTab(*w->G, key)) return w->G;
			return Root ? FindIn(Root, key) : nullptr;
		}
		bool Alive(const Group* g) const { return WindowOf(g) || (Root && ContainsArea(Root, g)); }
		std::string FirstOpen() const {
			const auto g = Root ? FirstGroup(Root) : Windows.empty() ? nullptr : Windows[0]->G;
			return g && !g->Tabs.empty() ? g->Tabs[size_t(std::clamp(g->Active, 0, int(g->Tabs.size()) - 1))] : std::string();
		}

		void DoFocus(std::string_view key) {
			auto g = Locate(key);
			if (!g) return;
			g->Active = IndexOf(*g, key);
			Focus = g;
			if (auto w = WindowOf(g.get())) {
				std::erase(Windows, w);
				Windows.push_back(w);
			}
			Self.Notify();
			if (Self.ActivePanelChanged) Self.ActivePanelChanged(std::string(key));
		}
		void Raise(const WindowPtr& w) {
			if (!Windows.empty() && Windows.back() == w && Focus == w->G) return;
			std::erase(Windows, w);
			Windows.push_back(w);
			Focus = w->G;
			Self.Notify();
		}
		void Remove(std::string_view key, const Group* keep = nullptr) {
			for (size_t i = Windows.size(); i-- > 0;) {
				auto& g = *Windows[i]->G;
				if (&g == keep || !Take(g, key)) continue;
				if (g.Tabs.empty()) Windows.erase(Windows.begin() + ptrdiff_t(i));
			}
			if (Root) Root = Without(Root, key, keep);
		}
		void Join(std::string_view key, const GroupPtr& g, int index) {
			const int old = IndexOf(*g, key);
			if (old >= 0) {
				g->Tabs.erase(g->Tabs.begin() + old);
				if (index > old) --index;
			}
			index = std::clamp(index, 0, int(g->Tabs.size()));
			g->Tabs.insert(g->Tabs.begin() + index, std::string(key));
			g->Active = index;
			Remove(key, g.get());
		}
		GroupPtr Insert(std::string_view key, const GroupPtr& target, DockSide side) {
			if (side == DockSide::Center || WindowOf(target.get())) {
				if (!HasTab(*target, key)) target->Tabs.emplace_back(key);
				target->Active = IndexOf(*target, key);
				return target;
			}
			auto added = NewGroup(key);
			Root = Replace(Root, target.get(), [&](const AreaPtr& inner) { return Wrap(inner, added, side, .5f); });
			return added;
		}
		Place Where(std::string_view key, const GroupPtr& g) const {
			Place place;
			place.Valid = true;
			if (g->Tabs.size() > 1) {
				for (auto& t : g->Tabs) if (t != key) { place.Neighbor = t; break; }
				place.Index = IndexOf(*g, key);
				return place;
			}
			if (auto w = WindowOf(g.get())) {
				place.Floating = true;
				place.X = w->X; place.Y = w->Y; place.Width = w->Width; place.Height = w->Height;
				return place;
			}
			// Alone in its group: remember a neighbouring panel and the side it was on.
			if (auto rootBranch = AsBranch(Root)) {
				if (auto parent = ParentOf(rootBranch, g.get())) {
					size_t index = 0;
					while (parent->Children[index].get() != g.get()) ++index;
					auto& sibling = parent->Children[index > 0 ? index - 1 : index + 1];
					const bool after = index > 0;
					place.Side = parent->Horizontal ? (after ? DockSide::Right : DockSide::Left) : (after ? DockSide::Bottom : DockSide::Top);
					place.Neighbor = FirstGroup(sibling)->Tabs[0];
					place.Beside = SortedTabs(sibling);
					float total = 0;
					for (float weight : parent->Weights) total += weight;
					if (total > 0) place.Share = std::clamp(parent->Weights[index] / total, .01f, .99f);
				}
			}
			return place;
		}
		// Puts a panel back beside the same area with its old share, while that area still exists.
		bool RestoreBeside(std::string_view key, const Place& place) {
			if (!Root || place.Beside.empty()) return false;
			const auto target = FindArea(Root, place.Beside);
			if (!target) return false;
			const bool horizontal = place.Side == DockSide::Left || place.Side == DockSide::Right;
			const bool after = place.Side == DockSide::Right || place.Side == DockSide::Bottom;
			const auto root = AsBranch(Root);
			const auto parent = root ? ParentOf(root, target.get()) : nullptr;
			if (parent && parent->Horizontal == horizontal) {
				size_t index = 0;
				while (parent->Children[index] != target) ++index;
				float others = 0;
				for (float weight : parent->Weights) others += weight;
				const auto at = ptrdiff_t(index + (after ? 1 : 0));
				parent->Children.insert(parent->Children.begin() + at, NewGroup(key));
				parent->Weights.insert(parent->Weights.begin() + at, others * place.Share / (1 - place.Share));
			} else Root = Replace(Root, target.get(), [&](const AreaPtr& inner) { return Wrap(inner, NewGroup(key), place.Side, place.Share); });
			DoFocus(key);
			return true;
		}
		void Restore(std::string_view key, const Place& place) {
			if (place.Valid && place.Floating) { Self.Float(key, place.X, place.Y, place.Width, place.Height); return; }
			if (place.Valid && RestoreBeside(key, place)) return;
			if (place.Valid && !place.Neighbor.empty()) {
				if (auto g = Locate(place.Neighbor)) {
					if (place.Side == DockSide::Center) { Join(key, g, place.Index); DoFocus(key); }
					else Self.Dock(key, place.Neighbor, place.Side);
					return;
				}
			}
			Self.Dock(key);
		}
		AreaPtr Prune(const AreaPtr& node, std::vector<std::string>& seen) {
			if (auto g = AsGroup(node)) {
				const std::string active = g->Active >= 0 && g->Active < int(g->Tabs.size()) ? g->Tabs[size_t(g->Active)] : std::string();
				std::erase_if(g->Tabs, [&](const std::string& tab) {
					if (!Find(tab) || std::find(seen.begin(), seen.end(), tab) != seen.end()) return true;
					seen.push_back(tab);
					return false;
				});
				const int kept = IndexOf(*g, active);
				g->Active = kept >= 0 ? kept : std::clamp(g->Active, 0, std::max(0, int(g->Tabs.size()) - 1));
				return g->Tabs.empty() ? nullptr : node;
			}
			auto b = AsBranch(node);
			if (!b) return nullptr;
			for (size_t i = 0; i < b->Children.size(); ++i) {
				auto child = Prune(b->Children[i], seen);
				if (!child) {
					b->Children.erase(b->Children.begin() + ptrdiff_t(i));
					b->Weights.erase(b->Weights.begin() + ptrdiff_t(i));
					--i;
				} else b->Children[i] = child;
			}
			if (b->Children.empty()) return nullptr;
			if (b->Children.size() == 1) return b->Children[0];
			return node;
		}

		// ---- building ----

		void Build(WidgetTree& tree, Key parent) {
			Tabs.clear(); Closers.clear(); WindowClosers.clear(); Movers.clear(); Frames.clear(); Overflows.clear();
			Zones.clear(); Splits.clear(); Grips.clear(); Built.clear(); Bodies_.clear();
			// Keys follow the layout's shape, so they stay few however often panels move.
			int number = 0;
			if (Root) Renumber(Root, number);
			for (auto& w : Windows) w->G->Number = ++number;
			AreaKey = K("root");
			FloatDrop = K("drop");
			Widget area = Make(AreaKey, Kind::Stack, parent);
			area.Options = Self.RootOptions();
			tree.Add(area, {}, Kit::Text("dock.name", "Dock"));
			// While a tab is dragged, a layer behind the groups takes drops that float the panel.
			if (CanFloat(Dragging)) {
				Zones[FloatDrop] = Zone{ ZoneKind::Float, nullptr, DockSide::Center, 0 };
				Widget drop = Make(FloatDrop, Kind::Box, AreaKey);
				drop.Options = DropTarget;
				drop.DragGroup = Self.DragGroup;
				drop.Accent = k_Quiet;
				tree.Add(drop);
			}
			if (Root) BuildArea(tree, Root, AreaKey, 1);
			for (size_t i = 0; i < Windows.size(); ++i) BuildWindow(tree, Windows[i], int(i));
			if (!Strip && !Dragging.empty() && Movable(Dragging)) BuildOverlay(tree);
		}

		void BuildArea(WidgetTree& tree, const AreaPtr& node, Key parent, float weight) {
			if (auto b = AsBranch(node)) {
				// A loaded layout gets splits of its own: the old ones keep sizes the user dragged.
				const Key id = Loads ? KF("b", b->Number, "/", Loads) : KF("b", b->Number);
				Splits[id] = b;
				Widget split = Make(id, Kind::Split, parent);
				split.Options = (b->Horizontal ? uint32_t(UI::Horizontal) : 0u) | (Self.LockSizes || Self.m_ReadOnly ? uint32_t(UI::ReadOnly) : 0u);
				split.Weight = weight;
				split.Gap = Self.DividerGap;
				split.BorderColor = Self.GroupBorder;
				tree.Add(split);
				for (size_t i = 0; i < b->Children.size(); ++i) BuildArea(tree, b->Children[i], id, std::max(b->Weights[i], 1e-3f));
				return;
			}
			auto g = AsGroup(node);
			const Key frame = KF("g", g->Number);
			Widget column = Make(frame, Kind::Column, parent);
			column.Weight = weight;
			column.Background = Self.PanelColor;
			column.Radius = Self.GroupRadius * Self.m_Round;
			column.BorderWidth = Self.GroupRadius > 0 ? 1.f : -1.f;
			column.BorderColor = Self.GroupBorder;
			column.Options = ClipChildren;
			Self.MakeGlass(column);
			tree.Add(column);
			BuildGroup(tree, g, frame, nullptr);
		}

		// The dragged panel's tab, drawn where a drop would put it. It takes the drop itself, so hovering it keeps it.
		void BuildGhostTab(WidgetTree& tree, const GroupPtr& g, Key bar, int index) {
			const Key ghost = KF("g", g->Number, "/ghost");
			Zones[ghost] = Zone{ ZoneKind::Bar, g, DockSide::Center, index };
			const Panel& panel = Get(Dragging);
			const bool pill = Self.m_Round >= 1.5f;
			const float th = Self.TabHeight;
			Widget box = Make(ghost, Kind::Box, bar);
			box.Width = -1;
			box.Height = pill ? th - 8 : th - k_TabInset;
			box.AlignY = pill ? .5f : 1.f;
			box.Radius = pill ? box.Height * .5f : Self.TabRadius * Self.m_Round;
			box.RadiusBottomLeft = box.RadiusBottomRight = pill ? 0.f : -1.f;
			box.Background = Fade(Self.AccentColor, 0x40);
			box.BorderWidth = 1.5f;
			box.BorderColor = Self.AccentColor;
			box.Options = DropTarget;
			box.DragGroup = Self.DragGroup;
			box.Accent = k_Quiet;
			tree.Add(box, {}, panel.Title);
			const Key line = KF("g", g->Number, "/ghost/row");
			Widget content = Make(line, Kind::Row, ghost);
			content.Width = -1;
			content.Gap = 7;
			content.Options = ExcludeSemantics;
			tree.Add(content);
			Widget left = Make(KF("g", g->Number, "/ghost/l"), Kind::Spacer, line);
			left.Width = 7;
			tree.Add(left);
			Widget title = Make(KF("g", g->Number, "/ghost/t"), Kind::Text, line);
			title.Width = -1;
			title.MaxWidth = Self.MaxTitleWidth;
			title.AlignY = .5f;
			title.FontSize = Self.FontSize;
			title.Overflow = TextOverflow::Ellipsis;
			title.Foreground = Self.TextColor;
			title.Options = ExcludeSemantics;
			tree.Add(title, panel.Title);
			Widget right = Make(KF("g", g->Number, "/ghost/r"), Kind::Spacer, line);
			right.Width = 7;
			tree.Add(right);
		}

		// A lone floating tab already has its own close button.
		bool ShowWindowClose(const WindowPtr& window) const {
			if (!window || Self.m_ReadOnly) return false;
			const auto& tabs = window->G->Tabs;
			// A mixed window keeps its permanent tabs. Its optional tabs still have individual close buttons.
			return tabs.size() > 1 && std::all_of(tabs.begin(), tabs.end(), [&](const std::string& k) { return Get(k).Closable; });
		}

		void BuildGroup(WidgetTree& tree, const GroupPtr& g, Key frame, const WindowPtr& window) {
			Built.emplace_back(g, window);
			g->Active = std::clamp(g->Active, 0, std::max(0, int(g->Tabs.size()) - 1));
			std::erase_if(g->Hidden, [&](const std::string& key) { return !HasTab(*g, key) || g->Tabs[size_t(g->Active)] == key; });
			const bool focused = g == Focus;
			const float th = Self.TabHeight;
			const Key bar = KF("g", g->Number, "/bar");
			Widget row = Make(bar, Kind::Row, frame);
			row.Height = th;
			row.Gap = k_TabGap;
			row.Background = Self.TabBarColor;
			row.Options = ClipChildren;
			const int source = Strip == g ? IndexOf(*g, Dragging) : -1;
			// A quick drag can start and finish in one input frame, before the next build.
			if ((Dragging.empty() || source >= 0) && g->Tabs.size() > 1 && !Self.Locked && !Self.m_ReadOnly) {
				row.Options |= DropTarget;
				row.DragGroup = Self.DragGroup;
				row.Accent = k_Quiet;
			}
			tree.Add(row);
			Widget lead = Make(KF("g", g->Number, "/lead"), Kind::Spacer, bar);
			lead.Width = k_Lead;
			tree.Add(lead);
			// The dragged window takes no drops: its own tab is under the pointer the whole time.
			const bool joinable = !Strip && !Self.DockOnIconsOnly && !FreeDrop && Movable(Dragging) && (!Torn || g != Torn->G);
			// Where a drop would add the dragged panel as a tab of this group: a ghost tab shows it there.
			int ghostAt = -1;
			if (const Zone* shown = Hover ? &Hovered : HasImplicit ? &Implicit : nullptr; joinable && shown && shown->G == g) {
				if (shown->Kind == ZoneKind::Bar) ghostAt = shown->Tab;
				else if (shown->Kind == ZoneKind::Side && shown->Side == DockSide::Center) ghostAt = int(g->Tabs.size());
			}
			for (int slot = 0; slot <= int(g->Tabs.size()); ++slot) {
				if (slot == ghostAt) BuildGhostTab(tree, g, bar, slot);
				if (slot == int(g->Tabs.size())) break;
				int i = slot;
				if (source >= 0) {
					if (slot == Landing) i = source;
					else if (slot >= source && slot < Landing) ++i;
					else if (slot > Landing && slot <= source) --i;
				}
				const std::string& key = g->Tabs[size_t(i)];
				if (std::find(g->Hidden.begin(), g->Hidden.end(), key) != g->Hidden.end()) continue;
				Panel& panel = Get(key);
				const Key tab = KF("t:", key);
				Tabs[tab] = { g, i };
				const bool lifted = i == source;
				const bool active = source >= 0 ? lifted : i == g->Active;
				const bool target = joinable && key != Dragging;
				if (target) Zones[tab] = Zone{ ZoneKind::Tab, g, DockSide::Center, i };
				Widget button = Make(tab, Kind::Button, bar);
				// A transparent accent: hovered as a target the tab shows its own border, and dragged off it shows the
				// torn-off window instead of a ghost. Panels that cannot float keep the ghost.
				button.Options = (Movable(key) ? uint32_t(Draggable) : 0u) | (target ? uint32_t(DropTarget) : 0u) | (Self.m_Round < 1.5f ? uint32_t(ClipChildren) : 0u);
				button.DragGroup = Self.DragGroup;
				button.Accent = lifted || CanFloat(key) ? k_Quiet : Fade(Self.AccentColor, 1);
				if (lifted) {
					button.X = Lift;
					button.ZIndex = 10;
				} else if (source >= 0 || Settling == g) button.Options |= Animated;
				// A lifted tab keeps the size it had in the strip.
				const bool chosen = i == g->Active;
				const auto size = TabSizes.find(key);
				if (size != TabSizes.end()) SizeTab(button, g->Fit, size->second, chosen);
				else button.Width = -1;
				const bool narrow = button.Width >= 0;
				const bool iconOnly = g->Fit.IconsOnly && !chosen && !panel.Glyph.Empty();
				button.Padding = 0;
				// The shown tab reaches down to the content and takes the panel's color, so tab and panel read as one sheet.
				// The others are as tall and sit on the same line, so every title shares one baseline. Pill tabs (round
				// palettes) float centered in the bar instead, the shown one filled.
				const bool pill = Self.m_Round >= 1.5f;
				button.Height = pill ? th - 8 : th - k_TabInset;
				button.AlignY = pill ? .5f : 1.f;
				button.Radius = pill ? button.Height * .5f : Self.TabRadius * Self.m_Round;
				button.RadiusBottomLeft = button.RadiusBottomRight = pill ? 0.f : -1.f;
				button.Background = lifted ? LiftColor : !active ? Self.TabColor : Self.ActiveTabColor ? Self.ActiveTabColor : Self.PanelColor;
				button.BorderWidth = Hover == tab ? 1.5f : -1.f;
				button.BorderColor = Self.AccentColor;
				tree.Add(button, {}, panel.Title, (narrow || iconOnly) && panel.Tooltip.empty() ? panel.Title : panel.Tooltip);
				const Key line = KF("t:", key, "/row");
				Widget content = Make(line, Kind::Row, tab);
				content.Width = narrow ? 0.f : -1.f;
				content.Gap = 7;
				tree.Add(content);
				Widget left = Make(KF("t:", key, "/l"), Kind::Spacer, line);
				left.Width = 7;
				tree.Add(left);
				// Titles alone name a tab; its icon stands in when there is no room for the title.
				if (iconOnly) AddIcon(tree, KF("t:", key, "/i"), line, panel.Glyph, Self.FontSize,
					panel.IconColor ? panel.IconColor : active ? Self.TextColor : Self.MutedTextColor);
				else {
					Widget title = Make(KF("t:", key, "/t"), Kind::Text, line);
					title.Width = narrow ? 0.f : -1.f;
					title.MaxWidth = Self.MaxTitleWidth;
					title.AlignY = .5f;
					title.FontSize = Self.FontSize;
					title.Overflow = TextOverflow::Ellipsis;
					title.Foreground = active ? Self.TextColor : Self.MutedTextColor;
					title.Options = ExcludeSemantics;
					tree.Add(title, panel.Title);
				}
				const bool closer = panel.Closable && !Self.m_ReadOnly && (chosen || !g->Fit.Compact);
				if (closer) {
					const Key close = KF("x:", key);
					Closers[close] = key;
					Widget x = Make(close, Kind::Button, line);
					x.Width = x.Height = CloseSize();
					x.AlignY = .5f;
					x.Radius = Self.m_Round >= 1.5f ? x.Width * .5f : 3.f;
					x.Padding = 0;
					x.Background = k_Clear;
					x.BorderWidth = -1;
					MenuText.assign(Kit::Text("dock.close", "Close"));
					(MenuText += ' ') += panel.Title;
					tree.Add(x, {}, MenuText);
					Widget glyph = Make(KF("x:", key, "/i"), Kind::Path, close);
					glyph.Width = glyph.Height = std::min(9.f, th * .28f);
					glyph.AlignX = glyph.AlignY = .5f;
					glyph.Fit = ImageFit::Contain;
					glyph.BorderWidth = 1.4f;
					glyph.BorderColor = active ? Self.MutedTextColor : Fade(Self.MutedTextColor, 0x90);
					glyph.Options = ExcludeSemantics;
					tree.Add(glyph, "M0 0M12 12M2 2L10 10M10 2L2 10");
				}
				Widget right = Make(KF("t:", key, "/r"), Kind::Spacer, line);
				right.Width = closer ? 2.f : 7.f;
				tree.Add(right);
				// The chosen tab of the group in use carries a highlight line on top.
				if (active && (focused || lifted)) {
					Widget accent = Make(KF("t:", key, "/a"), Kind::Box, tab);
					accent.Height = Self.m_Round >= 1.5f ? 2.5f : 2.f;
					accent.AlignY = Self.m_Round >= 1.5f ? 1.f : 0.f;
					accent.AlignX = .5f;
					accent.WidthPercent = Self.m_Round >= 1.5f ? 70.f : 100.f;
					accent.Radius = Self.m_Round >= 1.5f ? 1.25f : -1.f;
					accent.Background = Self.HighlightColor;
					accent.Options = ExcludeSemantics;
					tree.Add(accent);
				}
			}
			// The free part of the bar: it moves a window, or adds a dropped tab at the end.
			const Key fill = KF("g", g->Number, "/fill");
			if (window) Movers[fill] = window;
			if (joinable) Zones[fill] = Zone{ ZoneKind::Bar, g, DockSide::Center, int(g->Tabs.size()) };
			Widget free = Make(fill, Kind::Box, bar);
			free.Options = (window ? uint32_t(PointerEvents) : 0u) | (joinable ? uint32_t(DropTarget) : 0u);
			free.DragGroup = Self.DragGroup;
			free.Accent = k_Quiet;
			// Shared room goes to the tabs; a sliver stays to grab the window or to drop at the end.
			if (g->Fit.Fills()) free.Width = FreeRoom(window);
			tree.Add(free);
			if (!g->Hidden.empty()) {
				const Key more = KF("g", g->Number, "/more");
				Overflows[more] = g;
				AddTabOverflow(tree, more, KF("g", g->Number, "/more/row"), KF("g", g->Number, "/more/n"), KF("g", g->Number, "/more/i"),
					KF("g", g->Number, "/more/end"), bar, g->Hidden.size(), g->Tabs.size(), th - 10, 0.f,
					Self.m_Round >= 1.5f ? (th - 10) * .5f : Self.TabRadius * Self.m_Round, Self.FontSize, Self.TextColor, Kit::Text("dock.allTabs", "All tabs"));
			}
			if (ShowWindowClose(window)) {
				const Key close = KF("w", g->Number, "/close");
				WindowClosers[close] = window;
				Widget button = Make(close, Kind::Button, bar);
				button.Width = button.Height = th - 10;
				button.AlignY = .5f;
				button.Radius = Self.TabRadius;
				button.Padding = 0;
				button.Background = Self.TabColor;
				button.BorderWidth = -1;
				tree.Add(button, {}, Kit::Text("dock.closeWindow", "Close window"));
				AddIcon(tree, KF("w", g->Number, "/close/i"), close, Icons::Close, 14, Self.MutedTextColor, 2);
			}
			const Key body = KF("g", g->Number, "/body");
			Widget stack = Make(body, Kind::Stack, frame);
			stack.Padding = Self.GroupRadius > 0 || window ? 1.f : 0.f;
			// While a tab is dragged the whole group takes the drop, so releasing anywhere over it docks where the preview shows.
			if (!Strip && Self.AllowBodyDrops && !Self.DockOnIconsOnly && !Dragging.empty()) {
				stack.Options |= DropTarget;
				stack.DragGroup = Self.DragGroup;
				Bodies_[body] = g;
			}
			tree.Add(stack);
			if (!g->Tabs.empty()) {
				Panel& shown = Get(g->Tabs[size_t(g->Active)]);
				const Key content = KF("p:", shown.Key);
				tree.Add(Make(content, Kind::Stack, body));
				if (shown.Build) shown.Build(tree, content);
			}
		}

		// A drop target drawn as a small window with the part the panel would take filled in.
		void AddZone(WidgetTree& tree, Key id, Key parent, DockSide side, Widget shape, std::string_view name, const GroupPtr& g) {
			Zones[id] = g ? Zone{ ZoneKind::Side, g, side, 0 } : Zone{ ZoneKind::Outer, nullptr, side, 0 };
			const bool lit = Hover ? Hover == id
				: HasImplicit && g && Implicit.G == g && Implicit.Kind == ZoneKind::Side && Implicit.Side == side;
			const float size = Self.ZoneSize;
			shape.Id = id;
			shape.Parent = parent;
			shape.Type = Kind::Box;
			shape.Options = DropTarget;
			shape.DragGroup = Self.DragGroup;
			shape.Accent = k_Quiet;
			shape.Width = shape.Height = size;
			shape.Background = lit ? Fade(Self.AccentColor, 0x40) : Self.DropZoneColor;
			shape.Radius = 10 * Self.m_Round;
			shape.BorderWidth = 1.5f;
			shape.BorderColor = lit ? Self.AccentColor : Fade(Self.MutedTextColor, 0x60);
			if (Self.GlassBlur() > 0) {
				// Keep the target's silhouette and hit area fixed while the lens lights up.
				Self.MakeGlass(shape, lit ? .35f : .65f);
				shape.BorderWidth = -1;
				if (lit) {
					shape.Background = Fade(Self.AccentColor, 0x96);
					shape.Refraction *= 1.25f;
				}
			}
			shape.ShadowColor = Self.GlassBlur() > 0 ? 0x00000038 : 0x00000070;
			shape.ShadowBlur = 14;
			shape.ShadowY = 4;
			tree.Add(shape, {}, name);
			const float inner = size - 18;
			const uint32_t ink = Self.GlassBlur() > 0 ? Fade(Self.TextColor, lit ? 0xff : 0xe0)
				: lit ? Self.AccentColor : Fade(Self.MutedTextColor, 0xd0);
			const Key sketch = KF(std::to_string(id), "/s");
			Widget box = Make(sketch, Kind::Stack, id);
			box.Width = box.Height = inner;
			box.AlignX = box.AlignY = .5f;
			box.Radius = 4;
			box.BorderWidth = 1.5f;
			box.BorderColor = ink;
			box.Options = ClipChildren;
			tree.Add(box);
			const bool across = side == DockSide::Left || side == DockSide::Right;
			const float share = g ? .5f : .34f;
			Widget fillPart = Make(KF(std::to_string(id), "/f"), Kind::Box, sketch);
			fillPart.WidthPercent = side == DockSide::Center || !across ? 100 : share * 100;
			fillPart.HeightPercent = side == DockSide::Center || across ? 100 : share * 100;
			fillPart.AlignX = side == DockSide::Right ? 1.f : 0.f;
			fillPart.AlignY = side == DockSide::Bottom ? 1.f : 0.f;
			fillPart.Background = Fade(ink, lit ? 0xb0u : 0x70u);
			tree.Add(fillPart);
		}

		static constexpr DockSide k_Sides[] = { DockSide::Center, DockSide::Left, DockSide::Right, DockSide::Top, DockSide::Bottom };
		static std::string_view SideName(DockSide side) {
			switch (side) {
			case DockSide::Left: return "Left";
			case DockSide::Right: return "Right";
			case DockSide::Top: return "Top";
			case DockSide::Bottom: return "Bottom";
			default: return "Center";
			}
		}

		bool SpaceOf(const Zone& zone, Rect& out) const {
			Rect r;
			float share;
			DockSide side;
			if (zone.Kind == ZoneKind::Outer) { r = { 0, 0, AreaWidth, AreaHeight }; share = Self.OuterShare; side = zone.Side; }
			else if (zone.G && Bodies.count(zone.G.get())) {
				r = Bodies.at(zone.G.get());
				share = .5f;
				side = zone.Kind == ZoneKind::Side ? zone.Side : DockSide::Center;
			} else return false;
			switch (side) {
			case DockSide::Left: r.Width *= share; break;
			case DockSide::Right: r.X += r.Width * (1 - share); r.Width *= share; break;
			case DockSide::Top: r.Height *= share; break;
			case DockSide::Bottom: r.Y += r.Height * (1 - share); r.Height *= share; break;
			default: break;
			}
			out = r;
			return true;
		}

		// The drop targets and the preview of a drop, above every window, including the dragged one.
		void BuildOverlay(WidgetTree& tree) {
			const Key overlay = K("overlay");
			Widget layer = Make(overlay, Kind::Stack, AreaKey);
			layer.ZIndex = 2000;
			tree.Add(layer);
			Rect space;
			const Zone* shown = Hover ? &Hovered : HasImplicit ? &Implicit : nullptr;
			if (shown && SpaceOf(*shown, space)) {
				Widget preview = Make(K("overlay/preview"), Kind::Box, overlay);
				preview.X = space.X; preview.Y = space.Y; preview.Width = space.Width; preview.Height = space.Height;
				preview.Background = Self.PreviewColor;
				preview.BorderWidth = 2.5f;
				preview.BorderColor = Self.AccentColor;
				preview.Radius = Self.GroupRadius * Self.m_Round;
				tree.Add(preview);
			}
			// Only the group under the pointer shows its cross; dropping a group's only tab back on it changes nothing.
			if (Pointed && Bodies.count(Pointed.get()) && !(Pointed->Tabs.size() == 1 && Pointed->Tabs[0] == Dragging)) {
				const Rect body = Bodies.at(Pointed.get());
				const bool floating = WindowOf(Pointed.get()) != nullptr;
				const float step = Self.ZoneSize + 6, x = body.X + (body.Width - Self.ZoneSize) * .5f, y = body.Y + (body.Height - Self.ZoneSize) * .5f;
				for (DockSide side : k_Sides) {
					if (side != DockSide::Center && (floating || !Self.AllowSplitting)) break;
					Widget shape;
					shape.X = x + (side == DockSide::Left ? -step : side == DockSide::Right ? step : 0);
					shape.Y = y + (side == DockSide::Top ? -step : side == DockSide::Bottom ? step : 0);
					std::string name = side == DockSide::Center ? std::string(Kit::Text("dock.addTo", "Add to group"))
						: std::string(Kit::Text("dock.dock", "Dock ")) + std::string(SideName(side));
					AddZone(tree, KF("g", Pointed->Number, "/zone", int(side)), overlay, side, shape, name, Pointed);
				}
			}
			if (!Root || !Self.AllowSplitting) return;
			// The outer targets dock to a whole edge.
			for (DockSide side : k_Sides) {
				if (side == DockSide::Center) continue;
				constexpr float margin = 14;
				Widget shape;
				shape.AlignX = side == DockSide::Left ? 0.f : side == DockSide::Right ? 1.f : .5f;
				shape.AlignY = side == DockSide::Top ? 0.f : side == DockSide::Bottom ? 1.f : .5f;
				shape.X = side == DockSide::Left ? margin : side == DockSide::Right ? -margin : 0;
				shape.Y = side == DockSide::Top ? margin : side == DockSide::Bottom ? -margin : 0;
				std::string name = std::string(Kit::Text("dock.edge", "Dock to edge ")) + std::string(SideName(side));
				AddZone(tree, KF("outer/", SideName(side)), overlay, side, shape, name, nullptr);
			}
		}

		void BuildWindow(WidgetTree& tree, const WindowPtr& window, int index) {
			const int n = window->G->Number;
			const Key frame = KF("w", n);
			const bool dragged = window == Torn;
			Widget box = Make(frame, Kind::Stack, AreaKey);
			box.X = window->X; box.Y = window->Y; box.Width = window->Width; box.Height = window->Height;
			box.ZIndex = dragged ? 1500 : 100 + index;
			box.Background = Self.PanelColor;
			box.Radius = Self.WindowRadius * Self.m_Round;
			box.BorderWidth = 1;
			box.BorderColor = Self.WindowBorder;
			box.ShadowColor = Self.WindowShadow;
			box.ShadowBlur = 30;
			box.ShadowY = 10;
			box.Options = ClipChildren;
			Self.MakeGlass(box, 1.3f);
			tree.Add(box);
			// A clear layer behind the content takes the pointer: a press raises the window.
			const Key press = KF("w", n, "/p");
			if (!dragged) {
				Frames[press] = window;
				Widget surface = Make(press, Kind::Box, frame);
				surface.Options = PointerEvents;
				tree.Add(surface);
			}
			const Key column = KF("w", n, "/c");
			tree.Add(Make(column, Kind::Column, frame));
			BuildGroup(tree, window->G, column, window);
			if (!Self.ResizableWindows || Self.LockSizes || Self.m_ReadOnly || dragged) return;
			// Invisible handles along the edges and corners resize the window.
			constexpr float corner = 16;
			// Flat tabs start in the window's corner: smaller grips there leave them room to be dragged.
			const float edge = Self.GroupRadius > 0 ? 6.f : 5.f, top = Self.GroupRadius > 0 ? corner : 10.f;
			auto handle = [&](std::string_view name, int edges, float w, float h, float ax, float ay) {
				const Key id = KF("w", n, "/", name);
				Grips[id] = { window, edges };
				Widget grip = Make(id, Kind::Box, frame);
				grip.Width = w; grip.Height = h; grip.AlignX = ax; grip.AlignY = ay;
				grip.Options = PointerEvents;
				tree.Add(grip, {}, Kit::Text("dock.resize", "Resize window"));
			};
			handle("l", EdgeLeft, edge, 0, 0, 0);
			handle("r", EdgeRight, edge, 0, 1, 0);
			handle("t", EdgeTop, 0, edge, 0, 0);
			handle("b", EdgeBottom, 0, edge, 0, 1);
			handle("tl", EdgeTop | EdgeLeft, top, top, 0, 0);
			handle("tr", EdgeTop | EdgeRight, top, top, 1, 0);
			handle("bl", EdgeBottom | EdgeLeft, corner, corner, 0, 1);
			handle("br", EdgeBottom | EdgeRight, corner + 4, corner + 4, 1, 1);
		}

		void Move(Document& document, const Window& w) {
			const Key frame = KF("w", w.G->Number);
			Rect r;
			if (document.GetBounds(frame, r)) document.SetGeometry(frame, { w.X, w.Y, w.Width, w.Height });
		}

		// Use the measured widths in layout order. Animated bounds would move the threshold under a stationary pointer.
		bool MoveInStrip(Document& document, float x, float y) {
			Rect bar;
			if (!Strip || FreeDrop || !document.GetBounds(KF("g", Strip->Number, "/bar"), bar)) return false;
			constexpr float margin = 6;
			if (x < bar.X || x >= bar.X + bar.Width || y < bar.Y - margin || y >= bar.Y + bar.Height + margin) return false;
			const int source = IndexOf(*Strip, Dragging);
			if (source < 0 || !Movable(Dragging)) return false;
			Rect tab;
			const Key id = KF("t:", Dragging);
			if (!document.GetBounds(id, tab)) return false;
			const float first = k_Lead + k_TabGap;
			const float left = std::clamp(x - bar.X - DragGrabX, first, std::max(first, bar.Width - tab.Width));
			float slot = first;
			int landing = source;
			for (int i = 0; i < int(Strip->Tabs.size()); ++i) {
				const auto& key = Strip->Tabs[size_t(i)];
				if (i == source || std::find(Strip->Hidden.begin(), Strip->Hidden.end(), key) != Strip->Hidden.end()) continue;
				const auto it = TabWidths.find(key);
				const float stride = (it != TabWidths.end() ? it->second : Estimate(key)) + k_TabGap;
				if (left < slot + stride * .5f) {
					if (i < source) landing = i;
					break;
				}
				slot += stride;
				if (i > source) landing = i;
			}
			Lift = left - slot;
			if (landing != Landing) {
				Landing = landing;
				Self.Notify();
			} else {
				Widget spec;
				document.SetGeometry(id, { Lift, 0, document.GetWidget(id, spec) ? spec.Width : -1, tab.Height });
			}
			return true;
		}

		void SettleStrip(Document& document) {
			SettleTime = document.GetTransition();
			Settling = SettleTime > 0 ? Strip : nullptr;
			Strip.reset();
			Self.Notify();
		}

		void TearOff(Document& document, Key tabId, const GroupPtr& g, const WindowPtr& window) {
			Rect bounds, tab;
			if (!document.GetBounds(AreaKey, bounds) || !document.GetBounds(tabId, tab)) return;
			const DragState drag = document.GetDrag();
			const float x = drag.X - bounds.X, y = drag.Y - bounds.Y;
			Origin = Where(Dragging, g);
			if (window && g->Tabs.size() == 1) {
				Torn = window;
				DragGrabX += tab.X - bounds.X - window->X;
				DragGrabY += tab.Y - bounds.Y - window->Y;
			} else {
				const float width = std::clamp(DragWidth, Self.MinWindowWidth, std::max(Self.MinWindowWidth, AreaWidth * .6f));
				const float height = std::clamp(DragHeight, Self.MinWindowHeight, std::max(Self.MinWindowHeight, AreaHeight * .7f));
				// The tab opens at the window's top left, held where it was grabbed.
				DragGrabX += k_Lead + k_TabGap;
				DragGrabY += Self.m_Round >= 1.5f ? 5.f : Self.TabHeight - tab.Height;
				const std::string key = Dragging;
				Remove(key);
				Torn = std::make_shared<Window>(Window{ NewGroup(key), x - DragGrabX, y - DragGrabY, width, height });
				Windows.push_back(Torn);
			}
			std::erase(Windows, Torn);
			Windows.push_back(Torn);
			Focus = Torn->G;
		}

		void Resize(Window& w, float dx, float dy) {
			const Rect r = GrabRect;
			if (ResizeEdges & EdgeRight) w.Width = std::max(Self.MinWindowWidth, r.Width + dx);
			if (ResizeEdges & EdgeBottom) w.Height = std::max(Self.MinWindowHeight, r.Height + dy);
			if (ResizeEdges & EdgeLeft) {
				w.Width = std::max(Self.MinWindowWidth, r.Width - dx);
				w.X = r.X + r.Width - w.Width;
			}
			if (ResizeEdges & EdgeTop) {
				w.Height = std::max(Self.MinWindowHeight, std::min(r.Height - dy, r.Y + r.Height));
				w.Y = r.Y + r.Height - w.Height;
			}
		}

		float Estimate(const std::string& key) const {
			const Panel& p = Get(key);
			const float text = std::min(Self.MaxTitleWidth, float(p.Title.size()) * Self.FontSize * .55f);
			return text + (p.Closable ? 31.f : 14.f) + 7;
		}

		float CloseSize() const { return std::min(30.f, Self.TabHeight - 12); }
		static float FreeRoom(const WindowPtr& window) { return window ? 24.f : 8.f; }

		// Adapts the tabs to their bar and hides those that would become unreadable, always keeping the chosen one; true
		// when the bar has to be built again.
		bool FitTabs(Document& document, const GroupPtr& g, const WindowPtr& window) {
			Rect bar;
			if (g->Tabs.empty() || !document.GetBounds(KF("g", g->Number, "/bar"), bar)) return false;
			for (auto& key : g->Tabs) {
				Rect tab;
				if (std::find(g->Hidden.begin(), g->Hidden.end(), key) == g->Hidden.end() && document.GetBounds(KF("t:", key), tab)) TabWidths[key] = tab.Width;
			}
			constexpr float gap = k_TabGap, spacing = 7;
			float room = bar.Width - k_Lead - gap - FreeRoom(window) - 2;
			if (ShowWindowClose(window)) room -= Self.TabHeight - 10 + gap;
			bool resized = false;
			Sizes.clear();
			for (auto& key : g->Tabs) {
				const Panel& panel = Get(key);
				TabSize size;
				size.Width = std::min(Self.MaxTitleWidth, document.MeasureText(panel.Title, Self.FontSize)) + 4 * spacing;
				// The close button and its gap, less the wider end of a tab without one.
				if (panel.Closable && !Self.m_ReadOnly) size.Close = CloseSize() + spacing - 5;
				size.Width += size.Close;
				if (!panel.Glyph.Empty()) size.Icon = Self.FontSize + 4 * spacing;
				Sizes.push_back(size);
				TabSize& last = TabSizes[key];
				resized |= std::abs(last.Width - size.Width) > .5f || last.Close != size.Close || last.Icon != size.Icon;
				last = size;
			}
			const TabFit fit = Detail::FitTabs(Sizes, std::clamp(g->Active, 0, int(g->Tabs.size()) - 1), room, gap, Self.FontSize, HiddenTabs);
			const bool same = fit == g->Fit && !(resized && fit.Fills()) && HiddenTabs.size() == g->Hidden.size()
				&& std::equal(HiddenTabs.begin(), HiddenTabs.end(), g->Hidden.begin(), [&](int i, const std::string& key) { return g->Tabs[size_t(i)] == key; });
			if (same) return false;
			g->Fit = fit;
			g->Hidden.clear();
			for (int i : HiddenTabs) g->Hidden.push_back(g->Tabs[size_t(i)]);
			return true;
		}

		// A tab arriving from a different group can go before the first tab as well as after the last.
		Zone TabInsertion(Document& document, const GroupPtr& group, float x) {
			int index = 0;
			for (const auto& key : group->Tabs) {
				Rect tab;
				if (document.GetBounds(KF("t:", key), tab) && x < tab.X + tab.Width * .5f) break;
				++index;
			}
			return { ZoneKind::Bar, group, DockSide::Center, index };
		}

		// Tabs and the free part of the strip have precise insertion targets. Catch the spaces between
		// them and a small margin above and below the strip on an otherwise free drop.
		Zone NearTabBar(Document& document, float x, float y) {
			if (Self.AllowBodyDrops || Self.DockOnIconsOnly || FreeDrop || !Movable(Dragging)) return {};
			constexpr float margin = 6;
			for (auto it = Built.rbegin(); it != Built.rend(); ++it) {
				const auto& g = it->first;
				if (Torn && g == Torn->G) continue;
				Rect bar;
				if (!document.GetBounds(KF("g", g->Number, "/bar"), bar)) continue;
				if (x >= bar.X && x < bar.X + bar.Width && y >= bar.Y - margin && y < bar.Y + bar.Height + margin)
					return TabInsertion(document, g, x);
				// A floating window covers the strips behind its content.
				Rect frame;
				if (it->second && document.GetBounds(KF("w", g->Number), frame) && frame.Contains(x, y)) break;
			}
			return {};
		}

		void Drop(Document& document, const Zone& zone, const Event& e) {
			const std::string key = Dragging;
			Dragging.clear();
			Hover = 0;
			HasImplicit = false;
			// Docking somewhere takes the panel out of its torn-off window, which then closes.
			if (zone.Kind != ZoneKind::Float) Torn = nullptr;
			switch (zone.Kind) {
			case ZoneKind::Float: {
				if (Torn) {
					auto window = Torn;
					Torn = nullptr;
					// Into an empty dock it docks instead.
					if (!Root && Windows.size() == 1) { Windows.clear(); Root = window->G; }
					window->X = std::clamp(window->X, 0.f, std::max(0.f, AreaWidth - window->Width));
					window->Y = std::clamp(window->Y, 0.f, std::max(0.f, AreaHeight - window->Height));
					DoFocus(key);
					return;
				}
				Rect bounds;
				document.GetBounds(AreaKey, bounds);
				AreaWidth = bounds.Width;
				AreaHeight = bounds.Height;
				const float width = std::clamp(DragWidth, Self.MinWindowWidth, std::max(Self.MinWindowWidth, AreaWidth * .6f));
				const float height = std::clamp(DragHeight, Self.MinWindowHeight, std::max(Self.MinWindowHeight, AreaHeight * .7f));
				const float x = std::clamp(e.X - bounds.X - std::min(90.f, width * .3f), 0.f, std::max(0.f, AreaWidth - width));
				const float y = std::clamp(e.Y - bounds.Y - Self.TabHeight * .5f, 0.f, std::max(0.f, AreaHeight - height));
				Self.Float(key, x, y, width, height);
				return;
			}
			case ZoneKind::Outer:
				Remove(key);
				Root = Root ? Wrap(Root, NewGroup(key), zone.Side, Self.OuterShare) : AreaPtr(NewGroup(key));
				DoFocus(key);
				return;
			case ZoneKind::Tab:
				Join(key, zone.G, TabInsertion(document, zone.G, e.X).Tab);
				DoFocus(key);
				return;
			case ZoneKind::Bar:
				// The free bar holds the group's tab count, the ghost tab its own place.
				Join(key, zone.G, zone.Tab);
				DoFocus(key);
				return;
			default:
				if (Locate(key) == zone.G && (zone.Side == DockSide::Center || zone.G->Tabs.size() == 1)) { Self.Notify(); return; }
				if (zone.Side == DockSide::Center) Join(key, zone.G, INT32_MAX);
				else {
					auto kept = Insert(key, zone.G, zone.Side);
					Remove(key, kept.get());
				}
				DoFocus(key);
				return;
			}
		}
	};

	DockSpace::DockSpace(Key first) : Control(first, k_Range), m_Impl(new Impl(*this)) {
		m_Impl->Next = first;
		Apply(Palette::Dark());
	}
	DockSpace::~DockSpace() { delete m_Impl; }

	void DockSpace::Apply(const Palette& p) {
		ApplyGlass(p);
		PanelColor = p.Panel;
		// On glass the tab bar is clear, so the tabs sit on the group's glass.
		// Flat themes dock panels edge to edge with one seam between them; glass keeps rounded, separate sheets.
		GroupRadius = p.IsGlass() ? 10.f : 0.f;
		TabRadius = p.IsGlass() ? 7.f : 4.f;
		WindowRadius = p.IsGlass() ? 12.f : 6.f;
		DividerGap = p.IsGlass() ? 6.f : 1.f;
		TabBarColor = p.IsGlass() ? 0u : p.Background;
		ActiveTabColor = p.IsPill() ? p.Highlight : 0u;
		// Glass highlights are translucent white. Use the popup tint to cover the tabs sliding underneath.
		m_Impl->LiftColor = Fade(p.IsGlass() ? p.Popup : p.Highlight, 255);
		TabColor = k_Clear;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		HighlightColor = p.Accent;
		GroupBorder = p.IsGlass() ? p.Line : p.Seam;
		WindowBorder = p.Border;
		WindowShadow = p.IsDark ? 0x000000a0u : p.Shadow;
		DropZoneColor = p.IsGlass() ? Fade(p.Popup, 0x78) : Fade(p.Panel, 0xf2);
		PreviewColor = Fade(p.Accent, 0x48);
		Notify();
	}

	DockSpace::Panel& DockSpace::AddPanel(std::string_view key, std::string_view title, PanelBuilder build, bool closable) {
		if (key.empty() || key.find_first_of("[]|(),:;") != std::string_view::npos)
			throw std::invalid_argument("Funke.UI.Kit: dock panel keys must be non-empty without any of []|(),:;");
		if (m_Impl->Find(key)) throw std::invalid_argument("Funke.UI.Kit: a dock panel with that key exists");
		auto panel = std::make_unique<Panel>();
		panel->Key = key;
		panel->Title = title;
		panel->Build = std::move(build);
		panel->Closable = closable;
		m_Impl->Panels.push_back(std::move(panel));
		return *m_Impl->Panels.back();
	}
	const std::string& DockSpace::DraggedPanel() const { return m_Impl->Dragging; }
	DockSpace::Panel* DockSpace::GetPanel(std::string_view key) { return m_Impl->Find(key); }
	bool DockSpace::IsOpen(std::string_view key) const { return m_Impl->Locate(key) != nullptr; }
	bool DockSpace::IsFloating(std::string_view key) const {
		for (auto& w : m_Impl->Windows) if (HasTab(*w->G, key)) return true;
		return false;
	}
	std::string DockSpace::ActivePanel() const {
		auto& d = *m_Impl;
		if (d.Focus && !d.Focus->Tabs.empty() && d.Alive(d.Focus.get())) return d.Focus->Tabs[size_t(std::clamp(d.Focus->Active, 0, int(d.Focus->Tabs.size()) - 1))];
		return d.FirstOpen();
	}

	void DockSpace::Dock(std::string_view key, std::string_view target, DockSide side) {
		auto& d = *m_Impl;
		d.Get(key);
		GroupPtr g = target.empty() ? nullptr : d.Locate(target);
		if (!target.empty() && !g) throw std::invalid_argument("Funke.UI.Kit: the dock target panel is not open");
		if (target == key) return;
		d.Remove(key);
		// The target's group may have emptied (it held only this panel's neighbour list); look it up again.
		if (!target.empty()) g = d.Locate(target);
		if (g) d.Insert(key, g, side);
		else if (!d.Root) d.Root = NewGroup(key);
		else if (side == DockSide::Center) d.Join(key, FirstGroup(d.Root), INT32_MAX);
		else d.Root = Wrap(d.Root, NewGroup(key), side, OuterShare);
		d.DoFocus(key);
	}

	void DockSpace::Float(std::string_view key, float x, float y, float width, float height) {
		auto& d = *m_Impl;
		d.Get(key);
		d.Remove(key);
		d.Windows.push_back(std::make_shared<Window>(Window{ NewGroup(key), x, y, std::max(MinWindowWidth, width), std::max(MinWindowHeight, height) }));
		d.DoFocus(key);
	}

	void DockSpace::Open(std::string_view key) {
		auto& d = *m_Impl;
		d.Get(key);
		if (IsOpen(key)) { d.DoFocus(key); return; }
		Place place;
		if (auto it = d.Closed.find(std::string(key)); it != d.Closed.end()) { place = it->second; d.Closed.erase(it); }
		d.Restore(key, place);
	}

	void DockSpace::Activate(std::string_view key) {
		if (!IsOpen(key)) throw std::invalid_argument("Funke.UI.Kit: the dock panel is not open");
		m_Impl->DoFocus(key);
	}

	void DockSpace::Close(std::string_view key) {
		auto& d = *m_Impl;
		auto g = d.Locate(key);
		if (!g || !d.Get(key).Closable) return;
		d.Closed[std::string(key)] = d.Where(key, g);
		d.Remove(key);
		Notify();
		if (PanelClosed) PanelClosed(std::string(key));
	}

	void DockSpace::Build(WidgetTree& tree, Key parent) { m_Impl->Build(tree, parent); }

	Key DockSpace::PartKey(std::string_view name) const {
		auto it = m_Impl->Keys.find(std::string(name));
		return it == m_Impl->Keys.end() ? 0 : it->second;
	}

	int DockSpace::GroupNumber(std::string_view key) const {
		auto g = m_Impl->Locate(key);
		return g ? g->Number : 0;
	}

	bool DockSpace::HandleKeys(Document&, const Keys& keys) {
		auto& d = *m_Impl;
		const bool free = keys.Ctrl();
		if (free != d.FreeDrop) { d.FreeDrop = free; if (!d.Dragging.empty()) Notify(); }
		return false;
	}

	void DockSpace::Update(Document& document, float dt) {
		auto& d = *m_Impl;
		Rect bounds;
		if (!d.AreaKey || !document.GetBounds(d.AreaKey, bounds)) return;
		d.AreaWidth = bounds.Width;
		d.AreaHeight = bounds.Height;
		bool changed = false;
		if (d.Settling && (d.SettleTime -= dt) <= 0) { d.Settling.reset(); changed = true; }
		// Window grips show the OS resize arrow for their direction; hosts read it through Document::GetCursor.
		for (const auto& [key, grip] : d.Grips) {
			const int e = grip.second;
			const bool left = e & EdgeLeft, right = e & EdgeRight, top = e & EdgeTop, bottom = e & EdgeBottom;
			const Cursor cursor = (left && top) || (right && bottom) ? Cursor::ResizeDiagonal
				: (right && top) || (left && bottom) ? Cursor::ResizeAntiDiagonal
				: left || right ? Cursor::ResizeHorizontal : Cursor::ResizeVertical;
			document.SetCursor(key, cursor);
		}
		d.Bodies.clear();
		for (auto& [g, w] : d.Built) {
			Rect body;
			if (document.GetBounds(d.KF("g", g->Number, "/body"), body))
				d.Bodies[g.get()] = { body.X - bounds.X, body.Y - bounds.Y, body.Width, body.Height };
		}
		if (!d.Dragging.empty()) {
			const DragState drag = document.GetDrag();
			d.LastDragX = drag.X - bounds.X;
			d.LastDragY = drag.Y - bounds.Y;
			if (d.Strip) {
				if (d.MoveInStrip(document, drag.X, drag.Y)) return;
				auto group = d.Strip;
				d.Strip.reset();
				if (d.CanFloat(d.Dragging)) d.TearOff(document, d.KF("t:", d.Dragging), group, d.WindowOf(group.get()));
				Notify();
				return;
			}
			// The torn-off window follows the pointer, held where its tab was grabbed.
			if (d.Torn) {
				d.Torn->X = d.LastDragX - d.DragGrabX;
				d.Torn->Y = d.LastDragY - d.DragGrabY;
				d.Move(document, *d.Torn);
			}
			// Windows are built last and lie in front, so the last group under the pointer wins; the dragged one does not count.
			GroupPtr under;
			for (size_t i = d.Built.size(); i-- > 0 && !under;) {
				const auto& g = d.Built[i].first;
				if (d.Torn && g == d.Torn->G) continue;
				auto it = d.Bodies.find(g.get());
				if (it != d.Bodies.end() && it->second.Contains(d.LastDragX, d.LastDragY)) under = g;
			}
			if (under != d.Pointed) { d.Pointed = under; changed = true; }
			// Without aiming at a target, the pointer's position in the group picks the side: near an edge splits there,
			// the middle joins the group's tabs. Dropping a group's only tab back on itself changes nothing.
			Zone implicit;
			bool has = false;
			if (!AllowBodyDrops && drag.Target == d.FloatDrop) {
				implicit = d.NearTabBar(document, drag.X, drag.Y);
				has = implicit.G != nullptr;
			} else if (under && AllowBodyDrops && !DockOnIconsOnly && !d.FreeDrop && !(under->Tabs.size() == 1 && under->Tabs[0] == d.Dragging)) {
				const Rect body = d.Bodies.at(under.get());
				DockSide side = DockSide::Center;
				if (d.Self.AllowSplitting && !d.WindowOf(under.get()) && body.Width > 0 && body.Height > 0) {
					const float fx = (d.LastDragX - body.X) / body.Width, fy = (d.LastDragY - body.Y) / body.Height;
					const float edges[4] = { fx, 1 - fx, fy, 1 - fy };
					const DockSide sides[4] = { DockSide::Left, DockSide::Right, DockSide::Top, DockSide::Bottom };
					int nearest = 0;
					for (int i = 1; i < 4; ++i) if (edges[i] < edges[nearest]) nearest = i;
					if (edges[nearest] < k_EdgeShare) side = sides[nearest];
				}
				implicit = Zone{ ZoneKind::Side, under, side, 0 };
				has = true;
			}
			if (d.Hover) {
				const auto it = d.Zones.find(d.Hover);
				if (it != d.Zones.end() && it->second.Kind == ZoneKind::Tab) {
					auto insertion = d.TabInsertion(document, it->second.G, drag.X);
					if (d.Hovered.Tab != insertion.Tab) { d.Hovered = insertion; changed = true; }
				}
			}
			if (has != d.HasImplicit || implicit.G != d.Implicit.G || implicit.Side != d.Implicit.Side || implicit.Tab != d.Implicit.Tab) {
				d.Implicit = implicit;
				d.HasImplicit = has;
				changed = true;
			}
		}
		for (auto& [g, w] : d.Built) changed |= d.FitTabs(document, g, w);
		for (auto& w : d.Windows) {
			// Keep the title bar reachable when the dock shrinks.
			const float x = std::clamp(w->X, std::min(0.f, 80 - w->Width), std::max(0.f, bounds.Width - 80));
			const float y = std::clamp(w->Y, 0.f, std::max(0.f, bounds.Height - TabHeight));
			if (x == w->X && y == w->Y) continue;
			w->X = x;
			w->Y = y;
			d.Move(document, *w);
		}
		if (changed) Notify();
	}

	bool DockSpace::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id) && !(e.Type == EventType::DragEnd || e.Type == EventType::DragCancel)) return false;
		auto& d = *m_Impl;
		if (!m_Enabled) return Owns(e.Id);
		switch (e.Type) {
		case EventType::Click:
			if (auto it = d.Tabs.find(e.Id); it != d.Tabs.end()) { d.DoFocus(it->second.first->Tabs[size_t(it->second.second)]); return true; }
			if (auto it = d.Closers.find(e.Id); it != d.Closers.end()) { const std::string key = it->second; Close(key); return true; }
			if (auto it = d.WindowClosers.find(e.Id); it != d.WindowClosers.end()) {
				std::vector<std::string> closing;
				for (auto& k : it->second->G->Tabs) if (d.Get(k).Closable) closing.push_back(k);
				for (auto& k : closing) Close(k);
				return true;
			}
			if (auto it = d.Overflows.find(e.Id); it != d.Overflows.end()) {
				Rect button;
				if (document.GetBounds(e.Id, button)) {
					d.MenuText.clear();
					for (size_t i = 0; i < it->second->Tabs.size(); ++i) {
						if (i) d.MenuText += '\n';
						d.MenuText += d.Get(it->second->Tabs[i]).Title;
					}
					document.OpenMenu(e.Id, button.X, button.Y + button.Height, d.MenuText, it->second->Active);
				}
				return true;
			}
			break;
		case EventType::Select:
			if (auto it = d.Overflows.find(e.Id); it != d.Overflows.end()) {
				if (e.Value >= 0 && e.Value < float(it->second->Tabs.size())) d.DoFocus(it->second->Tabs[size_t(e.Value)]);
				return true;
			}
			break;
		case EventType::DragStart:
			if (auto it = d.Tabs.find(e.Id); it != d.Tabs.end()) {
				auto g = it->second.first;
				d.Dragging = g->Tabs[size_t(it->second.second)];
				d.Hover = 0;
				d.Pointed = nullptr;
				// A floated panel keeps the size it had.
				auto window = d.WindowOf(g.get());
				Rect frame;
				if (window) { d.DragWidth = window->Width; d.DragHeight = window->Height; }
				else if (document.GetBounds(d.KF("g", g->Number), frame)) { d.DragWidth = frame.Width; d.DragHeight = frame.Height; }
				Rect tab;
				if (document.GetBounds(e.Id, tab)) {
					d.DragGrabX = std::clamp(e.X - tab.X, 0.f, tab.Width);
					d.DragGrabY = std::clamp(e.Y - tab.Y, 0.f, tab.Height);
				}
				d.Settling.reset();
				if (e.Value == 0 && g->Tabs.size() > 1 && !d.FreeDrop) {
					d.Strip = g;
					d.Landing = it->second.second;
					d.Lift = 0;
					const auto drag = document.GetDrag();
					if (drag.Source && !d.MoveInStrip(document, drag.X, drag.Y)) d.Strip.reset();
				}
				if (!d.Strip && d.CanFloat(d.Dragging)) d.TearOff(document, e.Id, g, window);
				Notify();
				return true;
			}
			break;
		case EventType::DragEnter:
			if (e.Id == d.FloatDrop) return true;
			if (auto it = d.Zones.find(e.Id); it != d.Zones.end()) {
				if (d.Hover != e.Id) {
					d.Hover = e.Id;
					d.Hovered = it->second.Kind == ZoneKind::Tab ? d.TabInsertion(document, it->second.G, document.GetDrag().X) : it->second;
					Notify();
				}
				return true;
			}
			break;
		case EventType::DragLeave:
			if (d.Zones.count(e.Id) || e.Id == d.Hover) {
				if (d.Hover == e.Id) { d.Hover = 0; Notify(); }
				return true;
			}
			break;
		case EventType::Drop:
			if (d.Strip) {
				auto group = d.Strip;
				if (d.MoveInStrip(document, e.X, e.Y)) {
					const int source = IndexOf(*group, d.Dragging);
					const int insertion = d.Landing + (d.Landing > source ? 1 : 0);
					d.SettleStrip(document);
					d.Drop(document, Zone{ ZoneKind::Bar, group, DockSide::Center, insertion }, e);
					return true;
				}
				d.Strip.reset();
			}
			if (!d.Dragging.empty()) if (auto it = d.Zones.find(e.Id); it != d.Zones.end()) {
				const Zone zone = e.Id == d.FloatDrop ? d.NearTabBar(document, e.X, e.Y) : it->second;
				d.Drop(document, zone, e);
				return true;
			}
			if (!d.Dragging.empty() && d.Bodies_.count(e.Id)) {
				if (d.HasImplicit) { const Zone zone = d.Implicit; d.HasImplicit = false; d.Drop(document, zone, e); }
				return true;
			}
			break;
		case EventType::DragEnd:
		case EventType::DragCancel:
			if (!d.Dragging.empty() || d.Tabs.count(e.Id)) {
				if (d.Dragging.empty()) return true;
				if (d.Strip) d.SettleStrip(document);
				// A cancelled drag (Escape, or a release outside the dock) puts a torn-off panel back where it was.
				if (d.Torn && e.Type == EventType::DragCancel) {
					const std::string key = d.Dragging;
					const Place place = d.Origin;
					std::erase(d.Windows, d.Torn);
					d.Torn = nullptr;
					d.Dragging.clear();
					d.Restore(key, place);
				}
				d.Dragging.clear();
				d.Torn = nullptr;
				d.Hover = 0;
				d.HasImplicit = false;
				Notify();
				return true;
			}
			return false;
		case EventType::Change:
			if (auto it = d.Splits.find(e.Id); it != d.Splits.end()) {
				// Keep the dragged sizes as weights, so rebuilds lay out the same.
				float shares[64];
				const size_t count = document.GetSplitShares(e.Id, shares);
				if (count == it->second->Weights.size())
					for (size_t i = 0; i < count; ++i) it->second->Weights[i] = shares[i];
				return true;
			}
			break;
		case EventType::PointerDown:
			if (auto it = d.Movers.find(e.Id); it != d.Movers.end()) {
				d.Raise(it->second);
				if (Locked || m_ReadOnly) return true;
				d.Moving = it->second;
				d.GrabX = e.X - d.Moving->X;
				d.GrabY = e.Y - d.Moving->Y;
				return true;
			}
			if (auto it = d.Grips.find(e.Id); it != d.Grips.end()) {
				d.Resizing = it->second.first;
				d.ResizeEdges = it->second.second;
				d.GrabX = e.X;
				d.GrabY = e.Y;
				d.GrabRect = { d.Resizing->X, d.Resizing->Y, d.Resizing->Width, d.Resizing->Height };
				d.Raise(d.Resizing);
				return true;
			}
			if (auto it = d.Frames.find(e.Id); it != d.Frames.end()) { d.Raise(it->second); return true; }
			break;
		case EventType::PointerMove:
			if (d.Moving && d.Movers.count(e.Id)) {
				d.Moving->X = e.X - d.GrabX;
				d.Moving->Y = e.Y - d.GrabY;
				d.Move(document, *d.Moving);
				return true;
			}
			if (d.Resizing && d.Grips.count(e.Id)) {
				d.Resize(*d.Resizing, e.X - d.GrabX, e.Y - d.GrabY);
				d.Move(document, *d.Resizing);
				return true;
			}
			break;
		case EventType::PointerUp:
			if (d.Movers.count(e.Id) || d.Grips.count(e.Id)) { d.Moving = d.Resizing = nullptr; return true; }
			break;
		default:
			break;
		}
		return Owns(e.Id);
	}

	std::string DockSpace::SaveLayout() const {
		auto& d = *m_Impl;
		std::string text;
		if (d.Root) WriteArea(text, d.Root);
		for (auto& w : d.Windows) {
			text += ";F(";
			AppendNumber(text, w->X, 4); text += ',';
			AppendNumber(text, w->Y, 4); text += ',';
			AppendNumber(text, w->Width, 4); text += ',';
			AppendNumber(text, w->Height, 4); text += ')';
			WriteArea(text, w->G);
		}
		return text;
	}

	std::vector<DockSpace::PreviewPane> DockSpace::PreviewLayout(std::string_view layout) {
		Reader reader{ layout };
		const auto root = reader.Read();
		if (!root || (reader.At < layout.size() && layout[reader.At] != ';')) return {};
		std::vector<PreviewPane> panes;
		auto visit = [&](auto& recurse, const AreaPtr& node, Rect bounds) -> void {
			if (auto group = AsGroup(node)) {
				if (!group->Tabs.empty()) panes.push_back({ bounds, group->Tabs[std::clamp(group->Active, 0, int(group->Tabs.size()) - 1)] });
				return;
			}
			const auto branch = AsBranch(node);
			float total = 0;
			for (float weight : branch->Weights) total += weight;
			for (size_t i = 0; i < branch->Children.size(); ++i) {
				Rect part = bounds;
				const float share = branch->Weights[i] / total;
				if (branch->Horizontal) { part.Width *= share; bounds.X += part.Width; }
				else { part.Height *= share; bounds.Y += part.Height; }
				recurse(recurse, branch->Children[i], part);
			}
		};
		visit(visit, root, { 0, 0, 1, 1 });
		return panes;
	}

	bool DockSpace::LoadLayout(std::string_view layout) {
		auto& d = *m_Impl;
		Reader r{ layout };
		AreaPtr root;
		std::vector<WindowPtr> windows;
		if (r.At < layout.size() && layout[r.At] != ';') {
			root = r.Read();
			if (!root) return false;
		}
		while (r.At < layout.size()) {
			float x, y, width, height;
			if (!r.Expect(";F(") || !r.Number(x) || !r.Expect(",") || !r.Number(y) || !r.Expect(",") || !r.Number(width) || !r.Expect(",")
				|| !r.Number(height) || !r.Expect(")")) return false;
			auto g = AsGroup(r.Read());
			if (!g) return false;
			windows.push_back(std::make_shared<Window>(Window{ g, x, y, std::max(MinWindowWidth, width), std::max(MinWindowHeight, height) }));
		}
		// A panel listed twice keeps its first place.
		std::vector<std::string> seen;
		d.Root = root ? d.Prune(root, seen) : nullptr;
		d.Windows.clear();
		for (auto& w : windows)
			if (d.Prune(w->G, seen)) d.Windows.push_back(w);
		for (auto& key : seen) d.Closed.erase(key);
		d.Dragging.clear();
		d.Strip.reset();
		d.Settling.reset();
		d.Torn = nullptr;
		d.Hover = 0;
		d.Focus = nullptr;
		++d.Loads;
		Notify();
		return true;
	}
}
