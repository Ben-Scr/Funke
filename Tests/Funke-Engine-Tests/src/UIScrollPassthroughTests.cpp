#include <doctest/doctest.h>

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/ButtonComponent.hpp"
#include "Components/UI/CircularSliderComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Components/UI/MaskComponent.hpp"
#include "Components/UI/ScrollRectComponent.hpp"
#include "Components/UI/ScrollbarComponent.hpp"
#include "Components/UI/SliderComponent.hpp"
#include "Systems/UIEventSystem.hpp"

#include <entt/entity/registry.hpp>

using namespace Funke;

namespace {
	EntityHandle MakeChild(entt::registry& registry, EntityHandle parent) {
		const EntityHandle e = registry.create();
		auto& hc = registry.emplace<HierarchyComponent>(e);
		hc.Parent = parent;
		if (parent != entt::null) {
			registry.get<HierarchyComponent>(parent).Children.push_back(e);
		}
		return e;
	}
}

TEST_CASE("A press on a button inside a scroll rect can become a scroll drag")
{
	entt::registry registry;
	const EntityHandle list = MakeChild(registry, entt::null);
	registry.emplace<ScrollRectComponent>(list);
	const EntityHandle content = MakeChild(registry, list);
	const EntityHandle row = MakeChild(registry, content);
	registry.emplace<ButtonComponent>(row);
	const EntityHandle rowLabel = MakeChild(registry, row);

	CHECK(UIEventSystem::CanScrollRectTakeOverPress(registry, row, list));
	CHECK(UIEventSystem::CanScrollRectTakeOverPress(registry, rowLabel, list));
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, list, list));
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, entt::null, list));

	const EntityHandle outside = MakeChild(registry, entt::null);
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, outside, list));

	// The handle of the list's own scrollbar, or of a slider in a row, keeps its drag.
	const EntityHandle bar = MakeChild(registry, list);
	registry.emplace<ScrollbarComponent>(bar);
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, MakeChild(registry, bar), list));
	const EntityHandle slider = MakeChild(registry, row);
	registry.emplace<SliderComponent>(slider);
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, MakeChild(registry, slider), list));
}

TEST_CASE("Widgets that drag on their own keep their press inside a scroll rect")
{
	entt::registry registry;
	const EntityHandle list = MakeChild(registry, entt::null);
	registry.emplace<ScrollRectComponent>(list);
	const EntityHandle content = MakeChild(registry, list);

	const EntityHandle slider = MakeChild(registry, content);
	registry.emplace<SliderComponent>(slider);
	const EntityHandle field = MakeChild(registry, content);
	registry.emplace<InputFieldComponent>(field);
	const EntityHandle nested = MakeChild(registry, content);
	registry.emplace<ScrollRectComponent>(nested);

	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, slider, list));
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, field, list));
	CHECK_FALSE(UIEventSystem::CanScrollRectTakeOverPress(registry, nested, list));
}

TEST_CASE("A slider thumb overhanging the track still grabs the slider")
{
	entt::registry registry;
	const EntityHandle slider = MakeChild(registry, entt::null);
	auto& track = registry.emplace<RectTransform2DComponent>(slider);
	track.ResolvedMin = Vec2{ 0.0f, 0.0f };
	track.ResolvedMax = Vec2{ 200.0f, 10.0f };
	track.ResolvedValid = true;

	// Round thumb at the right end, taller and wider than the track; no Interactable of its own.
	const EntityHandle handle = MakeChild(registry, slider);
	auto& thumb = registry.emplace<RectTransform2DComponent>(handle);
	thumb.ResolvedMin = Vec2{ 185.0f, -10.0f };
	thumb.ResolvedMax = Vec2{ 215.0f, 20.0f };
	thumb.ResolvedValid = true;
	registry.emplace<SliderComponent>(slider).HandleEntity = handle;

	CHECK(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 210.0f, 5.0f }));
	CHECK(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 200.0f, 18.0f }));
	CHECK_FALSE(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 100.0f, 5.0f }));

	// A read-only slider (progress bar) never takes input through its handle.
	registry.get<SliderComponent>(slider).IsReadOnly = true;
	CHECK_FALSE(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 210.0f, 5.0f }));
}

