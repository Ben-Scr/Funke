// The Animation panel: edits the .anim clips of the selected Animator: a dopesheet and a curve view of the clip's tracks, record mode and a
// scrubbing preview in the views through the editor's AnimationPreview, so the scene keeps its authored values.
#include "PanelInput.hpp"
#include "Utils/ExpressionEvaluator.hpp"
#include "Editor/AnimationScriptFields.hpp"
#include "EditorCommands.hpp"
#include "Panels.hpp"

#include "Animation/AnimationBinding.hpp"
#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Window.hpp"
#include "Editor/AnimationPreview.hpp"
#include "Gui/AnimationKeySelection.hpp"
#include "Gui/AssetSaveDialog.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Serialization/Path.hpp"
#include "Undo/EditCommand.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

namespace Funke::UIEditor {
	using namespace UI;

	namespace {
		constexpr Key k_Root = k_AnimationFirst, k_Bar = k_AnimationFirst + 1, k_ClipRow = k_AnimationFirst + 4, k_BarSpace = k_AnimationFirst + 5;
		constexpr float k_OneRow = 620;
		constexpr Key k_TimeField = k_AnimationFirst + 20, k_FrameLabel = k_AnimationFirst + 21, k_LengthLabel = k_AnimationFirst + 22,
			k_LengthField = k_AnimationFirst + 23, k_RateLabel = k_AnimationFirst + 24, k_RateField = k_AnimationFirst + 25;
		constexpr Key k_Empty = k_AnimationFirst + 30, k_Status = k_AnimationFirst + 40, k_AddProperty = k_AnimationFirst + 50;
		constexpr Key k_Transport = k_AnimationFirst + 1000, k_ClipBar = k_AnimationFirst + 6000, k_LoopBar = k_AnimationFirst + 11000;
		constexpr Key k_Sheet = k_AnimationFirst + 100'000, k_Curves = k_AnimationFirst + 1'300'000;
		static_assert(k_Sheet + Kit::Dopesheet::k_Range <= k_Curves && k_Curves + Kit::CurveEditor::k_Range < k_TreeFirst);

		enum TransportItem { k_Record, k_PrevKey, k_Play, k_NextKey };
		enum ClipBarItem { k_ClipSeparator, k_ClipChoice, k_ModeSeparator, k_DopesheetMode, k_CurvesMode, k_EndSeparator };

		constexpr Kit::Icon k_RecordIcon{ "M0 0M24 24M12 6A6 6 0 1 1 11.99 6Z" };
		constexpr Kit::Icon k_RecordingIcon{ "M0 0M24 24M12 6A6 6 0 1 1 11.99 6Z", true };
		constexpr Kit::Icon k_LayersIcon{ "M0 0M24 24M12 3L21 8L12 13L3 8ZM3 12.5L12 17.5L21 12.5M3 16.5L12 21.5L21 16.5" };

		bool IsSteppedType(PropertyType type) {
			switch (type) {
			case PropertyType::Bool:
			case PropertyType::Int8: case PropertyType::Int16: case PropertyType::Int32: case PropertyType::Int64:
			case PropertyType::UInt8: case PropertyType::UInt16: case PropertyType::UInt32: case PropertyType::UInt64:
			case PropertyType::IntVec2: case PropertyType::IntVec3: case PropertyType::IntVec4:
				return true;
			default:
				return false;
			}
		}

		std::string ClipLabel(uint64_t guid) {
			const std::string path = AssetRegistry::ResolvePath(guid);
			return path.empty() ? std::string("Missing clip") : Path::ToUtf8(Path::FromUtf8(path).stem());
		}

		std::string Format(const char* format, float value) {
			char text[64];
			std::snprintf(text, sizeof text, format, double(value));
			return text;
		}

		// value goes in as the number a leading operator continues from ("/2").
		bool ParseFloat(std::string_view text, float& value) {
			std::string s(text);
			while (!s.empty() && (s.back() == ' ' || s.back() == 's')) s.pop_back();
			double parsed = 0;
			if (!ExpressionEvaluator::Evaluate(s, value, parsed) || !std::isfinite(float(parsed))) return false;
			value = float(parsed);
			return true;
		}

		Kit::CurveInterpolation ToKit(KeyInterpolation interpolation) {
			return interpolation == KeyInterpolation::Step ? Kit::CurveInterpolation::Step
				: interpolation == KeyInterpolation::Bezier ? Kit::CurveInterpolation::Bezier : Kit::CurveInterpolation::Linear;
		}
		KeyInterpolation FromKit(Kit::CurveInterpolation interpolation) {
			return interpolation == Kit::CurveInterpolation::Step ? KeyInterpolation::Step
				: interpolation == Kit::CurveInterpolation::Bezier ? KeyInterpolation::Bezier : KeyInterpolation::Linear;
		}

		// One undo step of a clip edit: the .anim file before and after it.
		class ClipEditCommand final : public EditCommand {
		public:
			ClipEditCommand(uint64_t guid, AnimationClip before, AnimationClip after, std::string label)
				: m_Guid(guid), m_Before(std::move(before)), m_After(std::move(after)), m_Label(std::move(label)) {}
			void Undo(Scene&) override { if (!AnimationClipLibrary::Save(m_Guid, m_Before)) throw std::runtime_error("Could not save " + m_Label); }
			void Redo(Scene&) override { if (!AnimationClipLibrary::Save(m_Guid, m_After)) throw std::runtime_error("Could not save " + m_Label); }
			const char* Name() const override { return "Animation Clip"; }
			bool ChangesScene() const override { return false; }
			std::string Label() const override { return m_Label; }

		private:
			uint64_t m_Guid;
			AnimationClip m_Before, m_After;
			std::string m_Label;
		};

		class AnimationPanel final : public Panel {
		public:
			explicit AnimationPanel(ShellHost& host)
				: Panel(host), m_Transport(k_Transport), m_ClipBar(k_ClipBar), m_LoopBar(k_LoopBar), m_Sheet(k_Sheet), m_Curves(k_Curves) {
				for (Kit::Control* control : std::initializer_list<Kit::Control*>{ &m_Transport, &m_ClipBar, &m_LoopBar, &m_Sheet, &m_Curves })
					control->Changed = [this] { if (!m_Syncing) m_Host.Invalidate(); };
				SetupToolbars();
				SetupSheet();
				SetupCurves();
			}

			void Apply(const Kit::Palette& palette) override {
				for (Kit::Toolbar* bar : { &m_Transport, &m_ClipBar, &m_LoopBar }) {
					bar->Apply(palette);
					bar->Background = 0;
				}
				m_Sheet.Apply(palette);
				m_Curves.Apply(palette);
			}

			// ---- frame ----

			void OnSceneLoaded() override {
				m_Playing = m_Recording = m_Panning = false;
				ResolveTarget(nullptr, entt::null);
				SyncWorkingClip();
			}

			void FinishEdits() override { CommitEdit(); }

			void Update(Document& document, float dt) override {
				EditorContext& context = m_Host.Context();
				if (Rect area; document.GetBounds(k_Root, area) && area.Width != m_Width) {
					m_Width = area.Width;
					m_Host.Invalidate();
				}
				Scene* scene = context.GetEditedScene();
				AnimationPreview& preview = context.GetAnimationPreview();
				const bool shown = m_Host.IsPanelShown("Animation");
				ResolveTarget(scene, context.GetSelection());
				if (const auto file = m_NewClipDialog.Poll()) {
					if (m_Root == m_NewClipRoot) CreateClipAt(*file);
					else m_Host.ShowStatus("The selection changed, so no clip was created", StatusTone::Warning);
				}
				SyncWorkingClip();
				m_Errors = preview.GetClipErrors();
				ApplyRecordedChanges(preview.TakeRecordedChanges());
				// A recorded gizmo drag is one undo step: it stays open while the button is held.
				if (m_RecordOpen && !PanelInput::GetMouse(MouseButton::Left)) CommitEdit();

				const bool gamePlaying = Application::GetIsPlaying();
				if (gamePlaying || !shown) {
					m_Recording = false;
					m_Playing = false;
				}
				if (m_Playing && CanEdit()) {
					m_Time += dt;
					const float length = std::max(m_Clip.Length, 0.f);
					if (m_Time > length) {
						if (m_Clip.Loop && length > 0) m_Time = std::fmod(m_Time, length);
						else { m_Time = length; m_Playing = false; }
					}
				}
				const bool previewing = shown && !gamePlaying && scene && m_PreviewAllowed && CanEdit() && scene->IsValid(m_Root);
				if (previewing) preview.SetClipPose(scene, m_Root, m_ClipGuid, m_Time);
				preview.SetRecording(previewing && m_Recording);

				if (shown) TrackPointer(document);
				m_Sheet.Update(document, dt);
				if (m_CurvesMode) m_Curves.Update(document, dt);
				if (m_FrameNext && CanEdit() && m_Sheet.LaneWidth() > 50) {
					m_FrameNext = false;
					FrameAll();
				}

				const Signature now{ m_LoadedPtr.get(), m_ClipGuid, m_Root, m_Time, m_Playing, m_Recording, m_PreviewAllowed, m_CurvesMode,
					m_Choices.size(), m_Errors.size(), scene != nullptr };
				if (!(now == m_Seen)) {
					m_Seen = now;
					m_Host.Invalidate();
				}
			}

			void HandleKeys(Document& document, const Kit::Keys& keys) override {
				m_Sheet.HandleKeys(document, keys);
				m_Curves.HandleKeys(document, keys);
				if (!m_Focused || document.FocusedField() || !CanEdit() || !m_Host.IsPanelShown("Animation") || keys.Ctrl()) return;
				if (keys.WasPressed(Kit::KeyCode::Space)) TogglePlay();
				if (keys.WasPressed(Kit::KeyCode::K)) AddKeysAtTime(TracksForKeying());
				if (keys.WasPressed(Kit::KeyCode::Comma)) SetTime(std::max(SnapTime(m_Time) - FrameStep(), 0.f));
				if (keys.WasPressed(Kit::KeyCode::Period)) SetTime(SnapTime(m_Time) + FrameStep());
				if (keys.WasPressed(Kit::KeyCode::Home)) SetTime(0);
				if (keys.WasPressed(Kit::KeyCode::End)) SetTime(m_Clip.Length);
				if (!keys.Shift() && keys.WasPressed(Kit::KeyCode::F)) FrameAll();
			}

