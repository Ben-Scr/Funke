#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace Funke::PostProcessingDetail {
	constexpr int k_MaxBlurHalfKernel = 16;
	// Mirrors Params in the "postbloomblur" WGSL. A tap holds its weight and its distance in steps, read on both
	// sides; one vector per tap costs a single indexed load in the shader.
	struct BlurUniforms {
		std::array<float, 4> Params;
		std::array<std::array<float, 4>, k_MaxBlurHalfKernel + 1> Taps;
	};
	static_assert(sizeof(BlurUniforms) == 288);

	// Level 0 is half resolution, every further level half of the one before.
	constexpr int k_MaxBloomLevels = 8;
	// Widest Gaussian blurred on one level, in its texels. Wider ones move down a level.
	constexpr float k_MaxBloomSigma = 6.0f;

	inline int BloomLevelSize(int fullSize, int level) {
		int size = std::max(1, fullSize);
		for (int i = 0; i <= level; ++i) size = (size + 1) / 2;
		return size;
	}

	struct BloomBlurPlan {
		int Level = 0;        // blurred here
		int OutputLevel = 0;  // upsampled to here afterwards; the composite's bilinear fetch does the rest
		float Sigma = 1.0f;   // full-resolution pixels, without what resampling adds
	};

	inline int BloomHalfWidth(float sigmaTexels) {
		return std::clamp(static_cast<int>(std::lround(3.0f * sigmaTexels)), 1, 2 * k_MaxBlurHalfKernel);
	}

	// taps and scatter define the radius: (taps - 1) / 2 steps of 1 + 10 * scatter full-resolution pixels are 3 sigma.
	inline BloomBlurPlan PlanBloomBlur(int taps, float scatter) {
		const int halfKernel = std::max(1, (taps - 1) / 2);
		const float sigma = static_cast<float>(halfKernel) * (1.0f + 10.0f * scatter) / 3.0f;
		// A half-resolution blur never fetches more than the taps asked for.
		const int pairBudget = std::min(halfKernel, k_MaxBlurHalfKernel);
		BloomBlurPlan plan;
		float texel = 2.0f;
		while (plan.Level + 1 < k_MaxBloomLevels && (sigma / texel > k_MaxBloomSigma
			|| (plan.Level == 0 && (BloomHalfWidth(sigma / texel) + 1) / 2 > pairBudget))) {
			++plan.Level;
			texel *= 2.0f;
		}
		plan.OutputLevel = std::min(plan.Level, 1);
		// Variance of the 1-3-3-1 downsamples and the bilinear upsamples, beyond half resolution's own.
		const float outputTexel = plan.OutputLevel == 0 ? 2.0f : 4.0f;
		const float added = 0.25f * (texel * texel - 4.0f) + 0.25f * (texel * texel - outputTexel * outputTexel)
			+ (outputTexel * outputTexel - 4.0f) / 6.0f;
		plan.Sigma = std::sqrt(std::max(sigma * sigma - added, 0.25f * sigma * sigma));
		return plan;
	}

	// Covers every texel: each fetch sits between two texels, so the bilinear sampler returns their weighted sum.
	inline BlurUniforms MakeBloomBlurUniforms(bool horizontal, float sigmaTexels, int levelSize) {
		const int half = BloomHalfWidth(sigmaTexels);
		const auto weightAt = [&](int i) {
			return i > half ? 0.0f : std::exp(-static_cast<float>(i * i) / (2.0f * sigmaTexels * sigmaTexels));
		};
		BlurUniforms u{};
		const int pairs = (half + 1) / 2;
		u.Params = { horizontal ? 1.0f : 0.0f, horizontal ? 0.0f : 1.0f, 1.0f / static_cast<float>(levelSize), static_cast<float>(pairs) };
		u.Taps[0][0] = 1.0f;
		float sum = 1.0f;
		for (int i = 1; i <= pairs; ++i) {
			const float inner = weightAt(2 * i - 1), outer = weightAt(2 * i);
			const float weight = inner + outer;
			u.Taps[i][0] = weight;
			u.Taps[i][1] = static_cast<float>(2 * i - 1) + (weight > 0.0f ? outer / weight : 0.0f);
			sum += 2.0f * weight;
		}
		for (auto& tap : u.Taps) tap[0] /= sum;
		return u;
	}
}
