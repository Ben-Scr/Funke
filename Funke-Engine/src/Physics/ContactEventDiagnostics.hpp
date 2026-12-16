#pragma once

#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"

#include <string>

namespace Funke {
	class Scene;

	// Box2D reports a contact only when one of the two shapes has Contact Events on (scene key
	// "registerContacts", default off), so OnCollision*2D on a scene without any such collider never runs
	// and nothing says why.
	namespace ContactEventDiagnostics {
		// True when the entity has a 2D collider and no collider in its scene reports contacts.
		FUNKE_API bool CollisionCallbacksCannotFire(Scene& scene, EntityHandle entity);

		// Warns once per script class until Reset(). Called when a script that overrides OnCollision*2D starts.
		FUNKE_API void WarnIfCollisionCallbacksCannotFire(Scene& scene, EntityHandle entity, const std::string& scriptClass);
		FUNKE_API void Reset();
	}
}
