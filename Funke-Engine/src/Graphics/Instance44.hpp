#pragma once
#include "Collections/Vec2.hpp"
#include "Collections/Color.hpp"
#include "Graphics/MaskSlice.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/TextureHandle.hpp"
#include <cstdint>

namespace Funke {
    // Cuts a world sprite out by the alpha of a second texture. World space; see Renderer2D::AddTextureMask.
    struct SpriteTextureMask {
        Funke::TextureHandle Texture{};
        SpriteUVRect UvRect{};
        Vec2 RectMin{};
        Vec2 RectMax{};
        Vec2 Pivot{};
        float Rotation{ 0.0f };
        MaskSlice Slice{};
    };

    // One quad of the 2D world. Written and read for every visible sprite every frame, so it stays small: what only the
    // interface needs belongs into GuiInstance.
    struct Instance44 {
        Vec2 Position{};
        Vec2 Scale{ 1.0f, 1.0f };
        float Rotation{ 0.0f };
        // Vertical shear before rotation (y += x * Shear, in scaled units) and the matching V shift across the quad;
        // TerrainRenderer2D draws its segments as sheared quads so neighbours share their edges.
        float Shear{ 0.0f };
        float UvShear{ 0.0f };
        Funke::Color Color{};
        Funke::TextureHandle TextureHandle{};
        short SortingOrder{ 0 };
        std::uint8_t SortingLayer{ 0 };
        // MaskTextureHandle is a normal map read with the sprite's own UVs (SceneSurface2D normals). Ignored with a
        // TextureMask.
        bool HasNormalMap{ false };
        SpriteUVRect UvRect{};
        // CPU-only: .material GUID with a custom Sprite2D shader; batches never mix materials.
        std::uint64_t Material{ 0 };
        // CPU-only GuiRenderer tiebreaker; not read by any shader.
        std::uint32_t DrawIndex{ 0 };
        // CPU-only: 1-based Mesh2DRenderer draw this marker stands for (a MeshRenderer2D in sort order); 0 = a quad.
        std::uint32_t Mesh2DDraw{ 0 };
        // Light groups and emission for scene effects (SceneSurface2D::EncodeTag); 0 = every group, no emission.
        std::uint32_t SurfaceTag{ 0 };
        Funke::TextureHandle MaskTextureHandle{};
        // From Renderer2D::AddTextureMask, valid for the view being drawn; 0 = none.
        std::uint32_t TextureMask{ 0 };

        Instance44(Vec2 pos,
            Vec2 scale,
            float rotation,
            Funke::Color color,
            Funke::TextureHandle tex,
            short sortingOrder,
            std::uint8_t sortingLayer,
            std::uint32_t drawIndex = 0)
            : Position(pos)
            , Scale(scale)
            , Rotation(rotation)
            , Color(color)
            , TextureHandle(tex)
            , SortingOrder(sortingOrder)
            , SortingLayer(sortingLayer)
            , DrawIndex(drawIndex)
        {
        }

        Instance44() = default;
    };
    static_assert(sizeof(Instance44) <= 104);

    // A quad of the interface (GuiRenderer, ScreenOverlay).
    struct GuiInstance : Instance44 {
        using Instance44::Instance44;

        // CPU-only, GuiRenderer: 1-based index of the entity's MaterialInstanceValuesComponent this pass; 0 = none.
        std::uint32_t InstanceValues{ 0 };

        // CPU-only scissor rect for GuiRenderer UI masking; not read by any shader.
        bool HasClip{ false };
        Vec2 ClipMin{};
        Vec2 ClipMax{};

        // Optional texture-backed UI mask. The scissor rect above still
        // limits raster work; these fields let the sprite shader reject
        // transparent pixels inside the mask texture.
        bool HasTextureMask{ false };
        SpriteUVRect MaskUvRect{};
        Vec2 MaskRectMin{};
        Vec2 MaskRectMax{};
        Vec2 MaskPivot{};
        float MaskRotation{ 0.0f };
        Funke::MaskSlice MaskSlice{};

        // CPU-only, GuiRenderer: with GlassBlur >= 0 this quad is glass over a blurred copy of what is already drawn.
        // Blur, lens Refraction and the rounded box's Corner are output pixels; Color tints it, Opacity fades it all.
        float GlassBlur{ -1.0f };
        float GlassRefraction{ 0.0f };
        float GlassCorner{ 0.0f };
        float GlassOpacity{ 1.0f };
        // Melts into touching glass quads; off, it is drawn on its own over what is before it.
        bool GlassMerge{ true };
        // A glass shape from a distance-field texture over the quad (text), with its range in output pixels.
        Funke::TextureHandle GlassMask{};
        float GlassMaskRange{ 0.0f };
        // CPU-only, GuiRenderer: 0 normal, 1 add, 2 multiply, 3 screen, 4 darken, 5 lighten.
        std::uint8_t Blend{ 0 };
        // Glass corners of their own (output pixels, clockwise from the top left); negative first value: GlassCorner.
        float GlassCorners[4]{ -1.0f, -1.0f, -1.0f, -1.0f };
        // A glass quad that filters what is drawn under it through GlassMatrix (4x5) instead of being glass.
        bool GlassFilter{ false };
        float GlassMatrix[20]{ 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0 };
        // A running border light on the quad's rounded box: phase 0..1, width in output pixels, tail color.
        bool GlassSweep{ false };
        float SweepPhase{ 0.0f };
        float SweepWidth{ 0.0f };
        Funke::Color SweepTail{};

        // GuiRenderer: a round-capped circular line around the quad's center instead of its texture, off at HalfWidth 0.
        // Radius (to the line's middle) and HalfWidth are shares of the quad's half size; Sweep is in radians from
        // Rotation, positive counterclockwise. Span > 0 blends Color into EndColor (0xRRGGBBAA, times EndAlpha) around
        // the center over that share of a turn, starting Lead turns before the line.
        struct ArcLine {
            float Radius{ 0.0f };
            float HalfWidth{ 0.0f };
            float Sweep{ 0.0f };
            float Span{ 0.0f };
            float Lead{ 0.0f };
            float EndAlpha{ 1.0f };
            std::uint32_t EndColor{ 0 };
        };
        ArcLine Arc{};
    };
}
