#include "pch.hpp"
#include "DevTools/DevConsole.hpp"

#if FUNKE_WITH_AUDIO
#include "Audio/AudioManager.hpp"
#endif
#include "Core/Application.hpp"
#include "Core/Log.hpp"
#include "Core/PlatformShortcuts.hpp"
#include "Core/Time.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Diagnostics/MemoryReport.hpp"
#include "DevTools/PhysicsDebugOverlay.hpp"
#include "DevTools/ScreenCapture.hpp"
#if FUNKE_WITH_3D
#include "Graphics/Renderer3D.hpp"
#endif
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/ProjectSceneLoader.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Utils/CharConv.hpp"
#include "Utils/StringHelper.hpp"
#if FUNKE_WITH_SCRIPTING
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#endif

#include <algorithm>
#include <cctype>
#include <format>
#include <map>
#include <mutex>

namespace Funke {

	void RegisterTextDevCommands(); // Graphics/Text/TextDevCommands.cpp

	namespace {
		struct NativeCommand {
			std::string Usage;
			std::string Description;
			DevConsole::Handler Run;
		};

		constexpr size_t k_MaxHistory = 500;

		std::map<std::string, NativeCommand, std::less<>> g_Commands;
		std::mutex g_HistoryMutex;
		std::vector<DevConsole::HistoryEntry> g_History;
		uint64_t g_HistoryRevision = 0;
		bool g_Enabled = false;
		bool g_Open = false;
		bool g_BuiltInsRegistered = false;

		DevCommandResult RunManaged(const std::string& command) {
#if FUNKE_WITH_SCRIPTING
			std::string output;
			const int status = ScriptEngine::ExecuteDevCommand(command, output);
			if (status == 1) return DevCommandResult::Ok(std::move(output));
			if (status == 2) return DevCommandResult::Error(std::move(output));
#else
			(void)command;
#endif
			return { DevCommandResult::Status::NotFound, {} };
		}

		std::vector<DevCommandInfo> ListManaged() {
			std::vector<DevCommandInfo> commands;
#if FUNKE_WITH_SCRIPTING
			Json::Value root;
			if (!Json::TryParse(ScriptEngine::GetDevCommands(), root) || !root.IsArray()) return commands;
			for (const Json::Value& entry : root.GetArray()) {
				if (!entry.IsObject()) continue;
				DevCommandInfo info;
				if (const Json::Value* v = entry.FindMember("name")) info.Name = v->AsStringOr();
				if (const Json::Value* v = entry.FindMember("usage")) info.Usage = v->AsStringOr();
				if (const Json::Value* v = entry.FindMember("description")) info.Description = v->AsStringOr();
				info.Managed = true;
				if (!info.Name.empty()) commands.push_back(std::move(info));
			}
#endif
			return commands;
		}

		DevCommandResult RunOne(const std::string& command) {
			const std::vector<std::string> tokens = DevConsole::Tokenize(command);
			if (tokens.empty()) return DevCommandResult::Ok();
			const std::string name = StringHelper::ToLower(tokens.front());
			if (auto it = g_Commands.find(name); it != g_Commands.end()) {
				const std::vector<std::string> args(tokens.begin() + 1, tokens.end());
				try {
					return it->second.Run(args);
				}
				catch (const std::exception& e) {
					return DevCommandResult::Error(std::string("Command failed: ") + e.what());
				}
			}
			#if FUNKE_WITH_SCRIPTING
            auto hosted = ScriptHosts::ExecuteDevCommand(name, {tokens.begin() + 1, tokens.end()});
            if (hosted.Result != DevCommandResult::Status::NotFound) return hosted;
#endif
            DevCommandResult managed = RunManaged(command);
			if (managed.Result == DevCommandResult::Status::NotFound) {
				managed.Output = "Unknown command '" + tokens.front() + "'. Type 'help' for the list.";
			}
			return managed;
		}

		bool ParseFloat(std::string_view text, float& out) {
			const char* begin = text.data();
			const char* end = text.data() + text.size();
			const auto result = CharConv::ParseFloat(begin, end, out);
			return result.ec == std::errc{} && result.ptr == end;
		}

		DevCommandResult OnOffCommand(const std::vector<std::string>& args, bool current, const std::function<void(bool)>& set,
			const char* label) {
			bool value = !current;
			if (!args.empty() && args[0] != "toggle" && !DevConsole::ParseBool(args[0], value)) {
				return DevCommandResult::Error(std::string("Expected on, off or toggle."));
			}
			set(value);
			return DevCommandResult::Ok(std::string(label) + (value ? " on" : " off"));
		}
	}

