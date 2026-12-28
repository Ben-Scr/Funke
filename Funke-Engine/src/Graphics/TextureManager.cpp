#include "pch.hpp"
#include "Graphics/TextureManager.hpp"

#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Assets/TextureMeta.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif
#include "Core/Log.hpp"
#include "Graphics/TextureEntry.hpp"
#include "Graphics/TextureLoadKey.hpp"
#include "Graphics/SceneTextureReferences.hpp"
#include "Jobs/Job.hpp"
#include "Jobs/JobSystem.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Funke {

	std::array<std::string, 9> TextureManager::s_DefaultTextures{};
	std::vector<TextureEntry>  TextureManager::s_Textures;
	std::queue<uint16_t>       TextureManager::s_FreeIndices;
	bool                       TextureManager::s_IsInitialized = false;
	std::string                TextureManager::s_RootPath;

	namespace {
		struct ProviderEntry {
			uint32_t Token = 0;
			TextureManager::ReferenceProvider Provider;
		};
		std::vector<ProviderEntry> g_Providers;
		uint32_t g_NextProviderToken = 1;

		struct DestroyListenerEntry {
			uint32_t Token = 0;
			TextureManager::DestroyListener Listener;
		};
		std::vector<DestroyListenerEntry> g_DestroyListeners;
		uint32_t g_NextDestroyListenerToken = 1;

		void FireDestroyListeners(TextureHandle handle) {
			// Snapshot before iterating — listeners may remove themselves during the callback.
			if (g_DestroyListeners.empty()) return;
			std::vector<DestroyListenerEntry> snapshot = g_DestroyListeners;
			for (const auto& e : snapshot) {
				if (e.Listener) e.Listener(handle);
			}
		}

		std::array<TextureHandle, 9> g_DefaultHandles{};

		// (path, filter, wrapU, wrapV) → slot+1 reverse index; 0 = miss. Stores index+1 since 0 is a valid slot.
		std::unordered_map<std::uint64_t, std::uint32_t> g_PathIndex;

		// Runtime/procedural textures: synthetic UUID ↔ slot. The forward map
		// lets LoadTextureByUUID resolve a script-created texture without a
		// file path; the reverse map lets GetTextureAssetUUID hand back the
		// synthetic UUID so a SpriteRenderer that references it serializes /
		// resolves consistently. Synthetic UUIDs come from a high counter so
		// they're effectively disjoint from the AssetRegistry's random file
		// UUIDs (and the forward map is consulted first regardless).
		std::unordered_map<std::uint64_t, TextureHandle> g_RuntimeUuidToHandle;
		std::unordered_map<std::uint32_t, std::uint64_t> g_RuntimeIndexToUuid;
		std::uint64_t g_NextRuntimeUuid = 0xF000000000000000ULL;

		// (assetId, filter, wrapU, wrapV) → handle of an already-resolved file texture. Spares the
		// path resolve + .meta read/parse (sheet metas hold thousands of slices) on every repeat load.
		// Stale handles fail IsValid; sampler edits go through ApplyMetaSamplerToLoaded, which clears it.
		std::unordered_map<TextureLoadKey, TextureHandle, TextureLoadKeyHash> g_UuidLoadCache;

		// Pre-canonicalized key per slot; avoids N stat() syscalls per FileWatcher tick on hot-reload.
		std::vector<std::string> g_CanonicalKeys;

		// Decoded on a job worker by PrefetchByUUID; the map itself is main-thread only.
		struct PrefetchedImage {
			JobHandle Handle;
			std::unique_ptr<ImageData> Image;
			std::string CanonicalKey;
			uint64_t Bytes = 0;
		};
		std::unordered_map<std::string, std::shared_ptr<PrefetchedImage>> g_Prefetched;
		std::atomic<uint64_t> g_PrefetchedBytes{ 0 };
		// Above this many decoded bytes waiting for upload, further prefetches leave decoding to the loader.
		constexpr uint64_t k_MaxPrefetchedBytes = 1ull << 30;

		std::unique_ptr<ImageData> TakePrefetched(const std::string& path, std::string& canonicalKey) {
			const auto found = g_Prefetched.find(path);
			if (found == g_Prefetched.end()) return {};
			const std::shared_ptr<PrefetchedImage> entry = std::move(found->second);
			g_Prefetched.erase(found);
			// Work-steals while waiting, so the main thread decodes alongside the workers.
			Job::Wait(entry->Handle);
			g_PrefetchedBytes.fetch_sub(entry->Bytes, std::memory_order_relaxed);
			canonicalKey = std::move(entry->CanonicalKey);
			return std::move(entry->Image);
		}

		bool IsReloadableImagePath(const std::filesystem::path& path) {
			const std::string ext = StringHelper::ToLower(path.extension().string());
			return ext == ".png" || ext == ".jpg" || ext == ".jpeg"
				|| ext == ".bmp" || ext == ".tga" || ext == ".hdr";
		}

		std::string CanonicalPathKey(const std::string& path) {
			std::error_code ec;
			std::filesystem::path canonical = std::filesystem::weakly_canonical(path, ec);
			if (ec) {
				canonical = std::filesystem::absolute(path, ec);
				if (ec) {
					canonical = path;
				}
			}
			return canonical.lexically_normal().make_preferred().string();
		}

		// FNV-1a 64-bit over the path string then mixed with the sampler
		// state. Keeps the lookup key stable across the lifetime of a slot
		// (the path string doesn't move once stored).
		std::uint64_t HashLookupKey(std::string_view path,
			Filter filter,
			Wrap u,
			Wrap v)
		{
			std::uint64_t h = 0xcbf29ce484222325ULL;
			for (char c : path) {
				h ^= static_cast<std::uint8_t>(c);
				h *= 0x100000001b3ULL;
			}
			h ^= static_cast<std::uint64_t>(filter) << 1;
			h ^= static_cast<std::uint64_t>(u) << 16;
			h ^= static_cast<std::uint64_t>(v) << 32;
			h *= 0x100000001b3ULL;
			return h;
		}

		void EnsureCanonicalKeyCapacity(std::size_t slotCount) {
			if (g_CanonicalKeys.size() < slotCount) {
				g_CanonicalKeys.resize(slotCount);
			}
		}
	}

	void TextureManager::Initialize() {
		if (s_IsInitialized) return;
		TextureUploadBatch uploadBatch;
		s_Textures.clear();
		while (!s_FreeIndices.empty()) s_FreeIndices.pop();
		s_Textures.reserve(64);
		g_PathIndex.clear();
		g_PathIndex.reserve(64);
		g_CanonicalKeys.clear();
		g_CanonicalKeys.reserve(64);
		g_DefaultHandles.fill(TextureHandle{});
		s_IsInitialized = true;
		LoadDefaultTextures();
	}

	void TextureManager::Shutdown() {
		ClearPrefetched();
		UnloadAll(true);
		s_Textures.clear();
		while (!s_FreeIndices.empty()) s_FreeIndices.pop();
		g_Providers.clear();
		g_DestroyListeners.clear();
		g_PathIndex.clear();
		g_CanonicalKeys.clear();
		g_RuntimeUuidToHandle.clear();
		g_RuntimeIndexToUuid.clear();
		g_UuidLoadCache.clear();
		s_IsInitialized = false;
	}

	TextureHandle TextureManager::LoadTexture(const std::string_view& path,
		Filter filter, Wrap u, Wrap v)
	{
		if (!s_IsInitialized || path.empty()) return TextureHandle{};
		const std::string pathStr(path);

		// Filter::Default is a renderer-component sentinel ("use the texture's own
		// filter"), not a real sampler value — resolve it here so the slot key and
		// sampler stay concrete. (.meta still wins upstream in LoadTextureByUUID.)
		// The no-meta default is Point: it keeps pixel art crisp and matches what an
		// original entity renders, so a duplicate — which re-resolves Default here —
		// keys onto the same Point slot instead of a separate Bilinear one.
		if (filter == Filter::Default) filter = Filter::Point;

		TextureHandle existing = FindTextureByPath(pathStr, filter, u, v);
		// IsValid already rejects the {0xFFFF,0} miss handle (index out of range), so
		// the prior index/generation precheck was wrong: it skipped the legitimate
		// slot-0/generation-0 texture (the first one ever loaded), duplicating it.
		if (IsValid(existing)) return existing;

		std::string canonicalKey;
		auto image = TakePrefetched(pathStr, canonicalKey);
		if (!image) image = Texture2D::DecodeFileToCpu(pathStr.c_str(), false);
		if (!image) {
			FNK_CORE_WARN_TAG("TextureManager", "Failed to decode texture: {}", pathStr);
			return TextureHandle{};
		}
		return UploadImage(pathStr, *image, filter, u, v, std::move(canonicalKey));
	}

	TextureHandle TextureManager::LoadTextureFromImage(const std::string& path, const ImageData& image,
		Filter filter, Wrap u, Wrap v)
	{
		return UploadImage(path, image, filter, u, v, {});
	}

	TextureHandle TextureManager::UploadImage(const std::string& path, const ImageData& image,
		Filter filter, Wrap u, Wrap v, std::string canonicalKey)
	{
		if (!s_IsInitialized || path.empty()) return TextureHandle{};
		if (filter == Filter::Default) filter = Filter::Point;
		const TextureHandle existing = FindTextureByPath(path, filter, u, v);
		if (IsValid(existing)) return existing;

		uint16_t idx;
		if (!s_FreeIndices.empty()) {
			idx = s_FreeIndices.front();
			s_FreeIndices.pop();
		}
		else {
			// TextureHandle::index is uint16_t — refuse rather than truncate and corrupt a live slot.
			if (s_Textures.size() >= 0xFFFFu) {
				FNK_CORE_ERROR_TAG("TextureManager", "Texture slot capacity exceeded (>= 65535); cannot load '{}'", path);
				return TextureHandle{};
			}
			idx = static_cast<uint16_t>(s_Textures.size());
			s_Textures.emplace_back();
		}
		TextureEntry& slot = s_Textures[idx];
		// Decoded manager textures retain the top-left WebGPU pixel origin.
		if (!slot.Texture.LoadFromImage(image, path, true, false, false))
		{
			s_FreeIndices.push(idx);
			return TextureHandle{};
		}
		slot.Texture.SetSampler(filter, u, v);
		slot.Name = path;
		slot.SamplerFilter = filter;
		slot.WrapU = u;
		slot.WrapV = v;
		slot.IsValid = true;
		g_PathIndex[HashLookupKey(path, filter, u, v)] =
			static_cast<std::uint32_t>(idx) + 1u;
		EnsureCanonicalKeyCapacity(s_Textures.size());
		g_CanonicalKeys[idx] = canonicalKey.empty() ? CanonicalPathKey(path) : std::move(canonicalKey);
		return TextureHandle{ idx, slot.Generation };
	}

	TextureHandle TextureManager::PublishUploadedTexture(const std::string& path, Texture2D&& texture) {
		if (!s_IsInitialized || path.empty() || !texture.IsUploadComplete()) return {};
		const auto filter = texture.GetFilter();
		const auto u = texture.GetWrapU(), v = texture.GetWrapV();
		const auto existing = FindTextureByPath(path, filter, u, v);
		if (IsValid(existing)) return existing;
		uint16_t idx;
		if (!s_FreeIndices.empty()) {
			idx = s_FreeIndices.front();
			s_FreeIndices.pop();
		}
		else {
			// TextureHandle::index is uint16_t — refuse rather than truncate and corrupt a live slot.
			if (s_Textures.size() >= 0xFFFFu) {
				FNK_CORE_ERROR_TAG("TextureManager", "Texture slot capacity exceeded (>= 65535); cannot load '{}'", path);
				return TextureHandle{};
			}
			idx = static_cast<uint16_t>(s_Textures.size());
			s_Textures.emplace_back();
		}
		TextureEntry& slot = s_Textures[idx];
		texture.m_SourcePath = path;
		slot.Texture = std::move(texture);
		slot.Name = path;
		slot.SamplerFilter = filter;
		slot.WrapU = u;
		slot.WrapV = v;
		slot.IsValid = true;
		g_PathIndex[HashLookupKey(path, filter, u, v)] =
			static_cast<std::uint32_t>(idx) + 1u;
		EnsureCanonicalKeyCapacity(s_Textures.size());
		g_CanonicalKeys[idx] = CanonicalPathKey(path);
		return TextureHandle{ idx, slot.Generation };
	}

	TextureHandle TextureManager::LoadTextureByUUID(uint64_t assetId,
		Filter filter, Wrap u, Wrap v)
	{
		if (!s_IsInitialized || assetId == 0) return TextureHandle{};

		// Runtime texture: no file, resolve straight to its live slot.
		if (auto rt = g_RuntimeUuidToHandle.find(assetId); rt != g_RuntimeUuidToHandle.end()) {
			if (IsValid(rt->second)) return rt->second;
			g_RuntimeUuidToHandle.erase(rt);  // slot was freed out from under us
			return TextureHandle{};
		}

		// ResolvePath self-recovers once on a miss (a single bounded rescan, then caches the
		// miss in s_KnownMissingIds). Don't MarkDirty()+Sync() here: MarkDirty clears that
		// negative cache, so a dangling GUID would force a full O(N) Assets/ rescan ×3, and
		// re-arm every other missing GUID to rescan too.
		const TextureLoadKey cacheKey{ assetId, filter, u, v };
		if (auto cached = g_UuidLoadCache.find(cacheKey); cached != g_UuidLoadCache.end()) {
			if (IsValid(cached->second)) return cached->second;
			g_UuidLoadCache.erase(cached);
		}

		const std::string path = AssetRegistry::ResolvePath(assetId);
		if (path.empty()) return TextureHandle{};

		const TextureMeta meta = AssetRegistry::ReadTextureMetaForLoad(assetId, path);
		if (meta.HasImportBlock) {
			filter = meta.Import.FilterMode;
			u      = meta.Import.WrapU;
			v      = meta.Import.WrapV;
		}
		const TextureHandle handle = LoadTexture(path, filter, u, v);
		if (IsValid(handle)) g_UuidLoadCache[cacheKey] = handle;
		return handle;
	}

	size_t TextureManager::PrefetchByUUID(const std::vector<uint64_t>& assetIds) {
		if (!s_IsInitialized || !JobSystem::IsInitialized() || JobSystem::GetWorkerCount() <= 0) return 0;
		std::unordered_set<uint64_t> loaded;
		for (const auto& [key, handle] : g_UuidLoadCache) if (IsValid(handle)) loaded.insert(key.AssetId);
		size_t scheduled = 0;
		std::unordered_set<uint64_t> seen;
		for (const uint64_t id : assetIds) {
			if (id == 0 || !seen.insert(id).second || loaded.contains(id) || g_RuntimeUuidToHandle.contains(id)) continue;
			if (AssetRegistry::PeekKind(id) != AssetKind::Texture) continue;
			std::string path = AssetRegistry::ResolvePath(id);
			if (path.empty() || g_Prefetched.contains(path) || IsValid(FindTextureByPath(path))) continue;
			auto entry = std::make_shared<PrefetchedImage>();
			entry->Handle = Job::Schedule([entry, path] {
				// Warms the .meta cache LoadTextureByUUID reads next; it is mutex-guarded.
				(void)AssetRegistry::ReadTextureMeta(path);
				auto image = Texture2D::DecodeFileToCpu(path.c_str(), false);
				if (!image) return;
				const uint64_t bytes = static_cast<uint64_t>(std::max(image->Width, 0)) * static_cast<uint64_t>(std::max(image->Height, 0)) * 4u;
				if (g_PrefetchedBytes.fetch_add(bytes, std::memory_order_relaxed) + bytes > k_MaxPrefetchedBytes) {
					g_PrefetchedBytes.fetch_sub(bytes, std::memory_order_relaxed);
					return;
				}
				entry->Bytes = bytes;
				entry->Image = std::move(image);
				// Resolve the hot-reload key alongside the decoded file. Job::Wait
				// publishes both to the main thread before the slot becomes visible.
				entry->CanonicalKey = CanonicalPathKey(path);
			});
			g_Prefetched.emplace(std::move(path), std::move(entry));
			++scheduled;
		}
		return scheduled;
	}

	void TextureManager::ClearPrefetched() {
		for (auto& [path, entry] : g_Prefetched) {
			Job::Wait(entry->Handle);
			g_PrefetchedBytes.fetch_sub(entry->Bytes, std::memory_order_relaxed);
		}
		g_Prefetched.clear();
	}

	size_t TextureManager::ApplyMetaSamplerToLoaded(const std::string& path) {
		if (!s_IsInitialized || path.empty()) return 0;
		// The meta may have gained or changed its import block; cached UUID loads resolved the old one.
		g_UuidLoadCache.clear();
		const TextureMeta meta = AssetRegistry::ReadTextureMeta(path);
		if (!meta.HasImportBlock) return 0;

		const std::string targetKey = CanonicalPathKey(path);
		size_t count = 0;
		const std::size_t end = std::min<std::size_t>(s_Textures.size(), g_CanonicalKeys.size());
		for (size_t i = 0; i < end; ++i) {
			TextureEntry& slot = s_Textures[i];
			if (!slot.IsValid || slot.Name.empty()) continue;
			if (g_CanonicalKeys[i] != targetKey) continue;
			if (slot.SamplerFilter == meta.Import.FilterMode
				&& slot.WrapU == meta.Import.WrapU
				&& slot.WrapV == meta.Import.WrapV)
			{
				// Already aligned with the meta — no GPU sampler rebuild,
				// no index re-key, no count bump (the editor doesn't need
				// to know "0 changed" vs "0 matched").
				continue;
			}

			// Hash bakes sampler: must re-key so LoadTexture(path, oldFilter) doesn't find this slot with the new sampler.
			g_PathIndex.erase(HashLookupKey(slot.Name, slot.SamplerFilter, slot.WrapU, slot.WrapV));

			slot.SamplerFilter = meta.Import.FilterMode;
			slot.WrapU         = meta.Import.WrapU;
			slot.WrapV         = meta.Import.WrapV;
			slot.Texture.SetSampler(meta.Import.FilterMode, meta.Import.WrapU, meta.Import.WrapV);

			g_PathIndex[HashLookupKey(slot.Name, slot.SamplerFilter, slot.WrapU, slot.WrapV)] =
				static_cast<std::uint32_t>(i) + 1u;
			++count;
		}
		return count;
	}

	TextureHandle TextureManager::GetDefaultTexture(DefaultTexture type) {
		const size_t idx = static_cast<size_t>(type);
		if (idx >= g_DefaultHandles.size()) return TextureHandle{};
		return g_DefaultHandles[idx];
	}

	void TextureManager::UnloadTexture(TextureHandle handle) {
		if (!IsValid(handle)) return;
		// Fire listeners BEFORE we tear the slot down so subscribers (e.g.
		// Renderer2D's bind-group cache) can still resolve handle -> Texture2D
		// to capture the soon-to-be-stale GPU pool ID.
		FireDestroyListeners(handle);
		TextureEntry& slot = s_Textures[handle.index];
		// MUST erase before clearing slot.Name — the hash key is derived from it.
		g_PathIndex.erase(HashLookupKey(slot.Name, slot.SamplerFilter, slot.WrapU, slot.WrapV));
		if (handle.index < g_CanonicalKeys.size()) {
			g_CanonicalKeys[handle.index].clear();
		}
		// Drop the runtime-uuid mapping too, or a file texture reusing this slot reports the stale synthetic UUID.
		if (auto runtimeIt = g_RuntimeIndexToUuid.find(handle.index); runtimeIt != g_RuntimeIndexToUuid.end()) {
			g_RuntimeUuidToHandle.erase(runtimeIt->second);
			g_RuntimeIndexToUuid.erase(runtimeIt);
		}
		slot.Texture.Destroy();
		slot.Name.clear();
		slot.IsValid = false;
		++slot.Generation;
		s_FreeIndices.push(handle.index);
	}

	TextureHandle TextureManager::GetTextureHandle(const std::string& name,
		Filter filter, Wrap u, Wrap v)
	{
		return FindTextureByPath(name, filter, u, v);
	}

	TextureHandle TextureManager::GetTextureHandle(const std::string& name) {
		return FindTextureByPath(name);
	}

	Texture2D* TextureManager::GetTexture(TextureHandle handle) {
		if (!IsValid(handle)) return nullptr;
		return &s_Textures[handle.index].Texture;
	}

	bool TextureManager::ReloadTexture(TextureHandle handle) {
		if (!IsValid(handle)) return false;

		TextureEntry& slot = s_Textures[handle.index];
		if (slot.Name.empty() || !std::filesystem::exists(slot.Name) || !IsReloadableImagePath(slot.Name)) {
			return false;
		}

		Texture2D reloaded;
		if (!reloaded.Load(slot.Name.c_str(), /*generateMipmaps=*/true,
			/*srgb=*/false, /*flipVertical=*/false))
		{
			FNK_CORE_WARN_TAG("TextureManager", "Hot reload failed for texture: {}", slot.Name);
			return false;
		}

		reloaded.SetSampler(slot.SamplerFilter, slot.WrapU, slot.WrapV);
		// MUST fire before move-assign destroys the old GPU resource; bind-group cache needs the old pool ID.
		FireDestroyListeners(handle);
		slot.Texture = std::move(reloaded);
		FNK_CORE_INFO_TAG("TextureManager", "Reloaded texture: {}", slot.Name);
		return true;
	}

	size_t TextureManager::ReloadTexturePath(const std::string& path) {
		if (!s_IsInitialized || path.empty()) return 0;
		const std::string targetKey = CanonicalPathKey(path);
		size_t count = 0;
		const std::size_t end = std::min<std::size_t>(s_Textures.size(), g_CanonicalKeys.size());
		for (size_t i = 0; i < end; ++i) {
			const TextureEntry& slot = s_Textures[i];
			if (!slot.IsValid || slot.Name.empty()) continue;
			if (g_CanonicalKeys[i] == targetKey) {
				if (ReloadTexture(TextureHandle{ static_cast<uint16_t>(i), slot.Generation })) {
					++count;
				}
			}
		}
		return count;
	}

	size_t TextureManager::ReloadTexturesFromDisk() {
		if (!s_IsInitialized) return 0;
		size_t count = 0;
		for (size_t i = 0; i < s_Textures.size(); ++i) {
			const TextureEntry& slot = s_Textures[i];
			if (!slot.IsValid || slot.Name.empty() || !IsReloadableImagePath(slot.Name)) {
				continue;
			}
			if (ReloadTexture(TextureHandle{ static_cast<uint16_t>(i), slot.Generation })) {
				++count;
			}
		}
		return count;
	}

	std::vector<TextureHandle> TextureManager::GetLoadedHandles() {
		std::vector<TextureHandle> out;
		out.reserve(s_Textures.size());
		for (size_t i = 0; i < s_Textures.size(); ++i) {
			if (s_Textures[i].IsValid) {
				out.push_back(TextureHandle{ static_cast<uint16_t>(i), s_Textures[i].Generation });
			}
		}
		return out;
	}

	void TextureManager::UnloadAll(bool /*defaultTextures*/) {
		AssetLoader::Invalidate(AssetKind::Texture);
		for (size_t i = 0; i < s_Textures.size(); ++i) {
			TextureEntry& slot = s_Textures[i];
			if (slot.IsValid) {
				// MUST fire before invalidating so listeners can still resolve handle→GPU pool ID.
				FireDestroyListeners(TextureHandle{ static_cast<uint16_t>(i), slot.Generation });
				slot.Texture.Destroy();
				slot.Name.clear();
				slot.IsValid = false;
				++slot.Generation;
				s_FreeIndices.push(static_cast<uint16_t>(i));
			}
		}
		g_PathIndex.clear();
		g_UuidLoadCache.clear();
		for (std::string& key : g_CanonicalKeys) {
			key.clear();
		}
		g_RuntimeUuidToHandle.clear();
		g_RuntimeIndexToUuid.clear();
	}

	uint64_t TextureManager::GetTextureAssetUUID(TextureHandle handle) {
		if (!IsValid(handle)) return 0;
		// Runtime texture: hand back its synthetic UUID (no file path to hash).
		if (auto it = g_RuntimeIndexToUuid.find(handle.index); it != g_RuntimeIndexToUuid.end()) {
			return it->second;
		}
		return AssetRegistry::GetOrCreateAssetUUID(s_Textures[handle.index].Name);
	}

	bool TextureManager::IsRuntimeTextureUUID(uint64_t uuid) {
		return g_RuntimeUuidToHandle.find(uuid) != g_RuntimeUuidToHandle.end();
	}

	size_t TextureManager::GetRuntimeTextureCount() { return g_RuntimeUuidToHandle.size(); }

	uint64_t TextureManager::CreateRuntimeTexture(int width, int height, const uint8_t* rgba,
		Filter filter, Wrap u, Wrap v)
	{
		if (!s_IsInitialized || width <= 0 || height <= 0 || rgba == nullptr) return 0;

		uint16_t idx;
		if (!s_FreeIndices.empty()) {
			idx = s_FreeIndices.front();
			s_FreeIndices.pop();
		}
		else {
			// TextureHandle::index is uint16_t — refuse rather than truncate and corrupt a live slot.
			if (s_Textures.size() >= 0xFFFFu) {
				FNK_CORE_ERROR_TAG("TextureManager", "Texture slot capacity exceeded (>= 65535); cannot create runtime texture");
				return 0;
			}
			idx = static_cast<uint16_t>(s_Textures.size());
			s_Textures.emplace_back();
		}
		TextureEntry& slot = s_Textures[idx];
		if (!slot.Texture.CreateFromPixels(width, height, rgba, filter, u, v)) {
			s_FreeIndices.push(idx);
			return 0;
		}
		slot.IsValid = true;
		const TextureHandle handle{ idx, slot.Generation };
		const uint64_t uuid = g_NextRuntimeUuid++;
		try {
			slot.Name = "<runtime>";
			slot.SamplerFilter = filter;
			slot.WrapU = u;
			slot.WrapV = v;
			EnsureCanonicalKeyCapacity(s_Textures.size());
			g_CanonicalKeys[idx].clear();
			g_RuntimeUuidToHandle.emplace(uuid, handle);
			g_RuntimeIndexToUuid.emplace(idx, uuid);
		}
		catch (...) {
			g_RuntimeUuidToHandle.erase(uuid);
			g_RuntimeIndexToUuid.erase(idx);
			UnloadTexture(handle);
			throw;
		}
		return uuid;
	}

	bool TextureManager::UpdateRuntimeTexture(uint64_t runtimeUuid, const uint8_t* rgba, size_t byteCount) {
		if (!s_IsInitialized) return false;
		auto it = g_RuntimeUuidToHandle.find(runtimeUuid);
		if (it == g_RuntimeUuidToHandle.end() || !IsValid(it->second)) return false;
		return s_Textures[it->second.index].Texture.UploadPixels(rgba, byteCount);
	}

	void TextureManager::DestroyRuntimeTexture(uint64_t runtimeUuid) {
		if (!s_IsInitialized) return;
		auto it = g_RuntimeUuidToHandle.find(runtimeUuid);
		if (it == g_RuntimeUuidToHandle.end()) return;
		const TextureHandle handle = it->second;
		g_RuntimeIndexToUuid.erase(handle.index);
		g_RuntimeUuidToHandle.erase(it);
		UnloadTexture(handle);
	}

	TextureHandle TextureManager::GetRuntimeTextureHandle(uint64_t runtimeUuid) {
		if (!s_IsInitialized) return {};
		auto it = g_RuntimeUuidToHandle.find(runtimeUuid);
		return it != g_RuntimeUuidToHandle.end() && IsValid(it->second) ? it->second : TextureHandle{};
	}

	bool TextureManager::ResizeRuntimeTexture(uint64_t runtimeUuid, int width, int height) {
		const TextureHandle old = GetRuntimeTextureHandle(runtimeUuid);
		if (!old.IsValid() || width <= 0 || height <= 0) return false;
		const Texture2D& current = s_Textures[old.index].Texture;
		if (static_cast<int>(current.GetWidth()) == width && static_cast<int>(current.GetHeight()) == height) return true;
		// Copied before CreateRuntimeTexture can grow s_Textures.
		const Filter filter = s_Textures[old.index].SamplerFilter;
		const Wrap u = s_Textures[old.index].WrapU, v = s_Textures[old.index].WrapV;
		const std::vector<uint8_t> cleared(static_cast<size_t>(width) * height * 4u, 0);
		const uint64_t fresh = CreateRuntimeTexture(width, height, cleared.data(), filter, u, v);
		if (!fresh) return false;
		const TextureHandle handle = g_RuntimeUuidToHandle.at(fresh);
		g_RuntimeUuidToHandle.erase(fresh);
		g_RuntimeIndexToUuid.erase(old.index);
		g_RuntimeIndexToUuid[handle.index] = runtimeUuid;
		g_RuntimeUuidToHandle[runtimeUuid] = handle;
		UnloadTexture(old);
		return true;
	}

	size_t TextureManager::PurgeUnreferenced() {
		if (!s_IsInitialized) return 0;

		std::unordered_set<TextureHandle> referenced;
		referenced.reserve(s_Textures.size());
		const auto emit = [&referenced](TextureHandle handle) {
			if (TextureManager::IsValid(handle)) {
				referenced.insert(handle);
			}
		};

		for (TextureHandle handle : g_DefaultHandles) {
			emit(handle);
		}

		std::unordered_set<uint64_t> indirectTextures;
		SceneManager::ForeachLoadedScene([&](Scene& scene) {
			entt::registry& registry = scene.GetRegistry();
			CollectIndirectSceneTextureReferences(scene, [&](uint64_t guid) { indirectTextures.insert(guid); });

#if FUNKE_WITH_2D
			auto sprites = registry.view<SpriteRendererComponent>();
			for (EntityHandle entity : sprites) {
				emit(sprites.get<SpriteRendererComponent>(entity).TextureHandle);
			}
#endif

			auto images = registry.view<ImageComponent>();
			for (EntityHandle entity : images) {
				emit(images.get<ImageComponent>(entity).TextureHandle);
			}

#if FUNKE_WITH_2D
			auto particles = registry.view<ParticleSystem2DComponent>();
			for (EntityHandle entity : particles) {
				emit(particles.get<ParticleSystem2DComponent>(entity).GetTextureHandle());
			}
#endif
		});
		if (!indirectTextures.empty()) {
			for (size_t i = 0; i < s_Textures.size(); ++i) {
				const TextureHandle handle{ static_cast<uint16_t>(i), s_Textures[i].Generation };
				if (IsValid(handle) && indirectTextures.contains(GetTextureAssetUUID(handle))) emit(handle);
			}
		}

		const std::vector<ProviderEntry> providers = g_Providers;
		for (const ProviderEntry& provider : providers) {
			if (provider.Provider) {
				provider.Provider(emit);
			}
		}

		const bool checkRetention = AssetLoader::HasRetainedAssets();
		std::vector<TextureHandle> toFree;
		toFree.reserve(s_Textures.size());
		for (size_t i = 0; i < s_Textures.size(); ++i) {
			const TextureEntry& slot = s_Textures[i];
			if (!slot.IsValid) continue;
			// Runtime textures are owned by script Texture objects and freed via DestroyRuntimeTexture;
			// no provider sees script-held references, so purging them would pull them out from under scripts.
			if (g_RuntimeIndexToUuid.contains(static_cast<uint32_t>(i))) continue;
			TextureHandle handle{ static_cast<uint16_t>(i), slot.Generation };
			if (referenced.contains(handle)) continue;
			if (checkRetention && AssetLoader::IsAssetRetained(GetTextureAssetUUID(handle))) continue;
			toFree.push_back(handle);
		}

		for (TextureHandle handle : toFree) {
			UnloadTexture(handle);
		}

		FNK_CORE_INFO_TAG("TextureManager", "Purged {} unreferenced texture entries", toFree.size());
		return toFree.size();
	}

	size_t TextureManager::ResolveMissingSceneTextures() {
		if (!s_IsInitialized) return 0;

		size_t resolved = 0;
		SceneManager::ForeachLoadedScene([&resolved](Scene& scene) {
			entt::registry& registry = scene.GetRegistry();

#if FUNKE_WITH_2D
			for (auto [entity, sprite] : registry.view<SpriteRendererComponent>().each()) {
				const uint64_t assetId = static_cast<uint64_t>(sprite.TextureAssetId);
				if (assetId == 0 || IsValid(sprite.TextureHandle)) continue;
				const TextureHandle handle = LoadTextureByUUID(assetId, sprite.FilterMode);
				if (!IsValid(handle)) continue;
				sprite.TextureHandle = handle;
				++resolved;
			}
#endif

			for (auto [entity, image] : registry.view<ImageComponent>().each()) {
				const uint64_t assetId = static_cast<uint64_t>(image.TextureAssetId);
				if (assetId == 0 || IsValid(image.TextureHandle)) continue;
				const TextureHandle handle = LoadTextureByUUID(assetId, image.FilterMode);
				if (!IsValid(handle)) continue;
				image.TextureHandle = handle;
				++resolved;
			}
		});

		if (resolved > 0) {
			FNK_CORE_INFO_TAG("TextureManager", "Resolved {} sprite/image texture(s) that had failed to load", resolved);
		}
		return resolved;
	}

	uint32_t TextureManager::AddReferenceProvider(ReferenceProvider provider) {
		if (!provider) return 0;
		const uint32_t token = g_NextProviderToken++;
		g_Providers.push_back({ token, std::move(provider) });
		return token;
	}

	void TextureManager::RemoveReferenceProvider(uint32_t token) {
		auto it = std::remove_if(g_Providers.begin(), g_Providers.end(),
			[token](const ProviderEntry& e) { return e.Token == token; });
		g_Providers.erase(it, g_Providers.end());
	}

	uint32_t TextureManager::AddDestroyListener(DestroyListener listener) {
		if (!listener) return 0;
		const uint32_t token = g_NextDestroyListenerToken++;
		g_DestroyListeners.push_back({ token, std::move(listener) });
		return token;
	}

	void TextureManager::RemoveDestroyListener(uint32_t token) {
		auto it = std::remove_if(g_DestroyListeners.begin(), g_DestroyListeners.end(),
			[token](const DestroyListenerEntry& e) { return e.Token == token; });
		g_DestroyListeners.erase(it, g_DestroyListeners.end());
	}

	std::size_t TextureManager::GetTotalTextureMemoryBytes() {
		std::size_t total = 0;
		for (const TextureEntry& e : s_Textures) {
			if (!e.IsValid) continue;
			const std::size_t w = static_cast<std::size_t>(e.Texture.GetWidth());
			const std::size_t h = static_cast<std::size_t>(e.Texture.GetHeight());
			total += w * h * 4u; // RGBA8 estimate, same as OpenGL impl.
		}
		return total;
	}

	TextureHandle TextureManager::FindTextureByPath(const std::string& path,
		Filter filter, Wrap u, Wrap v)
	{
		auto it = g_PathIndex.find(HashLookupKey(path, filter, u, v));
		if (it == g_PathIndex.end() || it->second == 0u) {
			return TextureHandle{};
		}
		const std::uint32_t slotIdx = it->second - 1u;
		if (slotIdx >= s_Textures.size()) {
			return TextureHandle{};
		}
		const TextureEntry& e = s_Textures[slotIdx];
		// Defensive verify against hash collision — exceedingly rare with
		// FNV-1a but cheap to confirm before handing back a handle.
		if (!e.IsValid || e.Name != path
			|| e.SamplerFilter != filter
			|| e.WrapU != u || e.WrapV != v)
		{
			return TextureHandle{};
		}
		return TextureHandle{ static_cast<uint16_t>(slotIdx), e.Generation };
	}

	TextureHandle TextureManager::FindTextureByPath(const std::string& path) {
		for (size_t i = 0; i < s_Textures.size(); ++i) {
			const TextureEntry& e = s_Textures[i];
			if (e.IsValid && e.Name == path) {
				return TextureHandle{ static_cast<uint16_t>(i), e.Generation };
			}
		}
		return TextureHandle{};
	}

	void TextureManager::LoadDefaultTextures() {
		// Order MUST match DefaultTexture enum declaration — indexed by underlying byte into g_DefaultHandles.
		static constexpr const char* k_DefaultPaths[9] = {
			"Textures/Default/Square.png",            // Square
			"Textures/Default/Pixel.png",             // Pixel
			"Textures/Default/Circle.png",            // Circle (case-sensitive on Web/Linux)
			"Textures/Default/Capsule.png",           // Capsule
			"Textures/Default/IsometricDiamond.png",  // IsometricDiamond
			"Textures/Default/HexagonFlatTop.png",    // HexagonFlatTop
			"Textures/Default/HexagonPointedTop.png", // HexagonPointedTop
			"Textures/Default/9Sliced.png",           // _9Sliced
			"Textures/Default/Invisible.png",         // Invisible
		};

		const std::string assetsRoot = Path::ResolveFunkeAssets("");
		if (assetsRoot.empty()) {
			FNK_CORE_WARN_TAG("TextureManager",
				"FunkeAssets root not resolved — default textures unavailable; "
				"sprites/UI without explicit textures will render invisible.");
			return;
		}

		for (size_t i = 0; i < g_DefaultHandles.size(); ++i) {
			const std::string fullPath = Path::Combine(assetsRoot, k_DefaultPaths[i]);
			if (!File::Exists(fullPath)) {
				FNK_CORE_WARN_TAG("TextureManager",
					"Default texture missing: {} — sprites/UI relying on this fallback will be invisible.",
					fullPath);
				continue;
			}
			TextureHandle h = LoadTexture(fullPath, Filter::Bilinear, Wrap::Repeat, Wrap::Repeat);
			if (!IsValid(h)) {
				FNK_CORE_WARN_TAG("TextureManager",
					"Default texture failed to load: {}", fullPath);
				continue;
			}
			g_DefaultHandles[i] = h;
			s_DefaultTextures[i] = fullPath;
		}

		FNK_CORE_INFO_TAG("TextureManager",
			"Loaded default textures from {}", assetsRoot);
	}

} // namespace Funke

namespace Funke {
    size_t TextureManager::GetLoadedCount() {
        size_t count = 0;
        for (const auto& entry : s_Textures) if (entry.IsValid) ++count;
        return count;
    }
}
