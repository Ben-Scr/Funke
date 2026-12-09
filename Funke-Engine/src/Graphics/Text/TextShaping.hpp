#pragma once
#include "Core/Export.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace Funke {
	struct GlyphMetrics;
	class Font;

	// Base direction of a paragraph for the Unicode Bidirectional Algorithm. Auto takes it from the paragraph's first
	// strong character (Arabic/Hebrew -> right to left, Latin -> left to right; left to right when there is none).
	enum class TextDirection : uint8_t {
		Auto = 0,
		LeftToRight,
		RightToLeft
	};

	// One glyph as shaping placed it; pixels at the shaping font's baked size, y up.
	struct ShapedGlyph {
		// Atlas entry to draw; null for glyphs without ink (spaces still advance).
		const GlyphMetrics* Metrics = nullptr;
		float Advance = 0.0f;
		float XOffset = 0.0f;
		float YOffset = 0.0f;
		// Index in the font that drew it (this font or a fallback); 0 for the replacement of a missing character.
		uint32_t GlyphIndex = 0;
	};

	// The smallest piece shaping keeps together: a letter, a ligature ("fi"), a base letter with its marks. Clusters
	// are in logical (string) order; [Begin, End) are byte offsets into the shaped string.
	struct ShapedCluster {
		uint32_t Begin = 0;
		uint32_t End = 0;
		// Glyphs [FirstGlyph, FirstGlyph + GlyphCount) of ShapedText::Glyphs, in visual order.
		uint32_t FirstGlyph = 0;
		uint32_t GlyphCount = 0;
		float Advance = 0.0f;
		// Clusters of one run share font, script and bidi level.
		uint32_t Run = 0;
		// Bidi embedding level (odd = right to left) and the level of its paragraph.
		uint8_t Level = 0;
		uint8_t BaseLevel = 0;
		bool RightToLeft = false;
		// '\n': ends a line and a paragraph; tabs and other control characters are empty clusters too.
		bool LineBreak = false;
	};

	struct FUNKE_API ShapedText {
		std::vector<ShapedCluster> Clusters;
		std::vector<ShapedGlyph> Glyphs;

		// First cluster whose Begin is at or after byte; Clusters.size() when none.
		size_t FirstClusterAt(size_t byte) const;
	};

	// Measuring helpers shared by layout, caret and hit testing, so all agree with what is drawn. text is one line (or
	// the string a line was taken from, with begin/end); positions are pixels at the font's size from the line's left.
	namespace TextShaping {
		// Advance of a cluster as layout uses it: glyph advances plus the synthetic bold widening.
		FUNKE_API float ClusterAdvance(const Font& font, const ShapedCluster& cluster, bool bold);

		// Width of text[begin, end) of one line: cluster advances plus letterSpacing between clusters.
		FUNKE_API float MeasureRange(const Font& font, std::string_view text, size_t begin, size_t end, float letterSpacing, bool bold,
			TextDirection direction = TextDirection::Auto);

		// Width of the characters before byte in string order (ignores bidi reordering): a line's width when byte is its end.
		FUNKE_API float MeasureUpToByte(const Font& font, std::string_view text, size_t byte, float letterSpacing, bool bold,
			TextDirection direction = TextDirection::Auto);

		// The line text[lineBegin, lineEnd) of a shaped text, as layout draws it (same paragraphs, levels and order).
		struct LineRange {
			size_t Begin = 0;
			size_t End = std::string_view::npos;
		};

		// Where the caret for byte (a stop before that character) is drawn on the line: the leading edge of the
		// character at byte, which is its right side in right-to-left text; at the line's end, the trailing edge of
		// the last character. Inside a ligature the cluster is split evenly over its characters.
		FUNKE_API float CaretX(const Font& font, std::string_view text, LineRange line, size_t byte, float letterSpacing, bool bold,
			TextDirection direction = TextDirection::Auto);

		// The caret stop (a byte of text) nearest to x on the line, following the visual order (bidi aware).
		FUNKE_API size_t ByteFromX(const Font& font, std::string_view text, LineRange line, float x, float letterSpacing, bool bold,
			TextDirection direction = TextDirection::Auto);

		// The x ranges covering the characters of text[begin, end) on the line: one range for one direction, several
		// where right-to-left and left-to-right runs interleave. Sorted left to right, touching ranges merged.
		FUNKE_API void SelectionSpans(const Font& font, std::string_view text, LineRange line, size_t begin, size_t end,
			float letterSpacing, bool bold, TextDirection direction, std::vector<std::pair<float, float>>& out);

		// Indices of the clusters [first, last) of one line in the order they are drawn, by the Unicode bidi rules L1
		// (trailing spaces take the paragraph's level) and L2 (reverse every run at or above each odd level).
		FUNKE_API void VisualOrder(const ShapedText& shaped, std::string_view text, size_t first, size_t last, std::vector<uint32_t>& out);
	}
}
