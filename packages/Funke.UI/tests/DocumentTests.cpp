#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
#include "../src/PathShape.hpp"
#include "../src/RoundedPixels.hpp"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <string>
#include <vector>

using namespace Funke::UI;

static size_t s_Allocations;
void* operator new(size_t size) {
	++s_Allocations;
	if (void* p = std::malloc(size ? size : 1)) return p;
	throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

static void RoundedPixelTests() {
	using namespace RoundedPixels;
	assert((Snap({ 10.375f, 20.75f, 100, 36 }) == Rect{ 10, 21, 100, 36 }));
	assert((Snap({ -.25f, .375f, 100.5f, 36.375f }) == Rect{ 0, 0, 100, 37 }));
	for (int radius : { 1, 4, 9, 18, 64 }) {
		double area = 0;
		for (int y = 0; y < radius; ++y) {
			for (int x = 0; x < radius; ++x) {
				const float outer = Coverage(x, y, radius);
				const float inner = Coverage(x - 1, y - 1, radius - 1);
				assert(outer == Coverage(y, x, radius));
				assert(outer >= inner && outer <= 1 && inner >= 0);
				area += outer - inner;
			}
		}
		// One quadrant of a one-pixel ring, including the two ends adjoining straight edges.
		assert(std::abs(area - 3.141592653589793 * .25 * (2 * radius - 1)) < .01);
		assert(Coverage(radius, 0, radius) == 1 && Coverage(radius - 1, -1, radius - 1) == 0);
	}
}

static void IncrementalDocumentTests() {
	Document doc;
	Widget widgets[] = {
		{ .Id = 1, .Type = Kind::Stack, .Padding = 2, .Accent = 0xff0000ff },
		{ .Id = 2, .Parent = 1, .Type = Kind::Text, .Width = -1, .Height = 24, .TextLength = 1 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Progress, .Width = 100, .Height = 10, .Y = 30, .Value = .5f },
		{ .Id = 4, .Parent = 1, .Type = Kind::Button, .Width = 60, .Height = 30, .Y = 50 }
	};
	assert(doc.Submit(widgets, "A"));
	doc.Layout(200, 150);
	assert(doc.Paint()[2].Color == 0xff0000ff);
	const auto initial = doc.GetStats();
	widgets[2].Accent = 0x00ff00ff;
	assert(doc.Submit(widgets, "A") && doc.Paint()[2].Color == 0x00ff00ff);
	assert(doc.SetValue(3, .75f) && doc.Paint()[2].Bounds.Width == 75);
	const float width = doc.Paint()[0].Bounds.Width;
	assert(doc.SetText(2, "Another label") && doc.Paint()[0].Bounds.Width > width);
	assert(doc.Paint()[0].Text == "Another label");
	assert(doc.SetGeometry(4, { 80, 50, 60, 30 }));
	assert(doc.HitTest(90, 60) == 4 && doc.HitTest(10, 60) != 4);
	assert(doc.GetStats().Layouts == initial.Layouts && doc.GetStats().Paints == initial.Paints);
	assert(doc.SetGeometry(4, { 400, 50, 60, 30 }) && doc.Paint().size() == 3);
	assert(doc.SetGeometry(4, { 0, 50, 60, 30 }) && doc.Paint().size() == 4);
	widgets[2].Accent = 0;
	widgets[0].Accent = 0xabcdefff;
	assert(doc.Submit(widgets, "A") && doc.Paint()[2].Color == 0xabcdefff);
	assert(!doc.Submit(widgets, "") && doc.Paint()[0].Text == "A");
	auto prefix = std::span(widgets).first(3);
	assert(doc.Submit(prefix, "A") && doc.Paint().size() == 3 && doc.GetChildren(1, {}) == 2);
	assert(doc.Submit(widgets, "A") && doc.Paint().size() == 4 && doc.GetChildren(1, {}) == 3);
	assert(doc.SetFocus(4) && doc.Submit(prefix, "A") && !doc.Focused());
	widgets[3].Parent = 99;
	assert(!doc.Submit(widgets, "A") && doc.GetChildren(1, {}) == 2);
	widgets[0].Type = Kind::Row;
	assert(doc.Submit(prefix, "A"));
	doc.Paint();
	Rect before, after;
	assert(doc.GetBounds(3, before) && doc.SetText(2, "Wider"));
	assert(doc.GetBounds(3, after) && after.X > before.X);
}

static void ResizeAndThemeTests() {
	Document doc;
	Theme theme;
	Widget widgets[] = {
		{ .Id = 1 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Button, .Width = 80, .Height = 24, .X = 100, .ZIndex = 3 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Progress, .Options = Disabled, .Height = 8, .Y = 30, .Value = .25f, .WidthPercent = 50 },
		{ .Id = 4, .Parent = 1, .Type = Kind::Text, .Width = -1, .Height = -1, .Y = 40, .AlignX = 1, .Padding = 2, .TextLength = 3 },
		{ .Id = 5, .Parent = 1, .Type = Kind::Button, .Height = 24, .Background = 0xabcdef88 },
		{ .Id = 6, .Parent = 1, .Type = Kind::Progress, .Width = 90, .Height = 10, .Y = 60, .Value = .7f, .Accent = 0x112233ff }
	};
	assert(doc.Submit(widgets, "One"));
	auto compare = [&](float width) {
		Document fresh;
		assert(fresh.SetTheme(theme) && fresh.Submit(widgets, "One"));
		fresh.Layout(width, 100);
		doc.Layout(width, 100);
		const auto actual = doc.Paint(), expected = fresh.Paint();
		assert(actual.size() == expected.size());
		for (size_t i = 0; i < actual.size(); ++i) {
			const auto& a = actual[i];
			const auto& b = expected[i];
			assert(a.Owner == b.Owner && a.Bounds == b.Bounds && a.Clip == b.Clip && a.Color == b.Color);
			assert(a.Text == b.Text && a.FontSize == b.FontSize && a.Radius == b.Radius && a.Ring == b.Ring);
		}
		for (float x : { 50.f, 105.f, 150.f, 210.f }) assert(doc.HitTest(x, 10) == fresh.HitTest(x, 10));
	};
	compare(200);
	compare(300);
	theme.Foreground = 0xbbccddee;
	theme.Surface = 0x2468ace0;
	theme.Accent = 0x345678ff;
	assert(doc.SetTheme(theme));
	compare(300);
	theme.FontSize = 31;
	assert(doc.SetTheme(theme));
	compare(220);
	assert(doc.GetStats().Layouts == 1 && doc.GetStats().Paints == 1);
	compare(130);
	compare(90);
	compare(200);
	widgets[1].X = 180;
	assert(doc.SetGeometry(2, { 180, 0, 80, 24 }));
	compare(190);
	compare(310);
	widgets[1].ZIndex = -1;
	assert(doc.Submit(widgets, "One"));
	compare(310);
	theme.BorderWidth = 2;
	assert(doc.SetTheme(theme));
	compare(200);
	theme.Accent = 0x144448ff;
	assert(doc.SetTheme(theme));
	compare(200);

	for (auto& w : widgets) w.ZIndex = 0;
	theme.BorderWidth = 0;
	assert(doc.SetTheme(theme) && doc.Submit(widgets, "One"));
	compare(210);
	auto prefix = std::span(widgets).first(4);
	const auto paints = doc.GetStats().Paints;
	assert(doc.Submit(std::span(widgets).first(5), "One") && doc.Submit(prefix, "One"));
	assert(doc.HitTest(50, 10) == 1);
	assert(doc.Submit(std::span(widgets).first(5), "One") && doc.Submit(widgets, "One"));
	compare(230);
	assert(doc.GetStats().Paints == paints);
}

static void LayoutTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Row, .Options = SafeArea, .Padding = 5, .Gap = 5 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Box, .Width = 50 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Button },
		{ .Id = 4, .Parent = 1, .Type = Kind::Text, .Weight = 2, .TextLength = 3 },
	};
	assert(tree.Submit(ui, "abc"));
	tree.Layout(390, 100, { 10, 0, 10, 0 });
	Rect r;
	assert(tree.GetBounds(3, r) && (r == Rect{ 70, 5, 100, 90 }));
	assert(tree.GetBounds(4, r) && (r == Rect{ 175, 5, 200, 90 }));
	assert(tree.Paint().back().Text == "abc");
	assert(tree.SetText(4, "abcdefg"));
	assert(tree.Paint().back().Text == "abcdefg");
	assert(tree.GetStats().Layouts == 1 && tree.GetStats().Paints == 1);
	ui[2].Parent = 4;
	assert(!tree.Submit(ui, "abc"));
	ui[2].Parent = 1;
	assert(!tree.Submit(ui, "ab"));
	ui[2].Value = std::numeric_limits<float>::quiet_NaN();
	assert(!tree.Submit(ui, "abc"));
	assert(tree.Paint().back().Text == "abcdefg");
	assert(!tree.SetValue(1, ui[2].Value));
}

static void InputTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Button },
		{ .Id = 2, .Type = Kind::Toggle, .Width = 50, .Duration = .5f },
		{ .Id = 3, .Type = Kind::Button, .Options = Disabled },
	};
	assert(tree.Submit(ui));
	tree.Layout(200, 100);
	Event events[16];
	assert(tree.Update({ 10, 10, 0, true, true }, 0).Pointer);
	tree.Update({ 10, 10, 0, false, false, true }, 0);
	assert(tree.Poll(events) == 2 && events[0].Type == EventType::Focus && events[1].Type == EventType::Change);
	assert(events[1].Id == 2 && events[1].Value == 1);
	tree.Paint();
	tree.Update({ 10, 10 }, .25f);
	// Halfway through its animation the switch fill is half faded in and the knob is mid-track.
	bool halfFill = false, midKnob = false;
	for (const auto& d : tree.Paint()) {
		halfFill |= d.Bounds.Width == 50 && d.Bounds.Height == 32 && (d.Color & 255) == 128;
		midKnob |= d.Color == 0xffffffff && d.Bounds.X > 12.83f && d.Bounds.X < 12.85f;
	}
	assert(halfFill && midKnob);
	std::swap(ui[0], ui[1]);
	ui[0].Value = 1;
	assert(tree.Submit(ui));
	tree.Update({ .Activate = true }, .25f);
	assert(tree.Poll(events) == 1 && events[0].Id == 2 && events[0].Value == 0);
	tree.Update({ .Next = true }, 0);
	tree.Update({ .Activate = true }, 0);
	assert(tree.Poll(events) == 3 && events[2].Type == EventType::Click && events[2].Id == 1);
	tree.Update({ 5, 5, 0, true, true }, 0);
	tree.Update({ 210, 10, 0, false, false, true }, 0);
	assert(tree.Poll(events) == 0);
	ui[1].Type = Kind::Slider;
	assert(tree.Submit(ui));
	tree.Update({ 50, 20, 0, true, true }, 0);
	tree.Update({ 220, 20, 0, false, false, true }, 0);
	float value;
	assert(tree.GetValue(1, value) && value == 1);
}

static void ScrollTests() {
	{
		Document list;
		Widget rows[] = {
			{ .Id = 1, .Type = Kind::Scroll, .Options = NoScrollbar },
			{ .Id = 2, .Parent = 1, .Height = 600 },
			{ .Id = 3, .Parent = 2, .Type = Kind::Button, .Height = 20 },
			{ .Id = 4, .Parent = 2, .Type = Kind::Button, .Height = 20, .Y = 500 },
			{ .Id = 5, .Parent = 2, .Type = Kind::Button, .Height = 10, .Y = 470, .MinHeight = 50 }
		};
		assert(list.Submit(rows));
		list.Layout(150, 100);
		assert(list.HitTest(10, 10) == 3 && list.Paint().size() == 1);
		assert(list.SetScroll(1, 500));
		assert(list.HitTest(10, 10) == 5 && list.Paint().size() == 2);
		assert(list.ScrollIntoView(3) && list.HitTest(10, 10) == 3);
		assert(list.ScrollIntoView(4) && list.Paint().size() == 2);
		assert(list.Semantics().size() == 5);
	}
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Scroll, .Options = NoScrollbar, .Height = 75 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Button, .Height = 60 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Progress, .Height = 60 },
		{ .Id = 4, .Parent = 1, .Type = Kind::Button, .Height = 60 },
	};
	assert(tree.Submit(ui));
	tree.Layout(200, 100);
	assert(tree.Paint().back().Clip.Height == 15);
	tree.Update({ 10, 50, 0, true, true }, 0);
	tree.Update({ 10, 10, 0, false, true }, 0);
	tree.Update({ 10, 10, 0, false, false, true }, 0);
	Event events[8];
	assert(tree.Poll(events) == 2 && events[1].Type == EventType::Scroll && events[1].Value == 40);
	assert(tree.SetScroll(1, 200));
	tree.Paint();
	float value;
	assert(tree.GetValue(1, value) && value == 105);
	assert(tree.Submit(ui));
	tree.Paint();
	assert(tree.GetValue(1, value) && value == 105);
	tree.Layout(200, 10);
	tree.Paint();
	assert(tree.SetValue(3, .4f));
	assert(!tree.Update({ 10, 95 }, 0).Pointer);
}

// Scroll views show a thumb at their end edge only while the content overflows; it widens under the mouse, drags
// proportionally (also outside the bar), pages from the track, sits on the left right to left and fades on touch.
static void ScrollbarTests() {
	auto near = [](float a, float b) { return std::abs(a - b) < .01f; };
	auto build = [](Document& tree, uint32_t options, int rows) {
		std::vector<Widget> ui = { { .Id = 1, .Type = Kind::Scroll, .Options = options, .Width = 200, .Height = 100 } };
		const bool across = options & Horizontal;
		for (int i = 0; i < rows; ++i)
			ui.push_back({ .Id = Key(10 + i), .Parent = 1, .Type = Kind::Box, .Width = across ? 50.f : 0.f, .Height = across ? 0.f : 50.f,
				.Background = 0x334455ff });
		assert(tree.Submit(ui));
		tree.Layout(400, 400);
	};
	// The entire hover strip stays clear, including for mirrored and horizontal lists.
	{
		Document tree;
		Rect row;
		build(tree, 0, 2);
		assert(tree.GetBounds(10, row) && row.Width == 200);
		build(tree, 0, 10);
		assert(tree.GetBounds(10, row) && row.Width == 189);
		build(tree, RightToLeft, 10);
		assert(tree.GetBounds(10, row) && row.X == 211 && row.Width == 189);
		build(tree, Horizontal, 10);
		assert(tree.GetBounds(10, row) && row.Height == 89);
		build(tree, NoScrollbar, 10);
		assert(tree.GetBounds(10, row) && row.Width == 200);
	}
	// A strip that forces another wrap line must also extend the scroll range.
	{
		Document tree;
		Widget widgets[] = {
			{ .Id = 1, .Type = Kind::Scroll, .Width = 100, .Height = 30 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Wrap, .Height = -1 },
			{ .Id = 3, .Parent = 2, .Type = Kind::Box, .Width = 50, .Height = 40 },
			{ .Id = 4, .Parent = 2, .Type = Kind::Box, .Width = 50, .Height = 40 },
		};
		assert(tree.Submit(widgets));
		tree.Layout(100, 100);
		ScrollMetrics metrics;
		assert(tree.GetScroll(1, metrics) && metrics.Limit == 50);
		assert(tree.SetScroll(1, 50));
		Rect last;
		assert(tree.GetBounds(4, last) && last.Y + last.Height == 30);
	}
	// The bar's draws, track first when shown, then the thumb.
	auto bars = [](Document& tree, std::vector<Draw>& out) {
		out.clear();
		for (const auto& d : tree.Paint()) if (d.Owner == 1) out.push_back(d);
	};
	std::vector<Draw> found;
	{
		Document tree;
		build(tree, 0, 2);
		bars(tree, found);
		assert(found.empty());
		build(tree, 0, 10);
		bars(tree, found);
		// Content 500 in a viewport of 100: the thumb is a fifth of the 96 track, but at least 18 long.
		assert(found.size() == 1 && near(found[0].Bounds.X, 192) && near(found[0].Bounds.Y, 2) && near(found[0].Bounds.Width, 6)
			&& near(found[0].Bounds.Height, 19.2f) && near(found[0].Radius, 3));
		assert(tree.SetScroll(1, 200));
		bars(tree, found);
		assert(found.size() == 1 && near(found[0].Bounds.Y, 2 + (96 - 19.2f) * .5f));
		assert(tree.SetScroll(1, 0));
		// Hovered, the bar widens and shows its track; the box under it does not take the hover.
		tree.Update({ 195, 50 }, 0);
		bars(tree, found);
		assert(found.size() == 2 && near(found[0].Bounds.X, 189) && near(found[0].Bounds.Width, 9) && near(found[0].Bounds.Height, 96));
		assert(near(found[1].Bounds.Height, 19.2f) && found[1].Color != found[0].Color);
		// Dragging the thumb by 38.4 (half the free track) scrolls half the limit, and keeps going outside the bar.
		Event events[16];
		tree.Poll(events);
		tree.Update({ 195, 10, 0, true, true }, 0);
		tree.Update({ 195, 48.4f, 0, false, true }, 0);
		ScrollMetrics m;
		assert(tree.GetScroll(1, m) && near(m.Offset, 200));
		tree.Update({ 20, 87.2f, 0, false, true }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 400));
		tree.Update({ 20, 87.2f, 0, false, false, true }, 0);
		// Scroll events of one view merge in the queue: the latest offset is reported, and no click.
		const size_t count = tree.Poll(events);
		assert(count == 1 && events[0].Type == EventType::Scroll && near(events[0].Value, 400));
		// The track pages a viewport toward the press.
		tree.Update({ 195, 20, 0, true, true }, 0);
		tree.Update({ 195, 20, 0, false, false, true }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 300));
		// Hovering and painting the bar allocates nothing once warm.
		tree.Update({ 194, 50 }, 0);
		tree.Paint();
		const size_t before = s_Allocations;
		for (int i = 0; i < 4; ++i) { tree.Update({ 194.f + float(i % 2), 50 }, .016f); tree.Paint(); }
		assert(s_Allocations == before);
		// Wheel scrolling still works over the bar.
		tree.Update({ 195, 50, 1 }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 260));
	}
	{
		Document tree;
		build(tree, NoScrollbar, 10);
		bars(tree, found);
		assert(found.empty());
		// Without the bar the press at the edge drags the content as before.
		tree.Update({ 195, 50, 0, true, true }, 0);
		tree.Update({ 195, 20, 0, false, true }, 0);
		tree.Update({ 195, 20, 0, false, false, true }, 0);
		ScrollMetrics m;
		assert(tree.GetScroll(1, m) && near(m.Offset, 30));
	}
	{
		Document tree;
		build(tree, RightToLeft, 10);
		bars(tree, found);
		// The view sits at the right of the 400 wide surface; its bar hugs its left edge.
		assert(found.size() == 1 && near(found[0].Bounds.X, 202));
		build(tree, Horizontal, 10);
		bars(tree, found);
		assert(found.size() == 1 && near(found[0].Bounds.Y, 92) && near(found[0].Bounds.Height, 6) && near(found[0].Bounds.Width, 196 * .4f));
		// Right to left, a horizontal list starts at its right edge, and so does its thumb.
		build(tree, Horizontal | RightToLeft, 10);
		bars(tree, found);
		assert(found.size() == 1 && near(found[0].Bounds.X + found[0].Bounds.Width, 398));
		assert(tree.SetScroll(1, 300));
		bars(tree, found);
		assert(found.size() == 1 && near(found[0].Bounds.X, 202));
	}
	{
		// After touch input the bar is a thin indicator that shows while the view moves and fades within a second.
		Document tree;
		build(tree, 0, 10);
		tree.Touch(3, Contact::Begin, 50, 50);
		tree.Touch(3, Contact::Move, 50, 20);
		bars(tree, found);
		assert(found.size() == 1 && near(found[0].Bounds.Width, 3) && near(found[0].Bounds.X, 195));
		tree.Touch(3, Contact::End, 50, 20);
		tree.Update({}, .5f);
		bars(tree, found);
		assert(found.size() == 1 && (found[0].Color & 255) == (0xf3f6fa40u & 255));
		tree.Update({}, .35f);
		bars(tree, found);
		assert(found.size() == 1 && (found[0].Color & 255) < 0x40);
		tree.Update({}, .3f);
		bars(tree, found);
		assert(found.empty());
		// The mouse moving brings the desktop bar back.
		tree.Update({ 100, 50 }, 0);
		bars(tree, found);
		assert(found.size() == 1 && near(found[0].Bounds.Width, 6));
	}
	{
		// The theme sets the colors and thickness.
		Document tree;
		assert(tree.SetTheme({ .Scrollbar = 0x11223344, .ScrollbarHover = 0x55667788, .ScrollbarWidth = 10 }));
		build(tree, 0, 10);
		bars(tree, found);
		assert(found.size() == 1 && found[0].Color == 0x11223344 && near(found[0].Bounds.Width, 10));
		assert(!tree.SetTheme({ .ScrollbarWidth = 100 }));
	}
	{
		Document tree;
		tree.SetScrollbarArrows(true);
		assert(tree.SetTheme({ .FontSize = 15, .ScrollbarWidth = 8.5f }));
		build(tree, 0, 10);
		bars(tree, found);
		assert(found.size() == 5 && found[0].Radius > 0 && found[1].Ring > 0 && found[2].Path && found[3].Path);
		const Rect thumb = found.back().Bounds;
		assert(near(thumb.Width, 8.5f) && near(thumb.Y, 16));
		tree.Update({ 193, 95, 0, true, true }, 0);
		ScrollMetrics m;
		assert(tree.GetScroll(1, m) && near(m.Offset, 45));
		tree.Update({ 193, 95, 0, false, true }, .2f);
		assert(tree.GetScroll(1, m) && near(m.Offset, 45));
		tree.Update({ 193, 95, 0, false, true }, .15f);
		assert(tree.GetScroll(1, m) && near(m.Offset, 90));
		tree.Update({ 193, 95, 0, false, false, true }, 0);
		tree.Update({ 193, 5, 0, true, true }, 0);
		tree.Update({ 193, 5, 0, false, false, true }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 45));
		tree.Update({ 193, 72, 0, true, true }, 0);
		tree.Update({ 193, 72, 0, false, false, true }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 145));
		bars(tree, found);
		assert(near(found.back().Bounds.Width, thumb.Width));
		tree.Update({ 193, found.back().Bounds.Y + 5, 0, true, true }, 0);
		tree.Update({ 193, 110, 0, false, false, true }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 400));
		build(tree, Horizontal | RightToLeft, 10);
		assert(tree.SetScroll(1, 0));
		tree.Update({ 206, 93, 0, true, true }, 0);
		tree.Update({ 206, 93, 0, false, false, true }, 0);
		assert(tree.GetScroll(1, m) && near(m.Offset, 45));
		tree.SetScrollbarArrows(false);
		tree.Update({}, 0);
		bars(tree, found);
		assert(found.size() == 1);
	}
}

static void VirtualListTests() {
	Document tree;
	WidgetTree builder;
	auto build = [&](float offset) {
		builder.Clear();
		builder.VirtualList({ .Id = 1, .Type = Kind::Scroll, .Options = NoScrollbar, .Height = 100 }, 2, 100,
			100000, 20, offset, [](WidgetTree& ui, uint32_t, Widget row) {
				row.Type = Kind::Button;
				ui.Add(row, "row");
			});
		assert(builder.Count() <= 12 && builder.Submit(tree));
	};
	build(0);
	tree.Layout(200, 200);
	assert(tree.Paint().size() == 10);
	assert(tree.SetScroll(1, 1500000));
	build(1500000);
	Rect item;
	assert(tree.GetBounds(75100, item) && item.Y == 0);
	assert(!tree.GetBounds(100, item));
	assert(tree.Paint().size() == 10);
}

static void AdvancedTests() {
	Document tree;
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::TextField, .Height = 40 }, "Text")
		.Add({ .Id = 2, .Type = Kind::Slider, .Width = 100, .Height = 20, .Y = 50 })
		.Add({ .Id = 3, .Type = Kind::Button, .Width = 100, .Height = 30, .Y = 80, .Material = 444 })
		.Add({ .Id = 4, .Type = Kind::RichText, .Height = 40, .Y = 120 }, "<b>Rich</b>");
	assert(builder.Submit(tree));
	tree.Layout(300, 180);
	assert(tree.Paint().back().Rich);
	tree.Update({ .Next = true }, 0);
	assert(tree.FocusedField() == 1);
	assert(tree.Edit(EditAction::SelectAll) && tree.Selection() == "Text");
	assert(tree.Edit(EditAction::Insert, "A\xc3\xa9\n"));
	assert(tree.Edit(EditAction::Backspace));
	std::string_view text;
	assert(tree.GetText(1, text) && text == "A");
	assert(tree.Edit(EditAction::Home));
	assert(tree.Edit(EditAction::Right, {}, true) && tree.Selection() == "A");
	assert(tree.Edit(EditAction::Delete) && tree.GetText(1, text) && text.empty());
	assert(tree.Edit(EditAction::Submit));
	assert(tree.Touch(9, Contact::Begin, 15, 55));
	assert(tree.Touch(10, Contact::Begin, 10, 90));
	assert(tree.Touch(9, Contact::Move, 75, 55));
	assert(tree.Touch(10, Contact::Cancel, 10, 90));
	assert(!tree.Touch(10, Contact::End, 10, 90));
	assert(tree.Touch(10, Contact::Begin, 10, 90));
	assert(tree.Touch(10, Contact::End, 10, 90));
	assert(tree.Touch(9, Contact::End, 80, 55));
	// The knob's center follows the finger, so the value maps over the track minus one knob width.
	float f;
	Rect track;
	assert(tree.GetBounds(2, track));
	const float knobSize = std::min(track.Height, track.Width);
	const float expected = (80 - track.X - knobSize / 2) / (track.Width - knobSize);
	assert(tree.GetValue(2, f) && f > expected - .001f && f < expected + .001f);
	assert(tree.Animate(3, { { 100, 0, 1, .5f }, 1, .5f, Curve::Linear, 2, 1 }));
	tree.Update({}, 1);
	Rect b;
	assert(tree.GetBounds(3, b) && b.X == 50);
	bool material = false;
	for (auto draw : tree.Paint()) if (draw.Material == 444) material = true;
	assert(material);
	tree.Update({}, 1.5f);
	Pose pose;
	assert(tree.GetPose(3, pose) && pose.X == 0 && pose.Opacity == 1);
	Event events[32];
	bool clicked = false, submitted = false, finished = false;
	for (size_t i = 0, count = tree.Poll(events); i < count; ++i) {
		clicked |= events[i].Type == EventType::Click && events[i].Id == 3;
		submitted |= events[i].Type == EventType::Submitted && events[i].Id == 1;
		finished |= events[i].Type == EventType::AnimationEnd;
	}
	assert(clicked && submitted && finished);
}

static void CaretTests() {
	static int measures = 0;
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { ++measures; return float(text.size()); }, 1);
	Widget field{ .Id = 1, .Type = Kind::TextField, .TextLength = 10000 };
	assert(tree.Submit({ &field, 1 }, std::string(10000, 'a')));
	tree.Layout(12000, 50);
	// Field text starts 12 units in from the left edge (the default inset).
	tree.Update({ .X = 8812, .Y = 20, .Down = true }, 0);
	assert(tree.Edit(EditAction::Home, {}, true) && tree.Selection().size() == 8800);
	assert(measures < 24);
	assert(tree.Edit(EditAction::Insert, "\n") && tree.Selection().size() == 8800);
	assert(tree.SetText(1, "a\xf0\x9f\x98\x8a" "bc"));
	tree.Update({ .X = 16, .Y = 20, .Down = true }, 0);
	assert(tree.Edit(EditAction::End, {}, true) && tree.Selection() == "bc");
	field.Options = ReadOnly;
	assert(tree.Submit({ &field, 1 }, std::string(10000, 'b')));
	assert(tree.Edit(EditAction::SelectAll) && !tree.Edit(EditAction::Delete));
	assert(tree.Selection().size() == 10000);
}

