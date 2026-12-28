#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"

#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/SceneTextureBatch.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"

#include <algorithm>
#include <cmath>

using namespace Funke;

TEST_CASE("Game View previews preserve main cameras and their authored outputs") {
	auto scene = Scene::CreateDetachedScene("Game preview");
	auto flat = scene->CreateEmptyEntity();
	flat.AddComponent<Transform2DComponent>();
	auto& camera = flat.AddComponent<Camera2DComponent>();
	camera.Output.Target = CameraTarget::Screen;
	camera.Output.Width = .5f;
	auto world = scene->CreateEmptyEntity();
	world.AddComponent<Transform3DComponent>();
	world.AddComponent<Camera3DComponent>();
	const auto output = camera.Output;
	for (const int width : { 320, 640 }) {
		CameraTextures::AcquirePreview(*scene, flat.GetHandle(), false, width, 180);
		CameraTextures::AcquirePreview(*scene, world.GetHandle(), true, width, 180);
		CHECK(scene->GetMainCameraEntity() == flat.GetHandle());
		CHECK(Camera3DComponent::FindMain(*scene) == world.GetHandle());
		CHECK(camera.Output == output);
		CHECK(world.GetComponent<Camera3DComponent>().Output.Target == CameraTarget::Automatic);
	}
	CameraTextures::Release(*scene, flat.GetHandle(), false);
	CameraTextures::Release(*scene, world.GetHandle(), true);
	CHECK(camera.Output == output);
	CameraTextures::Info info;
	CHECK_FALSE(CameraTextures::GetInfo(*scene, flat.GetHandle(), false, info));
	CHECK_FALSE(CameraTextures::GetInfo(*scene, world.GetHandle(), true, info));
}

TEST_CASE("Texture cameras are never the main camera and map texture points into the scene") {
	Window::SetUIRegion(0, 0, 200, 100);
	struct ClearRegion { ~ClearRegion() { Window::ClearUIRegion(); } } clearRegion;
	auto scene = Scene::CreateDetachedScene("Camera textures");
	Entity preview = scene->CreateEmptyEntity();
	auto& previewTransform = preview.AddComponent<Transform2DComponent>();
	previewTransform.Position = { 10, 20 };
	auto& previewCamera = preview.AddComponent<Camera2DComponent>();
	previewCamera.SetOrthographicSize(5);
	Entity main = scene->CreateEmptyEntity();
	main.AddComponent<Transform2DComponent>();
	main.AddComponent<Camera2DComponent>();

	// Without a GPU there is no texture, but the camera still leaves the screen to the other one.
	CameraTextures::Acquire(*scene, preview.GetHandle(), false, 0, 0);
	CHECK(preview.GetComponent<Camera2DComponent>().Output.Target == CameraTarget::Texture);
	CHECK(scene->GetMainCamera() == &main.GetComponent<Camera2DComponent>());
	CameraTextures::Info info;
	CHECK(CameraTextures::GetInfo(*scene, preview.GetHandle(), false, info));
	CHECK(info.Acquired);

	// The full output on a 200 x 100 surface is twice as wide as high: 10 x 5 half extents around the camera.
	float out[6] = {};
	REQUIRE(CameraTextures::ViewPoint(*scene, preview.GetHandle(), false, 0.5f, 0.5f, out));
	CHECK(out[0] == doctest::Approx(10));
	CHECK(out[1] == doctest::Approx(20));
	REQUIRE(CameraTextures::ViewPoint(*scene, preview.GetHandle(), false, 1, 0, out));
	CHECK(out[0] == doctest::Approx(20));
	CHECK(out[1] == doctest::Approx(25));
	CHECK_FALSE(CameraTextures::ViewPoint(*scene, preview.GetHandle(), true, 0.5f, 0.5f, out));

	Entity eye = scene->CreateEmptyEntity();
	eye.AddComponent<Transform3DComponent>().Position = { 0, 0, 4 };
	eye.AddComponent<Camera3DComponent>().Output.Target = CameraTarget::Texture;
	Entity world = scene->CreateEmptyEntity();
	world.AddComponent<Transform3DComponent>();
	world.AddComponent<Camera3DComponent>();
	CHECK(Camera3DComponent::FindMain(*scene) == world.GetHandle());
	REQUIRE(CameraTextures::ViewPoint(*scene, eye.GetHandle(), true, 0.5f, 0.5f, out));
	CHECK(out[0] == doctest::Approx(0));
	CHECK(out[1] == doctest::Approx(0));
	CHECK(out[5] == doctest::Approx(-1));

	CameraTextures::Release(*scene, preview.GetHandle(), false);
	CHECK(preview.GetComponent<Camera2DComponent>().Output.Target == CameraTarget::Automatic);
	CHECK_FALSE(CameraTextures::GetInfo(*scene, preview.GetHandle(), false, info));
}

