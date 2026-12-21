#pragma once
#include "Core/Export.hpp"
#include "Collections/Color.hpp"
#include "Editor/EditorCamera3DSettings.hpp"
#include "Editor/EditorViewSettings.hpp"
#include "Graphics/Text/FontHandle.hpp"

#include <cstdint>
#include <imgui.h>

namespace Funke {

	// User-scoped preferences in %LOCALAPPDATA%\Funke\Editor\EditorPreferences.json; NOT per-project.
	enum class EditorThemeMode : uint8_t {
		SystemDefault = 0,
		Dark,
		Light,
		Custom,
	};

	// How the Inspector renders a component's script fields. Detailed additionally
	// surfaces read-only / computed values (get-only properties, const/readonly
	// fields) that Normal hides to keep the editing view uncluttered.
	enum class InspectorComponentView : uint8_t {
		Normal = 0,
		Detailed,
	};

	// Editor View toolbar elements the View Settings menu can hide.
	enum class EditorViewToolbarItem : uint8_t {
		GizmoModes = 0, // the whole left pill
		ViewMode3D,
		DrawMode,
		Gizmos,
		PostProcessing,
		GridSnap,
		OptionsPill,    // the whole right pill; its View Settings button stays
		Rendering,
		Count,
	};

	// Game View toolbar elements its settings menu can hide.
	enum class GameViewToolbarItem : uint8_t {
		Aspect = 0,
		VSync,
		Stats,
		Logs,
		Toolbar,        // the whole bar; Edit > View and the command palette stay
		Count,
	};

	// Built-in editor overlays only; script/package gizmos keep their own colors.
	enum class EditorGizmoColor : uint8_t {
		PhysicsCollider,
		ParticleSystem,
		CameraFrame,
		SpriteOutline,
		SpriteOutlineHalo,
		RectTransform,
		TextMargin,
		Count,
	};

	class EditorPreferences {
	public:
		// Call once during editor OnAttach BEFORE ApplyTheme(). Idempotent.
		static void Load();
		// True on first launch (prefs file was just created); lets the editor seed values from a legacy project without clobbering an existing pref set.
		static bool WasFreshlyCreated();
		// Persist current state to disk. Cheap synchronous write; called
		// after every mutation by the Set*-helpers below.
		static void Save();
		static const EditorViewSettings& GetViewSettings(bool threeD);
		static void SetViewSettings(bool threeD, const EditorViewSettings& settings);
		// Restore only the preferences shown in the corresponding tab.
		static void ResetAppearance();
		static void ResetScripting();
		static void ResetBehavior();
		static Color GetGizmoColor(EditorGizmoColor gizmo);
		static void SetGizmoColor(EditorGizmoColor gizmo, const Color& color);
		static void ResetGizmoColors();

		// Push the active theme into the ImGui style. Re-resolves
		// SystemDefault each call so a Windows theme change is honored.
		static void ApplyTheme();
		// Lightweight per-frame hook for SystemDefault. No-ops unless the
		// OS-resolved theme changed since the last applied editor theme.
		static void ApplySystemThemeIfNeeded();
		static EditorThemeMode GetResolvedThemeMode();
		static EditorThemeMode GetResolvedThemeMode(EditorThemeMode mode);

		// ── Appearance ────────────────────────────────────────────
		static EditorThemeMode GetThemeMode();
		// First switch to Custom seeds m_CustomColors from the current on-screen style.
		static void SetThemeMode(EditorThemeMode mode);
		// Previewing an unseeded palette must not change what the first Custom selection captures.
		static ImVec4 GetCustomColor(int imGuiColIdx);
		// Mutable accessor — ColorEdit4 writes through this. Caller must
		// pass a valid ImGuiCol_ index (asserted internally).
		static ImVec4& CustomColor(int imGuiColIdx);
		// Reseeds m_CustomColors from the resolved default theme (Dark/Light
		// per the OS), giving the "reset" button a clean known base to
		// customise from — not a copy of the custom colors already on screen.
		static void ResetCustomColorsToDefault();

		static uint64_t GetEditorFontAssetId();
		// Persisted immediately; the new font only takes effect on next
		// editor launch (font atlas rebuild is not wired in this change).
		static void SetEditorFontAssetId(uint64_t id);

		static int GetEditorFontZoomPercent();
		static void SetEditorFontZoomPercent(int percent);

		static constexpr int k_MinEditorFontZoomPercent = 75;
		static constexpr int k_MaxEditorFontZoomPercent = 200;
		static constexpr int k_EditorFontZoomStepPercent = 25;
		static constexpr int k_DefaultEditorFontZoomPercent = 100;

		// Multiplies the font size used to draw the Entities panel rows so the
		// hierarchy can be made larger/smaller independent of the global font.
		static constexpr float k_MinHierarchyRowScale = 0.75f;
		static constexpr float k_MaxHierarchyRowScale = 2.0f;
		static constexpr float k_DefaultHierarchyRowScale = 1.2f;
		static float GetHierarchyRowScale();
		// Clamped to [k_MinHierarchyRowScale, k_MaxHierarchyRowScale].
		static void SetHierarchyRowScale(float value);

		// ── Inspector ─────────────────────────────────────────────
		// Normal (default) shows only editable component fields; Detailed also
		// shows read-only / computed script values as disabled rows.
		static InspectorComponentView GetInspectorComponentView();
		static void SetInspectorComponentView(InspectorComponentView value);

