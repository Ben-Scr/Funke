#include "pch.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/FontManager.hpp"

#include "Core/EngineModules.hpp"
#include "Core/Log.hpp"
#include "Core/PlatformDetection.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Text/FontGlyphRaster.hpp"
#include "Graphics/Text/GraphemeBreak.hpp"
#include "Graphics/Text/TextEncoding.hpp"
#include "Graphics/Text/TextShaping.hpp"
#include "Profiling/Profiler.hpp"
#include "Serialization/File.hpp"

#include <webgpu/webgpu_cpp.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#if FUNKE_WITH_TEXTSHAPING
#include <hb.h>
#include <hb-ot.h>
#include <hb-raster.h>
#include <SheenBidi/SheenBidi.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <cstring>
#include <map>
#include <thread>
#include <unordered_map>
#include <utility>

#if defined(FNK_PLATFORM_WEB)
#include <emscripten/emscripten.h>

EM_JS_DEPS(funke_font, "$UTF8ToString");

// The browser has no font files the engine can read, but its canvas draws every character the system's fonts have,
// color emoji included. These draw one grapheme into an offscreen 2D canvas and hand back its ink.
EM_JS(void, FunkeWeb_GlyphInit, (float* metrics), {
	if (!Module.funkeGlyphs) {
		const canvas = typeof OffscreenCanvas !== 'undefined' ? new OffscreenCanvas(64, 64) : document.createElement('canvas');
		const ctx = canvas.getContext('2d', { willReadFrequently: true });
		const family = '"Apple Color Emoji","Segoe UI Emoji","Noto Color Emoji","Segoe UI Symbol","Noto Sans Symbols 2","Noto Sans Symbols",sans-serif';
		ctx.font = '100px ' + family;
		const m = ctx.measureText('M');
		const ascent = m.fontBoundingBoxAscent || 80, descent = m.fontBoundingBoxDescent || 20;
		// Font files size glyphs by ascent + descent (stb's pixel height); canvas sizes them by the em.
		const scale = 100 / (ascent + descent);
		const draw = (text, size) => {
			ctx.font = size + 'px ' + family;
			const advance = ctx.measureText(text).width;
			const pad = Math.ceil(size * 0.5) + 2;
			const w = Math.ceil(advance) + pad * 2, h = Math.ceil(size * 1.7) + pad * 2;
			if (canvas.width < w || canvas.height < h) {
				canvas.width = Math.max(canvas.width, w);
				canvas.height = Math.max(canvas.height, h);
				ctx.font = size + 'px ' + family;
			}
			ctx.clearRect(0, 0, w, h);
			ctx.textBaseline = 'alphabetic';
			ctx.fillStyle = '#f0f';
			const baseline = pad + Math.ceil(size * 1.2);
			ctx.fillText(text, pad, baseline);
			return { data: ctx.getImageData(0, 0, w, h).data, w, h, pad, baseline, advance };
		};
		// What the browser draws for a character no font has; covered characters draw something else.
		const signature = (text) => {
			const r = draw(text, 32);
			let hash = 0, ink = 0;
			for (let i = 0; i < r.data.length; i += 4) {
				hash = (Math.imul(hash, 31) + r.data[i] + r.data[i + 1] * 3 + r.data[i + 2] * 7 + r.data[i + 3] * 11) >>> 0;
				if (r.data[i + 3]) ++ink;
			}
			return { hash, ink, advance: r.advance };
		};
		Module.funkeGlyphs = { draw, signature, scale, ascent: ascent / 100, descent: descent / 100, tofu: signature('͸'), last: null };
	}
	const g = Module.funkeGlyphs;
	HEAPF32[metrics >> 2] = g.ascent * g.scale;
	HEAPF32[(metrics >> 2) + 1] = g.descent * g.scale;
});

EM_JS(int, FunkeWeb_GlyphCovered, (uint32_t codepoint), {
	const g = Module.funkeGlyphs;
	const s = g.signature(String.fromCodePoint(codepoint));
	if (s.hash === g.tofu.hash && s.ink === g.tofu.ink) return 0;
	return s.ink > 0 || s.advance > 0 ? 1 : 0;
});

// Draws text at pixelSize and keeps its ink; returns the bytes FunkeWeb_GlyphCopy needs (0 without ink). info gets
// width, height, x and y offset of the ink from the pen on the baseline, advance and 1 for a color glyph.
EM_JS(int, FunkeWeb_GlyphDraw, (const char* text, int length, float pixelSize, float* info), {
	const g = Module.funkeGlyphs;
	const r = g.draw(UTF8ToString(text, length), pixelSize * g.scale);
	let x0 = r.w, y0 = r.h, x1 = -1, y1 = -1, mono = true;
	for (let y = 0; y < r.h; ++y) {
		for (let x = 0; x < r.w; ++x) {
			const i = (y * r.w + x) * 4, a = r.data[i + 3];
			if (!a) continue;
			if (x < x0) x0 = x;
			if (x > x1) x1 = x;
			if (y < y0) y0 = y;
			if (y > y1) y1 = y;
			// A plain glyph comes back in the fill color; anything else is a color glyph.
			if (a > 16 && (Math.abs(r.data[i] - 255) > 12 || r.data[i + 1] > 12 || Math.abs(r.data[i + 2] - 255) > 12)) mono = false;
		}
	}
	const out = info >> 2;
	HEAPF32[out + 4] = r.advance;
	if (x1 < 0) {
		HEAPF32[out] = HEAPF32[out + 1] = HEAPF32[out + 2] = HEAPF32[out + 3] = HEAPF32[out + 5] = 0;
		g.last = null;
		return 0;
	}
	const w = x1 - x0 + 1, h = y1 - y0 + 1, bpp = mono ? 1 : 4;
	const pixels = new Uint8Array(w * h * bpp);
	for (let y = 0; y < h; ++y) {
		for (let x = 0; x < w; ++x) {
			const i = ((y0 + y) * r.w + x0 + x) * 4, o = (y * w + x) * bpp, a = r.data[i + 3];
			if (mono) { pixels[o] = a; continue; }
			// Canvas pixels are straight alpha; the atlas wants premultiplied colors.
			pixels[o] = Math.round(r.data[i] * a / 255);
			pixels[o + 1] = Math.round(r.data[i + 1] * a / 255);
			pixels[o + 2] = Math.round(r.data[i + 2] * a / 255);
			pixels[o + 3] = a;
		}
	}
	HEAPF32[out] = w;
	HEAPF32[out + 1] = h;
	HEAPF32[out + 2] = x0 - r.pad;
	HEAPF32[out + 3] = y0 - r.baseline;
	HEAPF32[out + 5] = mono ? 0 : 1;
	g.last = pixels;
	return pixels.length;
});

EM_JS(void, FunkeWeb_GlyphCopy, (uint8_t* destination), {
	const g = Module.funkeGlyphs;
	if (g.last) HEAPU8.set(g.last, destination);
	g.last = null;
});
#endif

namespace Funke {

	struct FontPreparedData {
		std::vector<uint8_t> Bitmap;
		std::vector<stbtt_packedchar> Packed;
		std::vector<uint8_t> StbFontInfoStorage;
		std::shared_ptr<const std::vector<uint8_t>> TtfBuffer;
		std::string Filepath;
		int AtlasSide = 0;
		float PixelSize = 0.0f;
		float Ascent = 0.0f;
		float Descent = 0.0f;
		float LineHeight = 0.0f;
		float StbScale = 0.0f;
		std::vector<int16_t> AsciiKerning;
		std::vector<int> GlyphIndices;
		bool HasKerning = false;
		bool Ok = false;
	};

	namespace {
		// Default-ignorable characters that continue a grapheme cluster (CGJ, ZWNJ, ZWJ, variation selectors, tags):
		// HarfBuzz hides them, so any font's run can take them.
		bool IsInvisibleJoiner(uint32_t codepoint) {
			return codepoint == 0x034F || (codepoint >= 0x180B && codepoint <= 0x180F) || codepoint == 0x200C
				|| codepoint == 0x200D || (codepoint >= 0xFE00 && codepoint <= 0xFE0F) || (codepoint >= 0xE0020 && codepoint <= 0xE007F)
				|| (codepoint >= 0xE0100 && codepoint <= 0xE01EF);
		}

		struct CodepointRange { uint32_t First; uint32_t Last; };
		constexpr CodepointRange k_BakedRanges[] = {
			{ 32,  126 },  // ASCII printable
			{ 160, 255 },  // Latin-1 supplement
		};
		constexpr int k_CodepointRangeCount =
			static_cast<int>(sizeof(k_BakedRanges) / sizeof(k_BakedRanges[0]));

		constexpr int ComputeBakedCodepointCount() {
			int total = 0;
			for (const auto& r : k_BakedRanges) total += int(r.Last - r.First + 1);
			return total;
		}
		constexpr int k_CodepointCount = ComputeBakedCodepointCount();

		constexpr bool IsBakedCodepoint(uint32_t cp) {
			for (const auto& r : k_BakedRanges)
				if (cp >= r.First && cp <= r.Last) return true;
			return false;
		}
		static_assert(k_BakedRanges[k_CodepointRangeCount - 1].Last < Font::k_GlyphTableSize,
			"Baked ranges must fit the direct glyph table");

		constexpr uint32_t k_KernFirst = 32;
		constexpr uint32_t k_KernLast  = 126;
		constexpr uint32_t k_KernSpan  = k_KernLast - k_KernFirst + 1;

		constexpr int k_AtlasInitialSide = 256;
		constexpr int k_AtlasMaxSide     = 4096;
		constexpr size_t k_MaxUnicodeCachedGlyphs = 65536;

		// ── Pool ────────────────────────────────────────────────────────────
		struct GpuFontAtlas {
			wgpu::Texture     Texture;
			wgpu::TextureView View;
		};
		std::unordered_map<unsigned, GpuFontAtlas> g_Atlases;
		unsigned g_NextAtlasId = 1;

		unsigned RegisterAtlas(GpuFontAtlas&& atlas) {
			unsigned id = g_NextAtlasId++;
			if (id == 0) id = g_NextAtlasId++;
			g_Atlases.emplace(id, std::move(atlas));
			WebGPUBackend::BumpTextureRevision();
			return id;
		}
		void DeregisterAtlas(unsigned id) {
			if (id == 0) return;
			g_Atlases.erase(id);
			WebGPUBackend::BumpTextureRevision();
		}
		GpuFontAtlas* TryLookupAtlas(unsigned id) {
			if (id == 0) return nullptr;
			auto it = g_Atlases.find(id);
			return (it == g_Atlases.end()) ? nullptr : &it->second;
		}

		using CpuBakeResult = FontPreparedData;

		// Pairs are bounded by k_KernSpan² GPOS lookups, cheap next to rasterizing the atlas.
		void BakeKerning(const stbtt_fontinfo* font, CpuBakeResult& out) {
			out.GlyphIndices.assign(Font::k_GlyphTableSize, 0);
			for (uint32_t cp = 0; cp < Font::k_GlyphTableSize; ++cp)
				out.GlyphIndices[cp] = stbtt_FindGlyphIndex(font, int(cp));

			out.HasKerning = font->kern != 0 || font->gpos != 0;
			out.AsciiKerning.clear();
			if (!out.HasKerning) return;

			out.AsciiKerning.assign(size_t(k_KernSpan) * k_KernSpan, 0);
			bool any = false;
			for (uint32_t a = 0; a < k_KernSpan; ++a) {
				const int ga = out.GlyphIndices[k_KernFirst + a];
				for (uint32_t b = 0; b < k_KernSpan; ++b) {
					const int kern = stbtt_GetGlyphKernAdvance(font, ga, out.GlyphIndices[k_KernFirst + b]);
					out.AsciiKerning[size_t(a) * k_KernSpan + b] = static_cast<int16_t>(kern);
					any |= kern != 0;
				}
			}
			if (!any) out.AsciiKerning.clear();
		}

