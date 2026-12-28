#include "KitInternal.hpp"

#include <utility>

namespace Funke::UI::Kit {
	using namespace Detail;

	namespace {
		constexpr double k_DoubleClick = .4;
		constexpr Funke::UI::Key k_GridMinor = 2, k_GridMajor = 3, k_WireLine = 4, k_BoxRect = 6, k_Empty = 7, k_ZoomBar = 16;
		constexpr Funke::UI::Key k_EdgeFirst = 4096, k_NodeFirst = 65536;
		constexpr int k_MaxEdges = int((k_NodeFirst - k_EdgeFirst) / 4), k_MaxNodes = int((NodeGraph::k_Range - k_NodeFirst) / 16);

		// Where the segment from the rect's center towards (tx, ty) leaves the rect.
		void RectEdge(float cx, float cy, float hw, float hh, float tx, float ty, float& x, float& y) {
			const float dx = tx - cx, dy = ty - cy;
			if (std::abs(dx) < 1e-4f && std::abs(dy) < 1e-4f) { x = cx; y = cy; return; }
			const float sx = std::abs(dx) > 1e-4f ? hw / std::abs(dx) : 1e9f;
			const float sy = std::abs(dy) > 1e-4f ? hh / std::abs(dy) : 1e9f;
			const float t = std::min({ sx, sy, 1.f });
			x = cx + dx * t;
			y = cy + dy * t;
		}

		float SegmentDistance(float px, float py, float ax, float ay, float bx, float by) {
			const float abx = bx - ax, aby = by - ay, len2 = abx * abx + aby * aby;
			const float t = len2 > 0 ? std::clamp(((px - ax) * abx + (py - ay) * aby) / len2, 0.f, 1.f) : 0.f;
			return std::hypot(px - (ax + abx * t), py - (ay + aby * t));
		}

		Widget GraphLabel(Funke::UI::Key id, Funke::UI::Key parent, uint32_t color, float size) {
			Widget w = Make(id, Kind::Text, parent);
			w.Height = -1;
			w.Foreground = color;
			w.FontSize = size;
			w.Overflow = TextOverflow::Ellipsis;
			w.Align = TextAlign::Center;
			w.Options = ExcludeSemantics;
			return w;
		}
	}

	NodeGraph::NodeGraph(Funke::UI::Key first) : Control(first, k_Range) { Apply(Palette::Dark()); }

	void NodeGraph::Apply(const Palette& p) {
		ApplyGlass(p);
		Background = p.IsGlass() ? 0x00000030 : p.IsDark ? p.Background : Mix(p.Background, p.Panel, .5f);
		GridColor = p.Line;
		GridMajorColor = Fade(p.Line, std::min(255u, (p.Line & 255u) * 3 / 2 + 4));
		NodeColor = p.IsGlass() ? p.Surface : p.IsDark ? p.Surface : p.Popup;
		TextColor = p.Text;
		MutedTextColor = p.MutedText;
		BorderColor = p.Border;
		AccentColor = p.Accent;
		EdgeColor = p.IsDark ? Mix(p.MutedText, p.Text, .25f) : p.MutedText;
		BoxColor = Fade(p.Accent, 0x30);
		ShadowColor = p.IsDark ? 0x00000070 : 0x1f263326;
		ButtonColor = p.IsGlass() ? p.Popup : p.Popup;
		Notify();
	}

	bool NodeGraph::IsNodeSelected(int node) const { return std::find(m_SelectedNodes.begin(), m_SelectedNodes.end(), node) != m_SelectedNodes.end(); }

	void NodeGraph::SetSelection(std::vector<int> nodes, int edge) {
		m_SelectedNodes = std::move(nodes);
		m_SelectedEdge = edge;
		Notify();
	}

	void NodeGraph::BeginConnect(int node) {
		if (node < 0 || node >= int(Nodes.size())) return;
		m_Wire = node;
		m_WireByClick = true;
		m_Mode = Mode::None;
		m_Hover = -1;
		Notify();
	}

	void NodeGraph::CancelConnect() {
		if (m_Wire < 0) return;
		m_Wire = -1;
		m_WireByClick = false;
		if (m_Mode == Mode::Wire) m_Mode = Mode::None;
		Notify();
	}

	void NodeGraph::FinishWire(int target) {
		const int source = m_Wire;
		m_Wire = -1;
		m_WireByClick = false;
		m_Mode = Mode::None;
		Notify();
		if (source < 0 || target < 0 || target == source || target >= int(Nodes.size()) || !Nodes[size_t(target)].CanConnectTo) return;
		if (ConnectRequested) ConnectRequested(source, target);
	}

