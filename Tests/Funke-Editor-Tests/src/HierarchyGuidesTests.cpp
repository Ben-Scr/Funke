#include <doctest/doctest.h>

#include "Gui/HierarchyGuides.hpp"
#include "Gui/EntityIcons.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Gui/HierarchyOrder.hpp"
#include "Gui/SceneHierarchyTooltip.hpp"
#include "Gui/HierarchyRows.hpp"
#include "Gui/HierarchyDropPreview.hpp"
#include "Gui/SceneHierarchyState.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Scene/Entity.hpp"

#include <random>

using namespace Funke;

TEST_CASE("Component icons resolve to the same outlines and category colors in both editors") {
	using namespace ComponentIcons;
	for (const auto* script : { "script", "script_cpp", "script_bolt" })
		CHECK(Glyph(script) == "ui_script");
	CHECK(Resolve("", "AudioManager (C# Script)") == "ui_script");
	CHECK(Resolve("", "Box Collider 3D") == "ui_collider_box_3d");
	CHECK(Resolve("", "Mesh Renderer 2D") == "ui_mesh_2d");
	CHECK(Resolve("", "Mesh Renderer") == "ui_mesh_3d");
	CHECK(Resolve("", "Skinned Mesh Renderer") == "ui_skinned_mesh");
	CHECK(Resolve("", "Planar Reflection") == "ui_planar_reflection");
	CHECK(Resolve("", "Physics Layer") == "ui_physics_layer");
	CHECK(Priority("ui_skinned_mesh") < Priority("ui_animator"));
	CHECK(Resolve("camera", "Camera") == "ui_camera");
	CHECK(Glyph("prefab") == "ui_prefab");
	CHECK(Glyph("file_scene") == "file_scene");
	CHECK(Glyph("file_prefab") == "file_prefab");
	for (bool dark : { true, false }) {
		const auto tint = [dark](std::string_view name) { return Tint(Glyph(name), dark, 0x888888ffu); };
		CHECK(tint("audio_source") == (dark ? 0xffa65cffu : 0xad4a0affu));
		CHECK(tint("script") == (dark ? 0xccadffffu : 0x6b3ab8ffu));
		CHECK(tint("light_spot") == tint("light_point"));
		CHECK(tint("rigidbody_2d") == tint("collider_capsule_3d"));
		CHECK(tint("terrain") == tint("camera"));
		CHECK(tint("ui_physics_layer") == tint("rigidbody_2d"));
		for (const char* mesh : { "mesh_2d", "ui_mesh_3d", "ui_skinned_mesh", "ui_planar_reflection" })
			CHECK(tint(mesh) == tint("camera"));
		CHECK(tint("file_scene") == 0xffffffffu);
	}
}

TEST_CASE("Inspector component icons follow additions and removals in priority order") {
	ComponentRegistry components;
	RegisterBuiltInComponents(components);
	entt::registry registry;
	const auto entity = registry.create();
	const auto icon = [&] { return ComponentIcons::Dominant(components, registry, entity); };
	registry.emplace<Transform2DComponent>(entity);
	CHECK(icon() == "entity");
	registry.emplace<BoxCollider2DComponent>(entity);
	CHECK(icon() == "ui_collider_box_2d");
	registry.emplace<AudioSourceComponent>(entity);
	CHECK(icon() == "ui_audio");
	registry.emplace<Camera2DComponent>(entity);
	CHECK(icon() == "ui_camera");
	registry.remove<Camera2DComponent>(entity);
	CHECK(icon() == "ui_audio");
}