static void FontRevisionTests() {
	Document tree;
	static float advance = 10.f;
	auto measure = [](std::string_view text, float) { return advance * text.size(); };
	tree.SetMeasure(measure, 1);
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::Text, .Width = -1, .Height = 20 }, "test");
	assert(builder.Submit(tree));
	tree.Layout(200, 200);
	Rect bounds;
	assert(tree.GetBounds(1, bounds) && bounds.Width == 40);
	advance = 15.f;
	tree.SetMeasure(measure, 2);
	tree.Layout(200, 200);
	assert(tree.GetBounds(1, bounds) && bounds.Width == 60);
}

static void RichEditingTests() {
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1,
		[](std::string_view text, float) {
			// Markup tags take no room, as in the text renderer.
			float width = 0;
			for (size_t i = 0; i < text.size(); ++i)
				if (text[i] == '<') i = text.find('>', i);
				else width += 11;
			return width;
		});
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::TextField, .Options = Multiline | RichEditing, .Width = 300, .Height = 100, .Padding = 6, .FontSize = 12 },
		"Hi <b>bold</b> &lt;x&gt; <mark=#ffcc00>lit</mark>");
	builder.Add({ .Id = 2, .Type = Kind::Button, .Width = 40, .Height = 30, .Y = 150 }, "B");
	assert(builder.Submit(tree));
	tree.Layout(400, 400);
	std::string_view text;
	// Markup comes back as written, with a full color for the highlight.
	assert(tree.GetText(1, text) && text == "Hi <b>bold</b> &lt;x&gt; <mark=#ffcc00ff>lit</mark>");
	assert(tree.SetFocus(1));
	// Selections count the plain text: "bold" is bytes 3..7.
	assert(tree.SetSelection(3, 7) && tree.Selection() == "bold");
	TextFormat format;
	assert(tree.GetFormat(1, format) && format.Styles == StyleBold && !format.Bullets);
	// A toolbar takes focus; the field keeps its selection and formats it.
	assert(tree.SetFocus(2));
	assert(tree.Format(1, FormatAction::Italic) && tree.FocusedField() == 1 && tree.Selection() == "bold");
	assert(tree.GetText(1, text) && text == "Hi <b><i>bold</i></b> &lt;x&gt; <mark=#ffcc00ff>lit</mark>");
	assert(tree.Format(1, FormatAction::Bold));
	assert(tree.GetText(1, text) && text == "Hi <i>bold</i> &lt;x&gt; <mark=#ffcc00ff>lit</mark>");
	// Undo brings the bold back; redo removes it again.
	assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text == "Hi <b><i>bold</i></b> &lt;x&gt; <mark=#ffcc00ff>lit</mark>");
	assert(tree.Edit(EditAction::Redo) && tree.GetText(1, text) && text == "Hi <i>bold</i> &lt;x&gt; <mark=#ffcc00ff>lit</mark>");
	// Typed text takes the style before it; a style toggled with no selection applies to what comes next.
	assert(tree.SetSelection(7, 7) && tree.Edit(EditAction::Insert, "er"));
	assert(tree.GetText(1, text) && text == "Hi <i>bolder</i> &lt;x&gt; <mark=#ffcc00ff>lit</mark>");
	assert(tree.Format(1, FormatAction::Italic) && tree.Format(1, FormatAction::Underline) && tree.Edit(EditAction::Insert, "!"));
	assert(tree.GetFormat(1, format) && format.Styles == StyleUnderline);
	assert(tree.GetText(1, text) && text.starts_with("Hi <i>bolder</i><u>!</u> &lt;x&gt;"));
	// Colors, then bullets on two paragraphs, a continued bullet and Enter on an empty one.
	assert(tree.SetSelection(0, 2) && tree.Format(1, FormatAction::Color, 0x3366ffff));
	assert(tree.GetText(1, text) && text.starts_with("<color=#3366ffff>Hi</color> "));
	assert(tree.SetText(1, "one\ntwo") && tree.SetFocus(1) && tree.SetSelection(1, 5));
	assert(tree.Format(1, FormatAction::Bullets) && tree.GetText(1, text) && text == "\xe2\x80\xa2 one\n\xe2\x80\xa2 two");
	assert(tree.GetFormat(1, format) && format.Bullets && tree.Selection() == "ne\n\xe2\x80\xa2 t");
	assert(tree.Edit(EditAction::DocumentEnd) && tree.Edit(EditAction::NewLine));
	assert(tree.GetText(1, text) && text == "\xe2\x80\xa2 one\n\xe2\x80\xa2 two\n\xe2\x80\xa2 ");
	assert(tree.Edit(EditAction::NewLine) && tree.GetText(1, text) && text == "\xe2\x80\xa2 one\n\xe2\x80\xa2 two\n");
	assert(tree.SetSelection(0, 0) && tree.Format(1, FormatAction::Bullets) && tree.GetText(1, text) && text == "one\n\xe2\x80\xa2 two\n");
	// Bold text measures with the rich measure, so the caret after it moves further right.
	assert(tree.SetText(1, "<b>ab</b>cd") && tree.SetFocus(1) && tree.SetSelection(2, 2));
	bool caretAtBold = false;
	for (const auto& d : tree.Paint())
		if (d.Text.empty() && d.Bounds.Width == 1.5f && std::abs(d.Bounds.X - (6 + 22)) < .5f) caretAtBold = true;
	assert(caretAtBold);
	// Plain fields keep their text as it is.
	Document plain;
	Widget field{ .Id = 1, .Type = Kind::TextField, .Options = Multiline };
	assert(plain.Submit(std::span(&field, 1), {}) && plain.SetText(1, "<b>x</b>") && plain.GetText(1, text) && text == "<b>x</b>");
}

// Headings, sizes, links, numbered lists and inline images in rich fields and RichText labels.
static void RichTextTests() {
	// Plain text is half the size per byte; the rich measure (bold faces) adds a tenth, tags take no room.
	auto plainWidth = [](std::string_view text, float size) { return text.size() * size * .5f; };
	auto richWidth = [](std::string_view text, float size) {
		float width = 0;
		for (size_t i = 0; i < text.size(); ++i)
			if (text[i] == '<') i = text.find('>', i);
			else width += size * .55f;
		return width;
	};
	const std::string_view image = "\xef\xbf\xbc";
	std::string_view text;
	TextFormat format;
	{
		Document tree;
		tree.SetMeasure(plainWidth, 1, richWidth);
		WidgetTree builder;
		const std::string markup = "<h1>Title</h1>\n<li>one\n<li>two\nsee <link=https://funke.dev/a?b=1>docs</link> <size=30>big</size> "
			"<img=1234 w=20 h=16> end";
		builder.Add({ .Id = 1, .Type = Kind::TextField, .Options = Multiline | RichEditing, .Width = 400, .Height = 300, .Padding = 6, .FontSize = 12 }, markup);
		assert(builder.Submit(tree));
		tree.Layout(500, 400);
		// The markup comes back as written; the plain text has counted numbers and one character for the image.
		assert(tree.GetText(1, text) && text == markup);
		assert(tree.SetFocus(1) && tree.Edit(EditAction::SelectAll));
		assert(tree.Selection() == std::string("Title\n1. one\n2. two\nsee docs big ") + std::string(image) + " end");
		// Lines are as tall as their largest text or image: 21.6 * 1.3, two of 12 * 1.3, then 30 + 30 * .3.
		const auto draws = tree.Paint();
		const Draw* heading = nullptr;
		const Draw* big = nullptr;
		const Draw* picture = nullptr;
		bool linkInk = false;
		for (const auto& d : draws) {
			if (d.Rich && d.Text == "<b>Title</b>") heading = &d;
			if (d.Rich && d.Text == "big") big = &d;
			if (d.Texture == 1234) picture = &d;
			linkInk |= d.Rich && d.Text.find("<color=#6cb4ffff>docs</color>") != std::string_view::npos;
		}
		assert(heading && std::abs(heading->FontSize - 21.6f) < .01f && std::abs(heading->Bounds.Y - 4) < .01f);
		assert(big && big->FontSize == 30 && picture && picture->Bounds.Width == 20 && picture->Bounds.Height == 16 && linkInk);
		const float baseline = 4 + 21.6f * 1.3f + 2 * 15.6f + 30;
		assert(std::abs(big->Bounds.Y + 30 - baseline) < .01f && std::abs(picture->Bounds.Y + 16 - baseline) < .01f);
		// A click in the third line lands there; with even line heights it would hit the fourth.
		tree.Update({ .X = 390, .Y = 4 + 21.6f * 1.3f + 15.6f + 7, .Down = true }, 0);
		tree.Update({ .X = 390, .Y = 4 + 21.6f * 1.3f + 15.6f + 7, .Up = true }, 0);
		TextSelection range;
		assert(tree.GetSelection(range) && range.Caret == 19 && range.Anchor == 19);
		// The image is one character: the caret steps over it and Backspace removes it whole; undo brings it back.
		const int after = int(std::string_view("Title\n1. one\n2. two\nsee docs big ").size() + image.size());
		assert(tree.SetSelection(after, after) && tree.Edit(EditAction::Left) && tree.GetSelection(range) && range.Caret == after - 3);
		assert(tree.Edit(EditAction::Right) && tree.Edit(EditAction::Backspace));
		assert(tree.GetText(1, text) && text.find("<img=") == text.npos && text.ends_with("</size>  end"));
		assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text == markup);
		// Ctrl+click on the link opens it; a plain click only places the caret.
		Event events[16];
		tree.Poll(events);
		const float linkY = 4 + 21.6f * 1.3f + 2 * 15.6f + 20, linkX = 6 + 4 * 6 + 6;
		tree.Update({ .X = linkX, .Y = linkY, .Down = true }, 0);
		tree.Update({ .X = linkX, .Y = linkY, .Up = true }, 0);
		auto opened = [&](float& value) {
			bool found = false;
			for (size_t i = 0, count = tree.Poll(events); i < count; ++i)
				if (events[i].Type == EventType::Link) { found = true; value = events[i].Value; }
			return found;
		};
		float link = -1;
		assert(!opened(link));
		tree.Update({ .X = linkX, .Y = linkY, .Down = true, .Command = true }, 0);
		tree.Update({ .X = linkX, .Y = linkY, .Up = true, .Command = true }, 0);
		assert(opened(link) && link == 0);
		std::string_view url;
		assert(tree.GetLink(1, 0, url) && url == "https://funke.dev/a?b=1" && !tree.GetLink(1, 1, url));
		// The format shows the link at the caret, the size of the selection and the heading of its paragraph.
		assert(tree.GetFormat(1, format) && format.Link == 1);
		assert(tree.SetSelection(0, 2) && tree.GetFormat(1, format) && format.Heading == 1 && format.Styles == 0);
	}
	{
		Document tree;
		tree.SetMeasure(plainWidth, 1, richWidth);
		Widget field{ .Id = 1, .Type = Kind::TextField, .Options = Multiline | RichEditing, .Width = 400, .Height = 300, .FontSize = 12 };
		assert(tree.Submit({ &field, 1 }));
		tree.Layout(500, 400);
		// Numbers on three paragraphs, one more with Enter, and Enter on the empty item ends the list.
		assert(tree.SetText(1, "a\nb\nc") && tree.SetFocus(1) && tree.Edit(EditAction::SelectAll));
		assert(tree.Format(1, FormatAction::Numbers) && tree.GetText(1, text) && text == "<li>a\n<li>b\n<li>c");
		assert(tree.GetFormat(1, format) && format.Numbers && !format.Bullets);
		assert(tree.Edit(EditAction::DocumentEnd) && tree.Edit(EditAction::NewLine) && tree.Edit(EditAction::Insert, "d"));
		assert(tree.Edit(EditAction::SelectAll) && tree.Selection() == "1. a\n2. b\n3. c\n4. d");
		assert(tree.Edit(EditAction::DocumentEnd) && tree.Edit(EditAction::NewLine) && tree.Edit(EditAction::NewLine));
		assert(tree.Edit(EditAction::SelectAll) && tree.Selection() == "1. a\n2. b\n3. c\n4. d\n");
		// Removing an item counts the rest again, and one undo takes both back.
		assert(tree.SetSelection(5, 10) && tree.Selection() == "2. b\n" && tree.Edit(EditAction::Backspace));
		assert(tree.Edit(EditAction::SelectAll) && tree.Selection() == "1. a\n2. c\n3. d\n");
		assert(tree.Edit(EditAction::Undo) && tree.Edit(EditAction::SelectAll) && tree.Selection() == "1. a\n2. b\n3. c\n4. d\n");
		assert(tree.Edit(EditAction::Redo) && tree.Edit(EditAction::SelectAll) && tree.Selection() == "1. a\n2. c\n3. d\n");
		// Backspace after a number removes the number; the list after it starts again from one.
		assert(tree.SetSelection(3, 3) && tree.Edit(EditAction::Backspace));
		assert(tree.Edit(EditAction::SelectAll) && tree.Selection() == "a\n1. c\n2. d\n");
		assert(tree.GetText(1, text) && text == "a\n<li>c\n<li>d\n");
		// Bullets replace numbers and back.
		assert(tree.SetSelection(3, 3) && tree.Format(1, FormatAction::Bullets) && tree.GetText(1, text) && text == "a\n\xe2\x80\xa2 c\n<li>d\n");
		assert(tree.Format(1, FormatAction::Numbers) && tree.GetText(1, text) && text == "a\n<li>c\n<li>d\n");
		// Headings cover the paragraph, end with it, and undo like other formats.
		assert(tree.SetText(1, "Title\nbody") && tree.SetFocus(1) && tree.SetSelection(2, 2));
		assert(tree.Format(1, FormatAction::Heading, 2) && tree.GetText(1, text) && text == "<h2>Title</h2>\nbody");
		assert(tree.GetFormat(1, format) && format.Heading == 2);
		assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text == "Title\nbody");
		assert(tree.Edit(EditAction::Redo) && tree.SetSelection(5, 5) && tree.Edit(EditAction::NewLine) && tree.Edit(EditAction::Insert, "x"));
		assert(tree.GetText(1, text) && text == "<h2>Title</h2>\nx\nbody");
		assert(!tree.Format(1, FormatAction::Heading, 4));
		// Sizes, links on a selection and links removed at the caret.
		assert(tree.SetSelection(8, 12) && tree.Format(1, FormatAction::Size, 20));
		assert(tree.GetText(1, text) && text == "<h2>Title</h2>\nx\n<size=20>body</size>");
		assert(tree.GetFormat(1, format) && format.Size == 20);
		assert(tree.SetSelection(6, 7) && tree.FormatLink(1, "https://a.b/<c>"));
		assert(tree.GetText(1, text) && text == "<h2>Title</h2>\n<link=https://a.b/%3Cc%3E>x</link>\n<size=20>body</size>");
		assert(tree.SetText(1, text) && tree.GetText(1, text) && text.find("<link=https://a.b/%3Cc%3E>x</link>") != text.npos);
		assert(tree.SetFocus(1) && tree.SetSelection(6, 6) && tree.FormatLink(1, {}) && tree.GetText(1, text)
			&& text == "<h2>Title</h2>\nx\n<size=20>body</size>");
		// With no selection the link goes in as its own text; images replace the selection.
		assert(tree.SetSelection(7, 7) && tree.FormatLink(1, "u") && tree.GetText(1, text) && text == "<h2>Title</h2>\nx<link=u>u</link>\n<size=20>body</size>");
		// The image takes the heading it replaces; nothing else of the text's look.
		assert(tree.SetSelection(0, 5) && tree.InsertImage(1, 9, 32, 24));
		assert(tree.GetText(1, text) && text == "<h2><img=9 w=32 h=24></h2>\nx<link=u>u</link>\n<size=20>body</size>");
		assert(!tree.InsertImage(1, 0, 32, 24) && !tree.InsertImage(1, 9, 0, 24));
		// Typed text after a link is not linked.
		assert(tree.SetSelection(int(image.size()) + 3, int(image.size()) + 3) && tree.Edit(EditAction::Insert, "!"));
		assert(tree.GetText(1, text) && text == "<h2><img=9 w=32 h=24></h2>\nx<link=u>u</link>!\n<size=20>body</size>");
		// Read-only fields refuse formatting.
		field.Options |= ReadOnly;
		assert(tree.Submit({ &field, 1 }) && !tree.Format(1, FormatAction::Bold) && !tree.FormatLink(1, "x") && !tree.InsertImage(1, 9, 8, 8));
	}
	{
		// RichText labels read the same markup: underline, strike, highlight and links, and links take clicks.
		Document tree;
		tree.SetMeasure(plainWidth, 1, richWidth);
		WidgetTree builder;
		builder.Add({ .Id = 1, .Type = Kind::RichText, .Width = 300, .Height = 40, .FontSize = 10, .Align = TextAlign::Left },
			"go <link=https://funke.dev>here</link> <u>u</u> <s>s</s> <mark=#ff0000>m</mark>");
		builder.Add({ .Id = 2, .Type = Kind::RichText, .Width = -1, .Height = 20, .Y = 50 }, "<b>Rich</b> <h1>H</h1>");
		assert(builder.Submit(tree));
		tree.Layout(400, 100);
		int marks = 0, lines = 0;
		bool tags = false;
		for (const auto& d : tree.Paint()) {
			if (d.Owner != 1) continue;
			if (d.Text.empty() && d.Color == 0xff0000ffu) ++marks;
			if (d.Text.empty() && d.Bounds.Height == 1 && d.Color != 0xff0000ffu) ++lines;
			tags |= d.Text.find("<u>") != std::string_view::npos || d.Text.find("<mark") != std::string_view::npos;
		}
		// One highlight; underlines under the link and "u" and a strike through "s".
		assert(marks == 1 && lines == 3 && !tags);
		assert(tree.GetText(1, text) && text == "go <link=https://funke.dev>here</link> <u>u</u> <s>s</s> <mark=#ff0000ff>m</mark>");
		// Screen readers read the plain text.
		bool plain = false;
		for (const auto& node : tree.Semantics()) plain |= node.Id == 1 && node.Name == "go here u s m";
		assert(plain);
		// The line is centered in the 40-unit box: 13.5 to 26.5. "here" runs from 15 to 35.
		Event events[16];
		tree.Poll(events);
		tree.Update({ .X = 25, .Y = 20, .Down = true }, 0);
		tree.Update({ .X = 25, .Y = 20, .Up = true }, 0);
		bool opened = false;
		for (size_t i = 0, count = tree.Poll(events); i < count; ++i) opened |= events[i].Type == EventType::Link && events[i].Id == 1 && events[i].Value == 0;
		assert(opened);
		tree.Update({ .X = 5, .Y = 20, .Down = true }, 0);
		tree.Update({ .X = 5, .Y = 20, .Up = true }, 0);
		for (size_t i = 0, count = tree.Poll(events); i < count; ++i) assert(events[i].Type != EventType::Link);
		std::string_view url;
		assert(tree.GetLink(1, 0, url) && url == "https://funke.dev");
		// Headings and links stay open across the runs and images inside them, so markup reads back as written.
		const std::string_view nested = "<h3>A <img=5 w=8 h=8> <link=x>B <i>C</i></link></h3>\n<li><h2>x <b>y</b></h2>";
		assert(tree.SetText(1, nested) && tree.GetText(1, text) && text == nested);
		// Measured labels are as wide as their runs: "Rich" bold, a space, "H" in heading size 18 * 1.8.
		Rect bounds;
		assert(tree.GetBounds(2, bounds) && std::abs(bounds.Width - (4 * 18 * .55f + 9 + 18 * 1.8f * .55f)) < .01f);
	}
}

static void MultilineTests() {
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
	WidgetTree builder;
	// Padding 6 pins the text inset so the wrap widths and click positions below stay in whole characters.
	builder.Add({ .Id = 1, .Type = Kind::TextField, .Options = Multiline, .Width = 120, .Height = 75, .Padding = 6, .FontSize = 12 });
	assert(builder.Submit(tree));
	tree.Layout(200, 200);
	tree.Update({ .Next = true }, 0);
	assert(tree.IsMultiline());
	assert(tree.Edit(EditAction::Insert, "abcd\r\nx\n\n1234"));
	std::string_view text;
	assert(tree.GetText(1, text) && text == "abcd\nx\n\n1234");
	assert(tree.Edit(EditAction::Up) && tree.Edit(EditAction::Up) && tree.Edit(EditAction::Up));
	assert(tree.Edit(EditAction::Home, {}, true) && tree.Selection() == "abcd");
	assert(tree.Edit(EditAction::DocumentEnd, {}, true) && tree.Selection() == "\nx\n\n1234");
	tree.Paint();
	assert(tree.Edit(EditAction::NewLine));
	assert(tree.Edit(EditAction::Insert, "\xc3\xa9") && tree.Edit(EditAction::Backspace));
	assert(tree.GetText(1, text) && text == "abcd\n");
	assert(tree.Edit(EditAction::Backspace) && tree.GetText(1, text) && text == "abcd");
	assert(tree.SetText(1, "abcd\nhello"));
	tree.Update({ .X = 26, .Y = 25, .Down = true }, 0);
	assert(tree.Edit(EditAction::End, {}, true) && tree.Selection() == "llo");
	assert(tree.SetGeometry(1, { 10, 10, 44, 80 }));
	assert(tree.HitTest(11, 12) == 1 && tree.HitTest(56, 12) == 0);
	Rect geo;
	assert(!tree.SetGeometry(1, { 0, 0, -2, 1 }));
	assert(tree.GetGeometry(1, geo) && geo.Width == 44 && geo.X == 10);
	assert(tree.SetText(1, "abcdefg"));
	int count = 0;
	for (const auto& draw : tree.Paint()) if (!draw.Text.empty()) ++count;
	assert(count == 3);
	assert(tree.Edit(EditAction::Up) && tree.Edit(EditAction::End, {}, true));
	assert(tree.Selection() == "ef");
	assert(tree.SetText(1, "one\ntwo\n\nthree\nfour\nfive\nsix\nlast"));
	bool last = false;
	for (const auto& draw : tree.Paint()) if (draw.Text == "t") last = true;
	assert(last);
	static int measures = 0;
	tree.SetMeasure([](std::string_view text, float) { ++measures; return float(text.size()); }, 2);
	assert(tree.SetGeometry(1, { 0, 0, 12000, 50 }));
	assert(tree.SetText(1, std::string(10000, 'a')));
	tree.Layout(12000, 100);
	tree.Paint();
	assert(measures < 24);
}

static void ReflowTests() {
	Document tree;
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::Column, .Height = -1, .Padding = 5, .Gap = 2 });
	builder.Add({ .Id = 2, .Parent = 1, .Type = Kind::Wrap, .Height = -1, .Gap = 4 });
	builder.Add({ .Id = 3, .Parent = 2, .Type = Kind::Button, .Width = 50, .Height = 24 });
	builder.Add({ .Id = 4, .Parent = 2, .Type = Kind::Button, .Options = Hidden, .Width = 50, .Height = 24 });
	builder.Add({ .Id = 5, .Parent = 2, .Type = Kind::Text }, "hello");
	builder.Add({ .Id = 6, .Parent = 1, .Type = Kind::Row, .Height = -1 });
	builder.Add({ .Id = 7, .Parent = 6, .Type = Kind::Box, .Width = 40 });
	builder.Add({ .Id = 8, .Parent = 6, .Type = Kind::TextField, .Options = Multiline, .Height = -1, .FontSize = 10 }, "abcdefghijkl");
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
	assert(builder.Submit(tree));
	tree.Layout(114, 400);
	Rect r;
	assert(tree.GetBounds(5, r) && r.X == 59 && r.Y == 5);
	// The 12-unit text inset on both sides leaves 38 units: three 10-unit characters per line, four lines.
	assert(tree.GetBounds(8, r) && r.Width == 64 && r.Y == 31 && r.Height == 60);
	tree.Layout(104, 400);
	assert(tree.GetBounds(5, r) && r.X == 5 && r.Y == 33);
	assert(tree.GetBounds(8, r) && r.Width == 54 && r.Y > 57);
	assert(tree.SetText(5, "ok") && tree.GetBounds(5, r) && r.Y == 5);
	assert(tree.SetGeometry(1, { 0, 0, 104, -1 }));
	tree.Layout(700, 400);
	assert(tree.GetBounds(8, r) && r.Width == 54 && r.Height == 86);

	// A centered dialog gets its line count from the smaller of its percentage and maximum widths.
	builder.Clear();
	builder.Add({ .Id = 1, .Type = Kind::Stack });
	builder.Add({ .Id = 2, .Parent = 1, .Type = Kind::Column, .Height = -1, .AlignX = .5f, .MaxWidth = 100, .WidthPercent = 50 });
	builder.Add({ .Id = 3, .Parent = 2, .Type = Kind::Text, .Height = -1, .FontSize = 10, .Overflow = TextOverflow::Wrap }, "aaa bbb ccc");
	builder.Add({ .Id = 4, .Parent = 2, .Type = Kind::Row, .Height = 32 });
	assert(builder.Submit(tree));
	tree.Layout(600, 400);
	assert(tree.GetBounds(3, r) && r.Width == 100 && r.Height == 34);
	assert(tree.GetBounds(4, r) && r.Y == 34);
	tree.Layout(100, 400);
	assert(tree.GetBounds(3, r) && r.Width == 50 && r.Height == 47);
	assert(tree.GetBounds(4, r) && r.Y == 47);
}

static void NavigationTests() {
	Document tree;
	Widget widgets[] = {
		{ .Id = 1, .Type = Kind::Scroll, .Height = 75 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Button, .Height = 50 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Button, .Options = Disabled, .Height = 50 },
		{ .Id = 4, .Parent = 1, .Type = Kind::Scroll, .Options = Horizontal, .Height = 50 },
		{ .Id = 5, .Parent = 4, .Type = Kind::Box, .Width = 140 },
		{ .Id = 6, .Parent = 4, .Type = Kind::Toggle, .Options = ReadOnly, .Width = 80 },
		{ .Id = 7, .Parent = 4, .Type = Kind::Slider, .Options = Hidden, .Width = 80 },
	};
	assert(tree.Submit(widgets));
	tree.Layout(100, 100);
	ScrollMetrics metrics;
	assert(tree.GetScroll(4, metrics) && metrics.Horizontal && metrics.Viewport == 89 && metrics.Limit == 131);
	assert(!tree.SetFocus(3) && !tree.SetFocus(7) && !tree.ScrollIntoView(7));
	tree.Update({ .Next = true }, 0);
	assert(tree.Focused() == 2);
	tree.Update({ .Next = true }, 0);
	assert(tree.Focused() == 6 && tree.HitTest(70, 50) == 6);
	assert(tree.GetScroll(1, metrics) && metrics.Offset == 64);
	assert(tree.GetScroll(4, metrics) && metrics.Offset == 131);
	tree.Update({ .Activate = true }, 0);
	float value;
	assert(tree.GetValue(6, value) && !value);
	assert(tree.SetValue(6, 1));
	tree.Update({ .Previous = true }, 0);
	assert(tree.Focused() == 2 && tree.GetScroll(1, metrics) && metrics.Offset == 0);
	assert(tree.SetFocus(6) && tree.SetFocus(0) && !tree.Focused());
	assert(tree.SetScroll(4, 0));
	tree.Update({ .X = 85, .Y = 50, .Down = true }, 0);
	tree.Update({ .X = 25, .Y = 50, .Up = true }, 0);
	assert(tree.GetScroll(4, metrics) && metrics.Offset == 60);
	assert(tree.Touch(5, Contact::Begin, 85, 50));
	assert(tree.Touch(5, Contact::End, 45, 50));
	assert(tree.GetScroll(4, metrics) && metrics.Offset == 100);
	assert(tree.SetScroll(4, 0));
	tree.Update({ .X = 25, .Y = 50, .Wheel = 1 }, 0);
	assert(tree.GetScroll(1, metrics) && metrics.Offset == 24);
	WidgetTree list;
	list.VirtualList({ .Id = 1, .Type = Kind::Scroll, .Options = Horizontal, .Width = 100 },
		2, 100, 500, 20, 200, [](WidgetTree& t, uint32_t, Widget row) { t.Add(row); });
	assert(list.Count() == 11 && list.Submit(tree) && tree.SetScroll(1, 200));
	Rect r;
	assert(tree.GetBounds(110, r) && r.X == 0 && r.Width == 20 && r.Height == 89);
	assert(tree.ScrollIntoView(115) && tree.GetScroll(1, metrics) && metrics.Offset == 220);
}

