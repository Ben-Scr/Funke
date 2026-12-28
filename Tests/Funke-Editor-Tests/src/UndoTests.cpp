// Tests for the editor undo/redo core: UndoStack ordering / redo-invalidation /
// depth cap / merge, and TransformEditCommand restore-by-persistent-id. No ImGui
// or GPU — the gizmo wiring that feeds these is exercised manually.

#include <chrono>
#include <cstdlib>
#include <doctest/doctest.h>

#include "Undo/UndoStack.hpp"
#include "Undo/AssetFileHistory.hpp"
#include "Gui/StringTableDocument.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include <filesystem>
#include "Undo/TransformEditCommand.hpp"
#include "Undo/InspectorEditCommand.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include "Scene/Scene.hpp"
#include "Scene/Entity.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Inspector/PropertyValue.hpp"
#include "Inspector/ScriptCollectionValue.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Inspector/PropertyType.hpp"

using namespace Funke;

namespace {
	// Records how many times it was undone/redone so stack ordering and the
	// depth cap can be asserted without inspecting UndoStack internals.
	struct CountingCommand : public EditCommand {
		int* UndoCount = nullptr;
		int* RedoCount = nullptr;
		bool Mergeable = false;
		std::string Action = "Edit";

		void Undo(Scene&) override { if (UndoCount) ++*UndoCount; }
		void Redo(Scene&) override { if (RedoCount) ++*RedoCount; }
		bool TryMergeWith(const EditCommand&) override { return Mergeable; }
		std::string Label() const override { return Action; }
	};

	std::unique_ptr<CountingCommand> MakeCounting(int* undo, int* redo, bool mergeable = false) {
		auto cmd = std::make_unique<CountingCommand>();
		cmd->UndoCount = undo;
		cmd->RedoCount = redo;
		cmd->Mergeable = mergeable;
		return cmd;
	}

	std::string HistoryFailure(const std::function<std::string()>& apply) {
		try { apply(); }
		catch (const std::exception& error) { return error.what(); }
		FAIL("Expected a blocked asset history operation");
		return {};
	}

	TransformSnapshot FlatSnapshot(const Vec2& pos) {
		// Root entity, so world == local; lets Propagate (which re-derives world
		// from local) leave the asserted world Position untouched.
		TransformSnapshot s;
		s.Position = pos;
		s.LocalPosition = pos;
		return s;
	}
}

TEST_CASE("UndoStack: empty stack reports nothing and Undo/Redo are no-ops") {
	auto scene = Scene::CreateDetachedScene("Undo Empty");
	UndoStack stack;

	CHECK_FALSE(stack.CanUndo());
	CHECK_FALSE(stack.CanRedo());
	CHECK_FALSE(stack.HasHistory());
	std::string reason = "stale reason";
	CHECK_FALSE(stack.CanUndo(&reason));
	CHECK(reason.empty());
	CHECK_FALSE(stack.CanRedo(&reason));
	CHECK(reason.empty());
	CHECK_NOTHROW(stack.Undo(*scene));
	CHECK_NOTHROW(stack.Redo(*scene));
}

TEST_CASE("UndoStack: push/undo/redo invoke the command and flip the flags") {
	auto scene = Scene::CreateDetachedScene("Undo Roundtrip");
	UndoStack stack;
	int undos = 0, redos = 0;

	stack.Push(MakeCounting(&undos, &redos));
	CHECK(stack.CanUndo());
	CHECK_FALSE(stack.CanRedo());

	stack.Undo(*scene);
	CHECK(undos == 1);
	CHECK_FALSE(stack.CanUndo());
	CHECK(stack.CanRedo());

	stack.Redo(*scene);
	CHECK(redos == 1);
	CHECK(stack.CanUndo());
	CHECK_FALSE(stack.CanRedo());
}

TEST_CASE("UndoStack: a fresh push invalidates the redo branch") {
	auto scene = Scene::CreateDetachedScene("Undo RedoClear");
	UndoStack stack;
	int undos = 0, redos = 0;

	stack.Push(MakeCounting(&undos, &redos));
	stack.Undo(*scene);
	REQUIRE(stack.CanRedo());

	stack.Push(MakeCounting(&undos, &redos));
	CHECK_FALSE(stack.CanRedo());
}

TEST_CASE("UndoStack: a null command is ignored") {
	UndoStack stack;
	stack.Push(nullptr);
	CHECK_FALSE(stack.CanUndo());
}

TEST_CASE("UndoStack: mergeable top folds in the next push (single entry)") {
	auto scene = Scene::CreateDetachedScene("Undo Merge");
	UndoStack stack;
	int undos = 0, redos = 0;

	// First command reports mergeable, so the second is folded into it.
	stack.Push(MakeCounting(&undos, &redos, /*mergeable*/ true));
	stack.Push(MakeCounting(&undos, &redos));

	stack.Undo(*scene);
	CHECK(undos == 1);            // only one entry existed
	CHECK_FALSE(stack.CanUndo()); // ...and it's now consumed
}

TEST_CASE("UndoStack: oldest entries drop past the depth cap") {
	auto scene = Scene::CreateDetachedScene("Undo Cap");
	UndoStack stack;
	int undos = 0, redos = 0;

	// Mirrors UndoStack::k_MaxDepth. Push beyond it; only the cap's worth of
	// most-recent commands should remain undoable.
	constexpr int kMaxDepth = 256;
	for (int i = 0; i < kMaxDepth + 10; ++i) {
		stack.Push(MakeCounting(&undos, &redos));
	}

	int undone = 0;
	while (stack.CanUndo()) {
		stack.Undo(*scene);
		++undone;
	}
	CHECK(undone == kMaxDepth);
	CHECK(undos == kMaxDepth);
}

TEST_CASE("SceneUndoHistory: switching scenes preserves independent undo and redo branches") {
	std::shared_ptr<Scene> first = Scene::CreateDetachedScene("Shared name");
	std::shared_ptr<Scene> second = Scene::CreateDetachedScene("Shared name");
	second->SetSceneId(first->GetSceneId());
	SceneUndoHistory history;
	int firstUndos = 0, firstRedos = 0, secondUndos = 0, secondRedos = 0;

	history.ForScene(first).Push(MakeCounting(&firstUndos, &firstRedos));
	history.ForScene(first).Undo(*first);
	history.ForScene(second).Push(MakeCounting(&secondUndos, &secondRedos));

	CHECK(history.ForScene(first).CanRedo());
	CHECK_FALSE(history.ForScene(first).CanUndo());
	CHECK(history.ForScene(second).CanUndo());
	CHECK_FALSE(history.ForScene(second).CanRedo());
	history.ForScene(first).Redo(*first);
	history.ForScene(second).Undo(*second);
	CHECK(firstUndos == 1);
	CHECK(firstRedos == 1);
	CHECK(secondUndos == 1);
	CHECK(secondRedos == 0);
}

TEST_CASE("SceneUndoHistory: closing a scene discards only its history even while an owner remains") {
	std::shared_ptr<Scene> first = Scene::CreateDetachedScene("First");
	std::shared_ptr<Scene> second = Scene::CreateDetachedScene("Second");
	SceneUndoHistory history;
	int undos = 0, redos = 0;
	history.ForScene(first).Push(MakeCounting(&undos, &redos));
	history.ForScene(second).Push(MakeCounting(&undos, &redos));

	const std::vector<std::weak_ptr<Scene>> loaded{ second };
	history.Retain(loaded);
	CHECK_FALSE(history.ForScene(first).CanUndo());
	CHECK(history.ForScene(second).CanUndo());

	history.Forget(second.get());
	CHECK_FALSE(history.ForScene(second).CanUndo());
}

