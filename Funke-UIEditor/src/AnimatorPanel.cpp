// The Animator panel: edits the .animctrl state machine of the selected Animator, on the kit's NodeGraph, PropertyGrid and NavigationList: parameters and
// layers on the left, the layer's states and transitions in the middle, the chosen state, transition or layer on the
// right. Every edit is written to the .animctrl at once and is one step of the shell's undo history.
#include "PanelInput.hpp"
#include "Utils/ExpressionEvaluator.hpp"
#include "Editor/AnimationPreview.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "EditorCommands.hpp"
#include "Gui/AssetSaveDialog.hpp"
#include "Panels.hpp"
#include "SettingsWindow.hpp"

#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Animation/AnimatorRuntime.hpp"
#include "Animation/AnimatorStateMachine.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Window.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Path.hpp"
#include "Undo/EditCommand.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <stdexcept>

namespace Funke::UIEditor {
	using namespace UI;

	namespace {
		constexpr Key k_Root = k_AnimatorFirst;
		constexpr Key k_Empty = k_AnimatorFirst + 10, k_CreateButton = k_AnimatorFirst + 16;
		constexpr Key k_Left = k_AnimatorFirst + 100, k_LayerHeader = k_AnimatorFirst + 101, k_LayerTitle = k_AnimatorFirst + 102,
			k_AddLayer = k_AnimatorFirst + 103, k_AddLayerIcon = k_AnimatorFirst + 104, k_LayerHint = k_AnimatorFirst + 105, k_LeftLine = k_AnimatorFirst + 106,
			k_LayerSpacer = k_AnimatorFirst + 107;
		constexpr Key k_Center = k_AnimatorFirst + 120, k_Crumb = k_AnimatorFirst + 121, k_CrumbEntity = k_AnimatorFirst + 122,
			k_CrumbSlash = k_AnimatorFirst + 123, k_CrumbLayer = k_AnimatorFirst + 124, k_CrumbSpacer = k_AnimatorFirst + 125,
			k_CrumbAsset = k_AnimatorFirst + 126, k_CrumbLine = k_AnimatorFirst + 127, k_GraphHost = k_AnimatorFirst + 128, k_CrumbLive = k_AnimatorFirst + 129;
		constexpr Key k_Right = k_AnimatorFirst + 140;
		constexpr Key k_Narrow = k_AnimatorFirst + 141, k_NarrowSide = k_AnimatorFirst + 142, k_NarrowSeam = k_AnimatorFirst + 143,
			k_NarrowCenter = k_AnimatorFirst + 144;
		constexpr float k_ThreeColumns = 600;
		constexpr Key k_ParamFooter = k_AnimatorFirst + 200, k_ParamHint = k_AnimatorFirst + 201, k_AddParameter = k_AnimatorFirst + 202;
		// Footer of the details: buttons, notes and the state's transition list (k_FooterRows + 4 per row).
		constexpr Key k_Footer = k_AnimatorFirst + 300, k_FooterNote = k_AnimatorFirst + 301, k_FooterNote2 = k_AnimatorFirst + 302,
			k_FooterButtons = k_AnimatorFirst + 303, k_FooterAction1 = k_AnimatorFirst + 304, k_FooterAction2 = k_AnimatorFirst + 305,
			k_FooterTitle = k_AnimatorFirst + 306, k_FooterDanger = k_AnimatorFirst + 307, k_FooterLine = k_AnimatorFirst + 308,
			k_FooterRows = k_AnimatorFirst + 1000;
		constexpr Key k_Split = k_AnimatorFirst + 90'000, k_Layers = k_AnimatorFirst + 92'000;
		constexpr Key k_Graph = k_AnimatorFirst + (Key(1) << 20), k_Details = k_AnimatorFirst + 2 * (Key(1) << 20),
			k_Params = k_AnimatorFirst + 3 * (Key(1) << 20);
		static_assert(k_Layers + Kit::NavigationList::k_Range < k_AnimatorFirst + 100'000 && k_Params + Kit::PropertyGrid::k_Range < k_TreeFirst);

		// Graph node 0 is Entry, 1 Any State, 2.. the states: node - 2 is the state index, and Any State is
		// AnimatorTransition::k_AnyState (-1).
		constexpr int k_EntryState = -2, k_AnyState = AnimatorTransition::k_AnyState, k_NoState = -100;
		constexpr int k_FirstStateNode = 2;

		constexpr Kit::Icon k_LayersIcon{ "M0 0M24 24M12 3L21 8L12 13L3 8ZM3 12.5L12 17.5L21 12.5M3 16.5L12 21.5L21 16.5" };
		constexpr Kit::Icon k_GraphIcon{ "M0 0M24 24M3 5H10V10H3ZM14 14H21V19H14ZM10 7.5H14A3 3 0 0 1 17.5 10.5V14" };
		constexpr Kit::Icon k_ArrowIcon{ "M0 0M24 24M4 12H19M13 6L19 12L13 18" };

		uint32_t Mix(uint32_t a, uint32_t b, float t) {
			uint32_t out = 0;
			for (int shift = 0; shift < 32; shift += 8) {
				const float x = float((a >> shift) & 255), y = float((b >> shift) & 255);
				out |= uint32_t(std::lround(x + (y - x) * t)) << shift;
			}
			return out;
		}

		std::string AssetStem(uint64_t guid) {
			const std::string path = guid ? AssetRegistry::ResolvePath(guid) : std::string();
			return path.empty() ? std::string() : Path::ToUtf8(Path::FromUtf8(path).stem());
		}
		std::string ClipLabel(uint64_t guid) {
			if (!guid) return {};
			const std::string stem = AssetStem(guid);
			return stem.empty() ? std::string("Missing clip") : stem;
		}
		std::string Format(const char* format, double value) {
			char text[64];
			std::snprintf(text, sizeof text, format, value);
			return text;
		}

		const char* TypeLabel(AnimatorParameterType type) {
			switch (type) {
			case AnimatorParameterType::Float: return "Float";
			case AnimatorParameterType::Int: return "Int";
			case AnimatorParameterType::Bool: return "Bool";
			case AnimatorParameterType::Trigger: return "Trigger";
			}
			return "";
		}
		bool IsBlendParameter(const AnimatorParameter& p) { return p.Type == AnimatorParameterType::Float || p.Type == AnimatorParameterType::Int; }

		// The comparisons a parameter type offers, as the editor's condition rows.
		std::vector<AnimatorConditionMode> ModesFor(AnimatorParameterType type) {
			switch (type) {
			case AnimatorParameterType::Trigger: return { AnimatorConditionMode::If };
			case AnimatorParameterType::Bool: return { AnimatorConditionMode::If, AnimatorConditionMode::IfNot };
			case AnimatorParameterType::Int: return { AnimatorConditionMode::Greater, AnimatorConditionMode::Less, AnimatorConditionMode::Equals, AnimatorConditionMode::NotEquals };
			default: return { AnimatorConditionMode::Greater, AnimatorConditionMode::Less };
			}
		}
		const char* ModeLabel(AnimatorConditionMode mode, AnimatorParameterType type) {
			if (type == AnimatorParameterType::Trigger) return "Is Set";
			switch (mode) {
			case AnimatorConditionMode::Greater: return "Greater";
			case AnimatorConditionMode::Less: return "Less";
			case AnimatorConditionMode::Equals: return "Equals";
			case AnimatorConditionMode::NotEquals: return "Not Equal";
			case AnimatorConditionMode::If: return "Is True";
			case AnimatorConditionMode::IfNot: return "Is False";
			}
			return "";
		}
		const char* ModeSymbol(AnimatorConditionMode mode) {
			switch (mode) {
			case AnimatorConditionMode::Greater: return ">";
			case AnimatorConditionMode::Less: return "<";
			case AnimatorConditionMode::Equals: return "==";
			case AnimatorConditionMode::NotEquals: return "!=";
			default: return "";
			}
		}

		// The clip a double click or Edit Clip opens; a blend tree opens its first motion's.
		uint64_t EditableClip(const AnimatorState& state) {
			if (!state.UsesBlendTree) return state.Clip;
			for (const AnimatorBlendMotion& motion : state.BlendTree.Motions) if (motion.Clip) return motion.Clip;
			return 0;
		}

		// One undo step of a controller edit: the .animctrl before and after it.
		class ControllerEditCommand final : public EditCommand {
		public:
			ControllerEditCommand(uint64_t guid, AnimatorController before, AnimatorController after, std::string label)
				: m_Guid(guid), m_Before(std::move(before)), m_After(std::move(after)), m_Label(std::move(label)) {}
			void Undo(Scene&) override { if (!AnimatorControllerLibrary::Save(m_Guid, m_Before)) throw std::runtime_error("Could not save " + m_Label); }
			void Redo(Scene&) override { if (!AnimatorControllerLibrary::Save(m_Guid, m_After)) throw std::runtime_error("Could not save " + m_Label); }
			const char* Name() const override { return "Animator Controller"; }
			bool ChangesScene() const override { return false; }
			std::string Label() const override { return m_Label; }

		private:
			uint64_t m_Guid;
			AnimatorController m_Before, m_After;
			std::string m_Label;
		};

		using GridType = Kit::PropertyType;
		using Setter = std::function<void(const Kit::Property&)>;

		class AnimatorPanel final : public Panel {
		public:
			explicit AnimatorPanel(ShellHost& host)
				: Panel(host), m_Split(k_Split, true, 3), m_Layers(k_Layers), m_Graph(k_Graph), m_Details(k_Details), m_Params(k_Params) {
				for (Kit::Control* control : std::initializer_list<Kit::Control*>{ &m_Split, &m_Layers, &m_Graph, &m_Details, &m_Params })
					control->Changed = [this] { if (!m_Syncing) m_Host.Invalidate(); };
				m_Split.Weights = { .22f, .52f, .26f };
				m_Split.MinSizes = { 170, 220, 220 };
				m_Split.Gap = 1;
				SetupGraph();
				SetupGrids();
				m_Layers.RowHeight = 25;
				m_Layers.FontSize = 13.5f;
				m_Layers.IconSize = 15;
				m_Layers.Chosen = [this](int layer) { SelectLayer(size_t(layer)); };
			}

			void Apply(const Kit::Palette& palette) override {
				m_Graph.Apply(palette);
				m_Details.Apply(palette);
				m_Params.Apply(palette);
				m_Layers.Apply(palette);
				m_Split.Apply(palette);
				for (Kit::PropertyGrid* grid : { &m_Details, &m_Params }) grid->Background = palette.PanelFill();
			}

			// ---- frame ----

			void OnSceneLoaded() override {
				m_Panning = false;
				m_OpenedController = 0;
				m_PreviewState = -1;
				ResolveTarget(nullptr, entt::null);
				SyncWorkingCopy();
			}

			void FinishEdits() override { CommitEdit(); }

			void Update(Document& document, float dt) override {
				EditorContext& context = m_Host.Context();
				if (Rect area; document.GetBounds(k_Root, area) && area.Width != m_Width) {
					const bool columns = m_Width < k_ThreeColumns || area.Width < k_ThreeColumns;
					m_Width = area.Width;
					if (columns) m_Host.Invalidate();
				}
				Scene* scene = context.GetEditedScene();
				ResolveTarget(scene, context.GetSelection());
				if (const auto file = m_NewControllerDialog.Poll()) {
					if (m_Animator == m_NewControllerTarget) CreateControllerAt(*file);
					else m_Host.ShowStatus("The selection changed, so no controller was created", StatusTone::Warning);
				}
				SyncWorkingCopy();
				const bool shown = m_Host.IsPanelShown("Animator");
				if (shown) TrackPointer(document);
				if (m_PreviewState >= 0) {
					if (!shown || !m_Loaded || context.IsPlaying() || m_PreviewOwner != m_Animator || m_PreviewController != m_ControllerGuid
						|| m_PreviewLayer != m_Layer || m_PreviewState != SelectedState() || size_t(m_PreviewState) >= Graph().States.size()) {
						m_PreviewState = -1;
						m_Host.Invalidate();
					} else {
						context.GetAnimationPreview().SetStatePose(scene, m_Animator, m_ControllerGuid, m_Layer, m_PreviewState, m_PreviewSeconds);
						m_PreviewSeconds += dt * Graph().States[size_t(m_PreviewState)].Speed;
					}
				}
				m_Graph.Update(document, dt);
				m_Details.Update(document, dt);
				m_Params.Update(document, dt);
				if (m_FrameNext && m_Loaded && shown) {
					// Frames the layer shown now, not the nodes of the last build.
					m_FrameNext = false;
					m_Syncing = true;
					SyncGraph();
					m_Syncing = false;
					m_Graph.FrameAll(48);
				}
				// While playing, the live state, its progress and the parameters' values change every frame.
				const bool live = shown && LiveRuntime() != nullptr;
				const Signature now{ m_LoadedPtr.get(), m_ControllerGuid, m_Animator, m_Loaded, m_HasAnimator, scene != nullptr, live };
				if (!(now == m_Seen) || live) {
					m_Seen = now;
					m_Host.Invalidate();
				}
			}

			void HandleKeys(Document& document, const Kit::Keys& keys) override {
				m_Graph.HandleKeys(document, keys);
				if (!m_Focused || document.FocusedField() || !m_Loaded || !m_Host.IsPanelShown("Animator") || keys.Ctrl()) return;
				if (!keys.Shift() && keys.WasPressed(Kit::KeyCode::F)) m_Graph.FrameAll(48);
			}

			void Build(WidgetTree& tree, Key content) override {
				const Kit::Palette& palette = m_Host.Palette();
				Scene* scene = m_Host.Context().GetEditedScene();
				m_Syncing = true;
				Widget root = MakeWidget(k_Root, content, Kind::Column);
				root.Background = palette.PanelFill();
				tree.Add(root);
				if (!scene) BuildEmpty(tree, "No scene open", {}, false);
				else if (!m_Loaded) {
					if (m_ControllerGuid) BuildEmpty(tree, "Controller could not be read", "Check the .animctrl file for JSON errors.", false);
					else if (m_Animator == entt::null) BuildEmpty(tree, "No Animator Controller", "Select an entity with an Animator to edit its state machine.", false);
					else if (m_HasAnimator) BuildEmpty(tree, "No controller", "This Animator plays a single clip. A controller adds states, transitions and parameters.", true);
					else BuildEmpty(tree, "No Animator", "Create a controller to add an Animator to this entity.", true);
				} else {
					ClampSelection();
					SyncGraph();
					SyncParams();
					SyncDetails();
					if (m_Width > 0 && m_Width < k_ThreeColumns) {
						// Too narrow for three columns: the graph beside one column that follows the selection.
						Widget row = MakeWidget(k_Narrow, k_Root, Kind::Row);
						row.Gap = 0;
						tree.Add(row);
						Widget side = MakeWidget(k_NarrowSide, k_Narrow, Kind::Stack);
						side.Width = std::clamp(m_Width * .46f, 150.f, 240.f);
						tree.Add(side);
						if (m_FooterKind == FooterKind::Nothing && m_Details.Sections.empty()) BuildLeft(tree, k_NarrowSide);
						else m_Details.Build(tree, k_NarrowSide);
						Widget seam = MakeWidget(k_NarrowSeam, k_Narrow, Kind::Box);
						seam.Width = 1;
						seam.Background = palette.Seam ? palette.Seam : palette.Line;
						tree.Add(seam);
						BuildCenter(tree, MakeCenterHost(tree));
					} else {
						m_Split.Build(tree, k_Root);
						BuildLeft(tree, m_Split.Pane(0));
						BuildCenter(tree, m_Split.Pane(1));
						m_Details.Build(tree, m_Split.Pane(2));
					}
				}
				m_Syncing = false;
			}

			void BuildPopup(WidgetTree& tree, Key overlay) override {
				if (!m_Loaded) return;
				m_Details.BuildPopup(tree, overlay);
				m_Params.BuildPopup(tree, overlay);
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (e.Id < k_AnimatorFirst || e.Id >= k_Params + Kit::PropertyGrid::k_Range) return false;
				if (e.Type == UI::EventType::ContextMenu && OpenRowMenu(e)) return true;
				if (e.Type == UI::EventType::Click && HandleClick(e.Id)) return true;
				if (m_Split.HandleEvent(document, e) || m_Layers.HandleEvent(document, e) || m_Graph.HandleEvent(document, e)
					|| m_Details.HandleEvent(document, e) || m_Params.HandleEvent(document, e))
					return true;
				return true;
			}

			// ---- commands ----

			bool RunCommand(std::string_view command) override {
				if (command == "animator.delete") {
					if (!m_Focused || !m_Loaded || m_Host.Context().GetDocument()->FocusedField()) return false;
					DeleteSelection();
					return true;
				}
				if (!command.starts_with("animator.")) return false;
				const auto arg = [&](std::string_view name) { return std::string(command.substr(name.size())); };
				if (command.starts_with("animator.open ")) {
					CommitEdit();
					m_OpenedController = std::strtoull(arg("animator.open ").c_str(), nullptr, 10);
					m_Host.Invalidate();
					return true;
				}
				if (command.starts_with("animator.create")) {
					std::string name = command.size() > 16 ? arg("animator.create ") : std::string();
					if (name.empty()) RequestController();
					else CreateController(name);
					return true;
				}
				if (!m_Loaded) return true;
				if (command.starts_with("animator.preview ")) { PreviewState(std::atoi(arg("animator.preview ").c_str())); return true; }
				if (command == "animator.stoppreview") { m_PreviewState = -1; m_Host.Invalidate(); return true; }
				if (command.starts_with("animator.addparam ")) {
					const std::string text = arg("animator.addparam ");
					const std::string kind = text.substr(0, text.find(' '));
					const std::string name = text.find(' ') == std::string::npos ? std::string() : text.substr(text.find(' ') + 1);
					const AnimatorParameterType type = kind == "int" ? AnimatorParameterType::Int : kind == "bool" ? AnimatorParameterType::Bool
						: kind == "trigger" ? AnimatorParameterType::Trigger : AnimatorParameterType::Float;
					AddParameter(type, name);
					return true;
				}
				if (command.starts_with("animator.renameparam ")) {
					const std::string text = arg("animator.renameparam ");
					const size_t space = text.find(' ');
					if (space != std::string::npos) RenameParameter(size_t(std::atoi(text.c_str())), text.substr(space + 1));
					return true;
				}
				if (command.starts_with("animator.deleteparam ")) { DeleteParameter(size_t(std::atoi(arg("animator.deleteparam ").c_str()))); return true; }
				if (command.starts_with("animator.param ")) { SetGridRow(m_Params, arg("animator.param ")); return true; }
				if (command.starts_with("animator.set ")) { SetGridRow(m_Details, arg("animator.set ")); return true; }
				if (command == "animator.addlayer") { AddLayer(); return true; }
				if (command.starts_with("animator.layer ")) { SelectLayer(size_t(std::atoi(arg("animator.layer ").c_str()))); return true; }
				if (command.starts_with("animator.addstate ")) {
					// "<name>" or "<name> <clip stem>"
					const std::string text = arg("animator.addstate ");
					const size_t space = text.find(' ');
					uint64_t clip = 0;
					if (space != std::string::npos) clip = FindClip(text.substr(space + 1));
					const float offset = float(Graph().States.size());
					CreateState({ 220.f * std::fmod(offset, 3.f), 110.f * std::floor(offset / 3.f) }, clip, text.substr(0, space));
					return true;
				}
				if (command.starts_with("animator.select ")) { SelectByName(arg("animator.select ")); return true; }
				if (command.starts_with("animator.selecttransition ")) { SelectTransition(std::atoi(arg("animator.selecttransition ").c_str())); return true; }
				if (command.starts_with("animator.connect ")) {
					// "<from>|<to>" by state names ("Entry", "Any State").
					const std::string text = arg("animator.connect ");
					const size_t bar = text.find('|');
					if (bar != std::string::npos) Connect(NodeOfName(text.substr(0, bar)), NodeOfName(text.substr(bar + 1)));
					return true;
				}
				if (command.starts_with("animator.makefrom ")) { m_Graph.BeginConnect(NodeOfName(arg("animator.makefrom "))); return true; }
				if (command.starts_with("animator.default ")) { SetDefault(NodeOfName(arg("animator.default ")) - k_FirstStateNode); return true; }
				if (command == "animator.addcondition") { AddCondition(); return true; }
				if (command == "animator.addmotion") { AddMotion(); return true; }
				if (command == "animator.deleteselection") { DeleteSelection(); return true; }
				if (command == "animator.frame") { m_Graph.FrameAll(48); return true; }
				if (command == "animator.nodes") { LogNodes(); return true; }
				if (command.starts_with("animator.move ")) {
					// "<state>|<x> <y>": a node's graph position, as a drag would leave it.
					const std::string text = arg("animator.move ");
					const size_t bar = text.find('|');
					float x = 0, y = 0;
					const int node = bar == std::string::npos ? -1 : NodeOfName(text.substr(0, bar));
					if (node >= 0 && std::sscanf(text.c_str() + bar + 1, "%f %f", &x, &y) == 2)
						Edit("Move State", [&] { SetNodePosition(node, { x, y }); });
					return true;
				}
				return true;
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				parts.emplace_back("animator.canvas", m_Graph.CanvasKey());
				parts.emplace_back("animator.create", k_CreateButton);
				parts.emplace_back("animator.addparameter", k_AddParameter);
				parts.emplace_back("animator.addlayer", k_AddLayer);
				parts.emplace_back("animator.fit", m_Graph.FitKey());
				for (int i = 0; i < int(m_Graph.Nodes.size()) && i < 64; ++i) parts.emplace_back("animator.node:" + m_Graph.Nodes[size_t(i)].Title, m_Graph.NodeKey(i));
				for (int i = 0; i <= int(m_Controller.Layers.size()) && m_Loaded; ++i) parts.emplace_back("animator.layer" + std::to_string(i), m_Layers.RowKey(i));
				for (int s = 0; s < int(m_Details.Sections.size()); ++s)
					for (int r = 0; r < int(m_Details.Sections[size_t(s)].Rows.size()); ++r)
						parts.emplace_back("animator.row:" + m_Details.Sections[size_t(s)].Rows[size_t(r)].Name, m_Details.RowKey(s, r));
				for (int r = 0; !m_Params.Sections.empty() && r < int(m_Params.Sections[0].Rows.size()); ++r)
					parts.emplace_back("animator.param:" + m_Params.Sections[0].Rows[size_t(r)].Name, m_Params.RowKey(0, r));
			}

		private:
			struct Signature {
				const void* Controller = nullptr;
				uint64_t Guid = 0;
				EntityHandle Animator = entt::null;
				bool Loaded = false, HasAnimator = false, Scene = false, Live = false;
				bool operator==(const Signature&) const = default;
			};
			enum class FooterKind : uint8_t { None, Nothing, Entry, Any, State, Transition, Layer, Many };

			// ---- target and working copy ----

			// The Animator on the selection or its nearest ancestor; without one, the selection (to add one to).
			void ResolveTarget(Scene* scene, EntityHandle selected) {
				m_Scene = scene;
				m_Animator = entt::null;
				m_HasAnimator = false;
				m_ControllerGuid = m_OpenedController;
				m_AnimatorName.clear();
				if (!scene || !scene->IsValid(selected)) return;
				Entity entity = scene->GetEntity(selected);
				while (entity.IsValid()) {
					if (const AnimatorComponent* animator = scene->GetRegistry().try_get<AnimatorComponent>(entity.GetHandle())) {
						m_Animator = entity.GetHandle();
						m_HasAnimator = true;
						if (animator->Controller) m_ControllerGuid = animator->Controller;
						break;
					}
					entity = entity.GetParent();
				}
				if (m_Animator == entt::null) m_Animator = selected;
				m_AnimatorName = EntityName(*scene, m_Animator);
			}

			void SyncWorkingCopy() {
				if (!m_ControllerGuid) {
					m_Loaded = false;
					m_LoadedGuid = 0;
					m_LoadedPtr.reset();
					return;
				}
				std::shared_ptr<const AnimatorController> controller = AnimatorControllerLibrary::Get(m_ControllerGuid);
				if (!controller) {
					m_Loaded = false;
					return;
				}
				if (m_LoadedGuid != m_ControllerGuid) {
					if (m_EditBefore) CommitEdit();
					m_Controller = *controller;
					m_LoadedPtr = controller;
					m_LoadedGuid = m_ControllerGuid;
					m_ControllerName = AssetStem(m_ControllerGuid);
					m_Layer = 0;
					m_Graph.CancelConnect();
					m_Graph.ClearSelection();
					m_FrameNext = true;
				} else if (controller != m_LoadedPtr && !m_EditBefore) {
					// Changed outside the panel: undo, redo or the file.
					m_Controller = *controller;
					m_LoadedPtr = controller;
					m_Layer = std::min(m_Layer, m_Controller.Layers.size());
				}
				m_Loaded = true;
			}

			AnimatorGraph& Graph() { return m_Controller.GetGraph(std::min(m_Layer, m_Controller.Layers.size())); }
			const AnimatorGraph& Graph() const { return m_Controller.GetGraph(std::min(m_Layer, m_Controller.Layers.size())); }

			AnimatorRuntime* LiveRuntime() const {
				if (!Application::GetIsPlaying() || !m_Scene || !m_Scene->IsValid(m_Animator) || !m_Loaded) return nullptr;
				const AnimatorComponent* animator = m_Scene->GetRegistry().try_get<AnimatorComponent>(m_Animator);
				if (!animator || animator->Controller != m_ControllerGuid) return nullptr;
				return animator->Runtime.Get();
			}

			// ---- edits: one undo step from BeginEdit to CommitEdit; LiveEdit shows a drag without saving ----

			void BeginEdit(std::string label) {
				if (m_EditBefore) return;
				m_EditBefore = m_Controller;
				m_EditLabel = std::move(label);
			}

			void LiveEdit() {
				if (!m_Loaded) return;
				AnimatorControllerLibrary::Set(m_ControllerGuid, m_Controller);
				m_LoadedPtr = AnimatorControllerLibrary::Get(m_ControllerGuid);
				m_Host.Invalidate();
			}

			void CommitEdit() {
				if (!m_EditBefore) return;
				AnimatorController before = std::move(*m_EditBefore);
				m_EditBefore.reset();
				if (!m_Loaded) return;
				if (before == m_Controller) { LiveEdit(); return; }
				if (!AnimatorControllerLibrary::Save(m_ControllerGuid, m_Controller))
					m_Host.ShowStatus("The controller could not be saved: " + AssetRegistry::ResolvePath(m_ControllerGuid), StatusTone::Error);
				m_LoadedPtr = AnimatorControllerLibrary::Get(m_ControllerGuid);
				m_Host.Context().Record(std::make_unique<ControllerEditCommand>(m_ControllerGuid, std::move(before), m_Controller,
					m_EditLabel + " in " + m_ControllerName), false);
				m_Host.Invalidate();
			}

			template<typename Fn> void Edit(std::string label, Fn&& fn) {
				if (!m_Loaded) return;
				BeginEdit(std::move(label));
				fn();
				CommitEdit();
			}

			// ---- selection ----

			int SelectedState() const {
				const auto& nodes = m_Graph.SelectedNodes();
				return nodes.size() == 1 && m_Graph.SelectedEdge() < 0 ? nodes.front() - k_FirstStateNode : k_NoState;
			}
			int SelectedTransition() const {
				const int edge = m_Graph.SelectedEdge();
				return edge >= 0 && edge < int(m_EdgeTransition.size()) ? m_EdgeTransition[size_t(edge)] : -1;
			}
			void SelectState(int state) { m_Graph.SetSelection({ state + k_FirstStateNode }, -1); }
			void SelectTransition(int transition) {
				SyncGraph();
				for (size_t e = 0; e < m_EdgeTransition.size(); ++e)
					if (m_EdgeTransition[e] == transition) { m_Graph.SetSelection({}, int(e)); return; }
			}
			// After undo or a file change the indices may be gone.
			void ClampSelection() {
				const int nodes = int(Graph().States.size()) + k_FirstStateNode;
				for (int node : m_Graph.SelectedNodes()) if (node >= nodes) { m_Graph.ClearSelection(); break; }
				if (m_Graph.SelectedEdge() >= int(Graph().Transitions.size()) + 1) m_Graph.ClearSelection();
				if (m_Graph.Connecting() && m_Graph.ConnectSource() >= nodes) m_Graph.CancelConnect();
			}
			void SelectLayer(size_t layer) {
				if (layer > m_Controller.Layers.size()) return;
				if (layer != m_Layer) {
					m_Layer = layer;
					m_Graph.CancelConnect();
					m_Graph.ClearSelection();
					m_FrameNext = true;
				}
				m_Layers.Select(int(layer));
				m_Host.Invalidate();
			}
			// "Entry", "Any State" or a state's name in the shown layer: its graph node, -1 when none.
			int NodeOfName(const std::string& name) const {
				if (name == "Entry") return 0;
				if (name == "Any State") return 1;
				const int state = Graph().FindState(name);
				return state >= 0 ? state + k_FirstStateNode : -1;
			}
			void SelectByName(const std::string& name) {
				const int node = NodeOfName(name);
				if (node >= 0) m_Graph.SetSelection({ node }, -1);
				else m_Graph.ClearSelection();
			}

			// ---- graph ----

			void SetupGraph() {
				m_Graph.FontSize = 13.5f;
				m_Graph.NodeWidth = 150;
				m_Graph.NodeHeight = 44;
				m_Graph.GridSize = 24;
				m_Graph.Snap = 0;
				m_Graph.DropGroup = 0xA55E;
				m_Graph.EmptyText = "Right-click to create a state, or drop an .anim clip here";
				m_Graph.SelectionChanged = [this] { m_Host.Invalidate(); };
				m_Graph.MoveBegan = [this] { BeginEdit("Move States"); };
				m_Graph.NodesMoved = [this] {
					for (int node : m_Graph.SelectedNodes())
						if (node >= 0 && node < int(m_Graph.Nodes.size())) SetNodePosition(node, { m_Graph.Nodes[size_t(node)].X, m_Graph.Nodes[size_t(node)].Y });
				};
				m_Graph.MoveEnded = [this] { CommitEdit(); };
				m_Graph.ConnectRequested = [this](int from, int to) { Connect(from, to); };
				m_Graph.NodeActivated = [this](int node) { OpenClip(node - k_FirstStateNode); };
				m_Graph.ContextMenu = [this](int node, int edge, float x, float y, float gx, float gy) { OpenGraphMenu(node, edge, x, y, gx, gy); };
				m_Graph.Dropped = [this](float gx, float gy, Key) { DropClip(gx, gy); };
			}

			glm::vec2 NodePosition(int node) const {
				if (node == 0) return Graph().EntryPosition;
				if (node == 1) return Graph().AnyStatePosition;
				const int state = node - k_FirstStateNode;
				return state >= 0 && state < int(Graph().States.size()) ? Graph().States[size_t(state)].Position : glm::vec2(0);
			}
			void SetNodePosition(int node, const glm::vec2& position) {
				if (node == 0) Graph().EntryPosition = position;
				else if (node == 1) Graph().AnyStatePosition = position;
				else if (const int state = node - k_FirstStateNode; state >= 0 && state < int(Graph().States.size())) Graph().States[size_t(state)].Position = position;
			}

			std::string MotionText(const AnimatorState& state) const {
				if (state.UsesBlendTree) {
					const size_t motions = state.BlendTree.Motions.size();
					return "Blend Tree" + (state.BlendTree.Parameter.empty() ? std::string() : " \xC2\xB7 " + state.BlendTree.Parameter)
						+ " \xC2\xB7 " + std::to_string(motions) + (motions == 1 ? " motion" : " motions");
				}
				if (!state.ModelClip.empty()) return state.ModelClip;
				return state.Clip ? ClipLabel(state.Clip) : std::string("No motion");
			}

			// Nodes and edges from the shown layer: Entry, Any State, the states; the entry arrow, then the transitions.
			void SyncGraph() {
				const Kit::Palette& palette = m_Host.Palette();
				const AnimatorGraph& graph = Graph();
				AnimatorRuntime* live = LiveRuntime();
				const AnimatorStateMachine* machine = live ? live->GetLayerMachine(m_Layer) : nullptr;
				const int current = machine ? machine->GetCurrentState() : -1, next = machine ? machine->GetNextState() : -1;
				m_Graph.Nodes.clear();
				m_Graph.Edges.clear();
				m_EdgeTransition.clear();
				const uint32_t node = m_Graph.NodeColor;
				Kit::GraphNode& entry = m_Graph.Nodes.emplace_back();
				entry.Title = "Entry";
				entry.X = graph.EntryPosition.x;
				entry.Y = graph.EntryPosition.y;
				entry.Width = 118;
				entry.Height = 36;
				entry.Color = Mix(node, palette.Success, palette.IsDark ? .2f : .14f);
				entry.BorderColor = Kit::Fade(palette.Success, 0xb0);
				entry.CanConnectTo = false;
				Kit::GraphNode& any = m_Graph.Nodes.emplace_back();
				any.Title = "Any State";
				any.X = graph.AnyStatePosition.x;
				any.Y = graph.AnyStatePosition.y;
				any.Width = 118;
				any.Height = 36;
				any.Color = Mix(node, palette.AxisW, palette.IsDark ? .2f : .14f);
				any.BorderColor = Kit::Fade(palette.AxisW, 0xb0);
				any.CanConnectTo = false;
				for (size_t i = 0; i < graph.States.size(); ++i) {
					const AnimatorState& state = graph.States[i];
					Kit::GraphNode& n = m_Graph.Nodes.emplace_back();
					n.Title = state.Name;
					n.Subtitle = MotionText(state);
					if (int(i) == m_PreviewState && !machine) {
						n.Highlighted = true;
						n.Subtitle = "Previewing  " + n.Subtitle;
					}
					n.X = state.Position.x;
					n.Y = state.Position.y;
					// The default state carries the entry's color, as the arrow from Entry does.
					if (int(i) == graph.DefaultState) n.Stripe = palette.Success;
					if (state.UsesBlendTree) n.Color = Mix(node, palette.Accent, palette.IsDark ? .12f : .08f);
					if (machine && (int(i) == current || int(i) == next)) {
						n.Highlighted = true;
						if (int(i) == current && !machine->IsInTransition()) {
							const float t = machine->GetCurrentNormalizedTime(live->GetLayerClipInfos(m_Layer));
							n.Progress = t - std::floor(t);
						} else if (int(i) == next) n.Progress = machine->GetTransitionProgress();
					}
				}
				if (!graph.States.empty() && graph.DefaultState >= 0 && graph.DefaultState < int(graph.States.size())) {
					m_Graph.Edges.push_back({ .From = 0, .To = graph.DefaultState + k_FirstStateNode, .Color = palette.Success, .Selectable = false });
					m_EdgeTransition.push_back(-1);
				}
				for (size_t t = 0; t < graph.Transitions.size(); ++t) {
					const AnimatorTransition& transition = graph.Transitions[t];
					Kit::GraphEdge& edge = m_Graph.Edges.emplace_back();
					edge.From = transition.From == k_AnyState ? 1 : transition.From + k_FirstStateNode;
					edge.To = transition.To + k_FirstStateNode;
					const bool running = machine && machine->IsInTransition() && transition.To == next && (transition.From == current || transition.From == k_AnyState);
					if (running) edge.Color = palette.Accent;
					else if (transition.From == k_AnyState) edge.Color = Kit::Fade(palette.AxisW, 0xd0);
					m_EdgeTransition.push_back(int(t));
				}
			}

			void Connect(int fromNode, int toNode) {
				const int to = toNode - k_FirstStateNode;
				if (to < 0 || to >= int(Graph().States.size()) || fromNode < 0 || fromNode == toNode) return;
				if (fromNode == 0) { SetDefault(to); return; }
				const int from = fromNode == 1 ? k_AnyState : fromNode - k_FirstStateNode;
				if (from != k_AnyState && (from < 0 || from >= int(Graph().States.size()))) return;
				Edit("Make Transition", [&] {
					AnimatorTransition t;
					t.From = from;
					t.To = to;
					// Unity's defaults: state to state plays out before blending; Any State waits for its conditions.
					t.HasExitTime = from != k_AnyState;
					t.ExitTime = .75f;
					t.Duration = .25f;
					Graph().Transitions.push_back(t);
				});
				SyncGraph();
				SelectTransition(int(Graph().Transitions.size()) - 1);
			}

			void SetDefault(int state) {
				if (state < 0 || state >= int(Graph().States.size()) || state == Graph().DefaultState) return;
				Edit("Set Default State", [&] { Graph().DefaultState = state; });
			}

#if FUNKE_WITH_3D
			static const SkinnedMeshRendererComponent* FindRig(Scene& scene, EntityHandle entity, bool isOwner) {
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

			std::vector<std::string> RigNames(bool bones = false) const {
				std::vector<std::string> names;
#if FUNKE_WITH_3D
				const auto* rig = m_Scene ? FindRig(*m_Scene, m_Animator, true) : nullptr;
				const auto* asset = rig ? MeshLibrary::Get(rig->Model) : nullptr;
				if (asset && asset->Skin) {
					if (bones) {
						for (auto node : asset->Skin->NodeOrder)
							if (node < asset->Skin->Nodes.size()) names.push_back(asset->Skin->Nodes[node].Name);
					} else {
						for (const auto& clip : asset->Skin->Clips) names.push_back(clip.Name);
					}
				}
#endif
				return names;
			}

			void AddModelStates(glm::vec2 origin) {
				Edit("Add States From Model", [&] {
					int count = 0;
					for (const auto& clip : RigNames()) {
						if (clip.empty() || std::any_of(Graph().States.begin(), Graph().States.end(),
							[&](const auto& state) { return state.ModelClip == clip; })) continue;
						AnimatorState state;
						state.Name = state.ModelClip = clip;
						for (int i = 1; Graph().FindState(state.Name) >= 0; ++i) state.Name = clip + " " + std::to_string(i);
						state.Position = origin + glm::vec2((count % 4) * 220.f, (count / 4) * 110.f);
						Graph().States.push_back(std::move(state));
						if (Graph().States.size() == 1) Graph().DefaultState = 0;
						++count;
					}
				});
			}

			void CreateState(const glm::vec2& position, uint64_t clip, const std::string& name) {
				Edit("Create State", [&] {
					AnimatorState state;
					const std::string base = name.empty() ? std::string("New State") : name;
					state.Name = base;
					for (int i = 1; Graph().FindState(state.Name) >= 0; ++i) state.Name = base + " " + std::to_string(i);
					state.Clip = clip;
					state.Position = position;
					Graph().States.push_back(std::move(state));
					if (Graph().States.size() == 1) Graph().DefaultState = 0;
				});
				SelectState(int(Graph().States.size()) - 1);
			}

			void CreateBlendTree(const glm::vec2& position) {
				Edit("Create Blend Tree", [&] {
					AnimatorState state;
					state.Name = "Blend Tree";
					for (int i = 1; Graph().FindState(state.Name) >= 0; ++i) state.Name = "Blend Tree " + std::to_string(i);
					state.Position = position;
					state.UsesBlendTree = true;
					for (const AnimatorParameter& p : m_Controller.Parameters) if (IsBlendParameter(p)) { state.BlendTree.Parameter = p.Name; break; }
					Graph().States.push_back(std::move(state));
					if (Graph().States.size() == 1) Graph().DefaultState = 0;
				});
				SelectState(int(Graph().States.size()) - 1);
			}

			void DeleteSelection() {
				if (const int transition = SelectedTransition(); transition >= 0 && transition < int(Graph().Transitions.size())) {
					Edit("Delete Transition", [&] { Graph().Transitions.erase(Graph().Transitions.begin() + transition); });
					m_Graph.ClearSelection();
					return;
				}
				std::vector<int> states;
				for (int node : m_Graph.SelectedNodes()) if (node >= k_FirstStateNode) states.push_back(node - k_FirstStateNode);
				if (states.empty()) return;
				std::sort(states.rbegin(), states.rend());
				Edit(states.size() == 1 ? "Delete State" : "Delete States", [&] {
					for (int state : states) if (state < int(Graph().States.size())) Graph().RemoveState(state);
				});
				m_Graph.ClearSelection();
			}

			uint64_t FindClip(const std::string& stem) const {
				for (const auto& record : AssetRegistry::FindAll(AssetKind::AnimationClip))
					if (Path::ToUtf8(Path::FromUtf8(record.Path).stem()) == stem) return record.Id;
				return 0;
			}

			void DropClip(float gx, float gy) {
				const std::string path = m_Host.Context().GetDraggedAsset();
				const uint64_t guid = path.empty() ? 0 : AssetRegistry::GetOrCreateAssetUUID(path);
				if (!guid || AssetRegistry::GetKind(guid) != AssetKind::AnimationClip) {
					m_Host.ShowStatus("Only .anim clips become states", StatusTone::Warning);
					return;
				}
				CreateState({ gx, gy }, guid, Path::ToUtf8(Path::FromUtf8(path).stem()));
			}

			// Double click: the state's clip in the Animation panel.
			void OpenClip(int state) {
				if (state < 0 || state >= int(Graph().States.size())) return;
				const uint64_t clip = EditableClip(Graph().States[size_t(state)]);
				if (!clip) { m_Host.ShowStatus("This state has no clip to open", StatusTone::Warning); return; }
				m_Host.FocusPanel("Animation");
				m_Host.RunCommand("anim.openclip " + std::to_string(clip));
			}

			void PreviewState(int state) {
				if (state < 0 || state >= int(Graph().States.size()) || Application::GetIsPlaying()) return;
				if (!m_HasAnimator || !m_Scene || !m_Scene->IsValid(m_Animator)
					|| m_Scene->GetRegistry().get<AnimatorComponent>(m_Animator).Controller != m_ControllerGuid) {
					m_Host.ShowStatus("Select an Animator using this controller to preview a state", StatusTone::Warning);
					return;
				}
				SelectState(state);
				m_PreviewOwner = m_Animator;
				m_PreviewController = m_ControllerGuid;
				m_PreviewLayer = m_Layer;
				m_PreviewSeconds = 0;
				m_PreviewState = state;
				m_Host.Invalidate();
			}

			void OpenGraphMenu(int node, int edge, float x, float y, float gx, float gy) {
				std::vector<Kit::MenuItem> items;
				const int state = node - k_FirstStateNode;
				if (node >= 0) {
					if (node != 0) items.emplace_back("Make Transition", [this, node] { m_Graph.BeginConnect(node); })
						.Glyph = EditorIcons::Get("arrow_right", 16, k_ArrowIcon);
					else items.emplace_back("Set Default State...", [this] { m_Graph.BeginConnect(0); }).Glyph = EditorIcons::Get("arrow_right", 16, k_ArrowIcon);
					if (state >= 0) {
						items.emplace_back("Set as Default State", [this, state] { SetDefault(state); }).Enabled = state != Graph().DefaultState;
						if (m_PreviewState == state) items.emplace_back("Stop Preview", [this] { m_PreviewState = -1; m_Host.Invalidate(); });
						else items.emplace_back("Preview State", [this, state] { PreviewState(state); }).Enabled = !Application::GetIsPlaying();
						items.emplace_back("Edit Clip", [this, state] { OpenClip(state); }).Enabled = EditableClip(Graph().States[size_t(state)]) != 0;
						items.push_back(Kit::MenuItem::Sep());
						items.emplace_back("Delete State", [this] { DeleteSelection(); }, "Delete").Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
					}
				} else if (edge >= 0 && edge < int(m_EdgeTransition.size()) && m_EdgeTransition[size_t(edge)] >= 0) {
					items.emplace_back("Delete Transition", [this] { DeleteSelection(); }, "Delete").Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				} else {
					items.emplace_back("Create State", [this, gx, gy] { CreateState({ gx, gy }, 0, "New State"); }).Glyph = EditorIcons::Get("plus", 16, Kit::Icons::Plus);
					Kit::MenuItem& fromClip = items.emplace_back("Create State From Clip");
					fromClip.Glyph = EditorIcons::Get("file_anim", 16, Kit::Icons::File);
					std::vector<AssetRegistry::Record> clips = AssetRegistry::FindAll(AssetKind::AnimationClip);
					std::sort(clips.begin(), clips.end(), [](const auto& a, const auto& b) { return a.Path < b.Path; });
					for (const auto& record : clips) {
						if (fromClip.Items.size() >= 60) break;
						const uint64_t id = record.Id;
						const std::string stem = Path::ToUtf8(Path::FromUtf8(record.Path).stem());
						fromClip.Add(Kit::MenuItem(stem, [this, gx, gy, id, stem] { CreateState({ gx, gy }, id, stem); }));
					}
					if (fromClip.Items.empty()) fromClip.Add(Kit::MenuItem("No .anim clips in the project")).Enabled = false;
					items.emplace_back("Add States From Model", [this, gx, gy] { AddModelStates({ gx, gy }); }).Enabled = !RigNames().empty();
					items.emplace_back("Create Blend Tree", [this, gx, gy] { CreateBlendTree({ gx, gy }); });
					items.push_back(Kit::MenuItem::Sep());
					items.emplace_back("Frame All", [this] { m_Graph.FrameAll(48); }, "F");
				}
				if (!items.empty()) m_Host.OpenContextMenu(std::move(items), x, y);
			}

			// ---- parameters ----

			void AddParameter(AnimatorParameterType type, std::string name = {}) {
				Edit("Add Parameter", [&] {
					AnimatorParameter parameter;
					parameter.Type = type;
					const std::string base = name.empty() ? std::string("New ") + TypeLabel(type) : name;
					parameter.Name = base;
					for (int i = 1; m_Controller.FindParameter(parameter.Name) >= 0; ++i) parameter.Name = base + " " + std::to_string(i);
					m_Controller.Parameters.push_back(std::move(parameter));
				});
			}

			void RenameParameter(size_t index, std::string name) {
				while (!name.empty() && name.back() == ' ') name.pop_back();
				if (index >= m_Controller.Parameters.size() || name.empty() || name == m_Controller.Parameters[index].Name) return;
				if (m_Controller.FindParameter(name) >= 0) { m_Host.ShowStatus("A parameter is already called " + name, StatusTone::Warning); return; }
				Edit("Rename Parameter", [&] {
					const std::string old = m_Controller.Parameters[index].Name;
					m_Controller.Parameters[index].Name = name;
					// Conditions, blend trees and layer weights of every layer follow the rename.
					for (size_t g = 0; g < m_Controller.GraphCount(); ++g) {
						AnimatorGraph& graph = m_Controller.GetGraph(g);
						for (AnimatorTransition& t : graph.Transitions)
							for (AnimatorCondition& c : t.Conditions) if (c.Parameter == old) c.Parameter = name;
						for (AnimatorState& s : graph.States) if (s.BlendTree.Parameter == old) s.BlendTree.Parameter = name;
					}
					for (AnimatorLayer& layer : m_Controller.Layers) if (layer.WeightParameter == old) layer.WeightParameter = name;
				});
			}

			void DeleteParameter(size_t index) {
				if (index >= m_Controller.Parameters.size()) return;
				Edit("Delete Parameter", [&] {
					const std::string removed = m_Controller.Parameters[index].Name;
					m_Controller.Parameters.erase(m_Controller.Parameters.begin() + std::ptrdiff_t(index));
					for (size_t g = 0; g < m_Controller.GraphCount(); ++g)
						for (AnimatorTransition& t : m_Controller.GetGraph(g).Transitions)
							std::erase_if(t.Conditions, [&](const AnimatorCondition& c) { return c.Parameter == removed; });
					for (AnimatorLayer& layer : m_Controller.Layers) if (layer.WeightParameter == removed) layer.WeightParameter.clear();
				});
			}

			void OpenAddParameterMenu(float x, float y) {
				std::vector<Kit::MenuItem> items;
				for (AnimatorParameterType type : { AnimatorParameterType::Float, AnimatorParameterType::Int, AnimatorParameterType::Bool, AnimatorParameterType::Trigger })
					items.emplace_back(TypeLabel(type), [this, type] { AddParameter(type); });
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			// One row a parameter: its default value, or while playing its live value (changes go to the running Animator only).
			void SyncParams() {
				const Kit::Palette& palette = m_Host.Palette();
				AnimatorRuntime* live = LiveRuntime();
				m_Params.Sections.clear();
				m_ParamSetters.clear();
				Kit::PropertySection& section = m_Params.Sections.emplace_back();
				section.Title = live ? "Parameters (live)" : "Parameters";
				section.Glyph = Kit::Icons::Gear;
				section.IconColor = palette.MutedText;
				section.Expanded = m_ParamsExpanded;
				section.Menu = true;
				for (size_t i = 0; i < m_Controller.Parameters.size(); ++i) {
					const AnimatorParameter& p = m_Controller.Parameters[i];
					Kit::Property& row = section.Rows.emplace_back();
					row.Name = p.Name;
					row.Tooltip = std::string(TypeLabel(p.Type)) + (live ? " parameter: its value in the running Animator" : " parameter: its value when the Animator starts")
						+ ". Right-click to rename or delete it.";
					const std::string name = p.Name;
					if (live) {
						AnimatorStateMachine& machine = live->GetStateMachine();
						switch (p.Type) {
						case AnimatorParameterType::Float: row.Type = GridType::Float; row.Values[0] = machine.GetFloat(name); row.Step = .01f; break;
						case AnimatorParameterType::Int: row.Type = GridType::Int; row.Values[0] = float(machine.GetInt(name)); break;
						case AnimatorParameterType::Bool: case AnimatorParameterType::Trigger: row.Type = GridType::Bool; row.Values[0] = machine.GetBool(name) ? 1.f : 0.f; break;
						}
						const AnimatorParameterType type = p.Type;
						m_ParamSetters.push_back([this, name, type](const Kit::Property& value) {
							AnimatorRuntime* runtime = LiveRuntime();
							if (!runtime) return;
							AnimatorStateMachine& m = runtime->GetStateMachine();
							if (type == AnimatorParameterType::Float) m.SetFloat(name, value.Values[0]);
							else if (type == AnimatorParameterType::Int) m.SetInt(name, int(std::lround(value.Values[0])));
							else if (type == AnimatorParameterType::Bool) m.SetBool(name, value.Values[0] > .5f);
							else if (value.Values[0] > .5f) m.SetTrigger(name);
							else m.ResetTrigger(name);
						});
						continue;
					}
					switch (p.Type) {
					case AnimatorParameterType::Float: row.Type = GridType::Float; row.Values[0] = p.DefaultFloat; row.Step = .01f; break;
					case AnimatorParameterType::Int: row.Type = GridType::Int; row.Values[0] = float(p.DefaultInt); break;
					case AnimatorParameterType::Bool: row.Type = GridType::Bool; row.Values[0] = p.DefaultBool ? 1.f : 0.f; break;
					case AnimatorParameterType::Trigger: row.Type = GridType::Label; row.Text = "Trigger"; break;
					}
					m_ParamSetters.push_back([this, i](const Kit::Property& value) {
						if (i >= m_Controller.Parameters.size()) return;
						AnimatorParameter& parameter = m_Controller.Parameters[i];
						if (parameter.Type == AnimatorParameterType::Float) parameter.DefaultFloat = value.Values[0];
						else if (parameter.Type == AnimatorParameterType::Int) parameter.DefaultInt = int(std::lround(value.Values[0]));
						else if (parameter.Type == AnimatorParameterType::Bool) parameter.DefaultBool = value.Values[0] > .5f;
					});
				}
			}

			// ---- layers ----

			void AddLayer() {
				if (m_Controller.Layers.size() >= size_t(k_MaxAnimatorLayers)) {
					m_Host.ShowStatus("A controller plays at most " + std::to_string(k_MaxAnimatorLayers) + " layers over the base layer", StatusTone::Warning);
					return;
				}
				Edit("Add Layer", [&] {
					AnimatorLayer layer;
					layer.Name = "New Layer";
					for (int i = 1; m_Controller.FindLayer(layer.Name) >= 0; ++i) layer.Name = "New Layer " + std::to_string(i);
					m_Controller.Layers.push_back(std::move(layer));
				});
				SelectLayer(m_Controller.Layers.size());
			}

			void MoveLayer(size_t layer, int direction) {
				if (layer == 0 || layer > m_Controller.Layers.size()) return;
				const size_t target = size_t(int(layer) + direction);
				if (target == 0 || target > m_Controller.Layers.size()) return;
				Edit("Move Layer", [&] { std::swap(m_Controller.Layers[layer - 1], m_Controller.Layers[target - 1]); });
				if (m_Layer == layer) SelectLayer(target);
			}

			void DeleteLayer(size_t layer) {
				if (layer == 0 || layer > m_Controller.Layers.size()) return;
				Edit("Delete Layer", [&] { m_Controller.Layers.erase(m_Controller.Layers.begin() + std::ptrdiff_t(layer - 1)); });
				m_Layer = 0;
				SelectLayer(0);
				m_FrameNext = true;
			}

			void SyncLayers() {
				const Kit::Palette& palette = m_Host.Palette();
				AnimatorRuntime* live = LiveRuntime();
				m_Layers.Items.clear();
				for (size_t i = 0; i <= m_Controller.Layers.size(); ++i) {
					Kit::NavigationItem& item = m_Layers.Items.emplace_back();
					item.Title = i == 0 ? std::string("Base Layer") : m_Controller.Layers[i - 1].Name;
					if (live && i > 0) item.Title += Format("  (%.2f)", live->GetLayerWeight(i));
					item.Glyph = k_LayersIcon;
					item.IconColor = i == m_Layer ? 0 : palette.MutedText;
					if (i > 0) {
						const AnimatorLayer& layer = m_Controller.Layers[i - 1];
						item.Tooltip = std::string(layer.Blending == AnimatorLayerBlending::Additive ? "Additive" : "Override") + ", weight "
							+ (layer.WeightParameter.empty() ? Format("%.2f", layer.Weight) : layer.WeightParameter) + ". Right-click to move or delete it.";
					} else item.Tooltip = "The controller's own state machine";
				}
				m_Layers.Select(int(m_Layer));
			}

			// ---- building ----

			Widget Button(Key id, Key parent, bool primary, bool danger = false) const {
				const Kit::Palette& palette = m_Host.Palette();
				Widget button = MakeWidget(id, parent, Kind::Button);
				button.Width = -1;
				button.Height = 26;
				button.Padding = 10;
				button.FontSize = 13.5f;
				button.Background = primary ? palette.Accent : danger ? Kit::Fade(palette.Error, palette.IsDark ? 0x30 : 0x22) : palette.Surface;
				button.Foreground = primary ? palette.OnAccent : danger ? palette.Error : palette.Text;
				button.Radius = palette.IsPill() ? 13 : 4;
				return button;
			}

			Widget Note(Key id, Key parent, uint32_t color, float size = 13) const {
				Widget note = MakeLabel(id, parent, color, size);
				note.Width = 0;
				note.Overflow = TextOverflow::Wrap;
				return note;
			}

			void BuildEmpty(WidgetTree& tree, std::string_view title, std::string_view text, bool createButton) {
				const Kit::Palette& palette = m_Host.Palette();
				BuildEmptyState(tree, k_Empty, k_Root, palette, EditorIcons::Get("ui_animator", 28, k_GraphIcon), title, text);
				if (createButton) {
					Widget button = Button(k_CreateButton, k_Empty, true);
					button.Height = 28;
					button.AlignX = .5f;
					button.FontSize = 14;
					Kit::AddTip(tree, button, "Create Controller...", "Create an .animctrl controller for this Animator, with a state for its clip", "Create Controller");
				}
			}

			static Key MakeCenterHost(WidgetTree& tree) {
				Widget host = MakeWidget(k_NarrowCenter, k_Narrow, Kind::Stack);
				host.Options = ClipChildren;
				tree.Add(host);
				return k_NarrowCenter;
			}

			void BuildLeft(WidgetTree& tree, Key pane) {
				const Kit::Palette& palette = m_Host.Palette();
				Widget left = MakeWidget(k_Left, pane, Kind::Column);
				left.Background = palette.PanelFill();
				tree.Add(left);
				m_Params.Build(tree, k_Left);
				Widget line = MakeWidget(k_LeftLine, k_Left, Kind::Box);
				line.Height = 1;
				line.Background = palette.Line;
				tree.Add(line);
				Widget header = MakeWidget(k_LayerHeader, k_Left, Kind::Row);
				header.Height = 30;
				header.Padding = 8;
				header.AlignY = .5f;
				tree.Add(header);
				Widget title = MakeLabel(k_LayerTitle, k_LayerHeader, palette.Text, 14);
				title.Style = Bold;
				tree.Add(title, "Layers");
				Widget spacer = MakeWidget(k_LayerSpacer, k_LayerHeader, Kind::Spacer);
				tree.Add(spacer);
				Widget add = MakeWidget(k_AddLayer, k_LayerHeader, Kind::Button);
				add.Width = add.Height = 22;
				add.Padding = 0;
				add.AlignY = .5f;
				add.Background = 0x00000001;
				add.BorderWidth = -1;
				add.Radius = palette.IsPill() ? 11 : 4;
				if (m_Controller.Layers.size() >= size_t(k_MaxAnimatorLayers)) add.Options |= Disabled;
				Kit::AddTip(tree, add, {}, "Add a layer: a second state machine played on top", "Add Layer");
				Widget icon = MakeWidget(k_AddLayerIcon, k_AddLayer, Kind::Stack);
				icon.Width = icon.Height = 13;
				icon.AlignX = icon.AlignY = .5f;
				tree.Add(icon);
				Kit::AddIcon(tree, k_AddLayerIcon + 1000, k_AddLayerIcon, EditorIcons::Get("plus", 13, Kit::Icons::Plus), 13, palette.Text);
				SyncLayers();
				Widget layers = MakeWidget(k_AnimatorFirst + 108, k_Left, Kind::Column);
				layers.Height = -1;
				layers.Padding = 6;
				tree.Add(layers);
				m_Layers.Build(tree, k_AnimatorFirst + 108);
				if (m_Controller.Layers.empty()) {
					Widget hint = Note(k_LayerHint, k_Left, palette.MutedText, 12.5f);
					hint.Padding = 10;
					tree.Add(hint, "Add a layer to play a second state machine on top, e.g. an upper body that waves while the legs run.");
				}
			}

			void BuildCenter(WidgetTree& tree, Key pane) {
				const Kit::Palette& palette = m_Host.Palette();
				Widget center = MakeWidget(k_Center, pane, Kind::Column);
				tree.Add(center);
				Widget crumb = MakeWidget(k_Crumb, k_Center, Kind::Row);
				crumb.Height = 28;
				crumb.Padding = 10;
				crumb.Gap = 6;
				crumb.AlignY = .5f;
				crumb.Background = palette.PanelFill();
				tree.Add(crumb);
				tree.Add(MakeLabel(k_CrumbEntity, k_Crumb, palette.MutedText, 13.5f), m_AnimatorName.empty() ? std::string("Animator") : m_AnimatorName);
				tree.Add(MakeLabel(k_CrumbSlash, k_Crumb, palette.MutedText, 13.5f), "/");
				const std::string layer = m_Layer == 0 ? std::string("Base Layer") : m_Controller.Layers[m_Layer - 1].Name;
				tree.Add(MakeLabel(k_CrumbLayer, k_Crumb, palette.Text, 13.5f), layer);
				tree.Add(MakeWidget(k_CrumbSpacer, k_Crumb, Kind::Spacer));
				if (LiveRuntime()) {
					Widget live = MakeLabel(k_CrumbLive, k_Crumb, palette.Success, 13);
					tree.Add(live, "\xE2\x97\x8F Live");
				}
				Widget asset = MakeLabel(k_CrumbAsset, k_Crumb, palette.MutedText, 13);
				Kit::AddTip(tree, asset, m_ControllerName + k_AnimatorControllerExtension, AssetRegistry::ResolvePath(m_ControllerGuid));
				Widget line = MakeWidget(k_CrumbLine, k_Center, Kind::Box);
				line.Height = 1;
				line.Background = palette.Line;
				tree.Add(line);
				Widget host = MakeWidget(k_GraphHost, k_Center, Kind::Stack);
				tree.Add(host);
				m_Graph.Build(tree, k_GraphHost);
			}

			// ---- details ----

			void SetupGrids() {
				for (Kit::PropertyGrid* grid : { &m_Details, &m_Params }) {
					grid->LabelWidth = 112;
					grid->RowHeight = 25;
					grid->FontSize = 14;
					grid->HeaderHeight = 28;
					grid->BoldHeaders = true;
					grid->PickIcon = EditorIcons::Get("circle_dot", 20, Kit::Icons::Target);
					grid->Evaluate = ExpressionEvaluator::Evaluate;
				}
				m_Params.LabelWidth = 104;
				m_Details.EditBegan = [this](int s, int r) { BeginEdit(RowName(m_Details, s, r)); };
				m_Details.ValueChanged = [this](int s, int r, int) {
					if (size_t(s) >= m_DetailSetters.size() || size_t(r) >= m_DetailSetters[size_t(s)].size() || !m_DetailSetters[size_t(s)][size_t(r)]) return;
					m_DetailSetters[size_t(s)][size_t(r)](m_Details.Sections[size_t(s)].Rows[size_t(r)]);
					LiveEdit();
				};
				m_Details.EditEnded = [this](int, int) { CommitEdit(); };
				m_Details.SectionMenu = [this](int s, float x, float y) { OpenSectionMenu(s, x, y); };
				m_Details.SectionExpanded = [this](int s, bool open) {
					if (size_t(s) < m_Details.Sections.size()) m_Collapsed[m_Details.Sections[size_t(s)].Title] = !open;
				};
				m_Details.PickRequested = [this](int s, int r) { OpenClipPicker(s, r); };
				m_Details.ReferenceClicked = [this](int s, int r) { RevealClip(s, r); };
				m_Details.ReferenceMenu = [this](int s, int r, float x, float y) { OpenClipMenu(s, r, x, y); };
				m_Details.AssetDropped = [this](int s, int r, Key) { DropClipOnRow(s, r); };
				m_Details.Footer = [this](WidgetTree& tree, Key parent) { BuildDetailFooter(tree, parent); };
				m_Details.AssetIcon = EditorIcons::Get("file_anim", 16, Kit::Icons::File);

				m_Params.EditBegan = [this](int, int) { if (!LiveRuntime()) BeginEdit("Parameter Default"); };
				m_Params.ValueChanged = [this](int, int r, int) {
					if (size_t(r) >= m_ParamSetters.size() || m_Params.Sections.empty()) return;
					m_ParamSetters[size_t(r)](m_Params.Sections[0].Rows[size_t(r)]);
					if (!LiveRuntime()) LiveEdit();
				};
				m_Params.EditEnded = [this](int, int) { CommitEdit(); };
				m_Params.SectionMenu = [this](int, float x, float y) { OpenAddParameterMenu(x, y); };
				m_Params.SectionExpanded = [this](int, bool open) { m_ParamsExpanded = open; };
				m_Params.Footer = [this](WidgetTree& tree, Key parent) {
					const Kit::Palette& palette = m_Host.Palette();
					Widget column = MakeWidget(k_ParamFooter, parent, Kind::Column);
					column.Height = -1;
					column.Padding = 10;
					column.Gap = 8;
					tree.Add(column);
					if (m_Controller.Parameters.empty())
						tree.Add(Note(k_ParamHint, k_ParamFooter, palette.MutedText, 12.5f),
							"No parameters yet. Scripts set them with SetFloat, SetBool, SetTrigger ... to drive transitions.");
					Kit::AddTip(tree, Button(k_AddParameter, k_ParamFooter, false), "+ Add Parameter", "Add a Float, Int, Bool or Trigger parameter", "Add Parameter");
				};
			}

			static std::string RowName(const Kit::PropertyGrid& grid, int s, int r) {
				if (size_t(s) >= grid.Sections.size() || size_t(r) >= grid.Sections[size_t(s)].Rows.size()) return "Edit";
				return "Set " + grid.Sections[size_t(s)].Rows[size_t(r)].Name;
			}

			Kit::PropertySection& AddSection(std::string title, Kit::Icon glyph, bool menu, uint32_t iconColor = 0) {
				Kit::PropertySection& section = m_Details.Sections.emplace_back();
				const auto collapsed = m_Collapsed.find(title);
				section.Expanded = collapsed == m_Collapsed.end() || !collapsed->second;
				section.Title = std::move(title);
				section.Glyph = glyph;
				section.IconColor = iconColor;
				section.Menu = menu;
				m_DetailSetters.emplace_back();
				m_SectionMenus.emplace_back();
				return section;
			}
			Kit::Property& AddRow(std::string name, GridType type, Setter setter, std::string tooltip = {}) {
				Kit::Property& row = m_Details.Sections.back().Rows.emplace_back();
				row.Name = std::move(name);
				row.Type = type;
				row.Tooltip = std::move(tooltip);
				row.Step = .01f;
				m_DetailSetters.back().push_back(std::move(setter));
				return row;
			}
			void ModelPicker(const std::string& current, std::function<void(const std::string&)> set) {
				auto names = RigNames();
				if (names.empty() && current.empty()) return;
				names.insert(names.begin(), "None");
				auto it = std::find(names.begin() + 1, names.end(), current);
				int selected = current.empty() ? 0 : int(it - names.begin());
				if (selected == int(names.size())) names.push_back(current);
				AddEnum("Model Clip", names, selected, [set, names](const Kit::Property& p) {
					size_t i = size_t(p.Values[0]);
					if (i < names.size()) set(i ? names[i] : std::string{});
				}, "An animation from the driven model overrides the clip asset.");
			}

			Kit::Property& AddEnum(std::string name, const std::vector<std::string>& choices, int selected, Setter setter, std::string tooltip = {}) {
				Kit::Property& row = AddRow(std::move(name), GridType::Enum, std::move(setter), std::move(tooltip));
				for (const std::string& choice : choices) row.Choices += (row.Choices.empty() ? "" : "\n") + choice;
				row.Values[0] = float(std::max(selected, 0));
				return row;
			}

			// The right column: the chosen transition, state (or Entry / Any State), else the chosen extra layer.
			void SyncDetails() {
				m_Details.Sections.clear();
				m_DetailSetters.clear();
				m_SectionMenus.clear();
				m_ClipRows.clear();
				m_FooterKind = FooterKind::Nothing;
				const int transition = SelectedTransition();
				const int state = SelectedState();
				if (transition >= 0 && transition < int(Graph().Transitions.size())) SyncTransition(transition);
				else if (state >= 0 && state < int(Graph().States.size())) SyncState(state);
				else if (state == k_EntryState) m_FooterKind = FooterKind::Entry;
				else if (state == k_AnyState) m_FooterKind = FooterKind::Any;
				else if (m_Graph.SelectedNodes().size() > 1) m_FooterKind = FooterKind::Many;
				else if (m_Layer > 0 && m_Layer <= m_Controller.Layers.size()) SyncLayer(m_Layer);
			}

			void SyncState(int index) {
				m_FooterKind = FooterKind::State;
				const AnimatorState& state = Graph().States[size_t(index)];
				const Kit::Palette& palette = m_Host.Palette();
				AddSection(index == Graph().DefaultState ? "State  \xC2\xB7  Default" : "State", EditorIcons::Get("ui_animator", 18, k_GraphIcon), false,
					index == Graph().DefaultState ? palette.Success : 0);
				Kit::Property& name = AddRow("Name", GridType::String, [this, index](const Kit::Property& p) {
					std::string text = p.Text;
					while (!text.empty() && text.back() == ' ') text.pop_back();
					if (text.empty() || index >= int(Graph().States.size()) || Graph().FindState(text) >= 0) return;
					Graph().States[size_t(index)].Name = text;
				});
				name.Text = state.Name;
				AddEnum("Motion", { "Clip", "Blend Tree" }, state.UsesBlendTree ? 1 : 0, [this, index](const Kit::Property& p) {
					AnimatorState& edited = Graph().States[size_t(index)];
					edited.UsesBlendTree = p.Values[0] > .5f;
					// A new tree starts from the state's clip and the first parameter that can drive it.
					if (edited.UsesBlendTree && edited.BlendTree.Motions.empty() && edited.Clip) edited.BlendTree.Motions.push_back({ edited.Clip, 0.f, 1.f });
					if (edited.UsesBlendTree && edited.BlendTree.Parameter.empty())
						for (const AnimatorParameter& parameter : m_Controller.Parameters) if (IsBlendParameter(parameter)) { edited.BlendTree.Parameter = parameter.Name; break; }
				}, "A blend tree mixes several clips by a Float or Int parameter, e.g. Idle / Walk / Run by Speed");
				if (!state.UsesBlendTree) {
					AddClipRow("Clip", state.Clip, !state.ModelClip.empty(), [this, index](uint64_t clip) { Graph().States[size_t(index)].Clip = clip; });
					ModelPicker(state.ModelClip, [this, index](const std::string& value) { Graph().States[size_t(index)].ModelClip = value; });
				} else {
					std::vector<std::string> choices;
					int selected = -1;
					for (const AnimatorParameter& p : m_Controller.Parameters) {
						if (!IsBlendParameter(p)) continue;
						if (p.Name == state.BlendTree.Parameter) selected = int(choices.size());
						choices.push_back(p.Name);
					}
					if (selected < 0) {
						selected = int(choices.size());
						choices.push_back(state.BlendTree.Parameter.empty() ? std::string("None") : state.BlendTree.Parameter + " (missing)");
					}
					AddEnum("Parameter", choices, selected, [this, index, choices](const Kit::Property& p) {
						const size_t choice = size_t(std::lround(p.Values[0]));
						if (choice < choices.size() && m_Controller.FindParameter(choices[choice]) >= 0) Graph().States[size_t(index)].BlendTree.Parameter = choices[choice];
					}, "Float or Int parameter that picks the mix; scripts set it with SetFloat / SetInteger");
				}
				Kit::Property& speed = AddRow("Speed", GridType::Float, [this, index](const Kit::Property& p) {
					Graph().States[size_t(index)].Speed = std::clamp(p.Values[0], -10.f, 10.f);
				}, "Playback rate; negative plays backwards");
				speed.Values[0] = state.Speed;
				AddEnum("Loop", { "From Clip", "Loop", "Once" }, int(state.Loop), [this, index](const Kit::Property& p) {
					Graph().States[size_t(index)].Loop = AnimatorStateLoop(std::clamp(int(std::lround(p.Values[0])), 0, 2));
				}, "From Clip follows the clip's own Loop setting");
				if (state.UsesBlendTree) {
					AnimatorRuntime* live = LiveRuntime();
					const std::span<const float> weights = live ? live->GetBlendWeights(index, m_Layer) : std::span<const float>{};
					for (size_t m = 0; m < state.BlendTree.Motions.size(); ++m) {
						const AnimatorBlendMotion& motion = state.BlendTree.Motions[m];
						std::string title = "Motion " + std::to_string(m + 1) + (motion.Clip ? "  \xC2\xB7  " + ClipLabel(motion.Clip) : std::string());
						if (m < weights.size()) title += Format("  (%.0f%%)", double(weights[m]) * 100);
						AddSection(title, EditorIcons::Get("file_anim", 18, Kit::Icons::File), true);
						m_SectionMenus.back() = [this, index, m](std::vector<Kit::MenuItem>& items) {
							items.emplace_back("Remove Motion", [this, index, m] {
								Edit("Remove Motion", [&] {
									auto& motions = Graph().States[size_t(index)].BlendTree.Motions;
									if (m < motions.size()) motions.erase(motions.begin() + std::ptrdiff_t(m));
								});
							}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
						};
						AddClipRow("Clip", motion.Clip, !motion.ModelClip.empty(), [this, index, m](uint64_t clip) { Graph().States[size_t(index)].BlendTree.Motions[m].Clip = clip; });
					ModelPicker(motion.ModelClip, [this, index, m](const std::string& value) { Graph().States[size_t(index)].BlendTree.Motions[m].ModelClip = value; });
						Kit::Property& threshold = AddRow("Threshold", GridType::Float, [this, index, m](const Kit::Property& p) {
							Graph().States[size_t(index)].BlendTree.Motions[m].Threshold = p.Values[0];
						}, "The parameter value at which this clip plays alone");
						threshold.Values[0] = motion.Threshold;
						Kit::Property& motionSpeed = AddRow("Speed", GridType::Float, [this, index, m](const Kit::Property& p) {
							Graph().States[size_t(index)].BlendTree.Motions[m].Speed = std::max(p.Values[0], .01f);
						}, "Playback rate of this clip in the mix");
						motionSpeed.Values[0] = motion.Speed;
						motionSpeed.Min = .01f;
						motionSpeed.Max = 10;
					}
				}
			}

			void SyncTransition(int index) {
				m_FooterKind = FooterKind::Transition;
				const AnimatorTransition& t = Graph().Transitions[size_t(index)];
				const std::string from = t.From == k_AnyState ? std::string("Any State") : t.From >= 0 && t.From < int(Graph().States.size()) ? Graph().States[size_t(t.From)].Name : std::string("?");
				const std::string to = t.To >= 0 && t.To < int(Graph().States.size()) ? Graph().States[size_t(t.To)].Name : std::string("?");
				AddSection(from + "  \xE2\x86\x92  " + to, EditorIcons::Get("arrow_right", 18, k_ArrowIcon), false);
				Kit::Property& exit = AddRow("Has Exit Time", GridType::Bool, [this, index](const Kit::Property& p) {
					Graph().Transitions[size_t(index)].HasExitTime = p.Values[0] > .5f;
				}, "Waits until the source state reaches Exit Time (in clip lengths) before checking the conditions");
				exit.Values[0] = t.HasExitTime ? 1.f : 0.f;
				Kit::Property& exitTime = AddRow("Exit Time", GridType::Float, [this, index](const Kit::Property& p) {
					Graph().Transitions[size_t(index)].ExitTime = std::max(p.Values[0], 0.f);
				}, "Normalized time of the source state: 1 is one clip length");
				exitTime.Values[0] = t.ExitTime;
				exitTime.ReadOnly = !t.HasExitTime;
				Kit::Property& duration = AddRow("Duration", GridType::Float, [this, index](const Kit::Property& p) {
					Graph().Transitions[size_t(index)].Duration = std::clamp(p.Values[0], 0.f, 10.f);
				}, "Crossfade length in seconds");
				duration.Values[0] = t.Duration;
				if (t.From == k_AnyState) {
					Kit::Property& self = AddRow("To Self", GridType::Bool, [this, index](const Kit::Property& p) {
						Graph().Transitions[size_t(index)].CanTransitionToSelf = p.Values[0] > .5f;
					}, "Can Transition To Self: may restart the state that is already playing");
					self.Values[0] = t.CanTransitionToSelf ? 1.f : 0.f;
				}
				for (size_t c = 0; c < t.Conditions.size(); ++c) {
					const AnimatorCondition& condition = t.Conditions[c];
					const int parameterIndex = m_Controller.FindParameter(condition.Parameter);
					const AnimatorParameterType type = parameterIndex >= 0 ? m_Controller.Parameters[size_t(parameterIndex)].Type : AnimatorParameterType::Float;
					std::string summary = condition.Parameter.empty() ? std::string("Condition") : condition.Parameter;
					if (type == AnimatorParameterType::Trigger) summary += " is set";
					else if (type == AnimatorParameterType::Bool) summary += condition.Mode == AnimatorConditionMode::IfNot ? " is false" : " is true";
					else summary += std::string(" ") + ModeSymbol(condition.Mode) + " " + (type == AnimatorParameterType::Int ? std::to_string(int(condition.Threshold)) : Format("%.2f", condition.Threshold));
					AddSection(summary, Kit::Icons::Filter, true, parameterIndex < 0 ? m_Host.Palette().Warning : 0);
					m_SectionMenus.back() = [this, index, c](std::vector<Kit::MenuItem>& items) {
						items.emplace_back("Remove Condition", [this, index, c] {
							Edit("Remove Condition", [&] {
								auto& conditions = Graph().Transitions[size_t(index)].Conditions;
								if (c < conditions.size()) conditions.erase(conditions.begin() + std::ptrdiff_t(c));
							});
						}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
					};
					std::vector<std::string> names;
					int selected = parameterIndex;
					for (const AnimatorParameter& p : m_Controller.Parameters) names.push_back(p.Name + "  (" + TypeLabel(p.Type) + ")");
					if (selected < 0) {
						selected = int(names.size());
						names.push_back((condition.Parameter.empty() ? std::string("None") : condition.Parameter) + " (missing)");
					}
					AddEnum("Parameter", names, selected, [this, index, c](const Kit::Property& p) {
						const size_t choice = size_t(std::lround(p.Values[0]));
						if (choice >= m_Controller.Parameters.size()) return;
						const AnimatorParameter& parameter = m_Controller.Parameters[choice];
						AnimatorCondition& edited = Graph().Transitions[size_t(index)].Conditions[c];
						edited.Parameter = parameter.Name;
						const std::vector<AnimatorConditionMode> modes = ModesFor(parameter.Type);
						if (std::find(modes.begin(), modes.end(), edited.Mode) == modes.end()) edited.Mode = modes.front();
					});
					const std::vector<AnimatorConditionMode> modes = ModesFor(type);
					std::vector<std::string> labels;
					int mode = 0;
					for (size_t m = 0; m < modes.size(); ++m) {
						labels.push_back(ModeLabel(modes[m], type));
						if (modes[m] == condition.Mode) mode = int(m);
					}
					AddEnum("Is", labels, mode, [this, index, c, modes](const Kit::Property& p) {
						const size_t choice = size_t(std::lround(p.Values[0]));
						if (choice < modes.size()) Graph().Transitions[size_t(index)].Conditions[c].Mode = modes[choice];
					});
					if (type == AnimatorParameterType::Float || type == AnimatorParameterType::Int) {
						Kit::Property& value = AddRow("Value", type == AnimatorParameterType::Int ? GridType::Int : GridType::Float, [this, index, c, type](const Kit::Property& p) {
							Graph().Transitions[size_t(index)].Conditions[c].Threshold = type == AnimatorParameterType::Int ? float(std::lround(p.Values[0])) : p.Values[0];
						});
						value.Values[0] = condition.Threshold;
					}
				}
			}

			void SyncLayer(size_t layerIndex) {
				m_FooterKind = FooterKind::Layer;
				const AnimatorLayer& layer = m_Controller.Layers[layerIndex - 1];
				AddSection("Layer", k_LayersIcon, false);
				Kit::Property& name = AddRow("Name", GridType::String, [this, layerIndex](const Kit::Property& p) {
					if (p.Text.empty() || m_Controller.FindLayer(p.Text) >= 0) return;
					m_Controller.Layers[layerIndex - 1].Name = p.Text;
				});
				name.Text = layer.Name;
				Kit::Property& weight = AddRow("Weight", GridType::Slider, [this, layerIndex](const Kit::Property& p) {
					m_Controller.Layers[layerIndex - 1].Weight = std::clamp(p.Values[0], 0.f, 1.f);
				}, "0 = the layer has no effect, 1 = full effect");
				weight.Values[0] = layer.Weight;
				weight.Min = 0;
				weight.Max = 1;
				weight.ReadOnly = !layer.WeightParameter.empty();
				std::vector<std::string> choices = { "None (use Weight)" };
				int selected = 0;
				for (const AnimatorParameter& p : m_Controller.Parameters) {
					if (p.Type != AnimatorParameterType::Float) continue;
					if (p.Name == layer.WeightParameter) selected = int(choices.size());
					choices.push_back(p.Name);
				}
				if (!layer.WeightParameter.empty() && selected == 0) {
					selected = int(choices.size());
					choices.push_back(layer.WeightParameter + " (missing)");
				}
				AddEnum("Weight Param", choices, selected, [this, layerIndex, choices](const Kit::Property& p) {
					const size_t choice = size_t(std::lround(p.Values[0]));
					if (choice == 0) m_Controller.Layers[layerIndex - 1].WeightParameter.clear();
					else if (choice < choices.size() && m_Controller.FindParameter(choices[choice]) >= 0) m_Controller.Layers[layerIndex - 1].WeightParameter = choices[choice];
				}, "A Float parameter (0..1) that sets the weight while playing, e.g. to fade an aim layer in from a script");
				AddEnum("Blending", { "Override", "Additive" }, int(layer.Blending), [this, layerIndex](const Kit::Property& p) {
					m_Controller.Layers[layerIndex - 1].Blending = p.Values[0] > .5f ? AnimatorLayerBlending::Additive : AnimatorLayerBlending::Override;
				}, "Override replaces what the layers below animate; Additive adds each clip's change from its first frame");

				// Masks: entity paths as in .anim tracks and bones of the driven model; each includes what is below it.
				AddSection("Mask: Entities", Kit::Icons::Cube, true);
				m_SectionMenus.back() = [this, layerIndex](std::vector<Kit::MenuItem>& items) {
					items.emplace_back("Add Entity Path...", [this, layerIndex] {
						m_Host.AskText("Add Entity Path", "A child path such as Arm/Hand; it includes the children below it. Empty is the Animator's entity alone.", {},
							[this, layerIndex](const std::string& path) {
								Edit("Add Mask Path", [&] { if (layerIndex <= m_Controller.Layers.size()) m_Controller.Layers[layerIndex - 1].Mask.Paths.push_back(path); });
							});
					}).Glyph = EditorIcons::Get("plus", 16, Kit::Icons::Plus);
					const auto& paths = m_Controller.Layers[layerIndex - 1].Mask.Paths;
					if (!paths.empty()) items.push_back(Kit::MenuItem::Sep());
					for (size_t i = 0; i < paths.size(); ++i)
						items.emplace_back("Remove " + (paths[i].empty() ? std::string("(this entity)") : paths[i]), [this, layerIndex, i] {
							Edit("Remove Mask Path", [&] { auto& list = m_Controller.Layers[layerIndex - 1].Mask.Paths; if (i < list.size()) list.erase(list.begin() + std::ptrdiff_t(i)); });
						});
				};
				for (size_t i = 0; i < layer.Mask.Paths.size(); ++i) {
					Kit::Property& path = AddRow("Path " + std::to_string(i + 1), GridType::String, [this, layerIndex, i](const Kit::Property& p) {
						m_Controller.Layers[layerIndex - 1].Mask.Paths[i] = p.Text;
					}, "Child path like Arm/Hand; empty = the Animator's entity alone");
					path.Text = layer.Mask.Paths[i];
				}
				if (layer.Mask.Paths.empty()) AddRow("All entities", GridType::Label, {}, "Use the menu (...) to limit the layer to some children").Text = "no limit";
				AddSection("Mask: Bones", Kit::Icons::Link, true);
				m_SectionMenus.back() = [this, layerIndex](std::vector<Kit::MenuItem>& items) {
					items.emplace_back("Add Bone...", [this, layerIndex] {
						m_Host.AskText("Add Bone", "Enter a node name from the model. The mask includes its children.", {},
							[this, layerIndex](const std::string& bone) {
								if (bone.empty()) return;
								Edit("Add Mask Bone", [&] { if (layerIndex <= m_Controller.Layers.size()) m_Controller.Layers[layerIndex - 1].Mask.Bones.push_back(bone); });
							});
					}).Glyph = EditorIcons::Get("plus", 16, Kit::Icons::Plus);
					const auto& bones = m_Controller.Layers[layerIndex - 1].Mask.Bones;
					auto names = RigNames(true);
					if (!names.empty()) {
						auto& picker = items.emplace_back("Choose Bone");
						for (const auto& name : names) {
							if (name.empty()) continue;
							picker.Add(Kit::MenuItem(name, [this, layerIndex, name] {
								Edit("Add Mask Bone", [&] {
									if (layerIndex <= m_Controller.Layers.size()) m_Controller.Layers[layerIndex - 1].Mask.Bones.push_back(name);
								});
							})).Enabled = std::find(bones.begin(), bones.end(), name) == bones.end();
						}
					}
					if (!bones.empty()) items.push_back(Kit::MenuItem::Sep());
					for (size_t i = 0; i < bones.size(); ++i)
						items.emplace_back("Remove " + bones[i], [this, layerIndex, i] {
							Edit("Remove Mask Bone", [&] { auto& list = m_Controller.Layers[layerIndex - 1].Mask.Bones; if (i < list.size()) list.erase(list.begin() + std::ptrdiff_t(i)); });
						});
				};
				for (size_t i = 0; i < layer.Mask.Bones.size(); ++i) AddRow("Bone " + std::to_string(i + 1), GridType::Label, {}).Text = layer.Mask.Bones[i];
				if (layer.Mask.Bones.empty()) AddRow("All bones", GridType::Label, {}, "Use the menu (...) to limit the layer to some bones").Text = "no limit";
			}

			// ---- clip rows: the field picks a clip, the circle reveals it in Project ----

			void AddClipRow(std::string name, uint64_t clip, bool readOnly, std::function<void(uint64_t)> set) {
				Kit::Property& row = AddRow(std::move(name), GridType::Asset, {}, "Click to choose an .anim clip, or drop one from Project");
				row.Text = ClipLabel(clip);
				row.Tag = clip;
				row.ReadOnly = readOnly;
				m_ClipRows[{ int(m_Details.Sections.size()) - 1, int(m_Details.Sections.back().Rows.size()) - 1 }] = std::move(set);
			}

			void SetClip(int s, int r, uint64_t clip) {
				const auto it = m_ClipRows.find({ s, r });
				if (it == m_ClipRows.end()) return;
				const std::function<void(uint64_t)> set = it->second;
				if (clip) AnimationClipLibrary::Invalidate(clip);
				Edit("Set Clip", [&] { set(clip); });
			}

			auto ClipGuard(int s, int r) {
				return [this, s, r, controller = m_LoadedPtr, layer = m_Layer, state = SelectedState(),
					selection = m_Host.Context().GetSelectionRevision()] {
					return m_Host.IsPanelShown("Animator") && selection == m_Host.Context().GetSelectionRevision()
						&& controller == m_LoadedPtr && layer == m_Layer && state == SelectedState() && m_ClipRows.contains({ s, r });
				};
			}

			void OpenClipMenu(int s, int r, float x, float y) {
				Kit::MenuItem clear("Clear", [this, s, r, valid = ClipGuard(s, r)] {
					if (valid() && !m_Details.Sections[s].Rows[r].ReadOnly) SetClip(s, r, 0);
				});
				clear.Enabled = m_Details.Sections[s].Rows[r].Tag != 0;
				clear.Glyph = Kit::Icons::Close;
				m_Host.OpenContextMenu({ clear }, x, y);
			}

			void OpenClipPicker(int s, int r) {
				if (!m_ClipRows.contains({ s, r })) return;
				const auto& row = m_Details.Sections[s].Rows[r];
				if (row.ReadOnly) return;
				const auto valid = ClipGuard(s, r);
				if (!SettingsWindows::OpenAssetPicker({ AssetKind::AnimationClip, row.Tag, valid,
					[this, s, r](uint64_t id) { SetClip(s, r, id); } }))
					m_Host.ShowStatus("Could not open the clip picker", StatusTone::Error);
			}

			void RevealClip(int s, int r) {
				if (size_t(s) >= m_Details.Sections.size() || size_t(r) >= m_Details.Sections[size_t(s)].Rows.size()) return;
				const uint64_t clip = m_Details.Sections[size_t(s)].Rows[size_t(r)].Tag;
				if (!clip || AssetRegistry::IsBuiltIn(clip)) return;
				const std::string path = AssetRegistry::ResolvePath(clip);
				if (path.empty()) { m_Host.ShowStatus("The clip is missing", StatusTone::Warning); return; }
				m_Host.FocusPanel("Project");
				m_Host.RunCommand("project.reveal " + path);
			}

			void DropClipOnRow(int s, int r) {
				const std::string path = m_Host.Context().GetDraggedAsset();
				const uint64_t guid = path.empty() ? 0 : AssetRegistry::GetOrCreateAssetUUID(path);
				if (!guid || AssetRegistry::GetKind(guid) != AssetKind::AnimationClip) {
					m_Host.ShowStatus("Only .anim clips go into Clip", StatusTone::Warning);
					return;
				}
				SetClip(s, r, guid);
			}

			void OpenSectionMenu(int s, float x, float y) {
				if (size_t(s) >= m_SectionMenus.size() || !m_SectionMenus[size_t(s)]) return;
				std::vector<Kit::MenuItem> items;
				m_SectionMenus[size_t(s)](items);
				if (!items.empty()) m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void AddCondition() {
				const int transition = SelectedTransition();
				if (transition < 0 || m_Controller.Parameters.empty()) return;
				Edit("Add Condition", [&] {
					const AnimatorParameter& p = m_Controller.Parameters.front();
					AnimatorCondition condition;
					condition.Parameter = p.Name;
					condition.Mode = ModesFor(p.Type).front();
					Graph().Transitions[size_t(transition)].Conditions.push_back(condition);
				});
			}

			void AddMotion() {
				const int state = SelectedState();
				if (state < 0 || state >= int(Graph().States.size())) return;
				Edit("Add Motion", [&] {
					auto& motions = Graph().States[size_t(state)].BlendTree.Motions;
					// Continues the spacing of the last two thresholds (0, 1, 2, ... for a new tree).
					float next = 0;
					if (motions.size() >= 2) next = motions.back().Threshold + (motions.back().Threshold - motions[motions.size() - 2].Threshold);
					else if (motions.size() == 1) next = motions.back().Threshold + 1;
					motions.push_back({ 0, next, 1.f });
				});
			}

			// Under the details: notes and buttons for the chosen thing, and a state's outgoing transitions.
			void BuildDetailFooter(WidgetTree& tree, Key parent) {
				const Kit::Palette& palette = m_Host.Palette();
				Widget column = MakeWidget(k_Footer, parent, Kind::Column);
				column.Height = -1;
				column.Padding = 10;
				column.Gap = 8;
				tree.Add(column);
				const auto buttons = [&]() {
					Widget row = MakeWidget(k_FooterButtons, k_Footer, Kind::Wrap);
					row.Height = -1;
					row.Gap = 6;
					tree.Add(row);
				};
				switch (m_FooterKind) {
				case FooterKind::None: break;
				case FooterKind::Nothing:
					tree.Add(Note(k_FooterTitle, k_Footer, palette.Text, 14), "Nothing selected");
					tree.Add(Note(k_FooterNote, k_Footer, palette.MutedText), m_Layer > 0 ? "Select a state or a transition." : "Select a state or a transition, or a layer on the left.");
					break;
				case FooterKind::Many:
					tree.Add(Note(k_FooterTitle, k_Footer, palette.Text, 14), std::to_string(m_Graph.SelectedNodes().size()) + " nodes selected");
					tree.Add(Note(k_FooterNote, k_Footer, palette.MutedText), "Drag one of them to move them all; Delete removes the selected states (Entry and Any State stay).");
					buttons();
					Kit::AddTip(tree, Button(k_FooterDanger, k_FooterButtons, false, true), "Delete States", "Delete the selected states and their transitions");
					break;
				case FooterKind::Entry:
					tree.Add(Note(k_FooterTitle, k_Footer, palette.Text, 14), "Entry");
					tree.Add(Note(k_FooterNote, k_Footer, palette.MutedText),
						"The Animator starts in the default state (the green arrow). Drag Entry's handle onto a state, or right-click a state, to change it.");
					break;
				case FooterKind::Any:
					tree.Add(Note(k_FooterTitle, k_Footer, palette.Text, 14), "Any State");
					tree.Add(Note(k_FooterNote, k_Footer, palette.MutedText),
						"Transitions from here can fire from every state, before the current state's own. Drag its handle onto a state to make one.");
					break;
				case FooterKind::State: {
					const int index = SelectedState();
					if (index < 0 || index >= int(Graph().States.size())) break;
					const AnimatorState& state = Graph().States[size_t(index)];
					buttons();
					if (state.UsesBlendTree) Kit::AddTip(tree, Button(k_FooterAction2 + 10, k_FooterButtons, false), "+ Add Motion", "Add a clip to the blend tree");
					if (index != Graph().DefaultState) Kit::AddTip(tree, Button(k_FooterAction1, k_FooterButtons, false), "Set as Default", "The Animator starts in this state");
					if (EditableClip(state)) Kit::AddTip(tree, Button(k_FooterAction2, k_FooterButtons, false), "Edit Clip", "Open the clip in the Animation panel");
					Widget line = MakeWidget(k_FooterLine, k_Footer, Kind::Box);
					line.Height = 1;
					line.Background = palette.Line;
					tree.Add(line);
					tree.Add(Note(k_FooterTitle, k_Footer, palette.Text, 14), "Transitions");
					int row = 0;
					for (size_t i = 0; i < Graph().Transitions.size() && row < 200; ++i) {
						const AnimatorTransition& t = Graph().Transitions[i];
						if (t.From != index || t.To < 0 || t.To >= int(Graph().States.size())) continue;
						const Key key = k_FooterRows + Key(row++) * 4;
						Widget item = MakeWidget(key, k_Footer, Kind::Button);
						item.Height = 26;
						item.Padding = 8;
						item.FontSize = 13.5f;
						item.Align = TextAlign::Left;
						item.Background = palette.Surface;
						item.Foreground = palette.Text;
						item.Radius = palette.IsPill() ? 13 : 4;
						const size_t conditions = t.Conditions.size();
						std::string detail = conditions ? std::to_string(conditions) + (conditions == 1 ? " condition" : " conditions") : t.HasExitTime ? "at exit time" : "immediately";
						Kit::AddTip(tree, item, "\xE2\x86\x92  " + Graph().States[size_t(t.To)].Name + "   \xC2\xB7  " + detail, "Select this transition");
						m_TransitionRows.resize(size_t(row));
						m_TransitionRows[size_t(row - 1)] = int(i);
					}
					if (row == 0) tree.Add(Note(k_FooterNote, k_Footer, palette.MutedText), "None. Right-click the state > Make Transition, or drag its handle onto another state.");
					Widget space = MakeWidget(k_FooterNote2, k_Footer, Kind::Box);
					space.Height = 4;
					tree.Add(space);
					Kit::AddTip(tree, Button(k_FooterDanger, k_Footer, false, true), "Delete State", "Delete this state and its transitions (Delete)");
					break;
				}
				case FooterKind::Transition: {
					const int index = SelectedTransition();
					if (index < 0 || index >= int(Graph().Transitions.size())) break;
					const AnimatorTransition& t = Graph().Transitions[size_t(index)];
					if (t.Conditions.empty())
						tree.Add(Note(k_FooterNote, k_Footer, palette.MutedText), t.HasExitTime ? "No conditions: the transition fires at Exit Time." : "No conditions: the transition fires immediately.");
					buttons();
					Widget add = Button(k_FooterAction1, k_FooterButtons, false);
					if (m_Controller.Parameters.empty()) add.Options |= Disabled;
					Kit::AddTip(tree, add, "+ Add Condition", m_Controller.Parameters.empty() ? "Add a parameter first" : "Add a condition on a parameter");
					Kit::AddTip(tree, Button(k_FooterDanger, k_FooterButtons, false, true), "Delete Transition", "Delete this transition (Delete)");
					break;
				}
				case FooterKind::Layer:
					buttons();
					Kit::AddTip(tree, Button(k_FooterAction1, k_FooterButtons, false), "Move Up", "Play this layer earlier (under the next one)");
					Kit::AddTip(tree, Button(k_FooterAction2, k_FooterButtons, false), "Move Down", "Play this layer later (over the one before)");
					Kit::AddTip(tree, Button(k_FooterDanger, k_FooterButtons, false, true), "Delete Layer", "Delete this layer and its state machine");
					break;
				}
			}

			bool HandleClick(Key id) {
				if (id == k_CreateButton) { RequestController(); return true; }
				if (id == k_AddParameter) {
					Rect b;
					float x = 0, y = 0;
					if (m_Host.Context().GetDocument()->GetBounds(id, b)) { x = b.X; y = b.Y + b.Height; }
					OpenAddParameterMenu(x, y);
					return true;
				}
				if (id == k_AddLayer) { AddLayer(); return true; }
				if (id >= k_FooterRows && id < k_FooterRows + 4 * 200) {
					const size_t row = size_t((id - k_FooterRows) / 4);
					if (row < m_TransitionRows.size()) SelectTransition(m_TransitionRows[row]);
					return true;
				}
				if (id == k_FooterDanger) {
					if (m_FooterKind == FooterKind::Layer) DeleteLayer(m_Layer);
					else DeleteSelection();
					return true;
				}
				if (id == k_FooterAction1) {
					if (m_FooterKind == FooterKind::State) SetDefault(SelectedState());
					else if (m_FooterKind == FooterKind::Transition) AddCondition();
					else if (m_FooterKind == FooterKind::Layer) MoveLayer(m_Layer, -1);
					return true;
				}
				if (id == k_FooterAction2) {
					if (m_FooterKind == FooterKind::State) OpenClip(SelectedState());
					else if (m_FooterKind == FooterKind::Layer) MoveLayer(m_Layer, 1);
					return true;
				}
				if (id == k_FooterAction2 + 10) { AddMotion(); return true; }
				return false;
			}

			// Right click on a parameter row (rename, delete) or on a layer row (move, delete).
			bool OpenRowMenu(const UI::Event& e) {
				if (m_Params.Owns(e.Id) && !m_Params.Sections.empty()) {
					for (int r = 0; r < int(m_Params.Sections[0].Rows.size()); ++r) {
						const Key row = m_Params.RowKey(0, r);
						if (e.Id < row || e.Id >= row + 32 || size_t(r) >= m_Controller.Parameters.size()) continue;
						const size_t index = size_t(r);
						const std::string name = m_Controller.Parameters[index].Name;
						std::vector<Kit::MenuItem> items;
						items.emplace_back(name + "  (" + TypeLabel(m_Controller.Parameters[index].Type) + ")").Enabled = false;
						items.push_back(Kit::MenuItem::Sep());
						items.emplace_back("Rename...", [this, index, name] {
							m_Host.AskText("Rename Parameter", "Conditions, blend trees and layer weights that use it follow the new name.", name,
								[this, index](const std::string& text) { RenameParameter(index, text); });
						}).Glyph = EditorIcons::Get("pen", 16, Kit::Icons::Pen);
						items.emplace_back("Delete", [this, index] { DeleteParameter(index); }).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
						m_Host.OpenContextMenu(std::move(items), e.X, e.Y);
						return true;
					}
					return false;
				}
				if (m_Layers.Owns(e.Id)) {
					for (int i = 1; i <= int(m_Controller.Layers.size()); ++i) {
						if (e.Id < m_Layers.RowKey(i) || e.Id >= m_Layers.RowKey(i) + 8) continue;
						const size_t layer = size_t(i);
						SelectLayer(layer);
						std::vector<Kit::MenuItem> items;
						items.emplace_back("Move Up", [this, layer] { MoveLayer(layer, -1); }).Enabled = layer > 1;
						items.emplace_back("Move Down", [this, layer] { MoveLayer(layer, 1); }).Enabled = layer < m_Controller.Layers.size();
						items.push_back(Kit::MenuItem::Sep());
						items.emplace_back("Delete Layer", [this, layer] { DeleteLayer(layer); }).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
						m_Host.OpenContextMenu(std::move(items), e.X, e.Y);
						return true;
					}
				}
				return false;
			}

			// "Label=value" (or "Section/Label=value") on a row of a grid, as one edit of the row: numbers, on/off,
			// a choice's text or index, text. For test hooks.
			void SetGridRow(Kit::PropertyGrid& grid, const std::string& text) {
				const size_t equals = text.find('=');
				if (equals == std::string::npos) return;
				std::string label = text.substr(0, equals), section;
				const std::string value = text.substr(equals + 1);
				if (const size_t slash = label.find('/'); slash != std::string::npos) { section = label.substr(0, slash); label = label.substr(slash + 1); }
				for (int s = 0; s < int(grid.Sections.size()); ++s) {
					if (!section.empty() && !grid.Sections[size_t(s)].Title.starts_with(section)) continue;
					for (int r = 0; r < int(grid.Sections[size_t(s)].Rows.size()); ++r) {
						Kit::Property& row = grid.Sections[size_t(s)].Rows[size_t(r)];
						if (row.Name != label) continue;
						if (row.Type == GridType::Enum) {
							int index = -1, i = 0;
							for (size_t start = 0; start <= row.Choices.size(); ++i) {
								const size_t end = std::min(row.Choices.find('\n', start), row.Choices.size());
								const std::string choice = row.Choices.substr(start, end - start);
								if (choice == value || choice.starts_with(value + "  (")) { index = i; break; }
								start = end + 1;
							}
							row.Values[0] = float(index >= 0 ? index : std::atoi(value.c_str()));
						} else if (row.Type == GridType::Bool) row.Values[0] = value == "on" || value == "1" || value == "true" ? 1.f : 0.f;
						else if (row.Type == GridType::String) row.Text = value;
						else row.Values[0] = float(std::atof(value.c_str()));
						if (grid.EditBegan) grid.EditBegan(s, r);
						if (grid.ValueChanged) grid.ValueChanged(s, r, 0);
						if (grid.EditEnded) grid.EditEnded(s, r);
						return;
					}
				}
				m_Host.ShowStatus("No row " + text, StatusTone::Warning);
			}

			// ---- new controller ----

			void RequestController() {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || !scene->IsValid(m_Animator)) return;
				// The Animator's current clip becomes the first state.
				m_NewControllerTarget = m_Animator;
				m_NewControllerDialog.Open(AssetSaveDialog::UniquePath(NewControllerFolder(*scene), m_AnimatorName.empty() ? std::string("New Controller") : m_AnimatorName,
					k_AnimatorControllerExtension), "Animator Controller", k_AnimatorControllerExtension);
			}

			std::filesystem::path NewControllerFolder(Scene& scene) {
				const auto* animator = scene.GetRegistry().try_get<AnimatorComponent>(m_Animator);
				const std::string clip = animator && animator->Clip ? AssetRegistry::ResolvePath(animator->Clip) : std::string();
				if (!clip.empty()) return Path::FromUtf8(clip).parent_path();
				const auto assets = Path::FromUtf8(m_Host.Context().GetPaths().Assets);
				std::error_code code;
				return std::filesystem::is_directory(assets / "Animations", code) ? assets / "Animations" : assets;
			}

			void CreateController(std::string name) {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				if (!scene || !scene->IsValid(m_Animator) || context.IsPlaying()) return;
				while (!name.empty() && name.back() == ' ') name.pop_back();
				if (name.ends_with(k_AnimatorControllerExtension)) name.resize(name.size() - std::string_view(k_AnimatorControllerExtension).size());
				if (name.empty() || name.find_first_of("/\\:*?\"<>|") != std::string::npos) { m_Host.ShowStatus("'" + name + "' is not a valid file name", StatusTone::Warning); return; }
				CreateControllerAt(AssetSaveDialog::UniquePath(NewControllerFolder(*scene), name, k_AnimatorControllerExtension));
			}

			void CreateControllerAt(const std::filesystem::path& file) {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				if (!scene || !scene->IsValid(m_Animator) || context.IsPlaying()) return;
				const EntityHandle target = m_Animator;
				const AnimatorComponent* existing = scene->GetRegistry().try_get<AnimatorComponent>(target);
				const uint64_t clip = existing ? existing->Clip : 0;
				AnimatorController controller;
				if (clip) {
					AnimatorState state;
					state.Name = ClipLabel(clip);
					state.Clip = clip;
					controller.States.push_back(std::move(state));
				}
				const std::string fileUtf8 = Path::ToUtf8(file);
				if (!AnimatorControllerLibrary::SaveToFile(fileUtf8, controller)) { m_Host.ShowStatus("Could not write " + fileUtf8, StatusTone::Error); return; }
				const uint64_t guid = AssetRegistry::ImportAssetPathIncremental(fileUtf8);
				if (!guid) { m_Host.ShowStatus("Could not import " + fileUtf8, StatusTone::Error); return; }
				AnimatorControllerLibrary::Invalidate(guid);
				// The Animator change is an undo step of the scene; the new file stays.
				context.RecordStructure("Create Controller " + Path::ToUtf8(file.stem()), { target }, [&] {
					AnimatorComponent& animator = scene->GetEntity(target).GetOrAddComponent<AnimatorComponent>();
					animator.Controller = guid;
					animator.Clip = 0;
					animator.Runtime.Reset();
					return std::vector<EntityHandle>{ target };
				});
				m_Host.ShowStatus("Created " + Path::ToUtf8(file.filename()));
				m_Host.Invalidate();
			}

			// ---- pointer: focus, wheel zoom, middle-button pan ----

			void TrackPointer(Document& document) {
				float px = -1, py = -1;
				const bool pointer = document.GetPointer(px, py);
				Rect root;
				const bool over = pointer && document.GetBounds(k_Root, root) && root.Contains(px, py);
				if (PanelInput::GetMouseDown(MouseButton::Left) || PanelInput::GetMouseDown(MouseButton::Right) || PanelInput::GetMouseDown(MouseButton::Middle)) m_Focused = over;
				const Vec2 mouse = PanelInput::GetMousePosition();
				const float scale = std::max(m_Host.Context().GetUIScale(), .01f);
				const float dx = (mouse.x - m_LastMouse.x) / scale, dy = (mouse.y - m_LastMouse.y) / scale;
				m_LastMouse = mouse;
				if (!m_Loaded) { m_Panning = false; return; }
				const bool overGraph = pointer && m_Graph.Contains(document, px, py);
				if (const float wheel = PanelInput::ScrollValue(); wheel != 0 && overGraph) m_Graph.ZoomAt(std::pow(1.15f, wheel), px, py);
				if (PanelInput::GetMouseDown(MouseButton::Middle) && overGraph) m_Panning = true;
				if (m_Panning) {
					if (!PanelInput::GetMouse(MouseButton::Middle)) m_Panning = false;
					else if (dx != 0 || dy != 0) m_Graph.Pan(dx, dy);
				}
			}

			// Where nodes, handles and transitions are drawn, as window fractions, for scripted clicks and drags.
			void LogNodes() {
				Document& document = *m_Host.Context().GetDocument();
				const float scale = m_Host.Context().GetUIScale();
				const auto* window = Application::GetWindow();
				const float width = window ? float(window->GetWidth()) : 1, height = window ? float(window->GetHeight()) : 1;
				std::string out;
				char line[200];
				for (int i = 0; i < int(m_Graph.Nodes.size()); ++i) {
					float x = 0, y = 0, hx = 0, hy = 0;
					if (!m_Graph.NodePosition(document, i, x, y) || !m_Graph.HandlePosition(document, i, hx, hy)) continue;
					std::snprintf(line, sizeof line, "node %s %.4f %.4f handle %.4f %.4f\n", m_Graph.Nodes[size_t(i)].Title.c_str(), x * scale / width, y * scale / height,
						hx * scale / width, hy * scale / height);
					out += line;
				}
				for (int e = 0; e < int(m_Graph.Edges.size()); ++e) {
					float x = 0, y = 0;
					if (!m_Graph.EdgePosition(document, e, x, y)) continue;
					std::snprintf(line, sizeof line, "edge %d transition %d %.4f %.4f\n", e, e < int(m_EdgeTransition.size()) ? m_EdgeTransition[size_t(e)] : -1,
						x * scale / width, y * scale / height);
					out += line;
				}
				FNK_CORE_INFO_TAG("UIEditor", "animator nodes\n{}", out);
			}

			Kit::Splitter m_Split;
			float m_Width = 0;
			Kit::NavigationList m_Layers;
			Kit::NodeGraph m_Graph;
			Kit::PropertyGrid m_Details, m_Params;
			bool m_Syncing = false;

			Scene* m_Scene = nullptr;
			EntityHandle m_PreviewOwner = entt::null;
			uint64_t m_PreviewController = 0;
			size_t m_PreviewLayer = 0;
			float m_PreviewSeconds = 0;
			int m_PreviewState = -1;
			EntityHandle m_Animator = entt::null;
			std::string m_AnimatorName, m_ControllerName;
			AssetSaveDialog m_NewControllerDialog;
			EntityHandle m_NewControllerTarget = entt::null;
			bool m_HasAnimator = false, m_Loaded = false;
			uint64_t m_OpenedController = 0, m_ControllerGuid = 0, m_LoadedGuid = 0;
			AnimatorController m_Controller;
			std::shared_ptr<const AnimatorController> m_LoadedPtr;
			std::optional<AnimatorController> m_EditBefore;
			std::string m_EditLabel;
			// 0 = base layer, 1.. = m_Controller.Layers[index - 1].
			size_t m_Layer = 0;

			// Graph edges to transitions (-1: the entry arrow); the footer's transition buttons to transitions.
			std::vector<int> m_EdgeTransition, m_TransitionRows;
			std::vector<std::vector<Setter>> m_DetailSetters;
			std::vector<Setter> m_ParamSetters;
			std::vector<std::function<void(std::vector<Kit::MenuItem>&)>> m_SectionMenus;
			std::map<std::pair<int, int>, std::function<void(uint64_t)>> m_ClipRows;
			std::unordered_map<std::string, bool> m_Collapsed;
			FooterKind m_FooterKind = FooterKind::None;
			bool m_ParamsExpanded = true;

			bool m_Focused = false, m_FrameNext = true, m_Panning = false;
			Vec2 m_LastMouse{ 0, 0 };
			Signature m_Seen;
		};
	}

	std::unique_ptr<Panel> CreateAnimatorPanel(ShellHost& host) { return std::make_unique<AnimatorPanel>(host); }
}
