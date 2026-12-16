#pragma once
#include "Core/Export.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

// Extended grapheme clusters (Unicode UAX #29): what a reader sees as one character, such as "e" plus a combining
// accent, a Hangul syllable from jamo, a flag from two regional indicators or an emoji ZWJ sequence. Caret stops,
// Backspace/Delete and line wrapping use these boundaries so they never split a visible character. Text is UTF-8;
// offsets are bytes. Invalid bytes count as one character each, as TextEncoding::DecodeUtf8 decodes them.
namespace Funke::Graphemes {

	// Version of the Unicode Character Database the break table was generated from.
	FUNKE_API const char* UnicodeVersion();

	// Incremental segmenter: feed codepoints in string order; BreakBefore tells whether a cluster boundary precedes
	// each one (always true for the first).
	class FUNKE_API Segmenter {
	public:
		bool BreakBefore(uint32_t codepoint);

	private:
		uint8_t m_Previous = 0xFF;
		uint8_t m_Emoji = 0;
		uint8_t m_Conjunct = 0;
		uint32_t m_RegionalCount = 0;
	};

	// Whether byte is a cluster boundary: 0, text.size() and every offset between two clusters.
	FUNKE_API bool IsBoundary(std::string_view text, size_t byte);
	// The first boundary after byte (text.size() at or past the end).
	FUNKE_API size_t NextBoundary(std::string_view text, size_t byte);
	// The last boundary before byte (0 at or before the start).
	FUNKE_API size_t PreviousBoundary(std::string_view text, size_t byte);
	// Number of clusters in text[begin, end); begin and end are treated as boundaries.
	FUNKE_API size_t Count(std::string_view text, size_t begin, size_t end);
	// Byte offset after index complete clusters, clamped to text.size().
	FUNKE_API size_t BoundaryAt(std::string_view text, size_t index);
	// Every boundary of text in increasing order, including 0 and text.size() (only 0 for empty text).
	FUNKE_API void Boundaries(std::string_view text, std::vector<uint32_t>& out);
}