static void TextHistoryTests() {
	Document tree;
	Widget field{ .Id = 1, .Type = Kind::TextField, .Options = Multiline };
	assert(tree.Submit({ &field, 1 }));
	tree.Layout(240, 100);
	const std::string text = "one \xf0\x9f\x98\x8a\ntwo";
	assert(tree.SetText(1, text) && tree.SetFocus(1));
	const auto layouts = tree.GetStats().Layouts;
	assert(!tree.SetSelection(4, 5) && !tree.SetSelection(-1, 0));
	assert(tree.Edit(EditAction::WordLeft, {}, true) && tree.Selection() == "two");
	assert(tree.Edit(EditAction::Insert, "three"));
	TextSelection range;
	assert(tree.GetSelection(range) && range.CanUndo && !range.CanRedo && range.Caret == 14);
	assert(tree.Edit(EditAction::Undo) && tree.Selection() == "two");
	assert(tree.GetSelection(range) && range.Anchor == 12 && range.Caret == 9 && range.CanRedo);
	assert(tree.Edit(EditAction::Redo));
	assert(tree.Edit(EditAction::DeleteWordLeft));
	assert(tree.Edit(EditAction::Undo));
	assert(tree.SetSelection(4, 8) && tree.Selection() == text.substr(4, 4));
	assert(tree.Edit(EditAction::NewLine) && !tree.Edit(EditAction::Redo));
	assert(tree.Edit(EditAction::Undo) && tree.Selection() == text.substr(4, 4));
	assert(tree.SetSelection(0, 0) && tree.Edit(EditAction::DeleteWordRight));
	std::string_view current;
	assert(tree.GetText(1, current) && current == "\xf0\x9f\x98\x8a\nthree");
	tree.Paint();
	assert(tree.GetStats().Layouts == layouts);
	WidgetTree rebuild;
	field.Height = 90;
	rebuild.Add(field, current);
	assert(rebuild.Submit(tree) && tree.Edit(EditAction::Undo));
	assert(tree.SetText(1, "reset") && !tree.Edit(EditAction::Undo));
	for (int i = 0; i < 130; ++i) assert(tree.Edit(EditAction::Insert, "x"));
	for (int i = 0; i < 128; ++i) assert(tree.Edit(EditAction::Undo));
	assert(!tree.Edit(EditAction::Undo) && tree.GetText(1, current) && current == "resetxx");
}

// Several edits in a group undo and redo as one step, with the selection from before and after the group.
static void EditGroupTests() {
	Document tree;
	Widget field{ .Id = 1, .Type = Kind::TextField, .Options = Multiline };
	assert(tree.Submit({ &field, 1 }));
	tree.Layout(240, 100);
	assert(tree.SetText(1, "a\nb\nc") && tree.SetFocus(1) && tree.SetSelection(0, 5));
	assert(!tree.BeginEditGroup(99) && !tree.EndEditGroup(1));
	assert(tree.BeginEditGroup(1) && tree.BeginEditGroup(1));
	for (int at : { 4, 2, 0 }) assert(tree.SetSelection(at, at) && tree.Edit(EditAction::Insert, "  "));
	assert(tree.SetSelection(0, 11) && tree.EndEditGroup(1) && tree.EndEditGroup(1) && !tree.EndEditGroup(1));
	std::string_view text;
	TextSelection range;
	assert(tree.GetText(1, text) && text == "  a\n  b\n  c");
	assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text == "a\nb\nc");
	assert(tree.GetSelection(range) && range.Anchor == 0 && range.Caret == 5 && !range.CanUndo && range.CanRedo);
	assert(tree.Edit(EditAction::Redo) && tree.GetText(1, text) && text == "  a\n  b\n  c");
	assert(tree.GetSelection(range) && range.Anchor == 0 && range.Caret == 11 && !range.CanRedo);
	// joinLast continues the latest step: Enter and the indentation after it undo together.
	assert(tree.SetSelection(11, 11) && tree.Edit(EditAction::NewLine));
	assert(tree.BeginEditGroup(1, true) && tree.Edit(EditAction::Insert, "  ") && tree.EndEditGroup(1));
	assert(tree.GetText(1, text) && text == "  a\n  b\n  c\n  ");
	assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text == "  a\n  b\n  c");
	assert(tree.GetSelection(range) && range.Anchor == 11 && range.Caret == 11);
	assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text == "a\nb\nc" && !tree.Edit(EditAction::Undo));
	// A group of hundreds of edits stays whole while older steps leave the history.
	assert(tree.SetSelection(5, 5));
	for (int i = 0; i < 5; ++i) assert(tree.Edit(EditAction::Insert, "x"));
	assert(tree.BeginEditGroup(1));
	for (int i = 0; i < 300; ++i) assert(tree.Edit(EditAction::Insert, "y"));
	assert(tree.EndEditGroup(1));
	// 128 steps fit: four of the x steps leave, the group stays.
	for (int i = 0; i < 126; ++i) assert(tree.Edit(EditAction::Insert, "z"));
	for (int i = 0; i < 126; ++i) assert(tree.Edit(EditAction::Undo));
	assert(tree.GetText(1, text) && text.ends_with("y") && text.find('z') == text.npos);
	assert(tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text.find('y') == text.npos && text.ends_with("xxxxx"));
	assert(tree.Edit(EditAction::Undo) && !tree.Edit(EditAction::Undo) && tree.GetText(1, text) && text.ends_with("c" "xxxx"));
}

static void DropdownIndicatorTests() {
	for (bool rtl : { false, true }) {
		Document tree;
		tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
		WidgetTree builder;
		builder.Add({ .Id = 1, .Type = Kind::Dropdown, .Options = rtl ? uint32_t(RightToLeft) : 0u,
			.Width = -1, .Height = 36 }, "Medium\nLow");
		assert(builder.Submit(tree));
		tree.Layout(200, 200);
		Rect field;
		assert(tree.GetBounds(1, field));
		for (bool open : { false, true }) {
			if (open) assert(tree.SetDropdownOpen(1, true));
			bool label = false, arrow = false;
			for (const auto& d : tree.Paint()) {
				if (d.Owner != 1) continue;
				if (d.Text == "Medium" && d.Bounds.Y == field.Y)
					label = d.Bounds.Width >= 60 && d.Right == rtl;
				if (!d.Path) continue;
				assert(!arrow && d.Bounds.Y * 2 + d.Bounds.Height == field.Y * 2 + field.Height);
				const float margin = rtl ? d.Bounds.X - field.X : field.X + field.Width - d.Bounds.X - d.Bounds.Width;
				assert(margin == 15);
				PathShape::Outline outline;
				assert(PathShape::Parse(d.Text, outline));
				std::vector<uint8_t> pixels;
				const int w = int(d.Bounds.Width), h = int(d.Bounds.Height);
				PathShape::Rasterize(outline, { .Fill = d.Color }, w / d.View.Width, h / d.View.Height, 0, 0, w, h, pixels);
				int top = 0, bottom = 0;
				bool smooth = false;
				for (int i = 0; i < w * h; ++i) {
					const int alpha = pixels[i * 4 + 3];
					smooth |= alpha > 0 && alpha < 255;
					(i < w * h / 2 ? top : bottom) += alpha;
				}
				assert(smooth && (open ? bottom > top : top > bottom));
				arrow = true;
			}
			assert(label && arrow);
		}
	}
}

static void GridAndDropdownTests() {
	Document tree;
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::Grid, .Height = -1, .Padding = 5, .Gap = 10, .Columns = 2 });
	builder.Add({ .Id = 2, .Parent = 1, .Type = Kind::Dropdown, .Height = 40, .Value = 2 }, "Low\nMedium\nHigh", "Quality");
	builder.Add({ .Id = 3, .Parent = 1, .Type = Kind::Button, .Options = Hidden });
	builder.Add({ .Id = 4, .Parent = 1, .Type = Kind::Button, .Height = 50 });
	builder.Add({ .Id = 5, .Parent = 1, .Type = Kind::Button, .Height = 30 });
	assert(builder.Submit(tree));
	tree.Layout(220, 220);
	Rect r;
	assert(tree.GetBounds(1, r) && r.Height == 100);
	assert(tree.GetBounds(2, r) && (r == Rect{ 5, 5, 100, 50 }));
	assert(tree.GetBounds(4, r) && r.X == 115 && tree.GetBounds(5, r) && r.Y == 65);
	const uint64_t icons[] = { 41, 42, 43 };
	assert(!tree.SetDropdownIcons(4, icons) && tree.SetDropdownIcons(2, icons));
	auto textures = [&] {
		std::vector<uint64_t> ids;
		for (const auto& draw : tree.Paint()) if (draw.Texture) ids.push_back(draw.Texture);
		return ids;
	};
	assert((textures() == std::vector<uint64_t>{ 43 }));
	assert(tree.SetDropdownOpen(2, true));
	assert((textures() == std::vector<uint64_t>{ 43, 41, 42, 43 }));
	DropdownState state;
	assert(tree.GetDropdown(2, state) && state.Selected == 2 && state.Count == 3 && state.Highlighted == 2);
	tree.Update({ .Previous = true }, 0);
	assert(tree.GetDropdown(2, state) && state.Selected == 2 && state.Highlighted == 1);
	tree.Update({ .Cancel = true }, 0);
	assert(tree.GetDropdown(2, state) && state.Highlighted == -1 && state.Selected == 2);
	tree.Update({ .Activate = true }, 0);
	assert(tree.HitTest(12, 70) == 2);
	tree.Update({ .X = 12, .Y = 70, .Down = true }, 0);
	tree.Update({ .X = 12, .Y = 70, .Up = true }, 0);
	assert(tree.GetDropdown(2, state) && state.Selected == 0 && state.Highlighted == -1);
	assert((textures() == std::vector<uint64_t>{ 41 }));
	assert(tree.SetDropdownIcons(2, {}) && textures().empty());
	Event events[16];
	const size_t count = tree.Poll(events);
	assert(count == 6 && events[4].Type == EventType::Change && events[4].Id == 2);
	assert(tree.SetText(2, "A\nB\nC\nD\nE\nF\nG\nH\nI\nJ"));
	assert(tree.SetValue(2, 99) && tree.SetDropdownOpen(2, true));
	assert(tree.Paint().back().Text == "J");
	assert(tree.SetText(2, "only") && tree.GetDropdown(2, state) && state.Selected == 0 && state.Highlighted == -1);
	assert(tree.Touch(2, Contact::Begin, 20, 20) && tree.Touch(2, Contact::End, 20, 20));
	assert(tree.GetDropdown(2, state) && state.Highlighted == 0);
	assert(tree.Touch(2, Contact::Begin, 12, 70) && tree.Touch(2, Contact::End, 12, 70));
	assert(tree.GetDropdown(2, state) && state.Highlighted == -1);
	Widget bad{ .Id = 1, .Type = Kind::Grid, .Columns = 0 };
	assert(!tree.Submit({ &bad, 1 }));
}

static void DragAndSemanticsTests() {
	Document tree;
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::Grid, .Columns = 3, .RowHeight = 40 });
	builder.Add({ .Id = 2, .Parent = 1, .Type = Kind::Button, .Options = Draggable }, "A", "Move card");
	builder.Add({ .Id = 3, .Parent = 1, .Type = Kind::Box, .Options = DropTarget, .DragGroup = 1 });
	builder.Add({ .Id = 4, .Parent = 1, .Type = Kind::Box, .Options = DropTarget }, "", "Discard");
	builder.Add({ .Id = 5, .Parent = 1, .Type = Kind::Toggle, .Options = Disabled, .Value = 1 });
	builder.Add({ .Id = 6, .Parent = 1, .Type = Kind::Box, .Options = ExcludeSemantics });
	builder.Add({ .Id = 7, .Parent = 6, .Type = Kind::Button });
	assert(builder.Submit(tree));
	tree.Layout(300, 180);
	auto nodes = tree.Semantics();
	assert(nodes.size() == 5 && nodes[1].Name == "Move card" && nodes[1].Parent == 1);
	assert(nodes[4].State == (IsChecked | IsDisabled) && !nodes[4].Actions);
	assert(!tree.Perform(5, Action::Activate) && !tree.Perform(7, Action::Activate));
	tree.Update({ .X = 20, .Y = 20, .Down = true }, 0);
	tree.Update({ .X = 120, .Y = 20, .Held = true }, 0);
	assert(tree.GetDrag().Source == 2 && !tree.GetDrag().Target);
	tree.Update({ .X = 250, .Y = 10, .Held = true }, 0);
	assert(tree.GetDrag().Target == 4 && tree.Paint().back().Text == "A");
	tree.Update({ .X = 250, .Y = 10, .Up = true }, 0);
	Event events[16];
	assert(tree.Poll(events) == 5 && events[3].Type == EventType::Drop && events[3].Id == 4 && events[3].Related == 2);
	assert(events[1].Type == EventType::DragStart && events[1].X == 20 && events[1].Y == 20);
	assert(events[4].Type == EventType::DragEnd && !tree.GetDrag().Source);
	assert(tree.Perform(2, Action::PickUp) && !tree.Perform(3, Action::Drop) && tree.Perform(4, Action::Drop));
	assert(tree.SetFocus(2));
	tree.Update({ .Activate = true }, 0);
	tree.Update({ .Next = true }, 0);
	assert(tree.GetDrag().Source == 2 && !tree.GetDrag().Target);
	tree.Update({ .Next = true }, 0);
	assert(tree.GetDrag().Target == 4);
	tree.Update({ .Activate = true }, 0);
	assert(!tree.GetDrag().Source);
	assert(tree.Touch(5, Contact::Begin, 20, 20) && tree.Touch(5, Contact::Move, 250, 20));
	assert(tree.GetDrag().Target == 4 && tree.Touch(5, Contact::Cancel, 250, 20) && !tree.GetDrag().Source);
}

static void CompositionTests() {
	for (uint32_t mode : { 0u, uint32_t(Multiline) }) {
		Document tree;
		WidgetTree builder;
		builder.Add({ .Id = 1, .Type = Kind::TextField, .Options = mode }, "old", "Name");
		assert(builder.Submit(tree));
		tree.Layout(200, 80);
		assert(tree.SetFocus(1) && tree.CanEdit() && tree.SetSelection(0, 3));
		assert(tree.SetComposition("\xe6\x9d\xb1", 0, 3) && !tree.SetComposition("\xe6\x9d\xb1", 1));
		Composition c;
		assert(tree.GetComposition(c) && c.Length == 3 && tree.Selection() == "old");
		bool preedit = false;
		for (auto& draw : tree.Paint()) preedit |= draw.Text == c.Text;
		assert(preedit && tree.Semantics()[0].Text == "old");
		tree.Snapshot(builder);
		assert(builder.Labels() == "oldName");
		assert(tree.CancelComposition() && tree.Selection() == "old" && !tree.Edit(EditAction::Undo));
		assert(tree.SetComposition("ni") && tree.SetComposition("nihon") && tree.CommitComposition("Japan"));
		assert(!tree.GetComposition(c) && !tree.CommitComposition());
		Event events[4];
		assert(tree.Poll(events) == 2 && events[1].Type == EventType::Edited);
		assert(tree.Edit(EditAction::Undo) && tree.Selection() == "old" && !tree.Edit(EditAction::Undo));
		assert(tree.SetComposition("temporary") && tree.SetFocus(0) && !tree.GetComposition(c));
		KeyboardState state;
		assert(!tree.GetKeyboardState(state) && !tree.ApplyKeyboardEdit({ "x", 1, 1 }));
		assert(tree.SetFocus(1) && tree.SetSelection(3, 0));
		assert(tree.ApplyKeyboardEdit({ "ni", 2, 2, 0, 2 }));
		assert(tree.ApplyKeyboardEdit({ "nihon", 5, 3, 0, 5 }));
		assert(tree.GetKeyboardState(state) && state.Text == "nihon" && state.Anchor == 5 && state.Caret == 3 && state.MarkEnd == 5);
		assert(tree.Semantics()[0].Text == "old");
		assert(!tree.ApplyKeyboardEdit({ "\xc0\x80", 2, 2 }));
		assert(!tree.ApplyKeyboardEdit({ "\xe6\x9d\xb1", 1, 3 }));
		assert(!tree.ApplyKeyboardEdit({ "x", 1, 1, 0, 2 }));
		assert(tree.GetComposition(c) && c.Text == "nihon");
		assert(tree.ApplyKeyboardEdit({ "\xe6\x9d\xb1", 3, 3 }));
		assert(!tree.GetComposition(c) && tree.Edit(EditAction::Undo) && tree.Selection() == "old");
		assert(tree.ApplyKeyboardEdit({ "hi word", 7, 7, 3, 7 }));
		assert(tree.Semantics()[0].Text == "hi " && tree.CancelComposition());
		assert(tree.ApplyKeyboardEdit({ "", 0, 0 }) && tree.Edit(EditAction::Undo));
		assert(tree.ApplyKeyboardEdit({ "a\nb", 2, 2 }) == bool(mode));
		assert(tree.ScreenReaderEnabled());
		tree.SetScreenReaderEnabled(false);
		assert(!tree.ScreenReaderEnabled() && !tree.Semantics().empty());
	}
}

static void ShapeTests() {
	Document tree;
	Theme theme;
	theme.Radius = 6;
	theme.BorderWidth = 2;
	theme.Border = 0x112233ff;
	assert(tree.SetTheme(theme));
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Column, .Background = 0x101010ff },
		{ .Id = 2, .Parent = 1, .Type = Kind::Button },
		{ .Id = 3, .Parent = 1, .Type = Kind::Button, .Radius = -1, .BorderWidth = -1 },
		{ .Id = 4, .Parent = 1, .Type = Kind::Box, .Background = 0x00ff00ff, .Radius = 10, .BorderWidth = 3, .BorderColor = 0xff0000ff },
	};
	assert(tree.Submit(ui));
	tree.Layout(300, 300);
	auto find = [&](Key id, bool ring) -> const Draw* {
		Rect b;
		if (!tree.GetBounds(id, b)) return nullptr;
		for (const auto& d : tree.Paint())
			if (d.Bounds == b && d.Text.empty() && (d.Ring > 0) == ring) return &d;
		return nullptr;
	};
	// Theme shapes reach controls only; containers keep square corners.
	assert(find(1, false) && find(1, false)->Radius == 0 && !find(1, true));
	assert(find(2, false)->Radius == 6);
	const Draw* border = find(2, true);
	assert(border && border->Ring == 2 && border->Radius == 6 && border->Color == 0x112233ff);
	assert(find(3, false)->Radius == 0 && !find(3, true));
	assert(find(4, false)->Radius == 10);
	border = find(4, true);
	assert(border && border->Ring == 3 && border->Color == 0xff0000ff);
	// The focus ring follows the control's corners.
	assert(tree.SetFocus(3));
	const Draw* focus = find(3, true);
	assert(focus && focus->Ring == 2 && focus->Radius == 0 && focus->Color == theme.Focus);
	theme.Radius = -1;
	assert(!tree.SetTheme(theme));
	ui[1].Radius = std::numeric_limits<float>::quiet_NaN();
	assert(!tree.Submit(ui));
	ui[1].Radius = 0;
	ui[1].BorderWidth = 2e6f;
	assert(!tree.Submit(ui));

	// Hover tints a widget's own background instead of replacing it with the theme color.
	Document hover;
	Widget colored[] = { { .Id = 1, .Type = Kind::Button, .Width = 100, .Height = 40, .Background = 0x204080ff } };
	assert(hover.Submit(colored));
	hover.Layout(200, 100);
	// Hover fades in over 0.12 seconds: the first frame is untinted, a later one fully tinted.
	hover.Update({ .X = 10, .Y = 10 }, 0);
	bool early = false;
	for (const auto& d : hover.Paint()) early |= d.Text.empty() && d.Color == 0x445f94ff;
	assert(!early);
	hover.Update({ .X = 10, .Y = 10 }, .2f);
	bool tinted = false;
	for (const auto& d : hover.Paint()) tinted |= d.Text.empty() && d.Color == 0x445f94ff;
	assert(tinted);

	// The focus ring shows for keyboard navigation and hides after a pointer press, except on text fields.
	Document keys;
	Widget pair[] = {
		{ .Id = 1, .Type = Kind::Column },
		{ .Id = 2, .Parent = 1, .Type = Kind::Button, .Height = 40 },
		{ .Id = 3, .Parent = 1, .Type = Kind::TextField, .Height = 40 },
	};
	assert(keys.Submit(pair));
	keys.Layout(200, 200);
	auto ring = [&] {
		for (const auto& d : keys.Paint()) if (d.Ring == 2) return true;
		return false;
	};
	keys.Update({ .Next = true }, 0);
	assert(keys.Focused() == 2 && ring());
	keys.Update({ .X = 10, .Y = 10, .Down = true, .Held = true }, 0);
	keys.Update({ .X = 10, .Y = 10, .Up = true }, 0);
	assert(keys.Focused() == 2 && !ring());
	keys.Update({ .X = 10, .Y = 50, .Down = true, .Held = true }, 0);
	keys.Update({ .X = 10, .Y = 50, .Up = true }, 0);
	assert(keys.Focused() == 3 && ring());
	pair[2].Style = CustomFocus;
	assert(keys.Submit(pair));
	assert(keys.FocusedField() == 3 && !ring());
	keys.Update({ .Previous = true }, 0);
	assert(keys.Focused() == 2 && ring());
	keys.Touch(7, Contact::Begin, 10, 10);
	keys.Touch(7, Contact::End, 10, 10);
	assert(!ring());

	// A framed field inherits the whole container's clip and corner geometry, even with a prefix.
	Document framed;
	Widget search[] = {
		{ .Id = 1, .Type = Kind::Row, .Width = 210, .Height = 32 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Spacer, .Width = 40 },
		{ .Id = 3, .Parent = 1, .Type = Kind::TextField },
	};
	search[0].Style = FieldFrame;
	search[0].Radius = 12;
	search[0].RadiusTopLeft = 5;
	search[2].BorderWidth = -1;
	assert(framed.Submit(search));
	framed.Layout(250, 50);
	assert(framed.SetFocus(3));
	int outlines = 0;
	for (const auto& d : framed.Paint()) {
		if (d.Owner != 3 || !d.Ring) continue;
		++outlines;
		assert(d.Bounds.X == 0 && d.Bounds.Width == 210 && d.Bounds.Height == 32);
		assert(d.Clip.X == 0 && d.Clip.Width >= 210 && d.Cornered && d.Corners[0] == 5 && d.Corners[1] == 12);
	}
	assert(outlines == 1);

	// Field text clears rounded corners, sliders get a round knob, and the open dropdown is a rounded panel.
	Document parts;
	Theme rounded;
	rounded.Radius = 30;
	assert(parts.SetTheme(rounded));
	Widget controls[] = {
		{ .Id = 1, .Type = Kind::Column },
		{ .Id = 2, .Parent = 1, .Type = Kind::TextField, .Height = 40, .TextLength = 2 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Slider, .Height = 20, .Value = .5f },
		{ .Id = 4, .Parent = 1, .Type = Kind::Dropdown, .Height = 40, .TextOffset = 2, .TextLength = 3 },
		{ .Id = 5, .Parent = 1, .Type = Kind::TextField, .Height = 40, .Padding = 7, .TextOffset = 5, .TextLength = 2 },
	};
	assert(parts.Submit(controls, "abA\nBcd"));
	parts.Layout(200, 400);
	Rect field, slider, padded;
	assert(parts.GetBounds(2, field) && parts.GetBounds(3, slider) && parts.GetBounds(5, padded));
	bool inset = false, ownPadding = false, knob = false;
	for (const auto& d : parts.Paint()) {
		inset |= d.Text == "ab" && d.Bounds.X == field.X + 18;
		ownPadding |= d.Text == "cd" && d.Bounds.X == padded.X + 7;
		knob |= d.Bounds.Width == 20 && d.Bounds.Height == 20 && d.Radius == 10 && d.Bounds.X == slider.X + 90;
	}
	assert(inset && ownPadding && knob);
	float value = 0;
	parts.Update({ .X = slider.X + 10, .Y = slider.Y + 10, .Down = true, .Held = true }, 0);
	parts.Update({ .X = slider.X + 10, .Y = slider.Y + 10, .Up = true }, 0);
	assert(parts.GetValue(3, value) && value == 0);
	assert(parts.SetDropdownOpen(4, true));
	bool panel = false;
	for (const auto& d : parts.Paint()) panel |= d.Ring == 0 && d.Radius > 0 && d.Text.empty() && d.Bounds.Height > 40;
	assert(panel);
	// A grid can suppress drag tint on its parent. The selected option must retain the theme marker.
	controls[0].Accent = 0x11223300;
	for (float blur : { 0.f, 12.f }) {
		controls[3].BackdropBlur = blur;
		assert(parts.Submit(controls, "abA\nBcd"));
		DropdownState state;
		assert(parts.GetDropdown(4, state) && state.Highlighted == 0);
		bool marker = false;
		for (const auto& d : parts.Paint()) marker |= d.Bounds.Width == 4 && d.Color == rounded.Accent;
		assert(marker);
	}
	assert(parts.Submit(controls, "abC\nDcd"));
	DropdownState closed;
	assert(parts.GetDropdown(4, closed) && closed.Highlighted == -1);
}

static void TransitionTests() {
	Document tree;
	Widget first[] = {
		{ .Id = 1, .Type = Kind::Column, .Options = Animated },
		{ .Id = 2, .Parent = 1, .Type = Kind::Box, .Height = 40, .Background = 0xff0000ff },
		{ .Id = 3, .Parent = 1, .Type = Kind::Box, .Height = 40, .Background = 0x00ff00ff },
	};
	assert(first[0].Options == Animated && tree.Submit(first));
	tree.Layout(200, 200);
	tree.Paint();
	auto has = [&](uint32_t rgb, bool faded) {
		for (const auto& d : tree.Paint())
			if ((d.Color & ~255u) == rgb && ((d.Color & 255) < 255) == faded) return true;
		return false;
	};
	// Removing the red box: green starts where it was drawn and slides up, red fades out as a ghost.
	Widget second[] = { first[0], first[2] };
	assert(tree.Submit(second));
	Rect r;
	assert(tree.GetBounds(3, r) && r.Y == 40 && has(0xff000000, false));
	tree.Update({}, .1f);
	assert(tree.GetBounds(3, r) && r.Y > 0 && r.Y < 40 && has(0xff000000, true));
	tree.Update({}, .2f);
	tree.Update({}, 0);
	assert(tree.GetBounds(3, r) && r.Y == 0 && !has(0xff000000, false) && !has(0xff000000, true));
	// A new box fades and rises in, then lands in its slot.
	Widget third[] = { first[0], first[2], { .Id = 4, .Parent = 1, .Type = Kind::Box, .Height = 40, .Background = 0x0000ffff } };
	assert(tree.Submit(third));
	assert(tree.GetBounds(4, r) && r.Y > 40 && has(0x0000ff00, true));
	tree.Update({}, .3f);
	tree.Update({}, 0);
	assert(tree.GetBounds(4, r) && r.Y == 40 && has(0x0000ff00, false));
	// Transition 0 turns it all off: moves are instant and removed widgets vanish.
	Theme still;
	still.Transition = 0;
	assert(tree.SetTheme(still) && tree.Submit(second));
	assert(tree.GetBounds(3, r) && r.Y == 0 && !has(0x0000ff00, true) && !has(0x0000ff00, false));

	// Many animated widgets leaving at once keep their own text while they fade, however many ghosts there are.
	Document screens;
	std::vector<Widget> labels{ { .Id = 1, .Type = Kind::Column } };
	std::vector<std::string> names;
	std::string text;
	for (int i = 0; i < 12; ++i) {
		names.push_back("Fading label number " + std::to_string(i));
		labels.push_back({ .Id = Key(10 + i), .Parent = 1, .Type = Kind::Text, .Options = Animated, .Height = 20,
			.TextOffset = uint32_t(text.size()), .TextLength = uint32_t(names.back().size()) });
		text += names.back();
	}
	assert(screens.Submit(labels, text));
	screens.Layout(400, 400);
	screens.Paint();
	Widget empty[] = { { .Id = 1, .Type = Kind::Column } };
	assert(screens.Submit(empty));
	screens.Update({}, .05f);
	int fading = 0;
	for (const auto& d : screens.Paint())
		if (!d.Text.empty()) {
			assert(std::find(names.begin(), names.end(), std::string(d.Text)) != names.end());
			++fading;
		}
	assert(fading == 12);
}