	void NodeGraph::ZoomAt(float factor, float canvasX, float canvasY) {
		if (!(factor > 0)) return;
		const float x = canvasX - m_X, y = canvasY - m_Y;
		const float next = std::clamp(Zoom * factor, MinZoom, MaxZoom);
		// The graph point under (x, y) stays under it.
		PanX = x - (x - PanX) * next / Zoom;
		PanY = y - (y - PanY) * next / Zoom;
		Zoom = next;
		m_Fitted = false;
		Notify();
	}

	void NodeGraph::Pan(float dx, float dy) {
		PanX += dx;
		PanY += dy;
		m_Fitted = false;
		Notify();
	}

	void NodeGraph::FrameAll(float margin) {
		if (m_Width < 50 || m_Height < 50) { m_PendingFrame = true; m_PendingMargin = margin; return; }
		m_PendingFrame = false;
		m_PendingMargin = margin;
		m_Fitted = !Nodes.empty();
		if (Nodes.empty()) {
			Zoom = 1;
			PanX = m_Width * .5f;
			PanY = m_Height * .5f;
			Notify();
			return;
		}
		float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
		for (const GraphNode& n : Nodes) {
			left = std::min(left, n.X - WidthOf(n) * .5f);
			right = std::max(right, n.X + WidthOf(n) * .5f);
			top = std::min(top, n.Y - HeightOf(n) * .5f);
			bottom = std::max(bottom, n.Y + HeightOf(n) * .5f);
		}
		const float fit = std::min((m_Width - 2 * margin) / std::max(1.f, right - left), (m_Height - 2 * margin) / std::max(1.f, bottom - top));
		Zoom = std::clamp(fit, MinZoom, std::min(1.f, MaxZoom));
		PanX = m_Width * .5f - (left + right) * .5f * Zoom;
		PanY = m_Height * .5f - (top + bottom) * .5f * Zoom;
		Notify();
	}

	int NodeGraph::NodeAt(float x, float y) const {
		// Chosen nodes draw in front, so they are hit first.
		const auto selected = SelectionFlags(Nodes.size(), m_SelectedNodes);
		for (int pass = 0; pass < 2; ++pass)
			for (int i = std::min(int(Nodes.size()), k_MaxNodes) - 1; i >= 0; --i) {
				if ((pass == 0) != selected.Contains(i)) continue;
				const GraphNode& n = Nodes[size_t(i)];
				const float hw = WidthOf(n) * .5f * Zoom, hh = HeightOf(n) * .5f * Zoom;
				const float cx = ToScreenX(n.X), cy = ToScreenY(n.Y);
				if (x >= cx - hw && x <= cx + hw && y >= cy - hh && y <= cy + hh) return i;
			}
		return -1;
	}

	bool NodeGraph::EdgeCurve(int edge, Curve& c) const {
		const GraphEdge& e = Edges[size_t(edge)];
		if (e.From < 0 || e.To < 0 || e.From >= int(Nodes.size()) || e.To >= int(Nodes.size()) || e.From == e.To) return false;
		const GraphNode& a = Nodes[size_t(e.From)];
		const GraphNode& b = Nodes[size_t(e.To)];
		const float ax = ToScreenX(a.X), ay = ToScreenY(a.Y), bx = ToScreenX(b.X), by = ToScreenY(b.Y);
		const float dx = bx - ax, dy = by - ay, len = std::hypot(dx, dy);
		if (len < 1) return false;
		// Each edge bends to its own left, so edges both ways between two nodes curve apart; repeats of an edge bend further.
		bool reverse = false;
		int repeat = 0;
		for (int i = 0; i < int(Edges.size()); ++i) {
			const GraphEdge& o = Edges[size_t(i)];
			if (o.From == e.To && o.To == e.From) reverse = true;
			if (i < edge && o.From == e.From && o.To == e.To) ++repeat;
		}
		const float nx = -dy / len, ny = dx / len;
		float bend = std::clamp(len * (reverse ? .14f : .06f), (reverse ? 12.f : 4.f) * Zoom, 60 * Zoom) + float(repeat) * 14 * Zoom;
		// The quadratic's apex sits halfway to its control point.
		c.CX = (ax + bx) * .5f + nx * bend * 2;
		c.CY = (ay + by) * .5f + ny * bend * 2;
		RectEdge(ax, ay, WidthOf(a) * .5f * Zoom, HeightOf(a) * .5f * Zoom, c.CX, c.CY, c.X0, c.Y0);
		RectEdge(bx, by, WidthOf(b) * .5f * Zoom + 1, HeightOf(b) * .5f * Zoom + 1, c.CX, c.CY, c.X1, c.Y1);
		return std::hypot(c.X1 - c.X0, c.Y1 - c.Y0) > 2;
	}

