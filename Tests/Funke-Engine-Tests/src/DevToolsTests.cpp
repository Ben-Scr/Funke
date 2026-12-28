#include <doctest/doctest.h>

#include "Core/KeyCode.hpp"
#include "Core/Time.hpp"
#include "DevTools/DevConsole.hpp"
#include "DevTools/RunAutomation.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptPreferences.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <SDL3/SDL_events.h>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	struct ConsoleReset {
		ConsoleReset() { DevConsole::ResetForTests(); }
		~ConsoleReset() { DevConsole::ResetForTests(); }
	};

	struct TempDir {
		TempDir() {
			Root = std::filesystem::temp_directory_path()
				/ ("FunkeDevTools-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root);
		}
		~TempDir() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}
		std::filesystem::path Root;
	};

	std::vector<std::string> OutputLines() {
		std::vector<std::string> lines;
		for (const DevConsole::HistoryEntry& entry : DevConsole::GetHistory()) {
			if (entry.Type == DevConsole::HistoryEntry::Kind::Output) lines.push_back(entry.Text);
		}
		return lines;
	}
}

TEST_CASE("DevConsole tokenizes quoted words and splits commands outside quotes") {
	CHECK(DevConsole::Tokenize("  teleport  Goal ") == std::vector<std::string>{ "teleport", "Goal" });
	CHECK(DevConsole::Tokenize("say \"hello world\" now") == std::vector<std::string>{ "say", "hello world", "now" });
	CHECK(DevConsole::Tokenize("say \"a \\\"quoted\\\" word\"") == std::vector<std::string>{ "say", "a \"quoted\" word" });
	CHECK(DevConsole::Tokenize("set \"\"") == std::vector<std::string>{ "set", "" });

	CHECK(DevConsole::SplitCommands("timescale 0.5; echo hi ;; ") == std::vector<std::string>{ "timescale 0.5", "echo hi" });
	CHECK(DevConsole::SplitCommands("echo \"a;b\"; quit") == std::vector<std::string>{ "echo \"a;b\"", "quit" });

	bool value = false;
	CHECK((DevConsole::ParseBool("ON", value) && value));
	CHECK((DevConsole::ParseBool("0", value) && !value));
	CHECK_FALSE(DevConsole::ParseBool("maybe", value));
}

TEST_CASE("DevConsole runs native commands, reports unknown ones and keeps a history") {
	ConsoleReset reset;
	std::vector<std::string> received;
	DevConsole::Register("Coins.Add", "<amount>", "Adds coins", [&](const std::vector<std::string>& args) {
		received = args;
		if (args.empty()) return DevCommandResult::Error("Missing amount.");
		return DevCommandResult::Ok("Coins +" + args[0]);
	});

	// Names are case-insensitive.
	DevCommandResult result = DevConsole::Execute("coins.add 50");
	CHECK(result.Result == DevCommandResult::Status::Ok);
	CHECK(result.Output == "Coins +50");
	CHECK(received == std::vector<std::string>{ "50" });

	result = DevConsole::Execute("COINS.ADD");
	CHECK(result.Result == DevCommandResult::Status::Error);

	result = DevConsole::Execute("nope 1");
	CHECK(result.Result == DevCommandResult::Status::NotFound);
	CHECK(result.Output.find("nope") != std::string::npos);

	// The status is the first failure, the output joins every command.
	result = DevConsole::Execute("coins.add 1; nope; coins.add 2");
	CHECK(result.Result == DevCommandResult::Status::NotFound);
	CHECK(result.Output.find("Coins +1") != std::string::npos);
	CHECK(result.Output.find("Coins +2") != std::string::npos);

	const std::vector<DevConsole::HistoryEntry> history = DevConsole::GetHistory();
	REQUIRE(history.size() >= 2);
	CHECK(history.front().Type == DevConsole::HistoryEntry::Kind::Input);
	CHECK(history.front().Text == "> coins.add 50");

	DevConsole::Unregister("coins.add");
	CHECK_FALSE(DevConsole::HasNativeCommand("coins.add"));
}