			// ---- build ----

			void Build(WidgetTree& tree, Key content) override {
				const Kit::Palette& palette = m_Host.Palette();
				Scene* scene = m_Host.Context().GetEditedScene();
				m_Syncing = true;
				Widget root = MakeWidget(k_Root, content, Kind::Column);
				root.Background = palette.PanelFill();
				tree.Add(root);
				BuildToolbar(tree);
				m_Sheet.LabelWidth = m_Width > 0 ? std::clamp(m_Width * .4f, 140.f, 290.f) : 290.f;
				Widget line = MakeWidget(k_Bar + 2, k_Root, Kind::Box);
				line.Height = 1;
				line.Background = palette.Line;
				tree.Add(line);
				if (!scene && !CanEdit()) BuildEmpty(tree, "No scene open", {}, false);
				else if (!CanEdit()) {
					if (m_ClipGuid != 0) BuildEmpty(tree, "Clip could not be read", "Check the .anim file for JSON errors.", false);
					else if (m_Root == entt::null) BuildEmpty(tree, "Nothing selected", "Select an entity with an Animator to edit its clips.", false);
					else if (m_RootHasAnimator) BuildEmpty(tree, "No clip", "Create a clip for this Animator.", true);
					else BuildEmpty(tree, "No Animator", "Create a clip to add an Animator to this entity.", true);
				} else {
					SyncSheet();
					if (m_CurvesMode) SyncCurves();
					m_Sheet.Build(tree, k_Root);
					Widget status = MakeLabel(k_Status, k_Root, palette.MutedText, 13);
					status.Width = 0;
					status.Height = 22;
					status.Padding = 4;
					std::string text = StatusText(status.Foreground, palette);
					tree.Add(status, text);
				}
				m_Syncing = false;
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (e.Id < k_AnimationFirst || e.Id >= k_Curves + Kit::CurveEditor::k_Range) return false;
				if (m_Transport.HandleEvent(document, e) || m_ClipBar.HandleEvent(document, e) || m_LoopBar.HandleEvent(document, e)
					|| m_Sheet.HandleEvent(document, e) || m_Curves.HandleEvent(document, e))
					return true;
				const bool commit = e.Type == UI::EventType::Submitted || e.Type == UI::EventType::Blur;
				if (commit && (e.Id == k_TimeField || e.Id == k_LengthField || e.Id == k_RateField)) {
					std::string_view text;
					float value = e.Id == k_TimeField ? m_Time : e.Id == k_LengthField ? m_Clip.Length : m_Clip.SampleRate;
					if (document.GetText(e.Id, text) && ParseFloat(text, value) && CanEdit()) {
						if (e.Id == k_TimeField) SetTime(std::max(value, 0.f));
						else if (e.Id == k_LengthField) SetLength(value);
						else SetSampleRate(value);
					}
					m_Host.Invalidate();
					return true;
				}
				if (e.Type == UI::EventType::Click && e.Id == k_Empty + 4) RequestNewClip();
				if (e.Type == UI::EventType::Click && e.Id == k_AddProperty) OpenAddPropertyMenu(document);
				return true;
			}

			// ---- commands ----

			bool RunCommand(std::string_view command) override {
				const auto arg = [&](std::string_view name) { return std::string(command.substr(name.size())); };
				// The shell's Delete shortcut asks first: keys win while the panel has the focus.
				if (command == "anim.delete") {
					if (!m_Focused || !CanEdit() || (m_Keys.Items().empty() && m_Events.empty())) return false;
					DeleteSelection();
					return true;
				}
				if (!command.starts_with("anim.")) return false;
				if (command.starts_with("anim.newclip ")) { CreateClip(arg("anim.newclip ")); return true; }
				if (command.starts_with("anim.clip ")) {
					const size_t index = size_t(std::atoi(arg("anim.clip ").c_str()));
					if (index < m_Choices.size()) m_ClipGuid = m_Choices[index].Guid;
					return true;
				}
				if (command.starts_with("anim.openclip ")) {
					CommitEdit();
					m_Recording = m_Playing = false;
					m_ClipGuid = m_OpenedClip = std::strtoull(arg("anim.openclip ").c_str(), nullptr, 10);
					ResolveTarget(m_Host.Context().GetEditedScene(), m_Host.Context().GetSelection());
					SyncWorkingClip();
					m_Host.Invalidate();
					return true;
				}
				if (command == "anim.preview") { SetTime(0.f); if (m_PreviewAllowed) TogglePlay(); return true; }
				if (command == "anim.event") { AddEvent(m_Time); return true; }
				if (command == "anim.addmenu") { OpenAddPropertyMenu(*m_Host.Context().GetDocument()); return true; }
				if (!CanEdit()) return command.starts_with("anim.");
				if (command.starts_with("anim.time ")) { SetTime(std::max(float(std::atof(arg("anim.time ").c_str())), 0.f)); return true; }
				if (command == "anim.play") { if (!m_Playing) TogglePlay(); return true; }
				if (command == "anim.pause") { m_Playing = false; return true; }
				if (command.starts_with("anim.record ")) { SetRecording(arg("anim.record ") != "off"); return true; }
				if (command.starts_with("anim.mode ")) { SetCurvesMode(arg("anim.mode ") == "curves"); return true; }
				if (command.starts_with("anim.addprop ")) { return AddPropertyByName(arg("anim.addprop ")); }
				if (command == "anim.key") { AddKeysAtTime(TracksForKeying()); return true; }
				if (command == "anim.selectall") {
					m_Keys.Clear(); m_Events.clear();
					for (size_t t = 0; t < m_Clip.Tracks.size(); ++t) {
						const AnimationTrack& track = m_Clip.Tracks[t];
						const size_t count = track.IsDiscrete() ? track.DiscreteKeys.size() : track.Curve.Keys.size();
						for (size_t k = 0; k < count; ++k) m_Keys.Add({ int(t), int(k) });
					}
					return true;
				}
				if (command.starts_with("anim.selectkey ")) {
					int track = -1, key = -1;
					if (std::sscanf(arg("anim.selectkey ").c_str(), "%d %d", &track, &key) == 2) m_Keys.Select({ track, key }, true);
					return true;
				}
				if (command.starts_with("anim.selecttrack ")) {
					const int track = std::atoi(arg("anim.selecttrack ").c_str());
					m_SelectedTracks.clear();
					if (track >= 0 && track < int(m_Clip.Tracks.size())) m_SelectedTracks.push_back(track);
					m_FrameCurves = m_CurvesMode;
					return true;
				}
				if (command.starts_with("anim.move ")) { MoveSelectedKeys(float(std::atof(arg("anim.move ").c_str()))); return true; }
				if (command == "anim.deletekeys") { DeleteSelection(); return true; }
				if (command.starts_with("anim.length ")) { SetLength(float(std::atof(arg("anim.length ").c_str()))); return true; }
				if (command.starts_with("anim.samples ")) { SetSampleRate(float(std::atof(arg("anim.samples ").c_str()))); return true; }
				if (command.starts_with("anim.loop ")) { SetLoop(arg("anim.loop ") != "off"); return true; }
				if (command.starts_with("anim.interp ")) {
					const std::string kind = arg("anim.interp ");
					SetInterpolation(kind == "constant" ? KeyInterpolation::Step : kind == "linear" ? KeyInterpolation::Linear : KeyInterpolation::Bezier,
						kind == "smooth", kind == "flat");
					return true;
				}
				if (command == "anim.frame") { FrameAll(); return true; }
				if (command == "anim.keys") { LogKeyPositions(); return true; }
				return true;
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				for (int i = 0; i < int(m_Transport.Items.size()); ++i) parts.emplace_back("anim.transport" + std::to_string(i), m_Transport.ItemKey(i));
				parts.emplace_back("anim.clip", m_ClipBar.ItemKey(k_ClipChoice));
				parts.emplace_back("anim.dopesheet", m_ClipBar.ItemKey(k_DopesheetMode));
				parts.emplace_back("anim.curves", m_ClipBar.ItemKey(k_CurvesMode));
				parts.emplace_back("anim.time", k_TimeField);
				parts.emplace_back("anim.addproperty", k_AddProperty);
				parts.emplace_back("anim.createclip", k_Empty + 4);
				parts.emplace_back("anim.ruler", m_Sheet.RulerKey());
				parts.emplace_back("anim.lanes", m_Sheet.LanesKey());
				parts.emplace_back("anim.canvas", m_Curves.CanvasKey());
				for (int r = 0; r < int(m_Sheet.Rows.size()) && r < 64; ++r) parts.emplace_back("anim.row:" + m_Sheet.Rows[size_t(r)].Label, m_Sheet.LabelKey(r));
			}

		private:
			struct ClipChoice {
				uint64_t Guid = 0;
				std::string Label;
			};
			// What the panel shows; a change rebuilds it.
			struct Signature {
				const void* Clip = nullptr;
				uint64_t Guid = 0;
				EntityHandle Root = entt::null;
				float Time = -1;
				bool Playing = false, Recording = false, Preview = false, Curves = false;
				size_t Choices = 0, Errors = 0;
				bool Scene = false;
				bool operator==(const Signature&) const = default;
			};

			// ---- target and clip ----

			bool CanEdit() const { return m_ClipGuid != 0 && m_ClipLoaded; }
			float FrameStep() const { return 1.f / std::max(m_Clip.SampleRate, 1.f); }
			float SnapTime(float time) const { return m_Sheet.SnapTime(time); }