TEST_CASE("SceneUndoHistory: replacement scenes cannot inherit stale commands or retain scene ownership") {
	SceneUndoHistory history;
	int undos = 0, redos = 0;
	std::weak_ptr<Scene> lifetime;
	{
		std::shared_ptr<Scene> original = Scene::CreateDetachedScene("Reloaded");
		lifetime = original;
		history.ForScene(original).Push(MakeCounting(&undos, &redos));
	}
	CHECK(lifetime.expired());

	std::shared_ptr<Scene> replacement = Scene::CreateDetachedScene("Reloaded");
	CHECK_FALSE(history.ForScene(replacement).CanUndo());
	const std::vector<std::weak_ptr<Scene>> loaded{ replacement };
	history.Retain(loaded);
	history.ForScene(replacement).Push(MakeCounting(&undos, &redos));
	history.Clear();
	CHECK_FALSE(history.ForScene(replacement).CanUndo());
	CHECK_FALSE(history.ForScene(replacement).CanRedo());
	CHECK(undos == 0);
}

TEST_CASE("SceneUndoHistory: reload reports loss of undo and redo while loaded scene switches are silent") {
	SceneUndoHistory history;
	std::shared_ptr<Scene> original = Scene::CreateDetachedScene("Reloaded");
	std::shared_ptr<Scene> other = Scene::CreateDetachedScene("Still open");
	int undos = 0, redos = 0;
	history.ForScene(original).Push(MakeCounting(&undos, &redos));
	history.ForScene(original).Push(MakeCounting(&undos, &redos));
	REQUIRE_FALSE(history.ForScene(original).Undo(*original).empty());
	history.ForScene(other).Push(MakeCounting(&undos, &redos));
	const std::vector<std::weak_ptr<Scene>> both{ original, other };
	CHECK(history.Retain(both).empty());
	CHECK(history.ForScene(original).CanUndo());
	CHECK(history.ForScene(original).CanRedo());
	CHECK(history.HasHistory(original.get()));

	std::shared_ptr<Scene> replacement = Scene::CreateDetachedScene("Reloaded");
	replacement->SetSceneId(original->GetSceneId());
	const std::vector<std::weak_ptr<Scene>> reloaded{ replacement, other };
	CHECK(history.Retain(reloaded) == std::vector<std::string>{ "Reloaded" });
	CHECK_FALSE(history.HasHistory(original.get()));
	CHECK_FALSE(history.ForScene(replacement).HasHistory());
	CHECK_FALSE(history.ForScene(replacement).CanUndo());
	CHECK_FALSE(history.ForScene(replacement).CanRedo());
	CHECK(history.ForScene(other).CanUndo());
	CHECK(history.Retain(reloaded).empty());
	CHECK(undos == 1);
	CHECK(redos == 0);
}

TEST_CASE("TransformEditCommand::HasChange is false only when nothing moved") {
	std::vector<TransformEditCommand::Entry> noMove = { { 1, FlatSnapshot({ 2.0f, 3.0f }), FlatSnapshot({ 2.0f, 3.0f }) } };
	std::vector<TransformEditCommand::Entry> moved  = { { 1, FlatSnapshot({ 2.0f, 3.0f }), FlatSnapshot({ 9.0f, 3.0f }) } };

	CHECK_FALSE(TransformEditCommand(std::move(noMove)).HasChange());
	CHECK(TransformEditCommand(std::move(moved)).HasChange());
}

TEST_CASE("SceneUndoHistory: edit branches survive play mutations and restored scene ownership") {
	std::shared_ptr<Scene> edit = Scene::CreateDetachedScene("Level");
	Entity entity = edit->CreateEntity("Player");
	const uint64_t id = edit->GetEntityPersistentID(entity.GetHandle());
	SceneUndoHistory history;
	history.ForScene(edit).Push(std::make_unique<TransformEditCommand>(
		std::vector<TransformEditCommand::Entry>{ { id, FlatSnapshot({ 0, 0 }), FlatSnapshot({ 4, 0 }) } }));
	history.ForScene(edit).Undo(*edit);
	const Json::Value snapshot = SceneSerializer::SerializeScene(*edit);
	UndoStack saved = history.Take(edit);
	CHECK_FALSE(history.ForScene(edit).CanRedo());
	entity.Destroy();
	edit.reset();
	CHECK(history.Retain({}).empty());

	std::shared_ptr<Scene> restored = Scene::CreateDetachedScene("Level");
	REQUIRE(SceneSerializer::DeserializeScene(*restored, snapshot));
	history.Restore(restored, std::move(saved));
	REQUIRE(history.ForScene(restored).CanRedo());
	history.ForScene(restored).Redo(*restored);
	EntityHandle handle = entt::null;
	REQUIRE(restored->TryResolveEntityRef(id, handle));
	CHECK(restored->GetComponent<Transform2DComponent>(handle).Position.x == doctest::Approx(4));
	history.ForScene(restored).Undo(*restored);
	CHECK(restored->GetComponent<Transform2DComponent>(handle).Position.x == doctest::Approx(0));
}

TEST_CASE("TransformEditCommand: Undo restores Before, Redo restores After") {
	auto scene = Scene::CreateDetachedScene("Transform Undo");
	Entity e = scene->CreateEntity("Mover");
	const uint64_t id = scene->GetEntityPersistentID(e.GetHandle());
	REQUIRE(id != 0);

	const Vec2 before{ 1.0f, 2.0f };
	const Vec2 after{ 7.0f, -4.0f };

	std::vector<TransformEditCommand::Entry> entries = { { id, FlatSnapshot(before), FlatSnapshot(after) } };
	TransformEditCommand command(std::move(entries));

	command.Undo(*scene);
	auto& tx = e.GetComponent<Transform2DComponent>();
	CHECK(tx.Position.x == doctest::Approx(before.x));
	CHECK(tx.Position.y == doctest::Approx(before.y));

	command.Redo(*scene);
	CHECK(tx.Position.x == doctest::Approx(after.x));
	CHECK(tx.Position.y == doctest::Approx(after.y));
}

TEST_CASE("TransformEditCommand: each entity is restored to its own snapshot") {
	auto scene = Scene::CreateDetachedScene("Transform Multi");
	Entity a = scene->CreateEntity("A");
	Entity b = scene->CreateEntity("B");
	const uint64_t idA = scene->GetEntityPersistentID(a.GetHandle());
	const uint64_t idB = scene->GetEntityPersistentID(b.GetHandle());

	std::vector<TransformEditCommand::Entry> entries = {
		{ idA, FlatSnapshot({ 10.0f, 0.0f }), FlatSnapshot({ 11.0f, 0.0f }) },
		{ idB, FlatSnapshot({ 20.0f, 0.0f }), FlatSnapshot({ 22.0f, 0.0f }) },
	};
	TransformEditCommand command(std::move(entries));

	command.Undo(*scene);
	CHECK(a.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(10.0f));
	CHECK(b.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(20.0f));

	command.Redo(*scene);
	CHECK(a.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(11.0f));
	CHECK(b.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(22.0f));
}

TEST_CASE("TransformEditCommand: an unresolvable id is skipped, not fatal") {
	auto scene = Scene::CreateDetachedScene("Transform Stale");
	Entity e = scene->CreateEntity("Live");
	const uint64_t liveId = scene->GetEntityPersistentID(e.GetHandle());
	const uint64_t deadId = liveId ^ 0xABCDEFu; // not present in the scene

	std::vector<TransformEditCommand::Entry> entries = {
		{ deadId, FlatSnapshot({ 0.0f, 0.0f }), FlatSnapshot({ 0.0f, 0.0f }) },
		{ liveId, FlatSnapshot({ 5.0f, 5.0f }), FlatSnapshot({ 6.0f, 6.0f }) },
	};
	TransformEditCommand command(std::move(entries));

	CHECK_NOTHROW(command.Undo(*scene));
	CHECK(e.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(5.0f));
}

