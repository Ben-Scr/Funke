#pragma once

namespace Funke {
	class Scene;

	// Call after installing the authored geometry. SetSensor can recreate the
	// shape, so the material and event settings must already be in place.
	template<typename TCollider>
	void RestoreColliderProperties2D(TCollider& collider, Scene& scene) {
		collider.SetFriction(collider.m_Friction);
		collider.SetBounciness(collider.m_Bounciness);
		collider.SetDensity(collider.m_Density);
		collider.SetLayer(collider.m_Layer);
		collider.SetRegisterContacts(collider.m_RegisterContacts);
		collider.SetSensor(collider.m_Sensor, scene);
	}
}
