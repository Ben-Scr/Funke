#pragma once

#include "Graphics/Text/Font.hpp"

#include <algorithm>
#include <span>

namespace Funke::FontRaster {

	struct Glyph {
		GlyphMetrics Metrics;
		// One coverage byte per pixel, or four premultiplied RGBA bytes when Color is set.
		std::vector<uint8_t> Bitmap;
		bool Color = false;
		uint32_t Codepoint = 0;
		int Width = 0;
		int Height = 0;
	};

	FUNKE_API bool Rasterize(std::span<const uint8_t> bytes, float pixelSize, uint32_t codepoint, Glyph& out);
	// The same by glyph index (what shaping returns); out.Codepoint stays 0.
	FUNKE_API bool RasterizeGlyphIndex(std::span<const uint8_t> bytes, float pixelSize, uint32_t glyphIndex, Glyph& out);
	// A color glyph (COLR emoji) as premultiplied RGBA; false without Funke.TextShaping or color data for it.
	FUNKE_API bool RasterizeColor(std::span<const uint8_t> bytes, float pixelSize, uint32_t codepoint, Glyph& out);

	// Coverage of a shape grown by radius pixels on all sides (round corners, antialiased). Same size as the input, which
	// needs empty space around the shape.
	FUNKE_API void Grow(std::span<const uint8_t> coverage, int width, int height, float radius, std::vector<uint8_t>& out);
	// The glyph grown by radius pixels as a coverage bitmap; color glyphs grow their silhouette.
	FUNKE_API bool RasterizeOutline(std::span<const uint8_t> bytes, float pixelSize, uint32_t glyphIndex, bool color, float radius, Glyph& out);

	class AtlasShelf {
	public:
		explicit AtlasShelf(int side) : m_Side(side) {}

		bool Place(int width, int height, int& x, int& y) {
			if (width <= 0 || height <= 0 || width > m_Side - 2 || height > m_Side - 2) return false;
			int nextX = m_X;
			int nextY = m_Y;
			int rowHeight = m_RowHeight;
			if (nextX + width + 2 > m_Side) {
				nextX = 0;
				nextY += rowHeight;
				rowHeight = 0;
			}
			if (nextY + height + 2 > m_Side) return false;
			x = nextX + 1;
			y = nextY + 1;
			m_X = nextX + width + 2;
			m_Y = nextY;
			m_RowHeight = std::max(rowHeight, height + 2);
			return true;
		}

		int GetSide() const { return m_Side; }

	private:
		int m_Side;
		int m_X = 0;
		int m_Y = 0;
		int m_RowHeight = 0;
	};
}
