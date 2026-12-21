#include "pch.hpp"
#include "Graphics/Text/FontManager.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Assets/AssetLoader.hpp"
#include "Core/Log.hpp"
#include "Core/Time.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"
#include "Systems/UILayoutSystem.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <unordered_set>
#include <limits>
#include <utility>


namespace Funke {

	namespace {
		std::vector<uint64_t> g_FallbackFonts;
        uint64_t g_FallbackRevision = 1;
        std::unordered_set<uint64_t> g_FailedFallbacks;

		// Protects the current frame's working set; zero before an Application is active.
		int CurrentFrame() {
			return Time::GetFrameCount();
		}

		// (assetId, quantized size) whose async bake failed; not retried until UnloadAll, so a font that
		// can never bake (e.g. atlas over the size cap) doesn't respawn a bake thread every frame.
		std::unordered_set<uint64_t> s_FailedAsyncBakes;
		uint64_t FailedBakeKey(uint64_t assetId, int quantizedSize) {
			return assetId ^ (static_cast<uint64_t>(static_cast<uint32_t>(quantizedSize)) * 0x9E3779B97F4A7C15ull);
		}
	}

    void FontManager::SetFallbackFonts(const std::vector<uint64_t>& ids) {
        std::vector<uint64_t> next;
        for (const auto id : ids) {
            if (id && std::find(next.begin(), next.end(), id) == next.end()) next.push_back(id);
            if (next.size() == 16) break;
        }
        if (next == g_FallbackFonts) return;
        g_FallbackFonts = std::move(next);
        g_FailedFallbacks.clear();
        ++g_FallbackRevision;
        InvalidateUILayout();
    }
    const std::vector<uint64_t>& FontManager::GetFallbackFonts() { return g_FallbackFonts; }
    uint64_t FontManager::GetFallbackRevision() { return g_FallbackRevision; }

    namespace {
        Font* LoadFallback(uint64_t id, float size) {
            const uint64_t key = FailedBakeKey(id, FontManager::QuantizeBakeSize(size));
            if (g_FailedFallbacks.contains(key)) return nullptr;
            auto* font = FontManager::GetFont(FontManager::LoadFontByUUID(id, size));
            if (!font) g_FailedFallbacks.insert(key);
            return font;
        }
    }
    namespace {
        // A stable slot key for the system emoji font, outside the asset GUID space.
        constexpr uint64_t k_SystemEmojiFontId = 0xAB000000000000E1ull;
        bool g_NoSystemEmoji = false;
        std::unordered_set<int> g_FailedEmojiSizes;
        // Fonts the platform's own text uses for emoji. Only color-outline (COLR) fonts are listed: bitmap emoji fonts
        // (CBDT, sbix) have no outlines the rasterizer can load.
        [[maybe_unused]] std::string SystemEmojiPath() {
#if defined(FNK_PLATFORM_WINDOWS)
            const char* windir = std::getenv("WINDIR");
            return std::string(windir && *windir ? windir : "C:\\Windows") + "\\Fonts\\seguiemj.ttf";
#elif defined(FNK_PLATFORM_ANDROID)
            return "/system/fonts/NotoColorEmoji.ttf";
#else
            return {};
#endif
        }
    }
    Font* FontManager::LoadSystemEmojiFont(float pixelSize) {
        if (g_NoSystemEmoji || pixelSize <= 0.0f) return nullptr;
        const int bucket = QuantizeBakeSize(pixelSize);
        if (g_FailedEmojiSizes.contains(bucket)) return nullptr;
        if (const FontHandle existing = FindExisting(k_SystemEmojiFontId, pixelSize); existing.IsValid()) return GetFont(existing);
#if defined(FNK_PLATFORM_WEB)
        // No font files to read: the browser draws these characters with the system's fonts.
        auto browser = std::make_unique<Font>();
        if (!browser->LoadBrowserGlyphs(pixelSize)) {
            g_FailedEmojiSizes.insert(bucket);
            return nullptr;
        }
        return GetFont(CreateSlot(std::move(browser), k_SystemEmojiFontId, pixelSize));
#else
        static const std::string path = SystemEmojiPath();
        std::error_code error;
        if (path.empty() || !std::filesystem::is_regular_file(Path::FromUtf8(path), error)) {
            g_NoSystemEmoji = true;
            return nullptr;
        }
        auto ttf = GetSharedTtf(k_SystemEmojiFontId, path);
        if (!ttf) {
            g_NoSystemEmoji = true;
            return nullptr;
        }
        auto font = std::make_unique<Font>();
        if (!font->LoadFromBuffer(path, std::move(ttf), pixelSize)) {
            g_FailedEmojiSizes.insert(bucket);
            return nullptr;
        }
        return GetFont(CreateSlot(std::move(font), k_SystemEmojiFontId, pixelSize));
#endif
    }
    namespace {
        bool g_SystemFallback = true;