			// The Animator on the selection or its nearest ancestor; without one, the selection (to create a clip for).
			void ResolveTarget(Scene* scene, EntityHandle selected) {
				m_Root = entt::null;
				m_RootHasAnimator = false;
				m_Choices.clear();
				if (scene && scene->IsValid(selected)) {
					Entity entity = scene->GetEntity(selected);
					while (entity.IsValid()) {
						if (entity.HasComponent<AnimatorComponent>()) {
							m_Root = entity.GetHandle();
							m_RootHasAnimator = true;
							m_RootName = entity.GetName();
							break;
						}
						entity = entity.GetParent();
					}
					if (m_Root == entt::null) {
						m_Root = selected;
						m_RootName = scene->GetEntity(selected).GetName();
					}
				}
				if (m_RootHasAnimator) {
					const AnimatorComponent& animator = scene->GetRegistry().get<AnimatorComponent>(m_Root);
					auto add = [this](uint64_t guid, std::string label) {
						if (guid == 0) return;
						for (const ClipChoice& c : m_Choices) if (c.Guid == guid) return;
						m_Choices.push_back({ guid, std::move(label) });
					};
					if (animator.Controller != 0) {
						if (auto controller = AnimatorControllerLibrary::Get(animator.Controller)) {
							for (size_t layer = 0; layer < controller->GraphCount(); ++layer) {
								for (const auto& state : controller->GetGraph(layer).States) {
									auto include = [&](uint64_t id) { if (id) add(id, ClipLabel(id) + "  (" + state.Name + ")"); };
									if (state.UsesBlendTree) for (const auto& motion : state.BlendTree.Motions) include(motion.Clip);
									else include(state.Clip);
								}
							}
						}
					} else add(animator.Clip, ClipLabel(animator.Clip));
				}
				const bool listed = std::any_of(m_Choices.begin(), m_Choices.end(), [this](const ClipChoice& c) { return c.Guid == m_ClipGuid; });
				if (!listed && m_OpenedClip && m_ClipGuid == m_OpenedClip)
					m_Choices.push_back({ m_OpenedClip, ClipLabel(m_OpenedClip) });
				else if (!listed) m_ClipGuid = m_Choices.empty() ? 0 : m_Choices.front().Guid;
				m_PreviewAllowed = m_RootHasAnimator && m_ClipGuid && (listed || m_ClipGuid != m_OpenedClip);
			}

			void SyncWorkingClip() {
				if (m_ClipGuid == 0) {
					m_ClipLoaded = false;
					m_LoadedGuid = 0;
					return;
				}
				std::shared_ptr<const AnimationClip> clip = AnimationClipLibrary::Get(m_ClipGuid);
				if (!clip) {
					m_ClipLoaded = false;
					return;
				}
				if (m_LoadedGuid != m_ClipGuid) {
					if (m_EditBefore) CommitEdit();
					m_Clip = *clip;
					m_LoadedPtr = clip;
					m_LoadedGuid = m_ClipGuid;
					m_ClipName = ClipLabel(m_ClipGuid);
					m_Keys.Clear(); m_Events.clear();
					m_SelectedTracks.clear();
					m_Time = std::clamp(m_Time, 0.f, std::max(m_Clip.Length, 0.f));
					m_FrameNext = true;
				} else if (clip != m_LoadedPtr && !m_EditBefore) {
					// Changed outside the panel: undo, redo or the file.
					m_Clip = *clip;
					m_LoadedPtr = clip;
					m_Keys.Clear(); m_Events.clear();
				}
				m_ClipLoaded = true;
			}

			// ---- edits: one undo step from BeginEdit to CommitEdit; LiveEdit shows a drag in the views without saving ----

			void BeginEdit(std::string label) {
				if (m_EditBefore) return;
				m_EditBefore = m_Clip;
				m_EditLabel = std::move(label);
			}

			void LiveEdit() {
				if (!CanEdit()) return;
				AnimationClipLibrary::Set(m_ClipGuid, m_Clip);
				m_LoadedPtr = AnimationClipLibrary::Get(m_ClipGuid);
				m_Host.Invalidate();
			}

			void CommitEdit() {
				m_RecordOpen = false;
				if (!m_EditBefore) return;
				AnimationClip before = std::move(*m_EditBefore);
				m_EditBefore.reset();
				if (!CanEdit()) return;
				if (before == m_Clip) { LiveEdit(); return; }
				if (!AnimationClipLibrary::Save(m_ClipGuid, m_Clip)) m_Host.ShowStatus("The clip could not be saved: " + AssetRegistry::ResolvePath(m_ClipGuid), StatusTone::Error);
				m_LoadedPtr = AnimationClipLibrary::Get(m_ClipGuid);
				m_Host.Context().Record(std::make_unique<ClipEditCommand>(m_ClipGuid, std::move(before), m_Clip, m_EditLabel + " in " + m_ClipName), false);
				m_Host.Invalidate();
			}

			template<typename Fn> void Edit(std::string label, Fn&& fn) {
				if (!CanEdit()) return;
				BeginEdit(std::move(label));
				fn();
				CommitEdit();
			}

			// ---- keys and tracks (as AnimationWindow.cpp) ----

			int FindOrAddTrack(const std::string& path, const std::string& component, const std::string& property) {
				for (size_t i = 0; i < m_Clip.Tracks.size(); ++i) {
					const AnimationTrack& t = m_Clip.Tracks[i];
					if (t.Path == path && t.Component == component && t.Property == property) return int(i);
				}
				AnimationTrack track;
				track.Path = path;
				track.Component = component;
				track.Property = property;
				m_Clip.Tracks.push_back(std::move(track));
				return int(m_Clip.Tracks.size()) - 1;
			}

			static void SetCurveKey(AnimationTrack& track, float time, float value, PropertyType type) {
				const size_t before = track.Curve.Keys.size();
				const KeyInterpolation interpolation = IsSteppedType(type) ? KeyInterpolation::Step
					: track.RotationMode == RotationInterpolation::Quaternion ? KeyInterpolation::Linear : KeyInterpolation::Bezier;
				const int index = track.Curve.SetKey(time, value, interpolation);
				if (track.Curve.Keys.size() != before && track.Curve.Keys[size_t(index)].Interpolation == KeyInterpolation::Bezier) track.Curve.SmoothTangents(index);
			}

			static void SetDiscreteKey(AnimationTrack& track, float time, const std::string& value) {
				const auto it = std::lower_bound(track.DiscreteKeys.begin(), track.DiscreteKeys.end(), time,
					[](const DiscreteKeyframe& key, float t) { return key.Time - t < -.0005f; });
				if (it != track.DiscreteKeys.end() && std::abs(it->Time - time) <= .0005f) { it->Value = value; return; }
				track.DiscreteKeys.insert(it, { time, value });
			}

			std::vector<int> TracksForKeying() const {
				std::vector<int> tracks = m_SelectedTracks;
				if (tracks.empty()) for (size_t i = 0; i < m_Clip.Tracks.size(); ++i) tracks.push_back(int(i));
				return tracks;
			}

			void AddKeysAtTime(const std::vector<int>& tracks, float keyTime = -1) {
				if (tracks.empty() || !CanEdit()) return;
				Edit("Add Key", [&] {
					const float time = SnapTime(keyTime < 0 ? m_Time : keyTime);
					std::vector<bool> handled(m_Clip.Tracks.size(), false);
					for (int index : tracks) {
						if (index < 0 || index >= int(m_Clip.Tracks.size()) || handled[size_t(index)]) continue;
						AnimationTrack& track = m_Clip.Tracks[size_t(index)];
						if (track.IsDiscrete()) { SetDiscreteKey(track, time, track.GetDiscreteValue(time)); continue; }
						const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName(track.Component);
						const PropertyDescriptor* descriptor = info ? AnimationTargetSet::FindDescriptor(*info, ParseAnimationProperty(track.Property).Base) : nullptr;
						const RotationProperty representation = descriptor ? descriptor->Metadata.Rotation : RotationProperty::None;
						if (track.RotationMode != RotationInterpolation::Quaternion && representation != RotationProperty::Quaternion) {
							SetCurveKey(track, time, track.Curve.Evaluate(time, track.RotationMode), PropertyType::Float);
							continue;
						}
						if (!descriptor) continue;
						// Quaternion channels are keyed together from the evaluated rotation.
						AnimationRotationBinding binding;
						binding.Mode = RotationInterpolation::Quaternion;
						std::array<int, 4> group{ -1, -1, -1, -1 };
						bool duplicate = false;
						for (size_t sibling = 0; sibling < m_Clip.Tracks.size(); ++sibling) {
							const AnimationTrack& other = m_Clip.Tracks[sibling];
							const auto path = ParseAnimationProperty(other.Property);
							if (other.Path != track.Path || other.Component != track.Component || AnimationTargetSet::FindDescriptor(*info, path.Base) != descriptor) continue;
							handled[sibling] = true;
							const int channel = std::max(path.Channel, 0);
							if (channel >= AnimationChannelCount(descriptor->Type) || binding.Tracks[size_t(channel)]) { duplicate = true; continue; }
							binding.Tracks[size_t(channel)] = &other;
							group[size_t(channel)] = int(sibling);
						}
						std::string error;
						if (duplicate || !ValidateAnimationRotation(binding, representation, descriptor->Type, error)) continue;
						PropertyValue base;
						base.Type = descriptor->Type;
						const PropertyValue pose = EvaluateAnimationRotation(binding, representation, base, time);
						const auto& keys = binding.Tracks[0]->Curve.Keys;
						const auto next = std::upper_bound(keys.begin(), keys.end(), time, [](float t, const Keyframe& key) { return t < key.Time; });
						const KeyInterpolation interpolation = (next == keys.begin() ? keys.front() : *(next - 1)).Interpolation;
						for (int channel = 0; channel < AnimationChannelCount(descriptor->Type); ++channel)
							m_Clip.Tracks[size_t(group[size_t(channel)])].Curve.SetKey(time, ReadAnimationChannel(pose, channel), interpolation);
					}
				});
			}

			std::vector<int> m_Events;
			std::vector<float> m_EventOrigins;

			void SortEvents() {
				std::stable_sort(m_Clip.Events.begin(), m_Clip.Events.end(), [](const auto& a, const auto& b) { return a.Time < b.Time; });
				m_Events.clear();
			}

			void AddEvent(float time) {
				Edit("Add Event", [&] {
					auto& event = m_Clip.Events.emplace_back();
					event.Time = SnapTime(time);
					event.Function = "OnAnimationEvent";
					SortEvents();
				});
			}

