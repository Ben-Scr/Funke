#pragma once
#include "FunkeUI.hpp"
#include "Scene/EntityHandle.hpp"
#include <string>
#include <vector>

namespace Funke::UI {
	uint64_t NextCanvasRevision();
	struct Item {
		Widget Spec;
		std::string Text, AccessibleName, Hint;
		bool operator==(const Item&) const = default;
	};
	struct Canvas {
		float Width = 480, Height = 270;
		Theme Palette;
		Scaling Scale;
		std::vector<Item> Items;
		uint64_t Revision = NextCanvasRevision();
		bool Apply(Document& doc) const;
	};
	void RegisterCanvas();
	void BeginCanvasSession(Scene& scene);
	void EndCanvasSession(Scene& scene);
	Scene* EditingScene();
	void RefreshCanvas(Scene& scene, EntityHandle owner);
}
