#pragma once

#include <cstdint>
#include <span>
#include <vector>

// Pixel comparison behind `funke test` screenshot baselines. Pure RGBA8 logic, no file access, so tests can drive it.
namespace Funke::Cli::ScreenshotCompare {

	struct Rect {
		int X = 0;
		int Y = 0;
		int Width = 0;
		int Height = 0;
	};

	struct Tolerance {
		// A pixel differs when any RGBA channel moves by more than this (0..255).
		int Channel = 8;
		// The comparison fails when more than this fraction of the compared pixels differ (0..1).
		double Pixels = 0.001;
	};

	struct Image {
		int Width = 0;
		int Height = 0;
		const std::uint8_t* Pixels = nullptr; // RGBA8, row 0 at the top
	};

	struct Result {
		bool SizeMatches = false;
		bool Passed = false;
		std::uint64_t ComparedPixels = 0;
		std::uint64_t IgnoredPixels = 0;
		std::uint64_t DifferingPixels = 0;
		int MaxChannelDelta = 0;
		double DifferingFraction = 0.0;
		// RGBA8 of the actual image's size when requested: dimmed grey copy, differing pixels magenta, ignored areas blue.
		std::vector<std::uint8_t> Diff;
	};

	bool FullyMasked(int width, int height, std::span<const Rect> ignore);
	Result Compare(const Image& actual, const Image& baseline, const Tolerance& tolerance,
		std::span<const Rect> ignore = {}, bool makeDiff = false);

}
