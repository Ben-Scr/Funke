#include "Gui/AnimatorWindow.hpp"

#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorRuntime.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/AnimatorComponent.hpp"
#if FUNKE_WITH_3D
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/MeshAsset.hpp"
#endif
#include "Core/Application.hpp"
#include "Gui/EditorTheme.hpp"
#include "Gui/EditorUI.hpp"
#include "Gui/ImGuiUtils.hpp"
#include "Inspector/PropertyDrawer.hpp"
#include "Inspector/PropertyRegistration.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace Funke {
	namespace {
		constexpr size_t k_MaxUndo = 100;

		ImU32 WithAlpha(ImVec4 color, float alpha) {
			color.w *= alpha;
			return ImGui::GetColorU32(color);
		}

		std::string AssetStem(uint64_t guid) {
			const std::string path = AssetRegistry::ResolvePath(guid);
			return path.empty() ? std::string{} : std::filesystem::path(path).stem().string();
		}

		ImVec2 Add(const ImVec2& a, const ImVec2& b) { return ImVec2(a.x + b.x, a.y + b.y); }
		ImVec2 Sub(const ImVec2& a, const ImVec2& b) { return ImVec2(a.x - b.x, a.y - b.y); }
		ImVec2 Mul(const ImVec2& a, float s) { return ImVec2(a.x * s, a.y * s); }

		// Where the segment from the rect's center towards target leaves the rect.
		ImVec2 RectEdgePoint(const ImVec2& min, const ImVec2& max, const ImVec2& target) {
			const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
			const ImVec2 d = Sub(target, center);
			const float hw = (max.x - min.x) * 0.5f;
			const float hh = (max.y - min.y) * 0.5f;
			if (std::abs(d.x) < 0.0001f && std::abs(d.y) < 0.0001f) return center;
			const float tx = std::abs(d.x) > 0.0001f ? hw / std::abs(d.x) : 1e9f;
			const float ty = std::abs(d.y) > 0.0001f ? hh / std::abs(d.y) : 1e9f;
			const float t = std::min({ tx, ty, 1.0f });
			return Add(center, Mul(d, t));
		}

		float DistanceToSegment(const ImVec2& p, const ImVec2& a, const ImVec2& b) {
			const ImVec2 ab = Sub(b, a);
			const float len2 = ab.x * ab.x + ab.y * ab.y;
			float t = len2 > 0.0f ? ((p.x - a.x) * ab.x + (p.y - a.y) * ab.y) / len2 : 0.0f;
			t = std::clamp(t, 0.0f, 1.0f);
			const ImVec2 q = Add(a, Mul(ab, t));
			return std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y));
		}

		const char* ConditionModeLabel(AnimatorConditionMode mode) {
			switch (mode) {
			case AnimatorConditionMode::Greater: return "Greater";
			case AnimatorConditionMode::Less: return "Less";
			case AnimatorConditionMode::Equals: return "Equals";
			case AnimatorConditionMode::NotEquals: return "Not Equal";
			case AnimatorConditionMode::If: return "True";
			case AnimatorConditionMode::IfNot: return "False";
			}
			return "";
		}

		const char* ParameterTypeLabel(AnimatorParameterType type) {
			switch (type) {
			case AnimatorParameterType::Float: return "Float";
			case AnimatorParameterType::Int: return "Int";
			case AnimatorParameterType::Bool: return "Bool";
			case AnimatorParameterType::Trigger: return "Trigger";
			}
			return "";
		}

		// The clip a double-click or "Edit Clip" opens; a blend tree opens its first motion's.
		uint64_t EditableClip(const AnimatorState& state) {
			if (!state.UsesBlendTree) return state.Clip;
			for (const AnimatorBlendMotion& motion : state.BlendTree.Motions) {
				if (motion.Clip != 0) return motion.Clip;
			}
			return 0;
		}

		bool IsBlendParameter(const AnimatorParameter& parameter) {
			return parameter.Type == AnimatorParameterType::Float || parameter.Type == AnimatorParameterType::Int;
		}

#if FUNKE_WITH_3D
		// Same search as the runtime: the Animator's entity, else the first Skinned Mesh Renderer among its children
		// that no other Animator owns.
		const SkinnedMeshRendererComponent* FindRig(Scene& scene, EntityHandle entity, bool isOwner) {
			auto& registry = scene.GetRegistry();
			if (!registry.valid(entity)) return nullptr;
			if (!isOwner && registry.all_of<AnimatorComponent>(entity)) return nullptr;
			if (const auto* renderer = registry.try_get<SkinnedMeshRendererComponent>(entity)) return renderer;
			for (EntityHandle child : scene.GetEntity(entity).GetChildren()) {
				if (const auto* rig = FindRig(scene, child, false)) return rig;
			}
			return nullptr;
		}
