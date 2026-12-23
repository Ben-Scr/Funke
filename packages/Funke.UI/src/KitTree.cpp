#include "KitInternal.hpp"

namespace Funke::UI::Kit {
	using namespace Detail;
	using UI::Key;

	namespace {
		constexpr size_t k_MaxRows = size_t(1) << 20;
		constexpr double k_DoubleClick = .4;
	}

	TreeView::TreeView(Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }
	TreeView::~TreeView() = default;

	void TreeView::Apply(const Palette& p) {
		Background = 0;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		AccentColor = p.Accent;
		SelectionColor = Fade(p.Accent, 0x38);
		GuideColor = Fade(p.MutedText, 0x68);
		MatchColor = Fade(p.Warning, 0x55);
		FieldColor = p.Surface;
		ApplyGlass(p);
		Notify();
	}

	TreeNode& TreeView::Add(std::string_view key, std::string_view label, std::string_view parent, Icon icon) {
		TreeNode* owner = nullptr;
		if (!parent.empty() && !(owner = Find(parent))) throw std::invalid_argument("Funke.UI.Kit: no tree node with the parent key");
		return AddNode(owner, key, label, icon);
	}

	TreeNode& TreeView::AddChild(TreeNode& parent, std::string_view key) {
		if (!Active(parent)) throw std::invalid_argument("Funke.UI.Kit: inactive tree parent");
		return AddNode(&parent, key, {}, {});
	}

	TreeNode& TreeView::AddNode(TreeNode* owner, std::string_view key, std::string_view label, Icon icon) {
		// Unchanged traversal order can reuse a row without hashing its persistent key.
		TreeNode* node = m_NextPrevious < m_Previous.size() ? m_Previous[m_NextPrevious] : nullptr;
		if (!node || node->Key != key) {
			auto found = m_Nodes.find(key);
			node = found == m_Nodes.end() ? nullptr : &found->second;
		}
		if (key.empty() || (node && Active(*node))) throw std::invalid_argument("Funke.UI.Kit: tree keys must be unique and non-empty");
		if (node) {
			// A moved branch usually keeps its descendants in the same relative order.
			m_NextPrevious = node->ActiveSlot + 1;
			node->Children.clear();
			node->Detail.clear();
			node->ActionTip.clear();
			node->Action = {};
			node->Tag = node->ActionColor = node->IconColor = 0;
			node->Dimmed = false;
			node->Movable = node->AcceptsChildren = true;
			node->SelectionSlot = 0;
			if (!m_Rebuilding) node->Expanded = false;
		} else {
			node = &m_Nodes.try_emplace(std::string(key)).first->second;
			node->Key = key;
			node->Expanded = m_Rebuilding && !m_Collapsed.erase(node->Key);
		}
		node->Label = label;
		node->Glyph = icon;
		node->Parent = owner;
		node->ActiveSlot = m_Active.size();
		m_Active.push_back(node);
		(owner ? owner->Children : m_Roots).push_back(node);
		m_FlatDirty = true;
		if (!m_Rebuilding) Notify();
		return *node;
	}

	TreeNode* TreeView::Find(std::string_view key) {
		auto it = m_Nodes.find(key);
		return it == m_Nodes.end() || !Active(it->second) ? nullptr : &it->second;
	}

	void TreeView::Unlink(TreeNode* node) {
		auto& siblings = node->Parent ? node->Parent->Children : m_Roots;
		std::erase(siblings, node);
	}

	bool TreeView::Remove(std::string_view key) {
		if (m_Rebuilding) throw std::logic_error("Funke.UI.Kit: cannot remove rows during rebuild");
		TreeNode* node = Find(key);
		if (!node) return false;
		Unlink(node);
		bool chosen = false;
		for (; m_IndexedSelection < m_SelectedNodes.size(); ++m_IndexedSelection)
			m_SelectedNodes[m_IndexedSelection]->SelectionSlot = m_IndexedSelection;
		std::vector<TreeNode*> stack{ node };
		while (!stack.empty()) {
			TreeNode* gone = stack.back();
			stack.pop_back();
			for (auto* c : gone->Children) stack.push_back(c);
			if (gone->SelectionSlot < m_SelectedNodes.size() && m_SelectedNodes[gone->SelectionSlot] == gone) {
				m_SelectedNodes[gone->SelectionSlot] = nullptr;
				chosen = true;
			}
			if (m_Anchor == gone) m_Anchor = nullptr;
			if (m_Dragged == gone) m_Dragged = nullptr;
			if (m_Renaming == gone->Key) m_Renaming.clear();
			m_Active.back()->ActiveSlot = gone->ActiveSlot;
			m_Active[gone->ActiveSlot] = m_Active.back();
			m_Active.pop_back();
			m_Nodes.erase(gone->Key);
		}
		if (chosen) {
			std::erase(m_SelectedNodes, nullptr);
			m_IndexedSelection = 0;
			PublishSelection(m_SelectedNodes.empty() ? nullptr : m_SelectedNodes.back());
		}
		m_FlatDirty = true;
		Notify();
		return true;
	}

	void TreeView::ReleaseUnused() {
		if (m_Nodes.size() != m_Active.size())
			std::erase_if(m_Nodes, [this](const auto& entry) { return !Active(entry.second); });
	}

	void TreeView::Clear() {
		if (m_Rebuilding) throw std::logic_error("Funke.UI.Kit: cannot clear during rebuild");
		// Clear/Add often rebuilds the same keys. Keep storage for one rebuild, never the old state.
		ReleaseUnused();
		m_Collapsed.clear();
		ResetRows();
		Notify();
	}

	void TreeView::Rebuild(const std::function<void()>& populate) {
		if (m_Rebuilding) throw std::logic_error("Funke.UI.Kit: nested tree rebuild");
		ReleaseUnused();
		m_Previous.swap(m_Active);
		m_NextPrevious = 0;
		m_Rebuilding = true;
		try {
			ResetRows();
			populate();
			// Remember collapsed rows that may return through undo.
			if (m_Nodes.size() != m_Active.size())
				for (auto* old : m_Previous)
					if (!Active(*old) && !old->Expanded) m_Collapsed.insert(old->Key);
		} catch (...) {
			m_Previous.clear();
			m_Rebuilding = false;
			throw;
		}
		m_Previous.clear();
		m_Rebuilding = false;
		ReleaseUnused();
		Notify();
	}

