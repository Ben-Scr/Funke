#include <pch.hpp>
#include "Gui/ThumbnailCache.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Graphics/MeshAsset.hpp"
#include <imgui.h>
#include <algorithm>

namespace Funke {

	void ThumbnailCache::Initialize() {
		Clear();
	}

	void ThumbnailCache::Shutdown() {
		Clear();
	}

	void ThumbnailCache::TouchLru(std::unordered_map<std::string, CachedThumbnail>::iterator it) {
		// E31: O(1) splice — moves the existing list node to the front without
		// invalidating the iterator stored in the cache entry.
		m_LRU.splice(m_LRU.begin(), m_LRU, it->second.LruIt);
		// Mark used this frame so EnforceCapacity won't evict it while its texture
		// view is still referenced by a live ImGui::Image draw command.
		it->second.LastUsedFrame = static_cast<uint64_t>(ImGui::GetFrameCount());
	}

	void ThumbnailCache::EnforceCapacity() {
		const uint64_t currentFrame = static_cast<uint64_t>(ImGui::GetFrameCount());
		if (m_LastBudgetFrame == currentFrame && m_Cache.size() <= k_MaxEntries) return;
		m_LastBudgetFrame = currentFrame;
		const auto bytesUsed = [](const CachedThumbnail& entry) -> size_t {
			const auto* texture = entry.Preview->Texture.get();
			return texture ? static_cast<size_t>(texture->GetWidth()) * static_cast<size_t>(texture->GetHeight()) * 4 : 0;
		};
		size_t bytes = 0;
		for (const auto& [path, entry] : m_Cache) bytes += bytesUsed(entry);
		// Evict least-recently-used (back of list) until under the cap, but NEVER an
		// entry accessed this frame: a directory with >k_MaxEntries images renders
		// all tiles in one frame, and evicting an already-drawn tile here would
		// destroy a WGPUTextureView still referenced by an ImGui::Image draw command
		// — a GPU use-after-free at frame submit. Such entries are deferred to a
		// later frame (when they're no longer touched), so the cache may transiently
		// exceed the cap by the number of tiles drawn this frame.
		auto it = m_LRU.end();
		while ((m_Cache.size() > k_MaxEntries || bytes > k_MaxBytes) && it != m_LRU.begin()) {
			--it;
			auto cacheIt = m_Cache.find(*it);
			if (cacheIt != m_Cache.end() && cacheIt->second.LastUsedFrame + 1 >= currentFrame) {
				continue; // in use this frame — skip toward the front
			}
			if (cacheIt != m_Cache.end()) {
				bytes -= bytesUsed(cacheIt->second);
				m_Cache.erase(cacheIt);
			}
			it = m_LRU.erase(it); // returns the element after the erased one (toward end)
		}
	}

	uint64_t ThumbnailCache::GetThumbnail(const std::string& absolutePath) {
		auto it = m_Cache.find(absolutePath);
		if (it != m_Cache.end()) {
			TouchLru(it); // E31: lookup counts as recent use
			auto* texture = it->second.Preview->GetTexture();
			EnforceCapacity();
			return texture ? texture->GetHandle() : 0;
		}

		// Only attempt to load image files
		std::string ext = std::filesystem::path(absolutePath).extension().string();
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

		if (GetAssetType(ext) != AssetType::Image) {
			return 0;
		}

		// Honor the asset's authored import filter so GetCacheEntry()->GetFilter()
		// is authoritative for the browser tile (pixel art with Point stays crisp).
		// With no import block, match the engine's load default (Filter::Point, see
		// TextureManager::LoadTexture) — NOT the TextureMeta struct default of
		// Bilinear — so an un-imported PNG renders the same in the tile, the
		// inspector preview, and at runtime instead of being the lone blurry one.
		const TextureMeta meta = AssetRegistry::ReadTextureMeta(absolutePath);
		const Filter importFilter = meta.HasImportBlock ? meta.Import.FilterMode : Filter::Point;

		// Slices use source-pixel UV coordinates and retain their original aligned grid.
		auto preview = AsyncTexturePreviews::Get().Request(absolutePath, importFilter, false, false,
			meta.Sprites.empty() ? 256 : 0);
		auto lruIt = m_LRU.insert(m_LRU.begin(), absolutePath);
		const uint64_t currentFrame = static_cast<uint64_t>(ImGui::GetFrameCount());
		m_Cache[absolutePath] = { std::move(preview), lruIt, currentFrame };
		EnforceCapacity();
		return 0;
	}

