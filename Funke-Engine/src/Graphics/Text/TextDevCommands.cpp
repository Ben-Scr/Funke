#include "pch.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "DevTools/DevConsole.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Text/FontPrewarm.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Localization/GameLocalization.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>

namespace Funke {

	namespace {
		std::string JoinArgs(const std::vector<std::string>& args) {
			std::string text;
			for (const std::string& arg : args) {
				if (!text.empty()) text += ' ';
				text += arg;
			}
			return text;
		}

		std::string FormatTotals() {
			size_t atlasBytes = 0;
			const FontGlyphCacheStats stats = FontManager::GetGlyphCacheTotals(&atlasBytes);
			return std::format("fonts {}, rasterized {} ({:.3f} ms), uploaded {} glyphs / {} bytes ({:.3f} ms submit), atlas {} bytes",
				FontManager::GetLoadedCount(), stats.RasterizationAttempts, stats.RasterizationMs, stats.UploadedGlyphs,
				stats.UploadedBytes, stats.UploadSubmissionMs, atlasBytes);
		}
	}

	// Called from DevConsole::RegisterBuiltInCommands.
	void RegisterTextDevCommands() {
		DevConsole::Register("text.glyphs", "", "Lazy glyph work so far over all loaded fonts: rasterized and uploaded glyphs, bytes, CPU ms, atlas size.",
			[](const std::vector<std::string>&) { return DevCommandResult::Ok("text.glyphs " + FormatTotals()); });

		DevConsole::Register("text.prewarm", "[text]",
			"Prepares the glyphs of the text (default: each text's own) for the font and size of every Text Renderer in the loaded scenes, hidden ones included.",
			[](const std::vector<std::string>& args) {
				const std::string given = JoinArgs(args);
				size_t texts = 0, requested = 0, invalidated = 0;
				const auto start = std::chrono::steady_clock::now();
				try {
					for (const std::weak_ptr<Scene>& weak : SceneManager::GetLoadedScenes()) {
						const std::shared_ptr<Scene> scene = weak.lock();
						if (!scene) continue;
						entt::registry& registry = scene->GetRegistry();
						for (auto [entity, text] : registry.view<TextRendererComponent>().each()) {
							// The bake GuiRenderer draws UI text with: FontSize times the canvas scale.
							const auto* rect = registry.try_get<RectTransform2DComponent>(entity);
							const float pixelSize = rect ? text.FontSize * std::max(0.01f, std::abs(rect->Scale.x)) : text.FontSize;
							if (!TextRenderer::ResolveFontAtPixelSize(text, pixelSize)) continue;
							FontPrewarm request(text.ResolvedFont, given.empty() ? text.GetDisplayText() : given);
							while (!request.IsDone()) requested += request.Step(GlyphPrewarmQueue::MaxUniqueGlyphs, std::numeric_limits<double>::max());
							invalidated += request.WasInvalidated() ? 1 : 0;
							++texts;
						}
					}
				} catch (const std::exception& error) {
					return DevCommandResult::Error(std::string("text.prewarm failed: ") + error.what());
				}
				const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
				return DevCommandResult::Ok(std::format("text.prewarm {} texts, {} glyph requests, {} fonts still loading, {:.3f} ms\n{}",
					texts, requested, invalidated, ms, FormatTotals()));
			});

		DevConsole::Register("language", "[code]", "Shows the game languages, or switches to one (not saved).",
			[](const std::vector<std::string>& args) {
				if (!args.empty() && !GameLocalization::SetLanguage(args[0])) return DevCommandResult::Error("No language '" + args[0] + "'");
				std::string out = "language " + GameLocalization::GetCurrentLanguage() + " (available:";
				for (const GameLocalization::LanguageInfo& language : GameLocalization::GetAvailableLanguages()) out += " " + language.Code;
				return DevCommandResult::Ok(out + ")");
			});
	}

}