	void TreeView::ResetRows() {
		m_Active.clear();
		m_Roots.clear();
		m_Visible.clear();
		m_Anchor = m_Dragged = nullptr;
		m_Renaming.clear();
		const bool chosen = !m_SelectedNodes.empty();
		m_SelectedNodes.clear();
		m_IndexedSelection = 0;
		m_Selected.clear();
		if (chosen && SelectionChanged) SelectionChanged();
		m_FlatDirty = true;
	}

	bool TreeView::Move(std::string_view key, std::string_view parent, int index) {
		TreeNode* node = Find(key);
		TreeNode* owner = parent.empty() ? nullptr : Find(parent);
		if (!node || (!parent.empty() && !owner) || owner == node || (owner && node->IsAncestorOf(owner))) return false;
		auto& from = node->Parent ? node->Parent->Children : m_Roots;
		auto& to = owner ? owner->Children : m_Roots;
		const int old = int(std::find(from.begin(), from.end(), node) - from.begin());
		from.erase(from.begin() + old);
		if (&from == &to && old < index) --index;
		index = std::clamp(index, 0, int(to.size()));
		to.insert(to.begin() + index, node);
		node->Parent = owner;
		m_FlatDirty = true;
		Notify();
		return true;
	}

	void TreeView::Expand(std::string_view key, bool expanded) {
		TreeNode* node = Find(key);
		if (!node || node->Expanded == expanded) return;
		node->Expanded = expanded;
		m_FlatDirty = true;
		BeginFold(node, expanded);
		if (NodeToggled) NodeToggled(node->Key, expanded);
		Notify();
	}

	void TreeView::BeginFold(TreeNode* node, bool open) {
		// A filtered tree shows every match expanded, so nothing folds there.
		if (!m_Filter.empty() || node->Children.empty() || m_FoldSeconds <= 0) return;
		// Reversed midway, the fold turns back from where it is.
		const float from = m_FoldKey == node->Key ? FoldOpenness() : open ? 0.f : 1.f;
		m_FoldKey = node->Key;
		m_FoldOpen = open;
		m_FoldFrom = from;
		m_FoldTime = 0;
		m_FoldBuilt = false;
	}

	float TreeView::FoldOpenness() const {
		const float t = m_FoldSeconds > 0 ? std::clamp(m_FoldTime / m_FoldSeconds, 0.f, 1.f) : 1.f;
		return std::lerp(m_FoldFrom, m_FoldOpen ? 1.f : 0.f, 1 - (1 - t) * (1 - t) * (1 - t));
	}

	void TreeView::ExpandAll() {
		for (auto* node : m_Active) node->Expanded = !node->Children.empty();
		m_FlatDirty = true;
		Notify();
	}

	void TreeView::CollapseAll() {
		for (auto* node : m_Active) node->Expanded = false;
		m_FlatDirty = true;
		Notify();
	}

	void TreeView::Reveal(std::string_view key) {
		TreeNode* node = Find(key);
		if (!node) return;
		for (auto* p = node->Parent; p; p = p->Parent) p->Expanded = true;
		m_Reveal = node->Key;
		m_FlatDirty = true;
		Notify();
	}

	void TreeView::SetSelection(std::vector<TreeNode*> nodes, TreeNode* last) {
		m_SelectedNodes = std::move(nodes);
		m_IndexedSelection = 0;
		PublishSelection(last);
	}

	void TreeView::PublishSelection(TreeNode* last) {
		if (last) m_Selected = last->Key;
		else m_Selected.clear();
		if (SelectionChanged) SelectionChanged();
	}

	void TreeView::AppendSelected(TreeNode* node) {
		// Bulk replacement (Ctrl+A) needs no per-node writes until the first additive selection.
		for (; m_IndexedSelection < m_SelectedNodes.size(); ++m_IndexedSelection)
			m_SelectedNodes[m_IndexedSelection]->SelectionSlot = m_IndexedSelection;
		if (node->SelectionSlot < m_SelectedNodes.size() && m_SelectedNodes[node->SelectionSlot] == node) return;
		node->SelectionSlot = m_SelectedNodes.size();
		m_SelectedNodes.push_back(node);
		++m_IndexedSelection;
	}

	void TreeView::Select(std::string_view key, bool add) {
		TreeNode* node = Find(key);
		if (!node) return;
		if (!add || !MultiSelect) { m_SelectedNodes.clear(); m_IndexedSelection = 0; }
		AppendSelected(node);
		m_Anchor = node;
		PublishSelection(node);
		Notify();
	}

	void TreeView::SelectKeys(std::span<const std::string> keys) {
		m_SelectedNodes.clear();
		m_IndexedSelection = 0;
		m_Anchor = nullptr;
		for (const auto& key : keys) {
			if (auto* node = Find(key)) {
				if (!MultiSelect) { m_SelectedNodes.clear(); m_IndexedSelection = 0; }
				AppendSelected(node);
				m_Anchor = node;
			}
		}
		PublishSelection(m_Anchor);
		Notify();
	}

	void TreeView::ClearSelection() {
		m_Anchor = nullptr;
		m_LastClickRow = -1;
		if (m_SelectedNodes.empty()) return;
		m_SelectedNodes.clear();
		m_IndexedSelection = 0;
		PublishSelection(nullptr);
		Notify();
	}

	bool TreeView::IsSelected(std::string_view key) const {
		for (auto* n : m_SelectedNodes) if (n->Key == key) return true;
		return false;
	}

	std::vector<std::string> TreeView::SelectedKeys() const {
		std::vector<std::string> keys;
		keys.reserve(m_SelectedNodes.size());
		for (auto* n : m_SelectedNodes) keys.push_back(n->Key);
		return keys;
	}

	void TreeView::SetFilter(std::string_view filter) {
		if (m_Filter == filter) return;
		m_Filter = filter;
		m_Offset = 0;
		m_PendingScroll = true;
		m_FlatDirty = true;
		Notify();
	}

