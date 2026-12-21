#include "UILauncher.hpp"

namespace Funke {
	void UILauncher::Settings(Key parent) {
		Header(parent, FNK_TR("launcher.nav.settings"), FNK_TR("launcher.settings.subtitle"));
		const auto page = Scroll(parent, 400, 12);
		auto section = [&](const char* title) {
			Text(page, FNK_TR(title), 18, 0, 27);
			const auto box = Group(page, Kind::Column, -1, 13, 14);
			auto& panel = m_Tree.MutableNodes().back();
			panel.Background = m_Colors.Card;
			panel.Radius = 9;
			return box;
		};
		auto row = [&](Key group, const char* title, const char* subtitle = nullptr, std::string_view tip = {}) {
			const bool stacked = m_ContentWidth < 630;
			const auto line = Group(group, stacked ? Kind::Column : Kind::Row, stacked ? -1.f : subtitle ? 61.f : 36.f, stacked ? 5.f : 16.f);
			const auto label = Group(line, Kind::Column, -1, 1, 0, stacked ? 0.f : std::min(350.f, m_ContentWidth * .42f));
			m_Tree.MutableNodes().back().AlignY = .5f;
			Text(label, FNK_TR(title), 16, 0, 23);
			if (subtitle) Note(label, FNK_TR(subtitle));
			return Group(line, Kind::Row, 34, 6, 0, 0, 0, tip);
		};
		const auto projects = section("launcher.settings.section.projects");
		const bool useDefault = m_Settings.DefaultProjectsLocation.empty();
		const auto locationTip = Localization::Format("launcher.settings.current",
			useDefault ? FunkeProject::GetDefaultProjectsDir() : m_Settings.DefaultProjectsLocation)
			+ (useDefault ? FNK_TR("launcher.settings.engine_default_suffix") : std::string{});
		auto location = row(projects, "launcher.settings.default_location", "launcher.settings.default_location_subtitle", locationTip);
		Field(location, 401, m_SettingsLocationBuffer, FNK_TR("launcher.settings.default_location"), [this](const std::string& value) {
			std::snprintf(m_SettingsLocationBuffer, sizeof(m_SettingsLocationBuffer), "%s", value.c_str());
			m_SettingsLocationDirty = true;
		}, [this] { SaveProjectDefaults(); });
		Button(location, 402, {}, [this] { BrowseForDefaultProjectsLocation(); }, 34, Tone::Normal, UI::Kit::Icons::FolderOpen, true, FNK_TR("launcher.settings.browse"));
		Field(row(projects, "launcher.settings.default_company", "launcher.settings.default_company_subtitle"), 403,
			m_SettingsCompanyBuffer, FNK_TR("launcher.settings.default_company"), [this](const std::string& value) {
				std::snprintf(m_SettingsCompanyBuffer, sizeof(m_SettingsCompanyBuffer), "%s", value.c_str());
				m_SettingsCompanyDirty = true;
			}, [this] { SaveProjectDefaults(); });
		std::vector<std::string> conventions;
		for (int i = 0; i <= int(DirectoryNameConvention::TitleKebabCase); ++i)
			conventions.emplace_back(LauncherSettings::DirectoryNameConventionLabel(DirectoryNameConvention(i)));
		Dropdown(row(projects, "launcher.settings.directory_name_convention"), 404, conventions, int(m_Settings.DirectoryConvention),
			[this](int n) { m_Settings.DirectoryConvention = DirectoryNameConvention(n); m_Settings.Save(); }, 0, FNK_TR("launcher.settings.directory_name_convention"));

		const auto appearance = section("launcher.settings.section.appearance");
		Dropdown(row(appearance, "launcher.settings.theme"), ThemeField, { FNK_TR("launcher.settings.theme.system"),
			FNK_TR("launcher.settings.theme.dark"), FNK_TR("launcher.settings.theme.light") },
			int(m_Settings.Theme), [this](int n) {
				m_Settings.Theme = ThemeSetting(n);
				m_Settings.Save();
			}, 0, FNK_TR("launcher.settings.theme"));
		Dropdown(row(appearance, "launcher.settings.font_scale"), 406, { Localization::Format("launcher.settings.font_scale.auto_format", 100),
			"75%", "100%", "125%", "150%", "175%", "200%" }, int(m_Settings.Scale), [this](int n) {
				m_Settings.Scale = FontScale(n);
				m_Settings.Save();
			}, 0, FNK_TR("launcher.settings.font_scale"));

		const auto& languages = Localization::GetAvailableLanguages();
		const auto system = Localization::GetSystemLanguage();
		std::string display = system;
		std::vector<std::string> labels{ "" }, codes{ system };
		int current = 0;
		for (const auto& language : languages) {
			if (language.Code == system) display = language.DisplayName;
			if (!m_Settings.LanguageAuto && language.Code == Localization::GetCurrentLanguage()) current = int(labels.size());
			codes.push_back(language.Code);
			labels.push_back(language.DisplayName + (language.Status == Localization::LanguageStatus::Installed ?
				"" : FNK_TR("launcher.settings.language.not_installed_suffix")));
		}
		labels[0] = Localization::Format("launcher.settings.language.auto_format", display);
		Dropdown(row(appearance, "launcher.settings.language"), 407, labels, current, [this, codes](int n) {
			m_Settings.LanguageAuto = n == 0;
			Localization::SetLanguage(codes[n]);
			m_Settings.Save();
		}, 0, FNK_TR("launcher.settings.language"));
	}
}