TEST_CASE("Hierarchy icons only mark cameras, lights and audio on ordinary entities") {
	entt::registry registry;
	const auto entity = registry.create();
	const auto icon = [&] { return ComponentIcons::HierarchyGlyph(registry, entity); };
	CHECK(icon().empty());
	registry.emplace<Transform2DComponent>(entity);
	registry.emplace<BoxCollider2DComponent>(entity);
	CHECK(icon().empty());
	registry.emplace<AudioSourceComponent>(entity);
	CHECK(icon() == "ui_audio");
	registry.emplace<Camera2DComponent>(entity);
	CHECK(icon() == "ui_camera");
	registry.remove<Camera2DComponent>(entity);
	CHECK(icon() == "ui_audio");
	registry.remove<AudioSourceComponent>(entity);
	CHECK(icon().empty());

	const auto light = registry.create();
	registry.emplace<PointLightComponent>(light);
	CHECK(ComponentIcons::HierarchyGlyph(registry, light) == "ui_light_point");
	registry.remove<PointLightComponent>(light);
	registry.emplace<SpotLightComponent>(light);
	CHECK(ComponentIcons::HierarchyGlyph(registry, light) == "ui_light_spot");
	registry.remove<SpotLightComponent>(light);
	registry.emplace<DirectionalLightComponent>(light);
	CHECK(ComponentIcons::HierarchyGlyph(registry, light) == "ui_light_sun");
}

TEST_CASE("Hierarchy tooltip shows only the scene name and total entity count") {
	CHECK(SceneHierarchyTooltip("Empty", 0) == "Empty\n0 entities");
	CHECK(SceneHierarchyTooltip("Scene", 1) == "Scene\n1 entity");
	CHECK(SceneHierarchyTooltip("SampleScene", 8) == "SampleScene\n8 entities");
	CHECK(SceneHierarchyTooltip("Scene *", 1500) == "Scene *\n1500 entities");
}

TEST_CASE("Hierarchy root order reflects a drop even after a fresh scan") {
	auto scene = Scene::CreateDetachedScene("Order");
	auto a = scene->CreateEntity("A");
	auto b = scene->CreateEntity("B");
	auto c = scene->CreateEntity("C");
	const std::vector<EntityHandle> order{ c.GetHandle(), a.GetHandle(), b.GetHandle() };
	ApplyHierarchyOrder(*scene, order);
	SceneHierarchyState state;
	state.Update(*scene, {});
	CHECK(state.EntityOrder == order);
}

TEST_CASE("Hierarchy selection fallback follows selection order across filtered and stale rows") {
	auto scene = Scene::CreateDetachedScene("Selection fallback");
	std::vector<EntityHandle> selection;
	for (int i = 0; i < 32; ++i) selection.push_back(scene->CreateEmptyEntity().GetHandle());
	const std::vector<EntityHandle> order{ selection[23], selection[21], selection[28] };
	CHECK(SceneHierarchyState::FindSelectionRow(*scene, order, selection[28], selection) == 2);
	CHECK(SceneHierarchyState::FindSelectionRow(*scene, order, selection[0], selection) == 1);
	scene->DestroyEntity(scene->GetEntity(selection[21]));
	CHECK(SceneHierarchyState::FindSelectionRow(*scene, order, selection[0], selection) == 0);
	selection.resize(5);
	CHECK(SceneHierarchyState::FindSelectionRow(*scene, order, selection[0], selection) == -1);
	CHECK(SceneHierarchyState::FindSelectionRow(*scene, {}, selection[0], selection) == -1);
}

TEST_CASE("Hierarchy drop markers follow expanded subtrees and retain sibling depth") {
	using namespace HierarchyDropUI;
	// A -> B -> C, D; E -> F; G. Dropping after A must not look like a drop before B.
	const std::vector<int> depths{ 0, 1, 2, 1, 0, 1, 0 };
	CHECK(InsertionSlot(depths, 0, Placement::Before) == 0);
	CHECK(InsertionSlot(depths, 0, Placement::After) == 4);
	CHECK(InsertionSlot(depths, 0, Placement::Child) == 4);
	CHECK(InsertionSlot(depths, 1, Placement::After) == 3);
	CHECK(InsertionSlot(depths, 3, Placement::After) == 4);
	CHECK(InsertionSlot(depths, 6, Placement::After) == 7);
	CHECK(InsertionSlot(depths, 6, Placement::Child) == 7);
	const std::vector<int> collapsed{ 0, 0, 1, 0 };
	CHECK(InsertionSlot(collapsed, 0, Placement::Child) == 1);
	CHECK(InsertionSlot(collapsed, 0, Placement::After) == 1);
	CHECK(InsertionSlot({}, 0, Placement::Before) == -1);
	CHECK(InsertionSlot(depths, -1, Placement::After) == -1);
	CHECK(InsertionSlot(depths, 7, Placement::Before) == -1);
}

