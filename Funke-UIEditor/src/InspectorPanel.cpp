// Inspector: the selected entity's name and enabled state, and one PropertyGrid section per component, generated from
// the engine's property descriptors (the same ones the ImGui editor's PropertyDrawer uses). Values are read back every
// frame and the grid is rebuilt only when one changed; edits go through the descriptor's Set.
#include "Physics/PhysicsLayers.hpp"
#include "InspectorCurve.hpp"
#include "Inspector/CurveEncoding.hpp"
#include "CollectionEditor.hpp"
#include "MarkdownAsset.hpp"
#include "Panels.hpp"
#include "InspectedAsset.hpp"
#include "PrefabOverrides.hpp"
#include "AssetPlacement.hpp"
#include "SettingsWindow.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/General/ComponentOrderComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Time.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Inspector/PropertyDescriptor.hpp"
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
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/Path.hpp"
#include "Undo/InspectorEditCommand.hpp"
#include "Undo/StructureEditCommand.hpp"
#include "EditorCommands.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <unordered_set>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;
		using GridType = Kit::PropertyType;
		using EngineType = Funke::PropertyType;

		constexpr Key k_Column = k_InspectorFirst, k_Header = k_InspectorFirst + 1, k_Enabled = k_InspectorFirst + 2,
			k_Name = k_InspectorFirst + 3, k_AddComponent = k_InspectorFirst + 4, k_AddIcon = k_InspectorFirst + 5,
			k_Info = k_InspectorFirst + 6, k_Empty = k_InspectorFirst + 7, k_EmptyText = k_InspectorFirst + 8,
			k_InfoRow = k_InspectorFirst + 9, k_TypeIconBox = k_InspectorFirst + 10, k_TypeIcon = k_InspectorFirst + 11,
			k_Options = k_InspectorFirst + 12, k_OptionsIcon = k_InspectorFirst + 13, k_HeaderLine = k_InspectorFirst + 14,
			k_FooterLine = k_InspectorFirst + 15, k_FooterRow = k_InspectorFirst + 16, k_AddRow = k_InspectorFirst + 17,
			k_AddText = k_InspectorFirst + 18, k_EmptyIcon = k_InspectorFirst + 19, k_EmptyHint = k_InspectorFirst + 20, k_FooterSpacers = k_InspectorFirst + 21;
		constexpr Key k_Systems = k_InspectorFirst + 32, k_SystemRows = k_InspectorFirst + 5000, k_SystemStride = 8;
		constexpr Key k_AssetHeader = k_InspectorFirst + 64, k_AssetOpen = k_AssetHeader + 8, k_AssetReveal = k_AssetHeader + 9,
			k_OpenSprite = k_AssetHeader + 12, k_Markdown = k_AssetHeader + 13;
		constexpr Key k_PrefabBar = k_InspectorFirst + 80, k_PrefabTitle = k_PrefabBar + 1, k_PrefabReveal = k_PrefabBar + 2,
			k_PrefabActions = k_PrefabBar + 3, k_PrefabApply = k_PrefabBar + 4, k_PrefabRevert = k_PrefabBar + 5;
		constexpr size_t k_MaxRows = 120;

		bool IsTransform(const ComponentInfo& info) {
			return info.typeId == typeid(Transform2DComponent) || info.typeId == typeid(RectTransform2DComponent)
				|| info.typeId == typeid(Transform3DComponent);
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
		};
		struct SectionBinding {
			const ComponentInfo* Info = nullptr;
			std::vector<RowBinding> Rows;
			// A script of the ScriptComponent shown as a section of its own: its class name and whether it is a C#
			// component (ManagedComponents) rather than a script.
			std::string Script;
			std::string AssetSection;
			const std::string& Title() const {
				if (!AssetSection.empty()) return AssetSection;
				return Script.empty() ? Info->displayName : Script;
			}
			bool ManagedComponent = false;
			std::filesystem::path Source;
		};

		class InspectorPanel final : public Panel {
		public:
			explicit InspectorPanel(ShellHost& host) : Panel(host), m_Grid(k_GridFirst) {
				m_Grid.Changed = [this] { m_Host.Invalidate(); };
				m_Grid.LabelWidth = 150;
				m_Grid.RowHeight = 31;
				m_Grid.FontSize = 15;
				m_Grid.HeaderHeight = 32;
				m_Grid.BoldHeaders = false;
				m_Grid.SectionMoved = [this](int s, int target) { MoveSection(s, target); };
				m_Grid.Footer = [this](WidgetTree& tree, Key parent) { if (m_Asset.File.empty()) BuildFooter(tree, parent); };
				// One undo step per edit gesture: the values when it began, and when it ended.
				m_Grid.EditBegan = [this](int s, int r) {
					if (!m_Asset.File.empty()) { m_Asset.Editing = true; return; }
					m_EditSection = s;
					m_EditRow = r;
					m_EditBefore = Capture(s, r);
				};
				m_Grid.EditEnded = [this](int s, int r) {
					if (!m_Asset.File.empty()) FinishAssetEdit();
					else FinishEdit(s, r);
					m_EditSection = m_EditRow = -1;
				};
				m_Grid.CaptureColors = Kit::PropertyGrid::CaptureWindowColors;
				m_Grid.ValueChanged = [this](int s, int r, int component) { Write(s, r, component); };
				m_Grid.ActionRequested = [this](int s, int r) {
					if (CompositeAction(s, r)) return;
					if (size_t(s) < m_Sections.size()) SourceClicked(m_Grid.ActionKey(s, r), m_Sections[size_t(s)].Source);
				};
				m_Grid.SectionExpanded = [this](int s, bool expanded) {
					if (!m_Asset.File.empty() || size_t(s) >= m_Sections.size()) return;
					const auto& section = m_Sections[size_t(s)];
					m_Expanded[section.Script.empty() ? section.Info->displayName : "script:" + section.Script] = expanded;
				};
				m_Grid.SectionMenu = [this](int s, float x, float y) { OpenSectionMenu(s, x, y); };
				m_Grid.PickRequested = [this](int s, int r) { OpenPicker(s, r); };
				m_Grid.AssetDropped = [this](int s, int r, Key source) {
					if (source == m_Host.DraggedEntity.Source) DropEntity(s, r, source);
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
				if (scene && (context.IsSceneSelected() || scene->IsValid(selected))) {
					column.Options |= DropTarget;
					column.DragGroup = k_AssetDragGroup;
				}
				tree.Add(column);
				if (scene && !context.SelectedAsset().empty()) {
					RefreshAsset(*scene);
					if (!m_Asset.File.empty()) {
						ShowAssetHeader(tree);
						auto path = Path::FromUtf8(m_Asset.File);
						auto ext = Path::ToUtf8(path.extension());
						std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
						if (m_Asset.Count == 1 && (ext == ".md" || ext == ".markdown")) {
							auto scroll = MakeWidget(k_Markdown, k_Column, Kind::Scroll);
							scroll.Padding = 12;
							tree.Add(scroll);
							auto label = MakeLabel(k_Markdown + 1, scroll.Id, palette.Text, 15);
							label.Type = Kind::RichText;
							label.Width = 0;
							label.Height = -1;
							label.Overflow = TextOverflow::Wrap;
							tree.Add(label, MarkdownAsset(m_Markdown, path));
							return;
						}
						m_Grid.Build(tree, k_Column);
						m_Curve.Build(tree, k_Column, m_Host);
						if (m_Asset.Kind == AssetKind::Texture) {
							auto open = MakeWidget(k_OpenSprite, k_Column, Kind::Button);
							open.Height = 30;
							open.Radius = 6;
							open.FontSize = 14.5f;
							open.Background = palette.Surface;
							open.Foreground = palette.Text;
							tree.Add(open, "Open Sprite Editor");
						}
						return;
					}
				}
				if (scene && context.IsSceneSelected()) {
					BuildSceneInspector(tree, *scene);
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
				const float fieldHeight = 30;
				header.Height = fieldHeight + 16;
				header.Padding = 8;
				header.Gap = 9;
				header.AlignY = .5f;
				header.Background = palette.PanelFill();
				tree.Add(header);
				Widget iconBox = MakeWidget(k_TypeIconBox, k_Header, Kind::Stack);
				iconBox.Width = iconBox.Height = 20;
				iconBox.AlignY = .5f;
				tree.Add(iconBox);
				uint32_t iconColor = 0;
				const Kit::Icon typeIcon = EntityIcon(*scene, selected, palette, iconColor, 20);
				Kit::AddIcon(tree, k_TypeIcon, k_TypeIconBox, typeIcon, 20, iconColor ? iconColor : palette.Text);
				Widget enabled = MakeWidget(k_Enabled, k_Header, Kind::Checkbox);
				enabled.Width = enabled.Height = 20;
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
				name.Radius = palette.IsPill() ? fieldHeight * .5f : 4;
				name.Padding = 9;
				const bool editingName = m_Host.Context().GetDocument()->FocusedField() == k_Name;
				if (selectedCount > 1) name.Options |= ReadOnly;
				std::string detail = selectedCount > 1 ? std::to_string(selectedCount) + " selected: shared components, edits apply to all"
					: "ID " + EntityKey(*scene, selected);
				if (scene->GetEntityOrigin(selected) == EntityOrigin::Runtime) detail += "  \xC2\xB7  created in this session";
				tree.Add(name, selectedCount > 1 ? std::to_string(selectedCount) + " entities" : editingName ? m_NameDraft : EntityName(*scene, selected),
					"Entity name", detail);
				Widget options = MakeWidget(k_Options, k_Header, Kind::Button);
				options.Width = options.Height = fieldHeight;
				options.AlignY = .5f;
				options.Background = 0x00000001;
				options.Radius = palette.IsPill() ? fieldHeight * .5f : 4;
				options.Padding = 0;
				options.BorderWidth = -1;
				Kit::AddTip(tree, options, {}, "Entity options", "Entity options");
				Kit::AddIcon(tree, k_OptionsIcon, k_Options, EditorIcons::Get("settings", 18, Kit::Icons::Gear), 18, palette.Text);
				if (selectedCount == 1 && selected == m_Overrides.Target) BuildPrefabBar(tree);
				const size_t first = tree.Count();
				m_Grid.Build(tree, k_Column, EditorIcons::Get("move", 16, Kit::Icons::Move));
				m_Curve.Build(tree, k_Column, m_Host);
				// Only scene reference fields accept a hierarchy row. A prefab-valued EntityRef is drawn as an asset.
				if (m_Host.DraggedEntity.Source) {
					std::unordered_set<Key> references;
					for (size_t s = 0; s < m_Sections.size(); ++s) {
						const auto& rows = m_Sections[s].Rows;
						for (size_t r = 0; r < rows.size(); ++r)
							if (rows[r].Editable && IsSceneReference(rows[r].Descriptor->Type))
								references.insert(m_Grid.RowKey(int(s), int(r)) + 6);
					}
					for (auto& widget : tree.MutableNodes().subspan(first))
						if (references.contains(widget.Id)) widget.DragGroup = k_EntityDragGroup;
				}
			}

			void BuildPopup(WidgetTree& tree, Key overlay) override {
				m_Grid.BuildPopup(tree, overlay);
				BuildAddPopup(tree, overlay);
			}

			void AfterRebuild() override {
				if (m_AddFocus) { m_Host.Context().GetDocument()->SetFocus(k_AddSearch); m_AddFocus = false; }
			}

			void OnSceneLoaded() override {
				FinishAssetEdit();
				m_Asset = {};
				m_Overrides = {};
				m_AddOpen = m_AddFocus = m_EditingName = false;
				m_Sections.clear();
				m_ScriptFields.clear();
				m_SystemSources.clear();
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
				if (m_Curve.Handle(document, e, m_Host)) return true;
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
				if (e.Id == k_Markdown + 1 && e.Type == EventType::Link) {
					std::string_view url;
					if (document.GetLink(e.Id, uint32_t(e.Value), url) && (url.starts_with("https://") || url.starts_with("http://")))
						Platform::OpenUrl(std::string(url));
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
				if (scene && m_Host.Context().IsSceneSelected() && e.Id >= k_SystemRows && e.Id < k_GameViewFirst) {
					const size_t index = size_t((e.Id - k_SystemRows) / k_SystemStride);
					const Key control = (e.Id - k_SystemRows) % k_SystemStride;
					if (index >= scene->GetSceneSystemClassNames().size()) return true;
					if (control == 6 && e.Type == EventType::Click && index < m_SystemSources.size())
						SourceClicked(e.Id, m_SystemSources[index]);
					if (control == 1 && e.Type == EventType::Change)
						EditSystems(*scene, [&] { return scene->SetSceneSystemEnabled(scene->GetSceneSystemClassNames()[index], e.Value > .5f); });
					if (control == 4 && e.Type == EventType::Click)
						EditSystems(*scene, [&] { return scene->RemoveSceneSystem(index); });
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
					if (e.Type == EventType::Focus || e.Type == EventType::Edited) {
						m_EditingName = true;
						if (document.GetText(k_Name, text)) m_NameDraft = std::string(text);
					}
					else if ((e.Type == EventType::Submitted || e.Type == EventType::Blur) && m_EditingName) {
						m_EditingName = false;
						if (!scene || selected == entt::null || !scene->IsValid(selected)) return true;
						if (m_Host.Context().GetSelectedEntities().size() <= 1 && document.GetText(k_Name, text) && !text.empty()
							&& std::string(text) != EntityName(*scene, selected)) {
							const std::string name(text);
							m_Host.Context().RecordStructure("Rename " + EntityName(*scene, selected) + " to " + name, { selected }, [&] {
								scene->GetEntity(selected).GetOrAddComponent<NameComponent>().Name = name;
								return std::vector<EntityHandle>{ selected };
							});
						}
						m_Host.Invalidate();
					}
					return true;
				}
				if (e.Id >= k_AddPopup && e.Id < k_AddPopup + 20 + Key(k_AddMaxRows) * 5) { HandleAddEvent(document, e); return true; }
				if (e.Id == k_AddComponent && e.Type == EventType::Click) {
					OpenAddPopupAtButton();
					return true;
				}
				if (e.Id == k_Options && e.Type == EventType::Click) {
					Rect bounds;
					if (document.GetBounds(k_Options, bounds)) OpenEntityOptions(bounds.X + bounds.Width - 220, bounds.Y + bounds.Height);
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
					if (m_Asset.Kind == AssetKind::DataAsset) m_Asset.Reload = true;
				}
				if (context.GetSelectionRevision() != m_SeenSelection || context.GetSceneRevision() != m_SeenScene) {
					m_LastSourceKey = 0;
					m_Grid.FinishEdit(context.GetSelectionRevision() != m_SeenSelection);
					m_SeenSelection = context.GetSelectionRevision();
					m_SeenScene = context.GetSceneRevision();
					m_Signature.clear();
					m_Host.Invalidate();
				}
				if (!m_Asset.File.empty() && context.SelectedAsset().empty()) {
					FinishAssetEdit();
					m_Asset = {};
					m_Sections.clear();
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
				else if (valid) Refresh(*scene, selected);
				else if (!m_Sections.empty()) { m_Sections.clear(); m_ScriptFields.clear(); m_Grid.Sections.clear(); m_Host.Invalidate(); }
				m_Curve.Update(document, m_Host);
				m_Grid.Update(document, dt);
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
					if (m_Asset.Kind == AssetKind::Texture) parts.emplace_back("asset.sprite", k_OpenSprite);
				}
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
				for (size_t i = 0; i < m_SystemSources.size(); ++i)
					parts.emplace_back("system.source:" + Path::ToUtf8(m_SystemSources[i].filename()), k_SystemRows + i * k_SystemStride + 6);
				for (size_t s = 0; s < m_Sections.size(); ++s) {
					const auto& binding = m_Sections[s];
					const std::string& title = binding.Title();
					if (!m_Sections[s].Source.empty())
						parts.emplace_back("source:" + Path::ToUtf8(m_Sections[s].Source.filename()), m_Grid.ActionKey(int(s), 0));
					parts.emplace_back("section:" + title, m_Grid.HeaderKey(int(s)));
					parts.emplace_back("grip:" + title, m_Grid.GripKey(int(s)));
					parts.emplace_back("more:" + title, m_Grid.MenuKey(int(s)));
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
						const PropertyDescriptor& d = *m_Sections[s].Rows[r].Descriptor;
						const std::string base = title + "." + d.Name;
						parts.emplace_back("label:" + base, m_Grid.ScrubKey(int(s), int(r)));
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

			// Test hook: sets a property by "<Component>.<Field>" through the same path as an edit in the grid.
			bool RunCommand(std::string_view command) override {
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
				if (!m_Asset.File.empty() && command.starts_with("inspector.") && !command.starts_with("inspector.set ")) return false;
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
						if ((binding.Title()) + "." + d.Name != path || !binding.Rows[r].Editable) continue;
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
			void BuildSceneInspector(WidgetTree& tree, Scene& scene) {
				const auto& p = m_Host.Palette();
				Widget header = MakeWidget(k_Header, k_Column, Kind::Row);
				header.Height = 46;
				header.Padding = 12;
				header.Gap = 10;
				tree.Add(header);
				Kit::AddIcon(tree, k_TypeIcon, k_Header, EditorIcons::Get("file_scene", 20, Kit::Icons::Scene), 20, 0xffffffffu);
				tree.Add(MakeLabel(k_Name, k_Header, p.Text, 16), m_Host.Context().GetPaths().SceneName);
				Widget scroll = MakeWidget(k_Systems, k_Column, Kind::Scroll);
				tree.Add(scroll);
				Widget list = MakeWidget(k_Systems + 1, k_Systems, Kind::Column);
				list.Height = -1;
				list.Padding = 10;
				list.Gap = 6;
				tree.Add(list);
				const auto& systems = scene.GetSceneSystemClassNames();
				m_SystemSources.clear();
				tree.Add(MakeLabel(k_Systems + 2, list.Id, p.Text, 15), "Scene Systems");
				Widget hint = MakeLabel(k_Systems + 3, list.Id, p.MutedText, 14);
				hint.Width = 0;
				hint.Overflow = TextOverflow::Wrap;
				tree.Add(hint, "Drop C#, C++ or Bolt scene systems here.");
				for (size_t i = 0; i < systems.size(); ++i) {
					const auto& name = systems[i];
					const Key key = k_SystemRows + i * k_SystemStride;
					Widget row = MakeWidget(key, list.Id, Kind::Row);
					row.Height = 40;
					row.Padding = 6;
					row.Gap = 9;
					row.Radius = p.IsPill() ? 16.f : 5.f;
					row.Background = m_Grid.HeaderColor;
					tree.Add(row);
					Widget enabled = MakeWidget(key + 1, key, Kind::Checkbox);
					enabled.Width = enabled.Height = 20;
					enabled.AlignY = .5f;
					enabled.Value = scene.IsSceneSystemEnabled(name) ? 1.f : 0.f;
					Kit::AddTip(tree, enabled, {}, "Enable scene system", "Enabled");
					const auto type = name.starts_with("cpp:scene:") ? ScriptType::Native :
						!name.empty() && name.front() >= '0' && name.front() <= '9' ? ScriptType::Bolt : ScriptType::Managed;
					const auto icon = ComponentGlyph(EditorScriptDiscovery::ScriptIconName(type));
					Kit::AddIcon(tree, key + 2, key, EditorIcons::Get(icon, 18, Kit::Icons::Script), 18, ComponentIconTint(icon, p));
					Widget label = MakeLabel(key + 3, key, p.Text, 15);
					label.Width = 0;
					tree.Add(label, EditorScriptDiscovery::ClassDisplayName(name));
					const auto& path = m_SystemSources.emplace_back(SourceFor(name, type, SourceKind::System));
					Widget source = MakeWidget(key + 6, key, Kind::Button);
					source.WidthPercent = 45;
					source.Height = 26;
					source.FontSize = 14;
					source.Padding = 6;
					source.Radius = p.IsPill() ? 13.f : 4.f;
					source.BorderWidth = -1;
					source.Background = m_Grid.FieldColor;
					source.Overflow = TextOverflow::Ellipsis;
					if (path.empty()) source.Options |= Disabled;
					Kit::AddTip(tree, source, path.empty() ? "Unavailable" : Path::ToUtf8(path.filename()), SourceTip(path));
					Widget remove = MakeWidget(key + 4, key, Kind::Button);
					remove.Width = remove.Height = 28;
					remove.AlignY = .5f;
					remove.Background = 0x00000001;
					remove.BorderWidth = -1;
					remove.Padding = 0;
					Kit::AddTip(tree, remove, {}, "Remove scene system", "Remove");
					Kit::AddIcon(tree, key + 5, remove.Id, EditorIcons::Get("delete", 16, Kit::Icons::Trash), 16, p.MutedText);
				}
			}

			bool EditSystems(Scene& scene, const std::function<bool()>& edit) {
				auto before = SceneSystemsEditCommand::Capture(scene);
				if (!edit()) return false;
				m_Host.Context().Record(std::make_unique<SceneSystemsEditCommand>(std::move(before), SceneSystemsEditCommand::Capture(scene)));
				m_Host.Invalidate();
				return true;
			}

			Entity Selected() {
				Scene* scene = m_Host.Context().GetEditedScene();
				const EntityHandle handle = m_Host.Context().GetSelection();
				return scene && handle != entt::null && scene->IsValid(handle) ? scene->GetEntity(handle) : Entity::Null;
			}

			// Transforms first, then registration order, as the ImGui inspector.
			std::vector<const ComponentInfo*> ComponentsOf(const Entity& entity) const {
				std::vector<const ComponentInfo*> infos;
				SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
					if (info.category != ComponentCategory::Component || info.displayName == "Name" || !info.has) return;
					if (info.isDynamic && info.properties.empty()) return;
					if (!info.has(entity)) return;
					// With several selected, only the components all of them have.
					for (const Entity& other : Others()) if (!info.has(other)) return;
					infos.push_back(&info);
				});
				std::stable_sort(infos.begin(), infos.end(), [](const ComponentInfo* a, const ComponentInfo* b) {
					return IsTransform(*a) > IsTransform(*b);
				});
				return Arranged(entity, std::move(infos));
			}

			// The editor's section key of a component (ComponentOrderComponent::Order): its serialized name.
			static std::string SectionKey(const ComponentInfo& info) {
				return info.serializedName.empty() ? "~" + info.displayName : info.serializedName;
			}

			static size_t PinnedCount(const std::vector<const ComponentInfo*>& infos) {
				return size_t(std::count_if(infos.begin(), infos.end(), [](const ComponentInfo* info) { return IsTransform(*info); }));
			}

			// The entity's hand-made order, saved with the scene as the editor saves it; transforms stay on top.
			static std::vector<const ComponentInfo*> Arranged(const Entity& entity, std::vector<const ComponentInfo*> infos) {
				if (!entity.HasComponent<ComponentOrderComponent>()) return infos;
				const std::vector<std::string>& saved = entity.GetComponent<ComponentOrderComponent>().Order;
				if (saved.empty()) return infos;
				std::vector<std::string> keys;
				for (const ComponentInfo* info : infos) keys.push_back(SectionKey(*info));
				std::vector<const ComponentInfo*> arranged;
				for (const std::string& key : ComponentOrder::Arrange(keys, saved, PinnedCount(infos)))
					for (const ComponentInfo* info : infos) if (SectionKey(*info) == key) { arranged.push_back(info); break; }
				return arranged.size() == infos.size() ? arranged : infos;
			}

			// Moves section s to where target is, on every selected entity (each in its own order), as one undo step.
			void MoveSection(int s, int target) {
				if (!m_Asset.File.empty() || size_t(s) >= m_Sections.size() || size_t(target) >= m_Sections.size() || s == target) return;
				const ComponentInfo& moved = *m_Sections[size_t(s)].Info;
				const ComponentInfo& anchor = *m_Sections[size_t(target)].Info;
				if (IsTransform(moved) || IsTransform(anchor)) return;
				const bool after = target > s;
				EditComponents("Reorder Components", [&](Scene& scene, EntityHandle e) {
					Entity entity = scene.GetEntity(e);
					std::vector<const ComponentInfo*> own;
					SceneManager::GetComponentRegistry().ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
						if (info.category == ComponentCategory::Component && info.displayName != "Name" && info.has && info.has(entity)
							&& !(info.isDynamic && info.properties.empty())) own.push_back(&info);
					});
					std::stable_sort(own.begin(), own.end(), [](const ComponentInfo* a, const ComponentInfo* b) { return IsTransform(*a) > IsTransform(*b); });
					own = Arranged(entity, std::move(own));
					std::vector<std::string> keys;
					for (const ComponentInfo* info : own) keys.push_back(SectionKey(*info));
					std::vector<std::string> order = ComponentOrder::Move(keys, SectionKey(moved), SectionKey(anchor), after, PinnedCount(own));
					if (order == keys) return false;
					entity.GetOrAddComponent<ComponentOrderComponent>().Order = std::move(order);
					return true;
				});
				m_Host.ShowStatus("Moved " + moved.displayName + (after ? " below " : " above ") + anchor.displayName);
			}

			// The "Add Component" button centered below the last component, as in the editor.
			void BuildFooter(WidgetTree& tree, Key parent) {
				const Kit::Palette& p = m_Host.Palette();
				Widget line = MakeWidget(k_FooterLine, parent, Kind::Box);
				line.Height = 1;
				line.Background = m_Grid.LineColor;
				tree.Add(line);
				Widget row = MakeWidget(k_FooterRow, parent, Kind::Row);
				row.Height = 56;
				row.AlignY = .5f;
				tree.Add(row);
				// Equal spacers either side center the button in the row.
				tree.Add(MakeWidget(k_FooterSpacers, k_FooterRow, Kind::Spacer));
				Widget add = MakeWidget(k_AddComponent, k_FooterRow, Kind::Button);
				add.Width = 250;
				add.Height = 29;
				add.AlignY = .5f;
				add.Background = p.Surface;
				add.Radius = p.IsPill() ? 14.5f : 4;
				add.Padding = 0;
				add.BorderWidth = -1;
				Kit::AddTip(tree, add, {}, "Add a component to the selected entities", "Add Component");
				Widget content = MakeWidget(k_AddRow, k_AddComponent, Kind::Row);
				content.Width = -1;
				content.Gap = 8;
				content.AlignX = content.AlignY = .5f;
				tree.Add(content);
				Kit::AddIcon(tree, k_AddIcon, k_AddRow, EditorIcons::Get("plus", 16, Kit::Icons::Plus), 16, p.Text);
				Widget text = MakeLabel(k_AddText, k_AddRow, p.Text, 14.5f);
				text.Width = -1;
				text.AlignY = .5f;
				tree.Add(text, "Add Component");
				tree.Add(MakeWidget(k_FooterSpacers + 1, k_FooterRow, Kind::Spacer));
			}

			void OpenAddPopupAtButton() {
				Document& document = *m_Host.Context().GetDocument();
				Rect bounds, screen;
				if (!document.GetBounds(k_AddComponent, bounds)) return;
				if (!document.GetBounds(k_OverlayKey, screen)) return;
				// Prefer below the button, then above. The window keeps the entire list on screen.
				const float x = bounds.X - screen.X + (bounds.Width - k_AddWidth) * .5f;
				float y = bounds.Y - screen.Y + bounds.Height + 4;
				if (y + k_AddHeight > screen.Height) y = bounds.Y - screen.Y - k_AddHeight - 4;
				m_AddWindow.Place(std::clamp(x, 0.f, std::max(0.f, screen.Width - k_AddWidth)), std::max(0.f, y));
				m_AddOpen = true;
				m_AddQuery.clear();
				m_AddFocus = true;
				m_AddCategories = AddCategories();
				m_Host.Invalidate();
			}

			// The editor's entity options: Static, and the component view (this shell has the Normal one).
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
				const auto setView = [this](bool detailed) {
					m_Detailed = detailed;
					m_Signature.clear();
					m_Host.Invalidate();
				};
				Kit::MenuItem& normal = items.emplace_back("Normal", [setView] { setView(false); });
				normal.Checked = !m_Detailed;
				normal.Tooltip = "Show editable component fields only.";
				auto& detailed = items.emplace_back("Detailed", [setView] { setView(true); });
				detailed.Checked = m_Detailed;
				detailed.Tooltip = "Include read-only and computed script values.";
				m_Host.OpenContextMenu(std::move(items), std::max(0.f, x), y);
			}

			// Variant descriptors show the active branch's fields below them.
			static void Collect(const std::vector<PropertyDescriptor>& list, const Entity& entity, std::vector<const PropertyDescriptor*>& out, std::string& signature) {
				for (const PropertyDescriptor& d : list) {
					if (!d.Get || out.size() >= k_MaxRows) continue;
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

			void Refresh(Scene& scene, EntityHandle handle) {
				Entity entity = scene.GetEntity(handle);
				const std::vector<const ComponentInfo*> infos = ComponentsOf(entity);
				std::string signature = std::to_string(uint64_t(entt::to_integral(handle))) + "|";
				for (const EntityHandle other : m_Host.Context().GetSelectedEntities()) signature += std::to_string(uint64_t(entt::to_integral(other))) + ",";
				std::vector<std::vector<const PropertyDescriptor*>> rows(infos.size());
				for (size_t i = 0; i < infos.size(); ++i) {
					signature += infos[i]->displayName + ":";
					Collect(infos[i]->properties, entity, rows[i], signature);
				}
				if (const auto* scripts = scene.GetRegistry().try_get<ScriptComponent>(handle)) {
					signature += m_Host.Context().IsPlaying() ? "play;" : "edit;";
					for (const auto& script : scripts->Scripts) signature += "s:" + script.GetClassName() + ";";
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
				// Values only: rows the user is editing keep what the grid shows.
				bool changed = false;
				for (size_t s = 0; s < m_Sections.size(); ++s)
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) {
						RowBinding& row = m_Sections[s].Rows[r];
						if (int(s) == m_EditSection && int(r) == m_EditRow) continue;
						// Note rows (scripts, inactive modules) have no value to read.
						if (row.Descriptor == &k_NoteDescriptor || !row.Descriptor->Get) continue;
						PropertyValue value = row.Descriptor->Get(entity);
						if (value == row.Last) continue;
						row.Last = std::move(value);
						Fill(scene, entity, m_Grid.Sections[s].Rows[r], row);
						MarkMixed(s, r);
						changed = true;
					}
				if (changed) m_Host.Invalidate();
			}

			void Rebuild(Scene& scene, Entity& entity, const std::vector<const ComponentInfo*>& infos,
				const std::vector<std::vector<const PropertyDescriptor*>>& rows) {
				m_Grid.FinishEdit();
				m_Sections.clear();
				m_ScriptFields.clear();
				m_Grid.Sections.clear();
				m_EditSection = m_EditRow = -1;
				const Kit::Palette& palette = m_Host.Palette();
				for (size_t i = 0; i < infos.size(); ++i) {
					const ComponentInfo& info = *infos[i];
					// The script block: one section a script or C# component, as the editor lists them.
					if (info.displayName == "Scripts" && entity.HasComponent<ScriptComponent>()) {
						auto targets = Others();
						targets.insert(targets.begin(), entity);
						m_ScriptFields = GetScriptInspectionProperties(targets);
						AddScriptSections(scene, entity, entity.GetComponent<ScriptComponent>(), info);
						continue;
					}
					SectionBinding& binding = m_Sections.emplace_back();
					binding.Info = &info;
					Kit::PropertySection& section = m_Grid.Sections.emplace_back();
					section.Title = info.displayName;
					if (!m_Host.Context().IsPlaying() && m_Overrides.Has(info.serializedName)) section.Title += " *";
					const std::string_view icon = ComponentIconName(info);
					section.Glyph = EditorIcons::Get(icon, 20, SectionIcon(info));
					section.IconColor = ComponentIconTint(icon, palette);
					const auto known = m_Expanded.find(info.displayName);
					section.Expanded = known == m_Expanded.end() || known->second;
					section.Menu = true;
					// Transforms stay on top; the C# script block moves as the editor moves each script, which this shell does not list.
					section.Movable = !IsTransform(info) && info.displayName != "Scripts";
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
					if (rows[i].empty()) {
						Kit::Property& note = section.Rows.emplace_back();
						note.Type = GridType::Label;
						note.Name = info.drawInspector ? "Custom" : "Fields";
						note.Text = info.drawInspector ? "custom inspector, not in this shell" : "none to show";
						binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
					}
					for (const PropertyDescriptor* d : rows[i]) {
						RowBinding& row = binding.Rows.emplace_back();
						row.Descriptor = d;
						row.Last = d->Get(entity);
						Kit::Property& p = section.Rows.emplace_back();
						Fill(scene, entity, p, row);
					}
				}
				for (size_t s = 0; s < m_Sections.size(); ++s)
					for (size_t r = 0; r < m_Sections[s].Rows.size(); ++r) MarkMixed(s, r);
				m_Host.Invalidate();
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
				const bool enabled = !m.EnabledIfFn || m.EnabledIfFn(entity);
				row.Editable = bool(d.Set) && !m.ReadOnly && enabled;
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
					p.Step = std::max(p.Step, .1f);
					if (m.HasClamp) { p.Min = float(m.ClampMin); p.Max = float(m.ClampMax); }
					else if (isUnsigned && p.Min == p.Max) { p.Min = 0; p.Max = 4.0e9f; }
					return;
				}
				case EngineType::Float: case EngineType::Double:
					p.Values[0] = float(v.FloatValue);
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
					for (int i = 0; i < 4; ++i) p.Values[i] = float(v.IntVec[size_t(i)]);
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
				case EngineType::Graph: p.Text = "Curve"; break;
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
				if (!row.Editable || &*row.Descriptor == &k_NoteDescriptor) return;
				const Kit::Property& p = m_Grid.Sections[size_t(s)].Rows[size_t(r)];
				const PropertyDescriptor& d = *row.Descriptor;
				PropertyValue v = row.Last;
				switch (d.Type) {
				case EngineType::Bool: v.BoolValue = p.Values[0] > .5f; break;
				case EngineType::Int8: case EngineType::Int16: case EngineType::Int32: case EngineType::Int64:
					v.IntValue = int64_t(std::llround(p.Values[0])); break;
				case EngineType::UInt8: case EngineType::UInt16: case EngineType::UInt32: case EngineType::UInt64:
					v.UIntValue = uint64_t(std::max<long long>(0, std::llround(p.Values[0]))); break;
				case EngineType::Float: case EngineType::Double: v.FloatValue = p.Values[0]; break;
				case EngineType::String: v.StringValue = p.Text; break;
				case EngineType::Vec2: case EngineType::Vec3: case EngineType::Vec4: case EngineType::Color:
					for (int i = 0; i < 4; ++i) v.FloatVec[size_t(i)] = p.Values[i];
					break;
				case EngineType::IntVec2: case EngineType::IntVec3: case EngineType::IntVec4:
					for (int i = 0; i < 4; ++i) v.IntVec[size_t(i)] = int32_t(std::lround(p.Values[i]));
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
				if (!entity.IsValid()) return;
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
				if (single) FinishEdit(s, r);
			}

			// The entities an edit of section s applies to: the selection (primary first).
			std::vector<Entity> Targets(int s) {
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
				std::vector<Entity> others;
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene) return others;
				for (const EntityHandle handle : m_Host.Context().GetSelectedEntities())
					if (handle != m_Host.Context().GetSelection() && scene->IsValid(handle)) others.push_back(scene->GetEntity(handle));
				return others;
			}

			// "Crate" or "3 entities", for undo labels.
			std::string Subject() const {
				Scene* scene = m_Host.Context().GetEditedScene();
				const size_t count = m_Host.Context().GetSelectedEntities().size();
				if (count > 1) return std::to_string(count) + " entities";
				return scene && m_Host.Context().GetSelection() != entt::null ? EntityName(*scene, m_Host.Context().GetSelection()) : std::string();
			}

			std::vector<InspectorEditCommand::Entry> Capture(int s, int r) {
				std::vector<InspectorEditCommand::Entry> entries;
				if (size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return entries;
				const RowBinding& row = m_Sections[size_t(s)].Rows[size_t(r)];
				if (row.Descriptor == &k_NoteDescriptor || !row.Descriptor->Get) return entries;
				Scene* scene = m_Host.Context().GetEditedScene();
				for (Entity& target : Targets(s)) {
					InspectorEditCommand::Entry& entry = entries.emplace_back();
					entry.PersistentId = scene->GetEntityPersistentID(target.GetHandle());
					entry.Before = row.Descriptor->Get(target);
				}
				m_EditKey = { s, r };
				return entries;
			}

			// Use the original editor's property label for one complete gesture.
			void FinishEdit(int s, int r) {
				std::vector<InspectorEditCommand::Entry> entries = std::move(m_EditBefore);
				m_EditBefore.clear();
				if (entries.empty() || m_EditKey != std::pair{ s, r } || size_t(s) >= m_Sections.size() || size_t(r) >= m_Sections[size_t(s)].Rows.size()) return;
				const PropertyDescriptor& d = *m_Sections[size_t(s)].Rows[size_t(r)].Descriptor;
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
				if (!row.Editable || (m_Asset.File.empty() && !entity.IsValid())) return;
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
				if (m_Asset.File.empty() && kind == AssetKind::Script && KindOf(d) != AssetKind::Script) { DropScripts(); return; }
				if (!row.Editable) return;
				if (d.Type == EngineType::EntityRef) {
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
				return [this, s, r, descriptor = m_Sections[s].Rows[r].Descriptor, selection = m_SeenSelection, scene = m_SeenScene] {
					if (!m_Host.IsPanelShown("Inspector") || selection != m_Host.Context().GetSelectionRevision()
						|| scene != m_Host.Context().GetSceneRevision() || size_t(s) >= m_Sections.size()) return false;
					const auto& section = m_Sections[s];
					const Entity entity = Selected();
					return size_t(r) < section.Rows.size() && section.Rows[r].Descriptor == descriptor
						&& section.Rows[r].Editable && (m_Asset.File.empty() ? entity.IsValid() && section.Info && section.Info->has(entity)
							: m_Asset.File == m_Host.Context().SelectedAsset());
				};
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
					m_Curve.Open([this, s, r]() -> const std::string& { return m_Sections[s].Rows[r].Last.StringValue; }, valid, [this, s, r](const std::string& encoded) {
						CommitProperty(s, r, PropertyValue::FromString(EngineType::Graph, encoded));
					});
					m_Host.Invalidate();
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
				Rect b{};
				m_Host.Context().GetDocument()->GetBounds(m_Grid.ActionKey(s, r), b);
				editor->Open(b.X, b.Y + b.Height);
				return true;
			}

			void OpenReferenceMenu(int s, int r, float x, float y) {
				const auto& field = m_Grid.Sections[s].Rows[r];
				Kit::MenuItem clear("Clear", [this, s, r, valid = ReferenceGuard(s, r)] {
					if (valid()) SetReference(s, r, 0, false);
				});
				clear.Enabled = field.Mixed || m_Sections[s].Rows[r].Last.UIntValue != 0;
				clear.Glyph = Kit::Icons::Close;
				m_Host.OpenContextMenu({ clear }, x, y);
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
				std::vector<Kit::MenuItem> items;
				items.emplace_back("None", [this, s, r] { SetReference(s, r, 0, false); });
				items.push_back(Kit::MenuItem::Sep());
				Scene* scene = m_Host.Context().GetEditedScene();
				auto& registry = scene->GetRegistry();
				for (const EntityHandle entity : registry.view<EntityHandle>()) {
					if (!registry.valid(entity) || m_Host.Context().IsEditorOnly(entity) || items.size() > 60) continue;
					if (d.Type == EngineType::ComponentRef && !ComponentTarget::Matches(scene->GetEntity(entity), d.Metadata.ComponentTypeName)) continue;
					const uint64_t id = scene->GetEntityPersistentID(entity);
					items.emplace_back(EntityName(*scene, entity), [this, s, r, id] { SetReference(s, r, id, false); });
				}
				float x = 0, y = 0;
				m_Host.Context().GetDocument()->GetPointer(x, y);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			enum class SourceKind { Script, Component, Struct, System };

			std::filesystem::path SourceFor(const std::string& name, ScriptType type, SourceKind kind, std::string_view serialized = {}) {
				const auto version = AssetRegistry::GetChangeVersion();
				if (version != m_SourceVersion) {
					m_Sources = ProjectScripts(m_Host.Context().GetPaths().Assets);
					m_SourceVersion = version;
				}
				const auto identity = EditorScriptDiscovery::TypeDisplayName(name);
				const EditorScriptDiscovery::ScriptEntry* match = nullptr;
				bool ambiguous = false;
				for (const auto& entry : m_Sources) {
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

			void AddScriptSections(Scene& scene, Entity& entity, const ScriptComponent& scripts, const ComponentInfo& info) {
				const Kit::Palette& palette = m_Host.Palette();
				const auto add = [&](const std::string& name, ScriptType type, bool component) {
					const std::string key = (component ? "managed:" : "script:") + name;
					const auto fields = std::find_if(m_ScriptFields.begin(), m_ScriptFields.end(),
						[&](const auto& section) { return section.Name == key; });
					if (fields == m_ScriptFields.end()) return;
					SectionBinding& binding = m_Sections.emplace_back();
					binding.Info = &info;
					binding.Script = name;
					binding.ManagedComponent = component;
					Kit::PropertySection& section = m_Grid.Sections.emplace_back();
					section.Title = EditorScriptDiscovery::ClassDisplayName(name);
					section.Title += type == ScriptType::Native ? " (C++ Script)" : type == ScriptType::Bolt ? " (Bolt Script)"
						: component ? " (C# Component)" : " (C# Script)";
					const auto icon = ComponentGlyph(component ? "script" : EditorScriptDiscovery::ScriptIconName(type));
					section.Glyph = EditorIcons::Get(icon, 20, Kit::Icons::Script);
					section.IconColor = ComponentIconTint(icon, palette);
					const auto known = m_Expanded.find("script:" + name);
					section.Expanded = known == m_Expanded.end() || known->second;
					section.Menu = true;
					AddSourceRow(section, binding, SourceFor(name, type, component ? SourceKind::Component : SourceKind::Script));
					for (const auto& field : fields->Properties) {
						if (!field.Get || (field.Metadata.ReadOnly && !m_Detailed) || binding.Rows.size() >= k_MaxRows) continue;
						RowBinding& row = binding.Rows.emplace_back();
						row.Descriptor = &field;
						row.Last = field.Get(entity);
						Fill(scene, entity, section.Rows.emplace_back(), row);
					}
					if (binding.Rows.size() == 1) {
						Kit::Property& note = section.Rows.emplace_back();
						note.Type = GridType::Label;
						note.Name = "Fields";
						note.Text = type == ScriptType::Managed && !ScriptEngine::HasUserAssembly()
							? "Assembly unavailable" : "No displayable Inspector fields";
						binding.Rows.push_back({ &k_NoteDescriptor, {}, false });
					}
				};
				for (const auto& script : scripts.Scripts) add(script.GetClassName(), script.GetType(), false);
				for (const auto& component : scripts.ManagedComponents) add(component, ScriptType::Managed, true);
			}

			void BuildPrefabBar(WidgetTree& tree) {
				const auto& p = m_Host.Palette();
				auto row = MakeWidget(k_PrefabBar, k_Column, Kind::Row);
				row.Height = 29;
				row.Padding = 3;
				row.Gap = 7;
				row.AlignY = .5f;
				tree.Add(row);
				auto title = MakeLabel(k_PrefabTitle, row.Id, p.Accent, 14.5f);
				title.Width = 0;
				title.Padding = 4;
				title.AlignY = .5f;
				if (m_Overrides.Path.empty()) {
					tree.Add(title, "Prefab Instance (source missing)");
					return;
				}
				tree.Add(title, m_Overrides.Target == m_Overrides.Root ? "Prefab Instance" : "Prefab Instance (child)");
				const auto button = [&](Key id, const char* text, const char* tip, bool enabled, float width) {
					auto w = MakeWidget(id, row.Id, Kind::Button);
					w.Width = width;
					w.Height = 23;
					w.FontSize = 14;
					w.Padding = 0;
					w.Align = TextAlign::Center;
					w.AlignY = .5f;
					w.Radius = p.IsPill() ? 11.5f : 5.f;
					w.Background = p.Surface;
					w.Foreground = enabled ? p.Text : p.MutedText;
					w.BorderWidth = -1;
					if (!enabled) w.Options |= Disabled;
					Kit::AddTip(tree, w, text, text, tip);
				};
				button(k_PrefabReveal, "Select Prefab", "Show the prefab in Project", true, 105);
				row.Id = k_PrefabActions;
				tree.Add(row);
				const bool edit = !m_Host.Context().IsPlaying();
				button(k_PrefabApply, "Apply All", "Update the prefab and its instances, keeping the root name, position and rotation local",
					edit && m_Overrides.CanApply, 78);
				button(k_PrefabRevert, "Revert All", "Restore the entire instance from the prefab, including root placement",
					edit && m_Overrides.CanRevert, 82);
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

			void OpenSectionMenu(int s, float x, float y) {
				if (!m_Asset.File.empty() || size_t(s) >= m_Sections.size()) return;
				const ComponentInfo* info = m_Sections[size_t(s)].Info;
				std::vector<Kit::MenuItem> items;
				if (const std::string script = m_Sections[size_t(s)].Script; !script.empty()) {
					const bool component = m_Sections[size_t(s)].ManagedComponent;
					items.emplace_back(component ? "Remove Component" : "Remove Script", [this, script, component] {
						EditComponents("Remove " + script + " from " + Subject(), [&](Scene& scene, EntityHandle e) {
							auto* scripts = scene.GetRegistry().try_get<ScriptComponent>(e);
							if (!scripts) return false;
							if (component) return scripts->RemoveManagedComponent(script);
							return std::erase_if(scripts->Scripts, [&](const auto& entry) { return entry.GetClassName() == script; }) > 0;
						});
					}).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
					m_Host.OpenContextMenu(std::move(items), x, y);
					return;
				}
				// The editor's component menu: Move Up and Down, copy, paste and restore through the serialized form,
				// then Remove Component.
				const bool movable = !IsTransform(*info);
				const auto canMove = [&](int to) { return movable && to >= 0 && size_t(to) < m_Sections.size() && !IsTransform(*m_Sections[size_t(to)].Info); };
				auto& up = items.emplace_back("Move Up", [this, s] { MoveSection(s, s - 1); });
				up.Glyph = EditorIcons::Get("arrow_up", 16, Kit::Icons::ChevronUp);
				up.Enabled = canMove(s - 1);
				auto& down = items.emplace_back("Move Down", [this, s] { MoveSection(s, s + 1); });
				down.Glyph = EditorIcons::Get("arrow_down", 16, Kit::Icons::ChevronDown);
				down.Enabled = canMove(s + 1);
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Copy Component", [this, info] {
					Entity entity = Selected();
					if (!entity.IsValid()) return;
					m_ComponentClipboard = { info->serializedName, SceneSerializer::SerializeComponent(*m_Host.Context().GetEditedScene(), entity.GetHandle(), info->serializedName) };
					m_Host.ShowStatus("Copied the values of " + info->displayName);
				}).Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				Kit::MenuItem& paste = items.emplace_back("Paste Component", [this, info] {
					const Json::Value values = m_ComponentClipboard.second;
					EditComponents("Paste " + info->displayName + " values to " + Subject(), [&](Scene& scene, EntityHandle e) {
						return SceneSerializer::DeserializeComponent(scene, e, info->serializedName, values);
					});
				});
				paste.Glyph = EditorIcons::Get("ui_paste", 16, Kit::Icons::Copy);
				paste.Enabled = m_ComponentClipboard.first == info->serializedName;
				items.emplace_back("Restore Defaults", [this, info] { EditComponents("Reset " + info->displayName + " of " + Subject(), [&](Scene& scene, EntityHandle e) {
					return SceneSerializer::ResetComponent(scene, e, info->serializedName);
				}); }).Glyph = EditorIcons::Get("reset", 16, Kit::Icons::Refresh);
				AddPrefabActions(items, info);
				items.push_back(Kit::MenuItem::Sep());
				Kit::MenuItem& remove = items.emplace_back("Remove Component", [this, info] {
					if (!info->remove) return;
					EditComponents("Remove " + info->displayName + " from " + Subject(), [&](Scene& scene, EntityHandle e) {
						Entity entity = scene.GetEntity(e);
						if (!info->has(entity)) return false;
						info->remove(entity);
						return true;
					});
				});
				remove.Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				remove.Enabled = bool(info->remove) && !IsTransform(*info);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void OpenAddMenu(float x, float y) {
				Entity entity = Selected();
				if (!entity.IsValid()) return;
				const ComponentRegistry& registry = SceneManager::GetComponentRegistry();
				std::map<std::string, std::vector<const ComponentInfo*>> groups;
				registry.ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
					if (info.category != ComponentCategory::Component || info.isDynamic || !info.add || !info.has) return;
					if (info.displayName == "Name" || !info.IsModuleActive() || info.has(entity)) return;
					groups[info.subcategory.empty() ? std::string("General") : info.subcategory].push_back(&info);
				});
				std::vector<Kit::MenuItem> items;
				for (auto& [group, infos] : groups) {
					std::sort(infos.begin(), infos.end(), [](auto* a, auto* b) { return a->displayName < b->displayName; });
					Kit::MenuItem& sub = items.emplace_back(group);
					for (const ComponentInfo* info : infos) {
						Kit::MenuItem& item = sub.Add({ info->displayName, [this, info] {
							AddComponent(*info);
						} });
						item.Enabled = registry.FindConflict(entity, info->typeId) == nullptr;
					}
				}
				if (items.empty()) items.emplace_back("Nothing to add").Enabled = false;
				m_Host.OpenContextMenu(std::move(items), x - 260, y);
			}

			// ---- Add Component popup: the editor's (Gui/AddComponentPopup.cpp): a search field over a tree of
			// categories (General, Rendering, Physics, Audio, then the registry's others), C# components and scripts ----

			struct AddEntry {
				std::string Label, Icon, Tip;
				bool Enabled = true;
				const ComponentInfo* Info = nullptr;
				// Scripts: the class name and kind for ScriptComponent.
				std::string ScriptClass;
				ScriptType ScriptKind = ScriptType::Unknown;
				bool ManagedComponent = false;
			};
			struct AddCategory { std::string Name; std::vector<AddEntry> Entries; };
			// A row of the popup: a category header (Entry < 0) or one entry.
			struct AddRow { int Category = -1, Entry = -1; };

			// Supplement the compiled catalog with C# files awaiting compilation.
			static std::vector<EditorScriptDiscovery::ScriptEntry> ProjectScripts(const std::string& assets) {
				std::vector<EditorScriptDiscovery::ScriptEntry> entries;
				EditorScriptDiscovery::CollectProjectScriptEntries(entries);
				std::error_code error;
				for (std::filesystem::recursive_directory_iterator it(Path::FromUtf8(assets), std::filesystem::directory_options::skip_permission_denied, error), end;
					!error && it != end; it.increment(error)) {
					if (!it->is_regular_file(error) || !EditorScriptDiscovery::IsCSharpScriptExtension(Path::ToUtf8(it->path().extension()))) continue;
					CollectCSharpFile(it->path(), entries);
				}
				EditorScriptDiscovery::SortScriptEntries(entries);
				return entries;
			}

			std::vector<AddCategory> AddCategories() {
				std::vector<AddCategory> categories;
				Entity entity = Selected();
				if (!entity.IsValid()) return categories;
				const ComponentRegistry& registry = SceneManager::GetComponentRegistry();
				const std::vector<Entity> others = Others();
				const auto category = [&](const std::string& name) -> AddCategory& {
					for (AddCategory& c : categories) if (c.Name == name) return c;
					return categories.emplace_back(AddCategory{ name, {} });
				};
				for (const char* name : { "General", "Rendering", "Physics", "Audio" }) category(name);
				registry.ForEachComponentInfoInRegistrationOrder([&](const ComponentInfo& info) {
					if (info.category != ComponentCategory::Component || !info.IsModuleActive() || info.isDynamic || !info.add || !info.has) return;
					if (info.displayName == "Scripts" || info.displayName == "Name") return;
					AddEntry entry;
					entry.Label = info.displayName;
					entry.Icon = std::string(ComponentIconName(info));
					entry.Info = &info;
					bool onAll = info.has(entity);
					for (const Entity& other : others) onAll = onAll && info.has(other);
					const ComponentInfo* conflict = onAll ? nullptr : registry.FindConflict(entity, info.typeId);
					entry.Enabled = !onAll && !conflict;
					entry.Tip = onAll ? "Already added" : conflict ? "Conflicts with " + conflict->displayName : info.displayName;
					category(info.subcategory.empty() ? "General" : info.subcategory).Entries.push_back(std::move(entry));
				});
				const ScriptComponent* scripts = entity.HasComponent<ScriptComponent>() ? &entity.GetComponent<ScriptComponent>() : nullptr;
				AddCategory components{ "Components (C#)", {} }, project{ "Scripts", {} };
				for (const auto& script : ProjectScripts(m_Host.Context().GetPaths().Assets)) {
					if (script.IsSceneSystem || script.IsGlobalSystem || script.IsNativeComponent || script.IsPackage()) continue;
					AddEntry entry;
					entry.ScriptClass = script.ClassName;
					entry.ScriptKind = script.Type;
					entry.ManagedComponent = script.IsManagedComponent;
					entry.Label = EditorScriptDiscovery::MenuLabel(script);
					entry.Icon = ComponentGlyph(script.IsManagedComponent ? "script" : EditorScriptDiscovery::ScriptIconName(script.Type));
					const bool present = scripts && (script.IsManagedComponent ? scripts->HasManagedComponent(script.ClassName) : scripts->HasScript(script.ClassName, script.Type));
					entry.Enabled = !present;
					entry.Tip = present ? "Already added" : Path::ToUtf8(script.Path);
					(script.IsManagedComponent ? components : project).Entries.push_back(std::move(entry));
				}
				if (!components.Entries.empty()) categories.push_back(std::move(components));
				categories.push_back(std::move(project));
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
					if (query.empty()) {
						rows.push_back({ c, -1 });
						// A category just closed keeps its entries while they fold shut.
						if (!m_AddExpanded.contains(category.Name) && !m_AddFolds.Closing(AddGroupKey(c))) continue;
					}
					for (int e = 0; e < int(category.Entries.size()); ++e)
						if (query.empty() || lower(category.Entries[size_t(e)].Label).find(query) != std::string::npos) rows.push_back({ c, e });
				}
				return rows;
			}

			void BuildAddPopup(WidgetTree& tree, Key overlay) {
				if (!m_AddOpen) return;
				const Kit::Palette& p = m_Host.Palette();
				Widget box = MakeWidget(k_AddPopup, overlay, Kind::Column);
				box.ZIndex = 60;
				box.Width = k_AddWidth;
				box.Height = k_AddHeight;
				box.Padding = 8;
				box.Gap = 6;
				box.Radius = p.IsPill() ? 16.f : 6.f;
				box.Background = p.Popup;
				box.BorderWidth = 1;
				box.BorderColor = p.Border;
				box.ShadowColor = 0x00000070;
				box.ShadowBlur = 18;
				box.ShadowY = 6;
				if (p.IsGlass()) { box.BackdropBlur = p.Glass * 1.6f; box.Refraction = p.GlassRefraction; }
				const Key content = m_AddWindow.Build(tree, box, k_AddHandle, "Add Component", p.MutedText);
				// "Search components..." with a magnifier, as the editor's search field.
				Widget search = MakeWidget(k_AddPopup + 2, content, Kind::Row);
				search.Style = FieldFrame;
				search.Height = 30;
				search.Gap = 4;
				search.Radius = p.IsPill() ? 15.f : 4.f;
				search.Background = p.Background;
				tree.Add(search);
				Widget lead = MakeWidget(k_AddPopup + 3, k_AddPopup + 2, Kind::Spacer);
				lead.Width = 6;
				tree.Add(lead);
				Kit::AddIcon(tree, k_AddPopup + 4, k_AddPopup + 2, EditorIcons::Get("search", 15, Kit::Icons::Search), 15, p.MutedText);
				Widget field = MakeWidget(k_AddSearch, k_AddPopup + 2, Kind::TextField);
				field.Height = 30;
				field.AlignY = .5f;
				field.FontSize = 14.5f;
				field.Padding = 4;
				field.Background = 0x00000001;
				field.Foreground = p.Text;
				field.BorderWidth = -1;
				field.MaxLength = 64;
				tree.Add(field, m_AddQuery, "Search components", "Search components...");
				Widget line = MakeWidget(k_AddPopup + 6, content, Kind::Box);
				line.Height = 1;
				line.Background = p.Line;
				tree.Add(line);
				Widget scroll = MakeWidget(k_AddPopup + 7, content, Kind::Scroll);
				tree.Add(scroll);
				Widget list = MakeWidget(k_AddPopup + 8, k_AddPopup + 7, Kind::Column);
				list.Height = -1;
				tree.Add(list);
				m_AddRowsShown = AddRows();
				const size_t shown = std::min<size_t>(m_AddRowsShown.size(), k_AddMaxRows);
				for (size_t i = 0; i < shown; ++i) {
					const AddRow& r = m_AddRowsShown[i];
					const AddCategory& category = m_AddCategories[size_t(r.Category)];
					const bool header = r.Entry < 0;
					const AddEntry* entry = header ? nullptr : &category.Entries[size_t(r.Entry)];
					const Key key = k_AddPopup + 20 + Key(i) * 5;
					Widget row = MakeWidget(key, k_AddPopup + 8, Kind::Button);
					row.Height = 25;
					row.Padding = 0;
					row.Radius = p.IsPill() ? 12.5f : 4;
					row.Background = 0x00000001;
					row.BorderWidth = -1;
					row.Options = header || entry->Enabled ? 0u : uint32_t(Disabled);
					// Entries of a category sit in a column that folds open and shut under its header.
					if (!header && m_AddQuery.empty()) row.Parent = AddGroupKey(r.Category);
					tree.Add(row, {}, header ? category.Name : entry->Label, header ? std::string_view() : std::string_view(entry->Tip));
					Widget content = MakeWidget(key + 1, key, Kind::Row);
					content.Gap = 8;
					content.AlignY = .5f;
					tree.Add(content);
					Widget indent = MakeWidget(key + 2, key + 1, Kind::Spacer);
					// Entries sit under their category's chevron; a search lists them without headers.
					indent.Width = header ? 10.f : m_AddQuery.empty() ? 34.f : 8.f;
					tree.Add(indent);
					if (header) {
						const bool open = m_AddExpanded.contains(category.Name);
						char chevron[128];
						Kit::AddIcon(tree, key + 3, key + 1, Kit::Icon{ Kit::ChevronPath(m_AddFolds.Angle(AddGroupKey(r.Category), open), chevron) }, 11, p.Text, 2.2f);
					} else {
						Kit::AddIcon(tree, key + 3, key + 1, EditorIcons::Get(entry->Icon, 16, Kit::Icons::Gear), 16,
							ComponentIconTint(entry->Icon, p));
					}
					Widget label = MakeLabel(key + 4, key + 1, header || entry->Enabled ? p.Text : p.MutedText, 14.5f);
					label.Width = 0;
					label.AlignY = .5f;
					label.Overflow = TextOverflow::Ellipsis;
					tree.Add(label, header ? category.Name : entry->Label);
					if (header && m_AddQuery.empty() && i + 1 < shown && m_AddRowsShown[i + 1].Category == r.Category) {
						Widget group = MakeWidget(AddGroupKey(r.Category), k_AddPopup + 8, Kind::Column);
						group.Height = -1;
						group.Gap = 6;
						group.Options = m_AddFolds.ContentOptions(AddGroupKey(r.Category));
						tree.Add(group);
					}
				}
				if (m_AddRowsShown.empty() || m_AddRowsShown.size() > shown) {
					Widget note = MakeLabel(k_AddPopup + 9, k_AddPopup + 8, p.MutedText, 13);
					note.Width = 0;
					note.Padding = 6;
					tree.Add(note, m_AddRowsShown.empty() ? "No component matches" : std::to_string(m_AddRowsShown.size() - shown) + " more: type to narrow");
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
				if (entry.Info) AddComponent(*entry.Info);
				else AddScript(entry);
			}

			void DropScripts() {
				EditorContext& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				const bool sceneTarget = context.IsSceneSelected();
				if (!scene || (!sceneTarget && context.GetSelectedEntities().empty())) return;
				std::vector<EditorScriptDiscovery::ScriptEntry> entries;
				for (const auto& file : context.GetDraggedAssets()) {
					if (AssetRegistry::GetKind(AssetRegistry::GetGUID(file)) != AssetKind::Script) continue;
					CollectDroppedScripts(Path::FromUtf8(file), sceneTarget ? ScriptTarget::Scene : ScriptTarget::Entity, entries);
				}
				if (entries.empty()) {
					m_Host.ShowStatus(sceneTarget ? "Drop a scene system on the scene" : "Drop an entity script or component on the entity", StatusTone::Warning);
					return;
				}
				const auto& targets = context.GetSelectedEntities();
				const auto present = [](const ScriptComponent* scripts, const auto& entry) {
					return scripts && (scripts->HasScript(entry.ClassName) || scripts->HasManagedComponent(entry.ClassName));
				};
				// Filter duplicates before creating an undo step, including partially populated multi-selections.
				std::erase_if(entries, [&](const auto& entry) {
					if (sceneTarget) return scene->HasSceneSystem(entry.ClassName);
					return std::all_of(targets.begin(), targets.end(), [&](EntityHandle target) {
						return present(scene->GetRegistry().try_get<ScriptComponent>(target), entry);
					});
				});
				if (entries.empty()) { m_Host.ShowStatus("Already attached", StatusTone::Warning); return; }
				const std::string label = entries.size() == 1 ? EditorScriptDiscovery::ClassDisplayName(entries.front().ClassName)
					: std::to_string(entries.size()) + (sceneTarget ? " scene systems" : " scripts");
				bool added;
				if (sceneTarget) {
					added = EditSystems(*scene, [&] {
						bool changed = false;
						for (const auto& entry : entries) changed |= scene->AddSceneSystem(entry.ClassName);
						return changed;
					});
				} else {
					added = EditComponents("Add " + label + " to " + Subject(), [&](Scene& world, EntityHandle target) {
						auto& scripts = world.GetEntity(target).GetOrAddComponent<ScriptComponent>();
						bool changed = false;
						for (const auto& entry : entries) {
							if (present(&scripts, entry)) continue;
							changed |= entry.IsManagedComponent ? scripts.AddManagedComponent(entry.ClassName) : scripts.AddScript(entry.ClassName, entry.Type);
						}
						return changed;
					});
				}
				m_Host.ShowStatus(added ? "Added " + label : "Could not add " + label, added ? StatusTone::Info : StatusTone::Warning);
			}

			// A script joins the entity's ScriptComponent by class name, as the editor attaches it.
			void AddScript(const AddEntry& entry) {
				const bool added = EditComponents("Add " + entry.ScriptClass + " to " + Subject(), [&](Scene& scene, EntityHandle e) {
					Entity entity = scene.GetEntity(e);
					auto& scripts = entity.GetOrAddComponent<ScriptComponent>();
					return entry.ManagedComponent ? scripts.AddManagedComponent(entry.ScriptClass) : scripts.AddScript(entry.ScriptClass, entry.ScriptKind);
				});
				m_Host.ShowStatus(added ? "Added " + entry.ScriptClass : "Could not add " + entry.ScriptClass, added ? StatusTone::Info : StatusTone::Warning);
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
				box.Padding = 12;
				box.Gap = 8;
				tree.Add(box);
				auto title = MakeWidget(k_AssetHeader + 1, k_AssetHeader, Kind::Row);
				title.Height = 36;
				title.AlignY = .5f;
				title.Gap = 10;
				tree.Add(title);
				auto icon = MakeWidget(k_AssetHeader + 2, title.Id, Kind::Stack);
				icon.Width = icon.Height = 32;
				tree.Add(icon);
				uint32_t tint = 0;
				auto glyph = FileIcon(path, m_Asset.Folder, palette, tint, 30);
				Kit::AddIcon(tree, k_AssetHeader + 3, icon.Id, glyph, 30, tint ? tint : palette.Text);
				auto name = MakeLabel(k_AssetHeader + 4, title.Id, palette.Text, 16);
				name.Width = 0;
				tree.Add(name, m_Asset.Name, m_Asset.File);
				auto label = [&](Key id, const std::string& value) {
					auto text = MakeLabel(id, box.Id, palette.MutedText, 14);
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
				actions.Height = 31;
				actions.Gap = 8;
				tree.Add(actions);
				auto button = MakeWidget(k_AssetOpen, actions.Id, Kind::Button);
				button.Width = 80;
				button.Radius = 6;
				button.FontSize = 14;
				button.Background = palette.Accent;
				button.Foreground = palette.OnAccent;
				button.Align = TextAlign::Center;
				button.AlignY = .5f;
				tree.Add(button, "Open");
				button.Id = k_AssetReveal;
				button.Width = 0;
				button.Background = palette.Surface;
				button.Foreground = palette.Text;
				tree.Add(button, Platform::RevealInFileManagerLabel());
				if (m_Asset.Preview) {
					auto image = MakeWidget(k_AssetHeader + 10, box.Id, Kind::Image);
					image.Height = 144;
					image.Fit = ImageFit::Contain;
					image.Texture = m_Asset.Preview;
					tree.Add(image);
				}
				if (!m_Asset.Detail.empty()) label(k_AssetHeader + 11, m_Asset.Detail);
			}

			void FinishAssetEdit() {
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
							return;
						}
						m_Asset.ReadStamps();
						m_Asset.Reload = true;
					}
					try {
						m_Host.Context().AssetHistory().Commit(change);
						m_Host.Context().AssetEditRecorded();
					} catch (const std::exception& e) { m_Host.ShowStatus(e.what(), StatusTone::Error); }
				}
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
				m_Sections.clear();
				m_ScriptFields.clear();
				m_Grid.Sections.clear();
				m_Signature.clear();
				m_AddOpen = m_EditingName = false;
				if (!m_Asset.Load(context.SelectedAsset(), context.SelectedAssetCount())) {
					context.SelectAsset({});
					m_Asset = {};
					return;
				}
				if (switched) context.GetDocument()->SetScroll(k_GridFirst, 0);
				if (m_Asset.Prefab) {
					const Entity root = m_Asset.Prefab->GetEntity(m_Asset.Root);
					for (const auto* info : ComponentsOf(root)) {
						std::vector<const PropertyDescriptor*> rows;
						std::string signature;
						Collect(info->properties, root, rows, signature);
						if (rows.empty()) continue;
						auto& binding = m_Sections.emplace_back();
						binding.AssetSection = info->displayName;
						auto& section = m_Grid.Sections.emplace_back();
						section.Title = binding.AssetSection;
						section.Menu = false;
						section.Glyph = Kit::Icons::Cube;
						for (const auto* d : rows) {
							auto& row = binding.Rows.emplace_back(RowBinding{ d, d->Get(root) });
							auto& property = section.Rows.emplace_back();
							Fill(*m_Asset.Prefab, root, property, row);
							if (property.Type == GridType::Entity) { property.ReadOnly = true; row.Editable = false; }
						}
					}
					return;
				}
				if (m_Asset.Fields.empty()) return;
				auto& binding = m_Sections.emplace_back();
				binding.AssetSection = m_Asset.Type;
				auto& section = m_Grid.Sections.emplace_back();
				section.Title = m_Asset.Kind == AssetKind::Texture ? "Texture Import" : m_Asset.Type;
				section.Menu = false;
				section.Glyph = Kit::Icons::Gear;
				for (const auto& descriptor : m_Asset.Fields) {
					if (!descriptor.Get || binding.Rows.size() >= k_MaxRows) continue;
					auto& row = binding.Rows.emplace_back(RowBinding{ &descriptor, descriptor.Get(Entity::Null) });
					auto& property = section.Rows.emplace_back();
					Fill(scene, Entity::Null, property, row);
					if (property.Type == GridType::Entity) { property.ReadOnly = true; row.Editable = false; }
				}
			}

			InspectorCurve m_Curve{ k_InspectorFirst + 200 };
			MarkdownPreview m_Markdown;
			InspectedAsset m_Asset;
			float m_AssetPoll = 0;
			static inline const PropertyDescriptor k_NoteDescriptor{};
			Kit::PropertyGrid m_Grid;
			std::vector<SectionBinding> m_Sections;
			std::unordered_map<std::string, bool> m_Expanded;
			// Own the field descriptors as long as the grid holds pointers to them.
			std::vector<ScriptInspectionProperties> m_ScriptFields;
			std::vector<EditorScriptDiscovery::ScriptEntry> m_Sources;
			uint64_t m_SourceVersion = ~0ull, m_SeenRebuild = 0;
			std::vector<std::filesystem::path> m_SystemSources;
			Key m_LastSourceKey = 0;
			double m_LastSourceClick = 0;
			std::filesystem::path m_LastSourcePath;
			bool m_Detailed = false;
			bool m_EditingName = false;
			PrefabOverrides m_Overrides;
			std::string m_Signature, m_NameDraft;
			uint64_t m_SeenSelection = ~0ull, m_SeenScene = ~0ull;
			int m_EditSection = -1, m_EditRow = -1;
			std::vector<InspectorEditCommand::Entry> m_EditBefore;
			std::pair<int, int> m_EditKey{ -1, -1 };
			std::pair<std::string, Json::Value> m_ComponentClipboard;
			static constexpr Key k_AddPopup = k_InspectorFirst + 1000, k_AddSearch = k_InspectorFirst + 1005;
			static constexpr size_t k_AddMaxRows = 400;
			static constexpr Key k_AddHandle = k_AddPopup + 10;
			static constexpr float k_AddWidth = 300, k_AddHeight = 560;
			std::vector<AddCategory> m_AddCategories;
			std::vector<AddRow> m_AddRowsShown;
			std::unordered_set<std::string> m_AddExpanded;
			Kit::FoldTracker m_AddFolds;
			static Key AddGroupKey(int category) { return k_AddPopup + 2100 + Key(category); }
			std::string m_AddQuery;
			Kit::PopupWindow m_AddWindow;
			bool m_AddOpen = false, m_AddFocus = false;
		};
	}

	std::unique_ptr<Panel> CreateInspectorPanel(ShellHost& host) { return std::make_unique<InspectorPanel>(host); }
}