	void TreeView::BeginRename(std::string_view key) {
		TreeNode* node = Find(key);
		if (!node || !AllowRename || m_ReadOnly) return;
		Reveal(key);
		m_Renaming = node->Key;
		m_RenameText = node->Label;
		m_RenameFocus = true;
		Notify();
	}

	void TreeView::Flatten(const std::vector<TreeNode*>& list) {
		TreeNode* previous = nullptr;
		for (auto* node : list) {
			if (m_Visible.size() >= k_MaxRows && m_Filter.empty()) return;
			const size_t start = m_Visible.size();
			m_Visible.push_back(node);
			// A folding node keeps its rows listed while they slide shut.
			const bool open = node->Expanded || !m_Filter.empty() || (!m_FoldKey.empty() && node->Key == m_FoldKey);
			if (!node->Children.empty() && open) Flatten(node->Children);
			// A retained child proves the parent matches. Otherwise test its own label once.
			if (!m_Filter.empty() && start >= size_t(PinnedRows()) && m_Visible.size() == start + 1 && FindNoCase(node->Label, m_Filter) == std::string_view::npos) {
				m_Visible.pop_back();
				continue;
			}
			// A filtered-out sibling must not extend a branch past its last visible child.
			if (previous && start < k_MaxRows) previous->HasNextVisibleSibling = true;
			node->HasNextVisibleSibling = false;
			node->VisibleEnd = m_Visible.size();
			previous = node;
		}
	}

	void TreeView::Reflatten() {
		if (m_Rebuilding) throw std::logic_error("Funke.UI.Kit: cannot build rows during rebuild");
		if (!m_FlatDirty) return;
		ReleaseUnused();
		m_FlatDirty = false;
		m_Visible.clear();
		Flatten(m_Roots);
		// A match beyond the row limit can still keep an ancestor inside it.
		if (m_Visible.size() > k_MaxRows) m_Visible.resize(k_MaxRows);
		m_FoldRow = -1;
		m_FoldCount = 0;
		if (m_FoldKey.empty()) return;
		for (size_t i = 0; i < m_Visible.size(); ++i) {
			if (m_Visible[i]->Key != m_FoldKey) continue;
			m_FoldRow = int(i);
			while (i + 1 + size_t(m_FoldCount) < m_Visible.size() && m_Visible[i]->IsAncestorOf(m_Visible[i + 1 + size_t(m_FoldCount)])) ++m_FoldCount;
			break;
		}
		// Gone, scrolled under a filter or without children: nothing to fold.
		if (!m_FoldCount) { m_FoldKey.clear(); m_FoldRow = -1; }
	}

	int TreeView::RowOf(Key id) const {
		return id >= RowKey(0) && id < RowKey(m_Visible.size()) ? int(id - RowKey(0)) : -1;
	}

	int TreeView::RowOfPart(Key id, int part) const {
		const Key base = PartKey(0, 0);
		if (id < base || id >= m_First + k_Range) return -1;
		const Key offset = id - base;
		const size_t index = size_t(offset / 16);
		return int(offset % 16) == part && index < m_Visible.size() ? int(index) : -1;
	}

	void TreeView::Build(WidgetTree& tree, Key parent) {
		BuildWithActionColumn(tree, parent, 0, 0);
	}

