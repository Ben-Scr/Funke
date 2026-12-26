// Funke Editor (Funke-Editor): the gizmo math of its Editor View, the undo labels its Edit menu shows, and the
// Play snapshot it restores on Stop (a StructureEditRecorder over every root) with runtime entities left alone.

#include "Gui/PostProcessingEditing.hpp"
#include "Gui/ParticleCurveEditing.hpp"
#include "Gui/MarkdownPreview.hpp"
#include "Editor/EntityNames.hpp"
#include "../../../Funke-UIEditor/src/CurvePlot.hpp"
#include "../../../Funke-UIEditor/src/MarkdownAsset.hpp"
#include <doctest/doctest.h>

#include "../../../Funke-UIEditor/src/Gizmo.hpp"
#include "../../../Funke-UIEditor/src/SpriteCanvas.hpp"
#include "Gui/HierarchyOrder.hpp"
#include "Gui/HierarchyTransforms.hpp"
#include "Undo/InspectorEditCommand.hpp"
#include "Undo/StructureEditCommand.hpp"
#include "Undo/Transform3DEditCommand.hpp"
#include "Undo/UndoStack.hpp"

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <regex>
#include <array>
#include <fstream>
#include <iterator>
using namespace Funke;
namespace Gizmo = Funke::UIEditor::Gizmo;

TEST_CASE("Inspector graph draws one cubic per segment and insertion preserves its shape") {
	UIEditor::CurvePlot plot;
	plot.Load("0,0,-0.2,0,0.2,0;1,1,-0.4,0,0.2,0");
	const Curve original = plot.Data;
	plot.Add();
	REQUIRE(plot.Data.Keys.size() == 3);
	CHECK(plot.Selected == 1);
	for (int i = 0; i <= 20; ++i) {
		const float t = float(i) / 20;
		CHECK(plot.Data.Evaluate(t) == doctest::Approx(original.Evaluate(t)).epsilon(.0001));
	}
	const auto path = plot.Path({ 800, 360 }, false);
	CHECK(std::count(path.begin(), path.end(), 'C') == 2);
}

TEST_CASE("Inspector graph dragging keeps the pointer offset and resizes for a second window") {
	UIEditor::CurvePlot plot;
	plot.Load("0,0,-0.2,0,0.2,0;0.5,0.5,-0.2,0,0.2,0;1,1,-0.2,0,0.2,0");
	const Vec2 preview{ 190, 76 }, window{ 720, 400 }, offset{ 3, 1 };
	auto& key = plot.Data.Keys[1];
	plot.Begin(plot.Pixel(key.Pos, preview) + offset, preview, false);
	REQUIRE(plot.Drag == 0);
	plot.Move(plot.Pixel({ .4f, .8f }, preview) + offset, preview);
	CHECK(key.Pos.x == doctest::Approx(.4f));
	CHECK(key.Pos.y == doctest::Approx(.8f));
	plot.Begin(plot.Pixel(key.Pos + key.OutTangent, window), window, true);
	REQUIRE(plot.Drag == 2);
	plot.Move(plot.Pixel({ .55f, .65f }, window), window);
	CHECK(key.OutTangent.x == doctest::Approx(.15f));
	CHECK(key.OutTangent.y == doctest::Approx(-.15f));
	plot.Move(plot.Pixel({ .1f, 0 }, window), window);
	CHECK(key.OutTangent.x == 0);
}

TEST_CASE("Inspector curve editing preserves both bezier handles on a round trip") {
	Curve curve;
	curve.Keys.insert(curve.Keys.begin() + 1, { { .33f, -2.25f }, { -.22f, 4.f }, { .15f, -.06f } });
	const auto text = CurveEncoding::EncodeCurve(curve);
	const auto decoded = CurveEncoding::DecodeCurve(text);
	CHECK(decoded.Keys.size() == 3);
	CHECK(CurveEncoding::EncodeCurve(decoded) == text);
	CHECK(decoded.Evaluate(.25f) == doctest::Approx(curve.Evaluate(.25f)));
	CHECK(CurveEncoding::DecodeCurve("").Keys.size() == 2);
}

TEST_CASE("Both editors strip only numeric duplicate suffixes and honor project style") {
	using Style = FunkeProject::EditorEntityNameSuffixStyle;
	for (const auto* name : { "Cube (1)", "Cube 11", "Cube-02", "Cube_9" })
		CHECK(EditorNames::StripEditorNumericSuffix(name) == "Cube");
	CHECK(EditorNames::StripEditorNumericSuffix("Cube2") == "Cube2");
	CHECK(EditorNames::FormatEditorEntitySuffix("Cube", 2, Style::HyphenNumber) == "Cube-2");
}

TEST_CASE("The shared Markdown parser decodes numeric entities without an ImGui context") {
	MarkdownPreview doc;
	REQUIRE(doc.SetText("## Preview\n\n&#65; &#x1F525; &#xD800;"));
	std::string text;
	for (const auto& event : doc.Events()) if (event.Kind == MarkdownPreview::EventKind::Text) text += event.Text;
	CHECK(text.find("A \xf0\x9f\x94\xa5 \xef\xbf\xbd") != std::string::npos);
}