TEST_CASE("DevConsole built-ins: echo, timescale, physics.debug, help, clear") {
	ConsoleReset reset;
	DevConsole::RegisterBuiltInCommands();
	DevConsole::RegisterBuiltInCommands(); // idempotent

	CHECK(DevConsole::Execute("echo hello \"big world\"").Output == "hello big world");

	// No Application here, so Time ignores the value; the command still parses and reports.
	const float previousScale = Time::GetTimeScale();
	const DevCommandResult scale = DevConsole::Execute("timescale 0.5");
	CHECK(scale.Result == DevCommandResult::Status::Ok);
	CHECK(scale.Output.rfind("timescale ", 0) == 0);
	CHECK(DevConsole::Execute("timescale fast").Result == DevCommandResult::Status::Error);
	Time::SetTimeScale(previousScale);

	CHECK(DevConsole::Execute("physics.debug on").Output == "physics.debug on");
	CHECK(DevConsole::Execute("physics.debug").Output == "physics.debug off");
	CHECK(DevConsole::Execute("physics.debug sideways").Result == DevCommandResult::Status::Error);

	const std::string help = DevConsole::Execute("help physics").Output;
	CHECK(help.find("physics.debug") != std::string::npos);
	CHECK(help.find("timescale") == std::string::npos);

	DevConsole::Execute("clear");
	CHECK(OutputLines().empty());
}

TEST_CASE("DevConsole open state follows availability") {
	ConsoleReset reset;
	DevConsole::SetOpen(true);
	CHECK_FALSE(DevConsole::IsOpen());
	DevConsole::SetEnabled(true);
	DevConsole::SetOpen(true);
	CHECK(DevConsole::IsOpen());
	DevConsole::SetEnabled(false);
	CHECK_FALSE(DevConsole::IsOpen());
}

TEST_CASE("RunAutomation parses times, frames, keys and mouse buttons") {
	RunAutomation::Moment moment;
	REQUIRE(RunAutomation::ParseMoment("3.5s", moment));
	CHECK(moment.Seconds == doctest::Approx(3.5));
	CHECK(moment.Frame == -1);
	REQUIRE(RunAutomation::ParseMoment("2", moment));
	CHECK(moment.Seconds == doctest::Approx(2.0));
	REQUIRE(RunAutomation::ParseMoment("250ms", moment));
	CHECK(moment.Seconds == doctest::Approx(0.25));
	REQUIRE(RunAutomation::ParseMoment("120f", moment));
	CHECK(moment.Frame == 120);
	CHECK(moment.Text == "120f");
	CHECK_FALSE(RunAutomation::ParseMoment("-1s", moment));
	CHECK_FALSE(RunAutomation::ParseMoment("1.5f", moment));
	CHECK_FALSE(RunAutomation::ParseMoment("soon", moment));

	CHECK(RunAutomation::ParseKeyName("Space") == static_cast<int>(KeyCode::Space));
	CHECK(RunAutomation::ParseKeyName("d") == static_cast<int>(KeyCode::D));
	CHECK(RunAutomation::ParseKeyName("7") == static_cast<int>(KeyCode::Alpha7));
	CHECK(RunAutomation::ParseKeyName("Down") == static_cast<int>(KeyCode::Bottom));
	CHECK(RunAutomation::ParseKeyName("F8") == static_cast<int>(KeyCode::F8));
	CHECK(RunAutomation::ParseKeyName("LeftShift") == static_cast<int>(KeyCode::LeftShift));
	CHECK(RunAutomation::ParseKeyName("F26") == -1);
	CHECK(RunAutomation::ParseKeyName("Banana") == -1);

	CHECK(RunAutomation::ParseMouseButton("Left") == 0);
	CHECK(RunAutomation::ParseMouseButton("right") == 1);
	CHECK(RunAutomation::ParseMouseButton("thumb") == -1);
}

