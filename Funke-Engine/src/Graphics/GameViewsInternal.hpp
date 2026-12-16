#pragma once
#include "Graphics/GameViews.hpp"
#include "Components/Graphics/CameraOutput.hpp"
#include "Collections/AABB.hpp"
#include <vector>

namespace Funke::GameViews {
	inline constexpr size_t k_MaxViews = 8;
	// Explicit cameras draw into intermediate targets before compositing.
	struct OutputMapping { uint64_t Camera; CameraPixels Window; };
	const OutputMapping* CurrentOutput();
	struct View {
		Scene* Owner;
		EntityHandle Entity;
		CameraOutput Output;
		bool Is3D;
		uint64_t SceneId, CameraId;
	};

	std::vector<View> CollectForScene(Scene& scene);
#if FUNKE_WITH_2D
	AABB SpriteBounds(const View& view, float aspect);
#endif
}
