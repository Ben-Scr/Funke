#include <doctest/doctest.h>

#include "Core/EngineModules.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Text/TextLayout.hpp"
#include "Graphics/Text/TextShaping.hpp"
#include "Graphics/Text/TextSelection.hpp"
#include "Serialization/File.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	// Fonts the engine ships; reference glyph indices below come from their GSUB tables (fontTools).
	std::unique_ptr<Font> LoadShippedFont(const char* name, float pixelSize = 32.0f) {
		const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
		const auto path = root / "Funke-Runtime/FunkeAssets/Fonts" / name;
		auto bytes = std::make_shared<const std::vector<uint8_t>>(File::ReadAllBytes(path.string()));
		REQUIRE(!bytes->empty());
		auto font = std::make_unique<Font>();
		REQUIRE(font->LoadWithoutAtlas(path.string(), bytes, pixelSize));
		return font;
	}

	std::vector<uint32_t> VisualGlyphIndices(const ShapedText& shaped, std::string_view text) {
		std::vector<uint32_t> order;
		TextShaping::VisualOrder(shaped, text, 0, shaped.Clusters.size(), order);
		std::vector<uint32_t> glyphs;
		for (const uint32_t c : order) {
			const ShapedCluster& cluster = shaped.Clusters[c];
			for (uint32_t g = cluster.FirstGlyph; g < cluster.FirstGlyph + cluster.GlyphCount; ++g) glyphs.push_back(shaped.Glyphs[g].GlyphIndex);
		}
		return glyphs;
	}
}

TEST_CASE("Shaping joins ligatures into one cluster that measures, hit-tests and wraps as a unit") {
	auto font = LoadShippedFont("IBMPlexSansCondensed-Regular.ttf");
	const uint32_t f = font->GetGlyphIndex('f');
	const uint32_t i = font->GetGlyphIndex('i');
	REQUIRE(f == 10);
	REQUIRE(i == 15);

	const ShapedText& fi = font->Shape("fi");
	REQUIRE(fi.Clusters.size() == 1);
	CHECK(fi.Clusters[0].Begin == 0);
	CHECK(fi.Clusters[0].End == 2);
	REQUIRE(fi.Glyphs.size() == 1);
	CHECK(fi.Glyphs[0].GlyphIndex == 178);
	CHECK(font->GetGlyphName(178) == "fi");
	const float width = fi.Clusters[0].Advance;
	CHECK(width > 0.0f);

	// A space between them leaves the letters alone.
	CHECK(VisualGlyphIndices(font->Shape("f i"), "f i") == std::vector<uint32_t>{ f, font->GetGlyphIndex(' '), i });

	CHECK(TextShaping::MeasureRange(*font, "fi", 0, 2, 0.0f, false) == doctest::Approx(width));
	// Inside the ligature the caret splits it evenly; a click picks the nearer stop.
	CHECK(TextShaping::MeasureUpToByte(*font, "fi", 1, 0.0f, false) == doctest::Approx(width * 0.5f));
	CHECK(TextShaping::ByteFromX(*font, "fi", {}, width * 0.1f, 0.0f, false) == 0);
	CHECK(TextShaping::ByteFromX(*font, "fi", {}, width * 0.3f, 0.0f, false) == 1);
	CHECK(TextShaping::ByteFromX(*font, "fi", {}, width * 0.9f, 0.0f, false) == 2);

	// Character wrapping narrower than the ligature still keeps it whole.
	std::vector<std::pair<size_t, size_t>> lines;
	TextLayout::VisualLines(*font, "fi fi", 0.0f, TextWrapMode::Character, width * 0.5f, lines);
	CHECK(lines == std::vector<std::pair<size_t, size_t>>{ { 0, 2 }, { 2, 3 }, { 3, 5 } });
}