TEST_CASE("RunAutomation reads input scripts and rejects broken steps with their number") {
	RunAutomation::Script script;
	std::string error;
	REQUIRE(RunAutomation::ParseScript(R"({
		"fixedStep": 50,
		"steps": [
			{ "at": "0.5s", "key": "D", "action": "down" },
			{ "at": 1.5, "key": "D", "action": "up" },
			{ "frame": 90, "key": "Space" },
			{ "at": "2s", "mouse": [0.5, 0.25], "button": "left" },
			{ "at": "2s", "mouse": [0.6, 0.25] },
			{ "at": "3s", "touch": [0.1, 0.9], "finger": 2, "action": "move" },
			{ "at": "4s", "command": "teleport Goal" },
			{ "at": "4s", "screenshot": "goal.png" },
			{ "at": "4s", "log": "at the goal" },
			{ "at": "5s", "quit": true }
		]
	})", script, error));
	CHECK(script.FixedStep == doctest::Approx(0.02f));
	REQUIRE(script.Steps.size() == 10);
	using Kind = RunAutomation::Step::Kind;
	using Action = RunAutomation::Step::Action;
	CHECK(script.Steps[0].Type == Kind::Key);
	CHECK(script.Steps[0].Act == Action::Down);
	CHECK(script.Steps[0].Code == static_cast<int>(KeyCode::D));
	CHECK(script.Steps[1].At.Seconds == doctest::Approx(1.5));
	CHECK(script.Steps[2].At.Frame == 90);
	CHECK(script.Steps[2].Act == Action::Press);
	CHECK(script.Steps[3].Type == Kind::MouseButton);
	CHECK(script.Steps[3].Position.y == doctest::Approx(0.25f));
	CHECK(script.Steps[4].Type == Kind::MouseMove);
	CHECK(script.Steps[5].Type == Kind::Touch);
	CHECK(script.Steps[5].Act == Action::Move);
	CHECK(script.Steps[5].Finger == 2);
	CHECK(script.Steps[6].Text == "teleport Goal");
	CHECK(script.Steps[7].Type == Kind::Screenshot);
	CHECK(script.Steps[8].Type == Kind::Log);
	CHECK(script.Steps[9].Type == Kind::Quit);

	CHECK_FALSE(RunAutomation::ParseScript(R"({ "steps": [ { "at": "1s", "key": "Banana" } ] })", script, error));
	CHECK(error.find("step 1") != std::string::npos);
	CHECK_FALSE(RunAutomation::ParseScript(R"({ "steps": [ { "command": "quit" } ] })", script, error));
	CHECK(error.find("'at'") != std::string::npos);
	CHECK_FALSE(RunAutomation::ParseScript(R"({ "steps": [ { "at": "1s" } ] })", script, error));
	CHECK_FALSE(RunAutomation::ParseScript(R"({ "nope": [] })", script, error));
}

TEST_CASE("RunAutomation pulls its flags out of the command line") {
	const char* profileArgs[] = { "Editor", "--prefs-profile=test-private" };
	CHECK(RunAutomation::ParseOptions(2, profileArgs).PrefsProfileOverride == "test-private");
	const char* emptyProfile[] = { "Editor", "--prefs-profile=" };
	CHECK(RunAutomation::ParseOptions(2, emptyProfile).PrefsProfileOverride == "");
	const char* argv[] = {
		"Game.exe", "--project=C:/Game", "--screenshot-at=2s,120f,bad", "--fixed-step=60",
		"--quit-at=10s", "--exec=\"physics.debug on; timescale 2\"", "--input-script=run.json", "--screenshot-dir=out",
		"--background",
	};
	const RunAutomation::Options options = RunAutomation::ParseOptions(static_cast<int>(std::size(argv)), argv);
	CHECK(options.Background);
	const char* plainArgv[] = { "Game.exe", "--background=1", "--backgrounds" };
	CHECK_FALSE(RunAutomation::ParseOptions(static_cast<int>(std::size(plainArgv)), plainArgv).Background);
	CHECK_FALSE(options.Headless);
	const char* headlessArgv[] = { "Game.exe", "--headless" };
	CHECK(RunAutomation::ParseOptions(2, headlessArgv).Headless);
	REQUIRE(options.ScreenshotAt.size() == 2);
	CHECK(options.ScreenshotAt[0].Seconds == doctest::Approx(2.0));
	CHECK(options.ScreenshotAt[1].Frame == 120);
	CHECK(options.FixedStep == doctest::Approx(1.0f / 60.0f));
	REQUIRE(options.QuitAt.has_value());
	CHECK(options.QuitAt->Seconds == doctest::Approx(10.0));
	CHECK(options.Exec == "physics.debug on; timescale 2");
	CHECK(options.InputScriptPath == "run.json");
	CHECK(options.ScreenshotDirectory == "out");

	// The space-separated form used to be ignored, so `--quit-at 3s` never quit.
	const char* spacedArgv[] = { "Game.exe", "--screenshot-at", "2s", "--quit-at", "3s", "--screenshot-dir", "shots", "--background" };
	const RunAutomation::Options spaced = RunAutomation::ParseOptions(static_cast<int>(std::size(spacedArgv)), spacedArgv);
	REQUIRE(spaced.ScreenshotAt.size() == 1);
	CHECK(spaced.ScreenshotAt[0].Seconds == doctest::Approx(2.0));
	REQUIRE(spaced.QuitAt.has_value());
	CHECK(spaced.QuitAt->Seconds == doctest::Approx(3.0));
	CHECK(spaced.ScreenshotDirectory == "shots");
	CHECK(spaced.Background);
	const char* missingValue[] = { "Game.exe", "--quit-at", "--background" };
	const RunAutomation::Options flagAfterFlag = RunAutomation::ParseOptions(3, missingValue);
	CHECK_FALSE(flagAfterFlag.QuitAt.has_value());
	CHECK(flagAfterFlag.Background);
}

