#include "Systems/ImGuiEditorLayer.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Core/Application.hpp"
#include "DevTools/DevConsole.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Undo/EditorToolEditCommand.hpp"

#include <charconv>
#include <cstdlib>
#include <string>

namespace Funke {

	namespace {
		constexpr const char* k_BrushCommand = "editor.brush";
		constexpr const char* k_UndoCommand = "editor.undo";
		constexpr const char* k_RedoCommand = "editor.redo";

		bool ParseFloat(const std::string& text, float& out) {
			char* end = nullptr;
			out = std::strtof(text.c_str(), &end);
			return end && *end == '\0' && end != text.c_str();
		}

		bool ParseMode(const std::string& text, EditorBrushMode& out) {
			if (text == "paint") out = EditorBrushMode::Paint;
			else if (text == "erase") out = EditorBrushMode::Erase;
			else if (text == "rect" || text == "rectangle") out = EditorBrushMode::Rectangle;
			else return false;
			return true;
		}
	}

	const ComponentInfo* ImGuiEditorLayer::GetActiveEditorTool(Scene& scene) const {
		if (Application::GetIsPlaying() || m_SelectedEntities.size() > 1) return nullptr;
		if (m_SelectedEntity == entt::null || !scene.IsValid(m_SelectedEntity)) return nullptr;
		return EditorTools::FindToolComponent(scene.GetEntity(m_SelectedEntity));
	}

	bool ImGuiEditorLayer::BeginEditorToolStroke(Entity entity, const ComponentInfo& info, const Vec2& world) {
		const ImGuiIO& io = ImGui::GetIO();
		if (!m_EditorToolStroke.Begin(entity, info, m_EditorBrush, world, io.KeyShift, io.KeyCtrl, io.KeyAlt)) return false;
		m_EditorToolStrokeDisplayName = info.displayName;
		return true;
	}

	std::string ImGuiEditorLayer::FinishEditorToolStroke(const Vec2* world) {
		Scene* scene = nullptr;
		auto command = CommitEditorToolStroke(m_EditorToolStroke, world, m_EditorToolStrokeDisplayName, scene);
		if (!command || !scene) return {};
		std::string label = command->Label();
		GetUndoStack(*scene).Push(std::move(command));
		return label;
	}

