#include <doctest/doctest.h>
#include "Gui/ScreenOverlay.hpp"
#include "Gui/UIWindow.hpp"
#include "Scene/Scene.hpp"

#include <vector>

using namespace Funke;

namespace {
	struct OverlayLayer final : ScreenOverlay {
		explicit OverlayLayer(int order = 0, EntityHandle root = entt::null) { Order = order; WorldRoot = root; }
		void Update(const ScreenInput&) override {}
		void Paint(float, float, std::vector<GuiInstance>&, std::vector<TextDrawCmd>&) override {}
	};

	std::vector<ScreenOverlay*> Stack(const Scene& scene) {
		const auto all = ScreenOverlay::All(scene);
		return { all.begin(), all.end() };
	}
}

TEST_CASE("Screen overlays stack as layers by order, newest first among equals") {
	auto scene = Scene::CreateDetachedScene("Overlay layers");
	OverlayLayer hud, popup(10), debug(20), later;
	REQUIRE(ScreenOverlay::Attach(*scene, hud));
	REQUIRE(ScreenOverlay::Attach(*scene, debug));
	REQUIRE(ScreenOverlay::Attach(*scene, popup));
	REQUIRE(ScreenOverlay::Attach(*scene, later));
	CHECK_FALSE(ScreenOverlay::Attach(*scene, hud));
	// Front to back: input visits this order, painting the reverse.
	CHECK(Stack(*scene) == std::vector<ScreenOverlay*>{ &debug, &popup, &later, &hud });
	CHECK(ScreenOverlay::Find(*scene) == &debug);

	ScreenOverlay::SetOrder(*scene, hud, 15);
	CHECK(hud.Order == 15);
	CHECK(Stack(*scene) == std::vector<ScreenOverlay*>{ &debug, &hud, &popup, &later });
	ScreenOverlay::SetOrder(*scene, debug, -1);
	CHECK(Stack(*scene) == std::vector<ScreenOverlay*>{ &hud, &popup, &later, &debug });

	ScreenOverlay::Detach(*scene, popup);
	CHECK(Stack(*scene) == std::vector<ScreenOverlay*>{ &hud, &later, &debug });
	for (auto* layer : Stack(*scene)) ScreenOverlay::Detach(*scene, *layer);
	CHECK(ScreenOverlay::All(*scene).empty());
}

TEST_CASE("World overlays keep one per root and stay behind screen layers") {
	auto scene = Scene::CreateDetachedScene("Overlay world roots");
	const auto root = scene->GetRegistry().create();
	OverlayLayer world(100, root), second(0, root), screen(-5);
	REQUIRE(ScreenOverlay::Attach(*scene, world));
	CHECK_FALSE(ScreenOverlay::Attach(*scene, second));
	REQUIRE(ScreenOverlay::Attach(*scene, screen));
	CHECK(Stack(*scene) == std::vector<ScreenOverlay*>{ &screen, &world });
	CHECK(ScreenOverlay::Find(*scene, root) == &world);
	ScreenOverlay::Detach(*scene, world);
	ScreenOverlay::Detach(*scene, screen);
	// Not attached: only the order changes.
	ScreenOverlay::SetOrder(*scene, second, 3);
	CHECK(second.Order == 3);
	CHECK(ScreenOverlay::All(*scene).empty());
}

// Without an application window (tests, headless runs, single-window platforms) secondary windows fail cleanly.
TEST_CASE("UI windows are refused without a main window") {
	CHECK_FALSE(UIWindow::IsSupported());
	UIWindowSpec spec;
	spec.Title = "Settings";
	CHECK(UIWindow::Open(spec) == nullptr);
	CHECK(UIWindow::All().empty());
	auto scene = Scene::CreateDetachedScene("Not a window");
	CHECK(UIWindow::FromScene(*scene) == nullptr);
	UIWindow::Close(nullptr);
	UIWindow::UpdateAll(.016f);
	UIWindow::RenderAll();
}