TEST_CASE("TransformEditCommand: RectTransform2D undo/redo restores authored rect fields") {
	auto scene = Scene::CreateDetachedScene("Rect Undo");
	Entity e = scene->CreateEntity("Panel");
	e.AddComponent<RectTransform2DComponent>();
	const uint64_t id = scene->GetEntityPersistentID(e.GetHandle());
	REQUIRE(id != 0);

	auto& rect = e.GetComponent<RectTransform2DComponent>();
	rect.AnchoredPosition = { 1.0f, 2.0f };
	rect.SizeDelta = { 100.0f, 50.0f };
	rect.LocalScale = { 1.0f, 1.0f };
	const EntityTransformSnapshot before = CaptureEntityTransform(*scene, e.GetHandle());

	rect.AnchoredPosition = { 9.0f, 9.0f };
	rect.SizeDelta = { 300.0f, 80.0f };
	rect.LocalScale = { 2.0f, 2.0f };
	const EntityTransformSnapshot after = CaptureEntityTransform(*scene, e.GetHandle());

	// The capture must select the rect path (not Transform2D), and a real edit registers.
	REQUIRE(before.IsRect);
	REQUIRE(after.IsRect);
	std::vector<TransformEditCommand::Entry> entries = { { id, before, after } };
	TransformEditCommand command(std::move(entries));
	REQUIRE(command.HasChange());

	command.Undo(*scene);
	CHECK(rect.AnchoredPosition.x == doctest::Approx(1.0f));
	CHECK(rect.SizeDelta.x == doctest::Approx(100.0f));
	CHECK(rect.LocalScale.x == doctest::Approx(1.0f));

	command.Redo(*scene);
	CHECK(rect.AnchoredPosition.x == doctest::Approx(9.0f));
	CHECK(rect.SizeDelta.x == doctest::Approx(300.0f));
	CHECK(rect.LocalScale.x == doctest::Approx(2.0f));
}

namespace {
	// Mirrors how a real descriptor's Set writes a scalar field; the command
	// replays exactly this through stored before/after PropertyValues.
	InspectorEditCommand::ApplyFn PositionXSetter() {
		return [](Entity& e, const PropertyValue& v) {
			e.GetComponent<Transform2DComponent>().Position.x = static_cast<float>(v.FloatValue);
		};
	}

	PropertyValue FloatValue(double x) {
		PropertyValue v;
		v.Type = PropertyType::Float;
		v.FloatValue = x;
		return v;
	}
}

TEST_CASE("InspectorEditCommand::HasChange is false only when before == after") {
	std::vector<InspectorEditCommand::Entry> same = { { 1, FloatValue(2.0), FloatValue(2.0) } };
	std::vector<InspectorEditCommand::Entry> diff = { { 1, FloatValue(2.0), FloatValue(5.0) } };

	CHECK_FALSE(InspectorEditCommand(std::move(same), PositionXSetter(), "x").HasChange());
	CHECK(InspectorEditCommand(std::move(diff), PositionXSetter(), "x").HasChange());
}

TEST_CASE("InspectorEditCommand replays the descriptor Set for Undo/Redo") {
	auto scene = Scene::CreateDetachedScene("Inspector Undo");
	Entity e = scene->CreateEntity("Field");
	const uint64_t id = scene->GetEntityPersistentID(e.GetHandle());
	REQUIRE(id != 0);

	std::vector<InspectorEditCommand::Entry> entries = { { id, FloatValue(1.0), FloatValue(9.0) } };
	InspectorEditCommand command(std::move(entries), PositionXSetter(), "Position.x");

	command.Undo(*scene);
	CHECK(e.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(1.0f));

	command.Redo(*scene);
	CHECK(e.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(9.0f));
}

TEST_CASE("InspectorEditCommand restores per-entity values across a multi-select edit") {
	auto scene = Scene::CreateDetachedScene("Inspector Multi");
	Entity a = scene->CreateEntity("A");
	Entity b = scene->CreateEntity("B");

	std::vector<InspectorEditCommand::Entry> entries = {
		{ scene->GetEntityPersistentID(a.GetHandle()), FloatValue(1.0), FloatValue(3.0) },
		{ scene->GetEntityPersistentID(b.GetHandle()), FloatValue(2.0), FloatValue(4.0) },
	};
	InspectorEditCommand command(std::move(entries), PositionXSetter(), "Position.x");

	command.Undo(*scene);
	CHECK(a.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(1.0f));
	CHECK(b.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(2.0f));

	command.Redo(*scene);
	CHECK(a.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(3.0f));
	CHECK(b.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(4.0f));
}

TEST_CASE("InspectorEditCommand skips an unresolvable id without touching live entities") {
	auto scene = Scene::CreateDetachedScene("Inspector Stale");
	Entity e = scene->CreateEntity("Live");
	const uint64_t liveId = scene->GetEntityPersistentID(e.GetHandle());
	const uint64_t deadId = liveId ^ 0x1234u;

	std::vector<InspectorEditCommand::Entry> entries = {
		{ deadId, FloatValue(0.0), FloatValue(0.0) },
		{ liveId, FloatValue(7.0), FloatValue(8.0) },
	};
	InspectorEditCommand command(std::move(entries), PositionXSetter(), "Position.x");

	CHECK_NOTHROW(command.Undo(*scene));
	CHECK(e.GetComponent<Transform2DComponent>().Position.x == doctest::Approx(7.0f));
}

TEST_CASE("Command labels supply the toast text") {
	std::vector<TransformEditCommand::Entry> t = { { 1, FlatSnapshot({ 0.0f, 0.0f }), FlatSnapshot({ 1.0f, 0.0f }) } };
	CHECK(TransformEditCommand(std::move(t), "Move").Label() == "Move");

	std::vector<InspectorEditCommand::Entry> named = { { 1, FloatValue(0.0), FloatValue(1.0) } };
	CHECK(InspectorEditCommand(std::move(named), PositionXSetter(), "Position").Label() == "Edit Position");

	std::vector<InspectorEditCommand::Entry> unnamed = { { 1, FloatValue(0.0), FloatValue(1.0) } };
	CHECK(InspectorEditCommand(std::move(unnamed), PositionXSetter(), "").Label() == "Edit Property");
}

TEST_CASE("UndoStack::Undo/Redo return the affected command's label") {
	auto scene = Scene::CreateDetachedScene("Label Stack");
	Entity e = scene->CreateEntity("E");
	const uint64_t id = scene->GetEntityPersistentID(e.GetHandle());

	UndoStack stack;
	std::vector<TransformEditCommand::Entry> entries = { { id, FlatSnapshot({ 0.0f, 0.0f }), FlatSnapshot({ 5.0f, 0.0f }) } };
	stack.Push(std::make_unique<TransformEditCommand>(std::move(entries), "Move"));

	CHECK(stack.Undo(*scene) == "Move");
	CHECK(stack.Redo(*scene) == "Move");
	CHECK(stack.Undo(*scene) == "Move");
	CHECK(stack.Undo(*scene).empty()); // nothing left
}

TEST_CASE("UndoStack: linked edits wait for both histories and execute exactly once") {
	auto scene = Scene::CreateDetachedScene("Linked history");
	UndoStack a, b;
	int undos = 0, redos = 0, newerUndos = 0;
	a.PushLinked(b, MakeCounting(&undos, &redos));
	b.Push(MakeCounting(&newerUndos, nullptr));
	CHECK_FALSE(a.CanUndo());
	CHECK(a.Undo(*scene).empty());
	b.Undo(*scene);
	CHECK(newerUndos == 1);
	REQUIRE(a.CanUndo());
	a.Undo(*scene);
	CHECK(undos == 1);
	CHECK_FALSE(b.CanUndo());
	REQUIRE(b.CanRedo());
	b.Redo(*scene);
	CHECK(redos == 1);
	CHECK_FALSE(a.CanRedo());
	CHECK(b.CanRedo());
	b.Redo(*scene);
	CHECK_FALSE(a.CanUndo());
}