		// CPU rasterization shared between the synchronous BakeAtlas path and
		// the async worker. Touches no engine state — pure stbtt work against
		// the provided TTF buffer. Fills `out` on success.
		bool RasterizeAtlasCpu(const std::vector<uint8_t>& ttfBuffer,
			float pixelSize, CpuBakeResult& out)
		{
			if (ttfBuffer.size() < 12 || !std::isfinite(pixelSize) || pixelSize <= 0.0f || pixelSize > k_AtlasMaxSide) return false;

			out.StbFontInfoStorage.assign(sizeof(stbtt_fontinfo), 0);
			stbtt_fontinfo* font = reinterpret_cast<stbtt_fontinfo*>(out.StbFontInfoStorage.data());
			if (!stbtt_InitFont(font, ttfBuffer.data(),
				stbtt_GetFontOffsetForIndex(ttfBuffer.data(), 0)))
			{
				return false;
			}

			const float scale = stbtt_ScaleForPixelHeight(font, pixelSize);
			int ascent = 0, descent = 0, lineGap = 0;
			stbtt_GetFontVMetrics(font, &ascent, &descent, &lineGap);
			out.StbScale   = scale;
			out.PixelSize  = pixelSize;
			out.Ascent     = ascent * scale;
			out.Descent    = descent * scale;
			out.LineHeight = (ascent - descent + lineGap) * scale;
			BakeKerning(font, out);

			out.Packed.assign(k_CodepointCount, stbtt_packedchar{});

			// Two-tier bake: 2× oversample at sizes ≤ 48 px for sharper text,
			// 1× otherwise. Same ladder as the synchronous path.
			constexpr float k_OversampleSkipThresholdPx = 48.0f;
			const int firstOversample = pixelSize > k_OversampleSkipThresholdPx ? 1 : 2;
			for (int oversample = firstOversample; oversample >= 1; --oversample) {
				int side = k_AtlasInitialSide;
				while (side <= k_AtlasMaxSide) {
					out.Bitmap.assign(static_cast<size_t>(side) * static_cast<size_t>(side), 0);
					stbtt_pack_context pctx{};
					if (!stbtt_PackBegin(&pctx, out.Bitmap.data(), side, side, 0, 1, nullptr)) break;
					stbtt_PackSetOversampling(&pctx, oversample, oversample);

					stbtt_pack_range packRanges[k_CodepointRangeCount]{};
					int cumulative = 0;
					for (int r = 0; r < k_CodepointRangeCount; ++r) {
						const auto& cr = k_BakedRanges[r];
						const int count = int(cr.Last - cr.First + 1);
						packRanges[r].font_size = pixelSize;
						packRanges[r].first_unicode_codepoint_in_range = int(cr.First);
						packRanges[r].array_of_unicode_codepoints = nullptr;
						packRanges[r].num_chars = count;
						packRanges[r].chardata_for_range = out.Packed.data() + cumulative;
						cumulative += count;
					}
					const int packResult = stbtt_PackFontRanges(&pctx, ttfBuffer.data(), 0,
						packRanges, k_CodepointRangeCount);
					stbtt_PackEnd(&pctx);

					if (packResult) {
						out.AtlasSide = side;
						out.Ok = true;
						return true;
					}
					side *= 2;
				}
			}
			return false;
		}
	}

	struct FontAsyncBakeState {
		std::thread                       Worker;
		std::shared_ptr<CpuBakeResult>    Result;
		std::atomic<bool>                 Ready{ false };
	};

	struct FontUnicodeCache {
		struct Page {
			unsigned Atlas = 0;
			FontRaster::AtlasShelf Shelf;
			// RGBA page for color glyphs; others are R8 coverage.
			bool Color = false;
		};
		std::unordered_map<uint32_t, GlyphMetrics> Glyphs;
		// Glyphs shaping asked for by index (ligatures, contextual forms, marks) that have no codepoint of their own.
		std::unordered_map<uint32_t, GlyphMetrics> GlyphsByIndex;
		std::vector<Page> Pages;
		size_t Bytes = 0;
		// Font::GetOutline: grown glyphs by source font, glyph, size and radius.
		std::map<std::tuple<const void*, uint32_t, float, float>, GlyphMetrics> Outlines;
		uint64_t FallbackRevision = 0;
		bool AtCapacity = false;
		FontGlyphCacheStats Stats;
		// Web: the font is the browser's own text drawing (Font::LoadBrowserGlyphs). Glyph keys are codepoints; keys
		// past U+10FFFF are multi-codepoint graphemes (ZWJ sequences, flags), drawn whole.
		bool Browser = false;
		std::unordered_map<uint32_t, bool> Covered;
		std::unordered_map<std::string, uint32_t> ClusterIds;
		std::vector<std::string> ClusterTexts;

		~FontUnicodeCache() {
			for (const Page& page : Pages) DeregisterAtlas(page.Atlas);
		}
	};

	namespace {
		bool InitRasterFont(std::span<const uint8_t> bytes, float pixelSize, stbtt_fontinfo& font) {
			if (bytes.size() < 12 || !std::isfinite(pixelSize) || pixelSize <= 0.0f || pixelSize > k_AtlasMaxSide) return false;
			const int offset = stbtt_GetFontOffsetForIndex(bytes.data(), 0);
			return offset >= 0 && static_cast<size_t>(offset) < bytes.size() && stbtt_InitFont(&font, bytes.data(), offset);
		}

		bool RasterizeLoadedGlyph(const stbtt_fontinfo& font, float pixelSize, int glyph, FontRaster::Glyph& out) {
			const float scale = stbtt_ScaleForPixelHeight(&font, pixelSize);
			int advance = 0;
			stbtt_GetGlyphHMetrics(&font, glyph, &advance, nullptr);
			out.Metrics.XAdvance = advance * scale;
			int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
			stbtt_GetGlyphBitmapBox(&font, glyph, scale, scale, &x0, &y0, &x1, &y1);
			out.Width = x1 - x0;
			out.Height = y1 - y0;
			if (out.Width < 0 || out.Height < 0 || out.Width > k_AtlasMaxSide - 2 || out.Height > k_AtlasMaxSide - 2) return false;
			out.Metrics.Width = static_cast<float>(out.Width);
			out.Metrics.Height = static_cast<float>(out.Height);
			out.Metrics.XOffset = static_cast<float>(x0);
			out.Metrics.YOffset = static_cast<float>(y0);
			if (out.Width != 0 && out.Height != 0) {
				out.Bitmap.resize(static_cast<size_t>(out.Width) * out.Height);
				stbtt_MakeGlyphBitmap(&font, out.Bitmap.data(), out.Width, out.Height, out.Width, scale, scale, glyph);
			}
			return true;
		}
	}

	void FontRaster::Grow(std::span<const uint8_t> coverage, int width, int height, float radius, std::vector<uint8_t>& out) {
		out.assign(static_cast<size_t>(std::max(width, 0)) * std::max(height, 0), 0);
		if (width <= 0 || height <= 0 || coverage.size() < out.size()) return;
		// Exact squared distances (Felzenszwalb & Huttenlocher). An edge pixel's coverage tells how far the edge reaches
		// past its center, so the shape is measured at four coverage levels instead of one hard threshold.
		constexpr float k_Far = 1e12f;
		const size_t longest = static_cast<size_t>(std::max(width, height));
		std::vector<float> grid(out.size()), line(longest), cuts(longest + 1);
		std::vector<int> sites(longest);
		auto sweep = [&](float* cells, int count, int stride) {
			for (int i = 0; i < count; ++i) line[i] = cells[static_cast<size_t>(i) * stride];
			int last = -1;
			for (int i = 0; i < count; ++i) {
				if (line[i] >= k_Far) continue;
				float cut = -k_Far;
				while (last >= 0) {
					const int site = sites[last];
					cut = ((line[i] + float(i) * i) - (line[site] + float(site) * site)) / (2.0f * (i - site));
					if (cut > cuts[last]) break;
					--last;
				}
				if (last < 0) cut = -k_Far;
				sites[++last] = i;
				cuts[last] = cut;
			}
			if (last < 0) return;
			int k = 0;
			for (int i = 0; i < count; ++i) {
				while (k < last && cuts[k + 1] < i) ++k;
				const float d = float(i - sites[k]);
				cells[static_cast<size_t>(i) * stride] = d * d + line[sites[k]];
			}
		};
		for (const int level : { 32, 96, 160, 224 }) {
			for (size_t i = 0; i < grid.size(); ++i) grid[i] = coverage[i] >= level ? 0.0f : k_Far;
			for (int x = 0; x < width; ++x) sweep(grid.data() + x, height, width);
			for (int y = 0; y < height; ++y) sweep(grid.data() + static_cast<size_t>(y) * width, width, 1);
			const float reach = radius + (level == 224 ? 1.0f : float(level + 32) / 255.0f);
			for (size_t i = 0; i < grid.size(); ++i) {
				if (grid[i] >= k_Far) continue;
				const float value = std::clamp(reach - std::sqrt(grid[i]), 0.0f, 1.0f);
				out[i] = std::max(out[i], static_cast<uint8_t>(value * 255.0f + 0.5f));
			}
		}
	}

	bool FontRaster::RasterizeGlyphIndex(std::span<const uint8_t> bytes, float pixelSize, uint32_t glyphIndex, Glyph& out) {
		out = {};
		stbtt_fontinfo font{};
		if (!InitRasterFont(bytes, pixelSize, font) || glyphIndex >= static_cast<uint32_t>(font.numGlyphs)) return false;
		return RasterizeLoadedGlyph(font, pixelSize, static_cast<int>(glyphIndex), out);
	}

	bool FontRaster::Rasterize(std::span<const uint8_t> bytes, float pixelSize, uint32_t codepoint, Glyph& out) {
		out = {};
		stbtt_fontinfo font{};
		if (!InitRasterFont(bytes, pixelSize, font)) return false;
		if (!TextEncoding::IsScalar(codepoint)) codepoint = TextEncoding::k_ReplacementCodepoint;
		int glyph = stbtt_FindGlyphIndex(&font, static_cast<int>(codepoint));
		if (glyph == 0) {
			codepoint = TextEncoding::k_ReplacementCodepoint;
			glyph = stbtt_FindGlyphIndex(&font, static_cast<int>(codepoint));
			if (glyph == 0) {
				codepoint = '?';
				glyph = stbtt_FindGlyphIndex(&font, static_cast<int>(codepoint));
			}
		}
		out.Codepoint = codepoint;
		return RasterizeLoadedGlyph(font, pixelSize, glyph, out);
	}

	namespace WebGPUBackend {
		wgpu::TextureView LookupFontAtlas(unsigned atlasId) {
			GpuFontAtlas* slot = TryLookupAtlas(atlasId);
			return slot ? slot->View : wgpu::TextureView{};
		}
	}

	Font::Font() = default;

	Font::~Font() {
		Cleanup();
	}

	Font::Font(Font&& other) noexcept
		: m_TtfBuffer(std::move(other.m_TtfBuffer))
		, m_Glyphs(std::move(other.m_Glyphs))
		, m_AsciiKerning(std::move(other.m_AsciiKerning))
		, m_GlyphIndices(std::move(other.m_GlyphIndices))
		, m_HasKerning(other.m_HasKerning)
		, m_AtlasTexture(other.m_AtlasTexture)
		, m_AtlasWidth(other.m_AtlasWidth)
		, m_AtlasHeight(other.m_AtlasHeight)
		, m_PixelSize(other.m_PixelSize)
		, m_Ascent(other.m_Ascent)
		, m_Descent(other.m_Descent)
		, m_LineHeight(other.m_LineHeight)
		, m_StbScale(other.m_StbScale)
		, m_StbFontInfoStorage(std::move(other.m_StbFontInfoStorage))
		, m_Filepath(std::move(other.m_Filepath))
		, m_AsyncBake(std::move(other.m_AsyncBake))
		, m_UnicodeCache(std::move(other.m_UnicodeCache))
		, m_OutlineCache(std::move(other.m_OutlineCache))
		, m_Shaping(std::move(other.m_Shaping))
	{
		other.m_AtlasTexture = 0;
		other.m_AtlasWidth = 0;
		other.m_AtlasHeight = 0;
		other.m_PixelSize = 0.0f;
		other.m_Ascent = 0.0f;
		other.m_Descent = 0.0f;
		other.m_LineHeight = 0.0f;
		other.m_StbScale = 0.0f;
		other.m_HasKerning = false;
	}

