#pragma once
#include "Core/Export.hpp"
#include "Graphics/Text/TextShaping.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Funke {

    // Forward-declared so <thread>/<mutex>/<atomic> stay out of this header
    // (and out of every TU that touches Font). Defined inside Font.cpp.
    struct FontAsyncBakeState;
    struct FontUnicodeCache;
    struct FontPreparedData;
    // HarfBuzz face/font and the shaping cache; Font.cpp only, so no HarfBuzz header leaks out.
    struct FontShaping;

    // Per-glyph metrics + UV rect into the font's atlas texture.
    // All measurements are in pixels at the font's baked size — callers
    // scale them via TextRendererComponent::FontSize / Font::GetPixelSize().
    struct GlyphMetrics {
        // UV rect inside the atlas (normalized 0..1).
        float U0 = 0.0f;
        float V0 = 0.0f;
        float U1 = 0.0f;
        float V1 = 0.0f;

        float Width = 0.0f;
        float Height = 0.0f;
        float XOffset = 0.0f;
        float YOffset = 0.0f;

        // Horizontal advance to apply to the pen after this glyph.
        float XAdvance = 0.0f;
        unsigned AtlasTexture = 0;
        // A color glyph (emoji): its atlas page is RGBA with premultiplied colors, drawn as-is instead of tinted.
        bool Color = false;
        // What the entry was rasterized from, for its outline (Font::GetOutline). No bytes: the browser's glyphs.
        const std::vector<uint8_t>* FontBytes = nullptr;
        uint32_t GlyphIndex = 0;
        float RasterSize = 0.0f;
    };

    // CPU timings for lazy glyph misses; upload submission is not GPU execution time.
    struct FontGlyphCacheStats {
        uint64_t RasterizationAttempts = 0;
        uint64_t UploadedGlyphs = 0;
        double RasterizationMs = 0;
        double UploadSubmissionMs = 0;
        // Bytes handed to the queue: glyph rows (padded to 256) plus the blank page each new atlas page starts as.
        uint64_t UploadedBytes = 0;
    };

    class FUNKE_API Font {
    public:
        static constexpr uint32_t k_GlyphTableSize = 256;

        Font();
        ~Font();

        Font(const Font&) = delete;
        Font& operator=(const Font&) = delete;
        Font(Font&&) noexcept;
        Font& operator=(Font&&) noexcept;

        // Uploads a small initial atlas; other glyphs are cached on first use.
        bool LoadFromFile(const std::string& path, float pixelSize);

        bool LoadFromBuffer(const std::string& sourcePath,
            std::shared_ptr<const std::vector<uint8_t>> ttfBuffer, float pixelSize);

        // CPU only: metrics, shaping and measuring without a GPU atlas (headless tools, tests). IsLoaded() stays false
        // and glyphs have no atlas entry.
        bool LoadWithoutAtlas(const std::string& sourcePath,
            std::shared_ptr<const std::vector<uint8_t>> ttfBuffer, float pixelSize);

        // Web only: a glyph source drawn by the browser with the system's fonts, color emoji included; the last
        // fallback for characters no project font has. Each grapheme becomes one glyph. False on other platforms.
        bool LoadBrowserGlyphs(float pixelSize);

        // Worker-safe: reads and rasterizes without touching manager or GPU state.
        static std::shared_ptr<const FontPreparedData> PrepareFromFile(const std::string& path, float pixelSize = 32.0f);
        // Main thread only; the prepared data may be released after publication.
        bool LoadPrepared(const std::shared_ptr<const FontPreparedData>& prepared);

        bool BeginAsyncBake(const std::string& sourcePath,
            std::shared_ptr<const std::vector<uint8_t>> ttfBuffer, float pixelSize);

        bool PollAsyncBake();

        // True between BeginAsyncBake and PollAsyncBake's successful publish (or
        // the bake's failure). Distinguishes "loading" from "load failed" —
        // IsLoaded() can be false in both cases.
        bool IsBakingAsync() const;

        bool IsLoaded() const { return m_AtlasTexture != 0; }

        // Main thread only: first use rasterizes missing atlas entries; unavailable characters use a visible fallback.
        const GlyphMetrics* GetGlyph(uint32_t codepoint) const;
        bool HasGlyph(uint32_t codepoint) const;
        // Main thread only: caches the atlas entry shaped text will draw for the codepoint (by glyph index, in the
        // fallback font that covers it). GetGlyph fills a separate per-codepoint cache that shaping does not read.
        const GlyphMetrics* PrewarmGlyph(uint32_t codepoint) const;

        // Vertical metrics in pixels, scaled to the baked size.
        float GetAscent() const;
        float GetDescent() const;
        float GetLineHeight() const;
        float GetPixelSize() const { return m_PixelSize; }

        // Initial atlas only; each GlyphMetrics identifies its own atlas page.
        unsigned GetAtlasTexture() const { return m_AtlasTexture; }
        int GetAtlasWidth() const { return m_AtlasWidth; }
        int GetAtlasHeight() const { return m_AtlasHeight; }

        // All resident R8 atlas pages, including lazy Unicode pages, count toward the LRU budget.
        size_t GetAtlasByteSize() const;
        FontGlyphCacheStats GetGlyphCacheStats() const;

        const std::string& GetFilepath() const { return m_Filepath; }

        // Optional kerning between two adjacent codepoints, in pixels.
        // Returns 0 when no kerning data is available for the pair.
        float GetKerning(uint32_t a, uint32_t b) const;

        // Shapes UTF-8 text with HarfBuzz: ligatures, kerning, contextual (Arabic) forms and mark positioning, using
        // the project's fallback fonts for characters this font lacks. Bidi levels (SheenBidi) split it into runs of
        // one direction; each '\n' starts a paragraph with its own base direction. Main thread only, like GetGlyph.
        // Cached by text and direction; the result stays valid until the next Shape call on this font.
        const ShapedText& Shape(std::string_view text, TextDirection direction = TextDirection::Auto) const;
        // One line of text as a CPU coverage mask (one byte per pixel, top row first), shaped like the text renderer
        // draws it, at pixelSize with `padding` empty pixels around it; `baseline` is the baseline's row. Characters
        // this font lacks come from the fallback font shaping picked. `slant` leans the glyphs (x moves by slant per
        // pixel above the baseline) for synthetic italics. Main thread only; false without font data or for empty text.
        bool RasterizeText(std::string_view text, float pixelSize, int padding, std::vector<uint8_t>& alpha,
            int& width, int& height, float& baseline, float slant = 0, float spacing = 0.0f) const;
        // Atlas entry of a glyph by its index in this font (what shaping produces); rasterized on first use.
        const GlyphMetrics* GetGlyphByIndex(uint32_t glyphIndex) const;
        // Atlas entry of the glyph grown by radius (in the glyph's own units, at this font's size) on all sides, with its
        // offsets from the same origin; rasterized on first use. Null when it can't be made. Main thread only.
        const GlyphMetrics* GetOutline(const GlyphMetrics& glyph, float radius) const;
        // 0 when the font has no glyph for the codepoint.
        uint32_t GetGlyphIndex(uint32_t codepoint) const;
        // The glyph's name in the font (post/CFF table), for diagnostics and tests; empty when it has none.
        std::string GetGlyphName(uint32_t glyphIndex) const;

    private:
        friend class FontManager;
        friend struct FontFallbackTestAccess;
        const Font* GetGlyphSource(uint32_t codepoint) const;
        const GlyphMetrics* GetOwnGlyph(uint32_t codepoint) const;
        bool UsesBrowserGlyphs() const;
        // The browser's glyph for one grapheme; id is the glyph index shaping records for it.
        const GlyphMetrics* GetBrowserCluster(std::string_view text, uint32_t& id) const;
        mutable std::unordered_map<uint32_t, GlyphMetrics> m_FallbackGlyphs;
        static float GetPreparedPixelSize(const std::shared_ptr<const FontPreparedData>& prepared);
        void Cleanup();
        // Shared body of LoadFromFile/LoadFromBuffer once m_TtfBuffer +
        // m_Filepath are populated: stbtt init, range bake, atlas upload.
        // Returns false on any failure with all GL state cleaned up.
        bool BakeAtlas(float pixelSize);

        // Shared across every baked size of the same font file (the FontManager
        // owns the canonical copy and hands out this shared_ptr). The stbtt_fontinfo
        // in m_StbFontInfoStorage points INTO these bytes for kerning, so the buffer
        // must outlive this Font — the shared_ptr guarantees that.
        std::shared_ptr<const std::vector<uint8_t>> m_TtfBuffer;
        // Direct lookup for the initial ASCII/Latin-1 atlas.
        std::vector<GlyphMetrics> m_Glyphs;
        // Kerning in font units for ASCII pairs, baked once so text layout skips
        // stbtt's GPOS/kern table walk; empty when the font has no kerning data.
        std::vector<int16_t> m_AsciiKerning;
        // Glyph index per codepoint < k_GlyphTableSize for the non-ASCII kerning fallback.
        std::vector<int> m_GlyphIndices;
        bool m_HasKerning = false;

        unsigned m_AtlasTexture = 0;
        int m_AtlasWidth = 0;
        int m_AtlasHeight = 0;

        float m_PixelSize = 0.0f;
        float m_Ascent = 0.0f;
        float m_Descent = 0.0f;
        float m_LineHeight = 0.0f;

        float m_StbScale = 0.0f;
        std::vector<unsigned char> m_StbFontInfoStorage;

        std::string m_Filepath;

        std::unique_ptr<FontAsyncBakeState> m_AsyncBake;
        mutable std::unique_ptr<FontUnicodeCache> m_UnicodeCache;
        mutable std::unique_ptr<FontUnicodeCache> m_OutlineCache;
        mutable std::unique_ptr<FontShaping> m_Shaping;
        FontShaping& GetShaping() const;
        void ShapeText(std::string_view text, TextDirection direction, ShapedText& out) const;
        // Without Funke.TextShaping: one cluster per character, left to right, kerned.
        void ShapeTextSimple(std::string_view text, TextDirection direction, ShapedText& out) const;
    };

}