// A Fold column grows from zero when added and shrinks before it hides; the footer below moves with it.
static void FoldTests() {
	Document tree;
	const Widget column{ .Id = 1, .Type = Kind::Column };
	const Widget header{ .Id = 2, .Parent = 1, .Type = Kind::Box, .Height = 30 };
	Widget body{ .Id = 3, .Parent = 1, .Type = Kind::Column, .Options = Fold, .Height = -1 };
	const Widget a{ .Id = 4, .Parent = 3, .Type = Kind::Box, .Height = 40, .Background = 0xff0000ff };
	const Widget b{ .Id = 5, .Parent = 3, .Type = Kind::Box, .Height = 40, .Background = 0x00ff00ff };
	const Widget footer{ .Id = 6, .Parent = 1, .Type = Kind::Box, .Height = 20 };
	Widget closed[] = { column, header, footer };
	assert(tree.Submit(closed));
	tree.Layout(200, 400);
	Rect r;
	assert(tree.GetBounds(6, r) && r.Y == 30);
	Widget open[] = { column, header, body, a, b, footer };
	assert(tree.Submit(open));
	// At the start the body has no height yet; half way it is between, ease-out ahead of linear.
	assert(!tree.GetBounds(3, r) && tree.GetBounds(6, r) && r.Y == 30);
	tree.Update({}, .1f);
	assert(tree.GetBounds(3, r) && r.Height > 40 && r.Height < 80);
	const float half = r.Height;
	assert(tree.GetBounds(6, r) && std::abs(r.Y - (30 + half)) < .01f);
	// The second row keeps its full layout and is cut at the body's edge.
	assert(tree.GetBounds(5, r) && r.Y == 70 && r.Height == 40);
	bool cut = false;
	for (const auto& d : tree.Paint()) if (d.Color == 0x00ff00ff) cut = d.Clip.Y + d.Clip.Height <= 30 + half + .01f;
	assert(cut);
	tree.Update({}, .15f);
	tree.Update({}, 0);
	assert(tree.GetBounds(3, r) && r.Height == 80 && tree.GetBounds(6, r) && r.Y == 110);
	// Hidden shrinks it to zero first, then hides it.
	body.Options = Fold | Hidden;
	Widget closing[] = { column, header, body, a, b, footer };
	assert(tree.Submit(closing));
	assert(tree.GetBounds(3, r) && r.Height == 80);
	tree.Update({}, .1f);
	assert(tree.GetBounds(3, r) && r.Height > 0 && r.Height < 40 && tree.GetBounds(6, r) && r.Y > 30 && r.Y < 70);
	// Reopened midway, it turns back from where it is.
	const float low = r.Y - 30;
	assert(tree.Submit(open));
	assert(tree.GetBounds(6, r) && std::abs(r.Y - (30 + low)) < .5f);
	tree.Update({}, .05f);
	assert(tree.GetBounds(6, r) && r.Y > 30 + low);
	tree.Update({}, .3f);
	tree.Update({}, 0);
	assert(tree.GetBounds(6, r) && r.Y == 110);
	assert(tree.Submit(closing));
	tree.Update({}, .3f);
	tree.Update({}, 0);
	assert(!tree.GetBounds(3, r) && !tree.GetBounds(4, r) && tree.GetBounds(6, r) && r.Y == 30);
	// Still hidden after another identical submission; Transition 0 snaps.
	assert(tree.Submit(closing) && !tree.GetBounds(3, r));
	Theme still;
	still.Transition = 0;
	assert(tree.SetTheme(still) && tree.Submit(open));
	assert(tree.GetBounds(3, r) && r.Height == 80 && tree.GetBounds(6, r) && r.Y == 110);
	assert(tree.Submit(closing) && !tree.GetBounds(3, r) && tree.GetBounds(6, r) && r.Y == 30);
}

static const Draw* FindText(Document& tree, std::string_view text) {
	for (const auto& d : tree.Paint()) if (d.Text == text) return &d;
	return nullptr;
}

// Content-sized bold and italic text keeps room for the synthetic bold and the italic lean, so the last letter shows.
static void FaceWidthTests() {
	Document tree;
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::Row });
	ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Text, .Width = -1, .FontSize = 10 }, "Crate");
	ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Text, .Width = -1, .FontSize = 10, .Style = Bold }, "Crate");
	ui.Add({ .Id = 4, .Parent = 1, .Type = Kind::Text, .Width = -1, .FontSize = 10, .Style = Italic }, "Crate");
	assert(ui.Submit(tree));
	tree.Layout(400, 100);
	Rect plain, bold, italic;
	assert(tree.GetBounds(2, plain) && tree.GetBounds(3, bold) && tree.GetBounds(4, italic));
	assert(std::abs(plain.Width - 30) < .01f && std::abs(bold.Width - 31.75f) < .01f && std::abs(italic.Width - 32) < .01f);
}

static void TextFeatureTests() {
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::Column });
	ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Text, .Width = 60, .Height = 20, .Overflow = TextOverflow::Ellipsis }, "abcdefghij");
	ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Text, .Height = 20, .Align = TextAlign::Right }, "right");
	ui.Add({ .Id = 4, .Parent = 1, .Type = Kind::TextField, .Options = Password, .Height = 40, .Input = InputType::Number, .MaxLength = 4 }, "", "Pin", "Enter PIN");
	ui.Add({ .Id = 5, .Parent = 1, .Type = Kind::Text, .Width = 50, .Height = -1, .FontSize = 10, .Overflow = TextOverflow::Wrap }, "aaaa bbbb cccc");
	assert(ui.Submit(tree));
	tree.Layout(300, 400);
	// Ellipsis keeps whole characters: 30 units of text plus the 3-byte ellipsis measure fits 60.
	assert(FindText(tree, "abc\xe2\x80\xa6"));
	const Draw* right = FindText(tree, "right");
	assert(right && right->Right && !right->Left);
	// The placeholder shows while the field is empty.
	assert(FindText(tree, "Enter PIN"));
	assert(tree.SetFocus(4) && tree.FocusedInputType() == InputType::Number && tree.IsPassword());
	assert(tree.Edit(EditAction::Insert, "123456"));
	std::string_view text;
	assert(tree.GetText(4, text) && text == "1234");
	assert(FindText(tree, "****") && !FindText(tree, "1234") && !FindText(tree, "Enter PIN"));
	assert(tree.Edit(EditAction::SelectAll) && tree.Selection().empty());
	// Wrapped text grows to its lines: three 4-letter words in a 50-unit column.
	Rect r;
	assert(tree.GetBounds(5, r) && r.Height >= 3 * 13);
}

static void LayoutFeatureTests() {
	Document tree;
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::Row, .Height = 100 });
	ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Box, .WidthPercent = 25 });
	ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Box, .MaxWidth = 50 });
	ui.Add({ .Id = 4, .Type = Kind::Box, .Width = 80, .Y = 120, .AlignX = 0, .Aspect = 2 });
	ui.Add({ .Id = 5, .Type = Kind::Box, .Width = 10, .Height = 10, .MinWidth = 30, .MinHeight = 40 });
	ui.Add({ .Id = 6, .Type = Kind::Button, .Width = 50, .Height = 50, .ZIndex = 1 });
	ui.Add({ .Id = 7, .Type = Kind::Button, .Width = 50, .Height = 50 });
	assert(ui.Submit(tree));
	tree.Layout(400, 400);
	Rect r;
	assert(tree.GetBounds(2, r) && r.Width == 100);
	assert(tree.GetBounds(3, r) && r.Width == 50);
	assert(tree.GetBounds(4, r) && r.Width == 80 && r.Height == 40);
	assert(tree.GetBounds(5, r) && r.Width == 30 && r.Height == 40);
	// Button 6 comes first in the tree but its ZIndex puts it in front.
	assert(tree.HitTest(10, 10) == 6);
}

static void InputFeatureTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Box, .Options = PointerEvents, .Width = 200, .Height = 200 },
		{ .Id = 2, .Type = Kind::Scroll, .Width = 100, .Height = 100, .Y = 220 },
	};
	std::vector<Widget> widgets(std::begin(ui), std::end(ui));
	for (int i = 0; i < 30; ++i) widgets.push_back({ .Id = Key(10 + i), .Parent = 2, .Type = Kind::Button, .Height = 40 });
	assert(tree.Submit(widgets));
	tree.Layout(300, 400);
	Event events[64];
	auto drain = [&](EventType type) {
		int found = 0;
		for (size_t i = 0, count = tree.Poll(events); i < count; ++i) found += events[i].Type == type;
		return found;
	};
	assert(tree.Touch(7, Contact::Begin, 50, 50) && drain(EventType::PointerDown) == 1);
	tree.Update({}, .6f);
	assert(drain(EventType::LongPress) == 1);
	assert(tree.Touch(8, Contact::Begin, 150, 50));
	tree.Poll(events);
	assert(tree.Touch(8, Contact::Move, 170, 50) && drain(EventType::Pinch) == 1);
	tree.Touch(8, Contact::End, 170, 50);
	tree.Touch(7, Contact::End, 50, 50);
	assert(drain(EventType::PointerUp) == 2);
	// A quick flick: the release keeps the move as velocity and reports a swipe.
	tree.Touch(9, Contact::Begin, 20, 100);
	tree.Update({}, .016f);
	tree.Touch(9, Contact::Move, 120, 100);
	tree.Update({}, .016f);
	tree.Touch(9, Contact::End, 180, 100);
	bool swipe = false;
	for (size_t i = 0, count = tree.Poll(events); i < count; ++i) swipe |= events[i].Type == EventType::Swipe && events[i].X > 0;
	assert(swipe);
	// Momentum: the list keeps scrolling after a fast drag ends.
	tree.Touch(3, Contact::Begin, 50, 300);
	tree.Update({}, .016f);
	tree.Touch(3, Contact::Move, 50, 260);
	tree.Update({}, .016f);
	tree.Touch(3, Contact::End, 50, 230);
	ScrollMetrics before, after;
	assert(tree.GetScroll(2, before));
	tree.Update({}, .1f);
	assert(tree.GetScroll(2, after) && after.Offset > before.Offset);
}

static void VisualFeatureTests() {
	Document tree;
	Theme theme;
	theme.Radius = 10;
	assert(tree.SetTheme(theme));
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Box, .Options = ClipChildren, .Width = 200, .Height = 100, .Background = 0x111111ff,
			.Radius = 20, .BackgroundEnd = 0x222222ff, .GradientAngle = 90, .ShadowColor = 0x00000080, .ShadowBlur = 8, .ShadowY = 4 },
		{ .Id = 2, .Parent = 1, .Texture = 99, .Type = Kind::Image, .Width = 50, .Height = 50, .Slice = 6, .Fit = ImageFit::Cover },
	};
	assert(tree.Submit(ui));
	tree.Layout(300, 300);
	bool gradient = false, shadow = false, image = false;
	for (const auto& d : tree.Paint()) {
		gradient |= d.ColorEnd == 0x222222ff && d.Angle == 90 && d.Radius == 20;
		shadow |= d.Blur == 8 && d.Bounds.Y == 4 && d.Color == 0x00000080;
		image |= d.Texture == 99 && d.Slice == 6 && d.Fit == ImageFit::Cover && d.MaskRadius == 20 && d.Mask.Width == 200;
	}
	assert(gradient && shadow && image);
}

static size_t Count(Document& tree, EventType type, Key id = 0, float* value = nullptr) {
	Event events[64];
	size_t found = 0;
	for (size_t i = 0, count = tree.Poll(events); i < count; ++i) {
		if (events[i].Type != type || (id && events[i].Id != id)) continue;
		++found;
		if (value) *value = events[i].Value;
	}
	return found;
}
static void Click(Document& tree, float x, float y) {
	tree.Update({ .X = x, .Y = y, .Down = true, .Held = true }, 0);
	tree.Update({ .X = x, .Y = y, .Up = true }, 0);
}

static void TitleBarButtonTests() {
	Document tree;
	Widget widgets[] = {
		{ .Id = 1, .Type = Kind::Dropdown, .Width = 100, .Height = 32, .Y = 50, .TextLength = 3 },
		{ .Id = 2, .Type = Kind::Button, .Options = TitleBarButton, .Width = 46, .Height = 34, .X = 254 },
		{ .Id = 3, .Type = Kind::Button, .Width = 80, .Height = 34, .X = 140 },
		{ .Id = 4, .Type = Kind::Column, .Options = Hidden, .Width = 120, .Height = 80, .Y = 100 },
	};
	assert(tree.Submit(widgets, "A\nB"));
	tree.Layout(300, 240);
	assert(tree.SetDropdownOpen(1, true));
	Click(tree, 160, 15);
	assert(Count(tree, EventType::Click) == 0);
	assert(tree.SetDropdownOpen(1, true));
	Click(tree, 275, 15);
	assert(Count(tree, EventType::Click, 2) == 1);
	assert(tree.SetDropdownOpen(1, true));
	tree.Update({ .X = 275, .Y = 15, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 160, .Y = 15, .Up = true }, 0);
	assert(Count(tree, EventType::Click) == 0);
	widgets[3].Options = Popover;
	assert(tree.Submit(widgets, "A\nB"));
	Click(tree, 275, 15);
	assert(Count(tree, EventType::Click, 2) == 1);
	widgets[3].Options = Modal;
	assert(tree.Submit(widgets, "A\nB"));
	Click(tree, 275, 15);
	assert(Count(tree, EventType::Click) == 0);
}

static void ComponentTests() {
	{
		// Checkbox and a radio group: radios under one parent clear each other.
		Document tree;
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Column, .Gap = 4 });
		ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Checkbox, .Height = 40 }, "Music");
		ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Radio, .Height = 40, .Value = 1 }, "Easy");
		ui.Add({ .Id = 4, .Parent = 1, .Type = Kind::Radio, .Height = 40 }, "Hard");
		assert(ui.Submit(tree));
		tree.Layout(300, 300);
		Click(tree, 20, 20);
		float value = 0;
		assert(Count(tree, EventType::Change, 2, &value) == 1 && value == 1);
		tree.Update({}, 1);
		bool tick = false;
		for (const auto& d : tree.Paint()) tick |= d.Rotation != 0;
		assert(tick);
		Click(tree, 20, 108);
		Event events[16];
		const size_t count = tree.Poll(events);
		bool hard = false, easy = false;
		for (size_t i = 0; i < count; ++i) {
			hard |= events[i].Type == EventType::Change && events[i].Id == 4 && events[i].Value == 1;
			easy |= events[i].Type == EventType::Change && events[i].Id == 3 && events[i].Value == 0;
		}
		assert(hard && easy);
		Click(tree, 20, 108);
		assert(Count(tree, EventType::Change) == 0);
		bool checked = false;
		for (const auto& node : tree.Semantics()) checked |= node.Id == 4 && (node.State & IsChecked) && node.Type == Role::Toggle;
		assert(checked);
	}
	{
		// Segments: a click picks the segment under the pointer, arrows step, right to left mirrors.
		Document tree;
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Segmented, .Width = 300, .Height = 40 }, "Low\nMid\nHigh");
		ui.Add({ .Id = 2, .Type = Kind::Tabs, .Options = RightToLeft, .Width = 300, .Height = 40, .Y = 100 }, "One\nTwo\nThree");
		assert(ui.Submit(tree));
		tree.Layout(400, 300);
		Click(tree, 250, 20);
		float value = -1;
		assert(Count(tree, EventType::Change, 1, &value) == 1 && value == 2);
		tree.Update({ .Left = true }, 0);
		assert(Count(tree, EventType::Change, 1, &value) == 1 && value == 1);
		// Right to left, the tabs hug the right edge (x 100 to 400) and the first tab is the rightmost.
		Click(tree, 350, 120);
		assert(Count(tree, EventType::Change, 2, &value) == 0);
		Click(tree, 120, 120);
		assert(Count(tree, EventType::Change, 2, &value) == 1 && value == 2);
		DropdownState state;
		assert(tree.GetDropdown(1, state) && state.Count == 3 && state.Selected == 1);
		size_t labels = 0;
		for (const auto& d : tree.Paint()) labels += d.Text == "Low" || d.Text == "Mid" || d.Text == "High";
		assert(labels == 3);
	}
	{
		// A spinner keeps repainting while visible; a selected item is announced as selected.
		Document tree;
		Widget ui[] = {
			{ .Id = 1, .Type = Kind::Spinner, .Width = 40, .Height = 40 },
			{ .Id = 2, .Type = Kind::Button, .Options = Selected, .Width = 100, .Height = 40, .Y = 50 },
		};
		assert(tree.Submit(ui));
		tree.Layout(200, 200);
		tree.Paint();
		const auto before = tree.GetStats().Paints;
		tree.Update({}, .1f);
		tree.Paint();
		assert(tree.GetStats().Paints > before);
		bool selected = false;
		for (const auto& node : tree.Semantics()) selected |= node.Id == 2 && (node.State & IsSelected);
		assert(selected);
	}
	{
		// Tooltip: shown after the pointer rests on the widget, hidden by a press.
		Document tree;
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Button, .Width = 100, .Height = 40, .Y = 100 }, "Save", "", "Saves the game");
		assert(ui.Submit(tree));
		tree.Layout(400, 300);
		tree.Update({ .X = 50, .Y = 120 }, 0);
		tree.Update({ .X = 50, .Y = 120 }, .3f);
		assert(!FindText(tree, "Saves the game"));
		tree.Update({ .X = 50, .Y = 120 }, .4f);
		const Draw* tip = FindText(tree, "Saves the game");
		assert(tip && tip->Bounds.Y + tip->Bounds.Height <= 100);
		Theme theme;
		theme.Foreground = 0x1e2025ff;
		theme.Border = 0xc9cdd5ff;
		auto checkTooltip = [&](uint32_t background, uint32_t shadow) {
			const auto* label = FindText(tree, "Saves the game");
			assert(label && label->Color == theme.Foreground);
			bool fill = false, outline = false, shade = false;
			for (const auto& draw : tree.Paint()) {
				if (draw.Bounds.Y >= 100) continue;
				fill |= draw.Color == background;
				outline |= draw.Color == theme.Border && draw.Ring > 0;
				shade |= draw.Color == shadow && draw.Blur > 0;
			}
			assert(fill && outline && shade);
		};
		assert(tree.SetTheme(theme, 0xffffffff, 0x1f26334d));
		checkTooltip(0xffffffff, 0x1f26334d);
		assert(tree.SetTheme(theme));
		checkTooltip(theme.Surface, theme.Scrim);

		tree.Update({ .X = 50, .Y = 120, .Down = true, .Held = true }, 0);
		tree.Update({ .X = 50, .Y = 120, .Up = true }, 0);
		assert(!FindText(tree, "Saves the game"));
	}
	{
		// The popup itself still blocks the underlying tooltip. A disabled button can explain why it is disabled.
		Document tree;
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Button }, "Background", {}, "Underneath");
		ui.Add({ .Id = 2, .Type = Kind::Stack, .Options = Headless });
		ui.Add({ .Id = 3, .Parent = 2, .Type = Kind::Button, .Options = Disabled, .Width = 100, .Height = 32 },
			"Step", {}, "Step one frame\nPlay first");
		ui.Add({ .Id = 4, .Parent = 2, .Type = Kind::Box, .Width = 100, .Height = 20, .Y = 60,
			.Background = 0xff0000ff, .BackgroundEnd = 0x0000ffff }, {}, {}, "0.5 #00ff00");
		assert(ui.Submit(tree));
		tree.Layout(250, 200);
		auto hover = [&](float y) {
			tree.Update({ .X = 45, .Y = y }, 0);
			tree.Update({ .X = 45, .Y = y }, .65f);
		};
		hover(14);
		const auto* first = FindText(tree, "Step one frame");
		const auto* second = FindText(tree, "Play first");
		assert(first && second && first->Bounds.Y < second->Bounds.Y && !FindText(tree, "Underneath"));
		hover(70);
		assert(!FindText(tree, "0.5 #00ff00") && !FindText(tree, "Underneath"));
		hover(100);
		assert(FindText(tree, "Underneath"));
		// A popup appearing under a stationary pointer hides the previous hint.
		ui.Add({ .Id = 5, .Parent = 2, .Type = Kind::Button, .Width = 100, .Height = 32, .Y = 90 }, "Close", {}, "Close popup");
		assert(ui.Submit(tree));
		tree.Layout(250, 200);
		hover(100);
		assert(!FindText(tree, "Underneath") && FindText(tree, "Close popup"));
		tree.Update({ .Enabled = false }, .016f);
		assert(!FindText(tree, "Close popup"));
		assert(!FindText(tree, "Underneath"));
	}
	{
		// Modal: dims, takes input and focus, and a press outside or Escape asks it to close.
		Document tree;
		Theme theme;
		theme.Scrim = 0x00000080;
		assert(tree.SetTheme(theme));
		Widget ui[] = {
			{ .Id = 1, .Type = Kind::Button, .Width = 100, .Height = 40 },
			{ .Id = 2, .Type = Kind::Column, .Options = Modal, .Width = 200, .Height = 100, .X = 100, .Y = 100 },
			{ .Id = 3, .Parent = 2, .Type = Kind::Button, .Height = 40 },
		};
		assert(tree.Submit(ui));
		tree.Layout(400, 300);
		auto scrim = [&] {
			for (const auto& d : tree.Paint()) if (d.Color == 0x00000080 && d.Bounds.Width == 400) return true;
			return false;
		};
		assert(scrim());
		Click(tree, 20, 20);
		assert(Count(tree, EventType::Click, 1) == 0);
		assert(Count(tree, EventType::Cancel, 2) == 0);
		tree.Update({ .X = 20, .Y = 20, .Down = true, .Held = true }, 0);
		assert(Count(tree, EventType::Cancel, 2) == 1);
		tree.Update({ .X = 20, .Y = 20, .Up = true }, 0);
		tree.Update({ .Next = true }, 0);
		assert(tree.Focused() == 3);
		tree.Update({ .Cancel = true }, 0);
		assert(Count(tree, EventType::Cancel, 2) == 1);
		assert(tree.Semantics().size() == 2 && tree.Semantics()[0].Id == 2);
		Widget popover[] = {
			{ .Id = 1, .Type = Kind::Button, .Width = 100, .Height = 40 },
			{ .Id = 2, .Type = Kind::Column, .Options = Popover, .Width = 200, .Height = 100, .X = 100, .Y = 100 },
		};
		assert(tree.Submit(popover));
		tree.Layout(400, 300);
		assert(!scrim());
	}
	{
		// Context menus: a right-click reports the widget, OpenMenu shows items and reports the choice.
		Document tree;
		Widget ui[] = {
			{ .Id = 1, .Type = Kind::Box, .Width = 200, .Height = 100, .Background = 0x333333ff },
			{ .Id = 2, .Type = Kind::Button, .Width = 100, .Height = 40, .Y = 150 },
		};
		assert(tree.Submit(ui));
		tree.Layout(400, 400);
		tree.Update({ .X = 30, .Y = 30, .Secondary = true }, 0);
		Event events[8];
		assert(tree.Poll(events) == 1 && events[0].Type == EventType::ContextMenu && events[0].Id == 1 && events[0].X == 30);
		assert(tree.OpenMenu(1, 30, 30, "Copy\nPaste\nDelete", 1));
		assert(Count(tree, EventType::Opened, 1) == 1 && FindText(tree, "Paste"));
		// Rebuilding the tree keeps the menu while its owner remains.
		assert(tree.Submit(ui));
		tree.Layout(400, 400);
		const Draw* paste = FindText(tree, "Delete");
		assert(paste);
		const float x = paste->Bounds.X + paste->Bounds.Width * .5f, y = paste->Bounds.Y + paste->Bounds.Height * .5f;
		Click(tree, x, y);
		float value = -1;
		tree.Poll(events);
		bool chosen = false, closed = false;
		for (const auto& e : events) {
			chosen |= e.Type == EventType::Select && e.Id == 1 && e.Value == 2;
			closed |= e.Type == EventType::Closed && e.Id == 1 && e.Value == -1;
		}
		(void)value;
		assert(chosen && closed && !FindText(tree, "Paste"));
		assert(tree.OpenMenu(2, 10, 10, "A\nB") && tree.CloseMenu() && !tree.CloseMenu() && !tree.OpenMenu(2, 0, 0, "\n"));
	}
}

static void RotationTests() {
	Document tree;
	Widget ui[] = { { .Id = 1, .Type = Kind::Button, .Width = 100, .Height = 20, .X = 50, .Y = 90 } };
	assert(tree.Submit(ui));
	tree.Layout(200, 200);
	// Separate tracks share a widget: rotation runs on while a later opacity track starts.
	Animation turn;
	turn.To.Rotation = 90;
	turn.Duration = 1;
	turn.Easing = Curve::Linear;
	turn.Channels = ChannelRotation;
	assert(tree.Animate(1, turn));
	Animation move;
	move.To.X = 40;
	move.Duration = 1;
	move.Easing = Curve::Linear;
	move.Channels = ChannelX;
	assert(tree.Animate(1, move));
	tree.Update({}, .5f);
	Animation fade;
	fade.To.Opacity = .5f;
	fade.Duration = 0;
	fade.Channels = ChannelOpacity;
	assert(tree.Animate(1, fade));
	Pose pose;
	assert(tree.GetPose(1, pose) && std::abs(pose.Rotation - 45) < .01f && std::abs(pose.X - 20) < .01f && pose.Opacity == .5f);
	tree.Update({}, .5f);
	assert(tree.GetPose(1, pose) && pose.Rotation == 90 && pose.X == 40);
	// Turned a quarter, the 100x20 button stands upright around its center (140, 100).
	assert(tree.HitTest(140, 60) == 1 && tree.HitTest(180, 100) == 0);
	bool turned = false;
	for (const auto& d : tree.Paint()) turned |= d.Rotation == 90;
	assert(turned);
	assert(!tree.Animate(1, { .Channels = 64 }));
	assert(tree.StopAnimation(1) == false);
}