	void DevConsole::Register(const std::string& name, const std::string& usage, const std::string& description, Handler handler) {
		if (name.empty() || !handler) return;
		g_Commands[StringHelper::ToLower(name)] = NativeCommand{ usage, description, std::move(handler) };
	}

	void DevConsole::Unregister(std::string_view name) {
		if (auto it = g_Commands.find(StringHelper::ToLower(name)); it != g_Commands.end()) g_Commands.erase(it);
	}

	bool DevConsole::HasNativeCommand(std::string_view name) {
		return g_Commands.find(StringHelper::ToLower(name)) != g_Commands.end();
	}

	std::vector<DevCommandInfo> DevConsole::ListCommands() {
		std::vector<DevCommandInfo> commands;
		for (const auto& [name, command] : g_Commands) {
			commands.push_back({ name, command.Usage, command.Description, false });
		}
		#if FUNKE_WITH_SCRIPTING
        ScriptHosts::AppendDevCommands(commands);
#endif
        for (DevCommandInfo& managed : ListManaged()) {
			if (std::none_of(commands.begin(), commands.end(), [&](const auto& info) { return info.Name == managed.Name; })) commands.push_back(std::move(managed));
		}
		std::sort(commands.begin(), commands.end(), [](const DevCommandInfo& a, const DevCommandInfo& b) { return a.Name < b.Name; });
		return commands;
	}

	DevCommandResult DevConsole::Execute(std::string_view line) {
		DevCommandResult combined;
		for (const std::string& command : SplitCommands(line)) {
			Print("> " + command);
			FNK_CORE_INFO_TAG("DevConsole", "> {}", command);
			DevCommandResult result = RunOne(command);
			const bool failed = result.Result != DevCommandResult::Status::Ok;
			if (!result.Output.empty()) {
				Print(result.Output, failed);
				if (failed) FNK_CORE_WARN_TAG("DevConsole", "{}", result.Output);
				else FNK_CORE_INFO_TAG("DevConsole", "{}", result.Output);
				if (!combined.Output.empty()) combined.Output += '\n';
				combined.Output += result.Output;
			}
			if (failed && combined.Result == DevCommandResult::Status::Ok) combined.Result = result.Result;
		}
		return combined;
	}

	std::vector<std::string> DevConsole::Tokenize(std::string_view command) {
		std::vector<std::string> tokens;
		std::string current;
		bool inQuotes = false;
		bool hasToken = false;
		for (size_t i = 0; i < command.size(); ++i) {
			const char c = command[i];
			if (inQuotes) {
				if (c == '\\' && i + 1 < command.size() && command[i + 1] == '"') {
					current.push_back('"');
					++i;
				}
				else if (c == '"') inQuotes = false;
				else current.push_back(c);
				continue;
			}
			if (c == '"') {
				inQuotes = true;
				hasToken = true;
			}
			else if (std::isspace(static_cast<unsigned char>(c))) {
				if (hasToken) tokens.push_back(std::move(current));
				current.clear();
				hasToken = false;
			}
			else {
				current.push_back(c);
				hasToken = true;
			}
		}
		if (hasToken) tokens.push_back(std::move(current));
		return tokens;
	}

	std::vector<std::string> DevConsole::SplitCommands(std::string_view line) {
		std::vector<std::string> commands;
		std::string current;
		bool inQuotes = false;
		for (size_t i = 0; i < line.size(); ++i) {
			const char c = line[i];
			if (c == '\\' && inQuotes && i + 1 < line.size() && line[i + 1] == '"') {
				current += "\\\"";
				++i;
				continue;
			}
			if (c == '"') inQuotes = !inQuotes;
			if (c == ';' && !inQuotes) {
				if (std::string trimmed = StringHelper::Trim(current); !trimmed.empty()) commands.push_back(std::move(trimmed));
				current.clear();
				continue;
			}
			current.push_back(c);
		}
		if (std::string trimmed = StringHelper::Trim(current); !trimmed.empty()) commands.push_back(std::move(trimmed));
		return commands;
	}

	bool DevConsole::ParseBool(std::string_view value, bool& outValue) {
		const std::string lower = StringHelper::ToLower(value);
		if (lower == "1" || lower == "on" || lower == "true" || lower == "yes") { outValue = true; return true; }
		if (lower == "0" || lower == "off" || lower == "false" || lower == "no") { outValue = false; return true; }
		return false;
	}

