#include "pch.hpp"
#include "Commands.hpp"
#include "EditorBridgeClient.hpp"
#include "EditorResult.hpp"

#include "DevTools/EditorBridge.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/CharConv.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <thread>

namespace Funke::Cli {

	namespace {
		using BridgeClient::k_ExitBusy;
		using BridgeClient::k_ExitNoEditor;
		using BridgeClient::Flag;
		using BridgeClient::Num;
		using BridgeClient::Outcome;
		using BridgeClient::Str;

		int FailEditor(std::string_view message, int exitCode = k_ExitFailure) {
			if (Options().Json) {
				Json::Value error = Json::Value::MakeObject();
				error.AddMember("ok", false);
				error.AddMember("error", std::string(message));
				error.AddMember("code", exitCode == k_ExitUsage ? "invalid_arguments"
					: exitCode == k_ExitBusy ? "busy_or_timeout"
					: exitCode == k_ExitNoEditor ? "editor_unreachable" : "command_failed");
				if (exitCode == k_ExitBusy) error.AddMember("busy", true);
				Out(Json::Stringify(error, false));
			}
			return Cli::Fail(message, exitCode);
		}

		bool ParseNumber(const std::string& text, double& out) {
			const char* end = text.data() + text.size();
			const auto result = CharConv::ParseFloat(text.data(), end, out);
			return result.ec == std::errc{} && result.ptr == end && std::isfinite(out);
		}

		std::string FormatSeconds(double seconds) {
			char buffer[32];
			std::snprintf(buffer, sizeof(buffer), "%.2f", seconds);
			return buffer;
		}

		std::string FormatNumber(double value) {
			char buffer[32];
			std::snprintf(buffer, sizeof(buffer), "%.4g", value);
			return buffer;
		}

		std::filesystem::path AbsoluteFromCwd(const std::string& value) {
			std::error_code ec;
			return std::filesystem::absolute(Path::FromUtf8(value), ec).lexically_normal();
		}

		struct Connection {
			EditorBridge::Instance Editor;
		};

		// The editor for --pid, --project or the working directory; prints why when there is none.
		bool Connect(Args& args, Connection& out, int& outExitCode) {
			uint32_t pid = 0;
			if (const std::optional<std::string> pidText = args.Option("pid")) {
				double value = 0.0;
				if (!ParseNumber(*pidText, value) || value <= 0.0 || value > UINT32_MAX || std::floor(value) != value) {
					outExitCode = FailEditor("--pid must be a process id", k_ExitUsage);
					return false;
				}
				pid = static_cast<uint32_t>(value);
			}
			const bool explicitProject = Options().ProjectRoot.has_value();
			std::filesystem::path projectDir;
			if (explicitProject) {
				projectDir = AbsoluteFromCwd(*Options().ProjectRoot);
				if (projectDir.filename() == "project.json") projectDir = projectDir.parent_path();
			}
			else {
				projectDir = FindProjectRoot(std::filesystem::current_path());
				if (projectDir.empty()) projectDir = std::filesystem::current_path();
			}
			std::string error;
			const BridgeClient::Target target{ pid, projectDir, explicitProject };
			if (!BridgeClient::Resolve(target, out.Editor, error, outExitCode)) {
				outExitCode = FailEditor(error, outExitCode);
				return false;
			}
			return true;
		}

		Outcome Send(const Connection& connection, const std::string& command, Json::Value requestArgs, int timeoutMs) {
			return BridgeClient::Send(connection.Editor, command, std::move(requestArgs), timeoutMs);
		}

		int Finish(const Outcome& outcome, const std::function<void(const Json::Value&)>& printHuman) {
			if (!outcome.Ok) return FailEditor(outcome.Error, BridgeClient::FailureExitCode(outcome));
			const int exitCode = EvaluateEditorResult(outcome.Command, outcome.Result);
			if (Options().Json) {
				Out(Json::Stringify(outcome.Result, true));
			}
			else printHuman(outcome.Result);
			return exitCode;
		}

