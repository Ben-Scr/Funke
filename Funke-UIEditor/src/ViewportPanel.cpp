// Editor View and Game View: a camera texture fitted to the panel. The Game View letterboxes to an aspect and can
// overlay stats and the newest log lines; the Editor View flies the editor camera (right drag orbits, middle drag
// pans, the wheel zooms, WASD moves while the right button is held, F frames the selection) and picks with a click.
// Its 2D mode looks at the XY plane through a Camera2D of the editor's own: right or middle drag pans, the wheel zooms
// around the pointer, clicks pick sprites, left drags select a rectangle and gizmos edit Transform2D entities.
#include "PanelInput.hpp"
#include "WidgetCanvasOverlay.hpp"
#include "Undo/InspectorEditCommand.hpp"
#include "Scene/SceneManager.hpp"
#include "Editor/ViewportGizmos2D.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/EditorTool.hpp"
#include "Editor/BrushCommand.hpp"
#include "SettingsWindow.hpp"
#include "Undo/EditorToolEditCommand.hpp"
#include <sstream>
#include "Serialization/Path.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Collections/AspectRatio.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Core/EngineModules.hpp"
#include "Localization/GameLocalization.hpp"
#include "Project/ProjectManager.hpp"
#include <map>
#include "Gui/AssetPreview3D.hpp"
#include "Editor/ColliderGizmos2D.hpp"
#include "Editor/BoundsResize.hpp"
#include "Panels.hpp"
#include "Preferences.hpp"
#include "SnapPopup.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Gui/UIDrawOrder.hpp"
#include "Editor/Viewport3D.hpp"
#include "Editor/ViewportPicking.hpp"
#include <chrono>

