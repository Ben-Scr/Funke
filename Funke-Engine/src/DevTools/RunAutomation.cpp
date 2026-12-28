#include "pch.hpp"
#include "DevTools/RunAutomation.hpp"

#include "Core/Application.hpp"
#include "Core/KeyCode.hpp"
#include "Core/Log.hpp"
#include "Core/Platform/SDLInputMapping.hpp"
#include "Core/Window.hpp"
#include "Core/Time.hpp"
#include "DevTools/DevConsole.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#ifdef FUNKE_PROFILER_ENABLED
#include "Profiling/HeapTrace.hpp"
#endif
#include "Profiling/Profiler.hpp"
#include "Utils/CharConv.hpp"
#include "Utils/StringHelper.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <array>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>

namespace Funke {

	namespace {
		class FrameTrace {
		public:
			explicit FrameTrace(std::filesystem::path path) : m_Path(std::move(path)) {
				if (std::filesystem::exists(m_Path)) throw std::runtime_error("Frame trace output already exists");
				int frames = 600;
				if (const char* value = std::getenv("FUNKE_FRAME_TRACE_FRAMES")) frames = std::stoi(value);
				if (frames < 1 || frames > 3600) throw std::runtime_error("Frame trace limit must be 1..3600");
				m_Rows.resize(static_cast<size_t>(frames));
				if (const char* value = std::getenv("FUNKE_FRAME_TRACE_STARTUP"))
					m_IncludeStartup = std::string_view(value) == "1";
			}
			~FrameTrace() { Finish(); }
			void Begin(bool ready) {
				if (m_Finished || (!m_Started && !ready && !m_IncludeStartup)) return;
				if (!m_Started) {
					Profiler::SetFrameCaptureEnabled(true);
					Profiler::ConsumeFrameSamples(m_Metrics);
					m_Started = true;
				}
				const auto now = Clock::now();
				if (m_Count) m_Rows[m_Count - 1].IntervalMs = Milliseconds(now - m_Start);
				m_Start = now;
				m_FrameActive = true;
			}
			void End() {
				if (!m_FrameActive || m_Finished) return;
				m_FrameActive = false;
				auto& row = m_Rows[m_Count];
				row.WorkMs = Milliseconds(Clock::now() - m_Start);
				row.Frame = Time::GetFrameCount();
				row.Playing = Application::GetIsPlaying();
				row.Paused = Application::IsPaused() || Application::IsGameplayPaused();
				Profiler::ConsumeFrameSamples(m_Metrics);
				if (m_Metrics.size() > row.Metrics.size()) {
					FNK_CORE_ERROR_TAG("FrameTrace", "Metric capacity exceeded; capture is incomplete");
					Finish();
					return;
				}
				for (size_t i = 0; i < m_Metrics.size(); ++i) row.Metrics[i] = { m_Metrics[i].Sum, m_Metrics[i].Calls };
				if (++m_Count == m_Rows.size()) Finish();
			}
			void Finish() noexcept {
				if (m_Finished) return;
				m_Finished = true;
				if (m_Started) Profiler::SetFrameCaptureEnabled(false);
				try {
					if (!m_Path.parent_path().empty()) std::filesystem::create_directories(m_Path.parent_path());
					std::ofstream file(m_Path);
					file.imbue(std::locale::classic());
					file << std::setprecision(12) << "frame,interval_ms,work_ms,playing,paused";
					for (const auto& metric : m_Metrics) file << ',' << metric.Name << ".sum," << metric.Name << ".calls";
					file << '\n';
					for (size_t index = 0; index < m_Count; ++index) {
						const auto& row = m_Rows[index];
						file << row.Frame << ',';
						if (row.IntervalMs >= 0) file << row.IntervalMs;
						file << ',' << row.WorkMs << ',' << row.Playing << ',' << row.Paused;
						for (size_t i = 0; i < m_Metrics.size() && i < row.Metrics.size(); ++i)
							file << ',' << row.Metrics[i].Sum << ',' << row.Metrics[i].Calls;
						file << '\n';
					}
					if (!file.good()) throw std::runtime_error("Cannot write frame trace");
					FNK_CORE_INFO_TAG("FrameTrace", "Wrote {} frames to {}", m_Count, Path::ToUtf8(m_Path));
				} catch (const std::exception& error) { FNK_CORE_ERROR_TAG("FrameTrace", "{}", error.what()); }
			}
		private:
			using Clock = std::chrono::steady_clock;
			static double Milliseconds(Clock::duration value) { return std::chrono::duration<double, std::milli>(value).count(); }
			struct Counter { double Sum = 0; uint64_t Calls = 0; };
			struct Row {
				uint64_t Frame = 0;
				double IntervalMs = -1, WorkMs = 0;
				bool Playing = false, Paused = false;
				std::array<Counter, 256> Metrics{};
			};
			std::filesystem::path m_Path;
			std::vector<Row> m_Rows;
			std::vector<ProfilerFrameSample> m_Metrics;
			Clock::time_point m_Start{};
			size_t m_Count = 0;
			bool m_IncludeStartup = false;
			bool m_Started = false, m_FrameActive = false, m_Finished = false;
		};
		std::unique_ptr<FrameTrace> g_FrameTrace;
		std::deque<std::string> g_QueuedText;

		struct PendingRelease {
			RunAutomation::Step::Kind Type;
			int Code = 0;
			Vec2 Position{ -1.0f };
			int64_t Finger = 0;
		};

		struct State {
			RunAutomation::Options Options;
			std::vector<RunAutomation::Step> Steps;
			std::vector<bool> Done;
			std::vector<PendingRelease> Releases;
			std::vector<PendingRelease> Held;
			float FixedStep = 0.0f;
			float FixedStepOverride = 0.0f;
			// The finger SDL's touch-to-mouse emulation would follow; -1 while no finger is down.
			int64_t MouseFinger = -1;
			double ClockSeconds = 0.0;
			int64_t ClockFrame = 0;
			bool Active = false;
			bool Background = false;
			bool FrameActive = false;
			bool ExecRan = false;
			bool WarnedHeadless = false;
			bool ScriptOwnsInput = false; // an input script with input steps is still running
		};
		State g_State;