TEST_CASE("Hierarchy drop zones scale with rows and forbid prefab root siblings") {
	using namespace HierarchyDropUI;
	for (float height : { 13.0f, 26.0f, 39.0f }) {
		const float top = 123.0f;
		CHECK(RowPlacement(top + height * 0.1f, top, top + height) == Placement::Before);
		CHECK(RowPlacement(top + height * 0.5f, top, top + height) == Placement::Child);
		CHECK(RowPlacement(top + height * 0.9f, top, top + height) == Placement::After);
		CHECK(RowPlacement(top + height * 0.1f, top, top + height, true) == Placement::Child);
		CHECK(RowPlacement(top + height * 0.9f, top, top + height, true) == Placement::Child);
	}
}

TEST_CASE("Hierarchy caches keep equal scene IDs and entity handles independent") {
	auto first = Scene::CreateDetachedScene("First");
	auto second = Scene::CreateDetachedScene("Second");
	second->SetSceneId(first->GetSceneId());
	Entity firstRoot = first->CreateEntity("Root");
	Entity firstChild = first->CreateEntity("Child");
	firstChild.SetParent(firstRoot);
	Entity secondRoot = second->CreateEntity("Root");
	Entity secondChild = second->CreateEntity("Child");
	secondChild.SetParent(secondRoot);
	REQUIRE(firstRoot.GetHandle() == secondRoot.GetHandle());
	auto& a = SceneHierarchyState::Get(*first);
	auto& b = SceneHierarchyState::Get(*second);
	CHECK(&a != &b);
	CHECK(a.Update(*first, ""));
	CHECK(b.Update(*second, ""));
	const auto* rows = a.VisibleEntityOrder.data();
	for (int frame = 0; frame < 10; ++frame) {
		CHECK_FALSE(a.Update(*first, ""));
		CHECK_FALSE(b.Update(*second, ""));
	}
	CHECK(a.VisibleEntityOrder.data() == rows);
	a.CollapsedEntities.insert(static_cast<uint32_t>(firstRoot.GetHandle()));
	a.Dirty = true;
	CHECK(a.Update(*first, ""));
	CHECK_FALSE(b.Update(*second, ""));
	CHECK(a.VisibleEntityOrder == std::vector<EntityHandle>{ firstRoot.GetHandle() });
	CHECK(b.VisibleEntityOrder == std::vector<EntityHandle>{ secondRoot.GetHandle(), secondChild.GetHandle() });
}

TEST_CASE("Folding and clearing search restore nested visibility without changing entity order") {
	auto scene = Scene::CreateDetachedScene("Fold");
	Entity root = scene->CreateEntity("Root");
	Entity child = scene->CreateEntity("Child");
	Entity leaf = scene->CreateEntity("Leaf");
	Entity sibling = scene->CreateEntity("Sibling");
	child.SetParent(root);
	leaf.SetParent(child);
	sibling.SetParent(root);
	auto& state = SceneHierarchyState::Get(*scene);
	REQUIRE(state.Update(*scene, ""));
	const auto order = state.EntityOrder;
	state.SetCollapsed(child.GetHandle(), true);
	state.SetCollapsed(root.GetHandle(), true);
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ root.GetHandle() });
	CHECK(state.Update(*scene, "leaf"));
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ leaf.GetHandle() });
	state.SetCollapsed(root.GetHandle(), false);
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ root.GetHandle(), child.GetHandle(), sibling.GetHandle() });
	CHECK(state.VisibleEntityDepths == std::vector<int>{ 0, 1, 1 });
	state.SetCollapsed(child.GetHandle(), false);
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == order);
	CHECK(state.VisibleEntityDepths == std::vector<int>{ 0, 1, 2, 1 });
	CHECK_FALSE(state.Update(*scene, ""));
}

