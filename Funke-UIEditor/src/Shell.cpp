// The editor shell: menu bar, play toolbar, dockable panels and status bar on the Funke.UI control kit, in the Funke
// editor's colors (Kit::Palette FunkeEditorDark, Light or Liquid). Panels live in Panels.hpp; this file routes keys,
// events and rebuilds, keeps the dock layout in <project>/.funke/ui-editor-layout.txt, takes theme, text scale and the
// other editor preferences from the editor preferences (Preferences.hpp), and serves the test
// commands.
#include "Build/GameBuilder.hpp"
#include "PackageInspector.hpp"
#include <future>
#include <atomic>
#include "Scene/SceneManager.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Editor/ProjectSettingsReload.hpp"
#include "ScriptWindowPanel.hpp"
#include <cstdlib>
#include "Serialization/SceneSerializer.hpp"
#include "Project/BuildOutputSafety.hpp"
#include "EditorIcons.hpp"
#include "EditorShell.hpp"
#include "Panels.hpp"
#include "Preferences.hpp"
#include "BuildWindow.hpp"
#include "SettingsWindow.hpp"
#include "SpriteEditorWindow.hpp"
#include "SplashPreview.hpp"
#include "Assets/AssetRegistry.hpp"

#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Platform/Win32BuildProgressWindow.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Scripting/ScriptLanguageComponents.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Core/Window.hpp"
#include "Core/Engine.hpp"
#include "Core/Input.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Editor/ApplicationEditorAccess.hpp"
#include "Core/Time.hpp"
#include "Core/MouseButton.hpp"
#include "DevTools/DevConsole.hpp"
#include "Gui/UIWindow.hpp"
#include "PanelInput.hpp"

