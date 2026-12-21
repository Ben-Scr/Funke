#include "Graphics/SpriteUVResolver.hpp"
#include "Editor/RemapSceneLayers.hpp"
#include "SettingsWindow.hpp"
#include "AssetTypeLabel.hpp"

#include "Panels.hpp"
#include "Gui/AssetPreview3DCache.hpp"
#include "Gui/PrefabThumbnailCache.hpp"
#include "BuildWindow.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Project/BuildOutputSafety.hpp"
#include "Project/PlatformPackages.hpp"
#include "Preferences.hpp"

#include "Collections/AspectRatio.hpp"
#include "Core/Engine.hpp"
#include "Core/Log.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Graphics/RenderSettings.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Gui/UIWindow.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/SplashAssetResolve.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Serialization/Path.hpp"

#include <FunkeUI.hpp>
#include <WidgetTree.hpp>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace Funke::UIEditor::SettingsWindows {
	using UI::Key;
	using UIKind = UI::Kind;
	using UI::Widget;
	using UI::WidgetTree;
	namespace Kit = UI::Kit;
	using Kit::PropertyType;

	namespace {
		// Keys of a settings document; each window is a document of its own.
		constexpr Key k_Root = 1, k_Main = 2, k_Overlay = 3, k_TitleBar = 10, k_TitleLead = 11, k_TitleIcon = 12, k_TitleText = 13,
			k_TitleFill = 14, k_Close = 15, k_CloseIcon = 16, k_Body = 20, k_SearchLine = 21, k_Columns = 30, k_NavColumn = 31,
			k_Divider = 32, k_Content = 40, k_Heading = 41, k_Description = 42, k_Empty = 43, k_EmptyHint = 44, k_Backdrop = 100;
		constexpr Key k_SearchFirst = 1'000, k_NavFirst = 10'000, k_FontMenuFirst = 30'000, k_GridFirst = Key(1) << 20, k_LayoutFirst = Key(1) << 22;
		constexpr Key k_SearchRow = 50, k_BuiltIns = 51, k_AssetList = 53, k_AssetFirst = 100'000, k_AssetStride = 8;
		constexpr float k_PreviewSize = 48, k_PreviewHeight = k_PreviewSize + 12, k_AssetGap = 2;
		constexpr Key AssetRowKey(int index) { return k_AssetFirst + k_AssetStride * Key(index); }
		constexpr float k_TitleBarHeight = 34;

		// Fallback paths for settings icons when the editor textures are unavailable.
		namespace Glyphs {
			constexpr Kit::Icon Monitor{ "M0 0M24 24M3 4.5H21V16.5H3ZM12 16.5V19.5M7.5 20H16.5" };
			constexpr Kit::Icon Landscape{ "M0 0M24 24M3 4H21V20H3ZM3 16.5L9 11L12 14L16.5 9L21 14M8 7.5A1.5 1.5 0 1 1 7.99 7.5Z" };
			constexpr Kit::Icon Flag{ "M0 0M24 24M5 21V3.5M5 4.5C10 1.5 13 7.5 19 4.5V14C13 17 10 11 5 14" };
			constexpr Kit::Icon Hammer{ "M0 0M24 24M13.5 10.5L4 20M7 6.5L10.5 3H14.5L21 9.5L17 13.5L10.5 7Z" };
			constexpr Kit::Icon Sliders{ "M0 0M24 24M3 7H6M12 7H21M9 4.5A2.5 2.5 0 1 1 8.99 4.5ZM3 17H12M18 17H21M15 14.5A2.5 2.5 0 1 1 14.99 14.5Z" };
			constexpr Kit::Icon Servers{ "M0 0M24 24M3 3.5H21V10.5H3ZM3 13.5H21V20.5H3ZM7 7V7.01M7 17V17.01" };
			constexpr Kit::Icon Atom{ "M0 0M24 24M19.07 19.07A10 4 45 1 1 4.93 4.93A10 4 45 1 1 19.07 19.07ZM19.07 4.93A10 4 -45 1 1 4.93 19.07A10 4 -45 1 1 19.07 4.93ZM12 10.6A1.4 1.4 0 1 1 11.99 10.6Z" };
			constexpr Kit::Icon Processor{ "M0 0M24 24M6 6H18V18H6ZM10 10H14V14H10ZM9 3V6M12 3V6M15 3V6M9 18V21M12 18V21M15 18V21M3 9H6M3 12H6M3 15H6M18 9H21M18 12H21M18 15H21" };
			constexpr Kit::Icon Palette{ "M0 0M24 24M12 3A9 9 0 0 0 12 21C13.5 21 14 20 13.5 18.8C13 17.5 13.8 16.5 15.2 16.5H17A4 4 0 0 0 21 12.5C21 7.3 17 3 12 3ZM7.5 11V11.01M10 7.5V7.51M14.5 7.5V7.51M17 11V11.01" };
		}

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
			std::optional<size_t> FontSlot;
		};
		struct SettingSection { std::string Title, Keywords; std::vector<SettingRow> Rows; };
		struct SettingCategory {
			std::string Label, Description;
			std::string_view IconName;
			Kit::Icon Fallback;
			std::vector<SettingSection> Sections;
		};

		std::string Lower(std::string_view text) {
			std::string out(text);
			std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return char(std::tolower(c)); });
			return out;
		}
		bool Contains(std::string_view text, std::string_view lowerPart) { return lowerPart.empty() || Lower(text).find(lowerPart) != std::string::npos; }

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
		SettingRow ImagePathRow(std::string label, std::string& path, std::string tooltip) {
			SettingRow row{ std::move(label), std::move(tooltip), PropertyType::String };
			row.Picker = Kind::AssetPicker;
			row.Read = [&path](Kit::Property& p) {
				p.Text = path;
				p.ActionLabel = "Browse...";
				p.ActionTooltip = "Choose a texture or select None to clear the image.";
			};
			row.Write = [&path](const Kit::Property& p) { path = p.Text; };
			return row;
		}
		// Slot zero is the default. The last, empty fallback slot appends to the chain.
		uint64_t ProjectFont(const FunkeProject& project, size_t slot) {
			if (!slot) return project.DefaultFontAssetId;
			return slot <= project.FontFallbackAssets.size() ? project.FontFallbackAssets[slot - 1] : 0;
		}

		SettingRow ProjectFontRow(FunkeProject& project, size_t slot) {
			const bool add = slot > project.FontFallbackAssets.size();
			SettingRow row{ !slot ? "Default Font" : add ? "Add Fallback" : "Fallback " + std::to_string(slot),
				!slot ? "Select None to restore the engine font." :
				"Select None to remove a font. Choose another fallback to swap their order.", PropertyType::Asset };
			row.Picker = Kind::AssetPicker;
			row.FontSlot = slot;
			row.Read = [&project, slot](Kit::Property& p) {
				const auto id = ProjectFont(project, slot);
				p.Text = id ? Preferences::FontName(id) : "Choose a font...";
				p.PlainPicker = true;
			};
			return row;
		}

		// Unset follows the build profile, as the editor's three-way switches do.
		template<class F> SettingRow OptionalBoolRow(std::string label, F ref, std::string tooltip = {}) {
			SettingRow row{ std::move(label), std::move(tooltip), PropertyType::Enum, "Build Profile Default\nOn\nOff" };
			row.Read = [ref](Kit::Property& p) { const std::optional<bool>& v = ref(); p.Values[0] = !v ? 0.f : *v ? 1.f : 2.f; };
			row.Write = [ref](const Kit::Property& p) {
				const int i = int(std::lround(p.Values[0]));
				ref() = i == 0 ? std::optional<bool>() : std::optional<bool>(i == 1);
			};
			return row;
		}
		SettingRow ModuleRow(FunkeProject& project, std::string label, std::string_view id) {
			SettingRow row{ std::move(label), "Takes effect when the project is opened again", PropertyType::Bool };
			const std::string module(id);
			row.Read = [&project, module](Kit::Property& p) { p.Values[0] = std::find(project.Modules.begin(), project.Modules.end(), module) != project.Modules.end() ? 1.f : 0.f; };
			row.Write = [&project, module](const Kit::Property& p) {
				if (BuildWindows::IsBuilding() || Application::GetIsPlaying()) {
					FNK_CORE_WARN_TAG("UIEditor", "Stop Play and finish the build before changing engine modules.");
					return;
				}
				const auto result = p.Values[0] != 0 ? FunkePackageInstaller::EnableModule(project, module)
					: FunkePackageInstaller::DisableModule(project, module);
				if (!result.Success) Platform::ShowMessageBox(Platform::MessageBoxKind::Warning, "Engine modules", result.Message);
			};
			return row;
		}
		// Graphics rows apply to the running renderer as the editor's settings do.
		SettingRow Live(SettingRow row, FunkeProject& project) {
			auto write = std::move(row.Write);
			row.Write = [write = std::move(write), &project](const Kit::Property& p) {
				write(p);
				RenderSettings::Apply(project.Graphics);
			};
			return row;
		}

		SettingRow AspectRatioRow(FunkeProject& project) {
			SettingRow row{ "Aspect Ratio", "Choose a fixed ratio for the shipped game or Free Aspect to fill the window.", PropertyType::Enum };
			for (const auto& preset : k_AspectRatioPresets) {
				if (!row.Choices.empty()) row.Choices += '\n';
				row.Choices += preset.Label;
			}
			row.Read = [&project](Kit::Property& p) {
				p.Values[0] = float(AspectRatioPresetIndexFromLabel(project.BuildAspect));
			};
			row.Write = [&project](const Kit::Property& p) {
				const auto index = size_t(std::lround(p.Values[0]));
				if (index < k_AspectRatioPresets.size()) project.BuildAspect = k_AspectRatioPresets[index].Label;
			};
			return row;
		}

		SettingRow OrientationRow(FunkeProject& project) {
			SettingRow row{ "Orientation", {}, PropertyType::Enum };
			row.Read = [&project](Kit::Property& p) {
				// Keep labels and glyphs paired in ScreenOrientation's serialized order.
				static constexpr struct { const char* Label; const char* Icon; } modes[] = {
					{ "Auto", "orientation_auto" },
					{ "Landscape", "orientation_landscape" },
					{ "Landscape Left", "orientation_landscape_left" },
					{ "Landscape Right", "orientation_landscape_right" },
					{ "Portrait", "orientation_portrait" },
					{ "Portrait Upside Down", "orientation_portrait_upside_down" },
					{ "Portrait Any", "orientation_portrait_any" },
					{ "Any Except Upside Down", "orientation_any_except_upside_down" },
					{ "Any", "orientation_any" },
				};
				p.Choices.clear();
				p.ChoiceIcons.clear();
				for (const auto& mode : modes) {
					if (!p.Choices.empty()) p.Choices += '\n';
					p.Choices += mode.Label;
					p.ChoiceIcons.push_back(EditorIcons::Get(mode.Icon, 16, Glyphs::Monitor));
				}
				p.Values[0] = float(project.MobileOrientation);
			};
			row.Write = [&project](const Kit::Property& p) {
				project.MobileOrientation = ScreenOrientation(std::clamp(int(std::lround(p.Values[0])), 0, int(ScreenOrientation::Any)));
			};
			return row;
		}

		void AddPhysicsLayers(SettingCategory& category, PhysicsLayerSettings& layers, uint32_t& selected) {
			SettingSection names{ "Physics Layers", "physics layer names groups categories" };
			for (uint32_t i = 0; i < layers.VisibleCount; ++i) {
				SettingRow row{ "Layer " + std::to_string(i), i ? "Use a unique layer name." : "Reserved default layer.",
					i ? PropertyType::String : PropertyType::Label };
				row.Read = [&layers, i](Kit::Property& v) { v.Text = layers.Names[i]; };
				if (i) row.Write = [&layers, i](const Kit::Property& v) { layers.SetName(i, v.Text); };
				names.Rows.push_back(std::move(row));
			}
			if (layers.VisibleCount > 1) {
				selected = std::clamp(selected, 1u, uint32_t(layers.VisibleCount - 1));
				const std::string warning = "Open scenes are remapped. Closed scenes and prefab files keep their indices.";
				SettingRow layer{ "Edit Layer", warning, PropertyType::Enum };
				layer.Read = [&layers, &selected](Kit::Property& v) {
					v.Choices.clear();
					for (uint32_t i = 1; i < layers.VisibleCount; ++i) {
						if (i > 1) v.Choices += '\n';
						v.Choices += layers.Names[i];
					}
					v.Values[0] = float(selected - 1);
				};
				layer.Write = [&selected, &layers](const Kit::Property& v) {
					selected = std::clamp(uint32_t(v.Values[0]) + 1, 1u, uint32_t(layers.VisibleCount - 1));
				};
				names.Rows.push_back(std::move(layer));
				for (int direction : { -1, 1, 0 }) {
					std::string title = direction < 0 ? "Move Up" : direction > 0 ? "Move Down" : "Delete Layer";
					SettingRow action{ title, warning, PropertyType::Label };
					action.Read = [title, warning](Kit::Property& v) { v.ActionLabel = title; v.ActionTooltip = warning; };
					action.Action = [&selected, direction, &layers] {
						PhysicsLayerSettings::IndexMap map{};
						if (direction ? layers.Move(selected, selected + direction, map) : layers.Remove(selected, map)) {
							RemapLoadedSceneLayers(map);
							if (direction) selected += direction;
							ProjectManager::ApplyPhysicsDefaults();
						}
					};
					names.Rows.push_back(std::move(action));
				}
			}
			if (layers.VisibleCount < PhysicsLayerSettings::Count) {
				SettingRow add{ "Layers", "Add a physics layer without changing existing masks.", PropertyType::Label };
				add.Read = [&layers](Kit::Property& v) {
					v.Text = std::to_string(layers.VisibleCount) + " / " + std::to_string(PhysicsLayerSettings::Count);
					v.ActionLabel = "Add Layer";
				};
				add.Action = [&layers] { if (layers.VisibleCount < PhysicsLayerSettings::Count) ++layers.VisibleCount; };
				names.Rows.push_back(std::move(add));
			}
			category.Sections.push_back(std::move(names));

			// Show one row of the symmetric matrix at a time, even at 64 layers.
			SettingSection pairs{ "Layer Collisions", "physics layers collision matrix filter mask" };
			auto source = std::make_shared<uint32_t>(0);
			SettingRow select{ "Source Layer", "Select the layer whose collisions you want to edit.", PropertyType::Enum };
			select.Read = [&layers, source](Kit::Property& v) {
				v.Choices.clear();
				for (uint32_t i = 0; i < layers.VisibleCount; ++i) {
					if (i) v.Choices += '\n';
					v.Choices += layers.Names[i];
				}
				v.Values[0] = float(*source);
			};
			select.Write = [&layers, source](const Kit::Property& v) {
				const auto index = uint32_t(std::lround(v.Values[0]));
				if (index < layers.VisibleCount) *source = index;
			};
			pairs.Rows.push_back(std::move(select));
			for (uint32_t i = 0; i < layers.VisibleCount; ++i) {
				SettingRow row{ "Collide with " + layers.Names[i], "Applies in both directions.", PropertyType::Bool };
				row.Read = [&layers, source, i](Kit::Property& v) {
					v.Name = "Collide with " + layers.Names[i];
					v.Values[0] = layers.CanCollide(*source, i) ? 1.f : 0.f;
				};
				row.Write = [&layers, source, i](const Kit::Property& v) { layers.SetCollision(*source, i, v.Values[0] != 0); };
				pairs.Rows.push_back(std::move(row));
			}
			category.Sections.push_back(std::move(pairs));
		}

		// The project's settings in the categories, sections and keywords of the Funke editor's Project Settings.
		std::vector<SettingCategory> ProjectModel(FunkeProject& p, uint32_t& selectedLayer) {
			std::vector<SettingCategory> model;
			auto& g = p.Graphics;
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Display", "Window size, orientation, and UI scaling.", "nav_display", Glyphs::Monitor });
				c.Sections.push_back({ "Window", "width height fullscreen resizable resolution window size run background vsync v-sync vertical sync startup aspect", {
					IntRow("Width", [&p]() -> int& { return p.BuildWidth; }, 320, 16384),
					IntRow("Height", [&p]() -> int& { return p.BuildHeight; }, 240, 16384),
					BoolRow("Fullscreen", [&p]() -> bool& { return p.BuildFullscreen; }),
					EnumRow("Fullscreen Mode", "Exclusive\nBorderless Windowed\nMaximized", [&p]() -> FullscreenMode& { return p.BuildFullscreenMode; },
						"How the runtime makes the window fullscreen at launch"),
					BoolRow("VSync", [&p]() -> bool& { return p.BuildVsync; }, "Vertical synchronization when the built game starts"),
					BoolRow("Resizable", [&p]() -> bool& { return p.BuildResizable; }),
					BoolRow("Run in Background", [&p]() -> bool& { return p.BuildRunInBackground; }),
					IntRow("Min Width", [&p]() -> int& { return p.BuildMinWidth; }, 0, 16384, "0 = unbounded"),
					IntRow("Min Height", [&p]() -> int& { return p.BuildMinHeight; }, 0, 16384, "0 = unbounded"),
					IntRow("Max Width", [&p]() -> int& { return p.BuildMaxWidth; }, 0, 16384, "0 = unbounded"),
					IntRow("Max Height", [&p]() -> int& { return p.BuildMaxHeight; }, 0, 16384, "0 = unbounded"),
					AspectRatioRow(p),
				} });
				c.Sections.push_back({ "Mobile", "mobile android ios phone tablet orientation landscape portrait rotation rotate upside down", {
					OrientationRow(p),
				} });
				c.Sections.push_back({ "UI Scaling", "ui scaling reference resolution canvas scaler scale mode fit fill expand match width height layout", {
					IntRow("Reference Width", [&p]() -> int& { return p.UIReferenceWidth; }, 1, 16384),
					IntRow("Reference Height", [&p]() -> int& { return p.UIReferenceHeight; }, 1, 16384),
					EnumRow("Scale Mode", "Match Width or Height\nFit\nFill", [&p]() -> FunkeProject::UIScaleMode& { return p.UIScaling; }),
					SliderRow("Match Width / Height", [&p]() -> float& { return p.UIScaleMatch; }, 0, 1),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Graphics", "Rendering quality, animation, and fonts.", "nav_graphics", Glyphs::Landscape });
				c.Sections.push_back({ "Runtime Quality", "render scale upscale filter post processing post-processing particles quality performance texture quality mipmap mip anisotropic anisotropy filtering anti-aliasing antialiasing aliasing fxaa jaggies edges", {
					Live(SliderRow("Render Scale", [&g]() -> float& { return g.RenderScale; }, GraphicsSettings::MinRenderScale, GraphicsSettings::MaxRenderScale,
						"Resolution used for the 2D scene; UI and gizmos stay at native resolution"), p),
					Live(EnumRow("Upscale Filter", "Point\nLinear", [&g]() -> UpscaleFilterMode& { return g.UpscaleFilter; }), p),
					Live(BoolRow("Enable Post-Processing", [&g]() -> bool& { return g.PostProcessingEnabled; }), p),
					Live(EnumRow("Post-Processing Quality", "Low\nMedium\nHigh", [&g]() -> PostProcessingQualityLevel& { return g.PostProcessingQuality; }), p),
					Live(EnumRow("Particle Quality", "Off\nLow\nMedium\nHigh", [&g]() -> ParticleQualityLevel& { return g.ParticleQuality; }), p),
					Live(EnumRow("Texture Quality", "Full\nHalf\nQuarter", [&g]() -> TextureQualityLevel& { return g.TextureQuality; }), p),
					Live(EnumRow("Anisotropic Filtering", "Off\n2x\n4x\n8x\n16x", [&g]() -> AnisotropicFilteringLevel& { return g.AnisotropicFiltering; }), p),
					Live(EnumRow("Anti-Aliasing", "Off\nFXAA\nMSAA 4x", [&g]() -> AntiAliasingMode& { return g.AntiAliasing; }), p),
					Live(EnumRow("Anti-Aliasing Quality", "Low\nMedium\nHigh", [&g]() -> AntiAliasingQualityLevel& { return g.AntiAliasingQuality; }), p),
				} });
				c.Sections.push_back({ "3D Rendering", "3d shadows shadow quality distance lights max lights exposure tone mapping aces reinhard hdr ambient occlusion reflections indirect", {
					Live(EnumRow("Shadow Quality", "Off\nLow\nMedium\nHigh", [&g]() -> ShadowQualityLevel& { return g.ShadowQuality; }), p),
					Live(FloatRow("Shadow Distance", [&g]() -> float& { return g.ShadowDistance; }, GraphicsSettings::MinShadowDistance, GraphicsSettings::MaxShadowDistance, .5f), p),
					Live(IntRow("Shadow Cascades", [&g]() -> int32_t& { return g.ShadowCascades; }, GraphicsSettings::MinShadowCascades, GraphicsSettings::MaxShadowCascades), p),
					Live(IntRow("Max Lights", [&g]() -> int32_t& { return g.MaxLights; }, GraphicsSettings::MinMaxLights, GraphicsSettings::MaxMaxLights), p),
					Live(FloatRow("Exposure", [&g]() -> float& { return g.Exposure; }, GraphicsSettings::MinExposure, GraphicsSettings::MaxExposure, .01f), p),
					Live(EnumRow("Tone Mapping", "None\nReinhard\nACES", [&g]() -> ToneMappingMode& { return g.ToneMapping; }), p),
					Live(EnumRow("Ambient Occlusion", "Off\nLow\nHigh", [&g]() -> AmbientOcclusionQualityLevel& { return g.AmbientOcclusion; }), p),
					Live(EnumRow("Screen-Space Reflections", "Off\nLow\nHigh", [&g]() -> ScreenSpaceReflectionsQualityLevel& { return g.ScreenSpaceReflections; }), p),
					Live(EnumRow("Indirect Light", "Off\nLow\nHigh", [&g]() -> IndirectDiffuseQualityLevel& { return g.IndirectDiffuse; }), p),
				} });
				c.Sections.push_back({ "Animation", "animation animator skinned mesh distance rate update rate lod level of detail far frames fps culling performance", {
					Live(BoolRow("Distance Rate", [&g]() -> bool& { return g.AnimationDistanceRateEnabled; }), p),
					Live(FloatRow("Half Rate From", [&g]() -> float& { return g.AnimationHalfRateDistance; }, 0, GraphicsSettings::MaxAnimationRateDistance, .5f), p),
					Live(FloatRow("Quarter Rate From", [&g]() -> float& { return g.AnimationQuarterRateDistance; }, 0, GraphicsSettings::MaxAnimationRateDistance, .5f), p),
				} });
				SettingSection fonts{ "Fonts", "default font asset fallback chain typeface", { ProjectFontRow(p, 0) } };
				for (size_t i = 0; i < p.FontFallbackAssets.size(); ++i)
					fonts.Rows.push_back(ProjectFontRow(p, i + 1));
				if (p.FontFallbackAssets.size() < 16) fonts.Rows.push_back(ProjectFontRow(p, p.FontFallbackAssets.size() + 1));
				c.Sections.push_back(std::move(fonts));
				c.Sections.push_back({ "Font Baking", "font baking atlas memory budget step granularity bake size lru cache vram ram fallback system", {
					IntRow("Bake Size Step", [&p]() -> int& { return p.FontBakeStep; }, 0, 32),
					IntRow("Atlas Memory Budget (MB)", [&p]() -> int& { return p.FontAtlasBudgetMB; }, 0, 512),
					BoolRow("System Font Fallback", [&p]() -> bool& { return p.FontSystemFallback; }),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Branding", "Splash screen, app icon, and cursors.", "nav_branding", Glyphs::Flag });
				auto& s = p.SplashScreen;
				c.Sections.push_back({ "Splash Screen", "splash screen logo intro startup fade duration enable image background color text preview", {
					BoolRow("Enabled", [&s]() -> bool& { return s.Enabled; }),
					FloatRow("Duration", [&s]() -> float& { return s.DurationSeconds; }, 0, 30, .05f),
					FloatRow("Fade In", [&s]() -> float& { return s.FadeInSeconds; }, 0, 10, .05f),
					FloatRow("Fade Out", [&s]() -> float& { return s.FadeOutSeconds; }, 0, 10, .05f),
					TextRow("Custom Text", [&s]() -> std::string& { return s.CustomText; }),
					FloatRow("Font Size", [&s]() -> float& { return s.FontSize; }, 4, 200, .25f),
				} });
				c.Sections.back().Rows.push_back(ImagePathRow("Logo", s.ImagePath, "Image shown during startup."));
				SettingRow fontColor{ "Text Color", {}, PropertyType::Color };
				fontColor.Read = [&s](Kit::Property& v) { v.Values[0] = s.FontColorR; v.Values[1] = s.FontColorG; v.Values[2] = s.FontColorB; v.Values[3] = 1; };
				fontColor.Write = [&s](const Kit::Property& v) { s.FontColorR = v.Values[0]; s.FontColorG = v.Values[1]; s.FontColorB = v.Values[2]; };
				c.Sections.back().Rows.push_back(std::move(fontColor));
				SettingRow background{ "Background", {}, PropertyType::Color };
				background.Read = [&s](Kit::Property& v) { v.Values[0] = s.BackgroundR; v.Values[1] = s.BackgroundG; v.Values[2] = s.BackgroundB; v.Values[3] = 1; };
				background.Write = [&s](const Kit::Property& v) { s.BackgroundR = v.Values[0]; s.BackgroundG = v.Values[1]; s.BackgroundB = v.Values[2]; };
				c.Sections.back().Rows.push_back(std::move(background));
				c.Sections.back().Rows.push_back(ImagePathRow("Background Image", s.BackgroundImagePath,
					"Leave empty to use the splash background color."));
				c.Sections.push_back({ "Cursors", "cursor pointer mouse hotspot interactable", {
					ImagePathRow("Default Cursor", p.CursorImagePath, "Leave empty to use the system cursor."),
					IntRow("Hotspot X", [&p]() -> int& { return p.CursorHotspot.x; }, 0, 16384),
					IntRow("Hotspot Y", [&p]() -> int& { return p.CursorHotspot.y; }, 0, 16384),
					ImagePathRow("Interactable Cursor", p.UIInteractableCursorImagePath, "Cursor over interactive UI elements."),
					IntRow("Interactable Hotspot X", [&p]() -> int& { return p.UIInteractableCursorHotspot.x; }, 0, 16384),
					IntRow("Interactable Hotspot Y", [&p]() -> int& { return p.UIInteractableCursorHotspot.y; }, 0, 16384),
				} });
				c.Sections.push_back({ "App Icon", "app icon application exe executable window taskbar shipped game", {
					ImagePathRow("Icon Path", p.AppIconPath, "The shipped game's icon. Leave empty to use the Funke icon."),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Build", "Engine modules, executable, and diagnostics.", "nav_build", Glyphs::Hammer });
				c.Sections.push_back({ "Engine Modules", "modules module 2d 3d sprites physics box2d jolt meshes lights funke.2d funke.3d strip size", {
					ModuleRow(p, "Funke.2D", FunkeProject::k_Module2D),
					ModuleRow(p, "Funke.3D", FunkeProject::k_Module3D),
					ModuleRow(p, "Funke.Physics2D", EngineModules::k_IdPhysics2D),
					ModuleRow(p, "Funke.Physics3D", EngineModules::k_IdPhysics3D),
				} });
				c.Sections.push_back({ "Executable", "executable exe name output binary product version company", {
					TextRow("Executable Name", [&p]() -> std::string& { return p.ExecutableName; }, "Empty: the project name"),
					TextRow("Product Name", [&p]() -> std::string& { return p.ProductName; }, "The name players see"),
					TextRow("Version", [&p]() -> std::string& { return p.BuildVersion; }),
					TextRow("Company", [&p]() -> std::string& { return p.BuildCompany; }),
				} });
				c.Sections.push_back({ "Diagnostics", "diagnostics runtime stats logs overlay fps f6 f7 debug console", {
					OptionalBoolRow("Runtime Stats", [&p]() -> std::optional<bool>& { return p.ShowRuntimeStats; }),
					OptionalBoolRow("Runtime Logs", [&p]() -> std::optional<bool>& { return p.ShowRuntimeLogs; }),
					OptionalBoolRow("Dev Console", [&p]() -> std::optional<bool>& { return p.DevConsole; }),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Editor", "Project editing, naming, serialization, and scripts.", "nav_sliders", Glyphs::Sliders });
				const char* suffixes = "Entity 1\nEntity (1)\nEntity-1\nEntity_1";
				c.Sections.push_back({ "Asset Browser", "asset browser duplicate suffix asset naming", {
					EnumRow("Duplicate Suffix", suffixes, [&p]() -> FunkeProject::EditorEntityNameSuffixStyle& { return p.EditorAssetDuplicateSuffix; }),
				} });
				c.Sections.push_back({ "Entities", "entities entity naming suffix unique duplicate", {
					BoolRow("Unique Names", [&p]() -> bool& { return p.EditorEnsureUniqueEntityNames; }),
					EnumRow("Name Suffix", suffixes, [&p]() -> FunkeProject::EditorEntityNameSuffixStyle& { return p.EditorEntityNameSuffix; }),
				} });
				c.Sections.push_back({ "Serialization", "serialization serialize format json binary scene prefab assets", {
					EnumRow("Asset Format", "JSON\nBinary", [&p]() -> FunkeProject::ProjectAssetSerializationFormat& { return p.AssetSerializationFormat; }),
				} });
				c.Sections.push_back({ "Scripting", "scripting scripts recompile auto build play mode dotnet csharp c#", {
					BoolRow("Auto Recompile", [&p]() -> bool& { return p.AutoRecompileScripts; }),
					BoolRow("Recompile on Play", [&p]() -> bool& { return p.RecompileScriptsOnPlay; }),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Systems", "Global systems enabled for this project.", "nav_systems", Glyphs::Servers });
				SettingSection& section = c.Sections.emplace_back(SettingSection{ "Global Systems", "global systems globalsystem scene system registration project scope", {} });
				for (size_t i = 0; i < p.GlobalSystems.size(); ++i)
					section.Rows.push_back(BoolRow(p.GlobalSystems[i].ClassName.empty() ? "(unnamed)" : p.GlobalSystems[i].ClassName,
						[&p, i]() -> bool& { return p.GlobalSystems[i].Active; }));
				if (section.Rows.empty()) {
					SettingRow none{ "Global Systems", {}, PropertyType::Label };
					none.Read = [](Kit::Property& v) { v.Text = "None registered"; };
					section.Rows.push_back(std::move(none));
				}
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Physics", "Fixed timestep for physics and simulation.", "nav_physics", Glyphs::Atom });
				SettingRow gravity2D{ "Gravity 2D", {}, PropertyType::Vector2 };
				gravity2D.Read = [&p](Kit::Property& v) { v.Values[0] = p.PhysicsGravity2D.x; v.Values[1] = p.PhysicsGravity2D.y; };
				gravity2D.Write = [&p](const Kit::Property& v) { p.PhysicsGravity2D = { v.Values[0], v.Values[1] }; };
				SettingRow gravity3D{ "Gravity 3D", {}, PropertyType::Vector3 };
				gravity3D.Read = [&p](Kit::Property& v) { v.Values[0] = p.PhysicsGravity3D.x; v.Values[1] = p.PhysicsGravity3D.y; v.Values[2] = p.PhysicsGravity3D.z; };
				gravity3D.Write = [&p](const Kit::Property& v) { p.PhysicsGravity3D = { v.Values[0], v.Values[1], v.Values[2] }; };
				c.Sections.push_back({ "Default Gravity", "gravity default acceleration vector 2d 3d x y z", { std::move(gravity2D), std::move(gravity3D) } });
				c.Sections.push_back({ "Physics World", "physics world hz hertz tick rate fixed timestep fixed delta time simulation step frequency box2d fixedupdate solver", {
					IntRow("Tick Rate (Hz)", [&p]() -> int& { return p.PhysicsTickRate; }, FunkeProject::k_MinPhysicsHz, FunkeProject::k_MaxPhysicsHz,
						"FixedUpdate frequency"),
				} });
				AddPhysicsLayers(c, p.PhysicsLayers, selectedLayer);
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Multithreading", "CPU workers and parallel engine workloads.", "nav_processor", Glyphs::Processor });
				auto& t = p.Threading;
				c.Sections.push_back({ "Worker Pools", "multithreading threads workers cpu cores automatic custom count jobs physics jolt restart", {
					IntRow("Workers", [&t]() -> int& { return t.WorkerCount; }, -1, ThreadingSettings::MaxWorkers, "-1 automatic, 0 none; after a restart"),
					IntRow("Physics 3D Workers", [&t]() -> int& { return t.Physics3DWorkerCount; }, -1, ThreadingSettings::MaxWorkers, "-1 automatic"),
				} });
				c.Sections.push_back({ "Parallel Workloads", "multithreading parallel particles skeletal poses animation render preparation physics box2d", {
					BoolRow("Particles", [&t]() -> bool& { return t.ParallelParticles; }),
					BoolRow("Skeletal Poses", [&t]() -> bool& { return t.ParallelSkeletalPoses; }),
					BoolRow("2D Rendering", [&t]() -> bool& { return t.ParallelRendering2D; }),
					BoolRow("3D Rendering", [&t]() -> bool& { return t.ParallelRendering3D; }),
					BoolRow("2D Physics", [&t]() -> bool& { return t.ParallelPhysics2D; }),
				} });
			}
			return model;
		}

		// ---- Editor Preferences: the Funke editor's tabs, sections, rows and search keywords (EditorPreferencesPanel) ----

		namespace Prefs = Preferences;

		// A muted line under a section's rows, as the editor's status texts; text is read again after every edit.
		SettingRow NoteRow(std::function<std::string()> text) {
			SettingRow row{ {}, {}, PropertyType::Label };
			row.Read = [text = std::move(text)](Kit::Property& p) { p.Text = text(); };
			return row;
		}
		SettingRow NoteRow(std::string text) { return NoteRow([text] { return text; }); }
		// Kept in the shared preferences for the Funke editor; this editor has no use for it yet.
		SettingRow FunkeEditorOnly(std::string what) { return NoteRow("Used by the Funke editor" + (what.empty() ? std::string(".") : "; " + what)); }
		// The hint shown when the pointer rests on the row.
		SettingRow Tip(SettingRow row, std::string tooltip) { row.Tooltip = std::move(tooltip); return row; }

		constexpr Kit::Icon k_DropGlyph{ "M0 0M24 24M12 3C12 3 5.5 10.5 5.5 14.5A6.5 6.5 0 0 0 18.5 14.5C18.5 10.5 12 3 12 3Z" };

		SettingRow ThemeRow() {
			SettingRow row{ "Editor theme", {}, PropertyType::Enum, "Light\nDark\nSystem\nLiquid" };
			row.Read = [](Kit::Property& p) {
				const Prefs::Theme theme = Prefs::Get().EditorTheme;
				// Custom shows only while a palette set in the Funke editor is active, as there.
				p.Choices = theme == Prefs::Theme::Custom ? "Light\nDark\nSystem\nLiquid\nCustom" : "Light\nDark\nSystem\nLiquid";
				p.ChoiceIcons = { EditorIcons::Get("theme_light", 16, Kit::Icons::Light), EditorIcons::Get("theme_dark", 16, Kit::Icons::Eye),
					EditorIcons::Get("monitor", 16, Glyphs::Monitor), k_DropGlyph };
				if (theme == Prefs::Theme::Custom) p.ChoiceIcons.push_back(EditorIcons::Get("pen", 16, Kit::Icons::Pen));
				p.Values[0] = float(int(theme));
			};
			row.Write = [](const Kit::Property& p) { Prefs::Get().EditorTheme = Prefs::Theme(std::clamp(int(std::lround(p.Values[0])), 0, 4)); };
			return row;
		}

		std::vector<SettingCategory> PreferencesModel() {
			Prefs::Load();
			std::vector<SettingCategory> model;
			auto& v = Prefs::Get();
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Appearance", "Theme, font and size of the editor.", "nav_appearance", Glyphs::Palette });
				c.Sections.push_back({ "Theme", "appearance auto system dark light liquid glass color colors", {
					ThemeRow(),
					NoteRow([] {
						switch (Prefs::Get().EditorTheme) {
						case Prefs::Theme::System: return std::string("Follows your system appearance.");
						case Prefs::Theme::Liquid: return std::string("Liquid Glass is this editor's own theme; the Funke editor keeps its last theme.");
						case Prefs::Theme::Custom: return std::string("A custom palette set in the Funke editor is active there; this editor shows Dark.");
						default: return std::string("Applies immediately.");
						}
					}),
				} });
				SettingRow font{ "Font", "Choose the editor font", PropertyType::Asset };
				font.Picker = Kind::FontPicker;
				font.Read = [](Kit::Property& p) {
					p.Text = Prefs::FontName(Prefs::Get().EditorFontAssetId);
					p.PlainPicker = true;
				};
				SettingRow zoom{ "Text scale", "Scales this editor's text and controls.", PropertyType::Enum, "75%\n100%\n125%\n150%\n175%\n200%" };
				zoom.Read = [](Kit::Property& p) { p.Values[0] = float((Prefs::Get().EditorFontZoomPercent - Prefs::k_MinFontZoom) / Prefs::k_FontZoomStep); };
				zoom.Write = [](const Kit::Property& p) { Prefs::Get().EditorFontZoomPercent = Prefs::k_MinFontZoom + Prefs::k_FontZoomStep * int(std::lround(p.Values[0])); };
				c.Sections.push_back({ "Editor Font", "appearance editor font typeface ibm plex sans condensed size zoom text scale", {
					std::move(font), std::move(zoom),
				} });
				c.Sections.push_back({ "Entities Hierarchy", "appearance entities hierarchy outliner row size scale height bigger larger smaller", {
					Tip(SliderRow("Row size", [&v]() -> float& { return v.HierarchyRowScale; }, Prefs::k_MinRowScale, Prefs::k_MaxRowScale),
						"Scales the entity rows in the Entities panel."),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Gizmos", "Colors of the built-in component gizmos.", "nav_gizmos", Kit::Icons::Move });
				SettingSection& section = c.Sections.emplace_back(SettingSection{ "Gizmo Colors",
					"gizmos physics collider box circle polygon particle system emitter camera frame sprite outline halo rect transform ui text margin opacity alpha", {} });
				section.Rows.push_back(NoteRow("Colors for built-in 2D component gizmos. Shared across projects and independent of the editor theme."));
				for (size_t i = 0; i < size_t(Prefs::Gizmo::Count); ++i) {
					SettingRow color{ Prefs::GizmoLabel(Prefs::Gizmo(i)), {}, PropertyType::Color };
					color.Read = [&v, i](Kit::Property& p) { for (int k = 0; k < 4; ++k) p.Values[k] = v.GizmoColors[i][size_t(k)]; };
					color.Write = [&v, i](const Kit::Property& p) { for (int k = 0; k < 4; ++k) v.GizmoColors[i][size_t(k)] = p.Values[k]; };
					section.Rows.push_back(std::move(color));
				}
				section.Rows.push_back(FunkeEditorOnly("this editor draws no 2D component gizmos yet."));
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Scripting", "Script editor and compilation.", "nav_scripting", Kit::Icons::Script });
				SettingRow external{ "Open scripts with", "Opens scripts and log source locations in this editor.", PropertyType::Enum };
				external.Read = [](Kit::Property& p) {
					ExternalEditor::DetectEditors();
					const auto& editors = ExternalEditor::GetAvailableEditors();
					p.Type = editors.empty() ? PropertyType::Label : PropertyType::Enum;
					p.Text = editors.empty() ? "No supported editors detected" : "";
					p.ActionLabel = "Re-detect";
					p.ActionTooltip = "Scan for installed script editors again.";
					p.Choices.clear();
					for (const auto& editor : editors) {
						if (!p.Choices.empty()) p.Choices += '\n';
						p.Choices += editor.DisplayName;
					}
					p.Values[0] = float(ExternalEditor::GetSelectedIndex());
				};
				external.Write = [](const Kit::Property& p) {
					const int index = int(std::lround(p.Values[0]));
					if (index >= 0 && index < int(ExternalEditor::GetAvailableEditors().size()))
						ExternalEditor::SetSelectedIndex(index);
				};
				external.Action = ExternalEditor::RefreshEditors;
				c.Sections.push_back({ "External Script Editor", "scripting script editor external ide code visual studio rider intellij re-detect redetect", {
					std::move(external),
				} });
				c.Sections.push_back({ "Script Compilation", "scripting recompile recompilation auto file changes play mode exit compile", {
					Tip(BoolRow("Auto-recompile on file changes", [&v]() -> bool& { return v.AutoRecompileScripts; }),
						"Rebuilds changed scripts automatically. In Edit mode, Inspector values are retained."),
					Tip(BoolRow("Reset registered game state before Play", [&v]() -> bool& { return v.ResetRegisteredStateOnPlay; }),
						"Calls only game methods marked [ResetOnPlay], once before a successful new Play start."),
					Tip(BoolRow("Recompile before Play Mode", [&v]() -> bool& { return v.RecompileScriptsOnPlay; }),
						"Waits for compilation before starting Play."),
					Tip(BoolRow("Exit Play Mode on Recompilation", [&v]() -> bool& { return v.ExitPlayModeOnRecompilation; }),
						"On: stops Play when recompilation begins. Off: a successful reload replaces script instances."),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Layouts", "Saved arrangements of the panels.", "nav_layouts", Kit::Icons::Layout });
				SettingRow count{ "Saved layouts", {}, PropertyType::Label };
				count.Read = [](Kit::Property& p) { p.Text = std::to_string(Prefs::ListLayouts().size()) + " saved"; };
				SettingRow folder{ "Stored under", {}, PropertyType::Label };
				folder.Read = [](Kit::Property& p) { p.Text = Path::ToUtf8(Prefs::LayoutsFolder().make_preferred()); };
				c.Sections.push_back({ "Layout Presets", "layout layouts preset save load reset delete", {
					std::move(count), std::move(folder),
					NoteRow("This editor's own presets: the Funke editor keeps its ImGui layouts apart."),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Behavior", "Editing, saving and changes on disk.", "nav_sliders", Glyphs::Sliders });
				c.Sections.push_back({ "Editing", "behavior editing delete deletion confirm confirmation prompt ask dialog warn entity asset safety", {
					Tip(BoolRow("Confirm before deleting entity", [&v]() -> bool& { return v.ConfirmOnDeleteEntity; }),
						"Ask for confirmation before deleting an entity in the Entities hierarchy."),
					Tip(BoolRow("Confirm before deleting asset", [&v]() -> bool& { return v.ConfirmOnDeleteAsset; }),
						"Ask for confirmation before deleting an asset in the Project panel."),
				} });
				c.Sections.push_back({ "UI Editing", "behavior viewport ui editing alignment guides guide smart snap snapping align rect transform", {
					Tip(BoolRow("UI alignment guides", [&v]() -> bool& { return v.AlignmentGuidesEnabled; }),
						"When dragging a UI element in the viewport, show guide lines against other UI elements and snap to them."),
					Tip(FloatRow("Snap distance", [&v]() -> float& { return v.AlignmentSnapThreshold; }, 1, 64, .1f),
						"How close (in screen pixels) a dragged edge must be to another element's edge before it snaps."),
					FunkeEditorOnly("this editor has no UI element dragging yet."),
				} });
				c.Sections.push_back({ "Asset Browser", "behavior asset browser file extensions extension rename", {
					Tip(BoolRow("Show file extensions", [&v]() -> bool& { return v.ShowFileExtensions; }), "When off, asset names render without their extension."),
					FunkeEditorOnly("this editor's Project panel always shows extensions."),
				} });
				c.Sections.push_back({ "Auto-Save", "behavior auto save autosave scene prefab interval", {
					Tip(BoolRow("Auto-save scenes", [&v]() -> bool& { return v.AutoSaveScenes; }),
						"Periodically save the active scene while editing. Skipped during Play mode."),
					FloatRow("Interval", [&v]() -> float& { return v.AutoSaveIntervalSeconds; }, 5, 3600, .5f, "Seconds between saves"),
					Tip(BoolRow("Auto-save prefabs", [&v]() -> bool& { return v.AutoSavePrefabs; }),
						"In prefab edit mode, save the prefab as soon as an edit ends."),
				} });
				c.Sections.push_back({ "External Changes", "behavior external changes changed disk reload hot reload scene file watcher ai agent git conflict", {
					Tip(BoolRow("Reload scenes changed on disk", [&v]() -> bool& { return v.AutoReloadExternalSceneChanges; }),
						"When a loaded scene file is changed outside the editor, reload it right away."),
					FunkeEditorOnly("this editor does not watch scene files yet."),
				} });
			}
			{
				SettingCategory& c = model.emplace_back(SettingCategory{ "Editor Camera", "3D editor camera. Changes apply immediately in every project.", "nav_editor_camera", Kit::Icons::Camera });
				auto& cam = v.Camera3D;
				using Cam = Prefs::Camera;
				c.Sections.push_back({ "Camera Navigation", "editor camera 3d scene viewport navigation mode orbit fly fps auto selection focus controls", {
					EnumRow("Navigation mode", "Orbit\nFly (FPS)\nAuto", [&cam]() -> Prefs::Navigation& { return cam.Mode; },
						"Orbit rotates around the focus point. Fly looks around from the camera's position. Auto orbits around the selection and flies otherwise."),
					NoteRow("Right mouse: look, with WASD / Q E to move and Shift to boost. Middle mouse pans, the wheel zooms."),
				} });
				c.Sections.push_back({ "Camera Movement", "editor camera 3d scene viewport movement speed fly boost shift distance scale pan world up vertical qe", {
					FloatRow("Move speed", [&cam]() -> float& { return cam.MoveSpeed; }, Cam::k_MinMoveSpeed, Cam::k_MaxMoveSpeed, .1f,
						"WASD / Q E speed in units per second; with distance scaling, the speed at a focus distance of 10 units."),
					FloatRow("Shift boost", [&cam]() -> float& { return cam.BoostMultiplier; }, Cam::k_MinBoost, Cam::k_MaxBoost, .1f, "Multiplies movement speed while Shift is held."),
					BoolRow("Scale move speed with distance", [&cam]() -> bool& { return cam.ScaleSpeedWithDistance; }, "Move faster farther from the focus point."),
					BoolRow("Q / E use world up", [&cam]() -> bool& { return cam.FlyWorldUp; }, "Off: Q / E follow the camera's up direction."),
					FloatRow("Pan sensitivity", [&cam]() -> float& { return cam.PanSensitivity; }, Cam::k_MinSensitivity, Cam::k_MaxSensitivity, .01f, "Speed of middle-mouse dragging."),
				} });
				c.Sections.push_back({ "Camera Look & Zoom", "editor camera 3d scene viewport look sensitivity mouse rotation invert x y zoom wheel field of view fov", {
					FloatRow("Look sensitivity", [&cam]() -> float& { return cam.LookSensitivity; }, Cam::k_MinSensitivity, Cam::k_MaxSensitivity, .01f, "Mouse rotation speed."),
					BoolRow("Invert horizontal look", [&cam]() -> bool& { return cam.InvertLookX; }),
					BoolRow("Invert vertical look", [&cam]() -> bool& { return cam.InvertLookY; }),
					FloatRow("Zoom sensitivity", [&cam]() -> float& { return cam.ZoomSensitivity; }, Cam::k_MinSensitivity, Cam::k_MaxSensitivity, .01f,
						"How far each mouse-wheel step moves the camera."),
					FloatRow("Field of view", [&cam]() -> float& { return cam.FieldOfView; }, Cam::k_MinFieldOfView, Cam::k_MaxFieldOfView, .5f,
						"Vertical field of view of the 3D editor camera."),
				} });
			}
			return model;
		}

		bool IsInteractive(const Widget& w) {
			switch (w.Type) {
			case UIKind::Stack: case UIKind::Row: case UIKind::Column: case UIKind::Box: case UIKind::Text: case UIKind::Image:
			case UIKind::Spacer: case UIKind::Path: case UIKind::RichText: case UIKind::Scroll:
				return (w.Options & UI::PointerEvents) != 0;
			default:
				return true;
			}
		}

		class SettingsWindow;
		SettingsWindow* Find(Kind kind);

		class SettingsWindow {
		public:
			SettingsWindow(Kind kind, Appearance appearance) : m_Kind(kind), m_Appearance(std::move(appearance)),
				m_Search(k_SearchFirst), m_Nav(k_NavFirst), m_Grid(k_GridFirst) {}
			explicit SettingsWindow(AssetRequest request) : SettingsWindow(Kind::AssetPicker, {}) {
				m_Request = std::move(request);
				m_PickerTitle = std::string("Select ") + AssetTypeLabel(m_Request.Filter);
			}
			~SettingsWindow() { Close(); }
			bool IsPicker() const { return m_Kind == Kind::FontPicker || m_Kind == Kind::AssetPicker; }

			const char* Title() const {
				if (m_Kind == Kind::AssetPicker) return m_PickerTitle.c_str();
				if (m_Kind == Kind::FontPicker) return "Select Editor Font";
				if (m_Kind == Kind::Packages) return "Package Manager";
				return m_Kind == Kind::ProjectSettings ? "Project Settings" : "Editor Preferences";
			}
			bool IsOpen() const { return m_Document != nullptr; }
			UIWindow* NativeWindow() const { return m_Document ? UI::GetWindow(*m_Document) : nullptr; }

			bool Open(const Kit::Palette& palette, float scale) {
				if (m_Document) {
					if (UIWindow* window = NativeWindow()) window->Focus();
					return true;
				}
				if ((m_Kind == Kind::ProjectSettings || m_Kind == Kind::Packages) && !ProjectManager::GetCurrentProject()) return false;
				UI::WindowOptions options;
				options.Title = Title();
				const bool picker = IsPicker();
				options.Width = picker ? 440 : 940;
				options.Height = picker ? 470 : 660;
				options.MinWidth = picker ? 280 : 560;
				options.MinHeight = picker ? 200 : 380;
				options.CustomTitleBar = true;
				options.TitleBarHeight = k_TitleBarHeight;
				options.Background = palette.Background;
				m_Document = UI::OpenWindow(options);
				if (!m_Document) return false;
				if (picker) CollectAssets();
				else if (m_Kind == Kind::Packages) LoadPackages();
				else m_Model = m_Kind == Kind::ProjectSettings ? ProjectModel(*ProjectManager::GetCurrentProject(), m_PhysicsLayer) : PreferencesModel();
				m_Search.Height = 30;
				m_Search.FontSize = 14.5f;
				m_Search.Placeholder = picker ? "Search..." : m_Kind == Kind::Packages ? "Search packages..." : m_Kind == Kind::Preferences ? "Search preferences..." : "Search settings...";
				m_Search.TextChanged = [this](const std::string& text) { m_Filter = Lower(text); Refilter(); m_Dirty = true; };
				m_Nav.Width = 196;
				m_Nav.RowHeight = 30;
				m_Nav.IconSize = 20;
				m_Nav.FontSize = 14.5f;
				m_Nav.Chosen = [this](int i) { ChooseVisible(i); };
				m_Grid.RowHeight = 30;
				m_Grid.FontSize = 14.5f;
				m_Grid.LabelWidth = 210;
				m_Grid.HeaderHeight = 32;
				m_Grid.BoldHeaders = false;
				m_Grid.CaptureColors = Kit::PropertyGrid::CaptureWindowColors;
				m_Grid.PickRequested = [this](int s, int r) {
					const auto [si, ri] = m_RowMap[size_t(s)][size_t(r)];
					const auto& row = m_Model[size_t(m_Category)].Sections[size_t(si)].Rows[size_t(ri)];
					if (row.FontSlot) BrowseFont(*row.FontSlot);
					else if (row.Picker) SettingsWindows::Open(*row.Picker, m_Palette, m_Scale);
				};
				m_Grid.ReferenceMenu = [this](int s, int r, float x, float y) {
					const auto [si, ri] = m_RowMap[size_t(s)][size_t(r)];
					if (m_Model[size_t(m_Category)].Sections[size_t(si)].Rows[size_t(ri)].Picker != Kind::FontPicker) return;
					Kit::MenuItem reset("Restore Default Font", [] {
						Prefs::Get().EditorFontAssetId = Prefs::Defaults().EditorFontAssetId;
						Prefs::Changed();
					});
					reset.Glyph = Kit::Icons::Refresh;
					reset.Enabled = Prefs::Get().EditorFontAssetId != Prefs::Defaults().EditorFontAssetId;
					m_FontMenu.Items = { reset };
					m_FontMenu.Open(x, y);
				};
				m_Grid.ValueChanged = [this](int s, int r, int) { WriteRow(s, r); };
				m_Grid.ActionRequested = [this](int s, int r) {
					const auto [si, ri] = m_RowMap[size_t(s)][size_t(r)];
					const auto& row = m_Model[size_t(m_Category)].Sections[size_t(si)].Rows[size_t(ri)];
					if (row.Picker == Kind::AssetPicker) { BrowseImage(s, r); return; }
					if (!row.Action) return;
					row.Action();
					if (m_Kind == Kind::Packages) { LoadPackages(); Refilter(); }
					else if (m_Kind == Kind::ProjectSettings) {
						m_Model = ProjectModel(*ProjectManager::GetCurrentProject(), m_PhysicsLayer);
						Refilter();
						m_SaveIn = .35f;
						m_SavePending = true;
					}
					else RereadRows();
					m_Dirty = true;
				};
				m_Grid.SectionExpanded = [this](int s, bool expanded) {
					if (s >= 0 && s < int(m_Grid.Sections.size())) m_Collapsed[m_Grid.Sections[size_t(s)].Title] = !expanded;
				};
				for (Kit::Control* control : std::initializer_list<Kit::Control*>{ &m_Search, &m_Nav, &m_Grid, &m_FontMenu })
					control->Changed = [this] { m_Dirty = true; };
				ApplyStyle(palette, scale);
				Refilter();
				Build();
				// A native window has no layout until its first frame. Focus once the field has bounds.
				m_FocusSearch = picker;
				FNK_CORE_INFO_TAG("UIEditor", "Opened the {} window", Title());
				return true;
			}

			void Close() {
				if (!m_Document) return;
				SaveNow();
				UI::CloseWindow(*m_Document);
				m_Document = nullptr;
				m_Script.clear();
				FNK_CORE_INFO_TAG("UIEditor", "Closed the {} window", Title());
			}

			void ApplyStyle(const Kit::Palette& palette, float scale) {
				m_Palette = palette;
				if (m_Scale != scale) {
					for (auto& asset : m_Assets) asset.TriedImage = false;
					if (!IsPicker()) RebuildNavigation();
				}
				m_Scale = scale;
				m_Theme = palette.ToTheme();
				m_Document->SetTheme(m_Theme, palette.Popup, palette.Shadow);
				UI::SetScaling(*m_Document, { UI::ScaleMode::Display, scale });
				for (Kit::Control* control : std::initializer_list<Kit::Control*>{ &m_Search, &m_Nav, &m_Grid, &m_FontMenu }) control->Apply(palette);
				m_Grid.Background = palette.PanelFill();
				m_Grid.HeaderColor = palette.IsGlass() ? 0u : palette.Panel;
				m_Grid.PipetteIcon = EditorIcons::Get("pipette", 20);
				if (UIWindow* window = NativeWindow()) {
					const uint32_t c = palette.Background;
					window->SetClearColor(Color(float(c >> 24 & 255) / 255.f, float(c >> 16 & 255) / 255.f, float(c >> 8 & 255) / 255.f, 1.f));
				}
				m_Dirty = true;
			}

			void Update(float dt, const Kit::Palette& palette, float scale) {
				if (!m_Document) return;
				if (m_Kind == Kind::FontPicker && !SettingsWindows::IsOpen(Kind::Preferences)) { Close(); return; }
				UIWindow* window = NativeWindow();
				if (!window) { m_Document = nullptr; return; }
				if (window->TakeCloseRequest() || (m_Request.Valid && !m_Request.Valid())) { Close(); return; }
				if (palette.ToTheme() != m_Theme || palette.Background != m_Palette.Background || palette.Popup != m_Palette.Popup
					|| palette.Shadow != m_Palette.Shadow || palette.Glass != m_Palette.Glass || scale != m_Scale)
					ApplyStyle(palette, scale);
				if (m_FocusSearch && m_Document->SetFocus(m_Search.FieldKey())) m_FocusSearch = false;
				RunScript(*window);
				Kit::ReadEngineKeys(m_Keys, *m_Document);
				if (IsPicker()) {
					if (m_Keys.WasPressed(Kit::KeyCode::Escape)) { Close(); return; }
				} else if (m_FontMenu.IsOpen()) m_FontMenu.HandleKeys(*m_Document, m_Keys);
				else m_Nav.HandleKeys(*m_Document, m_Keys);
				std::array<UI::Event, 64> events;
				while (const size_t count = m_Document->Poll(events)) {
					for (size_t i = 0; i < count && m_Document; ++i) Dispatch(events[i]);
					if (!m_Document || count < events.size()) break;
				}
				if (!m_Document) return;
				for (Kit::Control* control : std::initializer_list<Kit::Control*>{ &m_Search, &m_Nav, &m_Grid, &m_FontMenu }) control->Update(*m_Document, dt);
				// Consume clicks against the list that was drawn, before refreshing its indices.
				if (IsPicker() && (m_AssetVersion != AssetRegistry::GetChangeVersion() || (m_Request.ChooseSlice && m_SliceEpoch != GetSpriteSliceEpoch()))) { CollectAssets(); Refilter(); m_Dirty = true; }
				if (m_HasPreviewRows) UpdateAssetPreviews();
				if (m_SaveIn > 0 && (m_SaveIn -= dt) <= 0) SaveNow();
				// Preferences changed elsewhere (the Edit menu) show here too.
				if (Preferences::Revision() != m_SeenRevision) {
					m_SeenRevision = Preferences::Revision();
					if (m_Kind == Kind::Preferences) RereadRows();
					m_Dirty = true;
				}
				if (m_Dirty) Build();
			}

			// ---- automation ----

			// Window pixels of a named part: "category:<Label>", "row:<Label>" (its editor), "close", "search".
			bool PartCenter(std::string_view part, float& x, float& y) {
				Key key = 0;
				if (part == "close") key = k_Close;
				else if (part == "search") key = m_Search.FieldKey();
				else if (IsPicker() && part == "builtins") key = k_BuiltIns;
				else if (IsPicker() && (part.starts_with("font:") || part.starts_with("asset:"))) {
					for (const int index : m_Visible)
						if (m_Assets[size_t(index)].Name == part.substr(part.find(':') + 1)) key = AssetRowKey(index);
				} else if (part.starts_with("category:")) {
					for (size_t i = 0; i < m_Nav.Items.size(); ++i) if (m_Nav.Items[i].Title == part.substr(9)) key = m_Nav.RowKey(int(i));
				} else if (part.starts_with("action:")) {
					for (size_t s = 0; s < m_Grid.Sections.size() && !key; ++s)
						for (size_t r = 0; r < m_Grid.Sections[s].Rows.size(); ++r)
							if (const auto& row = m_Grid.Sections[s].Rows[r]; !row.ActionLabel.empty()
								&& (row.ActionLabel == part.substr(7) || row.Name == part.substr(7))) key = m_Grid.ActionKey(int(s), int(r));
				} else if (part.starts_with("row:")) {
					for (size_t s = 0; s < m_Grid.Sections.size() && !key; ++s)
						for (size_t r = 0; r < m_Grid.Sections[s].Rows.size(); ++r)
							if (m_Grid.Sections[s].Rows[r].Name == part.substr(4)) {
								// A checkbox sits at the start of its row's editor; other editors fill it.
								const auto& row = m_Grid.Sections[s].Rows[r];
								if (row.Type == PropertyType::String) key = m_Grid.FieldKey(int(s), int(r));
								else key = row.Type == PropertyType::Bool || !row.ActionLabel.empty() ? m_Grid.RowKey(int(s), int(r)) + 5 : m_Grid.EditorKey(int(s), int(r));
								break;
							}
				}
				UI::Rect bounds;
				if (!key || !m_Document->GetBounds(key, bounds)) return false;
				const float scale = UI::GetScale(*m_Document);
				x = (bounds.X + bounds.Width * .5f) * scale;
				y = (bounds.Y + bounds.Height * .5f) * scale;
				return true;
			}

			// A click as the OS sends it to this window: move there, press, release, a frame apart.
			bool QueueClick(std::string_view part) {
				float x, y;
				if (!PartCenter(part, x, y)) return false;
				for (int phase = 0; phase < 3; ++phase) m_Script.push_back({ x, y, phase });
				return true;
			}

			std::string Describe() {
				std::string out;
				auto add = [&](const std::string& name) {
					float x, y;
					if (!PartCenter(name, x, y)) return;
					const Vec2Int size = NativeWindow() ? NativeWindow()->GetPixelSize() : Vec2Int{ 1, 1 };
					char line[200];
					std::snprintf(line, sizeof line, "part %s %.4f %.4f\n", name.c_str(), x / float(size.x), y / float(size.y));
					out += line;
				};
				add("close");
				add("search");
				if (IsPicker()) {
					add("builtins");
					for (int index : m_Visible) add((m_Kind == Kind::FontPicker ? "font:" : "asset:") + m_Assets[size_t(index)].Name);
				}
				for (const auto& item : m_Nav.Items) add("category:" + item.Title);
				for (const auto& section : m_Grid.Sections) for (const auto& row : section.Rows) {
					add("row:" + row.Name);
					if (!row.ActionLabel.empty()) add("action:" + (row.Type == PropertyType::String ? row.Name : row.ActionLabel));
				}
				return out;
			}

			std::string ValueOf(std::string_view label) {
				for (const auto& section : m_Grid.Sections)
					for (const auto& row : section.Rows) {
						if (row.Name != label) continue;
						if (row.Type == PropertyType::String || row.Type == PropertyType::Label || row.Type == PropertyType::Asset) return row.Text;
						char text[64];
						std::snprintf(text, sizeof text, "%g", row.Values[0]);
						return text;
					}
				return {};
			}

			// Sets a shown row as an edit in the window would.
			bool SetValue(std::string_view label, std::string_view value) {
				for (size_t s = 0; s < m_Grid.Sections.size(); ++s)
					for (size_t r = 0; r < m_Grid.Sections[s].Rows.size(); ++r) {
						Kit::Property& row = m_Grid.Sections[s].Rows[r];
						if (row.Name != label) continue;
						if (row.Type == PropertyType::Asset) {
							if (!row.PlainPicker) return false;
							const auto fonts = AssetRegistry::GetAssetsByKind(AssetKind::Font);
							auto found = std::find_if(fonts.begin(), fonts.end(), [&](const auto& font) {
								return Prefs::FontName(font.Id) == value || std::to_string(font.Id) == value;
							});
							if (found == fonts.end() && value != "None (Font)") return false;
							const auto [si, ri] = m_RowMap[s][r];
							const auto slot = m_Model[size_t(m_Category)].Sections[size_t(si)].Rows[size_t(ri)].FontSlot;
							if (slot) return SetProjectFont(*slot, found == fonts.end() ? 0 : found->Id);
							if (m_Kind != Kind::Preferences) return false;
							Prefs::Get().EditorFontAssetId = found == fonts.end() ? Prefs::Defaults().EditorFontAssetId : found->Id;
							Prefs::Changed();
							return true;
						}
						if (row.Type == PropertyType::String) row.Text = value;
						else if (row.Type == PropertyType::Enum) {
							int index = 0;
							for (size_t at = 0, end; at <= row.Choices.size(); at = end + 1, ++index) {
								end = row.Choices.find('\n', at);
								if (end == std::string::npos) end = row.Choices.size();
								if (std::string_view(row.Choices).substr(at, end - at) == value) { row.Values[0] = float(index); break; }
								if (end == row.Choices.size()) { row.Values[0] = float(std::atof(std::string(value).c_str())); break; }
							}
						}
						else row.Values[0] = value == "true" || value == "on" ? 1.f : value == "false" || value == "off" ? 0.f : float(std::atof(std::string(value).c_str()));
						WriteRow(int(s), int(r));
						return true;
					}
				return false;
			}

			// "save <name>", "load <name>", "delete <name>" (twice, as the button), "reset": the Layouts category's buttons.
			std::string LayoutCommand(std::string_view line) {
				const size_t space = line.find(' ');
				const std::string verb(line.substr(0, space)), name = space == std::string_view::npos ? std::string() : std::string(line.substr(space + 1));
				bool ok = false;
				if (verb == "save") ok = SaveLayoutPreset(name);
				else if (verb == "load") ok = LoadLayoutPreset(name);
				else if (verb == "delete") {
					ok = true;
					if (m_PendingDelete == name) ok = DeleteLayoutPreset(name);
					else { m_PendingDelete = name; m_Dirty = true; }
				}
				else if (verb == "reset" && m_Appearance.ResetLayout) { m_Appearance.ResetLayout(); Preferences::ActiveLayout().clear(); RefreshLayouts(); ok = true; }
				return ok ? "ok " + m_LayoutMessage : "failed " + m_LayoutMessage;
			}

			bool ChooseCategory(std::string_view label) {
				if (IsPicker()) return false;
				for (size_t i = 0; i < m_Visible.size(); ++i)
					if (m_Model[size_t(m_Visible[i])].Label == label) { ChooseVisible(int(i)); return true; }
				return false;
			}

			void SetSearch(std::string_view text) {
				if (!m_Document) return;
				m_Document->SetText(m_Search.FieldKey(), text);
				m_Search.SetText(text);
			}

			// What the OS hit test answers at a point given as window fractions: the title bar drags, the edges resize.
			std::string HitTest(float fx, float fy) const {
				UIWindow* window = NativeWindow();
				if (!window) return "no window";
				const Vec2Int size = window->GetPixelSize();
				static constexpr const char* k_Names[] = { "normal", "drag", "resize-top-left", "resize-top", "resize-top-right", "resize-right",
					"resize-bottom-right", "resize-bottom", "resize-bottom-left", "resize-left" };
				return k_Names[size_t(window->HitTestAt(fx * float(size.x), fy * float(size.y)))];
			}

			// Text as the OS sends what the keyboard typed into this window (for the focused field).
			bool Type(std::string_view text) {
				UIWindow* window = NativeWindow();
				if (!window) return false;
				// SDL keeps the pointer until the event is polled.
				static std::vector<std::unique_ptr<std::string>> s_Typed;
				if (s_Typed.size() > 16) s_Typed.erase(s_Typed.begin());
				s_Typed.push_back(std::make_unique<std::string>(text));
				SDL_Event event{};
				event.type = SDL_EVENT_TEXT_INPUT;
				event.text.windowID = SDL_GetWindowID(window->GetNativeWindow());
				event.text.text = s_Typed.back()->c_str();
				return SDL_PushEvent(&event);
			}

			std::string FocusedText() const {
				std::string_view text;
				const Key field = m_Document ? m_Document->FocusedField() : 0;
				if (!field || !m_Document->GetText(field, text)) return "(no focused field)";
				return std::string(text);
			}

			bool Capture(const std::string& path) {
				UIWindow* window = NativeWindow();
				if (!window) return false;
				window->RequestCapture(path);
				return true;
			}

		private:
			struct ScriptStep { float X, Y; int Phase; };

			void RunScript(UIWindow& window) {
				if (m_Script.empty()) return;
				const ScriptStep step = m_Script.front();
				m_Script.erase(m_Script.begin());
				// Pushed with this window's id, so they take the same route as the OS's events.
				SDL_Window* sdl = window.GetNativeWindow();
				const float density = std::max(SDL_GetWindowPixelDensity(sdl), 1e-3f);
				SDL_Event event{};
				if (step.Phase == 0) {
					event.type = SDL_EVENT_MOUSE_MOTION;
					event.motion.windowID = SDL_GetWindowID(sdl);
					event.motion.x = step.X / density;
					event.motion.y = step.Y / density;
				} else {
					event.type = step.Phase == 1 ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
					event.button.windowID = SDL_GetWindowID(sdl);
					event.button.button = SDL_BUTTON_LEFT;
					event.button.down = step.Phase == 1;
					event.button.clicks = 1;
					event.button.x = step.X / density;
					event.button.y = step.Y / density;
				}
				SDL_PushEvent(&event);
			}

			void Dispatch(const UI::Event& e) {
				if (e.Id == k_Close) {
					if (e.Type == UI::EventType::Click) Close();
					return;
				}
				if (IsPicker() && e.Type == UI::EventType::Submitted && e.Id == m_Search.FieldKey() && m_Visible.size() == 1) {
					SelectAsset(size_t(m_Visible.front()));
					return;
				}
				if (m_Search.HandleEvent(*m_Document, e)) return;
				if (IsPicker()) {
					if (e.Type == UI::EventType::Click && e.Id == k_BuiltIns) {
						m_ShowBuiltIns = !m_ShowBuiltIns;
						Refilter();
						m_Dirty = true;
					} else if (e.Type == UI::EventType::Click && e.Id >= k_AssetFirst) {
						SelectAsset(size_t((e.Id - k_AssetFirst) / k_AssetStride));
					}
					return;
				}
				if (m_FontMenu.HandleEvent(*m_Document, e) || m_Nav.HandleEvent(*m_Document, e)) return;
				if (e.Id >= k_LayoutFirst && e.Id < k_LayoutFirst + 8192) { HandleLayoutEvent(e); return; }
				m_Grid.HandleEvent(*m_Document, e);
			}

			void PackageStatus(std::string message, bool error = false) {
				m_PackageError = error;
				m_PackageStatus = std::move(message);
				if (error) FNK_CORE_ERROR_TAG("UIEditor", "{}", m_PackageStatus);
				else FNK_CORE_INFO_TAG("UIEditor", "{}", m_PackageStatus);
			}

			bool CanChangePackages() {
				if (!Application::GetIsPlaying() && !BuildWindows::IsBuilding()) return true;
				PackageStatus("Stop Play and finish the active build before changing packages.", true);
				return false;
			}

			void ChangePackage(FunkeProject& project, const std::string& name, bool remove) {
				if (!CanChangePackages()) return;
				using Installer = FunkePackageInstaller;
				Installer::InstallResult result;
				if (remove) {
					result = Installer::CheckCanUninstall(project, name);
					if (result.Success) result = Installer::UninstallFromProject(project, name);
				} else result = Installer::InstallToProject(project, name);
				if (!result.Success) { PackageStatus(result.Message, true); return; }
				if (!Installer::UpdateLock(project)) {
					PackageStatus(result.Message + ". Could not update the package lock file.", true);
					return;
				}
				PackageStatus(result.Message + ". Reload the app to apply changes.");
			}

			void InstallFromFolder(FunkeProject& project, bool platform) {
				if (!CanChangePackages()) return;
				namespace fs = std::filesystem;
				const auto picked = Platform::PickFolder({}, "Choose the folder containing funke-package.lua");
				if (!picked) return;
				const auto root = platform ? PlatformPackages::GetUserInstallRoot() : Path::FromUtf8(project.PackagesDirectory);
				std::error_code ec;
				const auto source = fs::canonical(*picked, ec);
				if (ec || root.empty()) { PackageStatus("The package folder is unavailable.", true); return; }
				const auto base = fs::weakly_canonical(root, ec);
				if (ec || BuildOutputSafety::IsSameOrDescendant(base, source)) {
					PackageStatus("Choose a package outside the installation directory's parents.", true);
					return;
				}
				if (!platform) {
					const auto installed = FunkePackageInstaller::InstallFromLocal(Path::ToUtf8(source), project.PackagesDirectory);
					if (!installed.Success) { PackageStatus(installed.Message, true); return; }
					ChangePackage(project, installed.PackageName, false);
					return;
				}
				const auto manifest = PlatformPackages::ReadManifest(source);
				if (!manifest || !BuildOutputSafety::IsSafePathSegment(manifest->Name)) {
					PackageStatus("Choose a valid platform or build component package.", true);
					return;
				}
				const auto target = base / Path::FromUtf8(manifest->Name);
				fs::create_directories(base, ec);
				if (ec || !fs::create_directory(target, ec)) {
					PackageStatus(ec ? ec.message() : "This platform package is already installed.", true);
					return;
				}
				fs::copy(source, target, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
				if (ec || !PlatformPackages::ReadManifest(target)) {
					const auto message = ec ? ec.message() : "The copied manifest is invalid.";
					// Only the new directory created by this installation belongs to us.
					fs::remove_all(target, ec);
					PackageStatus("Installation failed. " + message, true);
					return;
				}
				PackageStatus("Installed " + manifest->Name + " " + manifest->Version);
			}

			void LoadPackages() {
				auto& project = *ProjectManager::GetCurrentProject();
				const auto manifests = FunkePackageInstaller::EnumerateAll(project.RootDirectory);
				const auto resolution = FunkePackageInstaller::ResolveProject(project, manifests);
				m_Model.clear();
				auto action = [](std::string name, std::string detail, std::string button, std::function<void()> run,
					std::string tip = {}) {
					SettingRow row{ std::move(name), std::move(tip), PropertyType::Label };
					row.Read = [detail, button](Kit::Property& p) {
						p.Text = detail;
						p.ActionLabel = button;
					};
					row.Action = std::move(run);
					return row;
				};
				SettingCategory packages{ "Packages", "Manage this project's packages. Hover a package for its description.", "nav_packages", Kit::Icons::Cube };
				packages.Sections.push_back({ "Package sources", "disk folder refresh", {
					TextRow("Git URL", [this]() -> std::string& { return m_Repository; }, "HTTPS or SSH repository containing a Funke package"),
					action("Remote package", "From Git", "Install...", [this, &project] {
						if (!CanChangePackages()) return;
						auto installed = FunkePackageInstaller::InstallFromGitHub(m_Repository, project.PackagesDirectory);
						if (!installed.Success) { PackageStatus(installed.Message, true); return; }
						ChangePackage(project, installed.PackageName, false);
					}),
					action("Local package", "From a folder", "Install...", [this, &project] { InstallFromFolder(project, false); }),
					action("Catalog", std::to_string(manifests.size()) + " packages", "Refresh", [this] { PackageStatus("Refreshed packages."); })
				} });
				SettingSection installed{ "Installed", "project active" }, available{ "Available", "install engine" };
				for (const auto& manifest : manifests) {
					const auto& name = manifest.Name;
					const bool direct = std::ranges::find(project.Packages, name) != project.Packages.end();
					const bool dependency = std::ranges::find(resolution.AutoIncluded, name) != resolution.AutoIncluded.end();
					const bool present = direct || dependency;
					std::string detail = manifest.Version;
					if (resolution.IsBlocked(name)) detail += "  (blocked)";
					else if (dependency) detail += "  (dependency)";
					else if (!manifest.IsEngine) detail += "  (local)";
					(present ? installed : available).Rows.push_back(action(name, detail, direct ? "Remove" : dependency ? "" : "Install",
						[this, &project, name, direct] { ChangePackage(project, name, direct); }, manifest.Description));
				}
				for (const auto& name : project.Packages) {
					if (std::ranges::none_of(manifests, [&](const auto& m) { return m.Name == name; }))
						installed.Rows.push_back(action(name, "Missing", "Remove", [this, &project, name] { ChangePackage(project, name, true); }));
				}
				for (const auto& issue : resolution.Issues)
					installed.Rows.push_back(action(issue.Package, issue.Message, {}, {}, issue.Message));
				packages.Sections.push_back(std::move(installed));
				packages.Sections.push_back(std::move(available));
				m_Model.push_back(std::move(packages));

				SettingCategory modules{ "Engine Modules", "Modules take effect after reloading the editor.", "nav_processor", Glyphs::Processor };
				SettingSection builtIn{ "Built into the engine", "module scripting physics" };
				for (const auto module : k_AllEngineModules) {
					const std::string id(EngineModules::GetId(module));
					const bool enabled = project.HasModule(id);
					builtIn.Rows.push_back(action(id, enabled ? "Enabled" : "Disabled", enabled ? "Disable" : "Enable",
						[this, &project, id, enabled] {
							if (!CanChangePackages()) return;
							const auto result = enabled ? FunkePackageInstaller::DisableModule(project, id)
								: FunkePackageInstaller::EnableModule(project, id);
							PackageStatus(result.Message, !result.Success);
						}, std::string(EngineModules::GetDescription(module))));
				}
				modules.Sections.push_back(std::move(builtIn));
				m_Model.push_back(std::move(modules));

				SettingCategory platforms{ "Platforms", "Install export targets and inspect the builders available on this computer.", "nav_display", Glyphs::Monitor };
				SettingSection targets{ "Build support", "platforms builders" };
				targets.Rows.push_back(action("Platform package", "From a folder", "Install...", [this, &project] { InstallFromFolder(project, true); }));
				for (const auto& package : PlatformPackages::Discover(!BuildWindows::IsBuilding())) {
					const auto info = package.Version + (package.SupportsHost(PlatformPackages::CurrentHostName()) ? "" : "  (other host)");
					targets.Rows.push_back(action(package.Name, info, "Show Folder", [dir = package.Directory] { Platform::OpenPath(dir); }, package.Description));
					const auto root = PlatformPackages::GetUserInstallRoot();
					if (root.empty() || !BuildOutputSafety::IsSafePathSegment(package.Name) || package.Directory != root / Path::FromUtf8(package.Name)) continue;
					const bool confirm = m_ConfirmPlatform == package.Name;
					targets.Rows.push_back(action(package.Name, "User installation", confirm ? "Confirm removal" : "Remove...", [this, package, confirm] {
						if (!CanChangePackages()) return;
						if (!confirm) {
							m_ConfirmPlatform = package.Name;
							PackageStatus("Removing " + package.Name + " deletes its installed files. Confirm or cancel.");
							return;
						}
						namespace fs = std::filesystem;
						m_ConfirmPlatform.clear();
						std::error_code ec;
						const auto user = PlatformPackages::GetUserInstallRoot();
						const auto base = fs::canonical(user, ec);
						if (user.empty() || ec) { PackageStatus("Installation folder is unavailable.", true); return; }
						const auto target = fs::canonical(package.Directory, ec);
						if (ec || target != base / Path::FromUtf8(package.Name)) { PackageStatus("Installation path changed.", true); return; }
						auto manifest = PlatformPackages::ReadManifest(target);
						if (!manifest || manifest->Name != package.Name) { PackageStatus("Platform manifest changed.", true); return; }
						fs::remove_all(target, ec);
						PackageStatus(ec ? ec.message() : "Removed " + package.Name, bool(ec));
					}));
					if (confirm) targets.Rows.push_back(action("Keep installed", package.Name, "Cancel", [this] {
						m_ConfirmPlatform.clear();
						PackageStatus("Removal cancelled.");
					}));
				}
				platforms.Sections.push_back(std::move(targets));
				m_Model.push_back(std::move(platforms));
			}

			// Every shown row read again from its setting.
			void RereadRows() {
				if (m_Category < 0 || m_Category >= int(m_Model.size())) return;
				const SettingCategory& c = m_Model[size_t(m_Category)];
				for (size_t s = 0; s < m_RowMap.size() && s < m_Grid.Sections.size(); ++s)
					for (size_t r = 0; r < m_RowMap[s].size() && r < m_Grid.Sections[s].Rows.size(); ++r) {
						const auto [si, ri] = m_RowMap[s][r];
						const SettingRow& row = c.Sections[size_t(si)].Rows[size_t(ri)];
						if (row.Read) row.Read(m_Grid.Sections[s].Rows[r]);
					}
			}

			bool LayoutsShown() const {
				return m_Kind == Kind::Preferences && m_Category >= 0 && m_Category < int(m_Model.size()) && m_Model[size_t(m_Category)].Label == "Layouts"
					&& !m_Visible.empty();
			}

			// A button of the preset list: a text on a field-colored or accent pill.
			void AddLayoutButton(Key id, Key parent, std::string_view text, bool primary, std::string_view tooltip = {}) {
				const Kit::Palette& p = m_Palette;
				Widget button{ .Id = id, .Parent = parent, .Type = UIKind::Button };
				// Sized from the text: padding would also take the height the label needs.
				button.Width = std::max(72.f, float(text.size()) * m_Grid.FontSize * .52f + 26);
				button.Height = m_Grid.RowHeight - 2;
				button.Padding = 0;
				button.AlignY = .5f;
				button.Radius = p.IsPill() ? (m_Grid.RowHeight - 2) * .5f : 4.f;
				button.BorderWidth = -1;
				button.Background = primary ? p.Accent : p.Surface;
				Kit::AddTip(m_Tree, button, {}, tooltip, text);
				Widget label{ .Id = id + 1, .Parent = id, .Type = UIKind::Text };
				label.Width = -1;
				label.AlignX = label.AlignY = .5f;
				label.FontSize = m_Grid.FontSize;
				label.Foreground = primary ? 0xffffffffu : p.Text;
				label.Options = UI::ExcludeSemantics;
				m_Tree.Add(label, text);
			}

			void ReadLayoutPreviews() {
				m_Layouts = Preferences::ListLayouts();
				m_Previews.clear();
				for (size_t i = 0; i < m_Layouts.size() && i < 500; ++i)
					m_Previews.push_back(Kit::DockSpace::PreviewLayout(Preferences::ReadLayout(m_Layouts[i])));
			}

			void BuildPreview(WidgetTree& tree, Key row, size_t index) {
				const auto& p = m_Palette;
				const Key frame = row + 6;
				Widget box{ .Id = frame, .Parent = row, .Type = UIKind::Stack };
				box.Width = 148;
				box.Height = 88;
				box.Background = p.Background;
				box.Radius = 4;
				box.Options = UI::ExcludeSemantics;
				tree.Add(box, {}, {}, "Docked panels in this saved layout");
				if (m_Previews[index].empty()) {
					Widget label{ .Id = row + 7, .Parent = frame, .Type = UIKind::Text };
					label.FontSize = 12;
					label.Foreground = p.MutedText;
					tree.Add(label, "Preview unavailable");
					return;
				}
				Key id = k_LayoutFirst + 8192 + Key(index) * 1024;
				for (const auto& pane : m_Previews[index]) {
					const auto& b = pane.Bounds;
					if (b.Width * 136 <= 3 || b.Height * 76 <= 3 || id >= k_LayoutFirst + 8192 + (index + 1) * 1024) continue;
					const bool view = pane.Active == "EditorView" || pane.Active == "GameView";
					Widget part{ .Id = id++, .Parent = frame, .Type = UIKind::Box };
					part.X = 7.5f + b.X * 136;
					part.Y = 7.5f + b.Y * 76;
					part.Width = b.Width * 136 - 3;
					part.Height = b.Height * 76 - 3;
					part.Background = view ? Kit::Fade(p.Accent, 0x85) : Kit::Fade(p.MutedText, 0x50);
					part.Radius = 2;
					tree.Add(part);
					if (part.Width < 12 || part.Height < 8) continue;
					Widget tab{ .Id = id++, .Parent = part.Id, .Type = UIKind::Box };
					tab.X = tab.Y = 3;
					tab.Width = part.Width * .35f;
					tab.Height = 2;
					tab.Background = Kit::Fade(p.Text, 0x80);
					tree.Add(tab);
				}
			}

			// Below the Layout Presets section: save the current layout under a name, then a row per preset to load or
			// delete it, and the default layout.
			void BuildLayouts(WidgetTree& tree, Key parent) {
				const Kit::Palette& p = m_Palette;
				const float h = m_Grid.RowHeight;
				Widget column{ .Id = k_LayoutFirst, .Parent = parent, .Type = UIKind::Column };
				column.Height = -1;
				column.Padding = 8;
				column.Gap = 6;
				tree.Add(column);
				Widget save{ .Id = k_LayoutFirst + 1, .Parent = k_LayoutFirst, .Type = UIKind::Row };
				save.Height = h;
				save.Gap = 8;
				save.AlignY = .5f;
				tree.Add(save);
				Widget name{ .Id = k_LayoutFirst + 2, .Parent = k_LayoutFirst + 1, .Type = UIKind::TextField };
				name.Height = h - 2;
				name.FontSize = m_Grid.FontSize;
				name.Padding = 10;
				name.Radius = p.IsPill() ? (h - 2) * .5f : 3.f;
				name.Background = p.Surface;
				name.Foreground = p.Text;
				name.BorderWidth = -1;
				name.MaxLength = 64;
				tree.Add(name, m_LayoutName, "Preset name");
				AddLayoutButton(k_LayoutFirst + 3, k_LayoutFirst + 1, "Save current layout", true, "Saves the panels' current arrangement under this name");
				if (!m_LayoutMessage.empty()) {
					Widget message{ .Id = k_LayoutFirst + 5, .Parent = k_LayoutFirst, .Type = UIKind::Text };
					message.Height = -1;
					message.FontSize = m_Grid.FontSize - 1;
					message.Overflow = UI::TextOverflow::Wrap;
					message.Align = UI::TextAlign::Left;
					message.Foreground = m_LayoutError ? 0xe5534bffu : p.MutedText;
					tree.Add(message, m_LayoutMessage);
				}
				if (m_Layouts.empty()) {
					Widget none{ .Id = k_LayoutFirst + 6, .Parent = k_LayoutFirst, .Type = UIKind::Text };
					none.Height = -1;
					none.FontSize = m_Grid.FontSize;
					none.Align = UI::TextAlign::Left;
					none.Foreground = p.MutedText;
					tree.Add(none, "No saved layouts yet. Save the current layout to create a preset.");
				}
				const std::string& active = Preferences::ActiveLayout();
				for (size_t i = 0; i < m_Layouts.size() && i < 500; ++i) {
					const Key row = k_LayoutFirst + 100 + Key(i) * 8;
					Widget line{ .Id = row, .Parent = k_LayoutFirst, .Type = UIKind::Row };
					line.Height = 100;
					line.Gap = 8;
					line.Padding = 6;
					line.AlignY = .5f;
					line.Radius = 4;
					line.Background = m_Layouts[i] == active ? Kit::Fade(p.Accent, 0x30) : p.Surface;
					tree.Add(line);
					BuildPreview(tree, row, i);
					Widget title{ .Id = row + 1, .Parent = row, .Type = UIKind::Text };
					title.AlignY = .5f;
					title.FontSize = m_Grid.FontSize;
					title.Overflow = UI::TextOverflow::Ellipsis;
					title.Align = UI::TextAlign::Left;
					title.Foreground = p.Text;
					title.Padding = 8;
					tree.Add(title, m_Layouts[i]);
					AddLayoutButton(row + 2, row, m_Layouts[i] == active ? "Active" : "Load", m_Layouts[i] == active,
						m_Layouts[i] == active ? "Last saved or loaded preset. Click to restore its saved arrangement." : "Load this layout.");
					AddLayoutButton(row + 4, row, m_PendingDelete == m_Layouts[i] ? "Delete?" : "Delete", false,
						m_PendingDelete == m_Layouts[i] ? "Click again to delete this preset; it cannot be undone." : "Delete preset");
				}
				Widget reset{ .Id = k_LayoutFirst + 8, .Parent = k_LayoutFirst, .Type = UIKind::Row };
				reset.Height = h;
				reset.Gap = 8;
				reset.AlignY = .5f;
				tree.Add(reset);
				AddLayoutButton(k_LayoutFirst + 9, k_LayoutFirst + 8, "Reset to default layout", false, "Restore the default editor layout. Saved presets are kept.");
			}

			void SetLayoutMessage(std::string text, bool error = false) { m_LayoutMessage = std::move(text); m_LayoutError = error; m_Dirty = true; }

			void RefreshLayouts() {
				ReadLayoutPreviews();
				if (!m_PendingDelete.empty() && std::find(m_Layouts.begin(), m_Layouts.end(), m_PendingDelete) == m_Layouts.end()) m_PendingDelete.clear();
				RereadRows();
				m_Dirty = true;
			}

			bool SaveLayoutPreset(const std::string& name) {
				if (!Preferences::IsValidLayoutName(name)) {
					SetLayoutMessage("Invalid name (no / \\ : * ? \" < > |, no trailing dot or space, at most 64 characters).", true);
					return false;
				}
				if (!m_Appearance.GetLayout || !Preferences::SaveLayout(name, m_Appearance.GetLayout())) {
					SetLayoutMessage("Could not save layout preset. Check the storage folder and try again.", true);
					return false;
				}
				m_LayoutName.clear();
				if (m_Document) m_Document->SetText(k_LayoutFirst + 2, {});
				SetLayoutMessage("Saved \"" + name + "\".");
				RefreshLayouts();
				if (m_Appearance.LayoutsChanged) m_Appearance.LayoutsChanged();
				return true;
			}

			bool LoadLayoutPreset(const std::string& name) {
				const std::string text = Preferences::ReadLayout(name);
				if (text.empty() || !m_Appearance.SetLayout || !m_Appearance.SetLayout(text)) {
					SetLayoutMessage("Could not load layout preset.", true);
					return false;
				}
				Preferences::ActiveLayout() = name;
				SetLayoutMessage("Loaded \"" + name + "\".");
				RefreshLayouts();
				return true;
			}

			bool DeleteLayoutPreset(const std::string& name) {
				m_PendingDelete.clear();
				if (!Preferences::DeleteLayout(name)) { SetLayoutMessage("Could not delete layout preset.", true); return false; }
				SetLayoutMessage("Deleted \"" + name + "\".");
				RefreshLayouts();
				if (m_Appearance.LayoutsChanged) m_Appearance.LayoutsChanged();
				return true;
			}

			void HandleLayoutEvent(const UI::Event& e) {
				const Key k = e.Id - k_LayoutFirst;
				if (k == 2) {
					std::string_view text;
					if (e.Type == UI::EventType::Edited && m_Document->GetText(e.Id, text)) m_LayoutName = std::string(text);
					else if (e.Type == UI::EventType::Submitted) SaveLayoutPreset(m_LayoutName);
					return;
				}
				if (e.Type != UI::EventType::Click) return;
				if (k == 3) { SaveLayoutPreset(m_LayoutName); return; }
				if (k == 9) {
					if (m_Appearance.ResetLayout) m_Appearance.ResetLayout();
					Preferences::ActiveLayout().clear();
					SetLayoutMessage("Default layout restored.");
					RefreshLayouts();
					return;
				}
				if (k < 100) return;
				const size_t index = size_t((k - 100) / 8), part = size_t((k - 100) % 8);
				if (index >= m_Layouts.size()) return;
				const std::string name = m_Layouts[index];
				if (part == 2) LoadLayoutPreset(name);
				else if (part == 4) {
					if (m_PendingDelete == name) DeleteLayoutPreset(name);
					else { m_PendingDelete = name; m_Dirty = true; }
				}
			}

			bool RowMatches(const SettingCategory& c, const SettingSection& s, const SettingRow& r) const {
				return m_Filter.empty() || Contains(c.Label, m_Filter) || Contains(s.Title, m_Filter) || Contains(s.Keywords, m_Filter) || Contains(r.Label, m_Filter);
			}
			bool SectionMatches(const SettingCategory& c, const SettingSection& s) const {
				return std::any_of(s.Rows.begin(), s.Rows.end(), [&](const SettingRow& r) { return RowMatches(c, s, r); });
			}

			// Shared by the editor font preference and typed asset references.
			struct AssetEntry {
				uint64_t Id;
				std::string Name, Path;
				bool BuiltIn;
				AssetKind Type = AssetKind::Unknown;
				float Top = 0;
				uint64_t Preview = 0;
				bool TriedImage = false;
				std::string DisplayPath;
				SpriteSlice Slice;

				bool HasPreviewSlot() const {
					return Type == AssetKind::Texture || Type == AssetKind::Prefab || Type == AssetKind::Material || Type == AssetKind::Mesh;
				}
				float Height() const { return HasPreviewSlot() ? k_PreviewHeight : 27.f; }
			};

			void UpdateAssetPreviews() {
				UI::ScrollMetrics scroll;
				if (m_Visible.empty() || !m_Document->GetScroll(k_AssetList, scroll)) return;
				m_Prefabs.Update();
				m_Models.Update();
				// Find the first intersecting row even in a mixed list with compact entries.
				auto it = std::lower_bound(m_Visible.begin(), m_Visible.end(), scroll.Offset, [this](int index, float offset) {
					const auto& asset = m_Assets[size_t(index)];
					return asset.Top + asset.Height() < offset;
				});
				const size_t first = size_t(it - m_Visible.begin());
				int imageBudget = 2;
				for (; it != m_Visible.end(); ++it) {
					auto& asset = m_Assets[size_t(*it)];
					if (asset.Top >= scroll.Offset + scroll.Viewport) break;
					if (!asset.HasPreviewSlot()) continue;
					uint64_t texture;
					if (asset.Type == AssetKind::Texture) {
						if (asset.TriedImage || !imageBudget) continue;
						--imageBudget;
						asset.TriedImage = true;
						texture = asset.Slice.Name.empty() ? EditorIcons::Thumbnail(Path::FromUtf8(asset.Path), k_PreviewSize)
							: EditorIcons::SliceThumbnail(asset.Path, asset.Slice, k_PreviewSize);
					} else if (asset.Type == AssetKind::Prefab) texture = m_Prefabs.GetThumbnail(asset.Path);
					else texture = m_Models.GetThumbnail(asset.Path);
					if (texture != asset.Preview) {
						asset.Preview = texture;
						m_Dirty = true;
					}
				}
				const size_t end = size_t(it - m_Visible.begin());
				if (first != m_FirstAsset || end != m_EndAsset) {
					m_FirstAsset = first;
					m_EndAsset = end;
					m_Dirty = true;
				}
			}

			void CollectAssets() {
				if (m_HasPreviewRows) {
					m_Prefabs.MarkAllStale();
					if (m_Request.Filter != AssetKind::Texture) m_Models.MarkAllStale();
				}
				m_Assets.clear();
				const bool editorFont = m_Kind == Kind::FontPicker;
				const AssetKind kind = editorFont ? AssetKind::Font : m_Request.Filter;
				m_Assets.push_back({ 0, std::string("None (") + AssetTypeLabel(kind) + ")",
					editorFont ? "Restore the default editor font" : "Clear reference", false });
				if (editorFont) {
					const uint64_t fallback = Prefs::Defaults().EditorFontAssetId;
					if (AssetRegistry::PeekKind(fallback) != AssetKind::Font)
						m_Assets.push_back({ fallback, Prefs::FontName(fallback), {}, true });
				}
				for (const auto& record : AssetRegistry::GetAssetsByKind(kind)) {
					if (!record.Id) continue;
					const auto name = editorFont ? Prefs::FontName(record.Id) : Path::ToUtf8(Path::FromUtf8(record.Path).filename());
					m_Assets.push_back({ record.Id, name, record.Path, AssetRegistry::IsBuiltIn(record.Id), record.Kind });
					if (m_Request.ChooseSlice && record.Kind == AssetKind::Texture) {
						for (const auto& slice : AssetRegistry::ReadTextureMeta(record.Path).Sprites) {
							auto& item = m_Assets.emplace_back(AssetEntry{ record.Id, name + " > " + slice.Name, record.Path,
								AssetRegistry::IsBuiltIn(record.Id), record.Kind });
							item.Slice = slice;
						}
					}
				}
				m_HasPreviewRows = std::any_of(m_Assets.begin(), m_Assets.end(), [](const AssetEntry& asset) { return asset.HasPreviewSlot(); });
				m_SliceEpoch = GetSpriteSliceEpoch();
				m_AssetVersion = AssetRegistry::GetChangeVersion();
			}

			void SelectAsset(size_t index) {
				if (index >= m_Assets.size()) return;
				const uint64_t picked = m_Assets[index].Id;
				if (m_Kind == Kind::AssetPicker) {
					if (picked && (!AssetRegistry::Exists(picked) || (m_Request.Filter != AssetKind::Unknown
						&& AssetRegistry::GetKind(picked) != m_Request.Filter))) return;
					if (!m_Request.Valid || m_Request.Valid()) {
						if (m_Request.ChooseSlice) m_Request.ChooseSlice(picked, m_Assets[index].Slice.Name);
						else if (m_Request.Choose) m_Request.Choose(picked);
					}
					Close();
					return;
				}
				const uint64_t id = picked ? picked : Prefs::Defaults().EditorFontAssetId;
				if (Prefs::Get().EditorFontAssetId != id) {
					Prefs::Get().EditorFontAssetId = id;
					Prefs::Changed();
				}
				Close();
			}

			void RebuildNavigation() {
				m_Nav.Items.clear();
				for (int index : m_Visible) {
					const auto& c = m_Model[size_t(index)];
					m_Nav.Items.push_back({ c.Label, c.Description, EditorIcons::Get(c.IconName, m_Nav.IconSize, c.Fallback) });
				}
			}

			void Refilter() {
				if (IsPicker()) {
					m_Visible.clear();
					float top = 0;
					for (size_t i = 0; i < m_Assets.size(); ++i) {
						auto& asset = m_Assets[i];
						if (asset.BuiltIn && !m_ShowBuiltIns) continue;
						if (!Contains(asset.Name, m_Filter) && !(asset.Id && Contains(asset.Path, m_Filter))) continue;
						asset.Top = top;
						top += asset.Height() + k_AssetGap;
						m_Visible.push_back(int(i));
					}
					m_FirstAsset = 0;
					// Before the first layout there are no scroll metrics. Seed the first screen with file icons.
					m_EndAsset = m_HasPreviewRows ? std::min<size_t>(m_Visible.size(), 16) : m_Visible.size();
					m_Document->SetScroll(k_AssetList, 0);
					return;
				}
				const int chosen = m_Visible.empty() ? m_Category : m_Visible[size_t(std::clamp(m_Nav.Selected, 0, int(m_Visible.size()) - 1))];
				m_Visible.clear();
				for (size_t i = 0; i < m_Model.size(); ++i) {
					const SettingCategory& c = m_Model[i];
					if (!std::any_of(c.Sections.begin(), c.Sections.end(), [&](const SettingSection& s) { return SectionMatches(c, s); })) continue;
					m_Visible.push_back(int(i));
				}
				RebuildNavigation();
				auto it = std::find(m_Visible.begin(), m_Visible.end(), chosen);
				m_Category = it != m_Visible.end() ? chosen : m_Visible.empty() ? 0 : m_Visible.front();
				m_Nav.Select(it != m_Visible.end() ? int(it - m_Visible.begin()) : 0);
				FillGrid();
			}

			void ChooseVisible(int index) {
				if (index < 0 || index >= int(m_Visible.size())) return;
				m_Nav.Select(index);
				m_Category = m_Visible[size_t(index)];
				FillGrid();
				if (m_Document) m_Document->SetScroll(m_Grid.First(), 0);
				m_Dirty = true;
			}

			// The chosen category's matching sections and rows as property rows, read from the settings.
			void FillGrid() {
				m_Grid.Sections.clear();
				m_RowMap.clear();
				m_Grid.Footer = nullptr;
				if (LayoutsShown()) {
					ReadLayoutPreviews();
					m_Grid.Footer = [this](WidgetTree& tree, Key parent) { BuildLayouts(tree, parent); };
				}
				if (m_Visible.empty() || m_Category < 0 || m_Category >= int(m_Model.size())) return;
				const SettingCategory& c = m_Model[size_t(m_Category)];
				for (size_t si = 0; si < c.Sections.size(); ++si) {
					const SettingSection& section = c.Sections[si];
					if (!SectionMatches(c, section)) continue;
					Kit::PropertySection& out = m_Grid.Sections.emplace_back();
					out.Title = section.Title;
					out.Menu = false;
					out.Expanded = !m_Collapsed[section.Title];
					std::vector<std::pair<int, int>>& map = m_RowMap.emplace_back();
					for (size_t ri = 0; ri < section.Rows.size(); ++ri) {
						const SettingRow& row = section.Rows[ri];
						if (!RowMatches(c, section, row) && !Contains(section.Title, m_Filter) && !Contains(section.Keywords, m_Filter)) continue;
						Kit::Property& p = out.Rows.emplace_back();
						p.Name = row.Label;
						p.Tooltip = row.Tooltip;
						p.Type = row.Type;
						p.Choices = row.Choices;
						p.Min = row.Min;
						p.Max = row.Max;
						p.Step = row.Step;
						p.ReadOnly = !row.Write && !row.Picker;
						if (row.Read) row.Read(p);
						map.emplace_back(int(si), int(ri));
					}
				}
			}

			bool SetProjectFont(size_t slot, uint64_t id) {
				auto* project = ProjectManager::GetCurrentProject();
				if (!project) return false;
				auto& fonts = project->FontFallbackAssets;
				if (!slot) project->DefaultFontAssetId = id ? id : k_DefaultFontAssetId;
				else {
					const auto existing = std::find(fonts.begin(), fonts.end(), id);
					if (slot > fonts.size()) {
						if (slot != fonts.size() + 1 || !id || fonts.size() >= 16 || existing != fonts.end()) return false;
						fonts.push_back(id);
					} else if (!id) fonts.erase(fonts.begin() + (slot - 1));
					else if (existing != fonts.end()) std::swap(*existing, fonts[slot - 1]);
					else fonts[slot - 1] = id;
					FontManager::SetFallbackFonts(fonts);
				}
				m_Model = ProjectModel(*project, m_PhysicsLayer);
				Refilter();
				m_SaveIn = .35f;
				m_SavePending = m_Dirty = true;
				return true;
			}

			void BrowseFont(size_t slot) {
				const auto* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				AssetRequest request;
				request.Filter = AssetKind::Font;
				request.Current = ProjectFont(*project, slot);
				request.Valid = [this, project, slot, current = request.Current] {
					return Find(Kind::ProjectSettings) == this && ProjectManager::GetCurrentProject() == project
						&& ProjectFont(*project, slot) == current;
				};
				request.Choose = [this, slot](uint64_t id) { SetProjectFont(slot, id); };
				OpenAssetPicker(std::move(request));
			}

			void BrowseImage(int s, int r) {
				const auto& field = m_Grid.Sections[size_t(s)].Rows[size_t(r)];
				const auto* project = ProjectManager::GetCurrentProject();
				const auto path = SplashAssetResolve::Resolve(field.Text, project);
				AssetRequest request;
				request.Filter = AssetKind::Texture;
				request.Current = path.empty() ? 0 : AssetRegistry::GetGUID(path);
				// Search and category changes can put another setting at the same grid coordinates.
				request.Valid = [this, project, s, r, name = field.Name] {
					return Find(Kind::ProjectSettings) == this && ProjectManager::GetCurrentProject() == project
						&& size_t(s) < m_Grid.Sections.size() && size_t(r) < m_Grid.Sections[size_t(s)].Rows.size()
						&& m_Grid.Sections[size_t(s)].Rows[size_t(r)].Name == name;
				};
				request.Choose = [this, project, s, r](uint64_t id) {
					const auto asset = id ? AssetRegistry::ResolvePath(id) : std::string{};
					if (id && asset.empty()) return;
					m_Grid.Sections[size_t(s)].Rows[size_t(r)].Text = SplashAssetResolve::NormalizeForStorage(asset, project);
					WriteRow(s, r);
				};
				if (!OpenAssetPicker(std::move(request))) FNK_CORE_WARN_TAG("UIEditor", "Could not open the texture picker");
			}

			void WriteRow(int s, int r) {
				if (s < 0 || s >= int(m_RowMap.size()) || r < 0 || r >= int(m_RowMap[size_t(s)].size())) return;
				const auto [si, ri] = m_RowMap[size_t(s)][size_t(r)];
				const SettingRow& row = m_Model[size_t(m_Category)].Sections[size_t(si)].Rows[size_t(ri)];
				if (!row.Write) return;
				Kit::Property& shown = m_Grid.Sections[size_t(s)].Rows[size_t(r)];
				row.Write(shown);
				// Clamps and enum casts show at once.
				if (row.Read) row.Read(shown);
				if (m_Kind == Kind::Preferences) {
					Preferences::Changed();
					m_SeenRevision = Preferences::Revision();
					// Notes and dependent rows follow the edit.
					RereadRows();
				}
				// Saved once the edit settles, not on every step of a scrub.
				if (m_Kind == Kind::ProjectSettings) {
					if (m_Grid.Sections[size_t(s)].Title == "Physics Layers") RereadRows();
					if (m_Grid.Sections[size_t(s)].Title == "Layer Collisions" && row.Type == PropertyType::Enum) {
						RereadRows();
						m_Dirty = true;
						return;
					}
					if (m_Grid.Sections[size_t(s)].Title == "Font Baking") {
						const auto& project = *ProjectManager::GetCurrentProject();
						FontManager::SetBakeStep(project.FontBakeStep);
						FontManager::SetAtlasMemoryBudgetMB(project.FontAtlasBudgetMB);
						FontManager::SetSystemFallbackEnabled(project.FontSystemFallback);
					}
					if (m_Grid.Sections[size_t(s)].Title == "Engine Modules") RereadRows();
					else { m_SaveIn = .35f; m_SavePending = true; }
				}
				m_Dirty = true;
			}

			void SaveNow() {
				if (!m_SavePending) return;
				m_SaveIn = -1;
				m_SavePending = false;
				FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				if (project->Save()) FNK_CORE_INFO_TAG("UIEditor", "Project settings saved to project.json");
				else FNK_CORE_ERROR_TAG("UIEditor", "Project settings could not be saved to project.json");
			}

			void Build() {
				m_Dirty = false;
				const Kit::Palette& p = m_Palette;
				const uint32_t chrome = p.IsGlass() ? Kit::Fade(p.Panel, 0x30) : p.Background;
				m_Tree.Clear();
				Widget root{ .Id = k_Root, .Type = UIKind::Stack };
				root.Background = p.Background;
				m_Tree.Add(root);
				if (p.IsGlass()) Kit::AddBackdrop(m_Tree, k_Backdrop, k_Root, p);
				Widget main{ .Id = k_Main, .Parent = k_Root, .Type = UIKind::Column };
				m_Tree.Add(main);

				// Title bar: the logo, the title and the close button. Its plain parts drag the window.
				Widget bar{ .Id = k_TitleBar, .Parent = k_Main, .Type = UIKind::Row };
				bar.Height = k_TitleBarHeight;
				bar.AlignY = .5f;
				bar.Gap = 8;
				bar.Background = chrome;
				m_Tree.Add(bar, {}, Title());
				Widget lead{ .Id = k_TitleLead, .Parent = k_TitleBar, .Type = UIKind::Spacer };
				lead.Width = 4;
				m_Tree.Add(lead);
				const Kit::Icon logo = EditorIcons::Get("funke_brand", 18, Kit::Icons::Cube);
				// The logo PNG is a white mask: tinted with the text color, so it shows on light themes too.
				Kit::AddIcon(m_Tree, k_TitleIcon, k_TitleBar, logo, 18, logo.Colored ? 0xffffffffu : p.Text);
				Widget title{ .Id = k_TitleText, .Parent = k_TitleBar, .Type = UIKind::Text };
				title.Width = -1;
				title.AlignY = .5f;
				title.FontSize = 14;
				title.Foreground = p.Text;
				m_Tree.Add(title, Title());
				Widget fill{ .Id = k_TitleFill, .Parent = k_TitleBar, .Type = UIKind::Spacer };
				m_Tree.Add(fill);
				Widget close{ .Id = k_Close, .Parent = k_TitleBar, .Type = UIKind::Button };
				close.Options = UI::TitleBarButton;
				close.Width = 46;
				close.Height = k_TitleBarHeight;
				close.Padding = 0;
				close.Radius = -1;
				close.BorderWidth = -1;
				close.Background = 0x00000001;
				m_Tree.Add(close, {}, "Close", "Close");
				Widget x{ .Id = k_CloseIcon, .Parent = k_Close, .Type = UIKind::Path };
				x.Width = x.Height = 12;
				x.AlignX = x.AlignY = .5f;
				x.Fit = UI::ImageFit::Contain;
				x.BorderWidth = 1.6f;
				x.BorderColor = p.Text;
				x.Options = UI::ExcludeSemantics;
				m_Tree.Add(x, "M0 0M12 12M1 1L11 11M11 1L1 11");

				Widget body{ .Id = k_Body, .Parent = k_Main, .Type = UIKind::Column };
				body.Padding = 12;
				body.Gap = IsPicker() ? 5 : 10;
				body.Background = p.Panel;
				if (p.IsGlass()) { body.BackdropBlur = p.Glass; body.Refraction = p.GlassRefraction * .5f; }
				m_Tree.Add(body);
				const bool picker = IsPicker();
				if (picker) {
					Widget row{ .Id = k_SearchRow, .Parent = k_Body, .Type = UIKind::Row };
					row.Height = m_Search.Height;
					row.Gap = 8;
					m_Tree.Add(row);
					m_Search.Build(m_Tree, k_SearchRow);
					Widget eye{ .Id = k_BuiltIns, .Parent = k_SearchRow, .Type = UIKind::Button };
					eye.Width = eye.Height = row.Height;
					eye.Padding = 0;
					eye.BorderWidth = -1;
					eye.Radius = 6;
					eye.Background = m_ShowBuiltIns ? p.Surface : 0x00000001u;
					const char* hint = m_ShowBuiltIns ? "Hide built-in assets" : "Show built-in assets";
					m_Tree.Add(eye, {}, hint, hint);
					const auto glyph = m_ShowBuiltIns ? EditorIcons::Get("eye_open", 16, Kit::Icons::Eye)
						: EditorIcons::Get("eye_closed", 16, Kit::Icons::EyeClosed);
					Kit::AddIcon(m_Tree, k_BuiltIns + 1, k_BuiltIns, glyph, 16, p.Text);
				} else m_Search.Build(m_Tree, k_Body);
				Widget line{ .Id = k_SearchLine, .Parent = k_Body, .Type = UIKind::Box };
				line.Height = 1;
				line.Background = p.Line;
				m_Tree.Add(line);
				if (m_Kind == Kind::Packages && !m_PackageStatus.empty()) {
					Widget status{ .Id = 54, .Parent = k_Body, .Type = UIKind::Text };
					status.Height = -1;
					status.FontSize = 14;
					status.Align = UI::TextAlign::Left;
					status.Overflow = UI::TextOverflow::Wrap;
					status.Foreground = m_PackageError ? p.Error : p.Success;
					m_Tree.Add(status, m_PackageStatus);
				}
				if (picker) BuildAssetList();
				else BuildSettings();
				Kit::Liquefy(m_Tree, p);
				Prefs::ApplyEditorFont(m_Tree);
				if (!m_Tree.Submit(*m_Document)) FNK_CORE_WARN_TAG("UIEditor", "The {} tree was refused by Funke.UI", Title());
			}

			void BuildPreviewRow(Key row, const AssetEntry& asset, bool selected) {
				const auto& p = m_Palette;
				Widget content{ .Id = row + 1, .Parent = row, .Type = UIKind::Row };
				content.Gap = 9;
				content.Padding = 6;
				content.Options = UI::ExcludeSemantics;
				m_Tree.Add(content);
				Widget slot{ .Id = row + 2, .Parent = content.Id, .Type = UIKind::Stack };
				slot.Width = slot.Height = k_PreviewSize;
				slot.Radius = 4;
				slot.Background = p.Surface;
				slot.Options = UI::ExcludeSemantics;
				m_Tree.Add(slot);
				if (asset.Preview) {
					Widget image{ .Id = row + 3, .Parent = slot.Id, .Type = UIKind::Image };
					image.Texture = asset.Preview;
					image.Fit = UI::ImageFit::Contain;
					image.Options = UI::ExcludeSemantics;
					m_Tree.Add(image);
				} else {
					uint32_t tint = 0;
					auto glyph = FileIcon(Path::FromUtf8(asset.Path), false, p, tint, 28);
					Kit::AddIcon(m_Tree, row + 3, slot.Id, glyph, 28, tint);
				}
				Widget labels{ .Id = row + 4, .Parent = content.Id, .Type = UIKind::Column };
				labels.Height = 40;
				labels.AlignY = .5f;
				labels.Options = UI::ExcludeSemantics;
				m_Tree.Add(labels);
				Widget label{ .Id = row + 5, .Parent = labels.Id, .Type = UIKind::Text };
				label.Align = UI::TextAlign::Left;
				label.Overflow = UI::TextOverflow::Ellipsis;
				label.Options = UI::ExcludeSemantics;
				label.FontSize = 14.5f;
				label.Foreground = selected ? p.OnAccent : p.Text;
				m_Tree.Add(label, asset.Name);
				label.Id = row + 6;
				label.FontSize = 13.5f;
				label.Foreground = selected ? p.OnAccent : p.MutedText;
				m_Tree.Add(label, asset.DisplayPath);
			}

			void BuildAssetList() {
				const auto& p = m_Palette;
				if (m_Visible.empty()) {
					Widget empty{ .Id = k_Empty, .Parent = k_Body, .Type = UIKind::Text };
					empty.Height = 26;
					empty.FontSize = 14;
					empty.Foreground = p.MutedText;
					m_Tree.Add(empty, m_Kind == Kind::FontPicker ? "No matching fonts" : "No matching assets");
					return;
				}
				Widget list{ .Id = k_AssetList, .Parent = k_Body, .Type = UIKind::Scroll };
				list.Gap = k_AssetGap;
				m_Tree.Add(list);
				for (size_t i = 0; i < m_Visible.size(); ++i) {
					const int index = m_Visible[i];
					auto& asset = m_Assets[size_t(index)];
					const bool selected = m_Kind == Kind::FontPicker ? asset.Id == Prefs::Get().EditorFontAssetId : asset.Id == m_Request.Current && asset.Slice.Name == m_Request.CurrentSlice;
					Widget row{ .Id = AssetRowKey(index), .Parent = k_AssetList, .Type = UIKind::Button };
					row.Height = asset.Height();
					row.Padding = 0;
					row.BorderWidth = -1;
					row.Radius = 4;
					row.Background = selected ? p.Accent : 0x00000001u;
					if (selected) row.Options = UI::Selected;
					// Keep every button reachable by keyboard, but only resolve paths and build artwork in view.
					if (i < m_FirstAsset || i >= m_EndAsset) {
						m_Tree.Add(row, {}, asset.Name);
						continue;
					}
					if (asset.DisplayPath.empty()) asset.DisplayPath = asset.Id ? Path::ToProjectRelativeDisplay(asset.Path) : asset.Path;
					m_Tree.Add(row, {}, asset.Name, asset.DisplayPath);
					if (asset.HasPreviewSlot()) {
						BuildPreviewRow(row.Id, asset, selected);
						continue;
					}
					Widget text{ .Id = row.Id + 1, .Parent = row.Id, .Type = UIKind::Text };
					text.Padding = 4;
					text.FontSize = 14.5f;
					text.Align = UI::TextAlign::Left;
					text.Overflow = UI::TextOverflow::Ellipsis;
					text.Foreground = selected ? 0xffffffffu : p.Text;
					text.Options = UI::ExcludeSemantics;
					m_Tree.Add(text, asset.Name);
				}
			}

			void BuildSettings() {
				const auto& p = m_Palette;
				Widget columns{ .Id = k_Columns, .Parent = k_Body, .Type = UIKind::Row };
				columns.Gap = 14;
				m_Tree.Add(columns);
				Widget nav{ .Id = k_NavColumn, .Parent = k_Columns, .Type = UIKind::Column };
				nav.Width = m_Nav.Width;
				m_Tree.Add(nav);
				if (!m_Nav.Items.empty()) m_Nav.Build(m_Tree, k_NavColumn);
				else {
					Widget none{ .Id = k_EmptyHint, .Parent = k_NavColumn, .Type = UIKind::Text };
					none.Height = -1;
					none.FontSize = 13.5f;
					none.Foreground = p.MutedText;
					m_Tree.Add(none, "No matching categories");
				}
				Widget divider{ .Id = k_Divider, .Parent = k_Columns, .Type = UIKind::Box };
				divider.Width = 1;
				divider.Background = p.Line;
				m_Tree.Add(divider);

				Widget content{ .Id = k_Content, .Parent = k_Columns, .Type = UIKind::Column };
				content.Gap = 4;
				m_Tree.Add(content);
				if (m_Visible.empty()) {
					Widget empty{ .Id = k_Empty, .Parent = k_Content, .Type = UIKind::Text };
					empty.Height = -1;
					empty.FontSize = 16;
					empty.Foreground = p.Text;
					m_Tree.Add(empty, "No settings match \"" + m_Search.Text + "\"");
					Widget hint{ .Id = k_Description, .Parent = k_Content, .Type = UIKind::Text };
					hint.Height = -1;
					hint.FontSize = 13.5f;
					hint.Foreground = p.MutedText;
					m_Tree.Add(hint, "Try a different search term.");
				} else {
					const SettingCategory& c = m_Model[size_t(m_Category)];
					Widget heading{ .Id = k_Heading, .Parent = k_Content, .Type = UIKind::Text };
					heading.Height = -1;
					heading.FontSize = 19;
					heading.Style = UI::Bold;
					heading.Align = UI::TextAlign::Left;
					heading.Foreground = p.Text;
					m_Tree.Add(heading, c.Label);
					Widget description{ .Id = k_Description, .Parent = k_Content, .Type = UIKind::Text };
					description.Height = -1;
					description.FontSize = 13.5f;
					description.Foreground = p.MutedText;
					description.Overflow = UI::TextOverflow::Wrap;
					description.Align = UI::TextAlign::Left;
					m_Tree.Add(description, c.Description);
					Widget gap{ .Id = k_EmptyHint, .Parent = k_Content, .Type = UIKind::Spacer };
					gap.Height = 6;
					m_Tree.Add(gap);
					m_Grid.Build(m_Tree, k_Content);
				}
				if (m_Grid.PopupOpen() || m_FontMenu.IsOpen()) {
					Widget overlay{ .Id = k_Overlay, .Parent = k_Root, .Type = UIKind::Stack };
					m_Tree.Add(overlay);
					m_Grid.BuildPopup(m_Tree, k_Overlay);
					m_FontMenu.BuildPopup(m_Tree, k_Overlay);
				}
			}

			Kind m_Kind;
			AssetRequest m_Request;
			std::string m_PickerTitle;
			uint64_t m_SeenRevision = 0;
			// The Layouts category's preset list (below the grid): the typed name, a delete waiting for its second click.
			std::string m_LayoutName, m_LayoutMessage, m_PendingDelete;
			bool m_LayoutError = false;
			std::vector<std::string> m_Layouts;
			std::vector<std::vector<Kit::DockSpace::PreviewPane>> m_Previews;
			Appearance m_Appearance;
			UI::Document* m_Document = nullptr;
			Kit::SearchField m_Search;
			Kit::NavigationList m_Nav;
			Kit::PropertyGrid m_Grid;
			Kit::ContextMenu m_FontMenu{ k_FontMenuFirst };
			std::vector<AssetEntry> m_Assets;
			PrefabThumbnailCache m_Prefabs{ ThumbnailOutput::RuntimeTexture };
			AssetPreview3DCache m_Models{ ThumbnailOutput::RuntimeTexture };
			bool m_HasPreviewRows = false;
			size_t m_FirstAsset = 0, m_EndAsset = 0;
			uint64_t m_AssetVersion = 0, m_SliceEpoch = 0;
			bool m_ShowBuiltIns = true, m_FocusSearch = false;
			uint32_t m_PhysicsLayer = 1;
			std::vector<SettingCategory> m_Model;
			std::string m_PackageStatus, m_Repository, m_ConfirmPlatform;
			bool m_PackageError = false;
			std::vector<int> m_Visible;
			std::vector<std::vector<std::pair<int, int>>> m_RowMap;
			std::unordered_map<std::string, bool> m_Collapsed;
			int m_Category = 0;
			std::string m_Filter;
			Kit::Palette m_Palette;
			UI::Theme m_Theme;
			float m_Scale = 1, m_SaveIn = -1;
			bool m_Dirty = true, m_SavePending = false;
			Kit::Keys m_Keys;
			WidgetTree m_Tree;
			std::vector<ScriptStep> m_Script;
		};

		std::unique_ptr<SettingsWindow> s_Windows[size_t(Kind::AssetPicker) + 1];
		// The shell's, for windows opened by a test command.
		Appearance s_Appearance;
		Kit::Palette s_Palette = Kit::Palette::FunkeEditorDark();
		float s_Scale = 1;

		SettingsWindow* Find(Kind kind) {
			auto& window = s_Windows[size_t(kind)];
			return window && window->IsOpen() ? window.get() : nullptr;
		}
	}

	bool OpenAssetPicker(AssetRequest request) {
		auto& window = s_Windows[size_t(Kind::AssetPicker)];
		window = std::make_unique<SettingsWindow>(std::move(request));
		if (window->Open(s_Palette, s_Scale)) return true;
		window.reset();
		return false;
	}

	void Open(Kind kind, const Kit::Palette& palette, float scale, Appearance appearance) {
		if (kind == Kind::AssetPicker) return;
		s_Palette = palette;
		s_Scale = scale;
		auto& window = s_Windows[size_t(kind)];
		if (window && window->IsOpen()) { window->Open(palette, scale); return; }
		window = std::make_unique<SettingsWindow>(kind, appearance.GetLayout ? std::move(appearance) : s_Appearance);
		if (!window->Open(palette, scale)) {
			FNK_CORE_WARN_TAG("UIEditor", "The {} window could not be opened (no OS windows on this platform, or no project)", window->Title());
			window.reset();
		}
	}

	void SetAppearance(Appearance appearance) { s_Appearance = std::move(appearance); }

	void ShowCategory(Kind kind, std::string_view label) {
		if (SettingsWindow* window = Find(kind)) window->ChooseCategory(label);
	}

	void Close(Kind kind) {
		if (kind == Kind::Preferences) s_Windows[size_t(Kind::FontPicker)].reset();
		s_Windows[size_t(kind)].reset();
	}
	bool IsOpen(Kind kind) { return Find(kind) != nullptr; }

	void Update(float deltaSeconds, const Kit::Palette& palette, float scale) {
		s_Palette = palette;
		s_Scale = scale;
		for (auto& window : s_Windows) {
			if (!window) continue;
			window->Update(deltaSeconds, palette, scale);
			if (!window->IsOpen()) window.reset();
		}
	}

	bool RunCommand(std::string_view line, std::string& result) {
		if (!line.starts_with("settings.")) return false;
		const std::string_view command = line.substr(9);
		const size_t space = command.find(' ');
		const std::string_view verb = command.substr(0, space);
		std::string_view rest = space == std::string_view::npos ? std::string_view() : command.substr(space + 1);
		// Commands act on the Project Settings window unless the line starts with "preferences".
		Kind kind = Kind::ProjectSettings;
		if (rest.starts_with("preferences")) { kind = Kind::Preferences; rest = rest.substr(std::min(rest.size(), size_t(12))); }
		else if (rest.starts_with("packages")) { kind = Kind::Packages; rest = rest.substr(std::min(rest.size(), size_t(9))); }
		else if (rest.starts_with("assetpicker")) { kind = Kind::AssetPicker; rest = rest.substr(std::min(rest.size(), size_t(12))); }
		else if (rest.starts_with("fontpicker")) { kind = Kind::FontPicker; rest = rest.substr(std::min(rest.size(), size_t(11))); }
		else if (rest.starts_with("project")) rest = rest.substr(std::min(rest.size(), size_t(8)));
		if (verb == "open") { Open(kind, s_Palette, s_Scale); result = IsOpen(kind) ? "open" : "not opened"; return true; }
		SettingsWindow* window = Find(kind);
		if (!window) { result = "the window is not open"; return true; }
		if (verb == "close") { Close(kind); result = "closed"; }
		else if (verb == "layout") result = window->LayoutCommand(rest);
		else if (verb == "category") result = window->ChooseCategory(rest) ? "ok" : "no category " + std::string(rest);
		else if (verb == "search") { window->SetSearch(rest); result = "ok"; }
		else if (verb == "click") result = window->QueueClick(rest) ? "ok" : "no part " + std::string(rest);
		else if (verb == "parts") result = window->Describe();
		else if (verb == "get") result = window->ValueOf(rest);
		else if (verb == "hittest") {
			const size_t split = rest.find(' ');
			result = split == std::string_view::npos ? "usage: settings.hittest <x> <y>"
				: window->HitTest(float(std::atof(std::string(rest.substr(0, split)).c_str())), float(std::atof(std::string(rest.substr(split + 1)).c_str())));
		}
		else if (verb == "type") result = window->Type(rest) ? "ok" : "no window";
		else if (verb == "field") result = window->FocusedText();
		else if (verb == "shot") result = window->Capture(std::string(rest)) ? "requested" : "no window";
		else if (verb == "set") {
			// "settings.set <label>=<value>": labels contain spaces.
			const size_t equals = rest.find('=');
			result = equals != std::string_view::npos && window->SetValue(rest.substr(0, equals), rest.substr(equals + 1)) ? "ok" : "no row";
		}
		else result = "unknown settings command";
		FNK_CORE_INFO_TAG("UIEditor", "settings.{}: {}", verb, result);
		return true;
	}

	void Shutdown() {
		for (auto& window : s_Windows) window.reset();
	}
}