	void TreeView::BuildWithActionColumn(WidgetTree& tree, Key parent, float width, uint32_t background) {
		const float actionWidth = width > 0 ? std::max(width, IconSize + 6.f) : 0.f;
		Reflatten();
		Widget root = Make(m_First, Kind::Stack, parent);
		root.Background = Background;
		root.Options = RootOptions(ClipChildren | (ClearOnEmptyClick ? uint32_t(PointerEvents) : 0u));
		tree.Add(root, {}, Kit::Text("tree.name", "Tree"));
		if (actionWidth > 0) {
			Widget strip = Make(m_First + 11, Kind::Box, m_First);
			strip.Width = actionWidth;
			strip.HeightPercent = 100;
			strip.Background = background;
			strip.Options = ExcludeSemantics;
			tree.Add(strip);
		}
		// Keep tree indices for keys and selection. Only the list starts below the header.
		const int pinned = PinnedRows();
		if (pinned) {
			Widget header = Make(RowKey(0), Kind::Box, m_First);
			header.Height = PinnedHeight();
			BuildRow(tree, 0, header, actionWidth);
		}
		const size_t count = m_Visible.size() - pinned;
		if (!count && (!pinned || !m_Filter.empty())) {
			Widget empty = Make(m_First + 4, Kind::Text, m_First);
			empty.Width = empty.Height = -1;
			empty.AlignX = .5f;
			empty.Y = PinnedHeight() + 16;
			empty.FontSize = FontSize;
			empty.Foreground = MutedTextColor;
			tree.Add(empty, EmptyText.empty() ? Kit::Text("tree.empty", "Nothing to show") : std::string_view(EmptyText));
			return;
		}
		const float limit = std::max(0.f, float(count) * RowHeight - m_Viewport);
		m_Offset = std::clamp(m_Offset, 0.f, limit);
		m_FirstShown = int(m_Offset / RowHeight);
		Widget scroll = Make(ScrollKey(), Kind::Scroll, m_First);
		scroll.Y = PinnedHeight();
		scroll.Height = m_Viewport;
		if (m_FoldRow < 0) {
			tree.VirtualList(scroll, m_First + 2, RowKey(pinned), uint32_t(count), RowHeight, m_Offset,
				[this, pinned, actionWidth](WidgetTree& ui, uint32_t i, Widget row) { BuildRow(ui, i + pinned, row, actionWidth); });
		} else {
			// Folding: the node's rows sit in a clip that grows or shrinks, and the rows below ride up by what it lacks.
			// Those can come into view from below, so the list builds as many more as the fold hides.
			ListRange range;
			GetListRange(m_Viewport, m_Offset, uint32_t(count), RowHeight, 2, range);
			range.End = uint32_t(std::min<size_t>(count, size_t(range.End) + std::min<size_t>(size_t(m_FoldCount), size_t(m_Viewport / RowHeight) + 2)));
			tree.Add(scroll);
			Widget content = Make(m_First + 2, Kind::Stack, ScrollKey());
			content.Height = range.ContentHeight;
			tree.Add(content);
			const float open = FoldOpenness(), block = float(m_FoldCount) * RowHeight;
			Widget clip = Make(m_First + 8, Kind::Stack, m_First + 2);
			clip.Y = float(m_FoldRow + 1 - pinned) * RowHeight;
			clip.Height = std::max(.01f, block * open);
			clip.Options = ExcludeSemantics;
			tree.Add(clip);
			m_BuiltFirst = int(range.First) + pinned;
			m_BuiltEnd = int(range.End) + pinned;
			for (int i = m_BuiltFirst; i < m_BuiltEnd; ++i) {
				Widget row = Make(RowKey(i), Kind::Box, m_First + 2);
				row.Height = RowHeight;
				row.Y = float(i - pinned) * RowHeight;
				if (i > m_FoldRow + m_FoldCount) row.Y -= block * (1 - open);
				else if (i > m_FoldRow) { row.Parent = clip.Id; row.Y = float(i - m_FoldRow - 1) * RowHeight; }
				BuildRow(tree, i, row, actionWidth);
			}
			m_FoldBuilt = true;
		}
		if (m_Dragged) {
			// Keep the preview in surface coordinates so scrolling and dock clips cannot hide it.
			Widget layer = Make(m_First + 9, Kind::Stack, 0);
			layer.Options = Headless | ExcludeSemantics;
			layer.ZIndex = 5000;
			tree.Add(layer);
			Widget ghost = Make(m_First + 3, Kind::Row, layer.Id);
			ghost.Width = -1;
			ghost.Height = std::max(RowHeight, std::max(IconSize, FontSize) + 16);
			ghost.Padding = 6;
			ghost.Gap = 8;
			ghost.Radius = 7;
			ghost.Background = Fade(FieldColor, 0xf0);
			ghost.ZIndex = 100;
			ghost.BorderWidth = 1;
			ghost.BorderColor = Fade(AccentColor, 0x90);
			ghost.ShadowColor = 0x00000080;
			ghost.ShadowBlur = 12;
			ghost.ShadowY = 4;
			ghost.X = m_GhostX;
			ghost.Y = m_GhostY;
			ghost.AlignY = 0;
			ghost.Options = ExcludeSemantics;
			tree.Add(ghost);
			AddIcon(tree, m_First + 5, m_First + 3, m_Dragged->Glyph, IconSize, m_Dragged->IconColor ? m_Dragged->IconColor : TextColor);
			Widget label = Make(m_First + 6, Kind::Text, m_First + 3);
			label.Width = -1;
			label.MaxWidth = 240;
			label.Overflow = TextOverflow::Ellipsis;
			label.AlignY = .5f;
			label.FontSize = FontSize;
			label.Foreground = TextColor;
			tree.Add(label, m_Dragged->Label);
		}
	}

