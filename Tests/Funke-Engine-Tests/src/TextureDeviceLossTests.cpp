#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"

#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Application.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Serialization/File.hpp"

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace Funke;

// EDT-021: a real Dawn device loss (Device::ForceLoss on the engine's own device) while a texture sits between two
// 1 MiB transfers. Select the backend with FUNKE_TEST_GPU_BACKEND=D3D12|Vulkan.
namespace {
	void WriteBmp(const std::filesystem::path& path, uint32_t width, uint32_t height, uint8_t value) {
		const uint32_t rowBytes = (width * 3 + 3) & ~3u, size = 54 + rowBytes * height;
		std::vector<uint8_t> bytes(size, value);
		std::fill(bytes.begin(), bytes.begin() + 54, 0);
		bytes[0] = 'B'; bytes[1] = 'M';
		auto set = [&](size_t offset, uint32_t number) { for (size_t i = 0; i < 4; ++i) bytes[offset + i] = uint8_t(number >> (8 * i)); };
		set(2, size); set(10, 54); set(14, 40); set(18, width); set(22, height); bytes[26] = 1; bytes[28] = 24;
		CHECK(File::WriteAllBytes(path.string(), bytes));
	}

	uint64_t TransferCalls() {
		for (const auto& phase : LoadingDiagnostics::Snapshot()) if (phase.Name == "Assets.TextureTransfer") return phase.Calls;
		return 0;
	}

	AssetLoadStatus PumpUntilSettled(uint64_t request) {
		const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (AssetLoader::GetResult(request).Status == AssetLoadStatus::Pending && std::chrono::steady_clock::now() < until) {
			AssetLoader::Pump(0, 1);
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return AssetLoader::GetResult(request).Status;
	}

	class DeviceLossUploadApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke device loss upload", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("device-loss-upload");
			if (!AdapterValid) return;
			const bool diagnostics = LoadingDiagnostics::IsEnabled();
			LoadingDiagnostics::SetEnabled(true);
			RunChecks();
			LoadingDiagnostics::SetEnabled(diagnostics);
		}

		bool AdapterValid = false;
		bool Completed = false;

	private:
		void RunChecks() {
			// Canonical: loaded textures are named by their resolved path, and macOS' temp directory is a symlink.
			const auto root = std::filesystem::weakly_canonical(std::filesystem::temp_directory_path())
				/ ("FunkeDeviceLoss_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(root);
			struct Cleanup { std::filesystem::path Root; ~Cleanup() { std::error_code ec; std::filesystem::remove_all(Root, ec); } } cleanup{ root };
			const auto validPath = root / "Valid.bmp", largePath = root / "Large.bmp", laterPath = root / "Later.bmp";
			WriteBmp(validPath, 64, 64, 200);
			WriteBmp(largePath, 1024, 1025, 123);  // 1025 rows of 4 KiB: five 1 MiB transfers
			WriteBmp(laterPath, 64, 64, 50);
			constexpr uint64_t validGuid = 0xDE71CE1055000001ULL, largeGuid = 0xDE71CE1055000002ULL, laterGuid = 0xDE71CE1055000003ULL;
			AssetRegistry::RegisterBuiltInAsset(validPath.string(), validGuid, AssetKind::Texture);
			AssetRegistry::RegisterBuiltInAsset(largePath.string(), largeGuid, AssetKind::Texture);
			AssetRegistry::RegisterBuiltInAsset(laterPath.string(), laterGuid, AssetKind::Texture);

			// A cache entry published before the loss.
			const uint64_t valid = AssetLoader::LoadAsync(validGuid);
			CHECK(PumpUntilSettled(valid) == AssetLoadStatus::Success);
			AssetLoader::Release(valid);
			const TextureHandle validHandle = TextureManager::GetTextureHandle(validPath.string(), Filter::Point);
			Texture2D* validTexture = TextureManager::GetTexture(validHandle);
			if (!TextureManager::IsValid(validHandle) || !validTexture) { FAIL_CHECK("valid texture was not published"); return; }
			CHECK(validTexture->IsUploadComplete());
			const uint64_t validBackendId = validTexture->GetHandle();
			const size_t cachedBefore = TextureManager::GetLoadedCount();
			const size_t liveBefore = Texture2D::GetLiveTextureCount();

			// Stop the large texture after its first transfer: allocated privately, one of five chunks written.
			LoadingDiagnostics::Reset();
			const uint64_t large = AssetLoader::LoadAsync(largeGuid);
			const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
			while (TransferCalls() == 0 && std::chrono::steady_clock::now() < until) {
				AssetLoader::Pump(0, 1);
				std::this_thread::sleep_for(std::chrono::milliseconds(1));
			}
			CHECK(TransferCalls() == 1);
			CHECK(AssetLoader::GetResult(large).Status == AssetLoadStatus::Pending);
			CHECK(Texture2D::GetLiveTextureCount() == liveBefore + 1);
			CHECK_FALSE(TextureManager::GetTextureHandle(largePath.string(), Filter::Point).IsValid());

			CHECK_FALSE(WebGPUBackend::IsDeviceLost());
			WebGPUBackend::ForceDeviceLoss("Funke test: device loss during a chunked texture upload");
			CHECK(WebGPUBackend::IsDeviceLost());

			// (a) nothing partial is published, (b) the private texture is released.
			CHECK(PumpUntilSettled(large) == AssetLoadStatus::Failed);
			CHECK(AssetLoader::GetResult(large).Message.find("lost") != std::string::npos);
			CHECK(TransferCalls() == 1);
			CHECK_FALSE(TextureManager::GetTextureHandle(largePath.string(), Filter::Point).IsValid());
			CHECK(Texture2D::GetLiveTextureCount() == liveBefore);
			AssetLoader::Release(large);

			// (c) the earlier entry keeps its slot, texture object and GPU view.
			CHECK(TextureManager::GetLoadedCount() == cachedBefore);
			CHECK(TextureManager::IsValid(validHandle));
			CHECK(TextureManager::GetTexture(validHandle) == validTexture);
			CHECK(validTexture->IsUploadComplete());
			CHECK(validTexture->GetHandle() == validBackendId);
			CHECK(TextureManager::GetTextureHandle(validPath.string(), Filter::Point) == validHandle);

			// Loads started after the loss fail instead of publishing never-written textures.
			const uint64_t later = AssetLoader::LoadAsync(laterGuid);
			CHECK(PumpUntilSettled(later) == AssetLoadStatus::Failed);
			AssetLoader::Release(later);
			CHECK_FALSE(TextureManager::GetTextureHandle(laterPath.string(), Filter::Point).IsValid());
			CHECK(Texture2D::GetLiveTextureCount() == liveBefore);

			// Entries can still be released on the lost device.
			TextureManager::UnloadTexture(validHandle);
			CHECK_FALSE(TextureManager::IsValid(validHandle));
			CHECK(Texture2D::GetLiveTextureCount() == liveBefore - 1);
			Completed = true;
		}
	};
}

TEST_CASE("GPU device loss during a chunked texture upload publishes nothing partial"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	struct Cleanup { ~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); } } cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char executable[] = "Funke-GPU-Test", background[] = "--background";
	char* arguments[] = { executable, background };
	Application::SetCommandLineArgs(2, arguments);
	DeviceLossUploadApplication application;
	CHECK(application.Run() == 0);
	CHECK(application.AdapterValid);
	CHECK(application.Completed);
}