			void EventMenu(int key, float x, float y) {
				std::vector<Kit::MenuItem> items;
				items.emplace_back("Add Event at Playhead", [this] { AddEvent(m_Time); });
				auto add = [&](int i, const AnimationEvent& event, auto& entries) {
					auto edit = [this, i, event, clip = m_LoadedPtr](bool function) {
						m_Host.AskText(function ? "Event Function" : "Event Argument", "Calls a public method on the Animator's scripts.",
							function ? event.Function : event.Argument, [this, i, function, clip](const std::string& value) {
								if (clip != m_LoadedPtr || size_t(i) >= m_Clip.Events.size()) return;
								Edit("Edit Event", [&] {
									auto& e = m_Clip.Events[size_t(i)];
									(function ? e.Function : e.Argument) = value;
								});
							});
					};
					entries.emplace_back("Function: " + event.Function, [edit] { edit(true); });
					entries.emplace_back("Argument: " + event.Argument, [edit] { edit(false); });
					entries.emplace_back("Move to Playhead", [this, i] {
						Edit("Move Event", [&] { m_Clip.Events[size_t(i)].Time = SnapTime(m_Time); SortEvents(); });
					});
					entries.emplace_back("Delete Event", [this, i] {
						Edit("Delete Event", [&] { m_Clip.Events.erase(m_Clip.Events.begin() + i); m_Events.clear(); });
					});
				};
				if (size_t(key) < m_Clip.Events.size()) add(key, m_Clip.Events[size_t(key)], items);
				else for (size_t i = 0; i < m_Clip.Events.size(); ++i) {
					const auto& event = m_Clip.Events[i];
					add(int(i), event, items.emplace_back(Format("%.3f", event.Time) + "  " + event.Function).Items);
				}
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void DeleteSelection() {
				if (m_Keys.Items().empty() && m_Events.empty()) return;
				Edit("Delete Keys", [&] {
					std::sort(m_Events.rbegin(), m_Events.rend());
					for (int i : m_Events) if (size_t(i) < m_Clip.Events.size()) m_Clip.Events.erase(m_Clip.Events.begin() + i);
					m_Events.clear();
					m_Keys.DeleteFrom(m_Clip);
				});
			}

			void MoveSelectedKeys(float delta) {
				if (m_Keys.Items().empty()) return;
				Edit("Move Keys", [&] {
					for (const auto& ref : m_Keys.Items()) {
						AnimationTrack& t = m_Clip.Tracks[size_t(ref.Track)];
						float& time = t.IsDiscrete() ? t.DiscreteKeys[size_t(ref.Key)].Time : t.Curve.Keys[size_t(ref.Key)].Time;
						time = std::max(time + delta, 0.f);
					}
					m_Keys.SortAndRemap(m_Clip);
				});
			}

			void SetInterpolation(KeyInterpolation interpolation, bool smooth, bool flat) {
				Edit(smooth ? "Smooth Keys" : flat ? "Flatten Keys" : "Set Interpolation", [&] {
					for (const auto& ref : m_Keys.Items()) {
						AnimationTrack& track = m_Clip.Tracks[size_t(ref.Track)];
						if (track.IsDiscrete() || ref.Key >= int(track.Curve.Keys.size())) continue;
						Keyframe& key = track.Curve.Keys[size_t(ref.Key)];
						key.Interpolation = interpolation;
						if (smooth) track.Curve.SmoothTangents(ref.Key);
						if (flat) key.InTangent = key.OutTangent = 0;
					}
				});
			}

			void JumpToKey(int direction) {
				float best = direction > 0 ? std::numeric_limits<float>::max() : -std::numeric_limits<float>::max();
				bool found = false;
				auto consider = [&](float t) {
					if (direction > 0 ? (t > m_Time + .0005f && t < best) : (t < m_Time - .0005f && t > best)) { best = t; found = true; }
				};
				for (const AnimationTrack& track : m_Clip.Tracks) {
					for (const Keyframe& k : track.Curve.Keys) consider(k.Time);
					for (const DiscreteKeyframe& k : track.DiscreteKeys) consider(k.Time);
				}
				for (const AnimationEvent& e : m_Clip.Events) consider(e.Time);
				SetTime(found ? best : direction > 0 ? m_Clip.Length : 0.f);
			}

			// Changes made in record mode: the property's track (one a channel) gets a key at the playhead; a property animated
			// for the first time keeps its old value at the start of the clip.
			void ApplyRecordedChanges(std::vector<RecordedChange> changes) {
				if (changes.empty() || !CanEdit()) return;
				BeginEdit("Record Keys");
				const float time = SnapTime(m_Time);
				for (const RecordedChange& change : changes) {
					if (IsCurveAnimatable(change.Type)) {
						const int channels = AnimationChannelCount(change.Type);
						for (int c = 0; c < channels; ++c) {
							const std::string property = channels > 1 ? change.Property + "." + AnimationChannelSuffix(change.Type, c) : change.Property;
							const bool isNew = m_Clip.FindTrack(change.Path, change.Component, property) == nullptr;
							AnimationTrack& track = m_Clip.Tracks[size_t(FindOrAddTrack(change.Path, change.Component, property))];
							if (isNew && time > 0) SetCurveKey(track, 0, ReadAnimationChannel(change.Before, c), change.Type);
							SetCurveKey(track, time, ReadAnimationChannel(change.After, c), change.Type);
						}
					} else {
						const bool isNew = m_Clip.FindTrack(change.Path, change.Component, change.Property) == nullptr;
						AnimationTrack& track = m_Clip.Tracks[size_t(FindOrAddTrack(change.Path, change.Component, change.Property))];
						if (isNew && time > 0) SetDiscreteKey(track, 0, change.Before.ToString());
						SetDiscreteKey(track, time, change.After.ToString());
					}
				}
				if (time > m_Clip.Length) m_Clip.Length = time;
				if (PanelInput::GetMouse(MouseButton::Left)) {
					m_RecordOpen = true;
					LiveEdit();
				} else CommitEdit();
			}

			// Tracks for a property: one per channel of vectors and colors with a key at the start (and the end), or one
			// discrete track for assets, text and enums.
			void AddPropertyTracks(const std::string& path, const std::string& component, const std::string& property, PropertyType type,
				const PropertyValue& value) {
				Edit("Add Property", [&] {
					if (IsCurveAnimatable(type)) {
						const int channels = AnimationChannelCount(type);
						for (int c = 0; c < channels; ++c) {
							const std::string name = channels > 1 ? property + "." + AnimationChannelSuffix(type, c) : property;
							AnimationTrack& track = m_Clip.Tracks[size_t(FindOrAddTrack(path, component, name))];
							const float v = ReadAnimationChannel(value, c);
							SetCurveKey(track, 0, v, type);
							if (m_Clip.Length > 0) SetCurveKey(track, m_Clip.Length, v, type);
						}
					} else {
						AnimationTrack& track = m_Clip.Tracks[size_t(FindOrAddTrack(path, component, property))];
						SetDiscreteKey(track, 0, value.ToString());
					}
				});
			}

			bool HasTrack(const std::string& path, const std::string& component, const std::string& property) const {
				for (const AnimationTrack& t : m_Clip.Tracks)
					if (t.Path == path && t.Component == component && ParseAnimationProperty(t.Property).Base == property) return true;
				return false;
			}

			// The add property menu: the Animator's entity and its children, their components, their animatable properties.
			void OpenAddPropertyMenu(Document& document) {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || !scene->IsValid(m_Root) || !CanEdit()) return;
				std::vector<Kit::MenuItem> items;
				std::map<std::string, size_t> entities;
				const ComponentInfo* lastInfo = nullptr;
				std::string lastPath = "\x1f";
				for (const AnimatableProperty& p : CollectAnimatableProperties(*scene, m_Root)) {
					if (!entities.contains(p.Path)) {
						entities[p.Path] = items.size();
						Kit::MenuItem& entity = items.emplace_back(p.Path.empty() ? m_RootName : p.Path);
						entity.Glyph = EditorIcons::Get("entity", 16, Kit::Icons::Cube);
					}
					Kit::MenuItem& entity = items[entities[p.Path]];
					if (p.Info != lastInfo || p.Path != lastPath) {
						Kit::MenuItem& component = entity.Add(Kit::MenuItem(EditorScriptDiscovery::TypeDisplayName(p.Info->displayName)));
						component.Glyph = EditorIcons::Get(ComponentGlyph(ComponentIconName(*p.Info)), 16);
						lastInfo = p.Info;
						lastPath = p.Path;
					}
					const std::string display = p.Descriptor->DisplayName.empty() ? p.Descriptor->Name : p.Descriptor->DisplayName;
					const EntityHandle target = p.EntityId;
					const std::string path = p.Path, component = p.Info->serializedName, property = p.Descriptor->Name;
					const PropertyDescriptor* descriptor = p.Descriptor;
					Kit::MenuItem& item = entity.Items.back().Add(Kit::MenuItem(display, [this, scene, target, path, component, property, descriptor] {
						if (!scene->IsValid(target)) return;
						AddPropertyTracks(path, component, property, descriptor->Type, descriptor->Get(scene->GetEntity(target)));
					}));
					item.Enabled = !HasTrack(p.Path, p.Info->serializedName, p.Descriptor->Name);
				}
				auto scripts = [&](auto&& recurse, Entity target, const std::string& path) -> void {
					for (const auto& field : AnimationScriptFields::CollectScriptFields(*scene, target.GetHandle())) {
						if (!entities.contains(path)) {
							entities[path] = items.size();
							items.emplace_back(path.empty() ? m_RootName : path);
						}
						auto& entry = items[entities[path]];
						const auto label = field.Class + " (script)";
						auto& group = entry.Add(Kit::MenuItem(label + " / " + field.Name, [this, field, path] {
							auto value = PropertyValue::FromString(field.Type, field.Value);
							value.Type = field.Type;
							AddPropertyTracks(path, field.Class, field.Name, field.Type, value);
						}));
						group.Enabled = !HasTrack(path, field.Class, field.Name);
					}
					for (auto child : target.GetChildren()) {
						if (!scene->IsValid(child)) continue;
						auto entity = scene->GetEntity(child);
						recurse(recurse, entity, (path.empty() ? "" : path + "/") + entity.GetName());
					}
				};
				scripts(scripts, scene->GetEntity(m_Root), {});
				// One entity without children: its components are the menu.
				if (items.size() == 1) items = std::vector<Kit::MenuItem>(items.front().Items);
				if (items.empty()) items.emplace_back("No animatable properties").Enabled = false;
				Rect b;
				float x = 0, y = 0;
				if (document.GetBounds(k_AddProperty, b)) { x = b.X; y = b.Y + b.Height; }
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			// "Transform3D.Position" (or "Transform3D.Position Arm/Hand"): the add property menu's entry by name, for test hooks.
			bool AddPropertyByName(const std::string& text) {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || !scene->IsValid(m_Root)) return true;
				const size_t space = text.find(' ');
				const std::string name = text.substr(0, space), path = space == std::string::npos ? std::string() : text.substr(space + 1);
				const size_t dot = name.find('.');
				if (dot == std::string::npos) return true;
				for (const AnimatableProperty& p : CollectAnimatableProperties(*scene, m_Root)) {
					if (p.Path != path || p.Info->serializedName != name.substr(0, dot) || p.Descriptor->Name != name.substr(dot + 1)) continue;
					AddPropertyTracks(p.Path, p.Info->serializedName, p.Descriptor->Name, p.Descriptor->Type, p.Descriptor->Get(scene->GetEntity(p.EntityId)));
					return true;
				}
				m_Host.ShowStatus("No animatable property " + text, StatusTone::Warning);
				return true;
			}

