#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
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
	ui[2].Id = 2;
	assert(!tree.Submit(ui, "abc"));
	ui[2].Id = 3;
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
	assert(tree.Paint()[2].Bounds.Width == 25);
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
	Document tree;
	Widget ui[] = {
		{ .Id = 1, .Type = Kind::Scroll, .Height = 75 },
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

static void VirtualListTests() {
	Document tree;
	WidgetTree builder;
	auto build = [&](float offset) {
		builder.Clear();
		builder.VirtualList({ .Id = 1, .Type = Kind::Scroll, .Height = 100 }, 2, 100,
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
	float f;
	assert(tree.GetValue(2, f) && f == .8f);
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
	tree.Update({ .X = 8806, .Y = 20, .Down = true }, 0);
	assert(tree.Edit(EditAction::Home, {}, true) && tree.Selection().size() == 8800);
	assert(measures < 24);
	assert(tree.Edit(EditAction::Insert, "\n") && tree.Selection().size() == 8800);
	assert(tree.SetText(1, "a\xf0\x9f\x98\x8a" "bc"));
	tree.Update({ .X = 10, .Y = 20, .Down = true }, 0);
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

static void MultilineTests() {
	Document tree;
	tree.SetMeasure([](std::string_view text, float) { return 10.f * text.size(); }, 1);
	WidgetTree builder;
	builder.Add({ .Id = 1, .Type = Kind::TextField, .Options = Multiline, .Width = 120, .Height = 75, .FontSize = 12 });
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
	assert(tree.GetBounds(8, r) && r.Width == 64 && r.Y == 31 && r.Height == 47);
	tree.Layout(104, 400);
	assert(tree.GetBounds(5, r) && r.X == 5 && r.Y == 33);
	assert(tree.GetBounds(8, r) && r.Width == 54 && r.Y > 57);
	assert(tree.SetText(5, "ok") && tree.GetBounds(5, r) && r.Y == 5);
	assert(tree.SetGeometry(1, { 0, 0, 104, -1 }));
	tree.Layout(700, 400);
	assert(tree.GetBounds(8, r) && r.Width == 54 && r.Height == 47);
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
	assert(tree.GetScroll(4, metrics) && metrics.Horizontal && metrics.Viewport == 100 && metrics.Limit == 120);
	assert(!tree.SetFocus(3) && !tree.SetFocus(7) && !tree.ScrollIntoView(7));
	tree.Update({ .Next = true }, 0);
	assert(tree.Focused() == 2);
	tree.Update({ .Next = true }, 0);
	assert(tree.Focused() == 6 && tree.HitTest(70, 50) == 6);
	assert(tree.GetScroll(1, metrics) && metrics.Offset == 75);
	assert(tree.GetScroll(4, metrics) && metrics.Offset == 120);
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
	assert(tree.Touch(5, Contact::Begin, 90, 50));
	assert(tree.Touch(5, Contact::End, 50, 50));
	assert(tree.GetScroll(4, metrics) && metrics.Offset == 100);
	assert(tree.SetScroll(4, 0));
	tree.Update({ .X = 25, .Y = 50, .Wheel = 1 }, 0);
	assert(tree.GetScroll(1, metrics) && metrics.Offset == 35);
	WidgetTree list;
	list.VirtualList({ .Id = 1, .Type = Kind::Scroll, .Options = Horizontal, .Width = 100 },
		2, 100, 500, 20, 200, [](WidgetTree& t, uint32_t, Widget row) { t.Add(row); });
	assert(list.Count() == 11 && list.Submit(tree) && tree.SetScroll(1, 200));
	Rect r;
	assert(tree.GetBounds(110, r) && r.X == 0 && r.Width == 20 && r.Height == 100);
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
	assert(tree.SetDropdownOpen(2, true));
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

int main() {
	LayoutTests();
	InputTests();
	ScrollTests();
	VirtualListTests();
	AdvancedTests();
	CaretTests();
	FontRevisionTests();
	MultilineTests();
	NavigationTests();
	ReflowTests();
	TextHistoryTests();
	GridAndDropdownTests();
	DragAndSemanticsTests();
	CompositionTests();
	Benchmark();
	std::puts("Document tests passed");
}