TEST_CASE("Shaping picks Arabic joining forms and draws right-to-left runs reversed") {
	auto font = LoadShippedFont("Rubik-Variable.ttf");
	// beh: isolated 467 (uni0628), final 468 (uniFE90), medial 469 (uniFE92), initial 470 (uniFE91).
	const ShapedText& alone = font->Shape("\xD8\xA8");
	REQUIRE(alone.Glyphs.size() == 1);
	CHECK(alone.Glyphs[0].GlyphIndex == 467);

	const ShapedText& word = font->Shape("\xD8\xA8\xD8\xA8\xD8\xA8");
	REQUIRE(word.Clusters.size() == 3);
	// Clusters stay in string order: the first letter is the word's start (initial form).
	CHECK(word.Clusters[0].Begin == 0);
	CHECK(word.Clusters[0].RightToLeft);
	CHECK(word.Glyphs[word.Clusters[0].FirstGlyph].GlyphIndex == 470);
	CHECK(word.Glyphs[word.Clusters[1].FirstGlyph].GlyphIndex == 469);
	CHECK(word.Glyphs[word.Clusters[2].FirstGlyph].GlyphIndex == 468);
	CHECK(font->GetGlyphName(470) == "uniFE91");
	// Drawn right to left: the final form comes first from the left.
	CHECK(VisualGlyphIndices(word, "\xD8\xA8\xD8\xA8\xD8\xA8") == std::vector<uint32_t>{ 468, 469, 470 });

	// A Latin word next to it keeps its own left-to-right run.
	const ShapedText& mixed = font->Shape("ab \xD8\xA8\xD8\xA8");
	std::vector<uint32_t> order;
	TextShaping::VisualOrder(mixed, "ab \xD8\xA8\xD8\xA8", 0, mixed.Clusters.size(), order);
	REQUIRE(order.size() == mixed.Clusters.size());
	CHECK_FALSE(mixed.Clusters[order[0]].RightToLeft);
	CHECK(mixed.Clusters[order[0]].Begin == 0);
	CHECK(mixed.Clusters[order.back()].RightToLeft);
	CHECK(mixed.Clusters[order.back()].Begin == 3);
}

TEST_CASE("Combining marks stay in their base letter's cluster with a positioning offset") {
	auto rubik = LoadShippedFont("Rubik-Variable.ttf");
	// Shin with dagesh: two codepoints, one cluster, the mark placed by GPOS and taking no advance.
	const ShapedText& shin = rubik->Shape("\xD7\xA9\xD6\xBC");
	REQUIRE(shin.Clusters.size() == 1);
	CHECK(shin.Clusters[0].End == 4);
	REQUIRE(shin.Clusters[0].GlyphCount == 2);
	// Right-to-left clusters list their glyphs visually, so look the mark up rather than assume its slot.
	const uint32_t dagesh = rubik->GetGlyphIndex(0x05BC);
	const ShapedGlyph* mark = nullptr;
	for (uint32_t g = shin.Clusters[0].FirstGlyph; g < shin.Clusters[0].FirstGlyph + 2; ++g) {
		if (shin.Glyphs[g].GlyphIndex == dagesh) mark = &shin.Glyphs[g];
	}
	REQUIRE(mark);
	CHECK(mark->Advance == doctest::Approx(0.0f));
	CHECK((mark->XOffset != 0.0f || mark->YOffset != 0.0f));

	// e + combining acute: one cluster however the font draws it (composed or base plus mark).
	auto plex = LoadShippedFont("IBMPlexSansCondensed-Regular.ttf");
	const ShapedText& accent = plex->Shape("e\xCC\x81");
	REQUIRE(accent.Clusters.size() == 1);
	CHECK(accent.Clusters[0].End == 3);
	CHECK(TextShaping::ByteFromX(*plex, "e\xCC\x81", {}, 1000.0f, 0.0f, false) == 3);
}

TEST_CASE("Shaped kerning, spacing and bold measure what layout draws") {
	auto font = LoadShippedFont("IBMPlexSansCondensed-Regular.ttf");
	const ShapedText& av = font->Shape("AV");
	REQUIRE(av.Clusters.size() == 2);
	// HarfBuzz's GPOS kerning agrees with stb's pair kerning used before shaping.
	CHECK(av.Clusters[0].Advance == doctest::Approx(font->GetGlyph('A')->XAdvance + font->GetKerning('A', 'V')).epsilon(0.01));

	const float plain = TextShaping::MeasureRange(*font, "AV", 0, 2, 0.0f, false);
	CHECK(TextShaping::MeasureRange(*font, "AV", 0, 2, 3.0f, false) == doctest::Approx(plain + 3.0f));
	CHECK(TextShaping::MeasureRange(*font, "AV", 0, 2, 0.0f, true) == doctest::Approx(plain + 2.0f * 32.0f * 0.035f));

	// Layout places V where the shaped advance of A ends; the rich path measures the same width.
	TextLayout::Layout layout;
	std::vector<std::pair<size_t, size_t>> lines;
	TextLayout::Build(*font, "AV", {}, layout, lines);
	REQUIRE(layout.Glyphs.size() == 2);
	CHECK(layout.Glyphs[1].X0 - font->GetGlyph('V')->XOffset == doctest::Approx(av.Clusters[0].Advance));
	TextLayout::Settings rich;
	rich.RichText = true;
	TextLayout::Build(*font, "A<color=red>V</color>", rich, layout, lines);
	CHECK(layout.NaturalSize.x == doctest::Approx(plain));

	// Controls draw nothing and lines still split at '\n'.
	TextLayout::Build(*font, "A\tB\nC", {}, layout, lines);
	CHECK(lines.size() == 2);
	CHECK(layout.Glyphs.size() == 3);
}

