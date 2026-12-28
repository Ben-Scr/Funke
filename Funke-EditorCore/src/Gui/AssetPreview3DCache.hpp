#pragma once
#include "Gui/ThumbnailImage.hpp"
#include "Serialization/FileStamp.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {

	class Renderer3D;

	// Accumulate the whole watcher batch before touching either preview cache.
	struct ProjectPreviewChanges {
		bool Visual = false;
		bool Metadata = false;
		bool UnknownPrefab = false;
		bool Meshes = false;
		std::unordered_set<uint64_t> PrefabAssets;
		std::unordered_set<uint64_t> VisualAssets;

		bool HasVisualChanges() const { return Visual || Meshes || !VisualAssets.empty(); }
		bool HasPrefabChanges() const { return UnknownPrefab || !PrefabAssets.empty(); }

		bool AffectsPrefab(const std::vector<uint64_t>& sources) const {
			if (UnknownPrefab) return true;
			if (PrefabAssets.empty()) return false;
			if (sources.empty()) return true; // An unresolved link or a failed load.
			for (uint64_t id : sources) if (PrefabAssets.contains(id)) return true;
			return false;
		}

		bool Affects(const std::vector<uint64_t>& dependencies) const {
			for (uint64_t id : dependencies) if (VisualAssets.contains(id)) return true;
			return false;
		}

		void Include(std::string_view extension, bool meta, uint64_t asset = 0) {
			Metadata |= meta;
			if (asset && (extension == ".material" || extension == ".png" || extension == ".jpg"
				|| extension == ".jpeg" || extension == ".bmp" || extension == ".tga")) {
				VisualAssets.insert(asset);
				return;
			}
			if (extension == ".prefab") {
				if (asset) PrefabAssets.insert(asset);
				else UnknownPrefab = true;
				return;
			}
			if (extension == ".obj" || extension == ".mtl" || extension == ".fbx"
				|| extension == ".gltf" || extension == ".glb" || extension == ".bin") {
				Meshes = true;
				return;
			}
			Visual |= extension != ".wav" && extension != ".mp3" && extension != ".ogg"
				&& extension != ".flac" && extension != ".md";
		}
	};

	class AssetPreview3DCache {
	public:
		explicit AssetPreview3DCache(ThumbnailOutput output = ThumbnailOutput::TextureView);
		~AssetPreview3DCache();
		uint64_t GetThumbnail(const std::string& absolutePath);
		void Update();
		void Invalidate(const std::string& absolutePath);
		void MarkReloadedAssetsStale(const ProjectPreviewChanges& changes);
		void MarkAllStale();
		void Clear();

	private:
		struct Entry {
			ThumbnailImage Preview;
			FileStamp Stamp;
			uint64_t Model = 0;
			uint32_t ModelRevision = 0;
			uint64_t Shader = 0;
			std::vector<uint64_t> VisualAssets;
			std::vector<std::pair<std::string, FileStamp>> Dependencies;
			uint64_t LastUsedFrame = 0;
			uint64_t LastStampCheckFrame = 0;
			bool NeedsRender = true;
		};

		void Render(const std::string& path, Entry& entry);
		void EnforceCapacity();

		const ThumbnailOutput m_Output;
		std::unordered_map<std::string, Entry> m_Entries;
		std::vector<std::string> m_Requests;
		std::unique_ptr<Renderer3D> m_Renderer;
		uint32_t m_ShaderGeneration = 0;
		bool m_ReloadModels = false;
	};
}
