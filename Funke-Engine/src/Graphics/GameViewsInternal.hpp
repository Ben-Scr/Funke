#pragma once
#include "Graphics/GameViews.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Components/Graphics/CameraOutput.hpp"
#include "Collections/AABB.hpp"
#include "Collections/Color.hpp"
#include <vector>
#include <functional>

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

	// Screen outputs only; Texture cameras are CameraTextures' and never change which cameras draw the screen.
	std::vector<View> CollectForScene(Scene& scene);
	std::vector<View> CollectTextureViews(const Scenes& scenes, bool include2D, bool include3D);
	Color ClearColor(const View& view);
	struct Overlays {
		bool EditorGizmos2D = false;
		bool ShowWorldUI = true;
		std::function<void(const glm::mat4&)> EditorPlane;
		std::function<void(Renderer3D&)> Draw3D;
		std::function<void(MeshOutline3D&)> Outline3D;
		CameraTextures::DrawMode Mode = CameraTextures::DrawMode::Default;
	};

	// One camera into the bound, cleared target.
	void DrawView(const Scenes& scenes, Renderer2D* sprites, Renderer3D* meshes, const View& view, float aspect, Color clear, const Overlays& overlays = {});
#if FUNKE_WITH_2D
	AABB SpriteBounds(const View& view, float aspect);
#endif
}