#endif
	}

	std::vector<std::string> AnimatorWindow::RigClipNames() const {
		std::vector<std::string> names;
#if FUNKE_WITH_3D
		if (!m_Scene || !m_Scene->GetRegistry().valid(m_Animator)) return names;
		const SkinnedMeshRendererComponent* rig = FindRig(*m_Scene, m_Animator, true);
		const MeshAsset* asset = rig ? MeshLibrary::Get(rig->Model) : nullptr;
		if (asset && asset->Skin) {
			for (const SkeletalClip& clip : asset->Skin->Clips) names.push_back(clip.Name);
		}
#endif
		return names;
	}

	// Picker for a glTF clip of the rig; returns true (and the new name in value) when the user changed it.
	bool AnimatorWindow::ModelClipCombo(const char* id, const std::vector<std::string>& rigClips, std::string& value) {
		const bool known = value.empty() || std::find(rigClips.begin(), rigClips.end(), value) != rigClips.end();
		const std::string preview = value.empty() ? std::string("None") : known ? value : value + " (missing)";
		bool changed = false;
		if (EditorUI::BeginCombo(id, preview.c_str())) {
			if (ImGui::Selectable("None", value.empty())) { value.clear(); changed = true; }
			for (const std::string& name : rigClips) {
				if (ImGui::Selectable(name.c_str(), name == value)) { value = name; changed = true; }
			}
			EditorUI::EndCombo();
		}
		return changed;
	}

	// ── Target and working copy ──────────────────────────────────────

	void AnimatorWindow::OpenController(uint64_t guid) {
		m_OpenedController = guid;
	}

	void AnimatorWindow::ResolveTarget(Scene* scene, EntityHandle selected) {
		m_Scene = scene;
		m_Animator = entt::null;
		uint64_t selectedController = 0;
		if (scene && scene->GetRegistry().valid(selected)) {
			Entity entity = scene->GetEntity(selected);
			while (entity.IsValid()) {
				if (const AnimatorComponent* animator = scene->GetRegistry().try_get<AnimatorComponent>(entity.GetHandle())) {
					m_Animator = entity.GetHandle();
					selectedController = animator->Controller;
					break;
				}
				entity = entity.GetParent();
			}
		}
		// An Animator selected with a controller of its own wins over a controller opened from the Content Browser.
		if (selectedController != 0 && selectedController != m_OpenedController) {
			m_ControllerGuid = selectedController;
		}
		else if (m_OpenedController != 0) {
			m_ControllerGuid = m_OpenedController;
		}
		else {
			m_ControllerGuid = selectedController;
		}
	}

	void AnimatorWindow::SyncWorkingCopy() {
		if (m_ControllerGuid == 0) {
			m_Loaded = false;
			m_LoadedGuid = 0;
			return;
		}
		std::shared_ptr<const AnimatorController> controller = AnimatorControllerLibrary::Get(m_ControllerGuid);
		if (!controller) {
			m_Loaded = false;
			return;
		}
		if (m_LoadedGuid != m_ControllerGuid) {
			m_Controller = *controller;
			m_LoadedPtr = controller;
			m_LoadedGuid = m_ControllerGuid;
			m_ControllerName = AssetStem(m_ControllerGuid);
			m_FrameOnNextDraw = true;
			m_UndoStack.clear();
			m_RedoStack.clear();
			m_SelectedNode = k_NoNode;
			m_SelectedTransition = -1;
			m_MakingTransitionFrom = k_NoNode;
			m_SelectedLayer = 0;
			if (!m_PendingStateSelection.empty()) {
				// "<layer>/<state>" picks a state of an extra layer; "<layer>/" just the layer.
				std::string stateName = m_PendingStateSelection;
				if (const size_t slash = stateName.find('/'); slash != std::string::npos) {
					if (const int layer = m_Controller.FindLayer(stateName.substr(0, slash)); layer >= 0) m_SelectedLayer = static_cast<size_t>(layer) + 1;
					stateName = stateName.substr(slash + 1);
				}
				if (const int state = Graph().FindState(stateName); state >= 0) m_SelectedNode = state;
				m_PendingStateSelection.clear();
			}
		}
		else if (controller != m_LoadedPtr && m_DraggingNode == k_NoNode) {
			m_Controller = *controller;
			m_LoadedPtr = controller;
			m_SelectedLayer = std::min(m_SelectedLayer, m_Controller.Layers.size());
			if (m_SelectedTransition >= static_cast<int>(Graph().Transitions.size())) m_SelectedTransition = -1;
			if (m_SelectedNode >= static_cast<int>(Graph().States.size())) m_SelectedNode = k_NoNode;
		}
		m_Loaded = true;
	}

	void AnimatorWindow::BeginEdit() {
		m_UndoStack.push_back(m_Controller);
		if (m_UndoStack.size() > k_MaxUndo) m_UndoStack.erase(m_UndoStack.begin());
		m_RedoStack.clear();
	}

	void AnimatorWindow::CommitEdit() {
		if (!m_Loaded) return;
		AnimatorControllerLibrary::Save(m_ControllerGuid, m_Controller);
		m_LoadedPtr = AnimatorControllerLibrary::Get(m_ControllerGuid);
	}

	void AnimatorWindow::LiveEdit() {
		if (!m_Loaded) return;
		AnimatorControllerLibrary::Set(m_ControllerGuid, m_Controller);
		m_LoadedPtr = AnimatorControllerLibrary::Get(m_ControllerGuid);
	}

	void AnimatorWindow::Undo() {
		if (m_UndoStack.empty()) return;
		m_RedoStack.push_back(m_Controller);
		m_Controller = m_UndoStack.back();
		m_UndoStack.pop_back();
		m_SelectedNode = k_NoNode;
		m_SelectedTransition = -1;
		m_SelectedLayer = std::min(m_SelectedLayer, m_Controller.Layers.size());
		CommitEdit();
	}

	void AnimatorWindow::Redo() {
		if (m_RedoStack.empty()) return;
		m_UndoStack.push_back(m_Controller);
		m_Controller = m_RedoStack.back();
		m_RedoStack.pop_back();
		m_SelectedNode = k_NoNode;
		m_SelectedTransition = -1;
		m_SelectedLayer = std::min(m_SelectedLayer, m_Controller.Layers.size());
		CommitEdit();
	}

	void AnimatorWindow::RequestNewController() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project || !m_Scene || !m_Scene->GetRegistry().valid(m_Animator)) return;
		Entity entity = m_Scene->GetEntity(m_Animator);
		const AnimatorComponent& animator = entity.GetComponent<AnimatorComponent>();

		namespace fs = std::filesystem;
		// Next to the clip the Animator plays today.
		const std::string clipPath = animator.Clip != 0 ? AssetRegistry::ResolvePath(animator.Clip) : std::string{};
		const fs::path folder = clipPath.empty() ? Path::FromUtf8(project->AssetsDirectory) : Path::FromUtf8(clipPath).parent_path();
		const std::string stem = entity.GetName().empty() ? std::string("New Controller") : entity.GetName();
		m_NewControllerTarget = m_Animator;
		m_NewControllerDialog.Open(AssetSaveDialog::UniquePath(folder, stem, k_AnimatorControllerExtension), "Animator Controller", k_AnimatorControllerExtension);
	}

	void AnimatorWindow::CreateControllerAt(const std::filesystem::path& path) {
		if (!m_Scene || m_Animator != m_NewControllerTarget || !m_Scene->GetRegistry().valid(m_Animator)) return;
		AnimatorComponent* animatorPtr = m_Scene->GetRegistry().try_get<AnimatorComponent>(m_Animator);
		if (!animatorPtr) return;
		AnimatorComponent& animator = *animatorPtr;

		AnimatorController controller;
		if (animator.Clip != 0) {
			AnimatorState state;
			state.Name = AssetStem(animator.Clip).empty() ? std::string("Default") : AssetStem(animator.Clip);
			state.Clip = animator.Clip;
			controller.States.push_back(std::move(state));
		}
		const std::string pathUtf8 = Path::ToUtf8(path);
		if (!AnimatorControllerLibrary::SaveToFile(pathUtf8, controller)) return;
		const uint64_t guid = AssetRegistry::ImportAssetPathIncremental(pathUtf8);
		if (guid == 0) return;
		// A confirmed overwrite keeps the old GUID; drop its cached contents.
		AnimatorControllerLibrary::Invalidate(guid);
		animator.Controller = guid;
		animator.Clip = 0;
		animator.Runtime.Reset();
		m_Scene->MarkDirty();
		m_OpenedController = 0;
		m_ControllerGuid = guid;
	}

	AnimatorRuntime* AnimatorWindow::LiveRuntime() const {
		if (!Application::GetIsPlaying() || !m_Scene || !m_Scene->GetRegistry().valid(m_Animator)) return nullptr;
		const AnimatorComponent* animator = m_Scene->GetRegistry().try_get<AnimatorComponent>(m_Animator);
		if (!animator || animator->Controller != m_ControllerGuid) return nullptr;
		return animator->Runtime.Get();
	}

	// ── Graph geometry ───────────────────────────────────────────────

	ImVec2 AnimatorWindow::NodeSize() const {
		return ImVec2(ImGui::GetFontSize() * 10.5f * m_Zoom, ImGui::GetFrameHeight() * 1.6f * m_Zoom);
	}

	glm::vec2 AnimatorWindow::NodePosition(int node) const {
		if (node == k_EntryNode) return Graph().EntryPosition;
		if (node == k_AnyNode) return Graph().AnyStatePosition;
		if (node >= 0 && node < static_cast<int>(Graph().States.size())) return Graph().States[static_cast<size_t>(node)].Position;
		return glm::vec2(0.0f);
	}

	void AnimatorWindow::SetNodePosition(int node, const glm::vec2& position) {
		if (node == k_EntryNode) Graph().EntryPosition = position;
		else if (node == k_AnyNode) Graph().AnyStatePosition = position;
		else if (node >= 0 && node < static_cast<int>(Graph().States.size())) Graph().States[static_cast<size_t>(node)].Position = position;
	}

	ImVec2 AnimatorWindow::NodeScreenPos(int node) const {
		const glm::vec2 p = NodePosition(node);
		const ImVec2 size = NodeSize();
		return ImVec2(m_CanvasOrigin.x + m_Pan.x + p.x * m_Zoom - size.x * 0.5f, m_CanvasOrigin.y + m_Pan.y + p.y * m_Zoom - size.y * 0.5f);
	}

	int AnimatorWindow::HitNode(const ImVec2& point) const {
		const ImVec2 size = NodeSize();
		auto inside = [&](int node) {
			const ImVec2 min = NodeScreenPos(node);
			return point.x >= min.x && point.x <= min.x + size.x && point.y >= min.y && point.y <= min.y + size.y;
		};
		for (int i = static_cast<int>(Graph().States.size()) - 1; i >= 0; --i) if (inside(i)) return i;
		if (inside(k_AnyNode)) return k_AnyNode;
		if (inside(k_EntryNode)) return k_EntryNode;
		return k_NoNode;
	}

	bool AnimatorWindow::TransitionSegment(int transition, ImVec2& outFrom, ImVec2& outTo) const {
		const AnimatorTransition& t = Graph().Transitions[static_cast<size_t>(transition)];
		const ImVec2 half = Mul(NodeSize(), 0.5f);
		const ImVec2 fromCenter = Add(NodeScreenPos(t.From), half);
		const ImVec2 toCenter = Add(NodeScreenPos(t.To), half);
		ImVec2 dir = Sub(toCenter, fromCenter);
		const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
		if (len < 1.0f) return false;
		dir = Mul(dir, 1.0f / len);
		const bool reverse = std::any_of(Graph().Transitions.begin(), Graph().Transitions.end(),
			[&](const AnimatorTransition& o) { return o.From == t.To && o.To == t.From; });
		const ImVec2 shift = Mul(ImVec2(-dir.y, dir.x), reverse ? ImGui::GetFontSize() * 0.35f * m_Zoom : 0.0f);
		outFrom = Add(RectEdgePoint(Sub(fromCenter, half), Add(fromCenter, half), toCenter), shift);
		outTo = Add(RectEdgePoint(Sub(toCenter, half), Add(toCenter, half), fromCenter), shift);
		return true;
	}

	int AnimatorWindow::HitTransition(const ImVec2& point) const {
		const float tolerance = std::max(6.0f, ImGui::GetFontSize() * 0.45f);
		int best = -1;
		float bestDistance = tolerance;
		for (int i = 0; i < static_cast<int>(Graph().Transitions.size()); ++i) {
			ImVec2 a, b;
			if (!TransitionSegment(i, a, b)) continue;
			const float distance = DistanceToSegment(point, a, b);
			if (distance <= bestDistance) {
				bestDistance = distance;
				best = i;
			}
		}
		return best;
	}

	void AnimatorWindow::FrameAll(const ImVec2& canvasSize) {
		glm::vec2 lo = glm::min(Graph().EntryPosition, Graph().AnyStatePosition);
		glm::vec2 hi = glm::max(Graph().EntryPosition, Graph().AnyStatePosition);
		for (const AnimatorState& s : Graph().States) {
			lo = glm::min(lo, s.Position);
			hi = glm::max(hi, s.Position);
		}
		const glm::vec2 center = (lo + hi) * 0.5f;
		m_Pan = ImVec2(canvasSize.x * 0.5f - center.x * m_Zoom, canvasSize.y * 0.5f - center.y * m_Zoom);
	}

	void AnimatorWindow::CreateState(const glm::vec2& position, uint64_t clip, const std::string& name) {
		BeginEdit();
		AnimatorState state;
		std::string base = name.empty() ? std::string("New State") : name;
		state.Name = base;
		for (int i = 1; Graph().FindState(state.Name) >= 0; ++i) state.Name = base + " " + std::to_string(i);
		state.Clip = clip;
		state.Position = position;
		Graph().States.push_back(std::move(state));
		if (Graph().States.size() == 1) Graph().DefaultState = 0;
		m_SelectedNode = static_cast<int>(Graph().States.size()) - 1;
		m_SelectedTransition = -1;
		CommitEdit();
	}

	void AnimatorWindow::DeleteSelection() {
		if (m_SelectedTransition >= 0 && m_SelectedTransition < static_cast<int>(Graph().Transitions.size())) {
			BeginEdit();
			Graph().Transitions.erase(Graph().Transitions.begin() + m_SelectedTransition);
			m_SelectedTransition = -1;
			CommitEdit();
		}
		else if (m_SelectedNode >= 0 && m_SelectedNode < static_cast<int>(Graph().States.size())) {
			BeginEdit();
			Graph().RemoveState(m_SelectedNode);
			m_SelectedNode = k_NoNode;
			CommitEdit();
		}
	}

	// ── Render ───────────────────────────────────────────────────────

	void AnimatorWindow::Render(bool* pOpen, Scene* scene, EntityHandle selected) {
		m_FocusedLastFrame = false;
		if (!pOpen || !*pOpen) return;
		EditorUI::NextWindowDefaultSize(0.6f, 1.9f);
		if (!ImGui::Begin("Animator", pOpen, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
			ImGui::End();
			return;
		}
		m_FocusedLastFrame = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		ResolveTarget(scene, selected);
		if (const std::optional<std::filesystem::path> path = m_NewControllerDialog.Poll()) CreateControllerAt(*path);
		SyncWorkingCopy();

		if (!m_Loaded) {
			if (m_ControllerGuid != 0) {
				EditorUI::EmptyState("Controller could not be read", "Check the .animctrl file for JSON errors.");
			}
			else if (scene && scene->GetRegistry().valid(m_Animator)) {
				EditorUI::EmptyState("No controller", "This Animator plays a single clip. A controller adds states and transitions.");
				const float width = ImGui::CalcTextSize("Create Controller...").x + ImGui::GetStyle().FramePadding.x * 2.0f;
				ImGui::SetCursorPosX((ImGui::GetWindowWidth() - width) * 0.5f);
				if (EditorUI::Button("Create Controller...", EditorUI::ButtonVariant::Primary)) RequestNewController();
			}
			else {
				EditorUI::EmptyState("No Animator Controller", "Select an entity with an Animator, or open an .animctrl from the Project panel.");
			}
			ImGui::End();
			return;
		}

		const ImVec2 avail = ImGui::GetContentRegionAvail();
		const float spacing = ImGui::GetStyle().ItemSpacing.x;
		m_ParameterWidth = std::clamp(m_ParameterWidth, 160.0f, std::max(160.0f, avail.x * 0.35f));
		m_DetailsWidth = std::clamp(m_DetailsWidth, 200.0f, std::max(200.0f, avail.x * 0.4f));
		const float graphWidth = std::max(avail.x - m_ParameterWidth - m_DetailsWidth - spacing * 2.0f, 100.0f);

		ImGui::BeginChild("##Parameters", ImVec2(m_ParameterWidth, avail.y), ImGuiChildFlags_Borders);
		RenderParameters(m_ParameterWidth, avail.y);
		ImGui::Spacing();
		RenderLayers(m_ParameterWidth);
		ImGui::EndChild();
		ImGui::SameLine();
		const ImVec2 graphOrigin = ImGui::GetCursorScreenPos();
		RenderGraph(graphOrigin, ImVec2(graphWidth, avail.y));
		ImGui::SameLine();
		ImGui::BeginChild("##Details", ImVec2(m_DetailsWidth, avail.y), ImGuiChildFlags_Borders);
		RenderDetails(m_DetailsWidth, avail.y);
		ImGui::EndChild();

		HandleShortcuts();
		ImGui::End();
	}

	void AnimatorWindow::RenderParameters(float width, float height) {
		(void)height;
		AnimatorRuntime* live = LiveRuntime();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Parameters");
		ImGui::SameLine(width - ImGui::GetFrameHeight() - ImGui::GetStyle().WindowPadding.x * 2.0f);
		if (EditorUI::IconButton("##AddParameter", "plus", "Add parameter")) ImGui::OpenPopup("##AddParameterMenu");
		if (ImGui::BeginPopup("##AddParameterMenu")) {
			for (AnimatorParameterType type : { AnimatorParameterType::Float, AnimatorParameterType::Int, AnimatorParameterType::Bool, AnimatorParameterType::Trigger }) {
				if (ImGui::MenuItem(ParameterTypeLabel(type))) {
					BeginEdit();
					AnimatorParameter parameter;
					parameter.Type = type;
					std::string name = std::string("New ") + ParameterTypeLabel(type);
					parameter.Name = name;
					for (int i = 1; m_Controller.FindParameter(parameter.Name) >= 0; ++i) parameter.Name = name + " " + std::to_string(i);
					m_Controller.Parameters.push_back(std::move(parameter));
					CommitEdit();
				}
			}
			ImGui::EndPopup();
		}
		ImGui::Separator();
		if (m_Controller.Parameters.empty()) {
			ImGui::TextDisabled("No parameters yet.");
			ImGui::TextWrapped("Scripts set them with SetFloat, SetBool, SetTrigger ... to drive transitions.");
		}

		int removeIndex = -1;
		const float valueWidth = ImGui::GetFontSize() * 4.0f;
		for (size_t i = 0; i < m_Controller.Parameters.size(); ++i) {
			AnimatorParameter& p = m_Controller.Parameters[i];
			ImGui::PushID(static_cast<int>(i));
			char name[96];
			std::snprintf(name, sizeof(name), "%s", p.Name.c_str());
			ImGui::SetNextItemWidth(std::max(width - valueWidth - ImGui::GetStyle().ItemSpacing.x - ImGui::GetStyle().WindowPadding.x * 2.0f, 40.0f));
			ImGui::InputText("##name", name, sizeof(name));
			if (ImGui::IsItemDeactivatedAfterEdit() && p.Name != name && name[0] != '\0' && m_Controller.FindParameter(name) < 0) {
				BeginEdit();
				const std::string oldName = m_Controller.Parameters[i].Name;
				m_Controller.Parameters[i].Name = name;
				// Conditions, blend trees and layer weights of every layer follow the rename.
				for (size_t g = 0; g < m_Controller.GraphCount(); ++g) {
					AnimatorGraph& graph = m_Controller.GetGraph(g);
					for (AnimatorTransition& t : graph.Transitions) {
						for (AnimatorCondition& c : t.Conditions) if (c.Parameter == oldName) c.Parameter = name;
					}
					for (AnimatorState& s : graph.States) {
						if (s.BlendTree.Parameter == oldName) s.BlendTree.Parameter = name;
					}
				}
				for (AnimatorLayer& layer : m_Controller.Layers) {
					if (layer.WeightParameter == oldName) layer.WeightParameter = name;
				}
				CommitEdit();
			}
			EditorUI::Tooltip(ParameterTypeLabel(p.Type));
			if (ImGui::BeginPopupContextItem("##ParameterMenu")) {
				if (ImGui::MenuItem("Delete")) removeIndex = static_cast<int>(i);
				ImGui::EndPopup();
			}
			ImGui::SameLine();
			ImGui::SetNextItemWidth(valueWidth);
			if (live) {
				// Live values while playing; changes go to the running Animator only.
				AnimatorStateMachine& machine = live->GetStateMachine();
				switch (p.Type) {
				case AnimatorParameterType::Float: { float v = machine.GetFloat(p.Name); if (ImGui::DragFloat("##live", &v, 0.01f)) machine.SetFloat(p.Name, v); break; }
				case AnimatorParameterType::Int: { int v = machine.GetInt(p.Name); if (ImGui::DragInt("##live", &v)) machine.SetInt(p.Name, v); break; }
				case AnimatorParameterType::Bool: { bool v = machine.GetBool(p.Name); if (ImGuiUtils::ToggleSwitch("##live", &v)) machine.SetBool(p.Name, v); break; }
				case AnimatorParameterType::Trigger: {
					const bool set = machine.GetBool(p.Name);
					if (EditorUI::ToggleButton("Set", set)) {
						if (set) machine.ResetTrigger(p.Name);
						else machine.SetTrigger(p.Name);
					}
					break;
				}
				}
			}
			else {
				switch (p.Type) {
				case AnimatorParameterType::Float: {
					float v = p.DefaultFloat;
					if (ImGui::DragFloat("##default", &v, 0.01f)) { if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; } m_Controller.Parameters[i].DefaultFloat = v; LiveEdit(); }
					if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
					break;
				}
				case AnimatorParameterType::Int: {
					int v = p.DefaultInt;
					if (ImGui::DragInt("##default", &v)) { if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; } m_Controller.Parameters[i].DefaultInt = v; LiveEdit(); }
					if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
					break;
				}
				case AnimatorParameterType::Bool: {
					bool v = p.DefaultBool;
					if (ImGuiUtils::ToggleSwitch("##default", &v)) { BeginEdit(); m_Controller.Parameters[i].DefaultBool = v; CommitEdit(); }
					break;
				}
				case AnimatorParameterType::Trigger:
					ImGui::TextDisabled("Trigger");
					break;
				}
				EditorUI::Tooltip("Value when the Animator starts");
			}
			ImGui::PopID();
		}
		if (removeIndex >= 0) {
			BeginEdit();
			const std::string removed = m_Controller.Parameters[static_cast<size_t>(removeIndex)].Name;
			m_Controller.Parameters.erase(m_Controller.Parameters.begin() + removeIndex);
			for (size_t g = 0; g < m_Controller.GraphCount(); ++g) {
				for (AnimatorTransition& t : m_Controller.GetGraph(g).Transitions) {
					std::erase_if(t.Conditions, [&](const AnimatorCondition& c) { return c.Parameter == removed; });
				}
			}
			for (AnimatorLayer& layer : m_Controller.Layers) {
				if (layer.WeightParameter == removed) layer.WeightParameter.clear();
			}
			CommitEdit();
		}
	}

	void AnimatorWindow::RenderGraph(const ImVec2& origin, const ImVec2& size) {
		m_CanvasOrigin = origin;
		if (m_FrameOnNextDraw) {
			FrameAll(size);
			m_FrameOnNextDraw = false;
			m_FramedCanvasSize = size;
			m_ReframeFramesLeft = 30;
		}
		else if (m_ReframeFramesLeft > 0) {
			// Docking settles the canvas size a few frames after the window first draws; follow it until then.
			--m_ReframeFramesLeft;
			if (std::abs(size.x - m_FramedCanvasSize.x) > 1.0f || std::abs(size.y - m_FramedCanvasSize.y) > 1.0f) {
				FrameAll(size);
				m_FramedCanvasSize = size;
			}
		}
		ImGui::InvisibleButton("##Graph", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
		const bool hovered = ImGui::IsItemHovered();
		const bool active = ImGui::IsItemActive();
		// Clips dropped from the Project panel become states.
		if (ImGui::BeginDragDropTarget()) {
			if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("ASSET_BROWSER_ITEM")) {
				const std::string path(static_cast<const char*>(payload->Data));
				const uint64_t guid = AssetRegistry::GetOrCreateAssetUUID(path);
				if (guid != 0 && AssetRegistry::GetKind(guid) == AssetKind::AnimationClip) {
					const ImVec2 dropMouse = ImGui::GetIO().MousePos;
					const ImVec2 local = Mul(Sub(Sub(dropMouse, origin), m_Pan), 1.0f / m_Zoom);
					CreateState({ local.x, local.y }, guid, std::filesystem::path(path).stem().string());
				}
			}
			ImGui::EndDragDropTarget();
		}

		ImDrawList* draw = ImGui::GetWindowDrawList();
		const ImVec2 max = Add(origin, size);
		draw->AddRectFilled(origin, max, ImGui::GetColorU32(ImGuiCol_ChildBg));
		draw->PushClipRect(origin, max, true);

		// Grid.
		const float grid = 32.0f * m_Zoom;
		const ImU32 gridColor = ImGui::GetColorU32(ImGuiCol_Separator, 0.35f);
		for (float x = std::fmod(m_Pan.x, grid); x < size.x; x += grid) draw->AddLine(ImVec2(origin.x + x, origin.y), ImVec2(origin.x + x, max.y), gridColor);
		for (float y = std::fmod(m_Pan.y, grid); y < size.y; y += grid) draw->AddLine(ImVec2(origin.x, origin.y + y), ImVec2(max.x, origin.y + y), gridColor);

		const ImVec2 nodeSize = NodeSize();
		const ImVec2 half = Mul(nodeSize, 0.5f);
		AnimatorRuntime* live = LiveRuntime();
		AnimatorStateMachine* liveMachine = live ? live->GetLayerMachine(m_SelectedLayer) : nullptr;
		const int liveState = liveMachine ? liveMachine->GetCurrentState() : -1;
		const int liveNext = liveMachine ? liveMachine->GetNextState() : -1;
		const ImVec2 mouse = ImGui::GetIO().MousePos;

		// Line with an arrowhead in its middle.
		auto drawSegment = [&](const ImVec2& a, const ImVec2& b, ImU32 color, float thickness) {
			ImVec2 dir = Sub(b, a);
			const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
			if (len < 1.0f) return;
			dir = Mul(dir, 1.0f / len);
			const ImVec2 normal(-dir.y, dir.x);
			draw->AddLine(a, b, color, thickness);
			const ImVec2 mid = Mul(Add(a, b), 0.5f);
			const float s = ImGui::GetFontSize() * 0.4f * std::max(m_Zoom, 0.6f);
			draw->AddTriangleFilled(Add(mid, Mul(dir, s)), Add(Sub(mid, Mul(dir, s * 0.6f)), Mul(normal, s * 0.8f)),
				Sub(Sub(mid, Mul(dir, s * 0.6f)), Mul(normal, s * 0.8f)), color);
		};

		// Entry -> default state.
		if (!Graph().States.empty()) {
			const ImVec2 entry = Add(NodeScreenPos(k_EntryNode), half);
			const ImVec2 target = Add(NodeScreenPos(Graph().DefaultState), half);
			drawSegment(RectEdgePoint(Sub(entry, half), Add(entry, half), target), RectEdgePoint(Sub(target, half), Add(target, half), entry),
				WithAlpha(EditorTheme::Colors::Warning(), 0.8f), 2.0f);
		}

		// Transitions; a pair in both directions is drawn side by side.
		for (size_t i = 0; i < Graph().Transitions.size(); ++i) {
			const AnimatorTransition& t = Graph().Transitions[i];
			ImVec2 a, b;
			if (!TransitionSegment(static_cast<int>(i), a, b)) continue;
			const bool selected = static_cast<int>(i) == m_SelectedTransition;
			const bool running = liveMachine && liveMachine->IsInTransition() && t.To == liveNext && (t.From == liveState || t.From == k_AnyNode);
			const ImU32 color = selected || running ? ImGui::GetColorU32(EditorTheme::Colors::Accent()) : ImGui::GetColorU32(ImGuiCol_Text, 0.75f);
			drawSegment(a, b, color, selected ? 2.5f : 1.6f);
		}

		if (m_MakingTransitionFrom != k_NoNode) {
			const ImVec2 from = Add(NodeScreenPos(m_MakingTransitionFrom), half);
			drawSegment(RectEdgePoint(Sub(from, half), Add(from, half), mouse), mouse, ImGui::GetColorU32(EditorTheme::Colors::Accent()), 2.0f);
		}

		// Nodes.
		auto drawNode = [&](int node, const std::string& label, ImU32 fill, bool isDefault) {
			const ImVec2 min = NodeScreenPos(node);
			const ImVec2 nodeMax = Add(min, nodeSize);
			const float rounding = 6.0f * m_Zoom;
			draw->AddRectFilled(min, nodeMax, fill, rounding);
			const bool selected = node == m_SelectedNode;
			const bool isLive = node >= 0 && (node == liveState || node == liveNext);
			const ImU32 border = selected || isLive ? ImGui::GetColorU32(EditorTheme::Colors::Accent()) : ImGui::GetColorU32(ImGuiCol_Border);
			draw->AddRect(min, nodeMax, border, rounding, 0, selected || isLive ? 2.0f : 1.0f);
			if (isDefault) draw->AddRectFilled(min, ImVec2(min.x + 4.0f * m_Zoom, nodeMax.y), ImGui::GetColorU32(EditorTheme::Colors::Warning()), rounding, ImDrawFlags_RoundCornersLeft);
			const ImVec2 textSize = ImGui::CalcTextSize(label.c_str());
			draw->PushClipRect(min, nodeMax, true);
			draw->AddText(ImVec2(min.x + (nodeSize.x - textSize.x) * 0.5f, min.y + (nodeSize.y - textSize.y) * 0.5f), ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
			draw->PopClipRect();
			if (live && node >= 0 && (node == liveState || node == liveNext)) {
				// Playback progress along the bottom edge.
				const auto infos = live->GetLayerClipInfos(m_SelectedLayer);
				float progress = 0.0f;
				if (node == liveState) {
					progress = liveMachine->GetCurrentNormalizedTime(infos);
					progress = progress - std::floor(progress);
				}
				else {
					progress = liveMachine->GetTransitionProgress();
				}
				const float barY = nodeMax.y - 4.0f * m_Zoom;
				draw->AddRectFilled(ImVec2(min.x + 4.0f, barY), ImVec2(min.x + 4.0f + (nodeSize.x - 8.0f) * progress, nodeMax.y - 1.5f),
					ImGui::GetColorU32(EditorTheme::Colors::Accent()));
			}
		};
		const ImVec4 surface = ImGui::GetStyleColorVec4(ImGuiCol_FrameBg);
		drawNode(k_EntryNode, "Entry", WithAlpha(EditorTheme::Colors::Success(), 0.35f), false);
		drawNode(k_AnyNode, "Any State", WithAlpha(EditorTheme::Colors::Info(), 0.35f), false);
		for (size_t i = 0; i < Graph().States.size(); ++i) {
			const AnimatorState& state = Graph().States[i];
			const ImU32 fill = state.UsesBlendTree ? WithAlpha(EditorTheme::Colors::Accent(), 0.22f) : ImGui::GetColorU32(surface);
			drawNode(static_cast<int>(i), state.Name, fill, static_cast<int>(i) == Graph().DefaultState);
			if (state.UsesBlendTree) {
				// Three bars of growing length on the right edge mark a blend tree without crowding the name.
				const ImVec2 min = NodeScreenPos(static_cast<int>(i));
				const float unit = ImGui::GetFontSize() * 0.16f * m_Zoom;
				const float right = min.x + nodeSize.x - unit * 2.5f;
				const float midY = min.y + nodeSize.y * 0.5f;
				const ImU32 glyph = ImGui::GetColorU32(EditorTheme::Colors::Accent());
				for (int bar = 0; bar < 3; ++bar) {
					const float y = midY + (static_cast<float>(bar) - 1.0f) * unit * 1.8f;
					draw->AddLine(ImVec2(right - unit * (2.0f + bar * 1.5f), y), ImVec2(right, y), glyph, std::max(1.5f, unit * 0.8f));
				}
			}
		}

		if (Graph().States.empty()) {
			const char* hint = "Right-click to create a state, or drop an .anim clip here";
			const ImVec2 textSize = ImGui::CalcTextSize(hint);
			draw->AddText(ImVec2(origin.x + (size.x - textSize.x) * 0.5f, origin.y + size.y * 0.75f), ImGui::GetColorU32(ImGuiCol_TextDisabled), hint);
		}
		draw->AddText(ImVec2(origin.x + 8.0f, origin.y + 6.0f), ImGui::GetColorU32(ImGuiCol_TextDisabled),
			(m_ControllerName + "  /  " + (m_SelectedLayer == 0 ? std::string("Base Layer") : m_Controller.Layers[m_SelectedLayer - 1].Name)
				+ (live ? "  -  live" : "")).c_str());
		draw->PopClipRect();

		ImGuiIO& io = ImGui::GetIO();
		if (hovered && io.MouseWheel != 0.0f) {
			const ImVec2 local = Mul(Sub(Sub(mouse, origin), m_Pan), 1.0f / m_Zoom);
			m_Zoom = std::clamp(m_Zoom * std::pow(1.1f, io.MouseWheel), 0.4f, 2.0f);
			m_Pan = Sub(Sub(mouse, origin), Mul(ImVec2(local.x, local.y), m_Zoom));
		}

		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
			const int node = HitNode(mouse);
			if (m_MakingTransitionFrom != k_NoNode) {
				if (node >= 0 && node != m_MakingTransitionFrom) {
					BeginEdit();
					AnimatorTransition t;
					t.From = m_MakingTransitionFrom;
					t.To = node;
					// Unity's defaults: state to state plays out before blending; Any State waits for conditions.
					t.HasExitTime = m_MakingTransitionFrom != k_AnyNode;
					t.ExitTime = 0.75f;
					t.Duration = 0.25f;
					Graph().Transitions.push_back(t);
					m_SelectedTransition = static_cast<int>(Graph().Transitions.size()) - 1;
					m_SelectedNode = k_NoNode;
					CommitEdit();
				}
				m_MakingTransitionFrom = k_NoNode;
			}
			else if (node != k_NoNode) {
				m_SelectedNode = node;
				m_SelectedTransition = -1;
				m_DraggingNode = node;
				m_DragEditStarted = false;
			}
			else {
				m_SelectedTransition = HitTransition(mouse);
				m_SelectedNode = k_NoNode;
				if (m_SelectedTransition < 0) m_Panning = true;
			}
		}
		if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
			const int node = HitNode(mouse);
			if (node >= 0) {
				if (const uint64_t clip = EditableClip(Graph().States[static_cast<size_t>(node)]); clip != 0) m_OpenClipRequest = clip;
			}
		}
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) m_Panning = true;
		if (m_Panning) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Middle)) m_Pan = Add(m_Pan, io.MouseDelta);
			else m_Panning = false;
		}
		if (m_DraggingNode != k_NoNode) {
			if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
				if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f) {
					if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
					SetNodePosition(m_DraggingNode, NodePosition(m_DraggingNode) + glm::vec2(io.MouseDelta.x, io.MouseDelta.y) / m_Zoom);
				}
			}
			else {
				if (m_DragEditStarted) CommitEdit();
				m_DraggingNode = k_NoNode;
				m_DragEditStarted = false;
			}
		}
		(void)active;

		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
			m_MakingTransitionFrom = k_NoNode;
			m_ContextPosition = Mul(Sub(Sub(mouse, origin), m_Pan), 1.0f / m_Zoom);
			m_ContextNode = HitNode(mouse);
			m_ContextTransition = m_ContextNode == k_NoNode ? HitTransition(mouse) : -1;
			if (m_ContextNode != k_NoNode) { m_SelectedNode = m_ContextNode; m_SelectedTransition = -1; }
			else if (m_ContextTransition >= 0) { m_SelectedTransition = m_ContextTransition; m_SelectedNode = k_NoNode; }
			ImGui::OpenPopup("##GraphMenu");
		}
		if (ImGui::BeginPopup("##GraphMenu")) {
			if (m_ContextNode >= 0 || m_ContextNode == k_AnyNode) {
				if (ImGui::MenuItem("Make Transition")) m_MakingTransitionFrom = m_ContextNode;
			}
			if (m_ContextNode >= 0) {
				if (ImGui::MenuItem("Set as Default State", nullptr, false, m_ContextNode != Graph().DefaultState)) {
					BeginEdit();
					Graph().DefaultState = m_ContextNode;
					CommitEdit();
				}
				const uint64_t clip = EditableClip(Graph().States[static_cast<size_t>(m_ContextNode)]);
				if (ImGui::MenuItem("Edit Clip", nullptr, false, clip != 0)) m_OpenClipRequest = clip;
				ImGui::Separator();
				if (ImGui::MenuItem("Delete State", "Del")) DeleteSelection();
			}
			else if (m_ContextTransition >= 0) {
				if (ImGui::MenuItem("Delete Transition", "Del")) DeleteSelection();
			}
			else if (m_ContextNode == k_NoNode) {
				if (ImGui::MenuItem("Create State")) CreateState({ m_ContextPosition.x, m_ContextPosition.y }, 0, "New State");
				const std::vector<std::string> rigClips = RigClipNames();
				if (ImGui::MenuItem("Add States From Model", nullptr, false, !rigClips.empty())) AddStatesFromModel({ m_ContextPosition.x, m_ContextPosition.y });
				if (rigClips.empty()) EditorUI::Tooltip("Select an Animator whose entity (or a child) has a Skinned Mesh Renderer with an animated model");
				if (ImGui::MenuItem("Create Blend Tree")) {
					CreateState({ m_ContextPosition.x, m_ContextPosition.y }, 0, "Blend Tree");
					// CreateState already committed one undo step; the tree setup belongs to it.
					AnimatorState& created = Graph().States.back();
					created.UsesBlendTree = true;
					for (const AnimatorParameter& p : m_Controller.Parameters) {
						if (IsBlendParameter(p)) { created.BlendTree.Parameter = p.Name; break; }
					}
					CommitEdit();
				}
				if (ImGui::MenuItem("Frame All", "F")) FrameAll(size);
			}
			ImGui::EndPopup();
		}
	}

	void AnimatorWindow::RenderDetails(float width, float height) {
		(void)width;
		(void)height;
		if (m_SelectedTransition >= 0 && m_SelectedTransition < static_cast<int>(Graph().Transitions.size())) {
			RenderTransitionDetails(m_SelectedTransition);
		}
		else if (m_SelectedNode >= 0 && m_SelectedNode < static_cast<int>(Graph().States.size())) {
			RenderStateDetails(m_SelectedNode);
		}
		else if (m_SelectedNode == k_AnyNode) {
			ImGui::TextUnformatted("Any State");
			ImGui::TextWrapped("Transitions from here can fire from every state, before the current state's own.");
		}
		else if (m_SelectedNode == k_EntryNode) {
			ImGui::TextUnformatted("Entry");
			ImGui::TextWrapped("The Animator starts in the default state (orange arrow). Right-click a state to change it.");
		}
		else if (m_SelectedLayer > 0 && m_SelectedLayer <= m_Controller.Layers.size()) {
			RenderLayerDetails(m_SelectedLayer);
		}
		else {
			EditorUI::EmptyState("Nothing selected", "Select a state or a transition.");
		}
	}

	void AnimatorWindow::SelectLayer(size_t layer) {
		if (layer > m_Controller.Layers.size() || layer == m_SelectedLayer) return;
		m_SelectedLayer = layer;
		m_SelectedNode = k_NoNode;
		m_SelectedTransition = -1;
		m_MakingTransitionFrom = k_NoNode;
		m_FrameOnNextDraw = true;
	}

	void AnimatorWindow::RenderLayers(float width) {
		AnimatorRuntime* live = LiveRuntime();
		ImGui::AlignTextToFramePadding();
		ImGui::TextUnformatted("Layers");
		ImGui::SameLine(width - ImGui::GetFrameHeight() - ImGui::GetStyle().WindowPadding.x * 2.0f);
		ImGui::BeginDisabled(m_Controller.Layers.size() >= static_cast<size_t>(k_MaxAnimatorLayers));
		if (EditorUI::IconButton("##AddLayer", "plus", "Add layer")) {
			BeginEdit();
			AnimatorLayer layer;
			layer.Name = "New Layer";
			for (int i = 1; m_Controller.FindLayer(layer.Name) >= 0; ++i) layer.Name = "New Layer " + std::to_string(i);
			m_Controller.Layers.push_back(std::move(layer));
			CommitEdit();
			SelectLayer(m_Controller.Layers.size());
		}
		ImGui::EndDisabled();
		ImGui::Separator();

		int removeLayer = -1;
		for (size_t i = 0; i <= m_Controller.Layers.size(); ++i) {
			ImGui::PushID(static_cast<int>(i) + 30000);
			std::string label = i == 0 ? std::string("Base Layer") : m_Controller.Layers[i - 1].Name;
			if (live && i > 0) {
				char weight[32];
				std::snprintf(weight, sizeof(weight), "  (%.2f)", live->GetLayerWeight(i));
				label += weight;
			}
			if (ImGui::Selectable(label.c_str(), m_SelectedLayer == i)) SelectLayer(i);
			if (i > 0 && ImGui::BeginPopupContextItem("##LayerMenu")) {
				if (ImGui::MenuItem("Move Up", nullptr, false, i > 1)) {
					BeginEdit();
					std::swap(m_Controller.Layers[i - 1], m_Controller.Layers[i - 2]);
					CommitEdit();
					SelectLayer(i - 1);
				}
				if (ImGui::MenuItem("Move Down", nullptr, false, i < m_Controller.Layers.size())) {
					BeginEdit();
					std::swap(m_Controller.Layers[i - 1], m_Controller.Layers[i]);
					CommitEdit();
					SelectLayer(i + 1);
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Delete Layer")) removeLayer = static_cast<int>(i);
				ImGui::EndPopup();
			}
			ImGui::PopID();
		}
		if (m_Controller.Layers.empty()) ImGui::TextWrapped("Add a layer to play a second state machine on top, e.g. an upper body that waves while the legs run.");
		if (removeLayer > 0) {
			BeginEdit();
			m_Controller.Layers.erase(m_Controller.Layers.begin() + (removeLayer - 1));
			m_SelectedLayer = 0;
			m_SelectedNode = k_NoNode;
			m_SelectedTransition = -1;
			m_FrameOnNextDraw = true;
			CommitEdit();
		}
	}

	void AnimatorWindow::RenderLayerDetails(size_t layerIndex) {
		AnimatorLayer& layer = m_Controller.Layers[layerIndex - 1];
		AnimatorRuntime* live = LiveRuntime();
		ImGui::PushID(static_cast<int>(layerIndex) + 40000);
		ImGui::TextDisabled("Layer");

		char name[96];
		std::snprintf(name, sizeof(name), "%s", layer.Name.c_str());
		ImGuiUtils::BeginInspectorFieldRow("Name");
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##LayerName", name, sizeof(name));
		if (ImGui::IsItemDeactivatedAfterEdit() && layer.Name != name && name[0] != '\0' && m_Controller.FindLayer(name) < 0) {
			BeginEdit();
			m_Controller.Layers[layerIndex - 1].Name = name;
			CommitEdit();
		}

		ImGuiUtils::BeginInspectorFieldRow("Weight");
		ImGui::SetNextItemWidth(-1.0f);
		float weight = layer.Weight;
		ImGui::BeginDisabled(!layer.WeightParameter.empty());
		if (ImGui::SliderFloat("##LayerWeight", &weight, 0.0f, 1.0f, "%.2f")) {
			if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
			m_Controller.Layers[layerIndex - 1].Weight = std::clamp(weight, 0.0f, 1.0f);
			LiveEdit();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
		ImGui::EndDisabled();
		EditorUI::Tooltip("0 = the layer has no effect, 1 = full effect");

		ImGuiUtils::BeginInspectorFieldRow("Weight Parameter");
		ImGui::SetNextItemWidth(-1.0f);
		const std::string preview = layer.WeightParameter.empty() ? std::string("None (use Weight)") : layer.WeightParameter;
		if (EditorUI::BeginCombo("##WeightParameter", preview.c_str())) {
			if (ImGui::Selectable("None (use Weight)", layer.WeightParameter.empty())) {
				BeginEdit();
				m_Controller.Layers[layerIndex - 1].WeightParameter.clear();
				CommitEdit();
			}
			for (const AnimatorParameter& p : m_Controller.Parameters) {
				if (p.Type != AnimatorParameterType::Float) continue;
				if (ImGui::Selectable(p.Name.c_str(), p.Name == layer.WeightParameter)) {
					BeginEdit();
					m_Controller.Layers[layerIndex - 1].WeightParameter = p.Name;
					CommitEdit();
				}
			}
			EditorUI::EndCombo();
		}
		EditorUI::Tooltip("A Float parameter (0..1) that sets the weight while playing, e.g. to fade an aim layer in from a script");

		ImGuiUtils::BeginInspectorFieldRow("Blending");
		ImGui::SetNextItemWidth(-1.0f);
		static const char* k_BlendingLabels[] = { "Override", "Additive" };
		int blending = static_cast<int>(layer.Blending);
		if (ImGui::Combo("##Blending", &blending, k_BlendingLabels, 2)) {
			BeginEdit();
			m_Controller.Layers[layerIndex - 1].Blending = static_cast<AnimatorLayerBlending>(blending);
			CommitEdit();
		}
		EditorUI::Tooltip("Override replaces what the layers below animate; Additive adds each clip's change from its first frame");
		if (live) ImGui::TextDisabled("Live weight: %.2f", live->GetLayerWeight(layerIndex));

		// Bone mask: names of the rig's nodes; each includes everything below it.
		ImGui::Spacing();
		ImGui::TextDisabled("Mask: Bones");
		ImGui::Separator();
		const std::vector<std::string> nodes = RigNodeNames();
		int removeBone = -1;
		for (size_t b = 0; b < layer.Mask.Bones.size(); ++b) {
			ImGui::PushID(static_cast<int>(b));
			const bool known = nodes.empty() || std::find(nodes.begin(), nodes.end(), layer.Mask.Bones[b]) != nodes.end();
			ImGui::AlignTextToFramePadding();
			if (known) ImGui::TextUnformatted(layer.Mask.Bones[b].c_str());
			else ImGui::TextColored(EditorTheme::Colors::Warning(), "%s (missing)", layer.Mask.Bones[b].c_str());
			ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
			if (EditorUI::IconButton("##RemoveBone", "minus", "Remove bone")) removeBone = static_cast<int>(b);
			ImGui::PopID();
		}
		if (layer.Mask.Bones.empty()) ImGui::TextDisabled("All bones");
		if (removeBone >= 0) {
			BeginEdit();
			auto& bones = m_Controller.Layers[layerIndex - 1].Mask.Bones;
			bones.erase(bones.begin() + removeBone);
			CommitEdit();
		}
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::BeginDisabled(nodes.empty());
		if (EditorUI::BeginCombo("##AddBone", "Add Bone...")) {
			for (const std::string& node : nodes) {
				const auto& bones = m_Controller.Layers[layerIndex - 1].Mask.Bones;
				if (std::find(bones.begin(), bones.end(), node) != bones.end()) continue;
				if (ImGui::Selectable(node.c_str())) {
					BeginEdit();
					m_Controller.Layers[layerIndex - 1].Mask.Bones.push_back(node);
					CommitEdit();
				}
			}
			EditorUI::EndCombo();
		}
		ImGui::EndDisabled();
		if (nodes.empty()) EditorUI::Tooltip("Select an Animator whose entity (or a child) has a Skinned Mesh Renderer with a rigged model");

		// Entity mask: paths as in .anim tracks; each includes its children, "" is the Animator's own entity.
		ImGui::Spacing();
		ImGui::TextDisabled("Mask: Entities");
		ImGui::Separator();
		int removePath = -1;
		for (size_t p = 0; p < layer.Mask.Paths.size(); ++p) {
			ImGui::PushID(static_cast<int>(p) + 50000);
			char path[160];
			std::snprintf(path, sizeof(path), "%s", layer.Mask.Paths[p].c_str());
			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x);
			ImGui::InputTextWithHint("##Path", "(this entity)", path, sizeof(path));
			if (ImGui::IsItemDeactivatedAfterEdit() && layer.Mask.Paths[p] != path) {
				BeginEdit();
				m_Controller.Layers[layerIndex - 1].Mask.Paths[p] = path;
				CommitEdit();
			}
			EditorUI::Tooltip("Child path like Arm/Hand; it includes the children below it. Empty = the Animator's entity alone");
			ImGui::SameLine();
			if (EditorUI::IconButton("##RemovePath", "minus", "Remove entity")) removePath = static_cast<int>(p);
			ImGui::PopID();
		}
		if (layer.Mask.Paths.empty()) ImGui::TextDisabled("All entities");
		if (removePath >= 0) {
			BeginEdit();
			auto& paths = m_Controller.Layers[layerIndex - 1].Mask.Paths;
			paths.erase(paths.begin() + removePath);
			CommitEdit();
		}
		if (EditorUI::Button("Add Entity Path")) {
			BeginEdit();
			m_Controller.Layers[layerIndex - 1].Mask.Paths.push_back({});
			CommitEdit();
		}

		ImGui::Spacing();
		if (EditorUI::Button("Delete Layer", EditorUI::ButtonVariant::Danger)) {
			BeginEdit();
			m_Controller.Layers.erase(m_Controller.Layers.begin() + static_cast<std::ptrdiff_t>(layerIndex - 1));
			m_SelectedLayer = 0;
			m_FrameOnNextDraw = true;
			CommitEdit();
		}
		ImGui::PopID();
	}

	std::vector<std::string> AnimatorWindow::RigNodeNames() const {
		std::vector<std::string> names;
#if FUNKE_WITH_3D
		if (!m_Scene || !m_Scene->GetRegistry().valid(m_Animator)) return names;
		const SkinnedMeshRendererComponent* rig = FindRig(*m_Scene, m_Animator, true);
		const MeshAsset* asset = rig ? MeshLibrary::Get(rig->Model) : nullptr;
		if (asset && asset->Skin) {
			// Parents first, like the hierarchy.
			for (uint32_t node : asset->Skin->NodeOrder) {
				if (node < asset->Skin->Nodes.size()) names.push_back(asset->Skin->Nodes[node].Name);
			}
		}
#endif
		return names;
	}

	void AnimatorWindow::RenderStateDetails(int stateIndex) {
		AnimatorState& state = Graph().States[static_cast<size_t>(stateIndex)];
		ImGui::PushID(stateIndex);
		ImGui::TextDisabled(stateIndex == Graph().DefaultState ? "State (default)" : "State");

		char name[96];
		std::snprintf(name, sizeof(name), "%s", state.Name.c_str());
		ImGuiUtils::BeginInspectorFieldRow("Name");
		ImGui::SetNextItemWidth(-1.0f);
		ImGui::InputText("##Name", name, sizeof(name));
		if (ImGui::IsItemDeactivatedAfterEdit() && state.Name != name && name[0] != '\0' && Graph().FindState(name) < 0) {
			BeginEdit();
			Graph().States[static_cast<size_t>(stateIndex)].Name = name;
			CommitEdit();
		}

		ImGuiUtils::BeginInspectorFieldRow("Motion");
		ImGui::SetNextItemWidth(-1.0f);
		static const char* k_MotionLabels[] = { "Clip", "Blend Tree" };
		int motionKind = state.UsesBlendTree ? 1 : 0;
		if (ImGui::Combo("##Motion", &motionKind, k_MotionLabels, 2)) {
			BeginEdit();
			AnimatorState& edited = Graph().States[static_cast<size_t>(stateIndex)];
			edited.UsesBlendTree = motionKind == 1;
			// A new tree starts from the state's clip and the first parameter that can drive it.
			if (edited.UsesBlendTree && edited.BlendTree.Motions.empty() && edited.Clip != 0) {
				edited.BlendTree.Motions.push_back({ edited.Clip, 0.0f, 1.0f });
			}
			if (edited.UsesBlendTree && edited.BlendTree.Parameter.empty()) {
				for (const AnimatorParameter& p : m_Controller.Parameters) {
					if (IsBlendParameter(p)) { edited.BlendTree.Parameter = p.Name; break; }
				}
			}
			CommitEdit();
		}
		EditorUI::Tooltip("A blend tree mixes several clips by a Float or Int parameter, e.g. Idle / Walk / Run by Speed");

		if (Graph().States[static_cast<size_t>(stateIndex)].UsesBlendTree) {
			RenderBlendTreeDetails(stateIndex);
		}
		else {
			RenderStateClipField(stateIndex);
		}

		ImGuiUtils::BeginInspectorFieldRow("Speed");
		ImGui::SetNextItemWidth(-1.0f);
		float speed = state.Speed;
		if (ImGui::DragFloat("##Speed", &speed, 0.01f, -10.0f, 10.0f, "%.2f")) {
			if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
			Graph().States[static_cast<size_t>(stateIndex)].Speed = speed;
			LiveEdit();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }

		ImGuiUtils::BeginInspectorFieldRow("Loop");
		ImGui::SetNextItemWidth(-1.0f);
		static const char* k_LoopLabels[] = { "From Clip", "Loop", "Once" };
		int loop = static_cast<int>(state.Loop);
		if (ImGui::Combo("##Loop", &loop, k_LoopLabels, 3)) {
			BeginEdit();
			Graph().States[static_cast<size_t>(stateIndex)].Loop = static_cast<AnimatorStateLoop>(loop);
			CommitEdit();
		}

		if (stateIndex != Graph().DefaultState && EditorUI::Button("Set as Default State")) {
			BeginEdit();
			Graph().DefaultState = stateIndex;
			CommitEdit();
		}
		if (const uint64_t editable = EditableClip(Graph().States[static_cast<size_t>(stateIndex)]); editable != 0) {
			ImGui::SameLine();
			if (EditorUI::Button("Edit Clip")) m_OpenClipRequest = editable;
		}

		ImGui::Spacing();
		ImGui::TextDisabled("Transitions");
		ImGui::Separator();
		bool any = false;
		for (size_t i = 0; i < Graph().Transitions.size(); ++i) {
			const AnimatorTransition& t = Graph().Transitions[i];
			if (t.From != stateIndex) continue;
			any = true;
			const std::string label = "-> " + Graph().States[static_cast<size_t>(t.To)].Name + "##t" + std::to_string(i);
			if (ImGui::Selectable(label.c_str())) {
				m_SelectedTransition = static_cast<int>(i);
				m_SelectedNode = k_NoNode;
			}
		}
		if (!any) ImGui::TextDisabled("None. Right-click the state > Make Transition.");
		ImGui::PopID();
	}

	void AnimatorWindow::RenderStateClipField(int stateIndex) {
		AnimatorWindow* self = this;
		PropertyDescriptor clip;
		clip.Name = "Clip";
		clip.DisplayName = "Clip";
		clip.Type = PropertyType::AssetRef;
		clip.Metadata.AssetKindFilter = AssetKind::AnimationClip;
		clip.Get = [self, stateIndex](const Entity&) -> PropertyValue {
			PropertyValue v;
			v.Type = PropertyType::AssetRef;
			v.UIntValue = stateIndex < static_cast<int>(self->Graph().States.size()) ? self->Graph().States[static_cast<size_t>(stateIndex)].Clip : 0;
			return v;
		};
		clip.Set = [self, stateIndex](Entity&, const PropertyValue& v) {
			if (stateIndex >= static_cast<int>(self->Graph().States.size())) return;
			self->BeginEdit();
			AnimationClipLibrary::Invalidate(v.UIntValue);
			self->Graph().States[static_cast<size_t>(stateIndex)].Clip = v.UIntValue;
			self->CommitEdit();
		};
		const Entity placeholder = Entity::Null;
		const bool usesModelClip = !Graph().States[static_cast<size_t>(stateIndex)].ModelClip.empty();
		ImGui::BeginDisabled(usesModelClip);
		PropertyDrawer::Draw(std::span<const Entity>(&placeholder, 1), clip, "animctrl:" + std::to_string(m_ControllerGuid) + ".state" + std::to_string(stateIndex) + ".Clip");
		ImGui::EndDisabled();

		const std::vector<std::string> rigClips = RigClipNames();
		if (rigClips.empty() && !usesModelClip) return;
		ImGuiUtils::BeginInspectorFieldRow("Model Clip");
		ImGui::SetNextItemWidth(-1.0f);
		std::string value = Graph().States[static_cast<size_t>(stateIndex)].ModelClip;
		if (ModelClipCombo("##ModelClip", rigClips, value)) {
			BeginEdit();
			Graph().States[static_cast<size_t>(stateIndex)].ModelClip = value;
			CommitEdit();
		}
		EditorUI::Tooltip("An animation of the glTF model on this Animator's Skinned Mesh Renderer; used instead of Clip");
	}

	void AnimatorWindow::AddStatesFromModel(const glm::vec2& position) {
		const std::vector<std::string> rigClips = RigClipNames();
		BeginEdit();
		int added = 0;
		for (const std::string& name : rigClips) {
			const bool exists = std::any_of(Graph().States.begin(), Graph().States.end(),
				[&](const AnimatorState& s) { return s.ModelClip == name; });
			if (exists) continue;
			AnimatorState state;
			state.Name = name.empty() ? std::string("Clip") : name;
			const std::string base = state.Name;
			for (int i = 1; Graph().FindState(state.Name) >= 0; ++i) state.Name = base + " " + std::to_string(i);
			state.ModelClip = name;
			// A column of nodes, four per row.
			state.Position = position + glm::vec2(static_cast<float>(added % 4) * 220.0f, static_cast<float>(added / 4) * 90.0f);
			Graph().States.push_back(std::move(state));
			++added;
		}
		if (added == 0) {
			m_UndoStack.pop_back();
			return;
		}
		if (Graph().States.size() == static_cast<size_t>(added)) Graph().DefaultState = 0;
		m_SelectedNode = k_NoNode;
		m_SelectedTransition = -1;
		CommitEdit();
	}

	void AnimatorWindow::RenderBlendTreeDetails(int stateIndex) {
		const AnimatorBlendTree& tree = Graph().States[static_cast<size_t>(stateIndex)].BlendTree;
		AnimatorRuntime* live = LiveRuntime();

		ImGuiUtils::BeginInspectorFieldRow("Parameter");
		ImGui::SetNextItemWidth(-1.0f);
		const int parameterIndex = m_Controller.FindParameter(tree.Parameter);
		const bool parameterValid = parameterIndex >= 0 && IsBlendParameter(m_Controller.Parameters[static_cast<size_t>(parameterIndex)]);
		const std::string preview = tree.Parameter.empty() ? std::string("None")
			: parameterValid ? tree.Parameter
			: tree.Parameter + (parameterIndex >= 0 ? " (not Float/Int)" : " (missing)");
		if (EditorUI::BeginCombo("##BlendParameter", preview.c_str())) {
			for (const AnimatorParameter& p : m_Controller.Parameters) {
				if (!IsBlendParameter(p)) continue;
				if (ImGui::Selectable(p.Name.c_str(), p.Name == tree.Parameter)) {
					BeginEdit();
					Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Parameter = p.Name;
					CommitEdit();
				}
			}
			EditorUI::EndCombo();
		}
		EditorUI::Tooltip("Float or Int parameter that picks the mix; scripts set it with SetFloat / SetInteger");
		if (!parameterValid) {
			ImGui::PushStyleColor(ImGuiCol_Text, EditorTheme::Colors::Warning());
			ImGui::TextWrapped(m_Controller.Parameters.empty() || parameterIndex < 0
				? "Add a Float parameter (left) and pick it here."
				: "Blend trees need a Float or Int parameter.");
			ImGui::PopStyleColor();
		}

		ImGui::Spacing();
		ImGui::TextDisabled("Motions");
		ImGui::Separator();
		const std::span<const float> weights = live ? live->GetBlendWeights(stateIndex, m_SelectedLayer) : std::span<const float>{};
		const std::vector<std::string> rigClips = RigClipNames();
		int removeMotion = -1;
		const size_t motionCount = tree.Motions.size();
		for (size_t m = 0; m < motionCount; ++m) {
			const AnimatorBlendMotion& motion = Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Motions[m];
			ImGui::PushID(static_cast<int>(m) + 20000);

			AnimatorWindow* self = this;
			const size_t motionIndex = m;
			PropertyDescriptor clip;
			clip.Name = "Clip";
			clip.DisplayName = "Clip";
			clip.Type = PropertyType::AssetRef;
			clip.Metadata.AssetKindFilter = AssetKind::AnimationClip;
			clip.Get = [self, stateIndex, motionIndex](const Entity&) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				const auto& states = self->Graph().States;
				if (stateIndex < static_cast<int>(states.size()) && motionIndex < states[static_cast<size_t>(stateIndex)].BlendTree.Motions.size()) {
					v.UIntValue = states[static_cast<size_t>(stateIndex)].BlendTree.Motions[motionIndex].Clip;
				}
				return v;
			};
			clip.Set = [self, stateIndex, motionIndex](Entity&, const PropertyValue& v) {
				auto& states = self->Graph().States;
				if (stateIndex >= static_cast<int>(states.size()) || motionIndex >= states[static_cast<size_t>(stateIndex)].BlendTree.Motions.size()) return;
				self->BeginEdit();
				AnimationClipLibrary::Invalidate(v.UIntValue);
				states[static_cast<size_t>(stateIndex)].BlendTree.Motions[motionIndex].Clip = v.UIntValue;
				self->CommitEdit();
			};
			const Entity placeholder = Entity::Null;
			ImGui::BeginDisabled(!motion.ModelClip.empty());
			PropertyDrawer::Draw(std::span<const Entity>(&placeholder, 1), clip,
				"animctrl:" + std::to_string(m_ControllerGuid) + ".state" + std::to_string(stateIndex) + ".motion" + std::to_string(m) + ".Clip");
			ImGui::EndDisabled();
			if (!rigClips.empty() || !motion.ModelClip.empty()) {
				ImGuiUtils::BeginInspectorFieldRow("Model Clip");
				ImGui::SetNextItemWidth(-1.0f);
				std::string value = motion.ModelClip;
				if (ModelClipCombo("##MotionModelClip", rigClips, value)) {
					BeginEdit();
					Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Motions[m].ModelClip = value;
					CommitEdit();
				}
			}

			const float rowWidth = ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x;
			ImGui::SetNextItemWidth(rowWidth * 0.5f - ImGui::GetStyle().ItemSpacing.x);
			float threshold = motion.Threshold;
			if (ImGui::DragFloat("##Threshold", &threshold, 0.01f, 0.0f, 0.0f, "at %.2f")) {
				if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
				Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Motions[m].Threshold = threshold;
				LiveEdit();
			}
			if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
			EditorUI::Tooltip("Threshold: the parameter value at which this clip plays alone");
			ImGui::SameLine();
			ImGui::SetNextItemWidth(rowWidth * 0.5f);
			float speed = motion.Speed;
			if (ImGui::DragFloat("##MotionSpeed", &speed, 0.01f, 0.01f, 10.0f, "x%.2f")) {
				if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
				Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Motions[m].Speed = std::max(speed, 0.01f);
				LiveEdit();
			}
			if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
			EditorUI::Tooltip("Playback rate of this clip in the mix");
			ImGui::SameLine();
			if (EditorUI::IconButton("##RemoveMotion", "minus", "Remove motion")) removeMotion = static_cast<int>(m);

			if (m < weights.size()) {
				// Live weight of this motion.
				const ImVec2 start = ImGui::GetCursorScreenPos();
				const float width = ImGui::GetContentRegionAvail().x;
				const float height = std::max(3.0f, ImGui::GetFontSize() * 0.25f);
				ImDrawList* draw = ImGui::GetWindowDrawList();
				draw->AddRectFilled(start, ImVec2(start.x + width, start.y + height), ImGui::GetColorU32(ImGuiCol_FrameBg));
				draw->AddRectFilled(start, ImVec2(start.x + width * std::clamp(weights[m], 0.0f, 1.0f), start.y + height),
					ImGui::GetColorU32(EditorTheme::Colors::Accent()));
				ImGui::Dummy(ImVec2(width, height));
			}
			ImGui::Spacing();
			ImGui::PopID();
		}
		if (motionCount == 0) ImGui::TextDisabled("No motions yet.");
		if (removeMotion >= 0) {
			BeginEdit();
			auto& motions = Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Motions;
			motions.erase(motions.begin() + removeMotion);
			CommitEdit();
		}
		if (EditorUI::Button("Add Motion")) {
			BeginEdit();
			auto& motions = Graph().States[static_cast<size_t>(stateIndex)].BlendTree.Motions;
			// Continues the spacing of the last two thresholds (0, 1, 2, ... for a new tree).
			float next = 0.0f;
			if (motions.size() >= 2) next = motions.back().Threshold + (motions.back().Threshold - motions[motions.size() - 2].Threshold);
			else if (motions.size() == 1) next = motions.back().Threshold + 1.0f;
			motions.push_back({ 0, next, 1.0f });
			CommitEdit();
		}
		if (live && parameterValid) {
			ImGui::SameLine();
			const AnimatorParameter& p = m_Controller.Parameters[static_cast<size_t>(parameterIndex)];
			const float value = p.Type == AnimatorParameterType::Int ? static_cast<float>(live->GetStateMachine().GetInt(p.Name))
				: live->GetStateMachine().GetFloat(p.Name);
			ImGui::TextDisabled("%s = %.2f", p.Name.c_str(), value);
		}
	}

	void AnimatorWindow::RenderTransitionDetails(int transitionIndex) {
		AnimatorTransition& t = Graph().Transitions[static_cast<size_t>(transitionIndex)];
		ImGui::PushID(transitionIndex + 10000);
		const std::string from = t.From == k_AnyNode ? std::string("Any State") : Graph().States[static_cast<size_t>(t.From)].Name;
		const std::string to = Graph().States[static_cast<size_t>(t.To)].Name;
		ImGui::TextDisabled("Transition");
		ImGui::TextUnformatted((from + "  ->  " + to).c_str());
		ImGui::Separator();

		bool hasExit = t.HasExitTime;
		if (ImGuiUtils::Switch("Has Exit Time", &hasExit)) {
			BeginEdit();
			Graph().Transitions[static_cast<size_t>(transitionIndex)].HasExitTime = hasExit;
			CommitEdit();
		}
		EditorUI::Tooltip("Waits until the source state reaches Exit Time (in clip lengths) before checking the conditions");
		ImGui::BeginDisabled(!t.HasExitTime);
		ImGuiUtils::BeginInspectorFieldRow("Exit Time");
		ImGui::SetNextItemWidth(-1.0f);
		float exitTime = t.ExitTime;
		if (ImGui::DragFloat("##ExitTime", &exitTime, 0.01f, 0.0f, 100.0f, "%.2f")) {
			if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
			Graph().Transitions[static_cast<size_t>(transitionIndex)].ExitTime = std::max(exitTime, 0.0f);
			LiveEdit();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
		ImGui::EndDisabled();

		ImGuiUtils::BeginInspectorFieldRow("Duration");
		ImGui::SetNextItemWidth(-1.0f);
		float duration = t.Duration;
		if (ImGui::DragFloat("##Duration", &duration, 0.01f, 0.0f, 10.0f, "%.2f s")) {
			if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
			Graph().Transitions[static_cast<size_t>(transitionIndex)].Duration = std::max(duration, 0.0f);
			LiveEdit();
		}
		if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
		EditorUI::Tooltip("Crossfade length in seconds");

		if (t.From == k_AnyNode) {
			bool toSelf = t.CanTransitionToSelf;
			if (ImGuiUtils::Switch("Can Transition To Self", &toSelf)) {
				BeginEdit();
				Graph().Transitions[static_cast<size_t>(transitionIndex)].CanTransitionToSelf = toSelf;
				CommitEdit();
			}
		}

		ImGui::Spacing();
		ImGui::TextDisabled("Conditions");
		ImGui::Separator();
		if (t.Conditions.empty()) {
			ImGui::TextWrapped(t.HasExitTime ? "None: the transition fires at Exit Time." : "None: the transition fires immediately.");
		}
		int removeCondition = -1;
		for (size_t c = 0; c < t.Conditions.size(); ++c) {
			AnimatorCondition& condition = Graph().Transitions[static_cast<size_t>(transitionIndex)].Conditions[c];
			ImGui::PushID(static_cast<int>(c));
			const int parameterIndex = m_Controller.FindParameter(condition.Parameter);
			const AnimatorParameterType type = parameterIndex >= 0 ? m_Controller.Parameters[static_cast<size_t>(parameterIndex)].Type : AnimatorParameterType::Float;
			const float rowWidth = ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - ImGui::GetStyle().ItemSpacing.x;

			ImGui::SetNextItemWidth(rowWidth * 0.45f);
			const std::string preview = parameterIndex >= 0 ? condition.Parameter : (condition.Parameter.empty() ? std::string("Parameter") : condition.Parameter + " (missing)");
			if (EditorUI::BeginCombo("##Parameter", preview.c_str())) {
				for (const AnimatorParameter& p : m_Controller.Parameters) {
					if (ImGui::Selectable(p.Name.c_str(), p.Name == condition.Parameter)) {
						BeginEdit();
						AnimatorCondition& edited = Graph().Transitions[static_cast<size_t>(transitionIndex)].Conditions[c];
						edited.Parameter = p.Name;
						const bool boolLike = p.Type == AnimatorParameterType::Bool || p.Type == AnimatorParameterType::Trigger;
						if (boolLike && edited.Mode != AnimatorConditionMode::If && edited.Mode != AnimatorConditionMode::IfNot) edited.Mode = AnimatorConditionMode::If;
						if (!boolLike && (edited.Mode == AnimatorConditionMode::If || edited.Mode == AnimatorConditionMode::IfNot)) edited.Mode = AnimatorConditionMode::Greater;
						CommitEdit();
					}
				}
				EditorUI::EndCombo();
			}
			ImGui::SameLine();

			std::vector<AnimatorConditionMode> modes;
			if (type == AnimatorParameterType::Trigger) modes = { AnimatorConditionMode::If };
			else if (type == AnimatorParameterType::Bool) modes = { AnimatorConditionMode::If, AnimatorConditionMode::IfNot };
			else if (type == AnimatorParameterType::Int) modes = { AnimatorConditionMode::Greater, AnimatorConditionMode::Less, AnimatorConditionMode::Equals, AnimatorConditionMode::NotEquals };
			else modes = { AnimatorConditionMode::Greater, AnimatorConditionMode::Less };
			const bool needsValue = type == AnimatorParameterType::Float || type == AnimatorParameterType::Int;
			ImGui::SetNextItemWidth(needsValue ? rowWidth * 0.27f : rowWidth * 0.55f - ImGui::GetStyle().ItemSpacing.x);
			if (EditorUI::BeginCombo("##Mode", type == AnimatorParameterType::Trigger ? "Set" : ConditionModeLabel(condition.Mode))) {
				for (AnimatorConditionMode mode : modes) {
					if (ImGui::Selectable(type == AnimatorParameterType::Trigger ? "Set" : ConditionModeLabel(mode), mode == condition.Mode)) {
						BeginEdit();
						Graph().Transitions[static_cast<size_t>(transitionIndex)].Conditions[c].Mode = mode;
						CommitEdit();
					}
				}
				EditorUI::EndCombo();
			}
			if (needsValue) {
				ImGui::SameLine();
				ImGui::SetNextItemWidth(rowWidth * 0.28f - ImGui::GetStyle().ItemSpacing.x);
				float threshold = condition.Threshold;
				const bool changed = type == AnimatorParameterType::Int
					? [&]() { int v = static_cast<int>(threshold); const bool r = ImGui::DragInt("##Threshold", &v); threshold = static_cast<float>(v); return r; }()
					: ImGui::DragFloat("##Threshold", &threshold, 0.01f, 0.0f, 0.0f, "%.2f");
				if (changed) {
					if (!m_DragEditStarted) { BeginEdit(); m_DragEditStarted = true; }
					Graph().Transitions[static_cast<size_t>(transitionIndex)].Conditions[c].Threshold = threshold;
					LiveEdit();
				}
				if (ImGui::IsItemDeactivatedAfterEdit()) { CommitEdit(); m_DragEditStarted = false; }
			}
			ImGui::SameLine();
			if (EditorUI::IconButton("##Remove", "minus", "Remove condition")) removeCondition = static_cast<int>(c);
			ImGui::PopID();
		}
		if (removeCondition >= 0) {
			BeginEdit();
			auto& conditions = Graph().Transitions[static_cast<size_t>(transitionIndex)].Conditions;
			conditions.erase(conditions.begin() + removeCondition);
			CommitEdit();
		}
		ImGui::BeginDisabled(m_Controller.Parameters.empty());
		if (EditorUI::Button("Add Condition")) {
			BeginEdit();
			AnimatorCondition condition;
			const AnimatorParameter& p = m_Controller.Parameters.front();
			condition.Parameter = p.Name;
			condition.Mode = p.Type == AnimatorParameterType::Bool || p.Type == AnimatorParameterType::Trigger ? AnimatorConditionMode::If : AnimatorConditionMode::Greater;
			Graph().Transitions[static_cast<size_t>(transitionIndex)].Conditions.push_back(condition);
			CommitEdit();
		}
		ImGui::EndDisabled();
		if (m_Controller.Parameters.empty()) EditorUI::Tooltip("Add a parameter first");
		ImGui::Spacing();
		if (EditorUI::Button("Delete Transition", EditorUI::ButtonVariant::Danger)) DeleteSelection();
		ImGui::PopID();
	}

	void AnimatorWindow::HandleShortcuts() {
		if (!m_FocusedLastFrame || ImGui::GetIO().WantTextInput) return;
		const bool ctrl = ImGui::GetIO().KeyCtrl;
		if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
			if (ImGui::GetIO().KeyShift) Redo();
			else Undo();
			return;
		}
		if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) Redo();
		if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) m_MakingTransitionFrom = k_NoNode;
		if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_F, false)) m_FrameOnNextDraw = true;
		if (!ctrl && (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) DeleteSelection();
	}

}