        // Script groups a platform font is tried for; other characters (CJK, symbols) skip the text fonts.
        enum SystemScript : uint8_t {
            k_Europe = 1,     // Latin Extended, IPA, Greek, Cyrillic, Armenian
            k_RightToLeft = 2, // Hebrew, Arabic, Syriac, Thaana, N'Ko and their presentation forms
            k_Indic = 4,
            k_SouthEastAsia = 8, // Thai, Lao, Tibetan, Myanmar, Khmer
            k_OtherScripts = 16, // Georgian, Ethiopic
        };
        uint8_t SystemScriptOf(uint32_t cp) {
            if ((cp >= 0x0100 && cp <= 0x058F) || (cp >= 0x1E00 && cp <= 0x1FFF)) return k_Europe;
            if ((cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF)) return k_RightToLeft;
            if (cp >= 0x0900 && cp <= 0x0DFF) return k_Indic;
            if ((cp >= 0x0E00 && cp <= 0x109F) || (cp >= 0x1780 && cp <= 0x17FF)) return k_SouthEastAsia;
            if ((cp >= 0x10A0 && cp <= 0x10FF) || (cp >= 0x1200 && cp <= 0x139F)) return k_OtherScripts;
            return 0;
        }

        struct SystemFont {
            std::string Path;
            uint8_t Scripts = 0;
            // CPU-only copy at a small size: answers coverage without a GPU atlas, and draws for atlas-less primaries.
            std::unique_ptr<Font> Probe;
            bool Missing = false;
        };
        // Synthetic slot keys outside the asset GUID space, one per list entry.
        constexpr uint64_t k_SystemTextFontId = 0xAB00000000000F00ull;
        std::vector<SystemFont> g_SystemFonts;
        bool g_SystemFontsListed = false;

        // Fonts that come with the OS, in lookup order. Never bundled: they are read where the player runs.
        void ListSystemFonts() {
            g_SystemFontsListed = true;
            [[maybe_unused]] auto add = [](std::string path, uint8_t scripts) { g_SystemFonts.push_back({ std::move(path), scripts, nullptr, false }); };
#if defined(FNK_PLATFORM_WINDOWS)
            const char* windir = std::getenv("WINDIR");
            const std::string fonts = std::string(windir && *windir ? windir : "C:\\Windows") + "\\Fonts\\";
            add(fonts + "segoeui.ttf", k_Europe | k_RightToLeft | k_OtherScripts);
            add(fonts + "tahoma.ttf", k_Europe | k_RightToLeft | k_SouthEastAsia);
            add(fonts + "arial.ttf", k_Europe | k_RightToLeft);
            add(fonts + "Nirmala.ttc", k_Indic);
            add(fonts + "Nirmala.ttf", k_Indic);
            add(fonts + "LeelawUI.ttf", k_SouthEastAsia);
            add(fonts + "ebrima.ttf", k_RightToLeft | k_OtherScripts);
            add(fonts + "sylfaen.ttf", k_Europe | k_OtherScripts);
#elif defined(FNK_PLATFORM_ANDROID)
            const std::string fonts = "/system/fonts/";
            add(fonts + "Roboto-Regular.ttf", k_Europe);
            add(fonts + "NotoSansHebrew-Regular.ttf", k_RightToLeft);
            add(fonts + "NotoNaskhArabicUI-Regular.ttf", k_RightToLeft);
            add(fonts + "NotoNaskhArabic-Regular.ttf", k_RightToLeft);
            add(fonts + "NotoSansArabic-Regular.ttf", k_RightToLeft);
            add(fonts + "NotoSansDevanagari-Regular.otf", k_Indic);
            add(fonts + "NotoSansDevanagariUI-Regular.otf", k_Indic);
            add(fonts + "NotoSansThai-Regular.ttf", k_SouthEastAsia);
            add(fonts + "NotoSansGeorgian-Regular.otf", k_OtherScripts);
            add(fonts + "NotoSansEthiopic-Regular.ttf", k_OtherScripts);
#elif defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_IOS)
            add("/System/Library/Fonts/Supplemental/Arial.ttf", k_Europe | k_RightToLeft);
            add("/System/Library/Fonts/Supplemental/Arial Unicode.ttf", k_Europe | k_RightToLeft | k_Indic | k_SouthEastAsia | k_OtherScripts);
            add("/Library/Fonts/Arial Unicode.ttf", k_Europe | k_RightToLeft | k_Indic | k_SouthEastAsia | k_OtherScripts);
            add("/System/Library/Fonts/Supplemental/Tahoma.ttf", k_Europe | k_RightToLeft | k_SouthEastAsia);
#elif defined(FNK_PLATFORM_LINUX)
            for (const char* dir : { "/usr/share/fonts/truetype/dejavu/", "/usr/share/fonts/TTF/", "/usr/share/fonts/dejavu/" })
                add(std::string(dir) + "DejaVuSans.ttf", k_Europe | k_RightToLeft | k_OtherScripts);
            add("/usr/share/fonts/truetype/noto/NotoSansHebrew-Regular.ttf", k_RightToLeft);
            add("/usr/share/fonts/truetype/noto/NotoNaskhArabic-Regular.ttf", k_RightToLeft);
            add("/usr/share/fonts/truetype/noto/NotoSansArabic-Regular.ttf", k_RightToLeft);
            add("/usr/share/fonts/truetype/freefont/FreeSans.ttf", k_Europe | k_RightToLeft | k_Indic | k_OtherScripts);
#endif
            // Web: no font files to read; the browser draws these characters (see SelectGlyphFont).
        }
    }