		bool ParseDouble(std::string_view text, double& out) {
			const char* begin = text.data();
			const char* end = text.data() + text.size();
			const auto result = CharConv::ParseFloat(begin, end, out);
			return result.ec == std::errc{} && result.ptr == end && std::isfinite(out);
		}


		bool IsDue(const RunAutomation::Moment& at) {
			if (at.Frame >= 0) return g_State.ClockFrame >= at.Frame;
			// Half a microsecond of slack so "1s" at a 1/60 step lands on frame 60, not 61.
			return g_State.ClockSeconds + 5e-7 >= at.Seconds;
		}

		std::string ScreenshotName(const RunAutomation::Moment& at) {
			std::string name = "at-" + (at.Text.empty() ? std::to_string(at.Frame >= 0 ? at.Frame : static_cast<int64_t>(at.Seconds)) : at.Text);
			for (char& c : name) {
				if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '.' && c != '_') c = '_';
			}
			return name + ".png";
		}

		SDL_Window* NativeWindow() {
			Window* window = Application::GetWindow();
			return window ? window->GetNativeWindow() : nullptr;
		}

		Vec2 ToWindowPixels(SDL_Window* window, Vec2 normalized) {
			int width = 0, height = 0;
			SDL_GetWindowSize(window, &width, &height);
			return { normalized.x * static_cast<float>(width), normalized.y * static_cast<float>(height) };
		}

		// Marks an event as ours, so BlocksEvent can tell it from the real device's.
		constexpr Uint32 k_ScriptedEventTag = 0x464E4B45;

		void PushScripted(SDL_Event& event) {
			event.common.reserved = k_ScriptedEventTag;
			SDL_PushEvent(&event);
		}

		bool IsInputStep(RunAutomation::Step::Kind kind) {
			using Kind = RunAutomation::Step::Kind;
			return kind != Kind::Command && kind != Kind::Screenshot && kind != Kind::Log && kind != Kind::Quit;
		}

		void PushKey(SDL_Window* window, int keyCode, bool down) {
			const int scancode = SDLInputMapping::ScancodeFromKeyCode(keyCode);
			if (scancode < 0) return;
			SDL_Event event{};
			event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
			event.key.timestamp = SDL_GetTicksNS();
			event.key.windowID = SDL_GetWindowID(window);
			event.key.scancode = static_cast<SDL_Scancode>(scancode);
			event.key.key = SDL_GetKeyFromScancode(event.key.scancode, SDL_KMOD_NONE, false);
			event.key.down = down;
			PushScripted(event);
		}

		void PushMouseMove(SDL_Window* window, Vec2 normalized) {
			const Vec2 pixels = ToWindowPixels(window, normalized);
			SDL_Event event{};
			event.type = SDL_EVENT_MOUSE_MOTION;
			event.motion.timestamp = SDL_GetTicksNS();
			event.motion.windowID = SDL_GetWindowID(window);
			event.motion.x = pixels.x;
			event.motion.y = pixels.y;
			PushScripted(event);
		}

		void PushMouseButton(SDL_Window* window, int button, Vec2 normalized, bool down) {
			static constexpr uint8_t k_SdlButtons[] = { SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT, SDL_BUTTON_MIDDLE };
			SDL_Event event{};
			event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
			event.button.timestamp = SDL_GetTicksNS();
			event.button.windowID = SDL_GetWindowID(window);
			event.button.button = k_SdlButtons[std::clamp(button, 0, 2)];
			event.button.down = down;
			event.button.clicks = 1;
			if (normalized.x >= 0.0f) {
				const Vec2 pixels = ToWindowPixels(window, normalized);
				event.button.x = pixels.x;
				event.button.y = pixels.y;
			}
			else {
				SDL_GetMouseState(&event.button.x, &event.button.y);
			}
			PushScripted(event);
		}

		void PushTouch(SDL_Window* window, int64_t finger, Vec2 normalized, SDL_EventType type) {
			SDL_Event event{};
			event.type = type;
			event.tfinger.timestamp = SDL_GetTicksNS();
			event.tfinger.windowID = SDL_GetWindowID(window);
			event.tfinger.touchID = 1; // a virtual touch screen; the engine keys fingers by touch and finger id
			event.tfinger.fingerID = static_cast<SDL_FingerID>(finger + 1);
			event.tfinger.x = std::clamp(normalized.x, 0.0f, 1.0f);
			event.tfinger.y = std::clamp(normalized.y, 0.0f, 1.0f);
			event.tfinger.pressure = type == SDL_EVENT_FINGER_UP ? 0.0f : 1.0f;
			PushScripted(event);

			// A real touch screen's first finger also drives the mouse (SDL's touch emulation), which is what UI
			// buttons and scroll views listen to; pushed finger events skip that emulation, so mirror it here.
			if (type == SDL_EVENT_FINGER_DOWN && g_State.MouseFinger < 0) g_State.MouseFinger = finger;
			if (finger != g_State.MouseFinger) return;
			const Vec2 clamped{ std::clamp(normalized.x, 0.0f, 1.0f), std::clamp(normalized.y, 0.0f, 1.0f) };
			PushMouseMove(window, clamped);
			if (type == SDL_EVENT_FINGER_DOWN) PushMouseButton(window, 0, clamped, true);
			else if (type == SDL_EVENT_FINGER_UP) {
				PushMouseButton(window, 0, clamped, false);
				g_State.MouseFinger = -1;
			}
		}