namespace {
	class CameraTextureApplication final : public Application {
	public:
		bool Completed = false;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Camera textures", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("camera-textures")) return;
			Renderer2D sprites;
			sprites.Initialize();
			struct Cleanup {
				Renderer2D& Sprites;
				~Cleanup() { RenderApi::BindDefaultFramebuffer(); Sprites.Shutdown(); }
			} cleanup{ sprites };
			const uint8_t white[] = { 255, 255, 255, 255 };
			const uint64_t square = TextureManager::CreateRuntimeTexture(1, 1, white, Filter::Point);
			if (!square) return;
			auto scene = Scene::CreateDetachedScene("Camera texture");
			Entity camera = scene->CreateEmptyEntity();
			camera.AddComponent<Transform2DComponent>().Position = { 100, 0 };
			auto& lens = camera.AddComponent<Camera2DComponent>();
			lens.SetOrthographicSize(2);
			lens.SetClearColor(Color(1, 0, 0, 1));
			Entity dot = scene->CreateEmptyEntity();
			dot.AddComponent<Transform2DComponent>().Position = { 100, 0 };
			auto& sprite = dot.AddComponent<SpriteRendererComponent>();
			sprite.TextureHandle = TextureManager::LoadTextureByUUID(square);
			sprite.Color = Color(0, 1, 0, 1);
			GameViews::Scenes scenes = [&](const auto& render) { render(*scene); };

			const uint64_t texture = CameraTextures::Acquire(*scene, camera.GetHandle(), false, 32, 16);
			REQUIRE(TextureManager::IsRuntimeTextureUUID(texture));
			CameraTextures::Render(&sprites, nullptr, &scenes);
			CameraTextures::Info info;
			REQUIRE(CameraTextures::GetInfo(*scene, camera.GetHandle(), false, info));
			CHECK((info.Texture == texture && info.Width == 32 && info.Height == 16 && info.RenderCount == 1));
			const auto* buffer = CameraTextures::GetFramebuffer(*scene, camera.GetHandle());
			std::vector<uint8_t> pixels;
			REQUIRE((buffer && buffer->ReadPixelsRGBA8(pixels)));
			// 2 world units are 8 pixels: the green unit square covers the middle 4 x 4.
			auto expected = GpuTestEvidence::Solid(32, 16, { 255, 0, 0, 255 });
			GpuTestEvidence::Rectangle(expected, 32, 14, 6, 18, 10, { 0, 255, 0, 255 });
			CHECK(GpuTestEvidence::Compare("camera-texture-2d", 32, 16, pixels, expected));
			const Texture2D* shown = TextureManager::GetTexture(TextureManager::LoadTextureByUUID(texture));
			CHECK((shown && shown->GetWidth() == 32 && shown->GetHeight() == 16));

			// A resize keeps the id; on demand renders once per request.
			CHECK(CameraTextures::Acquire(*scene, camera.GetHandle(), false, 64, 32, CameraTextures::UpdateMode::OnDemand) == texture);
			shown = TextureManager::GetTexture(TextureManager::LoadTextureByUUID(texture));
			CHECK((shown && shown->GetWidth() == 64 && shown->GetHeight() == 32));
			CameraTextures::Render(&sprites, nullptr, &scenes);
			CameraTextures::Render(&sprites, nullptr, &scenes);
			REQUIRE(CameraTextures::GetInfo(*scene, camera.GetHandle(), false, info));
			CHECK(info.RenderCount == 2);
			CameraTextures::RequestRender(*scene, camera.GetHandle(), false);
			CameraTextures::Render(&sprites, nullptr, &scenes);
			REQUIRE(CameraTextures::GetInfo(*scene, camera.GetHandle(), false, info));
			CHECK(info.RenderCount == 3);