static void RightToLeftTests() {
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::Column, .Options = RightToLeft });
	ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Row, .Height = 40 });
	ui.Add({ .Id = 3, .Parent = 2, .Type = Kind::Box, .Width = 50 });
	ui.Add({ .Id = 4, .Parent = 2, .Type = Kind::Box, .Width = 60 });
	ui.Add({ .Id = 5, .Parent = 1, .Type = Kind::Slider, .Height = 40 });
	ui.Add({ .Id = 6, .Parent = 1, .Type = Kind::Toggle, .Height = 40, .Duration = .001f }, "Sound");
	ui.Add({ .Id = 7, .Parent = 1, .Type = Kind::TextField, .Height = 40 }, "", "", "Name");
	ui.Add({ .Id = 8, .Parent = 1, .Type = Kind::Stack, .Height = 40 });
	ui.Add({ .Id = 9, .Parent = 8, .Type = Kind::Box, .Width = 30 });
	assert(ui.Submit(tree));
	tree.Layout(300, 400);
	Rect r;
	assert(tree.GetBounds(3, r) && r.X == 250 && tree.GetBounds(4, r) && r.X == 190);
	// Alignment 0 is the start edge, which is the right one.
	assert(tree.GetBounds(9, r) && r.X == 270);
	// A mirrored slider runs from the right: x 200 is 180 of the 260 units of travel from the left.
	Click(tree, 200, 60);
	float value = -1;
	assert(Count(tree, EventType::Change, 5, &value) == 1 && std::abs(value - (1 - 180.f / 260)) < 1e-4f);
	const Draw* hint = FindText(tree, "Name");
	assert(hint && hint->Right && hint->Rtl);
	const Draw* label = FindText(tree, "Sound");
	assert(label && label->Right && label->Bounds.X > 60);
}

// Toggle and slider knobs grow when the pointer is over them or presses them, and settle back afterwards.
static void KnobTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Toggle, .Width = 200, .Height = 40, .TextLength = 0 },
		{ .Id = 2, .Type = Kind::Slider, .Width = 300, .Height = 40, .Y = 60, .Value = .5f },
	};
	assert(tree.Submit(ui));
	tree.Layout(400, 200);
	auto knob = [&](float top) {
		float size = 0;
		for (const auto& d : tree.Paint())
			if (d.Bounds.Width == d.Bounds.Height && d.Radius * 2 == d.Bounds.Width && d.Bounds.Width >= 20
				&& d.Bounds.Y + d.Bounds.Height * .5f > top && d.Bounds.Y + d.Bounds.Height * .5f < top + 40) size = d.Bounds.Width;
		return size;
	};
	const float toggle = knob(0), slider = knob(60);
	assert(toggle > 20 && slider == 40);
	// Hosts paint every frame; the fades start from what a paint saw.
	auto frame = [&](Input input, float seconds) { tree.Update(input, seconds); tree.Paint(); };
	// Over the toggle's row but not its switch: no growth.
	frame({ .X = 20, .Y = 20 }, 0);
	frame({ .X = 20, .Y = 20 }, .3f);
	assert(knob(0) == toggle);
	// Over the switch: a tenth larger; held down: another tenth.
	frame({ .X = 180, .Y = 20 }, 0);
	frame({ .X = 180, .Y = 20 }, .3f);
	assert(std::abs(knob(0) - toggle * 1.1f) < .01f);
	frame({ .X = 180, .Y = 20, .Down = true, .Held = true }, 0);
	assert(std::abs(knob(0) - toggle * 1.2f) < .01f);
	frame({ .X = 180, .Y = 20, .Up = true }, 0);
	frame({ .X = 390, .Y = 190 }, 0);
	frame({ .X = 390, .Y = 190 }, .5f);
	assert(std::abs(knob(0) - toggle) < .01f);
	// The slider knob grows only over the knob itself (x 130 to 170), keeps its center and reaches past its bounds.
	frame({ .X = 20, .Y = 80 }, 0);
	frame({ .X = 20, .Y = 80 }, .3f);
	assert(knob(60) == 40);
	frame({ .X = 150, .Y = 80 }, 0);
	frame({ .X = 150, .Y = 80 }, .3f);
	assert(std::abs(knob(60) - 44.8f) < .01f);
	for (const auto& d : tree.Paint())
		if (d.Bounds.Width > 44 && d.Bounds.Width == d.Bounds.Height)
			assert(std::abs(d.Bounds.X + d.Bounds.Width * .5f - 150) < .01f && d.Clip.Height == 200);
	// The keyboard focus ring hugs the toggle's switch and the slider's knob, and follows the knob as it moves.
	frame({ .X = 390, .Y = 190 }, .5f);
	frame({ .X = 390, .Y = 190 }, .5f);
	Theme theme;
	auto ring = [&] {
		for (const auto& d : tree.Paint()) if (d.Ring == 2 && d.Color == theme.Focus) return d.Bounds;
		return Rect{};
	};
	// The earlier click focused the toggle, so Next moves to the slider and wraps back.
	frame({ .Next = true }, 0);
	Rect r = ring();
	assert(r.Width == 46 && std::abs(r.X + 23 - 150) < .01f);
	frame({ .Right = true }, 0);
	r = ring();
	assert(std::abs(r.X + 23 - (20 + 260 * .55f)) < .01f);
	frame({ .Next = true }, 0);
	r = ring();
	assert(r.Width == 56 + 6 && r.Height == 32 + 6 && r.X == 144 - 3);
}

// Hover and press on a segmented control light one segment; the track and the chosen pill keep their colors.
static void SegmentFeedbackTests() {
	Document tree;
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::Segmented, .Width = 400, .Height = 40 }, "A\nB\nC\nD");
	assert(ui.Submit(tree));
	tree.Layout(500, 100);
	auto at = [&](float x) {
		uint32_t color = 0;
		for (const auto& d : tree.Paint())
			if (d.Text.empty() && d.Bounds.Contains(x, 20) && d.Bounds.Width < 400) color = d.Color;
		return color;
	};
	auto track = [&] {
		for (const auto& d : tree.Paint()) if (d.Bounds.Width == 400) return d.Color;
		return 0u;
	};
	const uint32_t idleTrack = track(), pill = at(50);
	assert(at(250) == 0);
	tree.Update({ .X = 250, .Y = 20 }, 0);
	tree.Paint();
	tree.Update({ .X = 250, .Y = 20 }, .3f);
	const uint32_t hovered = at(250);
	assert(hovered && track() == idleTrack && at(50) == pill && at(350) == 0);
	tree.Update({ .X = 250, .Y = 20, .Down = true, .Held = true }, 0);
	assert(at(250) && at(250) != hovered && track() == idleTrack && at(50) == pill);
	// Released, the new choice's pill slides in at full color while the press fades.
	tree.Update({ .X = 250, .Y = 20, .Up = true }, 0);
	tree.Paint();
	tree.Update({ .X = 250, .Y = 20 }, .05f);
	uint32_t sliding = 0;
	for (const auto& d : tree.Paint())
		if (d.Text.empty() && d.Bounds.Width < 400 && d.Bounds.X > 3 && (d.Color >> 8) == (pill >> 8)) sliding = d.Color;
	assert(sliding == pill);
	// Pressing the chosen segment itself still darkens its pill.
	tree.Update({ .X = 250, .Y = 20 }, 1);
	tree.Paint();
	tree.Update({ .X = 250, .Y = 20, .Down = true, .Held = true }, 0);
	bool darker = false;
	for (const auto& d : tree.Paint()) darker |= d.Text.empty() && d.Bounds.Contains(250, 20) && d.Color != pill && (d.Color & 255) == 255 && d.Bounds.Width < 400;
	assert(darker);
}

// A shadow reaches past its widget and a plain column around it; a scroll view still cuts it off.
static void ShadowClipTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Column, .Width = 200, .Height = 100, .X = 50, .Y = 50 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Button, .Height = 60, .ShadowColor = 0x00000080, .ShadowBlur = 18, .ShadowY = 8 },
		{ .Id = 3, .Type = Kind::Scroll, .Width = 200, .Height = 100, .X = 50, .Y = 200 },
		{ .Id = 4, .Parent = 3, .Type = Kind::Button, .Height = 60, .ShadowColor = 0x00000080, .ShadowBlur = 18 },
	};
	assert(tree.Submit(ui));
	tree.Layout(400, 400);
	int found = 0;
	for (const auto& d : tree.Paint()) {
		if (d.Blur <= 0) continue;
		++found;
		if (d.Bounds.Y < 150) assert(d.Clip.Width == 400 && d.Clip.Height == 400);
		else assert(d.Clip.X == 50 && d.Clip.Width == 200);
	}
	assert(found == 2);
}

// The caret takes its own color and blink cycle; links are underlined text that clicks.
static void CaretAndLinkTests() {
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::TextField, .Width = 300, .Height = 40, .CaretColor = 0xff0000ff, .CaretBlink = .4f }, "abc");
	ui.Add({ .Id = 2, .Type = Kind::TextField, .Width = 300, .Height = 40, .Y = 50, .CaretBlink = -1 }, "abc");
	ui.Add({ .Id = 3, .Type = Kind::Link, .Width = -1, .Height = -1, .Y = 100, .AlignX = 0 }, "Terms of service");
	assert(ui.Submit(tree));
	tree.Layout(400, 300);
	auto caret = [&](uint32_t color) {
		for (const auto& d : tree.Paint()) if (d.Bounds.Width == 1.5f && d.Color == color) return true;
		return false;
	};
	assert(tree.SetFocus(1) && caret(0xff0000ff));
	// Half of a 0.4 s cycle hides it, the next half shows it again.
	tree.Update({}, .25f);
	assert(!caret(0xff0000ff));
	tree.Update({}, .2f);
	assert(caret(0xff0000ff));
	// A negative cycle keeps the caret on, in the text color.
	Theme theme;
	assert(tree.SetFocus(2));
	for (int i = 0; i < 6; ++i) { tree.Update({}, .3f); assert(caret(theme.Foreground)); }
	// The link: theme Link color, an underline as wide as its text, no surface, natural height.
	Rect r;
	assert(tree.GetBounds(3, r) && r.Height < 36 && r.Width == 160);
	const Draw* text = FindText(tree, "Terms of service");
	assert(text && text->Color == theme.Link);
	bool underline = false, surface = false;
	for (const auto& d : tree.Paint()) {
		underline |= d.Text.empty() && d.Color == theme.Link && d.Bounds.Width == 160 && d.Bounds.Height < 3 && d.Bounds.Y > r.Y + r.Height * .5f;
		surface |= d.Text.empty() && d.Bounds == r;
	}
	assert(underline && !surface);
	tree.Update({ .X = 50, .Y = r.Y + 5 }, 0);
	tree.Paint();
	tree.Update({ .X = 50, .Y = r.Y + 5 }, .3f);
	text = FindText(tree, "Terms of service");
	assert(text && text->Color != theme.Link);
	Click(tree, 50, r.Y + 5);
	assert(Count(tree, EventType::Click, 3) == 1);
	assert(tree.SetFocus(3));
	tree.Update({ .Activate = true }, 0);
	assert(Count(tree, EventType::Click, 3) == 1);
	bool button = false;
	for (const auto& node : tree.Semantics()) button |= node.Id == 3 && node.Type == Role::Button && (node.Actions & uint32_t(Action::Activate));
	assert(button);
}

// Split: children share by weight, dividers drag live, sizes survive rebuilds until the weights change.
static void SplitTests() {
	Document tree;
	auto submit = [&](float weight) {
		Widget ui[] = {
			{ .Id = 1, .Type = Kind::Split, .Options = Horizontal, .Width = 406, .Height = 200 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Box, .Weight = weight },
			{ .Id = 3, .Parent = 1, .Type = Kind::Split, .Weight = 3 },
			{ .Id = 4, .Parent = 3, .Type = Kind::Box, .MinHeight = 50 },
			{ .Id = 5, .Parent = 3, .Type = Kind::Box },
		};
		assert(tree.Submit(ui));
		tree.Layout(406, 200);
	};
	submit(1);
	Rect a, b;
	// 400 units after the 6-unit divider, one part to three.
	assert(tree.GetBounds(2, a) && a.Width == 100 && tree.GetBounds(3, b) && b.X == 106 && b.Width == 300);
	assert(tree.GetBounds(4, a) && a.Height == 97 && tree.GetBounds(5, b) && b.Y == 103);
	// Dragging the vertical divider 50 units right moves the boundary with the pointer.
	tree.Update({ .X = 103, .Y = 100 }, 0);
	tree.Update({ .X = 103, .Y = 100, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 153, .Y = 100, .Held = true }, 0);
	assert(tree.GetBounds(2, a) && std::abs(a.Width - 150) < .01f);
	float value = -1;
	assert(Count(tree, EventType::Change, 1, &value) == 1 && value == 0);
	tree.Update({ .X = 153, .Y = 100, .Up = true }, 0);
	float shares[4]{};
	assert(tree.GetSplitShares(1, shares) == 2 && std::abs(shares[0] - .375f) < .001f && std::abs(shares[1] - .625f) < .001f);
	// Minimum sizes hold: the top pane of the inner split stops at its 50-unit minimum.
	tree.Update({ .X = 300, .Y = 100 }, 0);
	tree.Update({ .X = 300, .Y = 100, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 300, .Y = 0, .Held = true }, 0);
	tree.Update({ .X = 300, .Y = 0, .Up = true }, 0);
	assert(tree.GetBounds(4, a) && std::abs(a.Height - 50) < .01f);
	// A rebuild with the same children keeps the dragged sizes; new weights reset them.
	submit(1);
	assert(tree.GetBounds(2, a) && std::abs(a.Width - 150) < .01f);
	submit(2);
	assert(tree.GetBounds(2, a) && std::abs(a.Width - 160) < .01f);
	// Touch drags the dividers too.
	tree.Touch(4, Contact::Begin, 163, 100);
	tree.Touch(4, Contact::Move, 113, 100);
	tree.Touch(4, Contact::End, 113, 100);
	assert(tree.GetBounds(2, a) && std::abs(a.Width - 110) < .01f);
	// A rebuild in the middle of a drag with new weights (owners storing the dragged sizes) keeps the drag going.
	tree.Update({ .X = 113, .Y = 100 }, 0);
	tree.Update({ .X = 113, .Y = 100, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 133, .Y = 100, .Held = true }, 0);
	submit(7);
	tree.Update({ .X = 153, .Y = 100, .Held = true }, 0);
	assert(tree.GetBounds(2, a) && std::abs(a.Width - 150) < .01f);
	tree.Update({ .X = 153, .Y = 100, .Up = true }, 0);
	submit(7);
	assert(tree.GetBounds(2, a) && std::abs(a.Width - 150) < .01f);
	// Cursors: the side-by-side split's divider asks for a horizontal resize arrow, the stacked one for a vertical one,
	// a widget given a cursor shows it while hovered, and plain areas keep the default.
	tree.Update({ .X = 153, .Y = 100 }, 0);
	assert(tree.GetCursor() == Cursor::ResizeHorizontal);
	tree.Update({ .X = 300, .Y = 0 }, 0);
	assert(tree.GetBounds(4, a));
	tree.Update({ .X = 300, .Y = a.Y + a.Height + 3 }, 0);
	assert(tree.GetCursor() == Cursor::ResizeVertical);
	tree.Update({ .X = 60, .Y = 100 }, 0);
	assert(tree.GetCursor() == Cursor::Default);
	// A widget in front that takes the pointer hides the divider beneath it.
	{
		Document covered;
		Widget ui[] = {
			{ .Id = 1, .Type = Kind::Stack, .Options = DropTarget },
			{ .Id = 2, .Parent = 1, .Type = Kind::Split, .Options = Horizontal },
			{ .Id = 3, .Parent = 2, .Type = Kind::Box },
			{ .Id = 4, .Parent = 2, .Type = Kind::Box },
			{ .Id = 5, .Parent = 1, .Type = Kind::Box, .Options = BlockPointer, .Width = 100, .Height = 100, .Y = 150 },
		};
		assert(covered.Submit(ui));
		covered.Layout(406, 400);
		// The divider sits at x 200..206: free above the box, covered by it from y 150.
		covered.Update({ .X = 203, .Y = 50, .Down = true, .Held = true }, 0);
		covered.Update({ .X = 243, .Y = 50, .Held = true }, 0);
		covered.Update({ .X = 243, .Y = 50, .Up = true }, 0);
		Rect pane;
		assert(covered.GetBounds(3, pane) && std::abs(pane.Width - 240) < .01f);
		Widget moved[] = { ui[0], ui[1], ui[2], ui[3], ui[4] };
		moved[4].X = 190;
		assert(covered.Submit(moved));
		covered.Layout(406, 400);
		covered.Update({ .X = 243, .Y = 200, .Down = true, .Held = true }, 0);
		covered.Update({ .X = 300, .Y = 200, .Held = true }, 0);
		covered.Update({ .X = 300, .Y = 200, .Up = true }, 0);
		assert(covered.GetBounds(3, pane) && std::abs(pane.Width - 240) < .01f);
	}
	// Wrapping content in a pane wraps at the pane's width, also after a divider drag.
	{
		Document panes;
		Widget wrap[12] = {
			{ .Id = 1, .Type = Kind::Split, .Options = Horizontal },
			{ .Id = 2, .Parent = 1, .Type = Kind::Box, .Weight = 3 },
			{ .Id = 3, .Parent = 1, .Type = Kind::Scroll },
			{ .Id = 4, .Parent = 3, .Type = Kind::Wrap, .Height = -1, .Gap = 10 },
		};
		for (int i = 0; i < 8; ++i) wrap[4 + i] = { .Id = Key(10 + i), .Parent = 4, .Type = Kind::Text, .Width = 72, .Height = 72 };
		assert(panes.Submit(wrap));
		panes.Layout(1846, 600);
		Rect grid, sixth;
		// 460 units hold five 72-unit tiles a row.
		assert(panes.GetBounds(4, grid) && grid.Height == 154 && panes.GetBounds(15, sixth) && sixth.Y == 82);
		// Narrowing the pane to 300 units wraps three a row.
		panes.Update({ .X = 1383, .Y = 300 }, 0);
		panes.Update({ .X = 1383, .Y = 300, .Down = true, .Held = true }, 0);
		panes.Update({ .X = 1543, .Y = 300, .Held = true }, 0);
		panes.Update({ .X = 1543, .Y = 300, .Up = true }, 0);
		assert(panes.GetBounds(4, grid) && grid.Height == 236);
	}
	// Drops report where the pointer was.
	Widget drag[] = {
		{ .Id = 10, .Type = Kind::Button, .Options = Draggable, .Width = 50, .Height = 30, .DragGroup = 7 },
		{ .Id = 11, .Type = Kind::Box, .Options = DropTarget, .Width = 200, .Height = 100, .Y = 100, .DragGroup = 7 },
	};
	assert(tree.Submit(drag));
	tree.Layout(400, 300);
	tree.Update({ .X = 20, .Y = 10, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 60, .Y = 150, .Held = true }, 0);
	// A source with a transparent accent draws no ghost next to the pointer.
	{
		const size_t ghosted = tree.Paint().size();
		Widget bare[] = { drag[0], drag[1] };
		bare[0].Accent = 0x45c8ae00;
		assert(tree.Submit(bare));
		assert(tree.Paint().size() == ghosted - 2);
		assert(tree.Submit(drag));
	}
	// The hovered target is tinted with its accent, unless that accent is fully transparent.
	{
		bool tinted = false;
		for (const auto& d : tree.Paint()) tinted |= d.Bounds.Y == 100 && d.Bounds.Width == 200 && (d.Color & 255) == 100;
		assert(tinted);
		Widget quiet[] = { drag[0], drag[1] };
		quiet[1].Accent = 0x45c8ae00;
		assert(tree.Submit(quiet));
		tinted = false;
		for (const auto& d : tree.Paint()) tinted |= d.Bounds.Y == 100 && d.Bounds.Width == 200 && (d.Color & 255) == 100;
		assert(!tinted);
	}
	// A rebuild while hovering keeps the target, so releasing without another move still drops.
	assert(tree.Submit(drag));
	tree.Update({ .X = 60, .Y = 150, .Up = true }, 0);
	Event events[16];
	bool dropped = false;
	for (size_t i = 0, count = tree.Poll(events); i < count; ++i)
		dropped |= events[i].Type == EventType::Drop && events[i].Id == 11 && events[i].X == 60 && events[i].Y == 150;
	assert(dropped);
}

// A swipe row inside a list claims a sideways drag: the list stops following it and the row's button gets no click.
static void ClaimPointerTests() {
	Document tree;
	std::vector<Widget> widgets = { { .Id = 1, .Type = Kind::Scroll, .Width = 200, .Height = 200 } };
	for (int i = 0; i < 10; ++i) {
		widgets.push_back({ .Id = Key(10 + i), .Parent = 1, .Type = Kind::Stack, .Options = PointerEvents, .Height = 60 });
		widgets.push_back({ .Id = Key(30 + i), .Parent = Key(10 + i), .Type = Kind::Button });
	}
	assert(tree.Submit(widgets));
	tree.Layout(200, 200);
	Event events[64];
	auto count = [&](EventType type, Key id) {
		int found = 0;
		for (size_t i = 0, n = tree.Poll(events); i < n; ++i) found += events[i].Type == type && events[i].Id == id;
		return found;
	};
	assert(!tree.ClaimPointer(10));
	// Touch: the row gets the pointer events, the list does not scroll once claimed, and no click follows.
	assert(tree.Touch(4, Contact::Begin, 100, 30) && count(EventType::PointerDown, 10) == 1);
	tree.Touch(4, Contact::Move, 110, 31);
	assert(tree.ClaimPointer(10));
	tree.Touch(4, Contact::Move, 150, 90);
	tree.Touch(4, Contact::End, 150, 90);
	ScrollMetrics metrics;
	assert(tree.GetScroll(1, metrics) && metrics.Offset == 0);
	tree.Update({}, 0);
	{
		bool clicked = false, moved = false, up = false;
		for (size_t i = 0, n = tree.Poll(events); i < n; ++i) {
			clicked |= events[i].Type == EventType::Click;
			moved |= events[i].Type == EventType::PointerMove && events[i].Id == 10;
			up |= events[i].Type == EventType::PointerUp && events[i].Id == 10;
		}
		assert(!clicked && moved && up);
	}
	// The mouse: the same, and an unclaimed drag still scrolls.
	tree.Update({ .X = 100, .Y = 30, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 110, .Y = 31, .Held = true }, 0);
	assert(tree.ClaimPointer(10));
	tree.Update({ .X = 150, .Y = 90, .Held = true }, 0);
	tree.Update({ .X = 150, .Y = 90, .Up = true }, 0);
	assert(tree.GetScroll(1, metrics) && metrics.Offset == 0 && count(EventType::Click, 30) == 0);
	tree.Update({ .X = 100, .Y = 150, .Down = true, .Held = true }, 0);
	tree.Update({ .X = 100, .Y = 100, .Held = true }, 0);
	tree.Update({ .X = 100, .Y = 100, .Up = true }, 0);
	assert(tree.GetScroll(1, metrics) && metrics.Offset > 40);

	// Nested gesture widgets both follow a finger; when the inner one claims it, the outer one lets go.
	Document nested;
	Widget layers[] = {
		{ .Id = 1, .Type = Kind::Stack, .Options = PointerEvents, .Width = 200, .Height = 200 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Stack, .Options = PointerEvents, .Height = 60 },
		{ .Id = 3, .Parent = 2, .Type = Kind::Button },
	};
	assert(nested.Submit(layers));
	nested.Layout(200, 200);
	nested.Touch(1, Contact::Begin, 50, 30);
	int downs = 0;
	for (size_t i = 0, n = nested.Poll(events); i < n; ++i) downs += events[i].Type == EventType::PointerDown;
	assert(downs == 2);
	assert(nested.ClaimPointer(2));
	nested.Touch(1, Contact::Move, 90, 30);
	nested.Touch(1, Contact::End, 90, 30);
	int outerUps = 0, outerMoves = 0, innerMoves = 0, innerUps = 0;
	for (size_t i = 0, n = nested.Poll(events); i < n; ++i) {
		outerUps += events[i].Type == EventType::PointerUp && events[i].Id == 1;
		outerMoves += events[i].Type == EventType::PointerMove && events[i].Id == 1;
		innerMoves += events[i].Type == EventType::PointerMove && events[i].Id == 2;
		innerUps += events[i].Type == EventType::PointerUp && events[i].Id == 2;
	}
	assert(outerUps == 1 && outerMoves == 0 && innerMoves == 1 && innerUps == 1);
}

// Lines draw one rotated stroke along their box's diagonal, even with no height; fields honor Align.
static void LineAndFieldAlignTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 300 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Line, .Width = 100, .Height = 100, .X = 10, .Y = 10, .Background = 0xff0000ff, .BorderWidth = 4 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Line, .Width = 100, .Height = 100, .X = 10, .Y = 150, .Value = 1, .Background = 0x00ff00ff },
		{ .Id = 4, .Parent = 1, .Type = Kind::Line, .Width = 200, .Height = -1, .X = 150, .Y = 20, .Background = 0x0000ffff },
		{ .Id = 5, .Parent = 1, .Type = Kind::TextField, .Width = 300, .Height = 40, .Y = 250, .Padding = 10, .Align = TextAlign::Center },
	};
	assert(tree.Submit(ui) && tree.SetText(5, "12"));
	tree.Layout(400, 300);
	Rect r;
	assert(tree.GetBounds(4, r) && r.Height == 0);
	float falling = 0, rising = 0, flat = 99;
	float textX = -1;
	for (const auto& d : tree.Paint()) {
		if (d.Color == 0xff0000ff) { falling = d.Rotation; assert(d.Bounds.Height == 4 && std::abs(d.Bounds.Width - (std::hypot(100.f, 100.f) + 4)) < .01f); }
		if (d.Color == 0x00ff00ff) rising = d.Rotation;
		if (d.Color == 0x0000ffff) flat = d.Rotation;
		if (d.Text == "12") textX = d.Bounds.X;
	}
	assert(std::abs(falling - 45) < .01f && std::abs(rising + 45) < .01f && flat == 0);
	// The default measure gives "12" 0.6 em per glyph: the field's 280 units of room center it.
	const float used = tree.Paint().size() ? 2 * .6f * 18 : 0;
	assert(textX > 10 + (280 - used) * .5f - 1 && textX < 10 + (280 - used) * .5f + 1);
	// A click right of the centered text puts the caret at its end, left of it at its start.
	Click(tree, 290, 270);
	TextSelection sel;
	assert(tree.GetSelection(sel) && sel.Caret == 2);
	Click(tree, 30, 270);
	assert(tree.GetSelection(sel) && sel.Caret == 0);
}

static uint8_t AlphaAt(const std::vector<uint8_t>& rgba, int width, int x, int y) { return rgba[(size_t(y) * width + x) * 4 + 3]; }