	bool DevConsole::IsEnabled() { return g_Enabled; }
	void DevConsole::SetEnabled(bool enabled) {
		g_Enabled = enabled;
		if (!enabled) g_Open = false;
	}
	bool DevConsole::IsOpen() { return g_Open; }
	void DevConsole::SetOpen(bool open) { g_Open = open && g_Enabled; }

	std::vector<DevConsole::HistoryEntry> DevConsole::GetHistory() {
		std::lock_guard lock(g_HistoryMutex);
		return g_History;
	}

	uint64_t DevConsole::GetHistoryRevision() {
		std::lock_guard lock(g_HistoryMutex);
		return g_HistoryRevision;
	}

	void DevConsole::Print(std::string text, bool error) {
		std::lock_guard lock(g_HistoryMutex);
		HistoryEntry entry;
		entry.Type = error ? HistoryEntry::Kind::Error
			: (text.rfind("> ", 0) == 0 ? HistoryEntry::Kind::Input : HistoryEntry::Kind::Output);
		entry.Text = std::move(text);
		g_History.push_back(std::move(entry));
		if (g_History.size() > k_MaxHistory) g_History.erase(g_History.begin(), g_History.begin() + (g_History.size() - k_MaxHistory));
		++g_HistoryRevision;
	}

	void DevConsole::ClearHistory() {
		std::lock_guard lock(g_HistoryMutex);
		g_History.clear();
		++g_HistoryRevision;
	}