	Font& Font::operator=(Font&& other) noexcept {
		if (this == &other) return *this;
		Cleanup();
		m_TtfBuffer = std::move(other.m_TtfBuffer);
		m_Glyphs = std::move(other.m_Glyphs);
		m_AsciiKerning = std::move(other.m_AsciiKerning);
		m_GlyphIndices = std::move(other.m_GlyphIndices);
		m_HasKerning = other.m_HasKerning;
		other.m_HasKerning = false;
		m_AtlasTexture = other.m_AtlasTexture;
		m_AtlasWidth = other.m_AtlasWidth;
		m_AtlasHeight = other.m_AtlasHeight;
		m_PixelSize = other.m_PixelSize;
		m_Ascent = other.m_Ascent;
		m_Descent = other.m_Descent;
		m_LineHeight = other.m_LineHeight;
		m_StbScale = other.m_StbScale;
		m_StbFontInfoStorage = std::move(other.m_StbFontInfoStorage);
		m_Filepath = std::move(other.m_Filepath);
		m_AsyncBake = std::move(other.m_AsyncBake);
		m_UnicodeCache = std::move(other.m_UnicodeCache);
		m_OutlineCache = std::move(other.m_OutlineCache);
		m_Shaping = std::move(other.m_Shaping);
		other.m_AtlasTexture = 0;
		other.m_AtlasWidth = 0;
		other.m_AtlasHeight = 0;
		other.m_PixelSize = 0.0f;
		other.m_Ascent = 0.0f;
		other.m_Descent = 0.0f;
		other.m_LineHeight = 0.0f;
		other.m_StbScale = 0.0f;
		return *this;
	}

	bool Font::LoadFromFile(const std::string& path, float pixelSize) {
		if (path.empty() || pixelSize <= 0.0f) return false;
		Cleanup();
		if (!File::Exists(path)) {
			FNK_CORE_ERROR_TAG("Font", "TTF not found: {}", path);
			return false;
		}
		std::vector<uint8_t> bytes = File::ReadAllBytes(path);
		if (bytes.empty()) {
			FNK_CORE_ERROR_TAG("Font", "TTF empty / unreadable: {}", path);
			return false;
		}
		m_TtfBuffer = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
		m_Filepath = path;
		return BakeAtlas(pixelSize);
	}

	bool Font::LoadFromBuffer(const std::string& sourcePath,
		std::shared_ptr<const std::vector<uint8_t>> ttfBuffer, float pixelSize)
	{
		if (!ttfBuffer || ttfBuffer->empty() || pixelSize <= 0.0f) return false;
		Cleanup();
		m_TtfBuffer = std::move(ttfBuffer);
		m_Filepath = sourcePath;
		return BakeAtlas(pixelSize);
	}

	std::shared_ptr<const FontPreparedData> Font::PrepareFromFile(const std::string& path, float pixelSize) {
		if (path.empty() || !std::isfinite(pixelSize) || pixelSize <= 0.0f || pixelSize > k_AtlasMaxSide) return nullptr;
		auto result = std::make_shared<FontPreparedData>();
		result->Filepath = path;
		result->TtfBuffer = std::make_shared<const std::vector<uint8_t>>(File::ReadAllBytes(path));
		if (!RasterizeAtlasCpu(*result->TtfBuffer, pixelSize, *result)) return nullptr;
		return result;
	}

	float Font::GetPreparedPixelSize(const std::shared_ptr<const FontPreparedData>& prepared) {
		return prepared && prepared->Ok ? prepared->PixelSize : 0.0f;
	}

	namespace {
		// Coverage atlases are R8; color glyph pages (emoji) are RGBA8 with premultiplied colors.
		bool PublishAtlasGpu(const CpuBakeResult& result,
			unsigned& outAtlasTexture, int& outAtlasSide, bool rgba = false)
		{
			const auto format = rgba ? wgpu::TextureFormat::RGBA8Unorm : wgpu::TextureFormat::R8Unorm;
			const uint32_t texelBytes = rgba ? 4u : 1u;
			if (!result.Ok) return false;

			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue  queue  = WebGPUBackend::GetQueue();
			if (!device || !queue) {
				FNK_CORE_ERROR_TAG("Font", "Device / queue unavailable while publishing atlas: {}",
					result.Filepath);
				return false;
			}

			// Upload as R8Unorm (single-channel coverage). Power-of-two atlas
			// sides ≥ 256 already satisfy WebGPU's COPY_BYTES_PER_ROW_ALIGNMENT
			// (256-byte) requirement, so bytesPerRow = AtlasSide is valid as-is.
			wgpu::TextureDescriptor texDesc{};
			texDesc.dimension       = wgpu::TextureDimension::e2D;
			texDesc.size            = { static_cast<uint32_t>(result.AtlasSide),
			                            static_cast<uint32_t>(result.AtlasSide), 1 };
			texDesc.format          = format;
			texDesc.usage           = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
			texDesc.mipLevelCount   = 1;
			texDesc.sampleCount     = 1;
			texDesc.viewFormatCount = 0;
			texDesc.label           = "font-atlas";

			wgpu::Texture texture = device.CreateTexture(&texDesc);
			if (!texture) {
				FNK_CORE_ERROR_TAG("Font", "CreateTexture failed for atlas: {}", result.Filepath);
				return false;
			}

			// Dawn renamed these structs mid-2025: ImageCopyTexture ->
			// TexelCopyTextureInfo, TextureDataLayout -> TexelCopyBufferLayout.
			wgpu::TexelCopyTextureInfo dst{};
			dst.texture  = texture;
			dst.mipLevel = 0;
			dst.origin   = { 0, 0, 0 };
			dst.aspect   = wgpu::TextureAspect::All;

			wgpu::TexelCopyBufferLayout layout{};
			layout.offset       = 0;
			layout.bytesPerRow  = static_cast<uint32_t>(result.AtlasSide) * texelBytes;
			layout.rowsPerImage = static_cast<uint32_t>(result.AtlasSide);

			wgpu::Extent3D writeSize{ static_cast<uint32_t>(result.AtlasSide),
			                          static_cast<uint32_t>(result.AtlasSide), 1 };
			const size_t byteCount = static_cast<size_t>(result.AtlasSide)
				* static_cast<size_t>(result.AtlasSide) * texelBytes;

			WebGPUBackend::WriteTexture(dst, result.Bitmap.data(), byteCount, layout, writeSize);
			FUNKE_PROFILE_VALUE("GPU.TextureUploadBytes", float(byteCount));
			FUNKE_PROFILE_VALUE("Text.AtlasUploadBytes", float(byteCount));

			wgpu::TextureViewDescriptor viewDesc{};
			viewDesc.format          = format;
			viewDesc.dimension       = wgpu::TextureViewDimension::e2D;
			viewDesc.mipLevelCount   = 1;
			viewDesc.arrayLayerCount = 1;
			viewDesc.aspect          = wgpu::TextureAspect::All;
			wgpu::TextureView view   = texture.CreateView(&viewDesc);
			if (!view) {
				FNK_CORE_ERROR_TAG("Font", "Atlas view creation failed: {}", result.Filepath);
				return false;
			}

			GpuFontAtlas atlas;
			atlas.Texture = std::move(texture);
			atlas.View    = std::move(view);
			outAtlasTexture = RegisterAtlas(std::move(atlas));
			outAtlasSide    = result.AtlasSide;
			return true;
		}

		// Translate stb's packed[] table into a Font's glyph table. Shared
		// between the sync and async publish paths.
		void PopulateGlyphTable(const std::vector<stbtt_packedchar>& packed,
			int atlasSide, unsigned atlasTexture, std::vector<GlyphMetrics>& outGlyphs)
		{
			outGlyphs.assign(Font::k_GlyphTableSize, GlyphMetrics{});
			int packedIndex = 0;
			for (int r = 0; r < k_CodepointRangeCount; ++r) {
				const auto& cr = k_BakedRanges[r];
				const int count = int(cr.Last - cr.First + 1);
				for (int i = 0; i < count; ++i) {
					const stbtt_packedchar& pc = packed[packedIndex++];
					GlyphMetrics m;
					m.U0 = float(pc.x0) / float(atlasSide);
					m.V0 = float(pc.y0) / float(atlasSide);
					m.U1 = float(pc.x1) / float(atlasSide);
					m.V1 = float(pc.y1) / float(atlasSide);
					m.Width    = pc.xoff2 - pc.xoff;
					m.Height   = pc.yoff2 - pc.yoff;
					m.XOffset  = pc.xoff;
					m.YOffset  = pc.yoff;
					m.XAdvance = pc.xadvance;
					m.AtlasTexture = atlasTexture;
					outGlyphs[cr.First + uint32_t(i)] = m;
				}
			}
		}
	}

	namespace {
		void NoteGlyphSource(GlyphMetrics& glyph, const std::vector<uint8_t>* bytes, uint32_t index, float pixelSize) {
			glyph.FontBytes = bytes;
			glyph.GlyphIndex = index;
			glyph.RasterSize = pixelSize;
		}
		void NoteGlyphSources(const std::vector<int>& indices, const std::vector<uint8_t>* bytes, float pixelSize, std::vector<GlyphMetrics>& glyphs) {
			for (size_t cp = 0; cp < glyphs.size() && cp < indices.size(); ++cp)
				NoteGlyphSource(glyphs[cp], bytes, static_cast<uint32_t>(std::max(indices[cp], 0)), pixelSize);
		}

		constexpr size_t k_MaxUnicodeAtlasBytes = 16 * 1024 * 1024;

		// Places a rasterized glyph on a lazy atlas page and fills its UVs and page. False when the cache is full or the
		// upload fails; glyphs without ink (spaces) need no page.
		bool UploadToUnicodeCache(FontUnicodeCache& cache, FontRaster::Glyph& glyph, const std::string& filepath, float pixelSize) {
			if (glyph.Bitmap.empty()) return true;
			// Includes atlas allocation, row padding and CPU submission, even on early failure.
			struct UploadTimer {
				double& Total;
				std::chrono::steady_clock::time_point Start = std::chrono::steady_clock::now();
				~UploadTimer() {
					const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - Start).count();
					Total += ms;
					FUNKE_PROFILE_VALUE("Text.GlyphUpload", float(ms));
				}
			} uploadTimer{ cache.Stats.UploadSubmissionMs };
			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue queue = WebGPUBackend::GetQueue();
			if (!device || !queue) return false;
			FontUnicodeCache::Page* page = nullptr;
			int x = 0, y = 0;
			const size_t texelBytes = glyph.Color ? 4 : 1;
			for (auto& candidate : cache.Pages) {
				if (candidate.Color == glyph.Color && candidate.Shelf.Place(glyph.Width, glyph.Height, x, y)) {
					page = &candidate;
					break;
				}
			}
			if (!page) {
				int side = 512;
				while (side < glyph.Width + 2 || side < glyph.Height + 2) side *= 2;
				const size_t bytes = static_cast<size_t>(side) * side * texelBytes;
				if (bytes > k_MaxUnicodeAtlasBytes - cache.Bytes) {
					cache.AtCapacity = true;
					FNK_CORE_WARN_TAG("Font", "Unicode atlas capacity reached for {} at {}px", filepath, pixelSize);
					return false;
				}
				CpuBakeResult blank;
				blank.Ok = true;
				blank.Filepath = filepath;
				blank.AtlasSide = side;
				blank.Bitmap.assign(bytes, 0);
				unsigned atlas = 0;
				int publishedSide = 0;
				if (!PublishAtlasGpu(blank, atlas, publishedSide, glyph.Color)) return false;
				cache.Pages.push_back({ atlas, FontRaster::AtlasShelf(publishedSide), glyph.Color });
				cache.Bytes += bytes;
				cache.Stats.UploadedBytes += bytes;
				page = &cache.Pages.back();
				if (!page->Shelf.Place(glyph.Width, glyph.Height, x, y)) return false;
			}
			auto* atlas = TryLookupAtlas(page->Atlas);
			if (!atlas) return false;
			const int rowBytes = glyph.Width * static_cast<int>(texelBytes);
			const int pitch = (rowBytes + 255) & ~255;
			std::vector<uint8_t> upload(static_cast<size_t>(pitch) * glyph.Height, 0);
			for (int row = 0; row < glyph.Height; ++row) {
				std::memcpy(upload.data() + static_cast<size_t>(row) * pitch,
					glyph.Bitmap.data() + static_cast<size_t>(row) * rowBytes, rowBytes);
			}
			wgpu::TexelCopyTextureInfo destination{};
			destination.texture = atlas->Texture;
			destination.origin = { static_cast<uint32_t>(x), static_cast<uint32_t>(y), 0 };
			wgpu::TexelCopyBufferLayout layout{};
			layout.bytesPerRow = static_cast<uint32_t>(pitch);
			layout.rowsPerImage = static_cast<uint32_t>(glyph.Height);
			wgpu::Extent3D size{ static_cast<uint32_t>(glyph.Width), static_cast<uint32_t>(glyph.Height), 1 };
			WebGPUBackend::WriteTexture(destination, upload.data(), upload.size(), layout, size);
			++cache.Stats.UploadedGlyphs;
			cache.Stats.UploadedBytes += upload.size();
			FUNKE_PROFILE_VALUE("GPU.TextureUploadBytes", float(upload.size()));
			FUNKE_PROFILE_VALUE("Text.AtlasUploadBytes", float(upload.size()));
			FUNKE_PROFILE_VALUE("Text.GlyphsUploaded", 1.0f);
			const float side = static_cast<float>(page->Shelf.GetSide());
			glyph.Metrics.U0 = x / side;
			glyph.Metrics.V0 = y / side;
			glyph.Metrics.U1 = (x + glyph.Width) / side;
			glyph.Metrics.V1 = (y + glyph.Height) / side;
			glyph.Metrics.AtlasTexture = page->Atlas;
			glyph.Metrics.Color = glyph.Color;
			return true;
		}