#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>
#include <iomanip>
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneExtensions.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Project/ProjectTooling.hpp"
#include "Serialization/Path.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <tuple>
#include <sstream>
#include <unordered_set>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;

		// Tab icons; the vector glyph if a PNG is missing.
		struct PanelSpec { const char* Key; const char* Title; const char* Icon; Kit::Icon Fallback; bool Closable; };
		const PanelSpec k_Panels[] = {
			{ "Entities", "Entities", "ui_entities", Kit::Icons::List, false },
			{ "EditorView", "Editor View", "entity", Kit::Icons::Move, false },
			{ "GameView", "Game View", "gamepad", Kit::Icons::Play, false },
			{ "Inspector", "Inspector", "ui_inspector", Kit::Icons::Info, false },
			{ "Project", "Project", "ui_folder", Kit::Icons::Folder, false },
			{ "Animation", "Animation", "ui_animation", Kit::Icons::Rotate, true },
			{ "Log", "Log", "terminal", Kit::Icons::Warning, true },
			{ "Animator", "Animator", "ui_animator", Kit::Icons::Layout, true },
			{ "Profiler", "Profiler", "ui_profiler", Kit::Icons::Info, true },
			{ "StringTables", "String Tables", "translate", Kit::Icons::List, true },
		};
		// Menu rows and toolbar buttons draw 16-unit icons, the status bar its font size + 1.
		constexpr float k_MenuIcon = 16, k_ToolIcon = 16;
		constexpr const char* k_DefaultLayout =
			"H(0.18:[Entities|0],0.575:V(0.68:[EditorView,GameView|0],0.32:H(0.55:[Project,Animation,Animator|0],0.45:[Log|0])),0.245:[Inspector|0])";

		enum class ThemeKind : uint8_t { Dark, Light, Liquid };
		constexpr const char* k_ThemeNames[] = { "dark", "light", "liquid" };
		Kit::Palette PaletteFor(ThemeKind theme) {
			return theme == ThemeKind::Light ? Kit::Palette::FunkeEditorLight() : theme == ThemeKind::Liquid ? Kit::Palette::FunkeEditorLiquid()
				: Kit::Palette::FunkeEditorDark();
		}
		// Edit > Preferences > Text Scale, the editor's text scale steps.
		constexpr float k_UiScales[] = { .75f, 1.f, 1.25f, 1.5f, 1.75f, 2.f };
		std::string StartupOption(const char* key) {
#ifdef _MSC_VER
			char* value = nullptr;
			if (_dupenv_s(&value, nullptr, key) != 0 || !value) return {};
			std::unique_ptr<char, decltype(&std::free)> owned(value, &std::free);
			return owned.get();
#else
			const char* value = std::getenv(key);
			return value ? value : "";
#endif
		}
		ThemeKind ThemeKindFor(Preferences::Theme theme) {
			// FUNKE_EDITOR_THEME (Run.ps1 -Theme) replaces the chosen theme for this run without saving it.
			static const std::string s_Theme = StartupOption("FUNKE_EDITOR_THEME");
			for (int i = 0; i < 3; ++i) if (s_Theme == k_ThemeNames[i]) return ThemeKind(i);
			const Preferences::Theme shown = Preferences::Resolve(theme);
			return shown == Preferences::Theme::Light ? ThemeKind::Light : shown == Preferences::Theme::Liquid ? ThemeKind::Liquid : ThemeKind::Dark;
		}
		// Panels and backdrop sit under the chrome; the backdrop's keys follow the root's.
		constexpr Key k_BackdropKey = 7;
		// The top bar: menus on the left, the play controls centered over them, "Search commands" at the right.
		constexpr Key k_TopBarKey = 8, k_SearchCommandsKey = 9, k_SearchCommandsRow = 11, k_SearchCommandsIcon = 12, k_SearchCommandsText = 13;

		class Shell final : public EditorShell, public ShellHost {
		public:
			Shell()
				: m_Menu(k_MenuFirst), m_Toolbar(k_ToolbarFirst), m_Status(k_StatusFirst), m_Context(k_ContextFirst), m_Dock(k_DockFirst) {}

			// ---- EditorShell ----

			void Initialize(EditorContext& context) override {
				m_EditorContext = &context;
				if (context.IsDirty() && !File::Exists(context.EditPath()))
					ShowStatus("Scene load failed. Opened an unsaved " + context.EditName() + ". See Log for details.", StatusTone::Warning);
				if (const auto* project = ProjectManager::GetCurrentProject()) m_LaunchRenderBackend = project->ActiveRenderBackend;
				m_SeenRebuild = ScriptSystem::GetCompletedRebuildCount();
				Preferences::Load();
				m_Theme = ThemeKindFor(Preferences::Get().EditorTheme);
				m_UiScale = float(Preferences::Get().EditorFontZoomPercent) / 100;
				m_SeenPreferences = Preferences::Revision();
				UI::SetScaling(*context.GetDocument(), { ScaleMode::Display, m_UiScale });
				m_IconScale = context.GetUIScale();
				EditorIcons::SetScale(m_IconScale);
				ApplyDensity();
				m_Panels["Entities"] = CreateHierarchyPanel(*this);
				m_Panels["EditorView"] = CreateViewportPanel(*this, false);
				m_Panels["GameView"] = CreateViewportPanel(*this, true);
				m_Panels["Inspector"] = CreateInspectorPanel(*this);
				m_Panels["Project"] = CreateProjectPanel(*this);
				m_Panels["Animation"] = CreateAnimationPanel(*this);
				m_Panels["Animator"] = CreateAnimatorPanel(*this);
				m_Panels["Log"] = CreateLogPanel(*this);
				m_Panels["Profiler"] = CreateProfilerPanel(*this);
				auto strings = CreateStringTablesPanel(*this);
				m_Strings = strings.get();
				m_Panels["StringTables"] = std::move(strings);
				for (const PanelSpec& spec : k_Panels) {
					Panel* panel = m_Panels[spec.Key].get();
					m_Dock.AddPanel(spec.Key, spec.Title, [panel](WidgetTree& tree, Key content) { panel->Build(tree, content); }, spec.Closable);
				}
				RefreshScriptWindows();
				ApplyDockIcons();
				m_Dock.AllowBodyDrops = false;
				m_Dock.Changed = [this] { Invalidate(); };
				m_Dock.ActivePanelChanged = [this](const std::string& key) {
					Context().UseAssetHistory(key == "Project" || (key == "Inspector" && !Context().SelectedAsset().empty()));
					Invalidate();
				};
				m_Menu.Changed = [this] { Invalidate(); };
				m_Commands.Changed = [this] { Invalidate(); };
				m_Toolbar.Changed = [this] { Invalidate(); };
				m_Status.Clicked = [this](int index) {
					if (index >= 0 || size_t(-1 - index) >= m_Status.Right.size()) return;
					const auto tag = m_Status.Right[size_t(-1 - index)].Tag;
					if (tag == k_ReloadStatus) ShowReloadPrompt();
					else if (tag == k_HistoryStatus) ShowHistoryDetails();
					else if (tag == k_UndoCopyStatus) m_HistoryProgress.Cancel = true;
				};
				m_Status.Changed = [this] { Invalidate(); };
				m_Toast.Changed = [this] { Invalidate(); };
				m_Context.Changed = [this] { Invalidate(); };
				m_HasProjectSettings = UIWindow::IsSupported() && ProjectManager::GetCurrentProject();
				BuildMenus();
				BuildToolbar();
				BindShortcuts();
				ResetLayout();
				m_SavedLayout = m_Dock.SaveLayout();
				if (const std::string saved = ReadLayout(); !saved.empty()) {
					if (RestoreLayout(saved)) m_SavedLayout = saved;
					else FNK_CORE_WARN_TAG("UIEditor", "The saved layout could not be read; using the default layout.");
				}
				ApplyPalette(PaletteFor(m_Theme));
				RegisterCommands();
				BindSceneEditing();
				SettingsWindows::SetAppearance(WindowAppearance());
			}

			void OnSceneLoaded(bool activeChanged = false) override {
				// Scene actions and pickers can still refer to the previous selection.
				SettingsWindows::Close(SettingsWindows::Kind::AssetPicker);
				// A right-click can activate a different scene and open its menu in the same event.
				if (!activeChanged) {
					m_Context.Close();
					m_Context.Items.clear();
					for (auto& [key, window] : m_Windows) {
						window->Menu.Close();
						window->Menu.Items.clear();
					}
				}
				m_Menu.Close();
				m_Commands.Close();
				if (!activeChanged) m_Toast.Dismiss();
				m_HistoryTitle.clear();
				m_HistoryDetail.clear();
				m_PlayAfterCompile = false;
				m_AutoSaveClock = 0;
				for (auto& [key, panel] : m_Panels) {
					PanelInput::Scope scope(PanelDocument(key));
					panel->OnSceneLoaded();
				}
				BuildMenus();
				Invalidate();
			}

			void Update(EditorContext& context, float deltaSeconds) override {
				PollHistoryWork(false);
				if (m_FileTask.valid()) {
					PollFileWork();
					// Discard clicks made behind the progress dialog, including in secondary windows.
					for (auto& [key, window] : m_Windows) {
						std::array<UI::Event, 64> ignored;
						while (window->Doc->Poll(ignored) == ignored.size()) {}
					}
					SettingsWindows::Update(deltaSeconds, m_Palette, m_UiScale);
					Flush(context);
					return;
				}
				UpdateSceneProgress(context);
				if (m_Splash.Update(ProjectManager::GetCurrentProject(), Time::GetDeltaTimeUnscaled())) Invalidate();
				Document& document = *context.GetDocument();
				if ((m_ScriptPoll += deltaSeconds) >= 1.f) {
					m_ScriptPoll = 0;
					if (RefreshScriptWindows()) { OpenRequestedScripts(); BuildMenus(); Invalidate(); }
				}
				if (m_StartupPending && Application::IsStartupLoadComplete() && context.GetEditedScene()) {
					m_StartupPending = false;
					RestorePanelWindows();
					OpenRequestedTools();
				}
				RunStartupAutomation();
				// Icons are made for the pixels they cover: a new DPI makes them again at the new size.
				if (const float scale = context.GetUIScale(); std::abs(scale - m_IconScale) > .01f) {
					m_IconScale = scale;
					EditorIcons::SetScale(scale);
					BuildMenus();
					BuildToolbar();
					ApplyDockIcons();
					ApplyPalette(m_Palette);
				}
				// Edit mode runs no scene update, so transforms edited in the inspector are propagated here for the views.
				if (Scene* scene = context.GetEditedScene()) {
					Transform3DHierarchySystem::Propagate(*scene);
					TransformHierarchySystem::Propagate(*scene);
				}
				Kit::ReadEngineKeys(m_Keys);
				SettingsWindows::Update(deltaSeconds, m_Palette, m_UiScale);
				if (m_FileTask.valid()) { Flush(context); return; }
				SpriteEditorWindow::Update(deltaSeconds, m_Palette, m_UiScale);
				BuildWindows::Update(deltaSeconds, m_Palette, m_UiScale);
				UpdateCompilation();
				WatchEditorState(context);
				if (m_Dialog) {
					// Let the document activate a focused button or submit a field. Otherwise Enter takes the primary action.
					if ((m_Keys.WasPressed(Kit::KeyCode::Enter) || m_Keys.WasPressed(Kit::KeyCode::KpEnter))
						&& !document.Focused()) RunDialogButton(0);
					else if (m_Keys.WasPressed(Kit::KeyCode::Escape)) RunDialogButton(m_Dialog->EscapePrimary ? 0 : m_Dialog->Buttons.size() - 1);
					m_Keys.Pressed.reset();
				}
				else if (!m_Commands.HandleKeys(document, m_Keys)) {
					m_Menu.HandleKeys(document, m_Keys);
					m_Context.HandleKeys(document, m_Keys);
					if (m_GameFocused && context.IsPlaying() && !document.FocusedField()) {
						// Gameplay keys must not rename, delete or move editor selections.
						if (m_Keys.Ctrl() && !m_Keys.Shift() && !m_Keys.Alt()) {
							if (m_Keys.WasPressed(Kit::KeyCode::P)) TogglePlay();
							else if (m_Keys.WasPressed(Kit::KeyCode::F6)) Run("window.profiler");
							else if (m_Keys.WasPressed(Kit::KeyCode::K)) OpenCommandSearch();
						}
					} else {
						for (auto& [key, panel] : m_Panels) if (m_Dock.IsOpen(key)) panel->HandleKeys(document, m_Keys);
						m_Shortcuts.Update(document, m_Keys);
					}
				}
				m_Commands.Update(document, deltaSeconds);
				UpdateWindows(deltaSeconds);
				for (auto& [key, panel] : m_Panels) if (!Detached(key)) panel->Update(document, deltaSeconds);
				m_Menu.Update(document, deltaSeconds);
				m_Context.Update(document, deltaSeconds);
				m_Dock.Update(document, deltaSeconds);
				m_Toast.Update(document, deltaSeconds);
				UpdateStatus(context, deltaSeconds);
				m_LayoutClock += deltaSeconds;
				if (m_LayoutClock > 3) { m_LayoutClock = 0; SaveLayoutIfChanged(); }
				UpdatePreferences(deltaSeconds);
				Flush(context);
			}

			void OnEvent(EditorContext& context, const UI::Event& e) override {
				// The document reports the frontmost decoration. Route the right click to its control at the same point.
				if (e.Type == UI::EventType::ContextMenu) ContextMenuAt(*context.GetDocument(), e.X, e.Y);
				else Dispatch(*context.GetDocument(), e);
			}

			struct PanelWindow {
				Document* Doc = nullptr;
				WidgetTree Tree;
				Kit::ContextMenu Menu{k_ContextFirst};
				Kit::Keys Keys;
				bool DockRequested = false;
				~PanelWindow() { if (Doc) UI::CloseWindow(*Doc); }
			};
			std::unordered_map<std::string, std::unique_ptr<PanelWindow>> m_Windows;
			static constexpr Key k_DockBack = 17;

			PanelWindow* Detached(const std::string& key) const {
				auto it = m_Windows.find(key);
				return it == m_Windows.end() ? nullptr : it->second.get();
			}

			Document* PanelDocument(const std::string& key) const {
				auto* window = Detached(key);
				return window ? window->Doc : nullptr;
			}

			// A tab's remembered neighbour alone cannot reconstruct a collapsed split
			// (especially when several neighbours are detached together).
			std::string m_WholeLayout, m_RemainingLayout;

			void TakeTab(const std::string& key) {
				auto* tab = m_Dock.GetPanel(key);
				const bool closable = tab->Closable;
				tab->Closable = true;
				m_Dock.Close(key);
				tab->Closable = closable;
			}

			static std::string LayoutStructure(std::string layout) {
				// Changing a group's active tab doesn't change its geometry.
				for (size_t i = 0; (i = layout.find('|', i)) != std::string::npos; ) {
					const auto end = layout.find(']', ++i);
					if (end == std::string::npos) break;
					layout.erase(i, end - i);
				}
				return layout;
			}

			bool LayoutUnchanged() const {
				return !m_WholeLayout.empty() && LayoutStructure(m_Dock.SaveLayout()) == m_RemainingLayout;
			}

			bool DetachPanel(const std::string& key, bool maximize) {
				auto* tab = m_Dock.GetPanel(key);
				if (!tab || !m_Panels.contains(key) || !UIWindow::IsSupported()) return false;
				if (Detached(key)) { FocusPanel(key); return true; }
				if (key == "GameView" && Context().IsPlaying()) {
					ShowStatus("Stop Play mode before moving the Game View to another window.", StatusTone::Warning);
					return false;
				}
				FinishEdits();
				const std::string title = tab->Title + " - Funke";
				UI::WindowOptions options;
				options.Title = title;
				options.Owned = false;
				options.Width = key == "Inspector" || key == "Entities" ? 500 : 960;
				options.Height = 720;
				options.Background = m_Palette.Background;
				auto window = std::make_unique<PanelWindow>();
				window->Doc = UI::OpenWindow(options);
				if (!window->Doc || !UI::GetWindow(*window->Doc)) {
					ShowStatus("Could not open a window for " + tab->Title, StatusTone::Error);
					return false;
				}
				auto* native = UI::GetWindow(*window->Doc);
				if (maximize && !native->IsMaximized()) native->ToggleMaximize();
				window->Menu.Changed = [this] { Invalidate(); };
				window->Menu.Menu().RowHeight = 25;
				window->Menu.Menu().FontSize = 14;
				window->Menu.Menu().MenuWidth = 236;
				if (!m_Dock.IsOpen(key)) m_Dock.Open(key);
				if (m_Windows.empty()) m_WholeLayout = m_Dock.SaveLayout();
				else if (!LayoutUnchanged()) m_WholeLayout.clear();
				TakeTab(key);
				m_RemainingLayout = LayoutStructure(m_Dock.SaveLayout());
				m_Windows.emplace(key, std::move(window));
				native->Focus();
				Invalidate();
				return true;
			}

			void DockPanel(const std::string& key) {
				auto it = m_Windows.find(key);
				if (it == m_Windows.end()) return;
				{
					PanelInput::Scope scope(it->second->Doc);
					m_Panels.at(key)->FinishEdits();
				}
				m_Windows.erase(it);
				if (LayoutUnchanged() && m_Dock.LoadLayout(m_WholeLayout)) {
					for (const auto& [other, window] : m_Windows) TakeTab(other);
				} else {
					// Respect intentional rearrangements made in the main window.
					m_WholeLayout.clear();
					m_Dock.Open(key);
				}
				m_RemainingLayout = LayoutStructure(m_Dock.SaveLayout());
				if (m_Windows.empty()) m_WholeLayout.clear();
				Invalidate();
			}

			// Keep native monitor coordinates separate from dock presets. Reopen on the
			// closest usable display when a monitor has been unplugged.
			void SavePanelWindows() const {
				if (m_EditorContext->GetPaths().Root.empty()) return;
				const auto path = WindowsFile();
				std::error_code ec;
				if (m_Windows.empty() && !std::filesystem::exists(path, ec)) return;
				std::filesystem::create_directories(path.parent_path(), ec);
				std::ostringstream out;
				for (const auto& [key, window] : m_Windows) if (auto* native = UI::GetWindow(*window->Doc)) {
					const auto pos = native->GetPosition(), size = native->GetSize();
					out << std::quoted(key) << ' ' << pos.x << ' ' << pos.y << ' ' << size.x << ' ' << size.y
						<< ' ' << native->IsMaximized() << '\n';
				}
				if (ec || !File::WriteAllText(Path::ToUtf8(path), out.str()))
					FNK_CORE_WARN_TAG("UIEditor", "Could not save window positions");
			}

			void RestorePanelWindows() {
				if (m_EditorContext->GetPaths().Root.empty()) return;
				std::ifstream in(WindowsFile());
				std::string key;
				Vec2Int pos, size;
				bool maximized;
				while (in >> std::quoted(key) >> pos.x >> pos.y >> size.x >> size.y >> maximized) {
					if (!m_Dock.IsOpen(key) || !DetachPanel(key, false)) continue;
					auto* native = UI::GetWindow(*PanelDocument(key));
					SDL_Point center{ pos.x, pos.y };
					SDL_Rect area;
					if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForPoint(&center), &area) && area.w > 320 && area.h > 240) {
						size.x = std::clamp(size.x, 320, area.w);
						size.y = std::clamp(size.y, 200, area.h - 40);
						pos.x = std::clamp(pos.x, area.x, area.x + area.w - size.x);
						pos.y = std::clamp(pos.y, area.y + 32, area.y + area.h - size.y);
						if (!maximized) native->SetSize(size);
						native->SetPosition(pos);
					}
					if (maximized && !native->IsMaximized()) native->ToggleMaximize();
				}
			}

			void DockAllPanels() {
				while (!m_Windows.empty()) {
					const auto key = m_Windows.begin()->first;
					DockPanel(key);
				}
			}

			void BuildWindow(const std::string& key, PanelWindow& window) {
				PanelInput::Scope scope(window.Doc);
				auto& tree = window.Tree;
				auto& panel = *m_Panels.at(key);
				window.Doc->SetTheme(m_Palette.ToTheme(), m_Palette.Popup, m_Palette.Shadow);
				window.Doc->SetFlatControls(!m_Palette.IsGlass());
				UI::SetScaling(*window.Doc, { UI::ScaleMode::Display, m_UiScale });
				window.Menu.Apply(m_Palette);
				tree.Clear();
				auto root = MakeWidget(k_RootKey, 0, Kind::Column);
				root.Background = m_Palette.PanelFill();
				tree.Add(root);
				auto bar = MakeWidget(k_ChromeKey, k_RootKey, Kind::Row);
				bar.Height = 32;
				bar.Padding = 4;
				bar.AlignY = .5f;
				if (!m_Palette.IsGlass()) bar.Background = m_Palette.Background;
				tree.Add(bar);
				Widget title = MakeLabel(k_TopBarKey, bar.Id, m_Palette.MutedText, 13.5f);
				title.X = 6;
				title.AlignY = .5f;
				tree.Add(title, m_Dock.GetPanel(key)->Title);
				tree.Add(MakeWidget(k_SearchCommandsKey, bar.Id, Kind::Spacer));
				auto button = MakeWidget(k_DockBack, bar.Id, Kind::Button);
				button.Width = 88;
				button.Height = 24;
				button.FontSize = 13.5f;
				button.AlignY = .5f;
				button.BorderWidth = -1;
				button.Radius = m_Palette.IsPill() ? 12.f : 4.f;
				button.Background = m_Palette.Surface;
				button.Foreground = m_Palette.Text;
				tree.Add(button, "Dock back");
				tree.Add(MakeWidget(k_DockHostKey, k_RootKey, Kind::Stack));
				panel.Build(tree, k_DockHostKey);
				auto overlay = MakeWidget(k_OverlayKey, 0, Kind::Stack);
				overlay.ZIndex = 5000;
				overlay.Options = Headless;
				tree.Add(overlay);
				panel.BuildPopup(tree, k_OverlayKey);
				window.Menu.BuildPopup(tree, k_OverlayKey);
				Kit::Liquefy(tree, m_Palette);
				Preferences::ApplyEditorFont(tree);
				if (!tree.Submit(*window.Doc)) FNK_CORE_ERROR_TAG("UIEditor", "Detached {} tree was refused", key);
				panel.AfterRebuild();
			}

			void UpdateWindows(float dt) {
				std::vector<std::string> dock;
				std::string shortcutTarget;
				for (auto& [key, owner] : m_Windows) {
					auto& window = *owner;
					auto& doc = *window.Doc;
					PanelInput::Scope scope(&doc);
					auto* native = UI::GetWindow(doc);
					if (!native || native->TakeCloseRequest() || window.DockRequested) { dock.push_back(key); continue; }
					auto& panel = *m_Panels.at(key);
					Kit::ReadEngineKeys(window.Keys, doc);
					if (native->IsFocused() && !m_Dialog && !m_FileTask.valid()) {
						if (window.Menu.IsOpen()) window.Menu.HandleKeys(doc, window.Keys);
						else {
							panel.HandleKeys(doc, window.Keys);
							shortcutTarget = key;
						}
					}
					std::array<UI::Event, 64> events;
					while (const size_t count = doc.Poll(events)) {
						for (size_t i = 0; i < count && !m_Dialog && !m_FileTask.valid(); ++i) {
							const auto& event = events[i];
							if (event.Id == k_DockBack && event.Type == UI::EventType::Click) window.DockRequested = true;
							else if (event.Type == UI::EventType::ContextMenu) ContextMenuAt(doc, event.X, event.Y);
							else Dispatch(doc, event);
						}
					}
					if (window.DockRequested) { dock.push_back(key); continue; }
					if (!m_FileTask.valid()) {
						panel.Update(doc, dt);
						window.Menu.Update(doc, dt);
					}
				}
				for (const auto& key : dock) DockPanel(key);
				// A shortcut may close a window or change the layout.
				if (!m_Dialog && !m_FileTask.valid()) if (auto* focused = Detached(shortcutTarget)) {
					PanelInput::Scope scope(focused->Doc);
					m_Shortcuts.Update(*focused->Doc, focused->Keys);
				}
			}

			bool Dispatch(Document& document, const UI::Event& e) {
				if (m_Dialog) return HandleDialogEvent(document, e);
				if (PanelInput::Document) {
					for (auto& [key, window] : m_Windows) if (window->Doc == &document) {
						if (window->Menu.HandleEvent(document, e)) return true;
						if (e.Type == UI::EventType::Focus || e.Type == UI::EventType::PointerDown || e.Type == UI::EventType::Click)
							Context().UseAssetHistory(key == "Project" || (key == "Inspector" && !Context().SelectedAsset().empty()));
						return m_Panels.at(key)->HandleEvent(document, e);
					}
					return false;
				}
				if (m_Commands.HandleEvent(document, e)) return true;
				if (m_Context.HandleEvent(document, e) || m_Menu.HandleEvent(document, e) || m_Toolbar.HandleEvent(document, e)
					|| m_Status.HandleEvent(document, e))
					return true;
				// Menus, the command search and snackbars retain the last editing context.
				if (e.Type == UI::EventType::PointerDown || e.Type == UI::EventType::Click || e.Type == UI::EventType::ContextMenu
					|| e.Type == UI::EventType::Focus) {
					const bool inspector = (e.Id >= k_GridFirst && e.Id < k_GridFirst + Kit::PropertyGrid::k_LargeRange)
						|| (e.Id >= k_InspectorFirst && e.Id < k_GameViewFirst);
					if (inspector) Context().UseAssetHistory(!Context().SelectedAsset().empty());
					else if ((e.Id >= k_AssetsFirst && e.Id < k_AssetsFirst + Kit::AssetGrid::k_Range)
						|| (e.Id >= k_ProjectFirst && e.Id < k_LogFirst)) Context().UseAssetHistory(true);
					else if ((e.Id >= k_HierarchyFirst && e.Id < k_ProjectFirst) || (e.Id >= k_TreeFirst && e.Id < k_GridFirst)
						|| (e.Id >= k_AnimationFirst && e.Id < k_ProfilerFirst)) Context().UseAssetHistory(false);
				}
				// Panels first: their widgets sit inside the dock, which would otherwise see their events as its own.
				for (auto& [key, panel] : m_Panels) if (m_Dock.IsOpen(key) && panel->HandleEvent(document, e)) return true;
				if (e.Type == UI::EventType::ContextMenu && OpenTabMenu(e)) return true;
				if (e.Id == k_SearchCommandsKey) {
					if (e.Type == UI::EventType::Click) OpenCommandSearch();
					return true;
				}
				// The dock restores the original tab on cancellation. A release outside the
				// main window can then move that tab into an independent desktop window.
				if (e.Type == UI::EventType::DragCancel && !m_Dock.DraggedPanel().empty()
					&& Funke::Input::GetMouseUp(MouseButton::Left) && !Funke::Input::GetKeyDown(KeyCode::Esc)) {
					const auto key = m_Dock.DraggedPanel();
					const bool handled = m_Dock.HandleEvent(document, e);
					auto* main = Application::GetWindow()->GetNativeWindow();
					float x = 0, y = 0;
					SDL_GetGlobalMouseState(&x, &y);
					SDL_Rect area;
					SDL_Point point{ int(x), int(y) };
					if (SDL_GetWindowPosition(main, &area.x, &area.y) && SDL_GetWindowSize(main, &area.w, &area.h)
						&& !SDL_PointInRect(&point, &area) && DetachPanel(key, false)) {
						auto* window = UI::GetWindow(*PanelDocument(key));
						window->SetPosition({ point.x - 50, point.y });
					}
					return handled;
				}
				return m_Dock.HandleEvent(document, e);
			}

			// Right click on a panel's tab: close it or the others of its group, float or dock it, reset the layout.
			bool OpenTabMenu(const UI::Event& e) {
				for (const PanelSpec& spec : k_Panels) {
					if (e.Id != m_Dock.PartKey(std::string("t:") + spec.Key)) continue;
					const std::string key = spec.Key;
					std::vector<Kit::MenuItem> items;
					if (spec.Closable) items.emplace_back("Close Tab", [this, key] { m_Dock.Close(key); });
					const auto canCloseOther = [this, key](const PanelSpec& other) {
						return other.Closable && other.Key != key && m_Dock.IsOpen(other.Key)
							&& m_Dock.GroupNumber(other.Key) == m_Dock.GroupNumber(key);
					};
					if (std::any_of(std::begin(k_Panels), std::end(k_Panels), canCloseOther)) {
						items.emplace_back("Close Other Tabs", [this, canCloseOther] {
							for (const PanelSpec& other : k_Panels)
								if (canCloseOther(other)) m_Dock.Close(other.Key);
						});
					}
					if (!items.empty()) items.push_back(Kit::MenuItem::Sep());
					if (UIWindow::IsSupported()) items.emplace_back("Open in New Window", [this, key] { DetachPanel(key, false); });
					if (m_Dock.IsFloating(key)) items.emplace_back("Dock", [this, key] { m_Dock.Dock(key); Invalidate(); }).Glyph = Icon("ui_layout", k_MenuIcon, Kit::Icons::Layout);
					else items.emplace_back("Float", [this, key, x = e.X, y = e.Y] { m_Dock.Float(key, std::max(0.f, x - 60), y, 640, 420); Invalidate(); })
						.Glyph = Icon("launch_standalone", k_MenuIcon, Kit::Icons::External);
					items.emplace_back("Reset Layout", [this] { ResetLayout(); ShowStatus("Layout reset"); }).Glyph = Icon("reset", k_MenuIcon, Kit::Icons::Refresh);
					OpenContextMenu(std::move(items), e.X, e.Y);
					return true;
				}
				for (const auto& script : m_Scripts) {
					const auto key = "ScriptWindow_" + script.Type;
					if (e.Id != m_Dock.PartKey("t:" + key)) continue;
					OpenContextMenu({ { "Open in New Window", [this, key] { DetachPanel(key, false); } },
						{ "Close Tab", [this, key] { m_Dock.Close(key); } } }, e.X, e.Y);
					return true;
				}
				return false;
			}

			void ContextMenuAt(Document& document, float x, float y) {
				Key keys[32];
				const size_t count = std::min(document.HitTestAll(x, y, keys), std::size(keys));
				// The front control takes it, as the document's own ContextMenu would name the control under the pointer.
				for (size_t i = 0; i < count; ++i) {
					Widget widget;
					if (keys[i] == k_OverlayKey || !document.GetWidget(keys[i], widget)) continue;
					const bool control = widget.Type == Kind::Button || widget.Type == Kind::Toggle || widget.Type == Kind::TextField
						|| widget.Type == Kind::Dropdown || widget.Type == Kind::Checkbox || widget.Type == Kind::Slider
						|| (widget.Options & (PointerEvents | Draggable));
					if (!control) continue;
					Dispatch(document, UI::Event{ keys[i], UI::EventType::ContextMenu, 0, 0, x, y });
					return;
				}
			}

			void UpdateGameInput(EditorContext& context) {
				Document& document = *context.GetDocument();
				constexpr Key image = k_GameViewFirst + 3;
				Rect bounds;
				const bool visible = context.IsPlaying() && IsPanelShown("GameView") && document.GetBounds(image, bounds);
				const float scale = context.GetUIScale();
				const bool wasFocused = m_GameFocused;
				const bool clicked = visible && Funke::Input::GetMouseDown(MouseButton::Left)
					&& (document.Hovered() == image || document.IsPressed(image));
				if (!visible) m_GameFocused = false;
				else if (!m_GameVisible) m_GameFocused = true;
				else if (Funke::Input::GetMouseDown(MouseButton::Left) || Funke::Input::GetMouseDown(MouseButton::Right)
					|| Funke::Input::GetMouseDown(MouseButton::Middle)) {
					// HitTest also returns the empty full-screen popup layer. Hovered resolves the input owner.
					m_GameFocused = document.Hovered() == image || document.IsPressed(image);
				}
				m_GameVisible = visible;
				const bool blocked = m_Dialog || m_Commands.IsOpen() || m_Context.IsOpen() || m_Menu.IsOpen()
					|| document.FocusedField() || (!Application::GetWindow()->IsFocused() && !RunAutomation::IsActive());
				auto* window = Application::GetWindow();
				if (!context.IsPlaying() && window->GetCursorMode()) window->SetCursorMode(0);
				const int mode = window->GetCursorMode();
				if (!context.IsPlaying() || clicked || (m_GameFocused && (!wasFocused || (mode && !m_LastCursorMode))))
					m_CursorReleased = false;
				else if (mode && m_GameFocused && Funke::Input::GetKeyDown(KeyCode::Esc)) m_CursorReleased = true;
				m_LastCursorMode = mode;
				const bool gameInput = m_GameFocused && !blocked && !m_CursorReleased;
				ApplicationEditorAccess::SetGameInputEnabled(gameInput);
				if (visible && context.SurfaceWidth > 0) {
					const Vec2 size = Window::ToViewportLocalPosition({ 1, 1 });
					const float sx = context.SurfaceWidth / std::max(1.f, bounds.Width * scale);
					const float sy = context.SurfaceHeight / std::max(1.f, bounds.Height * scale);
					Window::SetUIRegion(int(std::lround(bounds.X * scale * sx)), int(std::lround(bounds.Y * scale * sy)),
						context.SurfaceWidth, context.SurfaceHeight, { size.x * sx, size.y * sy });
				}
				else if (visible) Window::SetUIRegion(int(std::lround(bounds.X * scale)), int(std::lround(bounds.Y * scale)),
					int(std::lround(bounds.Width * scale)), int(std::lround(bounds.Height * scale)), Window::ToViewportLocalPosition({ 1, 1 }));
				// Relative mode parks the mouse at the center of the published game surface.
				window->SetCursorModeSuspended(!gameInput);
				const bool custom = visible && !blocked && !m_CursorReleased
					&& (m_GameFocused || document.Hovered() == image) && window->HasGameCursor();
				window->SetGameCursorEnabled(custom);
			}

			void AfterEvents(EditorContext& context) override {
				Flush(context);
				UpdateGameInput(context);
				// Shortcuts run before the document receives typed text. Focus the new field only after that input batch.
				if (m_Dialog && m_DialogFocus) {
					context.GetDocument()->SetFocus(m_Dialog->Field ? k_DialogField : 0);
					m_DialogFocus = false;
				}
			}

			void Shutdown(EditorContext&) override {
				while (m_FileTask.valid()) { m_FileTask.wait(); PollFileWork(); }
				PollHistoryWork(true);
				SavePanelWindows();
				DockAllPanels();
				if (SceneExtensions::Editor().Host == this) SceneExtensions::Editor() = {};
				SaveLayoutIfChanged();
				Preferences::Flush();
				DevConsole::Unregister("editor.undo");
				DevConsole::Unregister("editor.redo");
				DevConsole::Unregister("editor.pick");
				DevConsole::Unregister("uied");
				SpriteEditorWindow::Shutdown();
				SettingsWindows::Shutdown();
				BuildWindows::Shutdown();
				Win32BuildProgressWindow::Hide();
				m_Panels.clear();
				EditorIcons::Shutdown();
			}

			// ---- ShellHost ----

			EditorContext& Context() override { return *m_EditorContext; }
			const Kit::Palette& Palette() const override { return m_Palette; }
			void Invalidate() override { m_Dirty = true; }

			void ShowStatus(std::string text, StatusTone tone = StatusTone::Info) override {
				if (tone == StatusTone::Error) FNK_CORE_ERROR_TAG("UIEditor", "{}", text);
				else if (tone == StatusTone::Warning) FNK_CORE_WARN_TAG("UIEditor", "{}", text);
				else FNK_CORE_INFO_TAG("UIEditor", "{}", text);
				m_Message = std::move(text);
				m_MessageTone = tone;
				m_MessageTime = 5;
				Invalidate();
			}

			void OpenContextMenu(std::vector<Kit::MenuItem> items, float x, float y) override {
				m_Menu.Close();
				if (PanelInput::Document) {
					for (auto& [key, window] : m_Windows) if (window->Doc == PanelInput::Document) {
						window->Menu.Items = std::move(items);
						window->Menu.Open(std::max(0.f, x - 2), std::max(0.f, y - 2));
						Invalidate();
						return;
					}
				}
				m_Context.Items = std::move(items);
				// A unit inside the pointer: the press that opened the menu lands on the menu, not on its outside catcher.
				m_Context.Open(std::max(0.f, x - 2), std::max(0.f, y - 2));
				Invalidate();
			}

			void FocusPanel(const std::string& key) override {
				if (auto* window = Detached(key)) {
					if (auto* native = UI::GetWindow(*window->Doc)) native->Focus();
				} else m_Dock.Open(key);
				Invalidate();
			}

			bool IsPanelShown(const std::string& key) const override {
				return Detached(key) || (m_Dock.IsOpen(key) && m_Dock.PartKey("p:" + key) != 0 && m_Built.contains(key));
			}

			void RequestSceneLoad(const std::string& sceneName) override {
				if (Context().MultipleScenes() && SceneManager::IsSceneLoaded(sceneName) && Context().GetPaths().SceneName != sceneName) {
					Run("scene.activate " + sceneName);
					return;
				}
				const bool reload = sceneName == Context().GetPaths().SceneName;
				ConfirmDiscard(reload ? "reloading from disk" : "opening " + sceneName, [this, sceneName] {
					m_EditorContext->RequestSceneLoad(sceneName);
				});
			}

			bool RunCommand(std::string_view command) override { return Run(command); }

			void Confirm(std::string title, std::string message, std::string ok, std::function<void()> done) override {
				DialogSpec dialog;
				dialog.Title = std::move(title);
				dialog.Message = std::move(message);
				dialog.Destructive = ok == "Delete";
				dialog.Buttons.push_back({ std::move(ok), std::move(done) });
				dialog.Buttons.push_back({ "Cancel", {} });
				ShowDialog(std::move(dialog));
			}

			void AskText(std::string title, std::string message, std::string text, std::function<void(const std::string&)> done, bool multiline = false) override {
				DialogSpec dialog;
				dialog.Title = std::move(title);
				dialog.Message = std::move(message);
				dialog.Field = true;
				dialog.FieldText = std::move(text);
				dialog.Multiline = multiline;
				dialog.Buttons.push_back({ multiline ? "Apply" : "OK", [this, done] { if (done) done(m_DialogText); } });
				dialog.Buttons.push_back({ "Cancel", {} });
				ShowDialog(std::move(dialog));
			}

		private:
			// Rebuilds and submits the whole tree when a control or panel asked for it.
			void Flush(EditorContext& context) {
				if (!m_Dirty) return;
				m_Dirty = false;
				Document& document = *context.GetDocument();
				RefreshMenuChecks();
				m_Tree.Clear();
				Widget root = MakeWidget(k_RootKey, 0, Kind::Stack);
				root.Background = m_Palette.Background;
				m_Tree.Add(root);
				// Glass needs something colorful behind it to frost; the other themes keep the flat background.
				if (m_Palette.IsGlass()) Kit::AddBackdrop(m_Tree, k_BackdropKey * 1000, k_RootKey, m_Palette);
				Widget chrome = MakeWidget(k_ChromeKey, k_RootKey, Kind::Column);
				m_Tree.Add(chrome);
				BuildTopBar(m_Tree);
				Widget dockHost = MakeWidget(k_DockHostKey, k_ChromeKey, Kind::Stack);
				// Glass panels float on the backdrop with room around them; flat themes keep the panels close.
				dockHost.Padding = m_Palette.IsGlass() ? 8.f : 0.f;
				m_Tree.Add(dockHost);
				m_Dock.Build(m_Tree, k_DockHostKey);
				if (m_Toast.Visible()) BuildHistoryToast(document);
				m_Status.Build(m_Tree, k_ChromeKey);
				Widget overlay = MakeWidget(k_OverlayKey, 0, Kind::Stack);
				overlay.ZIndex = 5000;
				// Only the popups in this layer should intercept files dragged over the panels.
				overlay.Options = Headless;
				m_Tree.Add(overlay);
				m_Dock.BuildPopup(m_Tree, k_OverlayKey);
				for (auto& [key, panel] : m_Panels) if (m_Dock.IsOpen(key)) panel->BuildPopup(m_Tree, k_OverlayKey);
				m_Menu.BuildPopup(m_Tree, k_OverlayKey);
				m_Context.BuildPopup(m_Tree, k_OverlayKey);
				m_Commands.BuildPopup(m_Tree, k_OverlayKey);
				BuildDialog(m_Tree);
				if (const auto* project = ProjectManager::GetCurrentProject(); project && m_Splash.IsActive()) {
					Rect window;
					if (document.GetBounds(k_RootKey, window)) m_Splash.Build(m_Tree, k_SplashFirst, k_OverlayKey, window.Width, window.Height, *project);
				}
				// Liquid: every control and selection pill turns to Funke.UI's liquid glass (no-op on Dark and Light).
				Kit::Liquefy(m_Tree, m_Palette);
				Preferences::ApplyEditorFont(m_Tree);
				if (!m_Tree.Submit(document)) FNK_CORE_WARN_TAG("UIEditor", "The editor UI tree was refused by Funke.UI");
				m_Toast.Update(document, 0);
				// Which panels' content exists in this build (only a group's shown tab is built).
				m_Built.clear();
				for (const auto& [name, panel] : m_Panels) {
					Widget widget;
					if (const Key key = m_Dock.PartKey("p:" + name); key && document.GetWidget(key, widget)) m_Built.insert(name);
				}
				for (auto& [key, panel] : m_Panels) if (!Detached(key)) panel->AfterRebuild();
				for (auto& [key, window] : m_Windows) BuildWindow(key, *window);
				// The upper docking target can cross the snackbar even with both view toolbars clear.
				if (m_Toast.Visible() && !m_Dock.DraggedPanel().empty()) {
					Rect target, bar;
					Widget toast;
					if (document.GetBounds(m_Dock.PartKey("outer/Top"), target) && document.GetBounds(k_ToastKey, bar)
						&& document.GetWidget(k_ToastKey, toast) && bar.X < target.X + target.Width && bar.X + bar.Width > target.X
						&& bar.Y < target.Y + target.Height + 8 && bar.Y + bar.Height > target.Y)
						document.SetGeometry(k_ToastKey, { toast.X, toast.Y + target.Y + target.Height + 8 - bar.Y, toast.Width, toast.Height });
				}
				m_Commands.Update(document, 0);
			}

			void ApplyPalette(const Kit::Palette& palette) {
				m_Palette = palette;
				PackageInspector::ApplyPalette(palette);
				m_EditorContext->GetDocument()->SetTheme(palette.ToTheme(), palette.Popup, palette.Shadow);
				m_EditorContext->GetDocument()->SetFlatControls(!palette.IsGlass());
				m_Menu.Apply(palette);
				// The bars around the dock share the tab strips' darker tone, so only panels and their tabs stand out.
				if (!palette.IsGlass()) m_Menu.Background = palette.Background;
				m_Commands.Apply(palette);
				m_Toolbar.Apply(palette);
				// The play controls sit in the menu bar, as in the editor: no fill of their own.
				m_Toolbar.Background = 0;
				m_Status.Apply(palette);
				if (!palette.IsGlass()) m_Status.Background = palette.Background;
				m_Toast.Apply(palette);
				m_Context.Apply(palette);
				m_Dock.Apply(palette);
				for (auto& [key, panel] : m_Panels) panel->Apply(palette);
				Invalidate();
			}

			Panel* Find(const std::string& key) {
				const auto it = m_Panels.find(key);
				return it == m_Panels.end() ? nullptr : it->second.get();
			}

			bool Run(std::string_view command) {
				if (m_FileTask.valid() || PackageInspector::Active()) return false;
				if (Context().SceneOpenId()) {
					if (command == "scene.cancel" || command == "dialog 0") {
						SceneManager::CancelSceneLoad(Context().SceneOpenId());
						return true;
					}
					return false;
				}
				if (command.starts_with("entity.")) {
					if (Preview.Active()) return true; // The scene tree is hidden.
					FinishEdits();
				}
				if (RunShellCommand(command)) { Invalidate(); return true; }
				for (auto& [key, panel] : m_Panels) {
					PanelInput::Scope scope(PanelDocument(key));
					if (panel->RunCommand(command)) { Invalidate(); return true; }
				}
				return false;
			}

			static Kit::Icon Icon(std::string_view name, float size, Kit::Icon fallback = {}) { return EditorIcons::Get(name, size, fallback); }

			void ApplyDockIcons() {
				for (const PanelSpec& spec : k_Panels)
					if (Kit::DockSpace::Panel* panel = m_Dock.GetPanel(spec.Key)) panel->Glyph = Icon(spec.Icon, m_Dock.FontSize, spec.Fallback);
			}

			// ---- menus ----

			bool m_StartupPending = true;
			std::vector<std::string> m_StartupScripts;

			// Scripted runs (Run.ps1 -Play, -StopAfter, -ReloadAfter): once each, also across the reload they ask for.
			void RunStartupAutomation() {
				static bool s_Play = StartupOption("FUNKE_EDITOR_AUTOPLAY") == "1";
				static double s_StopAfter = std::atof(StartupOption("FUNKE_EDITOR_AUTOSTOP").c_str());
				static const std::string s_Reload = StartupOption("FUNKE_EDITOR_AUTORELOAD");
				static double s_ReloadAfter = std::atof(s_Reload.c_str());
				if (m_StartupPending) return;
				const double seconds = Time::GetDeltaTimeUnscaled();
				if (s_Play) {
					s_Play = false;
					if (!Context().IsPlaying()) TogglePlay();
				}
				if (s_StopAfter > 0 && Context().IsPlaying() && (s_StopAfter -= seconds) <= 0) TogglePlay();
				if (s_ReloadAfter > 0 && (s_ReloadAfter -= seconds) <= 0) {
					// "<seconds>:<module>" removes that engine module first.
					if (const auto separator = s_Reload.find(':'); separator != s_Reload.npos)
						if (FunkeProject* project = ProjectManager::GetCurrentProject())
							FNK_INFO_TAG("UIEditor", "Autoreload: {}", FunkePackageInstaller::DisableModule(*project, s_Reload.substr(separator + 1)).Message);
					ReloadApp();
				}
			}

			void OpenRequestedTools() {
				if (const auto view = StartupOption("FUNKE_EDITOR_FOCUS_VIEW"); view == "editor") FocusPanel("EditorView");
				else if (view == "game") FocusPanel("GameView");
				if (const auto mode = StartupOption("FUNKE_EDITOR_DRAW_MODE"); mode == "triangle" || mode == "mixed") Run("view.draw " + mode);
				if (const auto name = StartupOption("FUNKE_EDITOR_SELECT"); !name.empty()) {
					auto* scene = Context().GetEditedScene();
					for (const EntityHandle entity : scene->GetRegistry().view<EntityHandle>()) {
						if (Context().IsEditorOnly(entity) || EntityName(*scene, entity) != name) continue;
						Context().Select(entity);
						Run("view.frame");
						break;
					}
				}
				const auto open = StartupOption("FUNKE_EDITOR_OPEN");
				std::string_view list(open);
				while (!list.empty()) {
					const auto comma = list.find(',');
					const auto part = list.substr(0, comma);
					list = comma == list.npos ? std::string_view{} : list.substr(comma + 1);
					if (part.starts_with("script:")) m_StartupScripts.push_back("ScriptWindow_" + std::string(part.substr(7)));
					else if (part == "animation") FocusPanel("Animation");
					else if (part == "animator") FocusPanel("Animator");
					else if (part == "profiler") FocusPanel("Profiler");
					else if (part == "gamestats") {
						bool on = false;
						if (m_Panels.at("GameView")->QueryFlag("game.stats", on) && !on) Run("game.stats");
					} else if (part == "build" || part == "buildprofiles" || part == "packages"
						|| part == "preferences" || part == "projectsettings") Run("window." + std::string(part));
					else if (part.starts_with("projectsettings:")) {
						Run("window.projectsettings");
						Run("settings.category " + std::string(part.substr(16)));
					} else if (part.starts_with("settingssearch:")) {
						Run("window.projectsettings");
						Run("settings.search " + std::string(part.substr(15)));
					}
				}
				OpenRequestedScripts();
			}

			void OpenRequestedScripts() {
				std::erase_if(m_StartupScripts, [this](const std::string& id) {
					if (!m_Panels.contains(id)) return false;
					FocusPanel(id);
					return true;
				});
			}

			std::vector<ScriptWindowType> m_Scripts;
			std::string m_ScriptJson;
			float m_ScriptPoll = 0;
			Key m_NextScriptKey = Key(1) << 40;

			bool RefreshScriptWindows() {
				const auto json = ScriptEngine::GetEditorWindowTypes();
				if (json == m_ScriptJson) return false;
				m_ScriptJson = json;
				m_Scripts = ParseScriptWindowTypes(json);
				std::erase_if(m_Scripts, [](const ScriptWindowType& script) {
					return script.Type.find_first_of("[]|(),:;") != std::string::npos;
				});
				for (const auto& script : m_Scripts) {
					const auto id = "ScriptWindow_" + script.Type;
					if (m_Panels.contains(id)) {
						if (auto* tab = m_Dock.GetPanel(id)) tab->Title = script.Title;
						continue;
					}
					auto panel = std::make_unique<ScriptWindowPanel>(*this, m_NextScriptKey, script, id,
						[this, id] { return Detached(id) || m_Dock.IsOpen(id); },
						[this, id] {
							auto* doc = PanelDocument(id);
							return !m_Dialog && (doc ? UI::GetWindow(*doc)->IsFocused() : m_Dock.ActivePanel() == id);
						});
					m_NextScriptKey += Kit::PropertyGrid::k_Range;
					panel->Apply(m_Palette);
					m_Dock.AddPanel(id, script.Title, [view = panel.get()](WidgetTree& tree, Key content) { view->Build(tree, content); }, true);
					m_Panels.emplace(id, std::move(panel));
				}
				return true;
			}

			void BuildMenus() {
				m_Menu.Menus.clear();
				// The editor's brand mark at the left of the menu bar.
				m_Menu.Logo = Icon("funke_brand", m_Menu.LogoSize);
				const bool playing = Context().IsPlaying();
				// The menus, left to right.
				// Entries for windows this shell does not have yet stay visible but disabled.
				Kit::MenuItem& app = m_Menu.Menus.emplace_back("Application");
				Kit::MenuItem& save = app.Add({ Context().IsEditingPrefab() ? "Save Prefab" : "Save Scene", [this] { SaveScene(); }, Context().MultipleScenes() ? "" : "Ctrl+S" });
				save.Glyph = Icon("save", k_MenuIcon, Kit::Icons::Save);
				save.Enabled = !playing;
				if (Context().MultipleScenes()) app.Add({ "Save All Scenes", [this] { SaveAllScenes(); }, "Ctrl+S" }).Enabled = !playing;
				app.Add({ "Recover Unsaved Changes", [this] { ShowRecovery(); } }).Enabled = !playing && !Context().IsEditingPrefab();
				if (Preview.Active())
					app.Add({ Context().IsEditingPrefab() ? "Back to Prefab" : "Back to Scene", [this] { Run("view.back"); } }).Glyph = Icon("arrow_left", k_MenuIcon, Kit::Icons::ChevronLeft);
				else if (Context().IsEditingPrefab())
					app.Add({ "Back to Scene", [this] { Run("prefab.close"); } }).Glyph = Icon("arrow_left", k_MenuIcon, Kit::Icons::ChevronLeft);
				auto& quit = app.Add({ "Quit", [] { Application::RequestQuit(); } });
				quit.Glyph = Icon("ui_quit", k_MenuIcon);
				quit.Tooltip = "Closing the editor clears undo and redo history, even after saving.";
				Kit::MenuItem& reload = app.Add({ EditorRestart::HasPending() ? "Reload App (pending)" : "Reload App", [this] { ReloadApp(); } });
				reload.Glyph = Icon("reset", k_MenuIcon, Kit::Icons::Refresh);
				reload.Tooltip = "Reload the editor and clear undo and redo history.";

				Kit::MenuItem& project = m_Menu.Menus.emplace_back("Project");
				// Build and Build Profiles open as OS windows of their own (BuildWindow.cpp), as Project Settings does.
				Kit::MenuItem& build = project.Add({ "Build", [this] { Run("window.build"); } });
				build.Glyph = Icon("hammer", k_MenuIcon);
				build.Enabled = m_HasProjectSettings;
				Kit::MenuItem& profiles = project.Add({ "Build Profiles\xE2\x80\xA6", [this] { Run("window.buildprofiles"); } });
				profiles.Glyph = Icon("ui_build_profiles", k_MenuIcon);
				profiles.Enabled = m_HasProjectSettings;
				Kit::MenuItem& settings = project.Add({ "Project Settings", [this] { Run("window.projectsettings"); } });
				settings.Glyph = Icon("settings_gear", k_MenuIcon, Kit::Icons::Gear);
				settings.Enabled = m_HasProjectSettings;
				project.Add(Kit::MenuItem::Sep());
				auto& packages = project.Add({ "Package Manager", [this] { Run("window.packages"); } });
				packages.Glyph = Icon("ui_package", k_MenuIcon);
				packages.Enabled = m_HasProjectSettings;

				Kit::MenuItem& edit = m_Menu.Menus.emplace_back("Edit");
				const std::string undoLabel = Context().UndoLabel(), redoLabel = Context().RedoLabel();
				Kit::MenuItem& undo = edit.Add({ "Undo", [this] { UndoStep(false); }, "Ctrl+Z" });
				undo.Glyph = Icon("undo", k_MenuIcon, Kit::Icons::Undo);
				undo.Enabled = !undoLabel.empty() && !HistoryBlocked();
				undo.Tooltip = HistoryTip(false);
				Kit::MenuItem& redo = edit.Add({ "Redo", [this] { UndoStep(true); }, "Ctrl+Y" });
				redo.Glyph = Icon("redo", k_MenuIcon, Kit::Icons::Redo);
				redo.Enabled = !redoLabel.empty() && !HistoryBlocked();
				redo.Tooltip = HistoryTip(true);
				edit.Add(Kit::MenuItem::Sep());
				Kit::MenuItem& view = edit.Add({ "View" });
				view.Glyph = Icon("eye_open", k_MenuIcon, Kit::Icons::Eye);
				const auto heading = [&](Kit::MenuItem& menu, std::string text) { menu.Add({ std::move(text) }).Enabled = false; };
				const auto flag = [&](Kit::MenuItem& menu, std::string text, std::string command) {
					Kit::MenuItem& item = menu.Add({ std::move(text), [this, command] { Run(command); } });
					item.Checkable = true;
					item.Tag = k_FlagTag;
				};
				// Edit > View: the views' toolbar options, as the editor's Editor View and Game View settings.
				heading(view, "Editor View");
				view.Add({ "Editor View Settings", [this] { Run("view.settings"); } });
				flag(view, "Grid and Axes", "view.grid");
				flag(view, "Gizmos", "view.gizmos");
				flag(view, "Grid Snap", "view.snap");
				flag(view, "Local Axes", "view.local");
				view.Add(Kit::MenuItem::Sep());
				heading(view, "Game View");
				view.Add({ "Game View Settings", [this] { Run("game.settings"); } });
				flag(view, "VSync", "game.vsync");
				flag(view, "Stats", "game.stats");
				flag(view, "Logs", "game.logs");
				flag(view, "Edit UI", "game.editui");
				Kit::MenuItem& layout = edit.Add({ "Layout" });
				layout.Glyph = Icon("ui_layout", k_MenuIcon, Kit::Icons::Layout);
				layout.Add({ "Default", [this] { ResetLayout(); ShowStatus("Layout reset"); } }).Glyph = Icon("ui_layout", k_MenuIcon, Kit::Icons::Layout);
				layout.Add(Kit::MenuItem::Sep());
				// Permanent panels are focus commands. Only optional panels toggle visibility.
				for (const PanelSpec& spec : k_Panels) {
					const std::string key = spec.Key;
					if (!spec.Closable) {
						layout.Add({ spec.Title, [this, key] { FocusPanel(key); } }).Glyph = Icon(spec.Icon, k_MenuIcon, spec.Fallback);
						continue;
					}
					Kit::MenuItem& item = layout.Add({ spec.Title, [this, key] {
						if (m_Dock.IsOpen(key)) m_Dock.Close(key);
						else FocusPanel(key);
					} });
					item.Checkable = true;
					item.Tag = k_PanelTag + uint64_t(&spec - k_Panels);
				}
				layout.Add(Kit::MenuItem::Sep());
				// Saved presets load from here; Manage opens them in Editor Preferences > Layouts.
				for (const std::string& name : Preferences::ListLayouts())
					layout.Add({ name, [this, name] {
						const std::string text = Preferences::ReadLayout(name);
						if (!text.empty() && RestoreLayout(text)) { Preferences::ActiveLayout() = name; ShowStatus("Layout " + name + " loaded"); Invalidate(); }
						else ShowStatus("Layout " + name + " could not be loaded", StatusTone::Warning);
					} }).Glyph = Icon("ui_layout", k_MenuIcon, Kit::Icons::Layout);
				layout.Add({ "Manage layouts...", [this] {
					OpenSettingsWindow(true);
					SettingsWindows::ShowCategory(SettingsWindows::Kind::Preferences, "Layouts");
				} }).Glyph = Icon("settings", k_MenuIcon, Kit::Icons::Gear);
				// The Editor Preferences window, and its theme and text scale as submenus.
				Kit::MenuItem& preferences = edit.Add({ "Preferences..." });
				preferences.Glyph = Icon("settings", k_MenuIcon, Kit::Icons::Gear);
				preferences.Add({ "All Preferences...", [this] { OpenSettingsWindow(true); } }).Glyph = Icon("settings", k_MenuIcon, Kit::Icons::Gear);
				preferences.Add(Kit::MenuItem::Sep());
				Kit::MenuItem& theme = preferences.Add({ "Theme" });
				theme.Glyph = Icon(m_Theme == ThemeKind::Light ? "theme_light" : "theme_dark", k_MenuIcon);
				using PrefTheme = Preferences::Theme;
				const std::tuple<const char*, PrefTheme, const char*> themes[] = { { "Light", PrefTheme::Light, "theme_light" }, { "Dark", PrefTheme::Dark, "theme_dark" },
					{ "System", PrefTheme::System, "monitor" }, { "Liquid", PrefTheme::Liquid, "" } };
				for (const auto& [title, kind, glyph] : themes) {
					Kit::MenuItem& item = theme.Add({ title, [this, kind] { Preferences::Get().EditorTheme = kind; Preferences::Changed(); } });
					item.Tag = k_ThemeTag + uint64_t(kind);
					if (*glyph) item.Glyph = Icon(glyph, k_MenuIcon);
				}
				Kit::MenuItem& scale = preferences.Add({ "Text Scale" });
				scale.Glyph = Icon("zoom_in", k_MenuIcon, Kit::Icons::Target);
				for (const float factor : k_UiScales) {
					const int percent = int(std::lround(factor * 100));
					Kit::MenuItem& item = scale.Add({ std::to_string(percent) + "%", [percent] { Preferences::Get().EditorFontZoomPercent = percent; Preferences::Changed(); } });
					item.Tag = k_ScaleTag + uint64_t(std::lround(factor * 100));
				}

				Kit::MenuItem& tools = m_Menu.Menus.emplace_back("Tools");
				tools.Add({ "Search Commands...", [this] { OpenCommandSearch(); }, "Ctrl+K" }).Glyph = Icon("search", k_MenuIcon, Kit::Icons::Search);
				tools.Add(Kit::MenuItem::Sep());
				tools.Add({ "Recompile Scripts", [this] { Run("scripts.compile"); } }).Glyph = Icon("reset", k_MenuIcon);
				tools.Add({ "Profiler", [this] { Run("window.profiler"); }, "Ctrl+F6" }).Glyph = Icon("ui_profiler", k_MenuIcon);
				tools.Add({ "Sprite Editor", [this] { Run("window.sprite"); } }).Glyph = Icon("image", k_MenuIcon, Kit::Icons::File);
				for (const auto& script : m_Scripts) {
					auto* parent = &tools;
					const auto path = SplitMenuPath(script.Menu);
					for (size_t i = 0; i + 1 < path.size(); ++i) {
						auto& children = parent->Items;
						auto found = std::find_if(children.begin(), children.end(), [&](const auto& item) { return item.Text == path[i] && !item.Items.empty(); });
						parent = found == children.end() ? &parent->Add({ path[i] }) : &*found;
					}
					const auto id = "ScriptWindow_" + script.Type;
					parent->Add({ path.empty() ? script.Title : path.back(), [this, id] { FocusPanel(id); } });
				}
				auto& strings = tools.Add({ "String Tables", [this] { Run("window.strings"); } });
				strings.Glyph = Icon("translate", k_MenuIcon);
				strings.Enabled = ProjectManager::GetCurrentProject() != nullptr;
				Kit::MenuItem& animation = tools.Add({ "Animation", [this] {
					if (m_Dock.IsOpen("Animation")) m_Dock.Close("Animation");
					else FocusPanel("Animation");
					Invalidate();
				} });
				animation.Glyph = Icon("ui_animation", k_MenuIcon, Kit::Icons::Rotate);
				animation.Checkable = true;
				animation.Tag = k_PanelTag + 5;
				Kit::MenuItem& animator = tools.Add({ "Animator", [this] {
					if (m_Dock.IsOpen("Animator")) m_Dock.Close("Animator");
					else FocusPanel("Animator");
					Invalidate();
				} });
				animator.Glyph = Icon("ui_animator", k_MenuIcon, Kit::Icons::Layout);
				animator.Checkable = true;
				animator.Tag = k_PanelTag + 7;
			}

			// Tags of the menu items RefreshMenuChecks keeps up to date.
			static constexpr uint64_t k_PanelTag = 100, k_ThemeTag = 200, k_ScaleTag = 300, k_FlagTag = 1000;

			void BuildTopBar(WidgetTree& tree) {
				const Kit::Palette& p = m_Palette;
				Widget bar = MakeWidget(k_TopBarKey, k_ChromeKey, Kind::Stack);
				bar.Height = m_Menu.Height;
				tree.Add(bar);
				m_Menu.Build(tree, k_TopBarKey);
				m_Toolbar.Build(tree, k_TopBarKey);
				// "Search commands" at the right, as the editor's command palette button.
				Widget search = MakeWidget(k_SearchCommandsKey, k_TopBarKey, Kind::Button);
				search.Width = 210;
				search.Height = m_Menu.Height - 12;
				search.AlignX = 1;
				search.AlignY = .5f;
				search.X = -6;
				search.Padding = 0;
				search.Radius = p.IsPill() ? search.Height * .5f : 4.f;
				search.Background = p.IsGlass() ? p.Surface : p.Panel;
				search.BorderWidth = p.IsPill() ? -1.f : 1.f;
				search.BorderColor = p.Border;
				Kit::AddTip(tree, search, {}, "Search commands (Ctrl+K)", "Search commands");
				Widget row = MakeWidget(k_SearchCommandsRow, k_SearchCommandsKey, Kind::Row);
				row.Gap = 7;
				row.Padding = 4;
				row.AlignY = .5f;
				tree.Add(row);
				Widget lead = MakeWidget(14, k_SearchCommandsRow, Kind::Spacer);
				lead.Width = 1;
				tree.Add(lead);
				Kit::AddIcon(tree, k_SearchCommandsIcon, k_SearchCommandsRow, Icon("search", 13, Kit::Icons::Search), 13, p.MutedText);
				Widget label = MakeLabel(k_SearchCommandsText, k_SearchCommandsRow, p.MutedText, 13);
				label.Width = 0;
				label.AlignY = .5f;
				tree.Add(label, "Search commands");
				Widget keys = MakeLabel(15, k_SearchCommandsRow, p.MutedText, 12);
				keys.AlignY = .5f;
				tree.Add(keys, "Ctrl+K");
				Widget end = MakeWidget(16, k_SearchCommandsRow, Kind::Spacer);
				end.Width = 1;
				tree.Add(end);
			}

			// For this session only (the uied test hooks); the preferences choose the theme the editor starts with.
			void SetTheme(ThemeKind theme) {
				m_Theme = theme;
				BuildMenus();
				ApplyPalette(PaletteFor(theme));
			}

			void SetUiScale(float factor) {
				m_UiScale = factor;
				// The icon scale follows in the next Update, which also rebuilds menus and icons at the new size.
				UI::SetScaling(*m_EditorContext->GetDocument(), { ScaleMode::Display, factor });
				Invalidate();
			}

			// Applies what changed in the preferences (the Editor Preferences window, the Edit menu): theme, text scale,
			// System following the OS; and saves the scene when auto-save is on.
			void UpdatePreferences(float dt) {
				Preferences::Update(dt);
				const Preferences::Values& prefs = Preferences::Get();
				m_SystemThemeClock += dt;
				const bool system = prefs.EditorTheme == Preferences::Theme::System && m_SystemThemeClock > 2;
				if (system) m_SystemThemeClock = 0;
				if (Preferences::Revision() != m_SeenPreferences || system) {
					const bool changed = Preferences::Revision() != m_SeenPreferences;
					m_SeenPreferences = Preferences::Revision();
					if (const ThemeKind kind = ThemeKindFor(prefs.EditorTheme); kind != m_Theme || (changed && PaletteFor(kind).Background != m_Palette.Background))
						SetTheme(kind);
					if (const float scale = float(prefs.EditorFontZoomPercent) / 100; changed && std::abs(scale - m_UiScale) > .001f) SetUiScale(scale);
					if (changed) { BuildMenus(); Invalidate(); }
				}
				// Auto-save: the edited scene, while not playing, once it has unsaved changes and the interval passed.
				EditorContext& context = Context();
				if (m_CheckRecovery && !m_Dialog && !BuildWindows::IsBuilding() && !context.IsPlaying()) {
					m_CheckRecovery = false;
					ShowRecovery(true);
				}
				if (HistoryBlocked() || m_Dialog || context.GetDocument()->FocusedField() || context.GetDocument()->GetDrag().Source
					|| Funke::Input::GetMouse(MouseButton::Left)) { m_AutoSaveClock = 0; return; }
				if ((m_ScenePoll += dt) >= .5f) {
					m_ScenePoll = 0;
					CheckProjectChange();
					CheckScriptLanguages();
					if (m_Dialog) return;
					if (!SettingsWindows::ChangingPackages()) {
						const bool pending = EditorRestart::HasPending();
						ProjectSettingsReload::SyncRestartReasons(m_LaunchRenderBackend);
						if (pending != EditorRestart::HasPending()) { BuildMenus(); Invalidate(); }
						if (EditorRestart::ConsumePromptRequest()) ShowReloadPrompt();
					}
					if (m_Dialog) return;
					context.RefreshExternalPrefabs();
					if (CheckSceneChange()) return;
				}
				const bool prefab = context.IsEditingPrefab();
				if (context.AutoSavePaused() || !(prefab ? prefs.AutoSavePrefabs : prefs.AutoSaveScenes) || !(prefab ? context.IsDirty() : context.HasUnsavedScenes())) {
					m_AutoSaveClock = 0;
					return;
				}
				if ((m_AutoSaveClock += dt) < (prefab ? .35f : prefs.AutoSaveIntervalSeconds)) return;
				m_AutoSaveClock = 0;
				if (CheckSceneChange()) return;
				std::string error;
				if (!(prefab ? context.SaveScene(&error) : context.SaveAll(&error))) {
					m_AutoSaveClock = -4;
					ShowStatus("Auto-save failed: " + error, StatusTone::Warning);
				}
				else if (!prefab) ShowStatus(context.MultipleScenes() ? "Auto-saved open scenes" : "Auto-saved the scene");
			}

			// Editor density: the kit's sizes are made for game canvases, so the shell's chrome uses the tighter rows,
			// smaller text and slimmer bars of a desktop editor.
			void ApplyDensity() {
				// One bar for menus, play controls and command search; rows in menus match the rows in panels.
				for (Kit::MenuBar* menu : { &m_Menu, &m_Context.Menu() }) {
					menu->Height = 36;
					menu->FontSize = 14;
					menu->RowHeight = 25;
					menu->MenuWidth = 236;
					menu->LogoSize = 17;
				}
				m_Toolbar.Height = 36;
				m_Toolbar.ButtonSize = 27;
				m_Toolbar.ButtonWidth = 38;
				m_Toolbar.IconSize = 15;
				m_Toolbar.Gap = 8;
				m_Toolbar.Width = -1;
				m_Toolbar.AlignX = .5f;
				m_Status.Height = 23;
				m_Status.FontSize = 12.5f;
				m_Dock.TabHeight = 31;
				m_Dock.FontSize = 13.5f;
				m_Dock.MaxTitleWidth = 200;
			}


			// Check marks follow the panels, the theme, the scale and the views' options (each panel answers QueryFlag
			// for the command its item runs).
			void RefreshMenuChecks() {
				const auto visit = [&](auto& self, std::vector<Kit::MenuItem>& items) -> void {
					for (Kit::MenuItem& item : items) {
						if (item.Tag >= k_FlagTag && item.Invoked) {
							bool on = false;
							for (auto& [key, panel] : m_Panels) if (panel->QueryFlag(FlagOf(item), on)) break;
							item.Checked = on;
						}
						else if (item.Tag >= k_ScaleTag) item.Checked = item.Tag - k_ScaleTag == uint64_t(std::lround(m_UiScale * 100));
						else if (item.Tag >= k_ThemeTag) item.Checked = item.Tag - k_ThemeTag == uint64_t(Preferences::Get().EditorTheme);
						else if (item.Tag >= k_PanelTag) item.Checked = Detached(k_Panels[item.Tag - k_PanelTag].Key) || m_Dock.IsOpen(k_Panels[item.Tag - k_PanelTag].Key);
						self(self, item.Items);
					}
				};
				visit(visit, m_Menu.Menus);
			}

			// The command a View flag item runs, from its text.
			static std::string_view FlagOf(const Kit::MenuItem& item) {
				static const std::pair<std::string_view, std::string_view> k_Flags[] = { { "Grid and Axes", "view.grid" }, { "Gizmos", "view.gizmos" },
					{ "Grid Snap", "view.snap" }, { "Local Axes", "view.local" }, { "VSync", "game.vsync" }, { "Stats", "game.stats" }, { "Logs", "game.logs" }, { "Edit UI", "game.editui" } };
				for (const auto& [text, command] : k_Flags) if (item.Text == text) return command;
				return {};
			}

			std::string HistoryTip(bool redo) {
				if (Context().IsPlaying() || m_PlayAfterCompile) return "Stop Play mode to edit the scene.";
				if (BuildWindows::IsBuilding()) return "Wait for the build to finish.";
				std::string reason;
				if (!Context().UsingAssetHistory() && !Context().CanStepScene(redo, &reason) && !reason.empty())
					return (redo ? "Redo blocked. " : "Undo blocked. ") + reason;
				const auto label = redo ? Context().RedoLabel() : Context().UndoLabel();
				if (label.empty()) return redo ? "Nothing to redo" : "Nothing to undo";
				return (redo ? "Redo " : "Undo ") + label;
			}

			void OpenCommandSearch() {
				m_Menu.Close();
				m_Context.Close();
				const bool playing = Context().IsPlaying();
				std::vector<Kit::MenuItem> commands;
				const auto add = [&](const char* title, const char* command, const char* shortcut = "", bool enabled = true) {
					auto& item = commands.emplace_back(title, [this, command] { Run(command); }, shortcut);
					item.Enabled = enabled;
				};
				add(Context().IsEditingPrefab() ? "Save Prefab" : "Save Scene", "scene.save", Context().MultipleScenes() ? "" : "Ctrl+S", !playing && Context().GetEditedScene());
				if (Context().MultipleScenes()) add("Save All Scenes", "scene.saveall", "Ctrl+S", !playing);
				add("Recover Unsaved Changes", "scene.recover", "", !playing && !Context().IsEditingPrefab());
				add(playing ? "Exit Play Mode" : "Enter Play Mode", playing ? "stop" : "play", "Ctrl+P");
				add("Undo", "undo", "Ctrl+Z", !HistoryBlocked() && !Context().UndoLabel().empty());
				commands.back().Tooltip = HistoryTip(false);
				add("Redo", "redo", "Ctrl+Y", !HistoryBlocked() && !Context().RedoLabel().empty());
				commands.back().Tooltip = HistoryTip(true);
				add("Build...", "window.build", "", m_HasProjectSettings && !playing);
				add("Build Profiles", "window.buildprofiles", "", m_HasProjectSettings);
				add("Project Settings", "window.projectsettings", "", m_HasProjectSettings);
				add("Package Manager", "window.packages", "", m_HasProjectSettings);
				add("Preferences", "window.preferences", "", UIWindow::IsSupported());
				add("Recompile Scripts", "scripts.compile");
				for (const auto& script : m_Scripts)
					commands.emplace_back(script.Menu, [this, id = "ScriptWindow_" + script.Type] { FocusPanel(id); });
				add("Sprite Editor", "window.sprite", "", UIWindow::IsSupported());
				add("String Tables", "window.strings", "", ProjectManager::GetCurrentProject() != nullptr);
				add("Toggle Profiler", "window.profiler", "Ctrl+F6");
				commands.emplace_back("Animation Window", [this] { FocusPanel("Animation"); });
				commands.emplace_back("Animator Window", [this] { FocusPanel("Animator"); });
				commands.emplace_back("Reset Layout", [this] { ResetLayout(); ShowStatus("Layout reset"); });
				add("Gizmo Mode: None", "view.tool select", "Q");
				add("Gizmo Mode: Move", "view.tool move", "W");
				add("Gizmo Mode: Rotate", "view.tool rotate", "E");
				add("Gizmo Mode: Scale", "view.tool scale", "R");
				add("Gizmo Mode: Rect", "view.tool rect", "T");
				add("Toggle 3D Editor View", "view.mode toggle", "", Context().CanSwitchEditorView());
				add("Draw Mode: Default", "view.draw default");
				add("Draw Mode: Triangle", "view.draw triangle");
				add("Draw Mode: Mixed", "view.draw mixed");
				add("Toggle Gizmos", "view.gizmos");
				add("Toggle Post Processing in Editor View", "view.post");
				add("Toggle Grid Snap", "view.snap");
				add("Toggle Grid and Axes", "view.grid");
				add("Toggle Local Axes", "view.local");
				add("Editor View Settings", "view.settings");
				add("Editor View Rendering", "view.rendering");
				add("Reset Editor View Toolbar", "view.toolbar.reset");
				add("Toggle Game View Stats", "game.stats");
				add("Toggle Game View Logs", "game.logs");
				add("Toggle Game View Widget Editing", "game.editui");
				add("Toggle Game View VSync", "game.vsync");
				add("Toggle Game View Toolbar", "game.toolbar");
				add("Game View Settings", "game.settings");
				bool defaults = true;
				m_Panels.at("GameView")->QueryFlag("game.toolbar.default", defaults);
				add("Reset Game View Toolbar", "game.toolbar.reset", "", !defaults);
				add("Reload Editor", "app.reload");
				add("Quit", "quit", "Ctrl+Q");
				m_Commands.Open(std::move(commands));
			}

			void BindShortcuts() {
				m_Shortcuts.Add("Ctrl+F6", [this] { Run("window.profiler"); }, "Toggle Profiler");
				m_Shortcuts.Add("Ctrl+K", [this] { OpenCommandSearch(); }, "Search Commands");
				m_Shortcuts.Add("Ctrl+Q", [] { Application::RequestQuit(); }, "Quit");
				m_Shortcuts.Add("Ctrl+Z", [this] { HistoryShortcut(false); }, "Undo");
				m_Shortcuts.Add("Ctrl+Y", [this] { HistoryShortcut(true); }, "Redo");
				m_Shortcuts.Add("Ctrl+Shift+Z", [this] { HistoryShortcut(true); }, "Redo");
				m_Shortcuts.Add("Ctrl+Shift+S", [this] { SaveSceneAsDialog(); }, "Save Scene As");
				m_Shortcuts.Add("Ctrl+N", [this] { NewSceneDialog(); }, "New Scene");
				m_Shortcuts.Add("Ctrl+C", [this] { if (!ViewOrTreeIdle()) return; Run(Context().UsingAssetHistory() ? "project.copy" : "entity.copy"); }, "Copy");
				m_Shortcuts.Add("Ctrl+V", [this] { if (!ViewOrTreeIdle()) return; Run(Context().UsingAssetHistory() ? "project.paste" : "entity.paste"); }, "Paste");
				m_Shortcuts.Add("Ctrl+P", [this] { TogglePlay(); }, "Play");
				m_Shortcuts.Add("Ctrl+R", [this] { RequestSceneLoad(Context().GetPaths().SceneName); }, "Reload Scene");
				m_Shortcuts.Add("Ctrl+Shift+N", [this] { Run("entity.create"); }, "Create Empty Entity");
				m_Shortcuts.Add("Ctrl+D", [this] { Run(Context().UsingAssetHistory() ? "project.duplicate" : "entity.duplicate"); }, "Duplicate");
				m_Shortcuts.Add("Ctrl+X", [this] { if (!ViewOrTreeIdle()) return; Run(Context().UsingAssetHistory() ? "project.cut" : "entity.cut"); }, "Cut");
				// The editor's create shortcuts: an empty entity, a folder in the shown Project folder.
				m_Shortcuts.Add("Shift+U", [this] { if (ViewOrTreeIdle() && !Context().UsingAssetHistory()) Run("entity.unpack"); }, "Unpack Prefab");
				m_Shortcuts.Add("Shift+C", [this] { if (ViewOrTreeIdle()) Run("entity.create"); }, "Create (Empty)");
				m_Shortcuts.Add("Shift+F", [this] { if (ViewOrTreeIdle()) Run("project.newfolder"); }, "New Folder");
				m_Shortcuts.Add("F2", [this] { if (!TreeHasFocus()) Run(Context().UsingAssetHistory() ? "project.rename" : "entity.rename"); }, "Rename");
				// The tree handles Delete itself while it has the focus.
				// The Animation panel deletes its chosen keys and the Animator panel its states while they have the focus.
				m_Shortcuts.Add("Delete", [this] { if (!TreeHasFocus() && !Run("inspector.deletestop") && !Run("anim.delete") && !Run("animator.delete")) Run(Context().UsingAssetHistory() ? "project.delete" : "entity.confirmdelete"); }, "Delete");
				m_Shortcuts.Add("Ctrl+S", [this] {
					if (IsPanelShown("StringTables") && m_Strings->Dirty()) m_Strings->Save();
					else if (Context().MultipleScenes()) SaveAllScenes();
					else SaveScene();
				}, "Save");
			}

			bool TreeHasFocus() const {
				const Key focused = m_EditorContext->GetDocument()->Focused();
				return focused >= k_TreeFirst && focused < k_TreeFirst + Kit::TreeView::k_Range;
			}

			// ---- toolbar ----

			void BuildToolbar() {
				m_Toolbar.Items.clear();
				const bool playing = Context().IsPlaying();
				const Kit::Icon icons[] = { playing ? Icon("stop", k_ToolIcon, Kit::Icons::Stop) : Icon("play", k_ToolIcon, Kit::Icons::Play),
					Icon("pause", k_ToolIcon, Kit::Icons::Pause), Icon("step_forward", k_ToolIcon, Kit::Icons::Step) };
				const char* tips[] = {
					playing ? "Stop and restore the scene (Ctrl+P)" : "Play the scene (Ctrl+P)",
					Context().IsPaused() ? "Continue" : playing ? "Pause" : "Pause (enter Play mode first)",
					playing ? "Step (advance one frame)" : "Step one frame (enter Play mode first)"
				};
				for (int i = 0; i < 3; ++i) {
					Kit::ToolItem& item = m_Toolbar.Items.emplace_back();
					item.Type = i < 2 ? Kit::ToolKind::Toggle : Kit::ToolKind::Button;
					item.Glyph = icons[i];
					item.Tooltip = tips[i];
					item.Enabled = (i == 0 || playing) && !BuildWindows::IsBuilding();
					item.On = i == 0 ? playing : i == 1 && Context().IsPaused();
					// Green says "go"; a pressed key is filled, so its glyph stays plain.
					item.IconColor = i == 0 && !playing ? m_Palette.Success : m_Palette.Text;
					item.Group = 1;
				}
				Kit::ToolItem& window = m_Toolbar.Items.emplace_back();
				window.Group = 2;
				window.IconColor = m_Palette.Text;
				window.Glyph = Icon("launch_standalone", k_ToolIcon, Kit::Icons::External);
				window.Enabled = !BuildWindows::IsBuilding() && ProjectManager::GetCurrentProject();
				window.Tooltip = BuildWindows::IsBuilding() ? "Launch Standalone (disabled during a build)"
					: !window.Enabled ? "Launch Standalone (no project loaded)" : "Launches the game in a separate window.";
				m_Toolbar.Toggled = [this](int item, bool on) {
					if (item == 0) TogglePlay();
					if (item == 1) Context().SetPaused(on);
					BuildToolbar();
					Invalidate();
				};
				m_Toolbar.Clicked = [this](int item) {
					if (item == 2) Context().Step();
					if (item == 3 && !BuildWindows::IsBuilding()) {
						auto launch = [this] {
							FinishEdits();
							std::string error;
							if (Context().LaunchStandalone(error)) ShowStatus("Launched the standalone game");
							else ShowStatus("Launch Standalone failed: " + error, StatusTone::Error);
						};
						if (Context().IsEditingPrefab()) {
							LeavePrefab("launching the game", [this, launch, prefab = Context().EditPath()] {
								launch();
								m_PrefabAfterPlay = prefab;
								ReopenPrefab();
							});
						}
						else launch();
					}
				};
			}

			// ---- status bar ----

			static constexpr uint64_t k_ReloadStatus = 1, k_HistoryStatus = 2, k_UndoCopyStatus = 3;

			static std::string ReloadReasons() {
				std::string reasons;
				for (const auto& reason : EditorRestart::GetPending()) {
					if (!reasons.empty()) reasons += "\n";
					reasons += reason.Text;
				}
				return reasons;
			}

			// Once per session: a project whose script language this installation lacks opens, but its scripts cannot run.
			void CheckScriptLanguages() {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				if (m_ScriptLanguagesChecked || !project) return;
				m_ScriptLanguagesChecked = true;
				std::string problems;
				bool bolt = false;
				for (const EngineModule language : { EngineModule::CSharp, EngineModule::Bolt }) {
					const std::string problem = ScriptLanguageComponents::GetProjectProblem(*project, language);
					if (problem.empty()) continue;
					if (!problems.empty()) problems += "\n\n";
					problems += problem;
					bolt |= language == EngineModule::Bolt;
				}
				if (problems.empty()) return;
				DialogSpec dialog;
				dialog.Title = "A script language of this project is not installed";
				dialog.Message = problems + "\n\nYou can edit scenes and assets until then. Scripts in this language do not run and the project cannot be exported.";
				if (bolt) dialog.Buttons.push_back({ "Get the Bolt SDK", [] { Platform::OpenUrl(ScriptLanguageComponents::k_BoltSdkUrl); } });
				dialog.Buttons.push_back({ "OK", {} });
				ShowDialog(std::move(dialog));
			}

			void ShowReloadPrompt() {
				if (!EditorRestart::HasPending() || m_Dialog) return;
				DialogSpec dialog;
				dialog.Title = "Reload the editor?";
				dialog.Message = ReloadReasons() + "\n\nReload to apply these changes. You can save unsaved scenes first. Reloading clears undo and redo history.";
				dialog.Buttons.push_back({ "Reload Now", [this] { ReloadApp(); } });
				dialog.Buttons.push_back({ "Later", {} });
				ShowDialog(std::move(dialog));
			}

			void ShowHistoryDetails() {
				if (m_HistoryTitle.empty() || m_Dialog) return;
				DialogSpec dialog;
				dialog.Title = m_HistoryTitle;
				dialog.Message = m_HistoryDetail;
				dialog.Buttons.push_back({ "Dismiss", [this] { m_HistoryTitle.clear(); m_HistoryDetail.clear(); Invalidate(); } });
				dialog.Buttons.push_back({ "Close", {} });
				ShowDialog(std::move(dialog));
			}

			void UpdateStatus(EditorContext& context, float dt) {
				if (m_MessageTime > 0 && (m_MessageTime -= dt) <= 0) { m_Message.clear(); Invalidate(); }
				m_StatusClock += dt;
				const uint64_t selection = context.GetSelectionRevision(), scene = context.GetSceneRevision();
				if (m_StatusClock < .5f && selection == m_StatusSelection && scene == m_StatusScene && !m_Dirty && !m_StatusStale) return;
				m_StatusClock = 0;
				m_StatusStale = false;
				m_StatusSelection = selection;
				m_StatusScene = scene;
				m_Status.Left.clear();
				m_Status.Right.clear();
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				// "Project › Scene" as the editor's status bar shows it.
				Kit::StatusItem& path = m_Status.Left.emplace_back();
				path.Text = (project ? project->DisplayName() : std::string("Project")) + "  \xE2\x80\xBA  " + context.EditName();
				if (context.IsDirty()) path.Text += " *";
				if (!context.SelectedAsset().empty()) path.Text += "  \xE2\x80\xBA  " + Path::ToUtf8(Path::FromUtf8(context.SelectedAsset()).filename());
				else if (Scene* edited = context.GetEditedScene(); edited && context.GetSelection() != entt::null)
					path.Text += "  \xE2\x80\xBA  " + EntityName(*edited, context.GetSelection());
				if (!m_Message.empty()) {
					Kit::StatusItem& message = m_Status.Left.emplace_back();
					message.Glyph = Icon(m_MessageTone == StatusTone::Info ? "info" : m_MessageTone == StatusTone::Warning ? "warning" : "error",
						m_Status.FontSize + 1, m_MessageTone == StatusTone::Info ? Kit::Icons::Info : m_MessageTone == StatusTone::Warning ? Kit::Icons::Warning : Kit::Icons::Error);
					message.IconColor = m_MessageTone == StatusTone::Info ? m_Palette.Info : m_MessageTone == StatusTone::Warning ? m_Palette.Warning : m_Palette.Error;
					message.Text = m_Message;
				}
				if (EditorRestart::HasPending()) {
					auto& item = m_Status.Right.emplace_back();
					item.Text = "Reload App (pending)";
					item.Tooltip = ReloadReasons();
					item.Clickable = true;
					item.Tag = k_ReloadStatus;
				}
				if (!m_HistoryTitle.empty()) {
					auto& item = m_Status.Right.emplace_back();
					item.Text = m_HistoryTitle;
					item.Tooltip = m_HistoryDetail;
					item.Clickable = true;
					item.Tag = k_HistoryStatus;
				}
				if (m_HistoryPercent >= 0) {
					auto& item = m_Status.Right.emplace_back();
					item.Text = m_HistoryProgress.Cancel ? std::string("Canceling undo copy") : "Saving undo copy " + std::to_string(m_HistoryPercent) + "%";
					item.Tooltip = "Keep working meanwhile. Click to cancel: the files stay, but adding them cannot be undone.";
					item.Clickable = true;
					item.Tag = k_UndoCopyStatus;
				}
				if (context.IsPlaying()) {
					Kit::StatusItem& mode = m_Status.Right.emplace_back();
					mode.Text = context.IsPaused() ? "Paused" : "Playing";
					mode.Tooltip = "Stop to restore the scene.";
				}
				char fps[64];
				std::snprintf(fps, sizeof fps, "%.0f FPS", context.GetFps());
				Kit::StatusItem& rate = m_Status.Right.emplace_back();
				rate.Text = context.IsIdle() ? "Idle" : fps;
				std::snprintf(fps, sizeof fps, "%.1f ms a frame", context.GetFrameMs());
				rate.Tooltip = context.IsIdle() ? "The editor redraws less often until you use it again." : fps;
				Invalidate();
			}

			// ---- scene files, undo, play ----

			static constexpr Key k_SplashFirst = 98'000;
			static constexpr Key k_DialogFirst = 90'000, k_DialogField = k_DialogFirst + 10, k_DialogButtons = k_DialogFirst + 20;

			// Menus, toolbar, title and status follow the history, the play state and the unsaved mark.
			void WatchEditorState(EditorContext& context) {
				if (context.IsPlaying() && ApplicationEditorAccess::ConsumeQuitStopPlayRequest() && StopPlay()) ReopenPrefab();
				const bool dirty = context.IsDirty() || context.HasUnsavedScenes();
				const bool building = BuildWindows::IsBuilding();
				if (m_SeenPreview != Preview.Path || m_SeenPendingPlay != m_PlayAfterCompile || context.GetHistoryRevision() != m_SeenHistory || context.GetPlayRevision() != m_SeenPlay
					|| dirty != m_SeenDirty || building != m_SeenBuilding) {
					m_SeenPendingPlay = m_PlayAfterCompile;
					m_SeenBuilding = building;
					m_SeenHistory = context.GetHistoryRevision();
					m_SeenPreview = Preview.Path;
					m_SeenPlay = context.GetPlayRevision();
					m_SeenDirty = dirty;
					BuildMenus();
					BuildToolbar();
					UpdateTitle();
					m_StatusClock = 1;
					Invalidate();
				}
				// The window's close button and Ctrl+Q ask the application to quit; unsaved changes are asked about first.
				if (Application::IsQuitRequested() && !m_QuitConfirmed && !m_Dialog) {
					Application::CancelQuit();
					ConfirmDiscard("quitting", [this] { m_QuitConfirmed = true; Application::Quit(); }, true);
				}
			}

			void UpdateTitle() {
				Window* window = Application::GetWindow();
				if (!window) return;
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				std::string title = "Funke Editor - " + (project ? project->DisplayName() : std::string("No Project")) + " - ";
				title += Preview.Active() ? Preview.Name : Context().EditName();
				if (Preview.Active()) title += Preview.Material ? " [Material]" : " [Mesh]";
				else if (Context().IsEditingPrefab()) title += " [Prefab]";
				if (Context().IsDirty() || Context().HasUnsavedScenes()) title += " \xE2\x80\xA2";
				if (Context().IsPlaying()) title += Context().IsPaused() ? "  [Paused]" : "  [Playing]";
				if (title != m_Title) { m_Title = title; window->SetTitle(title); }
			}

			// Runs proceed now, or after the user saved or discarded the scene's unsaved changes.
			void ConfirmDiscard(const std::string& action, std::function<void()> proceed, bool closingShell = false) {
				FinishEdits();
				m_PlayAfterCompile = false;
				// Another scene, a reload or quitting follows, so the prefab stays closed.
				m_PrefabAfterPlay.clear();
				if (Context().IsPlaying() && !StopPlay()) return;
				if (Context().IsEditingPrefab()) {
					LeavePrefab(action, [this, action, proceed, closingShell] { ConfirmDiscard(action, proceed, closingShell); });
					return;
				}
				if (closingShell && SpriteEditorWindow::ConfirmClose([this, action, proceed] { ConfirmDiscard(action, proceed, true); })) return;
				// String table drafts stay open across scene changes.
				if (closingShell && m_Strings->Dirty()) {
					ConfirmTranslationChanges(action, [this, action, proceed] { ConfirmSceneChanges(action, proceed); });
				} else ConfirmSceneChanges(action, proceed);
			}

			void LeavePrefab(const std::string& action, std::function<void()> proceed = {}) {
				FinishEdits();
				ConfirmSceneChanges(action, [this, proceed] {
					Context().ClosePrefab();
					OnSceneLoaded();
					ShowStatus("Back to " + Context().GetPaths().SceneName);
					if (proceed) proceed();
				});
			}

			void ReopenPrefab() {
				const auto prefab = std::exchange(m_PrefabAfterPlay, {});
				std::error_code ec;
				if (!prefab.empty() && std::filesystem::is_regular_file(Path::FromUtf8(prefab), ec)) OpenPrefab(prefab);
			}

			void OpenPrefab(const std::string& file) {
				if (Preview.Active()) Run("view.back");
				if (Context().IsPlaying() || BuildWindows::IsBuilding()) {
					ShowStatus("Stop Play mode and finish building before opening a prefab.", StatusTone::Warning);
					return;
				}
				FinishEdits();
				if (Context().IsEditingPrefab() && Path::FromUtf8(file).lexically_normal() == Path::FromUtf8(Context().EditPath()).lexically_normal()) {
					Context().Select(Context().PrefabRoot());
					FocusPanel("EditorView");
					return;
				}
				auto open = [this, file] {
					std::string error;
					if (!Context().OpenPrefab(file, error)) { ShowStatus(error, StatusTone::Error); return; }
					OnSceneLoaded();
					FocusPanel("EditorView");
					if (Context().IsEditorView2D()) Run("view.frame now");
					ShowStatus("Editing prefab " + Context().EditName());
				};
				if (Context().IsEditingPrefab()) ConfirmSceneChanges("opening another prefab", open);
				else open();
			}

			void ConfirmTranslationChanges(const std::string& action, std::function<void()> proceed) {
				DialogSpec dialog;
				dialog.Title = "Unsaved translations";
				dialog.Message = "Save your string table before " + action + "?";
				dialog.Buttons.push_back({ "Save", [this, proceed] { if (m_Strings->Save()) proceed(); else FocusPanel("StringTables"); } });
				dialog.Buttons.push_back({ "Don't Save", proceed });
				dialog.Buttons.push_back({ "Cancel", {} });
				ShowDialog(std::move(dialog));
			}

			static std::string RecoveryTime(FileStamp stamp) {
				using namespace std::chrono;
				const auto when = system_clock::now() + duration_cast<system_clock::duration>(stamp.WriteTime - file_clock::now());
				const auto seconds = system_clock::to_time_t(when);
				std::tm local{};
#ifdef _WIN32
				if (localtime_s(&local, &seconds)) return {};
#else
				if (!localtime_r(&seconds, &local)) return {};
#endif
				char text[40]{};
				std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &local);
				return text;
			}

			void ShowRecovery(bool startup = false) {
				if (Context().IsPlaying() || Context().IsEditingPrefab() || BuildWindows::IsBuilding()) return;
				FinishEdits();
				if (Context().HasUnsavedScenes()) {
					if (startup) return;
					ShowStatus("Save the open scenes before recovering another copy.", StatusTone::Warning);
					return;
				}
				if (!startup) m_DeferredRecovery.clear();
				auto copies = SceneRecovery::FindPending(SceneRecovery::Store::UIEditor);
				std::map<std::filesystem::path, FileStamp> stamps;
				for (const auto& scene : copies) stamps.emplace(scene.RecoveryFile, FileStamp::Read(Path::ToUtf8(scene.RecoveryFile)));
				std::sort(copies.begin(), copies.end(), [&](const auto& left, const auto& right) {
					return stamps.at(left.RecoveryFile).WriteTime > stamps.at(right.RecoveryFile).WriteTime;
				});
				for (const auto& pending : copies) {
					const auto path = Path::ToUtf8(pending.RecoveryFile);
					if (Context().OwnsRecovery(path) || m_DeferredRecovery.contains(path)) continue;
					const auto copy = stamps.at(pending.RecoveryFile);
					const auto target = FileStamp::Read(pending.ScenePath);
					DialogSpec dialog;
					dialog.Title = "Recover Unsaved Changes";
					dialog.Message = "Recover " + pending.SceneName + " from " + RecoveryTime(copy) + "?";
					if (target.Exists) dialog.Message += " The current file will be backed up as .bak.";
					dialog.Buttons.push_back({ "Restore", [this, pending, path, copy, target] {
						if (Context().HasUnsavedScenes() || Context().IsPlaying() || Context().IsEditingPrefab()
							|| FileStamp::Read(pending.ScenePath) != target || FileStamp::Read(path) != copy) {
							ShowStatus("The scene changed. Review recovery again from Application.", StatusTone::Warning);
							return;
						}
						std::string error;
						if (!SceneRecovery::RestoreAll({ pending }, &error)) { ShowStatus(error, StatusTone::Error); return; }
						Context().RequestSceneLoad(pending.SceneName);
						// Never offer an older snapshot over the one just restored in the same prompt sequence.
						for (const auto& other : SceneRecovery::FindPending(SceneRecovery::Store::UIEditor))
							if (other.SceneName == pending.SceneName) m_DeferredRecovery.insert(Path::ToUtf8(other.RecoveryFile));
						m_CheckRecovery = true;
						ShowStatus("Restored " + pending.SceneName);
					} });
					dialog.Buttons.push_back({ "Discard", [this, pending, path, copy] {
						std::error_code ec;
						if (FileStamp::Read(path) != copy || !std::filesystem::remove(pending.RecoveryFile, ec)) {
							ShowStatus("Could not discard the recovery copy. " + ec.message(), StatusTone::Warning);
							return;
						}
						ShowRecovery(true);
					} });
					dialog.Buttons.push_back({ "Later", [this, path] {
						m_DeferredRecovery.insert(path);
						ShowStatus("Recovery copy kept. Reopen it from Application > Recover Unsaved Changes.");
						ShowRecovery(true);
					} });
					ShowDialog(std::move(dialog));
					return;
				}
				if (!startup) ShowStatus("No unsaved scenes to recover.");
			}

			void CheckProjectChange() {
				auto* project = ProjectManager::GetCurrentProject();
				if (!project || project->ProjectFilePath.empty() || SettingsWindows::ChangingPackages()) return;
				const auto stamp = FileStamp::Read(project->ProjectFilePath);
				if (stamp == m_ProjectStamp) return;
				m_ProjectStamp = stamp;
				if (!stamp.Exists || File::ReadAllText(project->ProjectFilePath) == project->PreservedProjectJson) return;

				FunkeProject reloaded;
				std::string error;
				if (!FunkeProject::TryLoad(project->RootDirectory, reloaded, &error, false)) {
					ShowStatus("Kept current project settings. Could not read project.json. " + error, StatusTone::Error);
					return;
				}
				if (project->Packages != reloaded.Packages) EditorRestart::Request("packages", "Package list changed in project.json");
				const bool rebuild = project->EntityBits != reloaded.EntityBits;
				ProjectSettingsReload::Apply(*project, std::move(reloaded));
				SettingsWindows::ProjectSettingsReloaded();
				Context().NotifySceneChanged();
				BuildMenus();
				Invalidate();
				ShowStatus("Reloaded project settings from project.json");
				if (rebuild) ShowStatus("Entity bits changed. Rebuild the engine to apply the change.", StatusTone::Warning);
			}

			bool CheckSceneChange() {
				auto& context = Context();
				const bool prefab = context.IsEditingPrefab();
				auto change = context.NextSceneChange();
				if (prefab ? !context.ChangedOnDisk() : !change) return false;
				const auto path = prefab ? context.EditPath() : change->Path;
				const auto name = prefab ? context.EditName() : change->Name;
				const auto stamp = prefab ? FileStamp::Read(path) : change->Stamp;
				const auto current = [this, prefab, path, stamp, change] {
					if (change) return Context().IsCurrentChange(*change);
					return Context().IsEditingPrefab() == prefab && Context().EditPath() == path
						&& !Context().IsPlaying() && FileStamp::Read(path) == stamp;
				};
				auto keep = [this, stamp, current, change] {
					if (!current()) return;
					if (change) Context().KeepSceneLocal(*change);
					else Context().KeepLocal(stamp);
					ShowStatus("Kept local edits. Save manually to write the file.", StatusTone::Warning);
				};
				FinishEdits();
				if (!stamp.Exists) { keep(); return true; }
				auto reload = [this, current, prefab, path, name] {
					if (!current()) return;
					if (prefab) {
						uint64_t primary = 0;
						const auto selection = Context().GetSelectionIds(primary);
						std::string error;
						// OpenPrefab validates a detached replacement before closing the current one.
						if (!Context().OpenPrefab(path, error)) {
							ShowStatus(error + ". Local edits are still open.", StatusTone::Error);
							m_ScenePoll = -3;
							return;
						}
						if (!selection.empty()) Context().SelectByIds(selection, primary);
						if (Context().GetSelection() == entt::null) Context().Select(Context().PrefabRoot());
						OnSceneLoaded();
						ShowStatus("Reloaded prefab " + name);
						return;
					}
					Context().RequestSceneLoad(name);
				};
				if (!(change ? change->Dirty : context.IsDirty()) && Preferences::Get().AutoReloadExternalSceneChanges) { reload(); return true; }
				DialogSpec dialog;
				dialog.Title = prefab ? "Prefab Changed on Disk" : "Scene Changed on Disk";
				dialog.Message = name + " changed outside the editor. Reloading discards local changes.";
				dialog.EscapePrimary = true;
				dialog.Buttons.push_back({ "Keep Local", keep });
				dialog.Buttons.push_back({ "Reload from Disk", reload });
				ShowDialog(std::move(dialog));
				return true;
			}

			void ConfirmSceneChanges(const std::string& action, std::function<void()> proceed, bool currentOnly = false) {
				const bool all = Context().MultipleScenes() && !currentOnly;
				if (!(all ? Context().HasUnsavedScenes() : Context().IsDirty())) { proceed(); return; }
				DialogSpec dialog;
				dialog.Title = Context().IsEditingPrefab() ? "Unsaved prefab changes" : "Unsaved changes";
				dialog.Message = "Save changes to " + (all ? std::string("all open scenes") : Context().EditName()) + " before " + action + "?";
				dialog.Buttons.push_back({ "Save", [this, proceed, all] { if (all ? SaveAllScenes() : SaveScene()) proceed(); } });
				dialog.Buttons.push_back({ "Don't Save", proceed });
				dialog.Buttons.push_back({ "Cancel", {} });
				ShowDialog(std::move(dialog));
			}

			// Application › Reload App: unsaved changes are asked about, then the host restarts the
			// app in place (UIEditorLayer keeps the scene, selection and open windows).
			void ReloadApp() {
				if (SettingsWindows::ChangingPackages()) { ShowStatus("Wait for the package change to finish.", StatusTone::Warning); return; }
				if (BuildWindows::IsBuilding()) { ShowStatus("Reload App waits until the build has finished", StatusTone::Warning); return; }
				ConfirmDiscard("reloading the app", [this] { m_EditorContext->RequestAppReload(); }, true);
			}

			bool SaveAllScenes() {
				FinishEdits();
				std::string error;
				if (!Context().SaveAll(&error)) { ShowStatus(error, StatusTone::Error); return false; }
				ShowStatus("Saved all open scenes");
				return true;
			}

			void SceneCommand(std::string_view command, const std::string& name) {
				auto& context = Context();
				if (HistoryBlocked() || context.IsEditingPrefab() || m_Dialog || name == k_UISceneName) {
					ShowStatus("Use scene actions in Edit mode.", StatusTone::Warning);
					return;
				}
				FinishEdits();
				std::string error;
				if (command == "append") {
					context.RequestSceneLoad(name, true);
					return;
				}
				if (command == "add") {
					if (!context.AddScene(name, error)) { ShowStatus(error, StatusTone::Error); return; }
					ShowStatus("Added scene " + name);
					BuildMenus();
					Invalidate();
					return;
				}
				if (command == "up" || command == "down") {
					auto scenes = context.ProjectScenes();
					for (size_t i = 0; i < scenes.size(); ++i) if (scenes[i]->GetName() == name) {
						const auto index = command == "up" ? (i ? i - 1 : 0) : std::min(i + 1, scenes.size() - 1);
						SceneManager::MoveLoadedScene(name, index);
						context.NotifySceneChanged();
						break;
					}
					return;
				}
				if (!context.ActivateScene(name)) { ShowStatus("Cannot activate " + name, StatusTone::Error); return; }
				Invalidate();
				if (command == "remove") {
					ConfirmSceneChanges("removing " + name, [this, name] {
						std::string error;
						if (!Context().RemoveScene(name, error)) { ShowStatus(error, StatusTone::Error); return; }
						BuildMenus();
						ShowStatus("Removed scene " + name);
					}, true);
				}
			}

			bool SaveScene() {
				FinishEdits();
				std::string error;
				if (!Context().SaveScene(&error)) { ShowStatus("Not saved: " + error, StatusTone::Error); return false; }
				ShowStatus("Saved " + Context().EditName() + " to " + Context().EditPath());
				return true;
			}

			std::filesystem::path SceneFolder() const {
				const std::filesystem::path current = Path::FromUtf8(m_EditorContext->GetPaths().ScenePath).parent_path();
				return current.empty() ? Path::FromUtf8(m_EditorContext->GetPaths().Assets) / "Scenes" : current;
			}

			// Scene names are file names: letters, digits, spaces, '-' and '_'.
			static bool ValidName(const std::string& name) {
				if (name.empty() || name.size() > 64 || name.front() == ' ' || name.back() == ' ') return false;
				return std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(uint8_t(c)) || c == ' ' || c == '-' || c == '_'; });
			}

			void SaveSceneAs(const std::string& target) {
				FinishEdits();
				namespace fs = std::filesystem;
				const auto assets = Path::FromUtf8(Context().GetPaths().Assets);
				auto relative = Path::FromUtf8(target);
				if (relative.extension() == ".scene") relative.replace_extension();
				const auto name = Path::ToUtf8(relative.filename());
				if (!ValidName(name) || relative.has_root_path()) { ShowStatus("Choose a valid scene name within Assets", StatusTone::Warning); return; }
				fs::path folder = relative.has_parent_path() ? assets : SceneFolder();
				for (const auto& part : relative.parent_path()) {
					if (part == "Assets" && folder == assets) continue;
					if (!BuildOutputSafety::IsSafePathSegment(Path::ToUtf8(part))) { ShowStatus("Invalid scene folder", StatusTone::Warning); return; }
					folder /= part;
				}
				std::error_code code;
				const auto file = fs::weakly_canonical(folder / Path::FromUtf8(name + ".scene"), code);
				if (code || !BuildOutputSafety::IsSameOrDescendant(file, assets)) {
					ShowStatus("Choose a folder inside Assets", StatusTone::Warning);
					return;
				}
				const auto* project = ProjectManager::GetCurrentProject();
				const auto known = project ? project->GetSceneFilePath(name) : std::string{};
				if ((project && known.empty()) || (!known.empty() && fs::exists(Path::FromUtf8(known), code)) || fs::exists(file, code)) {
					ShowStatus("A scene named " + name + " already exists or could not be resolved", StatusTone::Warning);
					return;
				}
				std::string error;
				if (!Context().SaveSceneAs(Path::ToUtf8(file), &error)) { ShowStatus("Not saved: " + error, StatusTone::Error); return; }
				ShowStatus("Saved a copy as " + Path::ToUtf8(file) + "; opening it");
				// A copy retains entity IDs and cannot be loaded alongside the original.
				if (Context().MultipleScenes()) RequestSceneLoad(name);
				else m_EditorContext->RequestSceneLoad(name);
			}

			void SaveSceneAsDialog() {
				if (Context().IsEditingPrefab()) { LeavePrefab("using Save Scene As", [this] { SaveSceneAsDialog(); }); return; }
				FinishEdits();
				if (Context().IsPlaying()) { ShowStatus("Stop Play mode before saving", StatusTone::Warning); return; }
				DialogSpec dialog;
				dialog.Title = "Save Scene As";
				dialog.Message = "Enter a name for the current folder or a path such as Assets/Scenes/Level 2";
				dialog.Field = true;
				dialog.FieldText = Context().GetPaths().SceneName + " Copy";
				dialog.Buttons.push_back({ "Save", [this] { SaveSceneAs(m_DialogText); } });
				dialog.Buttons.push_back({ "Cancel", {} });
				ShowDialog(std::move(dialog));
			}

			// Use the same 2D and 3D templates as the Project panel.
			void NewScene(const std::string& name) {
				if (!ValidName(name)) { ShowStatus("'" + name + "' is not a scene name (letters, digits, spaces, - and _)", StatusTone::Warning); return; }
				const std::filesystem::path file = SceneFolder() / Path::FromUtf8(name + ".scene");
				std::error_code code;
				if (std::filesystem::exists(file, code)) { ShowStatus("A scene named " + name + " already exists", StatusTone::Warning); return; }
				ConfirmDiscard("opening the new scene", [this, name, file] {
					std::error_code error;
					std::filesystem::create_directories(file.parent_path(), error);
					const auto scene = ProjectTooling::BuildDefaultScene(name, !Context().IsEditorView2D());
					if (error || !File::WriteAllText(Path::ToUtf8(file), Json::Stringify(scene, true) + "\n")) {
						ShowStatus("Could not write " + Path::ToUtf8(file), StatusTone::Error);
						return;
					}
					ShowStatus("Created " + Path::ToUtf8(file));
					m_EditorContext->RequestSceneLoad(name);
				});
			}

			void NewSceneDialog() {
				std::string name = "New Scene";
				for (int i = 2; std::filesystem::exists(SceneFolder() / Path::FromUtf8(name + ".scene")); ++i) name = "New Scene " + std::to_string(i);
				DialogSpec dialog;
				dialog.Title = "New Scene";
				dialog.Message = "Name of the scene file in " + Path::ToUtf8(SceneFolder().filename()) + ":";
				dialog.Field = true;
				dialog.FieldText = name;
				dialog.Buttons.push_back({ "Create", [this] { NewScene(m_DialogText); } });
				dialog.Buttons.push_back({ "Cancel", {} });
				ShowDialog(std::move(dialog));
			}

			// The project's scenes by name: every Assets/**/*.scene.
			std::vector<std::string> ProjectScenes() const {
				std::vector<std::string> scenes;
				std::error_code error;
				const std::filesystem::path assets = Path::FromUtf8(m_EditorContext->GetPaths().Assets);
				for (std::filesystem::recursive_directory_iterator it(assets, std::filesystem::directory_options::skip_permission_denied, error), end;
					!error && it != end; it.increment(error)) {
					if (it->is_regular_file(error) && it->path().extension() == ".scene") scenes.push_back(Path::ToUtf8(it->path().stem()));
					if (scenes.size() >= 200) break;
				}
				std::sort(scenes.begin(), scenes.end());
				return scenes;
			}

			void BuildHistoryToast(Document& document) {
				// Only the selected tab is in the tree. Keep feedback visible when the Editor View is hidden.
				const auto shown = [&](const char* name) {
					const Key key = m_Dock.PartKey(name);
					return key && std::any_of(m_Tree.Nodes().begin(), m_Tree.Nodes().end(),
						[key](const Widget& w) { return w.Id == key; }) ? key : Key(0);
				};
				Key parent = shown("p:EditorView");
				if (!parent) parent = shown("p:GameView");
				if (!parent) parent = k_DockHostKey;
				Rect area{};
				if (!document.GetBounds(parent, area)) document.GetBounds(k_DockHostKey, area);
				m_Toast.MaxWidth = std::max(80.f, area.Width - 16);
				m_Toast.Build(m_Tree, parent);
			}

			bool WaitingForPlay() const override { return m_PlayAfterCompile; }

			std::string BridgeBusy() const override {
				if (m_FileTask.valid()) return "an asset operation is running";
				if (PackageInspector::Active()) return "a package dialog is open";
				if (!m_EditorContext->OpeningScene().empty()) return "a scene is loading";
				if (m_Dialog) return "a dialog is open";
				if (BuildWindows::IsBuilding()) return "a build is running";
				if (SettingsWindows::ChangingPackages()) return "packages are changing";
				if (m_QuitConfirmed) return "the editor is closing";
				return {};
			}

			bool PrepareDocuments(bool save, bool discard, std::vector<std::string>& unsaved) override {
				if (m_Strings->Dirty()) {
					unsaved.emplace_back("string table");
					if (save && !m_Strings->Save()) return false;
				}
				if (SpriteEditorWindow::HasUnsavedChanges()) {
					unsaved.emplace_back("sprite slices");
					if (save && !SpriteEditorWindow::SaveChanges()) return false;
				}
				return save || discard || unsaved.empty();
			}

			void FinishEdits() override {
				Context().SettlePreview();
				for (auto& [key, panel] : m_Panels) {
					PanelInput::Scope scope(PanelDocument(key));
					panel->FinishEdits();
				}
			}

			void HistoryShortcut(bool redo) {
				const auto& document = *Context().GetDocument();
				if (document.FocusedField() || document.GetDrag().Source || PanelInput::GetMouse(MouseButton::Left)
					|| m_Context.IsOpen() || m_Menu.IsOpen()) return;
				// Inspector pickers and viewport popovers own the keyboard until dismissed.
				for (const Widget& widget : m_Tree.Nodes())
					if (widget.Options & (Modal | Popover)) return;
				UndoStep(redo);
			}

			bool HistoryBlocked() const {
				return m_EditorContext->IsPlaying() || m_PlayAfterCompile || !m_EditorContext->OpeningScene().empty() || BuildWindows::IsBuilding();
			}

			// Canvas authoring uses the scene's history even when the Project panel has focus.
			void BindSceneEditing() {
				using namespace SceneExtensions;
				auto& editor = Editor();
				editor.Host = this;
				editor.Context = [](void* host, EntityHandle& selected, uint64_t& widget) -> Scene* {
					auto& shell = *static_cast<Shell*>(host);
					auto& context = shell.Context();
					auto* scene = context.GetEditedScene();
					if (shell.HistoryBlocked() || context.IsEditingPrefab() || !scene || !scene->IsLoaded()
						|| scene->IsLifecycleSuspended()) return nullptr;
					selected = scene->IsValid(context.GetSelection()) ? context.GetSelection() : entt::null;
					widget = 0;
					return scene;
				};
				editor.Apply = [](void* host, Scene& scene, EntityHandle owner, const char* label, void (*swap)(void*), void* data) {
					auto& shell = *static_cast<Shell*>(host);
					auto& context = shell.Context();
					if (context.GetEditedScene() != &scene || !swap || shell.HistoryBlocked() || shell.m_Dialog) return false;
					shell.FinishEdits();
					if (!scene.IsValid(owner) || context.IsEditorOnly(owner) || context.NeedsHistoryRecovery()) return false;
					const std::array roots{ owner };
					StructureEditRecorder recorder(scene, roots, label ? label : "Edit Canvas");
					swap(data);
					try {
						auto command = recorder.Finish(scene, roots);
						if (!command) { swap(data); return false; }
						context.Record(std::move(command));
					} catch (...) {
						swap(data);
						throw;
					}
					scene.MarkUIDirty();
					shell.Invalidate();
					return true;
				};
				editor.Run = [](void* host, Scene& scene, EditorAction action) {
					auto& shell = *static_cast<Shell*>(host);
					auto& context = shell.Context();
					if (context.GetEditedScene() != &scene || shell.HistoryBlocked() || shell.m_Dialog || context.NeedsHistoryRecovery()) return false;
					switch (action) {
					case EditorAction::CanUndo: return context.CanStepScene(false);
					case EditorAction::CanRedo: return context.CanStepScene(true);
					case EditorAction::Undo:
					case EditorAction::Redo: return shell.UndoStep(action == EditorAction::Redo, true);
					case EditorAction::Save: return shell.SaveScene();
					}
					return false;
				};
			}

			bool UndoStep(bool redo, bool sceneOnly = false) {
				if (HistoryBlocked() || m_Dialog) return false;
				FinishEdits();
				if (sceneOnly) Context().UseAssetHistory(false);
				const bool assets = Context().UsingAssetHistory();
				const bool recovering = !assets && Context().NeedsHistoryRecovery();
				const std::string label = redo ? Context().Redo() : Context().Undo();
				if (assets && !label.empty()) {
					m_Panels.at("Project")->RunCommand("project.history.refresh");
					m_Panels.at("Inspector")->RunCommand("inspector.asset.refresh");
				}
				if (label.empty()) {
					m_Toast.Dismiss();
					const std::string& error = Context().GetUndoError();
					if (error.empty()) ShowStatus(redo ? "Nothing to redo" : "Nothing to undo");
					else {
						m_HistoryTitle = recovering ? (Context().NeedsHistoryRecovery() ? "Recovery failed" : "Scene recovered")
							: assets ? (redo ? "Asset redo blocked" : "Asset undo blocked") : (redo ? "Redo blocked" : "Undo blocked");
						m_HistoryDetail = error;
						ShowHistoryDetails();
					}
				}
				else {
					const std::string message = (redo ? "Redo: " : "Undo: ") + label;
					m_Toast.Show(message, redo ? Icon("redo", 20, Kit::Icons::Redo) : Icon("undo", 20, Kit::Icons::Undo));
					ShowStatus(message);
				}
				Invalidate();
				return !label.empty();
			}

			ScriptSystem* Scripts() {
				auto* scene = Context().GetProjectScene();
				return scene && scene->HasSystem<ScriptSystem>() ? scene->GetSystem<ScriptSystem>() : nullptr;
			}

			void UpdateCompilation() {
				auto* system = Scripts();
				const auto& prefs = Preferences::Get();
				ScriptSystem::SetAutoRecompileEnabled(prefs.AutoRecompileScripts && !BuildWindows::IsBuilding() && !SettingsWindows::ChangingPackages());
				const bool compiling = system && system->IsRebuilding();
				if (compiling && !m_Compiling) {
					FinishEdits();
					if (Context().IsPlaying() && prefs.ExitPlayModeOnRecompilation) TogglePlay();
				}
				float progress = 0;
				std::string stage;
				if (BuildWindows::GetProgress(progress, stage)) {
					Win32BuildProgressWindow::Show("Building Game...");
					Win32BuildProgressWindow::Update(progress, stage);
				} else if (compiling) {
					// The compiler reports elapsed time but no percentage. Match the editor's looping bar.
					Win32BuildProgressWindow::Show(system->IsNativeRebuildRunning() ? "Compiling Native Scripts..." : "Compiling Scripts...");
					Win32BuildProgressWindow::Update(std::fmod(system->GetActiveRebuildElapsedSeconds() * .4f, 1.f), "Building and reloading project scripts");
				} else if (Win32BuildProgressWindow::IsVisible()) Win32BuildProgressWindow::Hide();

				const auto count = ScriptSystem::GetCompletedRebuildCount();
				if (count != m_SeenRebuild || (m_Compiling && !compiling)) {
					m_SeenRebuild = count;
					EditorScriptDiscovery::MarkDirty();
					Context().NotifySceneChanged();
					Invalidate();
					if (!compiling && system) {
						if (system->DidLastRebuildSucceed()) ShowStatus("Script compilation complete");
						else ShowStatus("Script compilation failed. See Log for details.", StatusTone::Error);
					}
				}
				m_Compiling = compiling;
				if (!compiling && m_PlayAfterCompile) {
					m_PlayAfterCompile = false;
					if (system) TogglePlay(true);
					if (!Context().IsPlaying() && !m_PlayAfterCompile) ReopenPrefab();
				}
			}

			bool StopPlay() {
				Context().StopPlay();
				if (!Context().IsPlaying()) {
					OnSceneLoaded();
					if (m_RestoreEditorView && m_Dock.IsOpen("EditorView") && IsPanelShown("GameView")) FocusPanel("EditorView");
					m_RestoreEditorView = false;
					if (!Context().NeedsHistoryRecovery()) return true;
					Context().UseAssetHistory(false);
					ShowStatus(Context().GetUndoError(), StatusTone::Warning);
					Invalidate();
					return false;
				}
				ShowStatus(Context().GetUndoError(), StatusTone::Warning);
				return false;
			}

			void TogglePlay(bool afterCompile = false) {
				if (SettingsWindows::ChangingPackages()) { ShowStatus("Wait for the package change to finish.", StatusTone::Warning); return; }
				if (Context().IsEditingPrefab()) {
					LeavePrefab("playing the scene", [this, prefab = Context().EditPath()] {
						m_PrefabAfterPlay = prefab;
						TogglePlay();
						if (!Context().IsPlaying() && !m_PlayAfterCompile) ReopenPrefab();
					});
					return;
				}
				if (BuildWindows::IsBuilding()) { ShowStatus("Wait for the game build to finish.", StatusTone::Warning); return; }
				if (m_PlayAfterCompile) { m_PlayAfterCompile = false; ReopenPrefab(); return; }
				FinishEdits();
				EditorContext& context = Context();
				if (context.IsPlaying()) {
					if (!StopPlay()) return;
					ShowStatus("Stopped: the scene is back as it was before Play");
					ReopenPrefab();
				} else {
					if (auto* system = Scripts()) {
						if (system->IsRebuilding() || (!afterCompile && Preferences::Get().RecompileScriptsOnPlay
							&& system->RequestRebuildAndReloadAll())) {
							m_PlayAfterCompile = true;
							return;
						}
						if (!system->DidLastRebuildSucceed()) {
							DialogSpec dialog;
							dialog.Title = "Cannot enter Play mode";
							dialog.Message = "Fix all compilation errors before entering Play mode.";
							dialog.Buttons.push_back({ "OK", {} });
							ShowDialog(std::move(dialog));
							return;
						}
					}
					std::string error;
					if (!context.StartPlay(&error)) { ShowStatus("Play did not start: " + error, StatusTone::Error); return; }
					// Gameplay consumes the main engine window's cursor and raw input.
					DockPanel("GameView");
					ShowStatus("Playing " + context.GetPaths().SceneName);
					m_RestoreEditorView = IsPanelShown("EditorView") && !IsPanelShown("GameView") && !IsPanelShown("Profiler");
					if (!IsPanelShown("Profiler")) FocusPanel("GameView");
				}
				BuildToolbar();
				Invalidate();
			}

			bool ViewOrTreeIdle() const { return !m_EditorContext->GetDocument()->FocusedField(); }

			// Shell commands for menus, shortcuts and the "uied" test hooks.
			// Project Settings and Preferences open as OS windows of their own (SettingsWindow.cpp).
			void OpenSettingsWindow(bool preferences) {
				SettingsWindows::Open(preferences ? SettingsWindows::Kind::Preferences : SettingsWindows::Kind::ProjectSettings,
					m_Palette, m_UiScale, WindowAppearance());
			}

			// The dock's layout for the Layouts presets.
			bool StartAssetConversion() {
				auto* project = ProjectManager::GetCurrentProject();
				if (!project || HistoryBlocked() || !BridgeBusy().empty()) {
					ShowStatus("Finish the current operation and stop Play mode before converting assets.", StatusTone::Warning);
					return false;
				}
				if (File::ReadAllText(project->ProjectFilePath) != project->PreservedProjectJson) {
					ShowStatus("Project settings changed on disk. Reload before converting assets.", StatusTone::Error);
					return false;
				}
				FinishEdits();
				std::string error;
				if (!Context().PrepareAssetConversion(error) || !project->Save()) {
					ShowStatus(error.empty() ? "Could not save project settings." : error, StatusTone::Error);
					return false;
				}
				const auto format = GameBuilder::ToSceneSerializationFormat(project->AssetSerializationFormat);
				StartFileWork("Converting project assets", [this, root = project->AssetsDirectory, format](std::atomic<int>& progress) {
					std::string error;
					int count = 0;
					try {
						count = GameBuilder::ConvertSerializedAssets(Path::FromUtf8(root), format,
							[&](int done, int total, const std::string&) { progress = total ? int(100LL * done / total) : 100; }, &error);
					} catch (const std::exception& e) { error = e.what(); }
					return [this, count, error] {
						Context().FinishAssetConversion();
						Run("inspector.asset.refresh");
						auto message = "Converted " + std::to_string(count) + " serialized assets.";
						if (!error.empty()) ShowStatus(message + " Conversion incomplete. " + error, StatusTone::Error);
						else ShowStatus(message);
					};
				});
				return true;
			}

			bool StartFileWork(std::string title, FileWork work, FileIndex index = {}) override {
				if (!BridgeBusy().empty()) { ShowStatus("Finish the current operation first.", StatusTone::Warning); return false; }
				FinishEdits();
				m_FilePercent = 0;
				try {
					m_FileTask = std::async(std::launch::async, std::move(work), std::ref(m_FilePercent));
					m_FileIndex = std::move(index);
				} catch (const std::exception& e) {
					ShowStatus(title + " failed to start. " + e.what(), StatusTone::Error);
					return false;
				}
				DialogSpec dialog;
				dialog.Title = std::move(title);
				dialog.Message = "Preparing files...";
				dialog.Progress = 0;
				ShowDialog(std::move(dialog));
				return true;
			}

			void StartHistoryWork(HistoryWork work) override {
				m_HistoryQueue.push_back(std::move(work));
				Context().SetAssetHistoryBusy(true);
				PollHistoryWork(false);
			}

			// closing cancels what is left; the files themselves are already in place.
			void PollHistoryWork(bool closing) {
				if (closing) {
					m_HistoryQueue.clear();
					m_HistoryProgress.Cancel = true;
					if (m_HistoryTask.valid()) m_HistoryTask.wait();
				}
				if (m_HistoryTask.valid() && m_HistoryTask.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
					try { if (auto finish = m_HistoryTask.get()) finish(); }
					catch (const std::exception& e) { ShowStatus(std::string("Asset history failed. ") + e.what(), StatusTone::Error); }
				}
				if (!m_HistoryTask.valid() && !m_HistoryQueue.empty()) {
					m_HistoryProgress.Done = m_HistoryProgress.Total = 0;
					m_HistoryProgress.Cancel = false;
					auto work = std::move(m_HistoryQueue.front());
					m_HistoryQueue.pop_front();
					try { m_HistoryTask = std::async(std::launch::async, std::move(work), std::ref(m_HistoryProgress)); }
					catch (const std::exception& e) { ShowStatus(std::string("The undo copy could not start. ") + e.what(), StatusTone::Error); }
				}
				const bool running = m_HistoryTask.valid();
				if (!running) Context().SetAssetHistoryBusy(false);
				if (const int percent = running ? int(m_HistoryProgress.Fraction() * 100) : -1; percent != m_HistoryPercent) {
					m_HistoryPercent = percent;
					m_StatusStale = true;
					Invalidate();
				}
				if (auto notice = Context().AssetHistory().TakeNotice(); !notice.empty()) ShowStatus(std::move(notice), StatusTone::Warning);
			}

			void PollFileWork() {
				if (Application::IsQuitRequested()) Application::CancelQuit();
				if (m_FileTask.wait_for(std::chrono::seconds(0)) != std::future_status::ready
					|| (m_FileIndex && !m_FileIndex(m_FilePercent))) {
					const int percent = m_FilePercent.load();
					if (m_Dialog && m_Dialog->Progress != percent / 100.f) {
						m_Dialog->Progress = percent / 100.f;
						m_Dialog->Message = m_Dialog->Title + " " + std::to_string(percent) + "%";
						Invalidate();
					}
					return;
				}
				m_FileIndex = {};
				m_Dialog.reset();
				Invalidate();
				try {
					if (auto finish = m_FileTask.get()) finish();
				} catch (const std::exception& e) {
					ShowStatus(std::string("Asset operation failed. ") + e.what(), StatusTone::Error);
				}
			}

			SettingsWindows::Appearance WindowAppearance() {
				SettingsWindows::Appearance appearance;
				appearance.GetLayout = [this] { return LayoutUnchanged() ? m_WholeLayout : m_Dock.SaveLayout(); };
				appearance.SetLayout = [this](const std::string& text) { const bool ok = RestoreLayout(text); Invalidate(); return ok; };
				appearance.ResetLayout = [this] { ResetLayout(); };
				appearance.ReloadApp = [this] { ReloadApp(); };
				appearance.Compiling = [this] { auto* system = Scripts(); return m_PlayAfterCompile || (system && system->IsRebuilding()); };
				appearance.ConvertAssets = [this] { return StartAssetConversion(); };
				appearance.ConversionProgress = [this] { return m_FileTask.valid() && m_Dialog ? m_Dialog->Message : std::string{}; };
				appearance.PreviewSplash = [this] { if (const auto* project = ProjectManager::GetCurrentProject()) { m_Splash.Start(*project); Invalidate(); } };
				appearance.LayoutsChanged = [this] { BuildMenus(); Invalidate(); };
				return appearance;
			}

			void OpenBuildWindow(bool profiles) {
				BuildWindows::Host host;
				host.OpenSceneName = [this] { return Context().GetPaths().SceneName; };
				// Unsaved scene edits are saved first, as the editor's Build does.
				host.SaveBeforeBuild = [this](std::string& error) {
					if (m_FileTask.valid()) { error = "Wait for asset file work to finish."; return false; }
					if (SettingsWindows::ChangingPackages()) { error = "Wait for the package change to finish."; return false; }
					if (auto* system = Scripts(); system && system->IsRebuilding()) {
						error = "Wait for script compilation to finish.";
						return false;
					}
					FinishEdits();
					return Context().SaveForBuild(error);
				};
				host.IsPlaying = [this] { return Context().IsPlaying(); };
				host.DraggedAssets = [this] { return Context().GetDraggedAssets(); };
				host.CancelAssetDrag = [this] { if (auto* document = Context().GetDocument()) document->CancelDrag(); };
				host.OpenProjectSettings = [this] { OpenSettingsWindow(false); };
				BuildWindows::SetHost(std::move(host));
				BuildWindows::Open(profiles ? BuildWindows::Kind::Profiles : BuildWindows::Kind::Build, m_Palette, m_UiScale);
			}

			bool RunShellCommand(std::string_view command) {
				const auto arg = [&](std::string_view name) { return std::string(command.substr(name.size())); };
				if (command == "window.profiler") {
					if (m_Dock.IsOpen("Profiler")) m_Dock.Close("Profiler");
					else FocusPanel("Profiler");
					return true;
				}
				if (command == "scripts.compile") {
					if (SettingsWindows::ChangingPackages()) { ShowStatus("Wait for the package change to finish.", StatusTone::Warning); return true; }
					if (BuildWindows::IsBuilding()) { ShowStatus("Wait for the game build to finish.", StatusTone::Warning); return true; }
					auto* system = Scripts();
					if (system && !system->IsRebuilding()) {
						FinishEdits();
						if (!system->RequestRebuildAndReloadAll()) ShowStatus("No script project to compile", StatusTone::Warning);
					}
					return true;
				}
				if (command == "window.strings") { FocusPanel("StringTables"); return true; }
				if (command.starts_with("prefab.open ")) { OpenPrefab(arg("prefab.open ")); return true; }
				if (command == "prefab.close" && Context().IsEditingPrefab()) { LeavePrefab("returning to the scene"); return true; }
				if (command == "scene.recover") { ShowRecovery(); return true; }
				if (command == "scene.saveall") { SaveAllScenes(); return true; }
				for (const std::string_view verb : { "add", "append", "activate", "remove", "up", "down" }) {
					const auto prefix = "scene." + std::string(verb) + " ";
					if (command.starts_with(prefix)) { SceneCommand(verb, std::string(command.substr(prefix.size()))); return true; }
				}
				if (command == "scene.save") { SaveScene(); return true; }
				if (command.starts_with("scene.saveas ")) { SaveSceneAs(arg("scene.saveas ")); return true; }
				if (command.starts_with("scene.new ")) { NewScene(arg("scene.new ")); return true; }
				if (command.starts_with("scene.open ")) { RequestSceneLoad(arg("scene.open ")); return true; }
				if (command == "undo") { UndoStep(false); return true; }
				if (command == "redo") { UndoStep(true); return true; }
				if (command == "play" || command == "stop") { if ((Context().IsPlaying() || m_PlayAfterCompile) == (command == "stop")) TogglePlay(); return true; }
				if (command == "pause") { Context().SetPaused(!Context().IsPaused()); return true; }
				if (command == "step") { Context().Step(); return true; }
				if (command == "quit") { Application::RequestQuit(); return true; }
				if (command == "history.details") { ShowHistoryDetails(); return true; }
				if (command == "window.commands") { OpenCommandSearch(); return true; }
				if (command == "app.reload") { ReloadApp(); return true; }
				if (command == "window.sprite") {
					const auto& file = Context().SelectedAsset();
					const bool texture = !file.empty() && Context().SelectedAssetCount() == 1
						&& AssetRegistry::GetKind(AssetRegistry::GetGUID(file)) == AssetKind::Texture;
					if (!SpriteEditorWindow::Open(Context(), texture ? file : std::string{}, m_Palette, m_UiScale))
						ShowStatus("Could not open the Sprite Editor", StatusTone::Warning);
					return true;
				}
				if (command.starts_with("sprite.")) return SpriteEditorWindow::RunCommand(command);
				if (command == "window.packages" || command.starts_with("window.packages ")) {
					SettingsWindows::Open(SettingsWindows::Kind::Packages, m_Palette, m_UiScale);
					if (command.starts_with("window.packages ")) SettingsWindows::SearchPackages(arg("window.packages "));
					return true;
				}
				if (command == "window.projectsettings" || command == "window.preferences") { OpenSettingsWindow(command == "window.preferences"); return true; }
				if (command == "window.build" || command == "window.buildprofiles") { OpenBuildWindow(command == "window.buildprofiles"); return true; }
				if (command.starts_with("build.")) {
					std::string result;
					// The windows' commands need the host even when a test drives them before the menu was used.
					if (command.starts_with("build.open")) OpenBuildWindow(command.find("profiles") != std::string_view::npos);
					else BuildWindows::RunCommand(command, result);
					return true;
				}
				if (command.starts_with("settings.")) {
					std::string result;
					SettingsWindows::RunCommand(command, result);
					return true;
				}
				if (command.starts_with("dialog ")) { RunDialogButton(size_t(std::atoi(arg("dialog ").c_str()))); return true; }
				if (command.starts_with("dialog.text ")) { m_DialogText = arg("dialog.text "); Invalidate(); return true; }
				return false;
			}

			// ---- modal dialog ----

			struct DialogButton { std::string Text; std::function<void()> Action; };
			struct DialogSpec {
				std::string Title, Message, FieldText;
				bool Field = false, Multiline = false, Destructive = false, EscapePrimary = false;
				std::vector<DialogButton> Buttons;
				float Progress = -1;
			};

			void UpdateSceneProgress(EditorContext& context) {
				const auto id = context.SceneOpenId();
				if (!id) {
					if (m_Dialog && m_Dialog->Progress >= 0) { m_Dialog.reset(); Invalidate(); }
					auto error = context.TakeSceneOpenError();
					if (!error.empty()) ShowStatus(error, StatusTone::Error);
					return;
				}
				const auto progress = SceneManager::GetSceneLoadProgress(id);
				if (!progress) return;
				const char* phase = "Reading scene";
				switch (progress->Phase) {
				case SceneLoadPhase::LoadingAssets: phase = "Loading assets"; break;
				case SceneLoadPhase::CreatingEntities: phase = "Creating entities"; break;
				case SceneLoadPhase::Activating: phase = "Activating scene"; break;
				default: break;
				}
				const auto message = std::string(phase) + "   " + std::to_string(int(progress->Progress * 100)) + "%";
				if (!m_Dialog) {
					DialogSpec dialog;
					dialog.Title = "Loading " + context.OpeningScene();
					dialog.Message = message;
					dialog.Progress = progress->Progress;
					dialog.Buttons.push_back({ "Cancel", [id] { SceneManager::CancelSceneLoad(id); } });
					ShowDialog(std::move(dialog));
				} else if (m_Dialog->Progress >= 0 && m_Dialog->Message != message) {
					m_Dialog->Message = message;
					m_Dialog->Progress = progress->Progress;
					Invalidate();
				}
			}

			void ShowDialog(DialogSpec dialog) {
				m_Commands.Close();
				m_Menu.Close();
				m_Context.Close();
				m_DialogText = dialog.FieldText;
				if (PanelInput::Document) Application::GetWindow()->Focus();
				m_Dialog = std::move(dialog);
				m_DialogFocus = true;
				FNK_CORE_INFO_TAG("UIEditor", "Dialog: {} - {}", m_Dialog->Title, m_Dialog->Message);
				Invalidate();
			}

			void RunDialogButton(size_t index) {
				if (!m_Dialog || index >= m_Dialog->Buttons.size()) return;
				if (m_Dialog->Field) {
					std::string_view text;
					if (m_EditorContext->GetDocument()->GetText(k_DialogField, text)) m_DialogText = std::string(text);
				}
				std::function<void()> action = m_Dialog->Buttons[index].Action;
				m_Dialog.reset();
				Invalidate();
				if (action) action();
			}

			void BuildDialog(WidgetTree& tree) {
				if (!m_Dialog) return;
				const Kit::Palette& p = m_Palette;
				const DialogSpec& dialog = *m_Dialog;
				Widget box = MakeWidget(k_DialogFirst, k_OverlayKey, Kind::Column);
				box.WidthPercent = 94;
				box.MaxWidth = 408;
				box.Height = -1;
				box.AlignX = box.AlignY = .5f;
				box.Padding = 18;
				box.Gap = 12;
				box.Radius = p.IsPill() ? 18.f : 10.f;
				box.Background = p.Popup;
				box.BorderWidth = 1;
				box.BorderColor = p.Border;
				box.ShadowColor = p.Shadow;
				box.ShadowBlur = 20;
				box.ShadowY = 6;
				box.Options = Modal;
				box.ZIndex = 5000;
				tree.Add(box, {}, dialog.Title);

				Widget copy = MakeWidget(k_DialogFirst + 1, box.Id, Kind::Column);
				copy.Height = -1;
				tree.Add(copy);
				Widget title = MakeLabel(k_DialogFirst + 2, copy.Id, p.Text, 19);
				title.Width = 0;
				title.Overflow = TextOverflow::Wrap;
				tree.Add(title, dialog.Title);
				Widget message = MakeLabel(k_DialogFirst + 3, copy.Id, Kit::Fade(p.Text, 0xc4), 15);
				message.Width = 0;
				message.Overflow = TextOverflow::Wrap;
				tree.Add(message, dialog.Message);
				if (dialog.Field) {
					Widget field = MakeWidget(k_DialogField, box.Id, Kind::TextField);
					field.Height = dialog.Multiline ? 118.f : 34.f;
					if (dialog.Multiline) { field.Options |= UI::Multiline; field.Overflow = TextOverflow::Wrap; }
					field.FontSize = 14;
					field.Padding = 8;
					field.Radius = p.IsPill() ? 17.f : 4.f;
					field.Background = p.Panel;
					field.Foreground = p.Text;
					field.BorderWidth = 1;
					field.BorderColor = p.Border;
					field.MaxLength = dialog.Multiline ? 0 : 64;
					tree.Add(field, m_DialogText, dialog.Multiline ? "Text" : "Name");
				}

				if (dialog.Progress >= 0) {
					Widget bar = MakeWidget(k_DialogFirst + 6, box.Id, Kind::Progress);
					bar.Height = 6;
					bar.Accent = p.Accent;
					bar.Background = p.Surface;
					bar.Value = dialog.Progress;
					tree.Add(bar, {}, dialog.Title);
					if (dialog.Buttons.empty()) return;
				}
				Widget rule = MakeWidget(k_DialogFirst + 5, box.Id, Kind::Box);
				rule.Height = 1;
				rule.Background = p.Line;
				tree.Add(rule);
				const size_t count = dialog.Buttons.size();
				Widget row = MakeWidget(k_DialogFirst + 4, box.Id, Kind::Row);
				row.Height = 32;
				row.Gap = 8;
				row.AlignX = 1;
				row.WidthPercent = 100;
				row.MaxWidth = 96.f * float(count) + row.Gap * float(count - 1);
				tree.Add(row);
				// Display the primary action last while preserving callback and automation indices.
				for (size_t position = 0; position < count; ++position) {
					const size_t i = (position + 1) % count;
					const bool primary = i == 0;
					const bool danger = primary && dialog.Destructive;
					Widget button = MakeWidget(k_DialogButtons + Key(i) * 2, row.Id, Kind::Button);
					button.Height = row.Height;
					button.Radius = p.IsPill() ? row.Height * .5f : 4.f;
					button.BorderWidth = -1;
					uint32_t ink = p.Text;
					if (danger) {
						button.Background = Kit::Fade(p.Error, 0x28);
						ink = p.Error;
					} else if (primary) {
						button.Background = p.IsDark ? Kit::Fade(p.Accent, 0xc4) : p.Accent;
						ink = p.OnAccent;
					} else button.Background = i == count - 1 ? p.Highlight : 0x00000001u;
					tree.Add(button, {}, dialog.Buttons[i].Text);
					Widget label = MakeLabel(button.Id + 1, button.Id, ink, 15);
					label.Width = 0;
					label.Align = TextAlign::Center;
					label.Options = ExcludeSemantics;
					tree.Add(label, dialog.Buttons[i].Text);
				}
			}

			bool HandleDialogEvent(Document& document, const UI::Event& e) {
				if (e.Id == k_DialogField) {
					std::string_view text;
					if (e.Type == UI::EventType::Edited && document.GetText(k_DialogField, text)) m_DialogText = std::string(text);
					if (e.Type == UI::EventType::Submitted) RunDialogButton(0);
					return true;
				}
				if (e.Type == UI::EventType::Click && e.Id >= k_DialogButtons && e.Id < k_DialogButtons + 64) RunDialogButton(size_t((e.Id - k_DialogButtons) / 2));
				return true;
			}

			// ---- layout ----

			std::filesystem::path LayoutFile() const { return WorkspaceFile("ui-editor-layout"); }
			std::filesystem::path WindowsFile() const { return WorkspaceFile("ui-editor-windows"); }

			// Test and agent runs work on a copy, taken once a run, so the panels they open never end up in the user's workspace.
			std::filesystem::path WorkspaceFile(const std::string& name) const {
				const auto folder = Path::FromUtf8(m_EditorContext->GetPaths().Root) / ".funke";
				const auto file = folder / (name + ".txt");
				if (!RunAutomation::IsAutomatedRun()) return file;
				const auto copy = folder / (name + ".automation.txt");
				static std::unordered_set<std::string> s_Copied;
				if (s_Copied.insert(Path::ToUtf8(copy)).second) {
					std::error_code error;
					std::filesystem::remove(copy, error);
					std::filesystem::copy_file(file, copy, std::filesystem::copy_options::overwrite_existing, error);
				}
				return copy;
			}

			std::string ReadLayout() const {
				std::ifstream file(LayoutFile());
				std::stringstream text;
				text << file.rdbuf();
				std::string layout = text.str();
				while (!layout.empty() && (layout.back() == '\n' || layout.back() == '\r')) layout.pop_back();
				return layout;
			}

			void SaveLayoutIfChanged() {
				if (!m_Windows.empty()) return;
				const std::string layout = m_Dock.SaveLayout();
				if (layout == m_SavedLayout || m_EditorContext->GetPaths().Root.empty()) return;
				std::error_code error;
				std::filesystem::create_directories(LayoutFile().parent_path(), error);
				if (!error && File::WriteAllText(Path::ToUtf8(LayoutFile()), layout + "\n"))
					m_SavedLayout = layout;
				else FNK_CORE_WARN_TAG("UIEditor", "Could not save workspace layout");
			}

			// Older workspaces and presets could omit any panel. Keep existing splits and floating windows.
			bool RestoreLayout(std::string_view text) {
				DockAllPanels();
				if (!m_Dock.LoadLayout(text)) return false;
				using Side = Kit::DockSide;
				const auto active = m_Dock.ActivePanel();
				bool repaired = false;
				for (const auto& spec : k_Panels) {
					if (spec.Closable || m_Dock.IsOpen(spec.Key)) continue;
					const std::string_view key = spec.Key;
					if (key == "Entities") m_Dock.Dock(key, {}, Side::Left);
					else if (key == "Inspector") m_Dock.Dock(key, {}, Side::Right);
					else if (key == "Project") {
						if (m_Dock.IsOpen("Animation")) m_Dock.Dock(key, "Animation");
						else if (m_Dock.IsOpen("Animator")) m_Dock.Dock(key, "Animator");
						else m_Dock.Dock(key, "EditorView", Side::Bottom);
					} else if (key == "GameView") m_Dock.Dock(key, "EditorView");
					else if (m_Dock.IsOpen("GameView")) m_Dock.Dock(key, "GameView");
					else m_Dock.Dock(key, {}, Side::Right);
					repaired = true;
				}
				if (repaired) m_Dock.Activate(active.empty() ? "EditorView" : active);
				return true;
			}

			void ResetLayout() {
				DockAllPanels();
				for (const PanelSpec& spec : k_Panels) if (!m_Dock.IsOpen(spec.Key)) m_Dock.Open(spec.Key);
				m_Dock.Dock("EditorView");
				m_Dock.Dock("GameView", "EditorView", Kit::DockSide::Center);
				m_Dock.Dock("Entities", {}, Kit::DockSide::Left);
				m_Dock.Dock("Inspector", {}, Kit::DockSide::Right);
				m_Dock.Dock("Project", "EditorView", Kit::DockSide::Bottom);
				m_Dock.Dock("Animation", "Project", Kit::DockSide::Center);
				m_Dock.Dock("Animator", "Project", Kit::DockSide::Center);
				m_Dock.Dock("Log", "Project", Kit::DockSide::Right);
				if (!m_Dock.LoadLayout(k_DefaultLayout)) FNK_CORE_WARN_TAG("UIEditor", "The default layout text did not parse");
				// Remember a full-width home for optional tools without adding tabs to the default workspace.
				for (const char* key : { "Profiler", "StringTables" }) {
					m_Dock.Dock(key, "EditorView", Kit::DockSide::Center);
					m_Dock.Close(key);
				}
				m_Dock.Activate("Project");
				m_Dock.Activate("EditorView");
				Invalidate();
			}

			// ---- automation ----

			// "uied <command>": test hooks for input scripts. "uied parts" logs where named parts are, as window fractions.
			void RegisterCommands() {
				SettingsWindows::RegisterPackageCommands();
				for (bool redo : { false, true }) {
					const std::string action = redo ? "redo" : "undo";
					const std::string name = "editor." + action;
					DevConsole::Register(name, name, redo ? "Redo the last undone step, like Ctrl+Y." : "Undo the last step, like Ctrl+Z.",
						[this, redo, action](const std::vector<std::string>&) {
							if (Context().IsPlaying()) return DevCommandResult::Error(action + " is not available in Play mode");
							if (HistoryBlocked() || m_Dialog) return DevCommandResult::Error(action + " is currently blocked");
							if (UndoStep(redo)) return DevCommandResult::Ok(m_Message);
							const auto& error = Context().GetUndoError();
							return error.empty() ? DevCommandResult::Ok("nothing to " + action) : DevCommandResult::Error(error);
						});
				}
				DevConsole::Register("editor.pick", "editor.pick <x> <y> | status",
					"Click the visible 3D Editor View at normalized coordinates from the top left.",
					[this](const std::vector<std::string>& args) -> DevCommandResult {
						if (args.size() == 1 && args[0] == "status") {
							const auto id = Context().GetSelection();
							return DevCommandResult::Ok("last: " + (Context().LastPick.empty() ? std::string("none") : Context().LastPick)
								+ "; selected entity " + (id == entt::null ? "none" : std::to_string(static_cast<uint32_t>(id))));
						}
						if (args.size() != 2 || !Run("view.pick " + args[0] + " " + args[1]))
							return DevCommandResult::Error("pick needs <x> <y> in 0..1 and a visible 3D Editor View, or status");
						return DevCommandResult::Ok(Context().LastPick);
					});
				DevConsole::Register("uied", "<parts|select <name>|layout|panel <key>|theme dark|light|...>",
					"Funke Editor test hooks", [this](const std::vector<std::string>& args) {
					if (args.empty()) return DevCommandResult::Error("uied: missing command");
					if (PackageInspector::Active() && args[0] != "window.state") return DevCommandResult::Error("Close the package dialog first.");
					std::string line;
					for (const std::string& arg : args) line += (line.empty() ? "" : " ") + arg;
					if (args[0] == "settings.state" || args[0] == "settings.get") {
						std::string result;
						SettingsWindows::RunCommand(line, result);
						return DevCommandResult::Ok(result);
					}
					if (args[0] == "game.cursor") {
						auto* window = Application::GetWindow();
						if (args.size() == 2 && Context().IsPlaying() && RunAutomation::IsActive())
							window->SetCursorMode(std::atoi(args[1].c_str()));
						return DevCommandResult::Ok("cursor requested=" + std::to_string(window->GetCursorMode())
							+ " applied=" + std::to_string(window->GetAppliedCursorMode()) + (m_CursorReleased ? " released" : ""));
					}
					if (args[0] == "parts") return DevCommandResult::Ok(DescribeParts());
					if (args[0] == "widget" && args.size() > 1) {
						Widget w;
						std::string_view label;
						if (!Context().GetDocument()->GetWidget(std::stoull(args[1]), w, &label)) return DevCommandResult::Error("no widget");
						char text[160];
						std::snprintf(text, sizeof text, "kind %u bg %08x fg %08x options %u", uint32_t(w.Type), w.Background, w.Foreground, w.Options);
						return DevCommandResult::Ok(text);
					}
					if (args[0] == "layout") return DevCommandResult::Ok(m_Dock.SaveLayout());
					// "uied hit <x> <y>" (window fractions): the widgets under the point, front first, as a right click sees them.
					if (args[0] == "hit" && args.size() > 2) {
						Document& document = *Context().GetDocument();
						const auto* window = Application::GetWindow();
						const float scale = Context().GetUIScale();
						const float x = float(std::atof(args[1].c_str())) * (window ? float(window->GetWidth()) : 1) / scale;
						const float y = float(std::atof(args[2].c_str())) * (window ? float(window->GetHeight()) : 1) / scale;
						Key keys[32];
						const size_t count = std::min(document.HitTestAll(x, y, keys), std::size(keys));
						std::string out;
						for (size_t i = 0; i < count; ++i) {
							Widget w;
							document.GetWidget(keys[i], w);
							out += std::to_string(keys[i]) + ":" + std::to_string(uint32_t(w.Type)) + "/" + std::to_string(w.Options) + " ";
						}
						FNK_CORE_INFO_TAG("UIEditor", "hit {}", out);
						if (args.size() > 3 && args[3] == "menu") ContextMenuAt(document, x, y);
						return DevCommandResult::Ok(out);
					}
					if (args[0] == "layout.reset") { ResetLayout(); return DevCommandResult::Ok("reset"); }
					if (args.size() >= 2 && args[0] == "panel.detach") {
						if (!DetachPanel(args[1], args.size() > 2 && args[2] == "maximized")) return DevCommandResult::Error("Cannot detach panel");
						return DevCommandResult::Ok("Detached " + args[1]);
					}
					if (args.size() == 2 && args[0] == "panel.dock") {
						DockPanel(args[1]);
						return DevCommandResult::Ok("Docked " + args[1]);
					}
					if (args.size() == 3 && args[0] == "panel.shot") {
						auto* doc = PanelDocument(args[1]);
						if (!doc) return DevCommandResult::Error("Panel is not detached");
						UI::GetWindow(*doc)->RequestCapture(args[2]);
						return DevCommandResult::Ok("requested");
					}
					if (args.size() == 2 && args[0] == "panel.state") {
						auto* doc = PanelDocument(args[1]);
						auto* native = doc ? UI::GetWindow(*doc) : nullptr;
						const char* state = native ? (native->IsMaximized() ? "maximized" : "windowed") : m_Dock.IsOpen(args[1]) ? "docked" : "closed";
						FNK_CORE_INFO_TAG("UIEditor", "Panel {} is {}", args[1], state);
						return DevCommandResult::Ok(state);
					}
					if (args[0] == "window.state") {
						const auto* window = Application::GetWindow();
						const std::string state = window && window->IsMaximized() ? "maximized" : "normal";
						FNK_CORE_INFO_TAG("UIEditor", "Main window is {}", state);
						return DevCommandResult::Ok(state);
					}
					if (args[0] == "panel" && args.size() > 1) {
						if (!m_Panels.contains(args[1])) return DevCommandResult::Error("Unknown panel " + args[1]);
						FocusPanel(args[1]);
						return DevCommandResult::Ok();
					}
					if (args[0] == "theme" && args.size() > 1) {
						for (int i = 0; i < 3; ++i) if (args[1] == k_ThemeNames[i]) { SetTheme(ThemeKind(i)); return DevCommandResult::Ok(); }
						return DevCommandResult::Error("uied theme: dark, light or liquid");
					}
					if (args[0] == "fps") {
						char text[96];
						std::snprintf(text, sizeof text, "%.1f FPS %.2f ms (%s)", Context().GetFps(), Context().GetFrameMs(), k_ThemeNames[int(m_Theme)]);
						FNK_CORE_INFO_TAG("UIEditor", "{}", text);
						return DevCommandResult::Ok(text);
					}
					// For frame-time measurements without the display's refresh cap.
					if (args[0] == "vsync" && args.size() > 1) {
						const bool on = args[1] != "off";
						Window::SetVsync(on);
						Time::SetTargetFramerate(on ? 144.f : 0.f);
						return DevCommandResult::Ok();
					}
					if (args[0] == "scale" && args.size() > 1) { SetUiScale(std::clamp(float(std::atof(args[1].c_str())) / 100, .5f, 2.f)); return DevCommandResult::Ok(); }
					if (args[0] == "menu" && args.size() > 1) { m_Menu.Open(std::atoi(args[1].c_str())); Invalidate(); return DevCommandResult::Ok(); }
					if (args[0] == "select" && args.size() > 1) {
						Scene* scene = Context().GetEditedScene();
						const std::string name = line.substr(7);
						for (const EntityHandle entity : scene->GetRegistry().view<EntityHandle>())
							if (!Context().IsEditorOnly(entity) && EntityName(*scene, entity) == name) { Context().Select(entity); return DevCommandResult::Ok(); }
						return DevCommandResult::Error("no entity " + name);
					}
					if (Run(line)) return DevCommandResult::Ok();
					return DevCommandResult::Error("uied: unknown command " + line);
				});
			}

			std::string DescribeParts() {
				std::vector<std::pair<std::string, Key>> parts;
				parts.emplace_back("commands", k_SearchCommandsKey);
				if (m_Commands.IsOpen()) parts.emplace_back("commands.field", m_Commands.FieldKey());
				for (int i = 0; i < int(m_Menu.Menus.size()); ++i) parts.emplace_back("menu:" + m_Menu.Menus[size_t(i)].Text, m_Menu.TitleKey(i));
				for (int i = 0; i < int(m_Toolbar.Items.size()); ++i) parts.emplace_back("toolbar" + std::to_string(i), m_Toolbar.ItemKey(i));
				for (const PanelSpec& spec : k_Panels) {
					parts.emplace_back(std::string("tab:") + spec.Key, m_Dock.PartKey(std::string("t:") + spec.Key));
					parts.emplace_back(std::string("close:") + spec.Key, m_Dock.PartKey(std::string("x:") + spec.Key));
					parts.emplace_back(std::string("content:") + spec.Key, m_Dock.PartKey(std::string("p:") + spec.Key));
				}
				for (auto& [key, panel] : m_Panels) panel->ListParts(parts);
				for (int i = 0; i < int(m_Status.Right.size()); ++i) {
					const auto& item = m_Status.Right[size_t(i)];
					if (item.Clickable) parts.emplace_back("status:" + item.Text, m_Status.ItemKey(true, i));
				}
				if (m_Dialog) {
					parts.emplace_back("dialog.field", m_Dialog->Field ? k_DialogField : 0);
					for (size_t i = 0; i < m_Dialog->Buttons.size(); ++i) parts.emplace_back("dialog:" + m_Dialog->Buttons[i].Text, k_DialogButtons + Key(i) * 2);
				}
				Document& document = *Context().GetDocument();
				const float scale = Context().GetUIScale();
				const auto* window = Application::GetWindow();
				const float width = window ? float(window->GetWidth()) : 1, height = window ? float(window->GetHeight()) : 1;
				std::string out;
				char line[256];
				for (const auto& [name, key] : parts) {
					Rect r;
					if (!key || !document.GetBounds(key, r)) continue;
					std::snprintf(line, sizeof line, "part %s %.4f %.4f (%.0f,%.0f %.0fx%.0f)\n", name.c_str(),
						(r.X + r.Width * .5f) * scale / width, (r.Y + r.Height * .5f) * scale / height, r.X, r.Y, r.Width, r.Height);
					out += line;
				}
				return out;
			}

			EditorContext* m_EditorContext = nullptr;
			Kit::Palette m_Palette = Kit::Palette::FunkeEditorDark();
			ThemeKind m_Theme = ThemeKind::Dark;
			std::optional<FunkeProject::RenderBackend> m_LaunchRenderBackend;
			std::string m_HistoryTitle, m_HistoryDetail;
			FileStamp m_ProjectStamp;
			float m_ScenePoll = 0;
			std::unordered_set<std::string> m_DeferredRecovery;
			bool m_CheckRecovery = true;
			float m_UiScale = 1, m_SystemThemeClock = 0, m_AutoSaveClock = 0;
			uint64_t m_SeenPreferences = 0;
			Kit::MenuBar m_Menu;
			Kit::CommandPalette m_Commands{ 40'000 };
			Kit::Toolbar m_Toolbar;
			Kit::StatusBar m_Status;
			Kit::ContextMenu m_Context;
			Kit::DockSpace m_Dock;
			Kit::Shortcuts m_Shortcuts;
			Kit::Keys m_Keys;
			std::unordered_map<std::string, std::unique_ptr<Panel>> m_Panels;
			StringTablesPanel* m_Strings = nullptr;
			std::unordered_set<std::string> m_Built;
			WidgetTree m_Tree;
			Kit::Snackbar m_Toast{ k_ToastKey };
			std::string m_Message, m_SavedLayout;
			StatusTone m_MessageTone = StatusTone::Info;
			float m_MessageTime = 0, m_StatusClock = 1, m_LayoutClock = 0, m_IconScale = 1;
			uint64_t m_StatusSelection = ~0ull, m_StatusScene = ~0ull;
			bool m_Dirty = true;
			std::atomic<int> m_FilePercent{ 0 };
			std::future<Completion> m_FileTask;
			std::deque<HistoryWork> m_HistoryQueue;
			AssetFileHistory::Progress m_HistoryProgress;
			int m_HistoryPercent = -1;
			bool m_StatusStale = false;
			// After the progress it writes to: its destructor waits for the worker.
			std::future<Completion> m_HistoryTask;
			FileIndex m_FileIndex;
			std::optional<DialogSpec> m_Dialog;
			std::string m_DialogText, m_Title;
			bool m_GameFocused = false, m_GameVisible = false, m_CursorReleased = false;
			int m_LastCursorMode = 0;
			bool m_DialogFocus = false, m_QuitConfirmed = false, m_SeenDirty = false, m_SeenBuilding = false, m_SeenPendingPlay = false, m_ScriptLanguagesChecked = false;
			// Project > Project Settings is enabled once a panel or window answers "window.projectsettings".
			bool m_HasProjectSettings = false;
			SplashPreview m_Splash;
			// The prefab that was open when Play or Launch Standalone started; it opens again afterwards.
			std::string m_PrefabAfterPlay;
			bool m_Compiling = false, m_PlayAfterCompile = false, m_RestoreEditorView = false;
			uint64_t m_SeenRebuild = 0;
			std::string m_SeenPreview;
			uint64_t m_SeenHistory = ~0ull, m_SeenPlay = ~0ull;
		};
	}

	std::unique_ptr<EditorShell> CreateEditorShell() { return std::make_unique<Shell>(); }
}
