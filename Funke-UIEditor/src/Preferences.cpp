#include "Preferences.hpp"
#include <WidgetTree.hpp>

#include "Assets/AssetRegistry.hpp"
#include "Core/Log.hpp"
#include "Core/Platform.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace Funke::UIEditor::Preferences {
	namespace {
		// EditorPreferences.cpp's keys and defaults, in its order.
		constexpr const char* k_GizmoKeys[] = { "PhysicsCollider", "ParticleSystem", "CameraFrame", "SpriteOutline", "SpriteOutlineHalo", "RectTransform", "TextMargin" };
		constexpr const char* k_GizmoLabels[] = { "Physics colliders", "Particle systems", "Camera frames", "Sprite outlines", "Sprite outline halos", "UI rect outlines", "Text margins" };
		constexpr std::array<std::array<float, 4>, size_t(Gizmo::Count)> k_DefaultGizmos = { {
			{ .20f, 1, .35f, 1 }, { 1, .20f, .75f, 1 }, { 1, 1, 1, 1 }, { 1, .65f, .10f, 1 },
			{ .02f, .02f, .02f, .85f }, { .30f, .80f, 1, 1 }, { .95f, .95f, .95f, .85f },
		} };

		Values MakeDefaults() {
			Values v;
			v.GizmoColors = k_DefaultGizmos;
			return v;
		}

		struct State {
			Values Current = MakeDefaults();
			// EditorPreferences.json's theme while Liquid is chosen: kept in the file as it was.
			Theme SharedTheme = Theme::System;
			uint64_t Revision = 1;
			float SaveIn = -1;
			bool Loaded = false;
			std::string ActiveLayout;
		};
		State& S() { static State s; return s; }

		std::string ReadText(const std::filesystem::path& path) {
			std::ifstream file(path, std::ios::binary);
			std::stringstream text;
			text << file.rdbuf();
			return text.str();
		}

		// Temp file then rename, so a crash or full disk never leaves half a file.
		bool WriteText(const std::filesystem::path& path, const std::string& text) {
			std::error_code error;
			std::filesystem::create_directories(path.parent_path(), error);
			const std::filesystem::path temp = path.string() + ".tmp";
			{
				std::ofstream file(temp, std::ios::binary | std::ios::trunc);
				file << text;
				if (!file) return false;
			}
			std::filesystem::rename(temp, path, error);
			return !error;
		}

		Json::Value ReadJson(const std::filesystem::path& path) {
			Json::Value root;
			const std::string text = ReadText(path);
			if (text.empty() || !Json::TryParse(text, root) || !root.IsObject()) return Json::Value::MakeObject();
			return root;
		}

		std::filesystem::path EditorFolder() { return PreferencesFile().parent_path(); }
		std::filesystem::path OwnFile() { return EditorFolder() / "UIEditorPreferences.json"; }

		const char* SharedThemeName(Theme theme) {
			switch (theme) {
			case Theme::Light: return "Light";
			case Theme::Dark: return "Dark";
			case Theme::Custom: return "Custom";
			default: return "SystemDefault";
			}
		}
		Theme SharedThemeFrom(std::string_view name) {
			if (name == "Dark" || name == "Glass") return Theme::Dark;
			if (name == "Light" || name == "GlassLight") return Theme::Light;
			if (name == "Custom") return Theme::Custom;
			return Theme::System;
		}

		float Clamp(float value, float minimum, float maximum, float fallback) {
			return std::isfinite(value) ? std::clamp(value, minimum, maximum) : fallback;
		}

		void Sanitize(Values& v) {
			const Values& d = Defaults();
			v.LogMessageLines = std::clamp(v.LogMessageLines, 1, k_MaxLogMessageLines);
			v.EditorFontZoomPercent = std::clamp(v.EditorFontZoomPercent, k_MinFontZoom, k_MaxFontZoom);
			v.EditorFontZoomPercent = (v.EditorFontZoomPercent + k_FontZoomStep / 2) / k_FontZoomStep * k_FontZoomStep;
			if (!v.EditorFontAssetId) v.EditorFontAssetId = d.EditorFontAssetId;
			v.Tools.X = Clamp(v.Tools.X, 0, 1, d.Tools.X);
			v.ViewOptions.X = Clamp(v.ViewOptions.X, 0, 1, d.ViewOptions.X);
			v.HierarchyRowScale = Clamp(v.HierarchyRowScale, k_MinRowScale, k_MaxRowScale, d.HierarchyRowScale);
			for (size_t i = 0; i < v.GizmoColors.size(); ++i)
				for (size_t c = 0; c < 4; ++c) v.GizmoColors[i][c] = Clamp(v.GizmoColors[i][c], 0, 1, k_DefaultGizmos[i][c]);
			v.AutoSaveIntervalSeconds = std::isfinite(v.AutoSaveIntervalSeconds) ? std::max(5.f, v.AutoSaveIntervalSeconds) : 120.f;
			v.GridSizeX = Clamp(v.GridSizeX, .0001f, 1000, d.GridSizeX);
			v.GridSizeY = v.GridSnapLinkXY ? v.GridSizeX : Clamp(v.GridSizeY, .0001f, 1000, d.GridSizeY);
			v.RotationSnapDegrees = Clamp(v.RotationSnapDegrees, .001f, 360, d.RotationSnapDegrees);
			v.ScaleSnap = Clamp(v.ScaleSnap, .0001f, 100, d.ScaleSnap);
			v.AlignmentSnapThreshold = Clamp(v.AlignmentSnapThreshold, 1, 64, d.AlignmentSnapThreshold);
			Camera& c = v.Camera3D;
			if (c.Mode > Navigation::Auto) c.Mode = Navigation::Orbit;
			c.MoveSpeed = Clamp(c.MoveSpeed, Camera::k_MinMoveSpeed, Camera::k_MaxMoveSpeed, 10);
			c.BoostMultiplier = Clamp(c.BoostMultiplier, Camera::k_MinBoost, Camera::k_MaxBoost, 3);
			c.LookSensitivity = Clamp(c.LookSensitivity, Camera::k_MinSensitivity, Camera::k_MaxSensitivity, 1);
			c.PanSensitivity = Clamp(c.PanSensitivity, Camera::k_MinSensitivity, Camera::k_MaxSensitivity, 1);
			c.ZoomSensitivity = Clamp(c.ZoomSensitivity, Camera::k_MinSensitivity, Camera::k_MaxSensitivity, 1);
			c.FieldOfView = Clamp(c.FieldOfView, Camera::k_MinFieldOfView, Camera::k_MaxFieldOfView, 60);
		}

		void ReadFloat(const Json::Value& root, const char* key, float& value) {
			if (const Json::Value* v = root.FindMember(key); v && v->IsNumber()) value = float(v->AsDoubleOr(value));
		}
		void ReadBool(const Json::Value& root, const char* key, bool& value) {
			if (const Json::Value* v = root.FindMember(key); v && v->IsBool()) value = v->AsBoolOr(value);
		}

		constexpr const char* k_EditorToolbarKeys[] = {
			"GizmoModes", "ViewMode3D", "DrawMode", "Gizmos", "PostProcessing", "GridSnap", "OptionsPill", "Rendering"
		};
		constexpr const char* k_GameToolbarKeys[] = { "Aspect", "VSync", "Stats", "Logs", "Toolbar" };

		void Save() {
			State& s = S();
			s.SaveIn = -1;
			const Values& v = s.Current;
			// Read again: another editor instance may have written since, and unknown keys stay as they are.
			Json::Value root = ReadJson(PreferencesFile());
			Json::Value gizmos = Json::Value::MakeObject();
			for (size_t i = 0; i < v.GizmoColors.size(); ++i) {
				Json::Value channels = Json::Value::MakeArray();
				for (float channel : v.GizmoColors[i]) channels.Append(Json::Value(double(channel)));
				gizmos.AddMember(k_GizmoKeys[i], std::move(channels));
			}
			root.AddMember("GizmoColors", std::move(gizmos));
			root.AddMember("Theme", Json::Value(std::string(SharedThemeName(v.EditorTheme == Theme::Liquid ? s.SharedTheme : v.EditorTheme))));
			root.AddMember("EditorFontAssetId", Json::Value(std::to_string(v.EditorFontAssetId)));
			root.AddMember("LogMessageLines", Json::Value(v.LogMessageLines));
			root.AddMember("EditorFontZoomPercent", Json::Value(v.EditorFontZoomPercent));
			root.AddMember("HierarchyRowScale", Json::Value(double(v.HierarchyRowScale)));
			root.AddMember("InspectorComponentView", Json::Value(std::string(v.DetailedInspector ? "Detailed" : "Normal")));
			root.AddMember("ShowFileExtensions", Json::Value(v.ShowFileExtensions));
			root.AddMember("AutoRecompileScripts", Json::Value(v.AutoRecompileScripts));
			root.AddMember("RecompileScriptsOnPlay", Json::Value(v.RecompileScriptsOnPlay));
			root.AddMember("ResetRegisteredStateOnPlay", Json::Value(v.ResetRegisteredStateOnPlay));
			root.AddMember("ExitPlayModeOnRecompilation", Json::Value(v.ExitPlayModeOnRecompilation));
			root.AddMember("AutoSaveScenes", Json::Value(v.AutoSaveScenes));
			root.AddMember("AutoSaveIntervalSeconds", Json::Value(double(v.AutoSaveIntervalSeconds)));
			root.AddMember("AutoSavePrefabs", Json::Value(v.AutoSavePrefabs));
			root.AddMember("AutoReloadExternalSceneChanges", Json::Value(v.AutoReloadExternalSceneChanges));
			root.AddMember("ConfirmOnDeleteEntity", Json::Value(v.ConfirmOnDeleteEntity));
			root.AddMember("ConfirmOnDeleteAsset", Json::Value(v.ConfirmOnDeleteAsset));
			root.AddMember("GridSnapEnabled", Json::Value(v.GridSnapEnabled));
			root.AddMember("GridSnapLinkXY", Json::Value(v.GridSnapLinkXY));
			root.AddMember("GridSizeX", Json::Value(double(v.GridSizeX)));
			root.AddMember("GridSizeY", Json::Value(double(v.GridSizeY)));
			root.AddMember("RotationSnapEnabled", Json::Value(v.RotationSnapEnabled));
			root.AddMember("RotationSnapDegrees", Json::Value(double(v.RotationSnapDegrees)));
			root.AddMember("ScaleSnapEnabled", Json::Value(v.ScaleSnapEnabled));
			root.AddMember("ScaleSnap", Json::Value(double(v.ScaleSnap)));
			root.AddMember("AlignmentGuidesEnabled", Json::Value(v.AlignmentGuidesEnabled));
			root.AddMember("AlignmentSnapThreshold", Json::Value(double(v.AlignmentSnapThreshold)));
			const Camera& c = v.Camera3D;
			Json::Value camera = Json::Value::MakeObject();
			camera.AddMember("Mode", Json::Value(std::string(c.Mode == Navigation::Fly ? "Fly" : c.Mode == Navigation::Auto ? "Auto" : "Orbit")));
			camera.AddMember("MoveSpeed", Json::Value(double(c.MoveSpeed)));
			camera.AddMember("BoostMultiplier", Json::Value(double(c.BoostMultiplier)));
			camera.AddMember("LookSensitivity", Json::Value(double(c.LookSensitivity)));
			camera.AddMember("PanSensitivity", Json::Value(double(c.PanSensitivity)));
			camera.AddMember("ZoomSensitivity", Json::Value(double(c.ZoomSensitivity)));
			camera.AddMember("FieldOfView", Json::Value(double(c.FieldOfView)));
			camera.AddMember("ScaleSpeedWithDistance", Json::Value(c.ScaleSpeedWithDistance));
			camera.AddMember("InvertLookX", Json::Value(c.InvertLookX));
			camera.AddMember("InvertLookY", Json::Value(c.InvertLookY));
			camera.AddMember("FlyWorldUp", Json::Value(c.FlyWorldUp));
			root.AddMember("Camera3D", std::move(camera));
			root.AddMember("View2D", v.View2D.ToJson());
			root.AddMember("View3D", v.View3D.ToJson());
			const auto saveBar = [&](const char* name, const auto& keys, const auto& visible) {
				auto toolbar = Json::Value::MakeObject();
				for (size_t i = 0; i < visible.size(); ++i)
					toolbar.AddMember(keys[i], Json::Value(visible[i]));
				root.AddMember(name, std::move(toolbar));
			};
			saveBar("EditorViewToolbar", k_EditorToolbarKeys, v.EditorViewToolbar);
			saveBar("GameViewToolbar", k_GameToolbarKeys, v.GameViewToolbar);
			if (!WriteText(PreferencesFile(), Json::Stringify(root, true)))
				FNK_CORE_WARN_TAG("UIEditor", "The preferences could not be written to {}", Path::ToUtf8(PreferencesFile()));
			Json::Value own = ReadJson(OwnFile());
			own.AddMember("Theme", Json::Value(std::string(v.EditorTheme == Theme::Liquid ? "Liquid" : "")));
			own.AddMember("ToolsX", Json::Value(double(v.Tools.X)));
			own.AddMember("ToolsBottom", Json::Value(v.Tools.Bottom));
			own.AddMember("ViewOptionsX", Json::Value(double(v.ViewOptions.X)));
			own.AddMember("ViewOptionsBottom", Json::Value(v.ViewOptions.Bottom));
			WriteText(OwnFile(), Json::Stringify(own, true));
		}
	}

	const Values& Defaults() { static const Values d = MakeDefaults(); return d; }

	bool RestoreDefaults(std::string_view page) {
		Values& v = Get();
		const Values& d = Defaults();
		const auto restore = [&](auto... members) { ((v.*members = d.*members), ...); };
		if (page == "Appearance") restore(&Values::EditorTheme, &Values::EditorFontAssetId, &Values::EditorFontZoomPercent, &Values::HierarchyRowScale);
		else if (page == "Gizmos") restore(&Values::GizmoColors);
		else if (page == "Scripting") restore(&Values::AutoRecompileScripts, &Values::RecompileScriptsOnPlay,
			&Values::ResetRegisteredStateOnPlay, &Values::ExitPlayModeOnRecompilation);
		else if (page == "Behavior") restore(&Values::ShowFileExtensions, &Values::AutoSaveScenes, &Values::AutoSaveIntervalSeconds,
			&Values::AutoSavePrefabs, &Values::AutoReloadExternalSceneChanges, &Values::ConfirmOnDeleteEntity,
			&Values::ConfirmOnDeleteAsset, &Values::AlignmentGuidesEnabled, &Values::AlignmentSnapThreshold);
		else if (page == "Editor Camera") restore(&Values::Camera3D);
		else return false;
		Changed();
		return true;
	}
	Values& Get() { Load(); return S().Current; }
	uint64_t Revision() { return S().Revision; }

	std::filesystem::path PreferencesFile() {
		if (const char* own = std::getenv("FUNKE_UIEDITOR_PREFERENCES"); own && *own) return Path::FromUtf8(own);
		try {
			return Path::FromUtf8(Path::GetSpecialFolderPath(SpecialFolder::LocalAppData)) / "Funke" / "Editor" / "EditorPreferences.json";
		} catch (...) {
			return "EditorPreferences.json";
		}
	}

	void Load() {
		State& s = S();
		if (s.Loaded) return;
		s.Loaded = true;
		Values& v = s.Current;
		const Json::Value root = ReadJson(PreferencesFile());
		if (const Json::Value* gizmos = root.FindMember("GizmoColors"); gizmos && gizmos->IsObject())
			for (size_t i = 0; i < v.GizmoColors.size(); ++i) {
				const Json::Value* entry = gizmos->FindMember(k_GizmoKeys[i]);
				if (!entry || !entry->IsArray() || entry->GetArray().size() != 4) continue;
				for (size_t c = 0; c < 4; ++c) v.GizmoColors[i][c] = float(entry->GetArray()[c].AsDoubleOr(v.GizmoColors[i][c]));
			}
		if (const Json::Value* theme = root.FindMember("Theme")) v.EditorTheme = SharedThemeFrom(theme->AsStringOr("SystemDefault"));
		s.SharedTheme = v.EditorTheme;
		if (const Json::Value* font = root.FindMember("EditorFontAssetId")) {
			// A decimal string, so 64-bit ids round-trip.
			if (font->IsString()) v.EditorFontAssetId = std::strtoull(font->AsStringOr("0").c_str(), nullptr, 10);
			else if (font->IsNumber()) v.EditorFontAssetId = uint64_t(font->AsDoubleOr(0));
		}
		if (const auto* lines = root.FindMember("LogMessageLines")) v.LogMessageLines = lines->AsIntOr(2);
		if (const Json::Value* zoom = root.FindMember("EditorFontZoomPercent"); zoom && zoom->IsNumber()) v.EditorFontZoomPercent = zoom->AsIntOr(100);
		ReadFloat(root, "HierarchyRowScale", v.HierarchyRowScale);
		if (const auto* view = root.FindMember("InspectorComponentView")) v.DetailedInspector = view->AsStringOr() == "Detailed";
		ReadBool(root, "ShowFileExtensions", v.ShowFileExtensions);
		ReadBool(root, "AutoRecompileScripts", v.AutoRecompileScripts);
		ReadBool(root, "RecompileScriptsOnPlay", v.RecompileScriptsOnPlay);
		ReadBool(root, "ResetRegisteredStateOnPlay", v.ResetRegisteredStateOnPlay);
		ReadBool(root, "ExitPlayModeOnRecompilation", v.ExitPlayModeOnRecompilation);
		ReadBool(root, "AutoSaveScenes", v.AutoSaveScenes);
		ReadFloat(root, "AutoSaveIntervalSeconds", v.AutoSaveIntervalSeconds);
		ReadBool(root, "AutoSavePrefabs", v.AutoSavePrefabs);
		ReadBool(root, "AutoReloadExternalSceneChanges", v.AutoReloadExternalSceneChanges);
		// The single legacy key seeds both.
		if (const Json::Value* legacy = root.FindMember("ConfirmOnDelete"); legacy && legacy->IsBool())
			v.ConfirmOnDeleteEntity = v.ConfirmOnDeleteAsset = legacy->AsBoolOr(true);
		ReadBool(root, "ConfirmOnDeleteEntity", v.ConfirmOnDeleteEntity);
		ReadBool(root, "ConfirmOnDeleteAsset", v.ConfirmOnDeleteAsset);
		ReadBool(root, "GridSnapEnabled", v.GridSnapEnabled);
		ReadBool(root, "GridSnapLinkXY", v.GridSnapLinkXY);
		ReadFloat(root, "GridSizeX", v.GridSizeX);
		ReadFloat(root, "GridSizeY", v.GridSizeY);
		ReadBool(root, "RotationSnapEnabled", v.RotationSnapEnabled);
		ReadFloat(root, "RotationSnapDegrees", v.RotationSnapDegrees);
		ReadBool(root, "ScaleSnapEnabled", v.ScaleSnapEnabled);
		ReadFloat(root, "ScaleSnap", v.ScaleSnap);
		ReadBool(root, "AlignmentGuidesEnabled", v.AlignmentGuidesEnabled);
		ReadFloat(root, "AlignmentSnapThreshold", v.AlignmentSnapThreshold);
		if (const Json::Value* camera = root.FindMember("Camera3D"); camera && camera->IsObject()) {
			Camera& c = v.Camera3D;
			if (const Json::Value* mode = camera->FindMember("Mode"); mode && mode->IsString()) {
				const std::string name = mode->AsStringOr();
				c.Mode = name == "Fly" ? Navigation::Fly : name == "Auto" ? Navigation::Auto : Navigation::Orbit;
			}
			ReadFloat(*camera, "MoveSpeed", c.MoveSpeed);
			ReadFloat(*camera, "BoostMultiplier", c.BoostMultiplier);
			ReadFloat(*camera, "LookSensitivity", c.LookSensitivity);
			ReadFloat(*camera, "PanSensitivity", c.PanSensitivity);
			ReadFloat(*camera, "ZoomSensitivity", c.ZoomSensitivity);
			ReadFloat(*camera, "FieldOfView", c.FieldOfView);
			ReadBool(*camera, "ScaleSpeedWithDistance", c.ScaleSpeedWithDistance);
			ReadBool(*camera, "InvertLookX", c.InvertLookX);
			ReadBool(*camera, "InvertLookY", c.InvertLookY);
			ReadBool(*camera, "FlyWorldUp", c.FlyWorldUp);
		}
		if (const auto* view = root.FindMember("View2D")) v.View2D = EditorViewSettings::FromJson(*view);
		if (const auto* view = root.FindMember("View3D")) v.View3D = EditorViewSettings::FromJson(*view);
		const auto readBar = [&](const char* name, const auto& keys, auto& visible) {
			if (const auto* toolbar = root.FindMember(name); toolbar && toolbar->IsObject())
				for (size_t i = 0; i < visible.size(); ++i) ReadBool(*toolbar, keys[i], visible[i]);
		};
		readBar("EditorViewToolbar", k_EditorToolbarKeys, v.EditorViewToolbar);
		readBar("GameViewToolbar", k_GameToolbarKeys, v.GameViewToolbar);
		const Json::Value own = ReadJson(OwnFile());
		ReadFloat(own, "ToolsX", v.Tools.X);
		ReadBool(own, "ToolsBottom", v.Tools.Bottom);
		ReadFloat(own, "ViewOptionsX", v.ViewOptions.X);
		ReadBool(own, "ViewOptionsBottom", v.ViewOptions.Bottom);
		if (const Json::Value* theme = own.FindMember("Theme"); theme && theme->AsStringOr() == "Liquid") v.EditorTheme = Theme::Liquid;
		Sanitize(v);
		FNK_CORE_INFO_TAG("UIEditor", "Preferences from {}", Path::ToUtf8(PreferencesFile()));
	}

	void Changed() {
		State& s = S();
		Sanitize(s.Current);
		if (s.Current.EditorTheme != Theme::Liquid) s.SharedTheme = s.Current.EditorTheme;
		++s.Revision;
		// Scrubbing a value saves once it settles.
		s.SaveIn = .3f;
	}

	void Update(float deltaSeconds) {
		State& s = S();
		if (s.SaveIn > 0 && (s.SaveIn -= deltaSeconds) <= 0) Save();
	}

	void Flush() {
		if (S().SaveIn > 0) Save();
	}

	const char* GizmoLabel(Gizmo gizmo) { return size_t(gizmo) < std::size(k_GizmoLabels) ? k_GizmoLabels[size_t(gizmo)] : ""; }

	Theme Resolve(Theme theme) {
		if (theme == Theme::Custom) return Theme::Dark;
		if (theme != Theme::System) return theme;
		return Platform::IsSystemDarkTheme().value_or(true) ? Theme::Dark : Theme::Light;
	}

	// Only the editor documents inherit the preference. Game text and explicitly styled widgets keep their fonts.
	void ApplyEditorFont(UI::WidgetTree& tree) {
		const uint64_t id = Get().EditorFontAssetId;
		if (!id || AssetRegistry::PeekKind(id) != AssetKind::Font) return;
		for (auto& widget : tree.MutableNodes()) {
			if (widget.Font || widget.Type == UI::Kind::Path) continue;
			if (widget.TextLength || widget.Type == UI::Kind::TextField) widget.Font = id;
		}
	}

	std::string FontName(uint64_t id) {
		std::string name = AssetRegistry::GetDisplayName(id);
		if (name.empty()) name = Path::ToUtf8(std::filesystem::path(AssetRegistry::ResolvePath(id)).filename());
		if (name.empty() && id == Defaults().EditorFontAssetId) name = "IBMPlexSansCondensed-Regular.ttf";
		return name.empty() ? "Missing font (" + std::to_string(id) + ")" : name;
	}

	std::filesystem::path LayoutsFolder() { return EditorFolder().parent_path() / "UIEditor" / "Layouts"; }

	std::vector<std::string> ListLayouts() {
		std::vector<std::string> names;
		std::error_code error;
		for (const auto& entry : std::filesystem::directory_iterator(LayoutsFolder(), error))
			if (entry.path().extension() == ".layout") names.push_back(Path::ToUtf8(entry.path().stem()));
		std::sort(names.begin(), names.end());
		return names;
	}

	bool IsValidLayoutName(const std::string& name) {
		if (name.empty() || name.size() > 64 || name.back() == '.' || name.back() == ' ') return false;
		return name.find_first_of("/\\:*?\"<>|") == std::string::npos;
	}

	bool SaveLayout(const std::string& name, const std::string& layout) {
		if (!IsValidLayoutName(name)) return false;
		if (!WriteText(LayoutsFolder() / Path::FromUtf8(name + ".layout"), layout + "\n")) return false;
		S().ActiveLayout = name;
		return true;
	}

	std::string ReadLayout(const std::string& name) {
		if (!IsValidLayoutName(name)) return {};
		std::string text = ReadText(LayoutsFolder() / Path::FromUtf8(name + ".layout"));
		while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
		return text;
	}

	bool DeleteLayout(const std::string& name) {
		std::error_code error;
		const bool removed = IsValidLayoutName(name) && std::filesystem::remove(LayoutsFolder() / Path::FromUtf8(name + ".layout"), error);
		if (removed && S().ActiveLayout == name) S().ActiveLayout.clear();
		return removed;
	}

	std::string& ActiveLayout() { return S().ActiveLayout; }
}