		// ── Behavior (migrated from FunkeProject) ─────────────────

		static bool GetShowFileExtensions();
		static void SetShowFileExtensions(bool value);

		static bool GetAutoRecompileScripts();
		static void SetAutoRecompileScripts(bool value);
		static bool GetRecompileScriptsOnPlay();
		static bool GetResetRegisteredStateOnPlay();
		static void SetResetRegisteredStateOnPlay(bool value);
		static void SetRecompileScriptsOnPlay(bool value);
		static bool GetExitPlayModeOnRecompilation();
		static void SetExitPlayModeOnRecompilation(bool value);

		// Height of every Log row in text lines; longer messages wrap up to it and end in an ellipsis.
		static constexpr int k_DefaultLogMessageLines = 2;
		static constexpr int k_MaxLogMessageLines = 10;
		static int GetLogMessageLines();
		static void SetLogMessageLines(int lines);

		static bool GetAutoSaveScenes();
		static void SetAutoSaveScenes(bool value);
		static float GetAutoSaveIntervalSeconds();
		// Clamped to >= 5.0 to match the lower bound the project-settings
		// UI enforced when these fields lived on FunkeProject.
		static void SetAutoSaveIntervalSeconds(float seconds);

		static bool GetAutoSavePrefabs();
		static void SetAutoSavePrefabs(bool value);

		// When true (default), a loaded scene changed on disk by another program reloads
		// without a prompt; scenes with unsaved editor changes always prompt.
		static bool GetAutoReloadExternalSceneChanges();
		static void SetAutoReloadExternalSceneChanges(bool value);

		// ── Editing ───────────────────────────────────────────────
		// When true (default), deleting an entity (Entities hierarchy) or an
		// asset (Project panel) raises a confirmation dialog first. The two are
		// tracked independently so each can be silenced on its own.
		static bool GetConfirmOnDeleteEntity();
		static void SetConfirmOnDeleteEntity(bool value);

		static bool GetConfirmOnDeleteAsset();
		static void SetConfirmOnDeleteAsset(bool value);

		static EditorCamera3DSettings GetCamera3DSettings();
		static void SetCamera3DSettings(const EditorCamera3DSettings& settings);
		static void ResetCamera3DSettings();

		// ── Viewport / Snapping ───────────────────────────────────
		// When enabled, entities dragged in the Editor View snap their world
		// position to a grid of GridSizeX/GridSizeY world units.
		static constexpr float k_DefaultGridSize = 0.5f;
		static constexpr float k_MinGridSize = 1e-4f;
		static bool  GetGridSnapEnabled();
		static void  SetGridSnapEnabled(bool value);
		static float GetGridSizeX();
		// Clamped to >= k_MinGridSize so snapping never divides by zero.
		static void  SetGridSizeX(float value);
		static float GetGridSizeY();
		static void  SetGridSizeY(float value);
		// When true, editing one axis mirrors into the other.
		static bool  GetGridSnapLinkXY();
		static void  SetGridSnapLinkXY(bool value);

		// Rotation snapping (gizmo): rotate in fixed-degree increments.
		static constexpr float k_DefaultRotationSnap = 15.0f;
		static constexpr float k_MinRotationSnap = 1e-3f;
		static bool  GetRotationSnapEnabled();
		static void  SetRotationSnapEnabled(bool value);
		static float GetRotationSnapDegrees();
		// Clamped to >= k_MinRotationSnap.
		static void  SetRotationSnapDegrees(float value);

		// Scale snapping (gizmo): scale in fixed factor increments on X and Y.
		static constexpr float k_DefaultScaleSnap = 0.1f;
		static constexpr float k_MinScaleSnap = 1e-4f;
		static bool  GetScaleSnapEnabled();
		static void  SetScaleSnapEnabled(bool value);
		static float GetScaleSnap();
		// Clamped to >= k_MinScaleSnap.
		static void  SetScaleSnap(float value);

		// UI alignment guides: when dragging a UI (RectTransform) element, draw
		// alignment lines against other UI elements' edges/centers and snap to
		// them when the dragged edge comes within AlignmentSnapThreshold screen
		// pixels of a candidate edge.
		static constexpr float k_DefaultAlignmentSnapThreshold = 8.0f; // screen pixels
		static constexpr float k_MinAlignmentSnapThreshold = 1.0f;
		static bool  GetAlignmentGuidesEnabled();
		static void  SetAlignmentGuidesEnabled(bool value);
		static float GetAlignmentSnapThreshold();
		// Clamped to >= k_MinAlignmentSnapThreshold.
		static void  SetAlignmentSnapThreshold(float value);

		// ── Editor View toolbar ───────────────────────────────────
		// Hidden elements stay reachable through the command palette.
		static bool IsEditorViewToolbarItemVisible(EditorViewToolbarItem item);
		static void SetEditorViewToolbarItemVisible(EditorViewToolbarItem item, bool visible);
		static bool IsEditorViewToolbarDefault();
		static void ResetEditorViewToolbar();

		// ── Game View toolbar ─────────────────────────────────────
		static bool IsGameViewToolbarItemVisible(GameViewToolbarItem item);
		static void SetGameViewToolbarItemVisible(GameViewToolbarItem item, bool visible);
		static bool IsGameViewToolbarDefault();
		static void ResetGameViewToolbar();
	};

}
