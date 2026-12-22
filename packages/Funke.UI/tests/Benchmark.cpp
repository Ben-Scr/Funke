// Funke.UI CPU benchmark: document submit, layout, paint and patches at several sizes, and path rasterization.
// Best of several runs per case, so a busy machine skews less. Build: cl /O2 /DNDEBUG /std:c++20 with Document.cpp
// and PathShape.cpp; run without arguments.
#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
#include "../src/PathShape.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

using namespace Funke::UI;
using Clock = std::chrono::steady_clock;

static double Best(int runs, const std::function<void()>& work) {
	double best = 1e30;
	for (int i = 0; i < runs; ++i) {
		const auto start = Clock::now();
		work();
		best = std::min(best, std::chrono::duration<double, std::milli>(Clock::now() - start).count());
	}
	return best;
}

// A screen of cards: each a column with a title, a line of text, a button, a slider and a toggle.
static void Cards(WidgetTree& ui, int cards) {
	ui.Clear();
	ui.Add({ .Id = 1, .Type = Kind::Scroll });
	ui.Add({ .Id = 2, .Parent = 1, .Type = Kind::Wrap, .Height = -1, .Padding = 16, .Gap = 16 });
	for (int i = 0; i < cards; ++i) {
		const Key c = 100 + Key(i) * 8;
		ui.Add({ .Id = c, .Parent = 2, .Type = Kind::Column, .Width = 280, .Height = -1, .Padding = 12, .Gap = 8, .Background = 0x202b3cff, .Radius = 12 });
		ui.Add({ .Id = c + 1, .Parent = c, .Type = Kind::Text, .Height = 28 }, "Card title");
		ui.Add({ .Id = c + 2, .Parent = c, .Type = Kind::Text, .Height = 22, .FontSize = 14 }, "Some smaller text below it");
		ui.Add({ .Id = c + 3, .Parent = c, .Type = Kind::Button, .Height = 40 }, "Open");
		ui.Add({ .Id = c + 4, .Parent = c, .Type = Kind::Slider, .Height = 32, .Value = .4f });
		ui.Add({ .Id = c + 5, .Parent = c, .Type = Kind::Toggle, .Height = 36 }, "Enabled");
	}
}

// Stands in for an engine font: a cached shaping result per text, whose glyph advances are summed.
static float MeasureLikeEngine(std::string_view text, float size) {
	static std::unordered_map<std::string, std::vector<float>> cache;
	thread_local std::string key;
	key.assign(text);
	auto it = cache.find(key);
	if (it == cache.end()) it = cache.emplace(key, std::vector<float>(text.size(), .55f)).first;
	float width = 0;
	for (const float advance : it->second) width += advance;
	return width * size;
}

// What a screen pays when its widget list changes: every widget submitted again, one card more or less in the
// middle, laid out and painted. Then one label changing its text.
static void RebuildCases() {
	std::printf("\nRebuild of a live screen (one card added or removed in the middle / one label changed, ms)\n");
	for (int cards : { 100, 1000, 5000 }) {
		WidgetTree with, without;
		Cards(with, cards);
		without.Clear();
		const auto nodes = with.Nodes();
		const Key gone = 100 + Key(cards / 2) * 8;
		for (const auto& w : nodes) {
			if (w.Id >= gone && w.Id < gone + 8) continue;
			const auto text = with.Labels().substr(w.TextOffset, w.TextLength);
			without.Add(w, text);
		}
		Document d;
		d.SetMeasure(MeasureLikeEngine, 1);
		int flip = 0;
		auto frame = [&] { d.Update({}, .016f); d.Layout(1920, 1080); d.Paint(); };
		with.Submit(d);
		frame();
		const double submit = Best(9, [&] { (++flip % 2 ? without : with).Submit(d); });
		frame();
		const double whole = Best(9, [&] { (++flip % 2 ? without : with).Submit(d); frame(); });
		const double label = Best(9, [&] { d.SetText(101, ++flip % 2 ? "Card title" : "Another title"); frame(); });
		std::printf("  %6d widgets: submit %7.3f  submit+layout+paint %7.3f  label %7.3f\n", int(nodes.size()), submit, whole, label);
	}
}

