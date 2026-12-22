#include "Graphics/Texture2D.hpp"
#include "Assets/TextureMeta.hpp"
#include "EditorIcons.hpp"

#include "Core/Log.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/TextureManager.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <unordered_map>

namespace Funke::UIEditor::EditorIcons {
	namespace {
		// The sizes the editor ships; some icons also have 256.
		constexpr int k_Sizes[] = { 16, 32, 64, 128, 256 };

		struct Entry { uint64_t Texture = 0; bool Colored = false; int Width = 0, Height = 0; };
		std::unordered_map<std::string, Entry> s_Icons;
		std::string s_SheetKey;
		std::unique_ptr<ImageData> s_Sheet;
		float s_Scale = 1;

		// The folder under FunkeAssets/Textures/Editor that holds the icon.
		const char* GroupFor(std::string_view name) {
			return name.starts_with("file_") || name.starts_with("folder_") ? "FileIcons" : "General";
		}

		// A white mask has no hue; anything with real color in its opaque pixels keeps its colors.
		bool IsColored(const ImageData& image) {
			uint64_t chroma = 0, count = 0;
			const size_t pixels = size_t(image.Width) * size_t(image.Height);
			for (size_t i = 0; i < pixels; ++i) {
				const unsigned char* p = image.Pixels + i * 4;
				if (p[3] < 40) continue;
				chroma += uint64_t(std::max({ p[0], p[1], p[2] }) - std::min({ p[0], p[1], p[2] }));
				++count;
			}
			return count && chroma / count > 20;
		}

		Entry Load(std::string_view name, int pixels) {
			static const std::string textures = Path::ResolveFunkeAssets("Textures");
			if (textures.empty()) return {};
			const std::filesystem::path folder = std::filesystem::path(textures) / "Editor" / GroupFor(name) / std::string(name);
			// Prefer an exact raster. Otherwise average the high-resolution artwork once so thin
			// strokes don't inherit the antialiasing of an intermediate small PNG.
			const int sourceSize = std::max(pixels, std::min(pixels * 4, 128));
			std::filesystem::path chosen;
			// The brand logo lives beside the icon folders ("funke_brand" is icon_128.png).
			if (name == "funke_brand") chosen = std::filesystem::path(textures) / (pixels > 128 ? "icon_256.png" : "icon_128.png");
			for (int size : k_Sizes) {
				if (!chosen.empty() && name == "funke_brand") break;
				const auto candidate = folder / (std::string(name) + "_" + std::to_string(size) + ".png");
				std::error_code error;
				if (!std::filesystem::exists(candidate, error)) continue;
				chosen = candidate;
				if (size == pixels || size >= sourceSize) break;
			}
			if (chosen.empty()) {
				FNK_CORE_WARN_TAG("UIEditor", "Editor icon not found: {}", (folder / name).string());
				return {};
			}
			auto image = ImageProcessing::LoadFile(chosen);
			if (!image || image->Width <= 0 || image->Height <= 0) return {};
			Entry entry;
			entry.Colored = IsColored(*image);
			if (image->Width != pixels || image->Height != pixels) {
				if (auto resized = ImageProcessing::Resize(*image, pixels, pixels)) image = std::move(resized);
			}
			entry.Texture = TextureManager::CreateRuntimeTexture(image->Width, image->Height, image->Pixels, Filter::Bilinear);
			return entry;
		}
	}

	void SetScale(float scale) {
		if (scale > 0 && std::isfinite(scale)) s_Scale = scale;
	}

	UI::Kit::Icon Get(std::string_view name, float size, UI::Kit::Icon fallback) {
		const int pixels = std::clamp(int(std::round(size * s_Scale)), 8, 512);
		std::string key(name);
		key += '@';
		key += std::to_string(pixels);
		auto it = s_Icons.find(key);
		// Failures are cached too, so a missing PNG is reported once and not retried every rebuild.
		if (it == s_Icons.end()) it = s_Icons.emplace(std::move(key), Load(name, pixels)).first;
		return it->second.Texture ? UI::Kit::Icon::Image(it->second.Texture, it->second.Colored) : fallback;
	}

