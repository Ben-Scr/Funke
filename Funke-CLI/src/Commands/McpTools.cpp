#include "pch.hpp"
#include "McpServer.hpp"

#include "../Cli.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"

#include <stb_image_write.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace Funke::Cli::Mcp {

	namespace {
		using BridgeClient::Flag;
		using BridgeClient::Num;
		using BridgeClient::Str;
		using Instance = EditorBridge::Instance;

		Json::Value Schema(std::string_view json) {
			Json::Value schema;
			std::string error;
			if (!Json::TryParse(json, schema, &error) || !schema.IsObject()) throw std::runtime_error("bad tool schema: " + error);
			schema.AddMember("type", "object");
			if (!schema.FindMember("properties")) schema.AddMember("properties", Json::Value::MakeObject());
			return schema;
		}

		Tool Make(std::string name, std::string title, std::string description, std::string_view schema, bool readOnly,
			std::function<ToolOutput(Server&, ArgReader&, const Instance*)> run)
		{
			Tool tool;
			tool.Name = std::move(name);
			tool.Title = std::move(title);
			tool.Description = std::move(description);
			tool.InputSchema = Schema(schema);
			tool.ReadOnly = readOnly;
			tool.Run = std::move(run);
			return tool;
		}

		// Relative paths in tool arguments are relative to the editor's project.
		std::filesystem::path ProjectPath(const Instance& editor, const std::string& value) {
			std::filesystem::path path = Path::FromUtf8(value);
			if (path.is_relative() && !editor.ProjectRoot.empty()) path = Path::FromUtf8(editor.ProjectRoot) / path;
			std::error_code ec;
			return std::filesystem::absolute(path, ec).lexically_normal();
		}

		void AddMemberIf(Json::Value& object, const char* key, const std::optional<std::string>& value) {
			if (value) object.AddMember(key, *value);
		}

		std::filesystem::path UniqueTempFile(Server& server, std::string_view stem, std::string_view extension) {
			static std::atomic<uint32_t> s_Counter{ 0 };
			const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
			return server.TempDirectory() / (std::string(stem) + "-" + std::to_string(EditorBridge::GetCurrentProcessId()) + "-"
				+ std::to_string(now) + "-" + std::to_string(++s_Counter) + std::string(extension));
		}

		void AppendBytes(void* context, void* data, int size) {
			auto* bytes = static_cast<std::vector<unsigned char>*>(context);
			bytes->insert(bytes->end(), static_cast<unsigned char*>(data), static_cast<unsigned char*>(data) + size);
		}

		struct EncodedImage {
			std::vector<unsigned char> Bytes;
			std::string MimeType;
			int Width = 0;
			int Height = 0;
			int SourceWidth = 0;
			int SourceHeight = 0;
		};

		// Reads a screenshot, fits it into maxDimension (0 = keep) and encodes it for an image content block.
		bool EncodeImage(const std::filesystem::path& path, int maxDimension, bool jpeg, EncodedImage& out, std::string& outError) {
			std::unique_ptr<ImageData> image = ImageProcessing::LoadFile(path);
			if (!image || !image->Pixels) {
				outError = "could not read " + Path::ToUtf8(path);
				return false;
			}
			out.SourceWidth = image->Width;
			out.SourceHeight = image->Height;
			if (maxDimension > 0 && std::max(image->Width, image->Height) > maxDimension) {
				const double scale = static_cast<double>(maxDimension) / std::max(image->Width, image->Height);
				const int width = std::max(1, static_cast<int>(std::lround(image->Width * scale)));
				const int height = std::max(1, static_cast<int>(std::lround(image->Height * scale)));
				if (std::unique_ptr<ImageData> scaled = ImageProcessing::Resize(*image, width, height)) image = std::move(scaled);
			}
			out.Width = image->Width;
			out.Height = image->Height;
			const int written = jpeg
				? stbi_write_jpg_to_func(AppendBytes, &out.Bytes, image->Width, image->Height, 4, image->Pixels, 90)
				: stbi_write_png_to_func(AppendBytes, &out.Bytes, image->Width, image->Height, 4, image->Pixels, image->Width * 4);
			if (!written || out.Bytes.empty()) {
				outError = "could not encode the screenshot";
				return false;
			}
			out.MimeType = jpeg ? "image/jpeg" : "image/png";
			return true;
		}

		Json::Value ImageItem(const EncodedImage& image) {
			Json::Value item = Json::Value::MakeObject();
			item.AddMember("type", "image");
			item.AddMember("data", Base64(image.Bytes));
			item.AddMember("mimeType", image.MimeType);
			return item;
		}

		Json::Value TextItem(std::string text) {
			Json::Value item = Json::Value::MakeObject();
			item.AddMember("type", "text");
			item.AddMember("text", std::move(text));
			return item;
		}

		std::string SizeText(int width, int height) {
			return std::to_string(width) + "x" + std::to_string(height);
		}

		std::string FormatNumber(double value) {
			char buffer[32];
			std::snprintf(buffer, sizeof(buffer), "%g", value);
			return buffer;
		}

		// x/y pairs in 0..1, or surface pixels with pixels=true.
		bool ReadPoints(ArgReader& args, std::initializer_list<const char*> keys, const Instance& editor, std::vector<double>& out, ToolOutput& outFailure) {
			const bool pixels = args.Bool("pixels", false);
			for (const char* key : keys) {
				args.Require(key);
				const std::optional<double> value = args.Number(key, pixels ? 0.0 : -1.0, pixels ? 100000.0 : 2.0);
				out.push_back(value.value_or(0.0));
			}
			if (!args.Ok()) return false;
			if (!pixels) return true;
			std::string error;
			int exitCode = 0;
			if (!BridgeClient::NormalizePixels(editor, out, error, exitCode)) {
				outFailure = TextOutput(error, true);
				return false;
			}
			return true;
		}

		ToolOutput RunInput(Server& server, const Instance& editor, Json::Value script, const std::string& fixedStep,
			const std::filesystem::path& screenshotDir, int attachLimit, int maxDimension)
		{
			BridgeClient::InputRequest request;
			std::string error;
			if (!BridgeClient::PrepareInput(std::move(script), fixedStep, screenshotDir, request, error)) return TextOutput(error, true);
			ToolOutput output = server.Call(editor, "input", std::move(request.Args), request.TimeoutMs);
			if (attachLimit <= 0 || !output.Structured.IsObject()) return output;
			const Json::Value* shots = output.Structured.FindMember("screenshots");
			if (!shots || !shots->IsArray()) return output;
			int attached = 0;
			for (const Json::Value& shot : shots->GetArray()) {
				if (attached >= attachLimit || !Str(shot, "error").empty() || Str(shot, "path").empty()) continue;
				EncodedImage image;
				if (!EncodeImage(Path::FromUtf8(Str(shot, "path")), maxDimension, false, image, error)) continue;
				output.Content.Append(TextItem("screenshot " + Str(shot, "path") + " (" + SizeText(image.SourceWidth, image.SourceHeight) + ")"));
				output.Content.Append(ImageItem(image));
				++attached;
			}
			return output;
		}

		std::string FormatLogs(const Json::Value& result) {
			std::string text;
			if (const Json::Value* lines = result.FindMember("lines"); lines && lines->IsArray()) {
				for (const Json::Value& line : lines->GetArray()) {
					text += "[" + Str(line, "time") + "] [" + Str(line, "level") + "] " + Str(line, "message") + "\n";
				}
			}
			if (text.empty()) text = "(no matching log lines)\n";
			text += "next: " + std::to_string(static_cast<int64_t>(Num(result, "next"))) + " (pass as 'since' to read only newer lines)";
			return text;
		}

		// open_editor: the editor executable next to this funke, started for the project; waits until it has loaded.
		ToolOutput OpenEditor(Server& server, ArgReader& args) {
			const std::optional<std::string> project = args.String("project");
			const bool background = args.Bool("background", true);
			const double waitSeconds = args.Number("waitSeconds", 0.0, 1800.0).value_or(180.0);
			if (!args.Ok()) return {};

			std::filesystem::path projectDir = server.GetDefaultTarget().ProjectDir;
			if (project) {
				std::error_code ec;
				projectDir = std::filesystem::absolute(Path::FromUtf8(*project), ec).lexically_normal();
			}
			if (projectDir.filename() == "project.json") projectDir = projectDir.parent_path();
			if (projectDir.empty() || !std::filesystem::exists(projectDir / "project.json")) {
				return TextOutput("no project.json in '" + Path::ToUtf8(projectDir) + "'; pass the project folder as 'project'", true);
			}

			auto statusOf = [&](const Instance& editor, bool alreadyOpen) {
				ToolOutput output = server.Call(editor, "status", Json::Value::MakeObject(), 15000);
				if (output.Structured.IsObject()) output.Structured.AddMember("alreadyOpen", alreadyOpen);
				output.Content.Append(TextItem(alreadyOpen ? "An editor for this project was already open (pid " + std::to_string(editor.Pid) + ")."
					: "Opened the editor (pid " + std::to_string(editor.Pid) + ")" + (background ? " in the background." : ".")));
				return output;
			};

			std::string error;
			const std::vector<Instance> running = EditorBridge::ListInstances();
			if (const Instance* existing = EditorBridge::SelectInstance(running, 0, projectDir, true, error)) return statusOf(*existing, true);

			const std::filesystem::path editorExe = FindSiblingExecutable("Funke-Editor", "Funke-Editor");
			if (editorExe.empty()) return TextOutput("Funke-Editor was not found next to funke", true);
			std::vector<std::string> command{ Path::ToUtf8(editorExe), "--project=" + Path::ToUtf8(projectDir) };
			// Opens behind the user's windows and never takes focus.
			if (background) command.push_back("--background");
			unsigned long pid = 0;
			std::string loaderError;
			if (!Process::LaunchDetachedChecked(command, editorExe.parent_path(), pid, loaderError)) {
				return TextOutput("could not start " + Path::ToUtf8(editorExe) + (loaderError.empty() ? std::string() : ": " + loaderError), true);
			}
			server.GetOpenedEditors().insert(static_cast<uint32_t>(pid));

			const auto deadline = std::chrono::steady_clock::now() + std::chrono::duration<double>(waitSeconds);
			for (;;) {
				for (const Instance& instance : EditorBridge::ListInstances()) {
					if (instance.Pid != pid) continue;
					const BridgeClient::Outcome status = BridgeClient::Send(instance, "status", Json::Value::MakeObject(), 5000);
					const Json::Value* busy = status.Ok ? status.Result.FindMember("busy") : nullptr;
					const Json::Value* scripts = status.Ok ? status.Result.FindMember("scripts") : nullptr;
					if (status.Ok && (!busy || busy->IsNull()) && !(scripts && Flag(*scripts, "compiling"))) return statusOf(instance, false);
				}
				if (!Process::IsProcessRunning(pid)) {
					return TextOutput("the editor (pid " + std::to_string(pid) + ") exited while starting; its log is Funke-Editor.log in the Funke Logs folder", true);
				}
				if (std::chrono::steady_clock::now() >= deadline) {
					return TextOutput("the editor (pid " + std::to_string(pid) + ") started but is still loading; call editor_status until it reports no busy reason");
				}
				std::this_thread::sleep_for(std::chrono::milliseconds(500));
			}
		}
	}

	std::vector<Tool> CreateTools() {
		std::vector<Tool> tools;

		Tool listEditors = Make("list_editors", "List running editors",
			"Lists the Funke editors running for this user: pid, project folder, project name and version.",
			"{}", true, [](Server&, ArgReader&, const Instance*) {
				Json::Value list = Json::Value::MakeArray();
				std::string text;
				for (const Instance& instance : EditorBridge::ListInstances()) {
					Json::Value entry = Json::Value::MakeObject();
					entry.AddMember("pid", static_cast<int64_t>(instance.Pid));
					entry.AddMember("project", instance.ProjectRoot);
					entry.AddMember("projectName", instance.ProjectName);
					entry.AddMember("version", instance.Version);
					list.Append(std::move(entry));
					text += "pid " + std::to_string(instance.Pid) + "  " + instance.ProjectName + "  " + instance.ProjectRoot + "  (" + instance.Version + ")\n";
				}
				ToolOutput output = TextOutput(text.empty() ? "no Funke editor is running" : text);
				output.Structured = Json::Value::MakeObject();
				output.Structured.AddMember("editors", std::move(list));
				return output;
			});
		listEditors.UsesEditor = false;
		tools.push_back(std::move(listEditors));

		Tool openEditor = Make("open_editor", "Open a project in the editor",
			"Starts the Funke editor for a project (or reuses the one already open for it) and waits until it has loaded. "
			"By default it opens behind the user's windows without taking focus.",
			R"({"properties":{
				"project":{"type":"string","description":"Project folder (containing project.json). Default: the server's project."},
				"background":{"type":"boolean","description":"Open behind other windows without taking focus (default true)."},
				"waitSeconds":{"type":"number","description":"How long to wait for the editor to finish loading (default 180)."}}})",
			false, [](Server& server, ArgReader& args, const Instance*) { return OpenEditor(server, args); });
		openEditor.UsesEditor = false;
		tools.push_back(std::move(openEditor));

		tools.push_back(Make("close_editor", "Close an editor this server opened",
			"Closes an editor that open_editor started in this session (never the user's own editors) and waits until it has exited. "
			"Play mode is stopped first. Unsaved scenes or prefabs are refused and listed unless save or discard says what to do with them.",
			R"({"properties":{
				"save":{"type":"boolean","description":"Save unsaved scenes and prefabs before closing."},
				"discard":{"type":"boolean","description":"Close without saving unsaved changes."},
				"waitSeconds":{"type":"number","description":"How long to wait for the process to end (default 60)."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const bool save = args.Bool("save", false);
				const bool discard = args.Bool("discard", false);
				const double waitSeconds = args.Number("waitSeconds", 1.0, 600.0).value_or(60.0);
				if (args.Ok() && save && discard) args.Fail("give save or discard, not both");
				if (!args.Ok()) return {};
				if (!server.GetOpenedEditors().contains(editor->Pid)) {
					return TextOutput("the editor pid " + std::to_string(editor->Pid) + " (" + editor->ProjectRoot + ") was not opened by this MCP server "
						"and may be the user's own; ask the user to close it", true);
				}
				const BridgeClient::Outcome status = BridgeClient::Send(*editor, "status", Json::Value::MakeObject(), server.Timeout(15000));
				const std::string state = status.Ok ? Str(status.Result, "state") : std::string();
				if (state == "playing" || state == "paused" || state == "starting") {
					ToolOutput stopped = server.Call(*editor, "stop", Json::Value::MakeObject(), 60000);
					if (stopped.IsError) return stopped;
				}
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("save", save);
				request.AddMember("discard", discard);
				ToolOutput output = server.Call(*editor, "quit", std::move(request), 60000);
				if (output.IsError) return output;
				const bool closed = BridgeClient::WaitForExit(editor->Pid, static_cast<int>(waitSeconds * 1000.0));
				if (!closed) return TextOutput("the editor accepted quit but is still running (pid " + std::to_string(editor->Pid) + ")", true);
				server.GetOpenedEditors().erase(editor->Pid);
				output.Structured.AddMember("closed", true);
				output.Content = Json::Value::MakeArray();
				output.Content.Append(TextItem("Closed the editor (pid " + std::to_string(editor->Pid) + ").\n" + Json::Stringify(output.Structured, true)));
				return output;
			}));

		tools.push_back(Make("editor_status", "Editor status",
			"Project, open and unsaved scenes, state (edit, starting, playing, paused), game time, script build result with compiler errors, "
			"game surface size, a busy reason if the editor can't take commands, version and pid.",
			"{}", true, [](Server& server, ArgReader&, const Instance* editor) {
				return server.Call(*editor, "status", Json::Value::MakeObject(), 15000);
			}));

		tools.push_back(Make("play", "Enter Play mode",
			"Enters Play mode and returns once the game runs (a pending script compile finishes first). "
			"With seconds/frames the game then runs that long before the call returns.",
			R"({"properties":{
				"scene":{"type":"string","description":"Open this scene first (name or .scene path)."},
				"size":{"type":"string","description":"Fixed game surface like 1080x2400 (phone portrait); the game is laid out for exactly this resolution."},
				"fixedStep":{"type":"number","description":"Deterministic fixed frame rate in frames per second, e.g. 60."},
				"seconds":{"type":"number","description":"Game seconds to run before returning."},
				"frames":{"type":"integer","description":"Game frames to run before returning."},
				"wait":{"type":"boolean","description":"Wait until the game runs (default true)."},
				"save":{"type":"boolean","description":"Save unsaved changes when 'scene' switches scenes."},
				"discard":{"type":"boolean","description":"Discard unsaved changes when 'scene' switches scenes."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				Json::Value request = Json::Value::MakeObject();
				AddMemberIf(request, "scene", args.String("scene"));
				const std::optional<std::string> size = args.String("size");
				int width = 0, height = 0;
				if (size && !EditorBridge::ParseSize(*size, width, height)) args.Fail("'size' must look like 1080x2400");
				AddMemberIf(request, "size", size);
				if (const auto step = args.Number("fixedStep", 1.0, 1000.0)) request.AddMember("fixedStep", FormatNumber(*step));
				const double seconds = args.Number("seconds", 0.0, 86400.0).value_or(-1.0);
				const double frames = args.Integer("frames", 0, INT32_MAX).value_or(-1);
				if (seconds >= 0.0) request.AddMember("seconds", seconds);
				if (frames >= 0.0) request.AddMember("frames", frames);
				request.AddMember("wait", args.Bool("wait", true));
				request.AddMember("save", args.Bool("save", false));
				request.AddMember("discard", args.Bool("discard", false));
				if (!args.Ok()) return {};
				const double expected = std::max(seconds, frames / 30.0);
				return server.Call(*editor, "play", std::move(request), static_cast<int>((180.0 + std::max(0.0, expected) * 4.0) * 1000.0));
			}));

		for (const auto& [name, title, description] : std::initializer_list<std::tuple<const char*, const char*, const char*>>{
			{ "stop", "Stop Play mode", "Leaves Play mode, like the toolbar's Stop button. The edit scene comes back as it was." },
			{ "pause", "Pause the game", "Pauses Play mode; game time stops." },
			{ "resume", "Resume the game", "Resumes a paused game." } }) {
			const std::string command = name;
			tools.push_back(Make(name, title, description, "{}", false, [command](Server& server, ArgReader&, const Instance* editor) {
				return server.Call(*editor, command, Json::Value::MakeObject(), 60000);
			}));
		}

		tools.push_back(Make("step", "Step frames",
			"Runs a number of game frames, then pauses.",
			R"({"properties":{"frames":{"type":"integer","description":"Frames to run (default 1)."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const int frames = args.Integer("frames", 1, 1000000).value_or(1);
				if (!args.Ok()) return {};
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("frames", frames);
				return server.Call(*editor, "step", std::move(request), static_cast<int>((30.0 + frames / 10.0) * 1000.0));
			}));

		tools.push_back(Make("wait", "Let the game run",
			"In Play mode waits for game time (pauses don't count); in Edit mode for real time. Give seconds or frames.",
			R"({"properties":{
				"seconds":{"type":"number","description":"Seconds to wait."},
				"frames":{"type":"integer","description":"Frames to wait."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const double seconds = args.Number("seconds", 0.0, 86400.0).value_or(-1.0);
				const double frames = args.Integer("frames", 0, INT32_MAX).value_or(-1);
				if (args.Ok() && seconds < 0.0 && frames < 0.0) args.Fail("wait needs 'seconds' or 'frames'");
				if (!args.Ok()) return {};
				Json::Value request = Json::Value::MakeObject();
				if (seconds >= 0.0) request.AddMember("seconds", seconds);
				if (frames >= 0.0) request.AddMember("frames", frames);
				const double expected = std::max(seconds, frames / 30.0);
				return server.Call(*editor, "wait", std::move(request), static_cast<int>((30.0 + expected * 4.0) * 1000.0));
			}));

		tools.push_back(Make("exec", "Run a console command",
			"Runs one developer console line in the editor, including the game's own [DevCommand]s, and returns its output. "
			"Editor commands: editor.undo, editor.redo, editor.brush ..., package.install <name>, package.update <name>, package.status <name>; 'help' lists all.",
			R"({"properties":{"command":{"type":"string","description":"The console line, e.g. \"timescale 0.5\" or \"coins.add 50\"."}},"required":["command"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("command");
				const std::string line = args.String("command").value_or(std::string());
				if (args.Ok() && line.empty()) args.Fail("'command' must not be empty");
				if (!args.Ok()) return {};
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("command", line);
				return server.Call(*editor, "exec", std::move(request), 60000);
			}));

		tools.push_back(Make("recompile", "Recompile scripts",
			"Rebuilds the project's C# and native C++ scripts and returns the compiler errors. With the editor's default settings Play mode stops first.",
			R"({"properties":{"wait":{"type":"boolean","description":"Wait for the build to finish (default true)."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("wait", args.Bool("wait", true));
				if (!args.Ok()) return {};
				return server.Call(*editor, "recompile", std::move(request), 600000);
			}));

		tools.push_back(Make("screenshot", "Screenshot the game",
			"Renders the game camera (2D or 3D, with UI and post processing) offscreen and returns the image. Works while the editor is minimized. "
			"Without width/height it uses the current game surface, so positions in the image match tap/click positions.",
			R"({"properties":{
				"width":{"type":"integer","description":"Render width; give with height. A size other than the surface lays the UI out for that size just for this picture."},
				"height":{"type":"integer","description":"Render height."},
				"maxDimension":{"type":"integer","description":"Scale the returned image down so its longer side fits (default 1280, 0 = full size). The saved file keeps full size."},
				"format":{"type":"string","enum":["png","jpeg"],"description":"Encoding of the returned image (default png)."},
				"path":{"type":"string","description":"Also keep the full-size PNG here (relative to the project)."}}})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const std::optional<int> width = args.Integer("width", 1, 16384);
				const std::optional<int> height = args.Integer("height", 1, 16384);
				const int maxDimension = args.Integer("maxDimension", 0, 16384).value_or(1280);
				const std::string format = args.String("format").value_or("png");
				const std::optional<std::string> keepPath = args.String("path");
				if (args.Ok() && width.has_value() != height.has_value()) args.Fail("give both 'width' and 'height'");
				if (args.Ok() && format != "png" && format != "jpeg") args.Fail("'format' must be png or jpeg");
				if (!args.Ok()) return {};

				std::filesystem::path file = keepPath ? ProjectPath(*editor, *keepPath) : UniqueTempFile(server, "screenshot", ".png");
				if (file.extension().empty()) file += ".png";
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("path", Path::ToUtf8(file));
				if (width) {
					request.AddMember("width", *width);
					request.AddMember("height", *height);
				}
				ToolOutput rendered = server.Call(*editor, "screenshot", std::move(request), 60000);
				if (rendered.IsError) return rendered;

				EncodedImage image;
				std::string error;
				const bool encoded = EncodeImage(file, maxDimension, format == "jpeg", image, error);
				if (!keepPath) {
					std::error_code ec;
					std::filesystem::remove(file, ec);
				}
				if (!encoded) return TextOutput(error, true);

				ToolOutput output;
				std::string text = "Game screenshot " + SizeText(image.SourceWidth, image.SourceHeight);
				if (image.Width != image.SourceWidth) {
					text += ", shown at " + SizeText(image.Width, image.Height) + " (multiply image pixels by "
						+ FormatNumber(static_cast<double>(image.SourceWidth) / image.Width) + " for pixels=true positions, or use 0..1 positions)";
				}
				if (keepPath) text += ". Saved to " + Path::ToUtf8(file);
				output.Content.Append(ImageItem(image));
				output.Content.Append(TextItem(text + "."));
				output.Structured = Json::Value::MakeObject();
				output.Structured.AddMember("width", image.SourceWidth);
				output.Structured.AddMember("height", image.SourceHeight);
				output.Structured.AddMember("imageWidth", image.Width);
				output.Structured.AddMember("imageHeight", image.Height);
				if (keepPath) output.Structured.AddMember("path", Path::ToUtf8(file));
				return output;
			}));

		constexpr std::string_view k_PointNote = " Positions are 0..1 of the game surface from the top-left; with pixels=true they are pixels of a surface-sized screenshot.";

		tools.push_back(Make("tap", "Tap",
			std::string("Touches the game surface with one finger (which also drives the mouse, like a real touch screen) and returns when the tap is done.") + std::string(k_PointNote),
			R"({"properties":{
				"x":{"type":"number"},"y":{"type":"number"},
				"pixels":{"type":"boolean","description":"x/y are surface pixels instead of 0..1."},
				"hold":{"type":"number","description":"Seconds to hold before lifting (long press)."}},"required":["x","y"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const double hold = args.Number("hold", 0.0, 3600.0).value_or(0.0);
				std::vector<double> points;
				ToolOutput failure;
				if (!ReadPoints(args, { "x", "y" }, *editor, points, failure)) return failure;
				return RunInput(server, *editor, BridgeClient::TapScript(points[0], points[1], hold), {}, server.TempDirectory(), 0, 0);
			}));

		tools.push_back(Make("click", "Mouse click",
			std::string("Clicks a mouse button on the game surface.") + std::string(k_PointNote),
			R"({"properties":{
				"x":{"type":"number"},"y":{"type":"number"},
				"button":{"type":"string","enum":["left","right","middle"],"description":"Default left."},
				"pixels":{"type":"boolean","description":"x/y are surface pixels instead of 0..1."},
				"hold":{"type":"number","description":"Seconds to hold the button."}},"required":["x","y"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const std::string button = args.String("button").value_or("left");
				if (args.Ok() && RunAutomation::ParseMouseButton(button) < 0) args.Fail("'button' must be left, right or middle");
				const double hold = args.Number("hold", 0.0, 3600.0).value_or(0.0);
				std::vector<double> points;
				ToolOutput failure;
				if (!ReadPoints(args, { "x", "y" }, *editor, points, failure)) return failure;
				return RunInput(server, *editor, BridgeClient::ClickScript(points[0], points[1], button, hold), {}, server.TempDirectory(), 0, 0);
			}));

		tools.push_back(Make("drag", "Drag",
			std::string("Drags a finger (or the mouse with mouse=true) from one point to another with a move about every 1/60 s, so scroll views see a real drag.") + std::string(k_PointNote),
			R"({"properties":{
				"x1":{"type":"number"},"y1":{"type":"number"},"x2":{"type":"number"},"y2":{"type":"number"},
				"duration":{"type":"number","description":"Seconds the drag takes (default 0.3)."},
				"mouse":{"type":"boolean","description":"Drag with the left mouse button instead of a finger."},
				"pixels":{"type":"boolean","description":"Coordinates are surface pixels instead of 0..1."}},"required":["x1","y1","x2","y2"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const double duration = args.Number("duration", 0.0, 600.0).value_or(0.3);
				const bool mouse = args.Bool("mouse", false);
				std::vector<double> points;
				ToolOutput failure;
				if (!ReadPoints(args, { "x1", "y1", "x2", "y2" }, *editor, points, failure)) return failure;
				return RunInput(server, *editor, BridgeClient::DragScript(points[0], points[1], points[2], points[3], duration, mouse), {}, server.TempDirectory(), 0, 0);
			}));

		tools.push_back(Make("key", "Press a key",
			"Presses a keyboard key in the game: Space, A, Enter, Esc, Left, LeftShift, F1, ...",
			R"({"properties":{
				"key":{"type":"string","description":"Key name, e.g. Space, W, Enter, Esc, Left, LeftShift, F1."},
				"hold":{"type":"number","description":"Seconds to hold the key down."}},"required":["key"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("key");
				const std::string key = args.String("key").value_or(std::string());
				const double hold = args.Number("hold", 0.0, 3600.0).value_or(0.0);
				if (args.Ok() && RunAutomation::ParseKeyName(key) < 0) args.Fail("unknown key '" + key + "'");
				if (!args.Ok()) return {};
				return RunInput(server, *editor, BridgeClient::KeyScript(key, hold), {}, server.TempDirectory(), 0, 0);
			}));

		tools.push_back(Make("run_input", "Run an input script",
			"Runs a timed input script in Play mode (touch, mouse, wheel, keys, text, virtual gamepad, console commands, screenshots) and returns "
			"each command's output and the screenshots. Format: {\"steps\":[{\"at\":\"0.5s\",\"touch\":[0.5,0.4],\"action\":\"tap\"},"
			"{\"at\":\"1s\",\"key\":\"Space\"},{\"at\":\"2s\",\"command\":\"coins.add 5\"},{\"at\":\"3s\",\"screenshot\":\"after.png\"},{\"at\":\"4s\",\"quit\":true}]}. "
			"Times are game time (\"0.5s\" or frames \"30f\").",
			R"({"properties":{
				"script":{"type":"object","description":"The input script with a 'steps' array."},
				"fixedStep":{"type":"number","description":"Deterministic fixed frame rate in frames per second."},
				"screenshotDir":{"type":"string","description":"Where relative screenshot names land (default: a temporary folder)."},
				"attachScreenshots":{"type":"integer","description":"How many of the script's screenshots to return as images (default 4, 0 = none)."},
				"maxDimension":{"type":"integer","description":"Longer side of returned screenshot images (default 1024)."}},"required":["script"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("script");
				const Json::Value* script = args.Object("script");
				const std::optional<double> fixedStep = args.Number("fixedStep", 1.0, 1000.0);
				const std::optional<std::string> screenshotDir = args.String("screenshotDir");
				const int attach = args.Integer("attachScreenshots", 0, 32).value_or(4);
				const int maxDimension = args.Integer("maxDimension", 0, 16384).value_or(1024);
				if (!args.Ok() || !script) return {};
				return RunInput(server, *editor, *script, fixedStep ? FormatNumber(*fixedStep) : std::string(),
					screenshotDir ? ProjectPath(*editor, *screenshotDir) : server.TempDirectory(), attach, maxDimension);
			}));

		tools.push_back(Make("set_surface", "Set the game surface",
			"Fixes the game's screen size (e.g. 1080x2400 for a phone) until Play mode stops, or clears it with clear=true.",
			R"({"properties":{
				"size":{"type":"string","description":"Like 1080x2400."},
				"clear":{"type":"boolean","description":"Go back to the Game View's own size."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const std::optional<std::string> size = args.String("size");
				const bool clear = args.Bool("clear", false);
				int width = 0, height = 0;
				if (args.Ok() && !clear && (!size || !EditorBridge::ParseSize(*size, width, height))) args.Fail("give 'size' like 1080x2400, or clear=true");
				if (!args.Ok()) return {};
				Json::Value request = Json::Value::MakeObject();
				if (clear) request.AddMember("clear", true);
				else request.AddMember("size", *size);
				return server.Call(*editor, "surface", std::move(request), 15000);
			}));

		tools.push_back(Make("open_scene", "Open a scene",
			"Opens a scene in the editor (Edit mode only). Unsaved changes in the current scene need save=true or discard=true.",
			R"({"properties":{
				"scene":{"type":"string","description":"Scene name, or a .scene path (relative to the project)."},
				"save":{"type":"boolean"},"discard":{"type":"boolean"}},"required":["scene"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("scene");
				const std::string scene = args.String("scene").value_or(std::string());
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("scene", Path::FromUtf8(scene).extension() == ".scene" ? Path::ToUtf8(ProjectPath(*editor, scene)) : scene);
				request.AddMember("save", args.Bool("save", false));
				request.AddMember("discard", args.Bool("discard", false));
				if (!args.Ok()) return {};
				return server.Call(*editor, "open-scene", std::move(request), 60000);
			}));

		tools.push_back(Make("save_scene", "Save scenes",
			"Saves the open scenes with unsaved changes (Edit mode only).",
			"{}", false, [](Server& server, ArgReader&, const Instance* editor) {
				return server.Call(*editor, "save-scene", Json::Value::MakeObject(), 60000);
			}));

		tools.push_back(Make("select", "Select an entity",
			"Selects the first entity with this name (or persistent id) in the open scene, like a click in the Hierarchy, so the Inspector and gizmos show it.",
			R"({"properties":{
				"entity":{"type":"string","description":"Entity name or persistent id."},
				"clear":{"type":"boolean","description":"Clear the selection instead."}}})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				const std::optional<std::string> entity = args.String("entity");
				const bool clear = args.Bool("clear", false);
				if (args.Ok() && !entity && !clear) args.Fail("give 'entity', or clear=true");
				if (!args.Ok()) return {};
				Json::Value request = Json::Value::MakeObject();
				request.AddMember("entity", clear ? std::string() : *entity);
				return server.Call(*editor, "select", std::move(request), 30000);
			}));

		tools.push_back(Make("logs", "Read the log",
			"Editor and game log lines (newest last). Pass the returned 'next' number as 'since' to read only newer lines.",
			R"({"properties":{
				"since":{"type":"integer","description":"Only lines after this number (from an earlier call)."},
				"level":{"type":"string","enum":["trace","info","warning","error","critical"],"description":"Minimum level."},
				"tail":{"type":"integer","description":"At most this many lines (default 200)."},
				"contains":{"type":"string","description":"Only lines containing this text (case-insensitive)."}}})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				Json::Value request = Json::Value::MakeObject();
				if (const auto since = args.Number("since", 0.0, 9.0e15)) request.AddMember("since", *since);
				if (const auto tail = args.Integer("tail", 0, 100000)) request.AddMember("tail", *tail);
				AddMemberIf(request, "level", args.String("level"));
				AddMemberIf(request, "contains", args.String("contains"));
				if (!args.Ok()) return {};
				ToolOutput output = server.Call(*editor, "logs", std::move(request), 15000);
				if (output.IsError || !output.Structured.IsObject()) return output;
				ToolOutput text = TextOutput(FormatLogs(output.Structured));
				text.Structured = std::move(output.Structured);
				return text;
			}));

		// Structured scene queries and transactional edits (format version 1).
		constexpr std::string_view k_SceneTokens = " IDs and 64-bit numbers are decimal strings; use the IDs returned by list_scenes and list_entities.";

		tools.push_back(Make("list_scenes", "List loaded scenes",
			std::string("Loaded scenes with editorSessionId, sceneId, sceneInstanceId, context (edit/play), revision, schemaRevision and dirty state; "
				"apply_changes needs these tokens. In Play mode the scenes are the running game's (context runtime) and read-only.") + std::string(k_SceneTokens),
			R"({"properties":{"context":{"type":"string","enum":["edit","runtime"],"description":"Fails unless the editor is in this mode (runtime = Play mode)."}}})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				Json::Value request = Json::Value::MakeObject();
				AddMemberIf(request, "context", args.String("context"));
				if (!args.Ok()) return {};
				return server.Call(*editor, "scenes", std::move(request), 15000);
			}));

		tools.push_back(Make("list_entities", "List entities",
			std::string("Entities of a scene, sorted by persistent id, with paging (pass nextCursor back as cursor with the same filters).") + std::string(k_SceneTokens),
			R"({"properties":{
				"sceneId":{"type":"string"},"context":{"type":"string","enum":["edit","runtime"]},
				"name":{"type":"string","description":"Name substring."},"parentId":{"type":"string"},
				"component":{"type":"string","description":"Only entities with this component."},
				"limit":{"type":"integer","description":"1-500, default 100."},"cursor":{"type":"string"}},"required":["sceneId"]})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("sceneId");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "sceneId", "context", "name", "parentId", "component", "cursor" }) AddMemberIf(request, key, args.String(key));
				if (const auto limit = args.Integer("limit", 1, 500)) request.AddMember("limit", *limit);
				if (!args.Ok()) return {};
				return server.Call(*editor, "entities", std::move(request), 15000);
			}));

		tools.push_back(Make("inspect_entity", "Inspect an entity",
			std::string("Component values of one entity, optionally projected to one component and property. C# script fields: component \"script:Fully.Qualified.Class\".") + std::string(k_SceneTokens),
			R"({"properties":{
				"sceneId":{"type":"string"},"entityId":{"type":"string"},"context":{"type":"string","enum":["edit","runtime"]},
				"sceneInstanceId":{"type":"string"},"component":{"type":"string"},"property":{"type":"string"}},"required":["sceneId","entityId"]})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("sceneId");
				args.Require("entityId");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "sceneId", "entityId", "context", "sceneInstanceId", "component", "property" }) AddMemberIf(request, key, args.String(key));
				if (!args.Ok()) return {};
				return server.Call(*editor, "inspect", std::move(request), 15000);
			}));

		tools.push_back(Make("component_schema", "Component schema",
			"Registered metadata of a component: property paths, types, ranges, enums, dependencies, conflicts and editability. "
			"For C# scripts use \"script:Fully.Qualified.Class\" with sceneId and entityId.",
			R"({"properties":{
				"component":{"type":"string"},"sceneId":{"type":"string"},"entityId":{"type":"string"},
				"context":{"type":"string","enum":["edit","runtime"]}},"required":["component"]})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("component");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "component", "sceneId", "entityId", "context" }) AddMemberIf(request, key, args.String(key));
				if (!args.Ok()) return {};
				return server.Call(*editor, "schema", std::move(request), 15000);
			}));

		tools.push_back(Make("apply_changes", "Apply scene changes",
			"Applies a validated, undoable batch of scene edits as one undo step: entity.create (localId, name), entity.rename, entity.delete, "
			"entity.parent, component.add, component.remove, property.set, prefab.instantiate (localId, prefab: GUID or project path, optional name), "
			"prefab.revert (entity; optional path from inspect_entity's prefab.overrides, else all overrides), prefab.unpack (entity); "
			"or history.undo / history.redo alone. "
			"Batch: {\"schemaVersion\":1,\"requestId\":\"unique-id\",\"target\":{\"editorSessionId\":\"..\",\"context\":\"edit\",\"sceneId\":\"..\",\"sceneInstanceId\":\"..\"},"
			"\"expectedRevision\":\"..\",\"expectedSchemaRevision\":\"..\",\"dryRun\":false,\"operations\":[{\"op\":\"entity.create\",\"localId\":\"p\",\"name\":\"Player\"},"
			"{\"op\":\"component.add\",\"entity\":{\"localId\":\"p\"},\"component\":\"Transform2D\"},"
			"{\"op\":\"property.set\",\"entity\":{\"localId\":\"p\"},\"component\":\"Transform2D\",\"property\":\"Position\",\"value\":[2,3]}]}. "
			"Tokens come from list_scenes; use a new requestId for every changed request. Nothing is saved until save_scene.",
			R"({"properties":{"batch":{"type":"object","description":"The batch described above."}},"required":["batch"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("batch");
				const Json::Value* batch = args.Object("batch");
				if (!args.Ok() || !batch) return {};
				return server.Call(*editor, "apply", *batch, 60000);
			}));

		tools.push_back(Make("apply_prefab", "Apply overrides to a prefab",
			"Writes the overrides of the prefab instance containing entityId into its .prefab file and refreshes every open instance, "
			"like the Inspector's Apply All. Not undoable; changed is false when the instance has no overrides. Edit mode only.",
			R"({"properties":{"sceneId":{"type":"string"},"entityId":{"type":"string"},"editorSessionId":{"type":"string"},
				"sceneInstanceId":{"type":"string"},"expectedRevision":{"type":"string"}},"required":["sceneId","entityId"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("sceneId");
				args.Require("entityId");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "sceneId", "entityId", "editorSessionId", "sceneInstanceId", "expectedRevision" }) AddMemberIf(request, key, args.String(key));
				if (!args.Ok()) return {};
				return server.Call(*editor, "prefab-apply", std::move(request), 60000);
			}));

		tools.push_back(Make("prefab_mode", "Open, save or close Prefab Mode",
			"Prefab Mode edits a .prefab like double-clicking it in the Asset Browser. action open (prefab: GUID or project path) enters it; "
			"while open, list_scenes shows the prefab as a scene of kind \"prefab\" with rootId, and list_entities, inspect_entity and "
			"apply_changes edit its contents (parent new entities under rootId; prefab.instantiate there nests another prefab). "
			"action save writes it, close leaves (unsaved changes are refused unless save or discard), status reports it. Edit mode only.",
			R"({"properties":{
				"action":{"type":"string","enum":["open","save","close","status"]},
				"prefab":{"type":"string","description":"For open: prefab GUID or project path such as Assets/Prefabs/Crate.prefab."},
				"save":{"type":"boolean","description":"open/close: save unsaved Prefab Mode changes first."},
				"discard":{"type":"boolean","description":"open/close: drop unsaved Prefab Mode changes."}},"required":["action"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("action");
				const std::string action = args.String("action").value_or(std::string());
				Json::Value request = Json::Value::MakeObject();
				AddMemberIf(request, "prefab", args.String("prefab"));
				request.AddMember("save", args.Bool("save", false));
				request.AddMember("discard", args.Bool("discard", false));
				if (args.Ok() && action != "open" && action != "save" && action != "close" && action != "status") args.Fail("action must be open, save, close or status");
				if (args.Ok() && action == "open" && Str(request, "prefab").empty()) args.Fail("open needs prefab");
				if (!args.Ok()) return {};
				return server.Call(*editor, "prefab-" + action, std::move(request), action == "status" ? 15000 : 60000);
			}));

		tools.push_back(Make("create_prefab", "Create a prefab from an entity",
			"Saves the entity and its children as a new .prefab and links them as its instance, like dragging it from the Hierarchy "
			"onto the Asset Browser. Default path: Assets/Prefabs/<entity name>.prefab (numbered when taken); an explicit path must be free. "
			"Child prefab instances stay nested. Writes a file at once; save the scene with save_scene. Edit mode only.",
			R"({"properties":{"sceneId":{"type":"string"},"entityId":{"type":"string"},
				"path":{"type":"string","description":"Project path of the new prefab, e.g. Assets/Prefabs/Tower.prefab."},
				"sceneInstanceId":{"type":"string"},"expectedRevision":{"type":"string"}},"required":["sceneId","entityId"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("sceneId");
				args.Require("entityId");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "sceneId", "entityId", "path", "sceneInstanceId", "expectedRevision" }) AddMemberIf(request, key, args.String(key));
				if (!args.Ok()) return {};
				return server.Call(*editor, "prefab-create", std::move(request), 60000);
			}));

		tools.push_back(Make("create_prefab_variant", "Create a prefab variant",
			"Writes a variant of a prefab (inherits everything, no overrides yet), like the Asset Browser's Create Variant. "
			"Default path: \"<base> Variant.prefab\" next to the base. Edit it with prefab_mode.",
			R"({"properties":{"prefab":{"type":"string","description":"Base prefab GUID or project path."},
				"path":{"type":"string","description":"Project path of the new variant."}},"required":["prefab"]})",
			false, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("prefab");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "prefab", "path" }) AddMemberIf(request, key, args.String(key));
				if (!args.Ok()) return {};
				return server.Call(*editor, "prefab-variant", std::move(request), 60000);
			}));

		tools.push_back(Make("apply_status", "Status of a batch",
			"The cached result of an earlier apply_changes request (kept ten minutes).",
			R"({"properties":{"requestId":{"type":"string"},"editorSessionId":{"type":"string"}},"required":["requestId","editorSessionId"]})",
			true, [](Server& server, ArgReader& args, const Instance* editor) -> ToolOutput {
				args.Require("requestId");
				args.Require("editorSessionId");
				Json::Value request = Json::Value::MakeObject();
				for (const char* key : { "requestId", "editorSessionId" }) AddMemberIf(request, key, args.String(key));
				if (!args.Ok()) return {};
				return server.Call(*editor, "apply-status", std::move(request), 15000);
			}));

		return tools;
	}

} // namespace Funke::Cli::Mcp
