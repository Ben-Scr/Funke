#pragma once
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"
#include "Scene/EntityHandle.hpp"

namespace Funke {
	class Scene;
	class Collider2D;
	class PolygonCollider2DComponent;

	// Compound 2D bodies. A Rigidbody2D with Compound Children holds the shapes of every collider entity below it
	// that has no Rigidbody2D of its own: one Box2D body, several shapes, each placed by its entity's pose relative
	// to the owner. The nearest ancestor Rigidbody2D decides; when it does not collect children, or a child has its
	// own Rigidbody2D, that collider stays a separate body (the behavior of scenes without the flag).
	class FUNKE_API CompoundColliders2D {
	public:
		struct Frame {
			Vec2 Position{ 0.0f, 0.0f };
			float Rotation = 0.0f;
			Vec2 Scale{ 1.0f, 1.0f };
		};

		// The ancestor whose body takes this collider entity's shapes, or null for a body of its own.
		static EntityHandle FindOwner(const Scene& scene, EntityHandle collider);
		// The collider entity's pose in the owner body's frame and its world scale, from the local transforms
		// between them (valid before the hierarchy pass has propagated this frame's edits).
		static Frame ComputeFrame(const Scene& scene, EntityHandle collider, EntityHandle owner);

		// Moves colliders whose owner changed (reparenting, the flag, an added or removed Rigidbody2D, enabling)
		// and rebuilds parts whose pose or scale in the owner's frame changed. Runs at the start of every
		// physics sync; tests and tools call it to apply edits at once.
		static void Refresh(Scene& scene);
		// Removes the shapes of every part on owner's body; Refresh gives them a new home.
		static void ReleaseParts(Scene& scene, EntityHandle owner);
		// Tears down the entity's colliders and builds them again on the body they belong to now.
		static void Rehome(Scene& scene, EntityHandle entity);

	private:
		friend class PhysicsScene2D;
		// Called by the collider construct hooks: attach to the owner instead of making a static body.
		static void AttachNew(Scene& scene, Collider2D& part, EntityHandle collider, EntityHandle owner);
		// Drops ids copied from another entity's component (prefab bytes) without touching those shapes.
		static void ForgetForeignIds(Collider2D& collider);
		static void ForgetForeignIds(PolygonCollider2DComponent& collider);
		// Rebuilds the part's shapes from its stored frame and authored size.
		static void RebuildGeometry(Scene& scene, EntityHandle collider);
	};
}
