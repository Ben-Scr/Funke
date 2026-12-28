#pragma once

#include "Scene/SceneManager.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Assets/AssetLoader.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneFileReader.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <future>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	struct SceneManager::AsyncSceneLoad {
		struct PreparedFiles {
			std::vector<Json::Value> Roots;
			std::vector<uint64_t> References;
			std::vector<std::shared_ptr<const Json::Value>> Prefabs;
			std::string Error;
		};
		uint64_t Id = 0;
		std::string Name;
		bool Additive = false;
		bool Cancelled = false;
		bool Started = false;
		bool Preload = false;
		bool Ready = false;
		SceneLoadProgress Progress;
		std::unordered_set<uint64_t> SeenReferences;
		size_t NextReference = 0;
		std::vector<std::pair<uint64_t, std::string>> PendingPrefabs;
		std::vector<uint64_t> Assets;
		std::vector<uint64_t> AssetRequests;
		size_t NextAsset = 0;
		size_t Step = 0;
		size_t PreviousEntities = 0;
		SceneSerializer::SceneLoadState EntityState;
		std::shared_ptr<Scene> StagedScene;
		SceneLoadCompletion Completion;
		std::vector<SceneDefinition::LoadStep> Steps;
		std::future<PreparedFiles> Worker;
		PreparedFiles Prepared;
		struct FilePreparation {
			SceneFileReader Source;
			uint64_t PrefabId = 0;
			std::string PrefabPath;
			std::shared_ptr<const Json::Value> PrefabRoot;
			bool Parsed = false;
			std::vector<size_t> ReferencePath;
			Json::IncrementalObjectReader::Result Advance(const std::string& path, PreparedFiles& files);
		};
		std::unique_ptr<FilePreparation> CurrentFile;
		bool DiscardBatch();
		~AsyncSceneLoad() {
			for (uint64_t request : AssetRequests) AssetLoader::Release(request);
			for (uint64_t asset : Assets) AssetLoader::ReleaseAsset(asset);
		}
	};

	namespace SceneManagerDetail {
		template<typename TAction>
		class ScopeExit {
		public:
			explicit ScopeExit(TAction action)
				: m_Action(std::move(action)) {
			}

			~ScopeExit() { m_Action(); }

			ScopeExit(const ScopeExit&) = delete;
			ScopeExit& operator=(const ScopeExit&) = delete;

		private:
			TAction m_Action;
		};
	}
} // namespace Funke
