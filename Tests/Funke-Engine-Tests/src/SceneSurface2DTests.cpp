#include <doctest/doctest.h>

#include "Graphics/Renderer2D.hpp"
#include "Graphics/SceneSurface2D.hpp"
#include "Graphics/SpriteResources.hpp"
#include "Scene/Scene.hpp"

#include <cstdint>

using namespace Funke;

namespace {
	struct SurfaceTestTag {
		uint32_t Groups = SceneSurface2D::k_AllGroups;
		float Emission = 0.0f;
	};

	uint32_t ReadTestTag(const void* component) {
		const auto& tag = *static_cast<const SurfaceTestTag*>(component);
		return SceneSurface2D::EncodeTag(tag.Groups, tag.Emission);
	}
}

TEST_CASE("Surface tags default to every group without emission") {
	CHECK(SceneSurface2D::EncodeTag(SceneSurface2D::k_AllGroups, 0.0f) == 0u);
	CHECK(SceneSurface2D::TagGroups(0) == SceneSurface2D::k_AllGroups);
	CHECK(SceneSurface2D::TagEmission(0) == 0.0f);
	const uint32_t tag = SceneSurface2D::EncodeTag(0x0005u, 0.5f);
	CHECK(SceneSurface2D::TagGroups(tag) == 0x0005u);
	CHECK(SceneSurface2D::TagEmission(tag) == doctest::Approx(128.0f / 255.0f));
	// Out-of-range input clamps; bits above the 16 groups are ignored.
	CHECK(SceneSurface2D::TagEmission(SceneSurface2D::EncodeTag(0, 7.0f)) == 1.0f);
	CHECK(SceneSurface2D::TagEmission(SceneSurface2D::EncodeTag(0, -1.0f)) == 0.0f);
	CHECK(SceneSurface2D::TagGroups(SceneSurface2D::EncodeTag(0x30001u, 0.0f)) == 0x0001u);
	CHECK(SceneSurface2D::EncodeTag(0, 1.0f) <= SceneSurface2D::k_MaxTag);
}

TEST_CASE("Sprite encoding carries the surface tag exactly and leaves the UI arc flag alone") {
	Instance44 sprite;
	WebGPUSpriteResources::SpriteInstance gpu{};
	WebGPUSpriteResources::EncodeInstance44(sprite, gpu);
	CHECK(gpu.Rot[3] == 0.0f);
	for (uint32_t tag : { 1u, 0xFFFFu, 0x10000u, 0xFF8001u, SceneSurface2D::k_MaxTag }) {
		CAPTURE(tag);
		sprite.SurfaceTag = tag;
		WebGPUSpriteResources::EncodeInstance44(sprite, gpu);
		CHECK(gpu.Rot[3] <= 0.0f);
		CHECK(static_cast<uint32_t>(-gpu.Rot[3]) == tag);
	}
}

TEST_CASE("Surface tag sources resolve per entity and unregister cleanly") {
	auto scene = Scene::CreateDetachedScene("Surface tags");
	auto tagged = scene->CreateEntity();
	auto plain = scene->CreateEntity();
	tagged.AddComponent<SurfaceTestTag>(SurfaceTestTag{ 0x0002u, 1.0f });
	CHECK(Renderer2D::GetSurfaceTag(*scene, tagged.GetHandle()) == 0u);

	const uint32_t token = Renderer2D::RegisterSurfaceTagSource({ entt::type_hash<SurfaceTestTag>::value(), ReadTestTag });
	REQUIRE(token != 0);
	CHECK(Renderer2D::RegisterSurfaceTagSource({ 1u, nullptr }) == 0u);
	CHECK(Renderer2D::GetSurfaceTag(*scene, tagged.GetHandle()) == SceneSurface2D::EncodeTag(0x0002u, 1.0f));
	CHECK(Renderer2D::GetSurfaceTag(*scene, plain.GetHandle()) == 0u);
	tagged.GetComponent<SurfaceTestTag>().Emission = 0.0f;
	CHECK(Renderer2D::GetSurfaceTag(*scene, tagged.GetHandle()) == SceneSurface2D::EncodeTag(0x0002u, 0.0f));

	Renderer2D::UnregisterSurfaceTagSource(token);
	CHECK(Renderer2D::GetSurfaceTag(*scene, tagged.GetHandle()) == 0u);
}
