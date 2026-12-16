#include <doctest/doctest.h>

#include "Core/Application.hpp"
#include "Core/UUID.hpp"
#include "DevTools/RunAutomation.hpp"
#include "../../../Funke-Launcher/src/Systems/LibraryThumbnails.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <atomic>
#include <barrier>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace Funke;

namespace {

	struct TextureDecodeFile {
		std::filesystem::path Path = std::filesystem::temp_directory_path()
			/ ("funke_async_texture_" + std::to_string(static_cast<uint64_t>(Funke::UUID())) + ".tga");

		~TextureDecodeFile() {
			std::error_code error;
			std::filesystem::remove(Path, error);
		}

		bool Write() const {
			std::vector<uint8_t> bytes(18, 0);
			bytes[2] = 2;
			bytes[12] = 7;
			bytes[14] = 9;
			bytes[16] = 32;
			bytes[17] = 0x28;
			for (int y = 0; y < 9; ++y) {
				for (int x = 0; x < 7; ++x) {
					bytes.push_back(31);
					bytes.push_back(static_cast<uint8_t>(x));
					bytes.push_back(static_cast<uint8_t>(y));
					bytes.push_back(static_cast<uint8_t>(x + y));
				}
			}
			return File::WriteAllBytes(Funke::Path::ToUtf8(Path), bytes);
		}
	};

	bool MatchesPixels(const ImageData* image, bool flipped) {
		if (!image || image->Width != 7 || image->Height != 9 || image->OwnedPixels.size() != 7 * 9 * 4)
			return false;
		for (int y = 0; y < 9; ++y) {
			const int sourceY = flipped ? 8 - y : y;
			for (int x = 0; x < 7; ++x) {
				const auto* pixel = image->Pixels + (y * 7 + x) * 4;
				if (pixel[0] != sourceY || pixel[1] != x || pixel[2] != 31 || pixel[3] != x + sourceY)
					return false;
			}
		}
		return true;
	}

}

TEST_CASE("Async texture decoding preserves orientation and alpha across concurrent requests") {
	TextureDecodeFile file;
	REQUIRE(file.Write());
	const std::string path = Path::ToUtf8(file.Path);
	std::atomic<int> failures = 0;
	std::barrier start(5);
	std::vector<std::thread> workers;
	for (int worker = 0; worker < 4; ++worker) {
		workers.emplace_back([&, worker] {
			start.arrive_and_wait();
			for (int iteration = 0; iteration < 128; ++iteration) {
				const bool flipped = (worker + iteration) % 2 == 0;
				const auto image = Texture2D::DecodeFileToCpu(path.c_str(), flipped);
				if (!MatchesPixels(image.get(), flipped)) ++failures;
			}
		});
	}
	start.arrive_and_wait();
	for (auto& worker : workers) worker.join();
	CHECK(failures.load() == 0);
	CHECK(MatchesPixels(Texture2D::DecodeFileToCpu(path.c_str(), false).get(), false));
}

TEST_CASE("Async texture decoding rejects missing and malformed files without GPU state") {
	TextureDecodeFile file;
	const std::string path = Path::ToUtf8(file.Path);
	CHECK_FALSE(Texture2D::DecodeFileToCpu(nullptr));
	CHECK_FALSE(Texture2D::DecodeFileToCpu(""));
	CHECK_FALSE(Texture2D::DecodeFileToCpu(path.c_str()));
	REQUIRE(File::WriteAllText(path, "invalid texture contents"));
	CHECK_FALSE(Texture2D::DecodeFileToCpu(path.c_str(), true));
	REQUIRE(file.Write());
	CHECK(MatchesPixels(Texture2D::DecodeFileToCpu(path.c_str(), true).get(), true));
}

TEST_CASE("Texture previews shrink before flipping and leave native-sized images intact") {
	TextureDecodeFile file;
	REQUIRE(file.Write());
	const std::string path = Path::ToUtf8(file.Path);
	CHECK_FALSE(ImageProcessing::LoadTexturePreview(path.c_str(), 0));
	auto original = Texture2D::DecodeFileToCpu(path.c_str());
	REQUIRE(original);
	auto expected = ImageProcessing::Resize(*original, 3, 5);
	REQUIRE(expected);
	expected->FlipVerticalRGBA();

	int w = 0, h = 0;
	auto preview = ImageProcessing::LoadTexturePreview(path.c_str(), 5, true, &w, &h);
	REQUIRE(preview);
	CHECK(w == 7);
	CHECK(h == 9);
	CHECK(preview->Width == 3);
	CHECK(preview->Height == 5);
	CHECK(preview->OwnedPixels == expected->OwnedPixels);
	CHECK(MatchesPixels(ImageProcessing::LoadTexturePreview(path.c_str(), 1024).get(), false));
	CHECK(MatchesPixels(ImageProcessing::LoadTexturePreview(path.c_str(), 9, true).get(), true));
}

TEST_CASE("Thumbnail decoding rejects pixel limits before allocation") {
	TextureDecodeFile file;
	REQUIRE(file.Write());
	const std::string path = Path::ToUtf8(file.Path);
	CHECK_FALSE(Texture2D::DecodeFileToCpu(path.c_str(), false, 62));
	CHECK(MatchesPixels(Texture2D::DecodeFileToCpu(path.c_str(), false, 63).get(), false));
}

