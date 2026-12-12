#pragma once
#include <cstdint>

namespace Funke {

	class Scene;

	// Layout MUST stay stable (binary-compatible across all producer/consumer sites). SourceSceneId is raw uint64 because UUID is not POD and ImGui payloads memcpy a fixed buffer.
	struct HierarchyDragData {
		int Index;
		uint32_t EntityHandle;
		uint64_t SourceSceneId;
	};

	struct HierarchySceneDragData {
		uint64_t SceneId;
	};

	// Loaded scene the dragged entity belongs to; the active scene for payloads without a source id.
	Scene* ResolveHierarchyPayloadScene(const HierarchyDragData& data);

}