TEST_CASE("Hierarchy folds clip descendants and move the next sibling through a reversible transition") {
	auto scene = Scene::CreateDetachedScene("Animated hierarchy");
	Entity root = scene->CreateEntity("Root");
	Entity child = scene->CreateEntity("Child");
	Entity leaf = scene->CreateEntity("Leaf");
	Entity next = scene->CreateEntity("Next");
	child.SetParent(root);
	leaf.SetParent(child);
	auto& state = SceneHierarchyState::Get(*scene);
	ImGuiContext* context = ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	io.DisplaySize = ImVec2(640, 480);
	io.DeltaTime = 0.02f;
	auto frame = [&] {
		state.Update(*scene, "", io.DeltaTime);
		ImGui::NewFrame();
		ImGui::SetNextWindowSize(io.DisplaySize);
		ImGui::Begin("Entities");
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 1));
		const float top = ImGui::GetCursorScreenPos().y;
		const float clip = ImGui::GetCurrentWindow()->ClipRect.Max.y;
		const HierarchyRows rows(state);
		float nextY = -1;
		rows.Draw([&](int row) {
			const auto entity = state.VisibleEntityOrder[row];
			if (entity == next.GetHandle()) {
				nextY = ImGui::GetCursorScreenPos().y - top;
				CHECK(nextY == rows.Height(0, row));
				CHECK(ImGui::GetCurrentWindow()->ClipRect.Max.y == clip);
				CHECK((context->CurrentItemFlags & ImGuiItemFlags_Disabled) == 0);
			}
			if (entity == leaf.GetHandle() && !state.ActiveFolds().empty()) {
				CHECK(ImGui::GetCurrentWindow()->ClipRect.Max.y < clip);
				CHECK((context->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0);
			}
			ImGui::Dummy(ImVec2(80, ImGui::GetTextLineHeight()));
		});
		CHECK(nextY > 0);
		CHECK(ImGui::GetCursorScreenPos().y - top == rows.Height(0, static_cast<int>(state.VisibleEntityOrder.size())));
		ImGui::PopStyleVar();
		ImGui::End();
		ImGui::Render();
		return nextY;
	};
	const float expanded = frame();
	state.ToggleFold(root.GetHandle());
	CHECK(frame() < expanded);
	const float partial = frame();
	state.ToggleFold(root.GetHandle());
	CHECK(frame() > partial);
	CHECK(frame() == expanded);
	state.ToggleFold(child.GetHandle());
	frame();
	state.ToggleFold(root.GetHandle());
	float last = frame();
	for (int i = 0; i < 8; ++i) {
		const float y = frame();
		CHECK(y <= last);
		last = y;
	}
	CHECK(state.ActiveFolds().empty());
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{root.GetHandle(), next.GetHandle()});
	CHECK(last * 3 == expanded);
	state.ToggleFold(root.GetHandle());
	CHECK(frame() > last);
	for (int i = 0; i < 8; ++i) frame();
	CHECK(frame() == last * 2);
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{root.GetHandle(), child.GetHandle(), next.GetHandle()});
	ImGui::DestroyContext(context);
}