TEST_CASE("Texture decode policy bounds dimensions and decoded bytes") {
	CHECK(Texture2D::IsDecodeSizeAllowed(4096, 4096));
	CHECK(Texture2D::IsDecodeSizeAllowed(8192, 2048));
	CHECK_FALSE(Texture2D::IsDecodeSizeAllowed(8193, 1));
	CHECK_FALSE(Texture2D::IsDecodeSizeAllowed(8192, 2049));
	CHECK_FALSE(Texture2D::IsDecodeSizeAllowed(8192, 2049, 0));
	CHECK_FALSE(Texture2D::IsDecodeSizeAllowed(4096, 4096, 4096u * 4096u - 1u));
	CHECK_FALSE(Texture2D::IsDecodeSizeAllowed(0, 4096));
}

TEST_CASE("Library thumbnails deduplicate pending and failed requests until refresh") {
	std::atomic<int> calls = 0;
	std::promise<void> release;
	auto gate = release.get_future().share();
	LibraryThumbnails cache([&](const std::string&, const std::filesystem::path&) {
		++calls;
		gate.wait();
		return false;
	});
	CHECK(cache.GetState("", "") == LibraryThumbnails::State::Missing);
	cache.Request("fixture", "1");
	cache.Request("fixture", "1");
	CHECK(cache.GetState("fixture", "1") == LibraryThumbnails::State::Loading);
	release.set_value();
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while (cache.GetState("fixture", "1") == LibraryThumbnails::State::Loading && std::chrono::steady_clock::now() < deadline) {
		cache.Pump(); std::this_thread::yield();
	}
	CHECK(calls == 1);
	CHECK(cache.GetState("fixture", "1") == LibraryThumbnails::State::Failed);
	cache.Request("fixture", "1");
	CHECK(calls == 1);
	cache.Refresh(); cache.Pump();
	CHECK(cache.GetState("fixture", "1") == LibraryThumbnails::State::Missing);
	cache.Request("fixture", "1");
	cache.Shutdown();
	CHECK(calls == 2);
}

TEST_CASE("Library thumbnails keep accepting new URLs after 512 failed records") {
	using State = LibraryThumbnails::State;
	LibraryThumbnails cache([](const std::string&, const std::filesystem::path&) { return false; });
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	for (int i = 0; i < 513; ++i) {
		const auto key = std::to_string(i);
		cache.Request(key, "1");
		while (cache.GetState(key, "1") == State::Loading && std::chrono::steady_clock::now() < deadline) {
			cache.Pump();
			std::this_thread::yield();
		}
		REQUIRE(cache.GetState(key, "1") == State::Failed);
	}
	CHECK(cache.GetState("0", "1") == State::Missing);
	CHECK(cache.GetState("511", "1") == State::Failed);
}

namespace {
	class ThumbnailPressureApplication final : public Application {
	public:
		TextureDecodeFile Source;
		std::atomic<int> Downloads = 0;
		LibraryThumbnails Cache{ [this](const std::string&, const std::filesystem::path& out) {
			++Downloads;
			return std::filesystem::copy_file(Source.Path, out);
		} };
		int Frame = 0;
		int FilledAt = 0;
		bool Admitted = false;
		bool Returned = false;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Thumbnail test", false, true, false);
			config.SetWindowIcon = false;
			config.EnableTextureManager = false;
			config.RunInBackground = true;
			config.Vsync = false;
			config.TargetFrameRate = 240.0f;
			return config;
		}

		void Start() override {}
		void Update() override {
			Cache.Pump();
			if (++Frame > 500) {
				Application::Quit();
				return;
			}
			if (!FilledAt) {
				int ready = 0;
				for (int i = 0; i < 32; ++i) {
					if (Cache.Request(std::to_string(i), "1")) ++ready;
				}
				if (ready == 32) FilledAt = Frame;
				return;
			}
			// Keep one tile visible, scroll the rest away, then return to the first page.
			if (!Cache.Request("31", "1")) {
				Application::Quit();
				return;
			}
			if (!Admitted) {
				Cache.Request("32", "1");
				Admitted = Cache.GetState("32", "1") == LibraryThumbnails::State::Loading;
				if (!Admitted && Frame - FilledAt > 2) Application::Quit();
				return;
			}
			if (!Cache.Request("32", "1")) return;
			int ready = 0;
			for (int i = 0; i < 30; ++i) {
				if (Cache.Request(std::to_string(i), "1")) ++ready;
			}
			Returned = ready == 30;
			if (Returned) Application::Quit();
		}
		void OnQuit() override { Cache.Shutdown(); }
	};
}

TEST_CASE("Library thumbnails reuse offscreen GPU slots and cached files" * doctest::skip()) {
	char executable[] = "Funke-Thumbnail-Test";
	char background[] = "--background";
	char* arguments[] = { executable, background };
	ThumbnailPressureApplication app;
	REQUIRE(app.Source.Write());
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	Application::SetCommandLineArgs(2, arguments);
	CHECK(app.Run() == 0);
	Application::SetCommandLineArgs(0, nullptr);
	RunAutomation::Reset();
	Process::ResetCancellation();
	CHECK(app.Admitted);
	CHECK(app.Returned);
	CHECK(app.Downloads.load() == 33);
}