TEST_CASE("UndoStack: linked history survives moves and cannot replay after partner clear") {
	auto scene = Scene::CreateDetachedScene("Linked lifetime");
	UndoStack a, b;
	int undos = 0;
	a.PushLinked(b, MakeCounting(&undos, nullptr));
	UndoStack moved = std::move(b);
	REQUIRE(a.CanUndo());
	a.Undo(*scene);
	CHECK(moved.CanRedo());
	moved.Clear();
	CHECK_FALSE(a.CanRedo());
	CHECK(a.Redo(*scene).empty());
	CHECK(undos == 1);
}

TEST_CASE("UndoStack: linked diagnostics name the partner and preceding undo and redo steps") {
	std::shared_ptr<Scene> source = Scene::CreateDetachedScene("Source");
	std::shared_ptr<Scene> target = Scene::CreateDetachedScene("Target");
	SceneUndoHistory histories;
	auto& a = histories.ForScene(source);
	auto& b = histories.ForScene(target);
	int linkedUndos = 0, linkedRedos = 0, otherUndos = 0, otherRedos = 0;
	auto pushEdit = [&](UndoStack& stack, const char* label) {
		auto command = MakeCounting(&otherUndos, &otherRedos);
		command->Action = label;
		stack.Push(std::move(command));
	};
	pushEdit(b, "Older target edit");
	a.PushLinked(b, MakeCounting(&linkedUndos, &linkedRedos));
	pushEdit(a, "Newer source edit");
	pushEdit(b, "First target edit");
	pushEdit(b, "Second target edit");
	REQUIRE(a.Undo(*source) == "Newer source edit");
	std::string reason;
	CHECK_FALSE(a.CanUndo(&reason));
	CHECK(reason.find("Undo 2 preceding step(s) in scene 'Target'") != std::string::npos);
	CHECK(reason.find("Second target edit") != std::string::npos);
	CHECK(a.Undo(*source).empty());
	CHECK(a.GetLastError() == reason);
	CHECK(a.HasHistory());
	CHECK(linkedUndos == 0);
	CHECK(otherUndos == 1);
	REQUIRE(b.Undo(*target) == "Second target edit");
	REQUIRE(b.Undo(*target) == "First target edit");
	CHECK(a.CanUndo(&reason));
	CHECK(reason.empty());
	REQUIRE_FALSE(a.Undo(*source).empty());
	CHECK(a.GetLastError().empty());
	CHECK(linkedUndos == 1);
	REQUIRE(b.Undo(*target) == "Older target edit");
	CHECK_FALSE(a.CanRedo(&reason));
	CHECK(reason.find("Redo 1 preceding step(s) in scene 'Target'") != std::string::npos);
	CHECK(reason.find("Older target edit") != std::string::npos);
	CHECK(a.Redo(*source).empty());
	CHECK(a.GetLastError() == reason);
	CHECK(linkedRedos == 0);
	CHECK(otherRedos == 0);
	REQUIRE(b.Redo(*target) == "Older target edit");
	CHECK(a.CanRedo(&reason));
	CHECK(reason.empty());
	REQUIRE_FALSE(a.Redo(*source).empty());
	CHECK(linkedRedos == 1);
	CHECK(a.GetLastError().empty());
}

TEST_CASE("UndoStack: discarded partner histories keep the local linked entry blocked") {
	std::shared_ptr<Scene> source = Scene::CreateDetachedScene("Source");
	std::shared_ptr<Scene> target = Scene::CreateDetachedScene("Target");
	SceneUndoHistory histories;
	auto& a = histories.ForScene(source);
	auto& b = histories.ForScene(target);
	int undos = 0, redos = 0;
	a.PushLinked(b, MakeCounting(&undos, &redos));
	bool redo = false;
	SUBCASE("undo after partner clear") { b.Clear(); }
	SUBCASE("redo after partner clear") {
		REQUIRE_FALSE(a.Undo(*source).empty());
		b.Clear();
		redo = true;
	}
	SUBCASE("partner history removed while scene stays alive") { histories.Forget(target.get()); }
	SUBCASE("partner reopened with the same name and id") {
		const auto id = target->GetSceneId();
		histories.Forget(target.get());
		target.reset();
		target = Scene::CreateDetachedScene("Target");
		target->SetSceneId(id);
		CHECK_FALSE(histories.ForScene(target).HasHistory());
	}
	std::string reason;
	CHECK_FALSE((redo ? a.CanRedo(&reason) : a.CanUndo(&reason)));
	CHECK(reason.find("Target") != std::string::npos);
	CHECK_FALSE(reason.empty());
	for (int i = 0; i < 2; ++i) {
		CHECK((redo ? a.Redo(*source) : a.Undo(*source)).empty());
		CHECK(a.GetLastError() == reason);
		CHECK(a.HasHistory());
	}
	CHECK(undos == (redo ? 1 : 0));
	CHECK(redos == 0);
}

namespace {
	struct AssetHistoryFixture {
		std::filesystem::path Root;
		std::filesystem::path Assets;
		AssetFileHistory History;
		AssetHistoryFixture(std::filesystem::path root = Path::CanonicalIdentity(std::filesystem::temp_directory_path())
			/ ("FunkeAssetUndo-" + std::to_string(static_cast<uint64_t>(Funke::UUID()))))
			: Root(std::move(root)), Assets(Root / "Assets") {
			std::filesystem::create_directories(Assets);
			auto project = std::make_unique<FunkeProject>();
			project->RootDirectory = Path::ToUtf8(Root);
			project->AssetsDirectory = Path::ToUtf8(Assets);
			ProjectManager::SetCurrentProject(std::move(project));
			AssetRegistry::Sync();
			History.Initialize(Assets);
		}
		~AssetHistoryFixture() {
			History.Clear();
			ProjectManager::SetCurrentProject(nullptr);
			std::error_code error;
			std::filesystem::remove_all(Root, error);
		}
		uint64_t Create(const std::filesystem::path& path, const std::string& bytes = "asset content") {
			std::filesystem::create_directories(path.parent_path());
			REQUIRE(File::WriteAllText(Path::ToUtf8(path), bytes));
			const auto id = AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(path));
			REQUIRE(id != 0);
			return id;
		}
		static std::filesystem::path Meta(std::filesystem::path path) { path += ".meta"; return path; }
		void Delete(const std::filesystem::path& path) {
			std::filesystem::remove_all(path);
			std::filesystem::remove(Meta(path));
			AssetRegistry::ForgetAssetPathIncremental(Path::ToUtf8(path));
		}
	};
}

TEST_CASE("String table creation restores its registered identity on redo") {
	AssetHistoryFixture f;
	StringTableDocument table;
	REQUIRE(table.Create(f.Assets / "Localization", "de", "Deutsch"));
	REQUIRE(table.Set("menu.play", "Spielen"));
	REQUIRE(table.Save(f.History));
	const auto path = Path::ToUtf8(table.Path());
	REQUIRE(std::filesystem::exists(f.Meta(table.Path())));
	const auto id = AssetRegistry::GetOrCreateAssetUUID(path);
	REQUIRE(id != 0);
	for (int i = 0; i < 2; ++i) {
		REQUIRE(f.History.Undo() == "Edit String Table");
		CHECK_FALSE(std::filesystem::exists(table.Path()));
		CHECK_FALSE(std::filesystem::exists(f.Meta(table.Path())));
		REQUIRE(f.History.Redo() == "Edit String Table");
		CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == table.Path());
		CHECK(File::ReadAllText(path).find("Spielen") != std::string::npos);
	}
}

