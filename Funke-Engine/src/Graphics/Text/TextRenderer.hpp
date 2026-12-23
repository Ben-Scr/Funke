#pragma once
#include "Collections/AABB.hpp"
#include "Collections/Color.hpp"
#include "Collections/Vec2.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Core/Export.hpp"
#include "Graphics/MaskSlice.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/Text/FontHandle.hpp"
#include "Graphics/TextureHandle.hpp"

#include <cstdint>
#include <glm/mat4x4.hpp>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

    namespace TextLayout { struct Layout; }
    namespace QuadVisibility { struct Clip; }

    struct TextBatch;
    namespace WebGPUBackend { struct CurrentTargetInfo; }

    class Scene;
    class Framebuffer;
    class Shader;
    class Font;
    struct TextRendererComponent;

    // One glyph, drawn as an instanced quad. Glyphs are parallelograms (shear and rotation are affine): the shader
    // places corner (fx, fy) at Origin + fx * EdgeX + fy * EdgeY and samples mix(Uv.xy, Uv.zw, (fx, fy)).
    struct TextVertex {
        float Origin[2]{ 0.0f, 0.0f };
        float EdgeX[2]{ 0.0f, 0.0f };
        float EdgeY[2]{ 0.0f, 0.0f };
        float Uv[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        // Negative for color glyphs (see TextRenderer::EmitText): -1 own colors, -2 - red a tinted silhouette.
        float R = 1.0f;
        float G = 1.0f;
        float B = 1.0f;
        float A = 1.0f;
        float MaskRect[4]{ 0.0f, 0.0f, 0.0f, 0.0f };
        float MaskRot[4]{ 0.0f, 0.0f, 1.0f, 0.0f };
        float MaskUv[4]{ 0.0f, 0.0f, 1.0f, 1.0f };
        std::uint32_t MaskSlice[4]{ 0u, 0u, 0u, 0u }; // MaskSlice::Packed
        // Without a texture mask (MaskRect[2] == 0) MaskRect[0] carries -SurfaceTag for surface passes.
    };

    // Scale = (FontSize / atlasBakedSize) / k_TextPixelsPerWorldUnit for entity text; (desiredPixelHeight / atlasBakedSize) for screen-space.
    // Text is a non-owning view; caller must keep the source alive for the duration of RenderInstances.
    struct FUNKE_API TextDrawCmd {
        Font* FontPtr = nullptr;
        std::string_view Text;
        bool RichText = false;
        bool Bold = false;
        bool Italic = false;
        float FontSize = 32.0f;
        float X = 0.0f;
        float Y = 0.0f;
        float Scale = 1.0f;
        float LetterSpacing = 0.0f;
        // Extra per-line advance in baked-atlas pixels (added to the font's line height).
        float LineSpacing = 0.0f;
        Color Tint{};
        TextAlignment Align = TextAlignment::Left;
        TextDirection Direction = TextDirection::Auto;
        // Distributes a multi-line block above/below cmd.Y. Top is the natural
        // "Y is the first baseline" default that single-line callers (gizmos) assume.
        TextVerticalAlignment VAlign = TextVerticalAlignment::Top;
        // WrapWidthPixels in atlas-pixel units (no Scale baked in); 0/negative short-circuits to no-wrap.
        TextWrapMode Wrap = TextWrapMode::None;
        float WrapWidthPixels = 0.0f;
        int16_t SortingOrder = 0;
        uint8_t SortingLayer = 0;
        std::uint32_t DrawIndex = 0; // tiebreaker after (SortingLayer, SortingOrder); lower = drawn first

        bool HasClip = false; // when true GuiRenderer applies glScissor for text under a UI Mask
        Vec2 ClipMin{};
        Vec2 ClipMax{};

        bool HasTextureMask = false;
        TextureHandle MaskTextureHandle{};
        SpriteUVRect MaskUvRect{};
        Vec2 MaskRectMin{};
        Vec2 MaskRectMax{};
        Vec2 MaskPivot{};
        float MaskRotation = 0.0f;
        Funke::MaskSlice MaskSlice{};
        // World text: light groups and emission (Instance44::SurfaceTag); ignored with a texture mask.
        std::uint32_t SurfaceTag = 0;

        // EmitText short-circuits the rotation step when zero, keeping the common axis-aligned path fast.
        float Rotation = 0.0f;
        Vec2 Pivot{};

        // In cmd units (X/Y space); see SetEffects.
        float OutlineWidth = 0.0f;
        Color OutlineColor{};
        Vec2 ShadowOffset{};
        Color ShadowColor{};

        // Takes the component's outline and shadow; unitsPerTextPixel converts its text pixels into X/Y units.
        void SetEffects(const TextRendererComponent& text, float unitsPerTextPixel);
    };

    class FUNKE_API TextRenderer {
    public:
        TextRenderer();
        ~TextRenderer();

        TextRenderer(const TextRenderer&) = delete;
        TextRenderer& operator=(const TextRenderer&) = delete;

        // GL setup. Safe to call once a GL context is alive.
        void Initialize();

        // emission/groups/normals: the Renderer2D surface targets (SceneSurface2D) when the scene pass writes them.
        void RenderScene(Scene& scene, const glm::mat4& vp, const AABB& viewportAABB,
            const Framebuffer* emission = nullptr, const Framebuffer* groups = nullptr,
            const Framebuffer* normals = nullptr);

        // viewId routes text onto the caller's framebuffer (0xFFFF = current view); scissorCache re-applies clip across multi-atlas Mask spans (0xFFFF = no scissor).
        void RenderInstances(std::span<const TextDrawCmd> commands, const glm::mat4& mvp,
            unsigned short viewId = 0xFFFFu,
            unsigned short scissorCache = 0xFFFFu, bool depthTest = false);

        // For callers that record text into their own render pass (TextBatch.hpp): reset, append every group of
        // commands, upload once, then draw batch.Runs. An unchanged batch can be drawn again without these calls while
        // IsBatchCurrent holds and WebGPUBackend::GetTextureRevision stays the same.
        static void ResetBatch(TextBatch& batch);
        bool AppendBatch(TextBatch& batch, std::span<const TextDrawCmd> commands, const glm::mat4& mvp,
            const WebGPUBackend::CurrentTargetInfo& target, bool depthTest);
        static bool UploadBatch(TextBatch& batch, const glm::mat4& mvp);
        static bool IsBatchCurrent(const TextBatch& batch, const WebGPUBackend::CurrentTargetInfo& target, bool depthTest);

        static Font* ResolveFont(TextRendererComponent& text);

        // Bakes the atlas at an explicit pixel size; use for scaled RectTransform text to avoid upscaling a smaller bake.
        static Font* ResolveFontAtPixelSize(TextRendererComponent& text, float pixelSize);

        // Returns size in atlas-pixel units; caller converts to screen pixels via (FontSize / font.GetPixelSize()).
        // lineSpacing widens the multi-line height by (lineCount-1)*lineSpacing.
        static Vec2 MeasureNaturalSize(Font& font, std::string_view text, float letterSpacing,
            float lineSpacing = 0.0f, bool richText = false, float fontSize = 32.0f,
            bool bold = false, bool italic = false);

        static const TextLayout::Layout& GetLayout(const TextDrawCmd& command);

        // Visual line byte-ranges [begin,end) for the text under the given wrap settings,
        // identical to what EmitText renders, so caret/selection/hit-test agree with the
        // wrapped rows. wrapWidthPixels is in baked-atlas pixels; pass 0 or WrapMode::None
        // to split on '\n' only.
        static void ComputeVisualLines(Font& font, std::string_view text, float letterSpacing,
        	TextWrapMode wrapMode, float wrapWidthPixels,
            std::vector<std::pair<size_t, size_t>>& out, bool bold = false,
            TextDirection direction = TextDirection::Auto);

        // Drop GL state. Must run while the GL context is still alive.
        void Shutdown();

        bool IsInitialized() const { return m_IsInitialized; }
        size_t GetGlyphsRenderedLastFrame() const { return m_LastFrameGlyphCount; }
        size_t GetDrawCallsLastFrame() const { return m_LastFrameDrawCalls; }

    private:
        struct GlyphBatchKey {
            unsigned AtlasTexture = 0;
            int16_t SortingOrder = 0;
            uint8_t SortingLayer = 0;
        };

        struct GlyphRun {
            GlyphBatchKey Key{};
            size_t VertexStart = 0;
            size_t VertexCount = 0;
        };

        void EnsureGpuCapacity(size_t requiredBytes);
        void BuildRuns(std::span<const TextDrawCmd> commands, const glm::mat4& mvp,
            uint32_t targetWidth, uint32_t targetHeight, TextBatch& batch);
        // True when all of it lies inside the clip.
        bool EmitText(const TextLayout::Layout& layout, bool outlines, const TextDrawCmd& command,
            float offsetX, float offsetY, const Color& color,
            const glm::mat4& mvp, const QuadVisibility::Clip& clip, bool useTextColors, glm::vec4& box);

        bool m_IsInitialized = false;

        unsigned m_VAO = 0;
        unsigned m_VBO = 0;
        size_t m_VBOCapacity = 0;

        // Reused across frames so we don't allocate in the hot path.
        std::vector<TextVertex> m_Vertices;
        std::vector<GlyphRun> m_Runs;
        std::vector<TextDrawCmd> m_PendingDrawCmds; // capacity persists across frames
        std::vector<size_t> m_Order;
        // Set only while RenderScene draws into a surface pass.
        const Framebuffer* m_SurfaceEmission = nullptr;
        const Framebuffer* m_SurfaceGroups = nullptr;
        const Framebuffer* m_SurfaceNormals = nullptr;

        std::unique_ptr<Shader> m_Shader;
        int m_uMVP = -1;
        int m_uAtlas = -1;

        size_t m_LastFrameGlyphCount = 0;
        size_t m_LastFrameDrawCalls = 0;
    };

}
