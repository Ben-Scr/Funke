#include <doctest/doctest.h>

#include "GpuTestEvidence.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/VideoPlayerComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Video/VideoPlayerSystem.hpp"
#include "Video/VideoDecoder.hpp"
#include "Video/VideoPlayers.hpp"

#include <chrono>
#include <cmath>
#include <thread>
#include <filesystem>

using namespace Funke;

namespace {
	// 64x48, 10 fps solid red with a 440 Hz tone, 1 s (H.264 baseline + AAC), made with ffmpeg lavfi.
	std::string FixturePath() {
		const auto root = std::filesystem::path(__FILE__).parent_path().parent_path();
		return (root / "fixtures" / "video" / "red-64x48-1s.mp4").string();
	}

	VideoDecoder::Result ReadVideoFrame(VideoDecoder& decoder, DecodedVideoFrame& frame) {
		for (int attempt = 0; attempt < 500; ++attempt) {
			const VideoDecoder::Result result = decoder.ReadVideo(frame);
			if (result != VideoDecoder::Result::Again) {
				return result;
			}
		}
		return VideoDecoder::Result::Again;
	}
}

TEST_CASE("VideoDecoder decodes size, colour, audio and seeks") {
	std::unique_ptr<VideoDecoder> decoder = VideoDecoder::Create();
	if (!decoder) {
		MESSAGE("No video decoder on this platform");
		return;
	}
	VideoStreamInfo info;
	std::string error;
	REQUIRE_MESSAGE(decoder->Open(FixturePath(), true, info, error), error);
	CHECK(info.HasVideo);
	CHECK(info.HasAudio);
	CHECK(info.Width == 64);
	CHECK(info.Height == 48);
	CHECK(info.Duration == doctest::Approx(1.0).epsilon(0.1));
	CHECK(info.SampleRate == 48000);
	CHECK(info.Channels >= 1);

	DecodedVideoFrame frame;
	REQUIRE(ReadVideoFrame(*decoder, frame) == VideoDecoder::Result::Ok);
	REQUIRE(frame.Rgba.size() == 64u * 48u * 4u);
	CHECK(frame.Time == doctest::Approx(0.0).epsilon(0.05));
	const uint8_t* centre = frame.Rgba.data() + (24 * 64 + 32) * 4;
	CHECK(centre[0] > 200); // red, through YUV 4:2:0 and back
	CHECK(centre[1] < 60);
	CHECK(centre[2] < 60);
	CHECK(centre[3] == 255);

	std::vector<float> samples;
	double audioTime = -1.0;
	VideoDecoder::Result audio = VideoDecoder::Result::Again;
	for (int attempt = 0; attempt < 500 && audio == VideoDecoder::Result::Again; ++attempt) {
		audio = decoder->ReadAudio(samples, audioTime);
	}
	REQUIRE(audio == VideoDecoder::Result::Ok);
	CHECK(!samples.empty());
	CHECK(audioTime >= 0.0);

	CHECK(decoder->Seek(0.5));
	REQUIRE(ReadVideoFrame(*decoder, frame) == VideoDecoder::Result::Ok);
	CHECK(frame.Time <= 0.55); // key frame at or before the target

	int frames = 1;
	VideoDecoder::Result result = VideoDecoder::Result::Ok;
	while (frames < 100 && (result = ReadVideoFrame(*decoder, frame)) == VideoDecoder::Result::Ok) {
		++frames;
	}
	CHECK(result == VideoDecoder::Result::End);
	CHECK(frame.Time < 1.05);
}

TEST_CASE("VideoDecoder audio-only open skips the picture") {
	std::unique_ptr<VideoDecoder> decoder = VideoDecoder::Create();
	if (!decoder) {
		return;
	}
	VideoStreamInfo info;
	std::string error;
	REQUIRE_MESSAGE(decoder->Open(FixturePath(), false, info, error), error);
	CHECK_FALSE(info.HasVideo);
	CHECK(info.HasAudio);
	CHECK(info.Width == 0);
}

TEST_CASE("VideoPlayers rejects missing files") {
	CHECK(VideoPlayers::Open("") == 0);
	CHECK(VideoPlayers::Open("definitely/missing/video.mp4") == 0);
	CHECK_FALSE(VideoPlayers::IsValid(0));
}

