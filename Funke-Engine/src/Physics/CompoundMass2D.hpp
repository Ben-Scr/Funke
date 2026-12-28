#pragma once
#include <box2d/id.h>

namespace Funke {
	// Internal to the physics module. Only owners participating in the current
	// compound refresh can postpone a mass update until all their shapes are ready.
	bool DeferCompoundMass2D(b2BodyId body);
	bool DeferCompoundMassOverride2D(b2BodyId body);
}
