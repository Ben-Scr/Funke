#pragma once
#include "Collections/Vec2.hpp"
#include "Scene/EntityHandle.hpp"
#include <cstdint>
#include <string>

namespace Funke {
	struct WidgetEditState {
		bool Enabled = false, Dragging = false, Resize = false;
		uint64_t SceneId = 0, Key = 0;
		EntityHandle Owner = entt::null;
		Vec2 Start{};
		std::string Label;

		void Select(uint64_t sceneId, EntityHandle owner, uint64_t key) {
			if (SceneId != sceneId || Owner != owner || Key != key) Dragging = false;
			SceneId = sceneId;
			Owner = owner;
			Key = key;
		}
	};
}