namespace {
	std::vector<uint32_t> VisualBegins(const ShapedText& shaped, std::string_view text) {
		std::vector<uint32_t> order;
		TextShaping::VisualOrder(shaped, text, 0, shaped.Clusters.size(), order);
		std::vector<uint32_t> begins;
		for (const uint32_t c : order) begins.push_back(shaped.Clusters[c].Begin);
		return begins;
	}
}

TEST_CASE("Bidi keeps numbers left-to-right inside Arabic and resolves the paragraph direction") {
	auto font = LoadShippedFont("Rubik-Variable.ttf");
	// beh beh, space, "12": an Arabic paragraph (first strong letter), digits one level up.
	const std::string text = "\xD8\xA8\xD8\xA8 12";
	const ShapedText& shaped = font->Shape(text);
	REQUIRE(shaped.Clusters.size() == 5);
	CHECK(shaped.Clusters[0].Level == 1);
	CHECK(shaped.Clusters[0].BaseLevel == 1);
	CHECK(shaped.Clusters[3].Level == 2);
	CHECK_FALSE(shaped.Clusters[3].RightToLeft);
	// Drawn from the left: "12" in reading order, the space, then the Arabic word reversed.
	CHECK(VisualBegins(shaped, text) == std::vector<uint32_t>{ 5, 6, 4, 2, 0 });

	// Each line is its own paragraph: an Arabic line then a Latin one.
	const std::string lines = "\xD8\xA8\nab";
	const ShapedText& two = font->Shape(lines);
	REQUIRE(two.Clusters.size() == 4);
	CHECK(two.Clusters[0].BaseLevel == 1);
	CHECK(two.Clusters[2].BaseLevel == 0);
	CHECK(two.Clusters[2].Level == 0);

	// The base direction decides where neutral punctuation at the end goes.
	CHECK(VisualBegins(font->Shape("ab!"), "ab!") == std::vector<uint32_t>{ 0, 1, 2 });
	const ShapedText& forced = font->Shape("ab!", TextDirection::RightToLeft);
	CHECK(forced.Clusters[0].Level == 2);
	CHECK(forced.Clusters[2].Level == 1);
	CHECK(VisualBegins(forced, "ab!") == std::vector<uint32_t>{ 2, 0, 1 });
	// Pure left-to-right ASCII skips the algorithm and stays level 0.
	CHECK(font->Shape("ab!", TextDirection::LeftToRight).Clusters[2].Level == 0);
}

