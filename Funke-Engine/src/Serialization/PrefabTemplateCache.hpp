#pragma once

#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"

#if FUNKE_WITH_EDITOR
// std::unique_ptr<FileWatcher> member requires a complete type for the implicit destructor.
#include "Serialization/FileWatcher.hpp"
#endif

#include <cstdint>
#include <memory>
#include <shared_mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke {

	class Scene;
	struct ScriptComponent;
	struct PrefabMeshData;

	// Baked prefab: first spawn serializes the live tree into payloadBlob; subsequent spawns replay from it, skipping disk/JSON/setter overhead.
	// Names are separate from the blob (NameComponent holds a std::string whose bytes would alias source-entity heap after memcpy).
	struct PrefabTemplate {
		struct EntitySlot {
			uint32_t parentIndex = UINT32_MAX;   // UINT32_MAX = root
			std::string name;                     // captured separately from byte blob
			uint64_t sourceEntityId = 0;
			// NestedPrefabLinkComponent of entities expanded from a nested prefab; zero otherwise.
			uint64_t nestedPrefabGuid = 0;
			uint64_t nestedSourceEntityId = 0;
			uint64_t nestedInstanceId = 0;
			uint32_t componentRecordBegin = 0;    // index into `components`
			uint32_t componentRecordEnd = 0;      // exclusive
			// Behavior scripts with their authored field values, as deserialized: no instance exists yet.
			std::shared_ptr<const ScriptComponent> scripts;
		};
		std::vector<EntitySlot> entities;

		struct ComponentRecord {
			uint32_t typeIdU32 = 0;
			uint32_t byteOffset = 0;              // into payloadBlob
			uint32_t byteSize = 0;
		};
		std::vector<ComponentRecord> components;
		std::vector<uint8_t> payloadBlob;
		// Native renderer fields beyond the managed byte prefix own strings and containers.
		std::shared_ptr<const PrefabMeshData> meshes;

		// False when prefab contains internal entity refs or a component with unwired writeBytes; callers must use the slow path.
		bool bakeable = true;
		std::string unbakeableReason;
		// Entity.Instantiate creates and wakes the scripts right after hydrating; command buffers do not, so they refuse these.
		bool hasBehaviorScripts = false;
		std::vector<uint64_t> InheritanceDependencies;

		uint32_t EntityCount() const { return static_cast<uint32_t>(entities.size()); }
	};

	class FUNKE_API PrefabTemplateCache {
	public:
		static PrefabTemplateCache& Get();

		using TemplateSnapshot = std::shared_ptr<const PrefabTemplate>;
		TemplateSnapshot Find(uint64_t prefabGuid) const;

		// Non-zero fixupsAddedDuringDeserialize marks the template unbakeable (internal entity refs).
		void CaptureFromLive(uint64_t prefabGuid, Scene& scene,
			EntityHandle root,
			std::size_t fixupsAddedDuringDeserialize);

		EntityHandle Hydrate(uint64_t prefabGuid, Scene& scene);

		// preAllocated[0] is the root, rest are DFS children; caller owns LoadGuard/dirty-pulse (ECB playback already brackets these).
		EntityHandle HydrateInto(uint64_t prefabGuid, const TemplateSnapshot& prefabTemplate,
			Scene& scene,
			std::span<const EntityHandle> preAllocated);

		void Invalidate(uint64_t prefabGuid);
		void InvalidateAll();

		std::size_t Size() const;

#if FUNKE_WITH_EDITOR
		void InitializeForProject(const std::string& assetsRoot);
		void Shutdown();
#endif

	private:
		PrefabTemplateCache() = default;
		~PrefabTemplateCache();

		PrefabTemplateCache(const PrefabTemplateCache&) = delete;
		PrefabTemplateCache& operator=(const PrefabTemplateCache&) = delete;

		mutable std::shared_mutex m_Mutex;
		std::unordered_map<uint64_t, std::shared_ptr<PrefabTemplate>> m_Templates;

#if FUNKE_WITH_EDITOR
		std::unique_ptr<FileWatcher> m_Watcher;
#endif
	};

} // namespace Funke