		void RunStep(const RunAutomation::Step& step) {
			using Kind = RunAutomation::Step::Kind;
			using Action = RunAutomation::Step::Action;
			switch (step.Type) {
			case Kind::Command:
				DevConsole::Execute(step.Text);
				return;
			case Kind::Screenshot:
				ScreenCapture::Request(step.Text.empty() ? ScreenshotName(step.At) : step.Text);
				return;
			case Kind::Log:
				FNK_CORE_INFO_TAG("Automation", "[{}] {}", step.At.Text, step.Text);
				return;
			case Kind::Quit:
				FNK_CORE_INFO_TAG("Automation", "Quit at frame {} ({:.3f}s).", g_State.ClockFrame, g_State.ClockSeconds);
				Application::RequestQuit();
				return;
			default:
				break;
			}

			SDL_Window* window = NativeWindow();
			if (!window) {
				if (!g_State.WarnedHeadless) FNK_CORE_WARN_TAG("Automation", "No window: scripted input is skipped.");
				g_State.WarnedHeadless = true;
				return;
			}
			const bool press = step.Act == Action::Press;
			if (step.Type == Kind::Key || step.Type == Kind::MouseButton || step.Type == Kind::Touch || step.Type == Kind::GamepadButton) {
				std::erase_if(g_State.Held, [&](const auto& held) { return held.Type == step.Type && held.Code == step.Code && held.Finger == step.Finger; });
				if (step.Act != Action::Up) g_State.Held.push_back({ step.Type, step.Code, step.Position, step.Finger });
			}
			switch (step.Type) {
			case Kind::Scroll:
				if (step.Position.x >= 0.0f) PushMouseMove(window, step.Position);
				{
					SDL_Event event{}; event.type = SDL_EVENT_MOUSE_WHEEL;
					event.wheel.windowID = SDL_GetWindowID(window);
					event.wheel.x = step.Delta.x; event.wheel.y = step.Delta.y;
					PushScripted(event);
				}
				break;
			case Kind::Preedit:
			case Kind::Text: {
				// SDL queues the pointer; TakeDueSteps' temporary strings die before PollEvents.
				g_QueuedText.push_back(step.Text);
				SDL_Event event{};
				if (step.Type == Kind::Preedit) {
					event.type = SDL_EVENT_TEXT_EDITING;
					event.edit.windowID = SDL_GetWindowID(window);
					event.edit.text = g_QueuedText.back().c_str();
					event.edit.start = -1;
				} else {
					event.type = SDL_EVENT_TEXT_INPUT;
					event.text.windowID = SDL_GetWindowID(window);
					event.text.text = g_QueuedText.back().c_str();
				}
				PushScripted(event);
				break;
			}
			case Kind::Drop: {
				// The same events SDL sends for an OS drag; the strings live in g_QueuedText until PollEvents reads them.
				const Vec2 pixels = ToWindowPixels(window, step.Position);
				auto push = [&](SDL_EventType type, const char* data) {
					SDL_Event event{};
					event.type = type;
					event.drop.timestamp = SDL_GetTicksNS();
					event.drop.windowID = SDL_GetWindowID(window);
					event.drop.x = pixels.x;
					event.drop.y = pixels.y;
					event.drop.data = data;
					PushScripted(event);
				};
				if (step.Code == 2) { push(SDL_EVENT_DROP_COMPLETE, nullptr); break; }
				push(SDL_EVENT_DROP_BEGIN, nullptr);
				push(SDL_EVENT_DROP_POSITION, nullptr);
				if (step.Code == 1) break;
				size_t start = 0;
				while (start < step.Text.size()) {
					size_t end = step.Text.find('\n', start);
					if (end == std::string::npos) end = step.Text.size();
					g_QueuedText.push_back(step.Text.substr(start, end - start));
					push(SDL_EVENT_DROP_FILE, g_QueuedText.back().c_str());
					start = end + 1;
				}
				push(SDL_EVENT_DROP_COMPLETE, nullptr);
				break;
			}
			case Kind::GamepadConnect:
				if (Window::ConnectAutomationGamepad(static_cast<int>(step.Finger)) < 0) FNK_CORE_ERROR_TAG("Automation", "Synthetic gamepad connection failed");
				break;
			case Kind::GamepadDisconnect: Window::DisconnectAutomationGamepad(static_cast<int>(step.Finger)); break;
			case Kind::GamepadButton:
				if (!Window::InjectGamepadButton(step.Code, step.Act != Action::Up, static_cast<int>(step.Finger))) FNK_CORE_ERROR_TAG("Automation", "Synthetic gamepad is not connected");
				if (press) g_State.Releases.push_back({ Kind::GamepadButton, step.Code, Vec2{ -1.0f }, step.Finger });
				break;
			case Kind::GamepadAxis:
				if (!Window::InjectGamepadAxis(step.Code, step.Value, static_cast<int>(step.Finger))) FNK_CORE_ERROR_TAG("Automation", "Synthetic gamepad is not connected");
				break;
			case Kind::Key:
				PushKey(window, step.Code, step.Act != Action::Up);
				if (press) g_State.Releases.push_back({ Kind::Key, step.Code });
				break;
			case Kind::MouseMove:
				PushMouseMove(window, step.Position);
				break;
			case Kind::MouseButton:
				if (step.Position.x >= 0.0f) PushMouseMove(window, step.Position);
				PushMouseButton(window, step.Code, step.Position, step.Act != Action::Up);
				if (press) g_State.Releases.push_back({ Kind::MouseButton, step.Code, step.Position });
				break;
			case Kind::Touch: {
				const SDL_EventType type = step.Act == Action::Up ? SDL_EVENT_FINGER_UP
					: step.Act == Action::Move ? SDL_EVENT_FINGER_MOTION : SDL_EVENT_FINGER_DOWN;
				PushTouch(window, step.Finger, step.Position, type);
				if (press) g_State.Releases.push_back({ Kind::Touch, 0, step.Position, step.Finger });
				break;
			}
			default:
				break;
			}
		}

