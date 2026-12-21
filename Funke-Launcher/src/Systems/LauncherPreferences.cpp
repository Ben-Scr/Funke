#include "Systems/LauncherController.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Utils/Process.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Funke {
	// Restart is the only way to add CJK glyphs: the atlas is baked statically at startup (no RendererHasTextures).
	static std::string ResolveOwnExecutablePath() {
		return Path::ToUtf8(Platform::GetExecutablePath());
	}

	// Spawns a new instance of the current binary and then quits the
	// running one. Used by the CJK-font restart prompt.
	void LauncherController::RestartLauncherProcess() {
		const std::string exePath = ResolveOwnExecutablePath();
		if (exePath.empty()) {
			FNK_CORE_WARN_TAG("Launcher",
				"Cannot relaunch: failed to resolve own executable path.");
			return;
		}
		if (!Process::LaunchDetached({ exePath })) {
			FNK_CORE_WARN_TAG("Launcher",
				"Cannot relaunch: LaunchDetached failed for '{}'.", exePath);
			return;
		}
		FNK_CORE_INFO_TAG("Launcher", "Relaunching '{}'.", exePath);
		Application::Quit();
	}

	float LauncherController::GetEffectiveFontScale() const {
		switch (m_Settings.Scale) {
			case FontScale::Auto:   return 1.0f;
			case FontScale::P75:    return 0.75f;
			case FontScale::P100:   return 1.0f;
			case FontScale::P125:   return 1.25f;
			case FontScale::P150:   return 1.50f;
			case FontScale::P175:   return 1.75f;
			case FontScale::P200:   return 2.00f;
		}
		return 1.0f;
	}

	bool LauncherController::IsEffectiveThemeDark() const {
		if (m_ThemeOverrideDark.has_value()) return *m_ThemeOverrideDark;
		switch (m_Settings.Theme) {
			case ThemeSetting::Auto:
				return Platform::IsSystemDarkTheme().value_or(true);
			case ThemeSetting::Custom: {
				const auto color = m_Settings.CustomColors.find("WindowBg");
				if (color == m_Settings.CustomColors.end()) return true;
				const auto& c = color->second;
				return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2] < 0.5f;
			}
			case ThemeSetting::Dark:
				return true;
			case ThemeSetting::Light:
				return false;
		}
		return true;
	}

	void LauncherController::SaveProjectDefaults() {
		if (!m_SettingsLocationDirty && !m_SettingsCompanyDirty) {
			return;
		}
		const std::string engineDefault = FunkeProject::GetDefaultProjectsDir();
		if (m_SettingsLocationDirty) {
			const std::string typed(m_SettingsLocationBuffer);
			m_Settings.DefaultProjectsLocation = typed == engineDefault ? std::string{} : typed;
		}
		if (m_SettingsCompanyDirty) {
			m_Settings.DefaultCompany = m_SettingsCompanyBuffer;
		}
		m_Settings.Save();
		m_SettingsLocationDirty = false;
		m_SettingsCompanyDirty = false;
		std::snprintf(m_SettingsLocationBuffer, sizeof(m_SettingsLocationBuffer), "%s",
			m_Settings.DefaultProjectsLocation.empty() ? engineDefault.c_str() : m_Settings.DefaultProjectsLocation.c_str());
	}

	void LauncherController::BrowseForDefaultProjectsLocation() {
		if (std::string path = PickFolder("Default projects location"); !path.empty()) {
			std::snprintf(m_SettingsLocationBuffer, sizeof(m_SettingsLocationBuffer), "%s", path.c_str());
			m_SettingsLocationDirty = true;
			SaveProjectDefaults();
		}
	}
}
