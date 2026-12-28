#pragma once
#include "Collections/Color.hpp"
#include "Collections/Vec2.hpp"
#include "Collections/Vec4.hpp"
#include "Core/Export.hpp"
#include "Core/UUID.hpp"
#include "Graphics/Text/FontHandle.hpp"
#include "Graphics/Text/TextShaping.hpp"

#include <cstdint>
#include <string>
#include <optional>

namespace Funke {

    enum class TextAlignment : uint8_t {
        Left = 0,
        Center,
        Right
    };

    // Vertical placement of the whole text block. For UI text it aligns within
    // the host rect; for world-space text it positions the block relative to the
    // entity's anchor point (Middle keeps the single-line baseline on the anchor).
    enum class TextVerticalAlignment : uint8_t {
        Top = 0,
        Middle,
        Bottom
    };

    // None = single line + explicit breaks; Word = break at last whitespace; Character = break at overflow glyph.
    enum class TextWrapMode : uint8_t {
        None = 0,
        Word,
        Character
    };

    // 100 matches Unity default: a 32px font on a 1x1 sprite entity stays visually balanced.
    inline constexpr float k_TextPixelsPerWorldUnit = 100.0f;

    // 2D text renderer. FontSize in pixels; renderer divides by k_TextPixelsPerWorldUnit for world-space.
    struct FUNKE_API TextRendererComponent {
        std::string Text = "Hello, World!";
        // Display-only localization preview, excluded from scene/prefab serialization.
        std::optional<std::string> PreviewText;
        const std::string& GetDisplayText() const { return PreviewText ? *PreviewText : Text; }
        bool RichText = false;
        bool Bold = false;
        bool Italic = false;
        // A newly attached renderer needs its first translation even if the key has not changed.
        bool HasAppliedLocalization = false;

        // Defaults to IBMPlexSans GUID; without this, UUID() rolls a random id that resolves to nothing and the inspector shows "(Missing Asset)".
        UUID FontAssetId{ k_DefaultFontAssetId };

        // Cached resolved handle — populated by the renderer so the
        // FontManager lookup happens at most once per FontAssetId per
        // frame. Not serialized.
        FontHandle ResolvedFont{};

        // Pixel height the atlas is baked at; also drives display size
        // via the px→world conversion above. Reasonable values: 16-128.
        float FontSize = 32.0f;

        Funke::Color Color{ 1.0f, 1.0f, 1.0f, 1.0f };

        float LetterSpacing = 0.0f;

        // Extra space added between lines, in baked-atlas pixels (same unit as
        // LetterSpacing). 0 = the font's natural line height. Added on top of it,
        // so negative values tighten lines.
        float LineSpacing = 0.0f;

        TextAlignment HAlign = TextAlignment::Left;

        // Paragraph base direction for bidirectional text (Arabic, Hebrew mixed with Latin and numbers). Auto takes it
        // from each paragraph's first strong letter. Alignment stays as set: use Right for right-to-left paragraphs.
        TextDirection Direction = TextDirection::Auto;

        // Middle keeps existing scenes visually identical: single-line UI text was
        // already vertically centred in its rect and world text sat on its anchor.
        TextVerticalAlignment VAlign = TextVerticalAlignment::Middle;

        // World-space text (no RectTransform2D) never wraps; UI text wraps inside rect-width minus Margin. WrapWidth field removed — Margin already provides the inset.
        TextWrapMode WrapMode = TextWrapMode::None;

        // Off by default. When enabled (and WrapMode is None), auto-fit the RectTransform to the text each
        // frame. Turn off to size the rect manually — HAlign/VAlign then place the text
        // within it. Ignored when the text wraps (the rect width drives wrapping).
        bool AutoSize = false;

        // Screen-pixel insets: x=left, y=top, z=right (narrows wrap width), w=bottom (reserved). World-space text only honours x/y today.
        Vec4 Margin{ 0.0f, 0.0f, 0.0f, 0.0f };

        // Drawn under the glyphs, sized in text pixels (FontSize units) and faded with Color's alpha.
        // Outline: every letter grown by OutlineWidth, equally wide on all sides, 0 = off. Shadow: one copy at ShadowOffset (+y up), (0,0) = off.
        float OutlineWidth = 0.0f;
        Funke::Color OutlineColor{ 0.0f, 0.0f, 0.0f, 1.0f };
        Vec2 ShadowOffset{ 0.0f, 0.0f };
        Funke::Color ShadowColor{ 0.0f, 0.0f, 0.0f, 0.5f };

        // Sort batch — same semantics as SpriteRendererComponent. Text
        // batches independently from sprites today; the sort key only
        // matters within the text batch.
        int16_t SortingOrder = 0;
        uint8_t SortingLayer = 0;
    };

}