		bool ReadPosition(const Json::Value& value, Vec2& out) {
			if (!value.IsArray() || value.GetArray().size() != 2) return false;
			const auto& array = value.GetArray();
			if (!array[0].IsNumber() || !array[1].IsNumber()) return false;
			out = { static_cast<float>(array[0].AsDoubleOr(0.0)), static_cast<float>(array[1].AsDoubleOr(0.0)) };
			return std::isfinite(out.x) && std::isfinite(out.y);
		}

		bool ValidText(std::string_view value) {
			for (size_t i = 0; i < value.size();) {
				const uint8_t first = static_cast<uint8_t>(value[i++]);
				if (first == 0) return false;
				if (first < 0x80) continue;
				int count = first >= 0xF0 && first <= 0xF4 ? 3 : first >= 0xE0 && first <= 0xEF ? 2 : first >= 0xC2 && first <= 0xDF ? 1 : -1;
				if (count < 0 || i + count > value.size()) return false;
				uint32_t cp = first & ((1u << (6 - count)) - 1);
				const uint32_t minimum = count == 1 ? 0x80 : count == 2 ? 0x800 : 0x10000;
				for (int n = 0; n < count; ++n) {
					const uint8_t next = static_cast<uint8_t>(value[i++]);
					if ((next & 0xC0) != 0x80) return false;
					cp = (cp << 6) | (next & 0x3F);
				}
				if (cp < minimum || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
			}
			return true;
		}

		bool ReadAction(const Json::Value& step, RunAutomation::Step::Action& out, bool allowMove) {
			const Json::Value* value = step.FindMember("action");
			if (!value) return true;
			const std::string action = StringHelper::ToLower(value->AsStringOr());
			if (action == "press" || action == "click" || action == "tap") out = RunAutomation::Step::Action::Press;
			else if (action == "down") out = RunAutomation::Step::Action::Down;
			else if (action == "up") out = RunAutomation::Step::Action::Up;
			else if (allowMove && action == "move") out = RunAutomation::Step::Action::Move;
			else return false;
			return true;
		}
	}

	bool RunAutomation::ParseMoment(std::string_view text, Moment& out) {
		out = Moment{};
		std::string trimmed;
		for (const char c : text) {
			if (!std::isspace(static_cast<unsigned char>(c))) trimmed.push_back(c);
		}
		if (trimmed.empty()) return false;
		out.Text = trimmed;
		const std::string lower = StringHelper::ToLower(trimmed);
		double value = 0.0;
		if (lower.back() == 'f') {
			if (!ParseDouble(std::string_view(lower).substr(0, lower.size() - 1), value) || value < 0.0 || value > 1000000000 || std::floor(value) != value) return false;
			out.Frame = static_cast<int64_t>(value);
			return true;
		}
		std::string_view number = lower;
		double scale = 1.0;
		if (lower.size() > 2 && lower.compare(lower.size() - 2, 2, "ms") == 0) {
			number = std::string_view(lower).substr(0, lower.size() - 2);
			scale = 0.001;
		}
		else if (lower.back() == 's') {
			number = std::string_view(lower).substr(0, lower.size() - 1);
		}
		if (!ParseDouble(number, value) || value < 0.0) return false;
		out.Seconds = value * scale;
		return true;
	}

	int RunAutomation::ParseKeyName(std::string_view name) {
		struct NamedKey { const char* Name; KeyCode Key; };
		static constexpr NamedKey k_Names[] = {
			{ "space", KeyCode::Space }, { "enter", KeyCode::Enter }, { "return", KeyCode::Enter },
			{ "esc", KeyCode::Esc }, { "escape", KeyCode::Esc }, { "tab", KeyCode::Tab },
			{ "backspace", KeyCode::Backspace }, { "insert", KeyCode::Insert }, { "delete", KeyCode::Delete },
			{ "left", KeyCode::Left }, { "right", KeyCode::Right }, { "up", KeyCode::Up },
			{ "down", KeyCode::Bottom }, { "bottom", KeyCode::Bottom },
			{ "leftarrow", KeyCode::Left }, { "rightarrow", KeyCode::Right }, { "uparrow", KeyCode::Up }, { "downarrow", KeyCode::Bottom },
			{ "pageup", KeyCode::PageUp }, { "pagedown", KeyCode::PageDown }, { "home", KeyCode::Home }, { "end", KeyCode::End },
			{ "shift", KeyCode::LeftShift }, { "leftshift", KeyCode::LeftShift }, { "rightshift", KeyCode::RightShift },
			{ "ctrl", KeyCode::LeftControl }, { "control", KeyCode::LeftControl }, { "leftcontrol", KeyCode::LeftControl },
			{ "rightcontrol", KeyCode::RightControl }, { "alt", KeyCode::LeftAlt }, { "leftalt", KeyCode::LeftAlt },
			{ "rightalt", KeyCode::RightAlt }, { "comma", KeyCode::Comma }, { "period", KeyCode::Period },
			{ "minus", KeyCode::Minus }, { "equal", KeyCode::Equal }, { "slash", KeyCode::Slash },
			{ "semicolon", KeyCode::Semicolon }, { "apostrophe", KeyCode::Apostrophe }, { "graveaccent", KeyCode::GraveAccent },
			{ "leftbracket", KeyCode::LeftBracket }, { "rightbracket", KeyCode::RightBracket }, { "backslash", KeyCode::Backslash },
			{ "capslock", KeyCode::CapsLock }, { "pause", KeyCode::Pause },
		};
		const std::string lower = StringHelper::ToLower(name);
		if (lower.empty()) return -1;
		for (const NamedKey& entry : k_Names) {
			if (lower == entry.Name) return static_cast<int>(entry.Key);
		}
		if (lower.size() == 1 && lower[0] >= 'a' && lower[0] <= 'z') return static_cast<int>(KeyCode::A) + (lower[0] - 'a');
		if (lower.size() == 1 && lower[0] >= '0' && lower[0] <= '9') return static_cast<int>(KeyCode::Alpha0) + (lower[0] - '0');
		if (lower.size() == 6 && lower.rfind("alpha", 0) == 0 && std::isdigit(static_cast<unsigned char>(lower[5]))) {
			return static_cast<int>(KeyCode::Alpha0) + (lower[5] - '0');
		}
		if (lower.size() == 3 && lower.rfind("kp", 0) == 0 && std::isdigit(static_cast<unsigned char>(lower[2]))) {
			return static_cast<int>(KeyCode::Kp0) + (lower[2] - '0');
		}
		if (lower.size() >= 2 && lower[0] == 'f') {
			int number = 0;
			const auto result = std::from_chars(lower.data() + 1, lower.data() + lower.size(), number);
			if (result.ec == std::errc{} && result.ptr == lower.data() + lower.size() && number >= 1 && number <= 25) {
				return static_cast<int>(KeyCode::F1) + number - 1;
			}
		}
		return -1;
	}

