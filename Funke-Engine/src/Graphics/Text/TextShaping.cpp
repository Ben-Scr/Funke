#include "pch.hpp"
#include "Graphics/Text/TextShaping.hpp"
#include "Graphics/Text/TextSelection.hpp"

#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/GraphemeBreak.hpp"
#include "Graphics/Text/TextEncoding.hpp"

#include <algorithm>

namespace Funke {
	namespace {
		// Layout's synthetic bold widens every character cluster by this share of the font size.
		constexpr float k_BoldWidthPerPixel = 0.035f;

		// Tabs and other controls: empty clusters that layout skips (no width, no letter spacing).
		bool IsSkipped(const ShapedCluster& cluster) {
			return cluster.GlyphCount == 0 && cluster.Advance == 0.0f;
		}

		bool IsSpace(std::string_view text, const ShapedCluster& cluster) {
			return cluster.End == cluster.Begin + 1 && cluster.Begin < text.size() && text[cluster.Begin] == ' ';
		}

		// Visible characters (grapheme clusters) in a shaping cluster: a ligature of "fi" has two, "e" + accent one.
		size_t GraphemeCount(std::string_view text, size_t begin, size_t end) {
			return std::max<size_t>(Graphemes::Count(text, begin, end), 1);
		}

		bool IsBoundary(const std::vector<uint32_t>& boundaries, size_t byte) {
			return std::binary_search(boundaries.begin(), boundaries.end(), static_cast<uint32_t>(byte));
		}

		// One visible character (grapheme cluster) of a one-line text where it is drawn: [X0, X1] from the line's
		// left edge. Its Begin and End are the caret stops on either side.
		struct Piece {
			size_t Begin = 0;
			size_t End = 0;
			float X0 = 0.0f;
			float X1 = 0.0f;
			bool RightToLeft = false;
		};

		// The grapheme clusters of text in drawing order, each with its share of its shaping cluster's width (ligatures
		// split evenly), placed exactly as layout places the clusters (letter spacing before every cluster but the
		// first). A grapheme that shaping split over several clusters (a mark from another font) becomes one piece.
		float VisualPieces(const Font& font, std::string_view text, TextShaping::LineRange line, float letterSpacing, bool bold,
			const ShapedText& shaped, const std::vector<uint32_t>& boundaries, std::vector<Piece>& out) {
			out.clear();
			const size_t lineEnd = std::min(line.End, text.size());
			thread_local std::vector<uint32_t> t_Order;
			TextShaping::VisualOrder(shaped, text, shaped.FirstClusterAt(line.Begin), shaped.FirstClusterAt(lineEnd), t_Order);
			float pen = 0.0f;
			int count = 0;
			for (const uint32_t index : t_Order) {
				const ShapedCluster& cluster = shaped.Clusters[index];
				const bool skipped = IsSkipped(cluster);
				if (!skipped && count > 0) pen += letterSpacing;
				const float advance = skipped ? 0.0f : TextShaping::ClusterAdvance(font, cluster, bold);
				// Grapheme boundaries inside the cluster split it; the cluster's own edges always do.
				const auto first = std::upper_bound(boundaries.begin(), boundaries.end(), cluster.Begin);
				const auto last = std::lower_bound(first, boundaries.end(), cluster.End);
				const size_t characters = static_cast<size_t>(last - first) + 1;
				const float share = advance / static_cast<float>(characters);
				size_t begin = cluster.Begin;
				for (size_t k = 0; k < characters; ++k) {
					Piece piece;
					piece.Begin = begin;
					piece.End = k + 1 < characters ? first[static_cast<std::ptrdiff_t>(k)] : cluster.End;
					piece.RightToLeft = cluster.RightToLeft;
					// Within a right-to-left cluster the first character is the rightmost one.
					const float offset = static_cast<float>(cluster.RightToLeft ? characters - 1 - k : k) * share;
					piece.X0 = pen + offset;
					piece.X1 = piece.X0 + share;
					// Continues the grapheme of the piece drawn just before it: one piece, one pair of caret stops.
					Piece* previous = out.empty() ? nullptr : &out.back();
					if (previous && previous->RightToLeft == piece.RightToLeft
						&& ((previous->End == piece.Begin && !IsBoundary(boundaries, piece.Begin))
							|| (piece.End == previous->Begin && !IsBoundary(boundaries, previous->Begin)))) {
						previous->Begin = std::min(previous->Begin, piece.Begin);
						previous->End = std::max(previous->End, piece.End);
						previous->X0 = std::min(previous->X0, piece.X0);
						previous->X1 = std::max(previous->X1, piece.X1);
					} else {
						out.push_back(piece);
					}
					begin = piece.End;
				}
				pen += advance;
				if (!skipped) ++count;
			}
			return pen;
		}