TEST_CASE("UIEditor Markdown splits text and tables into blocks") {
	MarkdownPreview document;
	REQUIRE(document.SetText("Before **bold**\n\n| Name | Count | Note |\n|:--|--:|:-:|\n| Axe | 3 | a < b |\n| Bow | 4 |\n\nAfter\n"));
	const auto blocks = UIEditor::MarkdownBlocks(document, {}, [](const std::filesystem::path&, int&, int&) { return uint64_t(0); });
	REQUIRE(blocks.size() == 3);
	CHECK(blocks[0].Columns == 0);
	CHECK(blocks[0].Text.find("<b>bold</b>") != std::string::npos);
	const auto& table = blocks[1];
	REQUIRE(table.Columns == 3);
	REQUIRE(table.Cells.size() == 9);
	CHECK(table.Cells[0].Header);
	CHECK(table.Cells[0].Text == "Name");
	CHECK_FALSE(table.Cells[3].Header);
	CHECK(table.Cells[0].Align == 0.f);
	CHECK(table.Cells[4].Align == 1.f);
	CHECK(table.Cells[5].Align == .5f);
	CHECK(table.Cells[5].Text == "a &lt; b");
	CHECK(table.Cells[8].Text.empty());
	CHECK(blocks[2].Text == "After");
	CHECK_FALSE(blocks[0].Text.ends_with('\n'));

	// Too many columns for a table: the cells stay readable as text.
	std::string head = "|", rule = "|";
	for (int i = 0; i < 65; ++i) { head += " c" + std::to_string(i) + " |"; rule += "--|"; }
	REQUIRE(document.SetText(head + "\n" + rule + "\n"));
	const auto wide = UIEditor::MarkdownBlocks(document, {}, [](const std::filesystem::path&, int&, int&) { return uint64_t(0); });
	REQUIRE(wide.size() == 1);
	CHECK(wide[0].Columns == 0);
	CHECK(wide[0].Text.find("c64") != std::string::npos);
}