			// ---- new clip ----

			void RequestNewClip() {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || !scene->IsValid(m_Root)) return;
				// Next to the clip being edited, so a character's clips stay together.
				m_NewClipRoot = m_Root;
				m_NewClipDialog.Open(AssetSaveDialog::UniquePath(NewClipFolder(), m_RootName.empty() ? std::string("New Clip") : m_RootName, k_AnimationClipExtension),
					"Animation Clip", k_AnimationClipExtension);
			}

			std::filesystem::path NewClipFolder() {
				const std::string current = m_ClipGuid ? AssetRegistry::ResolvePath(m_ClipGuid) : std::string();
				if (!current.empty()) return Path::FromUtf8(current).parent_path();
				const auto assets = Path::FromUtf8(m_Host.Context().GetPaths().Assets);
				std::error_code code;
				return std::filesystem::is_directory(assets / "Animations", code) ? assets / "Animations" : assets;
			}

			void CreateClip(std::string name) {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				if (!scene || !scene->IsValid(m_Root) || context.IsPlaying()) return;
				while (!name.empty() && name.back() == ' ') name.pop_back();
				if (name.size() > 5 && name.ends_with(k_AnimationClipExtension)) name.resize(name.size() - 5);
				if (name.empty() || name.find_first_of("/\\:*?\"<>|") != std::string::npos) { m_Host.ShowStatus("'" + name + "' is not a valid file name", StatusTone::Warning); return; }
				CreateClipAt(AssetSaveDialog::UniquePath(NewClipFolder(), name, k_AnimationClipExtension));
			}

			void CreateClipAt(const std::filesystem::path& file) {
				namespace fs = std::filesystem;
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				if (!scene || !scene->IsValid(m_Root) || context.IsPlaying()) return;
				const fs::path folder = file.parent_path();
				std::error_code code;
				const std::string fileUtf8 = Path::ToUtf8(file);
				if (!AnimationClipLibrary::SaveToFile(fileUtf8, AnimationClip{})) { m_Host.ShowStatus("Could not write " + fileUtf8, StatusTone::Error); return; }
				const uint64_t guid = AssetRegistry::ImportAssetPathIncremental(fileUtf8);
				if (guid == 0) { m_Host.ShowStatus("Could not import " + fileUtf8, StatusTone::Error); return; }
				AnimationClipLibrary::Invalidate(guid);
				const EntityHandle root = m_Root;
				const std::string rootName = m_RootName;
				// The Animator change is an undo step of the scene; the new file stays.
				context.RecordStructure("Create Clip " + Path::ToUtf8(file.stem()), { root }, [&] {
					Entity entity = scene->GetEntity(root);
					AnimatorComponent& animator = entity.GetOrAddComponent<AnimatorComponent>();
					auto addState = [&](AnimatorController& controller, uint64_t clip) {
						AnimatorState state;
						state.Name = ClipLabel(clip);
						for (int i = 1; controller.FindState(state.Name) >= 0; ++i) state.Name = ClipLabel(clip) + " " + std::to_string(i);
						state.Clip = clip;
						state.Position = { float(controller.States.size()) * 220.f, 0.f };
						controller.States.push_back(std::move(state));
					};
					if (animator.Controller != 0) {
						auto existing = AnimatorControllerLibrary::Get(animator.Controller);
						AnimatorController controller = existing ? *existing : AnimatorController{};
						// Overwriting a clip the controller already plays needs no second state.
						if (std::none_of(controller.States.begin(), controller.States.end(), [guid](const AnimatorState& state) { return state.Clip == guid; })) {
							addState(controller, guid);
							AnimatorControllerLibrary::Save(animator.Controller, controller);
						}
					} else if (animator.Clip == 0 || animator.Clip == guid) {
						animator.Clip = guid;
					} else {
						// A second clip needs a state machine to choose between them; it goes next to the new clip.
						fs::path controllerFile = folder / Path::FromUtf8((rootName.empty() ? std::string("New Controller") : rootName) + k_AnimatorControllerExtension);
						for (int i = 1; fs::exists(controllerFile, code); ++i)
							controllerFile = folder / Path::FromUtf8((rootName.empty() ? std::string("New Controller") : rootName) + " " + std::to_string(i) + k_AnimatorControllerExtension);
						AnimatorController controller;
						addState(controller, animator.Clip);
						addState(controller, guid);
						if (AnimatorControllerLibrary::SaveToFile(Path::ToUtf8(controllerFile), controller)) {
							animator.Controller = AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(controllerFile));
							animator.Clip = 0;
						}
					}
					animator.Runtime.Reset();
					return std::vector<EntityHandle>{ root };
				});
				m_ClipGuid = guid;
				m_Host.ShowStatus("Created " + Path::ToUtf8(file.filename()));
			}

			// ---- clip settings ----

			void SetTime(float time) {
				m_Time = std::max(time, 0.f);
				m_Playing = false;
				m_Host.Invalidate();
			}
			void TogglePlay() {
				if (!CanEdit()) return;
				if (!m_Playing && m_Time >= m_Clip.Length - 1e-4f) m_Time = 0;
				m_Playing = !m_Playing;
			}
			void SetRecording(bool on) { m_Recording = on && m_PreviewAllowed && !Application::GetIsPlaying(); }
			void SetLength(float length) { Edit("Clip Length", [&] { m_Clip.Length = std::clamp(length, 0.f, 3600.f); }); }
			void SetSampleRate(float rate) { Edit("Clip Samples", [&] { m_Clip.SampleRate = float(std::clamp(int(std::lround(rate)), 1, 240)); }); }
			void SetLoop(bool loop) { Edit("Clip Loop", [&] { m_Clip.Loop = loop; }); }
			void SetCurvesMode(bool curves) {
				if (m_CurvesMode == curves) return;
				m_CurvesMode = curves;
				if (curves) m_FrameCurves = true;
				m_Host.Invalidate();
			}
			void FrameAll() {
				m_Sheet.FrameAll(std::max({ m_Clip.Length, m_Clip.GetContentEndTime(), .1f }));
				if (m_CurvesMode) m_FrameCurves = true;
				m_Host.Invalidate();
			}

			// ---- toolbar ----

			void SetupToolbars() {
				for (Kit::Toolbar* bar : { &m_Transport, &m_ClipBar, &m_LoopBar }) {
					bar->Width = -1;
					bar->Height = 34;
					bar->ButtonSize = 26;
					bar->IconSize = 15;
					bar->FontSize = 13.5f;
				}
				auto add = [](Kit::Toolbar& bar, Kit::ToolKind kind, std::string text = {}, std::string tip = {}) -> Kit::ToolItem& {
					Kit::ToolItem& item = bar.Items.emplace_back();
					item.Type = kind;
					item.Text = std::move(text);
					item.Tooltip = std::move(tip);
					return item;
				};
				add(m_Transport, Kit::ToolKind::Toggle, {}, "Record: changes to the animated entity become keys");
				add(m_Transport, Kit::ToolKind::Button, {}, "Previous key (,)");
				add(m_Transport, Kit::ToolKind::Toggle, {}, "Play preview (Space)");
				add(m_Transport, Kit::ToolKind::Button, {}, "Next key (.)");
				add(m_ClipBar, Kit::ToolKind::Separator);
				add(m_ClipBar, Kit::ToolKind::Dropdown, "No clip", "Clip to edit");
				add(m_ClipBar, Kit::ToolKind::Separator);
				add(m_ClipBar, Kit::ToolKind::Toggle, "Dopesheet", "Keys of every track on the time ruler").Group = 1;
				add(m_ClipBar, Kit::ToolKind::Toggle, "Curves", "The value curves of the chosen tracks").Group = 1;
				add(m_ClipBar, Kit::ToolKind::Separator);
				add(m_LoopBar, Kit::ToolKind::Switch, "Loop", "Play the clip in a loop");
				m_Transport.Clicked = [this](int item) {
					if (item == k_PrevKey) JumpToKey(-1);
					else if (item == k_NextKey) JumpToKey(1);
				};
				m_Transport.Toggled = [this](int item, bool) {
					if (item == k_Record) SetRecording(!m_Recording);
					else if (item == k_Play) TogglePlay();
					m_Host.Invalidate();
				};
				m_ClipBar.Chosen = [this](int item, int choice) {
					if (item != k_ClipChoice) return;
					if (choice >= 0 && choice < int(m_Choices.size())) m_ClipGuid = m_Choices[size_t(choice)].Guid;
					else RequestNewClip();
					m_Host.Invalidate();
				};
				m_ClipBar.Toggled = [this](int item, bool) { SetCurvesMode(item == k_CurvesMode); };
				m_LoopBar.Toggled = [this](int, bool on) { SetLoop(on); };
			}

