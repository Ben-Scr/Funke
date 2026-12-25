#pragma once
// Project Settings and Preferences as OS windows of their own (UI::OpenWindow): a custom title bar, a search field, a
// category list and the chosen category's sections as property rows.
#include <FunkeUIKit.hpp>
#include "Assets/AssetKind.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace Funke::UIEditor::SettingsWindows {
	enum class Kind : uint8_t { ProjectSettings, Preferences, Packages, FontPicker, AssetPicker };

	// The editor stays interactive while the picker is open. Close it if its original field goes away.
	struct AssetRequest {
		AssetKind Filter = AssetKind::Unknown;
		std::optional<uint64_t> Current;
		std::function<bool()> Valid;
		std::function<void(uint64_t)> Choose;
		std::function<void(uint64_t, const std::string&)> ChooseSlice;
		std::string CurrentSlice;
	};
	bool OpenAssetPicker(AssetRequest request);

	// What the Editor Preferences window asks of the shell beyond the preferences themselves (Preferences.hpp): the
	// dock's layout as text, to save and load presets.
	struct Appearance {
		std::function<std::string()> GetLayout;
		std::function<bool(const std::string&)> SetLayout;
		std::function<void()> ResetLayout;
		// A preset was saved or deleted: menus listing them rebuild.
		std::function<void()> LayoutsChanged;
		std::function<void()> ReloadApp;
		std::function<bool()> Compiling;
		std::function<bool()> ConvertAssets;
		std::function<std::string()> ConversionProgress;
		// Plays the splash screen over the main window.
		std::function<void()> PreviewSplash;
	};

	// Opens the window, or raises it when it is open. scale is the documents' factor on top of the display scale.
	void Open(Kind kind, const UI::Kit::Palette& palette, float scale, Appearance appearance = {});
	// What windows opened without one (by a test command) use.
	void SetAppearance(Appearance appearance);
	// Shows a category of an open window, such as "Layouts".
	void ShowCategory(Kind kind, std::string_view label);
	void Close(Kind kind);
	bool IsOpen(Kind kind);
	bool ChangingPackages();
	void RegisterPackageCommands();
	void ProjectSettingsReloaded();
	void SearchPackages(std::string_view name);
	// Every frame: input, events, close requests, saving, and the shell's current palette and scale.
	void Update(float deltaSeconds, const UI::Kit::Palette& palette, float scale);
	// "settings.<command>" test hooks; true when the line was one.
	bool RunCommand(std::string_view line, std::string& result);
	// Saves pending edits and closes the windows.
	void Shutdown();
}