		void PrintStatus(const Json::Value& status) {
			std::string text = "Project:  " + Str(status, "projectName") + " (" + Str(status, "project") + ")\n";
			text += "Scene:    " + Str(status, "scene");
			if (const Json::Value* unsaved = status.FindMember("unsavedScenes"); unsaved && unsaved->IsArray() && !unsaved->GetArray().empty()) {
				text += "  (unsaved:";
				for (const Json::Value& name : unsaved->GetArray()) text += " " + name.AsStringOr();
				text += ")";
			}
			text += "\nState:    " + Str(status, "state");
			if (Str(status, "state") == "playing" || Str(status, "state") == "paused") {
				text += ", game time " + FormatSeconds(Num(status, "gameTime")) + " s";
			}
			if (const double step = Num(status, "fixedStep"); step > 0.0) text += ", fixed step 1/" + FormatNumber(1.0 / step) + " s";
			if (const Json::Value* scripts = status.FindMember("scripts")) {
				text += "\nScripts:  ";
				if (Flag(*scripts, "compiling")) text += "compiling";
				else if (Flag(*scripts, "lastBuildSucceeded")) text += "ok";
				else text += "LAST BUILD FAILED\n" + Str(*scripts, "errors");
			}
			if (const Json::Value* surface = status.FindMember("surface")) {
				text += "\nSurface:  " + std::to_string(static_cast<int>(Num(*surface, "width"))) + "x"
					+ std::to_string(static_cast<int>(Num(*surface, "height"))) + " (" + Str(*surface, "source") + ")";
			}
			if (const Json::Value* busy = status.FindMember("busy"); busy && busy->IsString()) text += "\nBusy:     " + busy->AsStringOr();
			text += "\nEditor:   " + Str(status, "version") + ", pid " + std::to_string(static_cast<int64_t>(Num(status, "pid")));
			Out(text);
		}

		void PrintState(const Json::Value& status) {
			std::string line = Str(status, "state") + " " + Str(status, "scene");
			if (Str(status, "completion") == "accepted") line += " (accepted; completion pending)";
			if (status.FindMember("waitedFrames")) {
				line += " (waited " + std::to_string(static_cast<int64_t>(Num(status, "waitedFrames"))) + " frames, "
					+ FormatSeconds(Num(status, "waitedSeconds")) + " s)";
			}
			Out(line);
		}

		void PrintInputResult(const Json::Value& result) {
			std::string text = "ran " + std::to_string(static_cast<int>(Num(result, "steps"))) + " steps over "
				+ std::to_string(static_cast<int64_t>(Num(result, "frames"))) + " frames (" + FormatSeconds(Num(result, "seconds")) + " s)";
			if (Flag(result, "quit")) text += ", then left Play mode";
			if (const Json::Value* commands = result.FindMember("commands"); commands && commands->IsArray()) {
				for (const Json::Value& entry : commands->GetArray()) {
					text += "\n[" + Str(entry, "at") + "] > " + Str(entry, "command");
					if (!Str(entry, "output").empty()) text += "\n" + Str(entry, "output");
				}
			}
			if (const Json::Value* shots = result.FindMember("screenshots"); shots && shots->IsArray()) {
				for (const Json::Value& entry : shots->GetArray()) {
					text += "\nscreenshot " + Str(entry, "path") + " (" + std::to_string(static_cast<int>(Num(entry, "width"))) + "x"
						+ std::to_string(static_cast<int>(Num(entry, "height"))) + ")";
					if (!Str(entry, "error").empty()) {
						text += ": " + Str(entry, "error");
					}
				}
			}
			Out(text);
		}

		// Reads "<x> <y>" positionals; with --px they are surface pixels and get normalized with the editor's surface size.
		bool ReadPoints(Args& args, int count, bool pixels, const Connection& connection, std::vector<double>& out, int& outExitCode) {
			out.clear();
			for (int i = 0; i < count * 2; ++i) {
				const std::optional<std::string> value = args.Positional();
				double number = 0.0;
				if (!value || !ParseNumber(*value, number)) {
					outExitCode = FailEditor("expected " + std::to_string(count * 2) + " coordinates (0..1 of the game view, or pixels with --px)", k_ExitUsage);
					return false;
				}
				out.push_back(number);
			}
			if (!pixels) return true;
			std::string error;
			if (!BridgeClient::NormalizePixels(connection.Editor, out, error, outExitCode)) {
				outExitCode = FailEditor(error, outExitCode);
				return false;
			}
			return true;
		}

