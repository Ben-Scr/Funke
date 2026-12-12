#pragma once
#include "DevTools/EditorBridge.hpp"
#include "Serialization/Json.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Client side of the Editor Bridge, shared by `funke editor` and `funke mcp`.
namespace Funke::Cli::BridgeClient {

	// Beyond k_ExitFailure: the editor is there but can't take the command right now, or there is none.
	constexpr int k_ExitBusy = 3;
	constexpr int k_ExitNoEditor = 4;

	struct Target {
		uint32_t Pid = 0;
		std::filesystem::path ProjectDir;
		// An explicit project never falls back to "the only editor running".
		bool ExplicitProject = false;
	};

	// The editor for the target; on failure outExitCode is k_ExitNoEditor or k_ExitFailure.
	bool Resolve(const Target& target, EditorBridge::Instance& out, std::string& outError, int& outExitCode);

	struct Outcome {
		bool Ok = false;
		bool Busy = false;
		bool Unreachable = false;
		std::string Error;
		std::string Command;
		Json::Value Result;
	};

	Outcome Send(const EditorBridge::Instance& editor, const std::string& command, Json::Value args, int timeoutMs);

	// The exit code for a failed outcome (busy, unreachable or failed).
	int FailureExitCode(const Outcome& outcome);

	// After an accepted `quit`: true once the editor process has ended.
	bool WaitForExit(uint32_t pid, int timeoutMs);

	// Pixel positions (x, y pairs) of the game surface to 0..1, using the editor's current surface size.
	bool NormalizePixels(const EditorBridge::Instance& editor, std::vector<double>& points, std::string& outError, int& outExitCode);

	// Input scripts for the single-gesture commands; positions are 0..1 of the game surface.
	Json::Value TapScript(double x, double y, double hold);
	Json::Value ClickScript(double x, double y, std::string_view button, double hold);
	// Intermediate moves about every 1/60 s, so scroll views see a real drag with a velocity.
	Json::Value DragScript(double x1, double y1, double x2, double y2, double duration, bool mouse);
	Json::Value KeyScript(std::string_view key, double hold);

	struct InputRequest {
		Json::Value Args;
		int TimeoutMs = 0;
	};
	// Validates the script (so a broken one fails with its step number before reaching the editor)
	// and builds the "input" request with a timeout derived from the script's length.
	bool PrepareInput(Json::Value script, const std::string& fixedStep, const std::filesystem::path& screenshotDir,
		InputRequest& out, std::string& outError);

	std::string Str(const Json::Value& value, std::string_view key);
	double Num(const Json::Value& value, std::string_view key);
	bool Flag(const Json::Value& value, std::string_view key);

} // namespace Funke::Cli::BridgeClient
