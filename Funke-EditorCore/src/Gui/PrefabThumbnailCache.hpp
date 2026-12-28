#pragma once
#include "Gui/ThumbnailImage.hpp"
#include "Serialization/FileStamp.hpp"

#include <cstdint>
#include <list>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Funke {

	class Scene;
	struct ProjectPreviewChanges;

	// Asset-browser previews of .prefab files: the prefab is loaded into a detached scene, framed and rendered
	// into its own framebuffer. Until that render is done (fonts baked) the tile keeps its file icon.
	class PrefabThumbnailCache {
	public:
		static constexpr int k_Resolution = 256;
		static constexpr size_t k_MaxEntries = 64;

		explicit PrefabThumbnailCache(ThumbnailOutput output = ThumbnailOutput::TextureView);
		~PrefabThumbnailCache();

		PrefabThumbnailCache(const PrefabThumbnailCache&) = delete;
		PrefabThumbnailCache& operator=(const PrefabThumbnailCache&) = delete;

		// Top row first. Zero while loading or when the prefab draws nothing.
		uint64_t GetThumbnail(const std::string& absolutePath);

		// Once per frame before the tiles draw: renders at most one prefab, picked from last frame's requests.
		void Update();

		void Invalidate(const std::string& absolutePath);
		void MarkSourcesStale(const ProjectPreviewChanges& changes);
		// Re-renders every preview (e.g. a texture changed); old images stay up until their replacement is done.
		void MarkAllStale();
		void Clear();

	private:
		struct Entry {
			ThumbnailImage Preview;
			bool NeedsRender = true;
			std::vector<std::pair<uint64_t, uint32_t>> MeshRevisions;
			std::vector<uint64_t> PrefabAssets;
			std::vector<uint64_t> VisualAssets;
			bool UnknownVisuals = false;
			FileStamp Stamp;
			uint64_t LastStampCheckFrame = 0;
			// Entries drawn this frame are never evicted: ImGui still holds their texture view.
			uint64_t LastUsedFrame = 0;
			std::list<std::string>::iterator LruIt;
		};

		struct PendingRender;

		void StartRender(const std::string& absolutePath, Entry& entry);
		// Renders the pending scene once more and hands it to its entry once its fonts are in.
		void StepPendingRender();
		void EnforceCapacity();

		const ThumbnailOutput m_Output;
		std::unordered_map<std::string, Entry> m_Entries;
		std::list<std::string> m_LRU;
		std::vector<std::string> m_Requests;
		std::unique_ptr<PendingRender> m_Pending;
	};

}