static void PathShapeTests() {
	namespace P = PathShape;
	P::Outline o;
	// Tiles hold the pixels of the whole raster, without the empty ones and with solid areas stored once.
	{
		constexpr int w = 1000, h = 700;
		assert(P::Parse("M20 20 H420 V320 H20 Z M900 600 L990 690 L880 690 Z", o));
		std::vector<uint8_t> whole;
		P::Rasterize(o, { .Fill = 0xff8800ff }, 1, 1, 0, 0, w, h, whole);
		P::Tiles tiles;
		assert(P::RasterizeTiles(o, { .Fill = 0xff8800ff }, 1, 1, 0, 0, w, h, .6f, tiles));
		assert(tiles.Rgba.size() * 4 < whole.size());
		std::vector<uint8_t> back(whole.size());
		constexpr int cell = P::k_TileSize + 2;
		for (const P::Tile& tile : tiles.Cells) for (int i = 0; i < tile.Span; ++i)
			for (int y = 0; y < P::k_TileSize; ++y) for (int x = 0; x < P::k_TileSize; ++x) {
				const int px = (tile.X + i) * P::k_TileSize + x, py = tile.Y * P::k_TileSize + y;
				if (px >= w || py >= h) continue;
				const int sx = int(tile.Cell) % tiles.Columns * cell + 1 + x, sy = int(tile.Cell) / tiles.Columns * cell + 1 + y;
				std::copy_n(&tiles.Rgba[(size_t(sy) * tiles.Width + sx) * 4], 4, &back[(size_t(py) * w + px) * 4]);
			}
		for (size_t i = 3; i < whole.size(); i += 4) assert(std::abs(whole[i] - back[i]) <= 32);
	}
	assert(P::Parse("M0 0 L10 0 L10 10 Z", o) && o.Contours.size() == 1 && o.Contours[0].Count == 3 && o.Contours[0].Closed);
	assert(o.MinX == 0 && o.MaxX == 10 && o.MinY == 0 && o.MaxY == 10);
	// Relative commands, H and V, implicit lines after a move and packed arc flags.
	assert(P::Parse("m10 10 h20 v20 h-20 z", o) && o.MinX == 10 && o.MaxX == 30 && o.MaxY == 30);
	assert(P::Parse("M0 0 10 5 20 0", o) && o.Contours[0].Count == 3);
	assert(P::Parse("M0 50 A50 50 0 0 1 100 50", o) && o.MinY < .5f && o.MaxY == 50);
	// Single arcs are recognized, so hosts can draw dials and progress rings without rasterizing each value.
	{
		P::ArcLine arc;
		auto near = [](float a, float b) { return std::abs(a - b) < .05f; };
		assert(P::ParseArc("M100 50 A50 50 0 0 1 50 100", arc) && near(arc.X, 50) && near(arc.Y, 50) && near(arc.Radius, 50) && near(arc.Start, 0) && near(arc.Sweep, 90) && !arc.Centered);
		// Counterclockwise lines start at their other end; moves before the line frame it.
		assert(P::ParseArc("M0 0 M100 100 M50 100 A50 50 0 0 0 100 50", arc) && near(arc.Start, 0) && near(arc.Sweep, 90) && arc.Centered);
		assert(P::ParseArc("M100 50 A50 50 0 0 1 50 100 A50 50 0 0 1 0 50 A50 50 0 0 1 50 0", arc) && near(arc.Sweep, 270));
		assert(P::ParseArc("M100 50 A50 50 0 0 1 0 50 A50 50 0 0 1 100 50 Z", arc) && arc.Sweep == 360 && arc.Centered);
		// Anything more than one circular line is not.
		for (const char* other : { "", "M0 0", "M0 0 L9 9", "M100 50 A50 40 0 0 1 50 90", "M100 50 A50 50 0 0 1 50 100 Z", "M100 50 A50 50 0 0 1 50 100 L0 0",
			"M100 50 A50 50 0 0 1 50 100 A50 50 0 0 1 90 140", "M100 50 A50 50 0 0 1" }) assert(!P::ParseArc(other, arc));
	}
	assert(P::Parse("M0 50 a50 50 0 0 0 100 0", o) && o.MaxY > 99.5f);
	assert(P::Parse("M0 0a5 5 0 11 10 0", o) && o.Points.size() > 4);
	assert(P::Parse("M0 0 C 0 100 100 100 100 0", o) && std::abs(o.MaxY - 75) < .5f);
	assert(P::Parse("M0 0 Q 50 100 100 0 T 200 0", o) && o.MinY < -49 && o.MaxY > 49);
	// Moves count toward the bounds, framing icons like a viewBox.
	assert(P::Parse("M0 0M24 24M4 4L8 8", o) && o.MaxX == 24);
	assert(!P::Parse("M0 0 L", o) && !P::Parse("X1", o) && !P::Parse("M0 0 Z 5 5", o));
	assert(P::Parse("", o) && !o.HasBounds);
	// Exponents, signs and numbers run together ("1.5.5" is 1.5 and 0.5).
	assert(P::Parse("M1e1 -2.5E-1L+3 1.5.5 4", o) && o.MaxX == 10 && std::abs(o.MinY + .25f) < 1e-6f && o.Points[1].Y == 1.5f);
	assert(P::Parse("M0 0L.5-.5", o) && o.Points[1].X == .5f && o.Points[1].Y == -.5f);

	std::vector<uint8_t> px;
	P::Style fill{ .Fill = 0xff0000ff };
	assert(P::Parse("M0.5 0 L10.5 0 L10.5 10 L0.5 10 Z", o));
	P::Rasterize(o, fill, 1, 1, 0, 0, 12, 10, px);
	assert(AlphaAt(px, 12, 5, 5) == 255 && px[(5 * 12 + 5) * 4] == 255 && AlphaAt(px, 12, 11, 5) == 0);
	assert(std::abs(int(AlphaAt(px, 12, 0, 5)) - 128) <= 2 && std::abs(int(AlphaAt(px, 12, 10, 5)) - 128) <= 2);
	// Scale and offset map path units to pixels.
	P::Rasterize(o, fill, 2, 2, -1, 0, 24, 20, px);
	assert(AlphaAt(px, 24, 19, 19) == 255 && AlphaAt(px, 24, 21, 10) == 0);
	// Nested squares wound the same way: nonzero fills the middle, even-odd leaves a hole.
	assert(P::Parse("M0 0H20V20H0Z M5 5H15V15H5Z", o));
	P::Rasterize(o, fill, 1, 1, 0, 0, 20, 20, px);
	assert(AlphaAt(px, 20, 10, 10) == 255);
	fill.EvenOdd = true;
	P::Rasterize(o, fill, 1, 1, 0, 0, 20, 20, px);
	assert(AlphaAt(px, 20, 10, 10) == 0 && AlphaAt(px, 20, 2, 10) == 255);
	// Bare moves frame icons without drawing; a closed lone point is a dot.
	P::Style dots{ .Stroke = 0xffffffff, .StrokeWidth = 4 };
	assert(P::Parse("M0 0M24 24", o));
	P::Rasterize(o, dots, 1, 1, 0, 0, 30, 30, px);
	assert(AlphaAt(px, 30, 0, 0) == 0 && AlphaAt(px, 30, 23, 23) == 0);
	assert(P::Parse("M10 10Z", o));
	P::Rasterize(o, dots, 1, 1, 0, 0, 30, 30, px);
	assert(AlphaAt(px, 30, 10, 10) > 200);
	// Strokes: round-capped, dashed from an offset.
	P::Style line{ .Stroke = 0x00ff00ff, .StrokeWidth = 4 };
	assert(P::Parse("M4 10 L96 10", o));
	P::Rasterize(o, line, 1, 1, 0, 0, 100, 20, px);
	assert(AlphaAt(px, 100, 50, 10) == 255 && AlphaAt(px, 100, 50, 7) < 200 && AlphaAt(px, 100, 50, 4) == 0);
	assert(AlphaAt(px, 100, 1, 10) == 0 && AlphaAt(px, 100, 3, 10) > 0);
	line.Dash = 10;
	P::Rasterize(o, line, 1, 1, 0, 0, 100, 20, px);
	assert(AlphaAt(px, 100, 8, 10) == 255 && AlphaAt(px, 100, 19, 10) == 0 && AlphaAt(px, 100, 28, 10) == 255);
	line.DashOffset = 10;
	P::Rasterize(o, line, 1, 1, 0, 0, 100, 20, px);
	assert(AlphaAt(px, 100, 8, 10) == 0 && AlphaAt(px, 100, 19, 10) == 255);
	// Stroke over fill, and a linear gradient across the shape.
	assert(P::Parse("M0 0H40V40H0Z", o));
	P::Style both{ .Fill = 0x000000ff, .FillEnd = 0xffffffff, .Stroke = 0xff0000ff, .StrokeWidth = 4 };
	P::Rasterize(o, both, 1, 1, 0, 0, 40, 40, px);
	assert(px[(20 * 40 + 0) * 4] == 255 && px[(20 * 40 + 0) * 4 + 1] == 0);
	assert(px[(20 * 40 + 8) * 4 + 1] < 60 && px[(20 * 40 + 32) * 4 + 1] > 190);
	both.Radial = true;
	P::Rasterize(o, both, 1, 1, 0, 0, 40, 40, px);
	assert(px[(20 * 40 + 20) * 4 + 1] < 15 && px[(10 * 40 + 10) * 4 + 1] > px[(20 * 40 + 20) * 4 + 1]);
	// A conic fill turns around the bounds' center: red at the right (0 degrees), blue a quarter turn on with a
	// 90-degree span, and the end color holds past the span.
	{
		P::Style conic{ .Fill = 0xff0000ff, .FillEnd = 0x0000ffff, .Angle = 0, .Conic = true, .Span = 90 };
		assert(P::Parse("M0 0H40V40H0Z", o));
		P::Rasterize(o, conic, 1, 1, 0, 0, 40, 40, px);
		const uint8_t* right = px.data() + (20 * 40 + 38) * 4, *bottom = px.data() + (38 * 40 + 20) * 4, *left = px.data() + (20 * 40 + 2) * 4;
		assert(right[0] > 240 && right[2] < 15 && bottom[2] > 240 && bottom[0] < 15 && left[2] > 240);
		conic.Span = 360;
		P::Rasterize(o, conic, 1, 1, 0, 0, 40, 40, px);
		assert(left[0] > 100 && left[2] > 100);
	}
	// A distance field: half at the edge, full deep inside, zero far outside, falling with distance.
	{
		std::vector<uint8_t> mask(40 * 40, 0), field;
		for (int y = 10; y < 30; ++y) for (int x = 10; x < 30; ++x) mask[y * 40 + x] = 255;
		P::DistanceField(mask, 40, 40, 8, field);
		auto at = [&](int x, int y) { return int(field[(y * 40 + x) * 4]); };
		assert(at(20, 20) == 255 && at(0, 20) == 0 && std::abs(at(10, 20) - 128) < 20 && std::abs(at(9, 20) - 128) < 20);
		assert(at(6, 20) < at(8, 20) && at(8, 20) < at(9, 20) && at(12, 20) > at(10, 20));
	}
	// Gradient stops: parsed from text, and a red-green-blue ramp across a box puts green in the middle.
	{
		std::vector<std::pair<float, uint32_t>> stops;
		assert(P::ParseStops("0.5 #00ff00, 0.75 #ffffff80", stops) && stops.size() == 2 && stops[0].second == 0x00ff00ffu && stops[1].second == 0xffffff80u);
		assert(!P::ParseStops("0.5 red", stops) && !P::ParseStops("2 #00ff00", stops) && P::ParseStops("", stops) && stops.empty());
		P::Style ramp{ .Fill = 0xff0000ff, .FillEnd = 0x0000ffff };
		P::ParseStops("0.5 #00ff00", ramp.Stops);
		assert(P::Parse("M0 0H100V10H0Z", o));
		P::Rasterize(o, ramp, 1, 1, 0, 0, 100, 10, px);
		const uint8_t* mid = px.data() + (5 * 100 + 50) * 4, *left = px.data() + (5 * 100 + 1) * 4, *right = px.data() + (5 * 100 + 98) * 4;
		assert(mid[1] > 240 && mid[0] < 15 && left[0] > 240 && right[2] > 240);
	}
	// An inner shadow lies inside the shape on the side the light comes from and stays out of the rest.
	{
		std::vector<uint8_t> cover(60 * 60, 0), shade;
		for (int y = 10; y < 50; ++y) for (int x = 10; x < 50; ++x) cover[y * 60 + x] = 255;
		P::InnerShadow(cover, 60, 60, 4, 4, 2, shade);
		auto at = [&](int x, int y) { return int(shade[(y * 60 + x) * 4 + 3]); };
		assert(at(11, 30) > 150 && at(30, 11) > 150 && at(48, 30) < 20 && at(30, 30) < 10 && at(5, 30) == 0);
		// A box that fills its image casts it along every edge.
		cover.assign(60 * 60, 255);
		P::InnerShadow(cover, 60, 60, 0, 0, 9, shade);
		assert(at(0, 30) > 90 && at(59, 30) > 90 && at(30, 0) > 90 && at(30, 59) > 90 && at(30, 30) < 5);
	}
	// Large shapes rasterize in bands on several threads and match a single pass.
	{
		assert(P::Parse("M10 10 C 900 0 1000 900 20 1000 Z", o));
		P::Style big{ .Fill = 0x336699ff, .Stroke = 0xffffffff, .StrokeWidth = 6 };
		P::Rasterize(o, big, 1, 1, 0, 0, 1024, 1024, px);
		std::vector<uint8_t> small;
		P::Rasterize(o, big, .25f, .25f, 0, 0, 256, 256, small);
		assert(px[(512 * 1024 + 300) * 4 + 3] == 255 && small[(128 * 256 + 75) * 4 + 3] == 255);
		int differences = 0;
		std::vector<uint8_t> again;
		P::Rasterize(o, big, 1, 1, 0, 0, 1024, 1024, again);
		for (size_t i = 0; i < px.size(); ++i) differences += px[i] != again[i];
		assert(differences == 0);
	}
	// Blurred alpha spreads past the edge and keeps the middle solid.
	assert(P::Parse("M0 0H40V40H0Z", o));
	P::Rasterize(o, fill, 1, 1, 10, 10, 60, 60, px);
	P::BlurAlpha(px, 60, 60, 6);
	assert(AlphaAt(px, 60, 30, 30) > 250 && AlphaAt(px, 60, 8, 30) > 0 && AlphaAt(px, 60, 8, 30) < 128 && px[0] == 255);
}

static void PathWidgetTests() {
	Document tree;
	WidgetTree ui;
	ui.Add({ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 300 });
	ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Path, .Width = -1, .Height = -1, .X = 10, .Y = 20, .Background = 0xff0000ff,
		.ShadowColor = 0x00000080, .ShadowBlur = 6, .ShadowY = 3 }, "M0 0H50V30H0Z");
	ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Path, .Width = 100, .Height = 100, .X = 200, .Gap = 4,
		.BorderWidth = 2, .BorderColor = 0x00ff00ff, .Fit = ImageFit::Contain }, "M0 0M24 24M4 12H20");
	ui.Add({ .Id = 4, .Parent = 1, .Type = Kind::Box, .Width = 120, .Height = 60, .Y = 200, .Background = 0xffffff33,
		.Radius = 20, .BackdropBlur = 12, .Refraction = 8 });
	ui.Add({ .Id = 5, .Parent = 1, .Type = Kind::Box, .Width = 60, .Height = 60, .X = 300, .Y = 200, .Background = 0xff0000ff,
		.BackgroundEnd = 0x0000ffff, .Style = RadialGradient });
	assert(ui.Submit(tree));
	tree.Layout(400, 300);
	Rect r;
	assert(tree.GetBounds(2, r) && r.Width == 50 && r.Height == 30);
	const Draw *shape = nullptr, *shadow = nullptr, *icon = nullptr, *glass = nullptr, *radial = nullptr;
	for (const auto& d : tree.Paint()) {
		assert(!(d.Text.starts_with("M") && !d.Path));
		if (d.Path && d.Blur > 0) shadow = &d;
		else if (d.Path && d.Color == 0xff0000ff) shape = &d;
		else if (d.Path) icon = &d;
		if (d.Backdrop > 0) glass = &d;
		if (d.Radial) radial = &d;
	}
	assert(shape && shadow && icon && glass && radial);
	// The area covers the shape plus a pixel of margin; View maps it back to path units one to one.
	assert(std::abs(shape->Bounds.X - 9) < .01f && std::abs(shape->Bounds.Width - 52) < .01f);
	assert(std::abs(shape->View.X + 1) < .01f && std::abs(shape->View.Width - 52) < .01f && shape->Text == "M0 0H50V30H0Z");
	assert(shadow->Bounds.Y == shape->Bounds.Y + 3 && shadow->Color == 0x00000080 && shadow->Stroke == 0 && shadow->Blur == 6);
	// Contain scales the 24-unit frame into 100 units; the stroke keeps its canvas width and dashes.
	assert(icon->Color == 0 && icon->Stroke == 0x00ff00ff && icon->StrokeWidth == 2 && icon->Dash == 4);
	const float s = icon->Bounds.Width / icon->View.Width;
	assert(std::abs(s - 100.f / 24) < .01f && std::abs(icon->Bounds.X - 200 + 2) < .01f);
	assert(glass->Backdrop == 12 && glass->Refraction == 8 && glass->Radius == 20 && glass->Color == 0xffffff33 && glass->Opacity == 1);
	assert(radial->ColorEnd == 0x0000ffff);
	// New path data re-measures the widget.
	assert(tree.SetText(2, "M0 0H80V10H0Z"));
	tree.Layout(400, 300);
	assert(tree.GetBounds(2, r) && r.Width == 80 && r.Height == 10);
	// Liquid controls: the knob is glass and the widget keeps its own track instead of a glass background.
	{
		Document liquid;
		Widget controls[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 200 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Toggle, .Width = 120, .Height = 40, .BackdropBlur = 6, .Refraction = 12 },
			{ .Id = 3, .Parent = 1, .Type = Kind::Slider, .Width = 300, .Height = 40, .Y = 100, .Value = .5f, .Refraction = 12 },
		};
		assert(liquid.Submit(controls));
		liquid.Layout(400, 200);
		// Toggle: track and knob (its fill is off). Slider: track, fill and knob. None melts into another.
		int toggleParts = 0, sliderParts = 0;
		float restWidth = 0;
		for (const auto& d : liquid.Paint()) {
			if (d.Refraction <= 0) continue;
			assert(!d.Merge && d.Opacity == 1 && (d.Color & 255) < 200);
			++(d.Bounds.Y > 90 ? sliderParts : toggleParts);
			const bool round = std::abs(d.Bounds.Width - d.Bounds.Height) < .5f && d.Bounds.Width > 20;
			if (d.Bounds.Y > 90 && round && d.Color >> 8 == 0xffffff) restWidth = d.Bounds.Width;
		}
		assert(toggleParts == 2 && sliderParts == 3 && restWidth > 0);
		// Held, the slider's knob stretches into a wider, clearer lens.
		Rect slider;
		assert(liquid.GetBounds(3, slider));
		liquid.Update({ .X = slider.X + slider.Width * .5f, .Y = slider.Y + 20, .Down = true, .Held = true }, .016f);
		for (int i = 0; i < 10; ++i) { liquid.Paint(); liquid.Update({ .X = slider.X + slider.Width * .5f, .Y = slider.Y + 20, .Held = true }, .05f); }
		bool stretched = false;
		for (const auto& d : liquid.Paint())
			if (d.Refraction > 0 && d.Bounds.Y > 80 && d.Color >> 8 == 0xffffff && d.Bounds.Width > restWidth * 1.5f && (d.Color & 255) < 60) stretched = true;
		assert(stretched);
	}
	// A liquid checkbox bends one lens and traces the check without changing the hit area.
	{
		Document tick;
		Widget w{ .Id = 1, .Type = Kind::Checkbox, .Width = 32, .Height = 32, .Refraction = 16 };
		assert(tick.Submit({ &w, 1 }));
		tick.Layout(80, 80);
		auto lens = [&] {
			Draw found{};
			for (const auto& d : tick.Paint()) if (d.Refraction > 0) {
				assert(!found.Refraction && !d.Merge);
				found = d;
			}
			assert(found.Refraction > 0);
			return found;
		};
		auto strokes = [&] {
			int count = 0;
			for (const auto& d : tick.Paint()) if (d.Rotation != 0 && (d.Color & 255)) ++count;
			return count;
		};
		auto step = [&](Input input, float dt) {
			tick.Update(input, dt);
			tick.Paint();
		};
		const Draw rest = lens();
		step({ .X = 10, .Y = 16 }, .01f);
		step({ .X = 10, .Y = 16 }, .15f);
		const Draw hover = lens();
		assert(hover.Bounds.Width > rest.Bounds.Width && hover.Refraction > rest.Refraction);
		step({ .X = 10, .Y = 16, .Down = true, .Held = true }, .01f);
		step({ .X = 10, .Y = 16, .Held = true }, .08f);
		const Draw press = lens();
		assert(press.Bounds.Width < hover.Bounds.Width && press.Refraction > hover.Refraction && strokes() == 0);
		step({ .X = 10, .Y = 16, .Up = true }, .001f);
		step({}, .07f);
		assert(strokes() == 1);
		step({}, .2f);
		assert(strokes() == 2 && lens().Color != rest.Color);
		Rect bounds;
		assert(tick.GetBounds(1, bounds) && bounds.Width == 32 && bounds.Height == 32);
		assert(tick.SetValue(1, 0));
		step({}, .17f);
		assert(strokes() == 1);
		step({}, .1f);
		assert(strokes() == 0);
		Theme still;
		still.Transition = 0;
		tick.SetTheme(still);
		assert(tick.SetValue(1, 1) && strokes() == 2);
		assert(tick.SetValue(1, 0) && strokes() == 0);
	}
	// A slider's fill is empty at its minimum, reaches the track's end at its maximum and always ends under the knob's center.
	{
		Document fills;
		Widget sl[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 300 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Slider, .Width = 300, .Height = 40, .Accent = 0x00ff00ff },
			{ .Id = 3, .Parent = 1, .Type = Kind::Slider, .Width = 300, .Height = 40, .Y = 100, .Value = 1, .Accent = 0x00ff00ff },
			{ .Id = 4, .Parent = 1, .Type = Kind::Slider, .Width = 300, .Height = 40, .Y = 200, .Value = .3f, .Accent = 0x00ff00ff },
		};
		assert(fills.Submit(sl));
		fills.Layout(400, 300);
		float trackEnd = 0, knobCenter = 0, fillEnd = -1;
		bool emptyAtMin = true, fullAtMax = false;
		for (const auto& d : fills.Paint()) {
			if (d.Bounds.Y < 40 && d.Color == 0x00ff00ff && d.Bounds.Width > 0) emptyAtMin = false;
			if (d.Bounds.Y > 100 && d.Bounds.Y < 140 && d.Color != 0x00ff00ff && d.Bounds.Width > 200) trackEnd = d.Bounds.X + d.Bounds.Width;
			if (d.Bounds.Y > 100 && d.Bounds.Y < 140 && d.Color == 0x00ff00ff) fullAtMax = std::abs(d.Bounds.X + d.Bounds.Width - trackEnd) < .01f;
			if (d.Bounds.Y > 200 && d.Color == 0x00ff00ff) fillEnd = d.Bounds.X + d.Bounds.Width;
			if (d.Bounds.Y >= 190 && d.Bounds.Width == d.Bounds.Height && d.Bounds.Width == 40) knobCenter = d.Bounds.X + 20;
		}
		assert(emptyAtMin && fullAtMax && std::abs(fillEnd - knobCenter) < .01f);
	}
	// A held liquid knob eases into its lens over a few frames instead of snapping.
	{
		Document ease;
		Widget sl[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 100 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Slider, .Width = 300, .Height = 40, .Value = .5f, .Refraction = 12 },
		};
		assert(ease.Submit(sl));
		ease.Layout(400, 100);
		auto knob = [&] {
			float widest = 0;
			for (const auto& d : ease.Paint()) if (d.Refraction > 0 && d.Color >> 8 == 0xffffff) widest = std::max(widest, d.Bounds.Width);
			return widest;
		};
		const float rest = knob();
		ease.Update({ .X = 150, .Y = 20, .Down = true, .Held = true }, .016f);
		ease.Paint();
		ease.Update({ .X = 150, .Y = 20, .Held = true }, .016f);
		const float early = knob();
		for (int i = 0; i < 20; ++i) { ease.Update({ .X = 150, .Y = 20, .Held = true }, .05f); ease.Paint(); }
		const float held = knob();
		assert(early > rest && early < rest + (held - rest) * .3f && held > rest * 1.5f);
	}
	// A headless slider draws nothing and ignores the pointer, but takes focus, arrow keys and screen reader steps.
	{
		Document hl;
		Widget sl[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 300, .Height = 300 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Slider, .Options = Headless, .Width = 200, .Height = 200, .Value = .5f, .Radius = 100 },
		};
		assert(hl.Submit(sl));
		hl.Layout(300, 300);
		assert(hl.Paint().empty());
		// A click on it neither focuses nor slides it.
		hl.Update({ .X = 180, .Y = 100, .Down = true, .Held = true }, .016f);
		hl.Update({ .X = 180, .Y = 100, .Up = true }, .016f);
		float before = 0;
		assert(hl.Focused() == 0 && hl.GetValue(2, before) && before == .5f);
		bool reported = false;
		for (const auto& node : hl.Semantics()) reported |= node.Id == 2 && node.Type == Role::Slider && node.Value == .5f;
		assert(reported);
		assert(hl.SetFocus(2));
		hl.Update({ .Right = true }, .016f);
		float v = 0;
		assert(hl.GetValue(2, v) && std::abs(v - .55f) < 1e-4f);
		assert(hl.Perform(2, Action::Decrement) && hl.GetValue(2, v) && v < .55f);
		// Its focus ring is its only drawing, rounded like the control it stands for.
		hl.Update({ .Next = true }, .016f);
		hl.Update({ .Previous = true }, .016f);
		const auto draws = hl.Paint();
		assert(hl.Focused() == 2 && draws.size() == 1 && draws[0].Ring == 2 && draws[0].Radius == 103);
	}
	// A toggle's knob drags sideways; the release settles on the nearer side and reports one change.
	{
		Document sw;
		Widget sws[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 300, .Height = 100 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Toggle, .Width = 100, .Height = 40 },
		};
		assert(sw.Submit(sws));
		sw.Layout(300, 100);
		sw.Paint();
		Rect b;
		assert(sw.GetBounds(2, b));
		// The switch is 56 x 32 at the right end; its knob travels 24 units.
		const float y = b.Y + b.Height / 2, off = b.X + b.Width - 44, on = b.X + b.Width - 12;
		Event events[16];
		auto drag = [&](float from, float to) {
			sw.Update({ .X = from, .Y = y, .Down = true, .Held = true }, .016f);
			for (int k = 1; k <= 4; ++k) sw.Update({ .X = from + (to - from) * k / 4, .Y = y, .Held = true }, .016f);
			sw.Update({ .X = to, .Y = y, .Up = true }, .016f);
			for (int k = 0; k < 20; ++k) sw.Update({ .X = to, .Y = y }, .05f);
			int changes = 0;
			for (size_t k = 0, n = sw.Poll(events); k < n; ++k) changes += events[k].Type == EventType::Change;
			return changes;
		};
		float v = -1;
		assert(drag(off, on) == 1 && sw.GetValue(2, v) && v == 1);
		// Less than halfway back: it springs back on and reports nothing.
		assert(drag(on, on - 8) == 0 && sw.GetValue(2, v) && v == 1);
		assert(drag(on, off) == 1 && sw.GetValue(2, v) && v == 0);
		// A press without moving is still a tap that flips it.
		assert(drag(off, off) == 1 && sw.GetValue(2, v) && v == 1);
		// Fingers drag it too.
		assert(sw.Touch(7, Contact::Begin, on, y) && sw.Touch(7, Contact::Move, on - 12, y) && sw.Touch(7, Contact::Move, off, y) && sw.Touch(7, Contact::End, off, y));
		assert(sw.GetValue(2, v) && v == 0);
	}
	// Blend modes, inner shadows, gradient stops and glass paths reach the draws.
	{
		Document fx;
		WidgetTree w;
		w.Add({ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 300 });
		w.Add({ .Id = 2, .Parent = 1, .Type = Kind::Box, .Width = 100, .Height = 100, .Background = 0xff0000ff, .Style = BlendMultiply });
		w.Add({ .Id = 3, .Parent = 1, .Type = Kind::Box, .Width = 100, .Height = 100, .X = 120, .Background = 0x202020ff, .Radius = 16,
			.ShadowColor = 0x000000aa, .ShadowBlur = 8, .ShadowX = 3, .ShadowY = 4, .Style = InnerShadow });
		w.Add({ .Id = 4, .Parent = 1, .Type = Kind::Box, .Width = 100, .Height = 100, .X = 240, .Background = 0xff0000ff,
			.BackgroundEnd = 0x0000ffff }, "", "", "0.5 #00ff00");
		w.Add({ .Id = 5, .Parent = 1, .Type = Kind::Path, .Width = -1, .Height = -1, .Y = 150, .Background = 0xffffff20,
			.BackdropBlur = 6, .Refraction = 12 }, "M0 0H80V80H0Z");
		w.Add({ .Id = 6, .Parent = 1, .Type = Kind::Text, .Width = 300, .Height = 100, .X = 100, .Y = 150, .Overflow = TextOverflow::Wrap,
			.Refraction = 10 }, "liquid text that wraps onto more lines");
		assert(w.Submit(fx));
		fx.Layout(400, 300);
		bool multiply = false, inset = false, stops = false, glassPath = false, shadowBehind = false;
		int glassLines = 0;
		for (const auto& d : fx.Paint()) {
			multiply |= d.Color == 0xff0000ff && d.Blend == 2;
			if (d.Inset) inset = d.Color == 0x000000aa && d.InsetX == 3 && d.InsetY == 4 && d.Blur == 8 && d.Radius == 16;
			if (d.Blur > 0 && !d.Inset) shadowBehind = true;
			stops |= d.Stops == "0.5 #00ff00" && d.ColorEnd == 0x0000ffff;
			glassPath |= d.Path && d.Refraction == 12 && d.Merge;
			glassLines += !d.Text.empty() && !d.Path && d.Refraction == 10;
		}
		assert(multiply && inset && !shadowBehind && stops && glassPath && glassLines >= 2);
	}
	// Corners of their own, filters after the subtree, shaped clips, gradient outlines and text, dashed borders.
	{
		Document vx;
		WidgetTree w;
		w.Add({ .Id = 1, .Type = Kind::Stack, .Width = 600, .Height = 400 });
		w.Add({ .Id = 2, .Parent = 1, .Type = Kind::Box, .Width = 100, .Height = 100, .Background = 0x336699ff, .Radius = 10,
			.BorderWidth = 3, .BorderColor = 0xff0000ff, .RadiusTopLeft = 30, .RadiusBottomRight = -1, .BorderColorEnd = 0x0000ffff, .BorderDash = 6 });
		w.Add({ .Id = 3, .Parent = 1, .Type = Kind::Column, .Width = 120, .Height = 120, .X = 150, .Background = 0x202020ff, .FilterBlur = 4, .Grayscale = 1 });
		w.Add({ .Id = 4, .Parent = 3, .Type = Kind::Box, .Width = 50, .Height = 50, .Background = 0xff0000ff });
		w.Add({ .Id = 5, .Parent = 1, .Type = Kind::Path, .Options = ClipChildren, .Width = 100, .Height = 100, .X = 300, .Background = 0xffffffff }, "M50 0L100 100H0Z");
		w.Add({ .Id = 6, .Parent = 5, .Type = Kind::Box, .Background = 0x00ff00ff });
		w.Add({ .Id = 7, .Parent = 1, .Type = Kind::Text, .Width = 200, .Height = 40, .Y = 200, .Foreground = 0xff0000ff, .Style = BlendLighten,
			.ForegroundEnd = 0x0000ffff }, "gradient");
		assert(w.Submit(vx));
		vx.Layout(600, 400);
		bool corners = false, dashedGradient = false, filterAfterChild = false, clipped = false, gradientText = false;
		int childIndex = -1, index = 0;
		for (const auto& d : vx.Paint()) {
			if (d.Owner == 2 && d.Cornered && d.Ring == 0) corners = d.Corners[0] == 30 && d.Corners[1] == 10 && d.Corners[2] == 0 && d.Corners[3] == 10;
			if (d.Owner == 2 && d.Ring == 3) dashedGradient = d.StrokeEnd == 0x0000ffff && d.Dash == 6 && d.Cornered;
			if (d.Owner == 4) childIndex = index;
			if (d.Filter) filterAfterChild = childIndex >= 0 && index > childIndex && d.FilterBlur == 4 && std::abs(d.ColorMatrix[0] - .2126f) < .001f
				&& std::abs(d.ColorMatrix[1] - .7152f) < .001f;
			if (d.Owner == 6) clipped = d.MaskPath == "M50 0L100 100H0Z" && d.MaskView.Width > 0;
			if (d.Owner == 7 && !d.Text.empty()) gradientText = d.ColorEnd == 0x0000ffff && d.Blend == 5;
			++index;
		}
		assert(corners && dashedGradient && filterAfterChild && clipped && gradientText);
	}
	// Outlined letters: the stroke fades with the text, and the clip leaves room for it past the box.
	{
		Document doc;
		auto build = [&](uint32_t ink) {
			WidgetTree w;
			w.Add({ .Id = 1, .Type = Kind::Stack, .Width = 600, .Height = 400 });
			w.Add({ .Id = 2, .Parent = 1, .Type = Kind::Text, .Options = Disabled, .Width = 200, .Height = 40, .X = 50, .Y = 100, .Foreground = 0xffffffff,
				.TextOutline = 3, .TextOutlineColor = ink }, "edge");
			assert(w.Submit(doc));
			doc.Layout(600, 400);
			for (const auto& d : doc.Paint()) if (!d.Text.empty()) return d;
			return Draw{};
		};
		const Draw d = build(0x102030ff);
		assert(d.StrokeWidth == 3 && d.Stroke == 0x1020307f && (d.Color & 255) == 127);
		assert(d.Clip.X == 46 && d.Clip.Y == 96 && d.Clip.Width == 208 && d.Clip.Height == 48 && d.Bounds.Width <= 200);
		assert(build(0xff0000ff).Stroke == 0xff00007f);
	}
	// Children of a box with corners of its own all clip to one corner path, which stays where their draws point.
	{
		Document cornered;
		std::vector<Widget> cw{ { .Id = 1, .Type = Kind::Column, .Options = ClipChildren, .Width = 200, .Height = 300, .Radius = 20 } };
		cw[0].RadiusTopLeft = -1;
		for (Key k = 2; k < 40; ++k) cw.push_back({ .Id = k, .Parent = 1, .Type = Kind::Box, .Height = 6, .Background = 0x336699ff });
		assert(cornered.Submit(cw));
		cornered.Layout(300, 400);
		const char* shared = nullptr;
		int masked = 0;
		for (const auto& d : cornered.Paint()) {
			if (d.MaskPath.empty()) continue;
			if (!shared) shared = d.MaskPath.data();
			assert(d.MaskPath.data() == shared);
			++masked;
		}
		assert(masked == 38);
	}
	// A turned path turns once: its draw carries the widget's rotation, not twice that.
	{
		Document turned;
		Widget tw[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 100, .Height = 100 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Path, .Width = 20, .Height = 20, .TextLength = 15, .BorderWidth = 2 },
		};
		assert(turned.Submit(tw, "M2 2L10 10L2 18"));
		turned.Layout(100, 100);
		Animation turn{};
		turn.To.Rotation = 90;
		turn.Duration = 0;
		turn.Channels = ChannelRotation;
		assert(turned.Animate(2, turn));
		turned.Update({}, .016f);
		bool once = false;
		for (const auto& d : turned.Paint()) if (d.Path) once = std::abs(d.Rotation - 90) < .01f;
		assert(once);
	}
	// A pointer surface (a container with PointerEvents) keeps its colour under hover and press; a button reacts.
	{
		Document surface;
		Widget sw[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 200 },
			// A canvas that also takes drops (a node graph) still keeps its look under the pointer.
			{ .Id = 2, .Parent = 1, .Type = Kind::Stack, .Options = PointerEvents | DropTarget, .Width = 200, .Height = 200, .Background = 0x203040ff },
			{ .Id = 3, .Parent = 1, .Type = Kind::Button, .Width = 100, .Height = 50, .X = 250, .Background = 0x203040ff },
		};
		assert(surface.Submit(sw));
		surface.Layout(400, 200);
		auto colorOf = [&](Rect area) {
			for (const auto& d : surface.Paint())
				if (d.Text.empty() && d.Bounds.X == area.X && d.Bounds.Width == area.Width && d.Bounds.Height == area.Height) return d.Color;
			return 0u;
		};
		surface.Update({ .X = 100, .Y = 100 }, .5f);
		assert(colorOf({ 0, 0, 200, 200 }) == 0x203040ff);
		surface.Update({ .X = 100, .Y = 100, .Down = true, .Held = true }, .5f);
		assert(colorOf({ 0, 0, 200, 200 }) == 0x203040ff);
		surface.Update({ .X = 100, .Y = 100, .Up = true }, .5f);
		surface.Update({ .X = 300, .Y = 25 }, .5f);
		surface.Update({ .X = 300, .Y = 25, .Down = true, .Held = true }, .5f);
		assert(colorOf({ 250, 0, 100, 50 }) != 0x203040ff);
	}
	// A ReadOnly split keeps its shares: a drag on its divider changes nothing.
	{
		Document frozen;
		Widget fw[] = {
			{ .Id = 1, .Type = Kind::Split, .Options = Horizontal | ReadOnly, .Width = 406, .Height = 200, .Gap = 6 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Box },
			{ .Id = 3, .Parent = 1, .Type = Kind::Box },
		};
		assert(frozen.Submit(fw));
		frozen.Layout(406, 200);
		Rect left;
		assert(frozen.GetBounds(2, left) && left.Width == 200);
		frozen.Update({ .X = 203, .Y = 100 }, 0);
		frozen.Update({ .X = 203, .Y = 100, .Down = true, .Held = true }, 0);
		frozen.Update({ .X = 300, .Y = 100, .Held = true }, 0);
		frozen.Update({ .X = 300, .Y = 100, .Up = true }, 0);
		assert(frozen.GetBounds(2, left) && left.Width == 200);
	}
	// Fill children keep their min and max sizes, and what a capped one leaves goes to the other fills.
	{
		Document fill;
		Widget fw[] = {
			{ .Id = 1, .Type = Kind::Column, .Width = 100, .Height = 1000 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Stack, .MaxHeight = 300 },
			{ .Id = 3, .Parent = 1, .Type = Kind::Stack, .MinHeight = 200 },
		};
		assert(fill.Submit(fw));
		fill.Layout(100, 1000);
		auto height = [&](Key id) { Rect r{}; assert(fill.GetBounds(id, r)); return r.Height; };
		assert(std::abs(height(2) - 300) < .5f && std::abs(height(3) - 700) < .5f);
		Widget small[] = { fw[0], fw[1], fw[2] };
		small[0].Height = 350;
		assert(fill.Submit(small));
		fill.Layout(100, 350);
		assert(std::abs(height(3) - 200) < .5f && std::abs(height(2) - 150) < .5f);
	}
	// A border sweep: a light running around the border every frame, its phase moving with time.
	{
		Document sweep;
		Widget sw[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 400, .Height = 200 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Column, .Width = 300, .Height = 80, .Background = 0x202020ff, .Radius = 12,
				.BorderWidth = 2, .BorderColor = 0x444444ff, .BorderColorEnd = 0xffcc33ff, .BorderSweep = .5f },
		};
		assert(sweep.Submit(sw));
		sweep.Layout(400, 200);
		auto phase = [&] {
			for (const auto& d : sweep.Paint()) if (d.Sweep) { assert(d.Color == 0xffcc33ff && d.StrokeEnd == 0x444444ff && d.Ring == 2 && d.Radius == 12); return d.SweepPhase; }
			return -1.f;
		};
		const float first = phase();
		sweep.Update({}, .5f);
		const float later = phase();
		assert(first >= 0 && std::abs(later - first - .25f) < .01f);
	}
	// A scaled pose scales the corners too, so a grown round knob stays round.
	{
		Document grown;
		Widget box[] = {
			{ .Id = 1, .Type = Kind::Stack, .Width = 200, .Height = 200 },
			{ .Id = 2, .Parent = 1, .Type = Kind::Box, .Width = 40, .Height = 40, .Background = 0xffffffff, .Radius = 20 },
		};
		assert(grown.Submit(box));
		assert(grown.Animate(2, { .To = { .Scale = 1.5f }, .Duration = 0 }));
		grown.Layout(200, 200);
		const auto draws = grown.Paint();
		assert(draws.size() == 1 && draws[0].Bounds.Width == 60 && draws[0].Radius == 30);
	}
	// A wrapped label breaks new text into new lines.
	{
		Document labels;
		WidgetTree w;
		w.Add({ .Id = 1, .Type = Kind::Stack, .Width = 200, .Height = 200 });
		w.Add({ .Id = 2, .Parent = 1, .Type = Kind::Text, .Width = 100, .Height = 100, .Overflow = TextOverflow::Wrap }, "short");
		assert(w.Submit(labels));
		labels.Layout(200, 200);
		labels.Paint();
		assert(labels.SetText(2, "a much longer label that has to wrap onto several lines"));
		labels.Layout(200, 200);
		int lines = 0;
		for (const auto& d : labels.Paint()) lines += !d.Text.empty();
		assert(lines >= 3);
	}
	// Invalid style bits and negative glass are refused.
	Widget bad{ .Id = 9, .Type = Kind::Box, .Style = PixelSnapImage };
	assert(!tree.Submit({ &bad, 1 }));
	bad.Style = 16384;
	assert(!tree.Submit({ &bad, 1 }));
	bad.Style = 0;
	bad.BackdropBlur = -1;
	assert(!tree.Submit({ &bad, 1 }));
}

