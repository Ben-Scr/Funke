#include "SettingsModel.hpp"

#include <unordered_set>
#include "Scripting/ScriptEngine.hpp"
#include "Utils/ExpressionEvaluator.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Editor/EditorRestart.hpp"
#include "Serialization/File.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Editor/RemapSceneLayers.hpp"
#include "AssetTypeLabel.hpp"
#include "Panels.hpp"
#include "Gui/AssetPreview3DCache.hpp"
#include "Gui/PrefabThumbnailCache.hpp"
#include "BuildWindow.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "ProjectPackages.hpp"
#include "Editor/PackageCommands.hpp"
#include "Packages/PackageManager.hpp"
#include "Packages/NuGetSource.hpp"
#include "Project/BuildOutputSafety.hpp"
#include "Project/PlatformPackages.hpp"
#include "Preferences.hpp"
#include "Collections/AspectRatio.hpp"
#include "Core/Engine.hpp"
#include "Core/Log.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Editor/RenderBackendOptions.hpp"
#include "Graphics/RenderSettings.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Gui/UIWindow.hpp"
#include "Core/PackageHost.hpp"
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

namespace Funke::UIEditor::SettingsWindows::Model {
	Appearance s_Appearance;

	namespace {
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
	}

	// Slot zero is the default. The last, empty fallback slot appends to the chain.
	uint64_t ProjectFont(const FunkeProject& project, size_t slot) {
		if (!slot) return project.DefaultFontAssetId;
		return slot <= project.FontFallbackAssets.size() ? project.FontFallbackAssets[slot - 1] : 0;
	}


	namespace {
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
				if (ChangingPackages() || BuildWindows::IsBuilding() || Application::GetIsPlaying()) {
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
		SettingRow RenderBackendRow(FunkeProject& project) {
			using namespace EditorSettingsUI;
			SettingRow row{ "Rendering API", "Applies the next time the editor or built game starts.", PropertyType::Enum };
			std::vector<FunkeProject::RenderBackend> values;
			for (const auto& option : k_RenderBackendOptions) {
				const bool available = IsRenderBackendSupportedOnHost(option.Backend);
				if (!available && option.Backend != project.ActiveRenderBackend) continue;
				if (!values.empty()) row.Choices += '\n';
				row.Choices += option.Label;
				if (!available) row.Choices += " (unavailable)";
				values.push_back(option.Backend);
			}
			row.Read = [values, &project](Kit::Property& field) {
				const auto it = std::find(values.begin(), values.end(), project.ActiveRenderBackend);
				field.Values[0] = it == values.end() ? 0.f : float(it - values.begin());
			};
			row.Write = [values, &project](const Kit::Property& field) {
				const auto i = size_t(std::lround(field.Values[0]));
				if (i < values.size() && IsRenderBackendSupportedOnHost(values[i])) project.ActiveRenderBackend = values[i];
			};
			return row;
		}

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
			row.Read = [&project](Kit::Property& p) {
				const auto choices = GetAspectRatioChoices(project.CustomAspects);
				p.Choices.clear();
				for (const auto& choice : choices) p.Choices += (p.Choices.empty() ? "" : "\n") + choice.Name;
				p.Values[0] = float(std::max(0, FindAspectRatioChoice(choices, project.BuildAspect)));
			};
			row.Write = [&project](const Kit::Property& p) {
				const auto choices = GetAspectRatioChoices(project.CustomAspects);
				const auto index = size_t(std::lround(p.Values[0]));
				if (index < choices.size()) project.BuildAspect = choices[index].Key;
			};
			return row;
		}

		size_t s_SelectedAspect = 0;

