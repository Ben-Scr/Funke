#include "Gui/RectTransformEditing.hpp"
#include "Gui/InspectorEventEditing.hpp"
#include "Gui/WidgetCanvasData.hpp"
#include <doctest/doctest.h>
#include "Editor/EditorViewSettings.hpp"
#include "Editor/RenderBackendOptions.hpp"
#include <algorithm>

using namespace Funke;

TEST_CASE("Both editors offer the host rendering backends without duplicates") {
	using namespace EditorSettingsUI;
	using Backend = FunkeProject::RenderBackend;
	CHECK(IsRenderBackendSupportedOnHost(Backend::Auto));
#if defined(FNK_PLATFORM_WINDOWS)
	CHECK(IsRenderBackendSupportedOnHost(Backend::Direct3D12));
	CHECK_FALSE(IsRenderBackendSupportedOnHost(Backend::Metal));
#elif defined(FNK_PLATFORM_MACOS)
	CHECK(IsRenderBackendSupportedOnHost(Backend::Metal));
	CHECK_FALSE(IsRenderBackendSupportedOnHost(Backend::Vulkan));
#elif defined(FNK_PLATFORM_LINUX)
	CHECK(IsRenderBackendSupportedOnHost(Backend::Vulkan));
	CHECK_FALSE(IsRenderBackendSupportedOnHost(Backend::Direct3D11));
#endif
	for (const auto& option : k_RenderBackendOptions) {
		CHECK(*option.Label != 0);
		CHECK(std::count_if(std::begin(k_RenderBackendOptions), std::end(k_RenderBackendOptions),
			[&](const auto& other) { return option.Backend == other.Backend; }) == 1);
	}
}

TEST_CASE("View rendering preferences round-trip without persisting project shader exclusions") {
	EditorViewSettings settings;
	settings.Rendering.Lighting = false;
	settings.Rendering.Shadows = false;
	settings.Rendering.Fog = false;
	settings.Rendering.Skybox = false;
	settings.Rendering.CustomShaders = false;
	settings.Rendering.Particles = false;
	settings.Rendering.SceneEffects = false;
	settings.Rendering.DisabledShaders = { 42, 109 };
	settings.ShowUI = false;
	settings.ShowScreenUIInPlay = true;
	settings.ShowGrid = false;
	const auto restored = EditorViewSettings::FromJson(settings.ToJson());
	CHECK(restored.Rendering.DisabledShaders.empty());
	settings.Rendering.DisabledShaders.clear();
	CHECK(restored == settings);
	CHECK(EditorViewSettings::FromJson(EditorViewSettings{}.ToJson()) == EditorViewSettings{});
}

TEST_CASE("Missing or malformed view preference fields preserve authored rendering") {
	CHECK(EditorViewSettings::FromJson(Json::Value(false)) == EditorViewSettings{});
	auto value = Json::Value::MakeObject();
	value.AddMember("Lighting", Json::Value(std::string("false")));
	value.AddMember("Shadows", Json::Value(false));
	value.AddMember("ShowUI", Json::Value(0.0));
	value.AddMember("ShowScreenUIInPlay", Json::Value(1.0));
	auto expected = EditorViewSettings{};
	expected.Rendering.Shadows = false;
	CHECK(EditorViewSettings::FromJson(value) == expected);
}

TEST_CASE("3D Editor View keeps screen menus out of Play mode unless requested") {
	EditorViewSettings settings;
	CHECK(settings.ShowUI);
	CHECK(settings.ShouldDrawScreenUI(false, false));
	CHECK(settings.ShouldDrawScreenUI(false, true));
	CHECK(settings.ShouldDrawScreenUI(true, false));
	CHECK_FALSE(settings.ShouldDrawScreenUI(true, true));
	settings.ShowScreenUIInPlay = true;
	CHECK(settings.ShouldDrawScreenUI(true, true));
	settings.ShowUI = false;
	CHECK_FALSE(settings.ShouldDrawScreenUI(true, true));
	CHECK_FALSE(settings.ShouldDrawScreenUI(false, false));
}

TEST_CASE("Shader exclusions and dimension-specific settings stay independent") {
	EditorViewSettings twoD, threeD;
	twoD.Rendering.DisabledShaders = { 42 };
	twoD.Rendering.SceneEffects = false;
	CHECK_FALSE(twoD.Rendering.AllowsShader(42));
	CHECK(twoD.Rendering.AllowsShader(109));
	CHECK(threeD.Rendering.AllowsShader(42));
	CHECK(threeD.Rendering.SceneEffects);
	twoD.Rendering.CustomShaders = false;
	CHECK_FALSE(twoD.Rendering.AllowsShader(109));
	twoD.Rendering.CustomShaders = true;
	CHECK_FALSE(twoD.Rendering.AllowsShader(42));
	twoD = EditorViewSettings{};
	CHECK(twoD.Rendering.AllowsShader(42));
}

TEST_CASE("Widget Canvas creation distinguishes paths from lines and initializes choices") {
	using namespace WidgetCanvasData;
	const auto line = Create(24, 1, 0);
	const auto path = Create(k_Path, 2, 1);
	CHECK(Title(line) == "Line  #1");
	CHECK(Title(path) == "Path  #2");
	CHECK_FALSE(line.FindMember("text"));
	REQUIRE(path.FindMember("text"));
	CHECK(path.FindMember("text")->AsStringOr().starts_with("M"));
	for (const int kind : { 16, 19, 20 }) {
		auto choices = Create(kind, 3, 2);
		REQUIRE(choices.FindMember("text"));
		CHECK(choices.FindMember("text")->AsStringOr().find('\n') != std::string::npos);
	}
}