TEST_CASE("Asset history: rename restores exact metadata and registry identity on repeated undo redo") {
	AssetHistoryFixture f;
	const auto oldPath = f.Assets / "old.png", newPath = f.Assets / "new.png";
	const auto id = f.Create(oldPath);
	auto meta = AssetRegistry::ReadTextureMeta(Path::ToUtf8(oldPath));
	meta.HasImportBlock = true;
	meta.Import.FilterMode = Filter::Point;
	REQUIRE(AssetRegistry::WriteTextureMeta(Path::ToUtf8(oldPath), meta));
	const auto metadata = File::ReadAllText(Path::ToUtf8(f.Meta(oldPath)));
	auto edit = f.History.Begin({ Path::ToUtf8(oldPath), Path::ToUtf8(newPath) }, "Rename Asset");
	REQUIRE(AssetFileHistory::MoveAsset(oldPath, newPath));
	REQUIRE(AssetRegistry::RestorePathsIncremental({ Path::ToUtf8(oldPath), Path::ToUtf8(newPath) }));
	f.History.Commit(edit);
	for (int i = 0; i < 3; ++i) {
		CHECK(f.History.Undo() == "Rename Asset");
		CHECK(std::filesystem::exists(oldPath));
		CHECK_FALSE(std::filesystem::exists(newPath));
		CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(oldPath))) == metadata);
		CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == oldPath);
		CHECK(f.History.Redo() == "Rename Asset");
		CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == newPath);
		CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(newPath))) == metadata);
	}
}

TEST_CASE("Asset history: CSharp file move and undo preserve declarations metadata and source path") {
	AssetHistoryFixture f;
	const auto original = f.Assets / "Player.cs";
	const auto moved = f.Assets / "Movement" / "PlayerMovement.cs";
	const std::string source = "namespace Game { class Player : Funke.EntityScript {} class Helper {} }";
	const auto id = f.Create(original, source);
	const auto metadata = File::ReadAllText(Path::ToUtf8(f.Meta(original)));
	std::filesystem::create_directories(moved.parent_path());
	auto edit = f.History.Begin({Path::ToUtf8(original), Path::ToUtf8(moved)}, "Move Script");
	REQUIRE(AssetFileHistory::MoveAsset(original, moved));
	REQUIRE(AssetRegistry::RestorePathsIncremental({Path::ToUtf8(original), Path::ToUtf8(moved)}));
	f.History.Commit(edit);
	CHECK(File::ReadAllText(Path::ToUtf8(moved)) == source);
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == moved);
	CHECK(f.History.Undo() == "Move Script");
	CHECK(File::ReadAllText(Path::ToUtf8(original)) == source);
	CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(original))) == metadata);
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == original);
	CHECK_FALSE(std::filesystem::exists(moved));
	CHECK(f.History.Redo() == "Move Script");
	CHECK(File::ReadAllText(Path::ToUtf8(moved)) == source);
	CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(moved))) == metadata);
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == moved);
}

TEST_CASE("Asset history: deleting a folder restores nested assets and empty directories") {
	AssetHistoryFixture f;
	const auto folder = f.Assets / "Folder";
	const auto file = folder / "Nested" / "sound.wav";
	const auto id = f.Create(file);
	std::filesystem::create_directories(folder / "Empty");
	auto edit = f.History.Begin({ Path::ToUtf8(folder), Path::ToUtf8(file) }, "Delete Assets");
	std::filesystem::remove_all(folder);
	AssetRegistry::ForgetAssetPathIncremental(Path::ToUtf8(file));
	f.History.Commit(edit);
	CHECK(f.History.Undo() == "Delete Assets");
	CHECK(std::filesystem::is_directory(folder / "Empty"));
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == file);
	CHECK(f.History.Redo() == "Delete Assets");
	CHECK_FALSE(std::filesystem::exists(folder));
	CHECK(AssetRegistry::ResolvePath(id).empty());
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Asset history: long recovery paths preserve folder contents metadata and repeated undo redo") {
	const auto base = Path::CanonicalIdentity(std::filesystem::temp_directory_path())
		/ ("FunkeLongUndo-" + std::to_string(static_cast<uint64_t>(Funke::UUID())));
	REQUIRE(base.native().size() < 214);
	struct Cleanup {
		std::filesystem::path Root;
		~Cleanup() { std::error_code error; std::filesystem::remove_all(Root, error); }
	} cleanup{base};
	AssetHistoryFixture f(base / std::string(214 - base.native().size(), 'p'));
	const auto folder = f.Assets / "Folder";
	const auto file = folder / "Nested" / "sound.wav";
	REQUIRE(f.Meta(file).native().size() < 260);
	const auto id = f.Create(file, "original bytes");
	const auto metadata = File::ReadAllText(Path::ToUtf8(f.Meta(file)));
	std::filesystem::create_directories(folder / "Empty");
	auto edit = f.History.Begin({Path::ToUtf8(folder)}, "Delete Assets");
	f.Delete(folder);
	AssetRegistry::ForgetAssetPathIncremental(Path::ToUtf8(file));
	f.History.Commit(edit);
	for (int i = 0; i < 3; ++i) {
		REQUIRE(f.History.Undo() == "Delete Assets");
		CHECK(File::ReadAllText(Path::ToUtf8(file)) == "original bytes");
		CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(file))) == metadata);
		CHECK(std::filesystem::is_directory(folder / "Empty"));
		CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == file);
		REQUIRE(f.History.Redo() == "Delete Assets");
		CHECK_FALSE(std::filesystem::exists(folder));
		CHECK(AssetRegistry::ResolvePath(id).empty());
	}
}
#endif

TEST_CASE("Asset history preserves two Unicode paths and their metadata across undo and redo") {
	AssetHistoryFixture f(Path::CanonicalIdentity(std::filesystem::temp_directory_path())
		/ Path::FromUtf8("Projekt-音-" + std::to_string(static_cast<uint64_t>(Funke::UUID()))));
	const auto a = f.Assets / Path::FromUtf8("猫.txt");
	const auto b = f.Assets / Path::FromUtf8("犬.txt");
	const auto idA = f.Create(a, "cat");
	const auto idB = f.Create(b, "dog");
	const auto metaA = File::ReadAllText(Path::ToUtf8(f.Meta(a)));
	const auto metaB = File::ReadAllText(Path::ToUtf8(f.Meta(b)));
	REQUIRE(idA != idB);
	auto edit = f.History.Begin({ Path::ToUtf8(a), Path::ToUtf8(b) }, "Unicode");
	REQUIRE(File::WriteAllText(Path::ToUtf8(a), "one"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(b), "two"));
	f.History.Commit(edit);
	for (bool redo : { false, true }) {
		REQUIRE((redo ? f.History.Redo() : f.History.Undo()) == "Unicode");
		CHECK(File::ReadAllText(Path::ToUtf8(a)) == (redo ? "one" : "cat"));
		CHECK(File::ReadAllText(Path::ToUtf8(b)) == (redo ? "two" : "dog"));
		CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(a))) == metaA);
		CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(b))) == metaB);
		CHECK(Path::FromUtf8(AssetRegistry::ResolvePath(idA)) == a);
		CHECK(Path::FromUtf8(AssetRegistry::ResolvePath(idB)) == b);
	}
}

TEST_CASE("Asset history: existing file or orphan metadata blocks restore without overwriting") {
	AssetHistoryFixture f;
	const auto path = f.Assets / "asset.png";
	f.Create(path);
	auto edit = f.History.Begin({ Path::ToUtf8(path) }, "Delete Asset");
	f.Delete(path);
	f.History.Commit(edit);
	SUBCASE("file collision") { REQUIRE(File::WriteAllText(Path::ToUtf8(path), "external")); }
	SUBCASE("metadata collision") { REQUIRE(File::WriteAllText(Path::ToUtf8(f.Meta(path)), "external")); }
	const auto conflict = std::filesystem::exists(path) ? path : f.Meta(path);
	const auto error = HistoryFailure([&]() { return f.History.Undo(); });
	CHECK(error.find("new file or directory") != std::string::npos);
	CHECK(error.find(Path::ToUtf8(conflict)) != std::string::npos);
	CHECK(f.History.CanUndo());
	CHECK_FALSE(f.History.CanRedo());
	CHECK(File::ReadAllText(Path::ToUtf8(conflict)) == "external");
	std::filesystem::remove(conflict);
	CHECK_FALSE(f.History.Undo().empty());
	CHECK(File::ReadAllText(Path::ToUtf8(path)) == "asset content");
}

