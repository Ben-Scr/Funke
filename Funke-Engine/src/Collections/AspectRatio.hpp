#pragma once
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	struct AspectRatioPreset {
		// The key stored in project.json; never rename one.
		const char* Label;
		float Aspect;
		const char* Description = nullptr;
	};

	inline constexpr std::array<AspectRatioPreset, 8> k_AspectRatioPresets = {{
		{ "Free Aspect", 0.0f },
		{ "16:9",        16.0f /  9.0f, "Landscape" },
		{ "21:9",        21.0f /  9.0f, "Ultrawide" },
		{ "4:3",          4.0f /  3.0f, "Classic" },
		{ "3:2",          3.0f /  2.0f },
		{ "9:16",         9.0f / 16.0f, "Portrait" },
		{ "16:10",       16.0f / 10.0f },
		{ "1:1",          1.0f,         "Square" }
	}};

	// A ratio of the project ("customAspects" in project.json). Selections store Id, so renaming keeps them.
	struct CustomAspectRatio {
		static constexpr int k_MaxSize = 16384;
		std::string Id;
		std::string Name;
		int Width = 16;
		int Height = 9;

		float Aspect() const noexcept { return Height > 0 ? static_cast<float>(Width) / static_cast<float>(Height) : 0.0f; }
		bool operator==(const CustomAspectRatio&) const = default;
	};

	// One menu entry: Key is what project.json stores, Name what the user reads. Aspect 0 is free.
	struct AspectRatioChoice {
		std::string Key;
		std::string Name;
		float Aspect = 0.0f;
	};

	// Built-in ratios, then the project's own. The Game View and the build settings show the same list.
	inline std::vector<AspectRatioChoice> GetAspectRatioChoices(const std::vector<CustomAspectRatio>& custom) {
		std::vector<AspectRatioChoice> choices;
		choices.reserve(k_AspectRatioPresets.size() + custom.size());
		for (const auto& preset : k_AspectRatioPresets) {
			std::string name = preset.Label;
			if (preset.Description) name += " (" + std::string(preset.Description) + ")";
			choices.push_back({ preset.Label, std::move(name), preset.Aspect });
		}
		for (const auto& ratio : custom) {
			const std::string size = std::to_string(ratio.Width) + ":" + std::to_string(ratio.Height);
			choices.push_back({ ratio.Id, ratio.Name.empty() ? size : ratio.Name + " (" + size + ")", ratio.Aspect() });
		}
		return choices;
	}

	// Index of a stored key in GetAspectRatioChoices, or -1.
	inline int FindAspectRatioChoice(const std::vector<AspectRatioChoice>& choices, std::string_view key) noexcept {
		for (size_t i = 0; i < choices.size(); ++i)
			if (choices[i].Key == key) return static_cast<int>(i);
		return -1;
	}

}