	void TreeView::BuildRow(WidgetTree& tree, size_t index, Widget row, float actionWidth) {
		TreeNode* node = m_Visible[index];
		const bool chosen = std::find(m_SelectedNodes.begin(), m_SelectedNodes.end(), node) != m_SelectedNodes.end();
		const bool parent = !node->Children.empty();
		const bool pinned = index == 0 && PinnedRows();
		const float fontSize = pinned && PinnedRootFontSize > 0 ? PinnedRootFontSize : FontSize;
		const std::string_view tip = pinned && !m_Dragged ? std::string_view(PinnedRootTooltip) : std::string_view{};
		const bool target = m_Dragged && m_LandingRow == int(index);
		const bool inside = target && m_Landing == TreeDrop::Inside;
		const int headerLevels = RootIsHeader ? PinnedRows() : 0;
		const int depth = std::max(0, node->Depth() - headerLevels);
		const bool dragging = AllowDragging && !m_ReadOnly;
		row.Type = Kind::Button;
		row.Padding = 0;
		row.Radius = m_Round >= 1.5f ? row.Height * .5f : 7 * m_Round;
		// A chosen row starts from a clear accent (not clear black), so the Selected tint is the accent itself and stays
		// light on light palettes.
		row.Background = inside ? Fade(AccentColor, 0x38) : chosen ? Fade(AccentColor, 1) : k_Clear;
		row.BorderWidth = inside ? 1.5f : -1.f;
		row.BorderColor = AccentColor;
		row.Foreground = TextColor;
		row.FontSize = fontSize;
		row.Options = (chosen ? uint32_t(UI::Selected) : 0u) | (dragging && node->Movable ? uint32_t(Draggable) : 0u) | (dragging ? uint32_t(DropTarget) : 0u);
		// The tree draws its own drop marks and dragged row; a transparent accent keeps the selection tint in its color.
		row.Accent = dragging ? AccentColor & 0xffffff00u : AccentColor;
		row.DragGroup = DragGroup;
		tree.Add(row, {}, node->Label, tip);

		const Key line = PartKey(index, 0);
		Widget content = Make(line, Kind::Row, row.Id);
		content.WidthPercent = content.HeightPercent = 100;
		content.Gap = 6;
		content.Padding = 4;
		tree.Add(content);
		// The row adds one gap after its spacer. Guides and insertion marks use the same inset.
		const auto insetFor = [&](int level) { return actionWidth + (level ? level * Indent + content.Gap : 0.f); };
		if (const float inset = insetFor(depth); inset > 0) {
			Widget indent = Make(PartKey(index, 1), Kind::Spacer, line);
			indent.Width = inset - content.Gap;
			tree.Add(indent);
		}
		if (parent) {
			const bool open = node->Expanded || !m_Filter.empty();
			Widget arrow = Make(PartKey(index, 2), Kind::Button, line);
			arrow.Width = arrow.Height = 24;
			arrow.AlignY = .5f;
			arrow.Radius = 6;
			arrow.Padding = 0;
			arrow.Background = k_Clear;
			arrow.BorderWidth = -1;
			std::string name(Kit::Text(open ? "tree.collapse" : "tree.expand", open ? "Collapse" : "Expand"));
			(name += ' ') += node->Label;
			tree.Add(arrow, {}, name, tip);
			Widget glyph = Make(PartKey(index, 9), Kind::Path, arrow.Id);
			glyph.Width = glyph.Height = 10;
			glyph.AlignX = glyph.AlignY = .5f;
			glyph.Fit = ImageFit::Contain;
			glyph.BorderWidth = 2;
			glyph.BorderColor = MutedTextColor;
			glyph.Options = ExcludeSemantics;
			char chevron[128];
			tree.Add(glyph, ChevronPath(int(index) == m_FoldRow ? 90 * FoldOpenness() : open ? 90.f : 0.f, chevron));
		} else {
			Widget space = Make(PartKey(index, 2), Kind::Spacer, line);
			space.Width = 24;
			tree.Add(space);
		}
		const uint32_t ink = node->Dimmed ? MutedTextColor : TextColor;
		AddIcon(tree, PartKey(index, 3), line, node->Glyph, IconSize, node->IconColor ? node->IconColor : ink);
		if (m_Renaming == node->Key) {
			Widget field = Make(RenameKey(), Kind::TextField, line);
			field.Height = row.Height - 6;
			field.AlignY = .5f;
			field.FontSize = FontSize;
			field.Background = FieldColor;
			field.Foreground = TextColor;
			field.Radius = 7;
			field.Padding = 6;
			field.BorderWidth = 1;
			field.BorderColor = AccentColor;
			field.MaxLength = 256;
			tree.Add(field, m_RenameText, Kit::Text("tree.rename", "Rename"));
		} else {
			const size_t match = m_Filter.empty() ? std::string_view::npos : FindNoCase(node->Label, m_Filter);
			Widget label = Make(PartKey(index, 4), match == std::string_view::npos ? Kind::Text : Kind::RichText, line);
			label.AlignY = .5f;
			label.FontSize = fontSize;
			if (pinned && BoldPinnedRoot) label.Style = UI::Bold;
			label.Overflow = TextOverflow::Ellipsis;
			label.Align = TextAlign::Left;
			label.Foreground = ink;
			label.Options = ExcludeSemantics;
			if (match == std::string_view::npos) tree.Add(label, node->Label);
			else {
				// The matched part is marked, like a search hit.
				std::string markup;
				const std::string_view text = node->Label;
				AppendEscaped(markup, text.substr(0, match));
				markup += "<mark=";
				AppendHex(markup, MatchColor);
				markup += '>';
				AppendEscaped(markup, text.substr(match, m_Filter.size()));
				markup += "</mark>";
				AppendEscaped(markup, text.substr(match + m_Filter.size()));
				tree.Add(label, markup);
			}
		}
		if (!node->Detail.empty()) {
			Widget detail = Make(PartKey(index, 5), Kind::Text, line);
			detail.Width = -1;
			detail.AlignY = .5f;
			detail.FontSize = FontSize * .9f;
			detail.Foreground = MutedTextColor;
			detail.Options = ExcludeSemantics;
			tree.Add(detail, node->Detail);
		}
		if (!node->Action.Empty()) {
			Widget action = Make(ActionKey(index), Kind::Button, actionWidth > 0 ? row.Id : line);
			action.Width = actionWidth > 0 ? actionWidth : IconSize + 6;
			action.Height = actionWidth > 0 ? row.Height : IconSize + 6;
			action.AlignY = .5f;
			action.Radius = 6;
			action.Padding = 0;
			action.Background = k_Clear;
			action.BorderWidth = -1;
			tree.Add(action, {}, node->ActionTip.empty() ? std::string_view(node->Label) : std::string_view(node->ActionTip), node->ActionTip);
			Widget glyph = Make(PartKey(index, 11), Kind::Stack, action.Id);
			glyph.Width = glyph.Height = IconSize;
			glyph.AlignX = glyph.AlignY = .5f;
			glyph.Options = ExcludeSemantics;
			tree.Add(glyph);
			AddIcon(tree, PartKey(index, 12), glyph.Id, node->Action, IconSize - 2, node->ActionColor ? node->ActionColor : MutedTextColor);
		}
		Widget tail = Make(PartKey(index, 6), Kind::Spacer, line);
		tail.Width = 4;
		tree.Add(tail);
		// Each virtual row owns its section of the branches, even with its ancestors off screen.
		const bool hasVisibleChild = !(headerLevels && pinned) && index + 1 < m_Visible.size() && m_Visible[index + 1]->Parent == node;
		if (ShowGuides && (depth || hasVisibleChild)) {
			const auto arrowCenter = [&](int level) {
				return content.Padding + insetFor(level) + 12.f;
			};
			const float center = row.Height * .5f, x = arrowCenter(depth);
			std::string path;
			const auto vertical = [&](float at, float top) {
				AppendPathPoint(path, 'M', at, top);
				AppendPathPoint(path, 'L', at, row.Height);
			};
			if (hasVisibleChild && center > 7) vertical(x, center + 7);
			if (depth) {
				const float from = arrowCenter(depth - 1);
				if (CompactGuides && node->HasNextVisibleSibling) {
					vertical(from, 0);
				} else {
					// A leaf has no disclosure arrow. Finish its branch just before the icon.
					const float end = std::max(from, x + (parent ? -10.f : 12.f));
					const float radius = std::min({ 10.f, center, end - from });
					AppendPathPoint(path, 'M', from, 0);
					AppendPathPoint(path, 'L', from, center - radius);
					AppendPathPoint(path, 'Q', from, center);
					AppendPathPoint(path, ' ', from + radius, center);
					if (end > from + radius) AppendPathPoint(path, 'L', end, center);
					if (node->HasNextVisibleSibling) vertical(from, center - radius);
				}
				int level = depth - 2;
				for (auto* p = node->Parent; level >= 0; p = p->Parent, --level)
					if (p->HasNextVisibleSibling) vertical(arrowCenter(level), 0);
			}
			Widget guide = Make(PartKey(index, 7), Kind::Path, row.Id);
			guide.BorderWidth = 1;
			guide.BorderColor = GuideColor;
			guide.Options = ExcludeSemantics;
			tree.Add(guide, path);
		}
		if (!m_Dragged || size_t(m_LandingRow) >= m_Visible.size()) return;
		const auto& landing = *m_Visible[size_t(m_LandingRow)];
		// Inside appends after the last visible descendant. Below an open parent inserts its first child.
		const bool append = m_Landing == TreeDrop::Inside;
		const size_t boundary = append ? landing.VisibleEnd - 1 : size_t(m_LandingRow);
		if (index != boundary) return;
		const int level = std::max(0, landing.Depth() - headerLevels + (append || (m_Landing == TreeDrop::After && landing.Expanded && !landing.Children.empty()) ? 1 : 0));
		const float stroke = std::clamp(std::round(RowHeight * .12f), 2.f, 4.f);
		Widget mark = Make(PartKey(index, 8), Kind::Row, row.Id);
		mark.Height = stroke * 2 + 4;
		mark.Padding = 2;
		// Keep both end caps inside the row clip, including the first and last visible rows.
		mark.Y = m_Landing == TreeDrop::Before ? -mark.Padding : mark.Padding;
		mark.AlignY = m_Landing == TreeDrop::Before ? 0.f : 1.f;
		mark.Options = ExcludeSemantics;
		tree.Add(mark);
		Widget inset = Make(m_First + 10, Kind::Spacer, mark.Id);
		inset.Width = content.Padding + insetFor(level) + 12.f - stroke - mark.Padding;
		tree.Add(inset);
		for (int part = 13; part <= 15; ++part) {
			Widget piece = Make(PartKey(index, part), Kind::Box, mark.Id);
			const bool cap = part != 14;
			piece.Height = cap ? 2 * stroke : stroke;
			piece.Width = cap ? 2 * stroke : 0;
			piece.AlignY = .5f;
			piece.Radius = cap ? stroke : 0;
			piece.Background = AccentColor;
			piece.Options = ExcludeSemantics;
			tree.Add(piece);
		}
	}

