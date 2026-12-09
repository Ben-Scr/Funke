#pragma once

#include "Core/Export.hpp"

namespace Funke {
	class Scene;

	// The scene script callbacks and bindings currently run in. Set by the script system around every
	// callback (ScriptSceneScope); every script language reads it.
	namespace ScriptContext {
		FUNKE_API void SetScene(Scene* scene);
		FUNKE_API Scene* GetScene();
	}
}
