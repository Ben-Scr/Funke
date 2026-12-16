#include "pch.hpp"
#include "Physics/ContactEventDiagnostics.hpp"

#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Core/Log.hpp"
#include "Scene/Scene.hpp"

#include <unordered_set>

namespace Funke::ContactEventDiagnostics {

	namespace {
		std::unordered_set<std::string> s_WarnedClasses;

		template <typename TCollider>
		bool AnyReportsContacts(Scene& scene) {
			for (const auto [entity, collider] : scene.GetRegistry().view<TCollider>().each()) {
				if (collider.CanRegisterContacts()) return true;
			}
			return false;
		}
	}

	bool CollisionCallbacksCannotFire(Scene& scene, EntityHandle entity) {
		if (!scene.IsValid(entity)) return false;
		const bool hasCollider = scene.HasComponent<BoxCollider2DComponent>(entity)
			|| scene.HasComponent<CircleCollider2DComponent>(entity)
			|| scene.HasComponent<PolygonCollider2DComponent>(entity);
		if (!hasCollider) return false;
		// The other side's flag is enough, so one reporting collider anywhere makes the callback possible.
		return !AnyReportsContacts<BoxCollider2DComponent>(scene)
			&& !AnyReportsContacts<CircleCollider2DComponent>(scene)
			&& !AnyReportsContacts<PolygonCollider2DComponent>(scene);
	}

	void WarnIfCollisionCallbacksCannotFire(Scene& scene, EntityHandle entity, const std::string& scriptClass) {
		if (s_WarnedClasses.contains(scriptClass)) return;
		if (!CollisionCallbacksCannotFire(scene, entity)) return;
		s_WarnedClasses.insert(scriptClass);
		// Managed scripts are stored under their "type:<Name>" identity.
		const std::string_view displayName = std::string_view(scriptClass).starts_with("type:")
			? std::string_view(scriptClass).substr(5) : std::string_view(scriptClass);
		FNK_CORE_WARN_TAG("Physics2D", "Script '{}' overrides OnCollisionEnter2D/Stay2D/Exit2D, but no 2D collider in scene '{}' has "
			"Contact Events on, so these callbacks will not run. Turn on Contact Events on this collider or on the ones it "
			"should hit (C#: collider.ContactEvents = true; scene/prefab JSON: \"registerContacts\": true). Sensors and "
			"OnTrigger*2D do not need it.",
			displayName, scene.GetName());
	}

	void Reset() {
		s_WarnedClasses.clear();
	}

}