			void SyncToolbars() {
				const Kit::Palette& palette = m_Host.Palette();
				const bool editable = CanEdit();
				const bool canRecord = editable && m_PreviewAllowed && !Application::GetIsPlaying();
				Kit::ToolItem& record = m_Transport.Items[k_Record];
				record.Glyph = m_Recording ? k_RecordingIcon : k_RecordIcon;
				record.IconColor = canRecord ? palette.Error : Kit::Fade(palette.Error, 0x70);
				record.On = m_Recording;
				record.Enabled = canRecord;
				record.Tooltip = m_Recording ? "Recording: changes to the animated entity become keys" : "Record: changes to the animated entity become keys";
				Kit::ToolItem& prev = m_Transport.Items[k_PrevKey];
				prev.Glyph = EditorIcons::Get("arrow_left", 15, Kit::Icons::ChevronLeft);
				Kit::ToolItem& play = m_Transport.Items[k_Play];
				play.Glyph = m_Playing ? EditorIcons::Get("pause", 15, Kit::Icons::Pause) : EditorIcons::Get("play", 15, Kit::Icons::Play);
				play.On = m_Playing;
				play.Tooltip = m_Playing ? "Pause preview (Space)" : "Play preview (Space)";
				Kit::ToolItem& next = m_Transport.Items[k_NextKey];
				next.Glyph = EditorIcons::Get("arrow_right", 15, Kit::Icons::ChevronRight);
				prev.Enabled = play.Enabled = next.Enabled = editable;

				Kit::ToolItem& clip = m_ClipBar.Items[k_ClipChoice];
				clip.Text = m_ClipGuid ? ClipLabel(m_ClipGuid) : std::string("No clip");
				clip.Choices.clear();
				for (const ClipChoice& choice : m_Choices) clip.Choices += choice.Label + "\n";
				clip.Choices += "New Clip...";
				clip.Selected = 0;
				for (size_t i = 0; i < m_Choices.size(); ++i) if (m_Choices[i].Guid == m_ClipGuid) clip.Selected = int(i);
				clip.Enabled = m_Root != entt::null;
				m_ClipBar.Items[k_DopesheetMode].On = !m_CurvesMode;
				m_ClipBar.Items[k_CurvesMode].On = m_CurvesMode;
				m_ClipBar.Items[k_DopesheetMode].Enabled = m_ClipBar.Items[k_CurvesMode].Enabled = editable;
				m_LoopBar.Items[0].On = editable && m_Clip.Loop;
				m_LoopBar.Items[0].Enabled = editable;
			}

			Widget Field(Key id, float width, bool enabled, Key parent = k_Bar) const {
				const Kit::Palette& palette = m_Host.Palette();
				Widget field = MakeWidget(id, parent, Kind::TextField);
				field.Width = width;
				field.Height = 24;
				field.AlignY = .5f;
				field.FontSize = 13.5f;
				field.Padding = 6;
				field.Align = TextAlign::Center;
				field.Background = palette.FieldFill();
				field.Foreground = palette.Text;
				field.BorderWidth = palette.IsPill() ? -1.f : 1.f;
				field.BorderColor = palette.Line;
				field.Radius = palette.IsPill() ? 12 : 4;
				field.Input = InputType::Decimal;
				if (!enabled) field.Options |= Disabled;
				return field;
			}

			// A field keeps what is being typed into it across rebuilds.
			std::string FieldText(Key id, std::string value) const {
				std::string_view typed;
				const Document* document = m_Host.Context().GetDocument();
				if (document && document->FocusedField() == id && document->GetText(id, typed)) return std::string(typed);
				return value;
			}

			void BuildToolbar(WidgetTree& tree) {
				const Kit::Palette& palette = m_Host.Palette();
				const bool editable = CanEdit();
				SyncToolbars();
				Widget bar = MakeWidget(k_Bar, k_Root, Kind::Row);
				bar.Height = 34;
				bar.AlignY = .5f;
				bar.Gap = 4;
				bar.Options = ClipChildren;
				tree.Add(bar);
				// A narrow panel puts the clip's settings on a second row instead of cutting them off.
				const bool narrow = m_Width > 0 && m_Width < k_OneRow;
				const Key clip = narrow ? k_ClipRow : k_Bar;
				m_ClipBar.Items[0].Type = narrow ? Kit::ToolKind::Hidden : Kit::ToolKind::Separator;
				m_Transport.Build(tree, k_Bar);
				tree.Add(Field(k_TimeField, 70, editable), FieldText(k_TimeField, Format("%.2f s", m_Time)), "Time", "Playhead time in seconds");
				Widget frame = MakeLabel(k_FrameLabel, k_Bar, palette.MutedText, 13.5f);
				tree.Add(frame, "Frame " + std::to_string(int(std::lround(m_Time * std::max(m_Clip.SampleRate, 1.f)))));
				if (narrow) {
					tree.Add(MakeWidget(k_BarSpace, k_Bar, Kind::Spacer));
					m_LoopBar.Build(tree, k_Bar);
					bar.Id = k_ClipRow;
					tree.Add(bar);
				}
				m_ClipBar.Build(tree, clip);
				if (!narrow) tree.Add(MakeLabel(k_LengthLabel, k_Bar, palette.MutedText, 13.5f), "Length");
				tree.Add(Field(k_LengthField, 64, editable, clip), FieldText(k_LengthField, editable ? Format("%.2f s", m_Clip.Length) : std::string()), "Length",
					"Clip length in seconds");
				if (!narrow) tree.Add(MakeLabel(k_RateLabel, k_Bar, palette.MutedText, 13.5f), "Samples");
				tree.Add(Field(k_RateField, 44, editable, clip), FieldText(k_RateField, editable ? std::to_string(int(std::lround(m_Clip.SampleRate))) : std::string()),
					"Samples", "Frames per second of the key grid");
				if (!narrow) m_LoopBar.Build(tree, k_Bar);
			}

			void BuildEmpty(WidgetTree& tree, std::string_view title, std::string_view text, bool createButton) {
				const Kit::Palette& palette = m_Host.Palette();
				BuildEmptyState(tree, k_Empty, k_Root, palette, k_LayersIcon, title, text);
				if (createButton) {
					Widget button = MakeWidget(k_Empty + 4, k_Empty, Kind::Button);
					button.Width = 140;
					button.Height = 28;
					button.AlignX = .5f;
					button.FontSize = 14;
					button.Background = palette.Accent;
					button.Foreground = palette.OnAccent;
					button.Radius = palette.IsPill() ? 14 : 4;
					Kit::AddTip(tree, button, "Create Clip...", "Create an .anim clip for this entity", "Create Clip");
				}
			}

			std::string StatusText(uint32_t& color, const Kit::Palette& palette) const {
				if (!m_Errors.empty()) {
					color = palette.Warning;
					return std::to_string(m_Errors.size()) + (m_Errors.size() == 1 ? " track can't be applied" : " tracks can't be applied") + " - see the highlighted rows";
				}
				if (m_Recording) {
					color = palette.Error;
					return "Recording - changes below this Animator are keyed at the current time";
				}
				if (!m_PreviewAllowed) return "Preview needs the selected Animator to use this clip";
				if (m_Clip.Tracks.empty()) return "Add a property, or turn on Record and change the entity to create keys";
				return m_ClipName + "  -  " + std::to_string(m_Clip.Tracks.size()) + (m_Clip.Tracks.size() == 1 ? " track, " : " tracks, ")
					+ std::to_string(m_Clip.Events.size()) + (m_Clip.Events.size() == 1 ? " event" : " events");
			}

			// ---- dopesheet ----

			void SetupSheet() {
				m_Sheet.LabelWidth = 290;
				m_Sheet.RowHeight = 24;
				m_Sheet.RulerHeight = 28;
				m_Sheet.FontSize = 13.5f;
				m_Sheet.EmptyText = "No tracks: Add Property, or Record and change the entity";
				m_Sheet.Header = [this](WidgetTree& tree, Key parent) {
					const Kit::Palette& palette = m_Host.Palette();
					Widget button = MakeWidget(k_AddProperty, parent, Kind::Button);
					button.Height = 22;
					button.Width = 0;
					button.FontSize = 13.5f;
					button.Background = palette.Surface;
					button.Foreground = palette.Text;
					button.Radius = palette.IsPill() ? 11 : 4;
					if (!m_PreviewAllowed) button.Options |= Disabled;
					Kit::AddTip(tree, button, "Add Property...", m_PreviewAllowed ? "Animate a property of the Animator's entity or its children"
						: "Select the Animator that uses this clip to add properties", "Add Property");
				};
				m_Sheet.TimeChanged = [this](float time) { m_Time = time; m_Playing = false; };
				m_Sheet.SelectionChanged = [this] {
					m_Keys.Clear(); m_Events.clear();
					for (const Kit::KeyRef& ref : m_Sheet.Selection()) {
						const int track = TrackOfRow(ref.Row);
						if (track == -2) m_Events.push_back(ref.Key);
						if (track >= 0) m_Keys.Add({ track, ref.Key });
					}
				};
				m_Sheet.RowSelectionChanged = [this] {
					m_SelectedTracks.clear();
					for (int row : m_Sheet.SelectedRows()) if (const int track = TrackOfRow(row); track >= 0) m_SelectedTracks.push_back(track);
					if (m_CurvesMode) m_FrameCurves = true;
					m_Host.Invalidate();
				};
				m_Sheet.MoveBegan = [this] {
					BeginEdit("Move Keys");
					m_DragOrigins.clear();
					m_EventOrigins.clear();
					for (int i : m_Events) m_EventOrigins.push_back(m_Clip.Events[size_t(i)].Time);
					for (const auto& ref : m_Keys.Items()) {
						const AnimationTrack& t = m_Clip.Tracks[size_t(ref.Track)];
						m_DragOrigins.push_back(t.IsDiscrete() ? t.DiscreteKeys[size_t(ref.Key)].Time : t.Curve.Keys[size_t(ref.Key)].Time);
					}
				};
				m_Sheet.KeysMoved = [this](float delta) { MoveDraggedKeys(delta); LiveEdit(); };
				m_Sheet.MoveEnded = [this](float delta) {
					MoveDraggedKeys(delta);
					if (!m_Events.empty()) SortEvents();
					m_Keys.SortAndRemap(m_Clip);
					CommitEdit();
				};
				m_Sheet.KeyRequested = [this](int row, float time) { if (TrackOfRow(row) == -2) AddEvent(time); else if (const int track = TrackOfRow(row); track >= 0) AddKeysAtTime({ track }, time); };
				m_Sheet.KeyContextMenu = [this](int row, int key, float x, float y) { if (TrackOfRow(row) == -2) EventMenu(key, x, y); else OpenKeyMenu(x, y); };
				m_Sheet.RowContextMenu = [this](int row, float x, float y) { OpenRowMenu(row, x, y); };
			}

			void MoveDraggedKeys(float delta) {
				for (size_t j = 0; j < m_Events.size() && j < m_EventOrigins.size(); ++j)
					m_Clip.Events[size_t(m_Events[j])].Time = std::max(m_EventOrigins[j] + delta, 0.f);
				for (size_t i = 0; i < m_Keys.Items().size() && i < m_DragOrigins.size(); ++i) {
					const auto& ref = m_Keys.Items()[i];
					AnimationTrack& t = m_Clip.Tracks[size_t(ref.Track)];
					const float time = std::max(m_DragOrigins[i] + delta, 0.f);
					if (t.IsDiscrete()) t.DiscreteKeys[size_t(ref.Key)].Time = time;
					else t.Curve.Keys[size_t(ref.Key)].Time = time;
				}
			}