	int NodeGraph::EdgeAt(float x, float y) const {
		const float reach = std::max(6.f, 5 * Zoom);
		int best = -1;
		float bestDistance = reach;
		for (int i = 0; i < std::min(int(Edges.size()), k_MaxEdges); ++i) {
			if (!Edges[size_t(i)].Selectable) continue;
			Curve c;
			if (!EdgeCurve(i, c)) continue;
			float px = c.X0, py = c.Y0;
			for (int s = 1; s <= 24; ++s) {
				const float t = float(s) / 24, u = 1 - t;
				const float qx = u * u * c.X0 + 2 * u * t * c.CX + t * t * c.X1, qy = u * u * c.Y0 + 2 * u * t * c.CY + t * t * c.Y1;
				const float d = SegmentDistance(x, y, px, py, qx, qy);
				if (d <= bestDistance) { bestDistance = d; best = i; }
				px = qx;
				py = qy;
			}
		}
		return best;
	}

	bool NodeGraph::Contains(const Document& document, float x, float y) const {
		Rect b;
		return document.GetBounds(CanvasKey(), b) && b.Contains(x, y);
	}

	bool NodeGraph::NodePosition(const Document& document, int node, float& x, float& y) const {
		Rect b;
		if (node < 0 || node >= int(Nodes.size()) || !document.GetBounds(CanvasKey(), b)) return false;
		x = b.X + ToScreenX(Nodes[size_t(node)].X);
		y = b.Y + ToScreenY(Nodes[size_t(node)].Y);
		return true;
	}

	bool NodeGraph::EdgePosition(const Document& document, int edge, float& x, float& y) const {
		Rect b;
		Curve c;
		if (edge < 0 || edge >= int(Edges.size()) || !document.GetBounds(CanvasKey(), b) || !EdgeCurve(edge, c)) return false;
		x = b.X + (c.X0 + 2 * c.CX + c.X1) * .25f;
		y = b.Y + (c.Y0 + 2 * c.CY + c.Y1) * .25f;
		return true;
	}

	bool NodeGraph::HandlePosition(const Document& document, int node, float& x, float& y) const {
		Rect b;
		if (node < 0 || node >= int(Nodes.size()) || !document.GetBounds(CanvasKey(), b)) return false;
		const GraphNode& n = Nodes[size_t(node)];
		x = b.X + ToScreenX(n.X) + WidthOf(n) * .5f * Zoom;
		y = b.Y + ToScreenY(n.Y);
		return true;
	}

	bool NodeGraph::HandleShown(int node) const {
		if (!AllowConnect || m_ReadOnly || !m_Enabled || m_Wire >= 0 || m_Mode != Mode::None || node < 0 || node >= int(Nodes.size())) return false;
		if (!Nodes[size_t(node)].CanConnectFrom) return false;
		return node == m_Hover || (m_SelectedNodes.size() == 1 && m_SelectedNodes.front() == node);
	}

	void NodeGraph::Choose(int node, bool add) {
		if (add && MultiSelect) {
			const auto it = std::find(m_SelectedNodes.begin(), m_SelectedNodes.end(), node);
			if (it != m_SelectedNodes.end()) m_SelectedNodes.erase(it);
			else m_SelectedNodes.push_back(node);
		} else if (!IsNodeSelected(node) || m_SelectedNodes.size() > 1 || m_SelectedEdge >= 0) m_SelectedNodes = { node };
		m_SelectedEdge = -1;
		if (SelectionChanged) SelectionChanged();
		Notify();
	}

