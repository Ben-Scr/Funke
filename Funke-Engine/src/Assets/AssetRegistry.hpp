#pragma once

#include "Assets/AssetKind.hpp"
#include "Assets/TextureMeta.hpp"
#include "Core/Export.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	// Project + built-in asset index: GUID <-> path, .meta sidecars, texture import settings.
	// All state lives in Funke-Engine.dll (AssetRegistry.cpp), so every module shares one registry.
	class FUNKE_API AssetRegistry {
	public:
		struct Record {
			uint64_t Id = 0;
			std::string Path;
			AssetKind Kind = AssetKind::Unknown;
			// See ResolvePath: until then the file counts as present without asking the disk.
			int64_t TrustedUntilMs = 0;
		};

		// Called by the application every frame. From then on ResolvePath checks a file at most four times a second;
		// tools without frames ask the disk on every call.
		static void NotifyFrame();
		static void NotifyFramesStopped();

		static constexpr std::string_view MetaExtension = ".meta";
		static constexpr std::string_view CorruptMetaExtension = ".meta.corrupt";

		static bool IsMetaFilePath(std::string_view path);
		static void MarkDirty();
		static bool IsDirty();
		static uint64_t GetChangeVersion();
		// Top-byte convention: 0xAB = hand-picked stable GUID (safe in defaults), 0xAA = path-hash GUID (changes on rename/move within FunkeAssets/).
		static void RegisterBuiltInAsset(const std::string& absolutePath, uint64_t guid, AssetKind kind);
		// FNV-1a 64 of the path relative to FunkeAssets root, lowercased + forward-slashed for cross-platform stability.
		static uint64_t ComputeBuiltInPathGuid(std::string relativeGenericPath);
		// Call AFTER RegisterBuiltInAsset so hand-picked GUIDs win over path-hash auto-registration.
		static void RegisterBuiltInDirectory(const std::string& absoluteRoot);
		static void Sync();
		static uint64_t GetRebuildCount();

		// Content-only edits keep path/GUID indexes and unrelated prefab templates valid.
		static bool RefreshAssetPathIncremental(const std::string& path, bool metadataChanged);
		// Reports the indexed ID for an existing file without creating metadata on a watcher miss.
		static bool RefreshAssetPathIncremental(const std::string& path, bool metadataChanged, uint64_t& assetId);
		// Standalone runtimes set this true: their Assets/ never changes on disk, so the registry
		// trusts a shipped manifest (skips the directory walk) and never re-scans on a resolve miss.
		// Editors leave it false so on-disk edits are detected. Set BEFORE the first Sync.
		static void SetAssetsImmutable(bool immutable);
		static uint64_t GetOrCreateAssetUUID(const std::string& path);
		// Registers one known project asset without forcing a full tree rebuild.
		// Editor importers use this after they have already walked/copied the
		// imported files, so UUID/meta creation can be spread across frames.
		static uint64_t ImportAssetPathIncremental(const std::string& path);
		// Recovery publishes existing metadata without rewriting GUIDs or import settings.
		static bool RestorePathsIncremental(const std::vector<std::string>& paths);
		static void ForgetAssetPathIncremental(const std::string& path);
		static uint64_t MoveAssetPathIncremental(const std::string& from, const std::string& to);
		static uint64_t GetGUID(const std::string& path);
		static std::string ResolvePath(uint64_t assetId);
		static AssetKind GetKind(uint64_t assetId);
		// GetKind without its recovery rescan for unknown ids: for speculative lookups (prefetch), where a
		// non-asset number must not trigger a full Assets/ walk.
		static AssetKind PeekKind(uint64_t assetId);
		static bool Exists(uint64_t assetId);
		static bool IsBuiltIn(uint64_t assetId);
		static size_t GetBuiltInCount();
		static bool IsTexture(uint64_t assetId);
		static bool IsAudio(uint64_t assetId);
		static bool IsFont(uint64_t assetId);
		static std::vector<Record> GetAssetsByKind(AssetKind kind);
		static std::vector<Record> FindAll(AssetKind kind, const std::string& pathPrefix = {});
		// Script FindAll immediately loads every match. Check groups of paths together.
		static std::vector<Record> FindAllForLoad(AssetKind kind, const std::string& pathPrefix);
		static std::string GetDisplayName(uint64_t assetId);
		static std::string GetMetaPath(const std::string& assetPath);
		static void DeleteCompanionMetadata(const std::string& assetPath);
		static bool MoveCompanionMetadata(const std::string& from, const std::string& to);
		static TextureMeta ReadTextureMeta(const std::string& assetPath);
		// Main thread, after ResolvePath. Only immutable projects can skip the second stamp check.
		static TextureMeta ReadTextureMetaForLoad(uint64_t assetId, const std::string& path);
		// Pass the .meta entry from the current directory walk only, never a saved listing.
		static TextureMeta ReadListedTextureMeta(const std::string& assetPath, const std::filesystem::directory_entry& sidecar);
		// Merge-write `import` and `sprites` blocks; preserves all other meta fields already on disk.
		static bool WriteTextureMeta(const std::string& assetPath, const TextureMeta& meta);
	};

}