TEST_CASE("Bidi carets, clicks and selections follow where characters are drawn") {
	auto font = LoadShippedFont("Rubik-Variable.ttf");
	// Two Arabic letters: the first is drawn rightmost.
	const std::string arabic = "\xD8\xA8\xD8\xA8";
	const float width = TextShaping::MeasureRange(*font, arabic, 0, arabic.size(), 0.0f, false);
	REQUIRE(width > 0.0f);
	CHECK(TextShaping::CaretX(*font, arabic, {}, 0, 0.0f, false) == doctest::Approx(width));
	CHECK(TextShaping::CaretX(*font, arabic, {}, arabic.size(), 0.0f, false) == doctest::Approx(0.0f));
	CHECK(TextShaping::ByteFromX(*font, arabic, {}, width - 0.1f, 0.0f, false) == 0);
	CHECK(TextShaping::ByteFromX(*font, arabic, {}, 0.1f, 0.0f, false) == arabic.size());
	CHECK(TextShaping::ByteFromX(*font, arabic, {}, -50.0f, 0.0f, false) == arabic.size());

	// Latin is unchanged: the caret after "a" sits at its advance.
	const float a = TextShaping::MeasureRange(*font, "ab", 0, 1, 0.0f, false);
	CHECK(TextShaping::CaretX(*font, "ab", {}, 1, 0.0f, false) == doctest::Approx(a));

	// "ab " + two Arabic letters + " cd": selecting from "b" through the first Arabic letter covers two
	// pieces on screen, because the second Arabic letter is drawn between them.
	const std::string mixed = "ab \xD8\xA8\xD8\xA8 cd";
	std::vector<std::pair<float, float>> spans;
	TextShaping::SelectionSpans(*font, mixed, {}, 1, 5, 0.0f, false, TextDirection::Auto, spans);
	REQUIRE(spans.size() == 2);
	CHECK(spans[0].first == doctest::Approx(a));
	CHECK(spans[0].second < spans[1].first);
	// The whole Arabic word is one span.
	TextShaping::SelectionSpans(*font, mixed, {}, 3, 7, 0.0f, false, TextDirection::Auto, spans);
	CHECK(spans.size() == 1);

	// A line range uses the paragraph's levels: the second line of a wrapped Arabic paragraph stays right-to-left.
	const std::string para = "\xD8\xA8\xD8\xA8 \xD8\xA8\xD8\xA8";
	const float second = TextShaping::MeasureRange(*font, para, 5, para.size(), 0.0f, false);
	CHECK(TextShaping::CaretX(*font, para, { 5, para.size() }, 5, 0.0f, false) == doctest::Approx(second));
}

TEST_CASE("Without Funke.TextShaping text is laid out one glyph per character, left to right") {
	struct ShapingOff {
		ShapingOff() {
			std::vector<std::string> ids = EngineModules::GetActiveIds();
			std::erase(ids, std::string(EngineModules::k_IdTextShaping));
			EngineModules::Configure(ids);
		}
		~ShapingOff() { EngineModules::ActivateAllCompiled(); }
	} off;
	REQUIRE_FALSE(EngineModules::IsActive(EngineModule::TextShaping));

	auto font = LoadShippedFont("IBMPlexSansCondensed-Regular.ttf");
	// No ligature: two clusters with the plain letters' advances.
	const ShapedText& fi = font->Shape("fi");
	REQUIRE(fi.Clusters.size() == 2);
	REQUIRE(fi.Glyphs.size() == 2);
	CHECK(fi.Clusters[0].End == 1);
	CHECK(fi.Clusters[1].Begin == 1);
	CHECK(fi.Clusters[0].Advance == doctest::Approx(font->GetGlyph('f')->XAdvance + font->GetKerning('f', 'i')));
	CHECK(fi.Clusters[1].Advance == doctest::Approx(font->GetGlyph('i')->XAdvance));
	CHECK(font->GetGlyphName(178).empty());

	// Kerning still applies, on the first character of the pair.
	const ShapedText& av = font->Shape("AV");
	REQUIRE(av.Clusters.size() == 2);
	CHECK(av.Clusters[0].Advance == doctest::Approx(font->GetGlyph('A')->XAdvance + font->GetKerning('A', 'V')));

	// Line breaks stay empty clusters that end a line.
	const ShapedText& lines = font->Shape("a\nb");
	REQUIRE(lines.Clusters.size() == 3);
	CHECK(lines.Clusters[1].LineBreak);
	CHECK(lines.Clusters[1].GlyphCount == 0);

	// Arabic keeps logical order and isolated forms: three left-to-right clusters.
	auto arabicFont = LoadShippedFont("Rubik-Variable.ttf");
	const ShapedText& arabic = arabicFont->Shape("\xD8\xA8\xD8\xA8\xD8\xA8");
	REQUIRE(arabic.Clusters.size() == 3);
	for (const ShapedCluster& cluster : arabic.Clusters) {
		CHECK(cluster.Level == 0);
		CHECK_FALSE(cluster.RightToLeft);
		CHECK(cluster.GlyphCount == 1);
	}
	CHECK(arabic.Clusters[0].Begin == 0);
	CHECK(arabic.Clusters[2].Begin == 4);
}

