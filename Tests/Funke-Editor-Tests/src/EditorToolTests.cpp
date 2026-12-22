// Editor brush tools: a stroke becomes one undo step holding only changed cells, replayed through the
// component's own applier. Uses a small grid component; the real Tilemap2D brush has its own package test.

#include <doctest/doctest.h>

#include "Core/Application.hpp"
#include "Editor/BrushCommand.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/EditorTool.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Undo/EditorToolEditCommand.hpp"
#include "Undo/UndoStack.hpp"

#include <cmath>
#include <cstring>
#include <map>
#include <utility>

using namespace Funke;

namespace {
	struct BrushGridTestComponent {
		std::map<std::pair<int, int>, int32_t> Cells;
	};

	Vec2Int CellAt(Vec2 world) {
		return { static_cast<int>(std::floor(world.x)), static_cast<int>(std::floor(world.y)) };
	}

	void WriteCell(BrushGridTestComponent& grid, Vec2Int cell, bool occupied, int32_t value, EditorCellChangeSet& changes) {
		const auto key = std::make_pair(cell.x, cell.y);
		const auto it = grid.Cells.find(key);
		const bool was = it != grid.Cells.end();
		const int32_t before = was ? it->second : 0;
		if (was == occupied && (!occupied || before == value)) return;
		const std::size_t index = changes.Touch(cell, was, &before);
		if (occupied) grid.Cells[key] = value;
		else grid.Cells.erase(key);
		changes.SetAfter(index, occupied, &value);
	}

	void Stroke(Entity entity, const EditorToolInput& input, const EditorBrush& brush, EditorCellChangeSet& changes) {
		auto& grid = entity.GetComponent<BrushGridTestComponent>();
		const int32_t value = static_cast<int32_t>(brush.Texture);
		if (input.Phase == EditorToolPhase::Cancel) return;
		if (brush.Mode == EditorBrushMode::Rectangle) {
			if (input.Phase != EditorToolPhase::Release) return;
			const Vec2Int a = CellAt(input.StrokeStart), b = CellAt(input.World);
			for (int y = std::min(a.y, b.y); y <= std::max(a.y, b.y); ++y)
				for (int x = std::min(a.x, b.x); x <= std::max(a.x, b.x); ++x) WriteCell(grid, { x, y }, true, value, changes);
			return;
		}
		WriteCell(grid, CellAt(input.World), brush.Mode == EditorBrushMode::Paint, value, changes);
	}

	void Apply(Entity entity, const EditorCellChangeSet& changes, bool after) {
		auto& grid = entity.GetComponent<BrushGridTestComponent>();
		for (std::size_t i = 0; i < changes.Size(); ++i) {
			const Vec2Int cell = changes.GetCell(i);
			int32_t value = 0;
			std::memcpy(&value, changes.GetValue(i, after), sizeof(value));
			if (changes.IsOccupied(i, after)) grid.Cells[{ cell.x, cell.y }] = value;
			else grid.Cells.erase({ cell.x, cell.y });
		}
	}

	void RegisterGrid() {
		ComponentInfo info("Brush Grid Test", ComponentCategory::Component);
		info.serializedName = "BrushGridTest";
		SceneManager::RegisterComponentType<BrushGridTestComponent>(std::move(info));
		EditorToolHooks hooks;
		hooks.Stroke = &Stroke;
		hooks.Apply = &Apply;
		hooks.ValueSize = sizeof(int32_t);
		SceneManager::GetComponentRegistry().GetInfo<BrushGridTestComponent>()->editorTool = hooks;
	}

	using Cells = std::map<std::pair<int, int>, int32_t>;

	struct Fixture {
		Application App;
		std::shared_ptr<Scene> SceneRef;
		Entity Grid = Entity::Null;
		UndoStack History;

		explicit Fixture(const char* name) {
			RegisterGrid();
			SceneRef = Scene::CreateDetachedScene(name);
			Grid = SceneRef->CreateEntity("Grid");
			Grid.AddComponent<BrushGridTestComponent>();
			SceneRef->ClearDirty();
		}
		Cells& GetCells() { return Grid.GetComponent<BrushGridTestComponent>().Cells; }

		// Runs press -> drags -> release through the same commit path as the Editor View and pushes the step.
		bool RunStroke(EditorBrush brush, const std::vector<Vec2>& points) {
			const ComponentInfo* tool = EditorTools::FindToolComponent(Grid);
			REQUIRE(tool != nullptr);
			EditorToolStroke stroke;
			auto first = points.begin();
			REQUIRE(stroke.Begin(Grid, *tool, brush, *first));
			for (auto p = first + 1; p != points.end(); ++p) stroke.Move(*p);
			Scene* scene = nullptr;
			const Vec2 last = *(points.end() - 1);
			auto command = CommitEditorToolStroke(stroke, &last, tool->displayName, scene);
			if (!command) return false;
			CHECK(scene == SceneRef.get());
			History.Push(std::move(command));
			return true;
		}

		int UndoDepth() {
			int depth = 0;
			while (!History.Undo(*SceneRef).empty()) ++depth;
			for (int i = 0; i < depth; ++i) History.Redo(*SceneRef);
			return depth;
		}
	};
}