TEST_CASE("VideoPlayer Inspector descriptors and scene references round trip") {
	Application app;
	auto& registry = SceneManager::GetComponentRegistry();
	RegisterBuiltInComponents(registry);
	auto* info = registry.FindBySerializedName("VideoPlayer");
	REQUIRE(info);
	REQUIRE(info->properties.size() == 7);
	const auto& video = info->properties.front();
	CHECK(video.Type == PropertyType::AssetRef);
	CHECK(video.Metadata.AssetKindFilter == AssetKind::Video);
	auto scene = Scene::CreateDetachedScene("Video");
	auto owner = scene->CreateEntity("Player");
	REQUIRE(registry.AddWithDependencies(owner, *info));
	auto& player = owner.GetComponent<VideoPlayerComponent>();
	CHECK(player.PlayOnAwake);
	CHECK(player.RenderTarget == VideoRenderTarget::Auto);
	CHECK(player.Target == entt::null);
	PropertyValue asset;
	asset.Type = PropertyType::AssetRef;
	asset.UIntValue = 12147928511696498679ull;
	video.Set(owner, asset);
	CHECK(video.Get(owner).UIntValue == asset.UIntValue);
	player.Target = scene->CreateEntity("Screen").GetHandle();
	player.PlayOnAwake = false;
	player.Loop = true;
	player.Volume = 0.25f;
	player.PlaybackSpeed = 1.5f;
	player.RenderTarget = VideoRenderTarget::Image;
	const auto path = std::filesystem::temp_directory_path() / ("FunkeVideo-"
		+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".scene");
	struct Cleanup { std::filesystem::path Path; ~Cleanup() { std::error_code ec; std::filesystem::remove(Path, ec); } } cleanup{path};
	for (auto format : {SceneSerializationFormat::Json, SceneSerializationFormat::Binary}) {
		REQUIRE(SceneSerializer::SaveToFile(*scene, path.string(), format));
		auto loaded = Scene::CreateDetachedScene("Video load");
		REQUIRE(SceneSerializer::LoadFromFile(*loaded, path.string()));
		auto view = loaded->GetRegistry().view<VideoPlayerComponent>();
		REQUIRE(view.begin() != view.end());
		const auto& copy = view.get<VideoPlayerComponent>(*view.begin());
		CHECK(copy.VideoAsset == asset.UIntValue);
		CHECK_FALSE(copy.PlayOnAwake);
		CHECK(copy.Loop);
		CHECK(copy.Volume == 0.25f);
		CHECK(copy.PlaybackSpeed == 1.5f);
		CHECK(copy.RenderTarget == VideoRenderTarget::Image);
		REQUIRE(loaded->GetRegistry().valid(copy.Target));
		CHECK(loaded->GetEntity(copy.Target).GetName() == "Screen");
	}
}

namespace {
	class VideoTestApp final : public Application {
	public:
		bool Completed = false;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Video playback", false, true, false);
			config.EnableScenes = config.EnableShaderManager = config.EnableSceneRendering = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			return config;
		}