	void DevConsole::RegisterBuiltInCommands() {
		if (g_BuiltInsRegistered) return;
		g_BuiltInsRegistered = true;

		Register("help", "[filter]", "Lists the commands (native and the game's [DevCommand]s).",
			[](const std::vector<std::string>& args) {
				const std::string filter = args.empty() ? std::string() : StringHelper::ToLower(args[0]);
				std::string out;
				for (const DevCommandInfo& info : ListCommands()) {
					if (!filter.empty() && info.Name.find(filter) == std::string::npos) continue;
					if (!out.empty()) out += '\n';
					out += info.Name;
					if (!info.Usage.empty()) out += " " + info.Usage;
					if (!info.Description.empty()) out += "  -  " + info.Description;
				}
				return DevCommandResult::Ok(out.empty() ? std::string("No matching command.") : out);
			});
		Register("clear", "", "Clears the console.", [](const std::vector<std::string>&) {
			ClearHistory();
			return DevCommandResult::Ok();
		});
		Register("echo", "<text>", "Prints the text (handy in input scripts).", [](const std::vector<std::string>& args) {
			std::string out;
			for (const std::string& arg : args) {
				if (!out.empty()) out += ' ';
				out += arg;
			}
			return DevCommandResult::Ok(out);
		});
		Register("timescale", "[scale]", "Shows or sets Time.TimeScale (0 freezes the game).", [](const std::vector<std::string>& args) {
			if (!args.empty()) {
				float scale = 1.0f;
				if (!ParseFloat(args[0], scale)) return DevCommandResult::Error("Expected a number, e.g. timescale 0.5");
				Time::SetTimeScale(scale);
			}
			return DevCommandResult::Ok("timescale " + std::to_string(Time::GetTimeScale()));
		});
		Register("scene", "[name]", "Lists the loaded scenes, or loads (restarts) one by name.", [](const std::vector<std::string>& args) {
			if (args.empty()) {
				std::string out = "Loaded:";
				for (const std::string& name : SceneManager::GetLoadedSceneNames()) out += " " + name;
				return DevCommandResult::Ok(out);
			}
			if (!ProjectSceneLoader::Load(args[0], false)) return DevCommandResult::Error("Could not load scene '" + args[0] + "' (see the log).");
			return DevCommandResult::Ok("Loaded " + args[0]);
		});
		Register("quit", "", "Quits the game (leaves Play mode in the editor).", [](const std::vector<std::string>&) {
			if (Application::IsEditor()) {
				Application::RequestEditorStopPlay();
				return DevCommandResult::Ok("Stopping Play mode...");
			}
			Application::RequestQuit();
			return DevCommandResult::Ok("Quitting...");
		});
		Register("screenshot", "[file]", "Saves the next frame as PNG (relative paths go to the screenshot folder).",
			[](const std::vector<std::string>& args) {
				const std::string path = ScreenCapture::ResolvePath(args.empty()
					? "screenshot-frame" + std::to_string(Time::GetFrameCount()) : args[0]);
				ScreenCapture::Request(path);
				return DevCommandResult::Ok("Screenshot: " + path);
			});
		Register("memory.report", "", "Native heap, arenas, GPU and C# memory, each with its source; unknown where nothing measures it.",
			[](const std::vector<std::string>&) {
				const std::string report = Diagnostics::FormatMemoryReport(Diagnostics::CaptureMemoryReport());
				FNK_CORE_INFO_TAG("DevConsole", "memory.report:\n{}", report);
				return DevCommandResult::Ok(report);
			});
		// Mean GPU time per traced render pass (the GPU.* profiler values) between start and stop; works on devices
		// without a frame trace file, e.g. Android, where the result shows in the log.
		Register("gpu.passes", "[start|stop]", "Mean GPU time of each traced render pass between start and stop.",
			[](const std::vector<std::string>& args) {
#ifdef FUNKE_PROFILER_ENABLED
				if (args.empty() || args[0] == "start") {
					Profiler::SetFrameCaptureEnabled(true);
					return DevCommandResult::Ok("gpu.passes capturing");
				}
				if (args[0] != "stop") return DevCommandResult::Error("Expected start or stop");
				std::vector<ProfilerFrameSample> samples;
				Profiler::ConsumeFrameSamples(samples);
				Profiler::SetFrameCaptureEnabled(false);
				std::string out;
				for (const ProfilerFrameSample& sample : samples) {
					if (sample.Calls == 0 || !sample.Name.starts_with("GPU.")) continue;
					out += std::format("{}{} {:.4f} ms x{}", out.empty() ? "" : "; ", sample.Name, sample.Sum / static_cast<double>(sample.Calls), sample.Calls);
				}
				if (out.empty()) out = std::string("no GPU pass samples (") + (GpuTimer::IsSupported() ? "timer supported" : GpuTimer::GetUnavailableReason()) + ")";
				FNK_CORE_INFO_TAG("DevConsole", "gpu.passes: {}", out);
				return DevCommandResult::Ok(out);
#else
				(void)args;
				return DevCommandResult::Error("Profiling is not compiled into this build");
#endif
			});
#if FUNKE_WITH_3D
		Register("lightprobes.live", "", "Ignores baked light probes and captures the Light Probe Volumes again.",
			[](const std::vector<std::string>&) {
				Renderer3D* renderer = Application::GetInstance() ? Application::GetInstance()->GetRenderer3D() : nullptr;
				if (!renderer) return DevCommandResult::Error("No 3D renderer");
				renderer->CaptureLightProbesLive();
				return DevCommandResult::Ok("Capturing light probes");
			});
		Register("lightprobes.bake", "", "Writes the settled light probes next to the scene file; players then load them with the scene.",
			[](const std::vector<std::string>&) {
				Renderer3D* renderer = Application::GetInstance() ? Application::GetInstance()->GetRenderer3D() : nullptr;
				if (!renderer) return DevCommandResult::Error("No 3D renderer");
				const std::string result = renderer->BakeLightProbes();
				FNK_CORE_INFO_TAG("DevConsole", "lightprobes.bake: {}", result);
				return DevCommandResult::Ok(result);
			});
#endif
		Register("physics.debug", "[on|off|toggle]", std::string("Collider wireframes, triggers and contacts (also ") + PlatformShortcuts::k_PhysicsDebugLabel + ").",
			[](const std::vector<std::string>& args) {
				return OnOffCommand(args, PhysicsDebugOverlay::IsEnabled(), &PhysicsDebugOverlay::SetEnabled, "physics.debug");
			});
		Register("physics.contacts", "[on|off|toggle]", "Contact points and normals in the physics overlay.",
			[](const std::vector<std::string>& args) {
				return OnOffCommand(args, PhysicsDebugOverlay::GetShowContacts(), &PhysicsDebugOverlay::SetShowContacts, "physics.contacts");
			});
		Register("loading.capture", "[on|off|reset|save <folder>]",
			"Loading capture (CPU wall time per load phase and raw frame intervals). save writes loading-phases.csv and loading-samples.csv.",
			[](const std::vector<std::string>& args) {
				if (args.empty()) return DevCommandResult::Ok(std::string("loading.capture ") + (LoadingDiagnostics::IsEnabled() ? "on" : "off"));
				if (args[0] == "reset" && args.size() == 1) {
					LoadingDiagnostics::Reset();
					return DevCommandResult::Ok("loading.capture cleared");
				}
				if (args[0] == "save" && args.size() == 2) {
					const std::filesystem::path folder(args[1]);
					std::error_code ec;
					std::filesystem::create_directories(folder, ec);
					if (!File::WriteAllText((folder / "loading-phases.csv").string(), LoadingDiagnostics::StatisticsCsv())
						|| !File::WriteAllText((folder / "loading-samples.csv").string(), LoadingDiagnostics::SamplesCsv())) {
						return DevCommandResult::Error("Could not write the loading capture to " + folder.string());
					}
					return DevCommandResult::Ok("loading.capture saved to " + folder.string());
				}
				if (args.size() == 1 && args[0] != "save" && args[0] != "reset") {
					return OnOffCommand(args, LoadingDiagnostics::IsEnabled(), &LoadingDiagnostics::SetEnabled, "loading.capture");
				}
				return DevCommandResult::Error("Expected loading.capture on|off|reset|save <folder>");
			});
		RegisterTextDevCommands();
#if FUNKE_WITH_AUDIO
		Register("audio.spatial", "[x y z [min] [max] [log|linear] [panning]]",
			"The listener and every playing spatial sound: distance, gain, pan and the left/right gains heard. With a position: how a sound there would be heard (nothing plays).",
			[](const std::vector<std::string>& args) {
				const AudioListenerState& l = AudioManager::GetListener();
				std::string out = std::format("listener ({:.2f}, {:.2f}, {:.2f}) forward ({:.2f}, {:.2f}, {:.2f})",
					l.Position.x, l.Position.y, l.Position.z, l.Forward.x, l.Forward.y, l.Forward.z);
				if (!args.empty()) {
					// Lets muted test runs check what a sound would do.
					glm::vec3 position{ 0.0f };
					AudioSpatialSettings settings;
					bool ok = args.size() >= 3 && ParseFloat(args[0], position.x) && ParseFloat(args[1], position.y) && ParseFloat(args[2], position.z);
					if (ok && args.size() > 3) ok = ParseFloat(args[3], settings.MinDistance);
					if (ok && args.size() > 4) ok = ParseFloat(args[4], settings.MaxDistance);
					if (ok && args.size() > 5) {
						const std::string rolloff = StringHelper::ToLower(args[5]);
						if (rolloff == "linear" || rolloff == "1") settings.Rolloff = AudioRolloff::Linear;
						else if (rolloff == "log" || rolloff == "logarithmic" || rolloff == "0") settings.Rolloff = AudioRolloff::Logarithmic;
						else ok = false;
					}
					if (ok && args.size() > 6) ok = ParseFloat(args[6], settings.Panning);
					if (!ok) return DevCommandResult::Error("Expected audio.spatial <x> <y> <z> [min] [max] [log|linear] [panning], e.g. audio.spatial 4 0 -2 1 16 linear");
					const AudioSpatial::Result h = AudioSpatial::Evaluate(l, position, AudioSpatial::Sanitize(settings));
					out += std::format("\nprobe at ({:.2f}, {:.2f}, {:.2f}): distance {:.2f}, gain {:.3f}, pan {:+.2f}, left {:.3f}, right {:.3f}",
						position.x, position.y, position.z, h.Distance, h.Gain, h.Pan, h.Left, h.Right);
					return DevCommandResult::Ok(out);
				}
				const std::vector<AudioManager::SpatialSoundInfo> sounds = AudioManager::GetSpatialSounds();
				if (sounds.empty()) out += "\nno spatial sound playing";
				for (const AudioManager::SpatialSoundInfo& sound : sounds) {
					const AudioSpatial::Result& h = sound.Heard;
					if (sound.Hrtf) {
						out += std::format("\n{} at ({:.2f}, {:.2f}, {:.2f}): distance {:.2f}, gain {:.3f}, HRTF (headphones), volume {:.2f}",
							sound.Name, sound.Position.x, sound.Position.y, sound.Position.z, h.Distance, h.Gain, sound.Volume);
						continue;
					}
					out += std::format("\n{} at ({:.2f}, {:.2f}, {:.2f}): distance {:.2f}, gain {:.3f}, pan {:+.2f}, left {:.3f}, right {:.3f}, volume {:.2f}",
						sound.Name, sound.Position.x, sound.Position.y, sound.Position.z, h.Distance, h.Gain, h.Pan, h.Left, h.Right, sound.Volume);
				}
				return DevCommandResult::Ok(out);
			});
#endif
	}

	void DevConsole::ResetForTests() {
		g_Commands.clear();
		g_BuiltInsRegistered = false;
		g_Enabled = false;
		g_Open = false;
		ClearHistory();
	}

} // namespace Funke