    void FontManager::SetSystemFallbackEnabled(bool enabled) {
        if (enabled == g_SystemFallback) return;
        g_SystemFallback = enabled;
        ++g_FallbackRevision;
        InvalidateUILayout();
    }
    bool FontManager::IsSystemFallbackEnabled() { return g_SystemFallback; }

    const Font* FontManager::LoadSystemTextFont(const Font& primary, uint32_t cp) {
        const uint8_t script = SystemScriptOf(cp);
        if (!script || primary.GetPixelSize() <= 0.0f) return nullptr;
        if (!g_SystemFontsListed) ListSystemFonts();
        for (size_t i = 0; i < g_SystemFonts.size(); ++i) {
            SystemFont& entry = g_SystemFonts[i];
            if (!(entry.Scripts & script) || entry.Missing) continue;
            const uint64_t id = k_SystemTextFontId + i;
            if (!entry.Probe) {
                std::error_code error;
                auto ttf = std::filesystem::is_regular_file(Path::FromUtf8(entry.Path), error) ? GetSharedTtf(id, entry.Path) : nullptr;
                auto probe = std::make_unique<Font>();
                if (!ttf || !probe->LoadWithoutAtlas(entry.Path, std::move(ttf), 8.0f)) {
                    entry.Missing = true;
                    continue;
                }
                entry.Probe = std::move(probe);
            }
            if (!entry.Probe->HasGlyph(cp)) continue;
            // Headless primaries (tools, tests) shape and measure with the probe; shaping scales it to their size.
            if (!primary.IsLoaded()) return entry.Probe.get();
            const float size = primary.GetPixelSize();
            if (const FontHandle existing = FindExisting(id, size); existing.IsValid()) return GetFont(existing);
            const uint64_t failedKey = FailedBakeKey(id, QuantizeBakeSize(size));
            if (!s_IsInitialized || g_FailedFallbacks.contains(failedKey)) continue;
            auto font = std::make_unique<Font>();
            if (!font->LoadFromBuffer(entry.Path, entry.Probe->m_TtfBuffer, size)) {
                g_FailedFallbacks.insert(failedKey);
                continue;
            }
            return GetFont(CreateSlot(std::move(font), id, size));
        }
        return nullptr;
    }

    const Font* FontManager::SelectGlyphFont(const Font& primary, uint32_t cp) {
        if (primary.HasGlyph(cp) || cp < 32 || (cp >= 127 && cp < 160)) return &primary;
        for (const auto id : g_FallbackFonts) {
            auto* font = LoadFallback(id, primary.GetPixelSize());
            if (font && font != &primary && font->HasGlyph(cp)) return font;
        }
        if (!g_SystemFallback) return &primary;
        if (const Font* system = LoadSystemTextFont(primary, cp); system && system != &primary) return system;
#if defined(FNK_PLATFORM_WEB)
        // The browser's glyphs also stand in for the system text fonts a web page cannot read.
        const bool emojiRange = cp >= 0x2000 || SystemScriptOf(cp) != 0;
#else
        const bool emojiRange = cp >= 0x2000;
#endif
        // Emoji and pictographs no project font covers come from the system's color emoji font.
        if (emojiRange) {
            if (auto* emoji = LoadSystemEmojiFont(primary.GetPixelSize()); emoji && emoji != &primary && emoji->HasGlyph(cp))
                return emoji;
        }
        return &primary;
    }
    void FontManager::GetFamilyMetrics(const Font& primary, float& ascent, float& descent, float& height) {
        ascent = primary.m_Ascent; descent = primary.m_Descent;
        float leading = std::max(0.0f, primary.m_LineHeight - ascent + descent);
        for (const auto id : g_FallbackFonts) {
            auto* font = LoadFallback(id, primary.GetPixelSize());
            if (!font || font == &primary || font->m_PixelSize <= 0) continue;
            const float scale = primary.m_PixelSize / font->m_PixelSize;
            ascent = std::max(ascent, font->m_Ascent * scale);
            descent = std::min(descent, font->m_Descent * scale);
            leading = std::max(leading, (font->m_LineHeight - font->m_Ascent + font->m_Descent) * scale);
        }
        height = ascent - descent + leading;
    }