			int TrackOfRow(int row) const { return row >= 0 && row < int(m_RowTrack.size()) ? m_RowTrack[size_t(row)] : -1; }

			std::string TrackError(const AnimationTrack& track) const {
				const std::string prefix = (track.Path.empty() ? std::string() : track.Path + ": ") + track.Component + "." + track.Property + " - ";
				const std::string groupPrefix = (track.Path.empty() ? std::string() : track.Path + ": ") + track.Component + "."
					+ ParseAnimationProperty(track.Property).Base + " - ";
				for (const std::string& error : m_Errors) {
					if (error.starts_with(prefix)) return error.substr(prefix.size());
					if (error.starts_with(groupPrefix)) return error.substr(groupPrefix.size());
				}
				return {};
			}

			uint32_t ChannelColor(const std::string& property) const {
				const Kit::Palette& p = m_Host.Palette();
				switch (ParseAnimationProperty(property).Channel) {
				case 0: return p.AxisX;
				case 1: return p.AxisY;
				case 2: return p.AxisZ;
				case 3: return p.AxisW;
				default: return p.Accent;
				}
			}

			// Rows as the editor's: grouped by entity path and component, channels in x, y, z, w order.
			void SyncSheet() {
				std::vector<int> order(m_Clip.Tracks.size());
				for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
				std::stable_sort(order.begin(), order.end(), [this](int a, int b) {
					const AnimationTrack& ta = m_Clip.Tracks[size_t(a)];
					const AnimationTrack& tb = m_Clip.Tracks[size_t(b)];
					if (ta.Path != tb.Path) return ta.Path < tb.Path;
					if (ta.Component != tb.Component) return ta.Component < tb.Component;
					const AnimationPropertyPath pa = ParseAnimationProperty(ta.Property), pb = ParseAnimationProperty(tb.Property);
					if (pa.Base != pb.Base) return pa.Base < pb.Base;
					return pa.Channel < pb.Channel;
				});
				const ComponentRegistry& registry = SceneManager::GetComponentRegistryOrBuiltIn();
				m_Sheet.Rows.clear();
				m_RowTrack.clear();
				if (!m_CurvesMode) {
					auto& events = m_Sheet.Rows.emplace_back();
					events.Label = "Events";
					events.Tooltip = "Double-click to add an event or right-click a marker to edit its function and argument.";
					events.Discrete = true;
					events.Color = m_Host.Palette().Accent;
					for (const auto& event : m_Clip.Events) events.Keys.push_back(event.Time);
					events.Detail = std::to_string(events.Keys.size());
					m_RowTrack.push_back(-2);
				}
				std::vector<int> rowOfTrack(m_Clip.Tracks.size(), -1);
				std::string lastGroup;
				for (int index : order) {
					const AnimationTrack& track = m_Clip.Tracks[size_t(index)];
					const std::string group = track.Path + "\x1f" + track.Component;
					if (group != lastGroup || m_Sheet.Rows.empty()) {
						const ComponentInfo* info = registry.FindBySerializedName(track.Component);
						const std::string component = EditorScriptDiscovery::TypeDisplayName(info ? info->displayName : track.Component);
						const std::string entity = track.Path.empty() ? (m_RootName.empty() ? std::string("Root") : m_RootName) : track.Path;
						Kit::DopesheetRow& header = m_Sheet.Rows.emplace_back();
						header.Label = entity + " : " + component;
						header.Group = true;
						m_RowTrack.push_back(-1);
						lastGroup = group;
					}
					Kit::DopesheetRow& row = m_Sheet.Rows.emplace_back();
					row.Label = track.Property;
					row.Discrete = track.IsDiscrete();
					row.Color = track.IsDiscrete() ? m_Host.Palette().MutedText : ChannelColor(track.Property);
					if (track.IsDiscrete()) {
						for (const DiscreteKeyframe& k : track.DiscreteKeys) row.Keys.push_back(k.Time);
						row.Detail = track.GetDiscreteValue(m_Time);
						if (row.Detail.size() > 16) row.Detail = row.Detail.substr(0, 15) + "\xE2\x80\xA6";
					} else {
						for (const Keyframe& k : track.Curve.Keys) row.Keys.push_back(k.Time);
						row.Detail = Format("%.3f", track.Curve.Evaluate(m_Time, track.RotationMode));
					}
					const std::string error = TrackError(track);
					row.Warning = !error.empty();
					row.Tooltip = error;
					row.Tag = uint64_t(index);
					rowOfTrack[size_t(index)] = int(m_Sheet.Rows.size()) - 1;
					m_RowTrack.push_back(index);
				}
				std::vector<Kit::KeyRef> keys;
				if (!m_CurvesMode) for (int i : m_Events) if (size_t(i) < m_Clip.Events.size()) keys.push_back({ 0, i });
				for (const auto& ref : m_Keys.Items())
					if (ref.Track >= 0 && ref.Track < int(rowOfTrack.size()) && rowOfTrack[size_t(ref.Track)] >= 0) keys.push_back({ rowOfTrack[size_t(ref.Track)], ref.Key });
				m_Sheet.SetSelection(std::move(keys));
				std::vector<int> rows;
				for (int track : m_SelectedTracks) if (track >= 0 && track < int(rowOfTrack.size()) && rowOfTrack[size_t(track)] >= 0) rows.push_back(rowOfTrack[size_t(track)]);
				m_Sheet.SetSelectedRows(std::move(rows));
				m_Sheet.Time = m_Time;
				m_Sheet.Length = m_Clip.Length;
				m_Sheet.SampleRate = std::max(m_Clip.SampleRate, 1.f);
				m_Sheet.Lanes = m_CurvesMode ? std::function<void(WidgetTree&, Key)>([this](WidgetTree& tree, Key parent) { m_Curves.Build(tree, parent); })
					: std::function<void(WidgetTree&, Key)>();
			}

			// ---- curves ----

			void SetupCurves() {
				m_Curves.EmptyText = "No curves: add a numeric property";
				m_Curves.Sampler = [this](int curve, float time) {
					const int track = curve >= 0 && curve < int(m_CurveTracks.size()) ? m_CurveTracks[size_t(curve)] : -1;
					if (track < 0 || track >= int(m_Clip.Tracks.size())) return 0.f;
					const AnimationTrack& t = m_Clip.Tracks[size_t(track)];
					return t.Curve.Evaluate(time, t.RotationMode);
				};
				m_Curves.EditBegan = [this] { BeginEdit("Edit Curve"); };
				m_Curves.Edited = [this] { CopyCurvesBack(); LiveEdit(); };
				m_Curves.EditEnded = [this] {
					CopyCurvesBack();
					CurveSelectionToKeys();
					CommitEdit();
				};
				m_Curves.SelectionChanged = [this] { CurveSelectionToKeys(); };
				m_Curves.TimeChanged = [this](float time) { m_Time = time; m_Playing = false; };
				m_Curves.KeyContextMenu = [this](int, int, float x, float y) { OpenKeyMenu(x, y); };
			}

			void CopyCurvesBack() {
				for (size_t c = 0; c < m_Curves.Curves.size() && c < m_CurveTracks.size(); ++c) {
					const int track = m_CurveTracks[c];
					if (track < 0 || track >= int(m_Clip.Tracks.size())) continue;
					auto& keys = m_Clip.Tracks[size_t(track)].Curve.Keys;
					const auto& edited = m_Curves.Curves[c].Keys;
					keys.resize(edited.size());
					for (size_t k = 0; k < edited.size(); ++k) {
						keys[k].Time = edited[k].Time;
						keys[k].Value = edited[k].Value;
						keys[k].InTangent = edited[k].InTangent;
						keys[k].OutTangent = edited[k].OutTangent;
						keys[k].Interpolation = FromKit(edited[k].Interpolation);
					}
				}
			}

			void CurveSelectionToKeys() {
				m_Keys.Clear(); m_Events.clear();
				for (const Kit::KeyRef& ref : m_Curves.Selection())
					if (ref.Row >= 0 && ref.Row < int(m_CurveTracks.size())) m_Keys.Add({ m_CurveTracks[size_t(ref.Row)], ref.Key });
			}

			// The numeric tracks, only the chosen ones when tracks are chosen; the time axis follows the dopesheet's ruler.
			void SyncCurves() {
				m_Curves.Curves.clear();
				m_CurveTracks.clear();
				std::vector<int> curveOfTrack(m_Clip.Tracks.size(), -1);
				for (size_t i = 0; i < m_Clip.Tracks.size(); ++i) {
					const AnimationTrack& track = m_Clip.Tracks[i];
					if (track.IsDiscrete()) continue;
					if (!m_SelectedTracks.empty() && std::find(m_SelectedTracks.begin(), m_SelectedTracks.end(), int(i)) == m_SelectedTracks.end()) continue;
					Kit::CurveTrack& curve = m_Curves.Curves.emplace_back();
					curve.Label = track.Property;
					curve.Color = ChannelColor(track.Property);
					curve.Tag = i;
					for (const Keyframe& k : track.Curve.Keys) curve.Keys.push_back({ k.Time, k.Value, k.InTangent, k.OutTangent, ToKit(k.Interpolation) });
					curveOfTrack[i] = int(m_CurveTracks.size());
					m_CurveTracks.push_back(int(i));
				}
				std::vector<Kit::KeyRef> keys;
				for (const auto& ref : m_Keys.Items())
					if (ref.Track >= 0 && ref.Track < int(curveOfTrack.size()) && curveOfTrack[size_t(ref.Track)] >= 0) keys.push_back({ curveOfTrack[size_t(ref.Track)], ref.Key });
				m_Curves.SetSelection(std::move(keys));
				m_Curves.EmptyText = m_Clip.Tracks.empty() ? "No curves yet" : "No numeric tracks among the chosen ones";
				m_Curves.Time = m_Time;
				m_Curves.Length = m_Clip.Length;
				m_Curves.SnapStep = FrameStep();
				m_Curves.ViewStart = m_Sheet.ViewStart;
				m_Curves.PixelsPerSecond = m_Sheet.PixelsPerSecond;
				if (m_FrameCurves) {
					m_FrameCurves = false;
					m_Curves.FrameAll(true);
					m_Curves.ViewStart = m_Sheet.ViewStart;
					m_Curves.PixelsPerSecond = m_Sheet.PixelsPerSecond;
				}
			}