static void DocumentCases() {
	std::printf("\nDocument (widgets: submit / layout / paint / per-frame value patch / animated pose, ms)\n");
	for (int cards : { 100, 1000, 5000 }) {
		WidgetTree ui;
		Cards(ui, cards);
		const int widgets = 2 + cards * 6;
		double submit = Best(5, [&] { Document d; ui.Submit(d); });
		Document d;
		ui.Submit(d);
		// Each run changes something, so none is a no-op: the width for layout, the theme for a full repaint.
		int flip = 0;
		double layout = Best(5, [&] { d.Layout(1920.f + float(++flip % 2) * 40, 1080); });
		double paint = Best(5, [&] { d.SetTheme(Theme{ .Accent = 0x45c8ae00u | uint32_t(++flip % 2 ? 255 : 254) }); d.Layout(1920, 1080); d.Paint(); });
		d.Layout(1920, 1080);
		d.Paint();
		double patch = Best(9, [&] { d.SetValue(104, float(++flip % 2) * .5f + .2f); d.Update({}, .016f); d.Layout(1920, 1080); d.Paint(); });
		// A moving widget: one pose animation step, the way the showcase's blobs move every frame.
		d.Animate(100, { .To = { .X = 300 }, .Duration = 10 });
		double pose = Best(9, [&] { d.Update({}, .016f); d.Layout(1920, 1080); d.Paint(); });
		std::printf("  %6d widgets: submit %7.3f  layout %7.3f  paint %7.3f  patch %7.3f  pose %7.3f\n", widgets, submit, layout, paint, patch, pose);
	}
}

static void PathCase(const char* name, const std::string& data, PathShape::Style style, int width, int height, float scale, float blur = 0) {
	PathShape::Outline outline;
	double parse = Best(9, [&] { PathShape::Parse(data, outline, .2f / scale); });
	std::vector<uint8_t> rgba;
	double raster = Best(5, [&] {
		PathShape::Rasterize(outline, style, scale, scale, 0, 0, width, height, rgba);
		if (blur > 0) PathShape::BlurAlpha(rgba, width, height, blur);
	});
	std::printf("  %-34s %5dx%-5d %6zu pts  parse %7.3f  raster %7.3f  (%.1f Mpx/s)\n", name, width, height, outline.Points.size(), parse, raster,
		width * double(height) / raster / 1000);
}

static std::string Smooth(int points, float width, float height, float amplitude) {
	std::string s = "M0 " + std::to_string(height / 2);
	for (int i = 1; i < points; ++i) {
		const float x = width * i / (points - 1), y = height / 2 + amplitude * std::sin(i * .9f);
		s += " L" + std::to_string(x) + " " + std::to_string(y);
	}
	return s;
}

static void PathCases() {
	std::printf("\nPaths (one shape: parse / rasterize, ms)\n");
	const std::string icon = "M0 0M24 24M12 2.5L14.8 8.6L21.4 9.3L16.4 13.7L17.9 20.3L12 16.9L6.1 20.3L7.6 13.7L2.6 9.3L9.2 8.6Z";
	PathCase("icon 48 px, fill", icon, { .Fill = 0xffffffff }, 48, 48, 2);
	PathCase("icon 48 px, stroke", icon, { .Stroke = 0xffffffff, .StrokeWidth = 3 }, 48, 48, 2);
	const std::string line = Smooth(200, 1000, 500, 200);
	PathCase("chart line 200 points, 3 px", line, { .Stroke = 0xf2c14eff, .StrokeWidth = 3 }, 1000, 500, 1);
	PathCase("chart line 900 points, 3 px", Smooth(900, 1000, 500, 200), { .Stroke = 0xf2c14eff, .StrokeWidth = 3 }, 1000, 500, 1);
	PathCase("chart area 200 points, gradient", line + " L1000 500 L0 500 Z", { .Fill = 0xf2c14e66, .FillEnd = 0xf2c14e00, .Angle = 90 }, 1000, 500, 1);
	PathCase("dashed line 200 points", line, { .Stroke = 0xffffffff, .StrokeWidth = 2, .Dash = 6 }, 1000, 500, 1);
	PathCase("donut slice 500 px", "M250 0 A250 250 0 0 1 500 250 L400 250 A150 150 0 0 0 250 100 Z", { .Fill = 0x45c8aeff }, 500, 500, 1);
	PathCase("circle 800 px, radial gradient", "M800 400 A400 400 0 0 1 0 400 A400 400 0 0 1 800 400 Z",
		{ .Fill = 0xff4f8bff, .FillEnd = 0xff4f8b00, .Radial = true }, 800, 800, 1);
	PathCase("wave 3500x260, 35 px stroke", Smooth(25, 3500, 260, 90), { .Stroke = 0xff5fa2ff, .StrokeWidth = 35 }, 3500, 260, 1);
	PathCase("full screen 1920x1080 fill", "M0 0H1920V1080H0Z", { .Fill = 0x202b3cff }, 1920, 1080, 1);
	PathCase("shadow 300 px, blur 20", "M40 40H260V260H40Z", { .Fill = 0xffffffff }, 300, 300, 1, 20);
	PathCase("node wire, cubic", "M0 0 C200 0 300 300 500 300", { .Stroke = 0xffffffff, .StrokeWidth = 3 }, 500, 300, 1);
}

int main() {
	DocumentCases();
	RebuildCases();
	PathCases();
}