TEST_CASE("Multiline selection matches individual measurements across bidi runs and combining marks") {
	auto font = LoadShippedFont("Rubik-Variable.ttf");
	const std::string text = "ab \xD8\xA8\xD8\xA8 cd\n\nfi e\xCC\x81\tz";
	const auto firstBreak = text.find('\n');
	const std::vector<TextShaping::LineRange> lines = {
		{ 0, firstBreak }, { firstBreak + 1, firstBreak + 1 }, { firstBreak + 2, text.size() }
	};
	for (auto direction : { TextDirection::Auto, TextDirection::RightToLeft }) {
		TextShaping::SelectionMetrics selection(*font, text, 1.5f, true, direction);
		std::vector<std::pair<float, float>> actual, expected;
		for (auto line : lines) {
			const auto begin = std::min(line.Begin + 1, line.End);
			const auto measured = selection.Measure(line, begin, line.End, actual);
			TextShaping::SelectionSpans(*font, text, line, begin, line.End, 1.5f, true, direction, expected);
			CHECK(actual == expected);
			CHECK(measured.Width == doctest::Approx(
				TextShaping::MeasureRange(*font, text, line.Begin, line.End, 1.5f, true, direction)));
			CHECK(measured.EndCaretX == doctest::Approx(
				TextShaping::CaretX(*font, text, line, line.End, 1.5f, true, direction)));
		}
	}
}

namespace {
	// Glyph indices cluster by cluster in string order, leaving out the invisible glyphs HarfBuzz puts for ZWJs (the
	// font's own ZWJ glyph or its space); a trailing ZWJ shares the cluster of the letter before it.
	std::vector<uint32_t> LogicalGlyphsWithoutJoiners(const ShapedText& shaped, const Font* source = nullptr) {
		std::vector<uint32_t> glyphs;
		for (const ShapedCluster& cluster : shaped.Clusters)
			for (uint32_t g = cluster.FirstGlyph; g < cluster.FirstGlyph + cluster.GlyphCount; ++g) {
				const uint32_t index = shaped.Glyphs[g].GlyphIndex;
				if (source && (index == source->GetGlyphIndex(0x200D) || index == source->GetGlyphIndex(' '))) continue;
				glyphs.push_back(index);
			}
		return glyphs;
	}

	bool HasWindowsFont(const char* file) {
#if defined(FNK_PLATFORM_WINDOWS)
		const char* windir = std::getenv("WINDIR");
		return std::filesystem::is_regular_file(std::filesystem::path(windir && *windir ? windir : "C:\\Windows") / "Fonts" / file);
#else
		(void)file;
		return false;
#endif
	}
}

TEST_CASE("Hebrew and Arabic the font lacks come from a system font, in runs of one font") {
	if (!HasWindowsFont("segoeui.ttf")) {
		MESSAGE("skipped: needs Windows' Segoe UI");
		return;
	}
	REQUIRE(FontManager::IsSystemFallbackEnabled());
	auto font = LoadShippedFont("IBMPlexSansCondensed-Regular.ttf");
	const std::string hebrew = "\xD7\xA9\xD7\x9C\xD7\x95\xD7\x9D", arabic = "\xD8\xB3\xD9\x84\xD8\xA7\xD9\x85";
	REQUIRE(font->GetGlyphIndex(0x05E9) == 0);
	REQUIRE(font->GetGlyphIndex(0x0633) == 0);
	const Font* system = FontManager::SelectGlyphFont(*font, 0x0633);
	REQUIRE(system != font.get());
	CHECK(system->GetFilepath().find("segoeui") != std::string::npos);
	CHECK(FontManager::SelectGlyphFont(*font, 0x05E9) == system);
	for (const std::string* script : { &hebrew, &arabic }) {
		const std::string& text = *script;
		const ShapedText& shaped = font->Shape(text);
		REQUIRE_FALSE(shaped.Glyphs.empty());
		for (const ShapedGlyph& glyph : shaped.Glyphs) {
			CHECK(glyph.GlyphIndex != 0);
			// Hebrew has no contextual forms: each id is the system font's own glyph for a Hebrew letter. (Arabic ids are
			// compared with the system font's own shaping below.)
			if (script != &hebrew) continue;
			bool hebrewLetter = false;
			for (uint32_t cp = 0x05D0; cp <= 0x05EA && !hebrewLetter; ++cp) hebrewLetter = system->GetGlyphIndex(cp) == glyph.GlyphIndex;
			CHECK(hebrewLetter);
		}
		for (const ShapedCluster& cluster : shaped.Clusters) CHECK(cluster.RightToLeft);
	}

	// Latin from the font itself, Arabic from the system font: separate runs, the Arabic one shaped like the system
	// font shapes it alone (joined forms, the lam-alef ligature).
	const std::string mixed = "abc " + arabic;
	const ShapedText& shaped = font->Shape(mixed);
	REQUIRE_FALSE(shaped.Clusters.empty());
	CHECK(shaped.Glyphs[shaped.Clusters[0].FirstGlyph].GlyphIndex == font->GetGlyphIndex('a'));
	const size_t first = shaped.FirstClusterAt(4);
	REQUIRE(first < shaped.Clusters.size());
	CHECK(shaped.Clusters[first].Run != shaped.Clusters[0].Run);
	CHECK(shaped.Clusters[first].RightToLeft);
	CHECK_FALSE(shaped.Clusters[0].RightToLeft);
	std::vector<uint32_t> fromMixed;
	for (size_t c = first; c < shaped.Clusters.size(); ++c)
		for (uint32_t g = shaped.Clusters[c].FirstGlyph; g < shaped.Clusters[c].FirstGlyph + shaped.Clusters[c].GlyphCount; ++g)
			fromMixed.push_back(shaped.Glyphs[g].GlyphIndex);
	CHECK(fromMixed == LogicalGlyphsWithoutJoiners(system->Shape(arabic)));

	// Off: the font's replacement, the same on every machine.
	FontManager::SetSystemFallbackEnabled(false);
	CHECK(FontManager::SelectGlyphFont(*font, 0x0633) == font.get());
	CHECK(font->Shape(arabic).Glyphs.front().GlyphIndex == 0);
	FontManager::SetSystemFallbackEnabled(true);
	CHECK(font->Shape(arabic).Glyphs.front().GlyphIndex != 0);
}

