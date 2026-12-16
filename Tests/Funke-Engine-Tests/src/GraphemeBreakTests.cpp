#include <doctest/doctest.h>

#include "Components/UI/InputFieldComponent.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/GraphemeBreak.hpp"
#include "Graphics/Text/TextEncoding.hpp"
#include "Graphics/Text/TextLayout.hpp"
#include "Graphics/Text/TextShaping.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Serialization/File.hpp"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	struct GraphemeBreakCase {
		const char* Text;
		size_t Length;
		std::vector<size_t> Breaks;
	};

#include "GraphemeBreakTestData.inl"

	std::unique_ptr<Font> LoadFont(const char* name) {
		const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
		const auto path = root / "Funke-Runtime/FunkeAssets/Fonts" / name;
		auto bytes = std::make_shared<const std::vector<uint8_t>>(File::ReadAllBytes(path.string()));
		REQUIRE(!bytes->empty());
		auto font = std::make_unique<Font>();
		REQUIRE(font->LoadWithoutAtlas(path.string(), bytes, 32.0f));
		return font;
	}

	// Caret stops from the start to the end of text, by repeated Right arrow presses.
	std::vector<int> CaretStops(std::string_view text) {
		std::vector<int> stops{ 0 };
		for (int byte = 0; byte < static_cast<int>(text.size());) {
			byte = InputFieldEditing::NextCaretStop(text, byte);
			stops.push_back(byte);
		}
		return stops;
	}

	// Sample texts (UTF-8).
	constexpr const char* k_Decomposed = "e\xCC\x81";                      // e + COMBINING ACUTE
	constexpr const char* k_Precomposed = "\xC3\xA9";                      // é
	constexpr const char* k_TwoMarks = "a\xCC\x81\xCC\xA3";                 // a + acute + dot below
	constexpr const char* k_Grinning = "\xF0\x9F\x98\x80";                 // U+1F600, outside the BMP
	constexpr const char* k_Family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x91\xA7"; // man ZWJ woman ZWJ girl
	constexpr const char* k_Flags = "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA\xF0\x9F\x87\xAB\xF0\x9F\x87\xB7"; // DE FR
	constexpr const char* k_Jamo = "\xE1\x84\x80\xE1\x85\xA1\xE1\x86\xA8"; // Hangul L V T
	constexpr const char* k_Ksha = "\xE0\xA4\x95\xE0\xA5\x8D\xE0\xA4\xB7\xE0\xA4\xBF"; // Devanagari ka virama ssa i
}

TEST_CASE("Grapheme segmentation passes the Unicode GraphemeBreakTest conformance cases") {
	CHECK(std::strcmp(Graphemes::UnicodeVersion(), FUNKE_GRAPHEME_TEST_UNICODE_VERSION) == 0);
	CHECK(std::strcmp(Graphemes::UnicodeVersion(), "17.0.0") == 0);
	size_t failures = 0;
	std::vector<uint32_t> boundaries;
	for (const GraphemeBreakCase& testCase : k_GraphemeBreakCases) {
		const std::string_view text(testCase.Text, testCase.Length);
		Graphemes::Boundaries(text, boundaries);
		const std::vector<size_t> actual(boundaries.begin(), boundaries.end());
		bool ok = actual == testCase.Breaks && Graphemes::Count(text, 0, text.size()) == testCase.Breaks.size() - 1;
		for (size_t index = 0; index < actual.size(); ++index)
			ok = ok && Graphemes::BoundaryAt(text, index) == actual[index];
		for (size_t byte = 0; byte <= text.size(); ++byte) {
			const bool expected = std::find(testCase.Breaks.begin(), testCase.Breaks.end(), byte) != testCase.Breaks.end();
			ok = ok && Graphemes::IsBoundary(text, byte) == expected;
			const auto next = std::upper_bound(testCase.Breaks.begin(), testCase.Breaks.end(), byte);
			ok = ok && Graphemes::NextBoundary(text, byte) == (next == testCase.Breaks.end() ? text.size() : *next);
			const auto previous = std::lower_bound(testCase.Breaks.begin(), testCase.Breaks.end(), byte);
			ok = ok && Graphemes::PreviousBoundary(text, byte) == (previous == testCase.Breaks.begin() ? 0 : *(previous - 1));
		}
		// Incremental segmentation (used while shaping) agrees with the offset queries.
		Graphemes::Segmenter segmenter;
		for (size_t i = 0; i < text.size();) {
			uint32_t codepoint = 0;
			int length = 0;
			TextEncoding::DecodeUtf8(text, i, codepoint, length);
			ok = ok && segmenter.BreakBefore(codepoint) == Graphemes::IsBoundary(text, i);
			i += static_cast<size_t>(length);
		}
		if (!ok) {
			++failures;
			MESSAGE("GraphemeBreakTest case failed, bytes: ", testCase.Length);
		}
	}
	CHECK(failures == 0);
	CHECK(std::size(k_GraphemeBreakCases) > 700);
}

