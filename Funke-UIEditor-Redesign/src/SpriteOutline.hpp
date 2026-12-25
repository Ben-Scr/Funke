#pragma once

#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Graphics/Gizmo.hpp"
#include "Graphics/SpriteQuad.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>
#include <vector>

namespace Funke::UIEditor {
	// Keep contours in quad coordinates. Moving, rotating or zooming never needs a texture read.
	class SpriteOutline {
		struct Segment { Vec2 A, B; };
		using Contour = std::vector<Segment>;
		static constexpr float k_Alpha = 16.f; // Same alpha cutoff as the original editor.

		// Sprite UVs can be reversed and atlas slices use a half-texel inset at either end.
		struct Axis {
			int First, Count;
			float Origin, Span;
			explicit Axis(float start, float end, int size) {
				Origin = start * size;
				Span = (end - start) * size;
				First = std::clamp(int(std::floor(std::min(start, end) * size)), 0, size - 1);
				const int last = std::clamp(int(std::ceil(std::max(start, end) * size)), First + 1, size);
				Count = last - First;
			}
			float Map(float texel) const {
				if (Count == 1) return std::clamp(texel, 0.f, 1.f);
				return std::clamp((First + texel - Origin) / Span, 0.f, 1.f);
			}
		};

		static Contour Trace(const ImageData& image, const SpriteUVRect& uv, bool point) {
			const Axis x(uv.U0, uv.U1, image.Width), y(uv.V0, uv.V1, image.Height);
			Contour edges;
			// A noisy alpha mask must not exhaust the gizmo vertex budget. Retry at coarser
			// sampling only if the actual number of contour segments exceeds the budget.
			constexpr size_t maxSegments = 6000;
			for (int step = 1; ; step *= 2) {
				edges.clear();
				const int w = (x.Count + step - 1) / step, h = (y.Count + step - 1) / step;
				auto alpha = [&](int i, int j) -> float {
					if (i < 0 || j < 0 || i >= w || j >= h) return 0;
					const int tx = x.First + std::min(x.Count - 1, i * step + step / 2);
					const int ty = y.First + std::min(y.Count - 1, j * step + step / 2);
					return image.Pixels[(size_t(ty) * image.Width + tx) * 4 + 3];
				};
				auto local = [&](float i, float j) -> Vec2 {
					return { x.Map(i * step) - .5f, .5f - y.Map(j * step) };
				};
				if (point) {
					// Nearest sampling has hard pixel corners. Merge straight runs, including
					// internal holes, instead of cutting diagonally across the corner texels.
					auto scan = [&](bool vertical, int rows, int columns) {
						for (int j = 0; j <= rows && edges.size() <= maxSegments; ++j) {
							int start = -1;
							for (int i = 0; i <= columns; ++i) {
								const bool a = (vertical ? alpha(j - 1, i) : alpha(i, j - 1)) >= k_Alpha;
								const bool b = (vertical ? alpha(j, i) : alpha(i, j)) >= k_Alpha;
								if (a != b && start < 0) start = i;
								if (a == b && start >= 0) {
									auto pos = [&](float t) { return vertical ? local(float(j), t) : local(t, float(j)); };
									edges.push_back({ pos(float(start)), pos(float(i)) });
									start = -1;
								}
							}
						}
					};
					scan(false, h, w);
					scan(true, w, h);
				} else {
					// Marching squares on texel centres, interpolating the alpha crossings.
					for (int j = -1; j < h && edges.size() <= maxSegments; ++j) {
						for (int i = -1; i < w; ++i) {
							const float a = alpha(i, j), b = alpha(i + 1, j), c = alpha(i + 1, j + 1), d = alpha(i, j + 1);
							const int mask = (a >= k_Alpha) | ((b >= k_Alpha) << 1) | ((c >= k_Alpha) << 2) | ((d >= k_Alpha) << 3);
							if (mask == 0 || mask == 15) continue;
							const float u = i + .5f, v = j + .5f;
							auto cross = [](float from, float to) { return (k_Alpha - from) / (to - from); };
							auto top = [&] { return local(u + cross(a, b), v); };
							auto right = [&] { return local(u + 1, v + cross(b, c)); };
							auto bottom = [&] { return local(u + cross(d, c), v + 1); };
							auto left = [&] { return local(u, v + cross(a, d)); };
							switch (mask) {
								case 1: case 14: edges.push_back({ left(), top() }); break;
								case 2: case 13: edges.push_back({ top(), right() }); break;
								case 3: case 12: edges.push_back({ left(), right() }); break;
								case 4: case 11: edges.push_back({ right(), bottom() }); break;
								case 5: edges.push_back({ left(), top() }); edges.push_back({ right(), bottom() }); break;
								case 6: case 9: edges.push_back({ top(), bottom() }); break;
								case 7: case 8: edges.push_back({ left(), bottom() }); break;
								case 10: edges.push_back({ top(), right() }); edges.push_back({ left(), bottom() }); break;
							}
						}
					}
				}
				if (edges.size() <= maxSegments) return edges;
			}
		}

		struct Entry { Contour Edges; uint64_t LastUsed = 0; };
		std::map<std::tuple<uint64_t, uint64_t, uint64_t, bool>, Entry> m_Cache;

	public:
		void BeginFrame(uint64_t frame) {
			std::erase_if(m_Cache, [frame](const auto& pair) { return pair.second.LastUsed + 1 < frame; });
		}

		void Draw(const SpriteRendererComponent& sprite, const Transform2DComponent& transform,
			uint64_t frame, float pixel, Color core, Color halo) {
			const SpriteGeometry geometry = ResolveSpriteGeometry(sprite);
			const Contour* contour = nullptr;
			if (auto* tex = TextureManager::GetTexture(sprite.TextureHandle); tex && tex->IsValid()) {
				const Filter filter = sprite.FilterMode == Filter::Default ? tex->GetFilter() : sprite.FilterMode;
				const bool point = filter == Filter::Point || filter == Filter::Default;
				const auto key = std::make_tuple(uint64_t(sprite.TextureAssetId), tex->GetHandle(), ComputeSpriteGeometryKey(sprite), point);
				auto [it, inserted] = m_Cache.try_emplace(key);
				auto& entry = it->second;
				entry.LastUsed = frame;
				if (inserted) {
					auto image = tex->GetImageData();
					if (image && image->Pixels && image->Width > 0 && image->Height > 0) entry.Edges = Trace(*image, geometry.Uv, point);
				}
				if (!entry.Edges.empty()) contour = &entry.Edges;
			}
			// A procedural, transparent or still-loading texture has no readable silhouette.
			static const Contour quad{
				{{-.5f, -.5f}, {.5f, -.5f}}, {{.5f, -.5f}, {.5f, .5f}},
				{{.5f, .5f}, {-.5f, .5f}}, {{-.5f, .5f}, {-.5f, -.5f}}
			};
			const Vec2 center = transform.TransformPoint(geometry.PivotOffset);
			const Vec2 dx = transform.TransformVector({geometry.Size.x, 0}), dy = transform.TransformVector({0, geometry.Size.y});
			auto world = [&](Vec2 p) { return center + dx * p.x + dy * p.y; };
			auto draw = [&](Color color, float width) {
				Funke::Gizmo::SetColor(color);
				for (const auto& edge : contour ? *contour : quad)
					Funke::Gizmo::DrawThickLine(world(edge.A), world(edge.B), width * pixel);
			};
			draw(halo, 3.f);
			draw(core, 1.5f);
		}
	};
}