static void Benchmark() {
	Document tree;
	std::vector<Widget> bars(1000);
	for (uint32_t i = 0; i < bars.size(); ++i)
		bars[i] = { .Id = i + 1, .Type = Kind::Progress, .Width = 80, .Height = 8,
			.X = float(i % 20 * 90), .Y = float(i / 20 * 10) };
	assert(tree.Submit(bars));
	tree.Layout(1920, 1080);
	tree.Update({}, 0);
	assert(tree.Paint().size() == 2000);
	const auto before = s_Allocations;
	for (int mode = 0; mode < 2; ++mode) {
		constexpr int frames = 100000;
		auto start = std::chrono::steady_clock::now();
		for (int i = 0; i < frames; ++i) {
			if (mode) tree.SetValue(501, (i & 1) ? 1.f : .5f);
			tree.Layout(1920, 1080);
			tree.Update({}, .016f);
			auto commands = tree.Paint();
			assert(commands.size() == 2000);
			if (mode) assert(commands[1001].Bounds.Width == ((i & 1) ? 80 : 40));
		}
		const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start);
		std::printf("%s: %.1f ns/frame, %zu allocations\n", mode ? "one patch" : "idle", double(ns.count()) / frames, s_Allocations - before);
	}
	const auto stats = tree.GetStats();
	assert(s_Allocations == before && stats.Patches == 100000 && stats.Layouts == 1 && stats.Paints == 1);
}

static void FileDropTests() {
	Document tree;
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::Row });
	builder.Add({ .Id = 2, .Parent = 1, .Type = Kind::Box, .Options = AcceptFiles, .Width = 100 });
	builder.Add({ .Id = 3, .Parent = 2, .Type = Kind::Text, .Height = 20 }, "Drop");
	builder.Add({ .Id = 7, .Parent = 2, .Type = Kind::Box, .Options = AcceptFiles, .Width = 30, .Height = 30, .AlignY = 1 });
	builder.Add({ .Id = 4, .Parent = 1, .Type = Kind::Box, .Width = 100 });
	builder.Add({ .Id = 5, .Parent = 1, .Type = Kind::Box, .Options = AcceptFiles | Disabled, .Width = 50 });
	builder.Add({ .Id = 6, .Parent = 1, .Type = Kind::Box, .Options = AcceptFiles | ReadOnly, .Width = 50 });
	assert(builder.Submit(tree));
	tree.Layout(300, 100);
	Event events[8];
	// Hovering over the zone's text still targets the zone.
	assert(tree.DragFiles(Contact::Begin, 50, 10) && tree.FileDragTarget() == 2);
	assert(tree.Poll(events) == 1 && events[0].Type == EventType::FileDragEnter && events[0].Id == 2 && events[0].X == 50);
	assert(tree.DragFiles(Contact::Move, 60, 40) && tree.Poll(events) == 0);
	// The innermost AcceptFiles widget wins.
	assert(tree.DragFiles(Contact::Move, 10, 90) && tree.FileDragTarget() == 7);
	assert(tree.Poll(events) == 2 && events[0].Type == EventType::FileDragLeave && events[0].Id == 2
		&& events[1].Type == EventType::FileDragEnter && events[1].Id == 7);
	// Plain, disabled and read-only widgets turn files away.
	for (float x : { 150.f, 225.f, 275.f }) {
		assert(!tree.DragFiles(Contact::Move, x, 50) && !tree.FileDragTarget());
		tree.Poll(events);
	}
	assert(tree.DragFiles(Contact::Move, 50, 50) && tree.Poll(events) == 1 && events[0].Type == EventType::FileDragEnter);
	assert(tree.DragFiles(Contact::End, 50, 50, "C:/a.png\nC:/b c.txt"));
	assert(tree.Poll(events) == 1 && events[0].Type == EventType::FilesDropped && events[0].Id == 2 && events[0].Value == 2);
	assert(tree.DroppedFiles() == "C:/a.png\nC:/b c.txt" && !tree.FileDragTarget());
	// A drop outside every zone, and a cancel, change nothing but the hover.
	assert(!tree.DragFiles(Contact::End, 150, 50, "C:/x.png") && tree.Poll(events) == 0 && tree.DroppedFiles() == "C:/a.png\nC:/b c.txt");
	assert(tree.DragFiles(Contact::Begin, 50, 50) && tree.Poll(events) == 1);
	assert(!tree.DragFiles(Contact::Cancel, 50, 50) && tree.Poll(events) == 1 && events[0].Type == EventType::FileDragLeave);
	// A headless overlay lets drops reach the panel, but its visible popup still blocks them.
	builder.Add({ .Id = 8, .Type = Kind::Stack, .Options = Headless });
	builder.Add({ .Id = 9, .Parent = 8, .Type = Kind::Box, .Width = 20, .Height = 20 });
	assert(builder.Submit(tree));
	tree.Layout(300, 100);
	assert(!tree.DragFiles(Contact::End, 10, 10, "blocked", 10));
	assert(tree.DragFiles(Contact::End, 50, 50, "a", 11));
	assert(tree.DragFiles(Contact::End, 60, 50, "b", 12));
	assert(tree.Poll(events) == 2 && events[0].Related == 11 && events[1].Related == 12);
	// A modal keeps files inside it.
	builder.Clear();
	builder.Add({ .Id = 1, .Type = Kind::Stack });
	builder.Add({ .Id = 2, .Parent = 1, .Type = Kind::Box, .Options = AcceptFiles });
	builder.Add({ .Id = 8, .Parent = 1, .Type = Kind::Box, .Options = Modal, .Width = 50, .Height = 50 });
	assert(builder.Submit(tree));
	tree.Layout(300, 100);
	tree.Poll(events);
	assert(!tree.DragFiles(Contact::Move, 200, 80) && !tree.DragFiles(Contact::Move, 10, 10));
	// A removed target leaves quietly.
	builder.Clear();
	builder.Add({ .Id = 1, .Type = Kind::Box, .Options = AcceptFiles });
	assert(builder.Submit(tree));
	tree.Layout(300, 100);
	assert(tree.DragFiles(Contact::Move, 10, 10) && tree.FileDragTarget() == 1);
	builder.Clear();
	builder.Add({ .Id = 9, .Type = Kind::Box });
	assert(builder.Submit(tree));
	tree.Layout(300, 100);
	tree.Poll(events);
	assert(!tree.DragFiles(Contact::Move, 10, 10) && tree.Poll(events) == 0);
}

// A dashed outline long enough that float steps stall at a dash boundary (a FileDropZone's border at 2560 px) still
// goes all the way around, at once.
static void LongDashTests() {
	PathShape::Outline outline;
	PathShape::Parse("M18 0H2138A18 18 0 0 1 2156 18V299A18 18 0 0 1 2138 317H18A18 18 0 0 1 0 299V18A18 18 0 0 1 18 0Z", outline, .2f);
	PathShape::Style style{};
	style.Stroke = 0xffffffff;
	style.StrokeWidth = 2.67f;
	style.Dash = 10.67f;
	std::vector<uint8_t> rgba;
	const auto start = std::chrono::steady_clock::now();
	PathShape::Rasterize(outline, style, 1, 1, 1.3f, 1.3f, 2160, 320, rgba);
	assert(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
	int left = 0;
	for (int y = 0; y < 320; ++y) for (int x = 0; x < 4; ++x) left += rgba[(size_t(y) * 2160 + x) * 4 + 3] > 0;
	assert(left > 300);
}

// Links inside rich text take keyboard focus one by one and are screen-reader nodes; images read their alt text;
// right-to-left lines that mix sizes and styles are ordered as a whole.
static void RichAccessibilityTests() {
	auto plainWidth = [](std::string_view text, float size) { return text.size() * size * .5f; };
	auto richWidth = [](std::string_view text, float size) {
		float width = 0;
		for (size_t i = 0; i < text.size(); ++i)
			if (text[i] == '<') i = text.find('>', i);
			else width += size * .5f;
		return width;
	};
	const Theme theme;
	Event events[32];
	auto linkEvent = [&](Document& tree, float& value) {
		bool found = false;
		for (size_t i = 0, count = tree.Poll(events); i < count; ++i)
			if (events[i].Type == EventType::Link) { found = true; value = events[i].Value; }
		return found;
	};
	auto rings = [&](Document& tree) {
		std::vector<Rect> out;
		for (const auto& d : tree.Paint()) if (d.Ring == 2 && d.Color == theme.Focus) out.push_back(d.Bounds);
		return out;
	};
	std::string_view text;
	{
		// Tab walks a label's links, then leaves it; Shift+Tab comes back to its last link.
		Document tree;
		tree.SetMeasure(plainWidth, 1, richWidth);
		WidgetTree builder;
		builder.Add({ .Id = 1, .Type = Kind::Button, .Width = 60, .Height = 30 }, "A");
		builder.Add({ .Id = 2, .Type = Kind::RichText, .Width = 300, .Height = 60, .Y = 40, .FontSize = 10, .Align = TextAlign::Left,
			.Overflow = TextOverflow::Wrap }, "see <link=u1>one</link> and <link=u2>two words here</link> <img=7 w=10 h=10 alt=\"Map &quot;A&quot;\">");
		builder.Add({ .Id = 3, .Type = Kind::Button, .Width = 60, .Height = 30, .Y = 120 }, "B");
		assert(builder.Submit(tree));
		tree.Layout(400, 200);
		tree.Poll(events);
		assert(tree.SetFocus(1));
		tree.Update({ .Next = true }, 0);
		assert(tree.Focused() == 2);
		// The ring sits around "one": bytes 4..7 at 5 units per byte, from the label's 0 inset.
		auto r = rings(tree);
		assert(r.size() == 1 && std::abs(r[0].X - (20 - 3)) < .01f && std::abs(r[0].Width - (15 + 6)) < .01f);
		// A label has no caret.
		for (const auto& d : tree.Paint()) assert(!(d.Owner == 2 && d.Text.empty() && d.Bounds.Width == 1.5f));
		float value = -1;
		tree.Update({ .Activate = true }, 0);
		assert(linkEvent(tree, value) && value == 0);
		tree.Update({ .Next = true }, 0);
		assert(tree.Focused() == 2);
		tree.Update({ .Activate = true }, 0);
		assert(linkEvent(tree, value) && value == 1);
		tree.Update({ .Next = true }, 0);
		assert(tree.Focused() == 3 && rings(tree).size() == 1);
		tree.Update({ .Previous = true }, 0);
		tree.Update({ .Activate = true }, 0);
		assert(tree.Focused() == 2 && linkEvent(tree, value) && value == 1);
		// Screen readers: the label reads the alt text; each link is a child node that focuses and activates.
		Key second = 0;
		bool label = false;
		int links = 0;
		for (const auto& n : tree.Semantics()) {
			if (n.Id == 2) label = n.Name == "see one and two words here Map \"A\"" && !(n.State & IsFocused) && (n.Actions & uint32_t(Action::Focus));
			if (n.Type != Role::Link) continue;
			assert(n.Parent == 2 && (n.Actions & uint32_t(Action::Activate)) && n.Bounds.Width > 0);
			++links;
			if (n.Name == "two words here") { second = n.Id; assert(n.State & IsFocused); }
			else assert(n.Name == "one" && !(n.State & IsFocused));
		}
		assert(label && links == 2 && second);
		assert(tree.SetFocus(1));
		assert(tree.Perform(second, Action::Activate) && tree.Focused() == 2 && linkEvent(tree, value) && value == 1);
		// Alt text reads back in the markup with its quotes escaped.
		assert(tree.GetText(2, text) && text.ends_with("<img=7 w=10 h=10 alt=\"Map &quot;A&quot;\">"));
		// A link wrapped over two lines rings both pieces.
		WidgetTree narrow;
		narrow.Add({ .Id = 2, .Type = Kind::RichText, .Width = 100, .Height = 60, .FontSize = 10, .Align = TextAlign::Left,
			.Overflow = TextOverflow::Wrap }, "go <link=x>alpha beta gamma delta</link>");
		assert(narrow.Submit(tree));
		tree.Layout(400, 200);
		assert(tree.SetFocus(0) && tree.SetFocus(2) && rings(tree).size() == 2);
	}
	{
		// A rich field: the field first, then its link; Enter on the link opens it instead of a line break.
		Document tree;
		tree.SetMeasure(plainWidth, 1, richWidth);
		Widget field{ .Id = 1, .Type = Kind::TextField, .Options = Multiline | RichEditing, .Width = 300, .Height = 100, .FontSize = 10 };
		assert(tree.Submit({ &field, 1 }) && tree.SetText(1, "a <link=go>b</link> c"));
		tree.Layout(400, 200);
		tree.Poll(events);
		tree.Update({ .Next = true }, 0);
		assert(tree.Focused() == 1);
		tree.Update({ .Next = true }, 0);
		assert(tree.Focused() == 1);
		float value = -1;
		assert(tree.Edit(EditAction::NewLine) && linkEvent(tree, value) && value == 0);
		assert(tree.GetText(1, text) && text == "a <link=go>b</link> c");
		// Typing returns to the caret and the link loses focus.
		assert(tree.Edit(EditAction::DocumentEnd) && tree.Edit(EditAction::NewLine) && tree.GetText(1, text) && text == "a <link=go>b</link> c\n");
		// Images inserted with alt text keep it.
		assert(tree.InsertImage(1, 9, 8, 8, "Pin & <x>") && tree.GetText(1, text) && text.ends_with("<img=9 w=8 h=8 alt=\"Pin &amp; &lt;x&gt;\">"));
		bool spoken = false;
		for (const auto& n : tree.Semantics()) spoken |= n.Id == 1 && n.Text == "a b c\nPin & <x>";
		assert(spoken);
	}
	{
		// Right to left: Hebrew, a bold Latin word and Hebrew. The first word is at the right, the Latin word
		// in the middle runs left to right, the last word at the left.
		Document tree;
		tree.SetMeasure(plainWidth, 1, richWidth);
		WidgetTree builder;
		const std::string_view hebrew1 = "\xd7\xa9\xd7\x9c\xd7\x95\xd7\x9d", hebrew2 = "\xd7\xa2\xd7\x95\xd7\x9c\xd7\x9d";
		builder.Add({ .Id = 1, .Type = Kind::RichText, .Options = RightToLeft, .Width = 300, .Height = 40, .FontSize = 10,
			.Overflow = TextOverflow::Wrap }, std::string(hebrew1) + " <b>world</b> <size=20>" + std::string(hebrew2) + "</size>");
		assert(builder.Submit(tree));
		tree.Layout(400, 200);
		const Draw* first = nullptr;
		const Draw* latin = nullptr;
		const Draw* last = nullptr;
		for (const auto& d : tree.Paint()) {
			if (!d.Rich) continue;
			if (d.Text.find(hebrew1) != std::string_view::npos) first = &d;
			if (d.Text.find("world") != std::string_view::npos) latin = &d;
			if (d.Text.find(hebrew2) != std::string_view::npos) last = &d;
		}
		assert(first && latin && last && first->Rtl && !latin->Rtl && last->Rtl && last->FontSize == 20);
		assert(last->Bounds.X < latin->Bounds.X && latin->Bounds.X < first->Bounds.X);
		// The line ends at the right edge (the label itself sits at the right, 100 in): the first word is 9 bytes, " " 1
		// byte, "world" 5, all at 5 units; the last word 8 bytes at 10.
		Rect box;
		assert(tree.GetBounds(1, box) && box.X == 100);
		assert(std::abs(first->Bounds.X + first->Bounds.Width - 400) < .01f && std::abs(last->Bounds.X - (400 - 45 - 25 - 5 - 80)) < .01f);
		// Mixed sizes inside a left-to-right line: the two Hebrew pieces swap places.
		WidgetTree ltr;
		ltr.Add({ .Id = 1, .Type = Kind::RichText, .Width = 300, .Height = 40, .FontSize = 10, .Align = TextAlign::Left,
			.Overflow = TextOverflow::Wrap }, std::string("a <size=20>") + std::string(hebrew1) + "</size>" + std::string(hebrew2) + " d");
		assert(ltr.Submit(tree));
		tree.Layout(400, 200);
		first = last = nullptr;
		for (const auto& d : tree.Paint()) {
			if (!d.Rich) continue;
			if (d.Text.find(hebrew1) != std::string_view::npos) first = &d;
			if (d.Text.find(hebrew2) != std::string_view::npos) last = &d;
		}
		assert(first && last && first->Rtl && last->Rtl && last->Bounds.X < first->Bounds.X && std::abs(last->Bounds.X - 10) < .01f);
		// A right-to-left rich field: the caret at the start is at the right edge; a click at the left end is the end.
		Widget field{ .Id = 2, .Type = Kind::TextField, .Options = Multiline | RichEditing | RightToLeft, .Width = 300, .Height = 100,
			.Padding = 10, .FontSize = 10 };
		assert(tree.Submit({ &field, 1 }) && tree.SetText(2, std::string(hebrew1) + " <b>ab</b>"));
		tree.Layout(400, 200);
		assert(tree.SetFocus(2) && tree.SetSelection(0, 0));
		bool caretRight = false;
		for (const auto& d : tree.Paint()) caretRight |= d.Text.empty() && d.Bounds.Width == 1.5f && std::abs(d.Bounds.X - 390) < .01f;
		assert(caretRight);
		tree.Update({ .X = 250, .Y = 10, .Down = true }, 0);
		tree.Update({ .X = 250, .Y = 10, .Up = true }, 0);
		TextSelection range;
		// Its left end is before "ab", which reads left to right there.
		assert(tree.GetSelection(range) && range.Caret == int(hebrew1.size()) + 1);
		// "ab" sits at the line's left end in its own left-to-right order: its caret before "b" is 5 units in.
		assert(tree.SetSelection(int(hebrew1.size()) + 2, int(hebrew1.size()) + 2));
		const float left = 390 - (9 + 2) * 5.f;
		bool caretInLatin = false;
		for (const auto& d : tree.Paint()) caretInLatin |= d.Text.empty() && d.Bounds.Width == 1.5f && std::abs(d.Bounds.X - (left + 5)) < .01f;
		assert(caretInLatin);
	}
}

// A key submitted twice keeps the first widget, is reported once and leaves the rest of the screen working.
static void DuplicateKeyTests() {
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Column },
		{ .Id = 8, .Parent = 1, .Type = Kind::Text, .Height = 20 },
		{ .Id = 2, .Parent = 1, .Type = Kind::Row, .Height = 40 },
		{ .Id = 8, .Parent = 2, .Type = Kind::Button, .Width = 30 },
		{ .Id = 9, .Parent = 8, .Type = Kind::Box, .Width = 5 },
		{ .Id = 3, .Parent = 1, .Type = Kind::Button, .Height = 30 },
	};
	assert(tree.Submit(ui) && tree.Duplicates().size() == 1);
	const auto& dup = tree.Duplicates()[0];
	assert(dup.Id == 8 && dup.First == Kind::Text && dup.Second == Kind::Button);
	assert(dup.FirstParent == 1 && dup.SecondParent == 2 && dup.FirstIndex == 1 && dup.SecondIndex == 3);
	tree.Layout(200, 200);
	Widget spec;
	std::string_view label;
	assert(tree.GetWidget(8, spec, &label) && spec.Type == Kind::Text && spec.Parent == 1);
	Key keys[4];
	// The later widget's children join the first one.
	assert(tree.GetChildren(8, keys) == 1 && keys[0] == 9);
	Rect r;
	assert(tree.GetBounds(3, r) && r.Y == 60);
	// Resubmitting the same mistake, or a value change, reports nothing new.
	ui[5].Value = 1;
	assert(tree.Submit(ui) && tree.Submit(ui) && tree.Duplicates().size() == 1);
	// Inspection queries.
	assert(tree.GetChildren(0, keys) == 1 && keys[0] == 1);
	assert(tree.GetChildren(1, keys) == 3 && keys[0] == 8 && keys[1] == 2 && keys[2] == 3);
	assert(tree.GetChildren(1, { keys, 1 }) == 3 && tree.GetChildren(77, keys) == 0);
	tree.Layout(200, 200);
	assert(tree.HitTestAll(10, 65, keys) == 2 && keys[0] == 3 && keys[1] == 1 && tree.HitTest(10, 65) == 3);
	assert(tree.HitTestAll(-5, -5, keys) == 0);
	assert(tree.GetWidget(3, spec) && spec.Value == 1 && !tree.GetWidget(77, spec));
	ui[4].Id = 3;
	assert(tree.Submit(ui) && tree.Duplicates().size() == 2 && tree.Duplicates()[1].Id == 3);
	assert(tree.GetWidget(3, spec) && spec.Type == Kind::Box);
	// Saved canvases must not hold a duplicate: authoring validation reads Duplicates().
	Document check;
	assert(check.Submit(ui) && !check.Duplicates().empty());
}