		SettingSection CustomAspectSection(FunkeProject& project) {
			SettingSection section{ "Custom Aspect Ratios", "custom aspect ratio game view device phone tablet resolution name" };
			auto& ratios = project.CustomAspects;
			if (!ratios.empty()) {
				s_SelectedAspect = std::min(s_SelectedAspect, ratios.size() - 1);
				// The rows outlive a removal by one read.
				const auto selected = [&ratios]() -> CustomAspectRatio* { return s_SelectedAspect < ratios.size() ? &ratios[s_SelectedAspect] : nullptr; };
				SettingRow edit{ "Edit Ratio", "The ratio the fields below change.", PropertyType::Enum };
				edit.Read = [&ratios](Kit::Property& v) {
					const auto choices = GetAspectRatioChoices(ratios);
					v.Choices.clear();
					for (size_t i = k_AspectRatioPresets.size(); i < choices.size(); ++i) v.Choices += (v.Choices.empty() ? "" : "\n") + choices[i].Name;
					v.Values[0] = float(s_SelectedAspect);
				};
				edit.Write = [](const Kit::Property& v) { s_SelectedAspect = size_t(std::max(0l, std::lround(v.Values[0]))); };
				section.Rows.push_back(std::move(edit));
				SettingRow name{ "Ratio Name", "Shown in the aspect menus. Renaming keeps every selection.", PropertyType::String };
				name.Read = [selected](Kit::Property& v) { if (auto* ratio = selected()) v.Text = ratio->Name; };
				name.Write = [selected](const Kit::Property& v) {
					auto* ratio = selected();
					if (!ratio) return;
					ratio->Name = v.Text;
					std::replace_if(ratio->Name.begin(), ratio->Name.end(), [](unsigned char c) { return c < ' '; }, ' ');
				};
				section.Rows.push_back(std::move(name));
				for (const bool width : { true, false }) {
					SettingRow size{ width ? "Ratio Width" : "Ratio Height", "A ratio such as 20 : 9 or a resolution such as 2400 x 1080.", PropertyType::Int };
					size.Min = 1; size.Max = float(CustomAspectRatio::k_MaxSize); size.Step = .25f;
					size.Read = [selected, width](Kit::Property& v) { if (auto* ratio = selected()) v.Values[0] = float(width ? ratio->Width : ratio->Height); };
					size.Write = [selected, width](const Kit::Property& v) {
						if (auto* ratio = selected()) (width ? ratio->Width : ratio->Height) = std::clamp(int(std::lround(v.Values[0])), 1, CustomAspectRatio::k_MaxSize);
					};
					section.Rows.push_back(std::move(size));
				}
				SettingRow remove{ "Delete Ratio", "Selections of this ratio change to Free Aspect.", PropertyType::Label };
				remove.Read = [](Kit::Property& v) { v.ActionLabel = "Delete Ratio"; v.ActionTooltip = "Selections of this ratio change to Free Aspect."; };
				remove.Action = [&project, selected] { if (auto* ratio = selected()) project.RemoveCustomAspect(ratio->Id); };
				section.Rows.push_back(std::move(remove));
			}
			SettingRow add{ "Ratios", "Add a ratio for the Game View and the shipped game.", PropertyType::Label };
			add.Read = [&ratios](Kit::Property& v) { v.Text = std::to_string(ratios.size()); v.ActionLabel = "Add Ratio"; };
			add.Action = [&project] { project.AddCustomAspect("Custom", 1080, 1920); s_SelectedAspect = project.CustomAspects.size() - 1; };
			section.Rows.push_back(std::move(add));
			return section;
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

	}

