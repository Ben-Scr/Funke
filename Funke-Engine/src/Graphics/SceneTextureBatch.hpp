#pragma once

#include "Core/Export.hpp"
#include <memory>

namespace Funke {
	// Scope for synchronous scene imports. Single-layer views stay alive with
	// their individual textures. Unused layers never carry over to another scene.
	class SceneTextureBatch {
	public:
		FUNKE_API SceneTextureBatch();
		FUNKE_API ~SceneTextureBatch();
		SceneTextureBatch(const SceneTextureBatch&) = delete;
		SceneTextureBatch& operator=(const SceneTextureBatch&) = delete;

	private:
		friend class Texture2D;
		struct Storage;
		static thread_local SceneTextureBatch* Current;
		SceneTextureBatch* m_Previous;
		std::unique_ptr<Storage> m_Storage;
	};
}