#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Audio/AudioManager.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#if FUNKE_WITH_2D
#include "Graphics/Renderer2D.hpp"
#endif
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Window.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/EntityPicker.hpp"
#include "Scene/EntityPicker3D.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Undo/TransformEditCommand.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Graphics/Gizmo.hpp"
#include "Undo/Transform3DEditCommand.hpp"
#include "EditorCommands.hpp"
#include "Gizmo.hpp"
#include "AssetPlacement.hpp"
#include "SpriteOutline.hpp"
#include "Components/Tags.hpp"
#include "Scene/Entity.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <unordered_set>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;

		class ViewportPanel final : public Panel {
		public:
			ViewportPanel(ShellHost& host, bool gameView)
				: Panel(host), m_Game(gameView), m_First(gameView ? k_GameViewFirst : k_EditorViewFirst), m_Toolbar(m_First + 1000), m_Options(m_First + 5200), m_Particles(m_First + 16000) {
				m_Toolbar.Changed = [this] { m_Host.Invalidate(); };
				m_Options.Changed = [this] { m_Host.Invalidate(); };
				for (Kit::Toolbar* bar : { &m_Toolbar, &m_Options }) {
					bar->Height = 36;
					bar->ButtonSize = 28;
					bar->IconSize = 16;
					bar->FontSize = 14;
				}
				if (m_Game) {
					const auto* project = ProjectManager::GetCurrentProject();
					AddItem(m_Toolbar, Kit::ToolKind::Dropdown, {}, {}, "Aspect of the game picture");
					AddItem(m_Toolbar, Kit::ToolKind::Switch, {}, "VSync", "Wait for the display's refresh").On = !project || project->GameViewVsync;
					Window::SetVsync(m_Toolbar.Items[1].On);
					SyncAspect();
					AddItem(m_Toolbar, Kit::ToolKind::Separator);
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, {}, "Stats", "Frame time and draw counts over the picture");
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, {}, "Logs", "The newest log lines over the picture");
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, {}, "Edit UI", "Select and drag widgets, resize from the corner or double-click to edit text");
					AddItem(m_Toolbar, Kit::ToolKind::Spacer);
					AddItem(m_Toolbar, Kit::ToolKind::Button, EditorIcons::Get("settings", 16, Kit::Icons::Gear), {}, "Game View settings");
				} else {
					// Floating pills over the Editor View: tools at the top left,
					// view options at the top right.
					for (Kit::Toolbar* bar : { &m_Toolbar, &m_Options }) {
						bar->Floating = true;
						bar->ShowGrip = true;
						bar->Width = -1;
						bar->Height = 34;
						bar->ButtonSize = 28;
						bar->Y = 8;
						bar->Radius = 6;
					}
					m_Toolbar.X = 8;
					m_Options.AlignX = 1;
					m_Options.X = -8;
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, EditorIcons::Get("pointer", 16, Kit::Icons::Target), {}, "Select (no gizmo) (Q)");
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, EditorIcons::Get("move", 16, Kit::Icons::Move), {}, "Move (translate) (W)");
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, EditorIcons::Get("rotation", 16, Kit::Icons::Rotate), {}, "Rotate (E)");
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, EditorIcons::Get("scale", 16, Kit::Icons::Scale), {}, "Scale (R)");
					AddItem(m_Toolbar, Kit::ToolKind::Toggle, EditorIcons::Get("bounding_box", 16, Kit::Icons::Rect), {},
						"Resize 2D bounds (T)");
					AddItem(m_Options, Kit::ToolKind::Button, {}, "3D", {});
					AddItem(m_Options, Kit::ToolKind::Dropdown, Kit::Icons::Cube, {},
						"Editor View draw mode (Default / Triangle wireframe / Mixed overlay)").Choices = "Default\nTriangle\nMixed";
					AddItem(m_Options, Kit::ToolKind::Button, EditorIcons::Get("render_controls", 16, Kit::Icons::Gear), {}, "Editor View rendering settings");
					AddItem(m_Options, Kit::ToolKind::Toggle, {}, "Gizmos", "Toggle gizmos in the Editor View").On = true;
					AddItem(m_Options, Kit::ToolKind::Toggle, EditorIcons::Get("post_processing", 16, Kit::Icons::Light), {},
						"Toggle post-processing in the Editor View").On = true;
					AddItem(m_Options, Kit::ToolKind::Toggle, EditorIcons::Get("grid", 16, Kit::Icons::Grid), {}, "Toggle grid snapping for entities dragged in the Editor View");
					AddItem(m_Options, Kit::ToolKind::Button, Kit::Icons::ChevronDown, {}, "Grid snapping settings");
					SyncToolItems();
					RestorePose();
					m_Options.Chosen = [this](int item, int choice) {
						if (item == k_OptDrawMode) SetDrawMode(static_cast<CameraTextures::DrawMode>(choice));
					};
					m_Options.Toggled = [this](int item, bool) {
						if (item == k_OptGizmos) m_ShowGizmos = !m_ShowGizmos;
						if (item == k_OptSnap) RunCommand("view.snap");
						if (item == k_OptPost) m_PostProcessing = !m_PostProcessing;
						SyncToolItems();
						m_Host.Invalidate();
					};
					m_Options.Clicked = [this](int item) {
						if (item == k_Opt3D) SetMode2D(!m_Host.Context().IsEditorView2D());
						if (item == k_OptRendering) OpenRenderingMenu();
						if (item == k_OptSnapMenu) OpenSnapMenu();
					};
				}
				if (!m_Game) {
					m_Particles.Floating = true;
					m_Particles.Width = -1;
					m_Particles.Height = 36;
					m_Particles.ButtonSize = 28;
					m_Particles.AlignX = 1;
					m_Particles.X = -12;
					m_Particles.Radius = 6;
					for (const char* label : { "Play", "Restart", "Stop" })
						AddItem(m_Particles, Kit::ToolKind::Button, {}, label, "Particle preview");
					m_Particles.Clicked = [this](int item) { ParticleControl(item); };
					m_Particles.Changed = [this] { m_Host.Invalidate(); };
				}
				m_Toolbar.Clicked = [this](int item) {
					if (m_Game) { OpenGameSettings(); return; }
					if (!m_Painting) return;
					if (item == k_BrushTexture) {
						SettingsWindows::AssetRequest request;
						request.Filter = AssetKind::Texture;
						request.Current = m_Brush.Texture;
						request.Valid = [this] { return m_Painting && BrushTool(); };
						request.Choose = [this](uint64_t id) { m_Brush.Texture = id; m_Host.Invalidate(); };
						SettingsWindows::OpenAssetPicker(std::move(request));
					}
					if (item == k_BrushTint) {
						std::ostringstream initial;
						auto c = m_Brush.Tint;
						initial << c.r << ' ' << c.g << ' ' << c.b << ' ' << c.a;
						m_Host.AskText("Brush Tint", "Red, green, blue and alpha from 0 to 1", initial.str(), [this](const std::string& value) {
							std::istringstream input(value);
							float r, g, b, a;
							if (!(input >> r >> g >> b >> a) || !(input >> std::ws).eof()
								|| std::min({ r, g, b, a }) < 0 || std::max({ r, g, b, a }) > 1) {
								m_Host.ShowStatus("Expected four color values from 0 to 1", StatusTone::Warning);
								return;
							}
							m_Brush.Tint = Color(r, g, b, a);
						});
					}
				};
				m_Toolbar.Chosen = [this](int item, int choice) {
					if (!m_Game && item == k_BrushMode) {
						m_Brush.Mode = EditorBrushMode(std::clamp(choice, 0, 2));
						m_Host.Invalidate();
					}
					if (!m_Game) return;
					ChooseAspect(choice);
				};
				m_Toolbar.Toggled = [this](int item, bool on) {
					if (!m_Game) {
						if (item == k_Brush) {
							EndBrush(nullptr);
							m_Painting = on;
						}
						else if (item == k_ToolSelect) SetSelectTool();
						else if (item <= k_ToolRect) SetTool(Gizmo::Tool(item - k_ToolMove));
						SyncToolItems();
						m_Host.Invalidate();
						return;
					}
					if (item == 1) { Window::SetVsync(on); SaveGameView(); }
					if (item == 3) m_Stats = on;
					if (item == 4) m_Logs = on;
					if (item == 5) { m_Host.WidgetEdit.Enabled = on; m_Host.WidgetEdit.Dragging = false; }
					m_Host.Invalidate();
				};
				if (!m_Game) {
					DevConsole::Register(BrushCommand::Name, BrushCommand::Usage, BrushCommand::Description,
						[this](const std::vector<std::string>& args) {
							auto result = BrushCommand::Run(args, m_Brush, m_Painting,
								[this](const std::vector<Vec2>& points) { return BrushStroke(points); });
							if (!m_Painting) EndBrush(nullptr);
							SyncToolItems();
							m_Host.Invalidate();
							return result;
						});
				}
			}

			~ViewportPanel() override {
				if (!m_Game) DevConsole::Unregister(BrushCommand::Name);
				if (m_PreviewTexture) TextureManager::DestroyRuntimeTexture(m_PreviewTexture);
			}

			void Build(WidgetTree& tree, Key content) override {
				m_Content = content;
				const Kit::Palette& palette = m_Host.Palette();
				EditorContext& context = m_Host.Context();
				Widget column = MakeWidget(Part(0), content, Kind::Column);
				column.Background = palette.PanelFill();
				tree.Add(column);
				if (m_Preview.IsOpen()) { BuildPreview(tree); return; }
				if (m_Game && Preferences::Get().GameViewToolbar[4]) BuildGameToolbar(tree);
				Widget frame = MakeWidget(Part(1), Part(0), Kind::Stack);
				frame.Background = palette.IsDark ? 0x07090dff : 0x2a2f38ff;
				frame.Options = ClipChildren;
				tree.Add(frame);
				const ViewTexture& view = m_Game ? context.GetGameView() : context.GetEditorView();
				if (!view.IsValid()) {
					Widget text = MakeLabel(Part(2), Part(1), palette.MutedText, 17);
					text.AlignX = .5f;
					tree.Add(text, m_Game ? "The scene has no enabled screen camera." : "The editor camera could not render.");
					if (m_Game) BuildOverlays(tree, view, 0, 0);
					return;
				}
				Widget image = MakeWidget(Part(3), Part(1), Kind::Image);
				image.Texture = view.Texture;
				image.Fit = ImageFit::Stretch;
				image.Options = PointerEvents;
				// Only the Editor View accepts scene drops from the Project panel.
				if (!m_Game) { image.Options |= DropTarget; image.DragGroup = k_AssetDragGroup; }
				const float ratio = m_Game ? m_Ratio : 0.f;
				if (ratio > 0 && m_FrameWidth > 1 && m_FrameHeight > 1) {
					const bool wide = m_FrameWidth / m_FrameHeight > ratio;
					image.Width = wide ? m_FrameHeight * ratio : m_FrameWidth;
					image.Height = wide ? m_FrameHeight : m_FrameWidth / ratio;
					image.AlignX = image.AlignY = .5f;
				}
				tree.Add(image, {}, m_Game ? "Game View" : "Editor View");
				if (!m_Game) {
					BuildGizmo(tree);
					if (m_Shown2D && m_Drag == Drag::Marquee) {
						Widget box = MakeWidget(Part(k_Marquee), Part(1), Kind::Box);
						box.X = m_Marquee.X;
						box.Y = m_Marquee.Y;
						box.Width = m_Marquee.Width;
						box.Height = m_Marquee.Height;
						box.Background = 0xffffff21;
						box.BorderColor = 0xffffffff;
						box.BorderWidth = 1;
						box.Radius = -1;
						box.Options = ExcludeSemantics;
						tree.Add(box);
					}
					// The tool and option pills float over the picture, as in the editor.
					BuildBrushItems();
					BuildEditorToolbars(tree, Part(1));
					if (m_Emitter != entt::null) {
						m_Particles.Items[0].Text = m_Emitting ? "Pause" : "Play";
						m_Particles.Y = std::max(52.f, m_FrameHeight - 48.f);
						m_Particles.Build(tree, Part(1));
					}
				} else {
					if (m_Host.WidgetEdit.Enabled && !context.IsPlaying()) m_WidgetOverlay.Build(tree, image, palette);
					BuildOverlays(tree, view, image.Width, image.Height);
				}
			}

			void OnSceneLoaded() override {
				if (m_Game) return;
				m_Emitter = m_MarginTarget = entt::null;
				m_Drag = Drag::None;
				m_Stroke = {};
				m_Painting = false;
				if (m_Preview.IsOpen()) ClosePreview();
				m_SnapPopup.Open = false;
				m_MovingBar = -1;
				m_GizmoStart.clear();
				m_GizmoHandle = Gizmo::Handle::None;
				ModeChanged();
			}

			void FinishEdits() override {
				EndMargin();
				EndBrush(nullptr);
				if (m_Drag != Drag::Gizmo) return;
				m_Drag = Drag::None;
				EndGizmoDrag();
			}

			void BuildPopup(WidgetTree& tree, Key overlay) override {
				if (!m_Game) m_SnapPopup.Build(tree, overlay, *m_Host.Context().GetDocument(), m_Host.Palette(), SnapEnabled());
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (e.Type == UI::EventType::ContextMenu && (m_Toolbar.Owns(e.Id) || (!m_Game && m_Options.Owns(e.Id)))) {
					if (m_Game) OpenGameSettings();
					else OpenEditorSettings(e.X, e.Y);
					return true;
				}
				if (!m_Game && m_SnapPopup.Handle(document, e, SnapEnabled())) {
					SyncToolItems();
					if (e.Type != UI::EventType::Edited && e.Type != UI::EventType::PointerMove) m_Host.Invalidate();
					return true;
				}
				if (!m_Game && m_Emitter != entt::null && m_Particles.HandleEvent(document, e)) return true;
				if (!m_Game && HandleToolbarGrip(document, e)) return true;
				if (!m_Game && e.Type == UI::EventType::Drop && m_Painting && e.Id == m_Toolbar.ItemKey(k_BrushTexture)) {
					const auto& path = m_Host.Context().GetDraggedAsset();
					const uint64_t id = path.empty() ? 0 : AssetRegistry::GetGUID(path);
					if (id && AssetRegistry::GetKind(id) == AssetKind::Texture) { m_Brush.Texture = id; m_Host.Invalidate(); }
					return true;
				}
				if (m_Toolbar.HandleEvent(document, e) || m_Options.HandleEvent(document, e)) return true;
				if (!m_Game && e.Id == Part(3) && e.Type == UI::EventType::Drop) { DropAsset(document, { e.X, e.Y }); return true; }
				return e.Id >= m_First && e.Id < m_First + 1000;
			}

			void HandleKeys(Document& document, const Kit::Keys& keys) override {
				if (m_Game || m_SnapPopup.Open || document.FocusedField() || !m_Host.IsPanelShown("EditorView")) return;
				if (m_Preview.IsOpen()) {
					if (keys.WasPressed(Kit::KeyCode::Escape)) ClosePreview();
					else if (keys.WasPressed(Kit::KeyCode::F)) m_Preview.Reframe();
					return;
				}
				if (!keys.Shift() && keys.WasPressed(Kit::KeyCode::F) && !keys.Ctrl()) Frame();
				// W E R pick the tool, unless the right button flies the camera with WASD QE.
				if (m_Drag != Drag::Orbit && !keys.Ctrl()) {
					if (keys.WasPressed(Kit::KeyCode::Q)) SetSelectTool();
					if (keys.WasPressed(Kit::KeyCode::W)) SetTool(Gizmo::Tool::Translate);
					if (keys.WasPressed(Kit::KeyCode::E)) SetTool(Gizmo::Tool::Rotate);
					if (keys.WasPressed(Kit::KeyCode::R)) SetTool(Gizmo::Tool::Scale);
					if (keys.WasPressed(Kit::KeyCode::T)) SetTool(Gizmo::Tool::Rect);
				}
			}

			// Keep the snackbar at the top center unless a toolbar occupies that space.
			void AfterRebuild() override {
				Document& document = *m_Host.Context().GetDocument();
				if (!m_Game) PlaceToolbars(document);
				Widget toast;
				if (!document.GetWidget(k_ToastKey, toast) || toast.Parent != m_Content) return;
				Rect box, panel;
				if (!document.GetBounds(k_ToastKey, box) || !document.GetBounds(Part(0), panel)) return;
				float top = 18;
				for (const Key bar : { m_Toolbar.First(), m_Options.First() }) {
					Rect tools;
					if (document.GetBounds(bar, tools) && tools.Y < panel.Y + top + box.Height && box.X < tools.X + tools.Width + 6 && box.X + box.Width + 6 > tools.X)
						top = std::max(top, tools.Y + tools.Height - panel.Y + 8);
				}
				if (top != toast.Y) document.SetGeometry(k_ToastKey, { 0, top, toast.Width, toast.Height });
			}

			void Update(Document& document, float dt) override {
				EditorContext& context = m_Host.Context();
				if (m_Game) SyncAspect();
				else if (m_Pick.Owner) ResolvePick(context);
				const auto texture = m_Game ? context.GetGameView().Texture : context.GetEditorView().Texture;
				if (m_ViewTexture != texture) {
					m_ViewTexture = texture;
					if (!m_Game) RestorePose();
					m_Host.Invalidate();
				}
				if (!m_Game) TickEmitter(context, dt);
				if (m_Preview.IsOpen() && context.IsPlaying()) ClosePreview();
				const bool shown = m_Host.IsPanelShown(m_Game ? "GameView" : "EditorView");
				context.SetViewShown(m_Game, shown && !m_Preview.IsOpen());
				if (!shown) {
					if (m_Game) m_Host.WidgetEdit.Dragging = false;
					EndMargin();
					EndBrush(nullptr);
					if (m_SnapPopup.Open) { m_SnapPopup.Open = false; m_Host.Invalidate(); }
					m_Drag = Drag::None;
					m_MovingBar = -1;
					return;
				}
				Rect frame;
				if (document.GetBounds(Part(1), frame)
					&& (std::abs(frame.Width - m_FrameWidth) > .5f || std::abs(frame.Height - m_FrameHeight) > .5f)) {
					m_FrameWidth = frame.Width;
					m_FrameHeight = frame.Height;
					if (!m_Game || m_Ratio > 0 || m_Stats || m_Logs) m_Host.Invalidate();
				}
				if (m_Preview.IsOpen()) {
					m_Toolbar.Update(document, dt);
					m_Options.Update(document, dt);
					UpdatePreview(document, dt);
					return;
				}
				context.FitViewToWidget(m_Game, Part(3));
				m_Clock += dt;
				if (m_Game) {
					m_WidgetOverlay.Update(m_Host, document, Part(3), dt, TopmostAt);
					UpdateOverlays(document, context);
					return;
				}
				if (m_Stroke.IsActive() && !BrushTool()) { EndBrush(nullptr); m_Host.Invalidate(); }
				UpdateEffects(context);
				m_Toolbar.Update(document, dt);
				m_Options.Update(document, dt);
				if (m_MovingBar >= 0) return;
				// Another editor or a hook may switch the mode under this panel.
				if (context.IsEditorView2D() != m_Shown2D) { m_Shown2D = context.IsEditorView2D(); ModeChanged(); }
				if (m_Shown2D) {
					if (Scene* scene = context.GetEditedScene()) TransformHierarchySystem::Propagate(*scene);
					UpdateGlide(dt);
					Apply2D();
				}
				// The document receives input after panel updates. Match this frame's button events to this frame's pointer.
				const Vec2 mouse = PanelInput::GetMousePosition();
				const Vec2 pointer = mouse / context.GetUIScale();
				if (!m_SnapPopup.Open) Navigate(document, dt, mouse, pointer);
				UpdateGizmo(document, pointer);
			}

			void Apply(const Kit::Palette& palette) override {
				m_Toolbar.Apply(palette);
				m_Options.Apply(palette);
				m_Particles.Apply(palette);
				if (!m_Game) {
					auto& draw = m_Options.Items[k_OptDrawMode];
					draw.ChoiceTextures.clear();
					for (const char* icon : { "view_shaded", "view_wireframe", "view_mixed" })
						draw.ChoiceTextures.push_back(EditorIcons::Get(icon, m_Options.IconSize).Texture);
					for (Kit::Toolbar* bar : { &m_Toolbar, &m_Options }) {
						bar->Background = 0x1e1e1effu;
						bar->ButtonColor = 0x252525ffu;
						bar->ActiveColor = 0x323232ffu;
						bar->TextColor = bar->HighlightColor = bar->MutedTextColor = 0xffffffffu;
					}
				}
			}

			bool QueryFlag(std::string_view name, bool& value) const override {
				if (m_Game) {
					if (name == "game.toolbar") value = Preferences::Get().GameViewToolbar[4];
					else if (name == "game.toolbar.default") value = Preferences::Get().GameViewToolbar == Preferences::Defaults().GameViewToolbar;
					else if (name == "game.stats") value = m_Stats;
					else if (name == "game.logs") value = m_Logs;
					else if (name == "game.editui") value = m_Host.WidgetEdit.Enabled;
					else if (name == "game.vsync") value = m_Toolbar.Items[1].On;
					else return false;
					return true;
				}
				if (name == "view.grid") value = GridOn();
				else if (name == "view.2d") value = m_Host.Context().IsEditorView2D();
				else if (name == "view.post") value = m_PostProcessing;
				else if (name == "view.gizmos") value = m_ShowGizmos;
				else if (name == "view.snap") value = GridSnap();
				else if (name == "view.local") value = m_Local;
				else return false;
				return true;
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				const std::string prefix = m_Game ? "game." : "editor.";
				parts.emplace_back(prefix + "image", Part(3));
				if (!m_Game) {
					m_SnapPopup.ListParts(parts);
					if (m_Emitter != entt::null) for (int i = 0; i < 3; ++i)
						parts.emplace_back("particles." + m_Particles.Items[i].Text, m_Particles.ItemKey(i));
					parts.emplace_back("editor.tools.grip", m_Toolbar.GripKey());
					parts.emplace_back("editor.options.grip", m_Options.GripKey());
				}
				if (!m_Game && m_Drag == Drag::Marquee) parts.emplace_back("editor.marquee", Part(k_Marquee));
				for (int i = 0; i < int(m_Toolbar.Items.size()); ++i) parts.emplace_back(prefix + "tool" + std::to_string(i), m_Toolbar.ItemKey(i));
				for (int i = 0; i < int(m_Options.Items.size()); ++i) parts.emplace_back(prefix + "option" + std::to_string(i), m_Options.ItemKey(i));
			}

			bool RunCommand(std::string_view command) override {
				if (m_Game) {
					if (command == "game.settings") OpenGameSettings();
					else if (command == "game.toolbar" || command == "game.toolbar.reset") {
						auto& bar = Preferences::Get().GameViewToolbar;
						if (command == "game.toolbar") bar[4] = !bar[4];
						else bar = Preferences::Defaults().GameViewToolbar;
						Preferences::Changed();
					}
					// "game.aspect <name>" picks an entry as the menu shows it, "game.aspect.add <name> <w>x<h>" adds one.
					else if (command.starts_with("game.aspect.add ")) AddCustomAspect(command.substr(16));
					else if (command.starts_with("game.aspect ")) {
						const auto name = command.substr(12);
						const auto found = std::find_if(m_Aspects.begin(), m_Aspects.end(), [&](const auto& choice) { return choice.Name == name || choice.Key == name; });
						if (found == m_Aspects.end()) return false;
						ChooseAspect(int(found - m_Aspects.begin()));
					}
					else if (command == "game.stats") m_Stats = !m_Stats;
					else if (command == "game.logs") m_Logs = !m_Logs;
					else if (command == "game.editui") {
						if (m_Host.Context().IsPlaying()) return false;
						m_Host.WidgetEdit.Enabled = !m_Host.WidgetEdit.Enabled;
						m_Host.WidgetEdit.Dragging = false;
					}
					else if (command == "game.vsync") { m_Toolbar.Items[1].On = !m_Toolbar.Items[1].On; Window::SetVsync(m_Toolbar.Items[1].On); SaveGameView(); }
					else return false;
					m_Toolbar.Items[3].On = m_Stats;
					m_Toolbar.Items[4].On = m_Logs;
					m_Host.Invalidate();
					return true;
				}
				if (command.starts_with("view.pick ")) {
					std::istringstream input(std::string(command.substr(10)));
					float x, y;
					std::string extra;
					Rect image;
					auto& context = m_Host.Context();
					if (!(input >> x >> y) || input >> extra || !(x >= 0 && x <= 1 && y >= 0 && y <= 1)
						|| context.IsEditorView2D() || m_Shown2D || !context.GetEditorView().Owner
						|| !m_Host.IsPanelShown("EditorView") || !context.GetDocument()->GetBounds(Part(3), image)
						|| image.Width < 1 || image.Height < 1) return false;
					Pick(image.X + x * image.Width, image.Y + y * image.Height, image);
					return true;
				}
				if (command.starts_with("view.preview ")) {
					FinishEdits();
					m_SnapPopup.Open = false;
					m_Preview.Open(std::string(command.substr(13)));
					const auto& path = m_Preview.PathName();
					m_Host.Preview = { path, Path::ToUtf8(Path::FromUtf8(path).stem()), m_Preview.IsMaterial() };
					m_Host.Context().SelectAsset(path);
					m_PreviewOrbit = m_PreviewPan = false;
					m_Painting = false;
					SyncToolItems();
					m_PreviewStatus = "Loading...";
					m_Host.Invalidate();
					return true;
				}
				if (command == "view.back" && m_Preview.IsOpen()) { ClosePreview(); return true; }
				if (command == "view.settings") { OpenEditorSettings(240, 100); return true; }
				if (command == "view.toolbar.reset") {
					m_MovingBar = -1;
					auto& prefs = Preferences::Get();
					prefs.EditorViewToolbar = Preferences::Defaults().EditorViewToolbar;
					prefs.Tools = Preferences::Defaults().Tools;
					prefs.ViewOptions = Preferences::Defaults().ViewOptions;
					Preferences::Changed();
					m_Host.Invalidate();
					return true;
				}
				if (command == "view.grid") {
					// Per mode, in the View2D / View3D settings.
					auto& grid = ViewSettings().ShowGrid;
					grid = !grid;
					Preferences::Changed();
					m_Host.Invalidate();
					return true;
				}
				if (command == "view.mode 2d" || command == "view.mode 3d" || command == "view.mode toggle") {
					SetMode2D(command == "view.mode toggle" ? !m_Host.Context().IsEditorView2D() : command == "view.mode 2d");
					return true;
				}
				if (command == "view.pose") { LogPose(); return true; }
				if (command == "view.post" || command == "view.gizmos" || command == "view.snap" || command == "view.local") {
					bool& flag = command == "view.post" ? m_PostProcessing : command == "view.gizmos" ? m_ShowGizmos : command == "view.snap" ? SnapEnabled() : m_Local;
					flag = !flag;
					if (command == "view.snap") Preferences::Changed();
					m_GizmoPaths = {};
					SyncToolItems();
					m_Host.Invalidate();
					return true;
				}
				if (command == "view.draw default") { SetDrawMode(CameraTextures::DrawMode::Default); return true; }
				if (command == "view.draw triangle") { SetDrawMode(CameraTextures::DrawMode::Triangle); return true; }
				if (command == "view.draw mixed") { SetDrawMode(CameraTextures::DrawMode::Mixed); return true; }
				if (command == "view.rendering") { OpenRenderingMenu(); return true; }
				if (command == "view.snapmenu") { OpenSnapMenu(); return true; }
				// Test hooks for what input scripts cannot do: "view.orbit <yaw> <pitch>", "view.zoom <factor>".
				float a = 0, b = 0;
				const std::string text(command);
				char* end = nullptr;
				if (text.starts_with("view.pan ") && m_Shown2D) {
					a = std::strtof(text.c_str() + 9, &end);
					b = std::strtof(end, nullptr);
					m_Center += glm::vec2(a, b);
					Apply2D();
					return true;
				}
				if (text.starts_with("view.zoom ") && m_Shown2D && (a = std::strtof(text.c_str() + 10, nullptr)) > 0) {
					m_HalfHeight = std::clamp(m_HalfHeight * a, k_MinHalfHeight, k_MaxHalfHeight);
					Apply2D();
					return true;
				}
				if (text.starts_with("view.orbit ")) {
					if (m_Shown2D) return true;
					a = std::strtof(text.c_str() + 11, &end);
					b = std::strtof(end, nullptr);
					EnsureOrbit();
					m_Yaw += a;
					m_Pitch = std::clamp(m_Pitch + b, -89.f, 89.f);
					ApplyCamera();
					return true;
				}
				if (text.starts_with("view.zoom ") && (a = std::strtof(text.c_str() + 10, nullptr)) > 0) {
					EnsureOrbit();
					m_Distance = std::max(.05f, m_Distance * a);
					ApplyCamera();
					return true;
				}
				if (command == "view.frame" || command == "view.frame now") {
					if (m_Preview.IsOpen()) m_Preview.Reframe();
					else Frame(command == "view.frame now");
					return true;
				}
				if (text == "view.tool select") { SetSelectTool(); return true; }
				if (text.starts_with("view.tool ")) {
					const std::string tool = text.substr(10);
					SetTool(tool == "rect" ? Gizmo::Tool::Rect : tool == "rotate" ? Gizmo::Tool::Rotate : tool == "scale" ? Gizmo::Tool::Scale : Gizmo::Tool::Translate);
					return true;
				}
				// Logs where the gizmo's handles are, as window fractions, for input scripts that drag them.
				if (command == "view.handles") { LogHandles(); return true; }
				return false;
			}

		private:
			enum class Drag : uint8_t { None, Orbit, Pan, Click, Gizmo, Marquee, Margin };
			// Items of the tool pill and the option pill.
			static constexpr int k_ToolSelect = 0, k_ToolMove = 1, k_ToolRect = 4;
			static constexpr int k_Opt3D = 0, k_OptDrawMode = 1, k_OptRendering = 2, k_OptGizmos = 3, k_OptPost = 4, k_OptSnap = 5,
				k_OptSnapMenu = 6;
			// Gizmo handles and camera icons are transparent to viewport input.
			static constexpr Key k_GizmoKeys = 200, k_Marquee = 220, k_CameraIcon = 230, k_OverlayEnd = 999;

			// Position relative to the camera frame, including when a dock splitter or a font change resizes it.
			void PlaceToolbars(Document& document, bool dropping = false) {
				Rect frame, bars[2]{};
				if (!document.GetBounds(Part(1), frame)) return;
				const bool visible[] = { document.GetBounds(m_Toolbar.First(), bars[0]), document.GetBounds(m_Options.First(), bars[1]) };
				if (m_MovingBar >= 0 && !visible[m_MovingBar]) m_MovingBar = -1;
				auto& prefs = Preferences::Get();
				Preferences::ToolbarPosition positions[] = { prefs.Tools, prefs.ViewOptions };
				constexpr float gap = 8;
				const auto travel = [&](int i) { return std::max(0.f, frame.Width - bars[i].Width - 2 * gap); };
				const auto edge = [&](int i) { return positions[i].Bottom ? std::max(gap, frame.Height - bars[i].Height - gap) : gap; };
				for (int i = 0; i < 2; ++i) {
					bars[i].X = gap + positions[i].X * travel(i);
					bars[i].Y = edge(i);
				}
				if (m_MovingBar >= 0) {
					auto& bar = bars[m_MovingBar];
					bar.X = std::clamp(m_BarPointer.x - frame.X - m_Grab.x, gap, gap + travel(m_MovingBar));
					bar.Y = std::clamp(m_BarPointer.y - frame.Y - m_Grab.y, gap, std::max(gap, frame.Height - bar.Height - gap));
					positions[m_MovingBar].Bottom = bar.Y + bar.Height * .5f > frame.Height * .5f;
					if (dropping) bar.Y = edge(m_MovingBar);
				}
				// Let the bars pass each other while dragging. On a shared edge, keep their controls separate.
				if (visible[0] && visible[1] && (m_MovingBar < 0 || dropping) && positions[0].Bottom == positions[1].Bottom) {
					if (bars[0].Width + bars[1].Width + 3 * gap > frame.Width) {
						const int other = m_MovingBar == 1 ? 0 : 1;
						positions[other].Bottom = !positions[other].Bottom;
						bars[other].Y = edge(other);
					} else {
						const int left = bars[0].X + bars[0].Width * .5f <= bars[1].X + bars[1].Width * .5f ? 0 : 1;
						auto& a = bars[left];
						auto& b = bars[1 - left];
						const float spacing = a.Width + gap;
						if (a.X + spacing > b.X) {
							if (m_MovingBar == left) a.X = std::max(gap, b.X - spacing);
							b.X = std::min(gap + travel(1 - left), a.X + spacing);
							a.X = b.X - spacing;
						}
					}
				}
				for (int i = 0; i < 2; ++i) {
					if (!visible[i]) continue;
					auto& toolbar = i == 0 ? m_Toolbar : m_Options;
					const auto& bar = bars[i];
					const float x = bar.X - toolbar.AlignX * (frame.Width - bar.Width);
					document.SetGeometry(toolbar.First(), { x, bar.Y, toolbar.Width, bar.Height });
					if (travel(i) > 0) positions[i].X = (bar.X - gap) / travel(i);
				}
				if (dropping) {
					prefs.Tools = positions[0];
					prefs.ViewOptions = positions[1];
					Preferences::Changed();
				}
			}

			bool HandleToolbarGrip(Document& document, const UI::Event& e) {
				const int index = e.Id == m_Toolbar.GripKey() ? 0 : e.Id == m_Options.GripKey() ? 1 : -1;
				if (index < 0) return false;
				if (e.Type == UI::EventType::PointerDown) {
					Rect grip;
					if (document.GetBounds(e.Id, grip) && document.ClaimPointer(e.Id)) {
						m_MovingBar = index;
						m_BarPointer = { e.X, e.Y };
						m_Grab = { e.X - grip.X, e.Y - grip.Y };
					}
				} else if (index == m_MovingBar && (e.Type == UI::EventType::PointerMove || e.Type == UI::EventType::PointerUp)) {
					m_BarPointer = { e.X, e.Y };
					const bool drop = e.Type == UI::EventType::PointerUp;
					PlaceToolbars(document, drop);
					if (drop) m_MovingBar = -1;
				}
				return true;
			}

			// Select: clicks pick entities and no gizmo shows, as the editor's pointer tool.
			void SetSelectTool() {
				EndBrush(nullptr);
				m_Painting = false;
				if (m_Drag == Drag::Gizmo || m_Drag == Drag::Margin) return;
				m_SelectOnly = true;
				m_Hover = Gizmo::Handle::None;
				m_GizmoPaths = {};
				SyncToolItems();
				m_Host.Invalidate();
			}

			void SetTool(Gizmo::Tool tool) {
				EndBrush(nullptr);
				m_Painting = false;
				if (m_Drag == Drag::Gizmo || m_Drag == Drag::Margin) return;
				m_SelectOnly = false;
				m_Tool = tool;
				m_Hover = Gizmo::Handle::None;
				SyncToolItems();
				m_GizmoPaths = {};
				m_Host.Invalidate();
			}

			void SetDrawMode(CameraTextures::DrawMode mode) {
				m_Host.Context().SetDrawMode(mode);
				SyncToolItems();
				m_Host.Invalidate();
			}

			AssetPreview3D m_Preview;
			std::string m_PreviewStatus;
			uint64_t m_PreviewTexture = 0;
			bool m_PreviewOrbit = false, m_PreviewPan = false;

			void ClosePreview() {
				auto& context = m_Host.Context();
				if (context.IsEditingPrefab() && context.SelectedAsset() == m_Host.Preview.Path)
					context.Select(context.PrefabRoot());
				m_Preview.Close();
				m_Host.Preview = {};
				m_MovingBar = -1;
				SyncToolItems();
				m_PreviewOrbit = m_PreviewPan = false;
				if (m_PreviewTexture) TextureManager::DestroyRuntimeTexture(std::exchange(m_PreviewTexture, 0));
				m_Host.Invalidate();
			}

			void BuildPreview(WidgetTree& tree) {
				const auto& p = m_Host.Palette();
				auto frame = MakeWidget(Part(1), Part(0), Kind::Stack);
				frame.Options = ClipChildren;
				frame.Background = 0x213652ff;
				tree.Add(frame);
				if (!m_PreviewStatus.empty() || !m_PreviewTexture) {
					auto status = MakeLabel(Part(2), frame.Id, p.MutedText, 15);
					status.Align = TextAlign::Center;
					status.Width = 0;
					tree.Add(status, m_PreviewStatus);
				} else {
					auto image = MakeWidget(Part(3), frame.Id, Kind::Image);
					image.Texture = m_PreviewTexture;
					image.Options = PointerEvents;
					image.Fit = ImageFit::Stretch;
					tree.Add(image, {}, "3D preview");
				}
				m_Toolbar.Items.resize(k_Brush);
				BuildEditorToolbars(tree, frame.Id);
			}

			void UpdatePreview(Document& document, float dt) {
				Rect bounds{};
				if (!document.GetBounds(Part(1), bounds) || bounds.Width < 1 || bounds.Height < 1) return;
				const float scale = m_Host.Context().GetUIScale();
				const int w = std::clamp(int(bounds.Width * scale), 16, 4096);
				const int h = std::clamp(int(bounds.Height * scale), 16, 4096);
				auto status = m_Preview.Prepare();
				const auto previous = m_PreviewTexture;
				if (status.empty()) {
					const auto mouse = PanelInput::GetMousePosition();
					const bool over = TopmostAt(document, mouse.x / scale, mouse.y / scale) == Part(3);
					using In = PanelInput;
					if (over && (In::GetMouseDown(MouseButton::Left) || In::GetMouseDown(MouseButton::Right))) m_PreviewOrbit = true;
					if (!In::GetMouse(MouseButton::Left) && !In::GetMouse(MouseButton::Right)) m_PreviewOrbit = false;
					if (over && In::GetMouseDown(MouseButton::Middle)) m_PreviewPan = true;
					if (!In::GetMouse(MouseButton::Middle)) m_PreviewPan = false;
					EditorCamera3D::Input input;
					input.Look = m_PreviewOrbit;
					input.Pan = m_PreviewPan && !input.Look;
					if (input.Look || input.Pan) input.MouseDelta = { mouse.x - m_LastMouse.x, mouse.y - m_LastMouse.y };
					input.Scroll = over ? In::ScrollValue() : 0;
					m_LastMouse = mouse;
					m_Preview.Navigate(dt, input);
					const auto& prefs = Preferences::Get().Camera3D;
					EditorCamera3DSettings settings;
					settings.LookSensitivity = prefs.LookSensitivity;
					settings.PanSensitivity = prefs.PanSensitivity;
					settings.ZoomSensitivity = prefs.ZoomSensitivity;
					settings.InvertLookX = prefs.InvertLookX;
					settings.InvertLookY = prefs.InvertLookY;
					settings.FieldOfView = prefs.FieldOfView;
					auto& target = m_Preview.Target();
					const bool resized = w != target.GetWidth() || h != target.GetHeight();
					const AssetPreview3D::ViewStyle style{ ViewSettings().Rendering, m_Host.Context().GetDrawMode(), ViewSettings().ShowGrid };
					if (m_Preview.RenderTarget(float(w), float(h), settings, Color(.13f, .21f, .32f, 1), &style)) {
						if (resized && m_PreviewTexture) TextureManager::DestroyRuntimeTexture(std::exchange(m_PreviewTexture, 0));
						if (!m_PreviewTexture) {
							std::vector<uint8_t> pixels(size_t(w) * h * 4);
							m_PreviewTexture = TextureManager::CreateRuntimeTexture(w, h, pixels.data(), Filter::Bilinear);
						}
						if (!m_PreviewTexture || !target.CopyToRuntimeTexture(m_PreviewTexture)) status = "Could not display the preview";
					} else status = "Could not render the preview";
				}
				if (previous != m_PreviewTexture || m_PreviewStatus != status) {
					m_PreviewStatus = std::move(status);
					m_Host.Invalidate();
				}
			}

			void UpdateEffects(EditorContext& context) {
				const auto& view = context.GetEditorView();
				if (!view.IsValid()) return;
				const auto& settings = view.Is3D ? Preferences::Get().View3D : Preferences::Get().View2D;
				CameraTextures::SetViewOptions(*view.Owner, view.Camera, view.Is3D, settings.Rendering, settings.ShowUI);
				auto& registry = view.Owner->GetRegistry();
				const auto& game = context.GetGameView();
				const auto* source = m_PostProcessing && game.IsValid() && game.Owner == view.Owner && registry.valid(game.Camera)
					? registry.try_get<PostProcessing2DComponent>(game.Camera) : nullptr;
				if (!registry.valid(view.Camera)) return;
				if (view.Is3D) {
					auto* camera = registry.try_get<Camera3DComponent>(view.Camera);
					if (!camera) return;
					camera->PostProcessingEnabled = source != nullptr;
				} else {
					auto* camera = registry.try_get<Camera2DComponent>(view.Camera);
					if (!camera) return;
					camera->SetPostProcessingEnabled(source != nullptr);
				}
				if (source) {
					const auto effects = *source;
					registry.get_or_emplace<PostProcessing2DComponent>(view.Camera) = effects;
				}
			}

			void SyncToolItems() {
				if (m_Game) return;
				m_Options.Items[k_OptDrawMode].Selected = int(m_Host.Context().GetDrawMode());
				m_Toolbar.Items[size_t(k_ToolSelect)].On = m_SelectOnly;
				for (int i = k_ToolMove; i <= k_ToolRect; ++i) m_Toolbar.Items[size_t(i)].On = !m_SelectOnly && int(m_Tool) == i - k_ToolMove;
				m_Options.Items[size_t(k_OptGizmos)].On = m_ShowGizmos;
				m_Options.Items[k_OptPost].On = m_PostProcessing;
				m_Host.Context().GetViewPose().ShowGizmos = m_ShowGizmos;
				const bool preview = m_Preview.IsOpen();
				for (int i = k_ToolSelect; i <= k_ToolRect; ++i) m_Toolbar.Items[i].Enabled = !preview;
				for (int i : { k_OptGizmos, k_OptPost, k_OptSnap, k_OptSnapMenu }) m_Options.Items[i].Enabled = !preview;
				const bool view2D = !preview && m_Host.Context().IsEditorView2D();
				Kit::ToolItem& mode = m_Options.Items[size_t(k_Opt3D)];
				mode.Text = view2D ? "3D" : "2D";
				mode.Enabled = !preview && m_Host.Context().CanSwitchEditorView();
				mode.Tooltip = view2D
					? "2D view of the XY plane: right or middle drag pans, the wheel zooms, F frames. Click for the 3D view"
					: "3D scene camera: right drag orbits, WASD QE fly, middle drag pans, wheel zooms, F frames. Click for the 2D view";
				m_Options.Items[size_t(k_OptSnap)].On = GridSnap();
			}

			void SyncAspect() {
				const auto* project = ProjectManager::GetCurrentProject();
				const std::string_view key = project ? std::string_view(project->GameViewAspect) : "Free Aspect";
				const std::string_view build = project ? std::string_view(project->BuildAspect) : "Free Aspect";
				static const std::vector<CustomAspectRatio> s_None;
				const auto& custom = project ? project->CustomAspects : s_None;
				if (m_GameAspect != key || m_BuildAspect != build || m_CustomAspects != custom || m_Aspects.empty()) {
					m_GameAspect = key;
					m_BuildAspect = build;
					m_CustomAspects = custom;
					m_Aspects = GetAspectRatioChoices(custom);
					// Project follows the build setting.
					const auto& followed = m_Aspects[size_t(std::max(0, FindAspectRatioChoice(m_Aspects, build)))];
					m_Aspects.insert(m_Aspects.begin(), { "Project", "Project (" + followed.Name + ")", followed.Aspect });
					const int selected = FindAspectRatioChoice(m_Aspects, key);
					auto& item = m_Toolbar.Items[0];
					item.Selected = selected < 0 ? 1 : selected;
					item.Choices.clear();
					for (const auto& choice : m_Aspects) item.Choices += choice.Name + '\n';
					item.Choices += "Add Custom...";
					if (!custom.empty()) item.Choices += "\nEdit Custom...";
					m_Ratio = m_Aspects[size_t(item.Selected)].Aspect;
					m_Host.Invalidate();
				}
				m_Host.Context().SetGameViewAspect(m_Ratio);
			}

			void ChooseAspect(int choice) {
				auto* project = ProjectManager::GetCurrentProject();
				if (choice >= 0 && choice < int(m_Aspects.size())) {
					if (project) project->GameViewAspect = m_Aspects[size_t(choice)].Key;
				} else {
					// The last entries are commands, not ratios: show the current one again.
					m_Toolbar.Items[0].Selected = std::max(0, FindAspectRatioChoice(m_Aspects, m_GameAspect));
					if (project && choice == int(m_Aspects.size())) m_Host.AskText("Add Aspect Ratio", "Name and size, such as Pixel 9a 1080x2400 or Phone 20:9", {}, [this](const std::string& value) { AddCustomAspect(value); });
					else if (project) {
						std::string result;
						SettingsWindows::RunCommand("settings.open project", result);
						SettingsWindows::ShowCategory(SettingsWindows::Kind::ProjectSettings, "Display");
					}
					m_Host.Invalidate();
					return;
				}
				SyncAspect();
				SaveGameView();
				m_Host.Invalidate();
			}

			void AddCustomAspect(std::string_view text) {
				auto* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				const auto ratio = FunkeProject::ParseCustomAspect(text);
				if (!ratio) {
					m_Host.ShowStatus("Enter a name and a size in whole numbers, such as Pixel 9a 1080x2400", StatusTone::Warning);
					return;
				}
				project->GameViewAspect = project->AddCustomAspect(ratio->Name, ratio->Width, ratio->Height).Id;
				SyncAspect();
				SaveGameView();
				SettingsWindows::ProjectSettingsReloaded();
				m_Host.Invalidate();
			}

			void SaveGameView() {
				if (auto* project = ProjectManager::GetCurrentProject()) {
					project->GameViewVsync = m_Toolbar.Items[1].On;
					if (!project->Save()) m_Host.ShowStatus("Could not save Game View settings", StatusTone::Warning);
				}
			}

			void BuildEditorToolbars(WidgetTree& tree, Key frame) {
				const auto& show = Preferences::Get().EditorViewToolbar;
				using T = Kit::ToolKind;
				for (int i = k_ToolSelect; i <= k_ToolRect; ++i)
					m_Toolbar.Items[i].Type = show[0] ? T::Toggle : T::Hidden;
				// Component brushes are independent of the transform tools.
				if (show[0] || m_Toolbar.Items.size() > k_Brush) m_Toolbar.Build(tree, frame);
				if (!show[6]) return;
				auto& items = m_Options.Items;
				items[k_Opt3D].Type = show[1] ? T::Button : T::Hidden;
				items[k_OptDrawMode].Type = show[2] ? T::Dropdown : T::Hidden;
				items[k_OptGizmos].Type = show[3] ? T::Toggle : T::Hidden;
				items[k_OptPost].Type = show[4] ? T::Toggle : T::Hidden;
				items[k_OptSnap].Type = show[5] ? T::Toggle : T::Hidden;
				items[k_OptSnapMenu].Type = show[5] ? T::Button : T::Hidden;
				items[k_OptRendering].Type = show[7] ? T::Button : T::Hidden;
				if (std::any_of(items.begin(), items.end(), [](const auto& item) { return item.Type != T::Hidden; }))
					m_Options.Build(tree, frame);
			}

			void OpenEditorSettings(float x, float y) {
				std::vector<Kit::MenuItem> items;
				const auto& show = Preferences::Get().EditorViewToolbar;
				const auto toggle = [&](const char* title, size_t index) {
					auto& item = items.emplace_back(title, [this, index] {
						auto& flag = Preferences::Get().EditorViewToolbar[index];
						flag = !flag;
						if (index == 5 || index == 6) m_SnapPopup.Open = false;
						Preferences::Changed();
						m_Host.Invalidate();
					});
					item.Checkable = true;
					item.Checked = show[index];
					item.Enabled = index == 0 || index == 6 || show[6];
				};
				toggle("Gizmo Modes", 0);
				items.push_back(Kit::MenuItem::Sep());
				toggle("Show View Options", 6);
				if (m_Host.Context().CanSwitchEditorView()) toggle("3D Toggle", 1);
				toggle("Draw Mode", 2);
				toggle("Gizmos", 3);
				toggle("Post Processing", 4);
				toggle("Rendering", 7);
				toggle("Grid Snap", 5);
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Restore Defaults", [this] { RunCommand("view.toolbar.reset"); });
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void BuildGameToolbar(WidgetTree& tree) {
				const auto& show = Preferences::Get().GameViewToolbar;
				using T = Kit::ToolKind;
				auto& items = m_Toolbar.Items;
				items[0].Type = show[0] ? T::Dropdown : T::Hidden;
				items[1].Type = show[1] ? T::Switch : T::Hidden;
				items[2].Type = (show[0] || show[1]) && (show[2] || show[3]) ? T::Separator : T::Hidden;
				items[3].Type = show[2] ? T::Toggle : T::Hidden;
				items[4].Type = show[3] ? T::Toggle : T::Hidden;
				items[5].Type = m_Host.Context().IsPlaying() ? T::Hidden : T::Toggle;
				items[5].On = m_Host.WidgetEdit.Enabled;
				m_Toolbar.Build(tree, Part(0));
			}

			void OpenGameSettings() {
				std::vector<Kit::MenuItem> items;
				auto& languages = items.emplace_back("Language Preview");
				languages.Glyph = EditorIcons::Get("translate", 16);
				languages.Enabled = !m_Host.Context().IsPlaying() && GameLocalization::IsLoaded();
				if (languages.Enabled) {
					const auto add = [&](std::string label, std::string code, bool selected) {
						auto& item = languages.Items.emplace_back(std::move(label), [this, code] {
							if (!GameLocalization::SetPreviewLanguage(code)) m_Host.ShowStatus("Language preview unavailable", StatusTone::Warning);
							m_Host.Invalidate();
						});
						item.Checkable = true;
						item.Checked = selected;
					};
					const auto& preview = GameLocalization::GetPreviewLanguage();
					const auto& available = GameLocalization::GetAvailableLanguages();
					add("Off (authored text)", {}, preview.empty());
					add("Project / system language", GameLocalization::ChooseStartLanguage({}, GameLocalization::GetSystemLanguage(),
						available, GameLocalization::GetFallbackLanguage()), false);
					languages.Items.push_back(Kit::MenuItem::Sep());
					for (const auto& language : available)
						add(language.DisplayName + " (" + language.Code + ")", language.Code, preview == language.Code);
					if (auto missing = GameLocalization::GetMissingPreviewKeyCount())
						languages.Items.emplace_back(std::to_string(missing) + " missing keys (see Log)").Enabled = false;
				}
				items.push_back(Kit::MenuItem::Sep());
				const auto& show = Preferences::Get().GameViewToolbar;
				const auto toggle = [&](const char* title, size_t index) {
					auto& item = items.emplace_back(title, [this, index] {
						auto& flag = Preferences::Get().GameViewToolbar[index];
						flag = !flag;
						Preferences::Changed();
						m_Host.Invalidate();
					});
					item.Checkable = true;
					item.Checked = show[index];
					item.Enabled = index == 4 || show[4];
				};
				toggle("Show Toolbar", 4);
				toggle("Aspect Ratio", 0);
				toggle("VSync", 1);
				toggle("Stats", 2);
				toggle("Logs", 3);
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Restore Defaults", [this] { RunCommand("game.toolbar.reset"); }).Enabled = show != Preferences::Defaults().GameViewToolbar;
				Rect b{ 240, 64, 0, 0 };
				auto* doc = m_Host.Context().GetDocument();
				if (!doc->GetBounds(m_Toolbar.ItemKey(7), b)) doc->GetBounds(Part(0), b);
				m_Host.OpenContextMenu(std::move(items), std::max(0.f, b.X + b.Width - 236), b.Y + std::min(b.Height, 28.f) + 4);
			}

			void AddShaderMenu(std::vector<Kit::MenuItem>& items, RenderViewOptions& rendering) {
				auto& menu = items.emplace_back("Individual Shaders");
				menu.Enabled = rendering.CustomShaders;
				if (!menu.Enabled) return;
				std::map<uint64_t, std::string> shaders;
				const auto add = [&](uint64_t id) {
					const auto* material = MaterialLibrary::Get(id);
					if (material && material->Shader && !shaders.contains(material->Shader))
						shaders.emplace(material->Shader, CustomShaderLibrary::GetPath(material->Shader));
				};
				auto collect = [&](Scene& scene) {
					const auto& registry = scene.GetRegistry();
					if (EngineModules::IsActive(EngineModule::TwoD))
						for (auto [entity, sprite] : registry.view<const SpriteRendererComponent>().each()) add(sprite.Material);
					if (m_Shown2D) return;
					for (auto [entity, mesh] : registry.view<const MeshRendererComponent>().each()) add(mesh.Material);
					for (auto [entity, mesh] : registry.view<const SkinnedMeshRendererComponent>().each()) add(mesh.Material);
					const auto camera = Camera3DComponent::FindMain(scene);
					if (camera != entt::null) add(registry.get<Camera3DComponent>(camera).SkyboxMaterial);
				};
				auto& context = m_Host.Context();
				if (context.IsEditingPrefab() && context.GetEditedScene()) collect(*context.GetEditedScene());
				else SceneManager::ForeachLoadedScene(collect);
				if (shaders.empty()) menu.Items.emplace_back("No custom shaders in use").Enabled = false;
				for (const auto& [id, path] : shaders) {
					auto& item = menu.Items.emplace_back(path.empty() ? std::to_string(id) : Path::ToUtf8(Path::FromUtf8(path).filename()),
						[this, &rendering, shader = id] {
							if (rendering.AllowsShader(shader)) rendering.DisabledShaders.push_back(shader);
							else std::erase(rendering.DisabledShaders, shader);
							m_Host.Invalidate();
						});
					item.Checkable = true;
					item.Checked = rendering.AllowsShader(id);
					item.Tooltip = path;
				}
				menu.Tooltip = "Shader exclusions last for this editor session.";
			}

			void OpenRenderingMenu() {
				Rect b{ 240, 80, 0, 0 };
				auto* doc = m_Host.Context().GetDocument();
				if (!doc->GetBounds(m_Options.ItemKey(k_OptRendering), b) && doc->GetBounds(Part(1), b)) b.Height = 0;
				std::vector<Kit::MenuItem> items;
				const auto check = [&](std::vector<Kit::MenuItem>& list, std::string text, bool on, std::function<void()> run, std::string_view icon = {}) -> Kit::MenuItem& {
					Kit::MenuItem& entry = list.emplace_back(std::move(text), std::move(run));
					entry.Checkable = true;
					entry.Checked = on;
					if (!icon.empty()) entry.Glyph = EditorIcons::Get(icon, 16, Kit::Icons::Gear);
					return entry;
				};
				if (m_Preview.IsOpen()) {
					items.emplace_back("Frame Asset", [this] { m_Preview.Reframe(); }, "F").Glyph = EditorIcons::Get("zoom_in", 16, Kit::Icons::Target);
					auto& rendering = ViewSettings().Rendering;
					check(items, "Lighting", rendering.Lighting, [&rendering] { rendering.Lighting = !rendering.Lighting; Preferences::Changed(); });
					check(items, "Custom Material Shaders", rendering.CustomShaders, [&rendering] { rendering.CustomShaders = !rendering.CustomShaders; Preferences::Changed(); });
					check(items, "Grid and Axes", ViewSettings().ShowGrid, [this] { RunCommand("view.grid"); }, "grid");
					m_Host.OpenContextMenu(std::move(items), std::max(0.f, b.X + b.Width - 236), b.Y + b.Height + 4);
					return;
				}
				items.emplace_back(m_Shown2D ? "2D rendering preview" : "3D rendering preview").Enabled = false;
				auto& settings = ViewSettings();
				auto toggle = [&](const char* name, bool& value) -> Kit::MenuItem& {
					return check(items, name, value, [this, &value] { value = !value; Preferences::Changed(); m_Host.Invalidate(); });
				};
				auto& rendering = settings.Rendering;
				if (!m_Shown2D) {
					toggle("Lighting", rendering.Lighting);
					toggle("Shadows", rendering.Shadows).Enabled = rendering.Lighting;
					toggle("Fog", rendering.Fog);
					toggle("Skybox", rendering.Skybox);
				}
				toggle("2D Scene Effects", rendering.SceneEffects);
				toggle("Custom Material Shaders", rendering.CustomShaders);
				AddShaderMenu(items, rendering);
				toggle("Particles", rendering.Particles);
				toggle("User Interface", settings.ShowUI);
				if (!m_Shown2D) toggle("Screen UI in Play Mode", settings.ShowScreenUIInPlay).Enabled = settings.ShowUI;
				check(items, "Grid and Axes", GridOn(), [this] { RunCommand("view.grid"); }, "grid");
				check(items, "Post Processing", m_PostProcessing, [this] { RunCommand("view.post"); }, "post_processing");
				items.emplace_back("Restore Defaults", [this, &settings] {
					settings = {};
					m_PostProcessing = true;
					SyncToolItems();
					Preferences::Changed();
					m_Host.Invalidate();
				}).Enabled = settings != EditorViewSettings{} || !m_PostProcessing;
				check(items, "Local Axes", m_Local, [this] { RunCommand("view.local"); });
				items.push_back(Kit::MenuItem::Sep());
				Kit::MenuItem& speed = items.emplace_back("Camera Speed");
				for (int i = 0; i < 5; ++i) {
					const float scale = std::pow(2.f, float(i - 2));
					char label[16];
					std::snprintf(label, sizeof label, "%gx", scale);
					Kit::MenuItem& option = speed.Add({ label, [this, scale] { m_SpeedScale = scale; } });
					option.Checked = std::abs(m_SpeedScale - scale) < 1e-3f;
				}
				items.emplace_back("Frame Selected", [this] { Frame(); }, "F").Glyph = EditorIcons::Get("zoom_in", 16, Kit::Icons::Target);
				items.emplace_back("Reset View to Game Camera", [this] { ResetView(); }).Glyph = EditorIcons::Get("reset", 16, Kit::Icons::Refresh);
				items.emplace_back(m_Shown2D ? "Switch to 3D View" : "Switch to 2D View", [this] { SetMode2D(!m_Shown2D); }).Enabled = m_Host.Context().CanSwitchEditorView();
				m_Host.OpenContextMenu(std::move(items), std::max(0.f, b.X + b.Width - 236), b.Y + b.Height + 4);
			}

			bool& SnapEnabled() {
				return m_Host.Context().IsEditingPrefab() ? m_PrefabSnap : Preferences::Get().GridSnapEnabled;
			}

			bool GridSnap() const {
				return m_Host.Context().IsEditingPrefab() ? m_PrefabSnap : Preferences::Get().GridSnapEnabled;
			}

			bool SnapForTool() const {
				if (PanelInput::GetKey(KeyCode::LeftControl) || PanelInput::GetKey(KeyCode::RightControl)) return true;
				if (m_Tool == Gizmo::Tool::Rotate) return Preferences::Get().RotationSnapEnabled;
				if (m_Tool == Gizmo::Tool::Scale) return Preferences::Get().ScaleSnapEnabled;
				return GridSnap();
			}

			void OpenSnapMenu() {
				m_SnapPopup.Toggle(*m_Host.Context().GetDocument(), m_Options.ItemKey(k_OptSnapMenu));
				m_Host.Invalidate();
			}

			// The Editor View's camera as the gizmo math sees it, over the image's canvas rectangle.
			bool MakeView(Document& document, Gizmo::View& out) {
				const ViewTexture& view = m_Host.Context().GetEditorView();
				if (!view.IsValid()) return false;
				Rect image;
				if (!document.GetBounds(Part(3), image) || image.Width < 2 || image.Height < 2) return false;
				if (m_Shown2D) {
					// Camera2D's view: an orthographic picture of the XY plane, HalfHeight world units above and below.
					const float halfWidth = m_HalfHeight * image.Width / image.Height;
					out.ViewMatrix = glm::translate(glm::mat4(1), glm::vec3(-m_Center, 0));
					out.Projection = glm::ortho(-halfWidth, halfWidth, -m_HalfHeight, m_HalfHeight, -1000.f, 1000.f);
					out.Rect = { image.X, image.Y, image.Width, image.Height };
					out.Orthographic = out.Flat = true;
					out.CameraPosition = glm::vec3(m_Center, 100);
					return true;
				}
				auto& registry = view.Owner->GetRegistry();
				const auto* camera = registry.try_get<Camera3DComponent>(view.Camera);
				if (!camera) return false;
				const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(registry, view.Camera);
				out.ViewMatrix = Camera3DComponent::ViewFromWorld(world);
				out.Projection = camera->GetProjectionMatrix(image.Width / image.Height);
				out.Rect = { image.X, image.Y, image.Width, image.Height };
				out.Orthographic = camera->Projection == CameraProjection::Orthographic;
				out.CameraPosition = glm::vec3(world[3]);
				return true;
			}

			// Screen UI and sprites share the world XY plane. Children of a world canvas
			// use that canvas's local XY plane, while a 3D canvas root keeps its 3D handles.
			static EntityHandle CanvasRoot(entt::registry& registry, EntityHandle entity) {
				return registry.all_of<RectTransform2DComponent>(entity) ? WorldUI::FindRoot(registry, entity) : entt::null;
			}

			static float RectUnits(EntityHandle canvas) {
				return canvas == entt::null ? GuiRenderer::ComputeWorldUIPixelScale() : WorldUI::k_PixelsToWorld;
			}

			static glm::mat4 CanvasPlane(entt::registry& registry, EntityHandle canvas) {
				return glm::scale(WorldUI::CanvasToWorld(registry, canvas),
					glm::vec3(1.f / WorldUI::k_PixelsToWorld, 1.f / WorldUI::k_PixelsToWorld, 1.f));
			}

			static bool UseCanvas(Gizmo::View& view, entt::registry& registry, EntityHandle canvas) {
				if (canvas == entt::null) return true;
				const auto plane = CanvasPlane(registry, canvas);
				if (std::abs(glm::determinant(plane)) < 1e-10f) return false;
				view.ViewMatrix *= plane;
				view.CameraPosition = glm::vec3(glm::inverse(plane) * glm::vec4(view.CameraPosition, 1));
				return true;
			}

			// The primary target sets the gizmo origin and snapping reference.
			std::vector<EntityHandle> GizmoTargets() {
				EditorContext& context = m_Host.Context();
				std::vector<EntityHandle> targets;
				Scene* scene = context.GetEditedScene();
				if (!scene) return targets;
				auto& registry = scene->GetRegistry();
				const auto primary = context.GetSelection();
				if (!scene->IsValid(primary)) return targets;
				const bool spatial = !m_Shown2D && registry.all_of<Transform3DComponent>(primary);
				const auto canvas = CanvasRoot(registry, primary);
				const auto usable = [&](EntityHandle e) {
					if (!scene->IsValid(e)) return false;
					if (spatial) return registry.all_of<Transform3DComponent>(e);
					return (m_Shown2D || !registry.all_of<Transform3DComponent>(e))
						&& registry.any_of<Transform2DComponent, RectTransform2DComponent>(e)
						&& CanvasRoot(registry, e) == canvas && (!m_Shown2D || canvas == entt::null);
				};
				if (!usable(primary)) return targets;
				targets.push_back(context.GetSelection());
				for (const EntityHandle e : context.GetSelectedEntities()) if (e != context.GetSelection() && usable(e)) targets.push_back(e);
				return targets;
			}

			bool MakeFrame(Gizmo::View& view, EntityHandle primary, Gizmo::Frame& frame) {
				Scene* scene = m_Host.Context().GetEditedScene();
				auto& registry = scene->GetRegistry();
				view.Flat = m_Shown2D || !registry.all_of<Transform3DComponent>(primary);
				if (view.Flat) {
					const auto canvas = CanvasRoot(registry, primary);
					if (!UseCanvas(view, registry, canvas)) return false;
					float rotation;
					if (const auto* t = registry.try_get<Transform2DComponent>(primary); t && canvas == entt::null) {
						frame.Origin = glm::vec3(t->Position.x, t->Position.y, 0);
						rotation = t->Rotation;
						frame.Max = .5f * glm::abs(glm::vec2(t->Scale.x, t->Scale.y));
						frame.Min = -frame.Max;
					} else if (const auto* rect = scene->GetRegistry().try_get<RectTransform2DComponent>(primary)) {
						UpdateUILayout(*scene);
						const auto pivot = rect->ResolvedValid ? rect->ResolvedPivot : rect->AnchoredPosition;
						frame.Origin = glm::vec3(pivot.x, pivot.y, 0) * RectUnits(canvas);
						rotation = rect->Rotation;
						const auto a = rect->GetBottomLeft(), b = rect->GetTopRight();
						frame.Min = glm::vec2(a.x - pivot.x, a.y - pivot.y) * RectUnits(canvas);
						frame.Max = glm::vec2(b.x - pivot.x, b.y - pivot.y) * RectUnits(canvas);
					} else return false;
					const float angle = m_Local || m_Tool == Gizmo::Tool::Rect || m_Tool == Gizmo::Tool::Scale ? rotation : 0.f;
					frame.Axes = { glm::vec3(std::cos(angle), std::sin(angle), 0), glm::vec3(-std::sin(angle), std::cos(angle), 0), glm::vec3(0, 0, 1) };
					frame.Length = Gizmo::LengthFor(view, frame.Origin, 90);
					return true;
				}
				const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(scene->GetRegistry(), primary);
				frame.Origin = glm::vec3(world[3]);
				for (int i = 0; i < 3; ++i) {
					const glm::vec3 axis(world[i]);
					// Scale always works on the entity's own axes; move and rotate follow the Local switch.
					frame.Axes[size_t(i)] = (m_Local || m_Tool == Gizmo::Tool::Scale) && glm::length(axis) > 1e-6f ? glm::normalize(axis)
						: glm::vec3(i == 0, i == 1, i == 2);
				}
				frame.Length = Gizmo::LengthFor(view, frame.Origin, 90);
				return true;
			}

			static uint32_t AxisColor(int axis) {
				constexpr uint32_t colors[] = { 0xe8574cffu, 0x86c93fffu, 0x4b8fe8ffu, 0xd9dce2ffu };
				return colors[std::clamp(axis, 0, 3)];
			}

			void BuildGizmo(WidgetTree& tree) {
				for (size_t i = 0; m_Shown2D && i < m_CameraIcons.size(); ++i) {
					Widget icon = MakeWidget(Part(k_CameraIcon + 2 * i), Part(1), Kind::Stack);
					icon.X = m_CameraIcons[i].x;
					icon.Y = m_CameraIcons[i].y;
					icon.Width = icon.Height = 20;
					icon.Options = ExcludeSemantics;
					tree.Add(icon);
					Kit::AddIcon(tree, icon.Id + 1, icon.Id, EditorIcons::Get("camera", 32, Kit::Icons::Camera), 20, 0xffffffffu);
				}
				const bool rectTool = m_Tool == Gizmo::Tool::Rect;
				const int first = rectTool ? int(Gizmo::Handle::Uniform) : 1;
				const int last = rectTool ? int(Gizmo::Handle::Left) : int(Gizmo::Handle::Uniform);
				for (int h = first; h <= last; ++h) {
					const auto handle = Gizmo::Handle(h);
					const int axis = Gizmo::AxisOf(handle) >= 0 ? Gizmo::AxisOf(handle) : Gizmo::PlaneNormalOf(handle) >= 0 ? Gizmo::PlaneNormalOf(handle) : 3;
					const bool active = handle == (m_Drag == Drag::Gizmo ? m_GizmoHandle : m_Hover);
					const uint32_t color = active ? 0xffd23cffu : AxisColor(axis);
					Widget path = MakeWidget(Part(k_GizmoKeys + Key(h)), Part(1), Kind::Path);
					const bool plane = Gizmo::PlaneNormalOf(handle) >= 0;
					path.BorderWidth = m_Tool == Gizmo::Tool::Rotate ? (active ? 3.5f : 2.5f) : plane ? 1.f : (active ? 3.5f : 2.5f);
					path.BorderColor = color;
					path.Background = m_Tool == Gizmo::Tool::Rotate ? 0u : plane ? (color & 0xffffff00u) | (active ? 0x90u : 0x48u) : color;
					if (m_Tool == Gizmo::Tool::Rect) {
						path.BorderWidth = 1.5f;
						path.BorderColor = m_Host.Palette().Accent;
						path.Background = handle == Gizmo::Handle::Uniform ? 0u : (active ? m_Host.Palette().Text : path.BorderColor);
					}
					path.Options = ExcludeSemantics;
					tree.Add(path, m_GizmoPaths[size_t(h)]);
				}
			}

			void DrawGuides2D(const Gizmo::View& view, Document& document) {
				using Lines = Funke::Gizmo;
				const auto layer = Lines::GetLayer();
				const float width = Lines::GetLineWidth();
				const auto tint = [](Preferences::Gizmo index) {
					const auto& c = Preferences::Get().GizmoColors[size_t(index)];
					return Color(c[0], c[1], c[2], c[3]);
				};

				const auto color = Lines::GetColor();
				Lines::SetLayer(GizmoLayer::EditorOnly);
				if (GridOn()) {
					const glm::vec2 half(m_HalfHeight * view.Rect.z / view.Rect.w, m_HalfHeight);
					const glm::vec2 lo = m_Center - half, hi = m_Center + half;
					const bool ctrl = PanelInput::GetKey(KeyCode::LeftControl) || PanelInput::GetKey(KeyCode::RightControl);
					if (GridSnap() || (m_PointerOverImage && ctrl)) {
						// Thin each axis independently, keeping every visible edge on a cell boundary.
						glm::vec2 step(Preferences::Get().GridSizeX, Preferences::Get().GridSizeY);
						for (int axis = 0; axis < 2; ++axis)
							while (step[axis] * view.Rect.w < 8 * m_HalfHeight || 398 * step[axis] < 2 * half[axis]) step[axis] *= 3;
						Lines::SetColor(Color(.55f, .55f, .62f, .16f));
						Gizmo::GridLines2D(lo, hi, step, [](glm::vec2 a, glm::vec2 b) {
							Lines::DrawLine(Vec2(a.x, a.y), Vec2(b.x, b.y));
						});
					}
					Lines::SetColor(Color(.85f, .25f, .25f, .85f));
					Lines::DrawLine(Vec2(lo.x, 0), Vec2(hi.x, 0));
					Lines::SetColor(Color(.30f, .80f, .35f, .85f));
					Lines::DrawLine(Vec2(0, lo.y), Vec2(0, hi.y));
				}
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				size_t count = 0;
				if (m_ShowGizmos && scene) {
					const auto& registry = scene->GetRegistry();
					const float aspect = context.GameViewAspect();
					Lines::SetColor(tint(Preferences::Gizmo::CameraFrame));
					Lines::SetLineWidth(1.5f);
					for (auto [id, camera, transform] : registry.view<const Camera2DComponent, const Transform2DComponent>(entt::exclude<EditorHiddenTag>).each()) {
						if (context.IsEditorOnly(id)) continue;
						const Vec2 position = transform.Position;
						auto frame = camera.WorldViewPort();
						if (aspect > 0) frame.x = frame.y * aspect;
						Lines::DrawWireSquare(position, frame, transform.GetRotationDegrees());
						glm::vec2 icon;
						if (!Gizmo::Project(view, { position.x, position.y, 0 }, icon)) continue;
						icon -= glm::vec2(view.Rect) + 10.f;
						const Key key = k_CameraIcon + 2 * count;
						if (key >= k_OverlayEnd || icon.x < -20 || icon.y < -20 || icon.x > view.Rect.z || icon.y > view.Rect.w) continue;
						if (count == m_CameraIcons.size()) {
							m_CameraIcons.push_back(icon);
							m_Host.Invalidate();
						} else if (icon != m_CameraIcons[count]) {
							m_CameraIcons[count] = icon;
							document.SetGeometry(Part(key), { icon.x, icon.y, 20, 20 });
						}
						++count;
					}
				}
				if (m_ShowGizmos && scene) {
					const auto& registry = scene->GetRegistry();
					SceneManager::GetComponentRegistryOrBuiltIn().ForEachComponentInfo([&](const std::type_index&, const ComponentInfo& info) {
						if (!info.drawEditorGizmo || !info.has) return;
						auto draw = [&](EntityHandle id) {
							if (!registry.valid(id) || registry.all_of<EditorHiddenTag>(id) || context.IsEditorOnly(id)) return;
							auto entity = scene->GetEntity(id);
							if (info.has(entity)) info.drawEditorGizmo(entity);
						};
						if (info.drawEditorGizmoAlways) {
							for (const auto id : scene->GetRegistry().view<entt::entity>()) draw(id);
						} else for (const auto id : context.GetSelectedEntities()) draw(id);
					});
					Lines::SetLayer(GizmoLayer::EditorOnly);
				}
				m_MarginTarget = entt::null;
				m_SpriteOutline.BeginFrame(context.GetFrame());
				if (m_ShowGizmos && scene && !context.GetSelectedEntities().empty()) {
					const auto& registry = scene->GetRegistry();
					const float pixel = 2.f * m_HalfHeight / std::max(1, context.GetEditorView().Height);
					const Color core = tint(Preferences::Gizmo::SpriteOutline), halo = tint(Preferences::Gizmo::SpriteOutlineHalo);
					for (const auto id : context.GetSelectedEntities()) {
						if (!registry.valid(id) || registry.any_of<DisabledTag, EditorHiddenTag>(id)) continue;
						const auto* sprite = registry.try_get<SpriteRendererComponent>(id);
						const auto* transform = registry.try_get<Transform2DComponent>(id);
						if (transform) {
							DrawColliderGizmos2D(*scene, id, tint(Preferences::Gizmo::PhysicsCollider));
							Viewport2D::DrawEmitter(*scene, id, *transform, tint(Preferences::Gizmo::ParticleSystem));
						}
						if (registry.all_of<RectTransform2DComponent>(id)) {
							const bool text = id == context.GetSelection() && registry.all_of<TextRendererComponent>(id);
							if (text) m_MarginTarget = id;
							Viewport2D::DrawRect(*scene, id, true, pixel, tint(Preferences::Gizmo::RectTransform),
								tint(Preferences::Gizmo::TextMargin), text ? &m_MarginHandles : nullptr);
						}
						if (sprite && transform) m_SpriteOutline.Draw(*sprite, *transform, context.GetFrame(), pixel, core, halo);
					}
				}
				if (count != m_CameraIcons.size()) {
					m_CameraIcons.resize(count);
					m_Host.Invalidate();
				}
				if (m_Drag == Drag::Gizmo) {
					Lines::SetColor(Color(.15f, .85f, 1.f, 1.f));
					const auto& x = m_Guides[0];
					const auto& y = m_Guides[1];
					if (x.Active) Lines::DrawLine(Vec2(x.Position, x.Low), Vec2(x.Position, x.High));
					if (y.Active) Lines::DrawLine(Vec2(y.Low, y.Position), Vec2(y.High, y.Position));
				}
				Lines::SetColor(color);
				Lines::SetLayer(layer);
				Lines::SetLineWidth(width);
			}

			void UpdateGizmo(Document& document, const Vec2& pointer) {
				Gizmo::View view;
				std::array<std::string, size_t(Gizmo::Handle::Left) + 1> paths{};
				if (MakeView(document, view)) {
					if (m_Shown2D) DrawGuides2D(view, document);
					const std::vector<EntityHandle> targets = GizmoTargets();
					Gizmo::Frame frame;
					if (!(m_Painting && BrushTool()) && !targets.empty() && !m_SelectOnly && MakeFrame(view, targets[0], frame)) {
						if (m_Drag == Drag::Gizmo && m_Tool != Gizmo::Tool::Rect) frame = m_GizmoFrameLive;
						for (const Gizmo::Shape& shape : Gizmo::Shapes(m_Tool, view, frame)) paths[size_t(shape.Part)] = shape.Path;
						if (m_Drag == Drag::None) {
							const Gizmo::Handle hover = m_PointerOverImage ? Gizmo::Pick(m_Tool, view, frame, pointer) : Gizmo::Handle::None;
							if (hover != m_Hover) { m_Hover = hover; m_Host.Invalidate(); }
						}
					}
					else if (m_Hover != Gizmo::Handle::None) { m_Hover = Gizmo::Handle::None; m_Host.Invalidate(); }
				}
				for (size_t h = 1; h < paths.size(); ++h)
					if (paths[h] != m_GizmoPaths[h]) { m_GizmoPaths[h] = paths[h]; document.SetText(Part(k_GizmoKeys + Key(h)), paths[h]); }
			}

			struct GizmoStart {
				uint64_t Id = 0;
				EntityHandle Entity = entt::null;
				Transform3DEditCommand::State Local;
				glm::mat4 ParentWorld{ 1 };
				glm::vec3 WorldPosition{ 0 };
				glm::quat WorldRotation{ 1, 0, 0, 0 };
				// 2D: the Transform2D before the drag and its parent's world transform.
				EntityTransformSnapshot Before2D;
				glm::vec2 ParentScale{ 1 }, RectMin{ 0 }, RectMax{ 0 };
				float ParentRotation = 0;
			};

			bool BeginGizmoDrag(Document& document, const glm::vec2& point) {
				Gizmo::View view;
				const std::vector<EntityHandle> targets = GizmoTargets();
				if (m_SelectOnly || targets.empty() || !MakeView(document, view)
					|| !MakeFrame(view, targets[0], m_GizmoFrame)) return false;
				m_Hover = Gizmo::Pick(m_Tool, view, m_GizmoFrame, point);
				if (m_Hover == Gizmo::Handle::None) return false;
				Scene& scene = *m_Host.Context().GetEditedScene();
				auto& registry = scene.GetRegistry();
				m_GizmoFrameLive = m_GizmoFrame;
				m_GizmoHandle = m_Hover;
				m_PlanarDrag = view.Flat;
				m_DragCanvas = view.Flat ? CanvasRoot(registry, targets.front()) : entt::null;
				m_GizmoPoint = point;
				m_Guides = {};
				m_GizmoStart.clear();
				for (const EntityHandle entity : targets) {
					GizmoStart& start = m_GizmoStart.emplace_back();
					start.Id = scene.GetEntityPersistentID(entity);
					start.Entity = entity;
					if (m_PlanarDrag) {
						start.Before2D = CaptureEntityTransform(scene, entity);
						const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
						const EntityHandle parent = hierarchy ? hierarchy->Parent : entt::null;
						if (start.Before2D.IsRect) {
							const auto& rect = registry.get<RectTransform2DComponent>(entity);
							const auto a = rect.GetBottomLeft(), b = rect.GetTopRight();
							const float units = RectUnits(m_DragCanvas);
							start.RectMin = glm::vec2(a.x, a.y) * units;
							start.RectMax = glm::vec2(b.x, b.y) * units;
							if (const auto* p = registry.try_get<RectTransform2DComponent>(parent)) {
								start.ParentScale = { p->Scale.x, p->Scale.y };
								if (!rect.FillWidth && !rect.FillHeight) start.ParentRotation = p->Rotation;
							}
							// The root inherits the project's reference-resolution scale too.
							if (rect.ResolvedValid) {
								if (std::abs(rect.LocalScale.x) > 1e-6f) start.ParentScale.x = rect.Scale.x / rect.LocalScale.x;
								if (std::abs(rect.LocalScale.y) > 1e-6f) start.ParentScale.y = rect.Scale.y / rect.LocalScale.y;
							}
							start.ParentScale *= units;
						} else if (const auto* p = registry.try_get<Transform2DComponent>(parent)) {
							start.ParentScale = { p->Scale.x, p->Scale.y };
							start.ParentRotation = p->Rotation;
						}
						continue;
					}
					const Transform3DComponent& t = registry.get<Transform3DComponent>(entity);
					start.Local = { t.Position, t.Rotation, t.Scale };
					const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
					if (hierarchy && hierarchy->Parent != entt::null && registry.valid(hierarchy->Parent))
						start.ParentWorld = Transform3DHierarchySystem::ComputeWorldMatrix(registry, hierarchy->Parent);
					const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(registry, entity);
					start.WorldPosition = glm::vec3(world[3]);
					start.WorldRotation = glm::quat_cast(glm::mat3(glm::normalize(glm::vec3(world[0])), glm::normalize(glm::vec3(world[1])), glm::normalize(glm::vec3(world[2]))));
				}
				const Gizmo::Ray ray = Gizmo::PointRay(view, point);
				const int axis = Gizmo::AxisOf(m_GizmoHandle), normal = Gizmo::PlaneNormalOf(m_GizmoHandle);
				m_GizmoT0 = 0;
				m_GizmoHit0 = m_GizmoFrame.Origin;
				if (m_Tool == Gizmo::Tool::Rect) Gizmo::PlaneHit(ray, m_GizmoFrame.Origin, m_GizmoFrame.Axes[2], m_GizmoHit0);
				else if (m_Tool == Gizmo::Tool::Rotate && axis >= 0) Gizmo::PlaneHit(ray, m_GizmoFrame.Origin, m_GizmoFrame.Axes[size_t(axis)], m_GizmoHit0);
				else if (axis >= 0) Gizmo::AxisParameter(ray, m_GizmoFrame.Origin, m_GizmoFrame.Axes[size_t(axis)], m_GizmoT0);
				else if (normal >= 0) Gizmo::PlaneHit(ray, m_GizmoFrame.Origin, m_GizmoFrame.Axes[size_t(normal)], m_GizmoHit0);
				m_Host.Invalidate();
				return true;
			}

			void DragGizmo(Document& document, const glm::vec2& point, bool snap) {
				Gizmo::View view;
				if (!MakeView(document, view)) return;
				Scene& scene = *m_Host.Context().GetEditedScene();
				auto& registry = scene.GetRegistry();
				if (!UseCanvas(view, registry, m_DragCanvas)) return;
				const Gizmo::Ray ray = Gizmo::PointRay(view, point);
				const Gizmo::Frame& frame = m_GizmoFrame;
				const int axis = Gizmo::AxisOf(m_GizmoHandle), normal = Gizmo::PlaneNormalOf(m_GizmoHandle);
				glm::vec3 move(0);
				glm::quat turn(1, 0, 0, 0);
				glm::vec3 factor(1);
				float turnAngle = 0;
				if (m_Tool == Gizmo::Tool::Rect) {
					glm::vec3 hit;
					if (!Gizmo::PlaneHit(ray, frame.Origin, frame.Axes[2], hit)) return;
					move = hit - m_GizmoHit0;
					if (snap) {
						move.x = Gizmo::Snap(move.x, Preferences::Get().GridSizeX);
						move.y = Gizmo::Snap(move.y, Preferences::Get().GridSizeY);
					}
				} else if (m_Tool == Gizmo::Tool::Translate) {
					const auto snapped = [&](int i, float delta) {
						if (!snap) return delta;
						const auto& prefs = Preferences::Get();
						if (!m_PlanarDrag) return Gizmo::Snap(delta, prefs.GridSizeX);
						const float start = glm::dot(frame.Origin, frame.Axes[size_t(i)]);
						return Gizmo::Snap(start + delta, i == 1 ? prefs.GridSizeY : prefs.GridSizeX) - start;
					};
					float t = 0;
					glm::vec3 hit;
					if (axis >= 0 && Gizmo::AxisParameter(ray, frame.Origin, frame.Axes[size_t(axis)], t))
						move = frame.Axes[size_t(axis)] * snapped(axis, t - m_GizmoT0);
					else if (normal >= 0 && Gizmo::PlaneHit(ray, frame.Origin, frame.Axes[size_t(normal)], hit)) {
						for (int i = 0; i < 3; ++i) {
							if (i == normal) continue;
							const float along = glm::dot(hit - m_GizmoHit0, frame.Axes[size_t(i)]);
							move += frame.Axes[size_t(i)] * snapped(i, along);
						}
					}
					else return;
				} else if (m_Tool == Gizmo::Tool::Rotate) {
					glm::vec3 hit;
					if (axis < 0 || !Gizmo::PlaneHit(ray, frame.Origin, frame.Axes[size_t(axis)], hit)) return;
					float angle = Gizmo::AngleAround(frame.Axes[size_t(axis)], m_GizmoHit0 - frame.Origin, hit - frame.Origin);
					if (snap) angle = Gizmo::Snap(angle, glm::radians(Preferences::Get().RotationSnapDegrees));
					turn = glm::angleAxis(angle, frame.Axes[size_t(axis)]);
					turnAngle = angle;
				} else {
					if (m_GizmoHandle == Gizmo::Handle::Uniform) factor = glm::vec3(std::max(.01f, 1 + (point.x - m_GizmoPoint.x) * .01f));
					else {
						float t = 0;
						if (axis < 0 || std::abs(m_GizmoT0) < 1e-4f || !Gizmo::AxisParameter(ray, frame.Origin, frame.Axes[size_t(axis)], t)) return;
						factor[axis] = t / m_GizmoT0;
					}
					if (snap) {
						const float step = Preferences::Get().ScaleSnap;
						for (int i = 0; i < 3; ++i)
							if (axis == i || m_GizmoHandle == Gizmo::Handle::Uniform)
								factor[i] = std::max(step, Gizmo::Snap(factor[i], step));
					}
				}
				if (m_PlanarDrag) {
					AlignUI(scene, view, axis, move, factor);
					Apply2DDrag(scene, move, turnAngle, factor);
					m_GizmoFrameLive = frame;
					m_GizmoFrameLive.Origin = frame.Origin + move;
					if (m_Tool == Gizmo::Tool::Rotate && m_Local) for (glm::vec3& a : m_GizmoFrameLive.Axes) a = turn * a;
					return;
				}
				for (const GizmoStart& start : m_GizmoStart) {
					if (!scene.IsValid(start.Entity) || !registry.all_of<Transform3DComponent>(start.Entity)) continue;
					Transform3DComponent& t = registry.get<Transform3DComponent>(start.Entity);
					const glm::mat4 toLocal = glm::inverse(start.ParentWorld);
					if (m_Tool == Gizmo::Tool::Translate) t.Position = glm::vec3(toLocal * glm::vec4(start.WorldPosition + move, 1));
					else if (m_Tool == Gizmo::Tool::Rotate) {
						const glm::mat3 parent(glm::normalize(glm::vec3(start.ParentWorld[0])), glm::normalize(glm::vec3(start.ParentWorld[1])), glm::normalize(glm::vec3(start.ParentWorld[2])));
						t.SetLocalRotationQuat(glm::normalize(glm::inverse(glm::quat_cast(parent)) * turn * start.WorldRotation));
					}
					else t.Scale = start.Local.Scale * factor;
					scene.MarkTransformDirty(start.Entity);
				}
				m_GizmoFrameLive = frame;
				m_GizmoFrameLive.Origin = frame.Origin + move;
				if (m_Tool == Gizmo::Tool::Rotate && m_Local) for (glm::vec3& a : m_GizmoFrameLive.Axes) a = turn * a;
				Transform3DHierarchySystem::Propagate(scene);
			}

			void DropAsset(Document& document, const glm::vec2& point) {
				Gizmo::View view;
				if (!MakeView(document, view)) return;
				const auto ray = Gizmo::PointRay(view, point);
				PlaceAssets(m_Host, entt::null, &ray);
			}

			// One undo step for the whole drag: "Move Crate", "Rotate 3 Entities".
			void EndGizmoDrag() {
				Scene& scene = *m_Host.Context().GetEditedScene();
				auto& registry = scene.GetRegistry();
				const char* verb2D = m_Tool == Gizmo::Tool::Rect ? "Resize " : m_Tool == Gizmo::Tool::Translate ? "Move " : m_Tool == Gizmo::Tool::Rotate ? "Rotate " : "Scale ";
				if (m_PlanarDrag) {
					// One TransformEditCommand for the drag, as every 2D gizmo step.
					std::vector<TransformEditCommand::Entry> entries;
					for (const GizmoStart& start : m_GizmoStart) {
						if (!scene.IsValid(start.Entity)) continue;
						const EntityTransformSnapshot after = CaptureEntityTransform(scene, start.Entity);
						if (EntityTransformsDiffer(start.Before2D, after)) entries.push_back({ start.Id, start.Before2D, after });
					}
					if (!entries.empty()) {
						const std::string subject = entries.size() == 1 ? EntityName(scene, m_GizmoStart[0].Entity) : std::to_string(entries.size()) + " Entities";
						m_Host.Context().Record(std::make_unique<TransformEditCommand>(std::move(entries), verb2D + subject));
					}
					m_GizmoStart.clear();
					m_Host.Invalidate();
					return;
				}
				std::vector<std::unique_ptr<EditCommand>> steps;
				for (const GizmoStart& start : m_GizmoStart) {
					if (!scene.IsValid(start.Entity) || !registry.all_of<Transform3DComponent>(start.Entity)) continue;
					const Transform3DComponent& t = registry.get<Transform3DComponent>(start.Entity);
					const Transform3DEditCommand::State after{ t.Position, t.Rotation, t.Scale };
					if (after == start.Local) continue;
					steps.push_back(std::make_unique<Transform3DEditCommand>(start.Id, start.Local, after));
				}
				const char* verb = m_Tool == Gizmo::Tool::Translate ? "Move " : m_Tool == Gizmo::Tool::Rotate ? "Rotate " : "Scale ";
				const std::string subject = steps.size() == 1 ? EntityName(scene, m_GizmoStart[0].Entity) : std::to_string(steps.size()) + " Entities";
				if (!steps.empty()) m_Host.Context().Record(std::make_unique<CompositeCommand>(verb + subject, std::move(steps)));
				m_GizmoStart.clear();
				m_Host.Invalidate();
			}

			void LogHandles() {
				Document& document = *m_Host.Context().GetDocument();
				Gizmo::View view;
				const std::vector<EntityHandle> targets = GizmoTargets();
				Gizmo::Frame frame;
				if (targets.empty() || !MakeView(document, view) || !MakeFrame(view, targets[0], frame)) { FNK_CORE_INFO_TAG("UIEditor", "handles: none"); return; }
				const float scale = m_Host.Context().GetUIScale();
				const auto* window = Application::GetWindow();
				const float width = window ? float(window->GetWidth()) : 1, height = window ? float(window->GetHeight()) : 1;
				const char* names[] = { "x", "y", "z" };
				std::string out;
				char line[96];
				if (m_Tool == Gizmo::Tool::Rect && view.Flat) {
					for (const auto& edge : Gizmo::Edges) {
						const auto uv = (glm::vec2(edge) + 1.f) * .5f;
						const auto offset = glm::mix(frame.Min, frame.Max, uv);
						glm::vec2 at{};
						if (!Gizmo::Project(view, frame.Origin + frame.Axes[0] * offset.x + frame.Axes[1] * offset.y, at)) continue;
						std::snprintf(line, sizeof line, "rect %d %d %.4f %.4f\n", edge.x, edge.y, at.x * scale / width, at.y * scale / height);
						out += line;
					}
				}
				else for (int i = 0; i < (view.Flat ? 2 : 3); ++i) {
					glm::vec2 mid, tip;
					const float along = m_Tool == Gizmo::Tool::Rotate ? 0.f : .7f;
					glm::vec3 point = frame.Origin + frame.Axes[size_t(i)] * frame.Length * along;
					if (m_Tool == Gizmo::Tool::Rotate) {
						// A point on the circle around axis i (the Z ring only in 2D).
						const int u = i == 0 ? 1 : 0;
						point = frame.Origin + frame.Axes[size_t(view.Flat ? 0 : u)] * frame.Length;
					}
					if (!Gizmo::Project(view, point, mid)) continue;
					(void)tip;
					std::snprintf(line, sizeof line, "handle %s %.4f %.4f\n", names[i], mid.x * scale / width, mid.y * scale / height);
					out += line;
				}
				glm::vec2 origin;
				if (Gizmo::Project(view, frame.Origin, origin)) {
					std::snprintf(line, sizeof line, "handle origin %.4f %.4f\n", origin.x * scale / width, origin.y * scale / height);
					out += line;
				}
				FNK_CORE_INFO_TAG("UIEditor", "{}", out);
			}

			Key Part(Key n) const { return m_First + n; }

			static Kit::ToolItem& AddItem(Kit::Toolbar& bar, Kit::ToolKind kind, Kit::Icon icon = {}, std::string text = {}, std::string tooltip = {}) {
				Kit::ToolItem& item = bar.Items.emplace_back();
				item.Type = kind;
				item.Glyph = icon;
				item.Text = std::move(text);
				item.Tooltip = std::move(tooltip);
				return item;
			}

			static constexpr Key k_StatsBox = 4, k_StatsBody = 8, k_StatsValue = 50, k_LogsBox = 80, k_LogScroll = 84;
			static constexpr float k_HeaderHeight = 29, k_LineHeight = 20, k_Inset = 12, k_GroupGap = 6;
			struct Metric {
				std::string_view Label;
				std::string Value;
				bool Separator = false;
			};

			float StatsHeight() const {
				float height = k_HeaderHeight + 8;
				for (const auto& metric : m_Metrics)
					if (!metric.Value.empty()) height += k_LineHeight + (metric.Separator ? k_GroupGap : 0);
				return height;
			}

			static std::string Count(uint64_t value) {
				std::string digits = std::to_string(value);
				for (size_t i = digits.size(); i > 3; i -= 3) digits.insert(i - 3, 1, ',');
				return digits;
			}

			void ReadStats(const ViewTexture& view) {
				auto& context = m_Host.Context();
				const auto geometry = view.IsValid() ? CameraTextures::GetGeometry(*view.Owner, view.Camera, view.Is3D) : RenderGeometryStats{};
				float renderMs = 0;
#if FUNKE_WITH_2D
				if (auto* app = Application::GetInstance())
					if (auto* renderer = app->GetRenderer2D()) renderMs = renderer->GetRenderLoopDuration();
#endif
				const auto memory = Platform::QueryProcessMemory();
				const auto mb = [](uint64_t bytes) { return bytes ? std::format("{:.1f} MB", bytes / 1048576.0) : "n/a"; };
				m_Metrics = {{
					{ "FPS:", std::format("{:.1f}", context.GetFps()) },
					{ "CPU main:", std::format("{:.1f} ms", context.GetFrameMs()) },
					{ "Render thread:", std::format("{:.1f} ms", renderMs) },
					{ "Tris:", Count(geometry.Triangles) },
					{ "Verts:", Count(geometry.Vertices) },
					{ "Shadow tris:", geometry.ShadowTriangles ? Count(geometry.ShadowTriangles) : "" },
					{ "Screen:", std::format("{} x {}", view.Width, view.Height), true },
					{ "Resident:", mb(memory.ResidentBytes), true },
					{ "Private:", mb(memory.PrivateBytes) },
					{ "Audio Playing:", std::to_string(AudioManager::IsInitialized() ? AudioManager::GetActiveSoundCount() : 0u), true },
					{ "Entities:", std::to_string(context.GameEntityCount()) }
				}};
				m_Clock = 0;
			}

			void UpdateOverlays(Document& document, EditorContext& context) {
				if (m_Stats && m_Clock >= .25f) {
					const float height = StatsHeight();
					ReadStats(context.GetGameView());
					if (height != StatsHeight()) m_Host.Invalidate();
					for (size_t i = 0; i < m_Metrics.size(); ++i)
						if (!m_Metrics[i].Value.empty()) document.SetText(Part(k_StatsValue + i), m_Metrics[i].Value);
				}
				if (!m_Logs) return;
				ScrollMetrics scroll;
				if (m_ScrollLogs && document.GetScroll(Part(k_LogScroll), scroll)) {
					document.SetScroll(Part(k_LogScroll), scroll.Limit);
					m_ScrollLogs = false;
				}
				if (context.GetLogs().GameRevision() != m_LogRevision) m_Host.Invalidate();
			}

			void AddOverlay(WidgetTree& tree, Key id, std::string_view title, float right, float top, float width, float height) {
				Widget box = MakeWidget(Part(id), Part(1), Kind::Stack);
				box.AlignX = 1;
				box.X = -right;
				box.Y = top;
				box.Width = width;
				box.Height = height;
				box.Radius = 6;
				box.Background = 0x171717c7;
				box.BorderWidth = 1;
				box.BorderColor = 0xffffff20;
				box.Options = ClipChildren;
				tree.Add(box);
				Widget label = MakeLabel(Part(id + 1), box.Id, 0xebebebff, 15);
				label.AlignY = 0;
				label.X = k_Inset;
				label.Y = 7;
				tree.Add(label, title);
				Widget rule = MakeWidget(Part(id + 2), box.Id, Kind::Box);
				rule.X = k_Inset;
				rule.Y = k_HeaderHeight - 1;
				rule.Width = std::max(1.f, width - 2 * k_Inset);
				rule.Height = 1;
				rule.Background = 0xffffff20;
				tree.Add(rule);
			}

			void BuildStats(WidgetTree& tree, float width, float height, float fullHeight) {
				Widget scroll = MakeWidget(Part(k_StatsBox + 3), Part(k_StatsBox), Kind::Scroll);
				scroll.Y = k_HeaderHeight;
				scroll.Height = std::max(1.f, height - k_HeaderHeight);
				tree.Add(scroll);
				Widget body = MakeWidget(Part(k_StatsBody), scroll.Id, Kind::Stack);
				body.Height = fullHeight - k_HeaderHeight;
				tree.Add(body);
				float y = 4;
				for (size_t i = 0; i < m_Metrics.size(); ++i) {
					if (m_Metrics[i].Value.empty()) continue;
					if (m_Metrics[i].Separator) {
						Widget rule = MakeWidget(Part(30 + i), body.Id, Kind::Box);
						rule.X = k_Inset;
						rule.Y = y + k_GroupGap * .5f;
						rule.Width = std::max(1.f, width - 2 * k_Inset);
						rule.Height = 1;
						rule.Background = 0xffffff20;
						tree.Add(rule);
						y += k_GroupGap;
					}
					Widget row = MakeWidget(Part(10 + i), body.Id, Kind::Row);
					row.X = k_Inset;
					row.Y = y;
					row.Width = std::max(1.f, width - 2 * k_Inset);
					row.Height = k_LineHeight;
					row.Gap = 6;
					tree.Add(row);
					Widget name = MakeLabel(Part(65 + i), row.Id, 0xebebebff, 15);
					name.Width = 0;
					tree.Add(name, m_Metrics[i].Label);
					tree.Add(MakeLabel(Part(k_StatsValue + i), row.Id, 0xebebebff, 15), m_Metrics[i].Value);
					y += k_LineHeight;
				}
			}

			void BuildLogs(WidgetTree& tree, const std::vector<LogLine>& lines, float width, float height) {
				if (lines.empty()) {
					Widget empty = MakeLabel(Part(k_LogsBox + 3), Part(k_LogsBox), 0xa2a2a2ff, 15);
					empty.X = k_Inset;
					empty.AlignY = 0;
					empty.Y = k_HeaderHeight + 3;
					tree.Add(empty, "(no log entries yet)");
					return;
				}
				Widget scroll = MakeWidget(Part(k_LogScroll), Part(k_LogsBox), Kind::Scroll);
				scroll.X = k_Inset;
				scroll.Y = k_HeaderHeight + 5;
				scroll.Width = std::max(1.f, width - 2 * k_Inset);
				scroll.Height = std::max(1.f, height - scroll.Y - 8);
				tree.Add(scroll);
				Widget column = MakeWidget(Part(k_LogScroll + 1), scroll.Id, Kind::Column);
				column.Height = -1;
				column.Gap = 4;
				tree.Add(column);
				static constexpr const char* tags[] = { "TRC", "INF", "WRN", "ERR", "CRT" };
				static constexpr uint32_t colors[] = { 0xa6a6a6ff, 0xebebebff, 0xffd94dff, 0xff6666ff, 0xff3333ff };
				for (size_t i = 0; i < lines.size(); ++i) {
					const size_t level = std::min(size_t(lines[i].Level), std::size(tags) - 1);
					Widget text = MakeLabel(Part(100 + i), column.Id, colors[level], 15);
					text.Width = 0;
					text.AlignY = 0;
					text.Overflow = TextOverflow::Wrap;
					tree.Add(text, std::format("[{}] {}", tags[level], lines[i].Text));
				}
			}

			void BuildOverlays(WidgetTree& tree, const ViewTexture& view, float pictureWidth, float pictureHeight) {
				if (!m_Stats && !m_Logs) return;
				const float width = pictureWidth > 0 ? pictureWidth : m_FrameWidth;
				const float height = pictureHeight > 0 ? pictureHeight : m_FrameHeight;
				const float right = (m_FrameWidth - width) * .5f + 8;
				float top = (m_FrameHeight - height) * .5f + 8;
				const float available = std::max(1.f, width - 16);
				float remaining = std::max(1.f, height - 16);
				auto& context = m_Host.Context();
				std::vector<LogLine> lines;
				if (m_Logs) {
					const auto revision = m_LogRevision;
					lines = context.GetLogs().GameSnapshot(m_LogRevision);
					if (!lines.empty() && revision != m_LogRevision) {
						ScrollMetrics scroll;
						m_ScrollLogs = !context.GetDocument()->GetScroll(Part(k_LogScroll), scroll) || scroll.Offset >= scroll.Limit - 1;
					}
				}
				if (m_Stats) {
					if (m_Metrics.front().Value.empty() || m_Clock >= .25f) ReadStats(view);
					const float full = StatsHeight();
					const float h = std::min(full, std::max(1.f, remaining - (m_Logs ? 64 : 0)));
					const float w = std::min(available, 140.f);
					AddOverlay(tree, k_StatsBox, "Statistics", right, top, w, h);
					BuildStats(tree, w, h, full);
					top += h + 8;
					remaining -= h + 8;
				}
				if (m_Logs) {
					const float w = std::min(available, lines.empty() ? 112.f : 444.f);
					const float h = std::min(std::max(1.f, remaining), lines.empty() ? 56.f : 262.f);
					AddOverlay(tree, k_LogsBox, "Logs", right, top, w, h);
					BuildLogs(tree, lines, w, h);
				}
			}

			Transform3DComponent* CameraTransform() {
				const ViewTexture& view = m_Host.Context().GetEditorView();
				if (!view.IsValid()) return nullptr;
				return view.Owner->GetRegistry().try_get<Transform3DComponent>(view.Camera);
			}

			// The orbit (pivot, distance, yaw, pitch) from where the camera is, looking ten units ahead.
			void EnsureOrbit() {
				if (m_HasOrbit) return;
				Transform3DComponent* transform = CameraTransform();
				if (!transform) return;
				const glm::vec3 forward = glm::normalize(glm::quat(glm::radians(transform->Rotation)) * glm::vec3(0, 0, -1));
				m_Distance = 10;
				m_Pivot = transform->Position + forward * m_Distance;
				m_Pitch = glm::degrees(std::asin(std::clamp(forward.y, -1.f, 1.f)));
				m_Yaw = glm::degrees(std::atan2(-forward.x, -forward.z));
				m_HasOrbit = true;
			}

			glm::quat Orientation() const {
				return glm::angleAxis(glm::radians(m_Yaw), glm::vec3(0, 1, 0)) * glm::angleAxis(glm::radians(m_Pitch), glm::vec3(1, 0, 0));
			}

			void ApplyCamera() {
				Transform3DComponent* transform = CameraTransform();
				if (!transform) return;
				const glm::quat q = Orientation();
				transform->Position = m_Pivot - (q * glm::vec3(0, 0, -1)) * m_Distance;
				transform->SetLocalRotationQuat(q);
				EditorViewPose& pose = m_Host.Context().GetViewPose();
				pose.Has3D = true;
				pose.Pivot = m_Pivot;
				pose.Distance = m_Distance;
				pose.Yaw = m_Yaw;
				pose.Pitch = m_Pitch;
			}

			void Navigate(Document& document, float dt, const Vec2& mouse, const Vec2& pointer) {
				const ViewTexture& view = m_Host.Context().GetEditorView();
				if (!view.IsValid()) return;
				// Preferences > Editor Camera.
				const Preferences::Camera& prefs = Preferences::Get().Camera3D;
				if (auto* camera = view.Owner->GetRegistry().try_get<Camera3DComponent>(view.Camera)) {
					camera->FieldOfView = prefs.FieldOfView;
					camera->NearClip = std::clamp(m_Distance * .01f, .01f, 1.f);
					camera->FarClip = camera->NearClip * 100000;
				}
				const float px = pointer.x, py = pointer.y;
				Rect image{};
				const bool over = document.GetBounds(Part(3), image) && image.Contains(px, py) && TopmostAt(document, px, py) == Part(3)
					&& !document.FocusedField();
				m_PointerOverImage = over;
				const Vec2 delta = mouse - m_LastMouse;
				m_LastMouse = mouse;
				if (m_Shown2D) { Navigate2D(document, over, px, py, image, mouse, delta); return; }
				if (m_Drag == Drag::None && over) {
					if (PanelInput::GetMouseDown(MouseButton::Right)) m_Drag = Drag::Orbit;
					else if (PanelInput::GetMouseDown(MouseButton::Middle)) m_Drag = Drag::Pan;
					else if (PanelInput::GetMouseDown(MouseButton::Left)) {
						if (BeginGizmoDrag(document, { px, py })) m_Drag = Drag::Gizmo;
						else { m_Drag = Drag::Click; m_ClickStart = mouse; }
					}
					if (const float wheel = PanelInput::ScrollValue(); wheel != 0) {
						EnsureOrbit();
						m_Distance = std::clamp(m_Distance * std::pow(.85f, wheel * prefs.ZoomSensitivity), .05f, 5000.f);
						ApplyCamera();
					}
				}
				switch (m_Drag) {
				case Drag::Orbit: {
					if (!PanelInput::GetMouse(MouseButton::Right)) { m_Drag = Drag::None; break; }
					EnsureOrbit();
					// Orbit turns around the pivot; Fly (and Auto without a selection) turns the camera where it stands.
					const bool fly = prefs.Mode == Preferences::Navigation::Fly
						|| (prefs.Mode == Preferences::Navigation::Auto && m_Host.Context().GetSelection() == entt::null);
					const glm::vec3 eye = m_Pivot - (Orientation() * glm::vec3(0, 0, -1)) * m_Distance;
					const float look = .25f * prefs.LookSensitivity;
					m_Yaw -= delta.x * look * (prefs.InvertLookX ? -1.f : 1.f);
					m_Pitch = std::clamp(m_Pitch - delta.y * look * (prefs.InvertLookY ? -1.f : 1.f), -89.f, 89.f);
					const glm::quat q = Orientation();
					if (fly) m_Pivot = eye + (q * glm::vec3(0, 0, -1)) * m_Distance;
					// WASD while held: the pivot moves with the camera.
					const glm::vec3 up = prefs.FlyWorldUp ? glm::vec3(0, 1, 0) : q * glm::vec3(0, 1, 0);
					glm::vec3 move(0);
					if (PanelInput::GetKey(KeyCode::W)) move += q * glm::vec3(0, 0, -1);
					if (PanelInput::GetKey(KeyCode::S)) move -= q * glm::vec3(0, 0, -1);
					if (PanelInput::GetKey(KeyCode::D)) move += q * glm::vec3(1, 0, 0);
					if (PanelInput::GetKey(KeyCode::A)) move -= q * glm::vec3(1, 0, 0);
					if (PanelInput::GetKey(KeyCode::E)) move += up;
					if (PanelInput::GetKey(KeyCode::Q)) move -= up;
					const bool boost = PanelInput::GetKey(KeyCode::LeftShift) || PanelInput::GetKey(KeyCode::RightShift);
					// Move speed is the speed at a focus distance of 10 units when it scales with distance.
					const float speed = prefs.MoveSpeed * (prefs.ScaleSpeedWithDistance ? std::max(.2f, m_Distance / 10) : 1.f) * m_SpeedScale
						* (boost ? prefs.BoostMultiplier : 1.f);
					m_Pivot += move * speed * dt;
					ApplyCamera();
					break;
				}
				case Drag::Pan: {
					if (!PanelInput::GetMouse(MouseButton::Middle)) { m_Drag = Drag::None; break; }
					EnsureOrbit();
					const glm::quat q = Orientation();
					const float scale = m_Distance * .0018f * std::sqrt(m_SpeedScale) * prefs.PanSensitivity;
					m_Pivot += (q * glm::vec3(-delta.x * scale, delta.y * scale, 0));
					ApplyCamera();
					break;
				}
				case Drag::Gizmo: {
					const bool snap = SnapForTool();
					if (px >= 0 && py >= 0) DragGizmo(document, pointer, snap);
					if (!PanelInput::GetMouse(MouseButton::Left)) { m_Drag = Drag::None; EndGizmoDrag(); }
					break;
				}
				case Drag::Click:
					if (PanelInput::GetMouse(MouseButton::Left)) break;
					m_Drag = Drag::None;
					if (glm::length(mouse - m_ClickStart) < 5 && over) Pick(px, py, image);
					break;
				case Drag::Marquee: case Drag::None: break;
				}
			}

			// The front widget under the point, past the empty full-screen popup layer.
			static Key TopmostAt(const Document& document, float x, float y) {
				Key keys[64];
				const size_t count = std::min(document.HitTestAll(x, y, keys), std::size(keys));
				// The snackbar, gizmo paths and camera icons draw over the image but take no input.
				for (size_t i = 0; i < count; ++i)
					if (!(keys[i] >= CanvasEdit::k_OverlayFirst && keys[i] < CanvasEdit::k_OverlayLimit)
						&& keys[i] != k_OverlayKey && !(keys[i] >= k_ToastKey && keys[i] <= k_ToastTextKey)
						&& !(keys[i] >= k_EditorViewFirst + k_GizmoKeys && keys[i] <= k_EditorViewFirst + k_OverlayEnd)) return keys[i];
				return 0;
			}

			// The nearest entity under the point, by the engine's 3D picker (mesh bounds, proxy boxes for cameras and lights).
			struct ViewPick {
				Scene* Owner = nullptr;
				uint64_t SelectionRevision = 0, SceneRevision = 0;
				Vec2 Mouse{};
				bool Modifier = false;
				glm::vec3 Origin{}, Direction{};
				std::vector<EntityHandle> Front;
				std::vector<std::pair<float, EntityHandle>> MeshHits;
				std::chrono::steady_clock::time_point Started;
			} m_Pick;
			std::vector<EntityHandle> m_PickCycleStack;
			Vec2 m_PickCyclePosition{};
			std::unordered_map<uint64_t, float> m_ReportedDisplacement;

			void CancelPick() {
				if (!m_Pick.Owner) return;
				auto& context = m_Host.Context();
				if (!context.PendingSurfacePick) {
					if (auto* renderer = Application::GetInstance()->GetRenderer3D()) renderer->CancelSurfacePick();
				}
				context.PendingSurfacePick.reset();
				context.LastPick = "cancelled";
				m_Pick = {};
			}

			static bool SelectionModifier() {
				return PanelInput::GetKey(KeyCode::LeftControl) || PanelInput::GetKey(KeyCode::RightControl)
					|| PanelInput::GetKey(KeyCode::LeftShift) || PanelInput::GetKey(KeyCode::RightShift);
			}

			void ApplyPick(std::vector<EntityHandle> stack, const Vec2& mouse, bool modifier) {
				auto& context = m_Host.Context();
				if (stack.empty()) {
					if (!modifier) context.Select(entt::null);
				}
				else if (modifier) {
					auto selected = context.GetSelectedEntities();
					if (!std::erase(selected, stack.front())) selected.push_back(stack.front());
					context.SetSelection(std::move(selected));
				}
				else {
					context.Select(Viewport3D::CycleHit(stack, mouse, context.GetSelection(), m_PickCycleStack, m_PickCyclePosition));
					m_PickCycleStack = std::move(stack);
					m_PickCyclePosition = mouse;
					return;
				}
				m_PickCycleStack.clear();
			}

			void ResolvePick(EditorContext& context) {
				if (context.GetEditedScene() != m_Pick.Owner || context.IsEditorView2D()
					|| context.GetSelectionRevision() != m_Pick.SelectionRevision || context.GetSceneRevision() != m_Pick.SceneRevision) {
					CancelPick();
					return;
				}
				auto* renderer = Application::GetInstance()->GetRenderer3D();
				SurfacePickResult surface;
				auto status = !renderer ? SurfacePickStatus::Failed : context.PendingSurfacePick ? SurfacePickStatus::Pending
					: renderer->PollSurfacePick(surface);
				const bool timedOut = status == SurfacePickStatus::Pending;
				if (timedOut && std::chrono::steady_clock::now() - m_Pick.Started < std::chrono::milliseconds(500)) return;
				if (timedOut && !context.PendingSurfacePick) renderer->CancelSurfacePick();
				context.PendingSurfacePick.reset();
				Scene& scene = *m_Pick.Owner;
				if (status == SurfacePickStatus::Ready) Viewport3D::ReportDisplacement(scene, surface, m_ReportedDisplacement);
				std::erase_if(m_Pick.Front, [&](EntityHandle id) {
					return !scene.IsValid(id) || EditorVisibility::IsHidden(scene.GetRegistry(), id);
				});
				context.LastPick = Viewport3D::MergeSurfaceHits(scene, surface, status, timedOut,
					m_Pick.Origin, m_Pick.Direction, m_Pick.MeshHits, m_Pick.Front);
				std::erase_if(m_Pick.Front, [&](EntityHandle id) { return context.IsEditorOnly(id); });
				ApplyPick(std::move(m_Pick.Front), m_Pick.Mouse, m_Pick.Modifier);
				m_Pick = {};
			}

			void Pick(float px, float py, const Rect& image) {
				EditorContext& context = m_Host.Context();
				CancelPick();
				if (m_Shown2D) { Pick2D(px, py, image); return; }
				const ViewTexture& view = context.GetEditorView();
				if (!view.Owner || !view.Width || !view.Height) return;
				Scene& scene = *view.Owner;
				auto& registry = scene.GetRegistry();
				const auto* camera = registry.try_get<Camera3DComponent>(view.Camera);
				if (!camera || image.Width < 1 || image.Height < 1) return;
				Transform3DHierarchySystem::Propagate(scene);
				const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(registry, view.Camera);
				const glm::vec2 size(float(view.Width), float(view.Height));
				const glm::vec2 point((px - image.X) / image.Width * size.x, (py - image.Y) / image.Height * size.y);
				const Camera3DRay ray = Camera3DComponent::ScreenPointToRay(world, *camera, point, size);
				std::vector<EntityHandle> hits;
				// Hit-test from the top layer down, using the same camera and canvas planes as rendering.
				TransformHierarchySystem::Propagate(scene);
				ComputeUILayout(scene);
				const auto vp = camera->GetProjectionMatrix(size.x / size.y) * Camera3DComponent::ViewFromWorld(world);
				const Vec2 ndc(2 * point.x / size.x - 1, 1 - 2 * point.y / size.y);
				const auto& settings = Preferences::Get().View3D;
				const bool showUI = settings.ShouldDrawScreenUI(true, context.IsPlaying());
				Vec2 xy;
				if (WorldUI::ProjectPointer(vp, ndc, xy)) {
					EntityPicker::PickEntitiesAtPoint(scene, xy, hits, /*pixelPrecise*/ true);
					std::erase_if(hits, [&](EntityHandle id) {
						return context.IsEditorOnly(id) || EditorVisibility::IsHidden(registry, id)
							|| CanvasRoot(registry, id) != entt::null || (!showUI && registry.all_of<RectTransform2DComponent>(id));
					});
				}
				std::vector<std::pair<EntityHandle, int>> order;
				if (settings.ShowUI) UIDrawOrder::Build(registry, order);
				for (auto it = order.rbegin(); it != order.rend(); ++it) {
					const auto id = it->first;
					const auto canvas = CanvasRoot(registry, id);
					if (canvas == entt::null || context.IsEditorOnly(id) || EditorVisibility::IsHidden(registry, id)) continue;
					Vec2 local;
					if (WorldUI::ProjectPointer(vp * WorldUI::CanvasToWorld(registry, canvas), ndc, local)
						&& UIDrawOrder::HitTest(registry, id, registry.get<RectTransform2DComponent>(id), local)) {
						hits.push_back(id);
					}
				}
				const bool modifier = SelectionModifier();
				std::vector<std::pair<float, EntityHandle>> meshes;
				EntityPicker3D::PickAllHits(scene, ray.Origin, ray.Direction, meshes);
				if (Viewport3D::NeedsSurfacePick(scene)) {
					m_Pick = { &scene, context.GetSelectionRevision(), context.GetSceneRevision(), { px, py }, modifier,
						ray.Origin, ray.Direction, std::move(hits), std::move(meshes), std::chrono::steady_clock::now() };
					context.PendingSurfacePick = glm::vec2(ndc.x, ndc.y);
					context.LastPick = "pending";
					return;
				}
				for (const auto& [t, id] : meshes) {
					if (!context.IsEditorOnly(id) && !EditorVisibility::IsHidden(registry, id)
						&& WorldUI::FindRoot(registry, id) == entt::null) hits.push_back(id);
				}
				context.LastPick = "bounds";
				ApplyPick(std::move(hits), { px, py }, modifier);
			}

			// The 2D view glides to the selection unless now is set.
			void Frame(bool now = false) {
				EditorContext& context = m_Host.Context();
				const EntityHandle selected = context.GetSelection();
				Scene* scene = context.GetEditedScene();
				if (!scene || selected == entt::null || !scene->IsValid(selected)) {
					m_Host.ShowStatus("Select an entity to frame it");
					return;
				}
				if (m_Shown2D || !scene->GetRegistry().all_of<Transform3DComponent>(selected)) { Frame2D(*scene, selected, now); return; }
				EnsureOrbit();
				Transform3DHierarchySystem::Propagate(*scene);
				const LocalBounds3D bounds = EntityPicker3D::GetHierarchyBounds(*scene, selected);
				const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(scene->GetRegistry(), selected);
				m_Pivot = glm::vec3(world * glm::vec4(bounds.Center, 1));
				const glm::vec3 extent = glm::vec3(glm::length(glm::vec3(world[0])), glm::length(glm::vec3(world[1])), glm::length(glm::vec3(world[2]))) * bounds.HalfExtents;
				m_Distance = std::clamp(glm::length(extent) * 3.f, 1.5f, 2000.f);
				ApplyCamera();
			}

			void ResetView() {
				EditorContext& context = m_Host.Context();
				if (m_Shown2D) {
					Scene* scene = context.GetEditedScene();
					const auto* camera = scene ? scene->GetMainCamera() : nullptr;
					if (!camera) return;
					const Vec2 position = camera->GetPosition();
					m_Center = { position.x, position.y };
					m_HalfHeight = std::clamp(camera->GetOrthographicSize() * camera->GetZoom(), k_MinHalfHeight, k_MaxHalfHeight);
					Apply2D();
					return;
				}
				const ViewTexture& game = context.GetGameView();
				Transform3DComponent* transform = CameraTransform();
				if (!transform || !game.IsValid() || !game.Is3D) return;
				const glm::mat4 world = Transform3DHierarchySystem::ComputeWorldMatrix(game.Owner->GetRegistry(), game.Camera);
				Vec3 position, rotation, scale;
				Transform3DComponent::Decompose(world, position, rotation, scale);
				transform->Position = position;
				transform->Rotation = rotation;
				m_HasOrbit = false;
				EnsureOrbit();
				ApplyCamera();
			}

			// ---- 2D mode ----

			static constexpr float k_MinHalfHeight = .05f, k_MaxHalfHeight = 1000.f;

			EditorViewSettings& ViewSettings() const {
				return m_Shown2D && !m_Preview.IsOpen() ? Preferences::Get().View2D : Preferences::Get().View3D;
			}
			bool GridOn() const { return ViewSettings().ShowGrid; }

			// Switches the Editor View between the 3D camera and the 2D one; each keeps its own pose.
			void SetMode2D(bool view2D) {
				EditorContext& context = m_Host.Context();
				if (!context.CanSwitchEditorView()) {
					m_Host.ShowStatus("This project has only one of the 2D and 3D modules", StatusTone::Warning);
					return;
				}
				if (m_Drag == Drag::Gizmo || m_Drag == Drag::Margin) return;
				if (!context.SetEditorView2D(view2D)) {
					m_Host.ShowStatus("The 2D editor camera could not be created", StatusTone::Error);
					return;
				}
				m_Shown2D = context.IsEditorView2D();
				ModeChanged();
				m_Host.ShowStatus(m_Shown2D ? "Editor View: 2D (right or middle drag pans, the wheel zooms, F frames)" : "Editor View: 3D");
			}

			void ModeChanged() {
				CancelPick();
				m_PickCycleStack.clear();
				m_Drag = Drag::None;
				m_Hover = Gizmo::Handle::None;
				m_GizmoPaths = {};
				m_CameraIcons.clear();
				RestorePose();
				SyncToolItems();
				m_Host.Invalidate();
			}

			// Each scene starts at the XY origin in 2D and frames its meshes in 3D.
			void RestorePose() {
				if (m_Game) return;
				EditorContext& context = m_Host.Context();
				m_Shown2D = context.IsEditorView2D();
				EditorViewPose& pose = context.GetViewPose();
				if (m_Shown2D) {
					if (!pose.Has2D) {
						pose.Center = glm::vec2(0);
						pose.HalfHeight = context.IsEditingPrefab() ? 5.f : 30.f;
						pose.Has2D = true;
					}
					m_Center = pose.Center;
					m_HalfHeight = pose.HalfHeight;
					Apply2D();
					return;
				}
				if (!pose.Has3D) {
					pose.Yaw = -30;
					pose.Pitch = context.IsEditingPrefab() ? -13.f : -25.f;
					pose.Pivot = { 0, .5f, 0 };
					pose.Distance = 10;
					float radius;
					Scene* scene = context.GetEditedScene();
					if (scene && Viewport3D::SceneBounds(*scene, pose.Pivot, radius)) {
						const float halfFov = glm::radians(Preferences::Get().Camera3D.FieldOfView * .5f);
						const float padding = context.IsEditingPrefab() ? 1.33f : 1.2f;
						pose.Distance = std::clamp(padding * std::max(radius, .25f) / std::sin(halfFov), .05f, 5000.f);
					}
				}
				m_Pivot = pose.Pivot;
				m_Distance = pose.Distance;
				m_Yaw = pose.Yaw;
				m_Pitch = pose.Pitch;
				m_HasOrbit = true;
				ApplyCamera();
			}

			// Puts the 2D pose on the editor's Camera2D and remembers it.
			void Apply2D() {
				EditorContext& context = m_Host.Context();
				const ViewTexture& view = context.GetEditorView();
				if (!view.IsValid() || view.Is3D) return;
				auto& registry = view.Owner->GetRegistry();
				auto* transform = registry.try_get<Transform2DComponent>(view.Camera);
				auto* camera = registry.try_get<Camera2DComponent>(view.Camera);
				if (!transform || !camera) return;
				transform->Position = transform->LocalPosition = { m_Center.x, m_Center.y };
				transform->Rotation = transform->LocalRotation = 0;
				if (std::abs(camera->GetOrthographicSize() - m_HalfHeight) > 1e-6f) camera->SetOrthographicSize(m_HalfHeight);
				if (camera->GetZoom() != 1) camera->SetZoom(1);
				EditorViewPose& pose = context.GetViewPose();
				pose.Has2D = true;
				pose.Center = m_Center;
				pose.HalfHeight = m_HalfHeight;
			}

			// A canvas point over the image as a point of the XY plane.
			glm::vec2 WorldAt(float px, float py, const Rect& image) const {
				const float halfWidth = m_HalfHeight * image.Width / image.Height;
				return { m_Center.x + ((px - image.X) / image.Width * 2 - 1) * halfWidth, m_Center.y + (1 - (py - image.Y) / image.Height * 2) * m_HalfHeight };
			}

			static constexpr int k_Brush = k_ToolRect + 1, k_BrushMode = k_Brush + 1, k_BrushTexture = k_Brush + 2, k_BrushTint = k_Brush + 3;
			EditorBrush m_Brush;
			EditorToolStroke m_Stroke;
			bool m_Painting = false;
			std::string m_StrokeLabel;

			const ComponentInfo* BrushTool(bool require2D = true) const {
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if ((require2D && !m_Shown2D) || !scene || context.IsPlaying() || context.GetSelectedEntities().size() != 1
					|| !scene->IsValid(context.GetSelection())) return nullptr;
				return EditorTools::FindToolComponent(scene->GetEntity(context.GetSelection()));
			}

			void BuildBrushItems() {
				m_Toolbar.Items.resize(k_Brush);
				const auto* tool = BrushTool();
				if (!tool) return;
				AddItem(m_Toolbar, Kit::ToolKind::Toggle, {}, "Brush", "Paint " + tool->displayName).On = m_Painting;
				if (!m_Painting) return;
				for (int i = 0; i < k_Brush; ++i) m_Toolbar.Items[i].On = false;
				auto& mode = AddItem(m_Toolbar, Kit::ToolKind::Dropdown, {}, {}, "Brush mode");
				mode.Choices = "Paint\nErase\nRectangle";
				mode.Selected = int(m_Brush.Mode);
				auto path = m_Brush.Texture ? AssetRegistry::ResolvePath(m_Brush.Texture) : std::string();
				auto name = path.empty() ? std::string("Tileset") : Path::ToUtf8(Path::FromUtf8(path).filename());
				AddItem(m_Toolbar, Kit::ToolKind::Button, {}, name.size() > 19 ? "Texture" : name, path.empty() ? "Use component tileset" : path);
				AddItem(m_Toolbar, Kit::ToolKind::Button, {}, "Tint", "Brush color and opacity");
			}

			DevCommandResult BrushStroke(const std::vector<Vec2>& points) {
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene) return DevCommandResult::Error("no scene is open");
				if (context.IsPlaying()) return DevCommandResult::Error("the brush only edits in Edit mode");
				if (!context.OpeningScene().empty()) return DevCommandResult::Error("a scene is loading");
				const auto* tool = BrushTool(false);
				if (!tool) return DevCommandResult::Error("select one entity with a brush-capable component (e.g. Tilemap 2D) first");
				EndBrush(nullptr);
				if (!m_Stroke.Begin(scene->GetEntity(context.GetSelection()), *tool, m_Brush, points.front(), false, false, false))
					return DevCommandResult::Error("the stroke could not start");
				m_StrokeLabel = tool->displayName;
				for (size_t i = 1; i < points.size(); ++i) m_Stroke.Move(points[i]);
				const auto label = EndBrush(&points.back());
				return DevCommandResult::Ok(label.empty() ? "stroke changed no cells" : label);
			}

			std::string EndBrush(const Vec2* world) {
				if (!m_Stroke.IsActive()) return {};
				Scene* owner = nullptr;
				auto step = CommitEditorToolStroke(m_Stroke, world, m_StrokeLabel, owner);
				if (!step || owner != m_Host.Context().GetEditedScene()) return {};
				auto label = step->Label();
				m_Host.Context().Record(std::move(step));
				return label;
			}

			void Paint(const ComponentInfo& tool, bool over, Vec2 world) {
				auto& context = m_Host.Context();
				auto entity = context.GetEditedScene()->GetEntity(context.GetSelection());
				if (m_Stroke.IsActive() && m_Stroke.GetEntity() != entity) EndBrush(nullptr);
				if (m_Stroke.IsActive()) {
					if (PanelInput::GetMouse(MouseButton::Left)) m_Stroke.Move(world);
					else EndBrush(&world);
				} else if (over && PanelInput::GetMouseDown(MouseButton::Left)) {
					auto held = [](KeyCode a, KeyCode b) { return PanelInput::GetKey(a) || PanelInput::GetKey(b); };
					if (m_Stroke.Begin(entity, tool, m_Brush, world, held(KeyCode::LeftShift, KeyCode::RightShift),
						held(KeyCode::LeftControl, KeyCode::RightControl), held(KeyCode::LeftAlt, KeyCode::RightAlt)))
						m_StrokeLabel = tool.displayName;
				}
				if (tool.editorTool.DrawPreview) {
					EditorToolPreview preview;
					preview.Hover = world;
					preview.Hovering = over;
					preview.StrokeActive = m_Stroke.IsActive();
					preview.StrokeStart = m_Stroke.GetStart();
					tool.editorTool.DrawPreview(entity, preview.StrokeActive ? m_Stroke.GetBrush() : m_Brush, preview);
				}
			}

			std::array<Vec2, 4> m_MarginHandles{};
			EntityHandle m_MarginTarget = entt::null, m_MarginOwner = entt::null;
			Vec4 m_MarginBefore{};
			Vec2 m_MarginStart{};
			int m_MarginSide = 0;

			bool BeginMargin(Vec2 world, float pixel) {
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene || !m_ShowGizmos || m_MarginTarget != context.GetSelection() || !scene->IsValid(m_MarginTarget)
					|| (!m_SelectOnly && m_Tool == Gizmo::Tool::Rect) || context.IsPlaying()) return false;
				const auto* text = scene->GetRegistry().try_get<TextRendererComponent>(m_MarginTarget);
				if (!text) return false;
				int side = -1;
				float nearest = 7.f * pixel;
				for (int i = 0; i < 4; ++i) {
					const auto delta = world - m_MarginHandles[i];
					const float distance = std::hypot(delta.x, delta.y);
					if (distance < nearest) { nearest = distance; side = i; }
				}
				if (side < 0) return false;
				m_MarginOwner = m_MarginTarget;
				m_MarginBefore = text->Margin;
				m_MarginStart = world;
				m_MarginSide = side;
				m_Drag = Drag::Margin;
				return true;
			}

			void EndMargin() {
				if (m_Drag != Drag::Margin) return;
				m_Drag = Drag::None;
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene || !scene->IsValid(m_MarginOwner)) return;
				const auto* text = scene->GetRegistry().try_get<TextRendererComponent>(m_MarginOwner);
				if (!text) return;
				auto value = [](Vec4 margin) {
					PropertyValue v;
					v.Type = Funke::PropertyType::Vec4;
					v.FloatVec = { margin.x, margin.y, margin.z, margin.w };
					return v;
				};
				InspectorEditCommand::Entry entry{ scene->GetEntityPersistentID(m_MarginOwner), value(m_MarginBefore), value(text->Margin) };
				if (entry.Before == entry.After) return;
				context.Record(std::make_unique<InspectorEditCommand>(std::vector{ entry }, [](Entity& entity, const PropertyValue& v) {
					if (!entity.HasComponent<TextRendererComponent>()) return;
					const auto& a = v.FloatVec;
					entity.GetComponent<TextRendererComponent>().Margin = Vec4{ a[0], a[1], a[2], a[3] };
				}, "Text Margin"));
			}

			void Navigate2D(Document& document, bool over, float px, float py, const Rect& image, const Vec2& mouse, const Vec2& delta) {
				if (m_Drag == Drag::Margin) {
					auto* scene = m_Host.Context().GetEditedScene();
					if (!scene || !scene->IsValid(m_MarginOwner) || image.Width <= 0 || image.Height <= 0
						|| !scene->GetRegistry().all_of<TextRendererComponent, RectTransform2DComponent>(m_MarginOwner)) {
						EndMargin();
						return;
					}
					const auto& rect = scene->GetRegistry().get<RectTransform2DComponent>(m_MarginOwner);
					auto& margin = scene->GetRegistry().get<TextRendererComponent>(m_MarginOwner).Margin;
					const auto pos = WorldAt(px, py, image);
					const float scale = GuiRenderer::ComputeWorldUIPixelScale() * std::max(.01f, std::abs(rect.Scale.x));
					const auto localDelta = Vector::Rotated(Vec2(pos.x, pos.y) - m_MarginStart, -rect.Rotation) / std::max(scale, 1e-6f);
					switch (m_MarginSide) {
					case 0: margin.x = m_MarginBefore.x + localDelta.x; break;
					case 1: margin.y = m_MarginBefore.y - localDelta.y; break;
					case 2: margin.z = m_MarginBefore.z - localDelta.x; break;
					case 3: margin.w = m_MarginBefore.w + localDelta.y; break;
					}
					if (!PanelInput::GetMouse(MouseButton::Left)) EndMargin();
					return;
				}
				if (!(m_Painting && BrushTool()) && m_Drag == Drag::None && over && PanelInput::GetMouseDown(MouseButton::Left)) {
					const auto pos = WorldAt(px, py, image);
					if (BeginMargin({ pos.x, pos.y }, 2.f * m_HalfHeight / image.Height)) return;
				}
				if (m_Painting && image.Height > 0 && image.Width > 0 && m_Drag == Drag::None) {
					if (const auto* tool = BrushTool()) {
						const auto world = WorldAt(px, py, image);
						Paint(*tool, over, { world.x, world.y });
						if (m_Stroke.IsActive() || PanelInput::GetMouseDown(MouseButton::Left)) return;
					}
				}
				const Preferences::Camera& prefs = Preferences::Get().Camera3D;
				if (m_Drag == Drag::None && over) {
					if (PanelInput::GetMouseDown(MouseButton::Right)) m_Drag = Drag::Pan;
					else if (PanelInput::GetMouseDown(MouseButton::Middle)) m_Drag = Drag::Pan;
					else if (PanelInput::GetMouseDown(MouseButton::Left)) {
						if (BeginGizmoDrag(document, { px, py })) m_Drag = Drag::Gizmo;
						else {
							m_Drag = Drag::Click;
							m_ClickStart = mouse;
							m_BoxStart = { px - image.X, py - image.Y };
						}
					}
					// The point under the pointer stays where it is while the view zooms.
					if (const float wheel = PanelInput::ScrollValue(); wheel != 0 && image.Height > 1) {
						const glm::vec2 anchor = WorldAt(px, py, image);
						const float next = std::clamp(m_HalfHeight * std::pow(.85f, wheel * prefs.ZoomSensitivity), k_MinHalfHeight, k_MaxHalfHeight);
						m_Center = anchor - (anchor - m_Center) * (next / m_HalfHeight);
						m_HalfHeight = next;
						Apply2D();
					}
				}
				switch (m_Drag) {
				case Drag::Pan: {
					if (!PanelInput::GetMouse(MouseButton::Right) && !PanelInput::GetMouse(MouseButton::Middle)) { m_Drag = Drag::None; break; }
					// Mouse deltas are window pixels; the image covers its layout height times the UI scale.
					const float pixels = image.Height * m_Host.Context().GetUIScale();
					if (pixels > 1) {
						const float worldPerPixel = 2 * m_HalfHeight / pixels;
						m_Center += glm::vec2(-delta.x, delta.y) * worldPerPixel;
						Apply2D();
					}
					break;
				}
				case Drag::Gizmo: {
					const bool snap = SnapForTool();
					if (px >= 0) DragGizmo(document, { px, py }, snap);
					if (!PanelInput::GetMouse(MouseButton::Left)) { m_Drag = Drag::None; EndGizmoDrag(); }
					break;
				}
				case Drag::Click:
				case Drag::Marquee:
					UpdateSelection2D(document, image, mouse, px, py, over);
					break;
				default: m_Drag = Drag::None; break;
				}
			}

			void UpdateSelection2D(Document& document, const Rect& image, const Vec2& mouse, float px, float py, bool over) {
				const bool held = PanelInput::GetMouse(MouseButton::Left);
				if (image.Width < 1 || image.Height < 1 || PanelInput::GetKeyDown(KeyCode::Esc)
					|| (!held && !PanelInput::GetMouseUp(MouseButton::Left))) {
					if (m_Drag == Drag::Marquee) m_Host.Invalidate();
					m_Drag = Drag::None;
					return;
				}
				if (m_Drag == Drag::Click) {
					if (glm::length(mouse - m_ClickStart) < 5) {
						if (!held) {
							m_Drag = Drag::None;
							if (over) Pick2D(px, py, image);
						}
						return;
					}
					m_Drag = Drag::Marquee;
					m_Host.Invalidate();
				}

				// Keep both corners in the image's layout coordinates, even when released over another panel.
				const glm::vec2 size(image.Width, image.Height);
				const glm::vec2 start = glm::clamp(m_BoxStart, glm::vec2(0), size);
				const glm::vec2 end = glm::clamp(glm::vec2(px - image.X, py - image.Y), glm::vec2(0), size);
				const glm::vec2 lo = glm::min(start, end), hi = glm::max(start, end);
				// Zero-sized widgets fill their parent, so keep a one-unit line during a purely axial drag.
				m_Marquee = { lo.x, lo.y, std::max(1.f, hi.x - lo.x), std::max(1.f, hi.y - lo.y) };
				if (held) {
					document.SetGeometry(Part(k_Marquee), m_Marquee);
					return;
				}
				m_Drag = Drag::None;
				m_Host.Invalidate();
				// Screen Y runs down. The bottom left is the world-space minimum.
				const AABB bounds{ WorldAt(image.X + lo.x, image.Y + hi.y, image), WorldAt(image.X + hi.x, image.Y + lo.y, image) };
				SelectInBox(bounds);
			}

			void SelectInBox(const AABB& bounds) {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				if (!scene) return;
				TransformHierarchySystem::Propagate(*scene);
				ComputeUILayout(*scene);
				std::vector<EntityHandle> hits;
				EntityPicker::PickEntitiesInRect(*scene, bounds, hits);
				EditorVisibility::EraseHidden(scene->GetRegistry(), hits);
				const bool add = PanelInput::GetKey(KeyCode::LeftControl) || PanelInput::GetKey(KeyCode::RightControl)
					|| PanelInput::GetKey(KeyCode::LeftShift) || PanelInput::GetKey(KeyCode::RightShift);
				if (add) {
					const auto& selected = context.GetSelectedEntities();
					const std::unordered_set<EntityHandle> existing(selected.begin(), selected.end());
					std::erase_if(hits, [&](EntityHandle hit) { return existing.contains(hit) || context.IsEditorOnly(hit); });
					if (hits.empty()) return;
					hits.insert(hits.begin(), selected.begin(), selected.end());
				}
				context.SetSelection(std::move(hits));
			}

			// Compare edges and centers in world space, using the original drag bounds on every frame.
			// A correction belongs only to the current pointer position, so moving away releases it.
			void AlignUI(Scene& scene, const Gizmo::View& view, int axis, glm::vec3& move, glm::vec3& factor) {
				m_Guides = {};
				const auto& prefs = Preferences::Get();
				if (!prefs.AlignmentGuidesEnabled || m_Tool == Gizmo::Tool::Rotate || m_GizmoStart.size() != 1) return;
				const auto& start = m_GizmoStart.front();
				if (!start.Before2D.IsRect || !scene.IsValid(start.Entity)) return;
				auto& registry = scene.GetRegistry();
				const auto& rect = registry.get<RectTransform2DComponent>(start.Entity);
				const bool scaling = m_Tool == Gizmo::Tool::Scale;
				if ((scaling || m_Tool == Gizmo::Tool::Rect || (m_Local && axis >= 0)) && std::abs(rect.Rotation) > .0001f) return;
				const float threshold = Gizmo::LengthFor(view, m_GizmoFrame.Origin,
					prefs.AlignmentSnapThreshold / m_Host.Context().GetUIScale());
				const float units = RectUnits(m_DragCanvas);
				const glm::vec2 pivot(m_GizmoFrame.Origin);
				glm::vec2 best(threshold), correction(0);
				for (auto [id, other] : registry.view<const RectTransform2DComponent>(entt::exclude<DisabledTag, EditorHiddenTag>).each()) {
					if (id == start.Entity || CanvasRoot(registry, id) != m_DragCanvas) continue;
					EntityHandle ancestor = id;
					for (int depth = 0; depth < 4096; ++depth) {
						const auto* hierarchy = registry.try_get<HierarchyComponent>(ancestor);
						if (!hierarchy) break;
						ancestor = hierarchy->Parent;
						if (ancestor == entt::null || ancestor == start.Entity) break;
					}
					if (ancestor == start.Entity) continue;
					const auto a = other.GetBottomLeft(), b = other.GetTopRight();
					const glm::vec2 lo = glm::vec2(a.x, a.y) * units, hi = glm::vec2(b.x, b.y) * units;
					for (int i = 0; i < 2; ++i) {
						if ((axis >= 0 && axis != i) || (i == 0 ? rect.FillWidth : rect.FillHeight)) continue;
						for (float base : { start.RectMin[i], .5f * (start.RectMin[i] + start.RectMax[i]), start.RectMax[i] }) {
							if (m_Tool == Gizmo::Tool::Rect) {
								const int edge = Gizmo::Edge(m_GizmoHandle)[i];
								if (!edge || base != (edge < 0 ? start.RectMin[i] : start.RectMax[i])) continue;
							}
							const float arm = base - pivot[i];
							if (scaling && std::abs(arm) < 1e-6f) continue;
							const float current = scaling ? pivot[i] + arm * factor[i] : base + move[i];
							for (float target : { lo[i], .5f * (lo[i] + hi[i]), hi[i] }) {
								const float delta = target - current;
								if (std::abs(delta) > best[i]) continue;
								const float adjust = scaling ? delta / arm : delta;
								if (scaling && factor[i] + adjust <= 0) continue;
								best[i] = std::abs(delta);
								correction[i] = adjust;
								m_Guides[i] = { true, target, lo[1-i], hi[1-i] };
							}
						}
					}
				}
				if (scaling && axis < 0) {
					const int primary = best.x <= best.y && m_Guides[0].Active ? 0 : 1;
					correction = glm::vec2(correction[primary]);
					m_Guides[1-primary].Active = false;
				}
				if (scaling) factor += glm::vec3(correction, 0);
				else move += glm::vec3(correction, 0);
				for (int i = 0; i < 2; ++i) {
					auto& guide = m_Guides[i];
					const int j = 1-i;
					guide.Low = std::min(guide.Low, pivot[j] + (start.RectMin[j] - pivot[j]) * factor[j] + move[j]);
					guide.High = std::max(guide.High, pivot[j] + (start.RectMax[j] - pivot[j]) * factor[j] + move[j]);
				}
			}

			// Writes the drag into each target's local Transform2D (through its parent's world transform).
			void Apply2DDrag(Scene& scene, const glm::vec3& move, float angle, const glm::vec3& factor) {
				auto& registry = scene.GetRegistry();
				for (const GizmoStart& start : m_GizmoStart) {
					if (!scene.IsValid(start.Entity) || !start.Before2D.Valid) continue;
					const float c = std::cos(-start.ParentRotation), s = std::sin(-start.ParentRotation);
					glm::vec2 local(c * move.x - s * move.y, s * move.x + c * move.y);
					for (int i = 0; i < 2; ++i) local[i] = std::abs(start.ParentScale[i]) > 1e-6f ? local[i] / start.ParentScale[i] : 0;
					if (start.Before2D.IsRect) {
						auto* rect = registry.try_get<RectTransform2DComponent>(start.Entity);
						if (!rect) continue;
						const auto& before = start.Before2D.Rect;
						if (m_Tool == Gizmo::Tool::Rect) {
							const auto edge = Gizmo::Edge(m_GizmoHandle);
							rect->AnchoredPosition = before.AnchoredPosition;
							rect->SizeDelta = before.SizeDelta;
							BoundsResize::Rect(*rect, RectUnits(m_DragCanvas), { move.x, move.y }, edge.x, edge.y);
						} else if (m_Tool == Gizmo::Tool::Translate) {
							if (!rect->FillWidth) rect->AnchoredPosition.x = before.AnchoredPosition.x + local.x;
							if (!rect->FillHeight) rect->AnchoredPosition.y = before.AnchoredPosition.y + local.y;
						} else if (m_Tool == Gizmo::Tool::Rotate) rect->LocalRotation = before.LocalRotation + angle;
						else rect->LocalScale = { before.LocalScale.x * factor.x, before.LocalScale.y * factor.y };
						scene.MarkUIDirty();
						continue;
					}
					auto* t = registry.try_get<Transform2DComponent>(start.Entity);
					if (!t) continue;
					const TransformSnapshot& before = start.Before2D.Transform;
					if (m_Tool == Gizmo::Tool::Rect) {
						const auto edge = Gizmo::Edge(m_GizmoHandle);
						t->LocalPosition = before.LocalPosition;
						t->LocalScale = before.LocalScale;
						t->Scale = { before.LocalScale.x * start.ParentScale.x, before.LocalScale.y * start.ParentScale.y };
						BoundsResize::Transform(*t, { move.x, move.y }, edge.x, edge.y);
					} else if (m_Tool == Gizmo::Tool::Translate) {
						t->LocalPosition = { before.LocalPosition.x + local.x, before.LocalPosition.y + local.y };
					}
					else if (m_Tool == Gizmo::Tool::Rotate) t->LocalRotation = before.LocalRotation + angle;
					else t->LocalScale = { before.LocalScale.x * factor.x, before.LocalScale.y * factor.y };
					t->MarkDirty();
				}
				TransformHierarchySystem::Propagate(scene);
			}

			// The topmost entity under the point by the engine's 2D picker (rotated sprite and UI bounds).
			void Pick2D(float px, float py, const Rect& image) {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				if (!scene || image.Width < 1 || image.Height < 1) return;
				TransformHierarchySystem::Propagate(*scene);
				ComputeUILayout(*scene);
				const auto point = WorldAt(px, py, image);
				std::vector<EntityHandle> hits;
				EntityPicker::PickEntitiesAtPoint(*scene, Vec2{ point.x, point.y }, hits, /*pixelPrecise*/ true);
				EditorVisibility::EraseHidden(scene->GetRegistry(), hits);
				std::erase_if(hits, [&](EntityHandle hit) {
					return context.IsEditorOnly(hit) || CanvasRoot(scene->GetRegistry(), hit) != entt::null;
				});
				ApplyPick(std::move(hits), { px, py }, SelectionModifier());
			}

			// Fit planar content and its children without changing the camera mode.
			void Frame2D(Scene& scene, EntityHandle selected, bool now) {
				// Framing the same entity again leaves its children out, and the next time takes them in again.
				const bool alone = m_Shown2D && m_FocusSelection == m_Host.Context().GetSelectionRevision() && m_FocusAlone;
				EditorContext& context = m_Host.Context();
				TransformHierarchySystem::Propagate(scene);
				UpdateUILayout(scene);
				auto& registry = scene.GetRegistry();
				const auto canvas = m_Shown2D ? entt::null : CanvasRoot(registry, selected);
				glm::vec2 lo(std::numeric_limits<float>::max()), hi(std::numeric_limits<float>::lowest());
				std::vector<EntityHandle> stack{ selected };
				for (size_t guard = 0; !stack.empty() && guard < 100000; ++guard) {
					const EntityHandle e = stack.back();
					stack.pop_back();
					if (!scene.IsValid(e) || CanvasRoot(registry, e) != canvas) continue;
					if (const auto* t = registry.try_get<Transform2DComponent>(e); t && canvas == entt::null) {
						const auto* sprite = registry.try_get<SpriteRendererComponent>(e);
						const auto quad = sprite ? ResolveSpriteQuad(*t, *sprite) : SpriteQuad{ t->Position, t->Scale };
						const AABB bounds = AABB::Create(quad.Center, quad.Size * .5f, t->GetRotationDegrees());
						lo = glm::min(lo, bounds.Min);
						hi = glm::max(hi, bounds.Max);
					} else if (registry.all_of<RectTransform2DComponent>(e)) {
						const auto& rect = registry.get<RectTransform2DComponent>(e);
						const auto a = rect.GetBottomLeft(), b = rect.GetTopRight();
						const float units = RectUnits(canvas);
						lo = glm::min(lo, glm::vec2(a.x, a.y) * units);
						hi = glm::max(hi, glm::vec2(b.x, b.y) * units);
					}
					if (const auto* hierarchy = registry.try_get<HierarchyComponent>(e); hierarchy && !alone) for (const EntityHandle child : hierarchy->Children) stack.push_back(child);
				}
				if (lo.x > hi.x && alone) { m_FocusAlone = false; Frame2D(scene, selected, now); return; }
				if (lo.x > hi.x) { m_Host.ShowStatus("Select a 2D entity to frame it"); return; }
				if (!m_Shown2D) {
					EnsureOrbit();
					const auto plane = canvas == entt::null ? glm::mat4(1) : CanvasPlane(registry, canvas);
					m_Pivot = glm::vec3(plane * glm::vec4((lo + hi) * .5f, 0, 1));
					const auto extent = glm::vec3(plane * glm::vec4((hi - lo) * .5f, 0, 0));
					m_Distance = std::clamp(glm::length(extent) * 3.f, 1.5f, 2000.f);
					ApplyCamera();
					return;
				}
				Rect image;
				const float aspect = context.GetDocument()->GetBounds(Part(3), image) && image.Height > 1 ? image.Width / image.Height : 16.f / 9;
				const glm::vec2 half = glm::max((hi - lo) * .5f, glm::vec2(.5f)) * 1.25f;
				const glm::vec2 center = (lo + hi) * .5f;
				const float minimum = context.IsEditingPrefab() && selected == context.PrefabRoot() ? 5.f : k_MinHalfHeight;
				const float height = std::clamp(std::max(half.y, half.x / std::max(aspect, 1e-4f)), minimum, k_MaxHalfHeight);
				m_FocusSelection = m_Host.Context().GetSelectionRevision();
				m_FocusAlone = !alone;
				if (now) {
					m_Glide.Seconds = -1;
					m_Center = center;
					m_HalfHeight = height;
					Apply2D();
				} else m_Glide = { m_Center, center, m_Center, m_HalfHeight, height, m_HalfHeight, 0 };
			}

			void UpdateGlide(float dt) {
				if (m_Glide.Seconds < 0) return;
				// Panning, zooming or another scene took the view over.
				if (m_Center != m_Glide.Center || m_HalfHeight != m_Glide.Height) { m_Glide.Seconds = -1; return; }
				m_Glide.Seconds += std::max(dt, 0.f);
				const float t = std::min(1.f, m_Glide.Seconds / .25f), eased = t * t * (3 - 2 * t);
				m_Center = m_Glide.Center = t < 1 ? glm::mix(m_Glide.FromCenter, m_Glide.ToCenter, eased) : m_Glide.ToCenter;
				m_HalfHeight = m_Glide.Height = t < 1 ? glm::mix(m_Glide.FromHeight, m_Glide.ToHeight, eased) : m_Glide.ToHeight;
				if (t >= 1) m_Glide.Seconds = -1;
			}

			void LogPose() {
				const EditorViewPose& pose = m_Host.Context().GetViewPose();
				FNK_CORE_INFO_TAG("UIEditor", "view.pose mode={} 2d=({:.3f}, {:.3f}) half={:.3f} 3d pivot=({:.3f}, {:.3f}, {:.3f}) distance={:.3f} yaw={:.2f} pitch={:.2f}",
					m_Shown2D ? "2d" : "3d", pose.Center.x, pose.Center.y, pose.HalfHeight, pose.Pivot.x, pose.Pivot.y, pose.Pivot.z, pose.Distance, pose.Yaw, pose.Pitch);
			}

			bool m_Game;
			Key m_First;
			// The Game View's bar, or the Editor View's tool pill; m_Options is the Editor View's option pill.
			Kit::Toolbar m_Toolbar, m_Options, m_Particles;
			EntityHandle m_Emitter = entt::null;
			bool m_Emitting = false;

			void ParticleControl(int action) {
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene || context.IsPlaying() || m_Emitter != context.GetSelection()) return;
				Viewport2D::WithParticleSystem(*scene, m_Emitter, [&](auto& emitter) {
					if (action == 2) emitter.StopAndReset();
					else if (action == 1) emitter.Restart();
					else if (emitter.IsEmitting() || emitter.IsSimulating()) emitter.Pause();
					else emitter.Play();
				});
				m_Host.Invalidate();
			}

			void TickEmitter(EditorContext& context, float dt) {
				auto* scene = context.GetEditedScene();
				const auto selected = context.GetSelection();
				const EntityHandle next = scene && !context.IsPlaying() && Viewport2D::HasParticleSystem(*scene, selected)
					? selected : EntityHandle(entt::null);
				if (next != m_Emitter) {
					if (scene && !context.IsPlaying()) Viewport2D::WithParticleSystem(*scene, m_Emitter, [](auto& emitter) {
						emitter.StopAndReset();
					});
					m_Emitter = next;
					m_Host.Invalidate();
				}
				if (m_Emitter == entt::null) return;
				Viewport2D::WithParticleSystem(*scene, m_Emitter, [&](auto& emitter) {
					const bool running = emitter.IsEmitting() || emitter.IsSimulating();
					if (running != m_Emitting) { m_Emitting = running; m_Host.Invalidate(); }
					if (!running) return;
					if constexpr (std::is_same_v<std::decay_t<decltype(emitter)>, ParticleSystem2DComponent>) {
						emitter.PreviewUpdate(dt);
					} else {
						const auto& registry = scene->GetRegistry();
						const auto world = registry.all_of<Transform3DComponent>(m_Emitter)
							? Transform3DHierarchySystem::ComputeWorldMatrix(registry, m_Emitter) : glm::mat4(1.f);
						const auto* app = Application::GetInstance();
						emitter.Simulate(dt, world, app ? app->GetEffectiveGraphicsSettings().ParticleQuality : ParticleQualityLevel::High);
					}
				});
			}
			int m_MovingBar = -1;
			Vec2 m_BarPointer{}, m_Grab{};
			Key m_Content = 0;
			std::vector<AspectRatioChoice> m_Aspects;
			std::vector<CustomAspectRatio> m_CustomAspects;
			std::string m_GameAspect;
			float m_Ratio = 0;
			std::string m_BuildAspect;
			bool m_Stats = false, m_Logs = false, m_HasOrbit = false;
			CanvasEdit::Overlay m_WidgetOverlay;
			float m_FrameWidth = 0, m_FrameHeight = 0, m_Clock = 0;
			uint64_t m_LogRevision = 0;
			bool m_ScrollLogs = false;
			std::array<Metric, 11> m_Metrics;
			Drag m_Drag = Drag::None;
			bool m_PlanarDrag = false;
			EntityHandle m_DragCanvas = entt::null;
			Gizmo::Tool m_Tool = Gizmo::Tool::Translate;
			Gizmo::Handle m_Hover = Gizmo::Handle::None, m_GizmoHandle = Gizmo::Handle::None;
			Gizmo::Frame m_GizmoFrame, m_GizmoFrameLive;
			struct Guide { bool Active = false; float Position = 0, Low = 0, High = 0; };
			std::array<Guide, 2> m_Guides{};
			std::vector<GizmoStart> m_GizmoStart;
			std::array<std::string, size_t(Gizmo::Handle::Left) + 1> m_GizmoPaths{};
			SpriteOutline m_SpriteOutline;
			std::vector<glm::vec2> m_CameraIcons;
			glm::vec2 m_GizmoPoint{ 0 };
			glm::vec3 m_GizmoHit0{ 0 };
			float m_GizmoT0 = 0, m_SpeedScale = 1;
			uint64_t m_ViewTexture = 0;
			// Prefab Mode starts on the grid and remembers its snap toggle separately from the scene.
			SnapPopup m_SnapPopup;
			bool m_PrefabSnap = true;
			bool m_Local = false, m_PointerOverImage = false, m_ShowGizmos = true, m_PostProcessing = true, m_SelectOnly = false, m_Shown2D = false;
			Vec2 m_LastMouse{ 0 }, m_ClickStart{ 0 };
			glm::vec2 m_BoxStart{ 0 };
			Rect m_Marquee{};
			glm::vec3 m_Pivot{ 0 };
			float m_Distance = 10, m_Yaw = 0, m_Pitch = 0;
			// 2D mode: the view's center on the XY plane and half its height in world units.
			glm::vec2 m_Center{ 0 };
			// The 2D view's move to a framed entity: Center and Height are the last ones it set, Seconds < 0 when it rests.
			struct { glm::vec2 FromCenter{ 0 }, ToCenter{ 0 }, Center{ 0 }; float FromHeight = 0, ToHeight = 0, Height = 0, Seconds = -1; } m_Glide;
			uint64_t m_FocusSelection = ~0ull;
			bool m_FocusAlone = false;
			float m_HalfHeight = 5;
		};
	}

	std::unique_ptr<Panel> CreateViewportPanel(ShellHost& host, bool gameView) { return std::make_unique<ViewportPanel>(host, gameView); }
}