TEST_CASE("Widget Canvas reordering and removal keep unrelated siblings and nested children valid") {
	using namespace WidgetCanvasData;
	Value::Array items{ Create(4, 6, 0), Create(7, 9, 6), Create(5, 12, 0), Create(4, 10, 9) };
	CHECK(NextId(items) == 13);
	CHECK_FALSE(CanMove(items, 0, -1));
	CHECK_FALSE(CanMove(items, 0, 1));
	CHECK_FALSE(CanMove(items, 1, -1));
	CHECK(CanMove(items, 1, 1));
	CHECK_FALSE(CanMove(items, 3, 1));
	RemoveSubtree(items, 6);
	REQUIRE(items.size() == 1);
	CHECK(Number(items.front(), "id") == 12);
}

TEST_CASE("Widget Canvas anchored resize preserves the leading edge and the untouched axis") {
	using namespace WidgetCanvasData;
	auto row = Create(4, 1, 0);
	row.AddMember("AlignX", Value(.5));
	row.AddMember("Height", Value(-1));
	WidgetCanvasData::Transform(row, false, -20, 7, 220, 44);
	CHECK(row.FindMember("X")->AsDoubleOr(0) == -20);
	CHECK(row.FindMember("Y")->AsDoubleOr(0) == 7);
	WidgetCanvasData::Transform(row, true, 14, 0, 220, 44);
	CHECK(row.FindMember("X")->AsDoubleOr(0) == -13);
	CHECK(row.FindMember("Width")->AsDoubleOr(0) == 234);
	CHECK(row.FindMember("Height")->AsDoubleOr(0) == -1);
	WidgetCanvasData::Transform(row, true, -500, 0, 234, 44);
	CHECK(row.FindMember("Width")->AsDoubleOr(0) == 1);
	CHECK(row.FindMember("X")->AsDoubleOr(0) == -129.5);
}

TEST_CASE("UI listeners keep compatible arguments and discard stale ones on method or class changes") {
	using namespace EventEditing;
	const auto methods = ParseMethodEntries({ "Click", "Print:5", "Select:8", "Move:6", "Invalid:1024" });
	REQUIRE(methods.size() == 5);
	CHECK(methods[0].Kind == InspectorEventArgKind::Void);
	CHECK(methods[1].Kind == InspectorEventArgKind::String);
	CHECK(methods[2].Kind == InspectorEventArgKind::EntityRef);
	CHECK(methods[3].Kind == InspectorEventArgKind::Vec2);
	CHECK(methods[4].Kind == InspectorEventArgKind::Void);
	InspectorEventBinding b{ 71, "Menu", "Log", false, InspectorEventArgKind::String, "text" };
	SelectMethod(b, methods[1]);
	CHECK(b.ArgumentValue == "text");
	SelectMethod(b, methods[2]);
	CHECK(b.ArgumentValue.empty());
	b.ArgumentValue = "18446744073709551614";
	CHECK(DecodeUInt64(b.ArgumentValue) == UINT64_MAX - 1);
	SelectClass(b, "Other");
	CHECK(b.MethodName.empty());
	CHECK(b.ArgumentKind == InspectorEventArgKind::Void);
	CHECK(b.ArgumentValue.empty());
	CHECK_FALSE(b.Enabled);
	CHECK(b.TargetEntityUUID == 71);
	InspectorEventList a{ { b } }, other = a;
	CHECK(EventListsEqual(a, other));
	other.Bindings[0].Enabled = true;
	CHECK_FALSE(EventListsEqual(a, other));
}

TEST_CASE("Rect edge edits pin the opposite edge with nonuniform local scale and an off-center pivot") {
	using namespace RectEditing;
	RectTransform2DComponent r;
	r.LocalScale = { 2, 3 };
	r.SizeDelta = { 50, 20 };
	r.Pivot = { .25f, .75f };
	r.AnchoredPosition = { 25, 45 };
	SetEdge(r, 'L', -20);
	CHECK(r.GetAuthoredTopRight().x == 100);
	CHECK(r.SizeDelta.x == 60);
	CHECK(r.AnchoredPosition.x == 10);
	SetEdge(r, 'T', 75);
	CHECK(r.SizeDelta.y == 25);
	CHECK(r.GetAuthoredBottomLeft().y == 0);
	SetEdge(r, 'R', -100);
	CHECK(r.SizeDelta.x == 0);
	CHECK(r.GetAuthoredBottomLeft().x == -20);
	SetEdge(r, 'B', 100);
	CHECK(r.SizeDelta.y == 0);
	CHECK(r.GetAuthoredTopRight().y == 75);
}

TEST_CASE("All nine anchor presets set both anchors and the pivot together") {
	RectTransform2DComponent rect;
	REQUIRE(std::size(RectEditing::kAnchorPresets) == 9);
	for (const auto& preset : RectEditing::kAnchorPresets) {
		RectEditing::ApplyPreset(rect, preset.Anchor);
		for (auto point : { rect.AnchorMin, rect.AnchorMax, rect.Pivot }) {
			CHECK(point.x == preset.Anchor.x);
			CHECK(point.y == preset.Anchor.y);
		}
	}
}