TEST_CASE("A circular slider thumb outside its ring remains draggable and respects clipping")
{
	entt::registry registry;
	const EntityHandle slider = MakeChild(registry, entt::null);
	auto& track = registry.emplace<RectTransform2DComponent>(slider);
	track.SizeDelta = Vec2{ 200.0f, 200.0f };
	const EntityHandle handle = MakeChild(registry, slider);
	auto& thumb = registry.emplace<RectTransform2DComponent>(handle);
	thumb.AnchoredPosition = Vec2{ 90.0f, 0.0f };
	thumb.SizeDelta = Vec2{ 40.0f, 40.0f };
	registry.emplace<CircularSliderComponent>(slider).HandleEntity = handle;

	CHECK(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 105.0f, 0.0f }));
	CHECK(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 75.0f, 0.0f }));
	CHECK_FALSE(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 0.0f, 0.0f }));

	registry.emplace<MaskComponent>(slider);
	CHECK_FALSE(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 105.0f, 0.0f }));
	CHECK(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 95.0f, 0.0f }));
	registry.remove<MaskComponent>(slider);

	registry.emplace<DisabledTag>(handle);
	CHECK_FALSE(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 95.0f, 0.0f }));
	registry.remove<DisabledTag>(handle);
	registry.get<CircularSliderComponent>(slider).IsReadOnly = true;
	CHECK_FALSE(UIEventSystem::SliderHandleContains(registry, slider, Vec2{ 95.0f, 0.0f }));
}

TEST_CASE("Keyboard suggestions preserve the IME selection and the suffix")
{
	InputFieldComponent field;
	field.Text = "A中 teh Ж";
	const std::string corrected = "A中 the Ж";
	const int afterWord = static_cast<int>(corrected.find(" Ж"));
	InputFieldEditing::ApplyKeyboardSelection(field, corrected, afterWord, afterWord);
	InputFieldEditing::InsertAtCaret(field, "!");
	CHECK(field.Text == "A中 the! Ж");

	InputFieldEditing::ApplyKeyboardSelection(field, field.Text, afterWord, 1);
	CHECK(field.SelectionAnchorBytePos == afterWord);
	CHECK(field.CaretBytePos == 1);

	field.Text = "abXY";
	field.CharacterLimit = 5;
	InputFieldEditing::ApplyKeyboardSelection(field, "ab中文XY", 8, 8);
	CHECK(field.Text == "ab中XY");
	CHECK(field.CaretBytePos == 5);
	CHECK(field.SelectionAnchorBytePos == 5);

	field.Text = "123";
	field.ContentType = InputContentType::IntegerNumber;
	field.SelectionAnchorBytePos = 1;
	field.CaretBytePos = 2;
	InputFieldEditing::ApplyKeyboardSelection(field, "1x3", 2, 2);
	CHECK(field.Text == "123");
	CHECK(field.SelectionAnchorBytePos == 1);
	CHECK(field.CaretBytePos == 2);
}

TEST_CASE("A long-press selects the word under the finger")
{
	InputFieldComponent field;
	field.Text = "Hallo schöne Welt!";

	UIEventSystem::SelectWordAt(field, 2);
	CHECK(field.Text.substr(field.SelectionAnchorBytePos, field.CaretBytePos - field.SelectionAnchorBytePos) == "Hallo");

	// Multi-byte letters belong to the word.
	UIEventSystem::SelectWordAt(field, 8);
	CHECK(field.Text.substr(field.SelectionAnchorBytePos, field.CaretBytePos - field.SelectionAnchorBytePos) == "schöne");

	// Right after a word still means that word; after the "!" there is none.
	UIEventSystem::SelectWordAt(field, static_cast<int>(field.Text.size()) - 1);
	CHECK(field.Text.substr(field.SelectionAnchorBytePos, field.CaretBytePos - field.SelectionAnchorBytePos) == "Welt");
	UIEventSystem::SelectWordAt(field, static_cast<int>(field.Text.size()));
	CHECK(field.CaretBytePos == static_cast<int>(field.Text.size()));
	CHECK(field.SelectionAnchorBytePos == static_cast<int>(field.Text.size()));

	field.Text = "a  b";
	UIEventSystem::SelectWordAt(field, 2);
	CHECK(field.SelectionAnchorBytePos == field.CaretBytePos);
}