	int FontManager::QuantizeBakeSize(float pixelSize) {
		const int p = std::max(1, static_cast<int>(std::lround(pixelSize)));
		auto snap = [](int v, int step) { return ((v + step / 2) / step) * step; };
		if (s_BakeStep > 0) {
			// Fixed step: snap to the nearest multiple, but never below one step
			// (snap() can round small sizes down to 0).
			return std::max(s_BakeStep, snap(p, s_BakeStep));
		}
		// Adaptive ladder: fine for small text, coarse for large.
		if (p <= 16)  return p;
		if (p <= 32)  return snap(p, 2);
		if (p <= 64)  return snap(p, 4);
		if (p <= 128) return snap(p, 8);
		return snap(p, 16);
	}

	void FontManager::SetBakeStep(int step) {
		const int normalized = step < 0 ? 0 : step;
		if (normalized == s_BakeStep) return;
		s_BakeStep = normalized;

		// Re-key existing slots under the new quantization so a later resolve hits
		// them instead of baking a duplicate atlas for the same pixel size. If two
		// old buckets now collapse to one, the most recent slot wins the lookup and
		// the orphan is reclaimed by the LRU. (No-op before Initialize: s_Slots empty.)
		s_Lookup.clear();
		for (uint16_t i = 0; i < static_cast<uint16_t>(s_Slots.size()); ++i) {
			Slot& slot = s_Slots[i];
			if (!slot.InUse || slot.AssetUUID == 0) continue;
			slot.QuantizedSize = QuantizeBakeSize(slot.PixelSize);
			s_Lookup[LookupKey{ slot.AssetUUID, slot.QuantizedSize }] = i;
		}
	}

	void FontManager::SetAtlasMemoryBudgetMB(int megabytes) {
		s_AtlasBudgetBytes = megabytes <= 0
			? 0
			: static_cast<size_t>(megabytes) * 1024 * 1024;
	}

	int FontManager::GetAtlasMemoryBudgetMB() {
		return static_cast<int>(s_AtlasBudgetBytes / (1024 * 1024));
	}

	size_t FontManager::GetSourceCacheBytes() {
		size_t bytes = 0;
		for (const auto& [id, entry] : s_TtfBufferCache)
			if (entry.Bytes) bytes += entry.Bytes->size();
		return bytes;
	}

	size_t FontManager::GetUnusedSourceCacheBytes() {
		size_t bytes = 0;
		for (const auto& [id, entry] : s_TtfBufferCache)
			if (entry.Bytes && entry.Bytes.use_count() == 1) bytes += entry.Bytes->size();
		return bytes;
	}

	void FontManager::SetSourceMemoryBudgetBytes(size_t bytes) {
		s_SourceBudgetBytes = bytes;
		EnforceSourceMemoryBudget();
	}

	void FontManager::ClearSourceCache() {
		s_TtfBufferCache.clear();
	}

	void FontManager::EnforceSourceMemoryBudget() {
		size_t bytes = GetSourceCacheBytes();
		while (bytes > s_SourceBudgetBytes) {
			auto victim = s_TtfBufferCache.end();
			for (auto it = s_TtfBufferCache.begin(); it != s_TtfBufferCache.end(); ++it) {
				if (!it->second.Bytes || it->second.Bytes.use_count() != 1) continue;
				if (victim == s_TtfBufferCache.end() || it->second.LastAccessTick < victim->second.LastAccessTick)
					victim = it;
			}
			if (victim == s_TtfBufferCache.end()) break;
			bytes -= victim->second.Bytes->size();
			s_TtfBufferCache.erase(victim);
		}
	}