	int RunAutomation::ParseMouseButton(std::string_view name) {
		const std::string lower = StringHelper::ToLower(name);
		if (lower == "left" || lower == "0") return 0;
		if (lower == "right" || lower == "1") return 1;
		if (lower == "middle" || lower == "2") return 2;
		return -1;
	}

	bool RunAutomation::ParseFixedStep(std::string_view text, float& outSecondsPerFrame) {
		double value = 0.0;
		if (!ParseDouble(text, value) || value <= 0.0) return false;
		outSecondsPerFrame = static_cast<float>(value >= 1.0 ? 1.0 / value : value);
		return true;
	}

	void RunAutomation::SetFixedStepOverride(float secondsPerFrame) {
		g_State.FixedStepOverride = std::max(secondsPerFrame, 0.0f);
	}

	bool RunAutomation::ParseScript(std::string_view json, Script& out, std::string& outError) {
		out = Script{};
		Json::Value root;
		std::string parseError;
		if (!Json::TryParse(json, root, &parseError) || !root.IsObject()) {
			outError = parseError.empty() ? std::string("the script must be a JSON object") : parseError;
			return false;
		}
		if (const Json::Value* fixedStep = root.FindMember("fixedStep")) {
			if (!fixedStep->IsNumber() || !ParseFixedStep(std::to_string(fixedStep->AsDoubleOr(0.0)), out.FixedStep)) {
				outError = "'fixedStep' must be a positive number (frames per second)";
				return false;
			}
		}
		const Json::Value* steps = root.FindMember("steps");
		if (!steps || !steps->IsArray()) {
			outError = "the script needs a 'steps' array";
			return false;
		}
		if (steps->GetArray().size() > 10000) { outError = "at most 10000 input steps are supported"; return false; }
		size_t index = 0;
		for (const Json::Value& entry : steps->GetArray()) {
			++index;
			const std::string where = "step " + std::to_string(index) + ": ";
			if (!entry.IsObject()) {
				outError = where + "must be an object";
				return false;
			}
			Step step;
			if (const Json::Value* frame = entry.FindMember("frame")) {
				const double value = frame->AsDoubleOr(-1.0);
				if (!frame->IsNumber() || !std::isfinite(value) || value < 0.0 || value > 1000000000 || std::floor(value) != value) {
					outError = where + "'frame' must be a whole number >= 0";
					return false;
				}
				step.At.Frame = static_cast<int64_t>(value);
				step.At.Text = std::to_string(step.At.Frame) + "f";
			}
			else if (const Json::Value* at = entry.FindMember("at")) {
				const std::string text = at->IsNumber() ? std::to_string(at->AsDoubleOr(-1.0)) + "s" : at->AsStringOr();
				if (!ParseMoment(text, step.At)) {
					outError = where + "'at' must be a time like 2.5, \"2.5s\", \"500ms\" or a frame like \"120f\"";
					return false;
				}
				if (at->IsNumber()) step.At.Text = at->AsStringOr(Json::Stringify(*at)) + "s";
			}
			else {
				outError = where + "needs 'at' or 'frame'";
				return false;
			}

			if (const auto* scroll = entry.FindMember("scroll")) {
				step.Type = Step::Kind::Scroll;
				step.Position = Vec2{ -1.0f };
				if (!ReadPosition(*scroll, step.Delta) || std::abs(step.Delta.x) > 10000 || std::abs(step.Delta.y) > 10000) { outError = where + "scroll requires two finite deltas within +/-10000"; return false; }
				if (const auto* mouse = entry.FindMember("mouse"); mouse && (!ReadPosition(*mouse, step.Position) || step.Position.x < 0 || step.Position.x > 1 || step.Position.y < 0 || step.Position.y > 1)) { outError = where + "mouse position must be in 0..1"; return false; }
			}
			else if (entry.FindMember("text") || entry.FindMember("preedit")) {
				const auto* text = entry.FindMember("text");
				step.Type = text ? Step::Kind::Text : Step::Kind::Preedit;
				if (!text) text = entry.FindMember("preedit");
				if (!text->IsString() || text->AsStringOr().size() > 4096 || !ValidText(text->AsStringOr())) { outError = where + "text must be valid UTF-8 without NUL, at most 4096 bytes"; return false; }
				step.Text = text->AsStringOr();
			}
			else if (const auto* pad = entry.FindMember("gamepad")) {
				const auto* device = pad->FindMember("device");
				if (!pad->IsObject() || !device || device->AsStringOr() != "funke-test") { outError = where + "gamepad.device must be funke-test"; return false; }
				// Several identical virtual controllers; Finger carries the device index.
				if (const auto* deviceIndex = pad->FindMember("index")) {
					const double value = deviceIndex->AsDoubleOr(NAN);
					if (!std::isfinite(value) || value < 0 || value >= Input::k_MaxGamepads || value != std::floor(value)) { outError = where + "gamepad.index must be an integer in 0..3"; return false; }
					step.Finger = static_cast<int64_t>(value);
				}
				const auto* action = pad->FindMember("action");
				const std::string name = action ? action->AsStringOr() : std::string();
				if (name == "connect") step.Type = Step::Kind::GamepadConnect;
				else if (name == "disconnect") step.Type = Step::Kind::GamepadDisconnect;
				else if (const auto* button = pad->FindMember("button")) {
					static constexpr std::string_view names[] = { "a", "b", "x", "y", "leftbumper", "rightbumper", "back", "start", "guide", "leftthumb", "rightthumb", "dpadup", "dpadright", "dpaddown", "dpadleft" };
					step.Type = Step::Kind::GamepadButton;
					step.Code = -1;
					for (int i = 0; i < std::size(names); ++i) if (names[i] == StringHelper::ToLower(button->AsStringOr())) step.Code = i;
					if (step.Code < 0 || !ReadAction(*pad, step.Act, false)) { outError = where + "unknown gamepad button/action"; return false; }
				}
				else if (const auto* axis = pad->FindMember("axis")) {
					static constexpr std::string_view names[] = { "leftx", "lefty", "rightx", "righty", "lefttrigger", "righttrigger" };
					step.Type = Step::Kind::GamepadAxis;
					step.Code = -1;
					for (int i = 0; i < std::size(names); ++i) if (names[i] == StringHelper::ToLower(axis->AsStringOr())) step.Code = i;
					const auto* value = pad->FindMember("value");
					const double axisValue = value ? value->AsDoubleOr(NAN) : NAN;
					if (step.Code < 0 || !std::isfinite(axisValue) || axisValue < -1 || axisValue > 1) { outError = where + "gamepad axis requires a value in [-1,1]"; return false; }
					step.Value = static_cast<float>(axisValue);
				}
				else { outError = where + "gamepad requires connect, disconnect, button or axis"; return false; }
			}
			else if (const Json::Value* key = entry.FindMember("key")) {
				step.Type = Step::Kind::Key;
				step.Code = ParseKeyName(key->AsStringOr());
				if (step.Code < 0) {
					outError = where + "unknown key '" + key->AsStringOr() + "'";
					return false;
				}
				if (!ReadAction(entry, step.Act, false)) {
					outError = where + "'action' must be press, down or up";
					return false;
				}
			}
			else if (const Json::Value* mouse = entry.FindMember("mouse")) {
				if (!ReadPosition(*mouse, step.Position)) {
					outError = where + "'mouse' must be [x, y] in 0..1 of the window";
					return false;
				}
				if (const Json::Value* button = entry.FindMember("button")) {
					step.Type = Step::Kind::MouseButton;
					step.Code = ParseMouseButton(button->AsStringOr());
					if (step.Code < 0 || !ReadAction(entry, step.Act, false)) {
						outError = where + "'button' must be left, right or middle; 'action' press, down or up";
						return false;
					}
				}
				else {
					step.Type = Step::Kind::MouseMove;
					step.Act = Step::Action::Move;
				}
			}
			else if (const Json::Value* button = entry.FindMember("button")) {
				step.Type = Step::Kind::MouseButton;
				step.Position = Vec2{ -1.0f };
				step.Code = ParseMouseButton(button->AsStringOr());
				if (step.Code < 0 || !ReadAction(entry, step.Act, false)) {
					outError = where + "'button' must be left, right or middle; 'action' press, down or up";
					return false;
				}
			}
			else if (const Json::Value* touch = entry.FindMember("touch")) {
				step.Type = Step::Kind::Touch;
				if (!ReadPosition(*touch, step.Position)) {
					outError = where + "'touch' must be [x, y] in 0..1 of the window";
					return false;
				}
				if (const Json::Value* finger = entry.FindMember("finger")) step.Finger = finger->AsIntOr(0);
				if (!ReadAction(entry, step.Act, true)) {
					outError = where + "'action' must be tap, down, move or up";
					return false;
				}
			}
			else if (const Json::Value* drop = entry.FindMember("drop")) {
				step.Type = Step::Kind::Drop;
				if (!ReadPosition(*drop, step.Position) || step.Position.x < 0 || step.Position.x > 1 || step.Position.y < 0 || step.Position.y > 1) {
					outError = where + "'drop' must be [x, y] in 0..1 of the window";
					return false;
				}
				const std::string action = StringHelper::ToLower(entry.FindMember("action") ? entry.FindMember("action")->AsStringOr() : std::string("drop"));
				step.Code = action == "drop" ? 0 : action == "hover" ? 1 : action == "leave" ? 2 : -1;
				const Json::Value* files = entry.FindMember("files");
				if (files && files->IsArray()) {
					for (const Json::Value& file : files->GetArray()) {
						const std::string path = file.AsStringOr();
						if (path.empty() || path.find('\n') != std::string::npos || !ValidText(path)) { step.Code = -1; break; }
						step.Text += (step.Text.empty() ? "" : "\n") + path;
					}
				}
				if (step.Code < 0 || (step.Code == 0 && step.Text.empty())) {
					outError = where + "a drop needs 'files' (an array of paths) and 'action' drop, hover or leave";
					return false;
				}
			}
			else if (const Json::Value* command = entry.FindMember("command")) {
				step.Type = Step::Kind::Command;
				step.Text = command->AsStringOr();
			}
			else if (const Json::Value* screenshot = entry.FindMember("screenshot")) {
				step.Type = Step::Kind::Screenshot;
				step.Text = screenshot->IsString() ? screenshot->AsStringOr() : std::string();
			}
			else if (const Json::Value* log = entry.FindMember("log")) {
				step.Type = Step::Kind::Log;
				step.Text = log->AsStringOr();
			}
			else if (entry.FindMember("quit")) {
				step.Type = Step::Kind::Quit;
			}
			else {
				outError = where + "needs key, mouse, button, touch, scroll, text, preedit, gamepad, drop, command, screenshot, log or quit";
				return false;
			}
			out.Steps.push_back(std::move(step));
		}
		return true;
	}

