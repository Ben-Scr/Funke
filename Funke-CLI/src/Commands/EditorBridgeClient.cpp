#include "pch.hpp"
#include "EditorBridgeClient.hpp"

#include "../Cli.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

namespace Funke::Cli::BridgeClient {

	namespace {
		std::string FormatNumber(double value) {
			char buffer[32];
			std::snprintf(buffer, sizeof(buffer), "%.4g", value);
			return buffer;
		}

		// Step times as RunAutomation reads them ("0.25s").
		Json::Value Step(double seconds) {
			Json::Value step = Json::Value::MakeObject();
			step.AddMember("at", FormatNumber(std::max(0.0, seconds)) + "s");
			return step;
		}

		Json::Value Position(double x, double y) {
			Json::Value position = Json::Value::MakeArray();
			position.Append(x);
			position.Append(y);
			return position;
		}

		Json::Value Script(Json::Value steps) {
			Json::Value script = Json::Value::MakeObject();
			script.AddMember("steps", std::move(steps));
			return script;
		}
	}

	bool Resolve(const Target& target, EditorBridge::Instance& out, std::string& outError, int& outExitCode) {
		const std::vector<EditorBridge::Instance> instances = EditorBridge::ListInstances();
		const EditorBridge::Instance* chosen = EditorBridge::SelectInstance(instances, target.Pid, target.ProjectDir, target.ExplicitProject, outError);
		if (!chosen) {
			outExitCode = instances.empty() || target.Pid != 0 ? k_ExitNoEditor : k_ExitFailure;
			return false;
		}
		if (chosen->Protocol != EditorBridge::k_ProtocolVersion) {
			outError = "the editor (pid " + std::to_string(chosen->Pid) + ", " + chosen->Version + ") speaks bridge protocol "
				+ std::to_string(chosen->Protocol) + ", this funke speaks " + std::to_string(EditorBridge::k_ProtocolVersion)
				+ "; use the funke.exe next to that editor";
			outExitCode = k_ExitFailure;
			return false;
		}
		out = *chosen;
		return true;
	}

	Outcome Send(const EditorBridge::Instance& editor, const std::string& command, Json::Value args, int timeoutMs) {
		Outcome outcome;
		outcome.Command = command;
		EditorBridge::Request request;
		request.Id = "1";
		request.Token = editor.Token;
		request.Command = command;
		request.Args = std::move(args);
		request.TimeoutMs = timeoutMs;
		std::string reply;
		// The client waits a little longer than the editor, so the editor's own "timeout" answer arrives.
		if (!EditorBridge::Exchange(editor.Endpoint, EditorBridge::FormatRequest(request), timeoutMs + 3000, reply, outcome.Error)) {
			outcome.Busy = outcome.Error.find("timed out") != std::string::npos;
			outcome.Unreachable = !outcome.Busy;
			outcome.Error = "editor pid " + std::to_string(editor.Pid) + ": " + outcome.Error;
			return outcome;
		}
		EditorBridge::Response response;
		if (!EditorBridge::ParseResponse(reply, response, outcome.Error)) return outcome;
		outcome.Ok = response.Ok;
		outcome.Busy = response.Busy;
		outcome.Error = response.Error;
		outcome.Result = std::move(response.Result);
		return outcome;
	}

	int FailureExitCode(const Outcome& outcome) {
		return outcome.Unreachable ? k_ExitNoEditor : outcome.Busy ? k_ExitBusy : k_ExitFailure;
	}

	bool WaitForExit(uint32_t pid, int timeoutMs) {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
		while (Process::IsProcessRunning(pid)) {
			if (std::chrono::steady_clock::now() >= deadline) return false;
			std::this_thread::sleep_for(std::chrono::milliseconds(100));
		}
		return true;
	}

	bool NormalizePixels(const EditorBridge::Instance& editor, std::vector<double>& points, std::string& outError, int& outExitCode) {
		const Outcome status = Send(editor, "status", Json::Value::MakeObject(), 10000);
		if (!status.Ok) {
			outError = status.Error;
			outExitCode = status.Unreachable ? k_ExitNoEditor : k_ExitFailure;
			return false;
		}
		const Json::Value* surface = status.Result.FindMember("surface");
		const double width = surface ? Num(*surface, "width") : 0.0;
		const double height = surface ? Num(*surface, "height") : 0.0;
		if (width <= 0.0 || height <= 0.0) {
			outError = "the editor reported no game surface size";
			outExitCode = k_ExitFailure;
			return false;
		}
		for (size_t i = 0; i < points.size(); ++i) points[i] /= (i % 2 == 0 ? width : height);
		return true;
	}