TEST_CASE("RunAutomation distinguishes composition, cancellation and committed text") {
	RunAutomation::Script script;
	std::string error;
	REQUIRE(RunAutomation::ParseScript(R"({"steps":[
		{"frame":1,"preedit":"東"},{"frame":2,"preedit":""},{"frame":3,"text":"東京"}]})", script, error));
	REQUIRE(script.Steps.size() == 3);
	CHECK(script.Steps[0].Type == RunAutomation::Step::Kind::Preedit);
	CHECK(script.Steps[1].Text.empty());
	CHECK(script.Steps[2].Type == RunAutomation::Step::Kind::Text);
	CHECK_FALSE(RunAutomation::ParseScript(R"({"steps":[{"frame":1,"preedit":3}]})", script, error));
}

TEST_CASE("RunAutomation validates wheel UTF8 and named synthetic gamepad input") {
	RunAutomation::Script script;
	std::string error;
	REQUIRE(RunAutomation::ParseScript(R"({"steps":[
		{"frame":0,"scroll":[-1,2.5],"mouse":[0,1]},
		{"frame":0,"text":""},{"frame":1,"text":"Grüße 世界"},
		{"frame":2,"gamepad":{"device":"funke-test","action":"connect"}},
		{"frame":3,"gamepad":{"device":"funke-test","button":"A","action":"down"}},
		{"frame":4,"gamepad":{"device":"funke-test","axis":"LeftTrigger","value":-1}},
		{"frame":5,"gamepad":{"device":"funke-test","action":"disconnect"}},
		{"frame":6,"gamepad":{"device":"funke-test","index":3,"button":"X","action":"press"}}]})", script, error));
	CHECK(script.Steps[0].Delta.x == -1);
	CHECK(script.Steps[1].Text.empty());
	CHECK(script.Steps[2].Text == "Grüße 世界");
	CHECK(script.Steps[4].Type == RunAutomation::Step::Kind::GamepadButton);
	CHECK(script.Steps[5].Value == -1);
	CHECK(script.Steps[4].Finger == 0);
	CHECK(script.Steps[7].Finger == 3);
	for (const auto* step : {
		R"({"frame":0,"scroll":[1]})", R"({"frame":0,"scroll":[1,10001]})",
		R"({"frame":0,"scroll":[0,1],"mouse":[2,0]})", R"({"frame":0,"text":3})",
		R"({"frame":0,"text":"\u0000"})", R"({"frame":1e20,"key":"A"})",
		R"({"frame":0,"gamepad":{"device":"physical","action":"connect"}})",
		R"({"frame":0,"gamepad":{"device":"funke-test","axis":"LeftX","value":1.1}})",
		R"({"frame":0,"gamepad":{"device":"funke-test","button":"Invalid"}})",
		R"({"frame":0,"gamepad":{"device":"funke-test","index":4,"action":"connect"}})",
		R"({"frame":0,"gamepad":{"device":"funke-test","index":0.5,"action":"connect"}})" }) {
		CHECK_FALSE(RunAutomation::ParseScript(std::string("{\"steps\":[") + step + "]}", script, error));
		CHECK_FALSE(error.empty());
	}
}