	std::shared_ptr<const std::vector<uint8_t>> FontManager::GetSharedTtf(
		uint64_t assetId, const std::string& path)
	{
		// Reuse the cached bytes only if they came from the same path — a moved/
		// renamed font keeps its UUID but resolves to a new path, so a mismatch
		// must re-read. In-place edits are picked up by ReloadChangedFromDisk.
		auto it = s_TtfBufferCache.find(assetId);
		if (it != s_TtfBufferCache.end() && it->second.Bytes && it->second.Path == path) {
			it->second.LastAccessTick = ++s_AccessTick;
			return it->second.Bytes;
		}
		KnownFileStamps::Record(path);
		std::vector<uint8_t> bytes = File::ReadAllBytes(path);
		if (bytes.empty()) {
			FNK_CORE_ERROR_TAG("FontManager", "TTF read failed: {}", path);
			return nullptr;
		}
		auto shared = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
		s_TtfBufferCache[assetId] = TtfBufferEntry{ shared, path, ++s_AccessTick };
		EnforceSourceMemoryBudget();
		return shared;
	}

	bool FontManager::Initialize() {
		if (s_IsInitialized) return true;

		s_Slots.clear();
		s_Lookup.clear();
		s_DefaultFont = FontHandle::Invalid();
		s_IsInitialized = true;

		// Same default-font registration the OpenGL impl does — keeps the
		// inspector's font picker populated for projects that ship none.
		std::string fontDir = Path::ResolveFunkeAssets("Fonts");
		if (fontDir.empty()) {
			fontDir = Path::Combine(Path::ExecutableDir(), "FunkeAssets", "Fonts");
		}
		const std::string defaultFontPath = Path::Combine(fontDir, "IBMPlexSansCondensed-Regular.ttf");
		if (File::Exists(defaultFontPath)) {
			std::error_code ec;
			const std::string canonical = std::filesystem::weakly_canonical(
				std::filesystem::path(defaultFontPath), ec).make_preferred().string();
			AssetRegistry::RegisterBuiltInAsset(
				ec ? defaultFontPath : canonical, k_DefaultFontAssetId, AssetKind::Font);
			FNK_CORE_INFO_TAG("FontManager", "Default font registered: {}",
				ec ? defaultFontPath : canonical);
		}
		else {
			FNK_CORE_WARN_TAG("FontManager", "Default font missing: {}", defaultFontPath);
		}
		return true;
	}

	void FontManager::Shutdown() {
		if (!s_IsInitialized) return;
		UnloadAll();
        SetFallbackFonts({});
        g_SystemFonts.clear();
        g_SystemFontsListed = false;
		s_TtfBufferCache.clear();
		s_DefaultFont = FontHandle::Invalid();
		s_IsInitialized = false;
	}

	FontHandle FontManager::LoadFont(std::string_view path, float pixelSize) {
		if (!s_IsInitialized || path.empty() || pixelSize <= 0.0f) {
			return FontHandle::Invalid();
		}
		const std::string pathStr(path);
		const uint64_t uuid = AssetRegistry::GetOrCreateAssetUUID(pathStr);
		if (uuid != 0) {
			return LoadFontByUUID(uuid, pixelSize);
		}
		// Fall through: load directly from path with a synthetic UUID
		// so the slot still has a stable key.
		auto font = std::make_unique<Font>();
		if (!font->LoadFromFile(pathStr, pixelSize)) {
			return FontHandle::Invalid();
		}
		return CreateSlot(std::move(font), 0, pixelSize);
	}

	FontHandle FontManager::LoadFontByUUID(uint64_t assetId, float pixelSize) {
		if (!s_IsInitialized || assetId == 0 || pixelSize <= 0.0f) {
			return FontHandle::Invalid();
		}

		FontHandle existing = FindExisting(assetId, pixelSize);
		if (existing.IsValid()) return existing;

		// ResolvePath self-recovers once on a miss; don't MarkDirty()+Sync() (clears the negative
		// cache → full O(N) Assets/ rescan ×3 per dangling GUID, re-arms every other miss).
		const std::string path = AssetRegistry::ResolvePath(assetId);
		if (path.empty()) return FontHandle::Invalid();

		std::shared_ptr<const std::vector<uint8_t>> ttf = GetSharedTtf(assetId, path);
		if (!ttf) return FontHandle::Invalid();

		auto font = std::make_unique<Font>();
		if (!font->LoadFromBuffer(path, std::move(ttf), pixelSize)) {
			return FontHandle::Invalid();
		}
		return CreateSlot(std::move(font), assetId, pixelSize);
	}