	void NodeGraph::Build(WidgetTree& tree, Funke::UI::Key parent) {
		Widget root = Make(m_First, Kind::Stack, parent);
		root.Options = RootOptions(ClipChildren);
		tree.Add(root, {}, Kit::Text("nodeGraph.name", "Node graph"));
		const Funke::UI::Key canvasKey = CanvasKey();
		Widget canvas = Make(canvasKey, Kind::Stack, m_First);
		canvas.Background = Background;
		canvas.Options = PointerEvents | ClipChildren | ExcludeSemantics;
		if (DropGroup && !m_ReadOnly) {
			canvas.Options |= DropTarget;
			canvas.DragGroup = DropGroup;
			canvas.Accent = Fade(AccentColor, 0x40);
		}
		tree.Add(canvas);
		const float width = std::max(m_Width, 1.f), height = std::max(m_Height, 1.f), z = Zoom;

		// Lines closer than this read as a texture behind the nodes: zoomed out, only the major ones stay.
		constexpr float minorStep = 14;
		if (ShowGrid && GridSize * z * 4 >= minorStep) {
			// Minor lines every GridSize, major ones every fourth, moving with the pan.
			std::string minor, major;
			const float step = GridSize * z;
			const auto lines = [&](float pan, float extent, float across, bool vertical) {
				const float first = std::ceil(-pan / step);
				for (float k = first; pan + k * step <= extent; k += 1) {
					const float at = pan + k * step;
					const bool isMajor = std::fmod(std::abs(k), 4.f) < .5f;
					if (!isMajor && step < minorStep) continue;
					std::string& out = isMajor ? major : minor;
					if (vertical) { AppendPathPoint(out, 'M', at, 0); AppendPathPoint(out, 'L', at, across); }
					else { AppendPathPoint(out, 'M', 0, at); AppendPathPoint(out, 'L', across, at); }
				}
			};
			lines(PanX, width, height, true);
			lines(PanY, height, width, false);
			Widget minorPath = Make(m_First + k_GridMinor, Kind::Path, canvasKey);
			minorPath.BorderWidth = 1;
			minorPath.BorderColor = GridColor;
			minorPath.Options = ExcludeSemantics;
			tree.Add(minorPath, minor);
			Widget majorPath = Make(m_First + k_GridMajor, Kind::Path, canvasKey);
			majorPath.BorderWidth = 1;
			majorPath.BorderColor = GridMajorColor;
			majorPath.Options = ExcludeSemantics;
			tree.Add(majorPath, major);
		}

		// An arrow along a quadratic curve, its head at the end.
		const float head = std::max(7.f, 10 * z), stroke = EdgeWidth * std::max(.7f, z);
		const auto arrow = [&](Funke::UI::Key id, const Curve& c, uint32_t color, float lineWidth, bool dashed, uint32_t halo, int32_t zIndex) {
			float dx = c.X1 - c.CX, dy = c.Y1 - c.CY;
			const float len = std::max(std::hypot(dx, dy), 1e-3f);
			dx /= len;
			dy /= len;
			const float bx = c.X1 - dx * head, by = c.Y1 - dy * head;
			std::string line;
			AppendPathPoint(line, 'M', c.X0, c.Y0);
			AppendPathPoint(line, 'Q', c.CX, c.CY);
			AppendPathPoint(line, ' ', c.X1 - dx * head * .7f, c.Y1 - dy * head * .7f);
			if (halo) {
				Widget glow = Make(id + 2, Kind::Path, canvasKey);
				glow.BorderWidth = lineWidth + 5;
				glow.BorderColor = halo;
				glow.ZIndex = zIndex;
				glow.Options = ExcludeSemantics;
				tree.Add(glow, line);
			}
			Widget path = Make(id, Kind::Path, canvasKey);
			path.BorderWidth = lineWidth;
			path.BorderColor = color;
			if (dashed) path.Gap = 5 * std::max(.7f, z);
			path.ZIndex = zIndex;
			path.Options = ExcludeSemantics;
			tree.Add(path, line);
			std::string tip;
			AppendPathPoint(tip, 'M', c.X1, c.Y1);
			AppendPathPoint(tip, 'L', bx - dy * head * .5f, by + dx * head * .5f);
			AppendPathPoint(tip, 'L', bx + dy * head * .5f, by - dx * head * .5f);
			tip += 'Z';
			Widget arrowHead = Make(id + 1, Kind::Path, canvasKey);
			arrowHead.Background = color;
			arrowHead.ZIndex = zIndex;
			arrowHead.Options = ExcludeSemantics;
			tree.Add(arrowHead, tip);
		};
		const int edges = std::min(int(Edges.size()), k_MaxEdges);
		for (int i = 0; i < edges; ++i) {
			Curve c;
			if (!EdgeCurve(i, c)) continue;
			const GraphEdge& e = Edges[size_t(i)];
			const bool chosen = i == m_SelectedEdge;
			arrow(EdgeKey(i), c, chosen ? AccentColor : e.Color ? e.Color : EdgeColor, chosen ? stroke + 1 : stroke, e.Dashed, chosen ? Fade(AccentColor, 0x40) : 0, 0);
		}

		const int nodes = std::min(int(Nodes.size()), k_MaxNodes);
		// Text shrinks with the zoom only down to a readable size; long titles end in an ellipsis instead.
		const float textZoom = std::max(z, .8f);
		// The node under the pointer can be gone since it last moved.
		const int target = m_Wire >= 0 && m_Hover < nodes ? m_Hover : -1;
		const auto selected = SelectionFlags(nodes, m_SelectedNodes);
		for (int i = 0; i < nodes; ++i) {
			const GraphNode& n = Nodes[size_t(i)];
			const float w = WidthOf(n) * z, h = HeightOf(n) * z, radius = std::min(8 * z * m_Round, h * .5f);
			const bool chosen = selected.Contains(i);
			const Funke::UI::Key key = NodeKey(i);
			Widget frame = Make(key, Kind::Stack, canvasKey);
			frame.X = ToScreenX(n.X) - w * .5f;
			frame.Y = ToScreenY(n.Y) - h * .5f;
			frame.Width = w;
			frame.Height = h;
			frame.Radius = radius;
			frame.Background = n.Color ? n.Color : NodeColor;
			frame.ShadowColor = ShadowColor;
			frame.ShadowBlur = 12 * z;
			frame.ShadowY = 3 * z;
			frame.ZIndex = chosen ? 2 : 1;
			frame.Options = ClipChildren | ExcludeSemantics;
			tree.Add(frame);
			if (n.Stripe) {
				Widget stripe = Make(key + 1, Kind::Box, key);
				stripe.Width = std::max(3.f, 4 * z);
				stripe.Background = n.Stripe;
				stripe.Options = ExcludeSemantics;
				tree.Add(stripe);
			}
			const float pad = 10 * z + (n.Stripe ? 3 * z : 0);
			const float iconSize = n.Glyph.Empty() ? 0 : std::round(FontSize * 1.1f * textZoom);
			if (iconSize > 0) {
				Widget icon = MakeIcon(key + 5, key, n.Glyph, iconSize, n.IconColor ? n.IconColor : MutedTextColor, 1.8f);
				icon.X = pad;
				icon.AlignY = .5f;
				tree.Add(icon, IconText(n.Glyph));
			}
			const float left = pad + (iconSize > 0 ? iconSize + 6 * z : 0);
			Widget column = Make(key + 2, Kind::Column, key);
			column.X = left;
			column.Width = std::max(w - left - pad, 1.f);
			column.Height = -1;
			column.AlignY = .5f;
			column.Gap = 1;
			column.Options = ExcludeSemantics;
			tree.Add(column);
			Widget title = GraphLabel(key + 3, key + 2, n.TextColor ? n.TextColor : TextColor, FontSize * textZoom);
			tree.Add(title, n.Title);
			// A node too low for two lines keeps its name whole.
			if (!n.Subtitle.empty() && h >= FontSize * textZoom * 2.6f) {
				Widget subtitle = GraphLabel(key + 4, key + 2, MutedTextColor, FontSize * .82f * textZoom);
				tree.Add(subtitle, n.Subtitle);
			}
			if (n.Progress >= 0) {
				Widget bar = Make(key + 7, Kind::Box, key);
				bar.X = 6 * z;
				bar.Y = h - 5 * z;
				bar.Width = std::max((w - 12 * z) * std::clamp(n.Progress, 0.f, 1.f), 1.f);
				bar.Height = std::max(2.f, 2.5f * z);
				bar.Radius = 2;
				bar.Background = AccentColor;
				bar.Options = ExcludeSemantics;
				tree.Add(bar);
			}
			// The outline on top, so the stripe does not cover its left edge.
			const bool lit = chosen || n.Highlighted || i == target;
			Widget outline = Make(key + 6, Kind::Box, key);
			outline.Radius = radius;
			outline.BorderWidth = lit ? 2.f : 1.f;
			outline.BorderColor = lit ? AccentColor : n.BorderColor ? n.BorderColor : BorderColor;
			outline.ZIndex = 10;
			outline.Options = ExcludeSemantics;
			tree.Add(outline);
			if (HandleShown(i)) {
				// The connect handle on the right edge.
				const float r = std::max(4.f, 5.5f * z);
				Widget handle = Make(key + 8, Kind::Box, canvasKey);
				handle.X = ToScreenX(n.X) + w * .5f - r;
				handle.Y = ToScreenY(n.Y) - r;
				handle.Width = handle.Height = 2 * r;
				handle.Radius = r;
				handle.Background = AccentColor;
				handle.BorderWidth = 1.5f;
				handle.BorderColor = n.Color ? n.Color : NodeColor;
				handle.ZIndex = 3;
				handle.Options = ExcludeSemantics;
				tree.Add(handle);
			}
		}

		if (m_Wire >= 0 && m_Wire < nodes) {
			// The edge being made follows the pointer, or snaps onto the node it would join.
			const GraphNode& from = Nodes[size_t(m_Wire)];
			const float fx = ToScreenX(from.X), fy = ToScreenY(from.Y);
			float tx = m_PointerX, ty = m_PointerY;
			if (target >= 0 && target != m_Wire) {
				const GraphNode& to = Nodes[size_t(target)];
				RectEdge(ToScreenX(to.X), ToScreenY(to.Y), WidthOf(to) * .5f * z + 1, HeightOf(to) * .5f * z + 1, fx, fy, tx, ty);
			}
			Curve c;
			c.CX = (fx + tx) * .5f;
			c.CY = (fy + ty) * .5f;
			c.X1 = tx;
			c.Y1 = ty;
			RectEdge(fx, fy, WidthOf(from) * .5f * z, HeightOf(from) * .5f * z, tx, ty, c.X0, c.Y0);
			if (std::hypot(c.X1 - c.X0, c.Y1 - c.Y0) > head) arrow(m_First + k_WireLine, c, AccentColor, stroke + .5f, true, 0, 4);
		}

		if (m_Mode == Mode::Box && m_Started) {
			Widget box = Make(m_First + k_BoxRect, Kind::Box, canvasKey);
			box.X = std::min(m_DownX, m_PointerX);
			box.Y = std::min(m_DownY, m_PointerY);
			box.Width = std::max(std::abs(m_PointerX - m_DownX), 1.f);
			box.Height = std::max(std::abs(m_PointerY - m_DownY), 1.f);
			box.Background = BoxColor;
			box.BorderWidth = 1;
			box.BorderColor = AccentColor;
			box.ZIndex = 5;
			box.Options = ExcludeSemantics;
			tree.Add(box);
		}

		if (Nodes.empty() && !EmptyText.empty()) {
			Widget text = GraphLabel(m_First + k_Empty, canvasKey, MutedTextColor, FontSize);
			text.Width = -1;
			text.AlignX = .5f;
			text.AlignY = .5f;
			tree.Add(text, EmptyText);
		}

		if (ShowZoomButtons) {
			const float size = std::round(FontSize * 1.7f);
			Widget bar = Make(m_First + k_ZoomBar, Kind::Row, m_First);
			bar.Width = -1;
			bar.Height = size + 6;
			bar.AlignX = 1;
			bar.AlignY = 1;
			bar.X = -10;
			bar.Y = -10;
			bar.Padding = 3;
			bar.Gap = 2;
			bar.Radius = m_Round >= 1.5f ? (size + 6) * .5f : 5 * m_Round;
			bar.Background = ButtonColor;
			bar.BorderWidth = 1;
			bar.BorderColor = BorderColor;
			bar.ShadowColor = ShadowColor;
			bar.ShadowBlur = 10;
			bar.ShadowY = 2;
			bar.ZIndex = 20;
			MakeGlass(bar);
			tree.Add(bar);
			const auto button = [&](Funke::UI::Key id, std::string_view text, std::string_view tip, float buttonWidth, uint32_t color) {
				Widget b = Make(id, Kind::Button, m_First + k_ZoomBar);
				b.Width = buttonWidth;
				b.Height = size;
				b.Padding = 0;
				b.Radius = m_Round >= 1.5f ? size * .5f : 4 * m_Round;
				b.FontSize = FontSize * .95f;
				b.Background = k_Clear;
				b.BorderWidth = -1;
				b.Foreground = color;
				AddTip(tree, b, text, tip, tip);
			};
			std::string percent = std::to_string(int(std::lround(Zoom * 100))) + "%";
			button(ZoomOutKey(), "\xE2\x88\x92", Kit::Text("nodeGraph.zoomOut", "Zoom out"), size, TextColor);
			button(ZoomResetKey(), percent, Kit::Text("nodeGraph.actualSize", "Actual size"), size * 1.9f, MutedTextColor);
			button(ZoomInKey(), "+", Kit::Text("nodeGraph.zoomIn", "Zoom in"), size, TextColor);
			button(FitKey(), Kit::Text("nodeGraph.fit", "Fit"), Kit::Text("nodeGraph.fitAll", "Frame all nodes"), size * 1.6f, TextColor);
		}
	}

