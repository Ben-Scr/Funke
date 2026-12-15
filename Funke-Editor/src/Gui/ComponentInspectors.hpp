#pragma once
#include "Scene/Entity.hpp"

#include <span>

namespace Funke {

	// Hybrid inspectors: call PropertyDrawer::DrawAll first, then append extras (texture preview, runtime read-outs) that don't fit the declarative property model.
	void DrawSpriteRendererInspector(std::span<const Entity> entities);
	void DrawTransform2DInspector(std::span<const Entity> entities);
	void DrawPostProcessingInspector(std::span<const Entity> entities);
	void DrawCamera2DInspector(std::span<const Entity> entities);

	// Hybrid inspector: declarative particle fields plus a texture preview.
	void DrawParticleSystem2DInspector(std::span<const Entity> entities);
	// Declarative fields plus bursts and the lifetime curve/gradient editors.
	void DrawParticleSystem3DInspector(std::span<const Entity> entities);
	// Declarative fields plus a clip picker and the model's skeleton/clip summary.
	void DrawMeshRendererInspector(std::span<const Entity> entities);
	void DrawSkinnedMeshRendererInspector(std::span<const Entity> entities);

	void DrawRectTransform2DInspector(std::span<const Entity> entities);

	void DrawButtonInspector(std::span<const Entity> entities);
	void DrawSliderInspector(std::span<const Entity> entities);
	void DrawToggleInspector(std::span<const Entity> entities);
	void DrawInputFieldInspector(std::span<const Entity> entities);
	void DrawDropdownInspector(std::span<const Entity> entities);

} // namespace Funke