TEST_CASE("Editor brush console: parse world points and commit a rectangle as one undo step") {
	Fixture f("Brush Console");
	EditorBrush brush;
	bool enabled = false;
	auto run = [&](std::vector<std::string> args) {
		return BrushCommand::Run(args, brush, enabled, [&](const std::vector<Vec2>& points) {
			return f.RunStroke(brush, points) ? DevCommandResult::Ok() : DevCommandResult::Error("no changes");
		}).Result;
	};
	using Status = DevCommandResult::Status;
	CHECK(run({ "mode", "rect" }) == Status::Ok);
	CHECK(run({ "stroke", "nan", "0" }) == Status::Error);
	CHECK(run({ "stroke", "1", "1", "2" }) == Status::Error);
	CHECK(f.GetCells().empty());
	REQUIRE(run({ "stroke", "-0.5", "1.5", "1.5", "2.5" }) == Status::Ok);
	CHECK(f.GetCells().size() == 6);
	CHECK(f.UndoDepth() == 1);
	CHECK(!f.History.Undo(*f.SceneRef).empty());
	CHECK(f.GetCells().empty());
}

TEST_CASE("Editor brush: a drag over several cells is one undo step that restores previous cells exactly") {
	Fixture f("Brush Stroke");
	f.GetCells()[{ 1, 0 }] = 7;
	f.GetCells()[{ 9, 9 }] = 3;
	const Cells before = f.GetCells();

	EditorBrush brush;
	brush.Texture = 5;
	REQUIRE(f.RunStroke(brush, { { -2.5f, 0.5f }, { -1.5f, 0.5f }, { 0.5f, 0.5f }, { 1.5f, 0.5f }, { 1.6f, 0.4f } }));
	CHECK(f.SceneRef->IsDirty());
	const Cells after = f.GetCells();
	CHECK(after.at({ -3, 0 }) == 5);
	CHECK(after.at({ -2, 0 }) == 5);
	CHECK(after.at({ 0, 0 }) == 5);
	CHECK(after.at({ 1, 0 }) == 5);
	CHECK(after.size() == 5);
	CHECK(f.UndoDepth() == 1);

	CHECK(f.History.Undo(*f.SceneRef).find("4 cells") != std::string::npos);
	CHECK(f.GetCells() == before);
	CHECK_FALSE(f.History.CanUndo());
	CHECK_FALSE(f.History.Redo(*f.SceneRef).empty());
	CHECK(f.GetCells() == after);
}

TEST_CASE("Editor brush: rectangle fill is one step; erasing empty cells records nothing") {
	Fixture f("Brush Rectangle");
	f.GetCells()[{ 0, 0 }] = 2;
	EditorBrush rectangle;
	rectangle.Mode = EditorBrushMode::Rectangle;
	rectangle.Texture = 4;
	REQUIRE(f.RunStroke(rectangle, { { 0.5f, 0.5f }, { 1.5f, 0.5f }, { 2.5f, -0.5f } }));
	CHECK(f.GetCells().size() == 6);
	CHECK(f.UndoDepth() == 1);

	EditorBrush erase;
	erase.Mode = EditorBrushMode::Erase;
	f.SceneRef->ClearDirty();
	CHECK_FALSE(f.RunStroke(erase, { { 20.5f, 20.5f }, { 21.5f, 20.5f } }));
	CHECK_FALSE(f.SceneRef->IsDirty());
	CHECK(f.UndoDepth() == 1);

	REQUIRE(f.RunStroke(erase, { { 0.5f, 0.5f }, { 1.5f, -0.5f }, { 30.5f, 30.5f } }));
	CHECK(f.GetCells().size() == 4);
	CHECK(f.UndoDepth() == 2);
	f.History.Undo(*f.SceneRef);
	CHECK(f.GetCells().size() == 6);
	f.History.Undo(*f.SceneRef);
	CHECK(f.GetCells() == Cells{ { { 0, 0 }, 2 } });
}

TEST_CASE("Editor brush: painting in a prefab edit scene marks it dirty, also on undo and redo") {
	Fixture f("Prefab Edit");
	EditorBrush brush;
	brush.Texture = 9;
	REQUIRE(f.RunStroke(brush, { { 0.5f, 0.5f } }));
	CHECK(f.SceneRef->IsDirty());
	f.SceneRef->ClearDirty();
	f.History.Undo(*f.SceneRef);
	CHECK(f.SceneRef->IsDirty());
	CHECK(f.GetCells().empty());
	f.SceneRef->ClearDirty();
	f.History.Redo(*f.SceneRef);
	CHECK(f.SceneRef->IsDirty());
	CHECK(f.GetCells().size() == 1);
}

TEST_CASE("Editor brush: undo is blocked, not misapplied, when the component is gone") {
	Fixture f("Brush Missing");
	EditorBrush brush;
	brush.Texture = 1;
	REQUIRE(f.RunStroke(brush, { { 0.5f, 0.5f } }));
	f.Grid.RemoveComponent<BrushGridTestComponent>();
	CHECK(f.History.Undo(*f.SceneRef).empty());
	CHECK(f.History.GetLastError().find("no longer available") != std::string::npos);
	CHECK(f.History.CanUndo());
}