		void VisualPieces(const Font& font, std::string_view text, TextShaping::LineRange line, float letterSpacing, bool bold,
			TextDirection direction, std::vector<Piece>& out) {
			thread_local std::vector<uint32_t> t_Boundaries;
			Graphemes::Boundaries(text, t_Boundaries);
			VisualPieces(font, text, line, letterSpacing, bold, font.Shape(text, direction), t_Boundaries, out);
		}

		float PieceCaretX(const std::vector<Piece>& pieces, size_t byte) {
			// Before the character at byte: its leading edge (the right one in right-to-left text).
			for (const Piece& piece : pieces) {
				if (piece.Begin == byte) return piece.RightToLeft ? piece.X1 : piece.X0;
			}
			// At the end (or inside a character): after the previous character, its trailing edge.
			for (const Piece& piece : pieces) {
				if (piece.End == byte || (piece.Begin < byte && byte < piece.End)) return piece.RightToLeft ? piece.X0 : piece.X1;
			}
			return 0.0f;
		}

		void AppendSpans(const std::vector<Piece>& pieces, size_t begin, size_t end, float letterSpacing,
			std::vector<std::pair<float, float>>& out) {
			for (const Piece& piece : pieces) {
				if (piece.Begin < begin || piece.End > end || piece.X1 <= piece.X0) continue;
				// Pieces come left to right; a touching one (letter spacing apart at most) extends the last span.
				if (!out.empty() && piece.X0 - out.back().second <= std::max(letterSpacing, 0.0f) + 0.01f) {
					out.back().second = std::max(out.back().second, piece.X1);
				} else {
					out.emplace_back(piece.X0, piece.X1);
				}
			}
		}
	}

	size_t ShapedText::FirstClusterAt(size_t byte) const {
		const auto it = std::lower_bound(Clusters.begin(), Clusters.end(), byte,
			[](const ShapedCluster& cluster, size_t value) { return cluster.Begin < value; });
		return static_cast<size_t>(it - Clusters.begin());
	}

	namespace TextShaping {
		float ClusterAdvance(const Font& font, const ShapedCluster& cluster, bool bold) {
			if (IsSkipped(cluster)) return 0.0f;
			return cluster.Advance + (bold ? font.GetPixelSize() * k_BoldWidthPerPixel : 0.0f);
		}

		float MeasureRange(const Font& font, std::string_view text, size_t begin, size_t end, float letterSpacing, bool bold,
			TextDirection direction) {
			const ShapedText& shaped = font.Shape(text, direction);
			float width = 0.0f;
			int count = 0;
			for (size_t c = shaped.FirstClusterAt(begin); c < shaped.Clusters.size() && shaped.Clusters[c].Begin < end; ++c) {
				const ShapedCluster& cluster = shaped.Clusters[c];
				if (IsSkipped(cluster)) continue;
				if (count > 0) width += letterSpacing;
				width += ClusterAdvance(font, cluster, bold);
				++count;
			}
			return width;
		}

		float MeasureUpToByte(const Font& font, std::string_view text, size_t byte, float letterSpacing, bool bold,
			TextDirection direction) {
			if (byte == 0) return 0.0f;
			byte = std::min(byte, text.size());
			const ShapedText& shaped = font.Shape(text, direction);
			float width = 0.0f;
			int count = 0;
			for (const ShapedCluster& cluster : shaped.Clusters) {
				if (cluster.Begin >= byte) break;
				if (IsSkipped(cluster)) continue;
				const float spacing = count > 0 ? letterSpacing : 0.0f;
				const float advance = ClusterAdvance(font, cluster, bold);
				if (cluster.End <= byte) {
					width += spacing + advance;
				} else {
					// Inside a ligature: its visible characters (grapheme clusters) share the width evenly.
					const float share = static_cast<float>(Graphemes::Count(text, cluster.Begin, byte))
						/ static_cast<float>(GraphemeCount(text, cluster.Begin, cluster.End));
					width += spacing + advance * share;
				}
				++count;
			}
			return width;
		}

		float CaretX(const Font& font, std::string_view text, LineRange line, size_t byte, float letterSpacing, bool bold,
			TextDirection direction) {
			if (text.empty()) return 0.0f;
			byte = std::min(byte, text.size());
			thread_local std::vector<Piece> t_Pieces;
			VisualPieces(font, text, line, letterSpacing, bold, direction, t_Pieces);
			return PieceCaretX(t_Pieces, byte);
		}

