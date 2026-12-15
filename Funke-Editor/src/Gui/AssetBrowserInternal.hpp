#pragma once

#include "Core/PlatformDetection.hpp"
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace Funke {
#ifdef FNK_PLATFORM_WINDOWS
	void JoinAllShellLaunchThreads();
#endif

	namespace AssetBrowserInternal {
		inline constexpr float k_FolderTreeSplitterWidth = 6.0f;

		inline float FolderTreeWidth(float availableWidth, float fontSize, float preferredWidth) {
			const float minTreeWidth = 10.5f * fontSize;
			const float minContentWidth = 17.0f * fontSize;
			const float maxTreeWidth = availableWidth - k_FolderTreeSplitterWidth - minContentWidth;
			if (maxTreeWidth < minTreeWidth) return 0.0f;
			return std::clamp(preferredWidth, minTreeWidth, maxTreeWidth);
		}

		struct TileRange {
			int Begin;
			int End;
		};

		// Keep adjacent rows for fractional cell boundaries. Exact hit tests still exclude padding.
		inline TileRange CandidateTiles(float minY, float maxY, float rowHeight, int columns, int tileCount) {
			const auto row = [&](float y) {
				return static_cast<int>(std::clamp(y / rowHeight, 0.0f, static_cast<float>(tileCount / columns)));
			};
			return { std::max(0, row(minY) - 1) * columns, std::min(tileCount, (row(maxY) + 2) * columns) };
		}

		std::string MakeFolderTreeKey(const std::string& path);
		bool IsFolderTreeAncestor(const std::string& ancestorKey, const std::string& key);

		bool IsNativeScriptSourceExtension(std::string extension);
		std::filesystem::path GetNativeSourceDirectory(bool ensureProjectFiles = false);
		std::filesystem::path ResolveNativeScriptMirrorPath(const std::string& path, bool ensureProjectFiles = false);
		std::string FormatDuplicateAssetName(const std::string& baseName, int index);
		std::string NormalizeSceneStem(std::string stem);
		bool SceneStemExists(const std::string& stem, const std::filesystem::path& excludedPath = {}, bool* outScanFailed = nullptr);
		std::filesystem::path MakeGloballyUniqueScenePath(const std::filesystem::path& preferredPath);
		void SyncSceneEmbeddedNameToFilename(const std::string& scenePath, const std::string& newStem);
		void UpdateLoadedSceneNameAfterRename(const std::string& oldStem, const std::string& newStem);
		void AddImportedAssetPath(std::vector<std::string>& paths, const std::filesystem::path& path);
		void CollectRegistryAssetPaths(const std::filesystem::path& path, std::vector<std::string>& paths);
		void RegisterRegistryAssetTree(const std::filesystem::path& path);
		void ForgetRegistryAssetPaths(const std::vector<std::string>& assetPaths);
	}
}