	void TreeView::ScrollTo(int row) {
		if (row < 0) return;
		const float top = float(std::max(0, row - PinnedRows())) * RowHeight;
		if (top < m_Offset) m_Offset = top;
		else if (top + RowHeight > m_Offset + m_Viewport) m_Offset = top + RowHeight - m_Viewport;
		else return;
		m_PendingScroll = true;
		Notify();
	}

	void TreeView::PlaceFold(Document& document) {
		const float open = FoldOpenness(), block = float(m_FoldCount) * RowHeight;
		const int pinned = PinnedRows();
		document.SetGeometry(m_First + 8, { 0, float(m_FoldRow + 1 - pinned) * RowHeight, 0, std::max(.01f, block * open) });
		for (int i = std::max(m_BuiltFirst, m_FoldRow + m_FoldCount + 1); i < m_BuiltEnd; ++i)
			document.SetGeometry(RowKey(size_t(i)), { 0, float(i - pinned) * RowHeight - block * (1 - open), 0, RowHeight });
		char chevron[128];
		document.SetText(PartKey(size_t(m_FoldRow), 9), ChevronPath(90 * open, chevron));
	}

	void TreeView::Update(Document& document, float dt) {
		m_Clock += dt;
		Reflatten();
		m_FoldSeconds = std::min(document.GetTransition(), .2f);
		if (!m_FoldKey.empty()) {
			m_FoldTime += dt;
			if (m_FoldTime >= m_FoldSeconds) {
				// Done: closed rows leave the list and the rows return to the plain virtual list.
				m_FoldKey.clear();
				m_FlatDirty = true;
				Notify();
			} else if (m_FoldRow >= 0 && m_FoldBuilt) PlaceFold(document);
		}
		Rect area;
		if (document.GetBounds(m_First, area) && area.Height > 0) {
			const float viewport = std::max(1.f, area.Height - PinnedHeight());
			if (std::abs(viewport - m_Viewport) > .5f) {
				m_Viewport = viewport;
				Notify();
			}
		}
		if (!m_Reveal.empty()) {
			int index = -1;
			for (size_t i = 0; i < m_Visible.size(); ++i) if (m_Visible[i]->Key == m_Reveal) { index = int(i); break; }
			m_Reveal.clear();
			ScrollTo(index);
		} else if (m_PendingScroll && document.GetBounds(ScrollKey(), area)) {
			m_PendingScroll = false;
			document.SetScroll(ScrollKey(), m_Offset);
		}
		if (m_RenameFocus && document.GetBounds(RenameKey(), area)) {
			m_RenameFocus = false;
			document.SetFocus(RenameKey());
			document.SetSelection(0, int(m_RenameText.size()));
		}
		if (m_FocusRow >= 0 && document.GetBounds(RowKey(size_t(m_FocusRow)), area)) {
			document.SetFocus(RowKey(size_t(m_FocusRow)));
			m_FocusRow = -1;
		}
		if (!m_Dragged) return;
		const DragState drag = document.GetDrag();
		if (!drag.Source) {
			m_Dragged = nullptr;
			m_LandingRow = -1;
			Notify();
			return;
		}
		Rect layer;
		if (document.GetBounds(m_First + 9, layer) && document.GetBounds(m_First + 3, area)) {
			const float x = drag.X - layer.X, y = drag.Y - layer.Y;
			m_GhostX = std::max(0.f, x + 16 + area.Width <= layer.Width ? x + 16 : x - area.Width - 16);
			// In a narrow hierarchy, keep the dragged label clear of the full insertion line.
			Rect pane;
			if (RowOf(drag.Target) >= 0 && document.GetBounds(m_First, pane)) {
				const float right = pane.X + pane.Width - layer.X + 8;
				const float left = pane.X - layer.X - area.Width - 8;
				if (right + area.Width <= layer.Width && right - x <= 240) m_GhostX = right;
				else if (left >= 0 && x - left - area.Width <= 240) m_GhostX = left;
			}
			m_GhostY = std::max(0.f, y + 18 + area.Height <= layer.Height ? y + 18 : y - area.Height - 12);
			document.SetGeometry(m_First + 3, { m_GhostX, m_GhostY, -1, area.Height });
		}
		int landingRow = -1;
		TreeDrop landing = TreeDrop::Inside;
		const int row = RowOf(drag.Target);
		Rect bounds;
		if (row >= 0 && document.GetBounds(drag.Target, bounds)) {
			const TreeDrop position = Position(*m_Visible[size_t(row)], bounds, drag.Y);
			if (Allowed(*m_Dragged, *m_Visible[size_t(row)], position)) { landingRow = row; landing = position; }
		}
		if (landingRow != m_LandingRow || landing != m_Landing) {
			m_LandingRow = landingRow;
			m_Landing = landing;
			Notify();
		}
	}