		int RunInputScript(const Connection& connection, Json::Value script, const std::optional<std::string>& fixedStep,
			const std::optional<std::string>& screenshotDir)
		{
			BridgeClient::InputRequest request;
			std::string error;
			if (!BridgeClient::PrepareInput(std::move(script), fixedStep.value_or(std::string()),
					screenshotDir ? AbsoluteFromCwd(*screenshotDir) : std::filesystem::current_path(), request, error)) {
				return FailEditor(error, k_ExitUsage);
			}
			return Finish(Send(connection, "input", std::move(request.Args), request.TimeoutMs), PrintInputResult);
		}

		void PrintLogLines(const Json::Value& result) {
			if (const Json::Value* lines = result.FindMember("lines"); lines && lines->IsArray()) {
				for (const Json::Value& line : lines->GetArray()) {
					Out("[" + Str(line, "time") + "] [" + Str(line, "level") + "] " + Str(line, "message"));
				}
			}
		}
	}

	int RunEditor(Args& args) {
		const std::optional<std::string> command = args.Positional();
		if (!command) {
			if (Options().Json) return FailEditor("Expected an editor subcommand", k_ExitUsage);
			const Command* self = FindCommand("editor");
			Out(self ? std::string(self->Usage) : std::string("funke editor <command>"));
			return k_ExitUsage;
		}
		const std::optional<std::string> timeoutOption = args.Option("timeout");
		double timeoutSeconds = -1.0;
		if (timeoutOption && (!ParseNumber(*timeoutOption, timeoutSeconds) || timeoutSeconds <= 0.0)) {
			return FailEditor("--timeout must be a number of seconds", k_ExitUsage);
		}
		auto timeoutOr = [&](double seconds) {
			return static_cast<int>(std::min(timeoutSeconds > 0.0 ? timeoutSeconds : seconds, 86400.0) * 1000.0);
		};

		if (*command == "list") {
			std::string error;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			const std::vector<EditorBridge::Instance> instances = EditorBridge::ListInstances();
			if (Options().Json) {
				Json::Value list = Json::Value::MakeArray();
				for (const EditorBridge::Instance& instance : instances) {
					Json::Value entry = Json::Value::MakeObject();
					entry.AddMember("pid", static_cast<int64_t>(instance.Pid));
					entry.AddMember("project", instance.ProjectRoot);
					entry.AddMember("projectName", instance.ProjectName);
					entry.AddMember("version", instance.Version);
					list.Append(std::move(entry));
				}
				Out(Json::Stringify(list, true));
				return k_ExitOk;
			}
			if (instances.empty()) {
				Out("no Funke editor is running");
				return k_ExitOk;
			}
			for (const EditorBridge::Instance& instance : instances) {
				Out("pid " + std::to_string(instance.Pid) + "  " + instance.ProjectName + "  " + instance.ProjectRoot + "  (" + instance.Version + ")");
			}
			return k_ExitOk;
		}

		Connection connection;
		int exitCode = k_ExitFailure;
		Json::Value requestArgs = Json::Value::MakeObject();
		std::string error;

		if (*command == "status") {
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return Finish(Send(connection, "status", requestArgs, timeoutOr(15)), PrintStatus);
		}

		if (*command == "apply") {
			const auto file = args.Option("file");
			if (!file) return FailEditor("apply requires --file <batch.json>", k_ExitUsage);
			const auto path = AbsoluteFromCwd(*file);
			std::error_code ec;
			if (std::filesystem::file_size(path, ec) > 1024 * 1024 || ec) return FailEditor("batch must be a readable file below 1 MiB", k_ExitUsage);
			Json::Value batch;
			if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(path)), batch, &error) || !batch.IsObject()) return FailEditor("invalid batch JSON: " + error, k_ExitUsage);
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return Finish(Send(connection, "apply", std::move(batch), timeoutOr(60)), [](const Json::Value& result) { Out(Json::Stringify(result, true)); });
		}

		if (*command == "scenes" || *command == "entities" || *command == "inspect" || *command == "schema" || *command == "apply-status" || *command == "prefab-apply") {
			for (const auto& [option, key] : std::initializer_list<std::pair<const char*, const char*>>{
				{ "scene-id", "sceneId" }, { "entity-id", "entityId" }, { "component", "component" },
				{ "property", "property" }, { "name", "name" }, { "parent-id", "parentId" },
				{ "cursor", "cursor" }, { "context", "context" }, { "session-id", "editorSessionId" },
				{ "scene-instance-id", "sceneInstanceId" }, { "request-id", "requestId" }, { "expected-revision", "expectedRevision" } }) {
				if (const auto value = args.Option(option)) requestArgs.AddMember(key, *value);
			}
			if (const auto limit = args.Option("limit")) {
				double number;
				if (!ParseNumber(*limit, number) || number < 1 || number > 500 || std::floor(number) != number) return FailEditor("--limit must be an integer from 1 to 500", k_ExitUsage);
				requestArgs.AddMember("limit", static_cast<int>(number));
			}
			if ((*command == "entities" || *command == "inspect") && Str(requestArgs, "sceneId").empty()) return FailEditor("--scene-id is required", k_ExitUsage);
			if ((*command == "inspect" || *command == "prefab-apply") && Str(requestArgs, "entityId").empty()) return FailEditor("--entity-id is required", k_ExitUsage);
			if (*command == "prefab-apply" && Str(requestArgs, "sceneId").empty()) return FailEditor("--scene-id is required", k_ExitUsage);
			if (*command == "schema" && Str(requestArgs, "component").empty()) return FailEditor("--component is required", k_ExitUsage);
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return Finish(Send(connection, *command, requestArgs, timeoutOr(*command == "prefab-apply" ? 60 : 15)), [](const Json::Value& result) {
				Out(Json::Stringify(result, true));
			});
		}

		if (*command == "prefab") {
			const std::optional<std::string> action = args.Positional();
			if (!action) return FailEditor("prefab needs open, save, close, status, apply, create or variant", k_ExitUsage);
			for (const auto& [option, key] : std::initializer_list<std::pair<const char*, const char*>>{
				{ "scene-id", "sceneId" }, { "entity-id", "entityId" }, { "path", "path" }, { "session-id", "editorSessionId" },
				{ "scene-instance-id", "sceneInstanceId" }, { "expected-revision", "expectedRevision" } }) {
				if (const auto value = args.Option(option)) requestArgs.AddMember(key, *value);
			}
			const bool save = args.Flag("save");
			const bool discard = args.Flag("discard");
			if (save && discard) return FailEditor("give --save or --discard, not both", k_ExitUsage);
			requestArgs.AddMember("save", save);
			requestArgs.AddMember("discard", discard);
			std::string wire;
			if (*action == "open" || *action == "variant") {
				const std::optional<std::string> prefab = args.Positional();
				if (!prefab) return FailEditor("prefab " + *action + " needs a prefab GUID or project path such as Assets/Prefabs/Crate.prefab", k_ExitUsage);
				requestArgs.AddMember("prefab", *prefab);
				wire = *action == "open" ? "prefab-open" : "prefab-variant";
			}
			else if (*action == "save" || *action == "close" || *action == "status") wire = "prefab-" + *action;
			else if (*action == "apply" || *action == "create") {
				if (Str(requestArgs, "sceneId").empty()) return FailEditor("--scene-id is required", k_ExitUsage);
				if (Str(requestArgs, "entityId").empty()) return FailEditor("--entity-id is required", k_ExitUsage);
				wire = "prefab-" + *action;
			}
			else return FailEditor("unknown prefab action '" + *action + "' (open, save, close, status, apply, create, variant)", k_ExitUsage);
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return Finish(Send(connection, wire, requestArgs, timeoutOr(wire == "prefab-status" ? 15 : 60)), [](const Json::Value& result) {
				Out(Json::Stringify(result, true));
			});
		}

		if (*command == "play") {
			const std::optional<std::string> scene = args.Option("scene");
			const std::optional<std::string> size = args.Option("size");
			const std::optional<std::string> fixedStep = args.Option("fixed-step");
			const std::optional<std::string> seconds = args.Option("seconds");
			const std::optional<std::string> frames = args.Option("frames");
			const bool noWait = args.Flag("no-wait");
			const bool pause = args.Flag("pause");
			const bool save = args.Flag("save");
			const bool discard = args.Flag("discard");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			int width = 0, height = 0;
			if (size && !EditorBridge::ParseSize(*size, width, height)) return FailEditor("--size must look like 1080x2400", k_ExitUsage);
			double waitSeconds = -1.0, waitFrames = -1.0;
			if (seconds && (!ParseNumber(*seconds, waitSeconds) || waitSeconds < 0.0)) return FailEditor("--seconds must be >= 0", k_ExitUsage);
			if (frames && (!ParseNumber(*frames, waitFrames) || waitFrames < 0.0)) return FailEditor("--frames must be >= 0", k_ExitUsage);
			if (scene) requestArgs.AddMember("scene", *scene);
			if (size) requestArgs.AddMember("size", *size);
			if (fixedStep) requestArgs.AddMember("fixedStep", *fixedStep);
			if (waitSeconds >= 0.0) requestArgs.AddMember("seconds", waitSeconds);
			if (waitFrames >= 0.0) requestArgs.AddMember("frames", std::floor(waitFrames));
			requestArgs.AddMember("wait", !noWait);
			if (pause) requestArgs.AddMember("pause", true);
			requestArgs.AddMember("save", save);
			requestArgs.AddMember("discard", discard);
			// Entering Play may wait for a script compile first.
			const double expected = std::max(waitSeconds, waitFrames / 30.0);
			return Finish(Send(connection, "play", requestArgs, timeoutOr(180.0 + std::max(0.0, expected) * 4.0)), PrintState);
		}

		if (*command == "stop" || *command == "pause" || *command == "resume") {
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return Finish(Send(connection, *command, requestArgs, timeoutOr(60)), PrintState);
		}

		if (*command == "step") {
			const std::optional<std::string> frames = args.Option("frames");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			double count = 1.0;
			if (frames && (!ParseNumber(*frames, count) || count < 1.0)) return FailEditor("--frames must be >= 1", k_ExitUsage);
			requestArgs.AddMember("frames", std::floor(count));
			return Finish(Send(connection, "step", requestArgs, timeoutOr(30.0 + count / 10.0)), PrintState);
		}

		if (*command == "wait") {
			const std::optional<std::string> seconds = args.Option("seconds");
			const std::optional<std::string> frames = args.Option("frames");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			double waitSeconds = -1.0, waitFrames = -1.0;
			if (seconds && (!ParseNumber(*seconds, waitSeconds) || waitSeconds < 0.0)) return FailEditor("--seconds must be >= 0", k_ExitUsage);
			if (frames && (!ParseNumber(*frames, waitFrames) || waitFrames < 0.0)) return FailEditor("--frames must be >= 0", k_ExitUsage);
			if (waitSeconds < 0.0 && waitFrames < 0.0) return FailEditor("wait needs --seconds <s> or --frames <n>", k_ExitUsage);
			if (waitSeconds >= 0.0) requestArgs.AddMember("seconds", waitSeconds);
			if (waitFrames >= 0.0) requestArgs.AddMember("frames", std::floor(waitFrames));
			const double expected = std::max(waitSeconds, waitFrames / 30.0);
			return Finish(Send(connection, "wait", requestArgs, timeoutOr(30.0 + expected * 4.0)), PrintState);
		}

		if (*command == "open-scene") {
			const std::optional<std::string> scene = args.Positional();
			const bool save = args.Flag("save");
			const bool discard = args.Flag("discard");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			if (!scene) return FailEditor("open-scene needs a scene name or .scene path", k_ExitUsage);
			// A .scene path is resolved here, where the working directory is known.
			const std::filesystem::path asPath = Path::FromUtf8(*scene);
			requestArgs.AddMember("scene", asPath.extension() == ".scene" ? Path::ToUtf8(AbsoluteFromCwd(*scene)) : *scene);
			requestArgs.AddMember("save", save);
			requestArgs.AddMember("discard", discard);
			return Finish(Send(connection, "open-scene", requestArgs, timeoutOr(60)), PrintState);
		}

		if (*command == "select") {
			const std::optional<std::string> entity = args.Positional();
			const bool clear = args.Flag("clear");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			if (!entity && !clear) return FailEditor("select needs an entity name or id, or --clear", k_ExitUsage);
			requestArgs.AddMember("entity", clear ? std::string() : *entity);
			return Finish(Send(connection, "select", requestArgs, timeoutOr(30)), [](const Json::Value& result) {
				const Json::Value* selected = result.FindMember("selected");
				const std::string name = selected ? selected->AsStringOr() : std::string();
				Out(name.empty() ? std::string("selection cleared") : "selected " + name);
				return k_ExitOk;
			});
		}

		if (*command == "save-scene") {
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return Finish(Send(connection, "save-scene", requestArgs, timeoutOr(60)), [](const Json::Value& result) {
				std::string text;
				if (const Json::Value* saved = result.FindMember("saved"); saved && saved->IsArray()) {
					for (const Json::Value& name : saved->GetArray()) text += (text.empty() ? "saved " : ", ") + name.AsStringOr();
				}
				Out(text.empty() ? std::string("nothing to save") : text);
				return k_ExitOk;
			});
		}

		if (*command == "quit") {
			const bool save = args.Flag("save");
			const bool discard = args.Flag("discard");
			const bool noWait = args.Flag("no-wait");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			if (save && discard) return FailEditor("give --save or --discard, not both", k_ExitUsage);
			requestArgs.AddMember("save", save);
			requestArgs.AddMember("discard", discard);
			Outcome outcome = Send(connection, "quit", requestArgs, timeoutOr(60));
			if (outcome.Ok && !noWait) {
				const bool closed = BridgeClient::WaitForExit(connection.Editor.Pid, timeoutOr(60));
				outcome.Result.AddMember("closed", closed);
				if (!closed) return FailEditor("the editor accepted quit but is still running (pid " + std::to_string(connection.Editor.Pid) + ")", k_ExitBusy);
			}
			return Finish(outcome, [&](const Json::Value& result) {
				std::string text = Flag(result, "closed") ? "editor closed" : "editor is closing";
				for (const char* key : { "saved", "discarded" }) {
					if (const Json::Value* items = result.FindMember(key); items && items->IsArray() && !items->GetArray().empty()) {
						text += std::string(" (") + key;
						for (const Json::Value& item : items->GetArray()) text += " " + item.AsStringOr();
						text += ")";
					}
				}
				Out(text);
			});
		}

		if (*command == "exec") {
			if (!Connect(args, connection, exitCode)) return exitCode;
			const std::vector<std::string> words = args.RemainingPositionals();
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			std::string line;
			for (const std::string& word : words) line += (line.empty() ? "" : " ") + word;
			if (line.empty()) return FailEditor("exec needs a console command, e.g. funke editor exec \"timescale 0.5\"", k_ExitUsage);
			requestArgs.AddMember("command", line);
			return Finish(Send(connection, "exec", requestArgs, timeoutOr(60)), [](const Json::Value& result) {
				if (!Str(result, "output").empty()) Out(Str(result, "output"));
			});
		}

		if (*command == "recompile") {
			const bool noWait = args.Flag("no-wait");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			requestArgs.AddMember("wait", !noWait);
			return Finish(Send(connection, "recompile", requestArgs, timeoutOr(600)), [](const Json::Value& result) {
				if (Flag(result, "started")) {
					Out("compiling (accepted; completion pending)");
					return;
				}
				const bool succeeded = Flag(result, "succeeded");
				std::string text = succeeded ? "scripts compiled" : "script compilation failed";
				if (result.FindMember("seconds")) text += " in " + FormatSeconds(Num(result, "seconds")) + " s";
				if (Flag(result, "stoppedPlayMode")) text += " (Play mode was stopped: Exit Play Mode On Recompilation)";
				if (!succeeded && !Str(result, "errors").empty()) text += "\n" + Str(result, "errors");
				// Analyzer (FNK) and compiler warnings: the build succeeded, but each one is worth fixing.
				if (std::string warnings = Str(result, "warnings"); !warnings.empty()) {
					while (!warnings.empty() && (warnings.back() == '\n' || warnings.back() == '\r')) warnings.pop_back();
					const auto count = std::count(warnings.begin(), warnings.end(), '\n') + 1;
					text += "\n" + std::to_string(count) + " warning(s):\n" + warnings;
				}
				Out(text);
			});
		}

		if (*command == "screenshot") {
			const std::optional<std::string> path = args.Positional();
			const std::optional<std::string> widthOption = args.Option("width");
			const std::optional<std::string> heightOption = args.Option("height");
			const std::optional<std::string> sizeOption = args.Option("size");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			if (!path) return FailEditor("screenshot needs an output file, e.g. funke editor screenshot shot.png", k_ExitUsage);
			int width = 0, height = 0;
			if (sizeOption && !EditorBridge::ParseSize(*sizeOption, width, height)) return FailEditor("--size must look like 1080x2400", k_ExitUsage);
			double number = 0.0;
			if (widthOption) {
				if (!ParseNumber(*widthOption, number) || number < 1.0) return FailEditor("--width must be a pixel count", k_ExitUsage);
				width = static_cast<int>(number);
			}
			if (heightOption) {
				if (!ParseNumber(*heightOption, number) || number < 1.0) return FailEditor("--height must be a pixel count", k_ExitUsage);
				height = static_cast<int>(number);
			}
			if ((width > 0) != (height > 0)) return FailEditor("give both --width and --height", k_ExitUsage);
			std::filesystem::path out = AbsoluteFromCwd(*path);
			if (out.extension().empty()) out += ".png";
			requestArgs.AddMember("path", Path::ToUtf8(out));
			if (width > 0) {
				requestArgs.AddMember("width", width);
				requestArgs.AddMember("height", height);
			}
			return Finish(Send(connection, "screenshot", requestArgs, timeoutOr(60)), [](const Json::Value& result) {
				Out(Str(result, "path") + " (" + std::to_string(static_cast<int>(Num(result, "width"))) + "x"
					+ std::to_string(static_cast<int>(Num(result, "height"))) + ")");
				return k_ExitOk;
			});
		}

		if (*command == "surface") {
			const std::optional<std::string> size = args.Positional();
			const bool clear = args.Flag("clear");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			if (clear || (size && (*size == "off" || *size == "clear"))) requestArgs.AddMember("clear", true);
			else if (size) requestArgs.AddMember("size", *size);
			else return FailEditor("surface needs a size like 1080x2400, or --clear", k_ExitUsage);
			return Finish(Send(connection, "surface", requestArgs, timeoutOr(15)), [](const Json::Value& result) {
				Out("surface " + std::to_string(static_cast<int>(Num(result, "width"))) + "x" + std::to_string(static_cast<int>(Num(result, "height"))));
				return k_ExitOk;
			});
		}

		if (*command == "input") {
			const std::optional<std::string> file = args.Positional();
			const std::optional<std::string> fixedStep = args.Option("fixed-step");
			const std::optional<std::string> screenshotDir = args.Option("screenshot-dir");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			if (!file) return FailEditor("input needs a script file (see `funke help editor`)", k_ExitUsage);
			const std::filesystem::path path = AbsoluteFromCwd(*file);
			if (!File::Exists(Path::ToUtf8(path))) return FailEditor("no such file: " + Path::ToUtf8(path), k_ExitUsage);
			Json::Value script;
			if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(path)), script, &error) || !script.IsObject()) {
				return FailEditor(Path::ToUtf8(path) + ": " + (error.empty() ? std::string("not a JSON object") : error), k_ExitUsage);
			}
			return RunInputScript(connection, std::move(script), fixedStep,
				screenshotDir ? screenshotDir : std::optional<std::string>(Path::ToUtf8(path.parent_path())));
		}

		if (*command == "tap" || *command == "click" || *command == "drag" || *command == "key") {
			const bool pixels = args.Flag("px");
			const std::optional<std::string> buttonOption = args.Option("button");
			const std::optional<std::string> durationOption = args.Option("duration");
			const std::optional<std::string> holdOption = args.Option("hold");
			const bool mouse = args.Flag("mouse");
			const std::optional<std::string> keyName = *command == "key" ? args.Positional() : std::nullopt;
			if (!Connect(args, connection, exitCode)) return exitCode;

			double duration = *command == "drag" ? 0.3 : 0.0;
			if (durationOption && (!ParseNumber(*durationOption, duration) || duration < 0.0)) return FailEditor("--duration must be seconds", k_ExitUsage);
			double hold = 0.0;
			if (holdOption && (!ParseNumber(*holdOption, hold) || hold < 0.0)) return FailEditor("--hold must be seconds", k_ExitUsage);

			Json::Value script;
			if (*command == "key") {
				if (!keyName) return FailEditor("key needs a key name, e.g. funke editor key Space", k_ExitUsage);
				if (RunAutomation::ParseKeyName(*keyName) < 0) return FailEditor("unknown key '" + *keyName + "'", k_ExitUsage);
				script = BridgeClient::KeyScript(*keyName, hold);
			}
			else {
				std::vector<double> points;
				if (!ReadPoints(args, *command == "drag" ? 2 : 1, pixels, connection, points, exitCode)) return exitCode;
				const std::string button = buttonOption.value_or("left");
				if (*command == "click" && RunAutomation::ParseMouseButton(button) < 0) return FailEditor("--button must be left, right or middle", k_ExitUsage);
				if (*command == "tap") script = BridgeClient::TapScript(points[0], points[1], hold);
				else if (*command == "click") script = BridgeClient::ClickScript(points[0], points[1], button, hold);
				else script = BridgeClient::DragScript(points[0], points[1], points[2], points[3], duration, mouse);
			}
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			return RunInputScript(connection, std::move(script), std::nullopt, std::nullopt);
		}

		if (*command == "logs") {
			const std::optional<std::string> since = args.Option("since");
			const std::optional<std::string> level = args.Option("level");
			const std::optional<std::string> tail = args.Option("tail");
			const std::optional<std::string> contains = args.Option("contains");
			const bool follow = args.Flag("follow", "f");
			if (!Connect(args, connection, exitCode)) return exitCode;
			if (!args.Finish(error)) return FailEditor(error, k_ExitUsage);
			double number = 0.0;
			if (since) {
				if (!ParseNumber(*since, number) || number < 0.0) return FailEditor("--since must be a line number from an earlier `logs` call", k_ExitUsage);
				requestArgs.AddMember("since", number);
			}
			if (tail) {
				if (!ParseNumber(*tail, number) || number < 0.0) return FailEditor("--tail must be a line count", k_ExitUsage);
				requestArgs.AddMember("tail", number);
			}
			if (level) {
				const std::string lower = ToLower(*level);
				if (lower != "trace" && lower != "info" && lower != "warn" && lower != "warning" && lower != "error" && lower != "critical") {
					return FailEditor("--level must be trace, info, warning, error or critical", k_ExitUsage);
				}
				requestArgs.AddMember("level", lower);
			}
			if (contains) requestArgs.AddMember("contains", *contains);
			Outcome outcome = Send(connection, "logs", requestArgs, timeoutOr(15));
			if (!follow || !outcome.Ok) {
				return Finish(outcome, [](const Json::Value& result) {
					PrintLogLines(result);
					if (!Options().Quiet) Note("(next: --since " + std::to_string(static_cast<int64_t>(Num(result, "next"))) + ")");
					return k_ExitOk;
				});
			}
			// --follow: keep polling until the editor goes away or Ctrl+C.
			for (;;) {
				if (Options().Json) Out(Json::Stringify(outcome.Result, false));
				else PrintLogLines(outcome.Result);
				Json::Value* next = requestArgs.FindMember("since");
				const double nextSeq = Num(outcome.Result, "next");
				if (next) *next = Json::Value(nextSeq);
				else requestArgs.AddMember("since", nextSeq);
				if (Json::Value* tailValue = requestArgs.FindMember("tail")) *tailValue = Json::Value(0);
				std::this_thread::sleep_for(std::chrono::milliseconds(500));
				outcome = Send(connection, "logs", requestArgs, timeoutOr(15));
				if (!outcome.Ok) return Finish(outcome, PrintLogLines);
			}
		}

		return FailEditor("unknown editor command '" + *command + "' (see `funke help editor`)", k_ExitUsage);
	}

} // namespace Funke::Cli