TEST_CASE("Caret stops, Backspace and Delete never split a grapheme cluster") {
	CHECK(CaretStops(k_Decomposed) == std::vector<int>{ 0, 3 });
	CHECK(CaretStops(k_Precomposed) == std::vector<int>{ 0, 2 });
	CHECK(CaretStops(k_TwoMarks) == std::vector<int>{ 0, 5 });
	CHECK(CaretStops(k_Grinning) == std::vector<int>{ 0, 4 });
	CHECK(CaretStops(k_Family) == std::vector<int>{ 0, 18 });
	CHECK(CaretStops(k_Flags) == std::vector<int>{ 0, 8, 16 });
	CHECK(CaretStops(k_Jamo) == std::vector<int>{ 0, 9 });
	CHECK(CaretStops(k_Ksha) == std::vector<int>{ 0, 12 });
	CHECK(CaretStops("a\r\nb") == std::vector<int>{ 0, 1, 3, 4 });
	CHECK(InputFieldEditing::PrevCaretStop(k_Flags, 16) == 8);
	CHECK(InputFieldEditing::PrevCaretStop(k_Flags, 12) == 8);

	// Backspace removes a whole visible character; the rest of the stored text keeps its exact bytes.
	InputFieldComponent field;
	field.Text = std::string("x") + k_Decomposed + k_Family + k_Flags;
	field.CaretBytePos = field.SelectionAnchorBytePos = static_cast<int>(field.Text.size());
	InputFieldEditing::BackspaceOnce(field);
	CHECK(field.Text == std::string("x") + k_Decomposed + k_Family + "\xF0\x9F\x87\xA9\xF0\x9F\x87\xAA");
	InputFieldEditing::BackspaceOnce(field);
	InputFieldEditing::BackspaceOnce(field);
	InputFieldEditing::BackspaceOnce(field);
	CHECK(field.Text == "x");
	CHECK(field.CaretBytePos == 1);

	// Delete mirrors it, and inserting keeps decomposed input as typed (no normalization).
	field.Text.clear();
	field.CaretBytePos = field.SelectionAnchorBytePos = 0;
	InputFieldEditing::InsertAtCaret(field, std::string(k_TwoMarks) + k_Ksha + "z");
	CHECK(field.Text == std::string(k_TwoMarks) + k_Ksha + "z");
	field.CaretBytePos = field.SelectionAnchorBytePos = 0;
	InputFieldEditing::DeleteOnce(field);
	CHECK(field.Text == std::string(k_Ksha) + "z");
	InputFieldEditing::DeleteOnce(field);
	CHECK(field.Text == "z");

	// Secret fields show one star per visible character and map carets through it.
	const std::string secret = std::string(k_Decomposed) + k_Family + "a";
	CHECK(InputFieldEditing::MaskTextForSecret(secret) == "***");
	CHECK(InputFieldEditing::SecretMaskByte(secret, 3) == 1);
	CHECK(InputFieldEditing::ByteFromSecretMaskByte(secret, 2) == 21);
}