TEST_CASE("Hierarchy folding keeps scrolled subtrees virtualized when their parent is offscreen") {
	auto scene = Scene::CreateDetachedScene("Scrolled tree");
	Entity root = scene->CreateEntity("Root");
	for (int i = 0; i < 128; ++i) scene->CreateEntity("Child").SetParent(root);
	auto& state = SceneHierarchyState::Get(*scene);
	ImGuiContext* context = ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
	io.DisplaySize = ImVec2(640, 480);
	for (int frame = 0; frame < 6; ++frame) {
		if (frame == 1) state.ToggleFold(root.GetHandle());
		state.Update(*scene, "", 0.02f);
		ImGui::NewFrame();
		ImGui::SetNextWindowSize(ImVec2(400, 180));
		if (frame == 1) ImGui::SetNextWindowScroll(ImVec2(0, 250));
		ImGui::Begin("Scrolled hierarchy");
		const HierarchyRows rows(state);
		const float top = ImGui::GetCursorScreenPos().y;
		int submitted = 0;
		int firstVisible = -1;
		rows.Draw([&](int row) {
			++submitted;
			ImGui::Dummy(ImVec2(80, ImGui::GetTextLineHeight()));
			if (firstVisible < 0 && ImGui::IsItemVisible()) firstVisible = row;
		});
		if (frame > 0) CHECK(firstVisible > 10);
		CHECK(submitted > 0);
		CHECK(submitted < 20);
		CHECK(ImGui::GetCursorScreenPos().y - top == rows.Height(0, 129));
		ImGui::End();
		ImGui::Render();
	}
	ImGui::DestroyContext(context);
}

TEST_CASE("Hierarchy search and structural changes settle active folds") {
	auto scene = Scene::CreateDetachedScene("Fold invalidation");
	Entity root = scene->CreateEntity("Root");
	Entity child = scene->CreateEntity("Child");
	child.SetParent(root);
	auto& state = SceneHierarchyState::Get(*scene);
	state.Update(*scene, "");
	state.ToggleFold(root.GetHandle());
	state.Update(*scene, "", 0.01f);
	CHECK_FALSE(state.ActiveFolds().empty());
	state.Update(*scene, "child");
	CHECK(state.ActiveFolds().empty());
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{child.GetHandle()});
	state.Update(*scene, "");
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{root.GetHandle()});
	state.ToggleFold(root.GetHandle());
	state.Update(*scene, "", 0.01f);
	scene->DestroyEntity(child.GetHandle());
	state.Update(*scene, "", 0.01f);
	CHECK(state.ActiveFolds().empty());
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{root.GetHandle()});
}

TEST_CASE("Hierarchy cache invalidates same-count reparents and reused entity slots") {
	auto scene = Scene::CreateDetachedScene("Structural changes");
	Entity root = scene->CreateEntity("Root");
	Entity child = scene->CreateEntity("Child");
	auto& state = SceneHierarchyState::Get(*scene);
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityDepths == std::vector<int>{ 0, 0 });
	child.SetParent(root);
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityDepths == std::vector<int>{ 0, 1 });
	const EntityHandle oldChild = child.GetHandle();
	scene->DestroyEntity(oldChild);
	Entity replacement = scene->CreateEntity("Replacement");
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ root.GetHandle(), replacement.GetHandle() });
	CHECK(state.VisibleEntityDepths == std::vector<int>{ 0, 0 });
	CHECK_FALSE(state.Update(*scene, ""));
	replacement.SetParent(root);
	Entity sibling = scene->CreateEntity("Sibling");
	sibling.SetParent(root);
	state.Update(*scene, "");
	root.GetComponent<HierarchyComponent>().Children = { sibling.GetHandle(), replacement.GetHandle() };
	scene->MarkHierarchyStructureDirty();
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ root.GetHandle(), sibling.GetHandle(), replacement.GetHandle() });
}

TEST_CASE("Hierarchy search clears per scene and observes names edited without structural changes") {
	auto first = Scene::CreateDetachedScene("Search first");
	auto second = Scene::CreateDetachedScene("Search second");
	for (Scene* scene : { first.get(), second.get() }) {
		Entity root = scene->CreateEntity("Root");
		Entity child = scene->CreateEntity("Needle");
		child.SetParent(root);
		auto& state = SceneHierarchyState::Get(*scene);
		state.CollapsedEntities.insert(static_cast<uint32_t>(root.GetHandle()));
		CHECK(state.Update(*scene, "nEeDlE"));
		CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ child.GetHandle() });
		CHECK(state.VisibleEntityDepths == std::vector<int>{ 0 });
		child.GetComponent<NameComponent>().Name = "Renamed";
		CHECK_FALSE(state.Update(*scene, "nEeDlE"));
		CHECK(state.VisibleEntityOrder.empty());
	}
	for (Scene* scene : { first.get(), second.get() }) {
		auto& state = SceneHierarchyState::Get(*scene);
		CHECK(state.Update(*scene, ""));
		CHECK(state.VisibleEntityOrder.size() == 1);
		CHECK(state.EntityOrder.size() == 2);
	}
}