	FontHandle FontManager::LoadFontByUUIDAsync(uint64_t assetId, float pixelSize) {
		if (!s_IsInitialized || assetId == 0 || pixelSize <= 0.0f) {
			return FontHandle::Invalid();
		}

		// Uses raw slot lookup (not FindExisting) so a second async request for the same key latches onto the in-flight bake.
		const LookupKey key{ assetId, QuantizeBakeSize(pixelSize) };
		auto it = s_Lookup.find(key);
		if (it != s_Lookup.end()) {
			const uint16_t idx = it->second;
			if (idx < s_Slots.size() && s_Slots[idx].InUse) {
				return FontHandle{ idx, s_Slots[idx].Generation };
			}
		}
		if (s_FailedAsyncBakes.contains(FailedBakeKey(assetId, key.PixelSizeQuantized))) {
			return FontHandle::Invalid();
		}

		// ResolvePath self-recovers once on a miss; don't MarkDirty()+Sync() (clears the negative
		// cache → full O(N) Assets/ rescan ×3 per dangling GUID, re-arms every other miss).
		const std::string path = AssetRegistry::ResolvePath(assetId);
		if (path.empty()) return FontHandle::Invalid();

		std::shared_ptr<const std::vector<uint8_t>> ttf = GetSharedTtf(assetId, path);
		if (!ttf) return FontHandle::Invalid();

		auto font = std::make_unique<Font>();
		if (!font->BeginAsyncBake(path, std::move(ttf), pixelSize)) {
			return FontHandle::Invalid();
		}
		return CreateSlot(std::move(font), assetId, pixelSize);
	}

	FontHandle FontManager::FindLoadedFontByUUID(uint64_t assetId, float pixelSize) {
		if (!s_IsInitialized || assetId == 0 || !std::isfinite(pixelSize) || pixelSize <= 0.0f) return FontHandle::Invalid();
		const FontHandle handle = FindExisting(assetId, pixelSize);
		if (!GetFont(handle)) return FontHandle::Invalid();
		return handle;
	}

	FontHandle FontManager::LoadPreparedFont(uint64_t assetId, const std::shared_ptr<const FontPreparedData>& prepared) {
		if (!s_IsInitialized || assetId == 0 || !prepared) return FontHandle::Invalid();
		const float pixelSize = Font::GetPreparedPixelSize(prepared);
		if (pixelSize <= 0.0f) return FontHandle::Invalid();
		const FontHandle existing = FindLoadedFontByUUID(assetId, pixelSize);
		if (existing.IsValid()) return existing;
		auto font = std::make_unique<Font>();
		if (!font->LoadPrepared(prepared)) return FontHandle::Invalid();
		KnownFileStamps::Record(font->GetFilepath());
		s_TtfBufferCache[assetId] = TtfBufferEntry{ font->m_TtfBuffer, font->GetFilepath(), ++s_AccessTick };
		EnforceSourceMemoryBudget();
		return CreateSlot(std::move(font), assetId, pixelSize);
	}

	void FontManager::PollAsync() {
		if (!s_IsInitialized) return;
		const int frame = CurrentFrame();
		for (size_t i = 0; i < s_Slots.size(); ++i) {
			Slot& slot = s_Slots[i];
			if (!slot.InUse || !slot.Font) continue;
			if (!slot.Font->IsBakingAsync()) continue;
			slot.Font->PollAsyncBake();
			if (!slot.Font->IsBakingAsync()) InvalidateUILayout();  // text measurements change with the new atlas
			// Just-published atlases haven't been GetFont'd yet this frame; stamp
			// them so the eviction pass below can't reclaim them the instant they bake.
			if (slot.Font->IsLoaded()) {
				slot.LastAccessFrame = frame;
				slot.LastAccessTick = ++s_AccessTick;
			}
			else if (!slot.Font->IsBakingAsync()) {
				// Failed slots are not eligible for atlas-budget eviction.
				FNK_CORE_WARN_TAG("FontManager", "Async font bake failed for asset {}", slot.AssetUUID);
				s_FailedAsyncBakes.insert(FailedBakeKey(slot.AssetUUID, slot.QuantizedSize));
				UnloadFont(FontHandle{ static_cast<uint16_t>(i), slot.Generation });
			}
		}
		// A bake may have just published a new atlas; reclaim old ones if over budget.
		EnforceMemoryBudget();
	}