TEST_CASE("A scroll rect finds its content and viewport without explicit references")
{
	entt::registry registry;
	const auto named = [&](EntityHandle parent, const char* name) {
		const EntityHandle e = MakeChild(registry, parent);
		registry.emplace<RectTransform2DComponent>(e);
		registry.emplace<NameComponent>(e, NameComponent(name));
		return e;
	};

	SUBCASE("ScrollRect > Viewport > Content") {
		const EntityHandle list = named(entt::null, "List");
		auto& sr = registry.emplace<ScrollRectComponent>(list);
		const EntityHandle bar = named(list, "Scrollbar Vertical");
		registry.emplace<ScrollbarComponent>(bar);
		const EntityHandle viewport = named(list, "Viewport");
		const EntityHandle content = named(viewport, "Content");
		named(content, "Row");
		UIEventSystem::ResolveScrollRectReferences(registry, list, sr);
		CHECK(sr.Viewport == viewport);
		CHECK(sr.Content == content);
	}

	SUBCASE("an unnamed masked child is the viewport, its first child the content") {
		const EntityHandle list = named(entt::null, "List");
		auto& sr = registry.emplace<ScrollRectComponent>(list);
		const EntityHandle clip = named(list, "Clip");
		registry.emplace<MaskComponent>(clip);
		const EntityHandle items = named(clip, "Items");
		UIEventSystem::ResolveScrollRectReferences(registry, list, sr);
		CHECK(sr.Viewport == clip);
		CHECK(sr.Content == items);
	}

	SUBCASE("ScrollRect > Content: the scroll rect is its own viewport") {
		const EntityHandle list = named(entt::null, "List");
		auto& sr = registry.emplace<ScrollRectComponent>(list);
		const EntityHandle content = named(list, "Content");
		named(content, "Row");
		UIEventSystem::ResolveScrollRectReferences(registry, list, sr);
		CHECK(sr.Viewport == entt::null);
		CHECK(sr.Content == content);
	}

	SUBCASE("only the content set: its holder under the scroll rect becomes the viewport") {
		const EntityHandle list = named(entt::null, "List");
		auto& sr = registry.emplace<ScrollRectComponent>(list);
		const EntityHandle viewport = named(list, "Frame");
		const EntityHandle content = named(viewport, "Rows");
		sr.Content = content;
		UIEventSystem::ResolveScrollRectReferences(registry, list, sr);
		CHECK(sr.Viewport == viewport);
		CHECK(sr.Content == content);
	}

	SUBCASE("refs to the scroll rect itself or content == viewport are repaired") {
		const EntityHandle list = named(entt::null, "List");
		auto& sr = registry.emplace<ScrollRectComponent>(list);
		const EntityHandle viewport = named(list, "Viewport");
		const EntityHandle content = named(viewport, "Content");
		sr.Content = list;
		sr.Viewport = list;
		UIEventSystem::ResolveScrollRectReferences(registry, list, sr);
		CHECK(sr.Content == content);
		CHECK(sr.Viewport == viewport);

		// What the old first-child fallback saved: both pointing at the same rect.
		sr.Content = viewport;
		sr.Viewport = viewport;
		UIEventSystem::ResolveScrollRectReferences(registry, list, sr);
		CHECK(sr.Content == viewport);
		CHECK(sr.Viewport == entt::null);
		CHECK(sr.Content != sr.Viewport);
	}
}

TEST_CASE("The mouse wheel scrolls the list around the row under the cursor")
{
	entt::registry registry;
	const EntityHandle page = MakeChild(registry, entt::null);
	registry.emplace<ScrollRectComponent>(page).Vertical = true;
	const EntityHandle content = MakeChild(registry, page);
	const EntityHandle row = MakeChild(registry, content);
	registry.emplace<ButtonComponent>(row);

	CHECK(UIEventSystem::WheelScrollTarget(registry, row) == page);
	CHECK(UIEventSystem::WheelScrollTarget(registry, page) == page);

	// A horizontal carousel inside the page leaves the (vertical) wheel to the page.
	const EntityHandle carousel = MakeChild(registry, content);
	auto& carouselScroll = registry.emplace<ScrollRectComponent>(carousel);
	carouselScroll.Vertical = false;
	carouselScroll.Horizontal = true;
	const EntityHandle card = MakeChild(registry, carousel);
	CHECK(UIEventSystem::WheelScrollTarget(registry, card) == page);

	// With no vertical list around it, the carousel takes the wheel.
	const EntityHandle lone = MakeChild(registry, entt::null);
	auto& loneScroll = registry.emplace<ScrollRectComponent>(lone);
	loneScroll.Vertical = false;
	loneScroll.Horizontal = true;
	const EntityHandle loneCard = MakeChild(registry, lone);
	CHECK(UIEventSystem::WheelScrollTarget(registry, loneCard) == lone);

	const EntityHandle notes = MakeChild(registry, content);
	registry.emplace<InputFieldComponent>(notes).Multiline = true;
	CHECK(UIEventSystem::WheelScrollTarget(registry, notes) == entt::null);

	const EntityHandle outside = MakeChild(registry, entt::null);
	CHECK(UIEventSystem::WheelScrollTarget(registry, outside) == entt::null);
}