TEST_CASE("RunAutomation fires steps on the game clock, presses for one frame and runs --exec first") {
	ConsoleReset reset;
	DevConsole::RegisterBuiltInCommands();
	TempDir temp;
	const std::filesystem::path scriptPath = temp.Root / "run.json";
	REQUIRE(File::WriteAllText(Path::ToUtf8(scriptPath), R"({
		"fixedStep": 10,
		"steps": [
			{ "at": "0.25s", "command": "echo quarter" },
			{ "frame": 1, "command": "echo frame-one" },
			{ "at": 0, "command": "echo start" }
		]
	})"));

	RunAutomation::Options options;
	options.InputScriptPath = Path::ToUtf8(scriptPath);
	options.Exec = "echo exec";
	RunAutomation::Configure(options);
	CHECK(RunAutomation::IsActive());
	CHECK(RunAutomation::GetFixedStep() == doctest::Approx(0.1f));

	// Nothing runs before the game started (splash, loading).
	RunAutomation::BeginFrame(false);
	RunAutomation::EndFrame(0.1f);
	CHECK(OutputLines().empty());
	CHECK(RunAutomation::GetClockFrame() == 0);

	std::vector<std::vector<std::string>> perFrame;
	for (int frame = 0; frame < 4; ++frame) {
		DevConsole::ClearHistory();
		RunAutomation::BeginFrame(true);
		perFrame.push_back(OutputLines());
		RunAutomation::EndFrame(RunAutomation::GetFixedStep());
	}
	CHECK(perFrame[0] == std::vector<std::string>{ "exec", "start" });
	CHECK(perFrame[1] == std::vector<std::string>{ "frame-one" });
	CHECK(perFrame[2].empty());
	CHECK(perFrame[3] == std::vector<std::string>{ "quarter" }); // 0.3 s >= 0.25 s
	CHECK(RunAutomation::GetClockSeconds() == doctest::Approx(0.4));
	RunAutomation::Reset();
	CHECK_FALSE(RunAutomation::IsActive());
}

TEST_CASE("RunAutomation blocks real input devices only while a script owns the input") {
	auto blocks = [](Uint32 type) {
		SDL_Event event{};
		event.type = type;
		return RunAutomation::BlocksEvent(event);
	};
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	CHECK_FALSE(blocks(SDL_EVENT_MOUSE_MOTION)); // a background editor stays usable by hand

	const char* argv[] = { "Editor", "--scripted-input-only" };
	RunAutomation::Configure(RunAutomation::ParseOptions(2, argv));
	for (const Uint32 type : { SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_WHEEL,
		SDL_EVENT_KEY_DOWN, SDL_EVENT_TEXT_INPUT, SDL_EVENT_FINGER_DOWN }) CHECK(blocks(type));
	CHECK_FALSE(blocks(SDL_EVENT_WINDOW_CLOSE_REQUESTED));
	CHECK_FALSE(blocks(SDL_EVENT_QUIT));

	TempDir temp;
	const std::string path = Path::ToUtf8(temp.Root / "run.json");
	auto runScript = [&](const char* json) {
		REQUIRE(File::WriteAllText(path, json));
		RunAutomation::Options script;
		script.InputScriptPath = path;
		RunAutomation::Configure(script);
	};
	runScript(R"({ "steps": [ { "frame": 0, "key": "W" } ] })");
	CHECK(blocks(SDL_EVENT_MOUSE_MOTION));
	for (int frame = 0; frame < 3; ++frame) { RunAutomation::BeginFrame(true); RunAutomation::EndFrame(0.1f); }
	CHECK_FALSE(blocks(SDL_EVENT_MOUSE_MOTION)); // finished: the player takes over
	runScript(R"({ "steps": [ { "frame": 0, "log": "no input in here" } ] })");
	CHECK_FALSE(blocks(SDL_EVENT_MOUSE_MOTION));
	RunAutomation::Reset();
}

TEST_CASE("RunAutomation --background alone keeps the game clock real-time") {
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	CHECK(RunAutomation::IsBackground());
	CHECK_FALSE(RunAutomation::IsActive());
	CHECK(RunAutomation::GetFixedStep() == 0.0f);
	RunAutomation::Reset();
	CHECK_FALSE(RunAutomation::IsBackground());
}

