#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Text/FontPrewarm.hpp"

#include <cstdlib>
#include <filesystem>
#include <limits>

using namespace Funke;

namespace {
	// Prewarming must fill the glyph-index cache shaped rendering reads, in the primary and the fallback font;
	// it used to fill GetGlyph's per-codepoint cache, so the first draw rasterized and uploaded everything again.
	class GlyphPrewarmApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke glyph prewarm test", false, true, false);
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("glyph-prewarm");
			if (!AdapterValid) return;
			const bool ownsFonts = !FontManager::IsInitialized();
			if (ownsFonts && !FontManager::Initialize()) return;
			const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
			const auto latin = root / "Funke-Runtime/FunkeAssets/Fonts/IBMPlexSansCondensed-Regular.ttf";
			const char* cjkPath = std::getenv("FUNKE_LOADING_CJK_FONT");
			const auto cjk = std::filesystem::path(cjkPath ? cjkPath : "C:/Windows/Fonts/msyh.ttc");
			HasFallback = std::filesystem::exists(cjk);
			constexpr uint64_t k_Latin = 0xAB88224466880431ULL, k_Cjk = 0xAB88224466880432ULL;
			AssetRegistry::RegisterBuiltInAsset(latin.string(), k_Latin, AssetKind::Font);
			if (HasFallback) {
				AssetRegistry::RegisterBuiltInAsset(cjk.string(), k_Cjk, AssetKind::Font);
				FontManager::SetFallbackFonts({ k_Cjk });
			}
			const FontHandle handle = FontManager::LoadFontByUUID(k_Latin, 24.0f);
			if (Font* font = FontManager::GetFont(handle)) {
				// Latin Extended-A from the primary font's lazy cache, Cyrillic and kanji from the fallback.
				const std::string text = HasFallback ? "Zażółć gęślą jaźń Жёлтый 日本語" : "Zażółć gęślą jaźń";
				const FontGlyphCacheStats before = FontManager::GetGlyphCacheTotals();
				FontPrewarm request(handle, text);
				while (!request.IsDone()) request.Step(GlyphPrewarmQueue::MaxUniqueGlyphs, std::numeric_limits<double>::max());
				const FontGlyphCacheStats prewarmed = FontManager::GetGlyphCacheTotals();
				PrewarmUploads = prewarmed.UploadedGlyphs - before.UploadedGlyphs;
				const ShapedText& shaped = font->Shape(text);
				AllGlyphsResolved = !shaped.Glyphs.empty();
				for (const ShapedGlyph& glyph : shaped.Glyphs) AllGlyphsResolved &= glyph.Metrics != nullptr;
				const FontGlyphCacheStats drawn = FontManager::GetGlyphCacheTotals();
				FirstUseRasterizations = drawn.RasterizationAttempts - prewarmed.RasterizationAttempts;
				FirstUseUploads = drawn.UploadedGlyphs - prewarmed.UploadedGlyphs;
			}
			FontManager::UnloadFont(handle);
			FontManager::SetFallbackFonts({});
			if (ownsFonts) FontManager::Shutdown();
		}

		bool AdapterValid = false;
		bool HasFallback = false;
		bool AllGlyphsResolved = false;
		uint64_t PrewarmUploads = 0;
		uint64_t FirstUseRasterizations = std::numeric_limits<uint64_t>::max();
		uint64_t FirstUseUploads = std::numeric_limits<uint64_t>::max();
	};
}

TEST_CASE("GPU glyph prewarm fills the cache shaped text draws from" * doctest::skip(!GpuTestEvidence::Requested())) {
	struct Cleanup {
		~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char executable[] = "Funke-GPU-Test", background[] = "--background";
	char* arguments[] = { executable, background };
	Application::SetCommandLineArgs(2, arguments);
	GlyphPrewarmApplication application;
	CHECK(application.Run() == 0);
	REQUIRE(application.AdapterValid);
	CHECK(application.PrewarmUploads > 0);
	CHECK(application.AllGlyphsResolved);
	CHECK(application.FirstUseRasterizations == 0);
	CHECK(application.FirstUseUploads == 0);
	MESSAGE("fallback font used: " << application.HasFallback << ", glyphs uploaded by prewarm: " << application.PrewarmUploads);
}