	TreeDrop TreeView::Position(const TreeNode& node, const Rect& bounds, float y) const {
		const float at = (y - bounds.Y) / std::max(1.f, bounds.Height);
		if (!node.AcceptsChildren) return at < .5f ? TreeDrop::Before : TreeDrop::After;
		return at < .25f ? TreeDrop::Before : at > .75f ? TreeDrop::After : TreeDrop::Inside;
	}

	bool TreeView::Destination(TreeNode& target, TreeDrop position, TreeNode*& parent, int& index) {
		if (position == TreeDrop::Inside) { parent = &target; index = int(target.Children.size()); return true; }
		auto& siblings = target.Parent ? target.Parent->Children : m_Roots;
		const int at = int(std::find(siblings.begin(), siblings.end(), &target) - siblings.begin());
		// Below an expanded parent the drop goes to the top of its children, where the mark shows it.
		if (position == TreeDrop::After && target.Expanded && !target.Children.empty()) { parent = &target; index = 0; return true; }
		parent = target.Parent;
		index = position == TreeDrop::Before ? at : at + 1;
		return true;
	}

	bool TreeView::Allowed(TreeNode& node, TreeNode& target, TreeDrop position) {
		if (&node == &target || node.IsAncestorOf(&target)) return false;
		TreeNode* parent;
		int index;
		Destination(target, position, parent, index);
		if (parent && !parent->AcceptsChildren) return false;
		return !CanMove || CanMove(node, parent, index);
	}

	void TreeView::ClickRow(int row, bool ctrl, bool shift) {
		TreeNode* node = m_Visible[size_t(row)];
		if (shift && MultiSelect && m_Anchor) {
			const auto anchor = std::find(m_Visible.begin(), m_Visible.end(), m_Anchor);
			if (anchor != m_Visible.end()) {
				const int a = int(anchor - m_Visible.begin());
				if (!ctrl) { m_SelectedNodes.clear(); m_IndexedSelection = 0; }
				for (int i = std::min(a, row); i <= std::max(a, row); ++i)
					AppendSelected(m_Visible[size_t(i)]);
				PublishSelection(node);
				Notify();
				return;
			}
		}
		if (ctrl && MultiSelect) {
			auto nodes = m_SelectedNodes;
			if (std::erase(nodes, node) == 0) nodes.push_back(node);
			m_Anchor = node;
			TreeNode* last = nodes.empty() ? nullptr : nodes.back();
			SetSelection(std::move(nodes), last);
			Notify();
			return;
		}
		m_Anchor = node;
		SetSelection({ node }, node);
		Notify();
	}

	void TreeView::CommitRename(Document& document, bool focusRow) {
		if (m_Renaming.empty()) return;
		std::string_view text;
		if (document.GetText(RenameKey(), text)) m_RenameText = text;
		TreeNode* node = Find(m_Renaming);
		m_Renaming.clear();
		if (node && !m_RenameText.empty() && m_RenameText != node->Label) {
			node->Label = m_RenameText;
			m_FlatDirty = true;
			if (NodeRenamed) NodeRenamed(node->Key, node->Label);
		}
		// A click elsewhere ends the rename too; what it focused keeps the focus.
		if (node && focusRow) {
			const auto it = std::find(m_Visible.begin(), m_Visible.end(), node);
			if (it != m_Visible.end()) m_FocusRow = int(it - m_Visible.begin());
		}
		Notify();
	}