// An Arabic word cut by a size or face change keeps its joined forms: each cut edge gets a ZWJ where the letters connect.
static void ArabicJoiningTests() {
	static std::vector<std::string> measured;
	auto width = [](std::string_view text, float size) {
		measured.emplace_back(text);
		size_t chars = 0;
		for (size_t i = 0; i < text.size(); ++i) chars += (text[i] & 0xc0) != 0x80 && text.substr(i, 3) != "\xE2\x80\x8D";
		return size * float(chars);
	};
	const std::string zwj = "\xE2\x80\x8D", kaf = "\xD9\x83", teh = "\xD8\xAA", beh = "\xD8\xA8", alef = "\xD8\xA7";
	Document tree;
	tree.SetMeasure(width, 1, width);
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::RichText, .Options = RightToLeft, .Width = 300, .Height = 40, .FontSize = 10 },
		kaf + "<size=20>" + teh + "</size>" + beh + " " + alef + "<size=20>" + beh + "</size>");
	assert(builder.Submit(tree));
	tree.Layout(400, 200);
	std::vector<std::string> pieces;
	for (const auto& d : tree.Paint()) if (d.Rich) pieces.emplace_back(d.Text);
	auto has = [&](const std::string& piece) { return std::find(pieces.begin(), pieces.end(), piece) != pieces.end(); };
	// kaf and teh and beh connect; alef never connects to the letter after it.
	assert(has(kaf + zwj) && has(zwj + teh + zwj) && has(zwj + beh + " " + alef) && has(beh));
	// A bold middle letter stays in one draw (the text renderer joins across tags); measuring its face adds the ZWJs.
	measured.clear();
	WidgetTree bold;
	bold.Add({ .Id = 1, .Type = Kind::RichText, .Width = 300, .Height = 40, .FontSize = 10 }, kaf + "<b>" + teh + "</b>" + beh);
	assert(bold.Submit(tree));
	tree.Layout(400, 200);
	pieces.clear();
	for (const auto& d : tree.Paint()) if (d.Rich) pieces.emplace_back(d.Text);
	assert(pieces.size() == 1 && pieces[0] == kaf + "<b>" + teh + "</b>" + beh);
	assert(std::find(measured.begin(), measured.end(), zwj + "<b>" + teh + "</b>" + zwj) != measured.end());
}

// Hosts keep the frame they drew while Paints + Patches stays the same, so no draw may change without moving it: the
// bytes of every draw and the text it points at are compared across a long run of random input and edits.
static void RevisionTests() {
	Document tree;
	std::string text;
	std::vector<Widget> widgets;
	auto add = [&](Widget w, std::string_view label = {}) {
		w.TextOffset = uint32_t(text.size());
		w.TextLength = uint32_t(label.size());
		text += label;
		widgets.push_back(w);
	};
	add({ .Id = 1, .Type = Kind::Scroll, .Width = 420, .Height = 380, .Gap = 4 });
	const Kind kinds[] = { Kind::Button, Kind::Toggle, Kind::Slider, Kind::Progress, Kind::Text, Kind::TextField, Kind::Checkbox,
		Kind::Radio, Kind::Spinner, Kind::Link, Kind::RichText, Kind::Image, Kind::Box };
	for (uint32_t i = 0; i < 39; ++i) {
		Widget w{ .Id = 10 + i, .Parent = 1, .Type = kinds[i % std::size(kinds)], .Width = i % 3 ? 160.f : 0.f, .Height = 28 };
		if (w.Type == Kind::Image) w.Texture = 77;
		if (w.Type == Kind::Box) { w.Background = 0x336699ff; w.BorderSweep = i > 26 ? .5f : 0.f; }
		add(w, w.Type == Kind::Image || w.Type == Kind::Box || w.Type == Kind::Spinner ? "" : "Label");
	}
	add({ .Id = 80, .Type = Kind::Dropdown, .Width = 140, .Height = 28, .X = 440, .Y = 10 }, "One\nTwo\nThree");
	add({ .Id = 81, .Type = Kind::Tabs, .Width = 220, .Height = 28, .X = 440, .Y = 60 }, "A\nB\nC");
	assert(tree.Submit(widgets, text));

	uint32_t seed = 12345;
	auto random = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
	std::vector<unsigned char> bytes, lastBytes;
	std::string words, lastWords;
	uint64_t last = ~0ull;
	int same = 0;
	float x = 0, y = 0;
	bool held = false;
	for (int step = 0; step < 20000; ++step) {
		Input input{};
		if (!random(3)) { x = float(random(700)); y = float(random(400)); }
		input.X = x;
		input.Y = y;
		input.Enabled = random(50) != 0;
		const bool press = !random(8);
		input.Down = press && !held;
		input.Up = press && held;
		if (press) held = !held;
		input.Held = held;
		input.Wheel = random(12) ? 0.f : float(random(3)) - 1.f;
		input.Next = !random(25);
		input.Left = !random(25);
		input.Right = !random(25);
		input.Activate = !random(40);
		input.Cancel = !random(60);
		input.Secondary = !random(60);
		tree.Update(input, random(4) ? 0.f : .016f);
		switch (random(60)) {
		case 0: tree.SetValue(10 + random(39), float(random(11)) * .1f); break;
		case 1: tree.SetText(10 + random(39), random(2) ? "Other" : "Label"); break;
		case 2: tree.SetFocus(random(3) ? 10 + random(39) : 0); break;
		case 3: tree.Edit(EditAction(random(8)), "x", random(2) != 0); break;
		case 4: tree.SetScroll(1, float(random(900))); break;
		case 5: widgets[1 + random(39)].Background = 0x10203000u | random(256); tree.Submit(widgets, text); break;
		case 6: widgets[1 + random(39)].Width = 100.f + random(80); tree.Submit(widgets, text); break;
		case 7: tree.SetTheme(Theme{ .Accent = 0x45c8ae00u | random(256) }); break;
		case 8: tree.OpenMenu(80, x, y, "Cut\nCopy\nPaste", int(random(3))); break;
		case 9: tree.Animate(10 + random(39), { .To = { .X = float(random(20)) }, .Duration = .2f }); break;
		case 10: tree.SetGeometry(10 + random(39), { 0, 0, 120.f + random(40), 28 }); break;
		case 11: tree.SetDropdownOpen(80, random(2) != 0); break;
		default: break;
		}
		tree.Layout(700, random(200) ? 400.f : 380.f);
		const auto draws = tree.Paint();
		const auto stats = tree.GetStats();
		const uint64_t revision = stats.Paints + stats.Patches;
		const auto* raw = reinterpret_cast<const unsigned char*>(draws.data());
		bytes.assign(raw, raw + draws.size_bytes());
		words.clear();
		for (const auto& draw : draws) { words += draw.Text; words += draw.Stops; words += draw.MaskPath; }
		if (revision == last) {
			++same;
			assert(bytes == lastBytes && words == lastWords);
		}
		last = revision;
		bytes.swap(lastBytes);
		words.swap(lastWords);
	}
	assert(same > 1000);
}

// Edits between two paints or during a gesture, which once left stale state behind.
static void UpdateRegressionTests() {
	const auto measure = [](std::string_view text, float) { return 10.f * text.size(); };
	auto shows = [](Document& tree, std::string_view text) {
		for (const auto& d : tree.Paint()) if (d.Text == text) return true;
		return false;
	};
	// A knob held across a rebuild stays with its toggle, by mouse and by touch.
	for (const bool touch : { false, true }) for (const bool removed : { false, true }) {
		Document tree;
		auto submit = [&](bool before, bool toggle) {
			WidgetTree ui;
			ui.Add({ .Id = 1, .Type = Kind::Stack });
			if (before) ui.Add({ .Id = 9, .Parent = 1, .Type = Kind::Toggle, .Width = 100, .Height = 40, .Y = 100 });
			if (toggle) ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Toggle, .Width = 100, .Height = 40 });
			assert(ui.Submit(tree));
			tree.Layout(300, 200);
			tree.Paint();
		};
		submit(false, true);
		Rect b;
		assert(tree.GetBounds(2, b));
		const float y = b.Y + b.Height / 2, off = b.X + b.Width - 44, on = b.X + b.Width - 12;
		auto point = [&](Contact phase, float x) {
			if (touch) tree.Touch(5, phase, x, y);
			else tree.Update({ .X = x, .Y = y, .Down = phase == Contact::Begin, .Held = phase != Contact::End, .Up = phase == Contact::End }, .016f);
		};
		point(Contact::Begin, off);
		point(Contact::Move, on);
		submit(!removed, !removed);
		point(Contact::Move, on);
		point(Contact::End, on);
		Event events[32];
		const size_t count = tree.Poll(events);
		int changes = 0;
		for (size_t i = 0; i < count; ++i) if (events[i].Type == EventType::Change) { ++changes; assert(events[i].Id == 2); }
		assert(changes == (removed ? 0 : 1));
		if (!removed) continue;
		// A toggle that went away under the finger does not block the next drag.
		submit(false, true);
		point(Contact::Begin, off);
		point(Contact::Move, on);
		point(Contact::End, on);
		float value = 0;
		assert(tree.GetValue(2, value) && value == 1);
	}
	// A click that ends a composition lands in the text that is left.
	for (const bool touch : { false, true }) {
		Document tree;
		tree.SetMeasure(measure, 1);
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Column });
		ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::TextField, .Options = Multiline, .Width = 100, .Height = -1 });
		assert(ui.Submit(tree));
		tree.Layout(200, 200);
		assert(tree.SetFocus(2) && tree.SetComposition("aaaa bbbb cccc dddd"));
		tree.Layout(200, 200);
		tree.Paint();
		Rect b;
		assert(tree.GetBounds(2, b));
		const float y = b.Y + b.Height - 8;
		if (touch) { tree.Touch(1, Contact::Begin, 40, y); tree.Touch(1, Contact::End, 40, y); }
		else Click(tree, 40, y);
		TextSelection selection;
		assert(tree.GetSelection(selection) && selection.Caret == 0);
	}
	// A new value alone turns a line and shifts a path's dashes.
	{
		Document tree;
		Widget ui[] = {
			{ .Id = 1, .Type = Kind::Stack },
			{ .Id = 2, .Parent = 1, .Type = Kind::Line, .Width = 100, .Height = 100, .Background = 0xff0000ff },
		};
		assert(tree.Submit(ui));
		tree.Layout(200, 200);
		assert(tree.Paint()[0].Rotation > 0);
		ui[1].Value = 1;
		assert(tree.Submit(ui) && tree.Paint()[0].Rotation < 0);
		WidgetTree path;
		path.Add({ .Id = 1, .Type = Kind::Stack });
		path.Add({ .Id = 3, .Parent = 1, .Type = Kind::Path, .Width = 50, .Height = 50, .Gap = 4, .BorderWidth = 2, .BorderColor = 0xffffffff }, "M0 0L50 50");
		assert(path.Submit(tree));
		tree.Layout(200, 200);
		assert(tree.Paint()[0].DashOffset == 0 && tree.SetValue(3, .5f));
		tree.Update({}, 5);
		assert(tree.Paint()[0].DashOffset == 4);
	}
	{
		Document tree;
		tree.SetMeasure(measure, 1);
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Column });
		ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Text, .Width = 60, .Height = 20, .Overflow = TextOverflow::Ellipsis }, "ab");
		assert(ui.Submit(tree));
		tree.Layout(300, 300);
		assert(shows(tree, "ab") && tree.SetText(2, "abcdefghij") && !shows(tree, "abcdefghij"));
	}
	// Percent widths count in a wrapping row too: two halves share a line, the third starts the next one.
	{
		Document tree;
		tree.SetMeasure(measure, 1);
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Wrap, .Width = 200 });
		for (Key id = 2; id < 5; ++id) ui.Add({ .Id = id, .Parent = 1, .Type = Kind::Box, .Height = 20, .WidthPercent = 50 });
		assert(ui.Submit(tree));
		tree.Layout(200, 300);
		Rect second, third;
		assert(tree.GetBounds(3, second) && tree.GetBounds(4, third));
		assert(second.X == 100 && second.Y == 0 && second.Width == 100 && third.X == 0 && third.Y == 20);
	}
	// The space after a word that just fits hangs at the end of its line.
	for (float width = 52; width < 72; width += 4) {
		Document tree;
		tree.SetMeasure(measure, 1);
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Column });
		ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Text, .Width = 200, .Height = -1, .FontSize = 10, .Overflow = TextOverflow::Wrap }, "one\ntwo");
		ui.Add({ .Id = 4, .Parent = 1, .Type = Kind::Text, .Width = width, .Height = -1, .FontSize = 10, .Overflow = TextOverflow::Wrap }, "hello world");
		assert(ui.Submit(tree));
		tree.Layout(300, 300);
		Rect two, wrapped;
		assert(tree.GetBounds(3, two) && tree.GetBounds(4, wrapped) && two.Height == wrapped.Height);
	}
	// A full rebuild takes the new target of a link whose text stayed.
	{
		Document tree;
		auto submit = [&](std::string_view text, bool extra) {
			WidgetTree ui;
			ui.Add({ .Id = 1, .Type = Kind::Column });
			if (extra) ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Box, .Height = 10 });
			ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::TextField, .Options = Multiline | RichEditing, .Width = 100, .Height = 60 }, text);
			assert(ui.Submit(tree));
			tree.Layout(200, 200);
		};
		submit("<link=a>x</link>", false);
		submit("<link=b>x</link>", true);
		std::string_view url;
		assert(tree.GetLink(2, 0, url) && url == "b");
	}
	// Turned parts move with their value as a fresh paint places them.
	{
		auto draws = [](float before, float after) {
			Document tree;
			Widget ui[] = { { .Id = 1, .Type = Kind::Progress, .Width = 100, .Height = 10, .X = 50, .Y = 90, .Value = before, .Duration = .001f } };
			assert(tree.Submit(ui));
			tree.Layout(200, 200);
			assert(tree.Animate(1, { .To = { .Rotation = 90 }, .Duration = .1f, .Channels = ChannelRotation }));
			tree.Update({}, 1);
			tree.Paint();
			tree.SetValue(1, after);
			tree.Update({}, 5);
			std::vector<Rect> bounds;
			for (const auto& d : tree.Paint()) bounds.push_back(d.Bounds);
			return bounds;
		};
		const auto patched = draws(.2f, .8f), fresh = draws(.8f, .8f);
		assert(patched.size() == fresh.size());
		for (size_t i = 0; i < fresh.size(); ++i) assert(std::abs(patched[i].X - fresh[i].X) < .01f && std::abs(patched[i].Width - fresh[i].Width) < .01f);
	}
	// The wheel over a label with a link scrolls the list around it.
	{
		Document tree;
		tree.SetMeasure(measure, 1);
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Scroll, .Width = 200, .Height = 100 });
		ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::RichText, .Height = -1 }, "<link=a>open</link>");
		ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Box, .Height = 500 });
		assert(ui.Submit(tree));
		tree.Layout(200, 100);
		tree.Paint();
		Rect b;
		assert(tree.GetBounds(2, b));
		const float x = b.X + b.Width / 2, y = b.Y + b.Height / 2;
		tree.Update({ .X = x, .Y = y }, .016f);
		tree.Update({ .X = x, .Y = y, .Wheel = -1 }, .016f);
		tree.Update({ .X = x, .Y = y }, 1);
		ScrollMetrics metrics;
		assert(tree.GetScroll(1, metrics) && metrics.Offset > 0);
	}
	// A password field is clicked where its mask shows, and the caret stays between whole characters.
	{
		Document tree;
		tree.SetMeasure([](std::string_view text, float) {
			float width = 0;
			for (char c : text) width += c == 'i' ? 2.f : c == 'W' ? 12.f : 8.f;
			return width;
		}, 1);
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Column });
		ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::TextField, .Options = Password, .Width = 200, .Height = 40, .Padding = 10 }, "iiiiWWWW");
		assert(ui.Submit(tree));
		tree.Layout(200, 100);
		tree.Paint();
		Click(tree, 10 + 4 * 8, 20);
		TextSelection selection;
		assert(tree.GetSelection(selection) && selection.Caret == 4);
		assert(tree.SetText(2, "\xf0\x9f\x98\x80\xf0\x9f\x98\x80"));
		tree.Layout(200, 100);
		tree.Paint();
		Click(tree, 10 + 6 * 8, 20);
		assert(tree.GetSelection(selection) && selection.Caret % 4 == 0);
	}
	// A row reserves the height its text needs at the width the limits leave it.
	{
		Document tree;
		tree.SetMeasure(measure, 1);
		const std::string_view text = "aaaa bbbb cccc dddd eeee ffff";
		WidgetTree ui;
		ui.Add({ .Id = 1, .Type = Kind::Column });
		ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Row, .Height = -1 });
		ui.Add({ .Id = 3, .Parent = 2, .Type = Kind::Box, .MinWidth = 500 });
		ui.Add({ .Id = 4, .Parent = 2, .Type = Kind::Text, .Height = -1, .FontSize = 10, .Overflow = TextOverflow::Wrap }, text);
		ui.Add({ .Id = 5, .Parent = 1, .Type = Kind::Text, .Width = 100, .Height = -1, .FontSize = 10, .Overflow = TextOverflow::Wrap }, text);
		assert(ui.Submit(tree));
		tree.Layout(600, 600);
		Rect row, alone;
		assert(tree.GetBounds(2, row) && tree.GetBounds(5, alone) && row.Height >= alone.Height);
	}
	// Enter before a bullet moves the item down as it is.
	{
		Document tree;
		WidgetTree ui;
		ui.Add({ .Id = 2, .Type = Kind::TextField, .Options = Multiline | RichEditing, .Width = 200, .Height = 100 }, "\xe2\x80\xa2 a");
		assert(ui.Submit(tree));
		tree.Layout(200, 100);
		std::string_view text;
		assert(tree.SetFocus(2) && tree.SetSelection(0, 0) && tree.Edit(EditAction::NewLine));
		assert(tree.GetText(2, text) && text == "\n\xe2\x80\xa2 a");
	}
	// An unrelated rebuild leaves a focused field where the wheel put it.
	{
		Document tree;
		std::string text;
		for (int i = 0; i < 40; ++i) text += "line\n";
		auto submit = [&](bool extra) {
			WidgetTree ui;
			ui.Add({ .Id = 1, .Type = Kind::Stack });
			ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::TextField, .Options = Multiline, .Width = 200, .Height = 100 }, text);
			if (extra) ui.Add({ .Id = 3, .Parent = 1, .Type = Kind::Box, .Width = 10, .Height = 10, .X = 250 });
			assert(ui.Submit(tree));
			tree.Layout(300, 200);
		};
		auto top = [&] {
			for (const auto& d : tree.Paint()) if (d.Text == "line") return d.Bounds.Y;
			return 1e9f;
		};
		submit(false);
		assert(tree.SetFocus(2) && tree.SetSelection(0, 0));
		tree.Paint();
		tree.Update({ .X = 50, .Y = 50 }, .016f);
		tree.Update({ .X = 50, .Y = 50, .Wheel = -3 }, .016f);
		const float before = top();
		submit(true);
		assert(top() == before);
	}
}

// Hosts bake gradients and shapes into textures by their colors: a fade must leave those colors alone.
static void FadeTests() {
	Document d;
	Widget panel{ .Id = 1, .Type = Kind::Stack, .Width = 300, .Height = 200, .Background = 0x204060ff, .BackgroundEnd = 0x10203080,
		.RadiusTopLeft = 30 };
	Widget plain{ .Id = 2, .Parent = 1, .Type = Kind::Stack, .Width = 100, .Height = 50, .Background = 0x808080ff };
	Widget ui[] = { panel, plain };
	assert(d.Submit(ui));
	d.Layout(400, 300);
	d.Paint();
	Animation fade;
	fade.To.Opacity = 0;
	fade.Duration = 0;
	assert(d.Animate(1, fade));
	fade.To.Opacity = 1;
	fade.Duration = 1;
	fade.Easing = Curve::Linear;
	assert(d.Animate(1, fade));
	float last = -1;
	for (int step = 0; step < 8; ++step) {
		d.Update({}, .1f);
		for (const Draw& draw : d.Paint()) {
			if (draw.Owner == 1) {
				assert(draw.Baked() && draw.Color == 0x204060ff && draw.ColorEnd == 0x10203080);
				assert(draw.Fade > last && draw.Fade < 1);
				last = draw.Fade;
				Draw flat = draw;
				flat.ApplyFade();
				assert(flat.Fade == 1 && (flat.Color & 255) == uint32_t(255 * draw.Fade));
			}
			if (draw.Owner == 2) assert(!draw.Baked() && draw.Fade == 1 && (draw.Color & 255) == uint32_t(255 * last));
		}
	}
	assert(last > .7f);
}

int main() {
	UpdateRegressionTests();
	RevisionTests();
	RoundedPixelTests();
	FaceWidthTests();
	ArabicJoiningTests();
	DuplicateKeyTests();
	RichAccessibilityTests();
	FileDropTests();
	LongDashTests();
	IncrementalDocumentTests();
	ResizeAndThemeTests();
	LayoutTests();
	InputTests();
	ScrollTests();
	ScrollbarTests();
	VirtualListTests();
	AdvancedTests();
	CaretTests();
	FontRevisionTests();
	MultilineTests();
	RichEditingTests();
	RichTextTests();
	NavigationTests();
	ReflowTests();
	TextHistoryTests();
	EditGroupTests();
	GridAndDropdownTests();
	TitleBarButtonTests();
	DropdownIndicatorTests();
	DragAndSemanticsTests();
	CompositionTests();
	ShapeTests();
	TransitionTests();
	FoldTests();
	TextFeatureTests();
	LayoutFeatureTests();
	InputFeatureTests();
	VisualFeatureTests();
	ComponentTests();
	RotationTests();
	RightToLeftTests();
	KnobTests();
	SegmentFeedbackTests();
	ShadowClipTests();
	CaretAndLinkTests();
	ClaimPointerTests();
	LineAndFieldAlignTests();
	PathShapeTests();
	PathWidgetTests();
	SplitTests();
	FadeTests();
	Benchmark();
	std::puts("Document tests passed");
}