TEST_CASE("Asset history: deferred publication records a batch with sidecars as one step") {
	AssetHistoryFixture f;
	const auto a = f.Assets / "a.txt", b = f.Assets / "b.txt";
	const auto first = f.Create(a, "first");
	const auto second = f.Create(b, "second");
	auto change = f.History.PrepareCreated({ Path::ToUtf8(a), Path::ToUtf8(b) }, "Duplicate Assets");
	REQUIRE(change);
	CHECK_FALSE(f.History.CanUndo());
	f.History.Publish(change);
	REQUIRE(f.History.Undo() == "Duplicate Assets");
	CHECK_FALSE(f.History.CanUndo());
	for (const auto& file : { a, b }) {
		CHECK_FALSE(std::filesystem::exists(file));
		CHECK_FALSE(std::filesystem::exists(f.Meta(file)));
	}
	REQUIRE(f.History.Redo() == "Duplicate Assets");
	CHECK(AssetRegistry::GetGUID(Path::ToUtf8(a)) == first);
	CHECK(AssetRegistry::GetGUID(Path::ToUtf8(b)) == second);
}

TEST_CASE("Asset history: changed files and added directory children block undo") {
	AssetHistoryFixture f;
	const auto folder = f.Assets / "Imported", file = folder / "file.txt";
	f.Create(file);
	f.History.RecordCreated({ Path::ToUtf8(folder) }, "Import Assets");
	SUBCASE("edited file") { REQUIRE(File::WriteAllText(Path::ToUtf8(file), "edited")); }
	SUBCASE("new file") { REQUIRE(File::WriteAllText(Path::ToUtf8(folder / "external.txt"), "external")); }
	const auto error = HistoryFailure([&]() { return f.History.Undo(); });
	CHECK(error.find("contents changed outside this history") != std::string::npos);
	CHECK(error.find(Path::ToUtf8(folder)) != std::string::npos);
	CHECK(std::filesystem::exists(file));
	CHECK(f.History.CanUndo());
}

TEST_CASE("Asset history: rename and move diagnose external changes and retain both retry directions") {
	AssetHistoryFixture f;
	const auto from = f.Assets / "original.txt";
	auto to = f.Assets / "renamed.txt";
	std::string label = "Rename Asset";
	SUBCASE("rename") {}
	SUBCASE("move") {
		to = f.Assets / "Folder" / "original.txt";
		std::filesystem::create_directories(to.parent_path());
		label = "Move Asset";
	}
	const auto id = f.Create(from);
	const auto metadata = File::ReadAllText(Path::ToUtf8(f.Meta(from)));
	auto edit = f.History.Begin({ Path::ToUtf8(from), Path::ToUtf8(to) }, label);
	REQUIRE(AssetFileHistory::MoveAsset(from, to));
	REQUIRE(AssetRegistry::RestorePathsIncremental({ Path::ToUtf8(from), Path::ToUtf8(to) }));
	f.History.Commit(edit);
	for (const bool redo : { false, true }) {
		const auto current = redo ? from : to;
		const auto destination = redo ? to : from;
		auto apply = [&]() { return redo ? f.History.Redo() : f.History.Undo(); };
		REQUIRE(File::WriteAllText(Path::ToUtf8(current), "external edit"));
		for (int attempt = 0; attempt < 2; ++attempt) {
			const auto error = HistoryFailure(apply);
			CHECK(error.find("contents changed outside this history") != std::string::npos);
			CHECK(error.find(Path::ToUtf8(current)) != std::string::npos);
			CHECK(File::ReadAllText(Path::ToUtf8(current)) == "external edit");
			CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(current))) == metadata);
			CHECK_FALSE(std::filesystem::exists(destination));
			CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == current);
			CHECK(f.History.CanUndo() == !redo);
			CHECK(f.History.CanRedo() == redo);
		}
		REQUIRE(File::WriteAllText(Path::ToUtf8(current), "asset content"));
		REQUIRE(File::WriteAllText(Path::ToUtf8(destination), "external new file"));
		const auto collision = HistoryFailure(apply);
		CHECK(collision.find("new file or directory") != std::string::npos);
		CHECK(collision.find(Path::ToUtf8(destination)) != std::string::npos);
		CHECK(File::ReadAllText(Path::ToUtf8(destination)) == "external new file");
		CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == current);
		std::filesystem::remove(destination);
		REQUIRE(apply() == label);
		CHECK(File::ReadAllText(Path::ToUtf8(destination)) == "asset content");
		CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(destination))) == metadata);
		CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == destination);
		CHECK_FALSE(std::filesystem::exists(current));
	}
}

TEST_CASE("Asset history: missing files and changed types explain the blocked path") {
	AssetHistoryFixture f;
	const auto path = f.Assets / "asset.txt";
	f.Create(path);
	f.History.RecordCreated({ Path::ToUtf8(path) }, "Create Asset");
	std::filesystem::remove(path);
	std::string reason;
	SUBCASE("missing file") { reason = "is missing"; }
	SUBCASE("file replaced by directory") {
		std::filesystem::create_directory(path);
		reason = "file type has changed";
	}
	const auto error = HistoryFailure([&]() { return f.History.Undo(); });
	CHECK(error.find(reason) != std::string::npos);
	CHECK(error.find(Path::ToUtf8(path)) != std::string::npos);
	CHECK(f.History.CanUndo());
	CHECK_FALSE(f.History.CanRedo());
}

TEST_CASE("Asset history: registry GUID collision rolls back filesystem publication") {
	AssetHistoryFixture f;
	const auto path = f.Assets / "asset.png", conflict = f.Assets / "other.png";
	const auto id = f.Create(path);
	const auto metadata = File::ReadAllText(Path::ToUtf8(f.Meta(path)));
	auto edit = f.History.Begin({ Path::ToUtf8(path) }, "Delete Asset");
	f.Delete(path);
	f.History.Commit(edit);
	REQUIRE(File::WriteAllText(Path::ToUtf8(conflict), "external"));
	REQUIRE(File::WriteAllText(Path::ToUtf8(f.Meta(conflict)), metadata));
	REQUIRE(AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(conflict)) == id);
	CHECK_THROWS(f.History.Undo());
	CHECK_FALSE(std::filesystem::exists(path));
	CHECK_FALSE(std::filesystem::exists(f.Meta(path)));
	CHECK(File::ReadAllText(Path::ToUtf8(conflict)) == "external");
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == conflict);
	f.Delete(conflict);
	CHECK_FALSE(f.History.Undo().empty());
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == path);
}

TEST_CASE("Asset history: failure after parking files restores current state and allows retry") {
	AssetHistoryFixture f;
	const auto parent = f.Assets / "Parent";
	const auto from = parent / "asset.txt", to = f.Assets / "moved.txt";
	const auto id = f.Create(from);
	auto edit = f.History.Begin({ Path::ToUtf8(from), Path::ToUtf8(to) }, "Move Asset");
	REQUIRE(AssetFileHistory::MoveAsset(from, to));
	REQUIRE(AssetRegistry::RestorePathsIncremental({ Path::ToUtf8(from), Path::ToUtf8(to) }));
	f.History.Commit(edit);
	std::filesystem::remove(parent);
	CHECK_THROWS(f.History.Undo());
	for (const auto& entry : std::filesystem::directory_iterator(edit->Storage)) {
		const auto name = entry.path().filename();
		CHECK((name == "before" || name == "after"));
	}
	CHECK(std::filesystem::exists(to));
	CHECK(std::filesystem::exists(f.Meta(to)));
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == to);
	std::filesystem::create_directory(parent);
	CHECK_FALSE(f.History.Undo().empty());
	CHECK(std::filesystem::path(AssetRegistry::ResolvePath(id)) == from);
}