	RunAutomation::Options RunAutomation::ParseOptions(int argc, const char* const* argv) {
		Options options;
		int i = 1;
		// `--flag=value` or `--flag value`: the second form used to be dropped silently, so a run with
		// `--quit-at 3s` never quit and looked like a hang.
		auto valueOf = [&](std::string_view arg, std::string_view flag, std::string& out) {
			if (arg == flag && i + 1 < argc && argv[i + 1] && argv[i + 1][0] != '-') {
				out.assign(argv[++i]);
				return true;
			}
			if (arg.size() <= flag.size() + 1 || arg.compare(0, flag.size(), flag) != 0 || arg[flag.size()] != '=') return false;
			out.assign(arg.substr(flag.size() + 1));
			if (out.size() >= 2 && out.front() == '"' && out.back() == '"') out = out.substr(1, out.size() - 2);
			return true;
		};
		for (; i < argc; ++i) {
			if (!argv[i]) continue;
			const std::string_view arg(argv[i]);
			std::string value;
			if (arg == "--background") options.Background = true;
			else if (arg == "--headless") options.Headless = true;
			else if (arg == "--scripted-input-only") options.ScriptedInputOnly = true;
			else if (arg == "--sound") options.Sound = true;
			else if (arg == "--mute") options.Mute = true;
			else if (arg == "--prefs-profile=" || valueOf(arg, "--prefs-profile", value)) {
				options.PrefsProfileOverride = value;
			}
			else if (arg == "--prefs-profile" && i + 1 < argc && argv[i + 1]) {
				options.PrefsProfileOverride = argv[++i];
			}
			else if (valueOf(arg, "--input-script", value)) options.InputScriptPath = value;
			else if (valueOf(arg, "--screenshot-dir", value)) options.ScreenshotDirectory = value;
			else if (valueOf(arg, "--exec", value)) options.Exec = value;
			else if (valueOf(arg, "--fixed-step", value)) {
				if (!ParseFixedStep(value, options.FixedStep)) FNK_CORE_WARN_TAG("Automation", "Ignoring invalid {}", arg);
			}
			else if (valueOf(arg, "--quit-at", value)) {
				Moment moment;
				if (ParseMoment(value, moment)) options.QuitAt = moment;
				else FNK_CORE_WARN_TAG("Automation", "Ignoring invalid {}", arg);
			}
			else if (valueOf(arg, "--screenshot-at", value)) {
				size_t start = 0;
				while (start <= value.size()) {
					const size_t comma = value.find(',', start);
					const std::string part = value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
					Moment moment;
					if (ParseMoment(part, moment)) options.ScreenshotAt.push_back(moment);
					else if (!part.empty()) FNK_CORE_WARN_TAG("Automation", "Ignoring invalid screenshot time '{}'", part);
					if (comma == std::string::npos) break;
					start = comma + 1;
				}
			}
		}
		// Script bindings must see the same profile as the runtime and project.json.
		if (auto& profile = options.PrefsProfileOverride) {
			*profile = FunkeProject::SanitizePrefsProfileName(*profile);
			options.PrefsProfile = !profile->empty();
		}
		return options;
	}