			// ---- menus ----

			void OpenKeyMenu(float x, float y) {
				std::vector<Kit::MenuItem> items;
				const size_t count = m_Keys.Items().size();
				items.emplace_back(count == 1 ? std::string("1 key") : std::to_string(count) + " keys").Enabled = false;
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Smooth", [this] { SetInterpolation(KeyInterpolation::Bezier, true, false); });
				items.emplace_back("Flat", [this] { SetInterpolation(KeyInterpolation::Bezier, false, true); });
				items.emplace_back("Linear", [this] { SetInterpolation(KeyInterpolation::Linear, false, false); });
				items.emplace_back("Constant", [this] { SetInterpolation(KeyInterpolation::Step, false, false); });
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Delete Keys", [this] { DeleteSelection(); }, "Delete").Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void OpenRowMenu(int row, float x, float y) {
				if (row < 0 || row >= int(m_Sheet.Rows.size())) return;
				std::vector<Kit::MenuItem> items;
				const int index = TrackOfRow(row);
				if (index >= 0) {
					items.emplace_back("Set Value at Playhead...", [this, index] {
						const auto& track = m_Clip.Tracks[size_t(index)];
						auto value = track.IsDiscrete() ? track.GetDiscreteValue(m_Time) : Format("%.7g", track.Curve.Evaluate(m_Time, track.RotationMode));
						m_Host.AskText("Set Key Value", track.Property, value, [this, index, clip = m_LoadedPtr, time = SnapTime(m_Time)](const std::string& text) {
							if (m_LoadedPtr != clip || size_t(index) >= m_Clip.Tracks.size()) return;
							auto& t = m_Clip.Tracks[size_t(index)];
							float v = t.IsDiscrete() ? 0.f : float(t.Curve.Evaluate(time, t.RotationMode));
							if (!t.IsDiscrete() && !ParseFloat(text, v)) { m_Host.ShowStatus("Expected a number", StatusTone::Warning); return; }
							Edit("Set Key Value", [&] {
								if (t.IsDiscrete()) SetDiscreteKey(t, time, text);
								else SetCurveKey(t, time, v, PropertyType::Float);
							});
						});
					});
				}
				if (index == -2) { EventMenu(-1, x, y); return; }
				if (index < 0) {
					// A group: every track of the entity and component.
					std::string path, component;
					if (row + 1 < int(m_RowTrack.size()) && TrackOfRow(row + 1) >= 0) {
						const AnimationTrack& first = m_Clip.Tracks[size_t(TrackOfRow(row + 1))];
						path = first.Path;
						component = first.Component;
					}
					items.emplace_back("Remove Tracks", [this, path, component] {
						Edit("Remove Tracks", [&] {
							std::erase_if(m_Clip.Tracks, [&](const AnimationTrack& t) { return t.Path == path && t.Component == component; });
							m_Keys.Clear(); m_Events.clear();
							m_SelectedTracks.clear();
						});
					}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				} else {
					const AnimationTrack& track = m_Clip.Tracks[size_t(index)];
					items.emplace_back("Add Key", [this, index] { AddKeysAtTime({ index }); }, "K");
					const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName(track.Component);
					const PropertyDescriptor* descriptor = info ? AnimationTargetSet::FindDescriptor(*info, ParseAnimationProperty(track.Property).Base) : nullptr;
					if (!track.IsDiscrete() && descriptor && descriptor->Metadata.Rotation != RotationProperty::None) {
						Kit::MenuItem& modes = items.emplace_back("Rotation Mode");
						const char* labels[] = { "Euler Multi-turn", "Shortest Angle", "Quaternion" };
						const bool quaternionProperty = descriptor->Metadata.Rotation == RotationProperty::Quaternion;
						for (int mode = 0; mode < 3; ++mode) {
							const auto interpolation = RotationInterpolation(mode);
							Kit::MenuItem& item = modes.Add(Kit::MenuItem(labels[mode], [this, index, info, descriptor, interpolation] {
								Edit("Rotation Mode", [&] {
									const AnimationTrack& chosen = m_Clip.Tracks[size_t(index)];
									const std::string path = chosen.Path, component = chosen.Component;
									for (AnimationTrack& sibling : m_Clip.Tracks)
										if (sibling.Path == path && sibling.Component == component
											&& AnimationTargetSet::FindDescriptor(*info, ParseAnimationProperty(sibling.Property).Base) == descriptor)
											sibling.RotationMode = interpolation;
								});
							}));
							item.Checked = quaternionProperty ? interpolation == RotationInterpolation::Quaternion : track.RotationMode == interpolation;
							item.Enabled = !quaternionProperty || mode == 2;
						}
					}
					items.push_back(Kit::MenuItem::Sep());
					items.emplace_back("Remove Track", [this, index] {
						Edit("Remove Track", [&] {
							m_Clip.Tracks.erase(m_Clip.Tracks.begin() + index);
							m_Keys.Clear(); m_Events.clear();
							m_SelectedTracks.clear();
						});
					}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				}
				m_Host.OpenContextMenu(std::move(items), x, y);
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
				if (!CanEdit()) { m_Panning = false; return; }
				Rect canvas;
				const bool overCurves = m_CurvesMode && pointer && document.GetBounds(m_Curves.CanvasKey(), canvas) && canvas.Contains(px, py);
				const bool overTimeline = pointer && m_Sheet.OverTimeline(document, px, py);
				Rect ruler;
				const bool overRuler = pointer && document.GetBounds(m_Sheet.RulerKey(), ruler) && ruler.Contains(px, py);
				const bool ctrl = PanelInput::GetKey(KeyCode::LeftControl) || PanelInput::GetKey(KeyCode::RightControl);
				const bool shift = PanelInput::GetKey(KeyCode::LeftShift) || PanelInput::GetKey(KeyCode::RightShift);
				if (const float wheel = PanelInput::ScrollValue(); wheel != 0 && (overTimeline || overCurves)) {
					const float factor = std::pow(1.15f, wheel);
					if (overCurves && shift) m_Curves.ZoomAt(factor, px, py, true);
					else if (overCurves || overRuler || ctrl) m_Sheet.ZoomAt(factor, px);
					else if (shift) m_Sheet.Pan(wheel * 60);
				}
				if (PanelInput::GetMouseDown(MouseButton::Middle) && (overTimeline || overCurves)) m_Panning = true;
				if (m_Panning) {
					if (!PanelInput::GetMouse(MouseButton::Middle)) m_Panning = false;
					else if (dx != 0 || dy != 0) {
						m_Sheet.Pan(dx);
						if (m_CurvesMode) m_Curves.Pan(0, dy);
					}
				}
			}

			void LogKeyPositions() {
				Document& document = *m_Host.Context().GetDocument();
				const float scale = m_Host.Context().GetUIScale();
				const auto* window = Application::GetWindow();
				const float width = window ? float(window->GetWidth()) : 1, height = window ? float(window->GetHeight()) : 1;
				std::string out;
				char line[160];
				for (int r = 0; r < int(m_Sheet.Rows.size()); ++r)
					for (int k = 0; k < int(m_Sheet.Rows[size_t(r)].Keys.size()); ++k) {
						float x = 0, y = 0;
						if (m_CurvesMode || !m_Sheet.KeyPosition(document, r, k, x, y)) continue;
						std::snprintf(line, sizeof line, "key track %d key %d %.4f %.4f\n", TrackOfRow(r), k, x * scale / width, y * scale / height);
						out += line;
					}
				for (int c = 0; c < int(m_Curves.Curves.size()) && m_CurvesMode; ++c)
					for (int k = 0; k < int(m_Curves.Curves[size_t(c)].Keys.size()); ++k) {
						float x = 0, y = 0;
						if (!m_Curves.KeyPosition(document, c, k, x, y)) continue;
						std::snprintf(line, sizeof line, "curve track %d key %d %.4f %.4f\n", m_CurveTracks[size_t(c)], k, x * scale / width, y * scale / height);
						out += line;
					}
				for (int side : { -1, 1 }) {
					float x = 0, y = 0;
					if (!m_CurvesMode || !m_Curves.HandlePosition(document, side, x, y)) continue;
					std::snprintf(line, sizeof line, "handle %s %.4f %.4f\n", side < 0 ? "in" : "out", x * scale / width, y * scale / height);
					out += line;
				}
				FNK_CORE_INFO_TAG("UIEditor", "anim keys\n{}", out);
			}

			Kit::Toolbar m_Transport, m_ClipBar, m_LoopBar;
			float m_Width = 0;
			Kit::Dopesheet m_Sheet;
			Kit::CurveEditor m_Curves;
			bool m_Syncing = false;

			EntityHandle m_Root = entt::null;
			std::string m_RootName;
			AssetSaveDialog m_NewClipDialog;
			EntityHandle m_NewClipRoot = entt::null;
			bool m_RootHasAnimator = false, m_PreviewAllowed = false;
			std::vector<ClipChoice> m_Choices;

			uint64_t m_OpenedClip = 0, m_ClipGuid = 0, m_LoadedGuid = 0;
			bool m_ClipLoaded = false;
			AnimationClip m_Clip;
			std::shared_ptr<const AnimationClip> m_LoadedPtr;
			std::string m_ClipName;
			std::vector<std::string> m_Errors;
			std::optional<AnimationClip> m_EditBefore;
			std::string m_EditLabel;

			// Dopesheet rows to tracks (-1 for group rows) and curves to tracks.
			std::vector<int> m_RowTrack, m_CurveTracks;
			AnimationKeySelection m_Keys;
			std::vector<int> m_SelectedTracks;
			std::vector<float> m_DragOrigins;

			float m_Time = 0;
			bool m_Playing = false, m_Recording = false, m_RecordOpen = false, m_CurvesMode = false;
			bool m_Focused = false, m_FrameNext = true, m_FrameCurves = false, m_Panning = false;
			Vec2 m_LastMouse{ 0, 0 };
			Signature m_Seen;
		};
	}

	std::unique_ptr<Panel> CreateAnimationPanel(ShellHost& host) { return std::make_unique<AnimationPanel>(host); }
}