TEST_CASE("UIEditor Markdown shows the images of the repository README without raw HTML") {
	const auto repo = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
	std::ifstream stream(repo / "README.md", std::ios::binary);
	REQUIRE(stream.good());
	const std::string readme((std::istreambuf_iterator<char>(stream)), {});
	MarkdownPreview document;
	REQUIRE(document.SetText(readme, repo / "README.md"));
	std::vector<std::filesystem::path> images;
	const auto blocks = UIEditor::MarkdownBlocks(document, repo / "README.md", [&](const std::filesystem::path& file, int& width, int& height) {
		images.push_back(file);
		width = 1920;
		height = 1080;
		return uint64_t(7);
	});
	// Read from the README, so new screenshots don't break the test.
	const std::regex pattern(R"re((?:<img src="|!\[[^\]\r\n]*\]\()(Github-Docs/[^")\s]+))re");
	std::vector<std::string> expected, shown;
	for (std::sregex_iterator it(readme.begin(), readme.end(), pattern), end; it != end; ++it)
		expected.push_back(std::filesystem::path((*it)[1].str()).filename().string());
	for (const auto& file : images) shown.push_back(file.filename().string());
	REQUIRE_FALSE(expected.empty());
	CHECK(shown == expected);
	for (const auto& file : images) CHECK(std::filesystem::exists(file));
	for (const auto& block : blocks) {
		CHECK(block.Text.find("&lt;img") == std::string::npos);
		CHECK(block.Text.find("summary&gt;") == std::string::npos);
	}
}

TEST_CASE("UIEditor sprite canvas keeps the cursor anchored and prioritizes selection handles") {
	UIEditor::SpriteCanvas view;
	view.Size = { 424, 224 };
	view.Width = 200;
	view.Height = 100;
	view.Fit();
	CHECK(view.Zoom == 2);
	CHECK(view.Pan.x == 12);
	CHECK(view.Pan.y == 12);
	const Vec2 cursor{ 89, 73 };
	const auto before = view.Pixel(cursor);
	view.ZoomAt(1.15f, cursor);
	CHECK(glm::length(view.Pixel(cursor) - before) < .001f);
	std::vector<SpriteSlice> slices{ { "first", 10, 10, 50, 40 }, { "top", 0, 0, 100, 100 } };
	CHECK(view.Pick(slices, 0, view.Screen({ 25, 25 })).Index == 1);
	for (int edge : view.Handles) {
		const auto hit = view.Pick(slices, 0, view.Handle(slices.front(), edge) + Vec2(4, 4));
		CHECK(hit.Index == 0);
		CHECK(hit.Edges == edge);
	}
	view.Fit(&slices[0]);
	CHECK(glm::length(view.Screen({ 35, 30 }) - view.Size * .5f) < .001f);
}

TEST_CASE("UIEditor sprite geometry clips reverse drags and keeps borders inside the slice") {
	UIEditor::SpriteCanvas view;
	view.Width = 128;
	view.Height = 64;
	const auto rect = view.Draw({ 140, 50.8f }, { -1, 21.3f });
	CHECK(rect.X == 0);
	CHECK(rect.Y == 21);
	CHECK(rect.W == 128);
	CHECK(rect.H == 30);
	CHECK(view.Draw({ 2, 1 }, { 2, 4 }).W == 0);
	SpriteSlice slice{ "test", 15, 10, 50, 40 };
	slice.Border = { 10, 12, 8, 6 };
	const auto resized = view.Drag(slice, view.Right | view.Bottom, { -55, -32 });
	CHECK(resized.X == 10);
	CHECK(resized.W == 5);
	CHECK(resized.H == 8);
	CHECK(resized.Border.Left == 5);
	CHECK(resized.Border.Right == 0);
	CHECK(resized.Border.Top == 6);
	CHECK(resized.Border.Bottom == 2);
	const auto moved = view.Drag(slice, view.Body, { -22, 3 });
	CHECK(moved.X == 0);
	CHECK(moved.Y == 13);
	CHECK(moved.W == 50);
}

namespace {
	// A camera at (0, 0, 10) looking down -Z onto a 800 x 600 canvas picture at (100, 50).
	Gizmo::View TestView() {
		Gizmo::View view;
		view.ViewMatrix = glm::lookAt(glm::vec3(0, 0, 10), glm::vec3(0), glm::vec3(0, 1, 0));
		view.Projection = glm::perspectiveRH_ZO(glm::radians(60.f), 800.f / 600.f, .1f, 100.f);
		view.Rect = { 100, 50, 800, 600 };
		view.CameraPosition = { 0, 0, 10 };
		return view;
	}

	std::vector<EntityHandle> Roots(Scene& scene) {
		std::vector<EntityHandle> roots;
		for (const EntityHandle entity : scene.GetRegistry().view<entt::entity>()) {
			const auto* hierarchy = scene.GetRegistry().try_get<HierarchyComponent>(entity);
			if (scene.GetEntityOrigin(entity) != EntityOrigin::Runtime && (!hierarchy || hierarchy->Parent == entt::null)) roots.push_back(entity);
		}
		return roots;
	}

	EntityHandle Find(Scene& scene, const std::string& name) {
		for (auto [entity, component] : scene.GetRegistry().view<NameComponent>().each())
			if (component.Name == name) return entity;
		return entt::null;
	}
}

TEST_CASE("UIEditor Rect handles use the rotated bounds and support offset pivots") {
	auto view = TestView();
	view.Flat = true;
	Gizmo::Frame frame;
	frame.Min = { -0.3f, -0.2f };
	frame.Max = { 0.9f, 0.6f };
	frame.Axes[0] = { 0, 1, 0 };
	frame.Axes[1] = { -1, 0, 0 };
	const auto shapes = Gizmo::Shapes(Gizmo::Tool::Rect, view, frame);
	REQUIRE(shapes.size() == 9);
	for (int i = 0; i < 8; ++i) {
		const auto handle = Gizmo::Handle(int(Gizmo::Handle::BottomLeft) + i);
		const auto edge = Gizmo::Edge(handle);
		glm::vec2 screen;
		REQUIRE(Gizmo::Project(view, { -(.2f + .4f * edge.y), .3f + .6f * edge.x, 0 }, screen));
		CHECK(Gizmo::Pick(Gizmo::Tool::Rect, view, frame, screen) == handle);
	}
	view.Flat = false;
	CHECK(Gizmo::Shapes(Gizmo::Tool::Rect, view, frame).empty());
}

TEST_CASE("UI editor gizmo projects points and casts rays through the same canvas point") {
	const Gizmo::View view = TestView();
	glm::vec2 center(0);
	REQUIRE(Gizmo::Project(view, glm::vec3(0), center));
	CHECK(center.x == doctest::Approx(500));
	CHECK(center.y == doctest::Approx(350));
	glm::vec2 behind;
	CHECK_FALSE(Gizmo::Project(view, glm::vec3(0, 0, 20), behind));

	const glm::vec3 point(1.5f, -.75f, 2);
	glm::vec2 screen;
	REQUIRE(Gizmo::Project(view, point, screen));
	const Gizmo::Ray ray = Gizmo::PointRay(view, screen);
	// The point lies on the ray through its own projection.
	const glm::vec3 toPoint = point - ray.Origin;
	CHECK(glm::length(glm::cross(glm::normalize(toPoint), ray.Direction)) < 1e-3f);

	// A handle length that spans 90 canvas units at the origin.
	const float length = Gizmo::LengthFor(view, glm::vec3(0), 90);
	glm::vec2 tip(0);
	REQUIRE(Gizmo::Project(view, glm::vec3(length, 0, 0), tip));
	CHECK(tip.x - center.x == doctest::Approx(90).epsilon(.01));
}

TEST_CASE("UI editor gizmo picks the handle under the pointer") {
	const Gizmo::View view = TestView();
	Gizmo::Frame frame;
	frame.Length = Gizmo::LengthFor(view, frame.Origin, 90);
	glm::vec2 x, y;
	REQUIRE(Gizmo::Project(view, frame.Axes[0] * frame.Length * .7f, x));
	REQUIRE(Gizmo::Project(view, frame.Axes[1] * frame.Length * .7f, y));
	CHECK(Gizmo::Pick(Gizmo::Tool::Translate, view, frame, x) == Gizmo::Handle::X);
	CHECK(Gizmo::Pick(Gizmo::Tool::Translate, view, frame, y) == Gizmo::Handle::Y);
	// The XY plane square sits between the X and Y handles, facing this camera.
	glm::vec2 plane;
	REQUIRE(Gizmo::Project(view, (frame.Axes[0] + frame.Axes[1]) * frame.Length * .32f, plane));
	CHECK(Gizmo::Pick(Gizmo::Tool::Translate, view, frame, plane) == Gizmo::Handle::XY);
	CHECK(Gizmo::Pick(Gizmo::Tool::Translate, view, frame, { 120, 70 }) == Gizmo::Handle::None);
	// Scale has a uniform handle in the middle.
	glm::vec2 origin;
	REQUIRE(Gizmo::Project(view, frame.Origin, origin));
	CHECK(Gizmo::Pick(Gizmo::Tool::Scale, view, frame, origin) == Gizmo::Handle::Uniform);
	// Every tool draws its parts as path data.
	for (const Gizmo::Tool tool : { Gizmo::Tool::Translate, Gizmo::Tool::Rotate, Gizmo::Tool::Scale }) {
		const auto shapes = Gizmo::Shapes(tool, view, frame);
		CHECK(shapes.size() >= 3);
		for (const auto& shape : shapes) CHECK(shape.Path.starts_with("M"));
	}
}

TEST_CASE("UI editor gizmo drag math: axis distance, plane hits, angles and snapping") {
	const Gizmo::View view = TestView();
	// A ray through the screen point of (2, 0, 0) gives that distance along the X axis.
	glm::vec2 screen;
	REQUIRE(Gizmo::Project(view, glm::vec3(2, 0, 0), screen));
	float t = 0;
	REQUIRE(Gizmo::AxisParameter(Gizmo::PointRay(view, screen), glm::vec3(0), glm::vec3(1, 0, 0), t));
	CHECK(t == doctest::Approx(2).epsilon(.001));
	// A ray along the axis has no answer.
	CHECK_FALSE(Gizmo::AxisParameter({ glm::vec3(0, 0, 10), glm::vec3(0, 0, -1) }, glm::vec3(0), glm::vec3(0, 0, 1), t));

	glm::vec3 hit;
	REQUIRE(Gizmo::PlaneHit({ glm::vec3(1, 5, 2), glm::vec3(0, -1, 0) }, glm::vec3(0), glm::vec3(0, 1, 0), hit));
	CHECK(hit.x == doctest::Approx(1));
	CHECK(hit.y == doctest::Approx(0));
	CHECK(hit.z == doctest::Approx(2));

	CHECK(Gizmo::AngleAround(glm::vec3(0, 1, 0), glm::vec3(1, 0, 0), glm::vec3(0, 0, -1)) == doctest::Approx(glm::radians(90.f)));
	CHECK(Gizmo::AngleAround(glm::vec3(0, 1, 0), glm::vec3(1, 0, 0), glm::vec3(0, 0, 1)) == doctest::Approx(glm::radians(-90.f)));
	CHECK(Gizmo::Snap(1.26f, .5f) == doctest::Approx(1.5f));
	CHECK(Gizmo::Snap(-0.2f, .5f) == doctest::Approx(0));
	CHECK(Gizmo::Snap(.37f, 0) == doctest::Approx(.37f));
	// The ground grid stops at the near plane instead of wrapping around behind the camera.
	const std::string grid = Gizmo::GridPath(view, glm::vec3(0), 20, 1, .1f);
	CHECK_FALSE(grid.empty());
	CHECK(grid.find("nan") == std::string::npos);
}

TEST_CASE("UI editor perspective camera edits planar content with XY handles") {
	auto view = TestView();
	view.CameraPosition = { -5, 4, 9 };
	view.ViewMatrix = glm::lookAt(view.CameraPosition, glm::vec3(0), glm::vec3(0, 1, 0));
	view.Flat = true;
	Gizmo::Frame frame;
	frame.Origin = { 1, 2, 0 };
	frame.Length = Gizmo::LengthFor(view, frame.Origin, 90);
	const auto shapes = Gizmo::Shapes(Gizmo::Tool::Translate, view, frame);
	REQUIRE(shapes.size() == 3);
	CHECK(shapes[0].Part == Gizmo::Handle::XY);
	CHECK(shapes[1].Part == Gizmo::Handle::X);
	CHECK(shapes[2].Part == Gizmo::Handle::Y);

	const auto start = frame.Origin + glm::vec3(.32f, .32f, 0) * frame.Length;
	const glm::vec3 move(.75f, -.3f, 0);
	glm::vec2 a, b;
	REQUIRE(Gizmo::Project(view, start, a));
	REQUIRE(Gizmo::Project(view, start + move, b));
	CHECK(Gizmo::Pick(Gizmo::Tool::Translate, view, frame, a) == Gizmo::Handle::XY);
	glm::vec3 from, to;
	REQUIRE(Gizmo::PlaneHit(Gizmo::PointRay(view, a), frame.Origin, frame.Axes[2], from));
	REQUIRE(Gizmo::PlaneHit(Gizmo::PointRay(view, b), frame.Origin, frame.Axes[2], to));
	CHECK(glm::length(to - from - move) < .001f);
}

TEST_CASE("UI editor 2D gizmo: X/Y handles, the XY plane and the Z ring on an orthographic XY view") {
	// The 2D Editor View: 6 world units above and below (3, 1), on a 800 x 600 canvas picture at (100, 50).
	Gizmo::View view;
	const glm::vec2 center(3, 1);
	const float half = 6, halfWidth = half * 800.f / 600.f;
	view.ViewMatrix = glm::translate(glm::mat4(1), glm::vec3(-center, 0));
	view.Projection = glm::ortho(-halfWidth, halfWidth, -half, half, -1000.f, 1000.f);
	view.Rect = { 100, 50, 800, 600 };
	view.Orthographic = view.Flat = true;
	glm::vec2 middle;
	REQUIRE(Gizmo::Project(view, glm::vec3(center, 0), middle));
	CHECK(middle.x == doctest::Approx(500));
	CHECK(middle.y == doctest::Approx(350));

	Gizmo::Frame frame;
	frame.Origin = glm::vec3(center, 0);
	frame.Length = Gizmo::LengthFor(view, frame.Origin, 90);
	CHECK(frame.Length == doctest::Approx(90 * 2 * half / 600));
	const auto parts = [&](Gizmo::Tool tool) {
		std::vector<Gizmo::Handle> handles;
		for (const auto& shape : Gizmo::Shapes(tool, view, frame)) handles.push_back(shape.Part);
		return handles;
	};
	CHECK(parts(Gizmo::Tool::Translate) == std::vector{ Gizmo::Handle::XY, Gizmo::Handle::X, Gizmo::Handle::Y });
	CHECK(parts(Gizmo::Tool::Rotate) == std::vector{ Gizmo::Handle::Z });
	CHECK(parts(Gizmo::Tool::Scale) == std::vector{ Gizmo::Handle::X, Gizmo::Handle::Y, Gizmo::Handle::Uniform });
	// The Z axis points at the camera and projects onto the origin: picking there finds the plane or uniform, never Z.
	CHECK(Gizmo::Pick(Gizmo::Tool::Translate, view, frame, middle) != Gizmo::Handle::Z);
	glm::vec2 ring;
	REQUIRE(Gizmo::Project(view, frame.Origin + glm::vec3(0, frame.Length, 0), ring));
	CHECK(Gizmo::Pick(Gizmo::Tool::Rotate, view, frame, ring) == Gizmo::Handle::Z);

	// A drag along X moves by the world distance under the pointer.
	glm::vec2 target;
	REQUIRE(Gizmo::Project(view, glm::vec3(center.x + 2, center.y, 0), target));
	float t = 0;
	REQUIRE(Gizmo::AxisParameter(Gizmo::PointRay(view, target), frame.Origin, glm::vec3(1, 0, 0), t));
	CHECK(t == doctest::Approx(2).epsilon(.001));

	// The grid covers this panned view and leaves integer snap points centered in cells.
	std::vector<float> columns, rows;
	const auto record = [&](glm::vec2 a, glm::vec2 b) {
		if (a.x == b.x) columns.push_back(a.x);
		if (a.y == b.y) rows.push_back(a.y);
	};
	Gizmo::GridLines2D(center - glm::vec2(halfWidth, half), center + glm::vec2(halfWidth, half), 1, record);
	REQUIRE(columns.size() == 16);
	REQUIRE(rows.size() == 12);
	CHECK(columns.front() == -4.5f);
	CHECK(columns.back() == 10.5f);
	CHECK(rows[5] == .5f);
	CHECK(rows[6] == 1.5f);
	Gizmo::GridLines2D(center, center, 1, record);
	CHECK(columns.size() == 16);

	columns.clear();
	rows.clear();
	Gizmo::GridLines2D({ -4, -6 }, { 4, 6 }, glm::vec2(2, 3), record);
	CHECK(columns == std::vector<float>({ -3, -1, 1, 3 }));
	CHECK(rows == std::vector<float>({ -4.5f, -1.5f, 1.5f, 4.5f }));
}

TEST_CASE("UI editor undo labels name the next undo and redo step") {
	auto scene = Scene::CreateDetachedScene("Labels");
	Entity crate = scene->CreateEmptyEntity();
	crate.AddComponent<NameComponent>("Crate");
	crate.AddComponent<Transform3DComponent>();
	const uint64_t id = scene->GetEntityPersistentID(crate.GetHandle());
	UndoStack stack;
	CHECK(stack.PeekUndoLabel().empty());
	Transform3DEditCommand::State before, after;
	after.Position = { 3, 0, 0 };
	crate.GetComponent<Transform3DComponent>().Position = after.Position;
	stack.Push(std::make_unique<Transform3DEditCommand>(id, before, after));
	CHECK(stack.PeekUndoLabel() == "Transform 3D");
	CHECK(stack.PeekRedoLabel().empty());
	CHECK(stack.Undo(*scene) == "Transform 3D");
	CHECK(crate.GetComponent<Transform3DComponent>().Position.x == doctest::Approx(0));
	CHECK(stack.PeekUndoLabel().empty());
	CHECK(stack.PeekRedoLabel() == "Transform 3D");
}

TEST_CASE("Hierarchy move keeps the 2D world pose and changes Inspector locals through undo and redo") {
	auto scene = Scene::CreateDetachedScene("Reparent2D");
	auto parent = scene->CreateEmptyEntity();
	parent.AddComponent<NameComponent>("Parent");
	auto& frame = parent.AddComponent<Transform2DComponent>();
	frame.SetPosition({ 4, 3 });
	frame.SetRotation(glm::radians(90.f));
	frame.SetScale({ -2, 4 });
	auto child = scene->CreateEmptyEntity();
	child.AddComponent<NameComponent>("Child");
	auto& sprite = child.AddComponent<Transform2DComponent>();
	sprite.SetPosition({ 8, 1 });
	sprite.SetRotation(glm::radians(30.f));
	sprite.SetScale({ 3, 2 });
	const std::array roots{ child.GetHandle(), parent.GetHandle() };
	UndoStack stack;
	StructureEditRecorder move(*scene, roots, "Move");
	REQUIRE(HierarchyTransforms::Reparent(child, parent) == nullptr);
	stack.Push(move.Finish(*scene, roots));
	auto check = [&](bool parented) {
		TransformHierarchySystem::Propagate(*scene);
		auto entity = scene->GetEntity(Find(*scene, "Child"));
		CHECK(entity.HasParent() == parented);
		const auto& t = entity.GetComponent<Transform2DComponent>();
		CHECK(glm::distance(t.Position, Vec2(8, 1)) < .0001f);
		CHECK(glm::degrees(t.Rotation) == doctest::Approx(30));
		CHECK(glm::distance(t.Scale, Vec2(3, 2)) < .0001f);
		CHECK(glm::distance(t.LocalPosition, parented ? Vec2(1, -1) : Vec2(8, 1)) < .0001f);
		CHECK(glm::degrees(t.LocalRotation) == doctest::Approx(parented ? -60 : 30));
		CHECK(glm::distance(t.LocalScale, parented ? Vec2(-1.5f, .5f) : Vec2(3, 2)) < .0001f);
	};
	check(true);
	REQUIRE(stack.Undo(*scene) == "Move");
	check(false);
	REQUIRE(stack.Redo(*scene) == "Move");
	check(true);
	REQUIRE(HierarchyTransforms::Reparent(scene->GetEntity(Find(*scene, "Child")), Entity::Null) == nullptr);
	check(false);
}

TEST_CASE("Hierarchy move keeps a 3D subtree in place across nested parents and back to root") {
	auto scene = Scene::CreateDetachedScene("Reparent3D");
	auto create = [&](Vec3 position, Vec3 rotation, Vec3 scale) {
		auto entity = scene->CreateEmptyEntity();
		auto& t = entity.AddComponent<Transform3DComponent>();
		t.Position = position;
		t.Rotation = rotation;
		t.Scale = scale;
		return entity;
	};
	auto root = create({ 7, 2, -3 }, { 15, 55, 20 }, Vec3(2));
	auto parent = create({ 4, 1, 2 }, { 10, 0, 80 }, Vec3(.75f));
	parent.SetParent(root);
	auto group = scene->CreateEmptyEntity();
	group.SetParent(parent);
	auto child = create({ 3, 4, 5 }, { 0, 90, 0 }, { 2, 3, -4 });
	auto leaf = create({ 0, 2, 0 }, { 0, 30, 0 }, Vec3(1));
	leaf.SetParent(child);
	const auto world = child.GetComponent<Transform3DComponent>().GetLocalMatrix();
	const auto leafWorld = world * leaf.GetComponent<Transform3DComponent>().GetLocalMatrix();
	for (auto target : { root, group, Entity::Null }) {
		REQUIRE(HierarchyTransforms::Reparent(child, target) == nullptr);
		CHECK(child.GetParent() == target);
		const auto& local = child.GetComponent<Transform3DComponent>();
		const auto expected = glm::inverse(Transform3DHierarchySystem::ComputeWorldMatrix(scene->GetRegistry(), target.GetHandle())) * world;
		for (int axis = 0; axis < 4; ++axis) {
			CHECK(glm::distance(local.GetLocalMatrix()[axis], expected[axis]) < .0001f);
			CHECK(glm::distance(local.WorldMatrix[axis], world[axis]) < .0001f);
			CHECK(glm::distance(leaf.GetComponent<Transform3DComponent>().WorldMatrix[axis], leafWorld[axis]) < .0001f);
		}
	}
}

TEST_CASE("Hierarchy move through a group keeps 3D Euler turns and handles a flat child") {
	auto scene = Scene::CreateDetachedScene("ReparentGroup");
	auto parent = scene->CreateEmptyEntity(), group = scene->CreateEmptyEntity(), child = scene->CreateEmptyEntity();
	parent.AddComponent<Transform3DComponent>().Position = { 7, 0, 3 };
	child.SetParent(group);
	auto& local = child.AddComponent<Transform3DComponent>();
	local.Position = { 2, 1, 0 };
	local.Rotation = { 30, 370, -90 };
	local.Scale = { 0, 2, -3 };
	REQUIRE(HierarchyTransforms::Reparent(group, parent) == nullptr);
	CHECK(child.GetParent() == group);
	CHECK((local.Position == Vec3(-5, 1, -3)));
	CHECK((local.Rotation == Vec3(30, 370, -90)));
	CHECK((local.Scale == Vec3(0, 2, -3)));
	CHECK((Vec3(local.WorldMatrix[3]) == Vec3(2, 1, 0)));
}

TEST_CASE("Hierarchy move refuses a zero-scale 2D parent without a partial edit") {
	auto scene = Scene::CreateDetachedScene("ReparentInvalid");
	auto parent = scene->CreateEmptyEntity(), child = scene->CreateEmptyEntity();
	auto& flat = parent.AddComponent<Transform2DComponent>();
	flat.SetScale({ 1, 0 });
	auto& sprite = child.AddComponent<Transform2DComponent>();
	sprite.SetPosition({ 8, 7 });
	CHECK(HierarchyTransforms::Reparent(child, parent) != nullptr);
	CHECK_FALSE(child.HasParent());
	CHECK((sprite.LocalPosition == Vec2(8, 7)));
	flat.SetScale({ 2, 2 });
	REQUIRE(HierarchyTransforms::Reparent(child, parent) == nullptr);
	CHECK((sprite.LocalPosition == Vec2(4, 3.5f)));
}

TEST_CASE("Hierarchy move refuses singular or sheared 3D transforms without a partial edit") {
	auto scene = Scene::CreateDetachedScene("ReparentInvalid3D");
	auto parent = scene->CreateEmptyEntity(), child = scene->CreateEmptyEntity();
	auto& frame = parent.AddComponent<Transform3DComponent>();
	frame.Scale = { 0, 2, 3 };
	auto& local = child.AddComponent<Transform3DComponent>();
	local.Rotation = { 0, 0, 45 };
	CHECK(HierarchyTransforms::Reparent(child, parent) != nullptr);
	frame.Scale.x = 1;
	CHECK(HierarchyTransforms::Reparent(child, parent) != nullptr);
	CHECK_FALSE(child.HasParent());
	CHECK((local.Rotation == Vec3(0, 0, 45)));
	local.Rotation = {};
	REQUIRE(HierarchyTransforms::Reparent(child, parent) == nullptr);
	CHECK(glm::distance(local.Scale, Vec3(1, .5f, 1.f / 3)) < .0001f);
}

TEST_CASE("UI editor root reordering survives undo and preserves redo through a no-op") {
	auto scene = Scene::CreateDetachedScene("Order");
	Entity crate = scene->CreateEmptyEntity();
	crate.AddComponent<NameComponent>("Crate");
	Entity lamp = scene->CreateEmptyEntity();
	lamp.AddComponent<NameComponent>("Lamp");
	lamp.SetParent(crate);
	Entity ground = scene->CreateEmptyEntity();
	ground.AddComponent<NameComponent>("Ground");
	const auto before = Roots(*scene);
	REQUIRE(before.size() == 2);
	auto reversed = before;
	std::reverse(reversed.begin(), reversed.end());

	UndoStack stack;
	StructureEditRecorder reorder(*scene, {}, "Reorder Crate");
	// ApplyHierarchyOrder accepts display order, the reverse of registry iteration.
	ApplyHierarchyOrder(*scene, before);
	REQUIRE(Roots(*scene) == reversed);
	stack.Push(reorder.Finish(*scene, {}));
	CHECK(stack.Undo(*scene) == "Reorder Crate");
	CHECK(Roots(*scene) == before);
	StructureEditRecorder unchanged(*scene, {}, "No move");
	stack.Push(unchanged.Finish(*scene, {}));
	CHECK(stack.Redo(*scene) == "Reorder Crate");
	CHECK(Roots(*scene) == reversed);
	CHECK(lamp.GetComponent<HierarchyComponent>().Parent == crate.GetHandle());
	CHECK(stack.Undo(*scene) == "Reorder Crate");
	StructureEditRecorder create(*scene, {}, "Create Orb");
	Entity orb = scene->CreateEmptyEntity();
	orb.AddComponent<NameComponent>("Orb");
	const std::array added{ orb.GetHandle() };
	stack.Push(create.Finish(*scene, added));
	CHECK(stack.PeekRedoLabel().empty());
}

TEST_CASE("UI editor multi-selection Inspector changes survive a delete and restore") {
	auto scene = Scene::CreateDetachedScene("Selection");
	UndoStack stack;
	std::vector<InspectorEditCommand::Entry> entries;
	std::vector<EntityHandle> handles;
	for (float x : { -2.f, 3.f }) {
		Entity entity = scene->CreateEmptyEntity();
		entity.AddComponent<NameComponent>(x < 0 ? "Crate" : "Orb");
		entity.AddComponent<Transform3DComponent>().Position = { 7.75f, x, 0 };
		handles.push_back(entity.GetHandle());
		PropertyValue before;
		before.Type = PropertyType::Vec3;
		before.FloatVec = { x, x, 0, 0 };
		auto after = before;
		after.FloatVec[0] = 7.75f;
		entries.push_back({ scene->GetEntityPersistentID(entity.GetHandle()), before, after });
	}
	stack.Push(std::make_unique<InspectorEditCommand>(entries, [](Entity& entity, const PropertyValue& value) {
		const auto& v = value.FloatVec;
		entity.GetComponent<Transform3DComponent>().Position = { v[0], v[1], v[2] };
	}, "Position"));
	StructureEditRecorder remove(*scene, handles, "Delete entities");
	for (const auto handle : handles) scene->DestroyEntity(handle);
	stack.Push(remove.Finish(*scene, {}));
	REQUIRE(stack.Undo(*scene) == "Delete entities");
	const auto crate = Find(*scene, "Crate");
	const auto orb = Find(*scene, "Orb");
	REQUIRE(crate != entt::null);
	REQUIRE(orb != entt::null);
	REQUIRE(stack.Undo(*scene) == "Edit Position");
	CHECK((scene->GetComponent<Transform3DComponent>(crate).Position == Vec3(-2, -2, 0)));
	CHECK((scene->GetComponent<Transform3DComponent>(orb).Position == Vec3(3, 3, 0)));
	REQUIRE(stack.Redo(*scene) == "Edit Position");
	CHECK((scene->GetComponent<Transform3DComponent>(crate).Position == Vec3(7.75f, -2, 0)));
	CHECK((scene->GetComponent<Transform3DComponent>(orb).Position == Vec3(7.75f, 3, 0)));
	CHECK(stack.Redo(*scene) == "Delete entities");
	CHECK(Roots(*scene).empty());
}

TEST_CASE("UI editor Play snapshot: Stop brings back every root and leaves the editor's runtime camera alone") {
	auto scene = Scene::CreateDetachedScene("Play");
	Entity crate = scene->CreateEmptyEntity();
	crate.AddComponent<NameComponent>("Crate");
	crate.AddComponent<Transform3DComponent>().Position = { -2, 5, 0 };
	Entity lamp = scene->CreateEmptyEntity();
	lamp.AddComponent<NameComponent>("Lamp");
	lamp.AddComponent<Transform3DComponent>();
	lamp.SetParent(crate);
	// The editor's own camera: a runtime entity, never part of the snapshot or the scene file.
	Entity camera = scene->CreateRuntimeEntity("Editor Camera");
	const uint64_t crateId = scene->GetEntityPersistentID(crate.GetHandle());

	const std::vector<EntityHandle> before = Roots(*scene);
	CHECK(before.size() == 1);
	StructureEditRecorder snapshot(*scene, before, "Play");
	// What Play changes: a moved root, a deleted child, an entity spawned at runtime.
	scene->GetComponent<Transform3DComponent>(crate.GetHandle()).Position = { -2, -11, 0 };
	scene->DestroyEntity(lamp.GetHandle());
	Entity spawned = scene->CreateEmptyEntity();
	spawned.AddComponent<NameComponent>("Spawned");
	const std::unique_ptr<EditCommand> restore = snapshot.Finish(*scene, Roots(*scene));
	REQUIRE(restore);
	restore->Undo(*scene);

	const EntityHandle restored = Find(*scene, "Crate");
	REQUIRE(restored != entt::null);
	CHECK(scene->GetEntityPersistentID(restored) == crateId);
	CHECK(scene->GetComponent<Transform3DComponent>(restored).Position.y == doctest::Approx(5));
	const EntityHandle child = Find(*scene, "Lamp");
	REQUIRE(child != entt::null);
	CHECK(scene->GetComponent<HierarchyComponent>(child).Parent == restored);
	CHECK(Find(*scene, "Spawned") == entt::null);
	CHECK(scene->IsValid(camera.GetHandle()));

	// Saving writes the scene's entities, never the runtime camera.
	const Json::Value saved = SceneSerializer::SerializeScene(*scene);
	const std::string text = Json::Stringify(saved);
	CHECK(text.find("Crate") != std::string::npos);
	CHECK(text.find("Editor Camera") == std::string::npos);
}

TEST_CASE("Particle curve insertion preserves the cubic and dragging a handle keeps a smooth join") {
	Curve curve;
	curve.Keys.front().OutTangent = { .34f, -.8f };
	curve.Keys.back().InTangent = { -.18f, .4f };
	const Curve before = curve;
	CHECK(ParticleCurveEditing::Insert(curve, 0.f) == -1);
	CHECK(ParticleCurveEditing::Insert(curve, 1.f) == -1);
	REQUIRE(ParticleCurveEditing::Insert(curve, .31f) == 1);
	REQUIRE(curve.Keys.size() == 3);
	CHECK(curve.Keys[1].Pos.x == doctest::Approx(.31f));
	for (int i = 0; i <= 100; ++i) {
		const float t = i / 100.f;
		CHECK(std::abs(curve.Evaluate(t) - before.Evaluate(t)) < .0001f);
	}
	ParticleCurveEditing::AlignTangents(curve, 1, false, { .6f, .8f }, true);
	const auto& k = curve.Keys[1];
	CHECK(k.OutTangent.x == doctest::Approx(.2f));
	CHECK(k.OutTangent.y == doctest::Approx(.2f));
	CHECK(k.InTangent.x < 0);
	CHECK(k.InTangent.x * k.OutTangent.y == doctest::Approx(k.InTangent.y * k.OutTangent.x));
}

TEST_CASE("Post processing keeps disabled flags attached to their materials through list edits") {
	using Edit = PostProcessingEditing::Action;
	using PostProcessingEditing::Apply;
	PostProcessing2DComponent pp;
	pp.CustomEffects[0] = 100;
	pp.CustomEffects[2] = 200;
	pp.DisabledEffects = 1;
	// Native callers may have populated slots before the explicit count was introduced.
	CHECK(pp.EffectCount() == 3);
	Apply(pp, Edit::Down, 0);
	CHECK(pp.CustomCount == 3);
	CHECK(pp.CustomEffects[1] == 100);
	CHECK(pp.DisabledEffects == 2);
	Apply(pp, Edit::Up, 2);
	CHECK(pp.CustomEffects[1] == 200);
	CHECK(pp.DisabledEffects == 4);
	Apply(pp, Edit::Toggle, 1);
	CHECK(pp.DisabledEffects == 6);
	Apply(pp, Edit::Remove, 0);
	CHECK(pp.CustomEffects[0] == 200);
	CHECK(pp.CustomEffects[1] == 100);
	CHECK(pp.CustomEffects[2] == 0);
	CHECK(pp.DisabledEffects == 3);
	CHECK(pp.EffectCount() == 2);
	CHECK_FALSE(pp.HasCustomEffect());
	Apply(pp, Edit::Add);
	CHECK(pp.EffectCount() == 3);
	CHECK(pp.DisabledEffects == 3);
	Apply(pp, Edit::Toggle, 0);
	CHECK(pp.HasCustomEffect());
}

TEST_CASE("Custom effects reject moves outside the list and stop at the component limit") {
	using Edit = PostProcessingEditing::Action;
	using PostProcessingEditing::Apply;
	PostProcessing2DComponent pp;
	Apply(pp, Edit::Remove, 0);
	CHECK(pp.EffectCount() == 0);
	for (size_t i = 0; i <= pp.MaxCustomEffects; ++i) Apply(pp, Edit::Add);
	CHECK(pp.EffectCount() == pp.MaxCustomEffects);
	pp.CustomEffects.front() = 12;
	pp.CustomEffects.back() = 34;
	Apply(pp, Edit::Up, 0);
	Apply(pp, Edit::Down, pp.MaxCustomEffects - 1);
	Apply(pp, Edit::Remove, pp.MaxCustomEffects);
	CHECK(pp.CustomEffects.front() == 12);
	CHECK(pp.CustomEffects.back() == 34);
	CHECK(pp.CustomCount == pp.MaxCustomEffects);
}

#include "Editor/NativeFileDrag.hpp"

TEST_CASE("UIEditor Linux asset drags offer percent-encoded file URIs") {
	CHECK(Funke::NativeFileDrag::FormatUriList({ "/home/a/Fl\u00fcgel 100%#.png", "/b/c-d_e.f~" })
		== "file:///home/a/Fl%C3%BCgel%20100%25%23.png\r\nfile:///b/c-d_e.f~\r\n");
}

#ifdef FNK_PLATFORM_WINDOWS

TEST_CASE("UIEditor native asset drags offer a Unicode file list and a copy operation") {
	using namespace Funke::NativeFileDrag;
	const std::vector<std::wstring> paths{ L"C:\\Assets\\Flamme \u00fc.png", L"C:\\Assets\\Textures" };
	auto* data = new FileDropDataObject(paths);
	auto format = MakeHGlobalFormat(CF_HDROP);
	STGMEDIUM medium{};
	REQUIRE(data->GetData(&format, &medium) == S_OK);
	REQUIRE(medium.tymed == TYMED_HGLOBAL);
	auto* header = static_cast<DROPFILES*>(GlobalLock(medium.hGlobal));
	REQUIRE(header != nullptr);
	CHECK(header->fWide != FALSE);
	const auto* first = reinterpret_cast<const wchar_t*>(reinterpret_cast<const unsigned char*>(header) + header->pFiles);
	const auto* second = first + paths[0].size() + 1;
	CHECK(std::wstring(first) == paths[0]);
	CHECK(std::wstring(second) == paths[1]);
	CHECK(second[paths[1].size() + 1] == 0);
	GlobalUnlock(medium.hGlobal);
	ReleaseStgMedium(&medium);
	format = MakeHGlobalFormat(static_cast<CLIPFORMAT>(RegisterClipboardFormatW(L"Preferred DropEffect")));
	REQUIRE(data->GetData(&format, &medium) == S_OK);
	const auto* effect = static_cast<const DWORD*>(GlobalLock(medium.hGlobal));
	REQUIRE(effect != nullptr);
	CHECK(*effect == DROPEFFECT_COPY);
	GlobalUnlock(medium.hGlobal);
	ReleaseStgMedium(&medium);
	data->Release();
}
#endif
