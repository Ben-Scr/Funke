#pragma once
// Build and Build Profiles as OS windows of their own (UI::OpenWindow), like the Funke editor's Build panel and Build
// Profiles window: the scenes in the build, the target profile and build settings, game builds through GameBuilder on a
// worker thread with progress and log, and the profiles' platforms and options kept as .build files.
#include <FunkeUIKit.hpp>

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace Funke::UIEditor::BuildWindows {
	enum class Kind : uint8_t { Build, Profiles };

	// What the windows need from the shell; set before Open.
	struct Host {
		// The scene open in the shell, for "Add Open Scene".
		std::function<std::string()> OpenSceneName;
		// Saves unsaved scene edits before a build; false stops the build with the error.
		std::function<bool(std::string& error)> SaveBeforeBuild;
		std::function<bool()> IsPlaying;
		std::function<void()> OpenProjectSettings;
		// The files a Project panel drag carries, empty without one.
		std::function<std::vector<std::string>()> DraggedAssets;
		// Ends that drag without a drop.
		std::function<void()> CancelAssetDrag;
	};
	void SetHost(Host host);

	// Opens the window, or raises it when it is open. scale is the documents' factor on top of the display scale.
	void Open(Kind kind, const UI::Kit::Palette& palette, float scale);
	void Close(Kind kind);
	bool IsOpen(Kind kind);
	// A game build is running on the worker thread.
	bool IsBuilding();
	bool StartCommandLineBuild(const std::string& profile, const std::string& directory, std::string& error);
	bool GetProgress(float& progress, std::string& stage);
	// Every frame: the build job, input, events and the shell's current palette and scale.
	void Update(float deltaSeconds, const UI::Kit::Palette& palette, float scale);
	// "build.<command>" test hooks; true when the line was one.
	bool RunCommand(std::string_view line, std::string& result);
	// Closes the windows; waits for a running build.
	void Shutdown();
}
