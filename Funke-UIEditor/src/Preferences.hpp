#pragma once
// The editor preferences, kept in %LOCALAPPDATA%\Funke\Editor\EditorPreferences.json, the file earlier editor
// versions used, so their values carry over. Saving
// rewrites only the keys known here and keeps every other one (custom colors, view settings, toolbars). What only this
// editor has (the Liquid theme, its layout presets) lives beside it in UIEditorPreferences.json and Layouts\.
// FUNKE_UIEDITOR_PREFERENCES names another EditorPreferences.json, for test runs that must not touch the user's.
#include "Editor/EditorViewSettings.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace Funke::UI { class WidgetTree; }

namespace Funke::UIEditor::Preferences {
	// Custom is a palette of an earlier editor version, kept when it is found in the file and shown as Dark.
	enum class Theme : uint8_t { Light, Dark, System, Liquid, Custom };
	enum class Navigation : uint8_t { Orbit, Fly, Auto };
	enum class Gizmo : uint8_t { PhysicsCollider, ParticleSystem, CameraFrame, SpriteOutline, SpriteOutlineHalo, RectTransform, TextMargin, Count };

	// EditorCamera3DSettings.
	struct Camera {
		Navigation Mode = Navigation::Orbit;
		float MoveSpeed = 10, BoostMultiplier = 3, LookSensitivity = 1, PanSensitivity = 1, ZoomSensitivity = 1, FieldOfView = 60;
		bool ScaleSpeedWithDistance = true, InvertLookX = false, InvertLookY = false, FlyWorldUp = false;
		static constexpr float k_MinMoveSpeed = .01f, k_MaxMoveSpeed = 1000, k_MinBoost = 1, k_MaxBoost = 20;
		static constexpr float k_MinSensitivity = .01f, k_MaxSensitivity = 10, k_MinFieldOfView = 10, k_MaxFieldOfView = 120;
	};

	struct ToolbarPosition {
		// Fraction of the horizontal travel left after the toolbar's own width and margins.
		float X = 0;
		bool Bottom = false;
	};

	struct Values {
		Theme EditorTheme = Theme::System;
		uint64_t EditorFontAssetId = 0xAB00000000000001ULL;
		int EditorFontZoomPercent = 100;
		int LogMessageLines = 2;
		float HierarchyRowScale = 1.2f;
		std::array<std::array<float, 4>, size_t(Gizmo::Count)> GizmoColors{};
		bool AutoRecompileScripts = true, RecompileScriptsOnPlay = false, ResetRegisteredStateOnPlay = false, ExitPlayModeOnRecompilation = true;
		bool DetailedInspector = false;
		bool ShowFileExtensions = false, AutoSaveScenes = false, AutoSavePrefabs = true, AutoReloadExternalSceneChanges = true;
		float AutoSaveIntervalSeconds = 120;
		bool ConfirmOnDeleteEntity = true, ConfirmOnDeleteAsset = true, AlignmentGuidesEnabled = true;
		bool GridSnapEnabled = false, GridSnapLinkXY = true, RotationSnapEnabled = false, ScaleSnapEnabled = false;
		float GridSizeX = 1, GridSizeY = 1, RotationSnapDegrees = 15, ScaleSnap = .1f;
		float AlignmentSnapThreshold = 8;
		Camera Camera3D;
		EditorViewSettings View2D, View3D;
		// Indexed like EditorViewToolbarItem and GameViewToolbarItem of earlier editor versions.
		std::array<bool, 8> EditorViewToolbar{ true, true, true, true, true, true, true, true };
		std::array<bool, 5> GameViewToolbar{ true, true, true, true, true };
		ToolbarPosition Tools, ViewOptions{ 1, false };
	};

	inline constexpr int k_MaxLogMessageLines = 10;
	inline constexpr int k_MinFontZoom = 75, k_MaxFontZoom = 200, k_FontZoomStep = 25;
	inline constexpr float k_MinRowScale = .75f, k_MaxRowScale = 2.f;

	// Reads the files once; later calls do nothing.
	void Load();
	Values& Get();
	const Values& Defaults();
	// After changing Get(): clamps, counts a revision and saves a moment later (Flush saves at once).
	void Changed();
	// Puts one page of the Editor Preferences window ("Gizmos") back to its defaults; false for a page without values here.
	bool RestoreDefaults(std::string_view page);
	uint64_t Revision();
	void Update(float deltaSeconds);
	void Flush();

	const char* GizmoLabel(Gizmo gizmo);
	// The theme as drawn: System follows the OS (dark when it tells nothing), Custom shows Dark.
	Theme Resolve(Theme theme);
	// A font asset's name for the Font row.
	std::string FontName(uint64_t id);
	void ApplyEditorFont(UI::WidgetTree& tree);

	std::filesystem::path PreferencesFile();
	// This editor's layout presets: <name>.layout files of the dock's SaveLayout text.
	std::filesystem::path LayoutsFolder();
	std::vector<std::string> ListLayouts();
	// No / \ : * ? " < > |, no trailing dot or space, at most 64 characters.
	bool IsValidLayoutName(const std::string& name);
	bool SaveLayout(const std::string& name, const std::string& layout);
	std::string ReadLayout(const std::string& name);
	bool DeleteLayout(const std::string& name);
	// The preset last saved or loaded in this session.
	std::string& ActiveLayout();
}
