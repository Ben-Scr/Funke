#pragma once
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/GraphemeBreak.hpp"
#include "Graphics/Text/TextEncoding.hpp"
#include "Graphics/Text/TextShaping.hpp"
#include "Utils/CharConv.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <concepts>
#include <type_traits>
#include <functional>
#include <iterator>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Funke::TextLayout {

	struct Settings {
		float LetterSpacing = 0.0f;
		float LineSpacing = 0.0f;
		float WrapWidth = 0.0f;
		TextWrapMode Wrap = TextWrapMode::None;
		TextAlignment Align = TextAlignment::Left;
		TextVerticalAlignment VAlign = TextVerticalAlignment::Top;
		bool RichText = false;
		float FontSize = 32.0f;
		bool Bold = false, Italic = false;
		// Base direction of each paragraph for bidi reordering.
		TextDirection Direction = TextDirection::Auto;
		// Outline radius in the layout's units; above zero the layout gets Outlines.
		float Outline = 0.0f;

		bool operator==(const Settings&) const = default;
	};

	struct Glyph {
		float X0, Y0, X1, Y1;
		float U0, V0, U1, V1;
		unsigned Atlas;
		Color Tint{};
		bool HasColor = false;
		float ShearTop = 0.0f, ShearBottom = 0.0f;
		// From an RGBA emoji page: drawn in its own colors (GlyphMetrics::Color).
		bool ColorGlyph = false;
	};

	struct Layout {
		std::vector<Glyph> Glyphs;
		// Each glyph grown by Settings::Outline. Left empty when one of them can't be made.
		std::vector<Glyph> Outlines;
		// Metrics behind Glyphs, held only while outlines are built.
		std::vector<const GlyphMetrics*> Sources;
		Vec2 Min{ 0.0f, 0.0f };
		Vec2 Max{ 0.0f, 0.0f };
		Vec2 NaturalSize{};
		float Top = 0.0f, Bottom = 0.0f;
	};

	struct RichStyle {
		float Scale = 1.0f;
		Color Tint{};
		bool HasColor = false, Bold = false, Italic = false;
	};

	struct RichCharacter {
		uint32_t Codepoint;
		size_t Begin, End;
		RichStyle Style;
	};

	inline bool ParseColor(std::string_view value, Color& color) {
		if (value == "red") value = "#ff0000";
		else if (value == "green") value = "#00ff00";
		else if (value == "blue") value = "#0000ff";
		else if (value == "white") value = "#ffffff";
		else if (value == "black") value = "#000000";
		else if (value == "yellow") value = "#ffff00";
		if ((value.size() != 7 && value.size() != 9) || value[0] != '#') return false;
		uint32_t rgba = 0;
		const auto result = std::from_chars(value.data() + 1, value.data() + value.size(), rgba, 16);
		if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) return false;
		if (value.size() == 7) rgba = (rgba << 8) | 255;
		color = Color{ float((rgba >> 24) & 255) / 255, float((rgba >> 16) & 255) / 255,
			float((rgba >> 8) & 255) / 255, float(rgba & 255) / 255 };
		return true;
	}

	inline std::vector<RichCharacter> ParseRichText(std::string_view text, float fontSize, bool bold = false, bool italic = false) {
		struct Scope { std::string_view Name; RichStyle Previous; };
		std::vector<Scope> stack;
		std::vector<RichCharacter> characters;
		RichStyle style;
		style.Bold = bold;
		style.Italic = italic;
		const float baseSize = std::isfinite(fontSize) && fontSize > 0.0f ? fontSize : 32.0f;
		for (size_t i = 0; i < text.size();) {
			if (text[i] == '<') {
				const size_t length = text.substr(i, 80).find('>');
				if (length != std::string_view::npos) {
					const auto tag = text.substr(i + 1, length - 1);
					bool accepted = false;
					if (tag.starts_with('/') && !stack.empty() && tag.substr(1) == stack.back().Name) {
						style = stack.back().Previous;
						stack.pop_back();
						accepted = true;
					} else if (stack.size() < 64) {
						RichStyle next = style;
						const size_t equals = tag.find('=');
						const auto name = tag.substr(0, equals);
						auto value = equals == std::string_view::npos ? std::string_view{} : tag.substr(equals + 1);
						if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front())
							value = value.substr(1, value.size() - 2);
						if (tag == "b") { next.Bold = true; accepted = true; }
						else if (tag == "i") { next.Italic = true; accepted = true; }
						else if (name == "color" && ParseColor(value, next.Tint)) { next.HasColor = true; accepted = true; }
						else if (name == "size" && !value.empty()) {
							float size = 0.0f;
							const auto result = CharConv::ParseFloat(value.data(), value.data() + value.size(), size);
							accepted = result.ec == std::errc{} && result.ptr == value.data() + value.size()
								&& std::isfinite(size) && size >= 1.0f && size <= 1024.0f;
							if (accepted) next.Scale = size / baseSize;
						}
						if (accepted) { stack.push_back({ name, style }); style = next; }
					}
					if (accepted) { i += length + 1; continue; }
				}
			}
			const size_t begin = i;
			uint32_t codepoint = 0;
			int length = 0;
			if (text.substr(i, 4) == "&lt;") { codepoint = '<'; length = 4; }
			else if (text.substr(i, 4) == "&gt;") { codepoint = '>'; length = 4; }
			else if (text.substr(i, 5) == "&amp;") { codepoint = '&'; length = 5; }
			else if (!TextEncoding::DecodeUtf8(text, i, codepoint, length)) break;
			i += static_cast<size_t>(length);
			characters.push_back({ codepoint, begin, i, style });
		}
		return characters;
	}

	// Fonts that shape with HarfBuzz (Font); simple test fonts without Shape keep the per-codepoint layout below.
	template<class TFont>
	concept ShapingFont = requires(const TFont& font, std::string_view text) {
		{ font.Shape(text, TextDirection::Auto) } -> std::same_as<const ShapedText&>;
	};

	inline bool IsSkippedCluster(const ShapedCluster& cluster) {
		return cluster.GlyphCount == 0 && cluster.Advance == 0.0f && !cluster.LineBreak;
	}

	inline bool IsSpaceCluster(std::string_view text, const ShapedCluster& cluster) {
		return cluster.End == cluster.Begin + 1 && cluster.Begin < text.size() && text[cluster.Begin] == ' ';
	}

	// A random boundary query may walk the entire preceding Unicode run. Share one
	// segmentation across wrap points, leaving ordinary ASCII lines allocation-free.
	class WrapBoundaries {
	public:
		explicit WrapBoundaries(std::string_view text) : m_Text(text) {}

		bool Contains(size_t byte) {
			if (byte == 0 || byte >= m_Text.size()) return true;
			if (m_Breaks.empty()) {
				if (static_cast<unsigned char>(m_Text[byte - 1]) < 0x80 && static_cast<unsigned char>(m_Text[byte]) < 0x80)
					return Graphemes::IsBoundary(m_Text, byte);
				Graphemes::Boundaries(m_Text, m_Breaks);
			}
			return std::binary_search(m_Breaks.begin(), m_Breaks.end(), byte);
		}

		size_t Cut(size_t byte, size_t lineStart) {
			if (Contains(byte)) return byte;
			if (m_Breaks.empty()) Graphemes::Boundaries(m_Text, m_Breaks);
			const auto after = std::upper_bound(m_Breaks.begin(), m_Breaks.end(), byte);
			const size_t before = *std::prev(after);
			return before > lineStart ? before : *after;
		}

	private:
		std::string_view m_Text;
		std::vector<uint32_t> m_Breaks;
	};

	// Line breaking over shaped clusters: never inside a ligature, between a letter and its marks, or inside any
	// other grapheme cluster (a flag, an emoji ZWJ sequence) that shaping drew as several clusters.
	template<class TFont>
	void VisualLinesShaped(const TFont& font, const ShapedText& shaped, std::string_view text, float letterSpacing,
		TextWrapMode wrapMode, float wrapWidth, std::vector<std::pair<size_t, size_t>>& out, bool bold) {
		out.clear();
		const bool autoWrap = wrapMode != TextWrapMode::None && wrapWidth > 0.0f;
		WrapBoundaries boundaries(text);
		size_t segmentStart = 0;
		while (segmentStart <= text.size()) {
			size_t segmentEnd = text.find('\n', segmentStart);
			if (segmentEnd == std::string_view::npos) segmentEnd = text.size();
			if (!autoWrap || segmentStart >= segmentEnd) out.emplace_back(segmentStart, segmentEnd);
			else {
				size_t lineStart = segmentStart;
				size_t lastBreak = std::string_view::npos;
				float width = 0.0f;
				int count = 0;
				for (size_t c = shaped.FirstClusterAt(segmentStart); c < shaped.Clusters.size() && shaped.Clusters[c].Begin < segmentEnd;) {
					const ShapedCluster& cluster = shaped.Clusters[c];
					if (cluster.GlyphCount == 0 && cluster.Advance == 0.0f) { ++c; continue; }
					float advance = TextShaping::ClusterAdvance(font, cluster, bold);
					if (count > 0) advance += letterSpacing;
					if (width + advance > wrapWidth && count > 0) {
						if (wrapMode == TextWrapMode::Word && lastBreak != std::string_view::npos && lastBreak > lineStart) {
							out.emplace_back(lineStart, lastBreak);
							lineStart = lastBreak + 1;
						} else {
							const size_t cut = boundaries.Cut(cluster.Begin, lineStart);
							out.emplace_back(lineStart, cut);
							lineStart = cut;
						}
						c = shaped.FirstClusterAt(lineStart);
						width = 0.0f;
						lastBreak = std::string_view::npos;
						count = 0;
						continue;
					}
					width += advance;
					if (IsSpaceCluster(text, cluster)) lastBreak = cluster.Begin;
					++count;
					++c;
				}
				if (lineStart < segmentEnd) out.emplace_back(lineStart, segmentEnd);
			}
			if (segmentEnd == text.size()) break;
			segmentStart = segmentEnd + 1;
		}
	}

	template<class TFont>
	void BuildShaped(const TFont& font, std::string_view text, const Settings& settings, Layout& out,
		std::vector<std::pair<size_t, size_t>>& lines) {
		out.Glyphs.clear();
		out.Min = out.Max = Vec2{ 0.0f, 0.0f };
		const ShapedText& shaped = font.Shape(text, settings.Direction);
		VisualLinesShaped(font, shaped, text, settings.LetterSpacing, settings.Wrap, settings.WrapWidth, lines, settings.Bold);
		const float boldWidth = settings.Bold ? font.GetPixelSize() * 0.035f : 0.0f;
		const float lineHeight = font.GetLineHeight() + settings.LineSpacing;
		const float height = lines.empty() ? 0.0f : static_cast<float>(lines.size() - 1) * lineHeight;
		const float offsetY = settings.VAlign == TextVerticalAlignment::Middle ? height * 0.5f
			: settings.VAlign == TextVerticalAlignment::Bottom ? height : 0.0f;
		std::vector<uint32_t> order;
		for (size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
			const auto [begin, end] = lines[lineIndex];
			const size_t firstGlyph = out.Glyphs.size();
			const float baseline = offsetY - static_cast<float>(lineIndex) * lineHeight;
			TextShaping::VisualOrder(shaped, text, shaped.FirstClusterAt(begin), shaped.FirstClusterAt(end), order);
			float penX = 0.0f;
			int count = 0;
			for (const uint32_t index : order) {
				const ShapedCluster& cluster = shaped.Clusters[index];
				if (cluster.GlyphCount == 0 && cluster.Advance == 0.0f) continue;
				if (count > 0) penX += settings.LetterSpacing;
				for (uint32_t g = cluster.FirstGlyph; g < cluster.FirstGlyph + cluster.GlyphCount; ++g) {
					const ShapedGlyph& shapedGlyph = shaped.Glyphs[g];
					const GlyphMetrics* metrics = shapedGlyph.Metrics;
					if (metrics && metrics->Width > 0.0f && metrics->Height > 0.0f) {
						const float x = penX + shapedGlyph.XOffset + metrics->XOffset;
						const float rise = shapedGlyph.YOffset - metrics->YOffset;
						const float y = baseline + rise;
						Glyph rendered{ x, y, x + metrics->Width, y - metrics->Height,
							metrics->U0, metrics->V0, metrics->U1, metrics->V1, metrics->AtlasTexture };
						rendered.ColorGlyph = metrics->Color;
						if (settings.Italic) {
							rendered.ShearTop = rise * 0.2f;
							rendered.ShearBottom = (rise - metrics->Height) * 0.2f;
						}
						out.Glyphs.push_back(rendered);
						if (settings.Bold) {
							rendered.X0 += boldWidth;
							rendered.X1 += boldWidth;
							out.Glyphs.push_back(rendered);
						}
						if (settings.Outline > 0.0f) out.Sources.resize(out.Glyphs.size(), metrics);
					}
					penX += shapedGlyph.Advance;
				}
				penX += boldWidth;
				++count;
			}
			const float offsetX = settings.Align == TextAlignment::Center ? -penX * 0.5f
				: settings.Align == TextAlignment::Right ? -penX : 0.0f;
			for (size_t i = firstGlyph; i < out.Glyphs.size(); ++i) {
				auto& glyph = out.Glyphs[i];
				glyph.X0 += offsetX;
				glyph.X1 += offsetX;
				const float left = glyph.X0 + std::min(glyph.ShearTop, glyph.ShearBottom);
				const float right = glyph.X1 + std::max(glyph.ShearTop, glyph.ShearBottom);
				if (i == 0) {
					out.Min = { left, glyph.Y1 };
					out.Max = { right, glyph.Y0 };
				} else {
					out.Min.x = std::min(out.Min.x, left);
					out.Min.y = std::min(out.Min.y, glyph.Y1);
					out.Max.x = std::max(out.Max.x, right);
					out.Max.y = std::max(out.Max.y, glyph.Y0);
				}
			}
		}
	}

	template<class TFont>
	void BuildRichShaped(const TFont& font, std::string_view text, const Settings& settings, Layout& out,
		std::vector<std::pair<size_t, size_t>>& lines) {
		const auto characters = ParseRichText(text, settings.FontSize, settings.Bold, settings.Italic);
		// Shaped as plain text (tags removed), so a ligature or an Arabic word stays joined across style tags.
		std::string plain;
		std::vector<uint32_t> charStart;
		charStart.reserve(characters.size());
		for (const auto& c : characters) {
			charStart.push_back(static_cast<uint32_t>(plain.size()));
			TextEncoding::AppendUtf8(plain, c.Codepoint);
		}
		const ShapedText& shaped = font.Shape(plain, settings.Direction);
		auto charAt = [&](uint32_t byte) {
			return static_cast<size_t>(std::upper_bound(charStart.begin(), charStart.end(), byte) - charStart.begin()) - 1;
		};
		// A cluster's style is its first character's.
		const size_t unitCount = shaped.Clusters.size();
		std::vector<size_t> firstChar(unitCount), endChar(unitCount);
		for (size_t u = 0; u < unitCount; ++u) {
			const ShapedCluster& cluster = shaped.Clusters[u];
			firstChar[u] = charAt(cluster.Begin);
			endChar[u] = cluster.End > cluster.Begin ? charAt(cluster.End - 1) + 1 : firstChar[u] + 1;
		}
		auto styleOf = [&](size_t u) -> const RichStyle& { return characters[firstChar[u]].Style; };

		struct Row { size_t Begin, End; float Width, Scale; };
		std::vector<Row> rows;
		const float boldWidth = font.GetPixelSize() * 0.035f;
		auto advance = [&](size_t u, size_t begin) {
			const ShapedCluster& cluster = shaped.Clusters[u];
			if (cluster.GlyphCount == 0 && cluster.Advance == 0.0f) return 0.0f;
			const RichStyle& style = styleOf(u);
			float width = (cluster.Advance + (style.Bold ? boldWidth : 0.0f)) * style.Scale;
			if (u > begin) width += settings.LetterSpacing;
			return width;
		};
		auto addRow = [&](size_t begin, size_t end) {
			float width = 0.0f, scale = 0.0f;
			for (size_t u = begin; u < end; ++u) {
				width += advance(u, begin);
				scale = std::max(scale, styleOf(u).Scale);
			}
			if (scale == 0.0f) scale = begin < unitCount ? styleOf(begin).Scale : 1.0f;
			rows.push_back({ begin, end, width, scale });
		};
		const bool wrap = settings.Wrap != TextWrapMode::None && settings.WrapWidth > 0.0f;
		size_t begin = 0, lastBreak = std::string_view::npos;
		float width = 0.0f;
		WrapBoundaries boundaries(plain);
		for (size_t u = 0; u < unitCount;) {
			if (shaped.Clusters[u].LineBreak) {
				addRow(begin, u++);
				begin = u; width = 0.0f; lastBreak = std::string_view::npos;
				continue;
			}
			const float nextWidth = width + advance(u, begin);
			if (wrap && nextWidth > settings.WrapWidth && u > begin) {
				const bool word = settings.Wrap == TextWrapMode::Word && lastBreak != std::string_view::npos && lastBreak > begin;
				// Character breaks stay on grapheme boundaries, backing off (or, if the line has none, moving on).
				size_t cut = u;
				if (!word) {
					auto inside = [&](size_t k) { return !boundaries.Contains(shaped.Clusters[k].Begin); };
					while (cut > begin + 1 && inside(cut)) --cut;
					while (cut < unitCount && inside(cut)) ++cut;
				}
				if (!word && cut == unitCount) break;
				addRow(begin, word ? lastBreak : cut);
				begin = word ? lastBreak + 1 : cut;
				u = begin; width = 0.0f; lastBreak = std::string_view::npos;
				continue;
			}
			width = nextWidth;
			if (IsSpaceCluster(plain, shaped.Clusters[u])) lastBreak = u;
			++u;
		}
		addRow(begin, unitCount);
		out = {};
		lines.clear();
		float baseline = 0.0f;
		std::vector<uint32_t> order;
		for (size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex) {
			const auto& row = rows[rowIndex];
			if (rowIndex > 0) {
				const float previousScale = rows[rowIndex - 1].Scale;
				baseline -= (font.GetLineHeight() - font.GetAscent()) * previousScale
					+ font.GetAscent() * row.Scale + settings.LineSpacing;
			}
			const size_t lineBegin = row.Begin < unitCount ? characters[firstChar[row.Begin]].Begin : text.size();
			lines.emplace_back(lineBegin, row.End > row.Begin ? characters[endChar[row.End - 1] - 1].End : lineBegin);
			out.NaturalSize.x = std::max(out.NaturalSize.x, row.Width);
			float pen = settings.Align == TextAlignment::Center ? -row.Width * 0.5f
				: settings.Align == TextAlignment::Right ? -row.Width : 0.0f;
			TextShaping::VisualOrder(shaped, plain, row.Begin, row.End, order);
			int count = 0;
			for (const uint32_t u : order) {
				const ShapedCluster& cluster = shaped.Clusters[u];
				if (cluster.GlyphCount == 0 && cluster.Advance == 0.0f) continue;
				const RichStyle& style = styleOf(u);
				const float scale = style.Scale;
				const float bold = style.Bold ? boldWidth * scale : 0.0f;
				if (count > 0) pen += settings.LetterSpacing;
				for (uint32_t g = cluster.FirstGlyph; g < cluster.FirstGlyph + cluster.GlyphCount; ++g) {
					const ShapedGlyph& shapedGlyph = shaped.Glyphs[g];
					const GlyphMetrics* metrics = shapedGlyph.Metrics;
					if (metrics && metrics->Width > 0.0f && metrics->Height > 0.0f) {
						const float x = pen + (shapedGlyph.XOffset + metrics->XOffset) * scale;
						const float y = baseline + (shapedGlyph.YOffset - metrics->YOffset) * scale;
						Glyph glyph{ x, y, x + metrics->Width * scale, y - metrics->Height * scale,
							metrics->U0, metrics->V0, metrics->U1, metrics->V1, metrics->AtlasTexture };
						glyph.ColorGlyph = metrics->Color;
						glyph.Tint = style.Tint;
						glyph.HasColor = style.HasColor;
						if (style.Italic) {
							glyph.ShearTop = (glyph.Y0 - baseline) * 0.2f;
							glyph.ShearBottom = (glyph.Y1 - baseline) * 0.2f;
						}
						out.Glyphs.push_back(glyph);
						if (bold > 0.0f) { glyph.X0 += bold; glyph.X1 += bold; out.Glyphs.push_back(glyph); }
						if (settings.Outline > 0.0f) out.Sources.resize(out.Glyphs.size(), metrics);
					}
					pen += shapedGlyph.Advance * scale;
				}
				pen += bold;
				++count;
			}
		}
		const float offset = settings.VAlign == TextVerticalAlignment::Middle ? -baseline * 0.5f
			: settings.VAlign == TextVerticalAlignment::Bottom ? -baseline : 0.0f;
		out.Top = font.GetAscent() * rows.front().Scale + offset;
		out.Bottom = baseline + font.GetDescent() * rows.back().Scale + offset;
		out.NaturalSize.y = -baseline + font.GetAscent() * rows.front().Scale
			+ (font.GetLineHeight() - font.GetAscent()) * rows.back().Scale;
		bool first = true;
		for (auto& g : out.Glyphs) {
			g.Y0 += offset; g.Y1 += offset;
			const float left = g.X0 + std::min(g.ShearTop, g.ShearBottom);
			const float right = g.X1 + std::max(g.ShearTop, g.ShearBottom);
			if (first) { out.Min = { left, g.Y1 }; out.Max = { right, g.Y0 }; first = false; }
			else {
				out.Min.x = std::min(out.Min.x, left); out.Min.y = std::min(out.Min.y, g.Y1);
				out.Max.x = std::max(out.Max.x, right); out.Max.y = std::max(out.Max.y, g.Y0);
			}
		}
	}

	inline float MaxRichTextScale(std::string_view text, float fontSize) {
		float scale = 1.0f;
		if (text.find("<size=") == std::string_view::npos) return scale;
		for (const auto& character : ParseRichText(text, fontSize))
			scale = std::max(scale, character.Style.Scale);
		return scale;
	}

	template<class TFont>
	void BuildRich(TFont& font, std::string_view text, const Settings& settings, Layout& out,
		std::vector<std::pair<size_t, size_t>>& lines) {
		if constexpr (ShapingFont<std::remove_cvref_t<TFont>>) {
			BuildRichShaped(font, text, settings, out, lines);
			return;
		}
		const auto characters = ParseRichText(text, settings.FontSize, settings.Bold, settings.Italic);
		struct Row { size_t Begin, End; float Width, Scale; };
		std::vector<Row> rows;
		const float boldWidth = font.GetPixelSize() * 0.035f;
		auto advance = [&](size_t i, size_t begin) {
			const auto& c = characters[i];
			const auto* glyph = font.GetGlyph(c.Codepoint);
			if (!glyph) return 0.0f;
			float width = (glyph->XAdvance + (c.Style.Bold ? boldWidth : 0.0f)) * c.Style.Scale;
			if (i > begin) {
				width += settings.LetterSpacing;
				if (characters[i - 1].Style.Scale == c.Style.Scale)
					width += font.GetKerning(characters[i - 1].Codepoint, c.Codepoint) * c.Style.Scale;
			}
			return width;
		};
		auto addRow = [&](size_t begin, size_t end) {
			float width = 0.0f, scale = 0.0f;
			for (size_t i = begin; i < end; ++i) {
				width += advance(i, begin);
				scale = std::max(scale, characters[i].Style.Scale);
			}
			if (scale == 0.0f) scale = begin < characters.size() ? characters[begin].Style.Scale : 1.0f;
			rows.push_back({ begin, end, width, scale });
		};
		const bool wrap = settings.Wrap != TextWrapMode::None && settings.WrapWidth > 0.0f;
		size_t begin = 0, lastBreak = std::string_view::npos;
		float width = 0.0f;
		for (size_t i = 0; i < characters.size();) {
			if (characters[i].Codepoint == '\n') {
				addRow(begin, i++);
				begin = i; width = 0.0f; lastBreak = std::string_view::npos;
				continue;
			}
			const float nextWidth = width + advance(i, begin);
			if (wrap && nextWidth > settings.WrapWidth && i > begin) {
				const bool word = settings.Wrap == TextWrapMode::Word && lastBreak != std::string_view::npos && lastBreak > begin;
				addRow(begin, word ? lastBreak : i);
				begin = word ? lastBreak + 1 : i;
				i = begin; width = 0.0f; lastBreak = std::string_view::npos;
				continue;
			}
			width = nextWidth;
			if (characters[i].Codepoint == ' ' || characters[i].Codepoint == '\t') lastBreak = i;
			++i;
		}
		addRow(begin, characters.size());
		out = {};
		lines.clear();
		float baseline = 0.0f;
		for (size_t rowIndex = 0; rowIndex < rows.size(); ++rowIndex) {
			const auto& row = rows[rowIndex];
			if (rowIndex > 0) {
				const float previousScale = rows[rowIndex - 1].Scale;
				baseline -= (font.GetLineHeight() - font.GetAscent()) * previousScale
					+ font.GetAscent() * row.Scale + settings.LineSpacing;
			}
			lines.emplace_back(row.Begin < characters.size() ? characters[row.Begin].Begin : text.size(),
				row.End > row.Begin ? characters[row.End - 1].End : (row.Begin < characters.size() ? characters[row.Begin].Begin : text.size()));
			out.NaturalSize.x = std::max(out.NaturalSize.x, row.Width);
			float pen = settings.Align == TextAlignment::Center ? -row.Width * 0.5f
				: settings.Align == TextAlignment::Right ? -row.Width : 0.0f;
			for (size_t i = row.Begin; i < row.End; ++i) {
				const auto& c = characters[i];
				const auto* g = font.GetGlyph(c.Codepoint);
				if (!g) continue;
				const float scale = c.Style.Scale;
				const float bold = c.Style.Bold ? boldWidth * scale : 0.0f;
				pen += advance(i, row.Begin) - g->XAdvance * scale - bold;
				if (g->Width > 0.0f && g->Height > 0.0f) {
					const float x = pen + g->XOffset * scale, y = baseline - g->YOffset * scale;
					Glyph glyph{ x, y, x + g->Width * scale, y - g->Height * scale,
						g->U0, g->V0, g->U1, g->V1, g->AtlasTexture };
					glyph.ColorGlyph = g->Color;
					glyph.Tint = c.Style.Tint;
					glyph.HasColor = c.Style.HasColor;
					if (c.Style.Italic) {
						glyph.ShearTop = (glyph.Y0 - baseline) * 0.2f;
						glyph.ShearBottom = (glyph.Y1 - baseline) * 0.2f;
					}
					out.Glyphs.push_back(glyph);
					if (bold > 0.0f) { glyph.X0 += bold; glyph.X1 += bold; out.Glyphs.push_back(glyph); }
					if (settings.Outline > 0.0f) out.Sources.resize(out.Glyphs.size(), g);
				}
				pen += g->XAdvance * scale + bold;
			}
		}
		const float offset = settings.VAlign == TextVerticalAlignment::Middle ? -baseline * 0.5f
			: settings.VAlign == TextVerticalAlignment::Bottom ? -baseline : 0.0f;
		out.Top = font.GetAscent() * rows.front().Scale + offset;
		out.Bottom = baseline + font.GetDescent() * rows.back().Scale + offset;
		out.NaturalSize.y = -baseline + font.GetAscent() * rows.front().Scale
			+ (font.GetLineHeight() - font.GetAscent()) * rows.back().Scale;
		bool first = true;
		for (auto& g : out.Glyphs) {
			g.Y0 += offset; g.Y1 += offset;
			const float left = g.X0 + std::min(g.ShearTop, g.ShearBottom);
			const float right = g.X1 + std::max(g.ShearTop, g.ShearBottom);
			if (first) { out.Min = { left, g.Y1 }; out.Max = { right, g.Y0 }; first = false; }
			else {
				out.Min.x = std::min(out.Min.x, left); out.Min.y = std::min(out.Min.y, g.Y1);
				out.Max.x = std::max(out.Max.x, right); out.Max.y = std::max(out.Max.y, g.Y0);
			}
		}
	}

	template<class TFont>
	void VisualLines(TFont& font, std::string_view text, float letterSpacing,
		TextWrapMode wrapMode, float wrapWidth, std::vector<std::pair<size_t, size_t>>& out, bool bold = false,
		TextDirection direction = TextDirection::Auto) {
		if constexpr (ShapingFont<std::remove_cvref_t<TFont>>) {
			VisualLinesShaped(font, font.Shape(text, direction), text, letterSpacing, wrapMode, wrapWidth, out, bold);
			return;
		}
		out.clear();
		const bool autoWrap = wrapMode != TextWrapMode::None && wrapWidth > 0.0f;
		size_t segmentStart = 0;
		while (segmentStart <= text.size()) {
			size_t segmentEnd = text.find('\n', segmentStart);
			if (segmentEnd == std::string_view::npos) segmentEnd = text.size();
			if (!autoWrap || segmentStart >= segmentEnd) out.emplace_back(segmentStart, segmentEnd);
			else {
				size_t lineStart = segmentStart;
				size_t lastBreak = std::string_view::npos;
				float width = 0.0f;
				uint32_t previous = 0;
				int count = 0;
				for (size_t i = segmentStart; i < segmentEnd;) {
					const size_t glyphStart = i;
					uint32_t codepoint = 0;
					int length = 0;
					if (!TextEncoding::DecodeUtf8(text, i, codepoint, length)) break;
					i += static_cast<size_t>(length);
					const auto* glyph = font.GetGlyph(codepoint);
					if (!glyph) { previous = 0; continue; }
					float advance = glyph->XAdvance + (bold ? font.GetPixelSize() * 0.035f : 0.0f);
					if (previous != 0) advance += font.GetKerning(previous, codepoint);
					if (count > 0) advance += letterSpacing;
					if (width + advance > wrapWidth && count > 0) {
						if (wrapMode == TextWrapMode::Word && lastBreak != std::string_view::npos && lastBreak > lineStart) {
							out.emplace_back(lineStart, lastBreak);
							lineStart = lastBreak + 1;
						} else {
							out.emplace_back(lineStart, glyphStart);
							lineStart = glyphStart;
						}
						i = lineStart;
						width = 0.0f;
						lastBreak = std::string_view::npos;
						previous = 0;
						count = 0;
						continue;
					}
					width += advance;
					if (codepoint == ' ' || codepoint == '\t') lastBreak = glyphStart;
					previous = codepoint;
					++count;
				}
				if (lineStart < segmentEnd) out.emplace_back(lineStart, segmentEnd);
			}
			if (segmentEnd == text.size()) break;
			segmentStart = segmentEnd + 1;
		}
	}

	template<class TFont>
	void BuildGlyphs(TFont& font, std::string_view text, const Settings& settings, Layout& out,
		std::vector<std::pair<size_t, size_t>>& lines) {
		if (settings.RichText) { BuildRich(font, text, settings, out, lines); return; }
		if constexpr (ShapingFont<std::remove_cvref_t<TFont>>) {
			BuildShaped(font, text, settings, out, lines);
			return;
		}
		out.Glyphs.clear();
		out.Min = out.Max = Vec2{ 0.0f, 0.0f };
		VisualLines(font, text, settings.LetterSpacing, settings.Wrap, settings.WrapWidth, lines, settings.Bold);
		const float boldWidth = settings.Bold ? font.GetPixelSize() * 0.035f : 0.0f;
		const float lineHeight = font.GetLineHeight() + settings.LineSpacing;
		const float height = lines.empty() ? 0.0f : static_cast<float>(lines.size() - 1) * lineHeight;
		const float offsetY = settings.VAlign == TextVerticalAlignment::Middle ? height * 0.5f
			: settings.VAlign == TextVerticalAlignment::Bottom ? height : 0.0f;
		for (size_t lineIndex = 0; lineIndex < lines.size(); ++lineIndex) {
			const auto [begin, end] = lines[lineIndex];
			const size_t firstGlyph = out.Glyphs.size();
			float penX = 0.0f;
			uint32_t previous = 0;
			int count = 0;
			for (size_t i = begin; i < end;) {
				uint32_t codepoint = 0;
				int length = 0;
				if (!TextEncoding::DecodeUtf8(text, i, codepoint, length)) break;
				i += static_cast<size_t>(length);
				const auto* glyph = font.GetGlyph(codepoint);
				if (!glyph) { previous = 0; continue; }
				if (previous != 0) penX += font.GetKerning(previous, codepoint);
				if (count > 0) penX += settings.LetterSpacing;
				if (glyph->Width > 0.0f && glyph->Height > 0.0f) {
					const float x = penX + glyph->XOffset;
					const float y = offsetY - static_cast<float>(lineIndex) * lineHeight - glyph->YOffset;
					Glyph rendered{ x, y, x + glyph->Width, y - glyph->Height,
						glyph->U0, glyph->V0, glyph->U1, glyph->V1, glyph->AtlasTexture };
					rendered.ColorGlyph = glyph->Color;
					if (settings.Italic) {
						rendered.ShearTop = -glyph->YOffset * 0.2f;
						rendered.ShearBottom = (-glyph->YOffset - glyph->Height) * 0.2f;
					}
					out.Glyphs.push_back(rendered);
					if (settings.Bold) {
						rendered.X0 += boldWidth;
						rendered.X1 += boldWidth;
						out.Glyphs.push_back(rendered);
					}
					if (settings.Outline > 0.0f) out.Sources.resize(out.Glyphs.size(), glyph);
				}
				penX += glyph->XAdvance + boldWidth;
				previous = codepoint;
				++count;
			}
			const float offsetX = settings.Align == TextAlignment::Center ? -penX * 0.5f
				: settings.Align == TextAlignment::Right ? -penX : 0.0f;
			for (size_t i = firstGlyph; i < out.Glyphs.size(); ++i) {
				auto& glyph = out.Glyphs[i];
				glyph.X0 += offsetX;
				glyph.X1 += offsetX;
				const float left = glyph.X0 + std::min(glyph.ShearTop, glyph.ShearBottom);
				const float right = glyph.X1 + std::max(glyph.ShearTop, glyph.ShearBottom);
				if (i == 0) {
					out.Min = { left, glyph.Y1 };
					out.Max = { right, glyph.Y0 };
				} else {
					out.Min.x = std::min(out.Min.x, left);
					out.Min.y = std::min(out.Min.y, glyph.Y1);
					out.Max.x = std::max(out.Max.x, right);
					out.Max.y = std::max(out.Max.y, glyph.Y0);
				}
			}
		}
	}

	template<class TFont>
	void Build(TFont& font, std::string_view text, const Settings& settings, Layout& out,
		std::vector<std::pair<size_t, size_t>>& lines) {
		out.Outlines.clear();
		out.Sources.clear();
		BuildGlyphs(font, text, settings, out, lines);
		if constexpr (requires (const GlyphMetrics& glyph) { font.GetOutline(glyph, 1.0f); }) {
			if (settings.Outline > 0.0f && out.Sources.size() == out.Glyphs.size()) {
				out.Outlines.reserve(out.Glyphs.size());
				for (size_t i = 0; i < out.Glyphs.size(); ++i) {
					const Glyph& fill = out.Glyphs[i];
					const GlyphMetrics& metrics = *out.Sources[i];
					// Rich text sizes scale the glyph, not the outline around it.
					const float scale = (fill.X1 - fill.X0) / metrics.Width;
					const GlyphMetrics* outline = scale > 0.0f ? font.GetOutline(metrics, settings.Outline / scale) : nullptr;
					if (!outline) { out.Outlines.clear(); break; }
					Glyph& grown = out.Outlines.emplace_back(fill);
					grown.X0 = fill.X0 + (outline->XOffset - metrics.XOffset) * scale;
					grown.X1 = grown.X0 + outline->Width * scale;
					grown.Y0 = fill.Y0 - (outline->YOffset - metrics.YOffset) * scale;
					grown.Y1 = grown.Y0 - outline->Height * scale;
					const float lean = (fill.ShearTop - fill.ShearBottom) / (fill.Y0 - fill.Y1);
					grown.ShearTop = fill.ShearTop + (grown.Y0 - fill.Y0) * lean;
					grown.ShearBottom = fill.ShearBottom + (grown.Y1 - fill.Y1) * lean;
					grown.U0 = outline->U0; grown.V0 = outline->V0;
					grown.U1 = outline->U1; grown.V1 = outline->V1;
					grown.Atlas = outline->AtlasTexture;
					grown.ColorGlyph = false;
				}
			}
		}
		out.Sources = {};
	}

	class Cache {
	public:
		// The entry limit has to exceed the labels on screen: one label too many and every label is shaped again
		// every frame, because each lookup evicts the layout needed next. Memory is what bounds the cache.
		explicit Cache(size_t maxBytes = 16 * 1024 * 1024, size_t maxEntries = 32768)
			: m_MaxBytes(maxBytes), m_MaxEntries(maxEntries) {}
		Cache(const Cache&) = delete;
		Cache& operator=(const Cache&) = delete;

		template<class TBuild>
		const Layout& Get(unsigned atlas, std::string_view text, const Settings& settings, TBuild&& build) {
			size_t hash = std::hash<std::string_view>{}(text);
			auto combine = [&](size_t value) { hash ^= value + (hash << 6) + (hash >> 2); };
			combine(std::hash<unsigned>{}(atlas));
			combine(std::hash<float>{}(settings.LetterSpacing));
			combine(std::hash<float>{}(settings.LineSpacing));
			combine(std::hash<float>{}(settings.WrapWidth));
			combine(static_cast<size_t>(settings.Wrap));
			combine(static_cast<size_t>(settings.Align));
			combine(static_cast<size_t>(settings.VAlign));
			combine(static_cast<size_t>(settings.RichText));
			combine(static_cast<size_t>(settings.Bold));
			combine(static_cast<size_t>(settings.Italic));
			combine(std::hash<float>{}(settings.FontSize));
			combine(static_cast<size_t>(settings.Direction));
			combine(std::hash<float>{}(settings.Outline));
			const auto [begin, end] = m_Lookup.equal_range(hash);
			for (auto it = begin; it != end; ++it) {
				auto entry = it->second;
				if (entry->Atlas == atlas && entry->Text == text && entry->LayoutSettings == settings) {
					m_Entries.splice(m_Entries.begin(), m_Entries, entry);
					return entry->Geometry;
				}
			}
			if (m_Scratch.Glyphs.capacity() > m_MaxBytes / sizeof(Glyph)) m_Scratch = {};
			build(m_Scratch);
			const size_t bytes = sizeof(Entry) + text.size() + (m_Scratch.Glyphs.capacity() + m_Scratch.Outlines.capacity()) * sizeof(Glyph);
			if (atlas == 0 || m_MaxEntries == 0 || bytes > m_MaxBytes) return m_Scratch;
			while (!m_Entries.empty() && (m_Entries.size() >= m_MaxEntries || m_Bytes > m_MaxBytes - bytes)) {
				auto oldest = std::prev(m_Entries.end());
				const auto [first, last] = m_Lookup.equal_range(oldest->Hash);
				for (auto it = first; it != last; ++it) {
					if (it->second == oldest) { m_Lookup.erase(it); break; }
				}
				m_Bytes -= oldest->Bytes;
				m_Entries.erase(oldest);
			}
			m_Entries.push_front({ atlas, std::string(text), settings, std::move(m_Scratch), hash, bytes });
			m_Lookup.emplace(hash, m_Entries.begin());
			m_Bytes += bytes;
			return m_Entries.front().Geometry;
		}

		void Clear() {
			m_Lookup.clear();
			m_Entries.clear();
			m_Scratch = {};
			m_Bytes = 0;
		}

	private:
		struct Entry {
			unsigned Atlas;
			std::string Text;
			Settings LayoutSettings;
			Layout Geometry;
			size_t Hash, Bytes;
		};
		std::list<Entry> m_Entries;
		std::unordered_multimap<size_t, std::list<Entry>::iterator> m_Lookup;
		Layout m_Scratch;
		size_t m_Bytes = 0;
		size_t m_MaxBytes;
		size_t m_MaxEntries;
	};

}