	// The project's settings as categories, sections and keywords.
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
			c.Sections.push_back(CustomAspectSection(p));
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
			c.Sections.push_back({ "Render Backend", "rendering api graphics vulkan direct3d metal opengl restart", { RenderBackendRow(p) } });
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
			auto whenEnabled = [&p](SettingRow row, auto& quality) {
				row.Visible = [&quality] { return int(quality) != 0; };
				return Live(std::move(row), p);
			};
			c.Sections.push_back({ "3D Rendering", "3d shadows shadow quality distance lights max lights exposure tone mapping aces reinhard hdr ambient occlusion reflections indirect", {
				Live(EnumRow("Shadow Quality", "Off\nLow\nMedium\nHigh", [&g]() -> ShadowQualityLevel& { return g.ShadowQuality; }), p),
				Live(FloatRow("Shadow Distance", [&g]() -> float& { return g.ShadowDistance; }, GraphicsSettings::MinShadowDistance, GraphicsSettings::MaxShadowDistance, .5f), p),
				Live(IntRow("Shadow Cascades", [&g]() -> int32_t& { return g.ShadowCascades; }, GraphicsSettings::MinShadowCascades, GraphicsSettings::MaxShadowCascades), p),
				Live(EnumRow("Soft Shadows", "Off\nLow\nHigh", [&g]() -> SoftShadowsQualityLevel& { return g.SoftShadows; }), p),
				Live(IntRow("Max Lights", [&g]() -> int32_t& { return g.MaxLights; }, GraphicsSettings::MinMaxLights, GraphicsSettings::MaxMaxLights), p),
				Live(FloatRow("Exposure", [&g]() -> float& { return g.Exposure; }, GraphicsSettings::MinExposure, GraphicsSettings::MaxExposure, .01f), p),
				Live(EnumRow("Tone Mapping", "None\nReinhard\nACES", [&g]() -> ToneMappingMode& { return g.ToneMapping; }), p),
				Live(EnumRow("Volumetric Fog", "Off\nLow\nHigh", [&g]() -> VolumetricFogQualityLevel& { return g.VolumetricFog; }), p),
				Live(BoolRow("HDR Scene Color", [&g]() -> bool& { return g.HdrSceneColor; }, "Bloom, reflections and indirect light use the real brightness of lights above white."), p),
				Live(EnumRow("Ambient Occlusion", "Off\nLow\nHigh", [&g]() -> AmbientOcclusionQualityLevel& { return g.AmbientOcclusion; }), p),
				whenEnabled(FloatRow("AO Radius", [&g]() -> float& { return g.AmbientOcclusionRadius; },
					GraphicsSettings::MinAmbientOcclusionRadius, GraphicsSettings::MaxAmbientOcclusionRadius, .01f, "Occlusion distance in world units."), g.AmbientOcclusion),
				whenEnabled(FloatRow("AO Intensity", [&g]() -> float& { return g.AmbientOcclusionIntensity; },
					GraphicsSettings::MinAmbientOcclusionIntensity, GraphicsSettings::MaxAmbientOcclusionIntensity, .01f, "Higher values darken occluded areas."), g.AmbientOcclusion),
				Live(EnumRow("Screen-Space Reflections", "Off\nLow\nHigh", [&g]() -> ScreenSpaceReflectionsQualityLevel& { return g.ScreenSpaceReflections; }), p),
				Live(EnumRow("Indirect Light", "Off\nLow\nHigh", [&g]() -> IndirectDiffuseQualityLevel& { return g.IndirectDiffuse; }), p),
				whenEnabled(FloatRow("Indirect Intensity", [&g]() -> float& { return g.IndirectDiffuseIntensity; },
					GraphicsSettings::MinIndirectDiffuseIntensity, GraphicsSettings::MaxIndirectDiffuseIntensity, .01f, "Multiplier for bounced light."), g.IndirectDiffuse),
				whenEnabled(FloatRow("Indirect Radius", [&g]() -> float& { return g.IndirectDiffuseRadius; },
					GraphicsSettings::MinIndirectDiffuseRadius, GraphicsSettings::MaxIndirectDiffuseRadius, .05f, "Maximum distance to a lit surface in world units."), g.IndirectDiffuse),
			} });
			{
				SettingSection phones{ "Phones", "phone tablet mobile android ios graphics quality performance default msaa effects light" };
				SettingRow custom{ "Custom Phone Settings", "Off: phones and tablets use the settings above without MSAA and the costly 3D effects.", PropertyType::Bool };
				custom.Read = [&p](Kit::Property& v) { v.Values[0] = p.MobileGraphics ? 1.f : 0.f; };
				custom.Write = [&p](const Kit::Property& v) {
					if (v.Values[0] == 0) p.MobileGraphics.reset();
					else if (!p.MobileGraphics) p.MobileGraphics = MakeMobileGraphicsSettings(p.Graphics);
				};
				phones.Rows.push_back(std::move(custom));
				// Hidden rows may still be read once after the switch is turned off.
				const auto m = [&p]() -> GraphicsSettings& {
					static GraphicsSettings s_Automatic;
					return p.MobileGraphics ? *p.MobileGraphics : s_Automatic = MakeMobileGraphicsSettings(p.Graphics);
				};
				const auto add = [&p, &phones](SettingRow row) {
					row.Visible = [&p] { return p.MobileGraphics.has_value(); };
					phones.Rows.push_back(std::move(row));
				};
				add(SliderRow("Render Scale", [m]() -> float& { return m().RenderScale; }, GraphicsSettings::MinRenderScale, GraphicsSettings::MaxRenderScale));
				add(EnumRow("Anti-Aliasing", "Off\nFXAA\nMSAA 4x", [m]() -> AntiAliasingMode& { return m().AntiAliasing; }));
				add(BoolRow("Enable Post-Processing", [m]() -> bool& { return m().PostProcessingEnabled; }));
				add(EnumRow("Post-Processing Quality", "Low\nMedium\nHigh", [m]() -> PostProcessingQualityLevel& { return m().PostProcessingQuality; }));
				add(EnumRow("Particle Quality", "Off\nLow\nMedium\nHigh", [m]() -> ParticleQualityLevel& { return m().ParticleQuality; }));
				add(EnumRow("Texture Quality", "Full\nHalf\nQuarter", [m]() -> TextureQualityLevel& { return m().TextureQuality; }));
				add(EnumRow("Anisotropic Filtering", "Off\n2x\n4x\n8x\n16x", [m]() -> AnisotropicFilteringLevel& { return m().AnisotropicFiltering; }));
				add(EnumRow("Shadow Quality", "Off\nLow\nMedium\nHigh", [m]() -> ShadowQualityLevel& { return m().ShadowQuality; }));
				add(FloatRow("Shadow Distance", [m]() -> float& { return m().ShadowDistance; }, GraphicsSettings::MinShadowDistance, GraphicsSettings::MaxShadowDistance, .5f));
				add(IntRow("Shadow Cascades", [m]() -> int32_t& { return m().ShadowCascades; }, GraphicsSettings::MinShadowCascades, GraphicsSettings::MaxShadowCascades));
				add(EnumRow("Soft Shadows", "Off\nLow\nHigh", [m]() -> SoftShadowsQualityLevel& { return m().SoftShadows; }));
				add(IntRow("Max Lights", [m]() -> int32_t& { return m().MaxLights; }, GraphicsSettings::MinMaxLights, GraphicsSettings::MaxMaxLights));
				add(EnumRow("Volumetric Fog", "Off\nLow\nHigh", [m]() -> VolumetricFogQualityLevel& { return m().VolumetricFog; }));
				add(BoolRow("HDR Scene Color", [m]() -> bool& { return m().HdrSceneColor; }));
				add(EnumRow("Ambient Occlusion", "Off\nLow\nHigh", [m]() -> AmbientOcclusionQualityLevel& { return m().AmbientOcclusion; }));
				add(EnumRow("Screen-Space Reflections", "Off\nLow\nHigh", [m]() -> ScreenSpaceReflectionsQualityLevel& { return m().ScreenSpaceReflections; }));
				add(EnumRow("Indirect Light", "Off\nLow\nHigh", [m]() -> IndirectDiffuseQualityLevel& { return m().IndirectDiffuse; }));
				c.Sections.push_back(std::move(phones));
			}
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
				IntRow("Bake Size Step", [&p]() -> int& { return p.FontBakeStep; }, 0, 32, "Zero uses adaptive sizes. Higher steps reduce the number of font atlases."),
				IntRow("Atlas Memory Budget (MB)", [&p]() -> int& { return p.FontAtlasBudgetMB; }, 0, 512, "Zero allows unlimited atlas memory."),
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
			SettingRow preview{ "Preview", "Plays the splash screen over the editor's main window with the current settings.", PropertyType::Label };
			preview.Read = [](Kit::Property& v) {
				v.ActionLabel = "Show Preview";
				// A row without a value to write counts as read-only, which would disable the button.
				v.ReadOnly = false;
				v.ActionTooltip = "Fade in, hold and fade out over the main window";
			};
			preview.Action = [] { if (s_Appearance.PreviewSplash) s_Appearance.PreviewSplash(); };
			preview.Passive = true;
			c.Sections.back().Rows.push_back(std::move(preview));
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
			std::vector<EditorScriptDiscovery::ScriptEntry> entries;
			EditorScriptDiscovery::CollectProjectScriptEntries(entries);
			std::unordered_set<std::string> seen;
			auto add = [&](const std::string& name, const std::string& path, bool missing) {
				if (!seen.insert(name).second) return;
				auto label = EditorScriptDiscovery::ClassDisplayName(name);
				if (missing) label += " (missing)";
				SettingRow row{ std::move(label), name + (path.empty() ? "" : " - " + path), PropertyType::Bool };
				auto lookup = [&p, name] {
					return std::find_if(p.GlobalSystems.begin(), p.GlobalSystems.end(),
						[&](const auto& system) { return system.ClassName == name; });
				};
				row.Read = [&p, lookup](Kit::Property& value) {
					const auto it = lookup();
					value.Values[0] = it != p.GlobalSystems.end() && it->Active ? 1.f : 0.f;
				};
				row.Write = [&p, name, lookup](const Kit::Property& value) {
					const bool active = value.Values[0] != 0;
					const auto it = lookup();
					if (it == p.GlobalSystems.end()) p.GlobalSystems.push_back({ name, active });
					else it->Active = active;
				};
				section.Rows.push_back(std::move(row));
			};
			for (const auto& entry : entries) if (entry.IsGlobalSystem) add(entry.ClassName, Path::ToUtf8(entry.Path), false);
			for (const auto& registration : p.GlobalSystems) add(registration.ClassName, {}, true);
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


