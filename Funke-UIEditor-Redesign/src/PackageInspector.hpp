#pragma once

#include "Core/Layer.hpp"
#include <functional>
#include <vector>

namespace Funke {
	class Entity;
	class Scene;
	struct ComponentInfo;
	namespace UI::Kit { struct Palette; }
}

namespace Funke::UIEditor {
	class EditorContext;

	// Keeps the native package ABI available without making the editor document an ImGui client.
	class PackageInspector final : public Layer {
	public:
		PackageInspector() : Layer("Package Inspector") {}
		void OnAttach(Application&) override;
		void OnUpdate(Application&, float) override;
		void OnPreRender(Application&) override;
		void OnPostRender(Application&) override;
		void OnDetach(Application&) override;

		static void ApplyPalette(const UI::Kit::Palette& palette);
		static void Open(EditorContext& context, const ComponentInfo& info, const std::vector<Entity>& targets);
		// For components of a prefab file: valid says whether its detached scene still exists, closed saves the edit.
		static void Open(EditorContext& context, const ComponentInfo& info, Entity& target, std::function<bool()> valid, std::function<void()> closed);
		static bool Active();
		static void Close();

	private:
		bool m_Waiting = false;
		bool m_Frame = false;
	};
}
