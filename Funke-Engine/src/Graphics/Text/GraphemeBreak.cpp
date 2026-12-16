#include "pch.hpp"
#include "Graphics/Text/GraphemeBreak.hpp"

#include "Graphics/Text/TextEncoding.hpp"

#include <algorithm>

namespace Funke::Graphemes {
	namespace {
		struct GraphemeRange {
			uint32_t First;
			uint32_t Last;
			uint8_t Value;
		};

#include "Graphics/Text/GraphemeBreakTable.inl"

		// Grapheme_Cluster_Break values in the order the generator writes them.
		enum Property : uint8_t {
			Other = 0, CR, LF, Control, Extend, ZWJ, RegionalIndicator, Prepend, SpacingMark, L, V, T, LV, LVT
		};
		enum Conjunct : uint8_t { InCBNone = 0, InCBLinker, InCBConsonant, InCBExtend };
		constexpr uint8_t k_ExtendedPictographic = 0x10;

		uint8_t Lookup(uint32_t codepoint) {
			if (codepoint < 0x80) {
				if (codepoint == '\n') return LF;
				if (codepoint == '\r') return CR;
				return codepoint < 0x20 || codepoint == 0x7F ? Control : Other;
			}
			const auto it = std::upper_bound(std::begin(k_GraphemeRanges), std::end(k_GraphemeRanges), codepoint,
				[](uint32_t value, const GraphemeRange& range) { return value < range.First; });
			if (it == std::begin(k_GraphemeRanges)) return 0;
			const GraphemeRange& range = *(it - 1);
			return codepoint <= range.Last ? range.Value : 0;
		}

		bool IsControlLike(uint8_t property) {
			return property == CR || property == LF || property == Control;
		}

		// A byte offset at or before pos where segmentation can start fresh: after a control other than CR (GB4), or
		// between two ASCII characters that are not CR LF (no rule joins them and no state carries over).
		size_t SafeStart(std::string_view text, size_t pos) {
			pos = std::min(pos, text.size());
			for (size_t p = pos; p > 0; --p) {
				const auto before = static_cast<unsigned char>(text[p - 1]);
				if (before >= 0x80 || before == '\r') continue;
				if (before < 0x20 || before == 0x7F) return p;
				if (p < text.size() && static_cast<unsigned char>(text[p]) < 0x80) return p;
			}
			return 0;
		}

		// Calls visit(offset, breakBefore) for each character from start on until visit returns false.
		template<class TVisit>
		void Walk(std::string_view text, size_t start, TVisit&& visit) {
			Segmenter segmenter;
			for (size_t i = start; i < text.size();) {
				uint32_t codepoint = 0;
				int length = 0;
				if (!TextEncoding::DecodeUtf8(text, i, codepoint, length) || length <= 0) return;
				if (!visit(i, segmenter.BreakBefore(codepoint))) return;
				i += static_cast<size_t>(length);
			}
		}
	}

	const char* UnicodeVersion() {
		return FUNKE_GRAPHEME_UNICODE_VERSION;
	}

	bool Segmenter::BreakBefore(uint32_t codepoint) {
		const uint8_t value = Lookup(codepoint);
		const uint8_t property = value & 0x0F;
		const uint8_t conjunct = static_cast<uint8_t>(value >> 5);
		const bool pictographic = (value & k_ExtendedPictographic) != 0;
		bool breaks = true;
		if (m_Previous != 0xFF) {
			const uint8_t previous = m_Previous & 0x0F;
			if (previous == CR && property == LF) breaks = false;                                                    // GB3
			else if (IsControlLike(previous) || IsControlLike(property)) breaks = true;                               // GB4, GB5
			else if (previous == L && (property == L || property == V || property == LV || property == LVT)) breaks = false; // GB6
			else if ((previous == LV || previous == V) && (property == V || property == T)) breaks = false;           // GB7
			else if ((previous == LVT || previous == T) && property == T) breaks = false;                             // GB8
			else if (property == Extend || property == ZWJ || property == SpacingMark) breaks = false;                // GB9, GB9a
			else if (previous == Prepend) breaks = false;                                                             // GB9b
			else if (m_Conjunct == 2 && conjunct == InCBConsonant) breaks = false;                                    // GB9c
			else if (m_Emoji == 2 && pictographic) breaks = false;                                                    // GB11
			else if (previous == RegionalIndicator && property == RegionalIndicator && (m_RegionalCount & 1u)) breaks = false; // GB12, GB13
		}
		// GB9c state: 1 after a conjunct consonant and its extends, 2 once a linker (virama) followed.
		if (conjunct == InCBConsonant) m_Conjunct = 1;
		else if (m_Conjunct != 0 && conjunct == InCBLinker) m_Conjunct = 2;
		else if (m_Conjunct == 0 || conjunct != InCBExtend) m_Conjunct = 0;
		// GB11 state: 1 after a pictographic and its extends, 2 right after a ZWJ that follows them.
		if (pictographic) m_Emoji = 1;
		else if (m_Emoji == 1 && property == Extend) m_Emoji = 1;
		else if (m_Emoji == 1 && property == ZWJ) m_Emoji = 2;
		else m_Emoji = 0;
		m_RegionalCount = property == RegionalIndicator ? m_RegionalCount + 1 : 0;
		m_Previous = value;
		return breaks;
	}

	bool IsBoundary(std::string_view text, size_t byte) {
		if (byte == 0 || byte >= text.size()) return true;
		const size_t start = SafeStart(text, byte);
		if (start == byte) return true;
		bool result = false;
		Walk(text, start, [&](size_t offset, bool breaks) {
			if (offset < byte) return true;
			result = offset == byte && breaks;
			return false;
		});
		return result;
	}

	size_t NextBoundary(std::string_view text, size_t byte) {
		if (byte >= text.size()) return text.size();
		size_t result = text.size();
		Walk(text, SafeStart(text, byte), [&](size_t offset, bool breaks) {
			if (offset <= byte || !breaks) return true;
			result = offset;
			return false;
		});
		return result;
	}

	size_t PreviousBoundary(std::string_view text, size_t byte) {
		if (byte == 0 || text.empty()) return 0;
		byte = std::min(byte, text.size());
		const size_t start = SafeStart(text, byte - 1);
		size_t result = start;
		Walk(text, start, [&](size_t offset, bool breaks) {
			if (offset >= byte) return false;
			if (breaks) result = offset;
			return true;
		});
		return result;
	}

	size_t Count(std::string_view text, size_t begin, size_t end) {
		end = std::min(end, text.size());
		if (begin >= end) return 0;
		size_t count = 1;
		Walk(text, SafeStart(text, begin), [&](size_t offset, bool breaks) {
			if (offset >= end) return false;
			if (offset > begin && breaks) ++count;
			return true;
		});
		return count;
	}

	size_t BoundaryAt(std::string_view text, size_t index) {
		if (index == 0) return 0;
		size_t result = text.size();
		Walk(text, 0, [&](size_t offset, bool breaks) {
			if (!breaks || offset == 0 || --index != 0) return true;
			result = offset;
			return false;
		});
		return result;
	}

	void Boundaries(std::string_view text, std::vector<uint32_t>& out) {
		out.clear();
		Walk(text, 0, [&](size_t offset, bool breaks) {
			if (breaks) out.push_back(static_cast<uint32_t>(offset));
			return true;
		});
		if (out.empty() || out.back() != text.size()) out.push_back(static_cast<uint32_t>(text.size()));
	}
}
