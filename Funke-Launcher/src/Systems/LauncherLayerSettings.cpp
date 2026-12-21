#include "Systems/LauncherLayer.hpp"
#include "Gui/ViewportTooltip.hpp"
#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Gui/ImGuiContextLayer.hpp"
#include "Gui/ImGuiFonts.hpp"
#include "Gui/ThemePicker.hpp"
#include "Utils/Process.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Funke {
	using namespace LauncherUI;

	void LauncherLayer::ApplyLauncherThemeIfNeeded() {
		const bool dark = IsEffectiveThemeDark();
		if (m_LastAppliedDarkTheme.has_value() && *m_LastAppliedDarkTheme == dark) {
			return;
		}

		ImGuiContextLayer::ApplyFunkeTheme(dark
			? ImGuiContextLayer::Theme::Dark
			: ImGuiContextLayer::Theme::Light);
		if (m_Settings.Theme == ThemeSetting::Custom && !m_ThemeOverrideDark.has_value()) {
			// Missing roles have deterministic defaults, including after ImGui adds colors.
			ImGuiContextLayer::ConfigureFunkeThemeColors(ImGui::GetStyle(), true);
			for (int i = 0; i < ImGuiCol_COUNT; ++i) {
				const auto it = m_Settings.CustomColors.find(ImGui::GetStyleColorName(i));
				if (it == m_Settings.CustomColors.end()) continue;
				const auto& c = it->second;
				ImGui::GetStyle().Colors[i] = ImVec4(c[0], c[1], c[2], c[3]);
			}
			ImGuiContextLayer::RefreshNativeTitlebar();
		}
		m_LastAppliedDarkTheme = dark;
	}

	void LauncherLayer::RenderLanguageRestartModal() {
		constexpr const char* k_RestartId = "###LauncherLanguageRestart";

		if (m_OpenLanguageRestartPopup) {
			ImGui::OpenPopup(k_RestartId);
			m_OpenLanguageRestartPopup = false;
		}

		// English fallback throughout: this prompt only appears right after selecting a
		// CJK language whose font isn't loaded until restart, so localized text would be boxes.
		bool close = false;
		if (!BeginDialog(k_RestartId, Localization::GetFallback("launcher.settings.language.restart_title"), 30.0f, &close)) {
			return;
		}

		BeginDialogBody("##RestartBody");
		ImGuiDialog::Message("##RestartRequired", Localization::GetFallback("launcher.settings.language.restart_required").c_str());
		EndDialogBody();

		const int action = DialogFooter({ Localization::GetFallback("launcher.settings.language.restart_later"),
			Localization::GetFallback("launcher.settings.language.restart_now") }, 1);
		if (action == 1) {
			RestartLauncherProcess();
		}
		else if (action == 0 || close) {
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}

	void LauncherLayer::RenderSettingsPage() {
		PageHeader(FNK_TR("launcher.nav.settings"), FNK_TR("launcher.settings.subtitle"));
		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.6f));
		ImGui::BeginChild("##SettingsScroll", ImVec2(0.0f, 0.0f));

		const std::string effectiveDefault = m_Settings.DefaultProjectsLocation.empty()
			? FunkeProject::GetDefaultProjectsDir()
			: m_Settings.DefaultProjectsLocation;

		BeginSettingsSection("##SettingsProjects", FNK_TR("launcher.settings.section.projects"));

		const std::string currentLine = Localization::Format("launcher.settings.current", effectiveDefault)
			+ (m_Settings.DefaultProjectsLocation.empty() ? FNK_TR("launcher.settings.engine_default_suffix") : std::string{});
		BeginFormRow(FNK_TR("launcher.settings.default_location"),
			FNK_TR("launcher.settings.default_location_subtitle"), true);
		{
			const float folderW = ImGui::GetFrameHeight();
			ImGui::SetNextItemWidth(ImGui::CalcItemWidth() - folderW - ImGui::GetStyle().ItemInnerSpacing.x);
			const bool submitted = ImGui::InputText("##DefaultLocation", m_SettingsLocationBuffer,
				sizeof(m_SettingsLocationBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
			if (ImGui::IsItemEdited()) m_SettingsLocationDirty = true;
			if (submitted || ImGui::IsItemDeactivatedAfterEdit()) SaveProjectDefaults();
			if (ImGui::IsItemHovered()) EditorRuntime::ShowTooltip(currentLine.c_str());
			ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
			if (Icons::IconButton("##BrowseDefaultLocation", Icons::Type::OpenFolder, ImVec2(folderW, folderW))) {
				BrowseForDefaultProjectsLocation();
			}
			if (ImGui::IsItemHovered()) EditorRuntime::ShowTooltip(FNK_TR("launcher.settings.browse").c_str());
		}
		EndFormRow();

		BeginFormRow(FNK_TR("launcher.settings.default_company"),
			FNK_TR("launcher.settings.default_company_subtitle"), true);
		{
			const bool submitted = ImGui::InputText("##DefaultCompany", m_SettingsCompanyBuffer,
				sizeof(m_SettingsCompanyBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
			if (ImGui::IsItemEdited()) m_SettingsCompanyDirty = true;
			if (submitted || ImGui::IsItemDeactivatedAfterEdit()) SaveProjectDefaults();
		}
		EndFormRow();

		BeginFormRow(FNK_TR("launcher.settings.directory_name_convention"), {}, true);
		{
			static constexpr DirectoryNameConvention k_Entries[] = {
				DirectoryNameConvention::None,
				DirectoryNameConvention::TitleCase,
				DirectoryNameConvention::TitleDashCase,
				DirectoryNameConvention::TitleCamelCase,
				DirectoryNameConvention::TitleSnakeCase,
				DirectoryNameConvention::TitleKebabCase,
			};

			const char* preview = LauncherSettings::DirectoryNameConventionLabel(m_Settings.DirectoryConvention);
			ImGui::SetNextItemWidth(-1.0f);
			if (ImGui::BeginCombo("##LauncherDirectoryNameConventionCombo", preview)) {
				for (DirectoryNameConvention convention : k_Entries) {
					const bool selected = convention == m_Settings.DirectoryConvention;
					const char* label = LauncherSettings::DirectoryNameConventionLabel(convention);
					if (ImGui::Selectable(label, selected)) {
						m_Settings.DirectoryConvention = convention;
						m_Settings.Save();
					}
					if (selected) ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo();
			}
		}
		EndFormRow();

		ImGui::EndChild();
		ImGui::Dummy(ImVec2(0.0f, ImGui::GetFontSize() * 0.6f));
		BeginSettingsSection("##SettingsAppearance", FNK_TR("launcher.settings.section.appearance"));

		BeginFormRow(FNK_TR("launcher.settings.theme"), {}, true);
		{
			constexpr ThemeSetting modes[] = { ThemeSetting::Light, ThemeSetting::Dark, ThemeSetting::Auto, ThemeSetting::Custom };
			const std::string labelStrings[] = { FNK_TR("launcher.settings.theme.light"), FNK_TR("launcher.settings.theme.dark"),
				FNK_TR("launcher.settings.theme.system"), FNK_TR("launcher.settings.theme.custom") };
			const char* const labels[4] = { labelStrings[0].c_str(), labelStrings[1].c_str(), labelStrings[2].c_str(), labelStrings[3].c_str() };
			int current = 0;
			for (int i = 0; i < 4; ++i) if (modes[i] == m_Settings.Theme) current = i;
			ImGui::SetNextItemWidth(-1.0f);
			const auto chosen = ThemePicker::Dropdown("##LauncherTheme", static_cast<ThemePicker::Mode>(current),
				[](const char* name, int size) {
					const Icons::Type icon = std::strcmp(name, "theme_light") == 0 ? Icons::Type::ThemeLight
						: std::strcmp(name, "theme_dark") == 0 ? Icons::Type::ThemeDark
						: std::strcmp(name, "monitor") == 0 ? Icons::Type::Monitor : Icons::Type::Pen;
					return Icons::Get(icon, size);
				}, labels);
			if (modes[static_cast<int>(chosen)] != m_Settings.Theme) {
				m_Settings.Theme = modes[static_cast<int>(chosen)];
				m_LastAppliedDarkTheme.reset();
				m_Settings.Save();
			}
		}
		EndFormRow();

		BeginFormRow(FNK_TR("launcher.settings.font_scale"), {}, true);
		{
			struct FontScaleEntry {
				FontScale Value;
				const char* Label;  // nullptr → use translated "Auto (xxx%)"
			};
			static constexpr FontScaleEntry k_Entries[] = {
				{ FontScale::Auto, nullptr },
				{ FontScale::P75,  "75%"   },
				{ FontScale::P100, "100%"  },
				{ FontScale::P125, "125%"  },
				{ FontScale::P150, "150%"  },
				{ FontScale::P175, "175%"  },
				{ FontScale::P200, "200%"  },
			};

			// Auto always resolves to 100% today; format the {0} so future
			// DPI-aware behaviour can change the displayed percentage without
			// touching the translation files.
			auto labelFor = [](const FontScaleEntry& e) -> std::string {
				if (e.Value == FontScale::Auto) {
					return Localization::Format("launcher.settings.font_scale.auto_format", 100);
				}
				return std::string(e.Label);
			};

			std::string preview;
			for (const auto& e : k_Entries) {
				if (e.Value == m_Settings.Scale) {
					preview = labelFor(e);
					break;
				}
			}

			ImGui::SetNextItemWidth(-1.0f);
			if (ImGui::BeginCombo("##LauncherFontScaleCombo", preview.c_str())) {
				for (const auto& e : k_Entries) {
					const bool selected = (e.Value == m_Settings.Scale);
					const std::string label = labelFor(e);
					if (ImGui::Selectable(label.c_str(), selected)) {
						m_Settings.Scale = e.Value;
						m_Settings.Save();
					}
					if (selected) ImGui::SetItemDefaultFocus();
				}
				ImGui::EndCombo();
			}
		}
		EndFormRow();

		BeginFormRow(FNK_TR("launcher.settings.language"), {}, true);
		const auto& languages = Localization::GetAvailableLanguages();
		const std::string& currentCode = Localization::GetCurrentLanguage();
		const std::string notInstalledSuffix = FNK_TR("launcher.settings.language.not_installed_suffix");

		const std::string sysCode = Localization::GetSystemLanguage();
		std::string sysDisplay = sysCode;
		for (const auto& lang : languages) {
			if (lang.Code == sysCode) { sysDisplay = lang.DisplayName; break; }
		}
		const std::string autoLabel = Localization::Format("launcher.settings.language.auto_format", sysDisplay);

		std::string previewName;
		if (m_Settings.LanguageAuto) {
			previewName = autoLabel;
		}
		else {
			for (const auto& lang : languages) {
				if (lang.Code == currentCode) { previewName = lang.DisplayName; break; }
			}
		}

		ImGui::SetNextItemWidth(-1.0f);
		if (ImGui::BeginCombo("##LauncherLanguageCombo", previewName.c_str())) {
			// Auto entry always at the top — matches the screenshot the user
			// referenced and lets a returning user re-engage system-language
			// tracking without hunting for a checkbox.
			if (ImGui::Selectable(autoLabel.c_str(), m_Settings.LanguageAuto)) {
				m_Settings.LanguageAuto = true;
				Localization::SetLanguage(sysCode);
				m_Settings.Save();
			}
			if (m_Settings.LanguageAuto) ImGui::SetItemDefaultFocus();

			ImGui::Separator();

			for (size_t i = 0; i < languages.size(); ++i) {
				const bool selected = !m_Settings.LanguageAuto && (languages[i].Code == currentCode);
				std::string label = languages[i].DisplayName;
				if (languages[i].Status != Localization::LanguageStatus::Installed) {
					label += notInstalledSuffix;
				}
				if (ImGui::Selectable(label.c_str(), selected)) {
					m_Settings.LanguageAuto = false;
					Localization::SetLanguage(languages[i].Code);
					m_Settings.Save();
				}
				if (selected) ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		EndFormRow();

		ImGui::EndChild();
		ImGui::EndChild();
	}

}
