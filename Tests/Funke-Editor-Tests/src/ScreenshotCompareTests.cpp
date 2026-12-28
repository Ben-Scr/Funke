#include <doctest/doctest.h>
#include "../../../Funke-CLI/src/Commands/ScreenshotCompare.hpp"

#include <array>
#include <cstdint>
#include <vector>

using namespace Funke::Cli::ScreenshotCompare;

namespace {
	std::vector<std::uint8_t> Solid(int width, int height, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
		std::vector<std::uint8_t> pixels(static_cast<size_t>(width) * height * 4);
		for (size_t i = 0; i < pixels.size(); i += 4) { pixels[i] = r; pixels[i + 1] = g; pixels[i + 2] = b; pixels[i + 3] = 255; }
		return pixels;
	}
	void Paint(std::vector<std::uint8_t>& pixels, int width, int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
		std::uint8_t* p = pixels.data() + (static_cast<size_t>(y) * width + x) * 4;
		p[0] = r; p[1] = g; p[2] = b;
	}
}

TEST_CASE("ScreenshotCompare: identical images pass with no differing pixels") {
	const auto pixels = Solid(8, 4, 10, 20, 30);
	const Result result = Compare({ 8, 4, pixels.data() }, { 8, 4, pixels.data() }, {});
	CHECK(result.SizeMatches);
	CHECK(result.Passed);
	CHECK(result.ComparedPixels == 32);
	CHECK(result.DifferingPixels == 0);
	CHECK(result.MaxChannelDelta == 0);
}

TEST_CASE("ScreenshotCompare: a size mismatch is reported, not compared") {
	const auto a = Solid(8, 4, 0, 0, 0), b = Solid(4, 8, 0, 0, 0);
	const Result result = Compare({ 8, 4, a.data() }, { 4, 8, b.data() }, {});
	CHECK_FALSE(result.SizeMatches);
	CHECK_FALSE(result.Passed);
	CHECK(result.ComparedPixels == 0);
}

TEST_CASE("ScreenshotCompare: channel threshold separates noise from change") {
	const auto baseline = Solid(10, 10, 100, 100, 100);
	auto actual = baseline;
	Paint(actual, 10, 0, 0, 105, 100, 100); // delta 5: noise under the default threshold
	Paint(actual, 10, 5, 5, 200, 100, 100); // delta 100: a real change
	Tolerance tolerance;
	tolerance.Channel = 8;
	tolerance.Pixels = 0.0;
	const Result result = Compare({ 10, 10, actual.data() }, { 10, 10, baseline.data() }, tolerance);
	CHECK(result.DifferingPixels == 1);
	CHECK(result.MaxChannelDelta == 100);
	CHECK(result.DifferingFraction == doctest::Approx(0.01));
	CHECK_FALSE(result.Passed);

	tolerance.Pixels = 0.01; // the limit is inclusive
	CHECK(Compare({ 10, 10, actual.data() }, { 10, 10, baseline.data() }, tolerance).Passed);
	tolerance.Channel = 100;
	tolerance.Pixels = 0.0;
	CHECK(Compare({ 10, 10, actual.data() }, { 10, 10, baseline.data() }, tolerance).Passed);
}

TEST_CASE("ScreenshotCompare: alpha changes count as differences") {
	const auto baseline = Solid(2, 2, 50, 50, 50);
	auto actual = baseline;
	actual[3] = 0;
	const Result result = Compare({ 2, 2, actual.data() }, { 2, 2, baseline.data() }, { 8, 0.0 });
	CHECK(result.DifferingPixels == 1);
	CHECK(result.MaxChannelDelta == 255);
}

TEST_CASE("ScreenshotCompare: ignore regions are skipped and clipped to the image") {
	const auto baseline = Solid(10, 10, 0, 0, 0);
	auto actual = baseline;
	for (int y = 0; y < 2; ++y) for (int x = 8; x < 10; ++x) Paint(actual, 10, x, y, 255, 255, 255); // a "clock" in the corner
	const std::array<Rect, 1> ignore{ Rect{ 8, 0, 50, 2 } };
	const Result result = Compare({ 10, 10, actual.data() }, { 10, 10, baseline.data() }, { 8, 0.0 }, ignore);
	CHECK(result.Passed);
	CHECK(result.IgnoredPixels == 4);
	CHECK(result.ComparedPixels == 96);
	CHECK(result.MaxChannelDelta == 0);

	const Result unmasked = Compare({ 10, 10, actual.data() }, { 10, 10, baseline.data() }, { 8, 0.0 });
	CHECK(unmasked.DifferingPixels == 4);
	CHECK_FALSE(unmasked.Passed);
}

TEST_CASE("ScreenshotCompare: diff image highlights differing pixels") {
	const auto baseline = Solid(4, 1, 0, 0, 0);
	auto actual = baseline;
	Paint(actual, 4, 1, 0, 255, 255, 255);
	const std::array<Rect, 1> ignore{ Rect{ 3, 0, 1, 1 } };
	const Result result = Compare({ 4, 1, actual.data() }, { 4, 1, baseline.data() }, { 8, 0.0 }, ignore, true);
	REQUIRE(result.Diff.size() == 16);
	CHECK(result.Diff[4] == 255);  // differing: magenta
	CHECK(result.Diff[5] == 0);
	CHECK(result.Diff[6] == 255);
	CHECK(result.Diff[0] == result.Diff[1]); // unchanged: grey
	CHECK(result.Diff[0] != 255);
	CHECK(result.Diff[14] == 160); // ignored: blue tint
	for (size_t i = 3; i < 16; i += 4) CHECK(result.Diff[i] == 255);
	CHECK(Compare({ 4, 1, actual.data() }, { 4, 1, baseline.data() }, {}).Diff.empty());
}

TEST_CASE("ScreenshotCompare: fully masked captures cannot pass or seed baselines") {
	const auto actual = Solid(3, 2, 0, 0, 0);
	const auto baseline = Solid(3, 2, 255, 0, 0);
	std::array<Rect, 2> ignore{ Rect{ 0, 0, 2, 4 }, Rect{ 1, 0, 10, 2 } };
	CHECK(FullyMasked(3, 2, ignore));
	const auto none = Compare({ 3, 2, actual.data() }, { 3, 2, baseline.data() }, { 255, 1.0 }, ignore);
	CHECK(none.ComparedPixels == 0);
	CHECK(none.IgnoredPixels == 6);
	CHECK_FALSE(none.Passed);
	ignore[1].Height = 1;
	CHECK_FALSE(FullyMasked(3, 2, ignore));
	const auto one = Compare({ 3, 2, actual.data() }, { 3, 2, baseline.data() }, { 0, 0.0 }, ignore);
	CHECK(one.ComparedPixels == 1);
	CHECK(one.DifferingPixels == 1);
	CHECK_FALSE(one.Passed);
	CHECK(FullyMasked(2, 2, ignore));
}