	Json::Value TapScript(double x, double y, double hold) {
		Json::Value steps = Json::Value::MakeArray();
		Json::Value tap = Step(0.0);
		tap.AddMember("touch", Position(x, y));
		tap.AddMember("action", hold > 0.0 ? "down" : "tap");
		steps.Append(std::move(tap));
		if (hold > 0.0) {
			Json::Value up = Step(hold);
			up.AddMember("touch", Position(x, y));
			up.AddMember("action", "up");
			steps.Append(std::move(up));
		}
		return Script(std::move(steps));
	}

	Json::Value ClickScript(double x, double y, std::string_view button, double hold) {
		Json::Value steps = Json::Value::MakeArray();
		Json::Value click = Step(0.0);
		click.AddMember("mouse", Position(x, y));
		click.AddMember("button", std::string(button));
		click.AddMember("action", hold > 0.0 ? "down" : "press");
		steps.Append(std::move(click));
		if (hold > 0.0) {
			Json::Value up = Step(hold);
			up.AddMember("mouse", Position(x, y));
			up.AddMember("button", std::string(button));
			up.AddMember("action", "up");
			steps.Append(std::move(up));
		}
		return Script(std::move(steps));
	}

	Json::Value DragScript(double x1, double y1, double x2, double y2, double duration, bool mouse) {
		const int moves = std::max(1, static_cast<int>(std::round(duration * 60.0)));
		auto point = [&](double t, const char* action) {
			Json::Value step = Step(duration * t);
			const Json::Value position = Position(x1 + (x2 - x1) * t, y1 + (y2 - y1) * t);
			if (mouse) {
				step.AddMember("mouse", position);
				if (std::string_view(action) != "move") {
					step.AddMember("button", "left");
					step.AddMember("action", action);
				}
			}
			else {
				step.AddMember("touch", position);
				step.AddMember("action", action);
			}
			return step;
		};
		Json::Value steps = Json::Value::MakeArray();
		steps.Append(point(0.0, "down"));
		for (int i = 1; i <= moves; ++i) steps.Append(point(static_cast<double>(i) / moves, "move"));
		steps.Append(point(1.0, "up"));
		return Script(std::move(steps));
	}

	Json::Value KeyScript(std::string_view key, double hold) {
		Json::Value steps = Json::Value::MakeArray();
		if (hold > 0.0) {
			Json::Value down = Step(0.0);
			down.AddMember("key", std::string(key));
			down.AddMember("action", "down");
			Json::Value up = Step(hold);
			up.AddMember("key", std::string(key));
			up.AddMember("action", "up");
			steps.Append(std::move(down));
			steps.Append(std::move(up));
		}
		else {
			Json::Value press = Step(0.0);
			press.AddMember("key", std::string(key));
			steps.Append(std::move(press));
		}
		return Script(std::move(steps));
	}

	bool PrepareInput(Json::Value script, const std::string& fixedStep, const std::filesystem::path& screenshotDir,
		InputRequest& out, std::string& outError)
	{
		RunAutomation::Script parsed;
		if (!RunAutomation::ParseScript(Json::Stringify(script), parsed, outError)) {
			outError = "input script: " + outError;
			return false;
		}
		double lastSeconds = 0.0;
		int64_t lastFrame = 0;
		for (const RunAutomation::Step& step : parsed.Steps) {
			lastSeconds = std::max(lastSeconds, step.At.Seconds);
			lastFrame = std::max(lastFrame, step.At.Frame);
		}
		out.Args = Json::Value::MakeObject();
		out.Args.AddMember("script", std::move(script));
		if (!fixedStep.empty()) out.Args.AddMember("fixedStep", fixedStep);
		out.Args.AddMember("screenshotDir", Path::ToUtf8(screenshotDir));
		// Game time can run slower than the wall clock (fixed step on a slow machine, a hitch while compiling).
		const double expectedSeconds = std::max(lastSeconds, static_cast<double>(lastFrame) / 30.0);
		out.TimeoutMs = static_cast<int>(std::min(3600.0, 30.0 + expectedSeconds * 4.0) * 1000.0);
		return true;
	}

	std::string Str(const Json::Value& value, std::string_view key) {
		const Json::Value* member = value.FindMember(key);
		return member ? member->AsStringOr() : std::string();
	}

	double Num(const Json::Value& value, std::string_view key) {
		const Json::Value* member = value.FindMember(key);
		return member ? member->AsDoubleOr(0.0) : 0.0;
	}

	bool Flag(const Json::Value& value, std::string_view key) {
		const Json::Value* member = value.FindMember(key);
		return member && member->AsBoolOr(false);
	}

} // namespace Funke::Cli::BridgeClient