	bool TreeView::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) {
			// The drag of a row ends at its source; anything else is not the tree's.
			return false;
		}
		if (!m_Enabled) return true;
		if (e.Id == m_First && ClearOnEmptyClick && !e.Related) {
			// The root also receives events from its children. Only a click starting and ending on the background clears.
			const Key hit = document.Hovered();
			const bool empty = hit == m_First || hit == ScrollKey();
			if (e.Type == EventType::PointerDown) {
				m_EmptyPressed = empty;
				m_EmptyX = e.X;
				m_EmptyY = e.Y;
			} else if (m_EmptyPressed && (e.Type == EventType::PointerMove || e.Type == EventType::PointerUp)) {
				const bool click = empty && std::hypot(e.X - m_EmptyX, e.Y - m_EmptyY) <= 5;
				m_EmptyPressed = click && e.Type != EventType::PointerUp;
				if (click && e.Type == EventType::PointerUp) ClearSelection();
			}
			return true;
		}
		if (e.Id == RenameKey()) {
			std::string_view text;
			if (e.Type == EventType::Edited && document.GetText(e.Id, text)) m_RenameText = text;
			else if (e.Type == EventType::Submitted || e.Type == EventType::Blur) CommitRename(document, e.Type == EventType::Submitted);
			return true;
		}
		const int row = RowOf(e.Id), arrow = RowOfPart(e.Id, 2), action = RowOfPart(e.Id, 10);
		switch (e.Type) {
		case EventType::Scroll:
			if (e.Id == ScrollKey()) {
				m_Offset = e.Value;
				if (int(m_Offset / RowHeight) != m_FirstShown) Notify();
			}
			return true;
		case EventType::Click:
			if (action >= 0) {
				if (NodeAction && !m_ReadOnly) NodeAction(m_Visible[size_t(action)]->Key);
				return true;
			}
			if (arrow >= 0) {
				TreeNode* node = m_Visible[size_t(arrow)];
				Expand(node->Key, !node->Expanded);
				return true;
			}
			if (row >= 0) {
				TreeNode* node = m_Visible[size_t(row)];
				const bool twice = m_LastClickRow == row && m_Clock - m_LastClickTime < k_DoubleClick;
				m_LastClickRow = twice ? -1 : row;
				m_LastClickTime = m_Clock;
				if (!m_Renaming.empty()) CommitRename(document);
				if (twice) {
					if (RenameOnDoubleClick && AllowRename && !m_ReadOnly) BeginRename(node->Key);
					else {
						if (!node->Children.empty()) Expand(node->Key, !node->Expanded);
						if (NodeActivated) NodeActivated(node->Key);
					}
					return true;
				}
				ClickRow(row, m_CtrlHeld, m_ShiftHeld);
			}
			return true;
		case EventType::ContextMenu: {
			const int at = row >= 0 ? row : RowOfPart(e.Id, 0) >= 0 ? RowOfPart(e.Id, 0) : RowOfPart(e.Id, 4);
			if (at < 0) return true;
			TreeNode* node = m_Visible[size_t(at)];
			if (std::find(m_SelectedNodes.begin(), m_SelectedNodes.end(), node) == m_SelectedNodes.end()) Select(node->Key);
			if (NodeContextMenu) NodeContextMenu(node->Key, e.X, e.Y);
			return true;
		}
		case EventType::DragStart:
			if (row >= 0) {
				m_Dragged = m_Visible[size_t(row)];
				m_LandingRow = -1;
				m_GhostX = e.X + 16;
				m_GhostY = e.Y + 18;
				Notify();
			}
			return true;
		case EventType::Drop:
			if (row >= 0 && m_Dragged) {
				TreeNode& target = *m_Visible[size_t(row)];
				Rect bounds;
				const TreeDrop position = document.GetBounds(e.Id, bounds) ? Position(target, bounds, e.Y) : TreeDrop::Inside;
				TreeNode& node = *m_Dragged;
				if (Allowed(node, target, position)) {
					TreeNode* parent;
					int index;
					Destination(target, position, parent, index);
					if (position == TreeDrop::Inside) target.Expanded = true;
					const std::string key = node.Key, parentKey = parent ? parent->Key : std::string();
					Move(key, parentKey, index);
					auto& siblings = parent ? parent->Children : m_Roots;
					const int at = int(std::find(siblings.begin(), siblings.end(), &node) - siblings.begin());
					if (NodeMoved) NodeMoved(key, parentKey, at);
				}
			}
			return true;
		case EventType::DragEnd:
		case EventType::DragCancel:
			if (m_Dragged) {
				m_Dragged = nullptr;
				m_LandingRow = -1;
				Notify();
			}
			return true;
		default:
			return true;
		}
	}

	bool TreeView::HandleKeys(Document& document, const Keys& keys) {
		m_CtrlHeld = keys.Ctrl();
		m_ShiftHeld = keys.Shift();
		if (!m_Enabled || !keys.Any()) return false;
		if (!m_Renaming.empty()) {
			if (keys.WasPressed(KeyCode::Escape)) {
				m_Renaming.clear();
				Notify();
				return true;
			}
			return false;
		}
		// Keys reach the tree while one of its rows has the focus.
		const int focusRow = RowOf(document.Focused());
		if (focusRow < 0 && !(Owns(document.Focused()) && document.FocusedField() == 0)) return false;
		Reflatten();
		if (m_Visible.empty()) return false;
		int current = -1;
		if (TreeNode* sel = m_Selected.empty() ? nullptr : Find(m_Selected)) {
			const auto it = std::find(m_Visible.begin(), m_Visible.end(), sel);
			if (it != m_Visible.end()) current = int(it - m_Visible.begin());
		}
		if (current < 0) current = std::max(0, focusRow);
		const int last = int(m_Visible.size()) - 1;
		auto go = [&](int row) {
			row = std::clamp(row, 0, last);
			if (keys.Shift() && MultiSelect && m_Anchor) ClickRow(row, false, true);
			else ClickRow(row, false, false);
			ScrollTo(row);
			m_FocusRow = row;
		};
		TreeNode* node = m_Visible[size_t(current)];
		if (keys.WasPressed(KeyCode::Down)) { go(current + 1); return true; }
		if (keys.WasPressed(KeyCode::Up)) { go(current - 1); return true; }
		if (keys.WasPressed(KeyCode::Home)) { go(0); return true; }
		if (keys.WasPressed(KeyCode::End)) { go(last); return true; }
		if (keys.WasPressed(KeyCode::PageDown)) { go(current + std::max(1, int(m_Viewport / RowHeight) - 1)); return true; }
		if (keys.WasPressed(KeyCode::PageUp)) { go(current - std::max(1, int(m_Viewport / RowHeight) - 1)); return true; }
		if (keys.WasPressed(KeyCode::Right)) {
			if (!node->Children.empty() && !node->Expanded) Expand(node->Key, true);
			else if (!node->Children.empty()) go(current + 1);
			return true;
		}
		if (keys.WasPressed(KeyCode::Left)) {
			if (!node->Children.empty() && node->Expanded) Expand(node->Key, false);
			else if (node->Parent) {
				const auto it = std::find(m_Visible.begin(), m_Visible.end(), node->Parent);
				if (it != m_Visible.end()) go(int(it - m_Visible.begin()));
			}
			return true;
		}
		if (keys.WasPressed(KeyCode::Enter) || keys.WasPressed(KeyCode::KpEnter)) {
			if (NodeActivated) NodeActivated(node->Key);
			return true;
		}
		if (keys.WasPressed(KeyCode::F2)) { BeginRename(node->Key); return true; }
		if (keys.WasPressed(KeyCode::Delete) && !m_SelectedNodes.empty() && !m_ReadOnly) {
			if (DeleteRequested) DeleteRequested();
			return true;
		}
		if (keys.Ctrl() && keys.WasPressed(KeyCode::A) && MultiSelect) {
			SetSelection(m_Visible, m_Visible.back());
			Notify();
			return true;
		}
		return false;
	}
}