	void NodeGraph::Update(Document& document, float dt) {
		m_Clock += dt;
		Rect b;
		if (!document.GetBounds(CanvasKey(), b)) return;
		m_X = b.X;
		m_Y = b.Y;
		if (std::abs(b.Width - m_Width) > .5f || std::abs(b.Height - m_Height) > .5f) {
			m_Width = b.Width;
			m_Height = b.Height;
			// A framed graph stays framed as the panel changes size, until the user pans or zooms.
			if (m_Fitted) m_PendingFrame = true;
			Notify();
		}
		if (m_PendingFrame && m_Width >= 50 && m_Height >= 50) FrameAll(m_PendingMargin);
		// Hover shows the connect handle; while an edge is being made, it follows the pointer.
		float px = 0, py = 0;
		if (m_Mode != Mode::None || !document.GetPointer(px, py)) return;
		const float x = px - b.X, y = py - b.Y;
		int hover = b.Contains(px, py) ? NodeAt(x, y) : -1;
		if (hover < 0 && m_Hover >= 0 && m_Hover < int(Nodes.size()) && m_Wire < 0) {
			// The handle sticks out of its node: keep the node hovered while the pointer is on it.
			const GraphNode& n = Nodes[size_t(m_Hover)];
			if (std::hypot(x - (ToScreenX(n.X) + WidthOf(n) * .5f * Zoom), y - ToScreenY(n.Y)) <= 10) hover = m_Hover;
		}
		const bool moved = m_Wire >= 0 && (std::abs(x - m_PointerX) > .1f || std::abs(y - m_PointerY) > .1f);
		if (m_Wire >= 0) { m_PointerX = x; m_PointerY = y; }
		if (hover != m_Hover || moved) {
			m_Hover = hover;
			Notify();
		}
	}