			// Screen UI laid out on a 64 x 32 surface lands scaled by half in the 32 x 16 texture; an image of the
			// texture itself shows the previous frame instead of recursing.
			{
				Window::SetUIRegion(0, 0, 64, 32);
				struct ClearRegion { ~ClearRegion() { Window::ClearUIRegion(); } } clearRegion;
				CHECK(CameraTextures::Acquire(*scene, camera.GetHandle(), false, 32, 16) == texture);
				CHECK(CameraTextures::SetScreenUI(*scene, camera.GetHandle(), false, true));
				REQUIRE(CameraTextures::GetInfo(*scene, camera.GetHandle(), false, info));
				CHECK(info.ScreenUI);
				Entity hud = scene->CreateEmptyEntity();
				hud.AddComponent<RectTransform2DComponent>().SizeDelta = { 32, 16 };
				auto& panel = hud.AddComponent<ImageComponent>();
				panel.TextureHandle = TextureManager::LoadTextureByUUID(square);
				panel.Color = Color(0, 0, 1, 1);
				Entity mirror = scene->CreateEmptyEntity();
				auto& mirrorRect = mirror.AddComponent<RectTransform2DComponent>();
				mirrorRect.SizeDelta = { 8, 8 };
				mirrorRect.AnchoredPosition = { -28, 12 };
				mirror.AddComponent<ImageComponent>().TextureHandle = TextureManager::LoadTextureByUUID(texture);
				CameraTextures::Render(&sprites, nullptr, &scenes);
				CameraTextures::Render(&sprites, nullptr, &scenes);
				REQUIRE(CameraTextures::GetInfo(*scene, camera.GetHandle(), false, info));
				CHECK(info.RenderCount == 5);
				const auto* withUI = CameraTextures::GetFramebuffer(*scene, camera.GetHandle());
				REQUIRE((withUI && withUI->ReadPixelsRGBA8(pixels)));
				auto framed = GpuTestEvidence::Solid(32, 16, { 255, 0, 0, 255 });
				GpuTestEvidence::Rectangle(framed, 32, 8, 4, 24, 12, { 0, 0, 255, 255 });
				// The mirror's 4 x 4 corner shows the previous frame scaled down: its blue panel sits in the middle.
				const auto at = [&](int x, int y) { return pixels.data() + (static_cast<size_t>(y) * 32 + x) * 4; };
				CHECK((at(1, 1)[2] > 200 && at(1, 1)[0] < 60));
				for (int y = 0; y < 4; ++y)
					for (int x = 0; x < 4; ++x) std::copy_n(at(x, y), 4, framed.data() + (static_cast<size_t>(y) * 32 + x) * 4);
				CHECK(GpuTestEvidence::Compare("camera-texture-screen-ui", 32, 16, pixels, framed));
				CHECK(CameraTextures::SetScreenUI(*scene, camera.GetHandle(), false, false));
				CameraTextures::Render(&sprites, nullptr, &scenes);
				REQUIRE((withUI->ReadPixelsRGBA8(pixels)));
				auto plain = GpuTestEvidence::Solid(32, 16, { 255, 0, 0, 255 });
				GpuTestEvidence::Rectangle(plain, 32, 14, 6, 18, 10, { 0, 255, 0, 255 });
				CHECK(GpuTestEvidence::Compare("camera-texture-without-ui", 32, 16, pixels, plain));
			}

			// Small scene textures can share a D3D12 allocation. Draw after the
			// import ends, replace one layer, then release it and check its neighbor.
			std::array<TextureHandle, 13> handles{};
			{
				SceneTextureBatch batch;
				for (size_t i = 0; i < handles.size(); ++i) {
					const auto value = static_cast<uint8_t>(i % 2 ? 255 : 0);
					ImageData image(16, 16, GpuTestEvidence::Solid(16, 16, { value, value, uint8_t(255 - value), 255 }));
					handles[i] = TextureManager::LoadTextureFromImage("scene-layer-" + std::to_string(i), image, Filter::Trilinear);
					REQUIRE(TextureManager::IsValid(handles[i]));
				}
			}
			sprite.Color = Color(1, 1, 1, 1);
			auto checkLayer = [&](size_t index, std::array<uint8_t, 4> color) {
				sprite.TextureHandle = handles[index];
				CameraTextures::Render(&sprites, nullptr, &scenes);
				const auto* output = CameraTextures::GetFramebuffer(*scene, camera.GetHandle());
				REQUIRE((output && output->ReadPixelsRGBA8(pixels)));
				REQUIRE(pixels.size() == 32 * 16 * 4);
				CHECK(std::equal(color.begin(), color.end(), pixels.begin() + (8 * 32 + 16) * 4));
			};
			checkLayer(3, { 255, 255, 0, 255 });
			checkLayer(4, { 0, 0, 255, 255 });
			checkLayer(12, { 0, 0, 255, 255 });
			const auto green = GpuTestEvidence::Solid(16, 16, { 0, 255, 0, 255 });
			auto* changed = TextureManager::GetTexture(handles[4]);
			REQUIRE(changed);
			REQUIRE(changed->UploadPixels(green.data(), green.size()));
			checkLayer(4, { 0, 255, 0, 255 });
			TextureManager::UnloadTexture(handles[4]);
			checkLayer(3, { 255, 255, 0, 255 });
			sprite.TextureHandle = TextureManager::LoadTextureByUUID(square);
			for (auto handle : handles) if (TextureManager::IsValid(handle)) TextureManager::UnloadTexture(handle);

			CameraTextures::Release(*scene, camera.GetHandle(), false);
			CHECK_FALSE(TextureManager::IsRuntimeTextureUUID(texture));
			CHECK(lens.Output.Target == CameraTarget::Automatic);
			TextureManager::DestroyRuntimeTexture(square);
			Completed = true;
		}
	};
}

TEST_CASE("GPU camera textures render a camera into a runtime texture that keeps its id" * doctest::skip(!GpuTestEvidence::Requested())) {
	CameraTextureApplication application;
	struct RunCleanup {
		~RunCleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char name[] = "Funke-Camera-Textures";
	char background[] = "--background";
	char* arguments[] = { name, background };
	Application::SetCommandLineArgs(2, arguments);
	CHECK(application.Run() == 0);
	CHECK(application.Completed);
}