	static uint64_t LoadThumbnail(const std::filesystem::path& file, float size, int* sourceWidth, int* sourceHeight, bool mask) {
		const int pixels = std::clamp(int(std::ceil(size * s_Scale - .01f)), 16, 512);
		std::error_code error;
		const auto stamp = std::filesystem::last_write_time(file, error);
		const auto bytes = std::filesystem::file_size(file, error);
		// Very large pictures are skipped: decoding them would stall the panel.
		if (error || bytes > 32u * 1024 * 1024) return 0;
		const std::string key = (mask ? "mask:" : "thumb:") + Path::ToUtf8(file) + "@" + std::to_string(pixels) + "#" + std::to_string(static_cast<long long>(stamp.time_since_epoch().count()));
		auto it = s_Icons.find(key);
		if (it == s_Icons.end()) {
			Entry entry;
			if (auto image = ImageProcessing::LoadFile(file); image && image->Width > 0 && image->Height > 0) {
				entry.Width = image->Width;
				entry.Height = image->Height;
				// Fit inside the tile's square, keeping the picture's shape; never enlarged.
				const float fit = std::min(1.f, float(pixels) / float(std::max(image->Width, image->Height)));
				const int width = std::max(1, int(std::lround(float(image->Width) * fit))), height = std::max(1, int(std::lround(float(image->Height) * fit)));
				if (width != image->Width || height != image->Height)
					if (auto resized = ImageProcessing::Resize(*image, width, height)) image = std::move(resized);
				if (mask) {
					for (int i = 0; i < image->Width * image->Height; ++i)
						std::fill_n(image->Pixels + 4 * i, 3, 255);
				}
				entry.Texture = TextureManager::CreateRuntimeTexture(image->Width, image->Height, image->Pixels, Filter::Bilinear);
				entry.Colored = !mask;
			}
			it = s_Icons.emplace(key, entry).first;
		}
		if (sourceWidth) *sourceWidth = it->second.Width;
		if (sourceHeight) *sourceHeight = it->second.Height;
		return it->second.Texture;
	}

	void ForgetFailedThumbnail(const std::filesystem::path& file) {
		const auto prefix = "thumb:" + Path::ToUtf8(file) + "@";
		std::erase_if(s_Icons, [&](const auto& pair) { return !pair.second.Texture && pair.first.starts_with(prefix); });
	}

	uint64_t Thumbnail(const std::filesystem::path& file, float size, int* sourceWidth, int* sourceHeight) {
		return LoadThumbnail(file, size, sourceWidth, sourceHeight, false);
	}

	UI::Kit::Icon PlatformIcon(BuildPlatform platform, float size) {
		const char* name = FunkeBuildProfile::PlatformIconName(platform);
		static const std::string textures = Path::ResolveFunkeAssets("Textures");
		if (!name || textures.empty()) return UI::Kit::Icons::Cube;
		const auto file = Path::FromUtf8(textures) / "Editor" / "PlatformIcons" / (std::string(name) + ".png");
		// The iOS artwork is black with transparent lettering. Tint its silhouette with the theme.
		const bool mask = platform == BuildPlatform::IOS;
		const auto texture = LoadThumbnail(file, size, nullptr, nullptr, mask);
		return texture ? UI::Kit::Icon::Image(texture, !mask) : UI::Kit::Icons::Cube;
	}

	uint64_t SliceThumbnail(const std::string& path, const SpriteSlice& slice, float size) {
		const auto file = Path::FromUtf8(path);
		std::error_code ec;
		const auto time = std::filesystem::last_write_time(file, ec);
		if (ec || slice.W <= 0 || slice.H <= 0 || slice.X < 0 || slice.Y < 0) return 0;
		const auto sheetKey = path + "#" + std::to_string(static_cast<long long>(time.time_since_epoch().count()));
		const int side = std::clamp(int(std::ceil(size * s_Scale)), 16, 512);
		const auto key = "slice:" + sheetKey + "@" + std::to_string(side) + "/" + std::to_string(slice.X) + "/"
			+ std::to_string(slice.Y) + "/" + std::to_string(slice.W) + "/" + std::to_string(slice.H);
		auto [it, fresh] = s_Icons.try_emplace(key);
		if (!fresh) return it->second.Texture;
		if (s_SheetKey != sheetKey) {
			s_Sheet = Texture2D::DecodeFileToCpu(path.c_str(), false);
			s_SheetKey = sheetKey;
		}
		if (!s_Sheet || slice.X > s_Sheet->Width - slice.W || slice.Y > s_Sheet->Height - slice.H) return 0;
		std::vector<uint8_t> pixels(size_t(slice.W) * slice.H * 4);
		for (int y = 0; y < slice.H; ++y) {
			const auto* src = s_Sheet->Pixels + (size_t(slice.Y + y) * s_Sheet->Width + slice.X) * 4;
			std::copy_n(src, size_t(slice.W) * 4, pixels.data() + size_t(y) * slice.W * 4);
		}
		ImageData crop(slice.W, slice.H, std::move(pixels));
		auto small = ImageProcessing::FitWithin(crop, side);
		const auto& image = small ? *small : crop;
		it->second.Texture = TextureManager::CreateRuntimeTexture(image.Width, image.Height, image.Pixels, Filter::Bilinear);
		return it->second.Texture;
	}

	void Shutdown() {
		s_Sheet.reset();
		s_SheetKey.clear();
		for (auto& [key, entry] : s_Icons)
			if (entry.Texture) TextureManager::DestroyRuntimeTexture(entry.Texture);
		s_Icons.clear();
	}
}