TEST_CASE("Hierarchy cache preserves manual root order and starts fresh with a replacement scene") {
	auto scene = Scene::CreateDetachedScene("Order");
	Entity first = scene->CreateEntity("First");
	Entity second = scene->CreateEntity("Second");
	auto& state = SceneHierarchyState::Get(*scene);
	state.Update(*scene, "");
	state.EntityOrder = { second.GetHandle(), first.GetHandle() };
	state.Dirty = true;
	CHECK(state.Update(*scene, ""));
	Entity third = scene->CreateEntity("Third");
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == std::vector<EntityHandle>{ second.GetHandle(), first.GetHandle(), third.GetHandle() });
	scene.reset();
	scene = Scene::CreateDetachedScene("Order");
	auto& fresh = SceneHierarchyState::Get(*scene);
	CHECK(fresh.EntityOrder.empty());
	CHECK(fresh.CollapsedEntities.empty());
	CHECK(fresh.Update(*scene, ""));
}

TEST_CASE("Hierarchy cache observes equal-size bulk replacement") {
	auto scene = Scene::CreateDetachedScene("Bulk replacement");
	Entity old = scene->CreateEntity("Old");
	auto& state = SceneHierarchyState::Get(*scene);
	state.Update(*scene, "");
	scene->DestroyEntity(old.GetHandle());
	std::vector<EntityHandle> created(1);
	scene->CreateEntitiesBulk(created.size(), created);
	CHECK(state.Update(*scene, ""));
	CHECK(state.VisibleEntityOrder == created);
}

TEST_CASE("Hierarchy guides connect siblings without crossing root boundaries") {
	HierarchyGuides guides;
	const std::vector<int> depths{ 0, 1, 2, 2, 1, 2, 0, 1 };
	guides.Rebuild(depths);
	const std::vector<uint64_t> expectedMasks{ 0, 0, 2, 2, 0, 0, 0, 0 };
	const std::vector<bool> expectedLast{ false, false, false, true, true, true, true, true };
	CHECK(guides.GetContinueMasks() == expectedMasks);
	CHECK(guides.GetLastChildren() == expectedLast);
	guides.Rebuild(std::vector<int>{ 0, 1 });
	CHECK(guides.GetContinueMasks() == std::vector<uint64_t>{ 0, 0 });
	CHECK(guides.GetLastChildren() == std::vector<bool>{ true, true });
	guides.Rebuild({});
	CHECK(guides.GetContinueMasks().empty());
	CHECK(guides.GetLastChildren().empty());
}

TEST_CASE("Hierarchy guides preserve the depth cap and legacy connection layout") {
	std::mt19937 random(8734);
	HierarchyGuides guides;
	for (int iteration = 0; iteration < 30; ++iteration) {
		std::vector<int> depths;
		for (int i = 0; i < 1000; ++i) depths.push_back(static_cast<int>(random() % 75) - 3);
		std::vector<uint64_t> masks(depths.size(), 0);
		std::vector<bool> last(depths.size(), true), siblings;
		for (size_t i = depths.size(); i-- > 0;) {
			const int d = std::clamp(depths[i], 0, 63);
			if (siblings.size() <= static_cast<size_t>(d)) siblings.resize(d + 1, false);
			last[i] = !siblings[d];
			for (int k = 1; k < d; ++k) if (siblings[k]) masks[i] |= (uint64_t{ 1 } << k);
			siblings[d] = true;
			std::fill(siblings.begin() + d + 1, siblings.end(), false);
		}
		guides.Rebuild(depths);
		CHECK(guides.GetContinueMasks() == masks);
		CHECK(guides.GetLastChildren() == last);
	}
}