	namespace {
		// ---- Editor Preferences ----


		// A muted line under a section's rows, as the editor's status texts; text is read again after every edit.
		SettingRow NoteRow(std::function<std::string()> text) {
			SettingRow row{ {}, {}, PropertyType::Label };
			row.Read = [text = std::move(text)](Kit::Property& p) { p.Text = text(); };
			return row;
		}
		SettingRow NoteRow(std::string text) { return NoteRow([text] { return text; }); }
		// The hint shown when the pointer rests on the row.
		SettingRow Tip(SettingRow row, std::string tooltip) { row.Tooltip = std::move(tooltip); return row; }

		constexpr Kit::Icon k_DropGlyph{ "M0 0M24 24M12 3C12 3 5.5 10.5 5.5 14.5A6.5 6.5 0 0 0 18.5 14.5C18.5 10.5 12 3 12 3Z" };

		SettingRow ThemeRow() {
			SettingRow row{ "Editor theme", {}, PropertyType::Enum, "Light\nDark\nSystem\nLiquid" };
			row.Read = [](Kit::Property& p) {
				const Prefs::Theme theme = Prefs::Get().EditorTheme;
				// Custom shows only while a palette from an earlier editor version is selected.
				p.Choices = theme == Prefs::Theme::Custom ? "Light\nDark\nSystem\nLiquid\nCustom" : "Light\nDark\nSystem\nLiquid";
				p.ChoiceIcons = { EditorIcons::Get("theme_light", 16, Kit::Icons::Light), EditorIcons::Get("theme_dark", 16, Kit::Icons::Eye),
					EditorIcons::Get("monitor", 16, Glyphs::Monitor), k_DropGlyph };
				if (theme == Prefs::Theme::Custom) p.ChoiceIcons.push_back(EditorIcons::Get("pen", 16, Kit::Icons::Pen));
				p.Values[0] = float(int(theme));
			};
			row.Write = [](const Kit::Property& p) { Prefs::Get().EditorTheme = Prefs::Theme(std::clamp(int(std::lround(p.Values[0])), 0, 4)); };
			return row;
		}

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
					case Prefs::Theme::Liquid: return std::string("Frosted glass panels over a colored backdrop.");
					case Prefs::Theme::Custom: return std::string("Custom palettes from earlier editor versions are no longer supported. Dark is shown.");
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
			} });
			c.Sections.push_back({ "Asset Browser", "behavior asset browser file extensions extension rename", {
				Tip(BoolRow("Show file extensions", [&v]() -> bool& { return v.ShowFileExtensions; }), "When off, asset names render without their extension."),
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
					"Reload clean scenes automatically. If you have local edits, ask which version to keep."),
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
}
