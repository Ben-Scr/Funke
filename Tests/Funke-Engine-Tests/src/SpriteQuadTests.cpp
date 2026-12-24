#include <doctest/doctest.h>

#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Graphics/SpriteQuad.hpp"
#include "Graphics/SpriteResources.hpp"

#include <array>
#include <cmath>

using namespace Funke;

namespace {
	// A 128x64 px slice at 128 px per unit with a bottom-centre pivot.
	SpriteGeometry FeetPivotGeometry() {
		SpriteGeometry geometry;
		geometry.Size = { 1.0f, 0.5f };
		geometry.PivotOffset = { 0.0f, 0.25f };
		return geometry;
	}
}

TEST_CASE("Sprite encoding preserves packed attributes and clears a previous mask") {
	GuiInstance sprite;
	sprite.Position = { 2, -3 };
	sprite.Scale = { 4, -5 };
	sprite.Color = { 0.25f, 0.5f, 0.75f, 1 };
	sprite.UvRect = { 1, 0.75f, 0, 0.25f, false };
	sprite.HasTextureMask = true;
	sprite.MaskRectMin = { 1, 2 };
	sprite.MaskRectMax = { 3, 6 };
	sprite.MaskPivot = { 7, 8 };
	sprite.MaskUvRect = { 0, 0.25f, 0.5f, 0.75f, false };
	sprite.MaskSlice = PackMaskSlice({ 0.1f, 0.9f, 0.25f, 0.75f }, { 0.2f, 0.8f, 0.25f, 0.75f });
	WebGPUSpriteResources::SpriteInstance gpu{};
	WebGPUSpriteResources::EncodeInstance44(sprite, gpu);
	CHECK(std::to_array(gpu.MaskSlice) == std::to_array(sprite.MaskSlice.Packed));
	CHECK((gpu.MaskSlice[0] & 0xFFFFu) == 6554u); // 0.1 as unorm16, low half like WGSL unpack2x16unorm
	CHECK(std::to_array(gpu.Pos) == std::array{ 2.0f, -3.0f });
	CHECK(std::to_array(gpu.Scale) == std::array{ 4.0f, -5.0f });
	CHECK(std::to_array(gpu.Color) == std::array{ 0.25f, 0.5f, 0.75f, 1.0f });
	CHECK(std::to_array(gpu.Uv) == std::array{ 1.0f, 0.75f, 0.0f, 0.25f });
	CHECK(std::to_array(gpu.MaskRect) == std::array{ 1.0f, 2.0f, 0.5f, 0.25f });
	CHECK(std::to_array(gpu.MaskUv) == std::array{ 0.0f, 0.25f, 0.5f, 0.75f });
	sprite.HasTextureMask = false;
	WebGPUSpriteResources::EncodeInstance44(sprite, gpu);
	CHECK(std::to_array(gpu.MaskRect) == std::array{ 0.0f, 0.0f, 0.0f, 0.0f });
	CHECK(std::to_array(gpu.MaskRot) == std::array{ 0.0f, 0.0f, 1.0f, 0.0f });
	CHECK(std::to_array(gpu.MaskUv) == std::array{ 0.0f, 0.0f, 1.0f, 1.0f });
	CHECK(std::to_array(gpu.MaskSlice) == std::array{ 0u, 0u, 0u, 0u });
}

TEST_CASE("Native-size sprites sit on their pivot and follow the transform scale") {
	Transform2DComponent transform({ 3.0f, 2.0f }, { 2.0f, 2.0f });
	const SpriteQuad quad = PlaceSpriteQuad(transform, FeetPivotGeometry());
	CHECK(quad.Size.x == doctest::Approx(2.0f));
	CHECK(quad.Size.y == doctest::Approx(1.0f));
	CHECK(quad.Center.x == doctest::Approx(3.0f));
	CHECK(quad.Center.y == doctest::Approx(2.5f));
}

TEST_CASE("The pivot offset rotates with the transform") {
	Transform2DComponent transform({ 0.0f, 0.0f }, { 1.0f, 1.0f }, 3.14159265f * 0.5f);
	const SpriteQuad quad = PlaceSpriteQuad(transform, FeetPivotGeometry());
	CHECK(quad.Center.x == doctest::Approx(-0.25f));
	CHECK(quad.Center.y == doctest::Approx(0.0f).epsilon(1e-5));
}

TEST_CASE("Sprites without pixels per unit fill the transform scale") {
	Transform2DComponent transform({ 1.0f, -1.0f }, { 4.0f, 3.0f });
	SpriteRendererComponent sprite;
	const SpriteQuad quad = ResolveSpriteQuad(transform, sprite);
	CHECK(quad.Center.x == doctest::Approx(1.0f));
	CHECK(quad.Center.y == doctest::Approx(-1.0f));
	CHECK(quad.Size.x == doctest::Approx(4.0f));
	CHECK(quad.Size.y == doctest::Approx(3.0f));
}

TEST_CASE("Flips mirror the UVs") {
	SpriteRendererComponent sprite;
	sprite.FlipX = true;
	SpriteGeometry geometry = ResolveSpriteGeometry(sprite);
	CHECK(geometry.Uv.U0 > geometry.Uv.U1);
	CHECK(geometry.Uv.V0 < geometry.Uv.V1);

	sprite.FlipX = false;
	sprite.FlipY = true;
	geometry = ResolveSpriteGeometry(sprite);
	CHECK(geometry.Uv.U0 < geometry.Uv.U1);
	CHECK(geometry.Uv.V0 > geometry.Uv.V1);
}

TEST_CASE("The geometry key changes with every input that changes the geometry") {
	SpriteRendererComponent sprite;
	const uint64_t base = ComputeSpriteGeometryKey(sprite);
	CHECK(base != 0);
	auto alternateTexture = sprite;
	++alternateTexture.TextureHandle.index;
	CHECK(ComputeSpriteGeometryKey(alternateTexture) == base);
	auto vertical = sprite;
	vertical.FlipY = true;
	CHECK(ComputeSpriteGeometryKey(vertical) != base);

	SpriteRendererComponent named = sprite;
	named.SpriteName = "walk_0";
	CHECK(ComputeSpriteGeometryKey(named) != base);

	SpriteRendererComponent native = sprite;
	native.PixelsPerUnit = 32.0f;
	CHECK(ComputeSpriteGeometryKey(native) != base);

	SpriteRendererComponent flipped = sprite;
	flipped.FlipX = true;
	CHECK(ComputeSpriteGeometryKey(flipped) != base);
	CHECK(ComputeSpriteGeometryKey(flipped) == ComputeSpriteGeometryKey(flipped));
}