		size_t ByteFromX(const Font& font, std::string_view text, LineRange line, float x, float letterSpacing, bool bold,
			TextDirection direction) {
			const size_t lineBegin = std::min(line.Begin, text.size());
			const size_t lineEnd = std::min(line.End, text.size());
			if (lineBegin >= lineEnd) return lineBegin;
			thread_local std::vector<Piece> t_Pieces;
			VisualPieces(font, text, line, letterSpacing, bold, direction, t_Pieces);
			const Piece* last = nullptr;
			for (const Piece& piece : t_Pieces) {
				if (piece.X1 <= piece.X0) continue;
				last = &piece;
				if (x >= piece.X1) continue;
				// The half of the character x falls in picks the stop on that side, in reading order.
				const bool leftHalf = x < (piece.X0 + piece.X1) * 0.5f;
				return leftHalf != piece.RightToLeft ? piece.Begin : piece.End;
			}
			// Right of everything: the stop at the right edge of the rightmost character.
			if (!last) return x <= 0.0f ? lineBegin : lineEnd;
			return last->RightToLeft ? last->Begin : last->End;
		}

		void SelectionSpans(const Font& font, std::string_view text, LineRange line, size_t begin, size_t end, float letterSpacing,
			bool bold, TextDirection direction, std::vector<std::pair<float, float>>& out) {
			out.clear();
			if (begin >= end || text.empty()) return;
			thread_local std::vector<Piece> t_Pieces;
			VisualPieces(font, text, line, letterSpacing, bold, direction, t_Pieces);
			AppendSpans(t_Pieces, begin, end, letterSpacing, out);
		}

		SelectionMetrics::SelectionMetrics(const Font& font, std::string_view text, float letterSpacing, bool bold, TextDirection direction)
			: m_Font(font), m_Text(text), m_Shaped(font.Shape(text, direction)), m_LetterSpacing(letterSpacing), m_Bold(bold) {
			Graphemes::Boundaries(text, m_Boundaries);
		}

		SelectionMetrics::Line SelectionMetrics::Measure(LineRange line, size_t begin, size_t end,
			std::vector<std::pair<float, float>>& spans) const {
			thread_local std::vector<Piece> t_Pieces;
			const float width = VisualPieces(m_Font, m_Text, line, m_LetterSpacing, m_Bold, m_Shaped, m_Boundaries, t_Pieces);
			spans.clear();
			if (begin < end) AppendSpans(t_Pieces, begin, end, m_LetterSpacing, spans);
			return { width, PieceCaretX(t_Pieces, std::min(line.End, m_Text.size())) };
		}

		void VisualOrder(const ShapedText& shaped, std::string_view text, size_t first, size_t last, std::vector<uint32_t>& out) {
			out.clear();
			last = std::min(last, shaped.Clusters.size());
			if (first >= last) return;
			thread_local std::vector<uint8_t> t_Levels;
			t_Levels.clear();
			for (size_t i = first; i < last; ++i) {
				out.push_back(static_cast<uint32_t>(i));
				t_Levels.push_back(shaped.Clusters[i].Level);
			}
			const size_t count = out.size();
			// L1: tabs (segment separators), the spaces before them, and the spaces ending the line take the paragraph level.
			bool trailing = true;
			for (size_t k = count; k-- > 0;) {
				const ShapedCluster& cluster = shaped.Clusters[out[k]];
				const bool separator = IsSkipped(cluster) && !cluster.LineBreak;
				if (separator || cluster.LineBreak) {
					t_Levels[k] = cluster.BaseLevel;
					trailing = true;
				} else if (trailing && IsSpace(text, cluster)) {
					t_Levels[k] = cluster.BaseLevel;
				} else {
					trailing = false;
				}
			}
			// L2: from the highest level down to the lowest odd one, reverse every run at or above that level.
			uint8_t highest = 0;
			uint8_t lowest = 0xFF;
			for (const uint8_t level : t_Levels) {
				highest = std::max(highest, level);
				lowest = std::min(lowest, level);
			}
			const uint8_t lowestOdd = static_cast<uint8_t>(lowest | 1u);
			for (int level = highest; level >= lowestOdd; --level) {
				for (size_t i = 0; i < count;) {
					if (t_Levels[i] < level) { ++i; continue; }
					size_t j = i;
					while (j < count && t_Levels[j] >= level) ++j;
					std::reverse(out.begin() + static_cast<std::ptrdiff_t>(i), out.begin() + static_cast<std::ptrdiff_t>(j));
					std::reverse(t_Levels.begin() + static_cast<std::ptrdiff_t>(i), t_Levels.begin() + static_cast<std::ptrdiff_t>(j));
					i = j;
				}
			}
		}
	}
}