	void FontManager::UnloadFont(const FontHandle& handle) {
		if (!s_IsInitialized || !handle.IsValid() || handle.index >= s_Slots.size()) return;
		Slot& slot = s_Slots[handle.index];
		if (!slot.InUse || slot.Generation != handle.generation) return;
		// Use the bucket the slot was registered under, not a recomputed one —
		// SetBakeStep may have changed the quantization since this slot was created.
		const LookupKey key{ slot.AssetUUID, slot.QuantizedSize };
		auto it = s_Lookup.find(key);
		if (it != s_Lookup.end() && it->second == handle.index) {
			s_Lookup.erase(it);
		}
		++g_FallbackRevision;
		slot.Font.reset();
		slot.AssetUUID = 0;
		slot.PixelSize = 0.0f;
		slot.InUse = false;
		++slot.Generation;
		EnforceSourceMemoryBudget();
	}

	void FontManager::UnloadAll() {
        ++g_FallbackRevision;
        g_FailedFallbacks.clear();
		AssetLoader::Invalidate(AssetKind::Font);
		for (Slot& slot : s_Slots) {
			if (slot.InUse) {
				slot.Font.reset();
				slot.AssetUUID = 0;
				slot.PixelSize = 0.0f;
				slot.InUse = false;
				++slot.Generation;
			}
		}
		s_Lookup.clear();
		s_FailedAsyncBakes.clear();
		ClearSourceCache();
		s_DefaultFont = FontHandle::Invalid();
	}

	size_t FontManager::ReloadChangedFromDisk() {
        g_FailedFallbacks.clear();
		if (!s_IsInitialized) return 0;

		std::vector<uint64_t> changed;
		for (const auto& [assetId, entry] : s_TtfBufferCache) {
			if (KnownFileStamps::HasChangedOnDisk(entry.Path)) {
				changed.push_back(assetId);
			}
		}

		// Explicit source-cache clearing must not disable hot reload for active fonts.
		for (const auto& slot : s_Slots) {
			if (slot.InUse && slot.Font && slot.AssetUUID != 0
				&& KnownFileStamps::HasChangedOnDisk(slot.Font->GetFilepath())
				&& std::find(changed.begin(), changed.end(), slot.AssetUUID) == changed.end())
				changed.push_back(slot.AssetUUID);
		}

		for (const uint64_t assetId : changed) {
			s_TtfBufferCache.erase(assetId);
			// Dropping every baked size is enough: holders see an invalid handle next frame and re-bake from disk.
			for (size_t i = 0; i < s_Slots.size(); ++i) {
				Slot& slot = s_Slots[i];
				if (!slot.InUse || slot.AssetUUID != assetId) continue;
				UnloadFont(FontHandle{ static_cast<uint16_t>(i), slot.Generation });
			}
		}
		if (!changed.empty()) {
			// A fixed file may bake now where the old one could not.
			s_FailedAsyncBakes.clear();
		}
		return changed.size();
	}

	void FontManager::EnforceMemoryBudget() {
		EnforceSourceMemoryBudget();
		if (s_AtlasBudgetBytes == 0) return;  // unlimited

		size_t total = 0;
		for (const Slot& s : s_Slots) {
			if (s.InUse && s.Font && s.Font->IsLoaded()) {
				total += s.Font->GetAtlasByteSize();
			}
		}
		if (total <= s_AtlasBudgetBytes) return;

		const uint16_t defaultIdx = s_DefaultFont.IsValid()
			? s_DefaultFont.index : FontHandle::k_InvalidIndex;
		const int currentFrame = CurrentFrame();

		// Evict least-recently-used loaded atlases until under budget. The current
		// frame's (and previous frame's) working set is protected: if the live set
		// alone exceeds the budget we stay over rather than evict-and-rebake what's
		// about to be drawn again — that would thrash the worker + GPU every frame.
		// A stale handle held by a TextRendererComponent self-heals: IsValid() fails
		// next frame → it re-resolves and re-bakes, exactly like a scene reload.
		while (total > s_AtlasBudgetBytes) {
			int victim = -1;
			uint64_t oldest = std::numeric_limits<uint64_t>::max();
			for (size_t i = 0; i < s_Slots.size(); ++i) {
				const Slot& s = s_Slots[i];
				if (AssetLoader::IsAssetRetained(s.AssetUUID)) continue;
				if (!s.InUse || !s.Font || !s.Font->IsLoaded()) continue;  // skip free + in-flight bakes
				if (static_cast<uint16_t>(i) == defaultIdx) continue;      // never evict the fallback font
				if (currentFrame - s.LastAccessFrame <= 1) continue;       // protect this/last frame's working set
				if (s.LastAccessTick < oldest) {
					oldest = s.LastAccessTick;
					victim = static_cast<int>(i);
				}
			}
			if (victim < 0) break;  // only the live working set remains; stay over budget

			const size_t freed = s_Slots[victim].Font->GetAtlasByteSize();
			UnloadFont(FontHandle{ static_cast<uint16_t>(victim), s_Slots[victim].Generation });
			if (freed >= total) break;  // freed was a summand of total; guards the subtraction
			total -= freed;
		}
	}