TEST_CASE("An Arabic word cut into styled pieces keeps its joined forms with a ZWJ at each cut") {
	const std::string zwj = "\xE2\x80\x8D", kaf = "\xD9\x83", teh = "\xD8\xAA", beh = "\xD8\xA8";
	const std::string word = kaf + teh + beh;
	std::vector<std::unique_ptr<Font>> fonts;
	fonts.push_back(LoadShippedFont("Rubik-Variable.ttf"));
	// The default font has no Arabic: the pieces come from the system fallback, the ZWJ with them.
	if (HasWindowsFont("segoeui.ttf")) fonts.push_back(LoadShippedFont("IBMPlexSansCondensed-Regular.ttf"));
	for (const auto& font : fonts) {
		CAPTURE(font->GetFilepath());
		const Font* source = FontManager::SelectGlyphFont(*font, 0x0643);
		const std::vector<uint32_t> whole = LogicalGlyphsWithoutJoiners(font->Shape(word), source);
		REQUIRE(whole.size() == 3);
		// Initial kaf, medial teh, final beh of the shaping font itself: Segoe UI maps those presentation forms in its
		// cmap, Rubik names its glyphs after them.
		const uint32_t forms[] = { 0xFEDB, 0xFE98, 0xFE90 };
		for (size_t k = 0; k < 3; ++k) {
			char name[16];
			std::snprintf(name, sizeof(name), "uni%04X", forms[k]);
			CHECK((source->GetGlyphIndex(forms[k]) == whole[k] || source->GetGlyphName(whole[k]) == name));
		}
		for (const std::string& head : { kaf, kaf + teh }) {
			const std::string tail = word.substr(head.size());
			std::vector<uint32_t> pieces = LogicalGlyphsWithoutJoiners(font->Shape(head + zwj), source);
			const std::vector<uint32_t> rest = LogicalGlyphsWithoutJoiners(font->Shape(zwj + tail), source);
			pieces.insert(pieces.end(), rest.begin(), rest.end());
			CHECK(pieces == whole);
			// Without the ZWJs the cut letters fall back to their isolated or end forms.
			std::vector<uint32_t> bare = LogicalGlyphsWithoutJoiners(font->Shape(head), source);
			const std::vector<uint32_t> bareRest = LogicalGlyphsWithoutJoiners(font->Shape(tail), source);
			bare.insert(bare.end(), bareRest.begin(), bareRest.end());
			CHECK(bare != whole);
		}
		// ZWJs draw nothing.
		const ShapedText& joined = font->Shape(zwj + beh);
		float joinerAdvance = 0;
		for (const ShapedCluster& cluster : joined.Clusters) if (cluster.Begin == 0) joinerAdvance += cluster.Advance;
		CHECK(joinerAdvance == 0.0f);
	}
}
