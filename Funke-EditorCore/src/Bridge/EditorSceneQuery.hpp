#pragma once
#include "Scene/EntityHandle.hpp"
#include "Serialization/Json.hpp"

#include <map>
#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace Funke {
	class Scene;
	class EditorBridgeHost;

	class EditorSceneQuery {
	public:
		EditorSceneQuery();
		void Refresh();
		// Refresh plus the editor's Prefab Mode scene, which SceneManager does not list.
		void Sync(EditorBridgeHost& editor);
		Json::Value Execute(std::string_view command, const Json::Value& args);
		Json::Value Apply(const Json::Value& args, EditorBridgeHost& editor);
		// Writes a prefab instance's overrides into its .prefab and refreshes every loaded instance, like the Inspector's Apply All. Not undoable.
		Json::Value PrefabApply(const Json::Value& args, EditorBridgeHost& editor);
		// prefab-open, prefab-save, prefab-close, prefab-status, prefab-create and prefab-variant.
		Json::Value Prefab(std::string_view command, const Json::Value& args, EditorBridgeHost& editor);

	private:
		struct Instance {
			std::string Id;
			std::string Generation;
			uint64_t ContentGeneration = 0;
		};
		Json::Value Describe(Scene& scene, const Instance& instance) const;
		Json::Value PrefabStatus();
		// Names of top-level entities beside the prefab root; saving drops them.
		std::vector<std::string> EntitiesOutsidePrefabRoot() const;
		bool IsPrefabScene(const std::weak_ptr<Scene>& scene) const;
		std::string SchemaRevision() const;
		struct RequestResult {
			std::string Payload;
			Json::Value Result;
			std::chrono::steady_clock::time_point Completed;
		};
		std::map<std::string, RequestResult> m_Requests;
		size_t m_RequestBytes = 0;
		std::string m_SessionId;
		uint64_t m_NextId = 1;
		const EditorBridgeHost* m_Host = nullptr;
		bool m_AutoSavePrefabs = false;
		bool m_Playing = false;
		std::weak_ptr<Scene> m_PrefabScene;
		std::string m_PrefabPath;
		EntityHandle m_PrefabRoot = entt::null;
		bool m_PrefabDirty = false;
		std::map<std::weak_ptr<Scene>, Instance, std::owner_less<std::weak_ptr<Scene>>> m_Instances;
	};
}