	bool FontManager::IsValid(const FontHandle& handle) {
		if (!s_IsInitialized) return false;
		if (!handle.IsValid()) return false;
		if (handle.index >= s_Slots.size()) return false;
		const Slot& slot = s_Slots[handle.index];
		return slot.InUse
			&& slot.Generation == handle.generation
			&& slot.Font
			&& slot.Font->IsLoaded();
	}

	Font* FontManager::GetFont(const FontHandle& handle) {
		if (!IsValid(handle)) return nullptr;
		Slot& slot = s_Slots[handle.index];
		slot.LastAccessTick = ++s_AccessTick;       // most-recently-used for the LRU
		slot.LastAccessFrame = CurrentFrame();      // mark as part of this frame's working set
		return slot.Font.get();
	}

	uint64_t FontManager::GetFontAssetUUID(const FontHandle& handle) {
		if (!IsValid(handle)) return 0;
		return s_Slots[handle.index].AssetUUID;
	}

	FontHandle FontManager::GetDefaultFont() {
		if (!s_IsInitialized) return FontHandle::Invalid();
		if (IsValid(s_DefaultFont)) return s_DefaultFont;
		s_DefaultFont = LoadFontByUUID(k_DefaultFontAssetId, 32.0f);
		return s_DefaultFont;
	}

	FontHandle FontManager::CreateSlot(std::unique_ptr<Font> font, uint64_t assetUUID, float pixelSize) {
		if (!font) return FontHandle::Invalid();
        ++g_FallbackRevision;
		// Reuse a free slot if one exists, else append.
		uint16_t idx = static_cast<uint16_t>(s_Slots.size());
		for (size_t i = 0; i < s_Slots.size(); ++i) {
			if (!s_Slots[i].InUse) { idx = static_cast<uint16_t>(i); break; }
		}
		if (idx == s_Slots.size()) {
			s_Slots.emplace_back();
		}
		Slot& slot = s_Slots[idx];
		slot.Font = std::move(font);
		slot.AssetUUID = assetUUID;
		slot.PixelSize = pixelSize;
		slot.QuantizedSize = QuantizeBakeSize(pixelSize);
		slot.LastAccessTick = ++s_AccessTick;
		slot.LastAccessFrame = CurrentFrame();
		slot.InUse = true;
		FontHandle h{ idx, slot.Generation };

		if (assetUUID != 0) {
			s_Lookup[LookupKey{ assetUUID, slot.QuantizedSize }] = idx;
		}
		return h;
	}

	FontHandle FontManager::FindExisting(uint64_t assetUUID, float pixelSize) {
		auto it = s_Lookup.find(LookupKey{ assetUUID, QuantizeBakeSize(pixelSize) });
		if (it == s_Lookup.end()) return FontHandle::Invalid();
		const uint16_t idx = it->second;
		if (idx >= s_Slots.size() || !s_Slots[idx].InUse) {
			return FontHandle::Invalid();
		}
		// Return Invalid for in-flight bakes so sync callers get a ready font; async callers use their own probe.
		if (s_Slots[idx].Font && !s_Slots[idx].Font->IsLoaded()) {
			return FontHandle::Invalid();
		}
		return FontHandle{ idx, s_Slots[idx].Generation };
	}

} // namespace Funke

namespace Funke {
    size_t FontManager::GetLoadedCount() {
        size_t count = 0;
        for (const auto& slot : s_Slots) if (slot.InUse && slot.Font && slot.Font->IsLoaded()) ++count;
        return count;
    }

    FontGlyphCacheStats FontManager::GetGlyphCacheTotals(size_t* outAtlasBytes) {
        FontGlyphCacheStats total;
        size_t atlasBytes = 0;
        for (const auto& slot : s_Slots) {
            if (!slot.InUse || !slot.Font || !slot.Font->IsLoaded()) continue;
            const FontGlyphCacheStats stats = slot.Font->GetGlyphCacheStats();
            total.RasterizationAttempts += stats.RasterizationAttempts;
            total.UploadedGlyphs += stats.UploadedGlyphs;
            total.RasterizationMs += stats.RasterizationMs;
            total.UploadSubmissionMs += stats.UploadSubmissionMs;
            total.UploadedBytes += stats.UploadedBytes;
            atlasBytes += slot.Font->GetAtlasByteSize();
        }
        if (outAtlasBytes) *outAtlasBytes = atlasBytes;
        return total;
    }
}
