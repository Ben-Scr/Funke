// Inspector: the selected entity's name and enabled state, and one PropertyGrid section per component, generated from
// the engine's property descriptors. Values are read back every
// frame and the grid is rebuilt only when one changed; edits go through the descriptor's Set.
#include "PackageInspector.hpp"
#include "Core/EngineModules.hpp"
#include "EntityPicker.hpp"
#include "Preferences.hpp"
#include "WidgetCanvasProperties.hpp"
#include "InspectorExtras.hpp"
#include "RendererProperties.hpp"
#include "ParticleProperties.hpp"
#include "InspectorGroups.hpp"
#include "Physics/PhysicsLayers.hpp"
#include "InspectorCurve.hpp"
#include "Inspector/CurveEncoding.hpp"
#include "CollectionEditor.hpp"
#include "MarkdownAsset.hpp"
#include "Panels.hpp"
#include "InspectedAsset.hpp"
#include "PrefabOverrides.hpp"
#pragma push_macro("GetObject")
#undef GetObject
#include "Serialization/SceneSerializerShared.hpp"
#pragma pop_macro("GetObject")
#include "AssetPlacement.hpp"
#include "SettingsWindow.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/General/ComponentOrderComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TerrainRenderer2DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/UI.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Inspector/ColorClipboard.hpp"
#include "Inspector/ComponentTarget.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentOrder.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Scripting/ScriptComponentInspector.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/Path.hpp"
#include "Undo/InspectorEditCommand.hpp"
#include "Undo/StructureEditCommand.hpp"
#include "Utils/ExpressionEvaluator.hpp"
#include "EditorCommands.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <map>
#include <unordered_map>
#include <optional>
#include <unordered_set>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;
		using UI::EventType;
		using GridType = Kit::PropertyType;
		using EngineType = Funke::PropertyType;

		constexpr Key k_Column = k_InspectorFirst, k_Header = k_InspectorFirst + 1, k_Enabled = k_InspectorFirst + 2,
			k_Name = k_InspectorFirst + 3, k_AddComponent = k_InspectorFirst + 4, k_AddIcon = k_InspectorFirst + 5,
			k_Info = k_InspectorFirst + 6, k_Empty = k_InspectorFirst + 7, k_EmptyText = k_InspectorFirst + 8,
			k_InfoRow = k_InspectorFirst + 9, k_TypeIconBox = k_InspectorFirst + 10, k_TypeIcon = k_InspectorFirst + 11,
			k_Options = k_InspectorFirst + 12, k_OptionsIcon = k_InspectorFirst + 13, k_HeaderLine = k_InspectorFirst + 14,
			k_FooterLine = k_InspectorFirst + 15, k_FooterRow = k_InspectorFirst + 16, k_AddRow = k_InspectorFirst + 17,
			k_AddText = k_InspectorFirst + 18, k_EmptyIcon = k_InspectorFirst + 19, k_EmptyHint = k_InspectorFirst + 20, k_FooterSpacers = k_InspectorFirst + 21;
		constexpr Key k_Systems = k_InspectorFirst + 32;
		constexpr Key k_AssetHeader = k_InspectorFirst + 64, k_AssetOpen = k_AssetHeader + 8, k_AssetReveal = k_AssetHeader + 9,
			k_OpenSprite = k_AssetHeader + 12, k_Markdown = k_AssetHeader + 13, k_RetryPreview = k_AssetHeader + 14;
		constexpr Key k_PrefabBar = k_InspectorFirst + 80, k_PrefabTitle = k_PrefabBar + 1, k_PrefabReveal = k_PrefabBar + 2,
			k_PrefabActions = k_PrefabBar + 3, k_PrefabApply = k_PrefabBar + 4, k_PrefabRevert = k_PrefabBar + 5;
		constexpr Key k_SelectionSummary = k_InspectorFirst + 90, k_HiddenNote = k_InspectorFirst + 91;
		// The text and table widgets of a Markdown preview.
		constexpr Key k_MarkdownFirst = k_InspectorFirst + 50'000, k_MarkdownEnd = k_MarkdownFirst + 49'000;
		constexpr std::string_view k_MixedName = "\xE2\x80\x94";

		bool IsTransform(const ComponentInfo& info) {
			return info.typeId == typeid(Transform2DComponent) || info.typeId == typeid(RectTransform2DComponent)
				|| info.typeId == typeid(Transform3DComponent);
		}

		// These 2D dependencies are enforced by construct hooks or render/layout queries.
		bool NeedsTransform2D(std::type_index component, std::type_index transform) {
			if (transform == typeid(Transform2DComponent)) {
				return component == typeid(Camera2DComponent) || component == typeid(SpriteRendererComponent)
					|| component == typeid(TerrainRenderer2DComponent) || component == typeid(ParticleSystem2DComponent)
					|| component == typeid(Rigidbody2DComponent) || component == typeid(BoxCollider2DComponent)
					|| component == typeid(CircleCollider2DComponent) || component == typeid(PolygonCollider2DComponent);
			}
			if (transform != typeid(RectTransform2DComponent)) return false;
			return component == typeid(ImageComponent)
				|| component == typeid(InteractableComponent) || component == typeid(CircularSliderComponent)
				|| component == typeid(ScrollbarComponent) || component == typeid(ScrollRectComponent)
				|| component == typeid(ContentSizeFitterComponent) || component == typeid(WidthConstraintComponent)
				|| component == typeid(HorizontalLayoutGroupComponent) || component == typeid(VerticalLayoutGroupComponent)
				|| component == typeid(GridLayoutGroupComponent);
		}

		Kit::Icon SectionIcon(const ComponentInfo& info) {
			const std::string& name = info.displayName;
			const auto has = [&](std::string_view part) { return name.find(part) != std::string::npos; };
			if (IsTransform(info)) return info.typeId == typeid(RectTransform2DComponent) ? Kit::Icons::Rect : Kit::Icons::Move;
			if (has("Camera")) return Kit::Icons::Camera;
			if (has("Light")) return Kit::Icons::Light;
			if (has("Mesh")) return Kit::Icons::Cube;
			if (has("Sprite") || has("Image")) return Kit::Icons::Image;
			if (has("Audio")) return Kit::Icons::Audio;
			if (has("Text")) return Kit::Icons::Pen;
			if (has("Collider") || has("Rigidbody") || has("Joint")) return Kit::Icons::Target;
			if (has("Animat")) return Kit::Icons::Rotate;
			return Kit::Icons::Gear;
		}

		AssetKind KindOf(const PropertyDescriptor& d) {
			switch (d.Type) {
			case EngineType::TextureRef: return AssetKind::Texture;
			case EngineType::AudioRef: return AssetKind::Audio;
			case EngineType::FontRef: return AssetKind::Font;
			case EngineType::SceneRef: return AssetKind::Scene;
			case EngineType::PrefabRef: return AssetKind::Prefab;
			default: return d.Metadata.AssetKindFilter;
			}
		}

		bool IsAssetType(EngineType type) {
			return type == EngineType::TextureRef || type == EngineType::AudioRef || type == EngineType::FontRef
				|| type == EngineType::AssetRef || type == EngineType::SceneRef || type == EngineType::PrefabRef;
		}

		std::string AssetName(uint64_t id) {
			if (!id) return {};
			std::string name = AssetRegistry::GetDisplayName(id);
			if (name.empty()) name = Path::ToUtf8(Path::FromUtf8(AssetRegistry::ResolvePath(id)).stem());
			return name.empty() ? "Missing (" + std::to_string(id) + ")" : name;
		}

		// One grid row bound to a descriptor; Last is the value the row shows.
		struct RowBinding {
			const PropertyDescriptor* Descriptor = nullptr;
			PropertyValue Last;
			bool Editable = false;
			Vec2 GraphSize{};
			bool LayoutLocked = false;
			bool Inactive = false;
			// What [EnabledIf] said when the row was filled.
			bool Enabled = true;
			// A list whose entries follow as rows of their own, and the entry such a row shows.
			bool Inline = false;
			ListSlot Slot;
		};
		struct SectionSpec {
			const ComponentInfo* Info = nullptr;
			std::string Script;
			ScriptType Type = ScriptType::Unknown;
			bool ManagedComponent = false;
			bool System = false;

			std::string OrderKey() const {
				if (System) return "system:" + Script;
				if (ManagedComponent) return ComponentOrder::ManagedComponentKey(Script);
				if (!Script.empty()) return ComponentOrder::ScriptKey(Script);
				return Info->serializedName.empty() ? "~" + Info->displayName : Info->serializedName;
			}
		};

		struct SectionBinding : SectionSpec {
			SectionBinding() = default;
			explicit SectionBinding(const SectionSpec& spec) : SectionSpec(spec) {}
			std::vector<RowBinding> Rows;
			InspectorExtras Extras;
			InspectorScriptStatus Status;
			int CustomRow = -1, FirstEffect = -1, PreviewRow = -1, TextureRow = -1;
			bool MixedTexture = false;
			std::string AssetSection;
			bool CanRevert = false, Removed = false;
			const std::string& Title() const {
				if (!AssetSection.empty()) return AssetSection;
				return Script.empty() ? Info->displayName : Script;
			}
			std::filesystem::path Source;
		};

		class InspectorPanel final : public Panel {
		public:
			explicit InspectorPanel(ShellHost& host) : Panel(host), m_Grid(k_GridFirst, Kit::PropertyGrid::Capacity::Large) {
				m_Grid.Changed = [this] { m_Host.Invalidate(); };
				m_Grid.LabelWidth = 150;
				m_Grid.RowHeight = 25;
				m_Grid.FontSize = 14;
				m_Grid.HeaderHeight = 28;
				m_Grid.BoldHeaders = true;
				m_Grid.SectionMoved = [this](int s, int target) { MoveSection(s, target); };
				m_Grid.SectionToggled = [this](int s, bool on) {
					if (auto* scene = SystemScene(s)) {
						const auto name = m_Sections[s].Script;
						EditSystems(*scene, [&] { return scene->SetSceneSystemEnabled(name, on); });
					}
				};
				m_Grid.Footer = [this](WidgetTree& tree, Key parent) {
					if (m_Asset.Prefab) { BuildFooter(tree, parent); return; }
					if (!m_Asset.File.empty()) return;
					auto& context = m_Host.Context();
					if (context.IsSceneSelected() && context.GetEditedScene()) BuildSystemFooter(tree, parent, *context.GetEditedScene());
					else BuildFooter(tree, parent);
				};
				// One undo step per edit gesture: the values when it began, and when it ended.
				m_Grid.EditBegan = [this](int s, int r) {
					if (Extra(s, r)) { m_Sections[s].Extras.Pending = false; return; }
					if (IsCanvas(s)) { m_Canvas.Pending = false; return; }
					if (!m_Asset.File.empty()) { m_Asset.Editing = true; return; }
					m_EditSection = s;
					m_EditRow = r;
					m_EditBefore = Capture(s, r);
				};
				m_Grid.EditEnded = [this](int s, int r) {
					if (Extra(s, r)) {
						if (m_Sections[s].Extras.Pending) CommitExtra(s, r);
						m_Sections[s].Extras.Pending = false;
						return;
					}
					if (IsCanvas(s)) {
						if (m_Canvas.Pending) m_Canvas.Invoke(r, m_Grid.Sections[s].Rows[r]);
						m_Canvas.Pending = false;
						m_Signature.clear();
						return;
					}
					if (!m_Asset.File.empty()) FinishAssetEdit();
					else FinishEdit(s, r);
					m_EditSection = m_EditRow = -1;
				};
				m_Grid.CaptureColors = Kit::PropertyGrid::CaptureWindowColors;
				m_Grid.Evaluate = ExpressionEvaluator::Evaluate;
				m_Grid.ColorMenu = [this](int s, int r, float x, float y) { OpenColorMenu(s, r, x, y); };
				m_Grid.ValueChanged = [this](int s, int r, int component) {
					if (Extra(s, r)) m_Sections[s].Extras.Pending = true;
					else if (IsCanvas(s)) m_Canvas.Pending = true;
					else Write(s, r, component);
				};
				m_Grid.ActionRequested = [this](int s, int r) {
					if (size_t(s) < m_Sections.size() && m_Sections[s].Removed) { ResetInherited(s); return; }
					if (size_t(s) < m_Sections.size() && r >= 0 && m_Sections[s].CustomRow == r) {
						OpenPackageInspector(s);
						return;
					}
					if (Extra(s, r)) { CommitExtra(s, r); return; }
					if (IsCanvas(s)) {
						Rect anchor;
						m_Host.Context().GetDocument()->GetBounds(m_Grid.ActionKey(s, r), anchor);
						m_Canvas.Invoke(r, m_Grid.Sections[s].Rows[r], anchor);
						return;
					}
					if (CompositeAction(s, r)) return;
					if (size_t(s) < m_Sections.size()) SourceClicked(m_Grid.ActionKey(s, r), m_Sections[size_t(s)].Source);
				};
				m_Grid.SectionExpanded = [this](int s, bool expanded) {
					if (!m_Asset.File.empty() || size_t(s) >= m_Sections.size()) return;
					const auto& section = m_Sections[size_t(s)];
					m_Expanded[section.OrderKey()] = expanded;
				};
				m_Grid.SectionMenu = [this](int s, float x, float y) { OpenSectionMenu(s, x, y); };
				m_Grid.PickRequested = [this](int s, int r) { OpenPicker(s, r); };
				m_Grid.AssetDropped = [this](int s, int r, Key source) {
					if (source && source == m_DraggedComponent.Source) DropComponent(s, r);
					else if (source == m_Host.DraggedEntity.Source) DropEntity(s, r, source);
					else DropAsset(s, r);
				};
				m_Grid.ReferenceClicked = [this](int s, int r) { RevealReference(s, r); };
				m_Grid.ReferenceMenu = [this](int s, int r, float x, float y) { OpenReferenceMenu(s, r, x, y); };
			}

			void Build(WidgetTree& tree, Key content) override {
				const Kit::Palette& palette = m_Host.Palette();
				Widget column = MakeWidget(k_Column, content, Kind::Column);
				column.Background = palette.PanelFill();
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				const EntityHandle selected = context.GetSelection();
				if (scene && !context.SelectedAsset().empty()) RefreshAsset(*scene);
				if (scene && (m_Asset.Prefab || context.IsSceneSelected() || scene->IsValid(selected))) {
					column.Options |= DropTarget;
					column.DragGroup = k_AssetDragGroup;
				}
				tree.Add(column);
				if (scene && !context.SelectedAsset().empty()) {
					if (!m_Asset.File.empty()) {
						ShowAssetHeader(tree);
						auto path = Path::FromUtf8(m_Asset.File);
						auto ext = Path::ToUtf8(path.extension());
						std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
						if (m_Asset.Count == 1 && (ext == ".md" || ext == ".markdown")) {
							auto scroll = MakeWidget(k_Markdown, k_Column, Kind::Scroll);
							scroll.Padding = 12;
							tree.Add(scroll);
							BuildMarkdown(tree, scroll.Id, path);
							return;
						}
						BuildGrid(tree);
						if (m_Asset.Kind == AssetKind::Texture) {
							auto open = MakeWidget(k_OpenSprite, k_Column, Kind::Button);
							open.Height = 30;
							open.Radius = 4;
							open.FontSize = 14.5f;
							open.Background = palette.Surface;
							open.Foreground = palette.Text;
							tree.Add(open, "Open Sprite Editor");
						}
						return;
					}
				}
				if (scene && context.IsSceneSelected()) {
					BuildSceneInspector(tree);
					return;
				}
				if (!scene || selected == entt::null || !scene->IsValid(selected)) {
					// As the editor's empty Inspector: a pointer, a title and a hint, centered near the top.
					Widget empty = MakeWidget(k_Empty, k_Column, Kind::Column);
					empty.Padding = 24;
					empty.Gap = 8;
					empty.Height = -1;
					tree.Add(empty);
					Widget box = MakeWidget(k_TypeIconBox, k_Empty, Kind::Stack);
					box.Height = 30;
					tree.Add(box);
					Kit::AddIcon(tree, k_EmptyIcon, k_TypeIconBox, EditorIcons::Get("pointer", 26, Kit::Icons::Target), 26, palette.Text);
					Widget text = MakeLabel(k_EmptyText, k_Empty, palette.Text, 14);
					text.Width = 0;
					text.Align = TextAlign::Center;
					tree.Add(text, "No entity or asset selected");
					Widget hint = MakeLabel(k_EmptyHint, k_Empty, palette.MutedText, 13.5f);
					hint.Width = 0;
					hint.Align = TextAlign::Center;
					hint.Overflow = TextOverflow::Wrap;
					tree.Add(hint, "Choose an entity in Entities or an asset in Project.");
					return;
				}
				auto& registry = scene->GetRegistry();
				// The editor's entity header: type icon, enabled tick, the name across, and the options button.
				Widget header = MakeWidget(k_Header, k_Column, Kind::Row);
				const float fieldHeight = 24;
				header.Height = fieldHeight + 12;
				header.Padding = 6;
				header.Gap = 7;
				header.AlignY = .5f;
				header.Background = palette.PanelFill();
				tree.Add(header);
				Widget iconBox = MakeWidget(k_TypeIconBox, k_Header, Kind::Stack);
				iconBox.Width = iconBox.Height = 18;
				iconBox.AlignY = .5f;
				tree.Add(iconBox);
				uint32_t iconColor = 0;
				const Kit::Icon typeIcon = EntityIcon(*scene, selected, palette, iconColor, 17);
				Kit::AddIcon(tree, k_TypeIcon, k_TypeIconBox, typeIcon, 17, iconColor ? iconColor : palette.Text);
				Widget enabled = MakeWidget(k_Enabled, k_Header, Kind::Checkbox);
				enabled.Width = enabled.Height = 16;
				enabled.AlignY = .5f;
				enabled.Value = registry.any_of<DisabledTag>(selected) ? 0.f : 1.f;
				Kit::AddTip(tree, enabled, {}, "Enabled", "Entity enabled");
				const size_t selectedCount = m_Host.Context().GetSelectedEntities().size();
				Widget name = MakeWidget(k_Name, k_Header, Kind::TextField);
				name.Height = fieldHeight;
				name.AlignY = .5f;
				name.FontSize = m_Grid.FontSize;
				name.Background = m_Grid.FieldColor;
				name.Foreground = palette.Text;
				name.Radius = palette.IsPill() ? fieldHeight * .5f : 3;
				name.Padding = 7;
				name.BorderWidth = palette.IsPill() ? -1.f : 1.f;
				name.BorderColor = palette.Line;
				const bool editingName = m_Host.Context().GetDocument()->FocusedField() == k_Name;
				const auto shared = SharedName(*scene, m_Host.Context().GetSelectedEntities());
				if (!shared && !editingName) name.Foreground = palette.MutedText;
				std::string detail = selectedCount > 1 ? std::to_string(selectedCount) + " entities selected: shared components, edits apply to all"
					: "ID " + EntityKey(*scene, selected);
				if (scene->GetEntityOrigin(selected) == EntityOrigin::Runtime) detail += "  \xC2\xB7  created in this session";
				tree.Add(name, editingName ? m_NameDraft : !shared ? std::string(k_MixedName) : shared->empty() ? EntityName(*scene, selected) : *shared,
					"Entity name", detail);
				Widget options = MakeWidget(k_Options, k_Header, Kind::Button);
				options.Width = options.Height = fieldHeight;
				options.AlignY = .5f;
				options.Background = 0x00000001;
				options.Radius = palette.IsPill() ? fieldHeight * .5f : 4;
				options.Padding = 0;
				options.BorderWidth = -1;
				Kit::AddTip(tree, options, {}, "Entity options", "Entity options");
				Kit::AddIcon(tree, k_OptionsIcon, k_Options, EditorIcons::Get("settings", 15, Kit::Icons::Gear), 15, palette.MutedText);
				if (selectedCount > 1) {
					auto summary = MakeLabel(k_SelectionSummary, k_Column, palette.MutedText, 13.5f);
					summary.Width = 0;
					summary.Height = 22;
					summary.Padding = 10;
					tree.Add(summary, std::to_string(selectedCount) + " entities selected");
				}
				if (selectedCount == 1 && selected == m_Overrides.Target) BuildPrefabBar(tree);
				BuildGrid(tree);
			}

			bool HandleGroup(const UI::Event& e) {
				using Command = InspectorGroups::Command;
				const auto it = m_Groups.Controls.find(e.Id);
				if (it == m_Groups.Controls.end()) return false;
				const auto control = it->second;
				const int s = control.Section, r = control.Row;
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[s].Rows.size()) return true;
				const auto& section = m_Sections[s];
				auto& context = m_Host.Context();
				if (control.Op == Command::Fold) {
					const auto& d = *section.Rows[r].Descriptor;
					if (e.Type == EventType::Click) {
						m_Grid.FinishEdit();
						if (!m_Groups.Closed.erase(control.Group)) m_Groups.Closed.insert(control.Group);
						// A closed list has no entry rows.
						if (section.Rows[r].Inline) RebuildRows();
						m_Host.Invalidate();
					} else if (e.Type == EventType::ContextMenu && d.Metadata.ResetSectionFn && section.Info && section.Info->IsModuleActive()) {
						const std::string label = "Reset " + d.Metadata.HeaderContent + " to defaults";
						m_Host.OpenContextMenu({ Kit::MenuItem(label, [this, label, reset = d.Metadata.ResetSectionFn,
							info = section.Info, revision = m_LayoutRevision, selection = m_SeenSelection, scene = m_SeenScene] {
							auto& context = m_Host.Context();
							if (m_LayoutRevision != revision || context.GetSelectionRevision() != selection || context.GetSceneRevision() != scene) return;
							EditComponents(label, [&](Scene& world, EntityHandle handle) {
								auto entity = world.GetEntity(handle);
								if (!info->has(entity)) return false;
								reset(entity);
								return true;
							});
						}) }, e.X, e.Y);
					}
					return true;
				}
				if (m_Asset.File.empty() && (context.GetSelectionRevision() != m_SeenSelection || context.GetSceneRevision() != m_SeenScene)) return true;
				if (control.Op >= Command::ListAdd) { HandleList(control, e); return true; }
				if (control.Op == Command::IconToggle) {
					const auto& row = section.Rows[r];
					if (row.Editable && e.Type == EventType::Click) {
						auto next = row.Last;
						next.BoolValue = m_Grid.Sections[s].Rows[r].Mixed || !next.BoolValue;
						CommitProperty(s, r, next);
					}
					return true;
				}
				if (control.Op == Command::DropTexture) {
					if (e.Type == EventType::Drop) DropAsset(s, r);
					return true;
				}
				if (e.Type != (control.Op == Command::Toggle ? EventType::Change : EventType::Click)) return true;
				if (control.Op == Command::Log) { m_Host.FocusPanel("Log"); return true; }
				Entity entity = Selected();
				if (!entity.IsValid()) return true;
				if (control.Op == Command::Retry) {
					if (!entity.HasComponent<ScriptComponent>()) return true;
					const auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
					for (size_t i = 0; i < scripts.size(); ++i) {
						if (scripts[i].GetType() != ScriptType::Native || scripts[i].GetClassName() != section.Script) continue;
						if (!ScriptSystem::RetryNativeScript(entity, i)) m_Host.ShowStatus("Script retry failed. See Log.", StatusTone::Warning);
						m_Signature.clear();
						m_Host.Invalidate();
						break;
					}
					return true;
				}
				using PP = PostProcessing2DComponent;
				using Effect = PostProcessingEditing::Action;
				if (section.FirstEffect < 0 || !entity.HasComponent<PP>() || (!m_Asset.Prefab && context.GetSelectedEntities().size() != 1)) return true;
				const size_t index = size_t(r - section.FirstEffect);
				const auto edit = control.Op == Command::Toggle ? Effect::Toggle : control.Op == Command::Up ? Effect::Up
					: control.Op == Command::Down ? Effect::Down : Effect::Remove;
				if (PostProcessingEditing::CanApply(edit, index, entity.GetComponent<PP>().EffectCount())) {
					EditComponents(edit == Effect::Toggle ? "Toggle effect" : edit == Effect::Remove ? "Remove effect" : "Move effect",
						[edit, index](Scene& world, EntityHandle handle) {
							PostProcessingEditing::Apply(world.GetEntity(handle).GetComponent<PP>(), edit, index);
							return true;
						});
				}
				return true;
			}

			void BuildGrid(WidgetTree& tree) {
				const size_t first = tree.Count();
				m_Groups.Begin();
				const auto selected = Selected();
				m_Grid.Build(tree, k_Column, Kit::Icons::None,
					[&](WidgetTree& widgets, Key parent, int s, int r) {
						return m_Groups.Before(widgets, parent, m_Host.Palette(), m_Grid, s, r, m_Sections[s], selected);
					});
				m_Groups.Finish(tree, first);
				for (size_t i = 0; i < m_Particles.size(); ++i)
					m_Particles[i].Draw(tree, m_Grid, first, k_GridFirst - (i + 1) * 1'000'000);
				// Only scene reference fields accept a hierarchy row or a component's header. A prefab-valued EntityRef is drawn as an asset.
				if (const bool component = m_DraggedComponent.Source != 0; component || m_Host.DraggedEntity.Source) {
					std::unordered_set<Key> references;
					for (size_t s = 0; s < m_Sections.size(); ++s) {
						const auto& rows = m_Sections[s].Rows;
						for (size_t r = 0; r < rows.size(); ++r)
							if (rows[r].Editable && (component ? TakesDraggedComponent(*rows[r].Descriptor) : IsSceneReference(rows[r].Descriptor->Type)))
								references.insert(m_Grid.RowKey(int(s), int(r)) + 6);
					}
					for (auto& widget : tree.MutableNodes().subspan(first))
						if (references.contains(widget.Id)) widget.DragGroup = component ? k_ComponentDragGroup : k_EntityDragGroup;
				}
			}

			void BuildPopup(WidgetTree& tree, Key overlay) override {
				m_Grid.BuildPopup(tree, overlay);
				BuildAddPopup(tree, overlay);
				m_EntityPicker.Build(tree, overlay);
			}

			void HandleKeys(Document& doc, const Kit::Keys& keys) override {
				m_EntityPicker.HandleKeys(keys);
				m_Toggle = keys.Ctrl();
				m_Extend = keys.Shift();
				for (auto& ps : m_Particles) ps.Snap = keys.Ctrl();
				if (keys.WasPressed(Kit::KeyCode::Backspace)) DeleteHoveredStop(doc);
			}

			bool DeleteHoveredStop(Document& doc) {
				if (doc.FocusedField()) return false;
				for (auto& ps : m_Particles) {
					if (ps.Section < 0 || ps.RampRow < 0 || doc.Hovered() != m_Grid.FieldKey(ps.Section, ps.RampRow)) continue;
					if (ps.StopCount() > 1 && !ps.Drag) {
						ps.DeleteStop();
						CommitExtra(ps.Section, ps.RampRow);
					}
					return true;
				}
				return false;
			}

			void AfterRebuild() override {
				m_EntityPicker.Focus(*m_Host.Context().GetDocument());
				if (m_AddFocus) { m_Host.Context().GetDocument()->SetFocus(k_AddSearch); m_AddFocus = false; }
			}

			void OnSceneLoaded() override {
				m_EntityPicker.Close();
				m_Curve.Close();
				m_DragGraph = 0;
				FinishAssetEdit();
				m_Asset = {};
				m_Overrides = {};
				m_AddOpen = m_AddFocus = m_EditingName = false;
				ClearSections();
				m_ScriptFields.clear();
				m_SystemBefore.reset();
				m_Signature.clear();
				m_Grid.Sections.clear();
			}

			void FinishEdits() override {
				// Shortcuts run before the document delivers blur. Submit the draft while its entity is still selected.
				Document& document = *m_Host.Context().GetDocument();
				const Key field = document.FocusedField();
				if (field == k_Name || m_Grid.Owns(field)) HandleEvent(document, { field, EventType::Submitted });
				m_Grid.FinishEdit(true);
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (m_EntityPicker.HandleEvent(document, e)) return true;
				if (HandleGroup(e)) return true;
				for (auto& ps : m_Particles) {
					const int s = ps.Section;
					if (s < 0) continue;
					if (ps.Handle(m_Host, document, m_Grid, e,
						[this, s](int row) { CommitExtra(s, row); },
						[this] { m_Signature.clear(); m_Host.Invalidate(); },
						[this, s](int row) { DropAsset(s, row); },
						[this, revision = m_LayoutRevision] {
							return revision == m_LayoutRevision && m_Host.Context().GetSelectionRevision() == m_SeenSelection
								&& m_Host.Context().GetSceneRevision() == m_SeenScene;
						})) return true;
				}
				if (HandleGraph(document, e)) return true;
				// Enter commits the field. The next Ctrl+Z belongs to the scene, not the submitted text.
				if (e.Type == EventType::Submitted && (e.Id == k_Name || m_Grid.Owns(e.Id)) && document.FocusedField() == e.Id)
					document.SetFocus(0);
				Scene* scene = m_Host.Context().GetEditedScene();
				const EntityHandle selected = m_Host.Context().GetSelection();
				if (e.Id == k_PrefabReveal || e.Id == k_PrefabApply || e.Id == k_PrefabRevert) {
					if (e.Type == EventType::Click && m_Overrides.Target == selected && !m_Overrides.Path.empty()) {
						if (e.Id == k_PrefabReveal) {
							m_Host.FocusPanel("Project");
							m_Host.RunCommand("project.reveal " + m_Overrides.Path);
						}
						else ChangeOverrides(selected, e.Id == k_PrefabApply);
					}
					return true;
				}
				if (e.Id >= k_MarkdownFirst && e.Id < k_MarkdownEnd && e.Type == EventType::Link) {
					std::string_view url;
					if (document.GetLink(e.Id, uint32_t(e.Value), url) && (url.starts_with("https://") || url.starts_with("http://")))
						Platform::OpenUrl(std::string(url));
					return true;
				}
				if (e.Id == k_RetryPreview && m_Asset.Kind == AssetKind::Texture) {
					if (e.Type == EventType::Click) {
						EditorIcons::ForgetFailedThumbnail(Path::FromUtf8(m_Asset.File));
						m_Asset.Reload = true;
						m_Host.Invalidate();
					}
					return true;
				}
				if (e.Id == k_OpenSprite && m_Asset.Kind == AssetKind::Texture) {
					if (e.Type == EventType::Click) m_Host.RunCommand("window.sprite");
					return true;
				}
				if (!m_Asset.File.empty() && (e.Id == k_AssetOpen || e.Id == k_AssetReveal)) {
					if (e.Type == EventType::Click) {
						if (e.Id == k_AssetOpen) m_Host.RunCommand("project.open.selected");
						else if (!Platform::RevealInFileManager(Path::FromUtf8(m_Asset.File)))
							m_Host.ShowStatus("Could not reveal " + m_Asset.Name, StatusTone::Warning);
					}
					return true;
				}
				if (e.Type == EventType::Drop && e.Id == k_Column) {
					DropScripts();
					return true;
				}
				if (e.Id == k_Enabled && e.Type == EventType::Change) {
					if (scene && selected != entt::null && scene->IsValid(selected)) {
						const bool on = e.Value > .5f;
						const std::vector<EntityHandle> targets = m_Host.Context().GetSelectedEntities();
						m_Host.Context().RecordStructure((on ? "Enable " : "Disable ") + Subject(), targets, [&] {
							for (const EntityHandle target : targets) if (scene->IsValid(target)) scene->GetEntity(target).SetEnabled(on);
							return targets;
						});
					}
					m_Host.Invalidate();
					return true;
				}
				if (e.Id == k_Name) {
					std::string_view text;
					if (e.Type == EventType::Focus) {
						m_EditingName = true;
						m_NameEdited = false;
						// The click that ends the edit may select something else: the typed name still belongs to these.
						m_NameTargets = m_Host.Context().GetSelectedEntities();
						m_NameScene = m_Host.Context().GetSceneRevision();
						m_NameDraft = document.GetText(k_Name, text) ? std::string(text) : std::string();
						if (m_NameDraft == k_MixedName) { m_NameDraft.clear(); document.SetText(k_Name, {}); }
					}
					else if (e.Type == EventType::Edited) {
						m_EditingName = m_NameEdited = true;
						if (document.GetText(k_Name, text)) m_NameDraft = std::string(text);
					}
					else if ((e.Type == EventType::Submitted || e.Type == EventType::Blur) && m_EditingName) {
						m_EditingName = false;
						if (m_NameEdited && scene && m_NameScene == m_Host.Context().GetSceneRevision()) Rename(*scene, m_NameTargets, m_NameDraft);
						m_NameEdited = false;
						m_Host.Invalidate();
					}
					return true;
				}
				if (e.Id >= k_AddPopup && e.Id < k_AddPopup + 20 + Key(m_AddRowsShown.size()) * 5) { HandleAddEvent(document, e); return true; }
				if (e.Id == k_AddComponent && e.Type == EventType::Click) {
					OpenAddPopupAtButton();
					return true;
				}
				if (e.Id == k_Options && e.Type == EventType::Click) {
					Rect bounds;
					if (document.GetBounds(k_Options, bounds)) OpenEntityOptions(bounds.X + bounds.Width - 220, bounds.Y + bounds.Height);
					return true;
				}
				if (e.Type == EventType::DragStart) {
					for (size_t s = 0; s < m_Sections.size(); ++s) {
						if (e.Id != m_Grid.HeaderKey(int(s)) || !m_Grid.Sections[s].DragGroup) continue;
						m_DraggedComponent = { e.Id, scene ? scene->GetEntityPersistentID(selected) : 0, int(s) };
						m_Host.Invalidate();
						return true;
					}
				}
				if ((e.Type == EventType::DragEnd || e.Type == EventType::DragCancel) && e.Id && e.Id == m_DraggedComponent.Source) {
					m_DraggedComponent = {};
					m_Host.Invalidate();
					return true;
				}
				return m_Grid.HandleEvent(document, e);
			}

			void Update(Document& document, float dt) override {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				const EntityHandle selected = context.GetSelection();
				const bool valid = scene && selected != entt::null && scene->IsValid(selected);
				if (const auto count = ScriptSystem::GetCompletedRebuildCount(); count != m_SeenRebuild) {
					m_SourceVersion = ~0ull;
					m_SeenRebuild = count;
					m_Signature.clear();
					if (m_Asset.Kind == AssetKind::DataAsset) m_Asset.Reload = true;
				}
				if (context.GetSelectionRevision() != m_SeenSelection || context.GetSceneRevision() != m_SeenScene) {
					m_EntityPicker.Close();
					m_LastSourceKey = 0;
					m_DragGraph = 0;
					m_Grid.FinishEdit(context.GetSelectionRevision() != m_SeenSelection);
					if (m_SeenSelection != context.GetSelectionRevision()) { m_ListenerSelection = {}; m_Renderer.Page = 0; m_Particles = {}; m_Groups.Selected = {}; }
					m_SeenSelection = context.GetSelectionRevision();
					m_SeenScene = context.GetSceneRevision();
					m_Signature.clear();
					m_Host.Invalidate();
				}
				if (!m_Asset.File.empty() && context.SelectedAsset().empty()) {
					FinishAssetEdit();
					m_Asset = {};
					ClearSections();
					m_Grid.Sections.clear();
					m_Signature.clear();
					document.SetScroll(k_GridFirst, 0);
				}
				if (scene && !context.SelectedAsset().empty()) {
					if ((m_AssetPoll -= dt) <= 0) {
						m_AssetPoll = .5f;
						if (!m_Asset.File.empty() && m_Asset.ChangedOnDisk()) m_Asset.Reload = true;
					}
					if (m_Asset.Reload) m_Host.Invalidate();
					RefreshAsset(*scene);
				}
				else if (scene && context.IsSceneSelected()) RefreshSystems(*scene, dt);
				else if (valid) Refresh(*scene, selected, dt);
				else if (!m_Sections.empty()) { ClearSections(); m_ScriptFields.clear(); m_Grid.Sections.clear(); m_Host.Invalidate(); }
				UpdateGraphs(document);
				for (auto& ps : m_Particles) if (ps.Section >= 0) ps.Update(document, m_Grid);
				m_Grid.Update(document, dt);
				if (m_AddOpen && m_AddSystems != context.IsSceneSelected()) CloseAddPopup();
				if (m_AddOpen && m_AddWindow.Update(document)) m_Host.Invalidate();
				if (m_AddFolds.Active() && m_AddFolds.Update(document, dt)) m_Host.Invalidate();
			}

			void Apply(const Kit::Palette& palette) override {
				m_Grid.Apply(palette);
				// The circle reveals assets in Project and picks scene entities.
				m_Grid.PickIcon = EditorIcons::Get("circle_dot", 20, Kit::Icons::Target);
				m_Grid.PipetteIcon = EditorIcons::Get("pipette", 20);
				m_Grid.EntityIcon = EditorIcons::Get("entity", 20, Kit::Icons::Cube);
				m_Grid.AssetIcon = EditorIcons::Get("ui_file", 20, Kit::Icons::File);
				// Section icons and tints follow the theme and UI scale: rebuild the sections.
				m_Signature.clear();
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				if (!m_Asset.File.empty()) {
					parts.emplace_back("asset.name:" + m_Asset.Name, k_AssetHeader + 4);
					parts.emplace_back("asset.open", k_AssetOpen);
					parts.emplace_back("asset.reveal", k_AssetReveal);
					parts.emplace_back("asset.preview", k_AssetHeader + 10);
					if (m_Asset.Kind == AssetKind::Texture) {
						parts.emplace_back("asset.sprite", k_OpenSprite);
						if (!m_Asset.Preview) parts.emplace_back("asset.retry", k_RetryPreview);
					}
				}
				ListGroupParts(parts);
				parts.emplace_back("inspector.name", k_Name);
				parts.emplace_back("inspector.enabled", k_Enabled);
				parts.emplace_back("inspector.add", k_AddComponent);
				if (m_AddOpen) {
					parts.emplace_back("inspector.addwindow", k_AddPopup);
					parts.emplace_back("inspector.addgrip", k_AddHandle + 1);
					parts.emplace_back("inspector.addsearch", k_AddSearch);
				}
				parts.emplace_back("inspector.options", k_Options);
				parts.emplace_back("prefab.reveal", k_PrefabReveal);
				parts.emplace_back("prefab.apply", k_PrefabApply);
				parts.emplace_back("prefab.revert", k_PrefabRevert);
				for (size_t s = 0; s < m_Sections.size(); ++s) {
					const auto& binding = m_Sections[s];
					const std::string& title = binding.Title();
					if (!m_Sections[s].Source.empty())
						parts.emplace_back((binding.System ? "system.source:" : "source:") + Path::ToUtf8(binding.Source.filename()), m_Grid.ActionKey(int(s), 0));
					parts.emplace_back("section:" + title, m_Grid.HeaderKey(int(s)));
					parts.emplace_back("grip:" + title, m_Grid.GripKey(int(s)));
					parts.emplace_back("more:" + title, m_Grid.MenuKey(int(s)));
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
						if (binding.CustomRow == int(r)) {
							parts.emplace_back("custom:" + title, m_Grid.ActionKey(int(s), int(r)));
							continue;
						}
						if (Extra(int(s), int(r))) {
							const auto& p = m_Grid.Sections[s].Rows[r];
							const auto name = "extra:" + title + "." + (p.Name.empty() ? p.ActionLabel : p.Name);
							const auto key = !p.ActionLabel.empty() ? m_Grid.ActionKey(int(s), int(r)) :
								p.Type == GridType::Entity ? m_Grid.PickKey(int(s), int(r)) :
								p.Type == GridType::Enum || p.Type == GridType::Bool ? m_Grid.RowKey(int(s), int(r)) + 5 :
								m_Grid.FieldKey(int(s), int(r));
							parts.emplace_back(name, key);
							continue;
						}
						if (IsCanvas(int(s))) {
							const auto& p = m_Grid.Sections[s].Rows[r];
							const Key key = !p.ActionLabel.empty() ? m_Grid.ActionKey(int(s), int(r)) :
								p.Type == GridType::Enum || p.Type == GridType::Bool ? m_Grid.RowKey(int(s), int(r)) + 5 :
								m_Grid.FieldKey(int(s), int(r));
							parts.emplace_back("widget:" + (p.Name.empty() ? p.ActionLabel : p.Name), key);
							continue;
						}
						if (binding.Rows[r].Slot.More) continue;
						const PropertyDescriptor& d = *m_Sections[s].Rows[r].Descriptor;
						const std::string base = title + "." + d.Name;
						if (binding.Rows[r].Slot.Row >= 0 && binding.Rows[r].Slot.Starts())
							parts.emplace_back("entry:" + title + "." + binding.Rows[binding.Rows[r].Slot.Row].Descriptor->Name + "[" + std::to_string(binding.Rows[r].Slot.Index) + "]",
								m_Grid.RowKey(int(s), int(r)) + InspectorGroups::GripPart);
						if (d.Type == EngineType::Color) parts.emplace_back("color:" + base, m_Grid.RowKey(int(s), int(r)) + 5);
						parts.emplace_back("label:" + base, m_Grid.ScrubKey(int(s), int(r)));
						if (d.Type == EngineType::Graph) parts.emplace_back("graph.edit:" + base, m_Grid.ActionKey(int(s), int(r)));
						if (IsAssetType(d.Type) || IsSceneReference(d.Type)) {
							parts.emplace_back("ref:" + base, m_Grid.RowKey(int(s), int(r)) + 6);
							parts.emplace_back("pick:" + base, m_Grid.PickKey(int(s), int(r)));
							parts.emplace_back("reveal:" + base, m_Grid.RevealKey(int(s), int(r)));
						}
						const int components = d.Type == EngineType::Vec2 || d.Type == EngineType::IntVec2 ? 2
							: d.Type == EngineType::Vec3 || d.Type == EngineType::IntVec3 ? 3
							: d.Type == EngineType::Vec4 || d.Type == EngineType::IntVec4 ? 4 : 1;
						for (int c = 0; c < components; ++c) {
							parts.emplace_back("field:" + base + (components > 1 ? "." + std::to_string(c) : std::string()), m_Grid.FieldKey(int(s), int(r), c));
							if (components > 1) parts.emplace_back("axis:" + base + "." + std::to_string(c), m_Grid.ScrubKey(int(s), int(r), c));
						}
					}
				}
			}

			void ListGroupParts(std::vector<std::pair<std::string, Key>>& parts) const {
				using Command = InspectorGroups::Command;
				for (const auto& [key, control] : m_Groups.Controls) {
					const char* name = control.Op == Command::ListAdd ? "list.add:" : control.Op == Command::ListRemove ? "list.remove:"
						: control.Op == Command::ListMore ? "list.more:" : control.Op == Command::Fold ? "fold:" : nullptr;
					if (name) parts.emplace_back(name + control.Group, key);
				}
			}

			// Test hook: sets a property by "<Component>.<Field>" through the same path as an edit in the grid.
			bool RunCommand(std::string_view command) override {
				if (command == "inspector.scroll end") {
					auto& document = *m_Host.Context().GetDocument();
					UI::ScrollMetrics scroll{};
					return document.GetScroll(m_Grid.First(), scroll) && document.SetScroll(m_Grid.First(), scroll.Limit);
				}
				if (command == "inspector.view normal" || command == "inspector.view detailed") {
					SetComponentView(command.ends_with("detailed"));
					return true;
				}
				if (command == "inspector.deletestop") return DeleteHoveredStop(*m_Host.Context().GetDocument());
				if (command.starts_with("inspector.graph ")) return m_Curve.Command(command.substr(16));
				if (command.starts_with("inspector.edit ")) {
					for (size_t s = 0; s < m_Sections.size(); ++s)
						for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
							const auto* d = m_Sections[s].Rows[r].Descriptor;
							if (d && (d->Name == command.substr(15) || d->DisplayName == command.substr(15)))
								return CompositeAction(int(s), int(r));
						}
					return false;
				}
				if (command == "inspector.asset.refresh") {
					if (!m_Asset.File.empty()) {
						m_Asset.Reload = true;
						m_Host.Invalidate();
					}
					return true;
				}
				if (m_Asset.Prefab && command.starts_with("inspector.")) {
					if (command.starts_with("inspector.move ")) return false;
					for (int i = 0; i < int(m_Sections.size()); ++i) {
						const auto& section = m_Sections[i];
						if (command == "inspector.remove " + section.Title()) return RemovePrefabSection(i);
						if (command == "inspector.revert " + section.Title() || command == "inspector.restore " + section.Title())
							return ResetInherited(i);
					}
				}
				if (!m_Asset.Prefab && !m_Asset.File.empty() && command.starts_with("inspector.") && !command.starts_with("inspector.set ")) return false;
				if (command == "inspector.addmenu") { OpenAddPopupAtButton(); return true; }
				// "inspector.move <Component> <Target>": the reorder a grip drag makes; "inspector.menu <Component>" opens its menu.
				if (command.starts_with("inspector.move ") || command.starts_with("inspector.menu ")) {
					const std::string args(command.substr(15));
					int from = -1, to = -1;
					for (size_t s = 0; s < m_Sections.size(); ++s) {
						const auto& binding = m_Sections[s];
						const std::string& title = binding.Title();
						if (args.starts_with(title + (command.starts_with("inspector.menu") ? "" : " "))) from = int(s);
						if (args.size() > title.size() && args.ends_with(" " + title)) to = int(s);
					}
					if (command.starts_with("inspector.menu ")) {
						Rect bounds;
						if (from >= 0 && m_Host.Context().GetDocument()->GetBounds(m_Grid.MenuKey(from), bounds)) OpenSectionMenu(from, bounds.X, bounds.Y + bounds.Height);
					}
					else if (from >= 0 && to >= 0) MoveSection(from, to);
					return true;
				}
				// Test hooks of the Add Component popup: open a category, add the first match of the search.
				if (command.starts_with("inspector.addexpand ")) { m_AddExpanded.insert(std::string(command.substr(20))); m_Host.Invalidate(); return true; }
				if (command == "inspector.addfirst") {
					for (const AddRow& r : AddRows())
						if (r.Entry >= 0 && m_AddCategories[size_t(r.Category)].Entries[size_t(r.Entry)].Enabled) { RunAddRow(r); break; }
					return true;
				}
				if (command.starts_with("inspector.search ")) { m_AddQuery = std::string(command.substr(17)); m_Host.Invalidate(); return true; }
				if (command.starts_with("inspector.add ")) {
					const std::string name(command.substr(14));
					const ComponentInfo* found = nullptr;
					SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
						if (!found && info.displayName == name && info.add) found = &info;
					});
					if (found) AddComponent(*found);
					else m_Host.ShowStatus("inspector.add: no component " + name, StatusTone::Warning);
					return true;
				}
				if (!command.starts_with("inspector.set ")) return false;
				const std::string args(command.substr(14));
				// Component names have spaces ("Transform 3D.Position 1 2 3"): the path ends at the first space after its dot.
				const size_t dot = args.find('.');
				const size_t space = args.find(' ', dot == std::string::npos ? 0 : dot);
				if (space == std::string::npos) return true;
				const std::string path = args.substr(0, space), text = args.substr(space + 1);
				for (size_t s = 0; s < m_Sections.size(); ++s)
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
						const PropertyDescriptor& d = *m_Sections[s].Rows[r].Descriptor;
						const auto& binding = m_Sections[s];
						if ((binding.Title()) + "." + d.Name != path || !binding.Rows[r].Editable || !d.Set) continue;
						if (!m_Asset.File.empty()) {
							WriteAsset(m_Sections[s].Rows[r], PropertyValue::FromString(d.Type, text));
							m_Asset.Reload = true;
							return true;
						}
						m_EditBefore = Capture(int(s), int(r));
						for (Entity& entity : Targets(int(s))) d.Set(entity, PropertyValue::FromString(d.Type, text));
						FinishEdit(int(s), int(r));
						m_Host.ShowStatus("Set " + path + " = " + text);
						return true;
					}
				m_Host.ShowStatus("inspector.set: no editable property " + path, StatusTone::Warning);
				return true;
			}

		private:
			void BuildSceneInspector(WidgetTree& tree) {
				const auto& p = m_Host.Palette();
				Widget list = MakeWidget(k_Systems, k_Column, Kind::Column);
				list.Height = -1;
				list.Padding = 14;
				list.Gap = 6;
				tree.Add(list);
				auto title = MakeLabel(k_Name, list.Id, p.Text, 15);
				title.Width = 0;
				title.Height = 21;
				tree.Add(title, "Scene: " + m_Host.Context().GetPaths().SceneName);
				auto divider = MakeWidget(k_Systems + 2, list.Id, Kind::Row);
				divider.Height = 22;
				divider.Gap = 9;
				divider.AlignY = .5f;
				tree.Add(divider);
				auto line = MakeWidget(k_Systems + 3, divider.Id, Kind::Box);
				line.Width = 15;
				line.Height = 1;
				line.AlignY = .5f;
				line.Background = p.Line;
				tree.Add(line);
				tree.Add(MakeLabel(k_Systems + 4, divider.Id, p.Text, 15), "Systems");
				line.Id = k_Systems + 5;
				line.Width = 0;
				tree.Add(line);

				BuildGrid(tree);
			}

			// A scene saved before compilation can still contain the unprefixed C# class name.
			static bool HasSystem(const Scene& scene, const std::string& name) {
				if (scene.HasSceneSystem(name)) return true;
				if (name.starts_with("type:")) return scene.HasSceneSystem(name.substr(5));
				return scene.HasSceneSystem("type:" + name);
			}

			void BuildSystemFooter(WidgetTree& tree, Key parent, Scene& scene) {
				Widget list = MakeWidget(k_Systems + 6, parent, Kind::Column);
				list.Height = -1;
				list.Padding = 14;
				tree.Add(list);
				const auto& entries = ScriptSources();
				const bool available = std::any_of(entries.begin(), entries.end(), [&](const auto& entry) {
					return entry.IsSceneSystem && !HasSystem(scene, entry.ClassName);
				});
				BuildAddButton(tree, list.Id, true, available);
			}

			Scene* SystemScene(int s) const {
				const auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene || !context.IsSceneSelected() || size_t(s) >= m_Sections.size() || !m_Sections[s].System) return nullptr;
				const auto& names = scene->GetSceneSystemClassNames();
				return size_t(s) < names.size() && names[s] == m_Sections[s].Script ? scene : nullptr;
			}

			void RefreshSystems(Scene& scene, float dt) {
				const auto& names = scene.GetSceneSystemClassNames();
				const auto& context = m_Host.Context();
				std::string signature = "systems:" + std::to_string(AssetRegistry::GetChangeVersion());
				for (const auto& name : names) signature += "|" + name;
				auto placeholder = Entity::MakeScenePlaceholder(scene);
				if (signature == m_Signature) {
					// Poll live values without replacing descriptors held by an open field editor.
					if (!context.IsPlaying() || (m_SystemPoll -= dt) > 0) return;
					m_SystemPoll = .2f;
					for (size_t s = 0; s < names.size(); ++s) {
						if (!m_Grid.Sections[s].Expanded || !scene.GetSceneSystemHandle(names[s])) continue;
						const auto fields = GetSceneSystemProperties(scene, names[s]);
						auto& rows = m_Sections[s].Rows;
						for (size_t r = 1; r < rows.size(); ++r) {
							if (m_EditSection == int(s) && m_EditRow == int(r)) continue;
							auto& row = rows[r];
							const auto field = std::find_if(fields.begin(), fields.end(), [&](const auto& d) { return d.Name == row.Descriptor->Name; });
							if (field == fields.end() || field->Type != row.Descriptor->Type) continue;
							auto value = field->Get(placeholder);
							if (value == row.Last) continue;
							row.Last = std::move(value);
							Fill(scene, placeholder, m_Grid.Sections[s].Rows[r], row);
							if (row.Inline) m_Signature.clear();
							m_Host.Invalidate();
						}
					}
					return;
				}
				m_Grid.FinishEdit(true);
				m_Signature = std::move(signature);
				ClearSections();
				m_Grid.Sections.clear();
				m_ScriptFields.clear();
				m_ScriptFields.reserve(names.size());
				for (const auto& name : names) {
					const auto type = name.starts_with("cpp:scene:") ? ScriptType::Native :
						!name.empty() && name.front() >= '0' && name.front() <= '9' ? ScriptType::Bolt : ScriptType::Managed;
					SectionSpec spec{ nullptr, name, type, false, true };
					auto& fields = m_ScriptFields.emplace_back(ScriptInspectionProperties{ spec.OrderKey(), GetSceneSystemProperties(scene, name) });
					AddScriptSection(scene, placeholder, spec, fields);
				}
				m_Host.Invalidate();
			}

			bool EditSystems(Scene& scene, const std::function<bool()>& edit) {
				auto before = SceneSystemsEditCommand::Capture(scene);
				if (!edit()) return false;
				m_Host.Context().Record(std::make_unique<SceneSystemsEditCommand>(std::move(before), SceneSystemsEditCommand::Capture(scene)));
				m_Host.Invalidate();
				return true;
			}

			Entity Selected() {
				if (m_Asset.Prefab) return m_Asset.Prefab->GetEntity(m_Asset.Root);
				Scene* scene = m_Host.Context().GetEditedScene();
				const EntityHandle handle = m_Host.Context().GetSelection();
				return scene && handle != entt::null && scene->IsValid(handle) ? scene->GetEntity(handle) : Entity::Null;
			}

			static size_t PinnedCount(const std::vector<SectionSpec>& sections) {
				return size_t(std::count_if(sections.begin(), sections.end(), [](const auto& item) { return IsTransform(*item.Info); }));
			}

			static std::vector<std::string> OrderKeys(const std::vector<SectionSpec>& sections) {
				std::vector<std::string> keys;
				keys.reserve(sections.size());
				for (const auto& item : sections) keys.push_back(item.OrderKey());
				return keys;
			}

			static bool IsScriptStruct(const std::string& className) {
				const auto* info = SceneManager::GetComponentRegistry().FindBySerializedName(className);
				return info && info->isDynamic && !info->IsBoltStruct();
			}

			// The script section shows an attached C# struct with its attributes and edits the same bytes.
			static bool ShownAsScript(const ComponentInfo& info, const Entity& entity, const std::vector<Entity>& others) {
				if (!info.isDynamic || !entity.HasComponent<ScriptComponent>()) return false;
				const auto& scripts = entity.GetComponent<ScriptComponent>().Scripts;
				const auto found = std::find_if(scripts.begin(), scripts.end(), [&](const auto& script) { return script.GetClassName() == info.serializedName; });
				if (found == scripts.end()) return false;
				// Script rows are only shared when every target has the script in the same slot.
				const auto slot = size_t(found - scripts.begin());
				return std::all_of(others.begin(), others.end(), [&](const Entity& other) {
					if (!other.HasComponent<ScriptComponent>()) return false;
					const auto& list = other.GetComponent<ScriptComponent>().Scripts;
					return slot < list.size() && list[slot].GetClassName() == info.serializedName;
				});
			}

			// Expand the shared script component before applying the saved Inspector order.
			static std::vector<SectionSpec> SectionsOf(const Entity& entity, const std::vector<Entity>& others = {}) {
				std::vector<SectionSpec> sections;
				SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
					if (info.category != ComponentCategory::Component || info.displayName == "Name" || !info.has) return;
					if (info.isDynamic && info.properties.empty()) return;
					if (!info.has(entity)) return;
					for (const Entity& other : others) if (!info.has(other)) return;
					if (ShownAsScript(info, entity, others)) return;
					if (info.typeId == typeid(ScriptComponent)) {
						const auto& scripts = entity.GetComponent<ScriptComponent>();
						for (const auto& script : scripts.Scripts)
							sections.push_back({ &info, script.GetClassName(), script.GetType() });
						for (const auto& name : scripts.ManagedComponents)
							sections.push_back({ &info, name, ScriptType::Managed, true });
					} else sections.push_back({ &info });
				});
				std::stable_partition(sections.begin(), sections.end(), [](const auto& item) { return IsTransform(*item.Info); });
				if (!entity.HasComponent<ComponentOrderComponent>()) return sections;
				const auto& saved = entity.GetComponent<ComponentOrderComponent>().Order;
				if (saved.empty()) return sections;
				const auto keys = OrderKeys(sections);
				// Earlier UI Editor scenes stored one position for the entire Scripts block.
				std::vector<std::string> expanded;
				if (std::find(saved.begin(), saved.end(), "Scripts") != saved.end()) {
					for (const auto& key : saved) {
						if (key != "Scripts") expanded.push_back(key);
						else for (size_t i = 0; i < sections.size(); ++i)
							if (!sections[i].Script.empty()) expanded.push_back(keys[i]);
					}
				}
				const auto order = ComponentOrder::Arrange(keys, expanded.empty() ? saved : expanded, PinnedCount(sections));
				if (order.size() != sections.size()) return sections;
				std::vector<SectionSpec> arranged;
				arranged.reserve(sections.size());
				for (const auto& key : order) {
					const auto index = std::find(keys.begin(), keys.end(), key) - keys.begin();
					arranged.push_back(std::move(sections[size_t(index)]));
				}
				return arranged;
			}

			// Keep sections hidden by multi-selection in each entity's own order.
			void MoveSection(int s, int target) {
				if (!m_Asset.File.empty() || size_t(s) >= m_Sections.size() || size_t(target) >= m_Sections.size() || s == target) return;
				const auto& moved = m_Sections[size_t(s)];
				const auto& anchor = m_Sections[size_t(target)];
				if (moved.System) {
					if (auto* scene = SystemScene(s); scene && SystemScene(target) == scene)
						EditSystems(*scene, [&] { return scene->MoveSceneSystem(size_t(s), size_t(target)); });
					return;
				}
				if (IsTransform(*moved.Info) || IsTransform(*anchor.Info)) return;
				const bool after = target > s;
				const auto movedKey = moved.OrderKey(), anchorKey = anchor.OrderKey();
				const auto message = "Moved " + m_Grid.Sections[size_t(s)].Title + (after ? " below " : " above ")
					+ m_Grid.Sections[size_t(target)].Title;
				const bool changed = EditComponents("Reorder Components", [&](Scene& scene, EntityHandle e) {
					Entity entity = scene.GetEntity(e);
					const auto own = SectionsOf(entity);
					const auto keys = OrderKeys(own);
					auto order = ComponentOrder::Move(keys, movedKey, anchorKey, after, PinnedCount(own));
					if (order == keys) return false;
					entity.GetOrAddComponent<ComponentOrderComponent>().Order = std::move(order);
					return true;
				});
				if (changed) m_Host.ShowStatus(message);
			}

			// Components that only some of the selected entities have: they get no section, so the footer names them.
			std::string HiddenComponents() {
				std::string names;
				Scene* scene = m_Host.Context().GetEditedScene();
				auto entities = Others();
				if (!scene || m_Asset.Prefab || entities.empty()) return names;
				entities.push_back(scene->GetEntity(m_Host.Context().GetSelection()));
				SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
					if (info.category != ComponentCategory::Component || info.displayName == "Name" || !info.has) return;
					if (info.isDynamic && info.properties.empty()) return;
					const auto count = std::count_if(entities.begin(), entities.end(), [&](const Entity& e) { return info.has(e); });
					if (count == 0 || size_t(count) == entities.size()) return;
					if (!names.empty()) names += ", ";
					names += info.displayName;
				});
				return names;
			}

			void BuildMarkdown(WidgetTree& tree, Key parent, const std::filesystem::path& path) {
				const auto& palette = m_Host.Palette();
				Key next = k_MarkdownFirst;
				Widget column = MakeWidget(next++, parent, Kind::Column);
				column.Height = -1;
				column.Gap = 8;
				tree.Add(column);
				auto text = [&](Key owner, const std::string& markup) {
					Widget label = MakeLabel(next++, owner, palette.Text, 15);
					label.Type = Kind::RichText;
					label.Width = 0;
					label.Height = -1;
					label.Overflow = TextOverflow::Wrap;
					return std::pair{ label, std::string_view(markup) };
				};
				m_Markdown.Refresh(path);
				if (!m_Markdown.Error().empty()) { auto [label, value] = text(column.Id, m_Markdown.Error()); tree.Add(label, value); return; }
				const auto blocks = MarkdownBlocks(m_Markdown, path, [](const std::filesystem::path& file, int& w, int& h) {
					return EditorIcons::Thumbnail(file, 256, &w, &h);
				});
				for (const auto& block : blocks) {
					if (next + 2 >= k_MarkdownEnd) return;
					if (!block.Columns) { auto [label, value] = text(column.Id, block.Text); tree.Add(label, value); continue; }
					Widget table = MakeWidget(next++, column.Id, Kind::Column);
					table.Height = -1;
					table.BorderWidth = 1;
					table.BorderColor = palette.Border;
					table.Radius = 4;
					tree.Add(table);
					for (size_t first = 0; first < block.Cells.size(); first += block.Columns) {
						if (next + block.Columns * 2 + 2 >= k_MarkdownEnd) return;
						if (first) {
							Widget rule = MakeWidget(next++, table.Id, Kind::Box);
							rule.Height = 1;
							rule.Background = palette.Line;
							tree.Add(rule);
						}
						Widget row = MakeWidget(next++, table.Id, Kind::Row);
						row.Height = -1;
						row.Gap = 12;
						row.Padding = 7;
						if (block.Cells[first].Header) row.Background = palette.Surface;
						tree.Add(row);
						for (size_t i = 0; i < block.Columns; ++i) {
							const auto& cell = block.Cells[first + i];
							// Tags rather than a bold style, which rich text does not count when it aligns.
							const std::string markup = cell.Header ? "<b>" + cell.Text + "</b>" : cell.Text;
							auto [label, value] = text(row.Id, markup);
							label.Weight = 1;
							label.Align = cell.Align > .75f ? TextAlign::Right : cell.Align > .25f ? TextAlign::Center : TextAlign::Left;
							tree.Add(label, value);
						}
					}
				}
			}

			// The "Add Component" button centered below the last component, as in the editor.
			void BuildFooter(WidgetTree& tree, Key parent) {
				if (const auto hidden = HiddenComponents(); !hidden.empty()) {
					Widget note = MakeLabel(k_HiddenNote, parent, m_Host.Palette().MutedText, 14);
					note.Width = 0;
					note.Height = -1;
					note.Padding = 8;
					note.Overflow = TextOverflow::Wrap;
					tree.Add(note, "Hidden: " + hidden + " - not on all selected");
				}
				Widget line = MakeWidget(k_FooterLine, parent, Kind::Box);
				line.Height = 1;
				line.Background = m_Grid.LineColor;
				tree.Add(line);
				Widget row = MakeWidget(k_FooterRow, parent, Kind::Row);
				row.Height = 46;
				row.AlignY = .5f;
				tree.Add(row);
				// Equal spacers either side center the button in the row.
				tree.Add(MakeWidget(k_FooterSpacers, k_FooterRow, Kind::Spacer));
				BuildAddButton(tree, row.Id, false, true);
				tree.Add(MakeWidget(k_FooterSpacers + 1, k_FooterRow, Kind::Spacer));
			}

			void BuildAddButton(WidgetTree& tree, Key parent, bool systems, bool available) {
				const auto& p = m_Host.Palette();
				const auto label = systems ? "Add System" : "Add Component";
				const auto tip = !systems ? "Add a component to the selected entities" : available
					? "Add a system to this scene" : "No systems available. Create a SceneSystem in Project.";
				Widget add = MakeWidget(k_AddComponent, parent, Kind::Button);
				add.Width = systems ? 0.f : 180.f;
				add.Height = 26;
				add.AlignY = .5f;
				add.Background = p.Surface;
				add.Radius = p.IsPill() ? 13.f : 4;
				add.Padding = 0;
				add.BorderWidth = -1;
				if (!available) add.Options |= Disabled;
				Kit::AddTip(tree, add, {}, tip, label);
				Widget content = MakeWidget(k_AddRow, k_AddComponent, Kind::Row);
				content.Width = -1;
				content.Gap = 8;
				content.AlignX = content.AlignY = .5f;
				tree.Add(content);
				Kit::AddIcon(tree, k_AddIcon, k_AddRow, EditorIcons::Get("plus", 13, Kit::Icons::Plus), 13, p.Text);
				Widget text = MakeLabel(k_AddText, k_AddRow, p.Text, 14);
				text.Width = -1;
				text.AlignY = .5f;
				tree.Add(text, label);
			}

			void OpenAddPopupAtButton() {
				Document& document = *m_Host.Context().GetDocument();
				Rect bounds, screen;
				if (!document.GetBounds(k_OverlayKey, screen)) return;
				// "inspector.addmenu" also works while a small window has the button scrolled out of view.
				if (!document.GetBounds(k_AddComponent, bounds))
					bounds = { screen.X, screen.Y + std::max(0.f, (screen.Height - k_AddHeight) * .5f), screen.Width, 0 };
				m_AddSystems = !m_Asset.Prefab && m_Host.Context().IsSceneSelected();
				m_AddCategories = AddCategories();
				if (m_AddSystems && m_AddCategories.empty()) return;
				const size_t rows = m_AddSystems ? m_AddCategories.front().Entries.size() : m_AddCategories.size() + 3;
				m_AddHeight = std::clamp(84.f + k_AddRowHeight * float(rows), 200.f, k_AddHeight);
				// Prefer below the button, then above. The window keeps the entire list on screen.
				const float x = bounds.X - screen.X + (bounds.Width - k_AddWidth) * .5f;
				float y = bounds.Y - screen.Y + bounds.Height + 4;
				if (y + m_AddHeight > screen.Height) y = bounds.Y - screen.Y - m_AddHeight - 4;
				m_AddWindow.Place(std::clamp(x, 0.f, std::max(0.f, screen.Width - k_AddWidth)), std::max(0.f, y));
				m_AddOpen = true;
				m_AddQuery.clear();
				m_AddFocus = true;
				m_Host.Invalidate();
			}

			void SetComponentView(bool detailed) {
				if (Preferences::Get().DetailedInspector == detailed) return;
				Preferences::Get().DetailedInspector = detailed;
				Preferences::Changed();
				m_Signature.clear();
				m_Host.Invalidate();
			}

			// The editor's entity options: Static, and the component view.
			void OpenEntityOptions(float x, float y) {
				Scene* scene = m_Host.Context().GetEditedScene();
				const std::vector<EntityHandle> targets = m_Host.Context().GetSelectedEntities();
				if (!scene || targets.empty()) return;
				const bool isStatic = std::all_of(targets.begin(), targets.end(), [&](EntityHandle e) { return scene->IsValid(e) && scene->GetRegistry().all_of<StaticTag>(e); });
				std::vector<Kit::MenuItem> items;
				Kit::MenuItem& toggle = items.emplace_back("Static", [this, isStatic] {
					EditComponents(isStatic ? "Clear Static" : "Mark Static", [&](Scene& s, EntityHandle e) {
						auto& registry = s.GetRegistry();
						if (isStatic) return registry.remove<StaticTag>(e) > 0;
						if (registry.all_of<StaticTag>(e)) return false;
						registry.emplace<StaticTag>(e);
						return true;
					});
				});
				toggle.Checkable = true;
				toggle.Checked = isStatic;
				toggle.Tooltip = "Static entities are excluded from per-frame transform updates.";
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Component View").Enabled = false;
				Kit::MenuItem& normal = items.emplace_back("Normal", [this] { SetComponentView(false); });
				normal.Checked = !Preferences::Get().DetailedInspector;
				normal.Tooltip = "Show editable component fields only.";
				auto& detailed = items.emplace_back("Detailed", [this] { SetComponentView(true); });
				detailed.Checked = Preferences::Get().DetailedInspector;
				detailed.Tooltip = "Include read-only and computed script values.";
				m_Host.OpenContextMenu(std::move(items), std::max(0.f, x), y);
			}

			// Variant descriptors show the active branch's fields below them.
			static void Collect(const std::vector<PropertyDescriptor>& list, const Entity& entity, std::vector<const PropertyDescriptor*>& out, std::string& signature) {
				for (const PropertyDescriptor& d : list) {
					if (!d.Get) continue;
					out.push_back(&d);
					const bool enabled = !d.Metadata.EnabledIfFn || d.Metadata.EnabledIfFn(entity);
					signature += enabled ? '1' : '0';
					if (d.VariantBranches.empty()) continue;
					const int64_t tag = d.Get(entity).IntValue;
					signature += std::to_string(tag) + ";";
					for (const auto& branch : d.VariantBranches)
						if (branch.TagValue == tag) Collect(branch.Properties, entity, out, signature);
				}
			}

			bool Extra(int s, int r) const {
				return size_t(s) < m_Sections.size() && m_Sections[s].Extras.Has(size_t(r));
			}

			void CommitExtra(int s, int r) {
				auto& context = m_Host.Context();
				if (context.GetSelectionRevision() != m_SeenSelection || context.GetSceneRevision() != m_SeenScene) return;
				auto& binding = m_Sections[s];
				binding.Extras.Commit(m_Host, r, m_Grid.Sections[s].Rows[r], binding.Title(), [&](const std::string& label, const auto& change) {
					if (m_Asset.Prefab) {
						EditComponents(label, [&](Scene& world, EntityHandle handle) {
							Entity entity = world.GetEntity(handle);
							change(entity);
							return true;
						});
						return;
					}
					auto entities = Targets(s);
					if (entities.empty()) return;
					std::vector<EntityHandle> handles;
					for (const auto& e : entities) handles.push_back(e.GetHandle());
					context.RecordStructure(label, handles, [&] {
						for (auto& entity : entities) change(entity);
						context.GetEditedScene()->MarkUIDirty();
						return handles;
					});
				});
				m_Signature.clear();
			}

			bool IsCanvas(int s) const {
				return s == m_Canvas.Section && size_t(s) < m_Sections.size() && m_Asset.File.empty()
					&& m_Sections[s].Info && m_Sections[s].Info->serializedName == "WidgetCanvas";
			}

			static bool IsEnabled(const PropertyDescriptor& d, const Entity& entity) {
				return !d.Metadata.EnabledIfFn || d.Metadata.EnabledIfFn(entity);
			}

			// Script descriptors read values captured when they were made. Replace them in place, so rows and open field
			// editors keep their pointers. False when a script now has other fields.
			bool RefreshScriptFields(const Entity& entity) {
				auto targets = Others();
				targets.insert(targets.begin(), entity);
				auto live = GetScriptInspectionProperties(targets);
				if (live.size() != m_ScriptFields.size()) return false;
				for (size_t i = 0; i < live.size(); ++i) {
					auto& now = live[i].Properties;
					auto& shown = m_ScriptFields[i].Properties;
					if (live[i].Name != m_ScriptFields[i].Name || !std::equal(now.begin(), now.end(), shown.begin(), shown.end(),
						[](const auto& a, const auto& b) { return a.Name == b.Name && a.Type == b.Type; })) return false;
				}
				for (size_t i = 0; i < live.size(); ++i) {
					// The edit in progress keeps the values it started from.
					if (size_t(m_EditSection) < m_Sections.size() && !m_Sections[m_EditSection].Script.empty()
						&& m_Sections[m_EditSection].OrderKey() == live[i].Name) continue;
					for (size_t p = 0; p < live[i].Properties.size(); ++p) m_ScriptFields[i].Properties[p] = std::move(live[i].Properties[p]);
				}
				return true;
			}

			void Refresh(Scene& scene, EntityHandle handle, float dt) {
				Entity entity = scene.GetEntity(handle);
				const auto infos = SectionsOf(entity, Others());
				std::string signature = std::to_string(uint64_t(entt::to_integral(handle))) + "|";
				for (const EntityHandle other : m_Host.Context().GetSelectedEntities()) signature += std::to_string(uint64_t(entt::to_integral(other))) + ",";
				std::vector<std::vector<const PropertyDescriptor*>> rows(infos.size());
				for (size_t i = 0; i < infos.size(); ++i) {
					signature += infos[i].OrderKey() + ":";
					if (infos[i].Info && infos[i].Info->serializedName == "WidgetCanvas") {
						const auto& edit = m_Host.WidgetEdit;
						signature += std::to_string(edit.Key) + (edit.Enabled ? "on" : "off") + (m_Host.Context().IsPlaying() ? "play" : "edit");
					}
					if (infos[i].Info && infos[i].Script.empty()) {
						const auto& info = *infos[i].Info;
						if (!info.IsModuleActive()) signature += "inactive|";
						RendererProperties::Signature(signature, info, entity);
						if (info.typeId == typeid(PostProcessing2DComponent) && info.IsModuleActive()) {
							const auto& pp = entity.GetComponent<PostProcessing2DComponent>();
							signature += std::format("|effects:{}:{}|", pp.EffectCount(), pp.DisabledEffects);
						}
						if (info.typeId == typeid(SpriteRendererComponent) && info.IsModuleActive()) {
							for (const auto other : m_Host.Context().GetSelectedEntities()) {
								if (const auto* sprite = scene.GetRegistry().try_get<SpriteRendererComponent>(other))
									signature += std::format("|sprite:{}:{}|", sprite->TextureHandle.index, sprite->TextureHandle.generation);
							}
						}
						if (info.typeId == typeid(ParticleSystem2DComponent) && info.IsModuleActive())
							signature += std::to_string(uint64_t(entity.GetComponent<ParticleSystem2DComponent>().GetTextureAssetId())) + "|";
					}
					if (infos[i].Script.empty()) Collect(infos[i].Info->properties, entity, rows[i], signature);
				}
				if (const auto* scripts = scene.GetRegistry().try_get<ScriptComponent>(handle)) {
					signature += m_Host.Context().IsPlaying() ? "play;" : "edit;";
					signature += ScriptEngine::IsInitialized() ? "ready;" : "loading;";
					for (const auto& script : scripts->Scripts) {
						signature += ScriptTypeToString(script.GetType());
						signature += ":" + script.GetClassName() + ";";
						if (script.GetType() == ScriptType::Native) {
							if (const auto* fault = ScriptSystem::GetNativeScriptFault(script)) signature += *fault;
						}
					}
					for (const auto& component : scripts->ManagedComponents) signature += "c:" + component + ";";
				}
				signature += "|assets:" + std::to_string(AssetRegistry::GetChangeVersion());
				if (signature != m_Signature) {
					m_Signature = signature;
					m_Overrides = !m_Host.Context().IsEditingPrefab() && m_Host.Context().GetSelectedEntities().size() == 1
						? PrefabOverrides::Read(scene, handle) : PrefabOverrides{};
					Rebuild(scene, entity, infos, rows);
					return;
				}
				if (m_Host.Context().IsPlaying() && !m_ScriptFields.empty() && (m_ScriptPoll -= dt) <= 0) {
					m_ScriptPoll = .2f;
					if (!RefreshScriptFields(entity)) { m_Signature.clear(); return; }
				}
				// Values only: rows the user is editing keep what the grid shows.
				bool changed = false;
				for (size_t s = 0; s < m_Sections.size(); ++s)
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
						RowBinding& row = m_Sections[s].Rows[r];
						if (int(s) == m_EditSection && int(r) == m_EditRow) continue;
						// Note rows (scripts, inactive modules) have no value to read.
						if (row.Descriptor == &k_NoteDescriptor || !row.Descriptor->Get) continue;
						PropertyValue value = row.Descriptor->Get(entity);
						if (row.Inline && ListItems::Count(value) != ListItems::Count(row.Last)) { m_Signature.clear(); m_Host.Invalidate(); return; }
						// Editing one field can enable or lock others through [EnabledIf].
						if (value == row.Last && IsEnabled(*row.Descriptor, entity) == row.Enabled) continue;
						row.Last = std::move(value);
						Fill(scene, entity, m_Grid.Sections[s].Rows[r], row);
						MarkMixed(s, r);
						if (ListItems::IsList(row.Descriptor->Type) && row.Inline == bool(m_Grid.Sections[s].Rows[r].Mixed)) m_Signature.clear();
						changed = true;
					}
				if (changed) m_Host.Invalidate();
			}

			void Rebuild(Scene& scene, Entity& entity, const std::vector<SectionSpec>& infos,
				const std::vector<std::vector<const PropertyDescriptor*>>& rows) {
				m_Grid.FinishEdit();
				m_Canvas.Section = -1;
				ClearSections();
				m_ScriptFields.clear();
				m_Grid.Sections.clear();
				m_EditSection = m_EditRow = -1;
				if (entity.HasComponent<ScriptComponent>()) {
					auto targets = Others();
					targets.insert(targets.begin(), entity);
					m_ScriptFields = GetScriptInspectionProperties(targets);
				}
				for (size_t i = 0; i < infos.size(); ++i) {
					const auto& spec = infos[i];
					if (!spec.Script.empty()) {
						const auto key = spec.OrderKey();
						const auto fields = std::find_if(m_ScriptFields.begin(), m_ScriptFields.end(),
							[&](const auto& section) { return section.Name == key; });
						if (fields != m_ScriptFields.end()) AddScriptSection(scene, entity, spec, *fields);
						continue;
					}
					AddComponentSection(scene, entity, spec, rows[i]);
				}
				for (size_t s = 0; s < m_Sections.size(); ++s)
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) MarkMixed(s, r);
				m_Host.Invalidate();
			}

			// One component's rows with its previews, buttons and other extras: a scene entity's or a prefab file's.
			void AddComponentSection(Scene& scene, Entity& entity, const SectionSpec& spec, const std::vector<const PropertyDescriptor*>& fields) {
				const ComponentInfo& info = *spec.Info;
				const Kit::Palette& palette = m_Host.Palette();
				SectionBinding& binding = m_Sections.emplace_back(spec);
				Kit::PropertySection& section = m_Grid.Sections.emplace_back();
				section.Title = EditorScriptDiscovery::TypeDisplayName(info.displayName);
				if (!m_Asset.Prefab && !m_Host.Context().IsPlaying() && m_Overrides.Has(info.serializedName)) section.Title += " *";
				const std::string_view icon = ComponentIconName(info);
				section.Glyph = EditorIcons::Get(icon, 20, SectionIcon(info));
				section.IconColor = ComponentIconTint(icon, palette);
				const auto known = m_Expanded.find(spec.OrderKey());
				section.Expanded = known == m_Expanded.end() || known->second;
				section.Menu = true;
				section.Movable = !m_Asset.Prefab && !IsTransform(info);
				if (section.Movable) section.DragGroup = k_ComponentDragGroup;
				if (info.isDynamic) {
					const auto type = info.IsBoltStruct() ? ScriptType::Bolt : ScriptType::Managed;
					AddSourceRow(section, binding, SourceFor(info.displayName, type, SourceKind::Struct, info.serializedName));
				}
				if (!info.IsModuleActive()) {
					Kit::Property& note = section.Rows.emplace_back();
					note.Type = GridType::Label;
					note.Name = "Module";
					note.Text = "inactive: values are kept";
					binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
				}
				if (!m_Asset.Prefab && info.serializedName == "WidgetCanvas" && info.IsModuleActive() && info.serialize && info.deserialize) {
					m_Canvas.Build(m_Host, scene, entity, info, section, int(m_Sections.size()) - 1);
					binding.Rows.resize(section.Rows.size(), RowBinding{ &k_NoteDescriptor, {}, false });
					return;
				}
				if (info.drawInspector && info.IsModuleActive()) {
					binding.CustomRow = int(section.Rows.size());
					Kit::Property& note = section.Rows.emplace_back();
					note.Type = GridType::Label;
					note.Name = "Custom";
					note.ActionLabel = "Open Inspector";
					binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
				}
				const bool rect = info.typeId == typeid(RectTransform2DComponent);
				const auto targets = rect ? Targets(int(m_Sections.size() - 1)) : std::vector<Entity>{};
				const auto locks = RectEditing::SizeLocks(targets);
				const bool sliderFill = RectEditing::AnyEntitySliderFill(targets);
				auto append = [&](const PropertyDescriptor* d) {
					if (rect && d->Name == "SizeDelta" && locks[0] != locks[1]) return;
					while (binding.Rows.size() < section.Rows.size())
						binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
					RowBinding& row = binding.Rows.emplace_back();
					row.Descriptor = d;
					row.Last = d->Get(entity);
					Kit::Property& p = section.Rows.emplace_back();
					row.Inactive = !info.IsModuleActive();
					row.LayoutLocked = (d->Name == "SizeDelta" && locks[0]) || (sliderFill && (d->Name == "AnchorMin" || d->Name == "AnchorMax"));
					Fill(scene, entity, p, row);
					AppendList(scene, entity, binding, section);
				};
				const bool single = info.IsModuleActive() && (m_Asset.Prefab || m_Host.Context().GetSelectedEntities().size() == 1);
				if (single && info.typeId == typeid(SkinnedMeshRendererComponent))
					m_Renderer.Skinned(m_Host, entity.GetComponent<SkinnedMeshRendererComponent>(), binding.Extras, section, fields, append);
				else for (const auto* d : fields) append(d);
				if (single) {
					const int s = int(m_Sections.size()) - 1;
					if (info.typeId == typeid(ParticleSystem2DComponent)) {
						int texture = -1;
						for (int r = 0; r < int(binding.Rows.size()); ++r)
							if (binding.Rows[r].Descriptor->Name == "Texture") texture = r;
						m_Particles[0].Build(entity.GetComponent<ParticleSystem2DComponent>(), binding.Extras, section, s, texture);
					}
					if (info.typeId == typeid(ParticleSystem3DComponent))
						m_Particles[1].Build(entity.GetComponent<ParticleSystem3DComponent>(), binding.Extras, section, s, -1);
					if (info.typeId == typeid(MeshRendererComponent))
						m_Renderer.Build(m_Host, entity.GetComponent<MeshRendererComponent>(), &MeshRendererComponent::CustomMesh, binding.Extras, section, append);
				}
				if (info.typeId == typeid(SpriteRendererComponent) && info.IsModuleActive()) {
					for (int r = 0; r < int(binding.Rows.size()); ++r)
						if (binding.Rows[r].Descriptor->Name == "Texture") binding.TextureRow = r;
					if (binding.TextureRow >= 0) {
						const auto handle = entity.GetComponent<SpriteRendererComponent>().TextureHandle;
						for (const auto& other : Others())
							if (other.HasComponent<SpriteRendererComponent>() && other.GetComponent<SpriteRendererComponent>().TextureHandle != handle)
								binding.MixedTexture = true;
						binding.PreviewRow = int(section.Rows.size());
						binding.Extras.Add(section, "Preview", GridType::Label, {});
					}
				}
				if (info.typeId == typeid(PostProcessing2DComponent) && info.IsModuleActive()) {
					using PP = PostProcessing2DComponent;
					using Effect = PostProcessingEditing::Action;
					binding.FirstEffect = int(section.Rows.size());
					if (single) {
						const auto count = entity.GetComponent<PP>().EffectCount();
						for (size_t slot = 0; slot < count; ++slot) append(&m_EffectFields.emplace_back(PostProcessingEditing::MaterialSlot(slot)));
						auto& add = binding.Extras.Add(section, "Custom Effects", GridType::Label, [](Entity& target, const auto&) {
							PostProcessingEditing::Apply(target.GetComponent<PP>(), Effect::Add);
						});
						add.Text = std::format("{} / {}", count, PP::MaxCustomEffects);
						if (count < PP::MaxCustomEffects) add.ActionLabel = "Add Effect";
						else add.Text += " (limit reached)";
					} else {
						auto& hint = binding.Extras.Add(section, "Custom Effects", GridType::Label, {});
						hint.Text = hint.Tooltip = "Select one camera to edit effects.";
					}
				}
				if (rect) binding.Extras.Rect(section, targets, locks, sliderFill);
				else binding.Extras.Events(section, info, [&] { return Targets(int(m_Sections.size() - 1)); }, m_ListenerSelection);
				while (binding.Rows.size() < section.Rows.size()) {
					const auto& p = section.Rows[binding.Rows.size()];
					const bool reference = p.Type == GridType::Entity;
					auto& extra = binding.Rows.emplace_back();
					extra.Descriptor = reference ? &k_ListenerEntity : &k_NoteDescriptor;
					extra.Editable = reference;
					extra.Last.UIntValue = p.Tag;
				}
			}

			// Fields of an asset can only name entities inside it, which no picker offers. An empty entity field still takes a prefab.
			static void LockSceneReferences(Kit::PropertySection& section, SectionBinding& binding) {
				for (size_t r = 0; r < section.Rows.size(); ++r) {
					if (section.Rows[r].Type != GridType::Entity) continue;
					if (binding.Rows[r].Descriptor->Type == EngineType::EntityRef && !binding.Rows[r].Last.UIntValue) continue;
					section.Rows[r].ReadOnly = true;
					binding.Rows[r].Editable = false;
				}
			}

			// The entries of the list row added last, as rows after it. A selection with different lists shows none.
			void AppendList(Scene& scene, Entity& entity, SectionBinding& binding, Kit::PropertySection& section) {
				const int parent = int(binding.Rows.size()) - 1, s = int(m_Sections.size()) - 1;
				const PropertyDescriptor& list = *binding.Rows[size_t(parent)].Descriptor;
				if (!ListItems::IsList(list.Type)) return;
				for (const Entity& other : m_Asset.File.empty() && !binding.System ? Others() : std::vector<Entity>{})
					if (binding.Info->has(other) && !(list.Get(other) == binding.Rows[size_t(parent)].Last)) return;
				binding.Rows[size_t(parent)].Inline = true;
				const std::string key = InspectorGroups::ListKey(binding, list);
				if (m_Groups.Closed.contains(key)) return;
				const size_t count = ListItems::Count(binding.Rows[size_t(parent)].Last);
				const auto page = m_ListShown.find(key);
				const size_t shown = std::min(count, page == m_ListShown.end() ? k_ListPage : page->second);
				const bool editable = binding.Rows[size_t(parent)].Editable, inactive = binding.Rows[size_t(parent)].Inactive;
				const int members = int(list.Metadata.ListItemFields.size());
				for (size_t i = 0; i < shown; ++i)
					for (int field = members ? 0 : -1; field < members; ++field) {
						auto& d = m_ListFields.emplace_back(ListItems::Describe(list, i, field));
						d.Metadata.ReadOnly = !editable;
						// Both go through the list's own row, which every edit and refresh keeps current.
						d.Get = [this, s, parent, i, field](const Entity&) {
							const auto& row = m_Sections[size_t(s)].Rows[size_t(parent)];
							return ListItems::Get(row.Last, row.Descriptor->Metadata, i, field);
						};
						d.Set = [this, s, parent, i, field](Entity& target, const PropertyValue& value) {
							auto& row = m_Sections[size_t(s)].Rows[size_t(parent)];
							auto items = row.Last;
							if (!ListItems::Put(items, row.Descriptor->Metadata, i, field, value)) return;
							row.Descriptor->Set(target, items);
							row.Last = std::move(items);
						};
						auto& row = binding.Rows.emplace_back();
						row.Descriptor = &d;
						row.Last = ListItems::Get(binding.Rows[size_t(parent)].Last, list.Metadata, i, field);
						row.Slot = { parent, i, field };
						row.Inactive = inactive;
						auto& p = section.Rows.emplace_back();
						Fill(scene, entity, p, row);
						if (field < 0) p.NameWidth = i < 100 ? 20.f : 30.f;
					}
				if (shown == count) return;
				auto& more = binding.Rows.emplace_back(RowBinding{ &k_NoteDescriptor, {}, false });
				more.Slot = { parent, shown, -1, true };
				auto& p = section.Rows.emplace_back();
				p.Type = GridType::Label;
				p.Name = "Show " + std::to_string(std::min(k_ListPage, count - shown)) + " more of " + std::to_string(count);
			}

			void RebuildRows() {
				m_Signature.clear();
				if (!m_Asset.File.empty()) m_Asset.Reload = true;
				m_Host.Invalidate();
			}

			// Changes a whole list as one edit.
			void EditList(int s, int r, const std::function<bool(PropertyValue&, const PropertyMetadata&)>& edit) {
				m_Grid.FinishEdit();
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[s].Rows.size()) return;
				auto& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (!row.Inline || !row.Editable) return;
				auto list = row.Last;
				if (!edit(list, row.Descriptor->Metadata)) return;
				CommitProperty(s, r, list);
				RebuildRows();
			}

			void HandleList(const InspectorGroups::Control& control, const UI::Event& e) {
				using Command = InspectorGroups::Command;
				const int s = control.Section;
				const auto& slot = m_Sections[size_t(s)].Rows[size_t(control.Row)].Slot;
				const int list = slot.Row >= 0 ? slot.Row : control.Row;
				const size_t index = slot.Index;
				auto& chosen = m_Groups.Selected;
				const auto select = [&chosen, key = control.Group](std::set<size_t> items, size_t last) { chosen = { key, std::move(items), last }; };
				switch (control.Op) {
				case Command::ListAdd:
					if (e.Type != EventType::Click) return;
					m_Groups.Closed.erase(control.Group);
					EditList(s, list, [&](auto& items, const auto& meta) {
						ListItems::Add(items, meta);
						const size_t last = ListItems::Count(items) - 1;
						if (auto& shown = m_ListShown.try_emplace(control.Group, k_ListPage).first->second; last >= shown) shown = last + 1;
						select({ last }, last);
						return true;
					});
					return;
				case Command::ListRemove:
					if (e.Type != EventType::Click || chosen.List != control.Group) return;
					EditList(s, list, [&](auto& items, const auto&) { return ListItems::Remove(items, chosen.Items); });
					chosen = {};
					return;
				case Command::ListMore:
					if (e.Type != EventType::Click) return;
					m_ListShown.try_emplace(control.Group, k_ListPage).first->second += k_ListPage;
					RebuildRows();
					return;
				case Command::ListDrop:
					if (e.Type != EventType::Drop || !e.Related || e.Related != m_Groups.Dragged.Source || m_Groups.Dragged.List != control.Group) return;
					EditList(s, list, [&](auto& items, const auto&) { return ListItems::Move(items, m_Groups.Dragged.Index, index); });
					select({ index }, index);
					return;
				case Command::ListGrip: break;
				default: return;
				}
				if (e.Type == EventType::DragStart) m_Groups.Dragged = { e.Id, control.Group, index };
				else if (e.Type == EventType::DragEnd || e.Type == EventType::DragCancel) m_Groups.Dragged = {};
				else if (e.Type == EventType::Click) {
					if (chosen.List != control.Group) select({}, index);
					if (m_Extend) {
						std::set<size_t> range;
						for (size_t i = std::min(chosen.Last, index); i <= std::max(chosen.Last, index); ++i) range.insert(i);
						select(std::move(range), chosen.Last);
					} else if (m_Toggle) {
						if (!chosen.Items.erase(index)) chosen.Items.insert(index);
						chosen.Last = index;
					} else select({ index }, index);
				} else if (e.Type == EventType::ContextMenu) OpenEntryMenu(s, list, index, control.Group, e.X, e.Y);
				else return;
				m_Host.Invalidate();
			}

			void OpenEntryMenu(int s, int r, size_t index, const std::string& key, float x, float y) {
				const auto& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (!row.Inline) return;
				const auto edit = [this, s, r, revision = m_LayoutRevision](auto change) {
					return [this, s, r, revision, change] { if (revision == m_LayoutRevision) EditList(s, r, change); };
				};
				const std::string signature = ListItems::Signature(*row.Descriptor);
				std::vector<Kit::MenuItem> items;
				auto& duplicate = items.emplace_back("Duplicate", edit([this, key, index](auto& list, const auto&) {
					m_Groups.Selected = { key, { index + 1 }, index + 1 };
					return ListItems::Duplicate(list, index);
				}));
				items.emplace_back("Copy", [this, signature, value = ListItems::Get(row.Last, row.Descriptor->Metadata, index, -1)] {
					m_ListClipboard = { signature, value };
				}).Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				auto& paste = items.emplace_back("Paste", edit([value = m_ListClipboard.Value, index](auto& list, const auto& meta) {
					return ListItems::Put(list, meta, index, -1, value);
				}));
				paste.Glyph = EditorIcons::Get("ui_paste", 16, Kit::Icons::Copy);
				paste.Enabled = row.Editable && m_ListClipboard.Signature == signature;
				items.push_back(Kit::MenuItem::Sep());
				auto& remove = items.emplace_back("Remove", edit([this, index](auto& list, const auto&) {
					m_Groups.Selected = {};
					return ListItems::Remove(list, { index });
				}));
				remove.Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				remove.Enabled = row.Editable;
				items.front().Enabled = row.Editable;
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void OpenPackageInspector(int s) {
				if (!m_Asset.Prefab) { PackageInspector::Open(m_Host.Context(), *m_Sections[s].Info, Targets(s)); return; }
				Entity entity = Selected();
				const auto* info = m_Sections[s].Info;
				const auto read = [this, info] {
					return info->serializedName.empty() ? Json::Value() : SceneSerializer::SerializeComponent(*m_Asset.Prefab, m_Asset.Root, info->serializedName);
				};
				PackageInspector::Open(m_Host.Context(), *info, entity, [this, revision = m_LayoutRevision] { return revision == m_LayoutRevision && m_Asset.Prefab; },
					[this, info, read, before = read()] {
						if (!info->serializedName.empty() && read() == before) return;
						EditComponents("Edit " + info->displayName, [](Scene&, EntityHandle) { return true; });
					});
			}

			// The name every entity has, empty when none has one, or nothing when they differ.
			static std::optional<std::string> SharedName(Scene& scene, const std::vector<EntityHandle>& entities) {
				std::optional<std::string> shared;
				for (const auto handle : entities) {
					if (!scene.IsValid(handle)) continue;
					const auto* component = scene.GetRegistry().try_get<NameComponent>(handle);
					const std::string name = component ? component->Name : std::string();
					if (!shared) shared = name;
					else if (*shared != name) return std::nullopt;
				}
				return shared ? shared : std::string();
			}

			void Rename(Scene& scene, std::vector<EntityHandle> targets, const std::string& name) {
				std::erase_if(targets, [&](EntityHandle handle) { return !scene.IsValid(handle); });
				if (targets.empty()) return;
				const auto shared = SharedName(scene, targets);
				// Leaving the field of differently named entities empty keeps every name.
				if (shared ? name == *shared || (shared->empty() && name == EntityName(scene, targets.front())) : name.empty()) return;
				const std::string before = targets.size() > 1 ? std::to_string(targets.size()) + " entities" : EntityName(scene, targets.front());
				m_Host.Context().RecordStructure(name.empty() ? "Clear the name of " + before : "Rename " + before + " to " + name, targets, [&] {
					for (const auto handle : targets) {
						auto entity = scene.GetEntity(handle);
						if (!name.empty()) entity.GetOrAddComponent<NameComponent>().Name = name;
						else if (entity.HasComponent<NameComponent>()) entity.RemoveComponent<NameComponent>();
					}
					return targets;
				});
			}

			// The grid row for a descriptor and its current value.
			static std::shared_ptr<EnumDescriptor> Flags(const PropertyMetadata& meta) {
				if (!meta.IsPhysicsLayerMask) return meta.Enum;
				auto flags = std::make_shared<EnumDescriptor>();
				flags->IsFlags = true;
				const auto& layers = GetPhysicsLayerSettings();
				for (uint32_t i = 0; i < PhysicsLayerSettings::Count; ++i)
					flags->Options.push_back({ layers.Names[i], int64_t(uint64_t{ 1 } << i) });
				return flags;
			}

			static void Fill(Scene& scene, const Entity& entity, Kit::Property& p, RowBinding& row) {
				const PropertyDescriptor& d = *row.Descriptor;
				if (&d == &k_NoteDescriptor) return;
				const PropertyValue& v = row.Last;
				const PropertyMetadata& m = d.Metadata;
				p.Name = d.DisplayName.empty() ? d.Name : d.DisplayName;
				p.Tooltip = m.Tooltip;
				p.Step = m.DragSpeed > 0 ? m.DragSpeed : .05f;
				p.Min = p.Max = 0;
				if (m.HasDragClamp) { p.Min = float(m.DragClampMin); p.Max = float(std::min(m.DragClampMax, 1e30)); }
				const bool enabled = row.Enabled = IsEnabled(d, entity);
				row.Editable = bool(d.Set) && !m.ReadOnly && enabled && !row.LayoutLocked && !row.Inactive;
				if (row.LayoutLocked) p.Tooltip = d.Name == "SizeDelta" ? "Layout controls this size" : "The slider controls the anchors of its fill";
				p.ReadOnly = !row.Editable;
				p.Text.clear();
				p.ActionLabel.clear();
				if (d.Name == "__ResetShaderProperties") {
					p.Type = GridType::Label;
					p.ActionLabel = "Reset Properties";
					return;
				}
				p.Choices.clear();
				std::fill(std::begin(p.Values), std::end(p.Values), 0.f);
				p.Exact.fill({});
				auto asset = [&] {
					p.Type = GridType::Asset;
					p.Text = AssetName(v.UIntValue);
					if (d.Type == EngineType::TextureRef && !v.StringValue.empty() && v.UIntValue) p.Text += " / " + v.StringValue;
					if (!v.UIntValue) return;
					const auto path = Path::ToProjectRelativeDisplay(AssetRegistry::ResolvePath(v.UIntValue));
					if (!p.Tooltip.empty()) p.Tooltip += '\n';
					p.Tooltip += path.empty() ? p.Text : path;
				};
				switch (d.Type) {
				case EngineType::Bool:
					p.Type = GridType::Bool;
					p.Values[0] = v.BoolValue ? 1.f : 0.f;
					return;
				case EngineType::Int8: case EngineType::Int16: case EngineType::Int32: case EngineType::Int64:
				case EngineType::UInt8: case EngineType::UInt16: case EngineType::UInt32: case EngineType::UInt64: {
					const bool isUnsigned = d.Type >= EngineType::UInt8 && d.Type <= EngineType::UInt64;
					p.Type = GridType::Int;
					p.Values[0] = isUnsigned ? float(v.UIntValue) : float(v.IntValue);
					if (isUnsigned) p.Exact[0] = v.UIntValue;
					else p.Exact[0] = v.IntValue;
					p.Step = std::max(p.Step, .1f);
					if (m.HasClamp) { p.Min = float(m.ClampMin); p.Max = float(m.ClampMax); }
					return;
				}
				case EngineType::Float: case EngineType::Double:
					p.Values[0] = float(v.FloatValue);
					if (d.Type == EngineType::Double) p.Exact[0] = v.FloatValue;
					p.Type = GridType::Float;
					if (m.HasClamp) {
						p.Min = float(m.ClampMin);
						p.Max = float(m.ClampMax);
						// Keep compact ranges (including a full rotation) on sliders. Large values need
						// the full input width even when the allowed interval itself is narrow.
						constexpr float maxSliderRange = 360.f;
						if (p.Min >= -maxSliderRange && p.Max <= maxSliderRange
							&& p.Max > p.Min && p.Max - p.Min <= maxSliderRange)
							p.Type = GridType::Slider;
					}
					return;
				case EngineType::String:
					p.Type = GridType::String;
					p.Text = v.StringValue;
					return;
				case EngineType::Vec2: case EngineType::Vec3: case EngineType::Vec4:
					p.Type = d.Type == EngineType::Vec2 ? GridType::Vector2 : d.Type == EngineType::Vec3 ? GridType::Vector3 : GridType::Vector4;
					for (int i = 0; i < 4; ++i) p.Values[i] = v.FloatVec[size_t(i)];
					return;
				case EngineType::IntVec2: case EngineType::IntVec3: case EngineType::IntVec4:
					p.Type = d.Type == EngineType::IntVec2 ? GridType::Vector2 : d.Type == EngineType::IntVec3 ? GridType::Vector3 : GridType::Vector4;
					for (int i = 0; i < 4; ++i) {
						p.Values[i] = float(v.IntVec[size_t(i)]);
						p.Exact[size_t(i)] = int64_t(v.IntVec[size_t(i)]);
					}
					p.Step = std::max(p.Step, .1f);
					return;
				case EngineType::Color:
					p.Type = GridType::Color;
					for (int i = 0; i < 4; ++i) p.Values[i] = v.FloatVec[size_t(i)];
					return;
				case EngineType::Enum:
					if (m.Enum && !m.Enum->Options.empty()) {
						p.Type = GridType::Enum;
						for (size_t i = 0; i < m.Enum->Options.size(); ++i) {
							if (i) p.Choices += '\n';
							p.Choices += m.Enum->Options[i].Name;
							if (m.Enum->Options[i].Value == v.IntValue) p.Values[0] = float(i);
						}
						return;
					}
					break;
				case EngineType::FlagEnum:
					p.Type = GridType::Label;
					if (auto flags = Flags(m))
						for (const EnumOption& option : flags->Options)
							if (option.Value && (v.IntValue & option.Value) == option.Value)
								p.Text += (p.Text.empty() ? "" : ", ") + option.Name;
					if (p.Text.empty()) p.Text = "None";
					if (row.Editable && m.Enum) p.ActionLabel = "Flags";
					return;
				case EngineType::EntityRef: {
					if (v.StringValue == "prefab") { asset(); return; }
					p.Type = GridType::Entity;
					EntityHandle target = entt::null;
					if (v.UIntValue && scene.TryResolveEntityRef(v.UIntValue, target)) p.Text = EntityName(scene, target);
					else if (v.UIntValue) p.Text = "Missing";
					return;
				}
				case EngineType::ComponentRef: {
					p.Type = GridType::Entity;
					EntityHandle target = entt::null;
					if (v.UIntValue && scene.TryResolveEntityRef(v.UIntValue, target))
						p.Text = EntityName(scene, target) + " (" + EditorScriptDiscovery::TypeDisplayName(m.ComponentTypeName) + ")";
					else if (v.UIntValue) p.Text = "Missing";
					return;
				}
				default:
					if (IsAssetType(d.Type)) { asset(); return; }
					break;
				}
				p.Type = GridType::Label;
				switch (d.Type) {
				case EngineType::List: p.Text = std::to_string(v.ListValue.size()) + " items"; break;
				case EngineType::StringList: p.Text = std::to_string(v.StringListValue.size()) + " items"; break;
				case EngineType::Graph:
					p.Type = GridType::Graph;
					p.ActionTooltip = "Open Graph Editor in a separate window";
					if (row.Editable) p.ActionLabel = "Edit";
					return;
				case EngineType::Dictionary: p.Text = "Dictionary"; break;
				case EngineType::NestedList: p.Text = "Nested List"; break;
				default: row.Editable = false; p.ReadOnly = true; p.Text = v.ToString(); return;
				}
				if (row.Editable) p.ActionLabel = "Edit";
			}

			// The grid row's values back into the descriptor's value type.
			void Write(int s, int r, int component = -1) {
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (!row.Editable || !row.Descriptor->Set) return;
				const Kit::Property& p = m_Grid.Sections[size_t(s)].Rows[size_t(r)];
				const PropertyDescriptor& d = *row.Descriptor;
				PropertyValue v = row.Last;
				switch (d.Type) {
				case EngineType::Bool: v.BoolValue = p.Values[0] > .5f; break;
				case EngineType::Int8: case EngineType::Int16: case EngineType::Int32: case EngineType::Int64:
					v.IntValue = LimitInteger(d, std::get<int64_t>(p.Exact[0])); break;
				case EngineType::UInt8: case EngineType::UInt16: case EngineType::UInt32: case EngineType::UInt64:
					v.UIntValue = LimitInteger(d, std::get<uint64_t>(p.Exact[0])); break;
				case EngineType::Float: v.FloatValue = p.Values[0]; break;
				case EngineType::Double:
					v.FloatValue = std::get<double>(p.Exact[0]);
					if (d.Metadata.HasClamp && d.Metadata.ClampMin <= d.Metadata.ClampMax)
						v.FloatValue = std::clamp(v.FloatValue, double(d.Metadata.ClampMin), double(d.Metadata.ClampMax));
					break;
				case EngineType::String: v.StringValue = p.Text; break;
				case EngineType::Vec2: case EngineType::Vec3: case EngineType::Vec4: case EngineType::Color:
					for (int i = 0; i < 4; ++i) v.FloatVec[size_t(i)] = p.Values[i];
					break;
				case EngineType::IntVec2: case EngineType::IntVec3: case EngineType::IntVec4:
					for (int i = 0; i < 4; ++i)
						v.IntVec[size_t(i)] = int32_t(std::clamp<int64_t>(std::get<int64_t>(p.Exact[size_t(i)]),
							std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max()));
					break;
				case EngineType::Enum: {
					const size_t index = size_t(std::max(0.f, p.Values[0]));
					if (!d.Metadata.Enum || index >= d.Metadata.Enum->Options.size()) return;
					v.IntValue = d.Metadata.Enum->Options[index].Value;
					break;
				}
				default: return;
				}
				if (!m_Asset.File.empty()) {
					WriteAsset(row, v);
					if (row.Last != v) {
						auto& field = m_Grid.Sections[s].Rows[r];
						if (m_Asset.Prefab) Fill(*m_Asset.Prefab, m_Asset.Prefab->GetEntity(m_Asset.Root), field, row);
						else Fill(*m_Host.Context().GetEditedScene(), Entity::Null, field, row);
					}
					return;
				}
				Entity entity = Selected();
				if (m_Sections[s].System) {
					auto* scene = SystemScene(s);
					if (!scene || v == row.Last) return;
					entity = Entity::MakeScenePlaceholder(*scene);
				} else if (!entity.IsValid()) return;
				// A change outside an edit gesture (a checkbox, an enum) is a step of its own.
				const bool single = m_EditSection != s || m_EditRow != r;
				if (single) m_EditBefore = Capture(s, r);
				const bool vector = d.Type == EngineType::Vec2 || d.Type == EngineType::Vec3 || d.Type == EngineType::Vec4
					|| d.Type == EngineType::IntVec2 || d.Type == EngineType::IntVec3 || d.Type == EngineType::IntVec4;
				for (Entity& target : Targets(s)) {
					// Other entities keep their own values on the axes that were not edited.
					if (d.Type == EngineType::Color && p.Mixed) {
						// Picking RGB preserves each selected entity's alpha. The alpha slider preserves its RGB.
						PropertyValue own = d.Get(target);
						for (int c = 0; c < 4; ++c)
							if (!(p.Mixed & (1u << c))) own.FloatVec[size_t(c)] = v.FloatVec[size_t(c)];
						d.Set(target, own);
					} else if (vector && component >= 0 && component < 4 && target.GetHandle() != entity.GetHandle()) {
						PropertyValue own = d.Get(target);
						own.FloatVec[size_t(component)] = v.FloatVec[size_t(component)];
						own.IntVec[size_t(component)] = v.IntVec[size_t(component)];
						d.Set(target, own);
					}
					else d.Set(target, v);
				}
				// What the component accepted (clamps, validation), shown on the next refresh unless still editing.
				row.Last = d.Get(entity);
				if (Limited(p, row.Last, d.Type)) Fill(*m_Host.Context().GetEditedScene(), entity, m_Grid.Sections[size_t(s)].Rows[size_t(r)], row);
				if (single) FinishEdit(s, r);
			}

			// The field's own type is the limit too: a byte must not wrap around when 300 is typed.
			template<typename T> static T LimitInteger(const PropertyDescriptor& d, T value) {
				const auto fit = [&]<typename Field>(Field) {
					value = std::clamp(value, T(std::numeric_limits<Field>::min()), T(std::numeric_limits<Field>::max()));
				};
				switch (d.Type) {
				case EngineType::Int8: fit(int8_t{}); break;
				case EngineType::Int16: fit(int16_t{}); break;
				case EngineType::Int32: fit(int32_t{}); break;
				case EngineType::UInt8: fit(uint8_t{}); break;
				case EngineType::UInt16: fit(uint16_t{}); break;
				case EngineType::UInt32: fit(uint32_t{}); break;
				default: break;
				}
				const auto& m = d.Metadata;
				if (m.HasClamp && m.ClampMin <= m.ClampMax) {
					if (double(value) < double(m.ClampMin)) value = T(std::ceil(double(m.ClampMin)));
					else if (double(value) > double(m.ClampMax)) value = T(std::floor(double(m.ClampMax)));
				}
				return value;
			}

			// The component stored another number than the grid holds.
			static bool Limited(const Kit::Property& p, const PropertyValue& stored, EngineType type) {
				const auto differs = [&](const auto& value) { return p.Exact[0] != Kit::ExactNumber(value); };
				switch (type) {
				case EngineType::Int8: case EngineType::Int16: case EngineType::Int32: case EngineType::Int64: return differs(stored.IntValue);
				case EngineType::UInt8: case EngineType::UInt16: case EngineType::UInt32: case EngineType::UInt64: return differs(stored.UIntValue);
				case EngineType::Double: return differs(stored.FloatValue);
				case EngineType::Float: return p.Values[0] != float(stored.FloatValue);
				case EngineType::Vec2: case EngineType::Vec3: case EngineType::Vec4:
					return !std::equal(std::begin(p.Values), std::end(p.Values), stored.FloatVec.begin());
				case EngineType::IntVec2: case EngineType::IntVec3: case EngineType::IntVec4:
					for (size_t i = 0; i < 4; ++i) if (p.Exact[i] != Kit::ExactNumber(int64_t(stored.IntVec[i]))) return true;
					return false;
				default: return false;
				}
			}

			// Also drops the script's stored field values and a C# struct's component data.
			static bool RemoveScripts(Entity entity, const std::string& name) {
				bool removed = false;
				if (!entity.HasComponent<ScriptComponent>()) return false;
				for (size_t i = entity.GetComponent<ScriptComponent>().Scripts.size(); i-- > 0;)
					if (entity.GetComponent<ScriptComponent>().Scripts[i].GetClassName() == name) removed |= ScriptSystem::RemoveScript(entity, i);
				return removed;
			}

			// The entities an edit of section s applies to: the selection (primary first).
			std::vector<Entity> Targets(int s) {
				if (auto* scene = SystemScene(s)) return { Entity::MakeScenePlaceholder(*scene) };
				std::vector<Entity> targets;
				Entity primary = Selected();
				if (!primary.IsValid()) return targets;
				targets.push_back(primary);
				const ComponentInfo* info = size_t(s) < m_Sections.size() ? m_Sections[size_t(s)].Info : nullptr;
				for (Entity& other : Others()) if (!info || !info->has || info->has(other)) targets.push_back(other);
				return targets;
			}

			// The selected entities besides the primary one.
			std::vector<Entity> Others() const {
				if (m_Asset.Prefab) return {};
				std::vector<Entity> others;
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene) return others;
				for (const EntityHandle handle : m_Host.Context().GetSelectedEntities())
					if (handle != m_Host.Context().GetSelection() && scene->IsValid(handle)) others.push_back(scene->GetEntity(handle));
				return others;
			}

			// "Crate" or "3 entities", for undo labels.
			std::string Subject() const {
				if (m_Asset.Prefab) return m_Asset.Name;
				Scene* scene = m_Host.Context().GetEditedScene();
				const size_t count = m_Host.Context().GetSelectedEntities().size();
				if (count > 1) return std::to_string(count) + " entities";
				return scene && m_Host.Context().GetSelection() != entt::null ? EntityName(*scene, m_Host.Context().GetSelection()) : std::string();
			}

			// The property that holds a row's value: a list entry is saved and undone with its list.
			const PropertyDescriptor& Stored(int s, int r) const {
				const auto& rows = m_Sections[size_t(s)].Rows;
				const int list = rows[size_t(r)].Slot.Row;
				return *rows[size_t(list >= 0 ? list : r)].Descriptor;
			}

			std::vector<InspectorEditCommand::Entry> Capture(int s, int r) {
				std::vector<InspectorEditCommand::Entry> entries;
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return entries;
				const RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (row.Descriptor == &k_NoteDescriptor || !row.Descriptor->Get) return entries;
				Scene* scene = m_Host.Context().GetEditedScene();
				if (m_Sections[s].System) {
					if (SystemScene(s)) m_SystemBefore = SceneSystemsEditCommand::Capture(*scene);
					return entries;
				}
				for (Entity& target : Targets(s)) {
					InspectorEditCommand::Entry& entry = entries.emplace_back();
					entry.PersistentId = scene->GetEntityPersistentID(target.GetHandle());
					entry.Before = Stored(s, r).Get(target);
				}
				m_EditKey = { s, r };
				return entries;
			}

			// Use the original editor's property label for one complete gesture.
			void FinishEdit(int s, int r) {
				if (m_SystemBefore) {
					auto before = std::move(*m_SystemBefore);
					m_SystemBefore.reset();
					auto* scene = m_Host.Context().GetEditedScene();
					if (!scene || size_t(s) >= m_Sections.size() || !m_Sections[s].System) return;
					auto after = SceneSystemsEditCommand::Capture(*scene);
					if (before != after)
						m_Host.Context().Record(std::make_unique<SceneSystemsEditCommand>(std::move(before), std::move(after)));
					return;
				}
				std::vector<InspectorEditCommand::Entry> entries = std::move(m_EditBefore);
				m_EditBefore.clear();
				if (entries.empty() || m_EditKey != std::pair{ s, r } || size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				const PropertyDescriptor& d = Stored(s, r);
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || !d.Set) return;
				for (InspectorEditCommand::Entry& entry : entries) {
					EntityHandle handle = entt::null;
					if (scene->TryResolveEntityRef(entry.PersistentId, handle) && scene->IsValid(handle)) entry.After = d.Get(scene->GetEntity(handle));
					else entry.After = entry.Before;
				}
				// Do not replay setters on unchanged members of a mixed selection.
				std::erase_if(entries, [](const auto& entry) { return !entry.PersistentId || entry.Before == entry.After; });
				if (entries.empty()) return;
				if (m_Sections[s].Info && m_Sections[s].Info->typeId == typeid(SkinnedMeshRendererComponent)
					&& (d.Name == "Clip" || d.Name == "RootMotionBone")) m_Signature.clear();
				m_Host.Context().Record(std::make_unique<InspectorEditCommand>(std::move(entries), d.Set,
					d.DisplayName.empty() ? d.Name : d.DisplayName));
			}

			// Mixed marks: the axes where another selected entity holds a different value.
			void MarkMixed(size_t s, size_t r) {
				Kit::Property& p = m_Grid.Sections[s].Rows[r];
				p.Mixed = 0;
				const RowBinding& row = m_Sections[s].Rows[r];
				if (row.Descriptor == &k_NoteDescriptor || !row.Descriptor->Get) return;
				for (const Entity& other : Others()) {
					if (!m_Sections[s].Info->has(other)) continue;
					const PropertyValue v = row.Descriptor->Get(other);
					if (v == row.Last) continue;
					switch (row.Descriptor->Type) {
					case EngineType::Vec2: case EngineType::Vec3: case EngineType::Vec4: case EngineType::Color:
						for (int i = 0; i < 4; ++i) if (v.FloatVec[size_t(i)] != row.Last.FloatVec[size_t(i)]) p.Mixed |= uint8_t(1u << i);
						break;
					case EngineType::IntVec2: case EngineType::IntVec3: case EngineType::IntVec4:
						for (int i = 0; i < 4; ++i) if (v.IntVec[size_t(i)] != row.Last.IntVec[size_t(i)]) p.Mixed |= uint8_t(1u << i);
						break;
					default: p.Mixed = 1; break;
					}
				}
				if (p.Mixed && p.Type == GridType::Asset) p.Tooltip = row.Descriptor->Metadata.Tooltip;
			}

			// The dragged section's component, as the reference field names it: by display name, or by script class.
			bool TakesDraggedComponent(const PropertyDescriptor& d) const {
				if (d.Type != EngineType::ComponentRef || size_t(m_DraggedComponent.Section) >= m_Sections.size()) return false;
				const auto& section = m_Sections[size_t(m_DraggedComponent.Section)];
				const auto& wanted = d.Metadata.ComponentTypeName;
				if (section.Script.empty()) return section.Info && ComponentTarget::FindComponentByDisplayName(wanted) == section.Info;
				if (wanted == section.Script) return true;
				if (section.Type == ScriptType::Native) return wanted == "cpp:" + section.Script;
				if (section.Type == ScriptType::Bolt) return BoltScriptHost::ComponentIdentity(wanted) == section.Script;
				if (const auto* info = SceneManager::GetComponentRegistry().FindBySerializedName(section.Script))
					return ComponentTarget::FindComponentByDisplayName(wanted) == info;
				return ScriptEngine::ManagedTypeNamesMatch(wanted, section.Script);
			}

			void DropComponent(int s, int r) {
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[s].Rows.size() || !m_Asset.File.empty()) return;
				const auto& row = m_Sections[s].Rows[r];
				if (row.Editable && m_DraggedComponent.Entity && TakesDraggedComponent(*row.Descriptor)) SetReference(s, r, m_DraggedComponent.Entity, false);
			}

			static bool IsSceneReference(EngineType type) {
				return type == EngineType::EntityRef || type == EngineType::ComponentRef;
			}

			void DropEntity(int s, int r, Key source) {
				auto& context = m_Host.Context();
				const auto handle = m_Host.DraggedEntity.Resolve(context, source);
				if (handle == entt::null || !m_Asset.File.empty() || !context.SelectedAsset().empty()
					|| size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[s].Rows.size()) return;
				const auto& row = m_Sections[s].Rows[r];
				if (!row.Editable || !IsSceneReference(row.Descriptor->Type)) return;
				auto& scene = *context.GetEditedScene();
				const auto& d = *row.Descriptor;
				if (d.Type == EngineType::ComponentRef && !ComponentTarget::Matches(scene.GetEntity(handle), d.Metadata.ComponentTypeName)) {
					m_Host.ShowStatus(EntityName(scene, handle) + " has no " + EditorScriptDiscovery::TypeDisplayName(d.Metadata.ComponentTypeName), StatusTone::Warning);
					return;
				}
				SetReference(s, r, scene.GetEntityPersistentID(handle), false);
			}

			void SetReference(int s, int r, uint64_t id, bool prefab, const std::string& slice = {}) {
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				Entity entity = Selected();
				if (!row.Editable || (m_Asset.File.empty() && !entity.IsValid() && !SystemScene(s))) return;
				if (Extra(s, r)) {
					if (!prefab) {
						m_Grid.Sections[s].Rows[r].Tag = id;
						CommitExtra(s, r);
					}
					return;
				}
				PropertyValue v = row.Last;
				v.UIntValue = id;
				if (row.Descriptor->Type == EngineType::TextureRef) v.StringValue = row.Descriptor->Metadata.SuppressTextureSlices ? "" : slice;
				if (row.Descriptor->Type == EngineType::EntityRef) v.StringValue = prefab ? "prefab" : "";
				if (row.Descriptor->Type == EngineType::ComponentRef) v.StringValue = row.Descriptor->Metadata.ComponentTypeName;
				CommitProperty(s, r, v);
			}

			void CommitProperty(int s, int r, const PropertyValue& v) {
				auto& row = m_Sections[s].Rows[r];
				if (!m_Asset.File.empty()) {
					WriteAsset(row, v);
					m_Asset.Reload = true;
					return;
				}
				m_EditBefore = Capture(s, r);
				for (Entity& target : Targets(s)) row.Descriptor->Set(target, v);
				FinishEdit(s, r);
				// A mixed selection can change even when its primary entity already held this value.
				if (m_Grid.Sections[s].Rows[r].Mixed) m_Signature.clear();
			}

			// Only the circle reveals an editable asset. Never open a picker for an unresolvable file.
			void RevealReference(int s, int r) {
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				const RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (!row.Descriptor) return;
				const PropertyValue& v = row.Last;
				const bool asset = IsAssetType(row.Descriptor->Type) || (row.Descriptor->Type == EngineType::EntityRef && v.StringValue == "prefab");
				if (!asset) {
					if (row.Editable && (!v.UIntValue || m_Grid.Sections[s].Rows[r].Mixed)) OpenPicker(s, r);
					return;
				}
				if (!v.UIntValue || m_Grid.Sections[s].Rows[r].Mixed || AssetRegistry::IsBuiltIn(v.UIntValue)) return;
				const std::string path = AssetRegistry::ResolvePath(v.UIntValue);
				if (path.empty()) { m_Host.ShowStatus("The asset is missing", StatusTone::Warning); return; }
				m_Host.FocusPanel("Project");
				m_Host.RunCommand("project.reveal " + path);
			}

			// A file dragged from the Project panel onto a reference row: taken when it is an asset of the row's kind.
			void DropAsset(int s, int r) {
				const std::string path = m_Host.Context().GetDraggedAsset();
				if (path.empty() || size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				const RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				const uint64_t id = AssetRegistry::GetOrCreateAssetUUID(path);
				const std::string name = Path::ToUtf8(Path::FromUtf8(path).filename());
				if (!id) { m_Host.ShowStatus(name + " is not an imported asset", StatusTone::Warning); return; }
				const PropertyDescriptor& d = *row.Descriptor;
				const AssetKind kind = AssetRegistry::GetKind(id);
				// Reference rows are nested drop targets. An unrelated script still belongs to the Inspector.
				if ((m_Asset.File.empty() || m_Asset.Prefab) && kind == AssetKind::Script && KindOf(d) != AssetKind::Script) { DropScripts(); return; }
				if (!row.Editable) return;
				if (d.Type == EngineType::EntityRef) {
					if (Extra(s, r)) { m_Host.ShowStatus("Choose a scene entity for this listener", StatusTone::Warning); return; }
					if (kind != AssetKind::Prefab) { m_Host.ShowStatus("Only prefabs go into " + d.Name, StatusTone::Warning); return; }
					SetReference(s, r, id, true);
				} else if (d.Type == EngineType::ComponentRef) {
					m_Host.ShowStatus("Drag an entity from the hierarchy onto " + d.Name, StatusTone::Warning);
					return;
				} else {
					const AssetKind wanted = KindOf(d);
					if (wanted != AssetKind::Unknown && kind != wanted) { m_Host.ShowStatus(name + " is not the kind of asset " + d.Name + " takes", StatusTone::Warning); return; }
					SetReference(s, r, id, false, m_Host.Context().DraggedSlice());
				}
				m_Host.ShowStatus("Set " + d.Name + " to " + name);
			}

			auto ReferenceGuard(int s, int r) {
				return [this, s, r, descriptor = m_Sections[s].Rows[r].Descriptor, selection = m_SeenSelection, scene = m_SeenScene,
					layout = m_LayoutRevision, slot = m_Sections[s].FirstEffect >= 0 || m_Sections[s].Rows[r].Slot.Row >= 0 || m_Sections[s].Rows[r].Descriptor->Name.starts_with("MaterialSlot:")] {
					if ((slot && layout != m_LayoutRevision) || !m_Host.IsPanelShown("Inspector") || selection != m_Host.Context().GetSelectionRevision()
						|| scene != m_Host.Context().GetSceneRevision() || size_t(s) >= m_Sections.size()) return false;
					const auto& section = m_Sections[s];
					const Entity entity = Selected();
					return size_t(r) < section.Rows.size() && section.Rows[r].Descriptor == descriptor
						&& section.Rows[r].Editable && (section.System ? SystemScene(s) != nullptr : m_Asset.File.empty() ? entity.IsValid() && section.Info && section.Info->has(entity)
							: m_Asset.File == m_Host.Context().SelectedAsset());
				};
			}

			void UpdateGraphs(Document& document) {
				m_Curve.Update(m_Host);
				for (size_t s = 0; s < m_Sections.size(); ++s) {
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
						auto& row = m_Sections[s].Rows[r];
						if (row.Descriptor->Type != EngineType::Graph) continue;
						const auto field = m_Grid.FieldKey(int(s), int(r));
						Rect bounds{};
						if (!document.GetBounds(field, bounds) || bounds.Width <= 18 || bounds.Height <= 0) continue;
						auto& property = m_Grid.Sections[s].Rows[r];
						if (field == m_DragGraph) {
							if (!m_RedrawGraph) continue;
							property.Text = m_InlinePlot.Path({ bounds.Width, bounds.Height }, true);
							m_RedrawGraph = false;
						} else {
							if (!property.Text.empty() && row.GraphSize.x == bounds.Width && row.GraphSize.y == bounds.Height) continue;
							CurvePlot plot;
							plot.Load(row.Last.StringValue);
							property.Text = plot.Path({ bounds.Width, bounds.Height }, true);
						}
						row.GraphSize = { bounds.Width, bounds.Height };
						document.SetText(m_Grid.GraphPathKey(int(s), int(r)), property.Text);
					}
				}
			}

			bool HandleGraph(Document& document, const UI::Event& e) {
				if (e.Id != m_DragGraph && e.Type != EventType::PointerDown) return false;
				if (!m_Grid.Owns(e.Id) || !e.Id) return false;
				for (int s = 0; s < int(m_Sections.size()); ++s) {
					for (int r = 0; r < int(m_Sections[s].Rows.size()); ++r) {
						if (e.Id != m_Grid.FieldKey(s, r)) continue;
						const auto& row = m_Sections[s].Rows[r];
						if (!row.Editable || row.Descriptor->Type != EngineType::Graph) return false;
						Rect area{};
						if (!document.GetBounds(e.Id, area)) return false;
						const Vec2 mouse{ e.X - area.X, e.Y - area.Y };
						if (e.Type == EventType::PointerDown) {
							m_InlinePlot.Load(row.Last.StringValue);
							m_InlinePlot.Begin(mouse, { area.Width, area.Height }, false);
							if (m_InlinePlot.Drag >= 0 && document.ClaimPointer(e.Id)) m_DragGraph = e.Id;
						} else if (e.Type == EventType::PointerMove) {
							m_InlinePlot.Move(mouse, { area.Width, area.Height });
							m_RedrawGraph = true;
						} else if (e.Type == EventType::PointerUp || e.Type == EventType::Cancel) {
							m_DragGraph = 0;
							m_Grid.Sections[s].Rows[r].Text.clear();
							if (e.Type == EventType::PointerUp && m_InlinePlot.Changed)
								CommitProperty(s, r, PropertyValue::FromString(EngineType::Graph, CurveEncoding::EncodeCurve(m_InlinePlot.Data)));
						}
						return true;
					}
				}
				return false;
			}

			void OpenGraph(int s, int r) {
				auto& context = m_Host.Context();
				const auto& section = m_Sections[s];
				const auto& property = m_Grid.Sections[s].Rows[r];
				// A commit rebuilds script descriptors. Bind to the field identity, never to the old descriptor address.
				auto read = [this, s, r, title = section.Title(), name = section.Rows[r].Descriptor->Name,
					asset = context.SelectedAsset(), primary = context.GetSelection(), selection = context.GetSelectedEntities()]() -> const std::string* {
					const auto& current = m_Host.Context();
					if (asset != current.SelectedAsset() || primary != current.GetSelection() || selection != current.GetSelectedEntities()
						|| size_t(s) >= m_Sections.size()) return nullptr;
					const auto& binding = m_Sections[s];
					if (title != binding.Title() || size_t(r) >= binding.Rows.size()) return nullptr;
					const auto& row = binding.Rows[r];
					return row.Editable && row.Descriptor->Type == EngineType::Graph && row.Descriptor->Name == name
						? &row.Last.StringValue : nullptr;
				};
				m_Curve.Open(property.Name, std::move(read), [this, s, r](const std::string& encoded) {
					CommitProperty(s, r, PropertyValue::FromString(EngineType::Graph, encoded));
				}, m_Host);
			}

			bool CompositeAction(int s, int r) {
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[s].Rows.size()) return false;
				const auto& row = m_Sections[s].Rows[r];
				if (!row.Descriptor || !row.Editable) return false;
				auto valid = ReferenceGuard(s, r);
				if (!valid()) return false;
				if (row.Descriptor->Name == "__ResetShaderProperties") {
					CommitProperty(s, r, row.Last);
					return true;
				}
				const auto type = row.Descriptor->Type;
				if (type == EngineType::Graph) {
					OpenGraph(s, r);
					return true;
				}
				if (type != EngineType::List && type != EngineType::StringList && type != EngineType::Dictionary
					&& type != EngineType::NestedList && type != EngineType::FlagEnum) return false;
				if (m_Grid.Sections[s].Rows[r].Mixed && type != EngineType::FlagEnum) {
					m_Host.ShowStatus("Select one object to edit differing collections", StatusTone::Warning);
					return true;
				}
				if (type == EngineType::FlagEnum) {
					const auto flags = Flags(row.Descriptor->Metadata);
					if (!flags) return true;
					std::vector<Kit::MenuItem> menu;
					int64_t declared = 0;
					for (const auto& option : flags->Options) declared |= option.Value;
					for (const auto& option : flags->Options) {
						const auto mask = option.Value;
						if (!mask) continue;
						const bool on = (row.Last.IntValue & mask) == mask;
						auto& item = menu.emplace_back(option.Name, [this, s, r, valid, mask, on, declared] {
							if (!valid()) return;
							auto& row = m_Sections[s].Rows[r];
							const auto toggle = [=](PropertyValue value) {
								value.IntValue = (on ? value.IntValue & ~mask : value.IntValue | mask) & declared;
								return value;
							};
							if (!m_Asset.File.empty()) { CommitProperty(s, r, toggle(row.Last)); return; }
							m_EditBefore = Capture(s, r);
							for (Entity& target : Targets(s)) row.Descriptor->Set(target, toggle(row.Descriptor->Get(target)));
							FinishEdit(s, r);
							m_Signature.clear();
						});
						item.Checkable = true;
						item.Checked = on;
					}
					Rect b{};
					m_Host.Context().GetDocument()->GetBounds(m_Grid.ActionKey(s, r), b);
					CollectionEditor::GroupLongMenus(menu);
					m_Host.OpenContextMenu(std::move(menu), b.X, b.Y + b.Height);
					return true;
				}
				auto editor = std::make_shared<CollectionEditor>(m_Host, row.Last, row.Descriptor->Metadata);
				editor->Valid = valid;
				editor->Commit = [this, s, r](const auto& value) { CommitProperty(s, r, value); };
				editor->EntityLabel = [this](uint64_t id) {
					const auto* scene = m_Host.Context().GetEditedScene();
					EntityHandle target = entt::null;
					return scene && scene->TryResolveEntityRef(id, target) ? EntityName(*scene, target) : std::string();
				};
				if (m_Asset.File.empty()) editor->PickEntity = [this](const std::string& component, uint64_t current, std::function<void(uint64_t)> choose) {
					OpenEntityPicker(component, "(None)", current, std::move(choose));
				};
				Rect b{};
				m_Host.Context().GetDocument()->GetBounds(m_Grid.ActionKey(s, r), b);
				editor->Open(b.X, b.Y + b.Height);
				return true;
			}

			void OpenColorMenu(int s, int r, float x, float y) {
				auto* window = Application::GetWindow();
				if (!window) return;
				const auto& p = m_Grid.Sections[s].Rows[r];
				std::array<float, 4> shown;
				std::copy(std::begin(p.Values), std::end(p.Values), shown.begin());
				Kit::MenuItem copy("Copy Color", [window, shown] { window->SetClipboardString(ColorClipboard::Format(shown)); });
				copy.Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				const auto pasted = ColorClipboard::Parse(window->GetClipboardString().c_str());
				Kit::MenuItem paste("Paste Color", [this, s, r, pasted, revision = m_LayoutRevision] {
					if (!pasted || revision != m_LayoutRevision) return;
					const float rgba[4] = { (*pasted)[0], (*pasted)[1], (*pasted)[2], (*pasted)[3] };
					m_Grid.SetColor(s, r, rgba);
				});
				paste.Glyph = EditorIcons::Get("ui_paste", 16, Kit::Icons::Copy);
				paste.Enabled = pasted && !p.ReadOnly;
				if (!pasted) paste.Tooltip = "The clipboard holds no color, such as #ff8800 or 1,0.5,0,1";
				m_Host.OpenContextMenu({ copy, paste }, x, y);
			}

			void OpenReferenceMenu(int s, int r, float x, float y) {
				const auto& field = m_Grid.Sections[s].Rows[r];
				Kit::MenuItem clear("Clear", [this, s, r, valid = ReferenceGuard(s, r)] {
					if (valid()) SetReference(s, r, 0, false);
				});
				clear.Enabled = field.Mixed || m_Sections[s].Rows[r].Last.UIntValue != 0;
				clear.Glyph = Kit::Icons::Close;
				std::vector<Kit::MenuItem> items;
				// Clicking the field picks a scene entity; prefabs are entities too.
				if (m_Sections[s].Rows[r].Descriptor->Type == EngineType::EntityRef && !Extra(s, r)) {
					items.emplace_back("Choose Prefab...", [this, s, r, valid = ReferenceGuard(s, r)] { if (valid()) OpenPrefabPicker(s, r); })
						.Glyph = EditorIcons::Get("file_prefab", 16, Kit::Icons::Search);
				}
				items.push_back(clear);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			// Asset rows offer the project's assets of the row's kind; entity rows the scene's entities.
			void OpenPicker(int s, int r) {
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				const RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (!row.Editable) return;
				const PropertyDescriptor& d = *row.Descriptor;
				if (!IsSceneReference(d.Type)) {
					const auto valid = ReferenceGuard(s, r);
					const auto current = m_Grid.Sections[s].Rows[r].Mixed ? std::nullopt : std::optional(row.Last.UIntValue);
					SettingsWindows::AssetRequest request{ KindOf(d), current, valid };
					request.Choose = [this, s, r](uint64_t id) { SetReference(s, r, id, false); };
					if (d.Type == EngineType::TextureRef && !d.Metadata.SuppressTextureSlices) {
						request.CurrentSlice = row.Last.StringValue;
						request.ChooseSlice = [this, s, r](uint64_t id, const std::string& slice) { SetReference(s, r, id, false, slice); };
					}
					if (!SettingsWindows::OpenAssetPicker(std::move(request))) m_Host.ShowStatus("Could not open the asset picker", StatusTone::Error);
					return;
				}
				if (!m_Asset.File.empty() && d.Type == EngineType::EntityRef) { OpenPrefabPicker(s, r); return; }
				OpenEntityPicker(d.Type == EngineType::ComponentRef ? d.Metadata.ComponentTypeName : std::string(),
					Extra(s, r) && m_Grid.Sections[s].Rows[r].Name == "Target" ? "(Self)" : "(None)", row.Last.UIntValue,
					[this, s, r, valid = ReferenceGuard(s, r)](uint64_t id) { if (valid()) SetReference(s, r, id, false); });
			}

			void OpenPrefabPicker(int s, int r) {
				const auto& row = m_Sections[size_t(s)].Rows[size_t(r)];
				const bool prefab = row.Last.StringValue == "prefab" && !m_Grid.Sections[s].Rows[r].Mixed;
				SettingsWindows::AssetRequest request{ AssetKind::Prefab, prefab ? std::optional(row.Last.UIntValue) : std::nullopt, ReferenceGuard(s, r) };
				request.Choose = [this, s, r](uint64_t id) { SetReference(s, r, id, id != 0); };
				if (!SettingsWindows::OpenAssetPicker(std::move(request))) m_Host.ShowStatus("Could not open the asset picker", StatusTone::Error);
			}

			// component limits the list to entities that have it.
			void OpenEntityPicker(const std::string& component, std::string none, uint64_t current, std::function<void(uint64_t)> choose) {
				auto* scene = m_Host.Context().GetEditedScene();
				if (!scene) return;
				m_EntityPicker.Close();
				m_EntityPicker.Add(0, std::move(none));
				auto& registry = scene->GetRegistry();
				for (const EntityHandle entity : registry.view<EntityHandle>()) {
					if (!registry.valid(entity) || m_Host.Context().IsEditorOnly(entity)) continue;
					if (!component.empty() && !ComponentTarget::Matches(scene->GetEntity(entity), component)) continue;
					m_EntityPicker.Add(scene->GetEntityPersistentID(entity), EntityName(*scene, entity));
				}
				m_EntityPicker.Open(current, std::move(choose));
			}

			enum class SourceKind { Script, Component, Struct, System };

			const std::vector<EditorScriptDiscovery::ScriptEntry>& ScriptSources() {
				const auto version = AssetRegistry::GetChangeVersion();
				// Structs are only recognised once a script reload registered them.
				const auto generation = SceneManager::GetComponentRegistry().GetGeneration();
				const auto revision = EditorScriptDiscovery::GetSourceRevision();
				if (version != m_SourceVersion || generation != m_SourceGeneration || revision != m_SourceRevision) {
					m_SourceRevision = revision;
					m_SourceGeneration = generation;
					m_Sources = ProjectScripts(m_Host.Context().GetPaths().Assets);
					m_SourceVersion = version;
				}
				return m_Sources;
			}

			std::filesystem::path SourceFor(const std::string& name, ScriptType type, SourceKind kind, std::string_view serialized = {}) {
				const auto identity = EditorScriptDiscovery::TypeDisplayName(name);
				const EditorScriptDiscovery::ScriptEntry* match = nullptr;
				bool ambiguous = false;
				for (const auto& entry : ScriptSources()) {
					if (entry.Path.empty() || entry.IsGlobalSystem || (type != ScriptType::Unknown && entry.Type != type)
						|| entry.IsManagedComponent != (kind == SourceKind::Component) || entry.IsNativeComponent != (kind == SourceKind::Struct)
						|| entry.IsSceneSystem != (kind == SourceKind::System)) continue;
					const auto candidate = EditorScriptDiscovery::TypeDisplayName(entry.ClassName);
					if (candidate == identity || (!serialized.empty() && entry.ClassName == serialized)
						|| (!entry.NativeName.empty() && entry.NativeName == name)) {
						match = &entry;
						ambiguous = false;
						break;
					}
					// Legacy scene files can store an unqualified C# name.
					if (entry.Type == ScriptType::Managed && EditorScriptDiscovery::ShortClassName(candidate) == identity) {
						ambiguous |= match && match->Path != entry.Path;
						match = &entry;
					}
				}
				std::error_code error;
				if (!match || ambiguous || !std::filesystem::is_regular_file(match->Path, error)) return {};
				return match->Path;
			}

			static std::string SourceTip(const std::filesystem::path& path) {
				return path.empty() ? "Source file unavailable" : "Double-click to open script\n" + Path::ToUtf8(path);
			}

			void SourceClicked(Key key, const std::filesystem::path& path) {
				if (path.empty()) return;
				const double now = Time::GetRealtimeSinceStartup();
				const bool twice = key == m_LastSourceKey && path == m_LastSourcePath && now - m_LastSourceClick < .4;
				m_LastSourceKey = twice ? 0 : key;
				m_LastSourcePath = path;
				m_LastSourceClick = now;
				if (!twice) return;
				std::error_code error;
				if (std::filesystem::is_regular_file(path, error)) ExternalEditor::OpenFile(Path::ToUtf8(path));
				else {
					m_Host.ShowStatus("Source file unavailable: " + Path::ToUtf8(path), StatusTone::Warning);
					m_SourceVersion = ~0ull;
					m_Signature.clear();
					m_Host.Invalidate();
				}
			}

			static void AddSourceRow(Kit::PropertySection& section, SectionBinding& binding, const std::filesystem::path& path) {
				binding.Source = path;
				Kit::Property& button = section.Rows.emplace_back();
				button.Type = GridType::Label;
				button.Name = "Script";
				button.ReadOnly = path.empty();
				button.ActionLabel = path.empty() ? "Unavailable" : Path::ToUtf8(path.filename());
				button.ActionTooltip = SourceTip(path);
				binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
			}

			void AddScriptSection(Scene& scene, Entity& entity, const SectionSpec& spec, const ScriptInspectionProperties& fields) {
				const Kit::Palette& palette = m_Host.Palette();
				const auto& name = spec.Script;
				const auto type = spec.Type;
				const bool component = spec.ManagedComponent;
				const bool isStruct = !component && !spec.System && IsScriptStruct(name);
				SectionBinding& binding = m_Sections.emplace_back(spec);
				Kit::PropertySection& section = m_Grid.Sections.emplace_back();
				section.Title = EditorScriptDiscovery::ClassDisplayName(name);
				if (spec.System) {
					section.Toggle = true;
					section.Enabled = scene.IsSceneSystemEnabled(name);
				} else section.Title += type == ScriptType::Native ? " (C++ Script)" : type == ScriptType::Bolt ? " (Bolt Script)"
					: component || isStruct ? " (C# Component)" : " (C# Script)";
				const auto icon = ComponentGlyph(component ? "script" : EditorScriptDiscovery::ScriptIconName(type));
				section.Glyph = EditorIcons::Get(icon, 20, Kit::Icons::Script);
				section.IconColor = ComponentIconTint(icon, palette);
				const auto known = m_Expanded.find(fields.Name);
				section.Expanded = known == m_Expanded.end() || known->second;
				section.Menu = true;
				section.Movable = !m_Asset.Prefab;
				if (!spec.System && !m_Asset.Prefab) section.DragGroup = k_ComponentDragGroup;
				if (!spec.System) binding.Status.Read(entity, name, type, component);
				AddSourceRow(section, binding, SourceFor(name, type, spec.System ? SourceKind::System : component ? SourceKind::Component : isStruct ? SourceKind::Struct : SourceKind::Script, name));
				for (const auto& field : fields.Properties) {
					if (!field.Get || (field.Metadata.ReadOnly && !Preferences::Get().DetailedInspector)) continue;
					RowBinding& row = binding.Rows.emplace_back();
					row.Descriptor = &field;
					row.Last = field.Get(entity);
					Fill(scene, entity, section.Rows.emplace_back(), row);
					AppendList(scene, entity, binding, section);
				}
			}

			void BuildPrefabBar(WidgetTree& tree) {
				const auto& p = m_Host.Palette();
				auto row = MakeWidget(k_PrefabBar, k_Column, Kind::Row);
				row.Height = 28;
				row.Padding = 3;
				row.Gap = 2;
				row.AlignY = .5f;
				tree.Add(row);
				auto title = MakeLabel(k_PrefabTitle, row.Id, p.Accent, 13.5f);
				title.Width = 0;
				title.Padding = 4;
				title.AlignY = .5f;
				if (m_Overrides.Path.empty()) {
					tree.Add(title, "Prefab Instance (source missing)");
					return;
				}
				tree.Add(title, m_Overrides.Target == m_Overrides.Root ? "Prefab" : "Prefab (child)");
				const auto button = [&](Key id, const char* text, const char* tip, bool enabled, float width) {
					auto w = MakeWidget(id, row.Id, Kind::Button);
					w.Width = width;
					w.Height = 22;
					w.FontSize = 13.5f;
					w.Padding = 0;
					w.Align = TextAlign::Center;
					w.AlignY = .5f;
					w.Radius = p.IsPill() ? 11.f : 3.f;
					w.Background = 0x00000001;
					w.Foreground = enabled ? p.Text : p.MutedText;
					w.BorderWidth = -1;
					if (!enabled) w.Options |= Disabled;
					Kit::AddTip(tree, w, text, text, tip);
				};
				button(k_PrefabReveal, "Select", "Show the prefab in Project", true, 50);
				const bool edit = !m_Host.Context().IsPlaying();
				button(k_PrefabApply, "Apply", "Update the prefab and its instances, keeping the root name, position and rotation local",
					edit && m_Overrides.CanApply, 48);
				button(k_PrefabRevert, "Revert", "Restore the entire instance from the prefab, including root placement",
					edit && m_Overrides.CanRevert, 52);
				auto line = MakeWidget(k_HeaderLine, k_Column, Kind::Box);
				line.Height = 1;
				line.Background = m_Grid.LineColor;
				tree.Add(line);
			}

			void ChangeOverrides(EntityHandle target, bool apply, const ComponentInfo* info = nullptr, const std::string& field = {}) {
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene || context.IsPlaying() || context.IsEditingPrefab() || context.GetSelection() != target
					|| context.GetSelectedEntities().size() != 1) return;
				FinishEdits();
				context.SettlePreview();
				const auto state = PrefabOverrides::Read(*scene, target);
				if (state.Path.empty() || (info ? !state.Has(info->serializedName) : !(apply ? state.CanApply : state.CanRevert))) return;
				if (!field.empty() && (!info || !state.Changes.FindMember(info->serializedName + "." + field))) return;
				const auto rootId = scene->GetEntityPersistentID(state.Root);
				bool ok = false;
				if (apply) {
					size_t refreshed = 0;
					ok = state.Apply(*scene, info, refreshed);
					context.PrefabInstancesRefreshed(refreshed);
					context.Select(state.AfterRefresh(*scene, rootId));
				} else {
					context.RecordStructure(info ? "Revert Prefab " + (field.empty() ? info->displayName : field) : "Revert Prefab",
						{ state.Root }, [&] {
							EntityHandle root = state.Root;
							if (info) ok = state.RevertComponent(*scene, *info, field);
							else {
								const auto replacement = SceneSerializer::RevertPrefabInstanceOverride(*scene, root, {});
								ok = replacement != entt::null;
								if (ok) root = replacement;
							}
							return std::vector<EntityHandle>{ root };
						});
					if (ok && !info) context.Select(state.AfterRefresh(*scene, rootId));
				}
				m_Signature.clear();
				m_Host.Invalidate();
				if (ok) m_Host.ShowStatus(apply ? "Applied changes to prefab" : "Reverted prefab overrides");
				else m_Host.ShowStatus(apply ? "Could not apply prefab overrides. Check the Log." : "Could not revert prefab overrides.", StatusTone::Warning);
			}

			void AddPrefabActions(std::vector<Kit::MenuItem>& items, const ComponentInfo* info) {
				const auto target = m_Overrides.Target;
				if (m_Host.Context().IsPlaying() || target != m_Host.Context().GetSelection()
					|| m_Overrides.Path.empty() || !m_Overrides.Has(info->serializedName)) return;
				items.push_back(Kit::MenuItem::Sep());
				auto& fields = items.emplace_back("Revert Field");
				for (const auto& [key, value] : m_Overrides.Changes.GetMembers()) {
					const auto dot = key.find('.');
					if (key.substr(0, dot) != info->serializedName) continue;
					const auto field = dot == std::string::npos ? std::string{} : key.substr(dot + 1);
					fields.Add({ field.empty() ? key : field, [this, target, info, field] { ChangeOverrides(target, false, info, field); } });
				}
				items.emplace_back("Revert Component", [this, target, info] { ChangeOverrides(target, false, info); });
				items.emplace_back("Apply Component", [this, target, info] { ChangeOverrides(target, true, info); });
			}

			std::string RemovalBlocker(const ComponentInfo& info) const {
				if (!info.remove) return info.displayName + " cannot be removed.";
				if (!IsTransform(info)) return {};
				const auto& context = m_Host.Context();
				Scene* scene = m_Asset.Prefab ? m_Asset.Prefab.get() : context.GetEditedScene();
				const auto selection = m_Asset.Prefab ? std::vector<EntityHandle>{m_Asset.Root} : context.GetSelectedEntities();
				if (!scene || selection.empty()) return "Select an entity first.";

				// Include indirect requirements even if an intermediate component is missing.
				const auto& registry = SceneManager::GetComponentRegistry();
				std::unordered_set<std::type_index> requiredBy{ info.typeId };
				const auto dependsOnTransform = [&](const ComponentInfo& other) {
					return NeedsTransform2D(other.typeId, info.typeId) || std::any_of(other.dependsOn.begin(), other.dependsOn.end(),
						[&](std::type_index dependency) { return requiredBy.contains(dependency); });
				};
				size_t previous;
				do {
					previous = requiredBy.size();
					registry.ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& other) {
						if (other.isDynamic || requiredBy.contains(other.typeId)) return;
						if (dependsOnTransform(other)) requiredBy.insert(other.typeId);
					});
				} while (requiredBy.size() != previous);

				// Multi-selection only displays shared sections. A hidden component can still block the entire edit.
				std::string names;
				registry.ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& other) {
					if (other.typeId == info.typeId || !other.has) return;
					const bool required = dependsOnTransform(other);
					// Text renders in a UI rect or in world space with a regular 2D transform.
					const bool text = other.typeId == typeid(TextRendererComponent) && info.typeId != typeid(Transform3DComponent);
					if (!required && !text) return;
					for (const auto handle : selection) {
						if (!scene->IsValid(handle)) continue;
						Entity entity = scene->GetEntity(handle);
						if (!other.has(entity)) continue;
						if (!required && entity.HasComponent<Transform2DComponent>() && entity.HasComponent<RectTransform2DComponent>()) continue;
						if (!names.empty()) names += ", ";
						names += other.displayName;
						break;
					}
				});
				return names.empty() ? std::string{} : info.displayName + " is required by " + names + ".";
			}

			static const std::string& PrefabKey(const ComponentInfo& info) {
				return info.serializedName.empty() ? info.displayName : info.serializedName;
			}

			bool ResetInherited(int s) {
				if (!m_Asset.Prefab || size_t(s) >= m_Sections.size()) return false;
				const auto& section = m_Sections[s];
				if (!section.CanRevert && !section.Removed) return false;
				const auto key = PrefabKey(*section.Info);
				return EditComponents("Restore " + key, [&](Scene& world, EntityHandle root) {
					return ResetPrefabVariantComponent(world, root, key);
				});
			}

			bool RemovePrefabSection(int s) {
				if (!m_Asset.Prefab || size_t(s) >= m_Sections.size() || m_Sections[s].Removed) return false;
				const auto& section = m_Sections[s];
				const auto* info = section.Info;
				if (section.Script.empty() && !RemovalBlocker(*info).empty()) return false;
				return EditComponents("Remove " + section.Title(), [&](Scene& world, EntityHandle root) {
					if (!section.Script.empty()) {
						auto* scripts = world.GetRegistry().try_get<ScriptComponent>(root);
						if (!scripts) return false;
						if (section.ManagedComponent) return scripts->RemoveManagedComponent(section.Script);
						return RemoveScripts(world.GetEntity(root), section.Script);
					}
					auto entity = world.GetEntity(root);
					if (!info->has(entity)) return false;
					info->remove(entity);
					return true;
				});
			}

			void OpenSectionMenu(int s, float x, float y) {
				if (m_Asset.Prefab && size_t(s) < m_Sections.size()) {
					const auto& section = m_Sections[s];
					const auto valid = [this, revision = m_LayoutRevision] { return revision == m_LayoutRevision; };
					std::vector<Kit::MenuItem> items;
					if (section.CanRevert || section.Removed)
						items.emplace_back(section.Removed ? "Restore" : "Revert to Base", [this, valid, s] { if (valid()) ResetInherited(s); });
					if (!section.Removed) {
						auto& remove = items.emplace_back(section.Script.empty() || section.ManagedComponent ? "Remove Component" : "Remove Script",
							[this, valid, s] { if (valid()) RemovePrefabSection(s); });
						if (section.Script.empty()) remove.Tooltip = RemovalBlocker(*section.Info);
						remove.Enabled = remove.Tooltip.empty();
						remove.Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
					}
					m_Host.OpenContextMenu(std::move(items), x, y);
					return;
				}
				if (!m_Asset.File.empty() || size_t(s) >= m_Sections.size()) return;
				const ComponentInfo* info = m_Sections[size_t(s)].Info;
				std::vector<Kit::MenuItem> items;
				const auto canMove = [&](int to) {
					return m_Grid.Sections[s].Movable && size_t(to) < m_Sections.size() && m_Grid.Sections[to].Movable;
				};
				auto& up = items.emplace_back("Move Up", [this, s] { MoveSection(s, s - 1); });
				up.Glyph = EditorIcons::Get("arrow_up", 16, Kit::Icons::ChevronUp);
				up.Enabled = canMove(s - 1);
				auto& down = items.emplace_back("Move Down", [this, s] { MoveSection(s, s + 1); });
				down.Glyph = EditorIcons::Get("arrow_down", 16, Kit::Icons::ChevronDown);
				down.Enabled = canMove(s + 1);
				items.push_back(Kit::MenuItem::Sep());
				if (m_Sections[s].System) {
					items.emplace_back("Remove System", [this, s, name = m_Sections[s].Script] {
						if (auto* scene = SystemScene(s); scene && m_Sections[s].Script == name)
							EditSystems(*scene, [&] { return scene->RemoveSceneSystem(size_t(s)); });
					}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
					m_Host.OpenContextMenu(std::move(items), x, y);
					return;
				}
				if (const std::string script = m_Sections[size_t(s)].Script; !script.empty()) {
					const bool component = m_Sections[size_t(s)].ManagedComponent;
					items.emplace_back(component ? "Remove Component" : "Remove Script", [this, script, component] {
						EditComponents("Remove " + script + " from " + Subject(), [&](Scene& scene, EntityHandle e) {
							auto* scripts = scene.GetRegistry().try_get<ScriptComponent>(e);
							if (!scripts) return false;
							if (component) return scripts->RemoveManagedComponent(script);
							return RemoveScripts(scene.GetEntity(e), script);
						});
					}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
					m_Host.OpenContextMenu(std::move(items), x, y);
					return;
				}
				items.emplace_back("Copy Component", [this, info] {
					Entity entity = Selected();
					if (!entity.IsValid()) return;
					m_ComponentClipboard = { info->serializedName, SceneSerializer::SerializeComponent(*m_Host.Context().GetEditedScene(), entity.GetHandle(), info->serializedName) };
					m_Host.ShowStatus("Copied the values of " + info->displayName);
				}).Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				const auto& registry = SceneManager::GetComponentRegistry();
				const ComponentInfo* copied = m_ComponentClipboard.first.empty() ? nullptr : registry.FindBySerializedName(m_ComponentClipboard.first);
				if (copied && (!copied->has || !copied->add)) copied = nullptr;
				Kit::MenuItem& paste = items.emplace_back("Paste Component", [this, name = m_ComponentClipboard.first] {
					const auto& registry = SceneManager::GetComponentRegistry();
					const ComponentInfo* copied = registry.FindBySerializedName(name);
					if (!copied) return;
					const Json::Value values = m_ComponentClipboard.second;
					// Entities without the component get it, unless it conflicts with one they have.
					const bool pasted = EditComponents("Paste " + copied->displayName + " to " + Subject(), [&](Scene& scene, EntityHandle e) {
						const Entity entity = scene.GetEntity(e);
						if (!copied->has(entity) && !registry.AddWithDependencies(entity, *copied)) return false;
						return SceneSerializer::DeserializeComponent(scene, e, name, values);
					});
					m_Host.ShowStatus((pasted ? "Pasted " : "Could not paste ") + copied->displayName, pasted ? StatusTone::Info : StatusTone::Warning);
				});
				if (copied) paste.Tooltip = "Paste " + copied->displayName;
				paste.Glyph = EditorIcons::Get("ui_paste", 16, Kit::Icons::Copy);
				paste.Enabled = copied != nullptr;
				items.emplace_back("Restore Defaults", [this, info] { EditComponents("Reset " + info->displayName + " of " + Subject(), [&](Scene& scene, EntityHandle e) {
					return SceneSerializer::ResetComponent(scene, e, info->serializedName);
				}); }).Glyph = EditorIcons::Get("reset", 16, Kit::Icons::Refresh);
				AddPrefabActions(items, info);
				items.push_back(Kit::MenuItem::Sep());
				Kit::MenuItem& remove = items.emplace_back("Remove Component", [this, info] {
					if (auto reason = RemovalBlocker(*info); !reason.empty()) {
						m_Host.ShowStatus(reason, StatusTone::Warning);
						return;
					}
					EditComponents("Remove " + info->displayName + " from " + Subject(), [&](Scene& scene, EntityHandle e) {
						Entity entity = scene.GetEntity(e);
						if (!info->has(entity)) return false;
						info->remove(entity);
						return true;
					});
				});
				remove.Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				remove.Tooltip = RemovalBlocker(*info);
				remove.Enabled = remove.Tooltip.empty();
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			// ---- Add Component popup: the editor's (Gui/AddComponentPopup.cpp): a search field over a tree of
			// categories (General, Rendering, Physics, Audio, then the registry's others), C# components and scripts ----

			struct AddEntry {
				std::string Label, Icon, Tip;
				bool Enabled = true;
				const ComponentInfo* Info = nullptr;
				// Scripts, and C# structs, which are attached through their script.
				EditorScriptDiscovery::ScriptEntry Script;
			};
			struct AddCategory { std::string Name; std::vector<AddEntry> Entries; };
			// A row of the popup: a category header (Entry < 0) or one entry.
			struct AddRow { int Category = -1, Entry = -1; };

			// Supplement the compiled catalog with C# files awaiting compilation.
			static std::vector<EditorScriptDiscovery::ScriptEntry> ProjectScripts(const std::string& assets) {
				std::vector<EditorScriptDiscovery::ScriptEntry> entries;
				EditorScriptDiscovery::CollectProjectScriptEntries(entries);
				if (!EngineModules::IsActive(EngineModule::CSharp)) return entries;

				// Index once so each new declaration only searches its own file.
				std::unordered_map<std::string, size_t> managed;
				for (size_t i = 0; i < entries.size(); ++i)
					if (entries[i].Type == ScriptType::Managed)
						managed.try_emplace(EditorScriptDiscovery::TypeDisplayName(entries[i].ClassName), i);
				std::vector<EditorScriptDiscovery::ScriptEntry> declarations;
				std::error_code error;
				for (std::filesystem::recursive_directory_iterator it(Path::FromUtf8(assets), std::filesystem::directory_options::skip_permission_denied, error), end;
					!error && it != end; it.increment(error)) {
					if (!it->is_regular_file(error) || !EditorScriptDiscovery::IsCSharpScriptExtension(Path::ToUtf8(it->path().extension()))) continue;
					declarations.clear();
					CollectCSharpFile(it->path(), declarations);
					for (auto& declaration : declarations) {
						const auto [known, added] = managed.try_emplace(declaration.ClassName, entries.size());
						if (added) entries.push_back(std::move(declaration));
						else {
							auto& compiled = entries[known->second];
							if (compiled.Path.empty() && !compiled.IsPackage()) compiled.Path = declaration.Path;
						}
					}
				}
				EditorScriptDiscovery::SortScriptEntries(entries);
				return entries;
			}

			std::vector<AddCategory> AddCategories() {
				std::vector<AddCategory> categories;
				if (m_AddSystems) {
					const auto* scene = m_Host.Context().GetEditedScene();
					if (!scene) return categories;
					AddCategory systems{ "Systems", {} };
					std::unordered_set<std::string> seen;
					for (const auto& script : ScriptSources()) {
						if (!script.IsSceneSystem || HasSystem(*scene, script.ClassName)
							|| !seen.insert(EditorScriptDiscovery::TypeDisplayName(script.ClassName)).second) continue;
						AddEntry entry;
						entry.Script = script;
						entry.Label = EditorScriptDiscovery::MenuLabel(script);
						entry.Icon = ComponentGlyph(EditorScriptDiscovery::ScriptIconName(script.Type));
						entry.Tip = Path::ToUtf8(script.Path);
						systems.Entries.push_back(std::move(entry));
					}
					if (!systems.Entries.empty()) categories.push_back(std::move(systems));
					return categories;
				}
				Entity entity = Selected();
				if (!entity.IsValid()) return categories;
				const ComponentRegistry& registry = SceneManager::GetComponentRegistry();
				const std::vector<Entity> others = Others();
				const auto category = [&](const std::string& name) -> AddCategory& {
					for (AddCategory& c : categories) if (c.Name == name) return c;
					return categories.emplace_back(AddCategory{ name, {} });
				};
				for (const char* name : { "General", "Rendering", "Physics", "Audio" }) category(name);
				const auto& sources = ScriptSources();
				registry.ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
					if (info.category != ComponentCategory::Component || !info.IsModuleActive() || !info.add || !info.has) return;
					if (info.displayName == "Scripts" || info.displayName == "Name") return;
					AddEntry entry;
					entry.Label = EditorScriptDiscovery::TypeDisplayName(info.displayName);
					entry.Icon = std::string(ComponentIconName(info));
					entry.Info = &info;
					if (info.isDynamic && !info.IsBoltStruct()) {
						const auto source = std::find_if(sources.begin(), sources.end(), [&](const auto& script) {
							return script.IsNativeComponent && script.Type != ScriptType::Bolt && script.ClassName == info.serializedName;
						});
						if (source != sources.end()) entry.Script = *source;
					}
					const auto has = [&](const Entity& e) { return entry.Script.ClassName.empty() ? info.has(e) : HasScriptEntry(e, entry.Script); };
					bool onAll = has(entity);
					for (const Entity& other : others) onAll = onAll && has(other);
					const ComponentInfo* conflict = onAll ? nullptr : registry.FindConflict(entity, info.typeId);
					entry.Enabled = !onAll && !conflict;
					entry.Tip = onAll ? "Already added" : conflict ? "Conflicts with " + EditorScriptDiscovery::TypeDisplayName(conflict->displayName) : entry.Label;
					category(info.subcategory.empty() ? "General" : info.subcategory).Entries.push_back(std::move(entry));
				});
				AddCategory components{ "Components (C#)", {} }, project{ "Scripts", {} };
				std::map<std::string, AddCategory> packages;
				for (const auto& script : sources) {
					if (script.IsSceneSystem || script.IsGlobalSystem || script.IsNativeComponent) continue;
					AddEntry entry;
					entry.Script = script;
					entry.Label = script.IsPackage() ? EditorScriptDiscovery::ShortClassName(script.ClassName) : EditorScriptDiscovery::MenuLabel(script);
					entry.Icon = ComponentGlyph(script.IsManagedComponent ? "script" : EditorScriptDiscovery::ScriptIconName(script.Type));
					bool present = HasScriptEntry(entity, script);
					for (const Entity& other : others) present = present && HasScriptEntry(other, script);
					entry.Enabled = !present;
					entry.Tip = present ? "Already added" : script.IsPackage() ? script.ClassName : Path::ToUtf8(script.Path);
					if (script.IsPackage()) { packages[EditorScriptDiscovery::PackageDisplayName(script.Package)].Entries.push_back(std::move(entry)); continue; }
					(script.IsManagedComponent ? components : project).Entries.push_back(std::move(entry));
				}
				if (!components.Entries.empty()) categories.push_back(std::move(components));
				categories.push_back(std::move(project));
				for (auto& [name, package] : packages)
					for (auto& entry : package.Entries) category(name).Entries.push_back(std::move(entry));
				std::erase_if(categories, [](const AddCategory& c) { return c.Entries.empty(); });
				return categories;
			}

			void CloseAddPopup() { m_AddOpen = false; m_Host.Invalidate(); }

			// The rows the popup shows: categories with their open entries, or every match while searching.
			std::vector<AddRow> AddRows() const {
				std::vector<AddRow> rows;
				const auto lower = [](std::string text) { for (char& c : text) c = char(std::tolower(uint8_t(c))); return text; };
				const std::string query = lower(m_AddQuery);
				for (int c = 0; c < int(m_AddCategories.size()); ++c) {
					const AddCategory& category = m_AddCategories[size_t(c)];
					if (!m_AddSystems && query.empty()) {
						rows.push_back({ c, -1 });
						// A category just closed keeps its entries while they fold shut.
						if (!m_AddExpanded.contains(category.Name) && !m_AddFolds.Closing(AddGroupKey(c))) continue;
					}
					for (int e = 0; e < int(category.Entries.size()); ++e) {
						const auto& entry = category.Entries[size_t(e)];
						if (query.empty() || lower(entry.Label).find(query) != std::string::npos
							|| (m_AddSystems && lower(entry.Tip).find(query) != std::string::npos)) rows.push_back({ c, e });
					}
				}
				return rows;
			}

			void BuildAddPopup(WidgetTree& tree, Key overlay) {
				if (!m_AddOpen) return;
				const Kit::Palette& p = m_Host.Palette();
				Widget box = MakeWidget(k_AddPopup, overlay, Kind::Column);
				box.ZIndex = 60;
				box.Width = k_AddWidth;
				box.Height = m_AddHeight;
				box.Padding = 8;
				box.Gap = 6;
				box.Radius = p.IsPill() ? 16.f : 4.f;
				box.Background = p.Popup;
				box.BorderWidth = 1;
				box.BorderColor = p.Border;
				box.ShadowColor = 0x00000070;
				box.ShadowBlur = 18;
				box.ShadowY = 6;
				if (p.IsGlass()) { box.BackdropBlur = p.Glass * 1.6f; box.Refraction = p.GlassRefraction; }
				const Key content = m_AddWindow.Build(tree, box, k_AddHandle, m_AddSystems ? "Add System" : "Add Component", p.MutedText);
				// "Search components..." with a magnifier, as the editor's search field.
				Widget search = MakeWidget(k_AddPopup + 2, content, Kind::Row);
				search.Style = FieldFrame;
				search.Height = 28;
				search.Gap = 4;
				search.Radius = p.IsPill() ? 15.f : 4.f;
				search.Background = p.IsGlass() ? p.Background : p.FieldFill();
				tree.Add(search);
				Widget lead = MakeWidget(k_AddPopup + 3, k_AddPopup + 2, Kind::Spacer);
				lead.Width = 6;
				tree.Add(lead);
				Kit::AddIcon(tree, k_AddPopup + 4, k_AddPopup + 2, EditorIcons::Get("search", 15, Kit::Icons::Search), 15, p.MutedText);
				Widget field = MakeWidget(k_AddSearch, k_AddPopup + 2, Kind::TextField);
				field.Height = 28;
				field.AlignY = .5f;
				field.FontSize = 14;
				field.Padding = 4;
				field.Background = 0x00000001;
				field.Foreground = p.Text;
				field.BorderWidth = -1;
				field.MaxLength = 64;
				tree.Add(field, m_AddQuery, m_AddSystems ? "Search systems" : "Search components", m_AddSystems ? "Search systems..." : "Search components...");
				Widget line = MakeWidget(k_AddPopup + 6, content, Kind::Box);
				line.Height = 1;
				line.Background = p.Line;
				tree.Add(line);
				Widget scroll = MakeWidget(k_AddPopup + 7, content, Kind::Scroll);
				tree.Add(scroll);
				Widget list = MakeWidget(k_AddPopup + 8, k_AddPopup + 7, Kind::Column);
				list.Height = -1;
				list.Gap = 1;
				tree.Add(list);
				m_AddRowsShown = AddRows();
				const size_t shown = m_AddRowsShown.size();
				for (size_t i = 0; i < shown; ++i) {
					const AddRow& r = m_AddRowsShown[i];
					const AddCategory& category = m_AddCategories[size_t(r.Category)];
					const bool header = r.Entry < 0;
					const AddEntry* entry = header ? nullptr : &category.Entries[size_t(r.Entry)];
					const Key key = k_AddPopup + 20 + Key(i) * 5;
					Widget row = MakeWidget(key, k_AddPopup + 8, Kind::Button);
					row.Height = k_AddRowHeight - 1;
					row.Padding = 0;
					row.Radius = p.IsPill() ? row.Height * .5f : 4;
					row.Background = 0x00000001;
					row.BorderWidth = -1;
					row.Options = header || entry->Enabled ? 0u : uint32_t(Disabled);
					// Entries of a category sit in a column that folds open and shut under its header.
					if (!header && !m_AddSystems && m_AddQuery.empty()) row.Parent = AddGroupKey(r.Category);
					tree.Add(row, {}, header ? category.Name : entry->Label, header ? std::string_view() : std::string_view(entry->Tip));
					Widget content = MakeWidget(key + 1, key, Kind::Row);
					content.Gap = 8;
					content.AlignY = .5f;
					tree.Add(content);
					Widget indent = MakeWidget(key + 2, key + 1, Kind::Spacer);
					// Entries sit under their category's chevron; a search lists them without headers.
					indent.Width = header ? 4.f : !m_AddSystems && m_AddQuery.empty() ? 20.f : 4.f;
					tree.Add(indent);
					if (header) {
						const bool open = m_AddExpanded.contains(category.Name);
						char chevron[128];
						Kit::AddIcon(tree, key + 3, key + 1, Kit::Icon{ Kit::ChevronPath(m_AddFolds.Angle(AddGroupKey(r.Category), open), chevron) }, 9, p.MutedText, 1.5f);
					} else {
						Kit::AddIcon(tree, key + 3, key + 1, EditorIcons::Get(entry->Icon, 16, Kit::Icons::Gear), 16,
							ComponentIconTint(entry->Icon, p));
					}
					Widget label = MakeLabel(key + 4, key + 1, header || entry->Enabled ? p.Text : p.MutedText, 14);
					label.Width = 0;
					label.AlignY = .5f;
					label.Overflow = TextOverflow::Ellipsis;
					tree.Add(label, header ? category.Name : entry->Label);
					if (header && m_AddQuery.empty() && i + 1 < shown && m_AddRowsShown[i + 1].Category == r.Category) {
						Widget group = MakeWidget(AddGroupKey(r.Category), k_AddPopup + 8, Kind::Column);
						group.Height = -1;
						group.Gap = 1;
						group.Options = m_AddFolds.ContentOptions(AddGroupKey(r.Category));
						tree.Add(group);
					}
				}
				if (m_AddRowsShown.empty()) {
					Widget note = MakeLabel(k_AddPopup + 9, k_AddPopup + 8, p.MutedText, 13);
					note.Width = 0;
					note.Padding = 6;
					tree.Add(note, m_AddSystems ? "No system matches" : "No component matches");
				}
			}

			void HandleAddEvent(Document& document, const UI::Event& e) {
				if (!m_AddOpen) return;
				if (e.Id == k_AddPopup && e.Type == EventType::Cancel) { CloseAddPopup(); return; }
				if (m_AddWindow.HandleEvent(document, e)) { m_Host.Invalidate(); return; }
				if (e.Id == k_AddSearch) {
					std::string_view text;
					if (e.Type == EventType::Edited && document.GetText(k_AddSearch, text)) { m_AddQuery = std::string(text); m_Host.Invalidate(); }
					else if (e.Type == EventType::Submitted) {
						// Enter adds the first match that can be added.
						for (const AddRow& r : AddRows())
							if (r.Entry >= 0 && m_AddCategories[size_t(r.Category)].Entries[size_t(r.Entry)].Enabled) { RunAddRow(r); break; }
					}
					else if (e.Type == EventType::Cancel) CloseAddPopup();
					return;
				}
				if (e.Type != EventType::Click || e.Id < k_AddPopup + 20) return;
				const size_t index = size_t((e.Id - k_AddPopup - 20) / 5);
				if (index >= m_AddRowsShown.size()) return;
				RunAddRow(m_AddRowsShown[index]);
			}

			void RunAddRow(const AddRow& r) {
				const AddCategory& category = m_AddCategories[size_t(r.Category)];
				if (r.Entry < 0) {
					const bool open = !m_AddExpanded.erase(category.Name);
					if (open) m_AddExpanded.insert(category.Name);
					for (size_t i = 0; i < m_AddRowsShown.size(); ++i)
						if (m_AddRowsShown[i].Category == r.Category && m_AddRowsShown[i].Entry < 0)
							m_AddFolds.Toggle(AddGroupKey(r.Category), k_AddPopup + 20 + Key(i) * 5 + 3, open);
					m_Host.Invalidate();
					return;
				}
				const AddEntry entry = category.Entries[size_t(r.Entry)];
				if (!entry.Enabled) return;
				CloseAddPopup();
				if (m_AddSystems) {
					auto& context = m_Host.Context();
					if (auto* scene = context.GetEditedScene(); scene && context.IsSceneSelected() && !HasSystem(*scene, entry.Script.ClassName))
						EditSystems(*scene, [&] { return scene->AddSceneSystem(entry.Script.ClassName); });
				} else if (entry.Script.ClassName.empty()) AddComponent(*entry.Info);
				else AddScript(entry);
			}

			void DropScripts() {
				EditorContext& context = m_Host.Context();
				Scene* scene = m_Asset.Prefab ? m_Asset.Prefab.get() : context.GetEditedScene();
				const bool sceneTarget = !m_Asset.Prefab && context.IsSceneSelected();
				const auto targets = m_Asset.Prefab ? std::vector<EntityHandle>{m_Asset.Root} : context.GetSelectedEntities();
				if (!scene || (!sceneTarget && targets.empty())) return;
				std::vector<EditorScriptDiscovery::ScriptEntry> entries;
				for (const auto& file : context.GetDraggedAssets()) {
					if (AssetRegistry::GetKind(AssetRegistry::GetGUID(file)) != AssetKind::Script) continue;
					CollectDroppedScripts(Path::FromUtf8(file), sceneTarget ? ScriptTarget::Scene : ScriptTarget::Entity, entries);
				}
				if (entries.empty()) {
					m_Host.ShowStatus(sceneTarget ? "Drop a scene system on the scene" : "Drop an entity script or component on the entity", StatusTone::Warning);
					return;
				}
				// Filter duplicates before creating an undo step, including partially populated multi-selections.
				std::erase_if(entries, [&](const auto& entry) {
					if (sceneTarget) return HasSystem(*scene, entry.ClassName);
					return std::all_of(targets.begin(), targets.end(), [&](EntityHandle target) {
						return HasScriptEntry(scene->GetEntity(target), entry);
					});
				});
				if (entries.empty()) { m_Host.ShowStatus("Already attached", StatusTone::Warning); return; }
				const std::string label = entries.size() == 1 ? EditorScriptDiscovery::ClassDisplayName(entries.front().ClassName)
					: std::to_string(entries.size()) + (sceneTarget ? " scene systems" : " scripts");
				bool added;
				if (sceneTarget) {
					added = EditSystems(*scene, [&] {
						bool changed = false;
						for (const auto& entry : entries)
							if (!HasSystem(*scene, entry.ClassName)) changed |= scene->AddSceneSystem(entry.ClassName);
						return changed;
					});
				} else {
					added = EditComponents("Add " + label + " to " + Subject(), [&](Scene& world, EntityHandle target) {
						bool changed = false;
						for (const auto& entry : entries) changed |= AttachScriptEntry(world.GetEntity(target), world, entry);
						return changed;
					});
				}
				m_Host.ShowStatus(added ? "Added " + label : "Could not add " + label, added ? StatusTone::Info : StatusTone::Warning);
			}

			// A script joins the entity's ScriptComponent by class name, as the editor attaches it.
			void AddScript(const AddEntry& entry) {
				const bool added = EditComponents("Add " + entry.Label + " to " + Subject(), [&](Scene& scene, EntityHandle e) {
					return AttachScriptEntry(scene.GetEntity(e), scene, entry.Script);
				});
				m_Host.ShowStatus(added ? "Added " + entry.Label : "Could not add " + entry.Label, added ? StatusTone::Info : StatusTone::Warning);
			}

			void AddComponent(const ComponentInfo& info) {
				const ComponentRegistry& registry = SceneManager::GetComponentRegistry();
				const bool added = EditComponents("Add " + info.displayName + " to " + Subject(), [&](Scene& scene, EntityHandle e) {
					Entity entity = scene.GetEntity(e);
					return !info.has(entity) && registry.AddWithDependencies(entity, info);
				});
				if (added) m_Host.ShowStatus("Added " + info.displayName);
				else m_Host.ShowStatus("Could not add " + info.displayName, StatusTone::Warning);
			}

			// Runs edit on every selected entity as one undo step; true when it changed one of them.
			bool EditComponents(const std::string& label, const std::function<bool(Scene&, EntityHandle)>& edit) {
				if (m_Asset.Prefab) {
					if (m_Asset.File != m_Host.Context().SelectedAsset() || m_Asset.Reload || m_Asset.ChangedOnDisk()) {
						m_Asset.Reload = true;
						m_Host.ShowStatus("Prefab changed. Reloading its source.", StatusTone::Warning);
						return false;
					}
					try {
						if (!m_Asset.Change) m_Asset.BeginChange(m_Host.Context());
						if (edit(*m_Asset.Prefab, m_Asset.Root)) {
							m_Host.Invalidate();
							return FinishAssetEdit();
						}
					} catch (const std::exception& e) { m_Host.ShowStatus(e.what(), StatusTone::Error); }
					m_Asset.Change.reset();
					m_Asset.Reload = true;
					m_Host.Invalidate();
					return false;
				}
				Scene* scene = m_Host.Context().GetEditedScene();
				const std::vector<EntityHandle> targets = m_Host.Context().GetSelectedEntities();
				if (!scene || targets.empty()) return false;
				bool any = false;
				m_Host.Context().RecordStructure(label, targets, [&] {
					for (const EntityHandle target : targets) if (scene->IsValid(target)) any = edit(*scene, target) || any;
					return targets;
				});
				m_Signature.clear();
				m_Host.Invalidate();
				return any;
			}

			void ShowAssetHeader(WidgetTree& tree) {
				const auto& palette = m_Host.Palette();
				const auto path = Path::FromUtf8(m_Asset.File);
				const bool multi = m_Host.Context().SelectedAssetCount() > 1;
				auto box = MakeWidget(k_AssetHeader, k_Column, Kind::Column);
				box.Height = -1;
				box.Padding = 10;
				box.Gap = 2;
				tree.Add(box);
				auto title = MakeWidget(k_AssetHeader + 1, k_AssetHeader, Kind::Row);
				title.Height = 26;
				title.AlignY = .5f;
				title.Gap = 8;
				tree.Add(title);
				auto icon = MakeWidget(k_AssetHeader + 2, title.Id, Kind::Stack);
				icon.Width = icon.Height = 20;
				icon.AlignY = .5f;
				tree.Add(icon);
				uint32_t tint = 0;
				auto glyph = FileIcon(path, m_Asset.Folder, palette, tint, 20);
				Kit::AddIcon(tree, k_AssetHeader + 3, icon.Id, glyph, 20, tint ? tint : palette.Text);
				auto name = MakeLabel(k_AssetHeader + 4, title.Id, palette.Text, 15);
				name.Width = 0;
				name.AlignY = .5f;
				name.Style = Bold;
				tree.Add(name, m_Asset.Name, m_Asset.File);
				auto label = [&](Key id, const std::string& value) {
					auto text = MakeLabel(id, box.Id, palette.MutedText, 13);
					text.Width = 0;
					text.Overflow = TextOverflow::Wrap;
					tree.Add(text, value);
				};
				if (multi) { label(k_AssetHeader + 5, m_Asset.Detail); return; }
				std::string info = m_Asset.Type;
				if (!m_Asset.Folder) {
					if (path.has_extension()) info += "  (" + Path::ToUtf8(path.extension()) + ")";
					if (!m_Asset.Size.empty()) info += "    ·    " + m_Asset.Size;
				}
				label(k_AssetHeader + 5, info);
				label(k_AssetHeader + 6, Path::ToProjectRelativeDisplay(m_Asset.File));
				auto actions = MakeWidget(k_AssetHeader + 7, box.Id, Kind::Row);
				actions.Height = 34;
				actions.Gap = 6;
				tree.Add(actions);
				auto button = MakeWidget(k_AssetOpen, actions.Id, Kind::Button);
				button.Height = 26;
				button.Radius = palette.IsPill() ? 13.f : 4.f;
				button.FontSize = 14;
				button.Background = palette.Surface;
				button.Foreground = palette.Text;
				button.BorderWidth = -1;
				button.Align = TextAlign::Center;
				button.AlignY = .5f;
				tree.Add(button, "Open");
				button.Id = k_AssetReveal;
				tree.Add(button, Platform::RevealInFileManagerLabel());
				if (m_Asset.Preview) {
					auto image = MakeWidget(k_AssetHeader + 10, box.Id, Kind::Image);
					image.Height = 144;
					image.Fit = ImageFit::Contain;
					image.Texture = m_Asset.Preview;
					tree.Add(image);
				}
				if (!m_Asset.Detail.empty()) label(k_AssetHeader + 11, m_Asset.Detail);
				if (m_Asset.Kind == AssetKind::Texture && !m_Asset.Preview)
					InspectorGroups::Button(tree, k_RetryPreview, box.Id, palette, "Retry preview");
			}

			bool FinishAssetEdit() {
				m_Asset.Editing = false;
				if (auto change = std::move(m_Asset.Change)) {
					// Publish one complete prefab edit, never a partial drag or a half-typed value.
					if (m_Asset.Prefab) {
						size_t refreshed = 0;
						const bool saved = !m_Asset.ChangedOnDisk()
							&& SavePrefabSourceTransactionally(*m_Asset.Prefab, m_Asset.Root, m_Asset.File, "UIEditor", &refreshed);
						m_Host.Context().PrefabInstancesRefreshed(refreshed);
						if (!saved) {
							m_Host.ShowStatus("Could not save the prefab. Reloading its source.", StatusTone::Error);
							m_Asset.Reload = true;
							return false;
						}
						m_Asset.ReadStamps();
						m_Asset.Reload = true;
					}
					try {
						m_Host.Context().AssetHistory().Commit(change);
						m_Host.Context().AssetEditRecorded();
					} catch (const std::exception& e) { m_Host.ShowStatus(e.what(), StatusTone::Error); }
				}
				return true;
			}

			void WriteAsset(RowBinding& row, const PropertyValue& value) {
				if (!row.Editable || m_Asset.File != m_Host.Context().SelectedAsset() || m_Asset.Reload) return;
				if (m_Asset.ChangedOnDisk()) {
					m_Asset.Reload = true;
					m_Host.ShowStatus("The asset changed on disk. Reloading its properties.", StatusTone::Warning);
					return;
				}
				if (!m_Asset.Change) {
					try {
						m_Asset.BeginChange(m_Host.Context());
					} catch (const std::exception& e) { m_Host.ShowStatus(e.what(), StatusTone::Error); return; }
				}
				Entity placeholder = m_Asset.Prefab ? m_Asset.Prefab->GetEntity(m_Asset.Root) : Entity::Null;
				row.Descriptor->Set(placeholder, value);
				if (!m_Asset.Prefab) m_Asset.ReadStamps();
				if (m_Asset.WriteFailed) {
					m_Host.ShowStatus("Could not save " + m_Asset.Name, StatusTone::Error);
					m_Asset.Reload = true;
				} else row.Last = m_Asset.Kind == AssetKind::DataAsset ? value : row.Descriptor->Get(placeholder);
				if (!m_Asset.Editing) FinishAssetEdit();
				m_Host.Invalidate();
			}

			void RefreshAsset(Scene& scene) {
				auto& context = m_Host.Context();
				if (!m_Asset.Reload && m_Asset.File == context.SelectedAsset() && m_Asset.Count == context.SelectedAssetCount()) return;
				const bool switched = m_Asset.File != context.SelectedAsset();
				m_Grid.FinishEdit(true);
				FinishAssetEdit();
				ClearSections();
				m_ScriptFields.clear();
				m_Grid.Sections.clear();
				m_Signature.clear();
				m_AddOpen = m_EditingName = false;
				if (!m_Asset.Load(context.SelectedAsset(), context.SelectedAssetCount())) {
					context.SelectAsset({});
					m_Asset = {};
					return;
				}
				if (switched) {
					context.GetDocument()->SetScroll(k_GridFirst, 0);
					m_ListenerSelection = {};
					m_Renderer.Page = 0;
					m_Particles = {};
					m_Groups.Selected = {};
				}
				if (m_Asset.Prefab) {
					auto& world = *m_Asset.Prefab;
					const Entity root = world.GetEntity(m_Asset.Root);
					const auto* variant = world.GetRegistry().ctx().find<PrefabAuthoringDetail::VariantEditState>();
					const auto* base = variant ? variant->EditableBase.FindMember("Entity") : nullptr;
					const auto current = base ? Detail::SerializePrefabSourceRoot(world, m_Asset.Root) : Json::Value();
					if (variant) m_Asset.Detail += "    Base: " + Path::ToUtf8(Path::FromUtf8(AssetRegistry::ResolvePath(variant->BaseGuid)).filename());
					const auto changed = [&](const std::string& key) {
						const auto* inherited = base->FindMember(key);
						const auto* now = current.FindMember(key);
						return (!inherited != !now) || (inherited && now && !(*inherited == *now));
					};
					bool scriptsChanged = base && (changed("Scripts") || changed("ManagedComponents") || changed("ScriptFields"));
					if (root.HasComponent<ScriptComponent>()) {
						std::vector<Entity> targets{root};
						m_ScriptFields = GetScriptInspectionProperties(targets);
						if (base) SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
							if (info.isDynamic && !info.serializedName.empty()) scriptsChanged |= changed(info.serializedName);
						});
					}
					for (const auto& spec : SectionsOf(root)) {
						const auto* info = spec.Info;
						std::vector<const PropertyDescriptor*> rows;
						std::string signature;
						if (spec.Script.empty()) Collect(info->properties, root, rows, signature);
						Entity target = root;
						if (spec.Script.empty()) AddComponentSection(world, target, spec, rows);
						else {
							const auto fields = std::find_if(m_ScriptFields.begin(), m_ScriptFields.end(), [&](const auto& f) { return f.Name == spec.OrderKey(); });
							if (fields == m_ScriptFields.end()) continue;
							AddScriptSection(world, target, spec, *fields);
						}
						auto& binding = m_Sections.back();
						auto& section = m_Grid.Sections.back();
						section.Expanded = true;
						binding.AssetSection = spec.Script.empty() ? info->displayName : spec.Script;
						if (base) {
							const auto& key = PrefabKey(*info);
							const bool local = spec.Script.empty() ? !base->FindMember(key) || changed(key) : scriptsChanged;
							section.Title += local ? "  ·  Local override" : "  ·  Inherited";
							binding.CanRevert = local && spec.Script.empty() && base->FindMember(key);
						}
						LockSceneReferences(section, binding);
					}
					if (base) SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
						if (info.category != ComponentCategory::Component || info.isDynamic || info.displayName == "Name"
							|| info.displayName == "Scripts" || !info.has || info.has(root) || !base->FindMember(PrefabKey(info))) return;
						auto& binding = m_Sections.emplace_back();
						binding.Info = &info;
						binding.AssetSection = info.displayName;
						binding.Removed = true;
						binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
						auto& section = m_Grid.Sections.emplace_back();
						section.Title = info.displayName;
						section.Menu = true;
						auto& row = section.Rows.emplace_back();
						row.Type = GridType::Label;
						row.Name = "Removed locally";
						row.ActionLabel = "Restore";
					});
					return;
				}
				if (m_Asset.Fields.empty()) return;
				auto& binding = m_Sections.emplace_back();
				binding.AssetSection = m_Asset.Type;
				auto& section = m_Grid.Sections.emplace_back();
				section.Title = m_Asset.Kind == AssetKind::Texture ? "Texture Import" : m_Asset.Type;
				section.Menu = false;
				switch (m_Asset.Kind) {
					case AssetKind::Material: section.Glyph = EditorIcons::Get("ui_material", 20, Kit::Icons::Cube); break;
					case AssetKind::Texture: section.Glyph = EditorIcons::Get("image", 20, Kit::Icons::Image); break;
					default: section.Glyph = Kit::Icons::Gear; break;
				}
				for (const auto& descriptor : m_Asset.Fields) {
					if (!descriptor.Get) continue;
					auto& row = binding.Rows.emplace_back(RowBinding{ &descriptor, descriptor.Get(Entity::Null) });
					auto& property = section.Rows.emplace_back();
					Fill(scene, Entity::Null, property, row);
					Entity none = Entity::Null;
					AppendList(scene, none, binding, section);
				}
				LockSceneReferences(section, binding);
			}

			InspectorCurve m_Curve;
			CurvePlot m_InlinePlot;
			Key m_DragGraph = 0;
			bool m_RedrawGraph = false;
			MarkdownPreview m_Markdown;
			InspectedAsset m_Asset;
			float m_AssetPoll = 0;
			static inline const PropertyDescriptor k_NoteDescriptor{};
			static inline const PropertyDescriptor k_ListenerEntity = [] {
				PropertyDescriptor descriptor;
				descriptor.Type = EngineType::EntityRef;
				descriptor.Name = "Listener entity";
				return descriptor;
			}();
			InspectorGroups m_Groups;
			std::deque<PropertyDescriptor> m_EffectFields, m_ListFields;
			// Long lists show their first entries until asked for more.
			static constexpr size_t k_ListPage = 100;
			std::unordered_map<std::string, size_t> m_ListShown;
			struct { std::string Signature; PropertyValue Value; } m_ListClipboard;
			bool m_Toggle = false, m_Extend = false;
			struct { Key Source = 0; uint64_t Entity = 0; int Section = -1; } m_DraggedComponent;
			RendererProperties m_Renderer;
			std::array<ParticleProperties, 2> m_Particles;
			uint64_t m_LayoutRevision = 0;

			void ClearSections() {
				++m_LayoutRevision;
				for (auto& ps : m_Particles) ps.Section = -1;
				m_Sections.clear();
				m_Renderer.Fields.clear();
				m_ListFields.clear();
				m_Groups.Controls.clear();
				m_EffectFields.clear();
			}
			InspectorExtras::Selection m_ListenerSelection{};
			Kit::PropertyGrid m_Grid;
			EntityPicker m_EntityPicker{ m_Host };
			CanvasEdit::Properties m_Canvas;
			std::vector<SectionBinding> m_Sections;
			std::unordered_map<std::string, bool> m_Expanded;
			// Own the field descriptors as long as the grid holds pointers to them.
			std::vector<ScriptInspectionProperties> m_ScriptFields;
			std::vector<EditorScriptDiscovery::ScriptEntry> m_Sources;
			uint64_t m_SourceVersion = ~0ull, m_SourceGeneration = ~0ull, m_SourceRevision = 0, m_SeenRebuild = 0;
			std::optional<SceneSystemsEditCommand::Snapshot> m_SystemBefore;
			float m_SystemPoll = 0, m_ScriptPoll = 0;
			Key m_LastSourceKey = 0;
			double m_LastSourceClick = 0;
			std::filesystem::path m_LastSourcePath;
			bool m_EditingName = false, m_NameEdited = false;
			std::vector<EntityHandle> m_NameTargets;
			decltype(std::declval<EditorContext&>().GetSceneRevision()) m_NameScene{};
			PrefabOverrides m_Overrides;
			std::string m_Signature, m_NameDraft;
			uint64_t m_SeenSelection = ~0ull, m_SeenScene = ~0ull;
			int m_EditSection = -1, m_EditRow = -1;
			std::vector<InspectorEditCommand::Entry> m_EditBefore;
			std::pair<int, int> m_EditKey{ -1, -1 };
			std::pair<std::string, Json::Value> m_ComponentClipboard;
			// Keep dynamic component and system lists separate from category animation keys.
			static constexpr Key k_AddPopup = Key(1) << 38, k_AddSearch = k_AddPopup + 5;
			static constexpr Key k_AddHandle = k_AddPopup + 10;
			static constexpr float k_AddWidth = 300, k_AddHeight = 560, k_AddRowHeight = 27;
			std::vector<AddCategory> m_AddCategories;
			std::vector<AddRow> m_AddRowsShown;
			std::unordered_set<std::string> m_AddExpanded;
			Kit::FoldTracker m_AddFolds;
			static Key AddGroupKey(int category) { return k_AddPopup + (Key(1) << 37) + Key(category); }
			std::string m_AddQuery;
			Kit::PopupWindow m_AddWindow;
			float m_AddHeight = k_AddHeight;
			bool m_AddOpen = false, m_AddFocus = false, m_AddSystems = false;
		};
	}

	std::unique_ptr<Panel> CreateInspectorPanel(ShellHost& host) { return std::make_unique<InspectorPanel>(host); }
}