TEST_CASE("Asset history: create redo never replaces a later file and new edits discard redo") {
	AssetHistoryFixture f;
	const auto path = f.Assets / "created.txt";
	const auto id = f.Create(path);
	f.History.RecordCreated({ Path::ToUtf8(path) }, "Create Asset");
	REQUIRE_FALSE(f.History.Undo().empty());
	REQUIRE(File::WriteAllText(Path::ToUtf8(path), "external"));
	const auto error = HistoryFailure([&]() { return f.History.Redo(); });
	CHECK(error.find("new file or directory") != std::string::npos);
	CHECK(error.find(Path::ToUtf8(path)) != std::string::npos);
	CHECK(f.History.CanRedo());
	CHECK_FALSE(f.History.CanUndo());
	CHECK(File::ReadAllText(Path::ToUtf8(path)) == "external");
	std::filesystem::remove(path);
	CHECK_FALSE(f.History.Redo().empty());
	CHECK(AssetRegistry::GetGUID(Path::ToUtf8(path)) == id);
	f.History.Undo();
	const auto next = f.Assets / "next.txt";
	f.Create(next);
	f.History.RecordCreated({ Path::ToUtf8(next) }, "Create Another Asset");
	CHECK_FALSE(f.History.CanRedo());
}

TEST_CASE("Asset history: initial move refuses a destination sidecar collision") {
	AssetHistoryFixture f;
	const auto from = f.Assets / "original.png", to = f.Assets / "occupied.png";
	f.Create(from);
	REQUIRE(File::WriteAllText(Path::ToUtf8(f.Meta(to)), "existing metadata"));
	CHECK_FALSE(AssetFileHistory::MoveAsset(from, to));
	CHECK(std::filesystem::exists(from));
	CHECK(std::filesystem::exists(f.Meta(from)));
	CHECK_FALSE(std::filesystem::exists(to));
	CHECK(File::ReadAllText(Path::ToUtf8(f.Meta(to))) == "existing metadata");
}

#if defined(FNK_PLATFORM_MACOS)
TEST_CASE("Asset history: macOS system aliases support move and undo") {
	AssetHistoryFixture f(std::filesystem::path("/tmp") / ("FunkeAssetUndo-" + std::to_string(static_cast<uint64_t>(Funke::UUID()))));
	const auto from = f.Assets / "asset.txt", to = f.Assets / "renamed.txt";
	f.Create(from);
	auto edit = f.History.Begin({ Path::ToUtf8(from), Path::ToUtf8(to) }, "Rename Asset");
	REQUIRE(AssetFileHistory::MoveAsset(from, to));
	REQUIRE(AssetRegistry::RestorePathsIncremental({ Path::ToUtf8(from), Path::ToUtf8(to) }));
	f.History.Commit(edit);
	CHECK(f.History.Undo() == "Rename Asset");
	CHECK(File::ReadAllText(Path::ToUtf8(from)) == "asset content");
	CHECK(f.History.Redo() == "Rename Asset");
	CHECK(File::ReadAllText(Path::ToUtf8(to)) == "asset content");
}
#endif

#if defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_LINUX)
TEST_CASE("Asset history: links inside assets remain forbidden") {
	AssetHistoryFixture f;
	const auto outside = f.Root / "Outside", link = f.Assets / "Linked";
	std::filesystem::create_directories(outside);
	const auto original = outside / "asset.txt";
	REQUIRE(File::WriteAllText(Path::ToUtf8(original), "outside content"));
	std::filesystem::create_directory_symlink(outside, link);
	CHECK_THROWS(f.History.Begin({ Path::ToUtf8(link / "asset.txt") }, "Delete Asset"));
	CHECK_FALSE(AssetFileHistory::MoveAsset(link / "asset.txt", f.Assets / "moved.txt"));
	CHECK_FALSE(AssetFileHistory::MoveAsset(original, link / "new.txt"));
	CHECK(File::ReadAllText(Path::ToUtf8(original)) == "outside content");
	CHECK_FALSE(std::filesystem::exists(outside / "new.txt"));
}
#endif


TEST_CASE("Structured collections: dictionary validation preserves keys and deterministic order") {
    const std::string valid = R"({"version":1,"kind":"dictionary","leaf":"int","comparer":"ordinal","items":[["z","1"],["","2"],["A","3"],["a","4"],["\u00e4\ud83d\ude00","5"]]})";
    Json::Value root;
    std::string error;
    REQUIRE(ScriptCollectionValue::Decode(PropertyType::Dictionary, valid, PropertyType::Int32, root, error));
    const std::string canonical = ScriptCollectionValue::Encode(root);
    std::reverse(root.FindMember("items")->GetArray().begin(), root.FindMember("items")->GetArray().end());
    CHECK(ScriptCollectionValue::Encode(root) == canonical);
    for (const auto& entries : {R"([["same","1"],["same","2"]])", R"([[null,"1"]])", R"([["a","bad"]])", R"([["a","2147483648"]])"}) {
        std::string invalid = R"({"version":1,"kind":"dictionary","leaf":"int","comparer":"ordinal","items":)" + std::string(entries) + "}";
        CHECK_FALSE(ScriptCollectionValue::Decode(PropertyType::Dictionary, invalid, PropertyType::Int32, root, error));
        CHECK_FALSE(error.empty());
    }
    CHECK_FALSE(ScriptCollectionValue::Decode(PropertyType::Dictionary,
        R"({"version":1,"kind":"dictionary","leaf":"int","comparer":"unsupported","items":[]})", PropertyType::Int32, root, error));
    CHECK(error.find("StringComparer.Ordinal") != std::string::npos);
    for (const auto* version : {"1.5", "1.0", "2", "\"1\""}) {
        const std::string invalid = std::string(R"({"version":)") + version
            + R"(,"kind":"nestedList","leaf":"int","items":[]})";
        CHECK_FALSE(ScriptCollectionValue::Decode(PropertyType::NestedList, invalid, PropertyType::Int32, root, error));
    }
    REQUIRE(ScriptCollectionValue::Decode(PropertyType::NestedList,
        R"({"version":1,"kind":"nestedList","leaf":"int","items":null})", PropertyType::Int32, root, error));
    CHECK(error.empty());
    REQUIRE(ScriptCollectionValue::Decode(PropertyType::NestedList,
        R"({"version":1,"kind":"nestedList","leaf":"float","items":[null,[],["1.25","-7"]]})", PropertyType::Float, root, error));
    CHECK(root.FindMember("items")->GetArray()[0].IsNull());
    CHECK(root.FindMember("items")->GetArray()[1].GetArray().empty());
    CHECK_FALSE(ScriptCollectionValue::Decode(PropertyType::NestedList,
        R"({"version":1,"kind":"nestedList","leaf":"float","items":[[["1"]]]})", PropertyType::Float, root, error));
}

