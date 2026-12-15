#pragma once
#include "Core/Export.hpp"
#include "Collections/Vec2.hpp"
#include <glm/mat4x4.hpp>
#include "Scene/EntityHandle.hpp"

#include <functional>

namespace Funke {
	class Framebuffer;
	class GuiRenderer;
	class Renderer2D;
	class Renderer3D;
	class Scene;

	namespace GameViews {
		using Scenes = std::function<void(const std::function<void(Scene&)>&)>;

		// Returns false for legacy scenes. A null destination selects the game window.
		FUNKE_API bool Render(const Scenes& scenes, Renderer2D* sprites, Renderer3D* meshes,
			GuiRenderer* ui, Framebuffer* destination = nullptr);

		// Borrowed until the next Render or Shutdown. Only explicit Texture outputs are exposed.
		FUNKE_API const Framebuffer* GetTarget(const Scene& scene, EntityHandle camera);
		bool HasOutputs();
		void Shutdown();

		enum class PointerView { Automatic, Projected, Miss };
		FUNKE_API PointerView FindCamera(Scene& scene, int width, int height, Vec2 pixel, bool want3D,
			Scene*& owner, EntityHandle& entity);
		FUNKE_API PointerView WorldPointer(Scene& scene, int width, int height, Vec2 pixel, glm::mat4& vp, Vec2& ndc);
	}
}
