#include <doctest/doctest.h>

#include "Graphics/PostProcessing/BloomKernel.hpp"

#include <vector>

using namespace Funke::PostProcessingDetail;

namespace {
	using Row = std::vector<double>;

	// Bilinear, clamped fetch at a position in texels (texel centres at .5).
	double Fetch(const Row& row, double position) {
		const double p = std::clamp(position - 0.5, 0.0, static_cast<double>(row.size() - 1));
		const size_t i = static_cast<size_t>(p), next = std::min(i + 1, row.size() - 1);
		return row[i] + (row[next] - row[i]) * (p - static_cast<double>(i));
	}

	// The bloom passes in one dimension, sampled back at full resolution like the composite does.
	Row RunBloomChain(Row row, const BloomBlurPlan& plan) {
		const int full = static_cast<int>(row.size());
		const auto resample = [&](int size, double offset) {
			Row out(static_cast<size_t>(size));
			const double scale = static_cast<double>(row.size()) / size;
			for (int i = 0; i < size; ++i) {
				const double at = (i + 0.5) * scale;
				out[static_cast<size_t>(i)] = 0.5 * (Fetch(row, at - offset) + Fetch(row, at + offset));
			}
			row = std::move(out);
		};
		for (int level = 0; level <= plan.Level; ++level) resample(BloomLevelSize(full, level), level == 0 ? 0.0 : 0.75);
		const int size = static_cast<int>(row.size());
		const BlurUniforms u = MakeBloomBlurUniforms(true, plan.Sigma * static_cast<float>(size) / static_cast<float>(full), size);
		Row blurred(row.size());
		for (int i = 0; i < size; ++i) {
			double sum = Fetch(row, i + 0.5) * u.Taps[0][0];
			for (int k = 1; k <= static_cast<int>(u.Params[3]); ++k) {
				const double offset = u.Taps[k][1];
				sum += (Fetch(row, i + 0.5 + offset) + Fetch(row, i + 0.5 - offset)) * u.Taps[k][0];
			}
			blurred[static_cast<size_t>(i)] = sum;
		}
		row = std::move(blurred);
		for (int level = plan.Level; level > plan.OutputLevel; --level) resample(BloomLevelSize(full, level - 1), 0.0);
		resample(full, 0.0);
		return row;
	}
}

TEST_CASE("Bloom spreads a tiny light into one smooth glow of the requested radius") {
	struct Setting { int Taps; float Scatter; };
	for (const Setting setting : { Setting{ 11, 0.3f }, { 11, 1.0f }, { 33, 0.3f }, { 80, 0.0f }, { 140, 0.42f }, { 500, 0.3f } }) {
		CAPTURE(setting.Taps);
		CAPTURE(setting.Scatter);
		const double sigma = (setting.Taps - 1) / 2 * (1.0 + 10.0 * setting.Scatter) / 3.0;
		const BloomBlurPlan plan = PlanBloomBlur(setting.Taps, setting.Scatter);
		for (const int light : { 4096, 4101 }) {
			Row row(8192, 0.0);
			row[static_cast<size_t>(light)] = row[static_cast<size_t>(light) + 1] = 0.5;
			const Row glow = RunBloomChain(std::move(row), plan);
			double sum = 0.0, mean = 0.0, variance = 0.0, peak = 0.0;
			for (size_t i = 0; i < glow.size(); ++i) { sum += glow[i]; mean += glow[i] * static_cast<double>(i); peak = std::max(peak, glow[i]); }
			mean /= sum;
			for (size_t i = 0; i < glow.size(); ++i) variance += glow[i] * (static_cast<double>(i) - mean) * (static_cast<double>(i) - mean) / sum;
			CHECK(sum == doctest::Approx(1.0).epsilon(0.02));
			CHECK(mean == doctest::Approx(light + 0.5).epsilon(0.0003));
			CHECK(std::sqrt(variance) == doctest::Approx(sigma).epsilon(0.06));
			// Rising to one peak, then falling: no dots.
			const auto top = std::max_element(glow.begin(), glow.end()) - glow.begin();
			CHECK(std::abs(static_cast<double>(top) - mean) < std::max(2.0, sigma * 0.2));
			double worstDip = 0.0;
			for (size_t i = 1; i < glow.size(); ++i) {
				const double step = glow[i] - glow[i - 1];
				worstDip = std::max(worstDip, static_cast<std::ptrdiff_t>(i) <= top ? -step : step);
			}
			CHECK(worstDip < peak * 0.005);
		}
	}
}

TEST_CASE("Bloom never fetches more at half resolution than the taps asked for") {
	for (int taps = 3; taps <= 33; taps += 2) {
		for (const float scatter : { 0.0f, 0.3f, 0.42f, 1.0f }) {
			const BloomBlurPlan plan = PlanBloomBlur(taps, scatter);
			const float texel = static_cast<float>(2 << plan.Level);
			const BlurUniforms u = MakeBloomBlurUniforms(true, plan.Sigma / texel, 1024);
			CHECK(u.Params[3] <= static_cast<float>(plan.Level == 0 ? (taps - 1) / 2 : 9));
		}
	}
}