TEST_CASE("Clicks, carets and wrapping land on grapheme boundaries in shaped text") {
	auto font = LoadFont("IBMPlexSansCondensed-Regular.ttf");
	const std::vector<std::string> texts{ std::string("a") + k_TwoMarks + "b", std::string("x") + k_Family + "y",
		std::string(k_Flags) + "q\xCC\x81" + k_Grinning };
	for (const std::string& text : texts) {
		const float width = TextShaping::MeasureRange(*font, text, 0, text.size(), 0.0f, false);
		REQUIRE(width > 0.0f);
		for (int step = -2; step <= 42; ++step) {
			const size_t byte = TextShaping::ByteFromX(*font, text, {}, width * static_cast<float>(step) / 40.0f, 0.0f, false);
			CHECK(Graphemes::IsBoundary(text, byte));
		}
		// Caret positions grow with every visible character.
		float previous = -1.0f;
		for (const int stop : CaretStops(text)) {
			const float x = TextShaping::CaretX(*font, text, {}, static_cast<size_t>(stop), 0.0f, false);
			CHECK(x > previous);
			previous = x;
		}
		std::vector<std::pair<size_t, size_t>> lines;
		TextLayout::VisualLines(*font, text, 0.0f, TextWrapMode::Character, 1.0f, lines);
		for (const auto& [begin, end] : lines) {
			CHECK(Graphemes::IsBoundary(text, begin));
			CHECK(Graphemes::IsBoundary(text, end));
		}
	}
}

TEST_CASE("A combining accent is drawn where shaping placed it and measures as its shaping run") {
	auto font = LoadFont("IBMPlexSansCondensed-Regular.ttf");
	// q has no precomposed acute form, so shaping keeps the mark and positions it over the q.
	const std::string text = "q\xCC\x81";
	const ShapedText& shaped = font->Shape(text);
	REQUIRE(shaped.Clusters.size() == 1);
	REQUIRE(shaped.Clusters[0].GlyphCount == 2);
	float advances = 0.0f;
	for (uint32_t g = 0; g < 2; ++g) advances += shaped.Glyphs[g].Advance;
	CHECK(shaped.Clusters[0].Advance == doctest::Approx(advances));
	CHECK(TextShaping::MeasureRange(*font, text, 0, text.size(), 0.0f, false) == doctest::Approx(advances));

	// Layout draws each glyph at pen + XOffset (and rises it by YOffset): the accent takes no advance and the font's
	// mark attachment moves it back over the letter instead of after it.
	const ShapedGlyph& base = shaped.Glyphs[0];
	const ShapedGlyph& mark = shaped.Glyphs[1];
	CHECK(base.GlyphIndex == font->GetGlyphIndex('q'));
	CHECK(mark.GlyphIndex == font->GetGlyphIndex(0x0301));
	CHECK(mark.Advance == doctest::Approx(0.0f));
	const float markOrigin = base.Advance + mark.XOffset;
	CHECK(markOrigin > 0.0f);
	CHECK(markOrigin < base.Advance);
	// Letter spacing goes between visible characters, not between the letter and its accent.
	CHECK(TextShaping::MeasureRange(*font, text, 0, text.size(), 5.0f, false) == doctest::Approx(advances));
}

TEST_CASE("Long unspaced Unicode lines wrap at whole graphemes in plain and rich text") {
	auto font = LoadFont("IBMPlexSansCondensed-Regular.ttf");
	std::string text;
	for (int i = 0; i < 80; ++i) text += std::string("\xE6\x96\x87") + k_Decomposed + k_Flags + k_Family;
	std::vector<uint32_t> breaks;
	Graphemes::Boundaries(text, breaks);
	REQUIRE(breaks.size() == 401);
	CHECK(InputFieldEditing::ByteFromSecretMaskByte(text, -1) == 0);
	CHECK(InputFieldEditing::ByteFromSecretMaskByte(text, 397) == static_cast<int>(breaks[397]));
	CHECK(InputFieldEditing::ByteFromSecretMaskByte(text, 500) == static_cast<int>(text.size()));

	TextLayout::Settings settings;
	settings.Wrap = TextWrapMode::Character;
	settings.WrapWidth = 1.0f;
	std::vector<std::pair<size_t, size_t>> lines;
	auto checkRows = [&] {
		REQUIRE(lines.size() > 80);
		size_t next = 0;
		for (auto [begin, end] : lines) {
			REQUIRE(begin == next);
			REQUIRE(end > begin);
			REQUIRE(std::binary_search(breaks.begin(), breaks.end(), end));
			next = end;
		}
		CHECK(next == text.size());
	};
	TextLayout::VisualLines(*font, text, 0.0f, settings.Wrap, settings.WrapWidth, lines);
	checkRows();
	TextLayout::Layout rich;
	TextLayout::BuildRichShaped(*font, text, settings, rich, lines);
	checkRows();
}