	bool NodeGraph::HandleKeys(Document&, const Keys& keys) {
		m_Ctrl = keys.Ctrl();
		if (keys.WasPressed(KeyCode::Escape) && m_Wire >= 0) {
			CancelConnect();
			return true;
		}
		return false;
	}

	bool NodeGraph::HandleEvent(Document& document, const Event& e) {
		if (!Owns(e.Id)) return false;
		if (!m_Enabled) return true;
		if (e.Type == EventType::Click) {
			const float cx = m_X + m_Width * .5f, cy = m_Y + m_Height * .5f;
			if (e.Id == ZoomOutKey()) ZoomAt(1 / 1.25f, cx, cy);
			else if (e.Id == ZoomInKey()) ZoomAt(1.25f, cx, cy);
			else if (e.Id == ZoomResetKey()) ZoomAt(1 / Zoom, cx, cy);
			else if (e.Id == FitKey()) FrameAll();
			return true;
		}
		if (e.Id != CanvasKey()) return true;
		Rect b;
		if (!document.GetBounds(CanvasKey(), b)) return true;
		const float x = e.X - b.X, y = e.Y - b.Y;
		switch (e.Type) {
		case EventType::PointerDown: {
			document.ClaimPointer(e.Id);
			m_DownX = m_PointerX = x;
			m_DownY = m_PointerY = y;
			m_Started = false;
			m_Mode = Mode::None;
			if (m_Wire >= 0 && m_WireByClick) {
				FinishWire(NodeAt(x, y));
				return true;
			}
			for (int i = 0; i < int(Nodes.size()); ++i) {
				if (!HandleShown(i)) continue;
				const GraphNode& n = Nodes[size_t(i)];
				if (std::hypot(x - (ToScreenX(n.X) + WidthOf(n) * .5f * Zoom), y - ToScreenY(n.Y)) > std::max(8.f, 7 * Zoom)) continue;
				m_Mode = Mode::Wire;
				m_Wire = i;
				m_WireByClick = false;
				m_Hover = -1;
				Notify();
				return true;
			}
			const int node = NodeAt(x, y);
			if (node >= 0) {
				const bool twice = node == m_LastDownNode && m_Clock - m_LastDown < k_DoubleClick;
				m_LastDown = twice ? -1 : m_Clock;
				m_LastDownNode = twice ? -1 : node;
				if (twice) {
					if (NodeActivated) NodeActivated(node);
					return true;
				}
				// A press on one of several chosen nodes keeps them, so that a drag moves them all; a click chooses it alone on release.
				const bool group = !m_Ctrl && !m_ReadOnly && m_SelectedNodes.size() > 1 && IsNodeSelected(node);
				if (!group) Choose(node, m_Ctrl);
				if (m_ReadOnly || !IsNodeSelected(node)) return true;
				m_Mode = Mode::Move;
				m_Pressed = group ? node : -1;
				m_Origins.clear();
				for (int s : m_SelectedNodes) {
					m_Origins.push_back(Nodes[size_t(s)].X);
					m_Origins.push_back(Nodes[size_t(s)].Y);
				}
				return true;
			}
			m_LastDownNode = -1;
			const int edge = EdgeAt(x, y);
			if (edge >= 0) {
				m_SelectedNodes.clear();
				m_SelectedEdge = edge;
				if (SelectionChanged) SelectionChanged();
				Notify();
				return true;
			}
			m_Mode = Mode::Box;
			m_BoxBase = m_Ctrl ? m_SelectedNodes : std::vector<int>{};
			return true;
		}
		case EventType::PointerMove: {
			m_PointerX = x;
			m_PointerY = y;
			if (m_Mode == Mode::Wire) {
				const int hover = NodeAt(x, y);
				m_Hover = hover >= 0 && hover != m_Wire && Nodes[size_t(hover)].CanConnectTo ? hover : -1;
				Notify();
				return true;
			}
			if (m_Mode == Mode::None) return true;
			if (!m_Started && std::abs(x - m_DownX) < 3 && std::abs(y - m_DownY) < 3) return true;
			if (m_Mode == Mode::Move) {
				if (!m_Started) {
					m_Started = true;
					if (MoveBegan) MoveBegan();
				}
				const float dx = (x - m_DownX) / Zoom, dy = (y - m_DownY) / Zoom;
				for (size_t i = 0; i < m_SelectedNodes.size() && i * 2 + 1 < m_Origins.size(); ++i) {
					GraphNode& n = Nodes[size_t(m_SelectedNodes[i])];
					if (!n.Movable) continue;
					n.X = m_Origins[i * 2] + dx;
					n.Y = m_Origins[i * 2 + 1] + dy;
					if (Snap > 0) {
						n.X = std::round(n.X / Snap) * Snap;
						n.Y = std::round(n.Y / Snap) * Snap;
					}
				}
				if (NodesMoved) NodesMoved();
				Notify();
				return true;
			}
			// Box selection: every node the box touches, plus what was chosen before with Ctrl.
			m_Started = true;
			const float x0 = std::min(m_DownX, x), x1 = std::max(m_DownX, x), y0 = std::min(m_DownY, y), y1 = std::max(m_DownY, y);
			std::vector<int> chosen = m_BoxBase;
			const auto selected = SelectionFlags(Nodes.size(), m_BoxBase);
			for (int i = 0; i < int(Nodes.size()); ++i) {
				const GraphNode& n = Nodes[size_t(i)];
				const float hw = WidthOf(n) * .5f * Zoom, hh = HeightOf(n) * .5f * Zoom, cx = ToScreenX(n.X), cy = ToScreenY(n.Y);
				const bool touches = cx + hw >= x0 && cx - hw <= x1 && cy + hh >= y0 && cy - hh <= y1;
				if (touches && !selected.Contains(i)) chosen.push_back(i);
			}
			if (!MultiSelect && chosen.size() > 1) chosen.resize(1);
			if (chosen != m_SelectedNodes || m_SelectedEdge >= 0) {
				m_SelectedNodes = std::move(chosen);
				m_SelectedEdge = -1;
				if (SelectionChanged) SelectionChanged();
			}
			Notify();
			return true;
		}
		case EventType::PointerUp: {
			const Mode mode = m_Mode;
			const bool started = m_Started;
			m_Mode = Mode::None;
			m_Started = false;
			if (mode == Mode::Wire) {
				const int targetNode = NodeAt(x, y);
				FinishWire(targetNode);
			} else if (mode == Mode::Move && started) {
				if (MoveEnded) MoveEnded();
			} else if (mode == Mode::Move && m_Pressed >= 0 && m_Pressed < int(Nodes.size())) {
				Choose(m_Pressed, false);
			} else if (mode == Mode::Box && !started && !m_Ctrl && (!m_SelectedNodes.empty() || m_SelectedEdge >= 0)) {
				// A click on empty space clears the choice.
				m_SelectedNodes.clear();
				m_SelectedEdge = -1;
				if (SelectionChanged) SelectionChanged();
			}
			m_Pressed = -1;
			Notify();
			return true;
		}
		case EventType::ContextMenu: {
			if (m_Wire >= 0) CancelConnect();
			const int node = NodeAt(x, y);
			const int edge = node < 0 ? EdgeAt(x, y) : -1;
			if (node >= 0 && !IsNodeSelected(node)) Choose(node, false);
			else if (edge >= 0 && edge != m_SelectedEdge) {
				m_SelectedNodes.clear();
				m_SelectedEdge = edge;
				if (SelectionChanged) SelectionChanged();
				Notify();
			}
			if (ContextMenu) ContextMenu(node, edge, e.X, e.Y, ToGraphX(x), ToGraphY(y));
			return true;
		}
		case EventType::Drop:
			if (Dropped && !m_ReadOnly) Dropped(ToGraphX(x), ToGraphY(y), e.Related);
			return true;
		default:
			return true;
		}
	}
}