		bool BrowserCovers(FontUnicodeCache& cache, uint32_t codepoint) {
			if (!TextEncoding::IsScalar(codepoint) || codepoint < 32 || (codepoint >= 127 && codepoint < 160)) return false;
			// Joiners and variation selectors draw nothing but must stay with the emoji they belong to.
			if (IsInvisibleJoiner(codepoint)) return true;
#if defined(FNK_PLATFORM_WEB)
			const auto [entry, added] = cache.Covered.try_emplace(codepoint, false);
			if (added) entry->second = FunkeWeb_GlyphCovered(codepoint) != 0;
			return entry->second;
#else
			(void)cache;
			return false;
#endif
		}

		// The glyph the browser draws for text (one grapheme), cached under key.
		const GlyphMetrics* BrowserGlyph(FontUnicodeCache& cache, uint32_t key, std::string_view text, float pixelSize,
			const std::string& filepath) {
			if (const auto found = cache.Glyphs.find(key); found != cache.Glyphs.end()) return &found->second;
			if (cache.AtCapacity || cache.Glyphs.size() >= k_MaxUnicodeCachedGlyphs) return nullptr;
#if defined(FNK_PLATFORM_WEB)
			const auto rasterStart = std::chrono::steady_clock::now();
			FontRaster::Glyph glyph;
			float info[6]{};
			const int bytes = FunkeWeb_GlyphDraw(text.data(), static_cast<int>(text.size()), pixelSize, info);
			glyph.Width = static_cast<int>(info[0]);
			glyph.Height = static_cast<int>(info[1]);
			glyph.Color = info[5] != 0.0f;
			if (bytes > 0) {
				glyph.Bitmap.resize(static_cast<size_t>(bytes));
				FunkeWeb_GlyphCopy(glyph.Bitmap.data());
			}
			glyph.Metrics.Width = info[0];
			glyph.Metrics.Height = info[1];
			glyph.Metrics.XOffset = info[2];
			glyph.Metrics.YOffset = info[3];
			glyph.Metrics.XAdvance = info[4];
			++cache.Stats.RasterizationAttempts;
			const double rasterMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rasterStart).count();
			cache.Stats.RasterizationMs += rasterMs;
			FUNKE_PROFILE_VALUE("Text.GlyphRaster", float(rasterMs));
			if (glyph.Width > k_AtlasMaxSide - 2 || glyph.Height > k_AtlasMaxSide - 2
				|| !UploadToUnicodeCache(cache, glyph, filepath, pixelSize)) return nullptr;
			return &cache.Glyphs.emplace(key, glyph.Metrics).first->second;
#else
			(void)text; (void)pixelSize; (void)filepath;
			return nullptr;
#endif
		}

		// Shaped results kept per font; text is re-shaped once this many strings have been seen since the last clear.
		constexpr size_t k_MaxShapeCacheEntries = 512;

		struct StringHash {
			using is_transparent = void;
			size_t operator()(std::string_view text) const { return std::hash<std::string_view>{}(text); }
		};
	}

	struct FontShaping {
		// The blob reads these bytes in place; holding them keeps that valid even if the Font drops its buffer first.
		std::shared_ptr<const std::vector<uint8_t>> Bytes;
#if FUNKE_WITH_TEXTSHAPING
		hb_blob_t* Blob = nullptr;
		hb_face_t* Face = nullptr;
		// Default scale (units per em): positions come back in font units and are scaled like stb's metrics.
		hb_font_t* HbFont = nullptr;
		hb_buffer_t* Buffer = nullptr;
		bool HasFace() const { return HbFont != nullptr; }
#else
		bool HasFace() const { return false; }
#endif
		// One cache per TextDirection: the same string shapes differently under another base direction.
		std::array<std::unordered_map<std::string, ShapedText, StringHash, std::equal_to<>>, 3> Caches;
		uint64_t FallbackRevision = 0;
		// Fallback fonts' glyphs scaled to this font's size, by (fallback font, glyph index).
		std::map<std::pair<const Font*, uint32_t>, GlyphMetrics> FallbackGlyphs;
		// Glyph index -> codepoint of the initial atlas, so shaped glyphs reuse its entries.
		std::unordered_map<uint32_t, uint32_t> BakedByGlyph;
		bool BakedMapBuilt = false;
#if FUNKE_WITH_TEXTSHAPING
		// Color glyph tables (COLR) and the painter that turns them into RGBA images; created on first color glyph.
		int HasColor = -1;
		hb_raster_paint_t* Painter = nullptr;
#endif

		FontShaping() = default;
		FontShaping(const FontShaping&) = delete;
		FontShaping& operator=(const FontShaping&) = delete;
		~FontShaping() {
#if FUNKE_WITH_TEXTSHAPING
			if (Painter) hb_raster_paint_destroy(Painter);
			if (Buffer) hb_buffer_destroy(Buffer);
			if (HbFont) hb_font_destroy(HbFont);
			if (Face) hb_face_destroy(Face);
			if (Blob) hb_blob_destroy(Blob);
#endif
		}
	};

	namespace {
		// Paints a color glyph (COLR v0 layers or a v1 paint graph) at `scale` pixels per font unit into premultiplied
		// RGBA rows, top row first, with metrics in the stb convention. False for glyphs without color data.
		bool RasterizeColorGlyph(FontShaping& shaping, float scale, uint32_t glyphIndex, FontRaster::Glyph& out) {
#if FUNKE_WITH_TEXTSHAPING
			if (!shaping.HbFont || scale <= 0.0f) return false;
			if (shaping.HasColor < 0)
				shaping.HasColor = hb_ot_color_has_paint(shaping.Face) || hb_ot_color_has_layers(shaping.Face) ? 1 : 0;
			if (!shaping.HasColor) return false;
			if (!hb_ot_color_glyph_has_paint(shaping.Face, glyphIndex)
				&& hb_ot_color_glyph_get_layers(shaping.Face, glyphIndex, 0, nullptr, nullptr) == 0) return false;
			if (!shaping.Painter && !(shaping.Painter = hb_raster_paint_create_or_fail())) return false;
			hb_raster_paint_t* paint = shaping.Painter;
			hb_raster_paint_set_transform(paint, scale, 0, 0, scale, 0, 0);
			hb_glyph_extents_t extents{};
			if (!hb_font_get_glyph_extents(shaping.HbFont, glyphIndex, &extents)
				|| !hb_raster_paint_set_glyph_extents(paint, &extents)) return false;
			hb_raster_paint_set_foreground(paint, HB_COLOR(0, 0, 0, 255));
			if (!hb_raster_paint_glyph_or_fail(paint, shaping.HbFont, glyphIndex)) {
				hb_raster_paint_clear(paint);
				return false;
			}
			hb_raster_image_t* image = hb_raster_paint_render(paint);
			if (!image) return false;
			hb_raster_extents_t area{};
			hb_raster_image_get_extents(image, &area);
			const uint8_t* pixels = hb_raster_image_get_buffer(image);
			const bool usable = pixels && area.width > 0 && area.height > 0
				&& area.width <= static_cast<unsigned>(k_AtlasMaxSide - 2) && area.height <= static_cast<unsigned>(k_AtlasMaxSide - 2);
			if (usable) {
				out = {};
				out.Color = true;
				out.Width = static_cast<int>(area.width);
				out.Height = static_cast<int>(area.height);
				out.Bitmap.resize(static_cast<size_t>(out.Width) * out.Height * 4);
				// HarfBuzz stores BGRA rows bottom to top; the atlas wants RGBA rows top to bottom.
				for (int row = 0; row < out.Height; ++row) {
					const uint8_t* src = pixels + static_cast<size_t>(out.Height - 1 - row) * area.stride;
					uint8_t* dst = out.Bitmap.data() + static_cast<size_t>(row) * out.Width * 4;
					for (int x = 0; x < out.Width; ++x, src += 4, dst += 4) {
						dst[0] = src[2];
						dst[1] = src[1];
						dst[2] = src[0];
						dst[3] = src[3];
					}
				}
				out.Metrics.Width = static_cast<float>(out.Width);
				out.Metrics.Height = static_cast<float>(out.Height);
				out.Metrics.XOffset = static_cast<float>(area.x_origin);
				out.Metrics.YOffset = -static_cast<float>(area.y_origin + static_cast<int>(area.height));
				out.Metrics.XAdvance = hb_font_get_glyph_h_advance(shaping.HbFont, glyphIndex) * scale;
			}
			hb_raster_image_destroy(image);
			return usable;
#else
			(void)shaping; (void)scale; (void)glyphIndex; (void)out;
			return false;
#endif
		}
	}

	bool FontRaster::RasterizeColor(std::span<const uint8_t> bytes, float pixelSize, uint32_t codepoint, Glyph& out) {
		out = {};
#if FUNKE_WITH_TEXTSHAPING
		stbtt_fontinfo font{};
		if (!InitRasterFont(bytes, pixelSize, font)) return false;
		FontShaping shaping;
		shaping.Blob = hb_blob_create(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned>(bytes.size()),
			HB_MEMORY_MODE_READONLY, nullptr, nullptr);
		shaping.Face = hb_face_create(shaping.Blob, 0);
		shaping.HbFont = hb_font_create(shaping.Face);
		hb_codepoint_t glyph = 0;
		if (!hb_font_get_nominal_glyph(shaping.HbFont, codepoint, &glyph)) return false;
		if (!RasterizeColorGlyph(shaping, stbtt_ScaleForPixelHeight(&font, pixelSize), glyph, out)) return false;
		out.Codepoint = codepoint;
		return true;
#else
		(void)bytes; (void)pixelSize; (void)codepoint;
		return false;
#endif
	}

	bool FontRaster::RasterizeOutline(std::span<const uint8_t> bytes, float pixelSize, uint32_t glyphIndex, bool color, float radius, Glyph& out) {
		out = {};
		if (!(radius > 0.0f) || radius > 256.0f) return false;
		// Small glyphs are measured on a finer grid.
		const int fine = color ? 1 : std::clamp(static_cast<int>(std::ceil(64.0f / std::max(pixelSize, 1.0f))), 1, 4);
		Glyph shape;
		if (color) {
#if FUNKE_WITH_TEXTSHAPING
			stbtt_fontinfo font{};
			if (!InitRasterFont(bytes, pixelSize, font)) return false;
			FontShaping shaping;
			shaping.Blob = hb_blob_create(reinterpret_cast<const char*>(bytes.data()), static_cast<unsigned>(bytes.size()),
				HB_MEMORY_MODE_READONLY, nullptr, nullptr);
			shaping.Face = hb_face_create(shaping.Blob, 0);
			shaping.HbFont = hb_font_create(shaping.Face);
			Glyph image;
			if (!RasterizeColorGlyph(shaping, stbtt_ScaleForPixelHeight(&font, pixelSize), glyphIndex, image)) return false;
			shape.Width = image.Width;
			shape.Height = image.Height;
			shape.Metrics = image.Metrics;
			shape.Bitmap.resize(static_cast<size_t>(shape.Width) * shape.Height);
			for (size_t i = 0; i < shape.Bitmap.size(); ++i) shape.Bitmap[i] = image.Bitmap[i * 4 + 3];
#else
			return false;
#endif
		}
		else if (!RasterizeGlyphIndex(bytes, pixelSize * fine, glyphIndex, shape)) return false;
		if (shape.Bitmap.empty()) return false;
		// Whole output pixels around the grown shape, measured from the glyph's origin.
		const int left = static_cast<int>(shape.Metrics.XOffset), top = static_cast<int>(shape.Metrics.YOffset);
		const int reach = static_cast<int>(std::ceil(radius * fine)) + 1;
		auto down = [&](int v) { return static_cast<int>(std::floor(float(v) / fine)); };
		auto up = [&](int v) { return static_cast<int>(std::ceil(float(v) / fine)); };
		const int x0 = down(left - reach), y0 = down(top - reach);
		out.Width = up(left + shape.Width + reach) - x0;
		out.Height = up(top + shape.Height + reach) - y0;
		if (out.Width > k_AtlasMaxSide - 2 || out.Height > k_AtlasMaxSide - 2) return false;
		const int width = out.Width * fine, height = out.Height * fine;
		std::vector<uint8_t> grid(static_cast<size_t>(width) * height, 0), grown;
		for (int y = 0; y < shape.Height; ++y)
			std::memcpy(grid.data() + static_cast<size_t>(top - y0 * fine + y) * width + (left - x0 * fine),
				shape.Bitmap.data() + static_cast<size_t>(y) * shape.Width, shape.Width);
		Grow(grid, width, height, radius * fine, grown);
		out.Bitmap.resize(static_cast<size_t>(out.Width) * out.Height);
		for (int y = 0; y < out.Height; ++y) {
			for (int x = 0; x < out.Width; ++x) {
				int sum = 0;
				for (int j = 0; j < fine; ++j)
					for (int i = 0; i < fine; ++i) sum += grown[static_cast<size_t>(y * fine + j) * width + x * fine + i];
				out.Bitmap[static_cast<size_t>(y) * out.Width + x] = static_cast<uint8_t>((sum + fine * fine / 2) / (fine * fine));
			}
		}
		out.Metrics.Width = static_cast<float>(out.Width);
		out.Metrics.Height = static_cast<float>(out.Height);
		out.Metrics.XOffset = static_cast<float>(x0);
		out.Metrics.YOffset = static_cast<float>(y0);
		return true;
	}

	const GlyphMetrics* Font::GetOutline(const GlyphMetrics& glyph, float radius) const {
		if (!glyph.FontBytes || !(radius > 0.0f) || !(glyph.RasterSize > 0.0f) || !(m_PixelSize > 0.0f)) return nullptr;
		if (!m_OutlineCache) m_OutlineCache = std::make_unique<FontUnicodeCache>();
		// Entries are keyed by the font file's address; a changed fallback list may have released one.
		if (const uint64_t revision = FontManager::GetFallbackRevision(); revision != m_OutlineCache->FallbackRevision) {
			m_OutlineCache = std::make_unique<FontUnicodeCache>();
			m_OutlineCache->FallbackRevision = revision;
		}
		auto& cache = *m_OutlineCache;
		// A fallback font's glyphs are drawn scaled from its own size to this font's.
		const float scale = m_PixelSize / glyph.RasterSize;
		const float grow = radius / scale;
		const std::tuple<const void*, uint32_t, float, float> key{ glyph.FontBytes, glyph.GlyphIndex, glyph.RasterSize, grow };
		if (const auto found = cache.Outlines.find(key); found != cache.Outlines.end()) return found->second.AtlasTexture ? &found->second : nullptr;
		if (cache.AtCapacity || cache.Outlines.size() >= k_MaxUnicodeCachedGlyphs) return nullptr;
		FontRaster::Glyph out;
		const auto rasterStart = std::chrono::steady_clock::now();
		const bool rasterized = FontRaster::RasterizeOutline(*glyph.FontBytes, glyph.RasterSize, glyph.GlyphIndex, glyph.Color, grow, out);
		FUNKE_PROFILE_VALUE("Text.GlyphRaster", float(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rasterStart).count()));
		if (!rasterized || !UploadToUnicodeCache(cache, out, m_Filepath, m_PixelSize)) out.Metrics = {};
		out.Metrics.Width *= scale; out.Metrics.Height *= scale;
		out.Metrics.XOffset *= scale; out.Metrics.YOffset *= scale;
		const auto& entry = cache.Outlines.emplace(key, out.Metrics).first->second;
		return entry.AtlasTexture ? &entry : nullptr;
	}

	bool Font::BakeAtlas(float pixelSize) {
		if (!m_TtfBuffer || m_TtfBuffer->empty() || pixelSize <= 0.0f) return false;
		if (!WebGPUBackend::IsInitialized()) {
			FNK_CORE_ERROR_TAG("Font", "BakeAtlas called before WebGPU backend initialized: {}",
				m_Filepath);
			m_TtfBuffer.reset();
			return false;
		}

		auto result = std::make_shared<FontPreparedData>();
		result->Filepath = m_Filepath;
		result->TtfBuffer = m_TtfBuffer;
		if (!RasterizeAtlasCpu(*m_TtfBuffer, pixelSize, *result)) {
			FNK_CORE_ERROR_TAG("Font", "Atlas pack failed (max {}px): {}", k_AtlasMaxSide, m_Filepath);
			m_StbFontInfoStorage.clear();
			m_TtfBuffer.reset();
			return false;
		}
		return LoadPrepared(result);
	}

	bool Font::LoadPrepared(const std::shared_ptr<const FontPreparedData>& prepared) {
		if (!prepared || !prepared->Ok || !prepared->TtfBuffer || !WebGPUBackend::IsInitialized()) return false;
		Cleanup();
		const auto& result = *prepared;
		unsigned atlasTexture = 0;
		int      atlasSide    = 0;
		if (!PublishAtlasGpu(result, atlasTexture, atlasSide)) {
			m_StbFontInfoStorage.clear();
			m_TtfBuffer.reset();
			return false;
		}

		m_TtfBuffer          = result.TtfBuffer;
		m_Filepath           = result.Filepath;
		m_AtlasWidth         = atlasSide;
		m_AtlasHeight        = atlasSide;
		m_PixelSize          = result.PixelSize;
		m_Ascent             = result.Ascent;
		m_Descent            = result.Descent;
		m_LineHeight         = result.LineHeight;
		m_StbScale           = result.StbScale;
		m_StbFontInfoStorage = result.StbFontInfoStorage;
		PopulateGlyphTable(result.Packed, atlasSide, atlasTexture, m_Glyphs);
		NoteGlyphSources(result.GlyphIndices, m_TtfBuffer.get(), result.PixelSize, m_Glyphs);
		m_AsciiKerning       = result.AsciiKerning;
		m_GlyphIndices       = result.GlyphIndices;
		m_HasKerning         = result.HasKerning;
		m_AtlasTexture       = atlasTexture;  // last: makes IsLoaded() flip true
		return true;
	}

	bool Font::LoadWithoutAtlas(const std::string& sourcePath,
		std::shared_ptr<const std::vector<uint8_t>> ttfBuffer, float pixelSize)
	{
		if (!ttfBuffer || ttfBuffer->empty()) return false;
		Cleanup();
		CpuBakeResult result;
		result.Filepath = sourcePath;
		if (!RasterizeAtlasCpu(*ttfBuffer, pixelSize, result)) return false;
		m_TtfBuffer = std::move(ttfBuffer);
		m_Filepath = sourcePath;
		m_PixelSize = result.PixelSize;
		m_Ascent = result.Ascent;
		m_Descent = result.Descent;
		m_LineHeight = result.LineHeight;
		m_StbScale = result.StbScale;
		// stb's font info points into *m_TtfBuffer, the buffer the bake read.
		m_StbFontInfoStorage = result.StbFontInfoStorage;
		PopulateGlyphTable(result.Packed, result.AtlasSide, 0, m_Glyphs);
		NoteGlyphSources(result.GlyphIndices, m_TtfBuffer.get(), result.PixelSize, m_Glyphs);
		m_AsciiKerning = result.AsciiKerning;
		m_GlyphIndices = result.GlyphIndices;
		m_HasKerning = result.HasKerning;
		return true;
	}

	bool Font::LoadBrowserGlyphs(float pixelSize) {
#if defined(FNK_PLATFORM_WEB)
		if (!std::isfinite(pixelSize) || pixelSize <= 0.0f || pixelSize > k_AtlasMaxSide || !WebGPUBackend::IsInitialized()) return false;
		Cleanup();
		float metrics[2]{};
		FunkeWeb_GlyphInit(metrics);
		// A blank first page: the font manager counts a font as loaded once it has one. Glyphs go to the lazy pages.
		CpuBakeResult blank;
		blank.Ok = true;
		blank.Filepath = "<browser fonts>";
		blank.AtlasSide = k_AtlasInitialSide;
		blank.Bitmap.assign(static_cast<size_t>(k_AtlasInitialSide) * k_AtlasInitialSide, 0);
		unsigned atlas = 0;
		int side = 0;
		if (!PublishAtlasGpu(blank, atlas, side)) return false;
		m_Filepath = blank.Filepath;
		m_PixelSize = pixelSize;
		m_Ascent = metrics[0] * pixelSize;
		m_Descent = -metrics[1] * pixelSize;
		m_LineHeight = m_Ascent - m_Descent;
		m_AtlasWidth = m_AtlasHeight = side;
		m_UnicodeCache = std::make_unique<FontUnicodeCache>();
		m_UnicodeCache->Browser = true;
		m_AtlasTexture = atlas;
		return true;
#else
		(void)pixelSize;
		return false;
#endif
	}

	bool Font::UsesBrowserGlyphs() const {
		return m_UnicodeCache && m_UnicodeCache->Browser;
	}

	const GlyphMetrics* Font::GetBrowserCluster(std::string_view text, uint32_t& id) const {
		id = 0;
		if (!UsesBrowserGlyphs() || text.empty()) return nullptr;
		auto& cache = *m_UnicodeCache;
		uint32_t codepoint = 0;
		int length = 0;
		if (TextEncoding::DecodeUtf8(text, 0, codepoint, length) && static_cast<size_t>(length) == text.size()) {
			if (!BrowserCovers(cache, codepoint)) return nullptr;
			id = codepoint;
		}
		else {
			const auto [entry, added] = cache.ClusterIds.try_emplace(std::string(text), 0u);
			if (added) {
				entry->second = 0x110000u + static_cast<uint32_t>(cache.ClusterTexts.size());
				cache.ClusterTexts.emplace_back(text);
			}
			id = entry->second;
		}
		return BrowserGlyph(cache, id, text, m_PixelSize, m_Filepath);
	}

	bool Font::BeginAsyncBake(const std::string& sourcePath,
		std::shared_ptr<const std::vector<uint8_t>> ttfBuffer, float pixelSize)
	{
		if (!ttfBuffer || ttfBuffer->empty() || pixelSize <= 0.0f) return false;
		if (!WebGPUBackend::IsInitialized()) {
			FNK_CORE_ERROR_TAG("Font", "BeginAsyncBake called before WebGPU backend initialized: {}",
				sourcePath);
			return false;
		}
		Cleanup();
		m_Filepath = sourcePath;

		m_AsyncBake = std::make_unique<FontAsyncBakeState>();
		m_AsyncBake->Result = std::make_shared<CpuBakeResult>();
		m_AsyncBake->Result->Filepath = sourcePath;
		m_AsyncBake->Result->TtfBuffer = std::move(ttfBuffer);

		// Capture shared state by value into the worker so Font teardown
		// doesn't dangle the worker's writes. The TtfBuffer is shared (read-only
		// on the worker), so concurrent bakes of other sizes of the same font are safe.
		std::shared_ptr<CpuBakeResult> result = m_AsyncBake->Result;
		std::atomic<bool>* ready              = &m_AsyncBake->Ready;
#if FNK_PLATFORM_HAS_THREADS
		m_AsyncBake->Worker = std::thread([result, ready, pixelSize]() {
			RasterizeAtlasCpu(*result->TtfBuffer, pixelSize, *result);
			ready->store(true, std::memory_order_release);
		});
#else
		RasterizeAtlasCpu(*result->TtfBuffer, pixelSize, *result);
		ready->store(true, std::memory_order_release);
#endif
		return true;
	}

	bool Font::PollAsyncBake() {
		if (!m_AsyncBake) return false;
		if (!m_AsyncBake->Ready.load(std::memory_order_acquire)) return false;

		// Worker is done; reclaim it before touching its result.
		if (m_AsyncBake->Worker.joinable()) m_AsyncBake->Worker.join();
		auto state  = std::move(m_AsyncBake);
		auto result = state->Result;

		if (!result->Ok) {
			FNK_CORE_ERROR_TAG("Font", "Async atlas pack failed (max {}px): {}",
				k_AtlasMaxSide, result->Filepath);
			return true;  // bake is "done" — failed, but no longer pending
		}

		LoadPrepared(result);
		return true;
	}

	bool Font::IsBakingAsync() const {
		return m_AsyncBake != nullptr;
	}

	bool Font::HasGlyph(uint32_t cp) const {
        if (UsesBrowserGlyphs()) return BrowserCovers(*m_UnicodeCache, cp);
        if (!TextEncoding::IsScalar(cp) || m_StbFontInfoStorage.empty() || cp < 32 || (cp >= 127 && cp < 160)) return false;
        if (cp < m_GlyphIndices.size()) return m_GlyphIndices[cp] != 0;
        return stbtt_FindGlyphIndex(reinterpret_cast<const stbtt_fontinfo*>(m_StbFontInfoStorage.data()), static_cast<int>(cp)) != 0;
    }

    float Font::GetAscent() const { float a, d, h; FontManager::GetFamilyMetrics(*this, a, d, h); return a; }
    float Font::GetDescent() const { float a, d, h; FontManager::GetFamilyMetrics(*this, a, d, h); return d; }
    float Font::GetLineHeight() const { float a, d, h; FontManager::GetFamilyMetrics(*this, a, d, h); return h; }

    const Font* Font::GetGlyphSource(uint32_t codepoint) const {
        // Measurement/kerning must select the same replacement as GetGlyph at capacity.
        if (m_FallbackGlyphs.size() >= k_MaxUnicodeCachedGlyphs && !m_FallbackGlyphs.contains(codepoint)) return this;
        return FontManager::SelectGlyphFont(*this, codepoint);
    }

    const GlyphMetrics* Font::GetGlyph(uint32_t codepoint) const {
        if (!TextEncoding::IsScalar(codepoint)) codepoint = TextEncoding::k_ReplacementCodepoint;
        const auto* source = GetGlyphSource(codepoint);
        if (source == this) return GetOwnGlyph(codepoint);
        const auto* glyph = source->GetOwnGlyph(codepoint);
        if (!glyph) return GetOwnGlyph(codepoint);
        // Bound per-primary copies just like the Unicode cache. Reused entries are refreshed after a font reload.
        auto& scaled = m_FallbackGlyphs[codepoint];
        scaled = *glyph;
        const float ratio = m_PixelSize / source->m_PixelSize;
        scaled.Width *= ratio; scaled.Height *= ratio;
        scaled.XOffset *= ratio; scaled.YOffset *= ratio; scaled.XAdvance *= ratio;
        return &scaled;
    }

    const GlyphMetrics* Font::GetOwnGlyph(uint32_t codepoint) const {
		if (UsesBrowserGlyphs()) {
			std::string utf8;
			TextEncoding::AppendUtf8(utf8, codepoint);
			uint32_t id = 0;
			return GetBrowserCluster(utf8, id);
		}
		if (m_StbFontInfoStorage.empty() || codepoint < 32 || (codepoint >= 127 && codepoint < 160)) return nullptr;
		if (codepoint < m_Glyphs.size() && IsBakedCodepoint(codepoint) && m_GlyphIndices[codepoint] != 0) return &m_Glyphs[codepoint];
		if (!TextEncoding::IsScalar(codepoint)) codepoint = TextEncoding::k_ReplacementCodepoint;
		if (m_UnicodeCache) {
			if (const auto found = m_UnicodeCache->Glyphs.find(codepoint); found != m_UnicodeCache->Glyphs.end()) return &found->second;
		}
		const auto* font = reinterpret_cast<const stbtt_fontinfo*>(m_StbFontInfoStorage.data());
		const int index = codepoint < m_GlyphIndices.size() ? m_GlyphIndices[codepoint]
			: stbtt_FindGlyphIndex(font, static_cast<int>(codepoint));
		if (index == 0) {
			// Cache the replacement once, never aliases for every unsupported codepoint.
			codepoint = stbtt_FindGlyphIndex(font, TextEncoding::k_ReplacementCodepoint) != 0
				? TextEncoding::k_ReplacementCodepoint : '?';
		}
		if (codepoint < m_Glyphs.size() && IsBakedCodepoint(codepoint)) return &m_Glyphs[codepoint];
		if (!m_UnicodeCache) m_UnicodeCache = std::make_unique<FontUnicodeCache>();
		auto& cache = *m_UnicodeCache;
		if (const auto found = cache.Glyphs.find(codepoint); found != cache.Glyphs.end()) return &found->second;
		const GlyphMetrics* fallback = m_Glyphs.size() > '?' ? &m_Glyphs['?'] : nullptr;
		if (cache.AtCapacity || cache.Glyphs.size() + cache.GlyphsByIndex.size() >= k_MaxUnicodeCachedGlyphs || !m_TtfBuffer) return fallback;
		FontRaster::Glyph glyph;
		const auto rasterStart = std::chrono::steady_clock::now();
		const int colorIndex = stbtt_FindGlyphIndex(font, static_cast<int>(codepoint));
		const bool rasterized = (colorIndex != 0 && RasterizeColorGlyph(GetShaping(), m_StbScale, static_cast<uint32_t>(colorIndex), glyph))
			|| FontRaster::Rasterize(*m_TtfBuffer, m_PixelSize, codepoint, glyph);
		++cache.Stats.RasterizationAttempts;
		const double rasterMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rasterStart).count();
		cache.Stats.RasterizationMs += rasterMs;
		FUNKE_PROFILE_VALUE("Text.GlyphRaster", float(rasterMs));
		if (!rasterized || !UploadToUnicodeCache(cache, glyph, m_Filepath, m_PixelSize)) return fallback;
		NoteGlyphSource(glyph.Metrics, m_TtfBuffer.get(), static_cast<uint32_t>(std::max(colorIndex, 0)), m_PixelSize);
		return &cache.Glyphs.emplace(codepoint, glyph.Metrics).first->second;
	}

	// ── Shaping ──────────────────────────────────────────────────────

	FontShaping& Font::GetShaping() const {
		if (!m_Shaping) {
			m_Shaping = std::make_unique<FontShaping>();
#if FUNKE_WITH_TEXTSHAPING
			// A project without Funke.TextShaping never creates the HarfBuzz face.
			if (m_TtfBuffer && !m_TtfBuffer->empty() && EngineModules::IsActive(EngineModule::TextShaping)) {
				FontShaping& shaping = *m_Shaping;
				shaping.Bytes = m_TtfBuffer;
				shaping.Blob = hb_blob_create(reinterpret_cast<const char*>(shaping.Bytes->data()),
					static_cast<unsigned>(shaping.Bytes->size()), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
				shaping.Face = hb_face_create(shaping.Blob, 0);
				shaping.HbFont = hb_font_create(shaping.Face);
				shaping.Buffer = hb_buffer_create();
			}
#endif
		}
		return *m_Shaping;
	}

	uint32_t Font::GetGlyphIndex(uint32_t codepoint) const {
		if (UsesBrowserGlyphs()) return HasGlyph(codepoint) ? codepoint : 0;
		if (m_StbFontInfoStorage.empty() || !TextEncoding::IsScalar(codepoint)) return 0;
		if (codepoint < m_GlyphIndices.size()) return static_cast<uint32_t>(m_GlyphIndices[codepoint]);
		return static_cast<uint32_t>(stbtt_FindGlyphIndex(reinterpret_cast<const stbtt_fontinfo*>(m_StbFontInfoStorage.data()),
			static_cast<int>(codepoint)));
	}

	std::string Font::GetGlyphName(uint32_t glyphIndex) const {
#if FUNKE_WITH_TEXTSHAPING
		const FontShaping& shaping = GetShaping();
		char name[128]{};
		if (!shaping.HbFont || !hb_font_get_glyph_name(shaping.HbFont, glyphIndex, name, sizeof(name))) return {};
		return name;
#else
		(void)glyphIndex;
		return {};
#endif
	}

	const GlyphMetrics* Font::GetGlyphByIndex(uint32_t glyphIndex) const {
		if (UsesBrowserGlyphs()) {
			// Browser glyph indices are codepoints, or grapheme ids past U+10FFFF.
			if (glyphIndex < 0x110000u) return GetOwnGlyph(glyphIndex);
			const auto& cache = *m_UnicodeCache;
			const size_t cluster = glyphIndex - 0x110000u;
			uint32_t id = 0;
			return cluster < cache.ClusterTexts.size() ? GetBrowserCluster(cache.ClusterTexts[cluster], id) : nullptr;
		}
		if (m_StbFontInfoStorage.empty()) return nullptr;
		FontShaping& shaping = GetShaping();
		if (!shaping.BakedMapBuilt) {
			for (const auto& range : k_BakedRanges) {
				for (uint32_t cp = range.First; cp <= range.Last; ++cp) {
					if (cp < m_GlyphIndices.size() && m_GlyphIndices[cp] != 0) shaping.BakedByGlyph.emplace(static_cast<uint32_t>(m_GlyphIndices[cp]), cp);
				}
			}
			shaping.BakedMapBuilt = true;
		}
		if (const auto baked = shaping.BakedByGlyph.find(glyphIndex); baked != shaping.BakedByGlyph.end()) return &m_Glyphs[baked->second];
		if (!m_UnicodeCache) m_UnicodeCache = std::make_unique<FontUnicodeCache>();
		auto& cache = *m_UnicodeCache;
		if (const auto found = cache.GlyphsByIndex.find(glyphIndex); found != cache.GlyphsByIndex.end()) return &found->second;
		if (cache.AtCapacity || cache.Glyphs.size() + cache.GlyphsByIndex.size() >= k_MaxUnicodeCachedGlyphs || !m_TtfBuffer) return nullptr;
		FontRaster::Glyph glyph;
		const auto rasterStart = std::chrono::steady_clock::now();
		const bool rasterized = RasterizeColorGlyph(shaping, m_StbScale, glyphIndex, glyph)
			|| FontRaster::RasterizeGlyphIndex(*m_TtfBuffer, m_PixelSize, glyphIndex, glyph);
		++cache.Stats.RasterizationAttempts;
		const double rasterMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - rasterStart).count();
		cache.Stats.RasterizationMs += rasterMs;
		FUNKE_PROFILE_VALUE("Text.GlyphRaster", float(rasterMs));
		if (!rasterized || !UploadToUnicodeCache(cache, glyph, m_Filepath, m_PixelSize)) return nullptr;
		NoteGlyphSource(glyph.Metrics, m_TtfBuffer.get(), glyphIndex, m_PixelSize);
		return &cache.GlyphsByIndex.emplace(glyphIndex, glyph.Metrics).first->second;
	}

	const GlyphMetrics* Font::PrewarmGlyph(uint32_t codepoint) const {
		if (!TextEncoding::IsScalar(codepoint)) codepoint = TextEncoding::k_ReplacementCodepoint;
		const Font* source = GetGlyphSource(codepoint);
		const uint32_t glyphIndex = source->GetGlyphIndex(codepoint);
		// ShapeText draws characters no font covers, and text without a shaping face, through GetGlyph.
		if (glyphIndex == 0 || !source->GetShaping().HasFace()) return GetGlyph(codepoint);
		return source->GetGlyphByIndex(glyphIndex);
	}

	bool Font::RasterizeText(std::string_view text, float pixelSize, int padding, std::vector<uint8_t>& alpha,
		int& width, int& height, float& baseline, float slant, float spacing) const {
		alpha.clear();
		width = height = 0;
		if (!m_TtfBuffer || text.empty() || !(pixelSize > 0) || pixelSize > 1024 || m_PixelSize <= 0 || padding < 0 || padding > 512) return false;
		const auto& shaped = Shape(text);
		const float k = pixelSize / m_PixelSize;
		float advance = 0;
		for (const auto& glyph : shaped.Glyphs) advance += glyph.Advance;
		advance += spacing / k * static_cast<float>(shaped.Clusters.size());
		// Room follows each cluster's last glyph.
		std::vector<uint8_t> clusterEnd(shaped.Glyphs.size(), 0);
		for (const auto& cluster : shaped.Clusters)
			if (const size_t last = size_t(cluster.FirstGlyph) + cluster.GlyphCount; cluster.GlyphCount > 0 && last <= clusterEnd.size()) clusterEnd[last - 1] = 1;
		const float ascent = GetAscent() * k, descent = std::abs(GetDescent()) * k;
		const float lean = std::abs(slant) * (ascent + descent);
		width = static_cast<int>(std::ceil(advance * k + lean)) + 2 * padding;
		height = static_cast<int>(std::ceil(ascent + descent)) + 2 * padding;
		if (width <= 2 * padding || height <= 0 || static_cast<int64_t>(width) * height > (16 << 20)) { width = height = 0; return false; }
		alpha.assign(static_cast<size_t>(width) * height, 0);
		baseline = padding + ascent;
		// The font each glyph comes from: shaping takes characters this font lacks from a fallback font.
		std::vector<const Font*> sources(shaped.Glyphs.size(), this);
		for (const auto& cluster : shaped.Clusters) {
			uint32_t codepoint = 0;
			int length = 0;
			if (cluster.Begin >= text.size() || !TextEncoding::DecodeUtf8(text, cluster.Begin, codepoint, length)) continue;
			const Font* source = GetGlyphSource(codepoint);
			if (!source) source = this;
			for (uint32_t g = cluster.FirstGlyph; g < cluster.FirstGlyph + cluster.GlyphCount && g < sources.size(); ++g) sources[g] = source;
		}
		float pen = static_cast<float>(padding) + (slant < 0 ? lean : 0.f);
		FontRaster::Glyph out;
		for (size_t g = 0; g < shaped.Glyphs.size(); ++g) {
			const auto& glyph = shaped.Glyphs[g];
			// Glyphs without font bytes (the browser's) have no outline to rasterize here.
			if (glyph.GlyphIndex && sources[g]->m_TtfBuffer && FontRaster::RasterizeGlyphIndex(*sources[g]->m_TtfBuffer, pixelSize, glyph.GlyphIndex, out) && !out.Color) {
				const int x0 = static_cast<int>(std::lround(pen + glyph.XOffset * k + out.Metrics.XOffset));
				const int y0 = static_cast<int>(std::lround(baseline - glyph.YOffset * k + out.Metrics.YOffset));
				for (int y = 0; y < out.Height; ++y) {
					const int ty = y0 + y;
					if (ty < 0 || ty >= height) continue;
					// Italic leans each row by its height over the baseline.
					const int shift = static_cast<int>(std::lround((baseline - ty) * slant));
					for (int x = 0; x < out.Width; ++x) {
						const int tx = x0 + x + shift;
						if (tx < 0 || tx >= width) continue;
						auto& dst = alpha[static_cast<size_t>(ty) * width + tx];
						dst = std::max(dst, out.Bitmap[static_cast<size_t>(y) * out.Width + x]);
					}
				}
			}
			pen += glyph.Advance * k + (clusterEnd[g] ? spacing : 0.f);
		}
		return true;
	}

	const ShapedText& Font::Shape(std::string_view text, TextDirection direction) const {
		static const ShapedText s_Empty;
		if (m_StbFontInfoStorage.empty()) return s_Empty;
		FontShaping& shaping = GetShaping();
		// A changed fallback list can move characters to other fonts.
		if (const uint64_t revision = FontManager::GetFallbackRevision(); revision != shaping.FallbackRevision) {
			for (auto& cache : shaping.Caches) cache.clear();
			shaping.FallbackRevision = revision;
		}
		auto& cache = shaping.Caches[std::min<size_t>(static_cast<size_t>(direction), shaping.Caches.size() - 1)];
		if (const auto found = cache.find(text); found != cache.end()) return found->second;
		if (cache.size() >= k_MaxShapeCacheEntries) cache.clear();
		ShapedText& out = cache.emplace(std::string(text), ShapedText{}).first->second;
		ShapeText(text, direction, out);
		return out;
	}

	void Font::ShapeText(std::string_view text, TextDirection direction, ShapedText& out) const {
#if FUNKE_WITH_TEXTSHAPING
		if (!EngineModules::IsActive(EngineModule::TextShaping)) {
			ShapeTextSimple(text, direction, out);
			return;
		}
		out.Clusters.clear();
		out.Glyphs.clear();
		FontShaping& shaping = GetShaping();
		hb_unicode_funcs_t* unicode = hb_unicode_funcs_get_default();

		struct Item {
			uint32_t Begin, End, Codepoint;
		};
		struct Run {
			size_t First = 0, Last = 0;
			const Font* Source = nullptr;
			hb_script_t Script = HB_SCRIPT_COMMON;
			bool Control = false;
			uint8_t Level = 0;
		};
		thread_local std::vector<Item> t_Items;
		thread_local std::vector<Run> t_Runs;
		// Per byte: bidi embedding level and its paragraph's base level.
		thread_local std::vector<uint8_t> t_Levels;
		thread_local std::vector<uint8_t> t_BaseLevels;
		t_Items.clear();
		t_Runs.clear();
		bool ascii = true;
		for (size_t i = 0; i < text.size();) {
			uint32_t codepoint = 0;
			int length = 0;
			if (!TextEncoding::DecodeUtf8(text, i, codepoint, length)) break;
			t_Items.push_back({ static_cast<uint32_t>(i), static_cast<uint32_t>(i + static_cast<size_t>(length)), codepoint });
			ascii = ascii && codepoint < 0x80;
			i += static_cast<size_t>(length);
		}

		// Unicode Bidirectional Algorithm (SheenBidi), one paragraph per '\n'. ASCII has no right-to-left characters,
		// so left-to-right or auto ASCII text is level 0 throughout without running it.
		t_Levels.assign(text.size(), 0);
		t_BaseLevels.assign(text.size(), 0);
		if (!text.empty() && (!ascii || direction == TextDirection::RightToLeft)) {
			const SBCodepointSequence sequence{ SBStringEncodingUTF8, text.data(), static_cast<SBUInteger>(text.size()) };
			if (SBAlgorithmRef algorithm = SBAlgorithmCreate(&sequence)) {
				const SBLevel base = direction == TextDirection::LeftToRight ? SBLevel(0)
					: direction == TextDirection::RightToLeft ? SBLevel(1) : SBLevel(SBLevelDefaultLTR);
				SBUInteger offset = 0;
				while (offset < text.size()) {
					SBParagraphRef paragraph = SBAlgorithmCreateParagraph(algorithm, offset, text.size() - offset, base);
					if (!paragraph) break;
					const SBUInteger length = SBParagraphGetLength(paragraph);
					const SBLevel* levels = SBParagraphGetLevelsPtr(paragraph);
					const SBLevel paragraphLevel = SBParagraphGetBaseLevel(paragraph);
					for (SBUInteger i = 0; i < length && offset + i < text.size(); ++i) {
						t_Levels[offset + i] = levels[i];
						t_BaseLevels[offset + i] = paragraphLevel;
					}
					SBParagraphRelease(paragraph);
					if (length == 0) break;
					offset += length;
				}
				SBAlgorithmRelease(algorithm);
			}
		}

		// Runs of one font, one script and one bidi level; spaces and punctuation (Common) and marks (Inherited) join
		// the run around them, so "salaam alaykum" stays one right-to-left run while digits inside it, at a higher
		// level, become their own left-to-right run.
		auto neutral = [](hb_script_t script) {
			return script == HB_SCRIPT_COMMON || script == HB_SCRIPT_INHERITED || script == HB_SCRIPT_UNKNOWN;
		};
		Graphemes::Segmenter graphemes;
		for (size_t i = 0; i < t_Items.size(); ++i) {
			const uint32_t codepoint = t_Items[i].Codepoint;
			const uint8_t level = t_Levels[t_Items[i].Begin];
			const bool startsGrapheme = graphemes.BreakBefore(codepoint);
			// Line breaks, tabs and other controls draw nothing, as before shaping.
			if (codepoint < 32 || (codepoint >= 127 && codepoint < 160)) {
				t_Runs.push_back({ i, i + 1, this, HB_SCRIPT_COMMON, true, t_BaseLevels[t_Items[i].Begin] });
				continue;
			}
			Run* current = t_Runs.empty() || t_Runs.back().Control ? nullptr : &t_Runs.back();
			// A joiner opening a grapheme (U+200D before a letter, as rich text puts at a style edge to keep Arabic
			// joined) is shaped by the font of what follows, so the letter sees it.
			const Font* source = nullptr;
			if (startsGrapheme && IsInvisibleJoiner(codepoint)) {
				for (size_t k = i + 1; k < t_Items.size() && !source; ++k)
					if (!IsInvisibleJoiner(t_Items[k].Codepoint)) source = GetGlyphSource(t_Items[k].Codepoint);
			}
			if (!source) source = GetGlyphSource(codepoint);
			// The rest of a grapheme cluster (marks, ZWJ, variation selectors) stays in its base's run when that font
			// can draw or hide it, so the base font positions the mark and the cluster is not split over fonts.
			if (current && !startsGrapheme && current->Level == level
				&& (current->Source == source || current->Source->HasGlyph(codepoint) || IsInvisibleJoiner(codepoint))) {
				current->Last = i + 1;
				continue;
			}
			const hb_script_t script = hb_unicode_script(unicode, codepoint);
			const bool sameScript = !current || neutral(script) || neutral(current->Script) || current->Script == script;
			if (current && current->Source == source && sameScript && current->Level == level) {
				if (neutral(current->Script) && !neutral(script)) current->Script = script;
				current->Last = i + 1;
				continue;
			}
			t_Runs.push_back({ i, i + 1, source, script, false, level });
		}

		for (size_t r = 0; r < t_Runs.size(); ++r) {
			const Run& run = t_Runs[r];
			const uint32_t runBegin = t_Items[run.First].Begin;
			const uint32_t runEnd = t_Items[run.Last - 1].End;
			const uint8_t baseLevel = t_BaseLevels[runBegin];
			if (run.Control) {
				ShapedCluster cluster;
				cluster.Begin = runBegin;
				cluster.End = runEnd;
				cluster.FirstGlyph = static_cast<uint32_t>(out.Glyphs.size());
				cluster.Run = static_cast<uint32_t>(r);
				cluster.Level = run.Level;
				cluster.BaseLevel = baseLevel;
				cluster.LineBreak = t_Items[run.First].Codepoint == '\n';
				out.Clusters.push_back(cluster);
				continue;
			}
			const Font& source = *run.Source;
			FontShaping& sourceShaping = source.GetShaping();
			// The source's glyphs scaled to this font's size, as GetGlyph does for fallback characters.
			const float ratio = source.m_PixelSize > 0.0f ? m_PixelSize / source.m_PixelSize : 1.0f;
			const float scale = source.m_StbScale * ratio;
			const size_t runFirstCluster = out.Clusters.size();
			// The bidi level decides the direction (digits in Arabic text are an even, left-to-right level).
			const bool rightToLeft = (run.Level & 1) != 0;

			if (sourceShaping.HbFont && sourceShaping.Buffer) {
				hb_buffer_t* buffer = sourceShaping.Buffer;
				hb_buffer_clear_contents(buffer);
				// The whole string as context, so shaping sees neighbours across run edges; clusters are byte offsets.
				hb_buffer_add_utf8(buffer, text.data(), static_cast<int>(text.size()), runBegin, static_cast<int>(runEnd - runBegin));
				hb_buffer_set_direction(buffer, rightToLeft ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
				if (neutral(run.Script)) {
					hb_buffer_guess_segment_properties(buffer);
				} else {
					hb_buffer_set_script(buffer, run.Script);
					hb_buffer_set_language(buffer, hb_language_get_default());
				}
				hb_shape(sourceShaping.HbFont, buffer, nullptr, 0);
				unsigned count = 0;
				const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(buffer, &count);
				const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &count);
				for (unsigned g = 0; g < count; ++g) {
					const uint32_t clusterByte = infos[g].cluster;
					if (out.Clusters.size() == runFirstCluster || out.Clusters.back().Begin != clusterByte) {
						ShapedCluster cluster;
						cluster.Begin = clusterByte;
						cluster.FirstGlyph = static_cast<uint32_t>(out.Glyphs.size());
						cluster.Run = static_cast<uint32_t>(r);
						cluster.Level = run.Level;
						cluster.BaseLevel = baseLevel;
						cluster.RightToLeft = rightToLeft;
						out.Clusters.push_back(cluster);
					}
					ShapedGlyph shaped;
					shaped.Advance = positions[g].x_advance * scale;
					shaped.XOffset = positions[g].x_offset * scale;
					shaped.YOffset = positions[g].y_offset * scale;
					const uint32_t glyphIndex = infos[g].codepoint;
					shaped.GlyphIndex = glyphIndex;
					if (glyphIndex == 0) {
						// No font has it: the same visible replacement as GetGlyph, with its advance.
						uint32_t codepoint = 0;
						int length = 0;
						TextEncoding::DecodeUtf8(text, clusterByte, codepoint, length);
						shaped.Metrics = GetGlyph(codepoint);
						shaped.Advance = shaped.Metrics ? shaped.Metrics->XAdvance : 0.0f;
						shaped.XOffset = shaped.YOffset = 0.0f;
					} else if (&source == this) {
						shaped.Metrics = GetGlyphByIndex(glyphIndex);
					} else if (const GlyphMetrics* own = source.GetGlyphByIndex(glyphIndex)) {
						// Refreshed on every shape, so a reloaded fallback font's new atlas is picked up.
						GlyphMetrics& scaled = shaping.FallbackGlyphs[{ &source, glyphIndex }];
						scaled = *own;
						scaled.Width *= ratio; scaled.Height *= ratio;
						scaled.XOffset *= ratio; scaled.YOffset *= ratio; scaled.XAdvance *= ratio;
						shaped.Metrics = &scaled;
					}
					out.Clusters.back().Advance += shaped.Advance;
					++out.Clusters.back().GlyphCount;
					out.Glyphs.push_back(shaped);
				}
			}
			else if (source.UsesBrowserGlyphs()) {
				// The browser draws each grapheme whole, so ZWJ sequences, flags and skin tones come out as one emoji.
				Graphemes::Segmenter segmenter;
				segmenter.BreakBefore(t_Items[run.First].Codepoint);
				for (size_t i = run.First; i < run.Last;) {
					size_t next = i + 1;
					while (next < run.Last && !segmenter.BreakBefore(t_Items[next].Codepoint)) ++next;
					ShapedCluster cluster;
					cluster.Begin = t_Items[i].Begin;
					cluster.FirstGlyph = static_cast<uint32_t>(out.Glyphs.size());
					cluster.Run = static_cast<uint32_t>(r);
					cluster.Level = run.Level;
					cluster.BaseLevel = baseLevel;
					cluster.RightToLeft = rightToLeft;
					uint32_t id = 0;
					const std::string_view piece = text.substr(t_Items[i].Begin, t_Items[next - 1].End - t_Items[i].Begin);
					if (const GlyphMetrics* own = source.GetBrowserCluster(piece, id)) {
						GlyphMetrics& scaled = shaping.FallbackGlyphs[{ &source, id }];
						scaled = *own;
						scaled.Width *= ratio; scaled.Height *= ratio;
						scaled.XOffset *= ratio; scaled.YOffset *= ratio; scaled.XAdvance *= ratio;
						ShapedGlyph glyph{ &scaled, scaled.XAdvance, 0.0f, 0.0f };
						glyph.GlyphIndex = id;
						cluster.Advance = glyph.Advance;
						cluster.GlyphCount = 1;
						out.Glyphs.push_back(glyph);
					}
					else if (const GlyphMetrics* metrics = GetGlyph(t_Items[i].Codepoint)) {
						cluster.Advance = metrics->XAdvance;
						cluster.GlyphCount = 1;
						out.Glyphs.push_back({ metrics, metrics->XAdvance, 0.0f, 0.0f });
					}
					out.Clusters.push_back(cluster);
					i = next;
				}
			}
			else {
				// Without a shaping face (no font bytes): one cluster per character, like the unshaped layout.
				for (size_t i = run.First; i < run.Last; ++i) {
					ShapedCluster cluster;
					cluster.Begin = t_Items[i].Begin;
					cluster.FirstGlyph = static_cast<uint32_t>(out.Glyphs.size());
					cluster.Run = static_cast<uint32_t>(r);
					cluster.Level = run.Level;
					cluster.BaseLevel = baseLevel;
					cluster.RightToLeft = rightToLeft;
					if (const GlyphMetrics* metrics = GetGlyph(t_Items[i].Codepoint)) {
						cluster.Advance = metrics->XAdvance;
						cluster.GlyphCount = 1;
						out.Glyphs.push_back({ metrics, metrics->XAdvance, 0.0f, 0.0f });
					}
					out.Clusters.push_back(cluster);
				}
			}

			// HarfBuzz returns right-to-left runs in visual order; clusters are kept in logical order (glyphs stay put).
			if (rightToLeft && sourceShaping.HbFont && sourceShaping.Buffer) std::reverse(out.Clusters.begin() + static_cast<std::ptrdiff_t>(runFirstCluster), out.Clusters.end());
			for (size_t c = runFirstCluster; c < out.Clusters.size(); ++c) {
				out.Clusters[c].End = c + 1 < out.Clusters.size() ? out.Clusters[c + 1].Begin : runEnd;
			}
		}
#else
		ShapeTextSimple(text, direction, out);
#endif
	}

	namespace {
		// Scripts that only render correctly when shaped (joining, reordering, marks) or laid out right to left.
		bool NeedsComplexShaping(uint32_t codepoint) {
			return (codepoint >= 0x0590 && codepoint <= 0x08FF)      // Hebrew, Arabic, Syriac, Thaana, NKo, Samaritan, Mandaic
				|| (codepoint >= 0x0900 && codepoint <= 0x0DFF)      // Indic scripts, Sinhala
				|| (codepoint >= 0x0E00 && codepoint <= 0x0FFF)      // Thai, Lao, Tibetan
				|| (codepoint >= 0x1000 && codepoint <= 0x109F)      // Myanmar
				|| (codepoint >= 0x1780 && codepoint <= 0x17FF)      // Khmer
				|| (codepoint >= 0xFB1D && codepoint <= 0xFDFF)      // Hebrew and Arabic presentation forms
				|| (codepoint >= 0xFE70 && codepoint <= 0xFEFF);     // Arabic presentation forms B
		}
	}

	void Font::ShapeTextSimple(std::string_view text, TextDirection direction, ShapedText& out) const {
		out.Clusters.clear();
		out.Glyphs.clear();
		bool needsShaping = direction == TextDirection::RightToLeft;
		uint32_t run = 0;
		uint32_t previous = 0;
		for (size_t i = 0; i < text.size();) {
			uint32_t codepoint = 0;
			int length = 0;
			if (!TextEncoding::DecodeUtf8(text, i, codepoint, length)) break;
			ShapedCluster cluster;
			cluster.Begin = static_cast<uint32_t>(i);
			cluster.End = static_cast<uint32_t>(i + static_cast<size_t>(length));
			cluster.FirstGlyph = static_cast<uint32_t>(out.Glyphs.size());
			i += static_cast<size_t>(length);
			// Line breaks, tabs and other controls draw nothing and end the kerning pair, as in the shaped layout.
			if (codepoint < 32 || (codepoint >= 127 && codepoint < 160)) {
				cluster.Run = ++run;
				cluster.LineBreak = codepoint == '\n';
				out.Clusters.push_back(cluster);
				++run;
				previous = 0;
				continue;
			}
			needsShaping = needsShaping || NeedsComplexShaping(codepoint);
			cluster.Run = run;
			// Joiners and variation selectors draw nothing, as in shaped text, instead of a replacement glyph.
			if (IsInvisibleJoiner(codepoint)) {
				out.Clusters.push_back(cluster);
				continue;
			}
			const Font& source = *GetGlyphSource(codepoint);
			ShapedGlyph glyph;
			glyph.GlyphIndex = source.GetGlyphIndex(codepoint);
			glyph.Metrics = GetGlyph(codepoint);
			if (glyph.Metrics) glyph.Advance = glyph.Metrics->XAdvance;
			else if (glyph.GlyphIndex != 0 && !source.m_StbFontInfoStorage.empty()) {
				// Not rasterized yet (no GPU, or a full cache): the advance comes from the font, as HarfBuzz's does.
				int advance = 0;
				stbtt_GetGlyphHMetrics(reinterpret_cast<const stbtt_fontinfo*>(source.m_StbFontInfoStorage.data()),
					static_cast<int>(glyph.GlyphIndex), &advance, nullptr);
				const float ratio = source.m_PixelSize > 0.0f ? m_PixelSize / source.m_PixelSize : 1.0f;
				glyph.Advance = static_cast<float>(advance) * source.m_StbScale * ratio;
			}
			if (glyph.Metrics || glyph.Advance != 0.0f) {
				// Kerning widens the previous character, where HarfBuzz puts it too.
				if (previous != 0 && !out.Clusters.empty() && out.Clusters.back().GlyphCount > 0) {
					if (const float kerning = GetKerning(previous, codepoint); kerning != 0.0f) {
						out.Clusters.back().Advance += kerning;
						out.Glyphs.back().Advance += kerning;
					}
				}
				cluster.Advance = glyph.Advance;
				cluster.GlyphCount = 1;
				out.Glyphs.push_back(glyph);
			}
			out.Clusters.push_back(cluster);
			previous = codepoint;
		}
		static std::atomic<bool> s_Warned{ false };
		if (needsShaping && !s_Warned.exchange(true)) {
			FNK_CORE_WARN_TAG("Text", "Text uses a script that needs shaping (Arabic, Hebrew, Indic, Thai, ...) or right-to-left "
				"direction, but the project does not enable the Funke.TextShaping module, so it is drawn one glyph per "
				"character, left to right. Enable it in Package Manager > Engine Modules or with 'funke package add Funke.TextShaping'.");
		}
	}

	FontGlyphCacheStats Font::GetGlyphCacheStats() const {
		return m_UnicodeCache ? m_UnicodeCache->Stats : FontGlyphCacheStats{};
	}

	size_t Font::GetAtlasByteSize() const {
		return static_cast<size_t>(m_AtlasWidth) * m_AtlasHeight
			+ (m_UnicodeCache ? m_UnicodeCache->Bytes : 0) + (m_OutlineCache ? m_OutlineCache->Bytes : 0);
	}

	float Font::GetKerning(uint32_t a, uint32_t b) const {
        const auto* left = GetGlyphSource(a);
        const auto* right = GetGlyphSource(b);
        if (left != right) return 0.0f;
        if (left != this) return left->GetKerning(a, b) * (m_PixelSize / left->m_PixelSize);
		if (!m_HasKerning || m_StbFontInfoStorage.empty() || m_StbScale == 0.0f) return 0.0f;
		if (a - k_KernFirst < k_KernSpan && b - k_KernFirst < k_KernSpan
			&& m_GlyphIndices[a] != 0 && m_GlyphIndices[b] != 0) {
			if (m_AsciiKerning.empty()) return 0.0f;
			return m_AsciiKerning[size_t(a - k_KernFirst) * k_KernSpan + (b - k_KernFirst)] * m_StbScale;
		}
		const stbtt_fontinfo* font = reinterpret_cast<const stbtt_fontinfo*>(m_StbFontInfoStorage.data());
		auto resolveGlyph = [&](uint32_t codepoint) {
			if (!TextEncoding::IsScalar(codepoint)) codepoint = TextEncoding::k_ReplacementCodepoint;
			int index = codepoint < m_GlyphIndices.size() ? m_GlyphIndices[codepoint] : stbtt_FindGlyphIndex(font, int(codepoint));
			if (index == 0) {
				codepoint = TextEncoding::k_ReplacementCodepoint;
				index = stbtt_FindGlyphIndex(font, static_cast<int>(codepoint));
			}
			if (m_UnicodeCache && (m_UnicodeCache->AtCapacity || m_UnicodeCache->Glyphs.size() >= k_MaxUnicodeCachedGlyphs)
				&& !IsBakedCodepoint(codepoint)
				&& !m_UnicodeCache->Glyphs.contains(codepoint)) return m_GlyphIndices['?'];
			return index != 0 ? index : m_GlyphIndices['?'];
		};
		const int ga = resolveGlyph(a);
		const int gb = resolveGlyph(b);
		return stbtt_GetGlyphKernAdvance(font, ga, gb) * m_StbScale;
	}

	void Font::Cleanup() {
        m_FallbackGlyphs.clear();
		// Join the worker before teardown to avoid an unjoined thread if Font is destroyed mid-bake (worker holds shared_ptr to its result, but join makes teardown deterministic).
		if (m_AsyncBake) {
			if (m_AsyncBake->Worker.joinable()) m_AsyncBake->Worker.join();
			m_AsyncBake.reset();
		}
		if (m_AtlasTexture != 0) {
			DeregisterAtlas(m_AtlasTexture);
			m_AtlasTexture = 0;
		}
		m_UnicodeCache.reset();
		m_OutlineCache.reset();
		// Shaped results point into the glyph tables cleared here.
		m_Shaping.reset();
		m_TtfBuffer.reset();
		m_Glyphs.clear();
		m_AsciiKerning.clear();
		m_GlyphIndices.clear();
		m_HasKerning = false;
		m_AtlasWidth = 0;
		m_AtlasHeight = 0;
		m_PixelSize = 0.0f;
		m_Ascent = 0.0f;
		m_Descent = 0.0f;
		m_LineHeight = 0.0f;
		m_StbScale = 0.0f;
		m_StbFontInfoStorage.clear();
		m_Filepath.clear();
	}

}  // namespace Funke