	void RunAutomation::Configure(const Options& options) {
		Reset();
		if (const char* trace = std::getenv("FUNKE_FRAME_TRACE"); trace && *trace) {
			try { g_FrameTrace = std::make_unique<FrameTrace>(Path::FromUtf8(trace)); }
			catch (const std::exception& error) { FNK_CORE_ERROR_TAG("FrameTrace", "{}", error.what()); }
		}
#ifdef FUNKE_PROFILER_ENABLED
		HeapTrace::StartFromEnvironment();
#endif
		g_State.Options = options;
		g_State.FixedStep = options.FixedStep;
		if (!options.ScreenshotDirectory.empty()) ScreenCapture::SetDirectory(options.ScreenshotDirectory);

		if (!options.InputScriptPath.empty()) {
			if (!File::Exists(options.InputScriptPath)) {
				FNK_CORE_ERROR_TAG("Automation", "Input script not found: {}", options.InputScriptPath);
			}
			else {
				Script script;
				std::string error;
				if (ParseScript(File::ReadAllText(options.InputScriptPath), script, error)) {
					g_State.Steps = std::move(script.Steps);
					if (g_State.FixedStep <= 0.0f) g_State.FixedStep = script.FixedStep;
				}
				else {
					FNK_CORE_ERROR_TAG("Automation", "Input script {}: {}", options.InputScriptPath, error);
				}
			}
		}
		for (const Moment& moment : options.ScreenshotAt) {
			Step step;
			step.Type = Step::Kind::Screenshot;
			step.At = moment;
			g_State.Steps.push_back(std::move(step));
		}
		if (options.QuitAt) {
			Step step;
			step.Type = Step::Kind::Quit;
			step.At = *options.QuitAt;
			g_State.Steps.push_back(std::move(step));
		}
		g_State.Done.assign(g_State.Steps.size(), false);
		g_State.Active = !g_State.Steps.empty() || g_State.FixedStep > 0.0f || !options.Exec.empty();
		g_State.Background = options.Background || options.Headless;
		g_State.ScriptOwnsInput = std::any_of(g_State.Steps.begin(), g_State.Steps.end(),
			[](const Step& step) { return IsInputStep(step.Type); });
		if (g_State.Background) {
			SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
			SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED, "0");
			if (!options.Headless) FNK_CORE_INFO_TAG("Automation", "Background run: windows open behind the others and never take focus");
		}
		if (g_State.Active || g_State.Background) {
			// A fullscreen test run that loses focus (another window opens) would minimize, pause and stall its clock.
			SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
		}
		if (g_State.Active) {
			FNK_CORE_INFO_TAG("Automation", "{} scripted step(s), {}, screenshots in {}", g_State.Steps.size(),
				g_State.FixedStep > 0.0f ? fmt::format("fixed step {:.5f}s", g_State.FixedStep) : std::string("real-time steps"),
				ScreenCapture::GetDirectory());
		}
	}

	bool RunAutomation::IsActive() { return g_State.Active; }
	const std::optional<std::string>& RunAutomation::GetPrefsProfileOverride() { return g_State.Options.PrefsProfileOverride; }
	bool RunAutomation::IsBackground() { return g_State.Background; }
	bool RunAutomation::IsHeadless() { return g_State.Options.Headless; }
	bool RunAutomation::IsAutomatedRun() { return g_State.Active || g_State.Background || g_State.Options.PrefsProfile; }
	bool RunAutomation::IsMuted() { return g_State.Options.Mute || (IsAutomatedRun() && !g_State.Options.Sound); }
	bool RunAutomation::IgnoresDeviceInput() { return g_State.Options.ScriptedInputOnly || g_State.ScriptOwnsInput; }
	bool RunAutomation::BlocksEvent(const SDL_Event& event) {
		if (!IgnoresDeviceInput() || event.common.reserved == k_ScriptedEventTag) return false;
		switch (event.type) {
		case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:
		case SDL_EVENT_TEXT_EDITING: case SDL_EVENT_TEXT_INPUT:
		case SDL_EVENT_MOUSE_MOTION: case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP: case SDL_EVENT_MOUSE_WHEEL:
		case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION: case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED:
			return true;
		default:
			return false;
		}
	}
	float RunAutomation::GetFixedStep() { return g_State.FixedStepOverride > 0.0f ? g_State.FixedStepOverride : g_State.FixedStep; }
	double RunAutomation::GetClockSeconds() { return g_State.ClockSeconds; }
	int64_t RunAutomation::GetClockFrame() { return g_State.ClockFrame; }

	std::vector<RunAutomation::Step> RunAutomation::TakeDueSteps() {
		std::vector<Step> due;
		for (size_t i = 0; i < g_State.Steps.size(); ++i) {
			if (g_State.Done[i] || !IsDue(g_State.Steps[i].At)) continue;
			g_State.Done[i] = true;
			due.push_back(g_State.Steps[i]);
		}
		return due;
	}

	void RunAutomation::BeginFrame(bool gameStarted) {
		g_QueuedText.clear();
#ifdef FUNKE_PROFILER_ENABLED
		// Frame trace rows carry the count after AdvanceFrameCount, so tag heap allocations with the same number.
		HeapTrace::BeginFrame(static_cast<uint64_t>(Time::GetFrameCount()) + 1);
#endif
		if (g_FrameTrace) g_FrameTrace->Begin(gameStarted);
		g_State.FrameActive = g_State.Active && gameStarted;
		if (!g_State.FrameActive) return;

		// A "press" holds for exactly one frame, so GetKeyDown and GetKey both see it.
		if (!g_State.Releases.empty()) {
			std::vector<PendingRelease> releases;
			releases.swap(g_State.Releases);
			if (SDL_Window* window = NativeWindow()) {
				for (const PendingRelease& release : releases) {
					switch (release.Type) {
					case Step::Kind::Key: PushKey(window, release.Code, false); break;
					case Step::Kind::MouseButton: PushMouseButton(window, release.Code, release.Position, false); break;
					case Step::Kind::Touch: PushTouch(window, release.Finger, release.Position, SDL_EVENT_FINGER_UP); break;
					case Step::Kind::GamepadButton: Window::InjectGamepadButton(release.Code, false, static_cast<int>(release.Finger)); break;
					default: break;
					}
				}
			}
		}
		if (!g_State.ExecRan) {
			g_State.ExecRan = true;
			if (!g_State.Options.Exec.empty()) DevConsole::Execute(g_State.Options.Exec);
		}
		for (const Step& step : TakeDueSteps()) {
			RunStep(step);
		}
	}

	void RunAutomation::EndFrame(float unscaledDeltaTime) {
		if (g_FrameTrace) g_FrameTrace->End();
		if (!g_State.FrameActive) return;
		g_State.ClockSeconds += unscaledDeltaTime;
		++g_State.ClockFrame;
		if (g_State.Releases.empty() && std::all_of(g_State.Done.begin(), g_State.Done.end(), [](bool done) { return done; })) {
			if (auto* window = NativeWindow()) for (const auto& held : g_State.Held) {
				if (held.Type == Step::Kind::Key) PushKey(window, held.Code, false);
				else if (held.Type == Step::Kind::MouseButton) PushMouseButton(window, held.Code, held.Position, false);
				else if (held.Type == Step::Kind::Touch) PushTouch(window, held.Finger, held.Position, SDL_EVENT_FINGER_UP);
			}
			g_State.Held.clear();
			g_State.ScriptOwnsInput = false;
			Window::DisconnectAutomationGamepad();
		}
	}

	void RunAutomation::FinishFrameTrace() {
		g_FrameTrace.reset();
#ifdef FUNKE_PROFILER_ENABLED
		HeapTrace::Finish();
#endif
	}

	void RunAutomation::Reset() {
		g_FrameTrace.reset();
		for (const auto& held : g_State.Held) {
			if (held.Type == Step::Kind::Key) Window::InjectKey(held.Code, false);
			else if (held.Type == Step::Kind::MouseButton) Window::InjectMouseButton(held.Code, false);
			else if (held.Type == Step::Kind::Touch) Window::InjectTouch(held.Finger + 1, {}, 2);
		}
		Window::DisconnectAutomationGamepad();
		g_State = State{};
	}

} // namespace Funke
