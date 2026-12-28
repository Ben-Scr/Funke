#include "pch.hpp"
#include "ScreenshotCompare.hpp"

#include <algorithm>
#include <cstdlib>

namespace Funke::Cli::ScreenshotCompare {

	static std::vector<std::uint8_t> IgnoreMask(int width, int height, std::span<const Rect> ignore) {
		std::vector<std::uint8_t> ignored(static_cast<size_t>(width) * height, 0);
		for (const Rect& rect : ignore) {
			const int x0 = std::clamp(rect.X, 0, width), x1 = std::clamp(rect.X + std::max(rect.Width, 0), 0, width);
			const int y0 = std::clamp(rect.Y, 0, height), y1 = std::clamp(rect.Y + std::max(rect.Height, 0), 0, height);
			for (int y = y0; y < y1; ++y) std::fill(ignored.begin() + static_cast<ptrdiff_t>(y) * width + x0, ignored.begin() + static_cast<ptrdiff_t>(y) * width + x1, 1);
		}
		return ignored;
	}

	bool FullyMasked(int width, int height, std::span<const Rect> ignore) {
		if (width <= 0 || height <= 0 || ignore.empty()) return false;
		const auto mask = IgnoreMask(width, height, ignore);
		return std::find(mask.begin(), mask.end(), 0) == mask.end();
	}

	Result Compare(const Image& actual, const Image& baseline, const Tolerance& tolerance, std::span<const Rect> ignore, bool makeDiff) {
		Result result;
		result.SizeMatches = actual.Width == baseline.Width && actual.Height == baseline.Height && actual.Width > 0 && actual.Height > 0
			&& actual.Pixels && baseline.Pixels;
		if (!result.SizeMatches) return result;

		const int width = actual.Width, height = actual.Height;
		const size_t pixelCount = static_cast<size_t>(width) * static_cast<size_t>(height);
		const auto ignored = IgnoreMask(width, height, ignore);
		if (makeDiff) result.Diff.resize(pixelCount * 4);

		for (size_t i = 0; i < pixelCount; ++i) {
			const std::uint8_t* a = actual.Pixels + i * 4;
			const std::uint8_t* b = baseline.Pixels + i * 4;
			std::uint8_t* out = makeDiff ? result.Diff.data() + i * 4 : nullptr;
			if (ignored[i]) {
				++result.IgnoredPixels;
				if (out) { out[0] = static_cast<std::uint8_t>(a[0] / 4); out[1] = static_cast<std::uint8_t>(a[1] / 4); out[2] = 160; out[3] = 255; }
				continue;
			}
			++result.ComparedPixels;
			int delta = 0;
			for (int c = 0; c < 4; ++c) delta = std::max(delta, std::abs(static_cast<int>(a[c]) - static_cast<int>(b[c])));
			result.MaxChannelDelta = std::max(result.MaxChannelDelta, delta);
			const bool differs = delta > tolerance.Channel;
			if (differs) ++result.DifferingPixels;
			if (out) {
				if (differs) { out[0] = 255; out[1] = 0; out[2] = 255; }
				else {
					// Faded luma keeps the scene recognisable without competing with the highlights.
					const auto grey = static_cast<std::uint8_t>(40 + (a[0] * 54 + a[1] * 183 + a[2] * 19) / 256 / 3);
					out[0] = out[1] = out[2] = grey;
				}
				out[3] = 255;
			}
		}
		result.DifferingFraction = result.ComparedPixels ? static_cast<double>(result.DifferingPixels) / static_cast<double>(result.ComparedPixels) : 0.0;
		result.Passed = result.ComparedPixels != 0 && result.DifferingFraction <= tolerance.Pixels;
		return result;
	}

}
