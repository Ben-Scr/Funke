#include "BuildWindow.hpp"

#include "EditorIcons.hpp"
#include "Preferences.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Build/GameBuilder.hpp"
#include "Core/Log.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/MouseButton.hpp"
#include "Core/KeyCodes.hpp"
#include "Core/Window.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Core/Platform.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Editor/BuildProfileEdits.hpp"
#include "Editor/BuildSceneList.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Editor/LogSource.hpp"
#include "Editor/PlatformBuilder.hpp"
#include "Gui/UIWindow.hpp"
#include "Project/BuildPlatformSupport.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"
#include "Utils/StringHelper.hpp"

#include <FunkeUI.hpp>
#include <WidgetTree.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_video.h>

#ifdef FNK_PLATFORM_WINDOWS
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke::UIEditor::BuildWindows {
	using UI::Key;
	using UIKind = UI::Kind;
	using UI::Widget;
	using UI::WidgetTree;
	namespace Kit = UI::Kit;

	namespace {
		// Keys every window shares; each window is a document of its own, so the body ranges may overlap across windows.
		constexpr Key k_Root = 1, k_Main = 2, k_Overlay = 3, k_TitleBar = 10, k_TitleLead = 11, k_TitleIcon = 12, k_TitleText = 13,
			k_TitleFill = 14, k_Close = 15, k_CloseIcon = 16, k_Body = 20, k_Backdrop = 100;
		// The modal dialog: panel, title, message, field, error, button row and buttons from k_DialogButton.
		constexpr Key k_Dialog = 200, k_DialogTitle = 201, k_DialogMessage = 202, k_DialogDetail = 203, k_DialogField = 204,
			k_DialogError = 205, k_DialogButtons = 206, k_DialogFill = 207, k_DialogButton = 210;
		constexpr Key k_MenuFirst = Key(1) << 24;
		constexpr float k_TitleBarHeight = 34, k_RowHeight = 28, k_FieldHeight = 24, k_Font = 14, k_LabelWidth = 128;

		// Six dots, the editor's drag grip.
		constexpr Kit::Icon k_GripIcon{ "M0 0M24 24M9 6V6.01M15 6V6.01M9 12V12.01M15 12V12.01M9 18V18.01M15 18V18.01" };

		Host s_Host;
		Kit::Palette s_Palette = Kit::Palette::FunkeEditorDark();
		float s_Scale = 1;

		// The Configuration choices in the editor's order; the enum's values differ (Development is 0).
		constexpr FunkeProject::BuildProfile k_Configurations[] = {
			FunkeProject::BuildProfile::Debug, FunkeProject::BuildProfile::Development, FunkeProject::BuildProfile::Release };
		int ConfigurationIndex(FunkeProject::BuildProfile configuration) {
			for (int i = 0; i < 3; ++i) if (k_Configurations[i] == configuration) return i;
			return 1;
		}

		std::string Lower(std::string_view text) {
			std::string out(text);
			std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
			return out;
		}
		bool SameName(std::string_view a, std::string_view b) {
#ifdef _WIN32
			return Lower(a) == Lower(b);
#else
			return a == b;
#endif
		}

		Color ToColor(uint32_t c) {
			return Color(float(c >> 24 & 255) / 255.f, float(c >> 16 & 255) / 255.f, float(c >> 8 & 255) / 255.f, float(c & 255) / 255.f);
		}

		using EditorIcons::PlatformIcon;

		std::vector<std::string> SplitLines(std::string_view text) {
			std::vector<std::string> out;
			size_t at = 0;
			while (at <= text.size()) {
				const size_t end = std::min(text.find('\n', at), text.size());
				out.emplace_back(text.substr(at, end - at));
				at = end + 1;
			}
			return out;
		}

		// Builds/<Platform> follows the target platform; a folder the user named themselves is left alone (as the editor).
		std::string PlatformOutputDirectory(const std::string& current, const std::string& projectRoot, BuildPlatform platform) {
			const char* platformFolder = FunkeBuildProfile::PlatformToString(platform);
			if (current.empty()) return Path::Combine(projectRoot, "Builds", platformFolder);
			std::filesystem::path path = Path::FromUtf8(current);
			if (!path.has_filename()) path = path.parent_path();
			const std::string leaf = Path::ToUtf8(path.filename());
			for (BuildPlatform candidate : FunkeBuildProfile::AllPlatforms()) {
				if (Lower(leaf) != Lower(FunkeBuildProfile::PlatformToString(candidate))) continue;
				if (candidate == platform) return current;
				return Path::ToUtf8(path.parent_path() / platformFolder);
			}
			return current;
		}

		std::string FirstEnabledScene(const std::vector<FunkeProject::BuildSceneEntry>& list) {
			for (const auto& entry : list) if (entry.Enabled) return entry.Name;
			return {};
		}

		void SeedMissingProfiles(const FunkeProject& project) {
			// An existing empty folder can mean the user deliberately removed every profile.
			const std::string dir = project.GetBuildProfilesDirectory();
			std::error_code ec;
			if (!dir.empty() && !std::filesystem::exists(Path::FromUtf8(dir), ec) && !ec)
				FunkeBuildProfile::WriteDefaultProfiles(dir);
		}

		std::vector<FunkeBuildProfile> LoadDiskProfiles(const FunkeProject& project, bool recordStamps = false) {
			std::vector<FunkeBuildProfile> profiles;
			const std::string dir = project.GetBuildProfilesDirectory();
			std::error_code ec;
			if (dir.empty() || !std::filesystem::exists(Path::FromUtf8(dir), ec)) return profiles;
			const std::string ext(FunkeBuildProfile::FileExtension);
			for (const auto& entry : std::filesystem::directory_iterator(Path::FromUtf8(dir), std::filesystem::directory_options::skip_permission_denied, ec)) {
				if (ec) { ec.clear(); continue; }
				if (!entry.is_regular_file(ec) || ec || Path::ToUtf8(entry.path().extension()) != ext) { ec.clear(); continue; }
				// Before the read: an edit landing mid-read still counts as a change afterwards.
				if (recordStamps) KnownFileStamps::Record(Path::ToUtf8(entry.path()));
				profiles.push_back(FunkeBuildProfile::Load(Path::ToUtf8(entry.path())));
				profiles.back().Name = Path::ToUtf8(entry.path().stem());
			}
			std::sort(profiles.begin(), profiles.end(), [](const FunkeBuildProfile& a, const FunkeBuildProfile& b) { return a.Name < b.Name; });
			return profiles;
		}

		// Names and write times of the .build files, to notice edits made elsewhere (the other window, a text editor).
		std::string ProfilesSignature(const FunkeProject& project) {
			std::string signature;
			const std::string dir = project.GetBuildProfilesDirectory();
			std::error_code ec;
			if (dir.empty() || !std::filesystem::exists(Path::FromUtf8(dir), ec)) return signature;
			for (const auto& entry : std::filesystem::directory_iterator(Path::FromUtf8(dir), std::filesystem::directory_options::skip_permission_denied, ec)) {
				if (ec) { ec.clear(); continue; }
				if (Path::ToUtf8(entry.path().extension()) != FunkeBuildProfile::FileExtension) continue;
				signature += Path::ToUtf8(entry.path().filename());
				signature += std::to_string(static_cast<long long>(entry.last_write_time(ec).time_since_epoch().count()));
				signature += ';';
			}
			return signature;
		}

		// ---- the build job: one at a time, outliving the window ----

		using LogEntry = Log::Entry;

		struct BuildJob {
			std::future<void> Future;
			mutable std::mutex Mutex;
			float Progress = 0;
			std::string Stage;
			std::vector<LogEntry> Lines;
			uint64_t Revision = 0;
			std::atomic<bool> Running{ false };
			bool Finished = false, Succeeded = false, Play = false, CommandLine = false;
			std::string OutputDirectory, ExecutablePath, WebEntry, WebScript, PlayUrl, LaunchError;
			PlatformBuilder::WebPreview Preview;
			EventId Subscription{};
			bool Subscribed = false;
			std::chrono::steady_clock::time_point Start;
			double Seconds = 0;

			void Report(float progress, std::string_view stage) {
				std::lock_guard lock(Mutex);
				Progress = std::clamp(progress, 0.f, 1.f);
				Stage.assign(stage);
				++Revision;
			}
			void Push(const LogEntry& entry) {
				std::lock_guard lock(Mutex);
				Lines.push_back(entry);
				if (Lines.size() > 3000) Lines.erase(Lines.begin(), Lines.begin() + 500);
				++Revision;
			}
			uint64_t GetRevision() const { std::lock_guard lock(Mutex); return Revision; }
		};
		BuildJob s_Job;
		// The output folder of the Build window, kept for the session like the editor's buffer.
		std::string s_OutputDirectory;

		void Unsubscribe() {
			if (!s_Job.Subscribed) return;
			Log::OnLog.Remove(s_Job.Subscription);
			s_Job.Subscribed = false;
		}

		void QueueBuild(GameBuilder::Request request, bool play, bool commandLine);

		// Saves what the build reads, prepares the request on this thread and runs GameBuilder::Build on a worker.
		bool StartBuild(bool play, std::string& error) {
			if (s_Job.Running) { error = "A build is already running."; return false; }
			FunkeProject* project = ProjectManager::GetCurrentProject();
			if (!project) { error = "No project loaded."; return false; }
			if (s_Host.IsPlaying && s_Host.IsPlaying()) { error = "Exit play mode to build."; return false; }
			if (s_Host.SaveBeforeBuild && !s_Host.SaveBeforeBuild(error)) {
				if (error.empty()) error = "The scene could not be saved before building.";
				return false;
			}
			if (s_Host.OpenSceneName) {
				const std::string open = s_Host.OpenSceneName();
				if (!open.empty()) project->LastOpenedScene = open;
			}
			GameBuilder::Request request;
			if (!GameBuilder::Prepare(*project, request, error)) return false;
			if (!project->Save()) { error = "Failed to save project.json before building."; return false; }
			if (s_OutputDirectory.empty()) s_OutputDirectory = GameBuilder::DefaultOutputDirectory(*project, project->ActiveBuildProfileName);
			request.OutputDirectory = s_OutputDirectory;
			QueueBuild(std::move(request), play, false);
			return true;
		}

		void FinishBuild();

		// SDL keeps processing events while a minimized window suspends layer updates.
		// Complete batch jobs on that same main thread, including worker exceptions.
		struct BatchCompletion {
			bool Enabled;
			~BatchCompletion() {
				if (Enabled) SDL_RunOnMainThread([](void*) {
					if (s_Job.CommandLine && s_Job.Running && s_Job.Future.valid()) FinishBuild();
				}, nullptr, false);
			}
		};

		void QueueBuild(GameBuilder::Request request, bool play, bool commandLine) {
			// Project generation can touch watched files while the export compiler owns the same outputs.
			ScriptSystem::SetAutoRecompileEnabled(false);
			s_Job.CommandLine = commandLine;
			{
				std::lock_guard lock(s_Job.Mutex);
				s_Job.Lines.clear();
				s_Job.Progress = 0;
				s_Job.Stage = "Starting build";
				s_Job.Finished = false;
				s_Job.Succeeded = false;
				s_Job.Play = play;
				s_Job.ExecutablePath.clear();
				s_Job.WebEntry.clear();
				s_Job.PlayUrl.clear();
				s_Job.LaunchError.clear();
				++s_Job.Revision;
			}
			// The build logs from its worker thread and from the processes it runs; the window shows those lines.
			Unsubscribe();
			s_Job.Subscription = Log::OnLog.Add([](const Log::Entry& entry) {
				// The shell's own lines and console echoes (test hooks) are not the build's.
				if (entry.Message.find("[UIEditor]") != std::string::npos || entry.Message.find("[DevConsole]") != std::string::npos) return;
				s_Job.Push(entry);
			});
			s_Job.Subscribed = true;
			s_Job.Start = std::chrono::steady_clock::now();
			s_Job.Running = true;
			FNK_CORE_INFO_TAG("UIEditor", "{} started: profile '{}', output '{}'", play ? "Build and Play" : "Build",
				request.Project.ActiveBuildProfileName, request.OutputDirectory);
			s_Job.Future = std::async(std::launch::async, [request = std::move(request), play, commandLine]() mutable {
				BatchCompletion completion{ commandLine };
				const GameBuilder::Result result = GameBuilder::Build(std::move(request),
					[](float progress, std::string_view stage) { s_Job.Report(progress, stage); });
				std::string webError;
				PlatformBuilder::WebPreview preview;
				if (result.Succeeded && play && !result.WebEntryPath.empty()) {
					s_Job.Report(1, "Starting Web preview");
					preview = PlatformBuilder::StartWebPreview(Path::FromUtf8(result.WebPreviewScript), Path::FromUtf8(result.WebEntryPath), s_Job.Preview);
					webError = preview.Error;
				}
				std::lock_guard lock(s_Job.Mutex);
				s_Job.OutputDirectory = result.OutputDirectory;
				s_Job.ExecutablePath = result.ExecutablePath;
				s_Job.WebEntry = result.WebEntryPath;
				s_Job.Succeeded = result.Succeeded;
				if (!result.Stage.empty()) s_Job.Stage = result.Stage;
				if (!webError.empty()) s_Job.LaunchError = webError;
				else if (!preview.Url.empty()) { s_Job.Preview = preview; s_Job.PlayUrl = preview.Url; }
				s_Job.Progress = 1;
				++s_Job.Revision;
			});
		}

		// On the UI thread once the worker is done: launch the game for Build and Play, else show the folder.
		void FinishBuild() {
			try { s_Job.Future.get(); }
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("UIEditor", "The build worker failed: {}", e.what());
				std::lock_guard lock(s_Job.Mutex);
				s_Job.Succeeded = false;
				s_Job.Stage = "Build worker crashed";
			}
			catch (...) {
				std::lock_guard lock(s_Job.Mutex);
				s_Job.Succeeded = false;
				s_Job.Stage = "Build worker crashed";
			}
			Unsubscribe();
			s_Job.Running = false;
			s_Job.Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_Job.Start).count();
			std::lock_guard lock(s_Job.Mutex);
			s_Job.Finished = true;
			++s_Job.Revision;
			FNK_CORE_INFO_TAG("UIEditor", "Build {} after {:.1f} s: {}", s_Job.Succeeded ? "succeeded" : "failed", s_Job.Seconds, s_Job.Stage);
			if (s_Job.CommandLine) {
				// Build scripts look for these exact lines.
				if (s_Job.Succeeded) FNK_CORE_INFO_TAG("Build", "Command-line build succeeded: {}", s_Job.ExecutablePath);
				else FNK_CORE_ERROR_TAG("Build", "Command-line build failed (see errors above)");
				Application::SetExitCode(s_Job.Succeeded ? 0 : 1);
				Application::Quit();
				return;
			}
			if (!s_Job.Succeeded) return;
			// An automated run (tests, agents) never opens Explorer or a browser; a launched game stays behind other windows.
			const bool automated = RunAutomation::IsAutomatedRun();
			if (!s_Job.Play) {
				if (!automated && !s_Job.OutputDirectory.empty()) Platform::OpenPath(Path::FromUtf8(s_Job.OutputDirectory));
				return;
			}
			if (!s_Job.LaunchError.empty()) return;
			if (!s_Job.PlayUrl.empty()) {
				if (automated) { FNK_CORE_INFO_TAG("UIEditor", "Web preview running at {}", s_Job.PlayUrl); return; }
				if (!Platform::OpenUrl(s_Job.PlayUrl)) s_Job.LaunchError = "Could not open the browser. Open " + s_Job.PlayUrl;
				return;
			}
			const std::filesystem::path exe = Path::FromUtf8(s_Job.ExecutablePath);
			std::error_code ec;
			if (s_Job.ExecutablePath.empty() || !std::filesystem::exists(exe, ec)) {
				s_Job.LaunchError = "The built executable was not found.";
				return;
			}
			const std::filesystem::path canonical = std::filesystem::canonical(exe, ec);
			std::vector<std::string> command{ Path::ToUtf8(ec ? exe : canonical) };
			if (RunAutomation::IsBackground()) command.push_back("--background");
			// A game started by an automated run quits by itself, so the run leaves nothing open.
			if (automated) command.push_back("--quit-at=6s");
			if (Process::LaunchDetached(command, (ec ? exe : canonical).parent_path()))
				FNK_CORE_INFO_TAG("UIEditor", "Launched the built game: {}", command.front());
			else
				s_Job.LaunchError = "Could not start " + command.front();
		}

		void PollBuild() {
			if (s_Job.Running && s_Job.Future.valid() && s_Job.Future.wait_for(std::chrono::seconds(0)) == std::future_status::ready) FinishBuild();
		}

		// ---- the window frame shared by both windows ----

		class ToolWindow {
		public:
			explicit ToolWindow(const char* title) : m_Title(title), m_Menu(k_MenuFirst) {}
			virtual ~ToolWindow() { CloseWindow(); }

			const char* Title() const { return m_Title; }
			bool IsOpen() const { return m_Document != nullptr; }
			UIWindow* Native() const { return m_Document ? UI::GetWindow(*m_Document) : nullptr; }

			bool OpenWindow(const Kit::Palette& palette, float scale, int width, int height) {
				if (m_Document) {
					if (UIWindow* window = Native(); window && !RunAutomation::IsBackground()) window->Focus();
					return true;
				}
				if (!ProjectManager::GetCurrentProject()) return false;
				UI::WindowOptions options;
				options.Title = m_Title;
				options.Width = width;
				options.Height = height;
				options.MinWidth = 640;
				options.MinHeight = 420;
				options.CustomTitleBar = true;
				options.TitleBarHeight = k_TitleBarHeight;
				options.Background = palette.Background;
				m_Document = UI::OpenWindow(options);
				if (!m_Document) return false;
				m_Menu.Changed = [this] { m_Dirty = true; };
				ApplyStyle(palette, scale);
				OnOpen();
				Rebuild();
				FNK_CORE_INFO_TAG("UIEditor", "Opened the {} window", m_Title);
				return true;
			}

			void CloseWindow() {
				if (!m_Document) return;
				OnClose();
				UI::CloseWindow(*m_Document);
				m_Document = nullptr;
				m_Script.clear();
				m_Dialog.reset();
				FNK_CORE_INFO_TAG("UIEditor", "Closed the {} window", m_Title);
			}

			void Update(float dt, const Kit::Palette& palette, float scale) {
				if (!m_Document) return;
				UIWindow* window = Native();
				if (!window) { m_Document = nullptr; return; }
				if (window->TakeCloseRequest()) { CloseWindow(); return; }
				if (palette.ToTheme() != m_Theme || palette.Background != m_Palette.Background || palette.Popup != m_Palette.Popup
					|| palette.Shadow != m_Palette.Shadow || palette.Glass != m_Palette.Glass || scale != m_Scale)
					ApplyStyle(palette, scale);
				m_Clock += dt;
				RunScript(*window);
				Kit::ReadEngineKeys(m_Keys, *m_Document);
				if (m_Dialog) {
					if (m_Keys.WasPressed(Kit::KeyCode::Enter) || m_Keys.WasPressed(Kit::KeyCode::KpEnter)) RunDialog(0);
					else if (m_Keys.WasPressed(Kit::KeyCode::Escape)) RunDialog(int(m_Dialog->Buttons.size()) - 1);
				} else m_Menu.HandleKeys(*m_Document, m_Keys);
				std::array<UI::Event, 64> events;
				while (m_Document) {
					const size_t count = m_Document->Poll(events);
					for (size_t i = 0; i < count && m_Document; ++i) Dispatch(events[i]);
					if (!m_Document || count < events.size()) break;
				}
				if (!m_Document) return;
				m_Menu.Update(*m_Document, dt);
				// Either build window can change the active profile without modifying a .build file.
				if (const auto* project = ProjectManager::GetCurrentProject(); project && m_ShownProfile != project->ActiveBuildProfileName) {
					m_Menu.Close();
					m_Dirty = true;
				}
				OnUpdate(dt);
				if (m_Dirty || m_FontId != Preferences::Get().EditorFontAssetId) Rebuild();
			}

			// ---- automation ----

			bool PartCenter(std::string_view part, float& x, float& y) const {
				const auto it = m_Parts.find(std::string(part));
				UI::Rect bounds;
				if (it == m_Parts.end() || !m_Document->GetBounds(it->second, bounds)) return false;
				const float scale = UI::GetScale(*m_Document);
				x = (bounds.X + bounds.Width * .5f) * scale;
				y = (bounds.Y + bounds.Height * .5f) * scale;
				return true;
			}

			// A click as the OS sends it: move there, press, release, a frame apart. Right clicks open context menus.
			bool QueueClick(std::string_view part, bool right = false) {
				float x, y;
				if (!PartCenter(part, x, y)) return false;
				m_Script.push_back({ x, y, 0 });
				m_Script.push_back({ x, y, right ? 3 : 1 });
				m_Script.push_back({ x, y, right ? 4 : 2 });
				return true;
			}

			// A press on one part, moves a frame apart towards another, and the release there (or later, with Release).
			bool QueueDrag(std::string_view from, std::string_view to, float overshoot = 0, bool release = true) {
				float x0, y0, x1, y1;
				if (!PartCenter(from, x0, y0) || !PartCenter(to, x1, y1)) return false;
				y1 += overshoot * UI::GetScale(*m_Document);
				m_Script.push_back({ x0, y0, 0 });
				m_Script.push_back({ x0, y0, 1 });
				constexpr int k_Steps = 14;
				for (int i = 1; i <= k_Steps; ++i) m_Script.push_back({ x0 + (x1 - x0) * float(i) / k_Steps, y0 + (y1 - y0) * float(i) / k_Steps, 0 });
				m_Script.push_back({ x1, y1, 0 });
				if (release) m_Script.push_back({ x1, y1, 2 });
				m_HoldX = x1;
				m_HoldY = y1;
				return true;
			}
			// Ends a drag queued without its release.
			void QueueRelease() { m_Script.push_back({ m_HoldX, m_HoldY, 2 }); }

			std::string DescribeParts() const {
				std::string out;
				const Vec2Int size = Native() ? Native()->GetPixelSize() : Vec2Int{ 1, 1 };
				for (const auto& [name, key] : m_Parts) {
					float x, y;
					if (!PartCenter(name, x, y)) continue;
					char line[256];
					std::snprintf(line, sizeof line, "part %s %.4f %.4f\n", name.c_str(), x / float(size.x), y / float(size.y));
					out += line;
				}
				return out;
			}

			// Text as the OS sends what the keyboard typed into this window (for the focused field).
			bool Type(std::string_view text) {
				UIWindow* window = Native();
				if (!window) return false;
				// SDL keeps the pointer until the event is polled.
				static std::vector<std::unique_ptr<std::string>> s_Typed;
				if (s_Typed.size() > 16) s_Typed.erase(s_Typed.begin());
				s_Typed.push_back(std::make_unique<std::string>(text));
				SDL_Event event{};
				event.type = SDL_EVENT_TEXT_INPUT;
				event.text.windowID = SDL_GetWindowID(window->GetNativeWindow());
				event.text.text = s_Typed.back()->c_str();
				return SDL_PushEvent(&event);
			}

			bool Capture(const std::string& path) {
				UIWindow* window = Native();
				if (!window) return false;
				window->RequestCapture(path);
				return true;
			}

			bool PressDialog(int button) {
				if (!m_Dialog) return false;
				RunDialog(button);
				return true;
			}
			bool SetDialogText(std::string_view text) {
				if (!m_Dialog || !m_Dialog->Field) return false;
				m_Dialog->Text = text;
				m_Document->SetText(k_DialogField, text);
				m_Dirty = true;
				return true;
			}
			// Runs an entry of the open context menu as a click on it would.
			bool ChooseMenu(int index) {
				if (!m_Menu.IsOpen() || index < 0 || index >= int(m_Menu.Items.size())) return false;
				Kit::MenuItem item = m_Menu.Items[size_t(index)];
				if (!item.Enabled || item.Separator) return false;
				m_Menu.Close();
				if (item.Invoked) item.Invoked();
				m_Dirty = true;
				return true;
			}
			std::string MenuText() const {
				std::string out;
				for (const Kit::MenuItem& item : m_Menu.Items)
					out += item.Separator ? std::string("---\n") : item.Text + (item.Enabled ? "" : " (disabled)") + "\n";
				return out;
			}
			bool DialogOpen() const { return m_Dialog.has_value(); }

		protected:
			struct Dialog {
				std::string Title, Message, Detail, Text, Hint, Error;
				bool Field = false;
				std::vector<std::string> Buttons;
				// The pressed button (the last is cancel) and the field's text; true closes the dialog.
				std::function<bool(int, const std::string&)> Done;
			};

			virtual void OnOpen() {}
			virtual void OnClose() {}
			virtual void OnUpdate(float) {}
			virtual void OnEvent(const UI::Event&) {}
			virtual void BuildBody(Key parent) = 0;
			virtual void AfterSubmit() {}

			void Part(std::string name, Key key) { m_Parts[std::move(name)] = key; }

			void ShowDialog(Dialog dialog) {
				m_Dialog = std::move(dialog);
				m_FocusDialog = m_Dialog->Field;
				m_Menu.Close();
				m_Dirty = true;
			}

			void OpenMenu(std::vector<Kit::MenuItem> items, float x, float y) {
				m_Menu.Items = std::move(items);
				m_Menu.Open(x, y);
				m_Dirty = true;
			}

			// ---- widget helpers in the editor's look ----

			void AddText(Key id, Key parent, std::string_view text, uint32_t color, float size = k_Font, float width = -1, uint32_t style = 0) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Text };
				w.Width = width;
				w.Height = -1;
				w.AlignY = .5f;
				w.FontSize = size;
				w.Foreground = color;
				w.Style = style;
				w.Align = UI::TextAlign::Left;
				w.Overflow = UI::TextOverflow::Ellipsis;
				m_Tree.Add(w, text);
			}
			void AddWrapped(Key id, Key parent, std::string_view text, uint32_t color, float size = 13.5f) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Text };
				w.Height = -1;
				w.FontSize = size;
				w.Foreground = color;
				w.Align = UI::TextAlign::Left;
				w.Overflow = UI::TextOverflow::Wrap;
				m_Tree.Add(w, text);
			}
			void AddButton(Key id, Key parent, std::string_view text, bool primary = false, bool enabled = true, float width = -1,
				std::string_view tooltip = {}) {
				const Kit::Palette& p = m_Palette;
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Button };
				w.Width = width;
				w.Height = k_FieldHeight + 2;
				w.Padding = 10;
				w.FontSize = k_Font;
				w.Radius = 4;
				w.AlignY = .5f;
				w.BorderWidth = -1;
				w.Background = primary ? p.Accent : p.Surface;
				w.Foreground = primary ? p.OnAccent : p.Text;
				if (!enabled) w.Options |= UI::Disabled;
				m_Tree.Add(w, text, text, tooltip);
				Part("button:" + std::string(text), id);
			}
			void AddIconButton(Key id, Key parent, Kit::Icon icon, std::string_view tooltip, bool enabled = true) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Button };
				w.Width = w.Height = 26;
				w.Padding = 0;
				w.Radius = 4;
				w.BorderWidth = -1;
				w.AlignY = .5f;
				w.Background = 0x00000001;
				if (!enabled) w.Options |= UI::Disabled;
				m_Tree.Add(w, {}, tooltip, tooltip);
				Widget box{ .Id = id + 1, .Parent = id, .Type = UIKind::Stack };
				box.Width = box.Height = 16;
				box.AlignX = box.AlignY = .5f;
				box.Options = UI::ExcludeSemantics;
				m_Tree.Add(box);
				Kit::AddIcon(m_Tree, id + 2, id + 1, icon, 16, enabled ? m_Palette.Text : Kit::Fade(m_Palette.MutedText, 0x80), 1.8f);
			}
			void AddLine(Key id, Key parent, bool vertical = false) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Box };
				(vertical ? w.Width : w.Height) = 1;
				w.Background = m_Palette.Line;
				w.Options = UI::ExcludeSemantics;
				m_Tree.Add(w);
			}
			// A plain title: the card under it already draws the group. Uses keys [id, id + 4).
			void AddSectionTitle(Key id, Key parent, std::string_view title) {
				Widget row{ .Id = id, .Parent = parent, .Type = UIKind::Row };
				row.Height = 24;
				row.Gap = 8;
				row.AlignY = .5f;
				m_Tree.Add(row);
				AddText(id + 2, id, title, m_Palette.Text, k_Font, -1, UI::Bold);
			}
			// A framed group of rows, as EditorUI::BeginCard.
			void AddCard(Key id, Key parent, float height = -1) {
				Widget card{ .Id = id, .Parent = parent, .Type = UIKind::Column };
				card.Height = height;
				card.Padding = 8;
				card.Gap = 6;
				card.Radius = 4;
				card.BorderWidth = 1;
				card.BorderColor = m_Palette.Line;
				card.Background = m_Palette.IsGlass() ? Kit::Fade(m_Palette.Panel, 0x20) : 0x00000001u;
				m_Tree.Add(card);
			}
			// A label column and the row's editor area (id + 2, a Row the caller fills). Uses keys [id, id + 3).
			void AddFieldRow(Key id, Key parent, std::string_view label, bool dim = false, float height = k_RowHeight) {
				Widget row{ .Id = id, .Parent = parent, .Type = UIKind::Row };
				row.Height = height;
				row.Gap = 8;
				row.AlignY = .5f;
				m_Tree.Add(row);
				AddText(id + 1, id, label, dim ? Kit::Fade(m_Palette.MutedText, 0x90) : m_Palette.MutedText, k_Font, k_LabelWidth);
				Widget editor{ .Id = id + 2, .Parent = id, .Type = UIKind::Row };
				editor.Gap = 6;
				editor.AlignY = .5f;
				m_Tree.Add(editor);
				Part("row:" + std::string(label), id + 2);
			}
			void AddDropdown(Key id, Key parent, std::string_view choices, int selected, bool enabled = true, std::string_view tooltip = {}) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Dropdown };
				w.Height = k_FieldHeight;
				w.FontSize = k_Font;
				w.Padding = 10;
				w.Radius = 4;
				w.AlignY = .5f;
				w.BorderWidth = -1;
				w.Background = m_Palette.Surface;
				w.Foreground = m_Palette.Text;
				w.Value = float(std::max(0, selected));
				if (!enabled) w.Options |= UI::Disabled;
				m_Tree.Add(w, choices, {}, tooltip);
			}
			void AddField(Key id, Key parent, std::string_view text, std::string_view hint, bool enabled = true) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::TextField };
				w.Height = k_FieldHeight;
				w.FontSize = k_Font;
				w.Padding = 8;
				w.Radius = 4;
				w.AlignY = .5f;
				w.BorderWidth = m_Palette.IsPill() ? -1.f : 1.f;
				w.BorderColor = m_Palette.Line;
				w.MaxLength = 1024;
				w.Background = m_Palette.FieldFill();
				w.Foreground = m_Palette.Text;
				if (!enabled) w.Options |= UI::Disabled;
				m_Tree.Add(w, text, {}, hint);
			}
			void AddSwitch(Key id, Key parent, bool on, bool enabled = true, std::string_view tooltip = {}) {
				Widget w{ .Id = id, .Parent = parent, .Type = UIKind::Toggle };
				w.Width = 34;
				w.Height = 18;
				w.AlignY = .5f;
				w.Value = on ? 1.f : 0.f;
				w.Accent = m_Palette.Accent;
				if (!enabled) w.Options |= UI::Disabled;
				m_Tree.Add(w, {}, {}, tooltip);
			}
			// A small pill with a status tone, as EditorUI::Badge. Uses keys [id, id + 2).
			void AddBadge(Key id, Key parent, std::string_view text, uint32_t tone, std::string_view tooltip = {}) {
				Widget box{ .Id = id, .Parent = parent, .Type = UIKind::Row };
				box.Width = -1;
				box.Height = 20;
				box.Padding = 6;
				box.Radius = 4;
				box.AlignY = .5f;
				box.Background = Kit::Fade(tone, 0x30);
				box.Options = UI::ExcludeSemantics;
				m_Tree.Add(box, {}, {}, tooltip);
				AddText(id + 1, id, text, tone, 13);
			}

			UI::Document* m_Document = nullptr;
			Kit::Palette m_Palette;
			WidgetTree m_Tree;
			Kit::Keys m_Keys;
			bool m_Dirty = true;
			uint64_t m_FontId = 0;
			double m_Clock = 0;

		private:
			struct ScriptStep { float X, Y; int Phase; };

			void ApplyStyle(const Kit::Palette& palette, float scale) {
				m_Palette = palette;
				m_Scale = scale;
				m_Theme = palette.ToTheme();
				m_Document->SetTheme(m_Theme, palette.Popup, palette.Shadow);
				m_Document->SetFlatControls(!palette.IsGlass());
				UI::SetScaling(*m_Document, { UI::ScaleMode::Display, scale });
				m_Menu.Apply(palette);
				if (UIWindow* window = Native()) {
					Color color = ToColor(palette.Background);
					color.a = 1;
					window->SetClearColor(color);
				}
				m_Dirty = true;
			}

			void RunScript(UIWindow& window) {
				if (m_Script.empty()) return;
				const ScriptStep step = m_Script.front();
				m_Script.erase(m_Script.begin());
				// Pushed with this window's id, so they take the same route as the OS's events.
				SDL_Window* sdl = window.GetNativeWindow();
				const float density = std::max(SDL_GetWindowPixelDensity(sdl), 1e-3f);
				SDL_Event event{};
				if (step.Phase == 0) {
					event.type = SDL_EVENT_MOUSE_MOTION;
					event.motion.windowID = SDL_GetWindowID(sdl);
					event.motion.x = step.X / density;
					event.motion.y = step.Y / density;
					event.motion.state = m_ScriptHeld ? SDL_BUTTON_LMASK : 0;
				} else {
					const bool down = step.Phase == 1 || step.Phase == 3;
					event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
					event.button.windowID = SDL_GetWindowID(sdl);
					event.button.button = step.Phase >= 3 ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
					event.button.down = down;
					event.button.clicks = 1;
					event.button.x = step.X / density;
					event.button.y = step.Y / density;
					if (step.Phase <= 2) m_ScriptHeld = down;
				}
				SDL_PushEvent(&event);
			}

			void RunDialog(int button) {
				if (!m_Dialog) return;
				if (button < 0) button = int(m_Dialog->Buttons.size()) - 1;
				Dialog dialog = *m_Dialog;
				const bool close = !dialog.Done || dialog.Done(button, dialog.Text);
				if (close) m_Dialog.reset();
				else if (m_Dialog) m_Dialog->Error = m_DialogError;
				m_Dirty = true;
			}

			void Dispatch(const UI::Event& e) {
				if (e.Id == k_Close) {
					if (e.Type == UI::EventType::Click) CloseWindow();
					return;
				}
				if (m_Dialog) {
					if (e.Id >= k_DialogButton && e.Id < k_DialogButton + 8 && e.Type == UI::EventType::Click) RunDialog(int(e.Id - k_DialogButton));
					else if (e.Id == k_Dialog && e.Type == UI::EventType::Cancel) RunDialog(-1);
					else if (e.Id == k_DialogField) {
						std::string_view text;
						if (e.Type == UI::EventType::Edited && m_Document->GetText(k_DialogField, text)) m_Dialog->Text = text;
						else if (e.Type == UI::EventType::Submitted) RunDialog(0);
					}
					return;
				}
				if (m_Menu.HandleEvent(*m_Document, e)) return;
				OnEvent(e);
			}

			void Rebuild() {
				m_Dirty = false;
				m_Parts.clear();
				if (const auto* project = ProjectManager::GetCurrentProject()) m_ShownProfile = project->ActiveBuildProfileName;
				const Kit::Palette& p = m_Palette;
				const uint32_t chrome = p.IsGlass() ? Kit::Fade(p.Panel, 0x30) : p.Background;
				m_Tree.Clear();
				Widget root{ .Id = k_Root, .Type = UIKind::Stack };
				root.Background = p.Background;
				m_Tree.Add(root);
				if (p.IsGlass()) Kit::AddBackdrop(m_Tree, k_Backdrop, k_Root, p);
				Widget main{ .Id = k_Main, .Parent = k_Root, .Type = UIKind::Column };
				m_Tree.Add(main);

				// Title bar: the logo, the title and the close button. Its plain parts drag the window.
				Widget bar{ .Id = k_TitleBar, .Parent = k_Main, .Type = UIKind::Row };
				bar.Height = k_TitleBarHeight;
				bar.AlignY = .5f;
				bar.Gap = 8;
				bar.Background = chrome;
				m_Tree.Add(bar, {}, m_Title);
				Widget lead{ .Id = k_TitleLead, .Parent = k_TitleBar, .Type = UIKind::Spacer };
				lead.Width = 4;
				m_Tree.Add(lead);
				const Kit::Icon logo = EditorIcons::Get("funke_brand", 18, Kit::Icons::Cube);
				Kit::AddIcon(m_Tree, k_TitleIcon, k_TitleBar, logo, 18, logo.Colored ? 0xffffffffu : p.Text);
				AddText(k_TitleText, k_TitleBar, m_Title, p.Text, 14);
				Widget fill{ .Id = k_TitleFill, .Parent = k_TitleBar, .Type = UIKind::Spacer };
				m_Tree.Add(fill);
				Widget close{ .Id = k_Close, .Parent = k_TitleBar, .Type = UIKind::Button };
				close.Options = UI::TitleBarButton;
				close.Width = 46;
				close.Height = k_TitleBarHeight;
				close.Padding = 0;
				close.Radius = -1;
				close.BorderWidth = -1;
				close.Background = 0x00000001;
				m_Tree.Add(close, {}, "Close", "Close");
				Widget x{ .Id = k_CloseIcon, .Parent = k_Close, .Type = UIKind::Path };
				x.Width = x.Height = 12;
				x.AlignX = x.AlignY = .5f;
				x.Fit = UI::ImageFit::Contain;
				x.BorderWidth = 1.6f;
				x.BorderColor = p.Text;
				x.Options = UI::ExcludeSemantics;
				m_Tree.Add(x, "M0 0M12 12M1 1L11 11M11 1L1 11");
				Part("close", k_Close);

				Widget body{ .Id = k_Body, .Parent = k_Main, .Type = UIKind::Column };
				body.Padding = 12;
				body.Gap = 8;
				body.Background = p.Panel;
				if (p.IsGlass()) { body.BackdropBlur = p.Glass; body.Refraction = p.GlassRefraction * .5f; }
				m_Tree.Add(body);
				BuildBody(k_Body);

				if (m_Menu.IsOpen() || m_Dialog) {
					Widget overlay{ .Id = k_Overlay, .Parent = k_Root, .Type = UIKind::Stack };
					m_Tree.Add(overlay);
					if (m_Dialog) BuildDialog();
					else {
						m_Menu.BuildPopup(m_Tree, k_Overlay);
						for (int i = 0; i < int(m_Menu.Items.size()); ++i)
							if (!m_Menu.Items[i].Separator) Part("menu:" + m_Menu.Items[i].Text, m_Menu.EntryKey(0, i));
					}
				}
				Kit::Liquefy(m_Tree, p);
				m_FontId = Preferences::Get().EditorFontAssetId;
				Preferences::ApplyEditorFont(m_Tree);
				if (!m_Tree.Submit(*m_Document)) FNK_CORE_WARN_TAG("UIEditor", "The {} tree was refused by Funke.UI", m_Title);
				if (m_FocusDialog && m_Dialog) {
					m_Document->SetFocus(k_DialogField);
					m_FocusDialog = false;
				}
				AfterSubmit();
			}

			void BuildDialog() {
				const Kit::Palette& p = m_Palette;
				const Dialog& d = *m_Dialog;
				Widget panel{ .Id = k_Dialog, .Parent = k_Overlay, .Type = UIKind::Column };
				panel.Width = 400;
				panel.Height = -1;
				panel.AlignX = .5f;
				panel.AlignY = .38f;
				panel.Padding = 16;
				panel.Gap = 10;
				panel.Radius = 4;
				panel.BorderWidth = 1;
				panel.BorderColor = p.Border;
				panel.Background = p.Popup;
				panel.ShadowColor = p.Shadow;
				panel.ShadowBlur = 24;
				panel.ShadowY = 6;
				panel.Options = UI::Modal;
				m_Tree.Add(panel, {}, d.Title);
				AddText(k_DialogTitle, k_Dialog, d.Title, p.Text, 15.5f, -1, UI::Bold);
				if (!d.Message.empty()) AddWrapped(k_DialogMessage, k_Dialog, d.Message, p.Text);
				if (!d.Detail.empty()) AddWrapped(k_DialogDetail, k_Dialog, d.Detail, p.MutedText, 13);
				if (d.Field) { AddField(k_DialogField, k_Dialog, d.Text, d.Hint); Part("dialog:field", k_DialogField); }
				if (!d.Error.empty()) AddWrapped(k_DialogError, k_Dialog, d.Error, p.Error, 13);
				Widget buttons{ .Id = k_DialogButtons, .Parent = k_Dialog, .Type = UIKind::Row };
				buttons.Height = k_FieldHeight + 4;
				buttons.Gap = 8;
				m_Tree.Add(buttons);
				Widget fill{ .Id = k_DialogFill, .Parent = k_DialogButtons, .Type = UIKind::Spacer };
				m_Tree.Add(fill);
				for (size_t i = 0; i < d.Buttons.size() && i < 8; ++i) {
					AddButton(k_DialogButton + i, k_DialogButtons, d.Buttons[i], i == 0, true, 86);
					Part("dialog:" + std::to_string(i), k_DialogButton + i);
				}
			}

		protected:
			// Set by a Dialog::Done that refuses to close, shown in the dialog.
			std::string m_DialogError;

		private:
			const char* m_Title;
			std::string m_ShownProfile;
			Kit::ContextMenu m_Menu;
			UI::Theme m_Theme;
			float m_Scale = 1;
			std::vector<ScriptStep> m_Script;
			bool m_ScriptHeld = false, m_FocusDialog = false;
			float m_HoldX = 0, m_HoldY = 0;
			std::optional<Dialog> m_Dialog;
			std::map<std::string, Key> m_Parts;
		};

		// ---- Build ----

		class BuildWindow final : public ToolWindow {
		public:
			BuildWindow() : ToolWindow("Build") {}

			// The Build window's test hooks: true when the verb was one of its own.
			bool Command(std::string_view verb, std::string_view rest, std::string& result) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) { result = "no project"; return true; }
				if (verb == "run" || verb == "play") {
					std::string error;
					result = StartBuild(verb == "play", error) ? "started" : "not started: " + error;
					m_Dirty = true;
				}
				else if (verb == "status") result = StatusLine();
				else if (verb == "scenes") {
					for (const auto& entry : project->BuildSceneList) result += entry.Name + (entry.Enabled ? " on" : " off") + (entry.Name == project->StartupScene ? " startup" : "") + "\n";
				}
				else if (verb == "scene.enable") {
					const size_t space = rest.rfind(' ');
					const std::string name(rest.substr(0, space));
					const bool on = space != std::string_view::npos && rest.substr(space + 1) != "0" && rest.substr(space + 1) != "off";
					result = SetEnabled(name, on) ? "ok" : "no scene " + name;
				}
				else if (verb == "scene.startup") result = SetStartup(std::string(rest)) ? "ok" : "no scene";
				else if (verb == "scene.drop") result = std::to_string(AddScenes({ std::string(rest) }));
				else if (verb == "scene.addopen") result = AddOpenScene() ? "ok" : "not added";
				else if (verb == "scene.menu") {
					const int index = std::atoi(std::string(rest).c_str());
					result = index >= 0 && index < int(project->BuildSceneList.size()) ? (OpenSceneMenu(project->BuildSceneList[size_t(index)].Name, 200, 200), "open") : "no row";
				}
				// A real pointer drag of a row onto another row's place (window events), for the live reorder.
				else if (verb == "drag") {
					const size_t space = rest.find(' ');
					const std::string from(rest.substr(0, space)), to(space == std::string_view::npos ? std::string_view() : rest.substr(space + 1));
					result = QueueDrag("scene:" + from, "scene:" + to, 6, true) ? "queued" : "no rows";
				}
				// The same drag held before the release, to look at the floating row; "build.release" drops it.
				else if (verb == "drag.hold") {
					const size_t space = rest.find(' ');
					const std::string from(rest.substr(0, space)), to(space == std::string_view::npos ? std::string_view() : rest.substr(space + 1));
					result = QueueDrag("scene:" + from, "scene:" + to, 6, false) ? "queued" : "no rows";
				}
				else if (verb == "release") { QueueRelease(); result = "queued"; }
				else if (verb == "define.add") { m_DefineEntry = rest; result = AddDefine() ? "ok" : "refused"; }
				else if (verb == "define.remove") result = RemoveDefine(std::string(rest)) ? "ok" : "no define";
				else if (verb == "set") {
					const size_t equals = rest.find('=');
					if (equals == std::string_view::npos) { result = "usage: build.set <Label>=<value>"; return true; }
					result = Set(rest.substr(0, equals), rest.substr(equals + 1)) ? "ok" : "no row";
				}
				else return false;
				m_Dirty = true;
				return true;
			}

		protected:
			void OnOpen() override {
				m_ProfilesClock = 99;
				m_SceneVersion = ~0ull;
				Refresh(true);
			}

			void OnUpdate(float dt) override {
				m_ProfilesClock += dt;
				if (m_ProfilesClock > 1) Refresh(false);
				TrackAssetDrag();
				const uint64_t revision = s_Job.GetRevision();
				const bool running = s_Job.Running;
				if (revision != m_JobRevision || running != m_WasRunning) {
					m_ScrollLog = revision != m_JobRevision;
					m_JobRevision = revision;
					m_WasRunning = running;
					m_Dirty = true;
				}
			}

			void AfterSubmit() override {
				if (m_ScrollLog) { m_Document->SetScroll(k_LogScroll, 1e9f); m_ScrollLog = false; }
			}

			void OnEvent(const UI::Event& e) override {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				using UI::EventType;
				if (e.Id >= k_LogFirst && e.Id - k_LogFirst < m_LogLines.size()) {
					const auto& line = m_LogLines[size_t(e.Id - k_LogFirst)];
					if (e.Type == EventType::ContextMenu || e.Type == EventType::PointerDown) {
						const bool menu = e.Type == EventType::ContextMenu;
						const bool twice = m_LastLogRow == e.Id && m_Clock - m_LastLogTime < .4;
						m_LastLogRow = menu || twice ? 0 : e.Id;
						m_LastLogTime = m_Clock;
						if (!menu && !twice) return;
						const auto source = LogSource::Resolve(line.Message, line.SourceFile, line.SourceLine,
							line.Level >= Log::Level::Warn || line.Message.starts_with("[ScriptCompiler]"));
						if (!menu && source) ExternalEditor::OpenFile(source->FilePath, source->Line);
						else {
							Kit::MenuItem open("Open Source File", [source] {
								if (source) ExternalEditor::OpenFile(source->FilePath, source->Line);
							});
							open.Enabled = source.has_value();
							OpenMenu({ std::move(open) }, e.X, e.Y);
						}
					}
					return;
				}
				// Scene rows.
				if (e.Id >= k_SceneFirst && e.Id < k_SceneFirst + 16 * 65536) {
					const uint32_t stable = uint32_t((e.Id - k_SceneFirst) / 16);
					const Key part = (e.Id - k_SceneFirst) % 16;
					const std::string name = NameOf(stable);
					if (name.empty()) return;
					if (e.Type == EventType::ContextMenu) { OpenSceneMenu(name, e.X, e.Y); return; }
					if (part == 4 && e.Type == EventType::Change) { SetEnabled(name, e.Value >= .5f); return; }
					if (part == 0) HandleRowPointer(e, name);
					return;
				}
				switch (e.Id) {
				case k_AddOpen: if (e.Type == EventType::Click) AddOpenScene(); return;
				case k_ProfileButton:
					if (e.Type == EventType::Click) OpenProfileMenu();
					return;
				case k_Manage: if (e.Type == EventType::Click) BuildWindows::Open(Kind::Profiles, s_Palette, s_Scale); return;
				case k_Configuration:
					if (e.Type == EventType::Change) SetConfiguration(int(std::lround(e.Value)));
					return;
				case k_BrowseOutput:
					if (e.Type == EventType::Click && !s_Job.Running) {
						if (auto folder = Platform::PickFolder(Path::FromUtf8(s_OutputDirectory), "Choose build output folder")) {
							s_OutputDirectory = Path::ToUtf8(*folder);
							m_Document->SetText(k_Output, s_OutputDirectory);
						}
					}
					return;
				case k_Output:
					if (e.Type == EventType::Edited) {
						std::string_view text;
						if (m_Document->GetText(k_Output, text)) s_OutputDirectory = text;
					}
					return;
				case k_DefineField:
					if (e.Type == EventType::Edited) {
						std::string_view text;
						if (m_Document->GetText(k_DefineField, text)) { m_DefineEntry = text; m_Dirty = true; }
					} else if (e.Type == EventType::Submitted) AddDefine();
					return;
				case k_DefineAdd: if (e.Type == EventType::Click) AddDefine(); return;
				case k_OpenSettings: if (e.Type == EventType::Click && s_Host.OpenProjectSettings) s_Host.OpenProjectSettings(); return;
				case k_OpenFolder:
					if (e.Type == EventType::Click && !s_Job.OutputDirectory.empty()) Platform::OpenPath(Path::FromUtf8(s_Job.OutputDirectory));
					return;
				case k_BuildButton: case k_PlayButton:
					if (e.Type == EventType::Click) {
						std::string error;
						if (!StartBuild(e.Id == k_PlayButton, error)) { m_Refusal = error; FNK_CORE_WARN_TAG("UIEditor", "Build not started: {}", error); }
						else m_Refusal.clear();
						m_Dirty = true;
					}
					return;
				default: break;
				}
				if (e.Id >= k_ChipFirst && e.Id < k_ChipFirst + 4 * 256 && (e.Id - k_ChipFirst) % 4 == 2 && e.Type == EventType::Click) {
					const size_t index = size_t((e.Id - k_ChipFirst) / 4);
					if (index < project->CustomDefines.size()) RemoveDefine(project->CustomDefines[index]);
				}
			}

			void BuildBody(Key parent) override {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const Kit::Palette& p = m_Palette;
				if (!project) { AddText(k_Columns, parent, "No project loaded", p.MutedText); return; }
				const FunkeBuildProfile* active = ActiveProfile();

				Widget columns{ .Id = k_Columns, .Parent = parent, .Type = UIKind::Row };
				columns.Gap = 12;
				m_Tree.Add(columns);

				// ---- left: scenes in build ----
				Widget left{ .Id = k_Left, .Parent = k_Columns, .Type = UIKind::Column };
				left.Weight = .45f;
				left.Gap = 6;
				m_Tree.Add(left);
				AddSectionTitle(k_LeftTitle, k_Left, "Scenes in build");
				BuildSceneList(*project);
				Widget foot{ .Id = k_LeftFooter, .Parent = k_Left, .Type = UIKind::Row };
				foot.Height = k_RowHeight;
				foot.Gap = 10;
				foot.AlignY = .5f;
				m_Tree.Add(foot);
				AddButton(k_AddOpen, k_LeftFooter, "Add Open Scene", false, CanAddOpenScene(*project), -1,
					"Adds the scene open in the editor to the build, or includes it again");
				AddText(k_DragHint, k_LeftFooter, "Drag to reorder, right-click for options.", p.MutedText, 13.5f, 0);

				// ---- right: target, settings, log ----
				Widget right{ .Id = k_Right, .Parent = k_Columns, .Type = UIKind::Column };
				right.Weight = .55f;
				right.Gap = 6;
				m_Tree.Add(right);
				AddSectionTitle(k_TargetTitle, k_Right, "Target");
				AddCard(k_TargetCard, k_Right);
				AddFieldRow(k_RowProfile, k_TargetCard, "Active profile");
				{
					Widget button{ .Id = k_ProfileButton, .Parent = k_RowProfile + 2, .Type = UIKind::Button };
					constexpr float iconSize = 18;
					button.Height = k_FieldHeight;
					button.Padding = (k_FieldHeight - iconSize) * .5f;
					button.Radius = 4;
					button.BorderWidth = -1;
					button.Background = p.Surface;
					m_Tree.Add(button, {}, "Active profile", "The build profile that Build uses");
					Part("button:Active profile", k_ProfileButton);
					Widget inner{ .Id = k_ProfileInner, .Parent = k_ProfileButton, .Type = UIKind::Row };
					inner.Gap = 8;
					inner.AlignY = .5f;
					inner.Options = UI::ExcludeSemantics;
					m_Tree.Add(inner);
					if (active) Kit::AddIcon(m_Tree, k_ProfileIcon, k_ProfileInner, PlatformIcon(active->Platform, iconSize), iconSize, p.Text);
					AddText(k_ProfileText, k_ProfileInner, project->ActiveBuildProfileName.empty() ? "<none>" : project->ActiveBuildProfileName, p.Text, k_Font, 0);
					Kit::AddIcon(m_Tree, k_ProfileChevron, k_ProfileInner, Kit::Icons::ChevronDown, 11, p.Text, 1.6f);
					AddButton(k_Manage, k_RowProfile + 2, "Manage...", false, true, -1, "Open the Build Profiles window.");
				}
				if (active) {
					AddFieldRow(k_RowPlatform, k_TargetCard, "Platform");
					AddText(k_RowPlatform + 3, k_RowPlatform + 2, FunkeBuildProfile::PlatformDisplayName(active->Platform), p.Text);
					AddFieldRow(k_RowApi, k_TargetCard, "Rendering API");
					AddText(k_RowApi + 3, k_RowApi + 2, FunkeProject::RenderBackendToString(active->RenderBackend), p.Text);
					if (!BuildPlatformSupport::IsAvailable(active->Platform))
						AddWrapped(k_TargetWarning, k_TargetCard, "[!] " + BuildPlatformSupport::UnavailableReason(active->Platform), p.Warning);
				} else {
					AddText(k_TargetEmpty, k_TargetCard, "No active profile", p.Text);
					AddText(k_TargetEmpty + 1, k_TargetCard, "Pick one above or click 'Manage...'.", p.MutedText, 13.5f);
				}

				AddSectionTitle(k_SettingsTitle, k_Right, "Settings");
				AddCard(k_SettingsCard, k_Right);
				{
					const bool fixed = active && active->Configuration.has_value();
					const FunkeProject::BuildProfile shown = fixed ? *active->Configuration : project->ActiveBuildProfile;
					AddFieldRow(k_RowConfig, k_SettingsCard, "Configuration");
					AddDropdown(k_Configuration, k_RowConfig + 2, "Debug\nDevelopment\nRelease", ConfigurationIndex(shown), !fixed && !s_Job.Running,
						fixed ? "Set by the active build profile. Change it in Build Profiles."
							: "Debug: debug binaries and symbols for attaching a debugger. Development: optimized, with overlays and the dev console. Release: the shipped game.");
				}
				if (active && !s_Job.Running) {
					const std::string retargeted = PlatformOutputDirectory(s_OutputDirectory, project->RootDirectory, active->Platform);
					if (retargeted != s_OutputDirectory) s_OutputDirectory = retargeted;
				}
				if (s_OutputDirectory.empty()) s_OutputDirectory = Path::Combine(project->RootDirectory, "Builds", "Windows");
				AddFieldRow(k_RowOutput, k_SettingsCard, "Output directory");
				AddField(k_Output, k_RowOutput + 2, s_OutputDirectory, "Folder for the built game", !s_Job.Running);
				AddButton(k_BrowseOutput, k_RowOutput + 2, "Browse...", false, !s_Job.Running, -1, "Choose build output folder");
				AddFieldRow(k_RowDefines, k_SettingsCard, "Defines");
				AddField(k_DefineField, k_RowDefines + 2, m_DefineEntry, "Add a symbol (e.g. STEAM_BUILD)...");
				AddButton(k_DefineAdd, k_RowDefines + 2, "Add", false, !m_DefineEntry.empty(), -1, "Add a scripting define");
				// The chips under the field, in the value column.
				Widget chips{ .Id = k_Chips, .Parent = k_SettingsCard, .Type = UIKind::Row };
				chips.Height = -1;
				chips.Gap = 8;
				m_Tree.Add(chips);
				Widget indent{ .Id = k_Chips + 1, .Parent = k_Chips, .Type = UIKind::Spacer };
				indent.Width = k_LabelWidth;
				m_Tree.Add(indent);
				Widget wrap{ .Id = k_Chips + 2, .Parent = k_Chips, .Type = UIKind::Wrap };
				wrap.Height = -1;
				wrap.Gap = 6;
				m_Tree.Add(wrap);
				if (project->CustomDefines.empty()) AddText(k_Chips + 3, k_Chips + 2, "No custom defines.", p.MutedText, 13.5f);
				for (size_t i = 0; i < project->CustomDefines.size() && i < 256; ++i) {
					const Key chip = k_ChipFirst + Key(i) * 4;
					Widget box{ .Id = chip, .Parent = k_Chips + 2, .Type = UIKind::Row };
					box.Width = -1;
					box.Height = 22;
					box.Padding = 6;
					box.Gap = 4;
					box.Radius = 4;
					box.AlignY = .5f;
					box.Background = p.Surface;
					m_Tree.Add(box);
					AddText(chip + 1, chip, project->CustomDefines[i], p.Text, 13);
					Widget remove{ .Id = chip + 2, .Parent = chip, .Type = UIKind::Button };
					remove.Width = remove.Height = 16;
					remove.Padding = 0;
					remove.Radius = 3;
					remove.BorderWidth = -1;
					remove.AlignY = .5f;
					remove.Background = 0x00000001;
					m_Tree.Add(remove, {}, "Remove define", "Remove define");
					Kit::AddIcon(m_Tree, chip + 3, chip + 2, Kit::Icons::Close, 10, p.MutedText, 2.4f);
					Part("define:" + project->CustomDefines[i], chip + 2);
				}
				if (active && !active->Defines.empty()) {
					std::string adds;
					for (const std::string& define : active->Defines) adds += (adds.empty() ? "" : " ") + define;
					Widget row{ .Id = k_ProfileDefines, .Parent = k_SettingsCard, .Type = UIKind::Row };
					row.Height = -1;
					m_Tree.Add(row);
					Widget gap{ .Id = k_ProfileDefines + 1, .Parent = k_ProfileDefines, .Type = UIKind::Spacer };
					gap.Width = k_LabelWidth + 8;
					m_Tree.Add(gap);
					AddWrapped(k_ProfileDefines + 2, k_ProfileDefines, "Profile adds: " + adds, p.MutedText, 13);
				}
				AddFieldRow(k_RowProject, k_SettingsCard, "Project");
				AddButton(k_OpenSettings, k_RowProject + 2, "Open Project Settings", false, true, -1, "Edit project-wide build settings");

				BuildLog();
				BuildFooter(*project, active);
			}

		private:
			// Body keys.
			static constexpr Key k_Columns = 1000, k_Left = 1001, k_LeftTitle = 1002, k_SceneCard = 1010, k_SceneScroll = 1011, k_SceneStack = 1012,
				k_SceneEmpty = 1013, k_LeftFooter = 1020, k_AddOpen = 1021, k_DragHint = 1022, k_Right = 1100, k_TargetTitle = 1101,
				k_TargetCard = 1110, k_RowProfile = 1111, k_ProfileButton = 1115, k_ProfileInner = 1116, k_ProfileIcon = 1117,
				k_ProfileText = 1118, k_ProfileChevron = 1119, k_Manage = 1120, k_RowPlatform = 1121, k_RowApi = 1125, k_TargetWarning = 1129,
				k_TargetEmpty = 1130, k_SettingsTitle = 1200, k_SettingsCard = 1210, k_RowConfig = 1211, k_Configuration = 1215,
				k_RowOutput = 1216, k_BrowseOutput = 1219, k_Output = 1220, k_RowDefines = 1221, k_DefineField = 1225, k_DefineAdd = 1226, k_Chips = 1230,
				k_ProfileDefines = 1240, k_RowProject = 1245, k_OpenSettings = 1249, k_LogTitle = 1300, k_LogCard = 1310, k_LogScroll = 1311,
				k_LogColumn = 1312, k_LogEmpty = 1313, k_FooterLine = 1500, k_Footer = 1501, k_StatusColumn = 1502, k_Status = 1503,
				k_Progress = 1504, k_OpenFolder = 1505, k_PlayButton = 1506, k_BuildButton = 1507, k_StatusRow = 1508,
				k_ChipFirst = 5000, k_LogFirst = 10000, k_SceneFirst = 100000;
			static constexpr float k_SceneRow = 30;

			// Reloads the profiles and reconciles the scene list with the scenes on disk, as the editor's Build panel does.
			void Refresh(bool force) {
				m_ProfilesClock = 0;
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				if (force) SeedMissingProfiles(*project);
				std::vector<FunkeBuildProfile> profiles = LoadDiskProfiles(*project);
				const auto oldActive = project->ActiveBuildProfileName;
				auto oldScenes = project->BuildSceneList;
				const auto oldStartup = project->StartupScene;
				bool changed = false;
				// Default to the host on open or after deletion. A rescan must respect an explicit <none>.
				if (!project->ActiveBuildProfileName.empty()
					&& std::none_of(profiles.begin(), profiles.end(), [&](const FunkeBuildProfile& p) { return p.Name == project->ActiveBuildProfileName; })) {
					project->ActiveBuildProfileName.clear();
					changed = true;
				}
				if ((force || changed) && project->ActiveBuildProfileName.empty())
					for (const auto& p : profiles)
						if (BuildPlatformSupport::IsHostDesktop(p.Platform)) { project->ActiveBuildProfileName = p.Name; changed = true; break; }
				if (profiles.size() != m_Profiles.size() || !std::equal(profiles.begin(), profiles.end(), m_Profiles.begin(), [](const auto& a, const auto& b) {
					return a.Name == b.Name && a.Platform == b.Platform && a.RenderBackend == b.RenderBackend && a.Configuration == b.Configuration && a.Defines == b.Defines;
				})) m_Dirty = true;
				m_Profiles = std::move(profiles);

				// Disk scenes, only once the asset registry settled; the list in project.json shows until then.
				const uint64_t version = AssetRegistry::GetChangeVersion();
				if ((force || version != m_SceneVersion) && !AssetRegistry::IsDirty()) {
					m_SceneVersion = version;
					std::vector<std::string> disk;
					for (const AssetRegistry::Record& record : AssetRegistry::FindAll(AssetKind::Scene))
						disk.push_back(Path::ToUtf8(Path::FromUtf8(record.Path).stem()));
					// A registry that has not indexed the project yet: the scene files themselves.
					if (disk.empty()) {
						std::error_code ec;
						const std::filesystem::path assets = Path::FromUtf8(project->RootDirectory) / "Assets";
						for (auto it = std::filesystem::recursive_directory_iterator(assets, std::filesystem::directory_options::skip_permission_denied, ec);
							!ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
							if (it->path().extension() == ".scene") disk.push_back(Path::ToUtf8(it->path().stem()));
					}
					if (!disk.empty() && ReconcileBuildScenes(project->BuildSceneList, disk)) { changed = true; m_Dirty = true; }
				}
				changed |= NormalizeStartup(*project);
				if (changed && !ReportSave(project->Save())) {
					project->ActiveBuildProfileName = oldActive;
					project->StartupScene = oldStartup;
					project->BuildSceneList = std::move(oldScenes);
					m_SceneVersion = ~0ull;
				}
			}

			// The startup scene is always the first enabled entry, so the badge and the shipped game agree.
			bool NormalizeStartup(FunkeProject& project) {
				auto& list = project.BuildSceneList;
				auto startup = std::find_if(list.begin(), list.end(), [&](const auto& e) { return e.Name == project.StartupScene; });
				if (startup != list.end() && startup->Enabled) {
					const auto first = std::find_if(list.begin(), list.end(), [](const auto& e) { return e.Enabled; });
					if (startup == first) return false;
					const auto at = std::distance(list.begin(), first);
					FunkeProject::BuildSceneEntry entry = std::move(*startup);
					list.erase(startup);
					list.insert(list.begin() + at, std::move(entry));
					return true;
				}
				const std::string first = FirstEnabledScene(list);
				if (first.empty() || first == project.StartupScene) return false;
				project.StartupScene = first;
				return true;
			}

			// Adds scene files to the list, or includes them again. Returns how many entries changed.
			int AddScenes(const std::vector<std::string>& files) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return 0;
				auto previous = project->BuildSceneList;
				int changed = 0;
				for (const auto& file : files) {
					const auto path = Path::FromUtf8(file);
					if (path.extension() != ".scene") continue;
					const std::string name = Path::ToUtf8(path.stem());
					const int index = IndexOf(*project, name);
					if (index >= 0 && project->BuildSceneList[size_t(index)].Enabled) continue;
					if (index >= 0) project->BuildSceneList[size_t(index)].Enabled = true;
					else project->BuildSceneList.push_back({ name, true });
					++changed;
				}
				if (changed && !SaveSceneList(*project, std::move(previous))) return 0;
				return changed;
			}

			// The Project panel's drag belongs to the main window's document, which also sees what this window covers. So once the
			// pointer is over this window, the drag moves here and a drop cannot land on a panel underneath.
			void TrackAssetDrag() {
				if (m_DraggedScenes.empty()) {
					auto files = s_Host.DraggedAssets ? s_Host.DraggedAssets() : std::vector<std::string>{};
					std::erase_if(files, [](const auto& file) { return Path::FromUtf8(file).extension() != ".scene"; });
					if (files.empty() || !LocatePointer().OverWindow) return;
					m_DraggedScenes = std::move(files);
					if (s_Host.CancelAssetDrag) s_Host.CancelAssetDrag();
				}
				const auto pointer = LocatePointer();
				const bool cancelled = !pointer.OverWindow || Input::GetKeyDown(KeyCode::Esc);
				if (pointer.OverScenes != m_DropOver) { m_DropOver = pointer.OverScenes; m_Dirty = true; }
				if (pointer.Held && !cancelled) return;
				const auto dropped = std::exchange(m_DraggedScenes, {});
				if (pointer.OverScenes && !cancelled) AddScenes(dropped);
				if (m_DropOver) { m_DropOver = false; m_Dirty = true; }
			}

			struct PointerPlace { bool Held = false, OverWindow = false, OverScenes = false; };
			PointerPlace LocatePointer() {
				PointerPlace place;
				UIWindow* window = Native();
				if (!window || window->IsMinimized()) return place;
				float x = 0, y = 0;
				bool covered = false;
				if (RunAutomation::IsAutomatedRun()) {
					// Scripted input is relative to the main window and moves no real cursor.
					auto* main = Application::GetWindow()->GetNativeWindow();
					int left = 0, top = 0;
					SDL_GetWindowPosition(main, &left, &top);
					const float density = std::max(SDL_GetWindowPixelDensity(main), 1e-3f);
					const Vec2 mouse = Input::GetMousePosition();
					x = float(left) + mouse.x / density;
					y = float(top) + mouse.y / density;
					place.Held = Input::GetMouse(MouseButton::Left);
				} else {
					place.Held = (SDL_GetGlobalMouseState(&x, &y) & SDL_BUTTON_LMASK) != 0;
#ifdef FNK_PLATFORM_WINDOWS
					POINT cursor{};
					auto* handle = static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window->GetNativeWindow()), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
					covered = GetCursorPos(&cursor) && GetAncestor(WindowFromPoint(cursor), GA_ROOT) != handle;
#endif
				}
				const Vec2Int origin = window->GetPosition();
				int width = 0, height = 0;
				SDL_GetWindowSize(window->GetNativeWindow(), &width, &height);
				x -= float(origin.x);
				y -= float(origin.y);
				place.OverWindow = !covered && x >= 0 && y >= 0 && x < float(width) && y < float(height);
				const float scale = std::max(SDL_GetWindowPixelDensity(window->GetNativeWindow()), 1e-3f) / std::max(UI::GetScale(*m_Document), 1e-3f);
				UI::Rect card;
				place.OverScenes = place.OverWindow && m_Document->GetBounds(k_SceneCard, card) && card.Contains(x * scale, y * scale);
				return place;
			}

			bool ReportSave(bool saved) {
				m_Dirty = true;
				m_SaveError = saved ? "" : "Could not save project.json. Check write access and retry.";
				if (!saved) FNK_CORE_ERROR_TAG("UIEditor", "{}", m_SaveError);
				return saved;
			}

			bool SaveSceneList(FunkeProject& project, std::vector<FunkeProject::BuildSceneEntry> previous) {
				const auto startup = project.StartupScene;
				if (std::string first = FirstEnabledScene(project.BuildSceneList); !first.empty()) project.StartupScene = std::move(first);
				if (ReportSave(project.Save())) return true;
				project.BuildSceneList = std::move(previous);
				project.StartupScene = startup;
				return false;
			}

			// Rows keep a key per scene, so a row being dragged keeps its key (and its pointer) while the list reorders.
			uint32_t StableId(const std::string& name) {
				auto it = m_StableIds.find(name);
				if (it == m_StableIds.end()) it = m_StableIds.emplace(name, uint32_t(m_StableIds.size())).first;
				return it->second;
			}
			std::string NameOf(uint32_t stable) const {
				for (const auto& [name, id] : m_StableIds) if (id == stable) return name;
				return {};
			}
			int IndexOf(const FunkeProject& project, const std::string& name) const {
				for (size_t i = 0; i < project.BuildSceneList.size(); ++i) if (project.BuildSceneList[i].Name == name) return int(i);
				return -1;
			}

			void BuildSceneList(FunkeProject& project) {
				const Kit::Palette& p = m_Palette;
				AddCard(k_SceneCard, k_Left, 0);
				if (m_DropOver) {
					m_Tree.MutableNodes().back().BorderColor = p.Accent;
					m_Tree.MutableNodes().back().BorderWidth = 2;
				}
				const auto& list = project.BuildSceneList;
				if (list.empty()) {
					AddText(k_SceneEmpty, k_SceneCard, "No scenes", p.Text);
					AddText(k_SceneEmpty + 1, k_SceneCard, "Create a scene, or drag a .scene asset here.", p.MutedText, 13.5f);
					return;
				}
				Widget scroll{ .Id = k_SceneScroll, .Parent = k_SceneCard, .Type = UIKind::Scroll };
				m_Tree.Add(scroll);
				Widget stack{ .Id = k_SceneStack, .Parent = k_SceneScroll, .Type = UIKind::Stack };
				stack.Height = float(list.size()) * k_SceneRow;
				m_Tree.Add(stack);
				int startup = -1;
				for (size_t i = 0; i < list.size(); ++i) if (list[i].Enabled) { startup = int(i); break; }
				int buildIndex = 0;
				for (size_t i = 0; i < list.size(); ++i) {
					const auto& entry = list[i];
					const Key row = k_SceneFirst + Key(StableId(entry.Name)) * 16;
					const bool dragged = m_Dragging && entry.Name == m_DragName;
					Widget box{ .Id = row, .Parent = k_SceneStack, .Type = UIKind::Row };
					box.Height = k_SceneRow - 2;
					box.Y = dragged ? std::clamp(m_DragY - m_DragGrab - m_StackTop, -k_SceneRow * .5f, float(list.size() - 1) * k_SceneRow + k_SceneRow * .5f)
						: float(i) * k_SceneRow;
					box.Gap = 8;
					box.Padding = 4;
					box.Radius = 4;
					// No AlignY: in the Stack it would place the row, not its children (they center themselves).
					// The dragged row floats over the others, which slide out of its way.
					box.Options = UI::PointerEvents | (dragged ? 0u : uint32_t(UI::Animated));
					if (dragged) {
						box.Background = p.Hover ? p.Hover : p.Highlight;
						box.ShadowColor = p.Shadow;
						box.ShadowBlur = 12;
						box.ShadowY = 3;
						box.ZIndex = 10;
					} else box.Background = 0x00000001;
					m_Tree.Add(box, {}, entry.Name);
					Part("scene:" + std::to_string(i), row);
					Part("scene:" + entry.Name, row);
					Widget grip{ .Id = row + 1, .Parent = row, .Type = UIKind::Stack };
					grip.Width = 14;
					grip.Height = 14;
					grip.AlignY = .5f;
					grip.Options = UI::ExcludeSemantics;
					m_Tree.Add(grip);
					Kit::AddIcon(m_Tree, row + 2, row + 1, k_GripIcon, 14, p.MutedText, 2.6f);
					AddText(row + 3, row, entry.Enabled ? std::to_string(buildIndex++) : std::string(" "), p.MutedText, 13.5f, 20);
					Widget check{ .Id = row + 4, .Parent = row, .Type = UIKind::Checkbox };
					check.Width = check.Height = 18;
					check.AlignY = .5f;
					check.Value = entry.Enabled ? 1.f : 0.f;
					check.Accent = p.Accent;
					m_Tree.Add(check, {}, "Include " + entry.Name, entry.Enabled ? "Included in the build" : "Excluded from the build");
					Part("check:" + std::to_string(i), row + 4);
					AddText(row + 5, row, entry.Name, entry.Enabled ? p.Text : p.MutedText, k_Font, 0);
					if (int(i) == startup) {
						AddBadge(row + 6, row, "Startup", p.Success, "Loaded first when the built game starts.");
						Part("startup", row + 6);
					}
				}
			}

			// A press on a row, a move past a few units drags it; the list reorders live under the pointer.
			void HandleRowPointer(const UI::Event& e, const std::string& name) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				using UI::EventType;
				if (e.Type == EventType::PointerDown) {
					m_Pressed = name;
					m_PressY = e.Y;
					UI::Rect stack, row;
					const Key key = k_SceneFirst + Key(StableId(name)) * 16;
					if (m_Document->GetBounds(k_SceneStack, stack) && m_Document->GetBounds(key, row)) {
						m_StackTop = stack.Y;
						m_DragGrab = e.Y - row.Y;
					}
					return;
				}
				if (e.Type == EventType::PointerMove && m_Pressed == name) {
					if (!m_Dragging && std::abs(e.Y - m_PressY) < 4) return;
					if (!m_Dragging) {
						m_Dragging = true;
						m_BeforeDrag = project->BuildSceneList;
						m_DragName = name;
						m_Document->ClaimPointer(e.Id);
					}
					m_DragY = e.Y;
					const int count = int(project->BuildSceneList.size());
					const int slot = std::clamp(int(std::floor((e.Y - m_DragGrab - m_StackTop + k_SceneRow * .5f) / k_SceneRow)), 0, count - 1);
					const int from = IndexOf(*project, name);
					if (from >= 0 && slot != from) {
						FunkeProject::BuildSceneEntry moved = std::move(project->BuildSceneList[size_t(from)]);
						project->BuildSceneList.erase(project->BuildSceneList.begin() + from);
						project->BuildSceneList.insert(project->BuildSceneList.begin() + slot, std::move(moved));
					}
					m_Dirty = true;
					return;
				}
				if (e.Type == EventType::PointerUp) {
					const bool dragged = m_Dragging;
					m_Pressed.clear();
					m_Dragging = false;
					m_DragName.clear();
					if (dragged && SaveSceneList(*project, std::move(m_BeforeDrag))) {
						FNK_CORE_INFO_TAG("UIEditor", "Moved build scene '{}' to index {}", name, IndexOf(*project, name));
					}
					m_Dirty = true;
				}
			}

			void OpenSceneMenu(const std::string& name, float x, float y) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const int index = IndexOf(*project, name);
				if (index < 0) return;
				const auto& entry = project->BuildSceneList[size_t(index)];
				const bool startup = FirstEnabledScene(project->BuildSceneList) == name;
				const int count = int(project->BuildSceneList.size());
				std::vector<Kit::MenuItem> items;
				items.emplace_back(entry.Enabled ? "Exclude from build" : "Include in build", [this, name, on = !entry.Enabled] { SetEnabled(name, on); });
				Kit::MenuItem& first = items.emplace_back("Set as startup scene", [this, name] { SetStartup(name); });
				first.Enabled = !startup;
				items.push_back(Kit::MenuItem::Sep());
				Kit::MenuItem& up = items.emplace_back("Move up", [this, name] { Move(name, -1); });
				up.Enabled = index > 0;
				Kit::MenuItem& down = items.emplace_back("Move down", [this, name] { Move(name, 1); });
				down.Enabled = index + 1 < count;
				OpenMenu(std::move(items), x, y);
			}

			bool SetEnabled(const std::string& name, bool on) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const int index = IndexOf(*project, name);
				if (index < 0) return false;
				auto previous = project->BuildSceneList;
				project->BuildSceneList[size_t(index)].Enabled = on;
				return SaveSceneList(*project, std::move(previous));
			}
			bool SetStartup(const std::string& name) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const int index = IndexOf(*project, name);
				if (index < 0) return false;
				auto previous = project->BuildSceneList;
				FunkeProject::BuildSceneEntry entry = std::move(project->BuildSceneList[size_t(index)]);
				entry.Enabled = true;
				project->BuildSceneList.erase(project->BuildSceneList.begin() + index);
				project->BuildSceneList.insert(project->BuildSceneList.begin(), std::move(entry));
				return SaveSceneList(*project, std::move(previous));
			}
			void Move(const std::string& name, int delta) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const int index = IndexOf(*project, name), to = index + delta;
				if (index < 0 || to < 0 || to >= int(project->BuildSceneList.size())) return;
				auto previous = project->BuildSceneList;
				std::swap(project->BuildSceneList[size_t(index)], project->BuildSceneList[size_t(to)]);
				SaveSceneList(*project, std::move(previous));
			}

			bool CanAddOpenScene(const FunkeProject& project) const {
				const std::string open = s_Host.OpenSceneName ? s_Host.OpenSceneName() : std::string();
				if (open.empty()) return false;
				const auto it = std::find_if(project.BuildSceneList.begin(), project.BuildSceneList.end(), [&](const auto& e) { return e.Name == open; });
				return it == project.BuildSceneList.end() || !it->Enabled;
			}
			bool AddOpenScene() {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!CanAddOpenScene(*project)) return false;
				const std::string open = s_Host.OpenSceneName();
				auto previous = project->BuildSceneList;
				if (const int index = IndexOf(*project, open); index >= 0) project->BuildSceneList[size_t(index)].Enabled = true;
				else if (const std::string path = project->GetSceneFilePath(open); !path.empty() && File::Exists(path)) project->BuildSceneList.push_back({ open, true });
				else {
					FNK_CORE_WARN_TAG("UIEditor", "Scene '{}' has no .scene file yet; save it before adding it to the build.", open);
					return false;
				}
				return SaveSceneList(*project, std::move(previous));
			}

			bool AddDefine() {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const std::string define = StringHelper::Trim(m_DefineEntry);
				if (define.empty() || !FunkeProject::IsValidCustomDefine(define) || project->CustomDefines.size() >= FunkeProject::k_MaxCustomDefines) {
					if (!define.empty()) FNK_CORE_WARN_TAG("UIEditor", "'{}' is not a valid define (letters, digits and _; not starting with a digit)", define);
					return false;
				}
				if (std::find(project->CustomDefines.begin(), project->CustomDefines.end(), define) == project->CustomDefines.end()) {
					project->CustomDefines.push_back(define);
					if (!ReportSave(project->Save())) {
						project->CustomDefines.pop_back();
						return false;
					}
				}
				m_DefineEntry.clear();
				if (m_Document) m_Document->SetText(k_DefineField, "");
				m_Dirty = true;
				return true;
			}
			bool RemoveDefine(const std::string& define) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				auto it = std::find(project->CustomDefines.begin(), project->CustomDefines.end(), define);
				if (it == project->CustomDefines.end()) return false;
				auto previous = project->CustomDefines;
				project->CustomDefines.erase(it);
				if (ReportSave(project->Save())) return true;
				project->CustomDefines = std::move(previous);
				return false;
			}

			bool SetConfiguration(int index) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				const auto configuration = k_Configurations[std::clamp(index, 0, 2)];
				if (configuration == project->ActiveBuildProfile) return true;
				const auto previous = project->ActiveBuildProfile;
				const auto stats = project->ShowRuntimeStats, logs = project->ShowRuntimeLogs;
				project->ActiveBuildProfile = configuration;
				// The overlays follow the new configuration again (Release off, otherwise on).
				project->ShowRuntimeStats.reset();
				project->ShowRuntimeLogs.reset();
				if (ReportSave(project->Save())) return true;
				project->ActiveBuildProfile = previous;
				project->ShowRuntimeStats = stats;
				project->ShowRuntimeLogs = logs;
				return false;
			}

			bool SetActiveProfile(const std::string& name) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!name.empty() && std::none_of(m_Profiles.begin(), m_Profiles.end(), [&](const auto& p) { return p.Name == name; })) return false;
				return ReportSave(BuildProfileEdits::Activate(*project, name));
			}

			void OpenProfileMenu() {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				std::vector<Kit::MenuItem> items;
				Kit::MenuItem& none = items.emplace_back("<none>", [this] { SetActiveProfile({}); });
				none.Checked = project->ActiveBuildProfileName.empty();
				for (const FunkeBuildProfile& profile : m_Profiles) {
					Kit::MenuItem& item = items.emplace_back(profile.Name, [this, name = profile.Name] { SetActiveProfile(name); });
					item.Glyph = PlatformIcon(profile.Platform, 16);
					item.Checked = profile.Name == project->ActiveBuildProfileName;
				}
				UI::Rect bounds;
				float x = 200, y = 120;
				if (m_Document->GetBounds(k_ProfileButton, bounds)) { x = bounds.X; y = bounds.Y + bounds.Height + 2; }
				OpenMenu(std::move(items), x, y);
			}

			bool Set(std::string_view label, std::string_view value) {
				if (label == "Configuration") {
					static constexpr const char* k_Names[] = { "Debug", "Development", "Release" };
					for (int i = 0; i < 3; ++i) if (value == k_Names[i]) return SetConfiguration(i);
					return false;
				}
				if (label == "Output directory") { s_OutputDirectory = value; if (m_Document) m_Document->SetText(k_Output, value); return true; }
				if (label == "Active profile") return SetActiveProfile(value == "<none>" ? std::string() : std::string(value));
				return false;
			}

			const FunkeBuildProfile* ActiveProfile() const {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return nullptr;
				for (const auto& p : m_Profiles) if (p.Name == project->ActiveBuildProfileName) return &p;
				return nullptr;
			}

			void BuildLog() {
				const Kit::Palette& p = m_Palette;
				AddSectionTitle(k_LogTitle, k_Right, "Build log");
				AddCard(k_LogCard, k_Right, 0);
				auto& lines = m_LogLines;
				{
					std::lock_guard lock(s_Job.Mutex);
					const size_t first = s_Job.Lines.size() > 400 ? s_Job.Lines.size() - 400 : 0;
					// When the rolling window shifts, the same row key may now refer to a different message.
					if (m_LastLogRow) {
						const size_t row = size_t(m_LastLogRow - k_LogFirst);
						if (row >= lines.size() || first + row >= s_Job.Lines.size()) m_LastLogRow = 0;
						else {
							const auto& next = s_Job.Lines[first + row];
							if (lines[row].SourceFile != next.SourceFile || lines[row].SourceLine != next.SourceLine
								|| lines[row].Message != next.Message) m_LastLogRow = 0;
						}
					}
					lines.assign(s_Job.Lines.begin() + std::ptrdiff_t(first), s_Job.Lines.end());
				}
				if (lines.empty()) {
					AddText(k_LogEmpty, k_LogCard, s_Job.Running ? "Waiting for the build's first messages..." : "The output of a build shows here.", p.MutedText, 13.5f);
					return;
				}
				Widget scroll{ .Id = k_LogScroll, .Parent = k_LogCard, .Type = UIKind::Scroll };
				m_Tree.Add(scroll);
				Widget column{ .Id = k_LogColumn, .Parent = k_LogScroll, .Type = UIKind::Column };
				column.Height = -1;
				column.Gap = 1;
				m_Tree.Add(column);
				for (size_t i = 0; i < lines.size(); ++i) {
					const LogEntry& line = lines[i];
					const uint32_t color = line.Level >= Log::Level::Error ? p.Error : line.Level == Log::Level::Warn ? p.Warning : p.Text;
					Widget text{ .Id = k_LogFirst + Key(i), .Parent = k_LogColumn, .Type = UIKind::Text };
					text.Height = -1;
					text.FontSize = 12.5f;
					text.Foreground = color;
					text.Align = UI::TextAlign::Left;
					text.Overflow = UI::TextOverflow::Wrap;
					text.Options = UI::PointerEvents;
					m_Tree.Add(text, line.Message);
				}
			}

			std::string StatusLine() const {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				std::lock_guard lock(s_Job.Mutex);
				if (s_Job.Running) {
					char text[64];
					std::snprintf(text, sizeof text, "%d%%", int(s_Job.Progress * 100 + .5f));
					return std::string("Building: ") + (s_Job.Stage.empty() ? "..." : s_Job.Stage) + " (" + text + ")";
				}
				if (!project) return "No project loaded.";
				if (!m_SaveError.empty()) return m_SaveError;
				if (s_Host.IsPlaying && s_Host.IsPlaying()) return "Exit play mode to build.";
				const FunkeBuildProfile* active = ActiveProfile();
				if (!active) return "Select an active build profile to enable Build.";
				if (!BuildPlatformSupport::IsAvailable(active->Platform)) return "[!] Cannot build: " + BuildPlatformSupport::UnavailableReason(active->Platform);
				if (!m_Refusal.empty()) return "Not started: " + m_Refusal;
				if (!s_Job.Finished) return "Ready to build.";
				char seconds[32];
				std::snprintf(seconds, sizeof seconds, " (%.1f s)", s_Job.Seconds);
				if (!s_Job.Succeeded) return "Last build failed: " + s_Job.Stage;
				if (!s_Job.LaunchError.empty()) return "Build complete; play failed: " + s_Job.LaunchError;
				if (!s_Job.PlayUrl.empty()) return "Build complete: " + s_Job.PlayUrl;
				return "Last build complete: " + s_Job.OutputDirectory + seconds;
			}

			void BuildFooter(const FunkeProject& project, const FunkeBuildProfile* active) {
				const Kit::Palette& p = m_Palette;
				AddLine(k_FooterLine, k_Body);
				Widget footer{ .Id = k_Footer, .Parent = k_Body, .Type = UIKind::Row };
				footer.Height = 34;
				footer.Gap = 8;
				footer.AlignY = .5f;
				m_Tree.Add(footer);
				Widget status{ .Id = k_StatusColumn, .Parent = k_Footer, .Type = UIKind::Column };
				status.Height = -1;
				status.Gap = 4;
				status.AlignY = .5f;
				m_Tree.Add(status);
				const bool running = s_Job.Running;
				const std::string line = StatusLine();
				uint32_t tone = p.Text;
				bool succeeded = false;
				{
					std::lock_guard lock(s_Job.Mutex);
					succeeded = s_Job.Finished && s_Job.Succeeded;
					if (!running && !m_SaveError.empty()) tone = p.Error;
					else if (!running && line.starts_with("[!]")) tone = p.Warning;
					else if (!running && s_Job.Finished) tone = !s_Job.Succeeded ? p.Error : s_Job.LaunchError.empty() ? p.Success : p.Warning;
					else if (!m_Refusal.empty()) tone = p.Error;
				}
				Widget row{ .Id = k_StatusRow, .Parent = k_StatusColumn, .Type = UIKind::Row };
				row.Height = -1;
				row.Gap = 10;
				row.AlignY = .5f;
				m_Tree.Add(row);
				AddText(k_Status, k_StatusRow, line, tone, k_Font, 0);
				Part("status", k_Status);
				if (succeeded && !running) {
					Widget link{ .Id = k_OpenFolder, .Parent = k_StatusRow, .Type = UIKind::Link };
					link.Width = -1;
					link.Height = -1;
					link.FontSize = 13.5f;
					link.AlignY = .5f;
					m_Tree.Add(link, "Open Folder", "Open Folder", "Show the built game in the file browser");
					Part("button:Open Folder", k_OpenFolder);
				}
				if (running) {
					float progress = 0;
					{ std::lock_guard lock(s_Job.Mutex); progress = s_Job.Progress; }
					Widget bar{ .Id = k_Progress, .Parent = k_StatusColumn, .Type = UIKind::Progress };
					bar.Height = 6;
					bar.Value = progress;
					bar.Accent = p.Accent;
					bar.Background = p.Surface;
					m_Tree.Add(bar, {}, "Build progress");
				}
				const bool canBuild = !running && !(s_Host.IsPlaying && s_Host.IsPlaying()) && active && BuildPlatformSupport::IsAvailable(active->Platform)
					&& !project.BuildSceneList.empty();
				AddButton(k_PlayButton, k_Footer, "Build and Play", false, canBuild, 124, "Build the game and start it");
				AddButton(k_BuildButton, k_Footer, "Build", true, canBuild, 124, "Build the game into the output directory");
			}

			std::vector<FunkeBuildProfile> m_Profiles;
			std::unordered_map<std::string, uint32_t> m_StableIds;
			uint64_t m_SceneVersion = ~0ull, m_JobRevision = 0;
			float m_ProfilesClock = 0, m_PressY = 0, m_DragY = 0, m_DragGrab = 0, m_StackTop = 0;
			std::vector<FunkeProject::BuildSceneEntry> m_BeforeDrag;
			std::string m_DefineEntry, m_SaveError, m_Refusal, m_Pressed, m_DragName;
			std::vector<std::string> m_DraggedScenes;
			bool m_DropOver = false;
			std::vector<LogEntry> m_LogLines;
			Key m_LastLogRow = 0;
			double m_LastLogTime = -1;
			bool m_Dragging = false, m_WasRunning = false, m_ScrollLog = false;
		};

		// ---- Build Profiles ----

		class ProfilesWindow final : public ToolWindow {
		public:
			ProfilesWindow() : ToolWindow("Build Profiles") {}

			bool Command(std::string_view verb, std::string_view rest, std::string& result) {
				if (verb == "list") {
					const FunkeProject* project = ProjectManager::GetCurrentProject();
					for (size_t i = 0; i < m_Profiles.size(); ++i)
						result += m_Profiles[i].Name + " " + FunkeBuildProfile::PlatformToString(m_Profiles[i].Platform)
							+ (project && SameName(project->ActiveBuildProfileName, m_Profiles[i].Name) ? " active" : "")
							+ (int(i) == m_Selected ? " selected" : "") + "\n";
				}
				else if (verb == "select") result = Select(rest) ? "ok" : "no profile";
				else if (verb == "new") result = CreateProfile(std::string(rest)) ? "ok" : m_Status;
				else if (verb == "duplicate") result = DuplicateSelected() ? "ok" : m_Status;
				else if (verb == "rename") result = RenameSelected(std::string(rest)) ? "ok" : m_Status;
				else if (verb == "delete") { RequestDelete(); result = DialogOpen() ? "confirm" : m_Status; }
				else if (verb == "active") result = SetSelectedActive() ? "ok" : m_Status;
				else if (verb == "platform") result = SetPlatform(rest) ? "ok" : (m_StatusError ? m_Status : "no platform");
				else if (verb == "menu") { OpenProfileMenu(m_Selected, 300, 200); result = "open"; }
				else if (verb == "set") {
					const size_t equals = rest.find('=');
					result = equals != std::string_view::npos && Set(rest.substr(0, equals), rest.substr(equals + 1)) ? "ok" : (m_StatusError ? m_Status : "no field");
				}
				else if (verb == "get") result = Get(rest);
				else return false;
				m_Dirty = true;
				return true;
			}

		protected:
			void OnOpen() override {
				if (const auto* project = ProjectManager::GetCurrentProject()) SeedMissingProfiles(*project);
				Rescan();
			}

			void OnUpdate(float dt) override {
				m_ScanClock += dt;
				if (m_ScanClock > 1) {
					m_ScanClock = 0;
					if (const FunkeProject* project = ProjectManager::GetCurrentProject(); project && ProfilesSignature(*project) != m_Signature) Rescan();
				}
				// The platform package's builder answers on workers.
				for (auto& [platform, state] : m_Packages) {
					if (state.DescribeTask.valid() && state.DescribeTask.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { state.Described = state.DescribeTask.get(); m_Dirty = true; }
					if (state.CheckTask.valid() && state.CheckTask.wait_for(std::chrono::seconds(0)) == std::future_status::ready) { state.Checked = state.CheckTask.get(); m_Dirty = true; }
				}
				// The tile grid follows the width of the inspector.
				UI::Rect bounds;
				if (m_Document->GetBounds(k_Inspector, bounds)) {
					const int columns = std::clamp(int((bounds.Width - 12 + 8) / (196 + 8)), 1, 7);
					if (columns != m_TileColumns) { m_TileColumns = columns; m_Dirty = true; }
				}
			}

			void OnEvent(const UI::Event& e) override {
				using UI::EventType;
				if (e.Id >= k_ProfileFirst && e.Id < k_ProfileFirst + 16 * 1024) {
					const int index = int((e.Id - k_ProfileFirst) / 16);
					if (index >= int(m_Profiles.size())) return;
					if (e.Type == EventType::ContextMenu) { m_Selected = index; OpenProfileMenu(index, e.X, e.Y); m_Dirty = true; return; }
					if (e.Type == EventType::Click) {
						// A second click on the same row soon after the first sets it active, as a double click in the editor.
						const bool twice = m_LastClickRow == index && m_Clock - m_LastClickTime < .4;
						m_Selected = index;
						m_LastClickRow = index;
						m_LastClickTime = m_Clock;
						if (twice) SetSelectedActive();
						m_Dirty = true;
					}
					return;
				}
				if (e.Id >= k_TileFirst && e.Id < k_TileFirst + 16 * 16) {
					const size_t index = size_t((e.Id - k_TileFirst) / 16);
					const auto platforms = FunkeBuildProfile::AllPlatforms();
					if (e.Type == EventType::Click && index < platforms.size()) SetPlatform(FunkeBuildProfile::PlatformToString(platforms[index]));
					return;
				}
				if (e.Id >= k_SectionFirst && e.Id < k_SectionFirst + 8 * 8 && (e.Id - k_SectionFirst) % 8 == 0 && e.Type == EventType::Click) {
					const int section = int((e.Id - k_SectionFirst) / 8);
					m_Collapsed[section] = !m_Collapsed[section];
					m_Dirty = true;
					return;
				}
				if (e.Id >= k_OptionFirst && e.Id < k_OptionFirst + 8 * 256 && (e.Id - k_OptionFirst) % 8 == 4) {
					const size_t index = size_t((e.Id - k_OptionFirst) / 8);
					if (index >= m_OptionKeys.size() || !HasSelection()) return;
					if (e.Type == EventType::Edited) {
						std::string_view text;
						if (m_Document->GetText(e.Id, text)) SetOption(m_OptionKeys[index], std::string(text), false);
					} else if (e.Type == EventType::Blur || e.Type == EventType::Submitted) SaveSelected();
					return;
				}
				if (e.Id >= k_FieldFirst && e.Id < k_FieldFirst + 8 * 32 && (e.Id - k_FieldFirst) % 8 == 4) {
					OnField(Field((e.Id - k_FieldFirst) / 8), e);
					return;
				}
				switch (e.Id) {
				case k_New: if (e.Type == EventType::Click) RequestNew(); return;
				case k_Duplicate: if (e.Type == EventType::Click) DuplicateSelected(); return;
				case k_Rename: if (e.Type == EventType::Click) RequestRename(); return;
				case k_Delete: if (e.Type == EventType::Click) RequestDelete(); return;
				case k_SetActive: if (e.Type == EventType::Click) SetSelectedActive(); return;
				case k_CheckAgain:
					if (e.Type == EventType::Click && HasSelection()) {
						auto it = m_Packages.find(m_Profiles[size_t(m_Selected)].Platform);
						if (it != m_Packages.end() && !it->second.CheckTask.valid()) it->second.Checked.reset();
						m_Dirty = true;
					}
					return;
				default: return;
				}
			}

			void BuildBody(Key parent) override {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				const Kit::Palette& p = m_Palette;
				if (!project) { AddText(k_Columns, parent, "No project open.", p.MutedText); return; }
				Widget columns{ .Id = k_Columns, .Parent = parent, .Type = UIKind::Row };
				columns.Gap = 12;
				m_Tree.Add(columns);
				BuildList(*project);
				AddLine(k_Divider, k_Columns, true);
				Widget scroll{ .Id = k_Inspector, .Parent = k_Columns, .Type = UIKind::Scroll };
				m_Tree.Add(scroll);
				Widget content{ .Id = k_InspectorColumn, .Parent = k_Inspector, .Type = UIKind::Column };
				content.Height = -1;
				content.Gap = 6;
				content.Padding = 2;
				m_Tree.Add(content);
				BuildInspector(*project);

				// Footer: the last action's result, else a summary.
				AddLine(k_FooterLine, parent);
				std::string footer = m_Status;
				uint32_t tone = m_StatusError ? p.Error : p.Success;
				if (footer.empty()) {
					footer = std::to_string(m_Profiles.size()) + (m_Profiles.size() == 1 ? " profile" : " profiles");
					if (!project->ActiveBuildProfileName.empty()) footer += "  |  Active: " + project->ActiveBuildProfileName;
					tone = p.MutedText;
				}
				Widget row{ .Id = k_Footer, .Parent = parent, .Type = UIKind::Row };
				row.Height = 22;
				row.AlignY = .5f;
				m_Tree.Add(row);
				AddText(k_Footer + 1, k_Footer, footer, tone, 13.5f, 0);
				Part("status", k_Footer + 1);
			}

		private:
			enum class Field : uint32_t {
				RenderingApi, BundleAssets, CompressBundles, Compression, IncludeDotNet, TrimDotNet, Configuration, Defines, StatsOverlay,
				LogOverlay, DevConsole, IsolatedPrefs, Count
			};
			static constexpr Key k_Columns = 1000, k_List = 1001, k_ListHeader = 1002, k_ListTitle = 1003, k_ListFill = 1004, k_New = 1010,
				k_Duplicate = 1014, k_Rename = 1018, k_Delete = 1022, k_ListLine = 1030, k_ListScroll = 1031, k_ListColumn = 1032,
				k_ListEmpty = 1033, k_Divider = 1040, k_Inspector = 2000, k_InspectorColumn = 2001, k_TitleBlock = 2010, k_TitleColumn = 2011,
				k_Name = 2012, k_PlatformName = 2013, k_TitleFillKey = 2014, k_SetActive = 2015, k_ActiveBadge = 2016, k_InspectorEmpty = 2020,
				k_SectionFirst = 2100, k_TileRows = 2900, k_PlatformWarning = 2990, k_Package = 3200, k_CheckAgain = 3220,
				k_OptionFirst = 3300, k_FieldFirst = 4000, k_FooterLine = 5000, k_Footer = 5001, k_ProfileFirst = 10000, k_TileFirst = 30000;
			enum Section : int { TargetPlatform, PlatformPackage, PlatformOptions, Rendering, AssetPackaging, Testing };

			struct PackageState {
				std::string Name;
				std::future<PlatformBuilder::Description> DescribeTask;
				std::future<PlatformBuilder::CheckResult> CheckTask;
				std::optional<PlatformBuilder::Description> Described;
				std::optional<PlatformBuilder::CheckResult> Checked;
			};

			bool HasSelection() const { return m_Selected >= 0 && m_Selected < int(m_Profiles.size()); }
			bool IsActive(const std::string& name) const {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				return project && SameName(project->ActiveBuildProfileName, name);
			}
			std::string FilePath(const std::string& name) const {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project || project->GetBuildProfilesDirectory().empty()) return {};
				return Path::ToUtf8(Path::FromUtf8(project->GetBuildProfilesDirectory()) / Path::FromUtf8(name + std::string(FunkeBuildProfile::FileExtension)));
			}
			void SetStatus(std::string text, bool error) {
				m_Status = std::move(text);
				m_StatusError = error;
				m_DialogError = error ? m_Status : std::string();
				m_Dirty = true;
			}

			void Rescan(std::string select = {}) {
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				if (select.empty() && HasSelection()) select = m_Profiles[size_t(m_Selected)].Name;
				m_Profiles = LoadDiskProfiles(*project, true);
				m_Signature = ProfilesSignature(*project);
				m_Selected = -1;
				for (size_t i = 0; i < m_Profiles.size(); ++i) if (m_Profiles[i].Name == select) m_Selected = int(i);
				if (m_Selected < 0 && !m_Profiles.empty()) m_Selected = 0;
				m_Dirty = true;
			}

			bool Select(std::string_view name) {
				for (size_t i = 0; i < m_Profiles.size(); ++i) if (m_Profiles[i].Name == name) { m_Selected = int(i); m_Dirty = true; return true; }
				return false;
			}

			static bool ValidName(const std::string& name) {
				if (name.empty() || name.size() > 64 || std::isspace((unsigned char)name.front()) || std::isspace((unsigned char)name.back())) return false;
				return std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum((unsigned char)c) || c == '_' || c == '-' || c == ' ' || c == '.'; });
			}

			bool CreateProfile(const std::string& raw) {
				const std::string name = StringHelper::Trim(raw);
				if (!ValidName(name)) { SetStatus("Invalid profile name. Use letters, digits, spaces, '_', '-', or '.'.", true); return false; }
				if (std::any_of(m_Profiles.begin(), m_Profiles.end(), [&](const auto& p) { return SameName(p.Name, name); })) {
					SetStatus("A profile with that name already exists.", true);
					return false;
				}
				FunkeBuildProfile profile;
				profile.Name = name;
				profile.Platform = BuildPlatformSupport::HostDesktopPlatform().value_or(BuildPlatform::Windows);
				profile.RenderBackend = FunkeBuildProfile::AllowedBackends(profile.Platform).front();
				const std::string path = FilePath(name);
				if (path.empty() || !profile.Save(path)) { SetStatus("Failed to write profile to disk.", true); return false; }
				KnownFileStamps::Record(path);
				SetStatus("Created profile '" + name + "'.", false);
				Rescan(name);
				return true;
			}

			bool DuplicateSelected() {
				if (!HasSelection()) return false;
				const FunkeBuildProfile& source = m_Profiles[size_t(m_Selected)];
				std::string candidate = source.Name + " Copy";
				for (int suffix = 2; std::any_of(m_Profiles.begin(), m_Profiles.end(), [&](const auto& p) { return SameName(p.Name, candidate); }); ++suffix)
					candidate = source.Name + " Copy " + std::to_string(suffix);
				FunkeBuildProfile clone = source;
				clone.Name = candidate;
				const std::string path = FilePath(candidate);
				if (path.empty() || !clone.Save(path)) { SetStatus("Failed to write duplicated profile.", true); return false; }
				KnownFileStamps::Record(path);
				SetStatus("Duplicated as '" + candidate + "'.", false);
				Rescan(candidate);
				return true;
			}

			bool RenameSelected(const std::string& raw) {
				if (!HasSelection()) return false;
				const std::string name = StringHelper::Trim(raw);
				FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
				if (name == profile.Name) return true;
				if (!ValidName(name)) { SetStatus("Invalid profile name.", true); return false; }
				if (std::any_of(m_Profiles.begin(), m_Profiles.end(), [&](const auto& p) { return &p != &profile && SameName(p.Name, name); })) {
					SetStatus("A profile with that name already exists.", true);
					return false;
				}
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) { SetStatus("No project loaded.", true); return false; }
				const std::string old = profile.Name;
				std::string error;
				if (!BuildProfileEdits::Rename(*project, profile, name, SameName(project->ActiveBuildProfileName, old), error)) {
					SetStatus(error, true);
					Rescan(old);
					return false;
				}
				SetStatus("Renamed to '" + name + "'.", false);
				FNK_CORE_INFO_TAG("UIEditor", "Build profile '{}' renamed to '{}'", old, name);
				Rescan(name);
				return true;
			}

			bool DeleteProfile(const std::string& name, const std::string& projectFile) {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project || project->ProjectFilePath != projectFile) { SetStatus("The project changed. No build profile was deleted.", true); return false; }
				if (SameName(project->ActiveBuildProfileName, name)) { SetStatus("Set another profile active before deleting '" + name + "'.", true); return false; }
				const std::string path = FilePath(name);
				std::error_code ec;
				const bool removed = !path.empty() && std::filesystem::remove(Path::FromUtf8(path), ec);
				if (ec) { SetStatus("Failed to delete profile file: " + ec.message(), true); return false; }
				KnownFileStamps::Forget(path);
				SetStatus(removed ? "Deleted profile '" + name + "'." : "Profile '" + name + "' was already removed.", false);
				FNK_CORE_INFO_TAG("UIEditor", "Build profile '{}' deleted", name);
				Rescan();
				return true;
			}

			bool SetSelectedActive() {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project || !HasSelection()) { SetStatus("No profile selected.", true); return false; }
				if (!BuildProfileEdits::Activate(*project, m_Profiles[size_t(m_Selected)].Name)) {
					SetStatus("Could not save the active profile to project.json. Retry after checking write access.", true);
					return false;
				}
				SetStatus("Active profile: '" + project->ActiveBuildProfileName + "'.", false);
				return true;
			}

			bool SaveSelected() {
				if (!HasSelection()) return false;
				const FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
				const std::string path = FilePath(profile.Name);
				if (path.empty()) { SetStatus("No build profiles directory.", true); return false; }
				if (KnownFileStamps::HasChangedOnDisk(path)) {
					SetStatus("'" + profile.Name + "' changed on disk and was reloaded. Reapply your change.", true);
					Rescan();
					return false;
				}
				if (!profile.Save(path)) {
					SetStatus("Profile changes could not be saved. Reapply the change after checking write access.", true);
					Rescan();
					return false;
				}
				KnownFileStamps::Record(path);
				m_Signature = ProfilesSignature(*ProjectManager::GetCurrentProject());
				SetStatus("Saved '" + profile.Name + "'.", false);
				return true;
			}

			void RequestNew() {
				Dialog dialog;
				dialog.Title = "New profile";
				dialog.Message = "A profile for this desktop; choose its platform and options afterwards.";
				dialog.Field = true;
				dialog.Hint = "Profile name...";
				dialog.Buttons = { "Create", "Cancel" };
				dialog.Done = [this](int button, const std::string& text) { return button != 0 || CreateProfile(text); };
				ShowDialog(std::move(dialog));
			}
			void RequestRename() {
				if (!HasSelection()) return;
				Dialog dialog;
				dialog.Title = "Rename profile";
				dialog.Message = "New name:";
				dialog.Field = true;
				dialog.Text = m_Profiles[size_t(m_Selected)].Name;
				dialog.Buttons = { "Rename", "Cancel" };
				dialog.Done = [this](int button, const std::string& text) { return button != 0 || RenameSelected(text); };
				ShowDialog(std::move(dialog));
			}
			void RequestDelete() {
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project || !HasSelection()) return;
				const std::string name = m_Profiles[size_t(m_Selected)].Name;
				if (IsActive(name)) { SetStatus("Set another profile active before deleting this one.", true); return; }
				Dialog dialog;
				dialog.Title = "Delete profile";
				dialog.Message = "Delete profile '" + name + "'?";
				dialog.Detail = "This removes the .build file from disk.";
				dialog.Buttons = { "Delete", "Cancel" };
				dialog.Done = [this, name, file = project->ProjectFilePath](int button, const std::string&) {
					if (button == 0) DeleteProfile(name, file);
					return true;
				};
				ShowDialog(std::move(dialog));
			}

			void OpenProfileMenu(int index, float x, float y) {
				if (index < 0 || index >= int(m_Profiles.size())) return;
				const bool active = IsActive(m_Profiles[size_t(index)].Name);
				std::vector<Kit::MenuItem> items;
				Kit::MenuItem& set = items.emplace_back("Set Active", [this] { SetSelectedActive(); });
				set.Enabled = !active;
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Duplicate", [this] { DuplicateSelected(); }).Glyph = Kit::Icons::Copy;
				items.emplace_back("Rename...", [this] { RequestRename(); }).Glyph = Kit::Icons::Pen;
				items.push_back(Kit::MenuItem::Sep());
				Kit::MenuItem& remove = items.emplace_back("Delete...", [this] { RequestDelete(); });
				remove.Glyph = Kit::Icons::Trash;
				remove.Enabled = !active;
				OpenMenu(std::move(items), x, y);
			}

			bool SetPlatform(std::string_view name) {
				if (!HasSelection()) return false;
				for (BuildPlatform platform : FunkeBuildProfile::AllPlatforms()) {
					if (Lower(name) != Lower(FunkeBuildProfile::PlatformToString(platform)) && Lower(name) != Lower(FunkeBuildProfile::PlatformDisplayName(platform))) continue;
					FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
					if (profile.Platform == platform) return true;
					profile.Platform = platform;
					// The backend moves into the new platform's allowed set.
					if (!FunkeBuildProfile::IsBackendAllowed(platform, profile.RenderBackend)) {
						const auto allowed = FunkeBuildProfile::AllowedBackends(platform);
						if (!allowed.empty()) profile.RenderBackend = allowed.front();
					}
					return SaveSelected();
				}
				return false;
			}

			void SetOption(const std::string& key, const std::string& value, bool save) {
				FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
				auto it = std::find_if(profile.PlatformOptions.begin(), profile.PlatformOptions.end(), [&](const auto& o) { return o.first == key; });
				if (it != profile.PlatformOptions.end()) { if (value.empty()) profile.PlatformOptions.erase(it); else it->second = value; }
				else if (!value.empty()) profile.PlatformOptions.emplace_back(key, value);
				if (save) SaveSelected();
			}

			static std::vector<std::string> ParseDefines(std::string_view text) {
				std::vector<std::string> defines;
				std::string current;
				for (size_t i = 0; i <= text.size(); ++i) {
					const char c = i < text.size() ? text[i] : '\0';
					if (c != '\0' && c != ' ' && c != ',' && c != ';') { current.push_back(c); continue; }
					if (!current.empty()) defines.push_back(std::move(current));
					current.clear();
				}
				return defines;
			}
			static int OptionalIndex(const std::optional<bool>& v) { return !v ? 0 : *v ? 1 : 2; }
			static std::optional<bool> OptionalFrom(int i) { return i == 0 ? std::optional<bool>() : std::optional<bool>(i == 1); }

			bool OnField(Field field, const UI::Event& e) {
				if (!HasSelection()) return false;
				using UI::EventType;
				FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
				const int index = int(std::lround(e.Value));
				const bool on = e.Value >= .5f;
				if (field == Field::Defines) {
					std::string_view text;
					if (e.Type == EventType::Edited && m_Document->GetText(e.Id, text)) profile.Defines = ParseDefines(text);
					else if (e.Type == EventType::Blur || e.Type == EventType::Submitted) return SaveSelected();
					return false;
				}
				if (e.Type != EventType::Change) return false;
				switch (field) {
				case Field::RenderingApi: {
					const auto allowed = FunkeBuildProfile::AllowedBackends(profile.Platform);
					if (index >= 0 && index < int(allowed.size())) profile.RenderBackend = allowed[size_t(index)];
					break;
				}
				case Field::BundleAssets: profile.BundleAssets = on; break;
				case Field::CompressBundles: profile.CompressAssetBundles = on; break;
				case Field::Compression: profile.BundleCompression = index == 1 ? AssetBundleCompression::Zstd : AssetBundleCompression::LZ4; break;
				case Field::IncludeDotNet: profile.BundleDotNetRuntime = on; break;
				case Field::TrimDotNet: profile.TrimDotNetRuntime = on; break;
				case Field::Configuration:
					profile.Configuration = index <= 0 ? std::optional<FunkeProject::BuildProfile>() : std::optional<FunkeProject::BuildProfile>(k_Configurations[std::min(index, 3) - 1]);
					break;
				case Field::StatsOverlay: profile.ShowRuntimeStats = OptionalFrom(index); break;
				case Field::LogOverlay: profile.ShowRuntimeLogs = OptionalFrom(index); break;
				case Field::DevConsole: profile.DevConsole = OptionalFrom(index); break;
				case Field::IsolatedPrefs: profile.IsolatedPrefs = on; break;
				default: return false;
				}
				return SaveSelected();
			}

			// "Label=value" as the field's own edit would set it: choices by name, switches on/off, text as is.
			bool Set(std::string_view label, std::string_view value) {
				if (!HasSelection()) return false;
				FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
				const auto choice = [&](std::string_view choices) {
					const auto lines = SplitLines(choices);
					for (size_t i = 0; i < lines.size(); ++i) if (Lower(lines[i]) == Lower(value)) return int(i);
					return -1;
				};
				const bool on = value == "on" || value == "true" || value == "1";
				for (uint32_t f = 0; f < uint32_t(Field::Count); ++f) {
					if (label != FieldLabel(Field(f))) continue;
					UI::Event e{ k_FieldFirst + Key(f) * 8 + 4, UI::EventType::Change, on ? 1.f : 0.f };
					if (Field(f) == Field::Defines) { profile.Defines = ParseDefines(value); return SaveSelected(); }
					const std::string choices = FieldChoices(Field(f), profile);
					if (!choices.empty()) {
						const int index = choice(choices);
						if (index < 0) return false;
						e.Value = float(index);
					}
					return OnField(Field(f), e);
				}
				return false;
			}
			std::string Get(std::string_view label) const {
				if (!HasSelection()) return {};
				const FunkeBuildProfile& p = m_Profiles[size_t(m_Selected)];
				if (label == "Platform") return FunkeBuildProfile::PlatformToString(p.Platform);
				if (label == "Rendering API") return FunkeProject::RenderBackendToString(p.RenderBackend);
				if (label == "Configuration") return p.Configuration ? FunkeProject::BuildProfileToString(*p.Configuration) : "Project Default";
				if (label == "Bundle Assets") return p.BundleAssets ? "on" : "off";
				if (label == "Defines") { std::string out; for (const auto& d : p.Defines) out += (out.empty() ? "" : " ") + d; return out; }
				return {};
			}

			static const char* FieldLabel(Field field) {
				static constexpr const char* k_Labels[] = { "Rendering API", "Bundle Assets", "Compress Bundles", "Compression", "Include .NET Runtime",
					"Trim .NET Runtime", "Configuration", "Defines", "Stats Overlay", "Log Overlay", "Dev Console", "Isolated Player Data" };
				return k_Labels[size_t(field)];
			}
			static std::string FieldChoices(Field field, const FunkeBuildProfile& profile) {
				switch (field) {
				case Field::RenderingApi: {
					std::string out;
					for (auto backend : FunkeBuildProfile::AllowedBackends(profile.Platform)) out += (out.empty() ? "" : "\n") + std::string(FunkeProject::RenderBackendToString(backend));
					return out;
				}
				case Field::Compression: return "LZ4\nZstandard";
				case Field::Configuration: return "Project Default\nDebug\nDevelopment\nRelease";
				case Field::StatsOverlay: case Field::LogOverlay: case Field::DevConsole: return "Project Default\nOn\nOff";
				default: return {};
				}
			}

			// ---- layout ----

			void BuildList(const FunkeProject& project) {
				const Kit::Palette& p = m_Palette;
				const bool selectedActive = HasSelection() && IsActive(m_Profiles[size_t(m_Selected)].Name);
				Widget list{ .Id = k_List, .Parent = k_Columns, .Type = UIKind::Column };
				list.Width = 300;
				list.Gap = 6;
				m_Tree.Add(list);
				Widget header{ .Id = k_ListHeader, .Parent = k_List, .Type = UIKind::Row };
				header.Height = 28;
				header.Gap = 4;
				header.AlignY = .5f;
				m_Tree.Add(header);
				AddText(k_ListTitle, k_ListHeader, "Profiles", p.MutedText);
				Widget fill{ .Id = k_ListFill, .Parent = k_ListHeader, .Type = UIKind::Spacer };
				m_Tree.Add(fill);
				AddIconButton(k_New, k_ListHeader, Kit::Icons::Plus, "New profile");
				AddIconButton(k_Duplicate, k_ListHeader, Kit::Icons::Copy, "Duplicate profile", HasSelection());
				AddIconButton(k_Rename, k_ListHeader, Kit::Icons::Pen, "Rename profile", HasSelection());
				AddIconButton(k_Delete, k_ListHeader, Kit::Icons::Trash, selectedActive ? "Set another profile active before deleting this one." : "Delete profile",
					HasSelection() && !selectedActive);
				Part("button:New", k_New);
				Part("button:Duplicate", k_Duplicate);
				Part("button:Rename", k_Rename);
				Part("button:Delete", k_Delete);
				AddLine(k_ListLine, k_List);
				Widget scroll{ .Id = k_ListScroll, .Parent = k_List, .Type = UIKind::Scroll };
				m_Tree.Add(scroll);
				Widget column{ .Id = k_ListColumn, .Parent = k_ListScroll, .Type = UIKind::Column };
				column.Height = -1;
				column.Gap = 2;
				m_Tree.Add(column);
				if (m_Profiles.empty()) {
					AddText(k_ListEmpty, k_ListColumn, "No profiles yet.", p.Text);
					AddText(k_ListEmpty + 1, k_ListColumn, "Use + to create one.", p.MutedText, 13.5f);
				}
				for (size_t i = 0; i < m_Profiles.size() && i < 1024; ++i) {
					const FunkeBuildProfile& profile = m_Profiles[i];
					const bool selected = int(i) == m_Selected, active = IsActive(profile.Name);
					const Key row = k_ProfileFirst + Key(i) * 16;
					Widget button{ .Id = row, .Parent = k_ListColumn, .Type = UIKind::Button };
					button.Height = 28;
					button.Padding = 7;
					button.Radius = 4;
					button.BorderWidth = -1;
					button.Background = selected ? p.IsGlass() ? p.Highlight : Kit::Fade(p.Accent, 1) : 0x00000001;
					if (selected) button.Options |= UI::Selected;
					m_Tree.Add(button, {}, profile.Name, active ? "Active: builds use this profile" : "Double-click to set active");
					Part("profile:" + profile.Name, row);
					Widget inner{ .Id = row + 1, .Parent = row, .Type = UIKind::Row };
					inner.Gap = 10;
					inner.AlignY = .5f;
					inner.Options = UI::ExcludeSemantics;
					m_Tree.Add(inner);
					Kit::AddIcon(m_Tree, row + 2, row + 1, PlatformIcon(profile.Platform, 18), 18, selected ? p.Text : Kit::Fade(p.Text, 0xa6));
					AddText(row + 3, row + 1, profile.Name, selected ? p.Text : Kit::Fade(p.Text, 0xd0), k_Font, 0);
					if (active) AddBadge(row + 4, row + 1, "Active", p.Accent);
				}
				(void)project;
			}

			// A collapsible section header ("v Title"); returns whether its content shows. Uses keys [id, id + 4).
			bool AddSection(int section, std::string_view title) {
				const Kit::Palette& p = m_Palette;
				const Key id = k_SectionFirst + Key(section) * 8;
				const bool open = !m_Collapsed[section];
				Widget header{ .Id = id, .Parent = k_InspectorColumn, .Type = UIKind::Button };
				header.Height = 30;
				header.Padding = 4;
				header.Radius = 4;
				header.BorderWidth = -1;
				header.Background = 0x00000001;
				m_Tree.Add(header, {}, title, open ? "Collapse" : "Expand");
				Part("section:" + std::string(title), id);
				Widget inner{ .Id = id + 1, .Parent = id, .Type = UIKind::Row };
				inner.Gap = 8;
				inner.AlignY = .5f;
				inner.Options = UI::ExcludeSemantics;
				m_Tree.Add(inner);
				Kit::AddIcon(m_Tree, id + 2, id + 1, open ? Kit::Icons::ChevronDown : Kit::Icons::ChevronRight, 10, p.MutedText, 1.6f);
				AddText(id + 3, id + 1, title, p.Text, k_Font, 0, UI::Bold);
				return open;
			}

			// A row of the inspector: its label and the editor's key (FieldKey + 4).
			Key AddProfileField(Field field, bool dim = false) {
				const Key id = k_FieldFirst + Key(field) * 8;
				AddFieldRow(id, k_InspectorColumn, FieldLabel(field), dim);
				return id + 4;
			}

			void BuildInspector(const FunkeProject& project) {
				const Kit::Palette& p = m_Palette;
				if (!HasSelection()) {
					AddText(k_InspectorEmpty, k_InspectorColumn, "No profile selected.", p.Text);
					AddText(k_InspectorEmpty + 1, k_InspectorColumn, "Select a profile on the left to edit it.", p.MutedText, 13.5f);
					return;
				}
				const FunkeBuildProfile& profile = m_Profiles[size_t(m_Selected)];
				const bool active = IsActive(profile.Name);
				(void)project;

				// Title block: the name large, the platform dim under it, the active state or action at the right.
				Widget block{ .Id = k_TitleBlock, .Parent = k_InspectorColumn, .Type = UIKind::Row };
				block.Height = -1;
				block.AlignY = .5f;
				block.Gap = 8;
				m_Tree.Add(block);
				Widget title{ .Id = k_TitleColumn, .Parent = k_TitleBlock, .Type = UIKind::Column };
				title.Height = -1;
				title.Gap = 2;
				m_Tree.Add(title);
				AddText(k_Name, k_TitleColumn, profile.Name, p.Text, 19.5f, 0);
				AddText(k_PlatformName, k_TitleColumn, FunkeBuildProfile::PlatformDisplayName(profile.Platform), p.MutedText, 13.5f, 0);
				if (active) AddBadge(k_ActiveBadge, k_TitleBlock, "Active", p.Accent);
				else AddButton(k_SetActive, k_TitleBlock, "Set Active", true, true, -1, "Use this profile for builds (or double-click it in the list).");

				if (AddSection(TargetPlatform, "Target Platform")) BuildTiles(profile);
				BuildPackage(profile);

				if (AddSection(Rendering, "Rendering")) {
					const auto allowed = FunkeBuildProfile::AllowedBackends(profile.Platform);
					const int selected = int(std::find(allowed.begin(), allowed.end(), profile.RenderBackend) - allowed.begin());
					AddDropdown(AddProfileField(Field::RenderingApi), k_FieldFirst + Key(Field::RenderingApi) * 8 + 2,
						FieldChoices(Field::RenderingApi, profile), selected, true, "Backends this platform supports.");
				}
				if (AddSection(AssetPackaging, "Asset Packaging")) {
					AddSwitch(AddProfileField(Field::BundleAssets), k_FieldFirst + Key(Field::BundleAssets) * 8 + 2, profile.BundleAssets, true,
						"Packs project and engine assets into bundles loaded directly at runtime. StreamingAssets remain loose for direct file access.");
					AddSwitch(AddProfileField(Field::CompressBundles, !profile.BundleAssets), k_FieldFirst + Key(Field::CompressBundles) * 8 + 2,
						profile.CompressAssetBundles, profile.BundleAssets, "Reduces bundle size with lossless compression. Files are decompressed when loaded.");
					const bool compression = profile.BundleAssets && profile.CompressAssetBundles;
					AddDropdown(AddProfileField(Field::Compression, !compression), k_FieldFirst + Key(Field::Compression) * 8 + 2, "LZ4\nZstandard",
						profile.BundleCompression == AssetBundleCompression::Zstd ? 1 : 0, compression,
						"LZ4 favors loading speed. Zstandard usually produces smaller bundles.");
				}
				if (AddSection(Testing, "Configuration & Testing")) {
					const auto parentOf = [](Field f) { return k_FieldFirst + Key(f) * 8 + 2; };
					if (profile.Platform == BuildPlatform::Windows || profile.Platform == BuildPlatform::Linux || profile.Platform == BuildPlatform::MacOS) {
						AddSwitch(AddProfileField(Field::IncludeDotNet), parentOf(Field::IncludeDotNet), profile.BundleDotNetRuntime, true,
							"Includes the installed .NET runtime so players do not need to install .NET.");
						if (profile.BundleDotNetRuntime)
							AddSwitch(AddProfileField(Field::TrimDotNet), parentOf(Field::TrimDotNet), profile.TrimDotNetRuntime, true,
								"Leaves out the parts of .NET the game's scripts and packages never use (about 70 MB less).");
					}
					AddDropdown(AddProfileField(Field::Configuration), parentOf(Field::Configuration), FieldChoices(Field::Configuration, profile),
						profile.Configuration ? ConfigurationIndex(*profile.Configuration) + 1 : 0, true,
						"Project Default uses the Configuration chosen in the Build window. Debug ships debug binaries and symbols.");
					std::string joined;
					for (const std::string& define : profile.Defines) joined += (joined.empty() ? "" : " ") + define;
					AddField(AddProfileField(Field::Defines), parentOf(Field::Defines), joined, "e.g. FUNKE_TEST DEMO");
					AddDropdown(AddProfileField(Field::StatsOverlay), parentOf(Field::StatsOverlay), "Project Default\nOn\nOff", OptionalIndex(profile.ShowRuntimeStats), true,
						"Frame stats: F6. Project Default: on unless the build is Release.");
					AddDropdown(AddProfileField(Field::LogOverlay), parentOf(Field::LogOverlay), "Project Default\nOn\nOff", OptionalIndex(profile.ShowRuntimeLogs), true,
						"Log window: F7. Project Default: on unless the build is Release.");
					AddDropdown(AddProfileField(Field::DevConsole), parentOf(Field::DevConsole), "Project Default\nOn\nOff", OptionalIndex(profile.DevConsole), true,
						"Console: F9; physics overlay: F8. Project Default: on unless the build is Release.");
					AddSwitch(AddProfileField(Field::IsolatedPrefs), parentOf(Field::IsolatedPrefs), profile.IsolatedPrefs, true,
						"PlayerPrefs and SaveData go to Profiles/" + profile.GetPrefsProfileName() + " inside the game's data folder.");
				}
			}

			void BuildTiles(const FunkeBuildProfile& profile) {
				const Kit::Palette& p = m_Palette;
				const auto platforms = FunkeBuildProfile::AllPlatforms();
				const int columns = std::max(1, m_TileColumns);
				for (size_t start = 0, row = 0; start < platforms.size(); start += size_t(columns), ++row) {
					const Key line = k_TileRows + Key(row) * 8;
					Widget r{ .Id = line, .Parent = k_InspectorColumn, .Type = UIKind::Row };
					r.Height = 44;
					r.Gap = 8;
					m_Tree.Add(r);
					for (int c = 0; c < columns; ++c) {
						const size_t i = start + size_t(c);
						if (i >= platforms.size()) {
							Widget spacer{ .Id = line + 1 + Key(c), .Parent = line, .Type = UIKind::Spacer };
							m_Tree.Add(spacer);
							continue;
						}
						const BuildPlatform platform = platforms[i];
						const bool chosen = profile.Platform == platform, available = BuildPlatformSupport::IsAvailable(platform);
						const Key tile = k_TileFirst + Key(i) * 16;
						Widget button{ .Id = tile, .Parent = line, .Type = UIKind::Button };
						button.Padding = 8;
						button.Radius = 4;
						button.Background = p.IsGlass() ? (chosen ? p.Highlight : p.Surface) : chosen ? Kit::Fade(p.Accent, 0x18) : 0x00000001u;
						button.BorderWidth = 1;
						button.BorderColor = chosen ? p.Accent : p.Line;
						if (chosen) { button.Options |= UI::Selected; button.Style |= UI::CustomSelection; }
						m_Tree.Add(button, {}, FunkeBuildProfile::PlatformDisplayName(platform),
							available ? std::string_view() : std::string_view(m_Reasons[platform] = BuildPlatformSupport::UnavailableReason(platform)));
						Part("tile:" + std::string(FunkeBuildProfile::PlatformToString(platform)), tile);
						Widget inner{ .Id = tile + 1, .Parent = tile, .Type = UIKind::Row };
						inner.Gap = 10;
						inner.AlignY = .5f;
						inner.Options = UI::ExcludeSemantics;
						m_Tree.Add(inner);
						Kit::AddIcon(m_Tree, tile + 2, tile + 1, PlatformIcon(platform, 22), 22, available ? p.Text : Kit::Fade(p.Text, 0x73));
						Widget text{ .Id = tile + 3, .Parent = tile + 1, .Type = UIKind::Column };
						text.Height = -1;
						text.Gap = 0;
						text.AlignY = .5f;
						m_Tree.Add(text);
						AddText(tile + 4, tile + 3, FunkeBuildProfile::PlatformDisplayName(platform), available ? p.Text : p.MutedText, k_Font, 0);
						if (!available) AddText(tile + 5, tile + 3, "Not installed", Kit::Fade(p.MutedText, 0xb0), 12.5f, 0);
					}
				}
				if (!BuildPlatformSupport::IsAvailable(profile.Platform))
					AddWrapped(k_PlatformWarning, k_InspectorColumn, BuildPlatformSupport::UnavailableReason(profile.Platform), p.Warning);
			}

			// The installed platform package of a non-desktop target: its requirement check and its builder's options.
			void BuildPackage(const FunkeBuildProfile& profile) {
				const Kit::Palette& p = m_Palette;
				const std::optional<PlatformPackageInfo> package = BuildPlatformSupport::GetPackage(profile.Platform);
				m_OptionKeys.clear();
				if (!package) return;
				PackageState& state = m_Packages[profile.Platform];
				if (state.Name != package->Name) { state = PackageState{}; state.Name = package->Name; }
				if (!state.Described && !state.DescribeTask.valid())
					state.DescribeTask = std::async(std::launch::async, [info = *package] { return PlatformBuilder::Describe(info); });
				if (!state.Checked && !state.CheckTask.valid())
					state.CheckTask = std::async(std::launch::async, [info = *package] { return PlatformBuilder::Check(info); });
				if (AddSection(PlatformPackage, "Platform Package")) {
					AddText(k_Package, k_InspectorColumn, package->Name + " " + package->Version, p.Text);
					AddText(k_Package + 1, k_InspectorColumn, Path::ToUtf8(package->Directory), p.MutedText, 13);
					Key line = k_Package + 2;
					if (state.CheckTask.valid()) AddText(line++, k_InspectorColumn, "Checking build requirements...", p.Info, 13.5f);
					else if (state.Checked) {
						const PlatformBuilder::CheckResult& check = *state.Checked;
						if (!check.Ran) AddWrapped(line++, k_InspectorColumn, check.Error, p.Error);
						else if (check.Issues.empty()) AddText(line++, k_InspectorColumn, "All build requirements are installed.", p.Success, 13.5f);
						for (const auto& issue : check.Issues) {
							if (line >= k_CheckAgain - 1) break;
							AddWrapped(line++, k_InspectorColumn, issue.Message, issue.Severity == "error" ? p.Error : p.Warning);
							if (!issue.Fix.empty() && line < k_CheckAgain - 1) AddWrapped(line++, k_InspectorColumn, issue.Fix, p.MutedText, 13);
						}
						Widget row{ .Id = k_CheckAgain - 1, .Parent = k_InspectorColumn, .Type = UIKind::Row };
						row.Height = k_RowHeight;
						m_Tree.Add(row);
						AddButton(k_CheckAgain, k_CheckAgain - 1, "Check Again", false, true, -1, "Run the platform builder's requirement check again.");
					}
				}
				if (AddSection(PlatformOptions, "Platform Options")) {
					// Options the builder describes first, then extra keys already in the .build file.
					std::vector<std::pair<std::string, std::string>> rows;
					if (state.Described && state.Described->Ran) rows = state.Described->Options;
					for (const auto& [key, value] : profile.PlatformOptions)
						if (std::none_of(rows.begin(), rows.end(), [&](const auto& r) { return r.first == key; })) rows.emplace_back(key, std::string());
					if (rows.empty()) AddText(k_OptionFirst - 1, k_InspectorColumn, state.DescribeTask.valid() ? "Loading options..." : "This platform has no options.", p.MutedText, 13.5f);
					for (size_t i = 0; i < rows.size() && i < 256; ++i) {
						const auto& [key, help] = rows[i];
						m_OptionKeys.push_back(key);
						const Key id = k_OptionFirst + Key(i) * 8;
						AddFieldRow(id, k_InspectorColumn, key);
						const auto it = std::find_if(profile.PlatformOptions.begin(), profile.PlatformOptions.end(), [&](const auto& o) { return o.first == key; });
						const bool secret = key.find("assword") != std::string::npos;
						AddField(id + 4, id + 2, it != profile.PlatformOptions.end() ? it->second : std::string(), secret ? "env:VARIABLE_NAME" : "");
						(void)help;
					}
				}
			}

			std::vector<FunkeBuildProfile> m_Profiles;
			int m_Selected = -1, m_TileColumns = 3, m_LastClickRow = -1;
			double m_LastClickTime = -1;
			float m_ScanClock = 0;
			std::string m_Signature, m_Status;
			bool m_StatusError = false;
			std::map<int, bool> m_Collapsed;
			std::map<BuildPlatform, PackageState> m_Packages;
			std::map<BuildPlatform, std::string> m_Reasons;
			std::vector<std::string> m_OptionKeys;
		};

		std::unique_ptr<BuildWindow> s_Build;
		std::unique_ptr<ProfilesWindow> s_Profiles;

		ToolWindow* Find(Kind kind) {
			ToolWindow* window = kind == Kind::Build ? static_cast<ToolWindow*>(s_Build.get()) : static_cast<ToolWindow*>(s_Profiles.get());
			return window && window->IsOpen() ? window : nullptr;
		}
	}

	void SetHost(Host host) { s_Host = std::move(host); }

	void Open(Kind kind, const Kit::Palette& palette, float scale) {
		s_Palette = palette;
		s_Scale = scale;
		bool opened = false;
		if (kind == Kind::Build) {
			if (!s_Build) s_Build = std::make_unique<BuildWindow>();
			opened = s_Build->OpenWindow(palette, scale, 1120, 720);
			if (!opened) s_Build.reset();
		} else {
			if (!s_Profiles) s_Profiles = std::make_unique<ProfilesWindow>();
			opened = s_Profiles->OpenWindow(palette, scale, 1120, 760);
			if (!opened) s_Profiles.reset();
		}
		if (!opened) FNK_CORE_WARN_TAG("UIEditor", "The {} window could not be opened (no OS windows on this platform, or no project)",
			kind == Kind::Build ? "Build" : "Build Profiles");
	}

	void Close(Kind kind) {
		if (kind == Kind::Build) s_Build.reset();
		else s_Profiles.reset();
	}

	bool IsOpen(Kind kind) { return Find(kind) != nullptr; }
	bool IsBuilding() { return s_Job.Running; }

	bool StartCommandLineBuild(const std::string& profile, const std::string& directory, std::string& error) {
		const auto* loaded = ProjectManager::GetCurrentProject();
		if (!loaded || s_Job.Running) { error = "A loaded project and an idle builder are required."; return false; }
		// Keep one-off command-line overrides out of the user's project settings.
		FunkeProject snapshot = *loaded;
		SeedMissingProfiles(snapshot);
		snapshot.ActiveBuildProfileName = GameBuilder::ResolveProfileName(snapshot, profile, std::nullopt, error);
		if (snapshot.ActiveBuildProfileName.empty()) return false;
		GameBuilder::Request request;
		if (!GameBuilder::Prepare(snapshot, request, error)) return false;
		request.OutputDirectory = directory.empty() ? GameBuilder::DefaultOutputDirectory(snapshot, snapshot.ActiveBuildProfileName) : directory;
		QueueBuild(std::move(request), false, true);
		return true;
	}

	bool GetProgress(float& progress, std::string& stage) {
		if (!s_Job.Running) return false;
		std::lock_guard lock(s_Job.Mutex);
		progress = s_Job.Progress;
		stage = s_Job.Stage;
		return true;
	}

	void Update(float deltaSeconds, const Kit::Palette& palette, float scale) {
		s_Palette = palette;
		s_Scale = scale;
		PollBuild();
		if (s_Build) { s_Build->Update(deltaSeconds, palette, scale); if (!s_Build->IsOpen()) s_Build.reset(); }
		if (s_Profiles) { s_Profiles->Update(deltaSeconds, palette, scale); if (!s_Profiles->IsOpen()) s_Profiles.reset(); }
	}

	bool RunCommand(std::string_view line, std::string& result) {
		if (!line.starts_with("build.")) return false;
		const std::string_view command = line.substr(6);
		const size_t space = command.find(' ');
		const std::string_view verb = command.substr(0, space);
		std::string_view rest = space == std::string_view::npos ? std::string_view() : command.substr(space + 1);
		// Commands act on the Build window unless the line starts with "profiles".
		Kind kind = Kind::Build;
		if (rest.starts_with("profiles")) { kind = Kind::Profiles; rest = rest.substr(std::min(rest.size(), size_t(9))); }
		if (verb == "open") { Open(kind, s_Palette, s_Scale); result = IsOpen(kind) ? "open" : "not opened"; }
		else if (verb == "job") {
			std::lock_guard lock(s_Job.Mutex);
			result = std::string(s_Job.Running ? "running" : s_Job.Finished ? (s_Job.Succeeded ? "succeeded" : "failed") : "idle") + " " + s_Job.Stage
				+ (s_Job.ExecutablePath.empty() ? "" : " exe=" + s_Job.ExecutablePath);
		}
		else if (ToolWindow* window = Find(kind); !window) result = "the window is not open";
		else if (verb == "close") { Close(kind); result = "closed"; }
		else if (verb == "parts") result = window->DescribeParts();
		else if (verb == "click") result = window->QueueClick(rest) ? "ok" : "no part " + std::string(rest);
		else if (verb == "rclick") result = window->QueueClick(rest, true) ? "ok" : "no part " + std::string(rest);
		else if (verb == "type") result = window->Type(rest) ? "ok" : "no window";
		else if (verb == "shot") result = window->Capture(std::string(rest)) ? "requested" : "no window";
		else if (verb == "dialog") result = window->PressDialog(std::atoi(std::string(rest).c_str())) ? "ok" : "no dialog";
		else if (verb == "dialog.text") result = window->SetDialogText(rest) ? "ok" : "no dialog field";
		else if (verb == "menu.choose") result = window->ChooseMenu(std::atoi(std::string(rest).c_str())) ? "ok" : "no menu entry";
		else if (verb == "menu.items") result = window->MenuText();
		else if (!(kind == Kind::Build ? s_Build->Command(verb, rest, result) : s_Profiles->Command(verb, rest, result))) result = "unknown build command";
		FNK_CORE_INFO_TAG("UIEditor", "build.{}{}: {}", verb, kind == Kind::Profiles ? " profiles" : "", result);
		return true;
	}

	void Shutdown() {
		s_Build.reset();
		s_Profiles.reset();
		if (s_Job.Running && s_Job.Future.valid()) {
			FNK_CORE_INFO_TAG("UIEditor", "Waiting for the running build to finish");
			// Finished quietly: no game launch and no folder opened while the shell goes away.
			try { s_Job.Future.get(); } catch (...) {}
			s_Job.Running = false;
		}
		Unsubscribe();
		s_Host = {};
	}
}