	bool ImGuiEditorLayer::UpdateEditorTool(Scene& scene, const Vec2& imageTopLeft, const Vec2& viewportSize, bool overlayHovered) {
		const ComponentInfo* tool = m_EditorToolEnabled ? GetActiveEditorTool(scene) : nullptr;
		Entity selected = tool ? scene.GetEntity(m_SelectedEntity) : Entity::Null;
		if (m_EditorToolStroke.IsActive() && (!tool || m_EditorToolStroke.GetEntity() != selected)) {
			FinishEditorToolStroke(nullptr);
		}
		if (!tool) {
			m_EditorToolHovering = false;
			return false;
		}

		const ImVec2 mouse = ImGui::GetMousePos();
		const AABB view = m_EditorCamera.GetViewportAABB();
		const float u = (mouse.x - imageTopLeft.x) / std::max(1.0f, viewportSize.x);
		const float v = (mouse.y - imageTopLeft.y) / std::max(1.0f, viewportSize.y);
		const Vec2 world{ view.Min.x + u * (view.Max.x - view.Min.x), view.Max.y - v * (view.Max.y - view.Min.y) };
		const bool inside = u >= 0.0f && u < 1.0f && v >= 0.0f && v < 1.0f;
		m_EditorToolHoverWorld = world;
		m_EditorToolHovering = inside && ImGui::IsWindowHovered() && !overlayHovered;

		if (!m_EditorToolStroke.IsActive()) {
			if (m_EditorToolHovering && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemActive()) {
				BeginEditorToolStroke(selected, *tool, world);
			}
		}
		else if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
			m_EditorToolStroke.Move(world);
		}
		else {
			FinishEditorToolStroke(&world);
		}
		return true;
	}

	void ImGuiEditorLayer::DrawEditorToolPreview(Scene& scene) {
		const ComponentInfo* tool = m_EditorToolEnabled ? GetActiveEditorTool(scene) : nullptr;
		if (!tool || !tool->editorTool.DrawPreview) return;
		EditorToolPreview preview;
		preview.Hover = m_EditorToolHoverWorld;
		preview.Hovering = m_EditorToolHovering;
		preview.StrokeActive = m_EditorToolStroke.IsActive();
		preview.StrokeStart = m_EditorToolStroke.GetStart();
		const EditorBrush& brush = preview.StrokeActive ? m_EditorToolStroke.GetBrush() : m_EditorBrush;
		tool->editorTool.DrawPreview(scene.GetEntity(m_SelectedEntity), brush, preview);
	}

	void ImGuiEditorLayer::RegisterEditorToolCommands() {
		DevConsole::Register(k_BrushCommand,
			"editor.brush <status | mode paint|erase|rect | texture <guid|asset path|0> | color <r> <g> <b> [a] | stroke <x> <y> [<x> <y> ...]>",
			"Editor brush on the selected entity's tilemap-like component; a stroke is one undo step (world coordinates).",
			[this](const std::vector<std::string>& args) -> DevCommandResult {
				if (args.empty() || args[0] == "status") {
					return DevCommandResult::Ok(std::string("mode ") + EditorTools::GetModeLabel(m_EditorBrush.Mode)
						+ ", texture " + std::to_string(m_EditorBrush.Texture)
						+ ", enabled " + (m_EditorToolEnabled ? "yes" : "no"));
				}
				const std::string& verb = args[0];
				if (verb == "on" || verb == "off") {
					m_EditorToolEnabled = verb == "on";
					return DevCommandResult::Ok(std::string("brush ") + verb);
				}
				if (verb == "mode") {
					if (args.size() != 2 || !ParseMode(args[1], m_EditorBrush.Mode)) return DevCommandResult::Error("mode needs paint, erase or rect");
					return DevCommandResult::Ok(std::string("mode ") + EditorTools::GetModeLabel(m_EditorBrush.Mode));
				}
				if (verb == "texture") {
					if (args.size() != 2) return DevCommandResult::Error("texture needs a GUID, an asset path or 0");
					uint64_t guid = 0;
					const std::string& text = args[1];
					const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), guid);
					if (error != std::errc() || end != text.data() + text.size()) guid = AssetRegistry::GetGUID(text);
					if (guid != 0 && AssetRegistry::GetKind(guid) != AssetKind::Texture) return DevCommandResult::Error("'" + text + "' is not a texture asset");
					m_EditorBrush.Texture = guid;
					return DevCommandResult::Ok("texture " + std::to_string(guid));
				}
				if (verb == "color") {
					if (args.size() != 4 && args.size() != 5) return DevCommandResult::Error("color needs r g b [a] in 0..1");
					float c[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
					for (std::size_t i = 1; i < args.size(); ++i) {
						if (!ParseFloat(args[i], c[i - 1])) return DevCommandResult::Error("'" + args[i] + "' is not a number");
					}
					m_EditorBrush.Tint = Color{ c[0], c[1], c[2], c[3] };
					return DevCommandResult::Ok("color set");
				}
				if (verb != "stroke") return DevCommandResult::Error("unknown brush command '" + verb + "'");
				if (args.size() < 3 || (args.size() - 1) % 2 != 0) return DevCommandResult::Error("stroke needs x y pairs");
				std::vector<Vec2> points;
				for (std::size_t i = 1; i + 1 < args.size(); i += 2) {
					Vec2 point;
					if (!ParseFloat(args[i], point.x) || !ParseFloat(args[i + 1], point.y)) return DevCommandResult::Error("stroke coordinates must be numbers");
					points.push_back(point);
				}
				Scene* scene = GetContextScene();
				if (!scene) return DevCommandResult::Error("no scene is open");
				if (Application::GetIsPlaying()) return DevCommandResult::Error("the brush only edits in Edit mode");
				const ComponentInfo* tool = GetActiveEditorTool(*scene);
				if (!tool) return DevCommandResult::Error("select one entity with a brush-capable component (e.g. Tilemap 2D) first");
				FinishEditorToolStroke(nullptr);
				if (!BeginEditorToolStroke(scene->GetEntity(m_SelectedEntity), *tool, points.front())) return DevCommandResult::Error("the stroke could not start");
				for (std::size_t i = 1; i < points.size(); ++i) m_EditorToolStroke.Move(points[i]);
				const std::string label = FinishEditorToolStroke(&points.back());
				return DevCommandResult::Ok(label.empty() ? std::string("stroke changed no cells") : label);
			});
		DevConsole::Register(k_UndoCommand, "editor.undo", "Undo the last step of the open scene or prefab, like Ctrl+Z.",
			[this](const std::vector<std::string>&) -> DevCommandResult {
				if (Application::GetIsPlaying()) return DevCommandResult::Error("undo is not available in Play mode");
				m_UndoToastActive = false;
				PerformHistoryAction(false);
				return DevCommandResult::Ok(m_UndoToastActive ? m_UndoToastText : "nothing to undo");
			});
		DevConsole::Register(k_RedoCommand, "editor.redo", "Redo the last undone step of the open scene or prefab, like Ctrl+Y.",
			[this](const std::vector<std::string>&) -> DevCommandResult {
				if (Application::GetIsPlaying()) return DevCommandResult::Error("redo is not available in Play mode");
				m_UndoToastActive = false;
				PerformHistoryAction(true);
				return DevCommandResult::Ok(m_UndoToastActive ? m_UndoToastText : "nothing to redo");
			});
	}

	void ImGuiEditorLayer::UnregisterEditorToolCommands() {
		DevConsole::Unregister(k_BrushCommand);
		DevConsole::Unregister(k_UndoCommand);
		DevConsole::Unregister(k_RedoCommand);
	}
}