	Texture2D* ThumbnailCache::GetCacheEntry(const std::string& absolutePath) {
		auto it = m_Cache.find(absolutePath);
		if (it != m_Cache.end() && it->second.Preview) {
			TouchLru(it); // E31: lookup counts as recent use
			return it->second.Preview->GetTexture();
		}
		return nullptr;
	}

	void ThumbnailCache::Invalidate(const std::string& absolutePath) {
		auto it = m_Cache.find(absolutePath);
		if (it != m_Cache.end()) {
			AsyncTexturePreviews::Get().Retire(std::move(it->second.Preview));
			m_LRU.erase(it->second.LruIt); // E31: keep LRU and map in sync
			m_Cache.erase(it);
		}
	}

	void ThumbnailCache::Clear() {
		for (auto& [path, entry] : m_Cache) AsyncTexturePreviews::Get().Retire(std::move(entry.Preview));
		m_Cache.clear();
		m_LRU.clear();
	}

	AssetType ThumbnailCache::GetAssetType(const std::string& extension) {
		if (extension.empty())
			return AssetType::Unknown;

		std::string ext = extension;
		std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

		if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga" || ext == ".hdr")
			return AssetType::Image;
		if (ext == ".wgsl")
			return AssetType::Shader;
		if (ext == ".glsl" || ext == ".vs" || ext == ".fs" || ext == ".vert" || ext == ".frag" || ext == ".hlsl" || ext == ".shader")
			return AssetType::ShaderSource;
		if (ext == ".wav" || ext == ".mp3" || ext == ".ogg" || ext == ".flac")
			return AssetType::Audio;
		if (ext == ".ttf" || ext == ".otf")
			return AssetType::Font;
		if (ext == ".bolt" || ext == ".lua" || ext == ".cpp" || ext == ".hpp" || ext == ".h" || ext == ".c" || ext == ".cs")
			return AssetType::Script;
		if (ext == ".scene" || ext == ".json" || ext == ".funke")
			return AssetType::Scene;
		if (ext == ".prefab")
			return AssetType::Prefab;
		if (ext == ".material")
			return AssetType::Material;
		if (IsMeshFileExtension(ext))
			return AssetType::Mesh;
		if (ext == ".cfg" || ext == ".ini" || ext == ".yaml" || ext == ".toml" || ext == ".xml")
			return AssetType::Config;

		return AssetType::Unknown;
	}

	const char* ThumbnailCache::GetAssetTypeLabel(AssetType type) {
		switch (type) {
			case AssetType::Folder:  return "Folder";
			case AssetType::Image:   return "Image";
			case AssetType::Shader:  return "Shader";
			case AssetType::ShaderSource: return "Shader source (WGSL required)";
			case AssetType::Audio:   return "Audio";
			case AssetType::Font:    return "Font";
			case AssetType::Script:  return "Script";
			case AssetType::Scene:   return "Scene";
			case AssetType::Config:  return "Config";
			case AssetType::Prefab:  return "Prefab";
			case AssetType::Material: return "Material";
			case AssetType::Mesh:     return "3D Model";
			default:                 return "File";
		}
	}