TEST_CASE("RunAutomation marks test and agent runs as automated and mutes them unless --sound") {
	auto configure = [](std::initializer_list<const char*> args) {
		std::vector<const char*> argv{ "Game.exe" };
		argv.insert(argv.end(), args.begin(), args.end());
		RunAutomation::Configure(RunAutomation::ParseOptions(static_cast<int>(argv.size()), argv.data()));
	};

	configure({ "--project=C:/Game" });
	CHECK_FALSE(RunAutomation::IsAutomatedRun());
	CHECK_FALSE(RunAutomation::IsMuted());

	for (const char* flag : { "--quit-at=5s", "--fixed-step=60", "--exec=echo hi", "--screenshot-at=1s",
		"--background", "--headless", "--prefs-profile=agent" }) {
		CAPTURE(flag);
		configure({ flag });
		CHECK(RunAutomation::IsHeadless() == (std::string_view(flag) == "--headless"));
		CHECK(RunAutomation::IsAutomatedRun());
		CHECK(RunAutomation::IsMuted());
	}

	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	for (const char* name : { "   ", "\t", "\xc2\xa0", "...", "QA run", "agent" }) {
		CAPTURE(name);
		const auto expected = FunkeProject::SanitizePrefsProfileName(name);
		REQUIRE_FALSE(expected.empty());
		const auto joined = std::string("--prefs-profile=") + name;
		configure({ joined.c_str() });
		CHECK(RunAutomation::GetPrefsProfileOverride() == expected);
		CHECK(RunAutomation::IsAutomatedRun());
		char folder[64]{};
		bindings.Application_GetPrefsProfileBuffer(folder, sizeof(folder));
		CHECK(expected == folder);
		configure({ "--prefs-profile", name });
		CHECK(RunAutomation::GetPrefsProfileOverride() == expected);
		CHECK(RunAutomation::IsAutomatedRun());
	}
	configure({ "--prefs-profile", "agent" });
	CHECK(RunAutomation::IsAutomatedRun());
	// An empty profile switches a build's isolated saves off: a player's run.
	configure({ "--prefs-profile=" });
	CHECK(RunAutomation::GetPrefsProfileOverride() == "");
	CHECK_FALSE(RunAutomation::IsAutomatedRun());

	configure({ "--background", "--sound" });
	CHECK(RunAutomation::IsAutomatedRun());
	CHECK_FALSE(RunAutomation::IsMuted());

	configure({ "--mute" });
	CHECK_FALSE(RunAutomation::IsAutomatedRun());
	CHECK(RunAutomation::IsMuted());

	RunAutomation::Reset();
	CHECK_FALSE(RunAutomation::IsAutomatedRun());
}

TEST_CASE("FunkeProject validates file and directory types independently") {
	TempDir temp;
	const auto root = Path::ToUtf8(temp.Root);
	const auto project = temp.Root / "project.json";
	const auto assets = temp.Root / "Assets";
	std::filesystem::create_directory(project);
	REQUIRE(File::WriteAllText(Path::ToUtf8(assets), "file"));
	CHECK_FALSE(FunkeProject::Validate(root));
	std::filesystem::remove(assets);
	std::filesystem::create_directory(assets);
	CHECK_FALSE(FunkeProject::Validate(root));
	std::filesystem::remove(project);
	REQUIRE(File::WriteAllText(Path::ToUtf8(project), "{}"));
	CHECK(FunkeProject::Validate(root));
	std::filesystem::remove(assets);
	REQUIRE(File::WriteAllText(Path::ToUtf8(assets), "file"));
	CHECK_FALSE(FunkeProject::Validate(root));
}

