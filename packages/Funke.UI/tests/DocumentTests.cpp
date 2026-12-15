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
	Benchmark();
	std::puts("Document tests passed");
}
