#pragma once
// The settings pages as data: categories, sections and the rows that read and write each value.
// SettingsWindow.cpp draws them; this keeps what the pages contain apart from how the window works.
#include "SettingsWindow.hpp"

#include "Preferences.hpp"
#include "Project/FunkeProject.hpp"

#include <FunkeUI.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace Funke::UIEditor::SettingsWindows::Model {
	using UI::Key;
	using UIKind = UI::Kind;
	using UI::Widget;
	using UI::WidgetTree;
	namespace Kit = UI::Kit;
	using Kit::PropertyType;

	namespace Prefs = Preferences;

	// Fallback paths for settings icons when the editor textures are unavailable.
	namespace Glyphs {
	inline constexpr Kit::Icon Monitor{ "M0 0M24 24M3 4.5H21V16.5H3ZM12 16.5V19.5M7.5 20H16.5" };
	inline constexpr Kit::Icon Landscape{ "M0 0M24 24M3 4H21V20H3ZM3 16.5L9 11L12 14L16.5 9L21 14M8 7.5A1.5 1.5 0 1 1 7.99 7.5Z" };
	inline constexpr Kit::Icon Flag{ "M0 0M24 24M5 21V3.5M5 4.5C10 1.5 13 7.5 19 4.5V14C13 17 10 11 5 14" };
	inline constexpr Kit::Icon Hammer{ "M0 0M24 24M13.5 10.5L4 20M7 6.5L10.5 3H14.5L21 9.5L17 13.5L10.5 7Z" };
	inline constexpr Kit::Icon Sliders{ "M0 0M24 24M3 7H6M12 7H21M9 4.5A2.5 2.5 0 1 1 8.99 4.5ZM3 17H12M18 17H21M15 14.5A2.5 2.5 0 1 1 14.99 14.5Z" };
	inline constexpr Kit::Icon Servers{ "M0 0M24 24M3 3.5H21V10.5H3ZM3 13.5H21V20.5H3ZM7 7V7.01M7 17V17.01" };
	inline constexpr Kit::Icon Atom{ "M0 0M24 24M19.07 19.07A10 4 45 1 1 4.93 4.93A10 4 45 1 1 19.07 19.07ZM19.07 4.93A10 4 -45 1 1 4.93 19.07A10 4 -45 1 1 19.07 4.93ZM12 10.6A1.4 1.4 0 1 1 11.99 10.6Z" };
	inline constexpr Kit::Icon Processor{ "M0 0M24 24M6 6H18V18H6ZM10 10H14V14H10ZM9 3V6M12 3V6M15 3V6M9 18V21M12 18V21M15 18V21M3 9H6M3 12H6M3 15H6M18 9H21M18 12H21M18 15H21" };
	inline constexpr Kit::Icon Palette{ "M0 0M24 24M12 3A9 9 0 0 0 12 21C13.5 21 14 20 13.5 18.8C13 17.5 13.8 16.5 15.2 16.5H17A4 4 0 0 0 21 12.5C21 7.3 17 3 12 3ZM7.5 11V11.01M10 7.5V7.51M14.5 7.5V7.51M17 11V11.01" };
	}

	// The editor shell's callbacks (layout, splash preview, compile state); set by SetAppearance.
	extern Appearance s_Appearance;

	struct PackageRowInfo {
		std::string Layers, Requirements, Problems;
		std::optional<BuildPlatform> Platform;
	};
	// One editable value: how a property row reads it and writes it back.
	struct SettingRow {
		std::string Label, Tooltip;
		PropertyType Type = PropertyType::Float;
		std::string Choices;
		float Min = 0, Max = 0, Step = .05f;
		std::function<void(Kit::Property&)> Read;
		std::function<void(const Kit::Property&)> Write;
		std::optional<Kind> Picker;
		std::function<void()> Action;
		// The action changes no setting, so nothing is saved or read again.
		bool Passive = false;
		std::optional<size_t> FontSlot;
		std::function<bool()> Visible;
		std::optional<PackageRowInfo> Package;
	};
	struct SettingSection { std::string Title, Keywords; std::vector<SettingRow> Rows; };
	struct SettingCategory {
		std::string Label, Description;
		std::string_view IconName;
		Kit::Icon Fallback;
		std::vector<SettingSection> Sections;
	};

	inline std::string Lower(std::string_view text) {
		std::string out(text);
		std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
		return out;
	}
	inline bool Contains(std::string_view text, std::string_view lowerPart) { return lowerPart.empty() || Lower(text).find(lowerPart) != std::string::npos; }

	// Row builders over a reference to the edited value; the Graphics ones reach the running renderer too.
	template<class F> SettingRow IntRow(std::string label, F ref, int min = 0, int max = 0, std::string tooltip = {}) {
		SettingRow row{ std::move(label), std::move(tooltip), PropertyType::Int };
		row.Min = float(min); row.Max = float(max); row.Step = .25f;
		row.Read = [ref](Kit::Property& p) { p.Values[0] = float(ref()); };
		row.Write = [ref, min, max](const Kit::Property& p) {
			int value = int(std::lround(p.Values[0]));
			if (max > min) value = std::clamp(value, min, max);
			ref() = value;
		};
		return row;
	}
	template<class F> SettingRow FloatRow(std::string label, F ref, float min, float max, float step = .05f, std::string tooltip = {}) {
		SettingRow row{ std::move(label), std::move(tooltip), PropertyType::Float };
		row.Min = min; row.Max = max; row.Step = step;
		row.Read = [ref](Kit::Property& p) { p.Values[0] = float(ref()); };
		row.Write = [ref, min, max](const Kit::Property& p) { ref() = max > min ? std::clamp(p.Values[0], min, max) : p.Values[0]; };
		return row;
	}
	template<class F> SettingRow SliderRow(std::string label, F ref, float min, float max, std::string tooltip = {}) {
		SettingRow row = FloatRow(std::move(label), ref, min, max, .01f, std::move(tooltip));
		row.Type = PropertyType::Slider;
		return row;
	}
	template<class F> SettingRow BoolRow(std::string label, F ref, std::string tooltip = {}) {
		SettingRow row{ std::move(label), std::move(tooltip), PropertyType::Bool };
		row.Read = [ref](Kit::Property& p) { p.Values[0] = ref() ? 1.f : 0.f; };
		row.Write = [ref](const Kit::Property& p) { ref() = p.Values[0] != 0; };
		return row;
	}
	template<class F> SettingRow EnumRow(std::string label, std::string choices, F ref, std::string tooltip = {}) {
		using E = std::remove_reference_t<decltype(ref())>;
		SettingRow row{ std::move(label), std::move(tooltip), PropertyType::Enum, std::move(choices) };
		row.Read = [ref](Kit::Property& p) { p.Values[0] = float(int(ref())); };
		row.Write = [ref](const Kit::Property& p) { ref() = static_cast<E>(int(std::lround(p.Values[0]))); };
		return row;
	}
	template<class F> SettingRow TextRow(std::string label, F ref, std::string tooltip = {}) {
		SettingRow row{ std::move(label), std::move(tooltip), PropertyType::String };
		row.Read = [ref](Kit::Property& p) { p.Text = ref(); };
		row.Write = [ref](const Kit::Property& p) { ref() = p.Text; };
		return row;
	}
	// Slot zero is the default font, later slots the fallback chain.
	uint64_t ProjectFont(const FunkeProject& project, size_t slot);
	std::vector<SettingCategory> ProjectModel(FunkeProject& p, uint32_t& selectedLayer);
	std::vector<SettingCategory> PreferencesModel();
}