TEST_CASE("PlayerPrefs refuses unknown formats without caching or replacing the file") {
	TempDir temp;
	const auto path = Path::ToUtf8(temp.Root / "prefs.json");
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	auto access = bindings.PlayerPrefs_Access;
	uint64_t value = 0;
	for (const auto version : { "99", "null", "1.5", R"("1")" }) {
		const auto original = std::string(R"({"version":)") + version + R"(,"values":{"coins":{"int":77}}})";
		REQUIRE(File::WriteAllText(path, original));
		CHECK(access(path.c_str(), ScriptPreferences::GetInt, "coins", 5, &value, nullptr, 0) == ScriptPreferences::UnsupportedVersion);
		CHECK(access(path.c_str(), ScriptPreferences::SetInt, "other", 5, &value, nullptr, 0) == ScriptPreferences::UnsupportedVersion);
		CHECK(access(path.c_str(), ScriptPreferences::Save, nullptr, 0, nullptr, nullptr, 0) == 0);
		CHECK(File::ReadAllText(path) == original);
	}
	REQUIRE(File::WriteAllText(path, R"({"values":{"coins":{"int":77}}})"));
	CHECK(access(path.c_str(), ScriptPreferences::GetInt, "coins", 5, &value, nullptr, 0) == 0);
	CHECK(value == 77);
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("PlayerPrefs retries a read lock even when Windows would allow moving the file") {
	TempDir temp;
	const auto file = temp.Root / "prefs.json";
	const auto path = Path::ToUtf8(file);
	const std::string original = R"({"version":1,"values":{"coins":{"int":77}}})";
	REQUIRE(File::WriteAllText(path, original));
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	auto access = bindings.PlayerPrefs_Access;
	uint64_t value = 0;
	HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
	REQUIRE(lock != INVALID_HANDLE_VALUE);
	CHECK(access(path.c_str(), ScriptPreferences::GetInt, "coins", 5, &value, nullptr, 0) == -2);
	CHECK(access(path.c_str(), ScriptPreferences::SetInt, "other", 5, &value, nullptr, 0) == -2);
	CloseHandle(lock);
	CHECK(File::ReadAllText(path) == original);
	CHECK(access(path.c_str(), ScriptPreferences::GetInt, "coins", 5, &value, nullptr, 0) == 0);
	CHECK(value == 77);
}
#endif

TEST_CASE("ScreenCapture resolves bare names into its folder and adds .png") {
	TempDir temp;
	const std::string previous = ScreenCapture::GetDirectory();
	ScreenCapture::SetDirectory(Path::ToUtf8(temp.Root));
	CHECK(ScreenCapture::ResolvePath("goal") == Path::ToUtf8((temp.Root / "goal.png").lexically_normal()));
	CHECK(ScreenCapture::ResolvePath("shots/a.png") == Path::ToUtf8((temp.Root / "shots" / "a.png").lexically_normal()));
	const std::string absolute = Path::ToUtf8((temp.Root / "abs.png").lexically_normal());
	CHECK(ScreenCapture::ResolvePath(absolute) == absolute);

	const std::vector<uint8_t> pixels = { 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255 };
	CHECK(ScreenCapture::WritePng(absolute, 2, 2, pixels));
	CHECK(std::filesystem::file_size(Path::FromUtf8(absolute)) > 8);
	CHECK_FALSE(ScreenCapture::WritePng(absolute, 4, 4, pixels));
	CHECK_FALSE(ScreenCapture::WritePng(absolute, 0x80000000u, 0x80000000u, pixels));
	ScreenCapture::SetDirectory(previous);
}

TEST_CASE("Build profiles round-trip the configuration, defines and test switches") {
	TempDir temp;
	FunkeBuildProfile profile;
	profile.Name = "QA Build";
	profile.Configuration = FunkeProject::BuildProfile::Debug;
	profile.Defines = { "FUNKE_TEST", "DEMO" };
	profile.ShowRuntimeStats = false;
	profile.DevConsole = true;
	profile.IsolatedPrefs = true;
	const std::string path = Path::ToUtf8(temp.Root / "QA.build");
	REQUIRE(profile.Save(path));

	const FunkeBuildProfile loaded = FunkeBuildProfile::Load(path);
	REQUIRE(loaded.Configuration.has_value());
	CHECK(*loaded.Configuration == FunkeProject::BuildProfile::Debug);
	CHECK(loaded.Defines == std::vector<std::string>{ "FUNKE_TEST", "DEMO" });
	CHECK(loaded.ShowRuntimeStats == false);
	CHECK_FALSE(loaded.ShowRuntimeLogs.has_value());
	CHECK(loaded.DevConsole == true);
	CHECK(loaded.IsolatedPrefs);
	CHECK(loaded.GetPrefsProfileName() == "QA_Build");

	// Unset fields stay out of the file, so old profiles keep following project.json.
	FunkeBuildProfile plain;
	plain.Name = "Plain";
	const std::string plainPath = Path::ToUtf8(temp.Root / "Plain.build");
	REQUIRE(plain.Save(plainPath));
	const std::string text = File::ReadAllText(plainPath);
	CHECK(text.find("configuration") == std::string::npos);
	CHECK(text.find("isolatedPrefs") == std::string::npos);

	FunkeProject project;
	project.CustomDefines = { "DEMO", "STEAM" };
	loaded.ApplyTo(project);
	CHECK(project.ActiveBuildProfile == FunkeProject::BuildProfile::Debug);
	CHECK(project.CustomDefines == std::vector<std::string>{ "DEMO", "STEAM", "FUNKE_TEST" });
	CHECK(project.ShowRuntimeStats == false);
	CHECK(project.DevConsole == true);
	CHECK(project.PrefsProfile == "QA_Build");
}

TEST_CASE("Build profiles reject unsafe custom defines without partial application") {
	TempDir temp;
	const std::string path = Path::ToUtf8(temp.Root / "Unsafe.build");

	FunkeBuildProfile unsafe;
	unsafe.Name = "Unsafe";
	unsafe.Configuration = FunkeProject::BuildProfile::Debug;
	unsafe.Defines = { "SAFE)\nexecute_process(COMMAND calc)" };
	unsafe.DevConsole = true;
	CHECK_FALSE(unsafe.Save(path));
	CHECK_FALSE(File::Exists(path));

	REQUIRE(File::WriteAllText(path,
		R"({"name":"Unsafe","configuration":"Debug","defines":["SAFE</DefineConstants><Target Name=\"Injected\" />"]})"));
	const FunkeBuildProfile loaded = FunkeBuildProfile::Load(path);
	CHECK(loaded.Defines.empty());
	CHECK_FALSE(loaded.Configuration.has_value());

	FunkeProject project;
	project.CustomDefines = { "BASE_FEATURE" };
	unsafe.ApplyTo(project);
	CHECK(project.ActiveBuildProfile == FunkeProject::BuildProfile::Development);
	CHECK(project.CustomDefines == std::vector<std::string>{ "BASE_FEATURE" });
	CHECK_FALSE(project.DevConsole);
}