		void ConfigureScenes() override {
			SceneManager::RegisterScene("Video playback").WithoutDefaultCamera2D().SetAsStartupScene();
		}

		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("video-player")) return;
			Application::SetIsPlaying(true);
			auto* scene = SceneManager::GetActiveScene();
			REQUIRE(scene);
			auto* system = scene->GetSystem<VideoPlayerSystem>();
			REQUIRE(system);
			auto owner = scene->CreateEntity("Video");
			auto& image = owner.AddComponent<ImageComponent>();
			// A silent H.264 fixture, five frames of red then five blue at 10 fps.
			const auto path = std::filesystem::path(FixturePath()).parent_path() / "seek-colors.mp4";
			const auto probe = VideoPlayers::Open(path.string());
			REQUIRE(VideoPlayers::IsValid(probe));
			{
				Renderer2D renderer;
				renderer.Initialize();
				struct Cleanup { Renderer2D& Value; ~Cleanup() { Value.Shutdown(); } } cleanup{ renderer };
				renderer.SetPostProcessingEnabled(false);
				Framebuffer target(64, 64);
				auto view = Scene::CreateDetachedScene("Seek readback");
				auto quad = view->CreateEmptyEntity();
				quad.AddComponent<Transform2DComponent>(Vec2(0, 0), Vec2(2, 2));
				quad.AddComponent<SpriteRendererComponent>().TextureHandle =
					TextureManager::GetRuntimeTextureHandle(VideoPlayers::GetTexture(probe));
				auto expectPicture = [&](bool blue) {
					CHECK_FALSE(VideoPlayers::HasFrame(probe));
					for (int i = 0; i < 20; ++i) {
						std::this_thread::sleep_for(std::chrono::milliseconds(2));
						VideoPlayers::Update(0, false);
					}
					CHECK_FALSE(VideoPlayers::HasFrame(probe));
					for (int i = 0; i < 500 && !VideoPlayers::HasFrame(probe); ++i) {
						VideoPlayers::Update(0);
						std::this_thread::sleep_for(std::chrono::milliseconds(2));
					}
					REQUIRE(VideoPlayers::HasFrame(probe));
					RenderApi::BindFramebuffer(target);
					RenderApi::SetViewport(0, 0, 64, 64);
					RenderApi::SetClearColor(Color::Black());
					RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
					renderer.RenderSceneWithVP(*view, glm::orthoRH_ZO(-1.f, 1.f, -1.f, 1.f, -1.f, 1.f),
						AABB({ -1, -1 }, { 1, 1 }));
					std::vector<uint8_t> pixels;
					const bool read = target.ReadPixelsRGBA8(pixels);
					RenderApi::BindDefaultFramebuffer();
					REQUIRE(read);
					REQUIRE(pixels.size() == 64 * 64 * 4);
					const auto* center = pixels.data() + (32 * 64 + 32) * 4;
					CHECK(center[blue ? 2 : 0] > 200);
					CHECK(center[blue ? 0 : 2] < 60);
				};
				expectPicture(false);
				VideoPlayers::Pause(probe);
				VideoPlayers::Seek(probe, 0.65f);
				expectPicture(true);
				VideoPlayers::Seek(probe, 0.1f);
				VideoPlayers::Seek(probe, 0.7f);
				VideoPlayers::Seek(probe, 0.15f);
				expectPicture(false);
				VideoPlayers::Seek(probe, 0.95f);
				expectPicture(true);
				VideoPlayers::Stop(probe);
				expectPicture(false);
				CHECK_FALSE(VideoPlayers::IsPlaying(probe));
			}
			VideoPlayers::Close(probe);
			const auto original = image.TextureHandle;
			auto screen = scene->CreateEntity("Screen");
			auto& sprite = screen.AddComponent<SpriteRendererComponent>();
			const auto previous = sprite.TextureHandle;
			auto& player = owner.AddComponent<VideoPlayerComponent>();
			player.VideoAsset = 0xAB0000000000FE73ull;
			AssetRegistry::RegisterBuiltInAsset(FixturePath(), player.VideoAsset, AssetKind::Video);
			player.PlayOnAwake = false;
			player.Loop = true;
			player.PlaybackSpeed = 2.0f;
			player.Volume = 0.5f;
			auto id = system->Prepare(*scene, owner.GetHandle());
			REQUIRE(VideoPlayers::IsValid(id));
			CHECK_FALSE(VideoPlayers::IsPlaying(id));
			CHECK(VideoPlayers::IsLooping(id));
			CHECK(VideoPlayers::GetVolume(id) == 0.5f);
			for (int i = 0; i < 500 && !VideoPlayers::HasFrame(id); ++i) {
				std::this_thread::sleep_for(std::chrono::milliseconds(2));
				VideoPlayers::Update(0.0f);
			}
			REQUIRE(VideoPlayers::HasFrame(id));
			system->Update(*scene);
			const auto texture = TextureManager::GetRuntimeTextureHandle(VideoPlayers::GetTexture(id));
			REQUIRE(texture.IsValid());
			CHECK(image.GetRenderTexture() == texture);
			CHECK(image.TextureHandle == original);
			auto copy = image;
			CHECK(copy.GetRenderTexture() == original);
			REQUIRE(VideoPlayers::Play(id));
			VideoPlayers::SetSuspended(true);
			VideoPlayers::Update(0.125f);
			CHECK(VideoPlayers::GetTime(id) == 0.0f);
			VideoPlayers::SetSuspended(false);
			VideoPlayers::Update(0.125f);
			CHECK(VideoPlayers::GetTime(id) == doctest::Approx(0.25));
			player.Target = screen.GetHandle();
			player.PlaybackSpeed = 0.5f;
			system->Update(*scene);
			CHECK(VideoPlayers::GetPlaybackSpeed(id) == 0.5f);
			CHECK(image.GetRenderTexture() == original);
			CHECK(sprite.GetRenderTexture() == texture);
			CHECK(sprite.TextureHandle == previous);
			player.RenderTarget = VideoRenderTarget::TextureOnly;
			system->Update(*scene);
			CHECK(sprite.GetRenderTexture() == previous);
			scene->GetRegistry().emplace<DisabledTag>(owner.GetHandle());
			CHECK_FALSE(VideoPlayers::IsValid(id));
			scene->GetRegistry().remove<DisabledTag>(owner.GetHandle());
			player.PlayOnAwake = true;
			id = system->Prepare(*scene, owner.GetHandle());
			CHECK(VideoPlayers::IsPlaying(id));
			owner.RemoveComponent<VideoPlayerComponent>();
			CHECK_FALSE(VideoPlayers::IsValid(id));
			Completed = true;
		}
	};
}

TEST_CASE("GPU VideoPlayer playback, retargeting and teardown" * doctest::skip(!GpuTestEvidence::Requested())) {
	if (!VideoDecoder::Create()) return;
	VideoTestApp app;
	struct Cleanup { ~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); } } cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char name[] = "Funke-Video";
	char background[] = "--background";
	char* args[] = { name, background };
	Application::SetCommandLineArgs(2, args);
	CHECK(app.Run() == 0);
	CHECK(app.Completed);
}