TEST_CASE("Structured collections: inspector undo restores null lists and complete dictionaries") {
    auto scene = Scene::CreateDetachedScene("Collection undo");
    auto entity = scene->CreateEntity("Collections");
    auto& scripts = entity.AddComponent<ScriptComponent>();
    scripts.AddScript("type:Game.Collections");
    const std::array<PropertyType, 2> types{ PropertyType::NestedList, PropertyType::Dictionary };
    const std::array<std::string, 2> before{
        R"({"version":1,"kind":"nestedList","leaf":"int","items":[null,[],["7"]]})",
        R"({"version":1,"kind":"dictionary","leaf":"int","comparer":"ordinal","items":[["","4"],["keep","42"]]})" };
    const std::array<std::string, 2> after{
        R"({"version":1,"kind":"nestedList","leaf":"int","items":[["1","2"],null]})",
        R"({"version":1,"kind":"dictionary","leaf":"int","comparer":"ordinal","items":[["new","3"]]})" };
    for (size_t i = 0; i < types.size(); ++i) {
        UndoStack history;
        const std::string key = "type:Game.Collections.Field" + std::to_string(i);
        scripts.PendingFieldValues[key] = before[i];
        PropertyDescriptor descriptor;
        descriptor.Name = key;
        descriptor.Type = types[i];
        descriptor.Get = [key, type = types[i]](const Entity& e) {
            return PropertyValue::FromString(type, e.GetComponent<ScriptComponent>().PendingFieldValues.at(key));
        };
        descriptor.Set = [key](Entity& e, const PropertyValue& value) { e.GetComponent<ScriptComponent>().PendingFieldValues[key] = value.ToString(); };
        const PropertyValue previous = descriptor.Get(entity);
        descriptor.Set(entity, PropertyValue::FromString(types[i], after[i]));
        std::vector<InspectorEditCommand::Entry> entries{ { scene->GetEntityPersistentID(entity.GetHandle()), previous, descriptor.Get(entity) } };
        history.Push(std::make_unique<InspectorEditCommand>(std::move(entries), descriptor.Set, key));
        REQUIRE(history.CanUndo());
        history.Undo(*scene);
        CHECK(scripts.PendingFieldValues.at(key) == before[i]);
        history.Redo(*scene);
        CHECK(scripts.PendingFieldValues.at(key) == after[i]);
        history.Undo(*scene);
        CHECK(scripts.PendingFieldValues.at(key) == before[i]);
    }
}

TEST_CASE("Asset history snapshots nested selections once and retains adjacent names and metadata") {
	AssetHistoryFixture f;
	const auto folder = f.Assets / "Sprites";
	const auto sibling = f.Assets / "Sprites-old";
	const auto child = folder / "Run.png";
	std::filesystem::create_directories(folder);
	REQUIRE(File::WriteAllText(Path::ToUtf8(child), "original"));
	const auto change = f.History.Begin({ Path::ToUtf8(child), Path::ToUtf8(sibling), Path::ToUtf8(folder),
		Path::ToUtf8(folder / "." / "Run.png"), Path::ToUtf8(folder) }, "Move assets");
	REQUIRE(change->Paths.size() == 4);
	for (const auto& path : { folder, sibling, AssetHistoryFixture::Meta(folder), AssetHistoryFixture::Meta(sibling) })
		CHECK(std::count(change->Paths.begin(), change->Paths.end(), path) == 1);
	CHECK(change->Before.size() == change->Paths.size());
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Asset history rejects Windows directory links above missing assets") {
	AssetHistoryFixture f;
	const auto link = f.Assets / "Alias";
	std::filesystem::create_directories(f.Root / "External");
	std::error_code ec;
	std::filesystem::create_directory_symlink(f.Root / "External", link, ec);
	if (ec == std::errc::permission_denied || ec.value() == 1314) {
		MESSAGE("Creating a symlink requires Windows developer mode or the symlink privilege.");
		return;
	}
	REQUIRE_FALSE(ec);
	CHECK_THROWS(f.History.Begin({ Path::ToUtf8(link / "new.png") }, "Create asset"));
}
#endif

TEST_CASE("Asset history: canceled or oversized copies leave no step and no files behind") {
	AssetHistoryFixture f;
	const auto folder = f.Assets / "Imported";
	for (int i = 0; i < 12; ++i) f.Create(folder / (std::to_string(i) + ".txt"), std::string(200 * 1024, char('a' + i)));
	const auto stored = [&] {
		size_t files = 0;
		std::error_code error;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(f.Root / ".funke", error)) files += entry.is_regular_file();
		return files;
	};
	AssetFileHistory::Progress progress;
	SUBCASE("canceled") {
		progress.Cancel = true;
		CHECK(HistoryFailure([&] { f.History.PrepareCreated({ Path::ToUtf8(folder) }, "Import Assets", &progress); return std::string(); }) == "canceled");
		CHECK(stored() == 0);
	}
	SUBCASE("larger than the budget") {
		f.History.SetBudget(1 << 20);
		CHECK(HistoryFailure([&] { f.History.RecordCreated({ Path::ToUtf8(folder) }, "Import Assets"); return std::string(); }).find("more than the 1 MB") != std::string::npos);
		CHECK(stored() == 0);
	}
	CHECK_FALSE(f.History.CanUndo());
	// Nothing was lost: the same files can still be recorded.
	f.History.SetBudget(AssetFileHistory::k_DefaultBudget);
	AssetFileHistory::Progress complete;
	f.History.Publish(f.History.PrepareCreated({ Path::ToUtf8(folder) }, "Import Assets", &complete));
	CHECK(complete.Done == complete.Total);
	CHECK(complete.Fraction() == 1.f);
	REQUIRE(f.History.Undo() == "Import Assets");
	CHECK_FALSE(std::filesystem::exists(folder));
	REQUIRE(f.History.Redo() == "Import Assets");
	CHECK(File::ReadAllText(Path::ToUtf8(folder / "3.txt")) == std::string(200 * 1024, 'd'));
}

TEST_CASE("Asset history: the byte budget drops the oldest steps with a notice") {
	AssetHistoryFixture f;
	f.History.SetBudget(1 << 20);
	for (int i = 0; i < 4; ++i) {
		const auto path = f.Assets / ("big" + std::to_string(i) + ".txt");
		f.Create(path, std::string(400 * 1024, 'x'));
		f.History.RecordCreated({ Path::ToUtf8(path) }, "Create " + std::to_string(i));
		const auto notice = f.History.TakeNotice();
		CHECK(notice.empty() == (i < 2));
		CHECK(f.History.GetUsedBytes() <= (1 << 20));
	}
	CHECK(f.History.Undo() == "Create 3");
	CHECK(f.History.Undo() == "Create 2");
	CHECK_FALSE(f.History.CanUndo());
	CHECK(std::filesystem::exists(f.Assets / "big1.txt"));
	// Undone steps still hold their copies.
	CHECK(f.History.GetUsedBytes() > (700 * 1024));
}

// Opt-in: FUNKE_TEST_ASSET_HISTORY_MB=1024 measures what recording, undoing and redoing a large import costs.
TEST_CASE("Asset history: cost of a large import" * doctest::skip(std::getenv("FUNKE_TEST_ASSET_HISTORY_MB") == nullptr)) {
	const char* size = std::getenv("FUNKE_TEST_ASSET_HISTORY_MB");
	const size_t files = std::max(1, size ? std::atoi(size) : 1) * size_t(4);
	AssetHistoryFixture f;
	const auto folder = f.Assets / "Imported";
	std::string bytes(256 * 1024, '\0');
	uint32_t state = 1;
	for (size_t i = 0; i < files; ++i) {
		for (size_t k = 0; k < bytes.size(); k += 64) bytes[k] = char(state = state * 1664525u + 1013904223u);
		const auto path = folder / std::to_string(i % 32) / (std::to_string(i) + ".bin");
		std::filesystem::create_directories(path.parent_path());
		REQUIRE(File::WriteAllText(Path::ToUtf8(path), bytes));
		REQUIRE(AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(path)) != 0);
	}
	const auto time = [](const std::string& name, auto&& action) {
		const auto start = std::chrono::steady_clock::now();
		action();
		const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;
		MESSAGE(name << ": " << elapsed.count() << " ms");
	};
	time("record", [&] { f.History.RecordCreated({ Path::ToUtf8(folder) }, "Import Assets"); });
	time("undo", [&] { CHECK(f.History.Undo() == "Import Assets"); });
	CHECK_FALSE(std::filesystem::exists(folder));
	time("redo", [&] { CHECK(f.History.Redo() == "Import Assets"); });
	CHECK(std::filesystem::file_size(folder / "0" / "0.bin") == bytes.size());
}