	void ThumbnailCache::DrawAssetIcon(AssetType type, ImVec2 pos, float size) {
		ImDrawList* drawList = ImGui::GetWindowDrawList();
		const float pad = size * 0.15f;
		const ImVec2 min(pos.x + pad, pos.y + pad);
		const ImVec2 max(pos.x + size - pad, pos.y + size - pad);

		switch (type) {
			case AssetType::Folder: {
				// Folder: rectangle with a tab on top-left
				const float tabW = (max.x - min.x) * 0.4f;
				const float tabH = (max.y - min.y) * 0.15f;
				const float bodyTop = min.y + tabH + 2.0f;

				drawList->AddRectFilled(
					ImVec2(min.x, min.y),
					ImVec2(min.x + tabW, min.y + tabH),
					IM_COL32(220, 180, 60, 255), 2.0f
				);
				drawList->AddRectFilled(
					ImVec2(min.x, bodyTop),
					max,
					IM_COL32(220, 180, 60, 255), 3.0f
				);
				break;
			}
			case AssetType::Image: {
				// Image icon: rectangle with mountain/sun motif
				drawList->AddRectFilled(min, max, IM_COL32(80, 140, 200, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				drawList->AddCircleFilled(ImVec2(cx - size * 0.1f, cy - size * 0.08f), size * 0.08f, IM_COL32(255, 220, 80, 255));
				drawList->AddTriangleFilled(
					ImVec2(min.x + pad, max.y - pad * 0.5f),
					ImVec2(cx, cy),
					ImVec2(max.x - pad, max.y - pad * 0.5f),
					IM_COL32(60, 160, 60, 255)
				);
				break;
			}
			case AssetType::Shader: {
				drawList->AddRectFilled(min, max, IM_COL32(160, 80, 200, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				drawList->AddText(ImVec2(cx - 6.0f, cy - 7.0f), IM_COL32(255, 255, 255, 255), "Sh");
				break;
			}
			case AssetType::Audio: {
				drawList->AddRectFilled(min, max, IM_COL32(60, 180, 140, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				// Musical note symbol
				drawList->AddCircleFilled(ImVec2(cx - 2.0f, cy + 4.0f), 4.0f, IM_COL32(255, 255, 255, 255));
				drawList->AddLine(ImVec2(cx + 2.0f, cy + 4.0f), ImVec2(cx + 2.0f, cy - 8.0f), IM_COL32(255, 255, 255, 255), 2.0f);
				break;
			}
			case AssetType::Font: {
				drawList->AddRectFilled(min, max, IM_COL32(200, 120, 80, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				drawList->AddText(ImVec2(cx - 5.0f, cy - 7.0f), IM_COL32(255, 255, 255, 255), "Aa");
				break;
			}
			case AssetType::Script: {
				drawList->AddRectFilled(min, max, IM_COL32(70, 130, 180, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				drawList->AddText(ImVec2(cx - 7.0f, cy - 7.0f), IM_COL32(255, 255, 255, 255), "</>");
				break;
			}
			case AssetType::Scene: {
				drawList->AddRectFilled(min, max, IM_COL32(100, 180, 100, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				drawList->AddCircle(ImVec2(cx, cy), size * 0.15f, IM_COL32(255, 255, 255, 255), 0, 2.0f);
				break;
			}
			case AssetType::Prefab: {
				drawList->AddRectFilled(min, max, IM_COL32(70, 160, 180, 255), 3.0f);
				const float cx = (min.x + max.x) * 0.5f;
				const float cy = (min.y + max.y) * 0.5f;
				drawList->AddText(ImVec2(cx - 6.0f, cy - 7.0f), IM_COL32(255, 255, 255, 255), "Pf");
				break;
			}
			default: {
				// Generic file: white document outline
				drawList->AddRectFilled(min, max, IM_COL32(90, 90, 100, 255), 3.0f);
				const float foldSize = (max.x - min.x) * 0.25f;
				drawList->AddTriangleFilled(
					ImVec2(max.x - foldSize, min.y),
					ImVec2(max.x, min.y + foldSize),
					ImVec2(max.x - foldSize, min.y + foldSize),
					IM_COL32(120, 120, 130, 255)
				);
				break;
			}
		}
	}

} // namespace Funke