TEST_CASE("Debug configuration, dev console and prefs profile in project.json") {
	CHECK(FunkeProject::BuildProfileFromString("Debug") == FunkeProject::BuildProfile::Debug);
	CHECK(std::string(FunkeProject::BuildProfileToString(FunkeProject::BuildProfile::Debug)) == "Debug");
	CHECK(FunkeProject::GetBuildConfigurationFor(FunkeProject::BuildProfile::Debug) == "Debug");
	CHECK(FunkeProject::GetBuildConfigurationFor(FunkeProject::BuildProfile::Release) == "Dist");
	CHECK(FunkeProject::GetBuildConfigurationFor(FunkeProject::BuildProfile::Development) == FunkeProject::GetActiveBuildConfiguration());

	FunkeProject project;
	project.ActiveBuildProfile = FunkeProject::BuildProfile::Debug;
	CHECK(project.GetActiveBuildProfileDefine() == "FUNKE_BUILD_DEBUG");
	CHECK(project.ResolveDevConsole());
	CHECK(project.ResolveShowRuntimeStats());
	project.ActiveBuildProfile = FunkeProject::BuildProfile::Release;
	CHECK_FALSE(project.ResolveDevConsole());
	project.DevConsole = true;
	CHECK(project.ResolveDevConsole());

	CHECK(FunkeProject::SanitizePrefsProfileName("../QA run") == "_QA_run");
	CHECK(FunkeProject::SanitizePrefsProfileName("agent") == "agent");

	TempDir temp;
	std::filesystem::create_directories(temp.Root / "Assets");
	FunkeProject saved;
	saved.Name = "DevTools";
	saved.RootDirectory = Path::ToUtf8(temp.Root);
	saved.ProjectFilePath = Path::ToUtf8(temp.Root / "project.json");
	saved.ActiveBuildProfile = FunkeProject::BuildProfile::Debug;
	saved.DevConsole = false;
	saved.PrefsProfile = "QA";
	REQUIRE(saved.Save());
	const FunkeProject loaded = FunkeProject::Load(Path::ToUtf8(temp.Root));
	CHECK(loaded.ActiveBuildProfile == FunkeProject::BuildProfile::Debug);
	CHECK(loaded.DevConsole == false);
	CHECK(loaded.PrefsProfile == "QA");
}
