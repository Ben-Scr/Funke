// Entities panel: the edited scene's entities as a tree with their real parents, a search field, + for a new entity,
// rename (F2 or double click), drag to reparent, Delete, and a context menu.
#include "Editor/EntityNames.hpp"
#include "Panels.hpp"
#include "AssetPlacement.hpp"
#include "Bridge/EditorSceneEdit.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "HierarchyChanges.hpp"
#include "Gui/HierarchyOrder.hpp"
#include "Gui/HierarchyTransforms.hpp"
#include "Gui/EntityIcons.hpp"
#include "Gui/SceneHierarchyTooltip.hpp"
#include "Preferences.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/Rigidbody2DComponent.hpp"
#include "Core/EngineModules.hpp"
#include "Graphics/TextureManager.hpp"
#include "Scene/EntityHelper.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <filesystem>

#include <algorithm>

namespace Funke::UIEditor {
	EntityHandle EntityDrag::Resolve(EditorContext& context, Key source) const {
		if (!Source || Source != source || !Owner || Owner != context.GetEditedScene() || !PersistentId
			|| Owner->GetEntityPersistentID(Handle) != PersistentId || context.IsEditorOnly(Handle)) return entt::null;
		return Handle;
	}

	namespace {
		using namespace Funke::UI;

		constexpr Key k_Column = k_HierarchyFirst, k_Header = k_HierarchyFirst + 1, k_Add = k_HierarchyFirst + 2,
			k_AddIcon = k_HierarchyFirst + 3, k_PrefabBar = k_HierarchyFirst + 4,
			k_Back = k_HierarchyFirst + 5, k_BackIcon = k_HierarchyFirst + 6, k_PrefabName = k_HierarchyFirst + 7, k_End = k_HierarchyFirst + 8, k_PreviewRow = k_HierarchyFirst + 9, k_Search = k_HierarchyFirst + 100;
		// The scene's own row at the top of the tree, as the editor shows the open scene above its entities.
		constexpr std::string_view k_SceneKey = "scene";

		class HierarchyPanel final : public Panel {
		public:
			explicit HierarchyPanel(ShellHost& host) : Panel(host), m_Tree(k_TreeFirst), m_Search(k_Search) {
				m_Search.Placeholder = "Search entities...";
				m_Search.Height = 24;
				m_Search.FontSize = 13.5f;
				m_Tree.DragGroup = k_EntityDragGroup;
				m_Tree.RowHeight = 24;
				m_Tree.FontSize = 14;
				m_Tree.IconSize = 15;
				m_Tree.Indent = 12;
				// Entities stay inside the scene row: nothing moves above it.
				m_Tree.CanMove = [](const Kit::TreeNode& node, const Kit::TreeNode* parent, int) {
					return Header(node.Key) ? !parent : parent != nullptr;
				};
				m_Tree.EmptyText = "No entities";
				m_Tree.RenameOnDoubleClick = false;
				m_Tree.ClearOnEmptyClick = true;
				m_Tree.PinRoot = true;
				m_Tree.CompactGuides = true;
				m_Tree.Changed = [this] { m_Host.Invalidate(); };
				m_Search.Changed = [this] { m_Host.Invalidate(); };
				m_Search.TextChanged = [this](const std::string& text) { m_Tree.SetFilter(text); };
				m_Tree.SelectionChanged = [this] {
					Scene* scene = m_Host.Context().GetEditedScene();
					// Changes the panel makes itself to follow the shared selection are not the user's.
					if (!scene || m_Syncing) return;
					if (!ActivateRow(m_Tree.Selected())) return;
					scene = m_Host.Context().GetEditedScene();
					m_Syncing = true;
					std::vector<EntityHandle> entities;
					for (const std::string& key : m_Tree.SelectedKeys())
						if (const EntityHandle handle = Handle(*scene, key); handle != entt::null) entities.push_back(handle);
					if (entities.empty() && Header(m_Tree.Selected())) m_Host.Context().SelectScene();
					else m_Host.Context().SetSelection(std::move(entities), m_Tree.Selected().empty() || Header(m_Tree.Selected()) ? entt::null
						: Handle(*scene, m_Tree.Selected()));
					m_SeenSelection = m_Host.Context().GetSelectionRevision();
					m_Syncing = false;
				};
				m_Tree.NodeAction = [this](const std::string& key) { ToggleHidden(key); };
				m_Tree.NodeRenamed = [this](const std::string& key, const std::string& label) { Rename(key, label); };
				m_Tree.NodeMoved = [this](const std::string& key, const std::string& parent, int index) { Reparent(key, parent, index); };
				m_Tree.DeleteRequested = [this] { ConfirmDelete(); };
				// Double click frames the entity in the Editor View, as in the editor.
				m_Tree.NodeActivated = [this](const std::string& key) { if (!Header(key)) m_Host.RunCommand("view.frame"); };
				m_Tree.NodeContextMenu = [this](const std::string& key, float x, float y) { OpenMenu(key, x, y); };
			}

			void Build(WidgetTree& tree, Key content) override {
				const Kit::Palette& palette = m_Host.Palette();
				Widget column = MakeWidget(k_Column, content, Kind::Column);
				column.Background = palette.PanelFill();
				column.Padding = palette.IsGlass() ? 6.f : 0.f;
				column.Gap = 0;
				column.Options = PointerEvents;
				tree.Add(column);
				auto& context = m_Host.Context();
				const auto& preview = m_Host.Preview;
				if (context.IsEditingPrefab() || preview.Active()) {
					Widget bar = MakeWidget(k_PrefabBar, k_Column, Kind::Row);
					bar.Height = 34;
					bar.Padding = 3;
					bar.AlignY = .5f;
					tree.Add(bar);
					Widget back = MakeWidget(k_Back, k_PrefabBar, Kind::Button);
					back.Width = back.Height = 28;
					back.Padding = 0;
					back.BorderWidth = -1;
					back.Background = 0x00000001;
					back.Radius = 4;
					if (preview.Active()) Kit::AddTip(tree, back, {}, "Back", context.IsEditingPrefab() ? "Back to prefab" : "Back to scene");
					else Kit::AddTip(tree, back, {}, "Back to scene", "Back to scene. Closing Prefab Mode ends its undo history.");
					Kit::AddIcon(tree, k_BackIcon, k_Back, EditorIcons::Get("arrow_left", 16, Kit::Icons::ChevronLeft), 16, palette.Text);
					Widget title = MakeLabel(k_PrefabName, k_PrefabBar, palette.Text, 15);
					title.Width = 0;
					title.Align = TextAlign::Center;
					title.Overflow = TextOverflow::Ellipsis;
					tree.Add(title, preview.Active() ? preview.Name : context.EditName() + (context.IsDirty() ? " *" : ""));
					Widget end = MakeWidget(k_End, k_PrefabBar, Kind::Spacer);
					end.Width = back.Width;
					tree.Add(end);
				}
				if (preview.Active()) {
					// Keep the scene tree and filter intact while viewing a detached asset.
					auto row = MakeWidget(k_PreviewRow, k_Column, Kind::Button);
					row.Height = m_Tree.RowHeight;
					row.Background = context.SelectedAsset() == preview.Path ? (palette.Accent & 0xffffff00u) | 90 : 1;
					row.BorderWidth = -1;
					row.Radius = 4;
					row.Padding = 0;
					tree.Add(row, {}, preview.Name, "Show in Inspector and frame the preview (F)");
					auto contentRow = MakeWidget(k_PreviewRow + 1, row.Id, Kind::Row);
					contentRow.Gap = 8;
					tree.Add(contentRow);
					auto indent = MakeWidget(k_PreviewRow + 2, contentRow.Id, Kind::Spacer);
					indent.Width = 22;
					tree.Add(indent);
					Kit::AddIcon(tree, k_PreviewRow + 3, contentRow.Id,
						EditorIcons::Get(preview.Material ? "ui_material" : "mesh", 17, Kit::Icons::Cube), 17, palette.Accent);
					auto label = MakeLabel(k_PreviewRow + 4, contentRow.Id, palette.Text, m_Tree.FontSize);
					label.Width = 0;
					tree.Add(label, preview.Name);
					return;
				}
				Widget header = MakeWidget(k_Header, k_Column, Kind::Row);
				header.Height = m_Search.Height + 10;
				header.Padding = 5;
				header.Gap = 4;
				header.AlignY = .5f;
				tree.Add(header);
				m_Search.Build(tree, k_Header);
				// A plain "+" beside the search field, as the editor's ghost button.
				Widget add = MakeWidget(k_Add, k_Header, Kind::Button);
				add.Width = add.Height = m_Search.Height;
				add.AlignY = .5f;
				add.Background = 0x00000001;
				add.Radius = palette.IsPill() ? m_Search.Height * .5f : 4;
				add.Padding = 0;
				add.BorderWidth = -1;
				Kit::AddTip(tree, add, {}, "Create entity", "Create entity");
				Kit::AddIcon(tree, k_AddIcon, k_Add, EditorIcons::Get("plus", 15, Kit::Icons::Plus), 15, palette.Text);
				// The tree accepts Project files while its rows keep their own drag group for reparenting.
				const size_t first = tree.Count();
				auto* sceneRoot = m_Tree.Find(k_SceneKey);
				m_Tree.PinRoot = !context.MultipleScenes();
				m_Tree.RootIsHeader = sceneRoot != nullptr;
				m_Tree.BoldPinnedRoot = sceneRoot != nullptr;
				m_Tree.PinnedRootHeight = sceneRoot ? std::round(m_Tree.RowHeight * 1.1f) : 0;
				m_Tree.PinnedRootFontSize = sceneRoot ? m_Tree.FontSize : 0;
				m_Tree.PinnedRootTooltip = sceneRoot ? SceneHierarchyTooltip(sceneRoot->Label, m_Tree.Count() - 1) : std::string{};
				if (sceneRoot) {
					const bool anyHidden = m_Changes.HiddenCount != 0;
					const bool mixed = anyHidden && m_Changes.HiddenCount < m_Changes.Order.size();
					sceneRoot->Action = m_Changes.Order.empty() ? Kit::Icons::None : EyeIcon(anyHidden);
					sceneRoot->ActionColor = mixed ? palette.Accent : palette.Text;
					sceneRoot->ActionTip = anyHidden ? "Show all entities in Editor View" : "Hide all entities in Editor View";
				}
				m_Tree.Build(tree, k_Column);
				auto nodes = tree.MutableNodes().subspan(first);
				// Style the materialized rows only, including each scene in a multi-scene tree.
				Key quietEye = 0;
				for (auto& widget : nodes) {
					if (widget.Id >= m_Tree.RowKey(0) && widget.Id < m_Tree.RowKey(m_Tree.VisibleCount())) {
						const auto index = widget.Id - m_Tree.RowKey(0);
						const auto* node = m_Tree.VisibleNode(index);
						const bool selected = (widget.Options & UI::Selected) != 0;
						quietEye = 0;
						if (Header(node->Key)) {
							// A scene heads its rows as a component heads its fields: the same quiet band, no box.
							if (!selected) widget.Background = palette.Band();
							if (palette.IsPill()) widget.Radius = widget.Height * .5f;
						} else if (!selected && !node->ActionColor && widget.Id != m_HoverRow && widget.Id != m_FocusRow) {
							quietEye = m_Tree.ActionKey(index);
						}
					}
					// Hide only the glyph. The button keeps its layout, tooltip and keyboard target.
					// It also gives its room to the name; hovering or focusing the row brings both back.
					if (quietEye && widget.Id == quietEye) widget.Width = .01f;
					if (quietEye && widget.Parent == quietEye) widget.Options |= UI::Hidden;
				}
				auto& root = nodes.front();
				root.Options |= DropTarget;
				root.DragGroup = k_AssetDragGroup;
				if (m_DropRow) {
					root.Accent = palette.Accent & 0xffffff00u;
					for (auto& row : nodes) {
						if (row.Id != m_DropRow) continue;
						row.Background = (palette.Accent & 0xffffff00u) | 0x50;
						row.BorderColor = palette.Accent;
						row.BorderWidth = 1;
						break;
					}
				}
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (m_Host.Preview.Active()) {
					if (e.Type == EventType::Click && e.Id == k_Back) return m_Host.RunCommand("view.back");
					if (e.Type == EventType::Click && e.Id == k_PreviewRow) {
						m_Host.Context().SelectAsset(m_Host.Preview.Path);
						m_Host.FocusPanel("EditorView");
						return m_Host.RunCommand("view.frame");
					}
					return false;
				}
				if (e.Type == EventType::DragStart && e.Id >= m_Tree.RowKey(0) && e.Id < m_Tree.RowKey(m_Tree.VisibleCount())) {
					const auto* node = m_Tree.VisibleNode(e.Id - m_Tree.RowKey(0));
					// Activating the source here rebuilds the tree and cancels an in-progress drag.
					if (!node) return true;
					if (auto* scene = Owner(node->Key); scene && !Header(node->Key)) {
						const auto handle = Handle(*scene, node->Key);
						if (scene->IsValid(handle))
							m_Host.DraggedEntity = { e.Id, scene, handle, scene->GetEntityPersistentID(handle) };
					}
				}
				if ((e.Type == EventType::DragEnd || e.Type == EventType::DragCancel) && e.Id == m_Host.DraggedEntity.Source)
					m_Host.DraggedEntity = {};
				if (e.Id == k_TreeFirst && e.Type == EventType::Drop) {
					const Key row = DropRow(document, e.X, e.Y);
					const auto* node = row ? m_Tree.VisibleNode(row - m_Tree.RowKey(0)) : nullptr;
					const auto assets = m_Host.Context().GetDraggedAssets();
					bool added = false;
					for (const auto& asset : assets) {
						const auto file = Path::FromUtf8(asset);
						if (file.extension() == ".scene") {
							m_Host.RunCommand("scene.append " + Path::ToUtf8(file.stem()));
							added = true;
						}
					}
					if (added) return true;
					if (node && !ActivateRow(node->Key)) return true;
					const std::string key = node && !Header(node->Key) ? node->Key : std::string();
					Entity parent = Resolve(key);
					// A script dropped on an entity belongs to it. Everything else becomes a child.
					if (parent.IsValid() && AttachDroppedScripts(m_Host, parent.GetHandle())) return true;
					if (PlaceAssets(m_Host, parent.IsValid() ? parent.GetHandle() : entt::null) && parent.IsValid())
						m_Tree.Expand(key);
					return true;
				}
				if (e.Id == k_Back && e.Type == EventType::Click) return m_Host.RunCommand("prefab.close");
				if (e.Id == k_Add && e.Type == EventType::Click) {
					Rect bounds;
					if (document.GetBounds(k_Add, bounds)) m_Host.OpenContextMenu(CreateMenu({}), bounds.X, bounds.Y + bounds.Height);
					return true;
				}
				// The tree captures background clicks to clear selection, so they rarely reach the column.
				if (e.Type == EventType::ContextMenu && (e.Id == k_Column || e.Id == m_Tree.First() || e.Id == m_Tree.ScrollKey())) {
					m_Host.OpenContextMenu(CreateMenu({}), e.X, e.Y);
					return true;
				}
				if (m_Search.HandleEvent(document, e)) return true;
				return m_Tree.HandleEvent(document, e);
			}

			void HandleKeys(Document& document, const Kit::Keys& keys) override {
				if (m_Host.Preview.Active()) return;
				if (!m_Cut.empty() && keys.WasPressed(Kit::KeyCode::Escape)) ClearCut();
				m_Tree.HandleKeys(document, keys);
			}

			void Update(Document& document, float dt) override {
				EditorContext& context = m_Host.Context();
				const auto drag = document.GetDrag();
				if (m_Host.DraggedEntity.Source && m_Host.DraggedEntity.Source != drag.Source) {
					m_Host.DraggedEntity = {};
					m_Host.Invalidate();
				}
				if (m_Host.Preview.Active()) return;
				const Key hover = RowForControl(document, document.Hovered());
				const Key focus = RowForControl(document, document.Focused());
				if (hover != m_HoverRow || focus != m_FocusRow) {
					m_HoverRow = hover;
					m_FocusRow = focus;
					m_Host.Invalidate();
				}
				const Key row = drag.Target == k_TreeFirst ? DropRow(document, drag.X, drag.Y) : 0;
				if (row != m_DropRow) { m_DropRow = row; m_Host.Invalidate(); }
				// Preferences > Appearance > Row size scales rows, text and icons; 1.2 is the editor's default.
				if (const float scale = Preferences::Get().HierarchyRowScale / 1.2f; scale != m_RowScale) {
					m_RowScale = scale;
					m_Tree.RowHeight = std::round(24 * scale);
					m_Tree.FontSize = 14 * scale;
					m_Tree.IconSize = std::round(15 * scale);
					m_Tree.Indent = std::round(12 * scale);
					m_Changes.Invalidate();
					m_Poll = 0;
					m_Host.Invalidate();
				}
				if (Scene* scene = context.GetEditedScene()) {
					m_Poll -= dt;
					if (context.GetSceneRevision() != m_SeenScene || m_Poll <= 0) {
						m_Poll = .5f;
						Sync(*scene);
					}
					if (!m_Syncing && context.GetSelectionRevision() != m_SeenSelection) {
						m_SeenSelection = context.GetSelectionRevision();
						m_Syncing = true;
						SyncSelection(*scene, true);
						m_Syncing = false;
						m_Host.Invalidate();
					}
				}
				m_Tree.Update(document, dt);
			}

			void OnSceneLoaded() override {
				m_Host.DraggedEntity = {};
				m_DropRow = 0;
				m_PendingRename.clear();
				if (m_Host.Context().IsEditingPrefab()) {
					if (!m_InPrefab) m_SceneFilter = m_Search.Text;
					m_Search.SetText({});
					m_Tree.SetFilter({});
					m_InPrefab = true;
				} else if (m_InPrefab) {
					m_Search.SetText(m_SceneFilter);
					m_Tree.SetFilter(m_SceneFilter);
					m_InPrefab = false;
				}
				// A copy can have identical entity IDs and names but a different scene header.
				m_Changes.Invalidate();
				Sync(*m_Host.Context().GetEditedScene());
			}

			void Apply(const Kit::Palette& palette) override {
				m_Tree.Apply(palette);
				m_Tree.GuideColor = Kit::Fade(palette.MutedText, 0x50);
				m_Search.Apply(palette);
				m_Changes.Invalidate();
				m_Poll = 0;
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				if (m_Host.Preview.Active()) {
					parts.emplace_back("preview.back", k_Back);
					parts.emplace_back("preview.asset", k_PreviewRow);
					return;
				}
				parts.emplace_back("entities.search", m_Search.FieldKey());
				parts.emplace_back("entities.add", k_Add);
				if (m_Host.Context().IsEditingPrefab()) parts.emplace_back("prefab.back", k_Back);
				for (size_t row = 0; row < m_Tree.VisibleCount(); ++row)
					if (const Kit::TreeNode* node = m_Tree.VisibleNode(row)) {
						parts.emplace_back("row:" + node->Label, m_Tree.RowKey(row));
						if (!node->Action.Empty()) parts.emplace_back("eye:" + node->Label, m_Tree.ActionKey(row));
						if (!node->Children.empty()) parts.emplace_back("fold:" + node->Label, m_Tree.ArrowKey(row));
					}
			}

		private:
			Key RowForControl(const Document& document, Key id) const {
				Widget control;
				while (id >= k_TreeFirst && id < k_TreeFirst + Kit::TreeView::k_Range) {
					if (id >= m_Tree.RowKey(0) && id < m_Tree.RowKey(m_Tree.VisibleCount())) return id;
					if (!document.GetWidget(id, control)) break;
					id = control.Parent;
				}
				return 0;
			}

			static bool Header(std::string_view key) { return key == k_SceneKey || key.ends_with(":"); }

			std::string HeaderId(const Scene& scene) const {
				return m_Host.Context().MultipleScenes() ? scene.GetName() + ":" : std::string(k_SceneKey);
			}

			std::string RowId(const Scene& scene, EntityHandle entity) const {
				const auto id = EntityKey(scene, entity);
				return m_Host.Context().MultipleScenes() ? scene.GetName() + ":" + id : id;
			}

			Scene* Owner(const std::string& key) const {
				auto& context = m_Host.Context();
				const auto split = key.find(':');
				if (split == std::string::npos) return context.GetEditedScene();
				for (auto* scene : context.ProjectScenes())
					if (scene->GetName() == std::string_view(key).substr(0, split)) return scene;
				return nullptr;
			}

			EntityHandle Handle(Scene& scene, const std::string& key) const {
				const auto split = key.find(':');
				if (split == std::string::npos) return EntityFromKey(scene, key);
				if (std::string_view(key).substr(0, split) != scene.GetName()) return entt::null;
				return EntityFromKey(scene, key.substr(split + 1));
			}

			bool ActivateRow(const std::string& key) {
				auto* owner = Owner(key);
				if (!owner) return false;
				if (owner != m_Host.Context().GetEditedScene()) m_Host.RunCommand("scene.activate " + owner->GetName());
				return owner == m_Host.Context().GetEditedScene();
			}

			void SyncMultiple(Scene& active) {
				auto& context = m_Host.Context();
				const auto& palette = m_Host.Palette();
				const auto loaded = context.ProjectScenes();
				bool changed = m_SeenScene != context.GetSceneRevision() || !m_Multiple;
				m_SeenScene = context.GetSceneRevision();
				m_Multiple = true;
				for (auto* scene : loaded) {
					auto& rows = m_SceneRows[scene->GetName()];
					changed |= rows.Scan(scene->GetRegistry(), [&](auto e) { return !context.IsEditorOnly(*scene, e); },
						[&](auto e) { return scene->GetEntityPersistentID(e); }, [&](auto e) {
							const auto icon = ComponentIcons::ForHierarchy(*scene, e);
							return std::hash<std::string_view>{}(icon.Glyph) ^ size_t(icon.MissingPrefab);
						}, changed);
				}
				if (!changed) return;
				m_Syncing = true;
				m_Tree.Rebuild([&] {
					for (auto* scene : loaded) {
						auto& registry = scene->GetRegistry();
						const auto& rows = m_SceneRows.at(scene->GetName());
						auto& header = m_Tree.Add(HeaderId(*scene), scene->GetName(), {});
						header.Glyph = FileIcon(Path::FromUtf8(scene->GetName() + ".scene"), false, palette, header.IconColor, m_Tree.IconSize);
						header.Movable = !context.IsPlaying();
						header.Detail = scene == &active ? "Active" : std::to_string(rows.Order.size());
						if (scene->IsDirty() || (scene == &active && context.IsDirty())) header.Detail += " *";
						if (!rows.Order.empty()) header.Action = EyeIcon(rows.HiddenCount != 0);
						header.ActionColor = rows.HiddenCount && rows.HiddenCount < rows.Order.size() ? palette.Accent : palette.Text;
						header.ActionTip = rows.HiddenCount ? "Show all entities in Editor View" : "Hide all entities in Editor View";
						auto append = [&](auto& self, EntityHandle e, Kit::TreeNode& parent) -> void {
							auto& node = m_Tree.AddChild(parent, RowId(*scene, e));
							node.Label = EntityName(*scene, e);
							node.Tag = uint64_t(entt::to_integral(e));
							const auto icon = ComponentIcons::ForHierarchy(*scene, e);
							node.Glyph = EditorIcons::Get(icon.Glyph, m_Tree.IconSize, Kit::Icons::Cube);
							node.IconColor = icon.MissingPrefab ? palette.Error : ComponentIconTint(icon.Glyph, palette);
							node.Dimmed = registry.any_of<DisabledTag, InheritedDisabledTag>(e) || IsCut(*scene, e);
							node.Movable = !context.IsPlaying();
							const bool hidden = registry.all_of<EditorHiddenTag>(e);
							node.Action = EyeIcon(hidden);
							node.ActionTip = hidden ? "Show in Editor View" : "Hide in Editor View";
							node.ActionColor = hidden ? palette.Text : 0;
							if (const auto* h = registry.try_get<HierarchyComponent>(e))
								for (auto child : h->Children)
									if (registry.valid(child) && !context.IsEditorOnly(*scene, child)) self(self, child, node);
						};
						for (auto e : rows.Order) {
							const auto* h = registry.try_get<HierarchyComponent>(e);
							if (!h || !registry.valid(h->Parent)) append(append, e, header);
						}
					}
				});
				SyncSelection(active, m_SeenSelection != context.GetSelectionRevision());
				m_Syncing = false;
				m_Host.Invalidate();
			}

			void SyncSelection(Scene& scene, bool reveal) {
				auto& context = m_Host.Context();
				const auto primary = context.GetSelection();
				std::vector<std::string> keys;
				keys.reserve(context.GetSelectedEntities().size() + 1);
				for (auto entity : context.GetSelectedEntities())
					if (entity != primary && scene.IsValid(entity)) keys.push_back(RowId(scene, entity));
				const bool hasPrimary = primary != entt::null && scene.IsValid(primary);
				if (context.IsSceneSelected()) keys.push_back(HeaderId(scene));
				if (hasPrimary) keys.push_back(RowId(scene, primary));
				m_Tree.SelectKeys(keys);
				if (reveal && hasPrimary && m_Tree.Selected() == keys.back())
					m_Tree.Reveal(keys.back());
				m_SeenSelection = context.GetSelectionRevision();
			}

			void Sync(Scene& scene) {
				auto& registry = scene.GetRegistry();
				auto& context = m_Host.Context();
				if (context.MultipleScenes()) { SyncMultiple(scene); return; }
				if (m_Multiple) { m_SceneRows.clear(); m_Changes.Invalidate(); m_Multiple = false; }
				// Component edits can change a row without changing its name or position.
				const bool refreshIcons = m_SeenScene != context.GetSceneRevision();
				m_SeenScene = context.GetSceneRevision();
				const bool changed = m_Changes.Scan(registry, [&](auto e) { return !context.IsEditorOnly(e); },
					[&](auto e) { return scene.GetEntityPersistentID(e); }, [&](auto e) {
						const auto icon = ComponentIcons::ForHierarchy(scene, e);
						return std::hash<std::string_view>{}(icon.Glyph) ^ size_t(icon.MissingPrefab);
					}, refreshIcons);
				if (!changed) return;
				const auto& palette = m_Host.Palette();
				const auto prefab = context.PrefabRoot();
				auto update = [&](Kit::TreeNode& node, EntityHandle entity) {
					const auto* name = registry.try_get<NameComponent>(entity);
					if (name && !name->Name.empty()) node.Label = name->Name;
					else node.Label = "Entity";
					node.IconColor = 0;
					if (entity == prefab) {
						node.Glyph = FileIcon(Path::FromUtf8(context.EditPath()), false, palette, node.IconColor, m_Tree.IconSize);
					} else {
						const auto icon = ComponentIcons::ForHierarchy(scene, entity);
						node.Glyph = EditorIcons::Get(icon.Glyph, m_Tree.IconSize, Kit::Icons::Cube);
						node.IconColor = icon.MissingPrefab ? palette.Error : ComponentIconTint(icon.Glyph, palette);
					}
					node.Dimmed = registry.any_of<DisabledTag, InheritedDisabledTag>(entity) || IsCut(scene, entity);
					node.Tag = uint64_t(entt::to_integral(entity));
					node.Movable = entity != prefab;
					const bool hidden = registry.all_of<EditorHiddenTag>(entity);
					node.Action = EyeIcon(hidden);
					node.ActionColor = hidden ? palette.Text : 0;
					node.ActionTip = hidden ? "Show in Editor View" : "Hide in Editor View";
				};
				m_Syncing = true;
				if (m_Changes.Apply(registry, m_Tree, k_SceneKey,
					[&](auto e) { return !context.IsEditorOnly(e); }, [&](auto e) { return RowId(scene, e); }, update)) {
					m_Syncing = false;
					return;
				}

				m_Changes.Rebuild(registry, m_Tree, m_Changes.Order, [&]() -> Kit::TreeNode& {
					if (prefab != entt::null) {
						auto& root = m_Tree.Add(RowId(scene, prefab), {}, {});
						update(root, prefab);
						return root;
					}
					auto& root = m_Tree.Add(k_SceneKey, context.IsPlaying() ? scene.GetName() : context.GetPaths().SceneName, {});
					root.Glyph = FileIcon(Path::FromUtf8(context.GetPaths().ScenePath), false, palette, root.IconColor, m_Tree.IconSize);
					root.Movable = false;
					return root;
				}, [&](auto e) { return !context.IsEditorOnly(e); }, [&](auto e) { return scene.GetEntityPersistentID(e); }, update, prefab);
				SyncSelection(scene, m_SeenSelection != context.GetSelectionRevision());
				m_Syncing = false;
				m_Host.Invalidate();
			}

			Key DropRow(Document& document, float x, float y) const {
				Key keys[32];
				const size_t count = std::min(document.HitTestAll(x, y, keys), std::size(keys));
				for (size_t i = 0; i < count; ++i)
					if (keys[i] >= m_Tree.RowKey(0) && keys[i] < m_Tree.RowKey(m_Tree.VisibleCount())) return keys[i];
				return 0;
			}

			Entity Resolve(const std::string& key) {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || key.empty()) return Entity::Null;
				const EntityHandle handle = Handle(*scene, key);
				return handle == entt::null ? Entity::Null : scene->GetEntity(handle);
			}

			void Rename(const std::string& key, const std::string& label) {
				Entity entity = Resolve(key);
				// The scene row is renamed by renaming its file in the Project panel.
				if (!entity.IsValid()) { m_Changes.Invalidate(); return; }
				const std::string before = EntityName(*m_Host.Context().GetEditedScene(), entity.GetHandle());
				if (before == label) return;
				m_Host.Context().RecordStructure("Rename " + before + " to " + label, { entity.GetHandle() }, [&] {
					entity.GetOrAddComponent<NameComponent>().Name = label;
					return std::vector<EntityHandle>{ entity.GetHandle() };
				});
			}

			void Reparent(const std::string& key, const std::string& parentKey, int index) {
				if (Header(key)) {
					if (auto* scene = Owner(key); scene && !m_Host.Context().IsPlaying()) {
						SceneManager::MoveLoadedScene(scene->GetName(), size_t(index));
						m_Host.Context().NotifySceneChanged();
					}
					return;
				}
				if (!ActivateRow(key)) { m_Host.Context().NotifySceneChanged(); return; }
				auto* target = Owner(parentKey);
				if (target && target != m_Host.Context().GetEditedScene()) {
					auto* from = Owner(key);
					const auto primary = Handle(*from, key);
					const auto roots = m_Host.Context().IsSelected(primary) ? SelectedRoots() : std::vector<EntityHandle>{ primary };
					MoveTo(*target, roots, Handle(*target, parentKey), index);
					return;
				}
				Entity entity = Resolve(key);
				if (!entity.IsValid()) return;
				Entity parent = parentKey.empty() || Header(parentKey) ? Entity::Null : Resolve(parentKey);
				const Entity oldParent = entity.GetParent();
				const EntityHandle self = entity.GetHandle();
				auto& context = m_Host.Context();
				auto& scene = *context.GetEditedScene();
				if (context.IsSelected(self))
					if (const auto moved = SelectedRoots(); moved.size() > 1 && std::find(moved.begin(), moved.end(), self) != moved.end()) {
						ReparentSelection(scene, moved, self, parent, parentKey);
						return;
					}
				const auto orderRoots = [&] {
					const auto* root = m_Tree.Find(HeaderId(scene));
					if (!root) return;
					std::vector<EntityHandle> order;
					order.reserve(root->Children.size());
					for (const auto* child : root->Children) order.push_back(static_cast<EntityHandle>(child->Tag));
					ApplyHierarchyOrder(scene, order);
					scene.MarkHierarchyStructureDirty();
				};
				// The recorder stores the root order separately. No subtrees need to be rebuilt for this move.
				if (!parent.IsValid() && !oldParent.IsValid()) {
					context.RecordStructure("Reorder " + EntityName(scene, self), {}, [&] {
						orderRoots();
						return std::vector<EntityHandle>{};
					});
					return;
				}
				// Both parents' subtrees (or the entity itself at the top) before and after the move.
				const auto roots = [&] {
					std::vector<EntityHandle> list{ oldParent.IsValid() ? oldParent.GetHandle() : self, parent.IsValid() ? parent.GetHandle() : self };
					return list;
				};
				const std::string name = EntityName(*m_Host.Context().GetEditedScene(), self);
				m_Host.Context().RecordStructure(parent.IsValid() ? "Move " + name + " into " + EntityName(*m_Host.Context().GetEditedScene(), parent.GetHandle())
					: "Move " + name + " to the top", roots(), [&] {
					if (oldParent != parent) {
						if (const auto* error = HierarchyTransforms::Reparent(entity, parent)) {
							// TreeView has already moved the row. Restore it from the unchanged scene.
							m_Changes.Invalidate();
							m_Poll = 0;
							m_Host.ShowStatus(error, StatusTone::Warning);
							return roots();
						}
					}
					if (!parent.IsValid()) orderRoots();
					else if (entity.GetParent() == parent) {
						auto& children = parent.GetComponent<HierarchyComponent>().Children;
						std::erase(children, self);
						children.insert(children.begin() + std::min(size_t(index), children.size()), self);
						scene.MarkHierarchyStructureDirty();
					}
					return roots();
				});
			}

			// Every selected entity lands where the dragged row did, in the order the tree shows them.
			void ReparentSelection(Scene& scene, const std::vector<EntityHandle>& moved, EntityHandle dragged, Entity parent, const std::string& parentKey) {
				auto& context = m_Host.Context();
				const auto resync = [&](const char* why) {
					// TreeView has already moved the dragged row. Restore it from the scene.
					m_Changes.Invalidate();
					m_Poll = 0;
					m_Host.ShowStatus(why, StatusTone::Warning);
				};
				for (Entity up = parent; up.IsValid(); up = up.GetParent())
					if (std::find(moved.begin(), moved.end(), up.GetHandle()) != moved.end())
						return resync("A selection cannot move into itself");
				const auto* node = m_Tree.Find(parentKey.empty() ? HeaderId(scene) : parentKey);
				if (!node) return resync("Could not move the selection");
				// The first unselected row below the dragged one marks the place, also while a search hides siblings.
				EntityHandle before = entt::null;
				bool passed = false;
				for (const auto* child : node->Children) {
					const auto handle = static_cast<EntityHandle>(child->Tag);
					if (handle == dragged) passed = true;
					else if (passed && std::find(moved.begin(), moved.end(), handle) == moved.end()) { before = handle; break; }
				}
				std::vector<EntityHandle> affected{ parent.IsValid() ? parent.GetHandle() : entt::null };
				for (const auto handle : moved) {
					const Entity old = scene.GetEntity(handle).GetParent();
					affected.push_back(old.IsValid() ? old.GetHandle() : handle);
					if (!parent.IsValid()) affected.push_back(handle);
				}
				const auto place = [&](std::vector<EntityHandle>& order) {
					std::erase_if(order, [&](EntityHandle e) { return std::find(moved.begin(), moved.end(), e) != moved.end(); });
					std::vector<EntityHandle> placed;
					for (const auto handle : moved) {
						const Entity now = scene.GetEntity(handle).GetParent();
						if (now == parent || (!now.IsValid() && !parent.IsValid())) placed.push_back(handle);
					}
					order.insert(before == entt::null ? order.end() : std::find(order.begin(), order.end(), before), placed.begin(), placed.end());
				};
				const char* error = nullptr;
				const std::string count = std::to_string(moved.size()) + " Entities";
				context.RecordStructure(parent.IsValid() ? "Move " + count + " into " + EntityName(scene, parent.GetHandle()) : "Move " + count, affected, [&] {
					for (const auto handle : moved) {
						Entity entity = scene.GetEntity(handle);
						if (entity.GetParent() != parent)
							if (const auto* failed = HierarchyTransforms::Reparent(entity, parent)) error = failed;
					}
					if (parent.IsValid()) place(parent.GetComponent<HierarchyComponent>().Children);
					else if (const auto* root = m_Tree.Find(HeaderId(scene))) {
						std::vector<EntityHandle> order;
						for (const auto* child : root->Children) order.push_back(static_cast<EntityHandle>(child->Tag));
						place(order);
						ApplyHierarchyOrder(scene, order);
					}
					scene.MarkHierarchyStructureDirty();
					return affected;
				});
				m_Changes.Invalidate();
				m_Poll = 0;
				if (error) m_Host.ShowStatus(error, StatusTone::Warning);
			}

			void CreateEntity(const std::string& parentKey) {
				CreateWith(parentKey, "Create Empty Entity", [](Scene& scene) { return scene.CreateEmptyEntity(); });
			}

			// Runs make as one undo step, puts the new entity under the parent row (the scene row is the top) and
			// selects it, as the editor's FinishCreatedEditorEntity does.
			void CreateWith(const std::string& parentKey, const std::string& label, const std::function<Entity(Scene&)>& make) {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene) return;
				Entity parent = Header(parentKey) ? Entity::Null : Resolve(parentKey);
				if (!parent.IsValid() && m_Host.Context().IsEditingPrefab()) parent = scene->GetEntity(m_Host.Context().PrefabRoot());
				EntityHandle created = entt::null;
				m_Host.Context().RecordStructure(label, { parent.IsValid() ? parent.GetHandle() : entt::null }, [&] {
					Entity entity = make(*scene);
					if (!entity.IsValid()) return std::vector<EntityHandle>{};
					if (parent.IsValid()) entity.SetParent(parent);
					created = entity.GetHandle();
					return std::vector<EntityHandle>{ parent.IsValid() ? parent.GetHandle() : created };
				});
				if (created == entt::null) return;
				if (parent.IsValid()) m_Tree.Expand(RowId(*scene, parent.GetHandle()));
				m_Host.Context().Select(created);
			}

			static Entity Default3D(Scene& scene, const std::string& name) {
				Entity entity = scene.CreateEmptyEntity();
				entity.AddComponent<NameComponent>(name);
				entity.AddComponent<Transform3DComponent>();
				return entity;
			}

			// Keep the original creation paths and collect the active light presets in one additional submenu.
			std::vector<Kit::MenuItem> CreateMenu(const std::string& parentKey) {
				std::vector<Kit::MenuItem> items;
				using Make = std::function<Entity(Scene&)>;
				const auto entry = [this, parentKey](std::vector<Kit::MenuItem>& list, const std::string& text, Make make, std::string_view icon = {},
					std::string shortcut = {}) -> Kit::MenuItem& {
					Kit::MenuItem& item = list.emplace_back(text, [this, parentKey, text, make] { CreateWith(parentKey, "Create " + text, make); }, std::move(shortcut));
					if (!icon.empty()) item.Glyph = EditorIcons::Get(icon, 16, Kit::Icons::Cube);
					return item;
				};
				entry(items, "Create (Empty)", [](Scene& scene) { return scene.CreateEmptyEntity(); }, "plus", "Shift + C");
				const bool in2D = m_Host.Context().IsEditorView2D();
				entry(items, "Create (Entity)", [in2D](Scene& scene) { return in2D ? scene.CreateEntity("Entity") : Default3D(scene, "Entity"); }, "entity");
				// Package presets under a menu path, with their own submenus (the editor's renderPackagePresets).
				const auto presets = [&](auto& self, std::vector<Kit::MenuItem>& list, const std::string& path) -> void {
					bool any = false;
					std::vector<std::string> submenus;
					const std::string prefix = path.empty() ? "" : path + "/";
					for (const SceneManager::EntityPresetInfo& preset : SceneManager::GetEntityPresets()) {
						if (preset.MenuPath.empty() || !preset.IsModuleActive() || (preset.MenuPath != path && !preset.MenuPath.starts_with(prefix))) continue;
						if (preset.MenuPath != path) {
							const std::string_view rest = std::string_view(preset.MenuPath).substr(prefix.size());
							const std::string submenu(rest.substr(0, rest.find('/')));
							if (submenu.empty() || (path.empty() && (submenu == "2D Entity" || submenu == "3D Entity" || submenu == "UI"))) continue;
							if (std::find(submenus.begin(), submenus.end(), submenu) == submenus.end()) submenus.push_back(submenu);
							continue;
						}
						if (!any && !list.empty()) list.push_back(Kit::MenuItem::Sep());
						any = true;
						const auto create = preset.Create;
						entry(list, preset.Label, [create](Scene& scene) { return create(scene); }, "entity");
					}
					if (!any && !submenus.empty() && !list.empty()) list.push_back(Kit::MenuItem::Sep());
					for (const std::string& submenu : submenus) {
						Kit::MenuItem& sub = list.emplace_back(submenu);
						sub.Glyph = EditorIcons::Get("ui_package", 16, Kit::Icons::Prefab);
						self(self, sub.Items, prefix + submenu);
					}
				};
				items.push_back(Kit::MenuItem::Sep());
				if (EngineModules::IsActive(EngineModule::TwoD)) {
					Kit::MenuItem& twoD = items.emplace_back("2D Entity");
					twoD.Glyph = EditorIcons::Get("ui_entity_2d", 16, Kit::Icons::Rect);
					Kit::MenuItem& sprite = twoD.Add({ "Sprite" });
					sprite.Glyph = EditorIcons::Get("image", 16, Kit::Icons::Image);
					const auto spriteWith = [](const char* name, std::function<void(SpriteRendererComponent&)> setup) {
						return [name, setup](Scene& scene) {
							Entity entity = scene.CreateEntity(name);
							auto& renderer = entity.AddComponent<SpriteRendererComponent>();
							if (setup) setup(renderer);
							return entity;
						};
					};
					entry(sprite.Items, "Square", spriteWith("Square", {}));
					entry(sprite.Items, "Circle", spriteWith("Circle", [](SpriteRendererComponent& s) { s.TextureHandle = TextureManager::GetDefaultTexture(DefaultTexture::Circle); }));
					entry(sprite.Items, "9Sliced", spriteWith("9Sliced", [](SpriteRendererComponent& s) { s.TextureHandle = TextureManager::GetDefaultTexture(DefaultTexture::_9Sliced); }));
					entry(sprite.Items, "Pixel", spriteWith("Pixel", [](SpriteRendererComponent& s) { s.TextureHandle = TextureManager::GetDefaultTexture(DefaultTexture::Pixel); }));
					entry(sprite.Items, "Icon", spriteWith("Icon", [](SpriteRendererComponent& s) { s.TextureHandle = TextureManager::LoadTexture("icon.png"); }));
					Kit::MenuItem& physics = twoD.Add({ "Physics" });
					const auto body = [](const char* name, BodyType type) {
						return [name, type](Scene& scene) {
							Entity entity = scene.CreateEntity(name);
							entity.AddComponent<SpriteRendererComponent>();
							entity.AddComponent<Rigidbody2DComponent>().SetBodyType(type);
							entity.AddComponent<BoxCollider2DComponent>();
							return entity;
						};
					};
					entry(physics.Items, "Dynamic Body", body("Dynamic Body", BodyType::Dynamic));
					entry(physics.Items, "Kinematic Body", body("Kinematic Body", BodyType::Kinematic));
					entry(physics.Items, "Static Body", body("Static Body", BodyType::Static));
					entry(twoD.Items, "Particle System", [](Scene& scene) {
						Entity entity = scene.CreateEntity("Particle System");
						entity.AddComponent<ParticleSystem2DComponent>();
						return entity;
					});
					presets(presets, twoD.Items, "2D Entity");
				}
				const auto& all = SceneManager::GetEntityPresets();
				if (std::any_of(all.begin(), all.end(), [](const auto& p) { return p.IsModuleActive() && (p.MenuPath == "3D Entity" || p.MenuPath.starts_with("3D Entity/")); })) {
					Kit::MenuItem& threeD = items.emplace_back("3D Entity");
					threeD.Glyph = EditorIcons::Get("entity", 16, Kit::Icons::Cube);
					presets(presets, threeD.Items, "3D Entity");
				}
				Kit::MenuItem& ui = items.emplace_back("UI");
				ui.Glyph = EditorIcons::Get("ui_layout", 16, Kit::Icons::Layout);
				const auto named = [](Entity (*create)(Scene&), const char* name) {
					return [create, name](Scene& scene) {
						Entity entity = create(scene);
						if (entity.IsValid() && !entity.HasComponent<NameComponent>()) entity.AddComponent<NameComponent>(name);
						return entity;
					};
				};
				entry(ui.Items, "Panel", named(&EntityHelper::CreateUIPanel, "Panel"));
				entry(ui.Items, "Image", named(&EntityHelper::CreateImageEntity, "Image"));
				entry(ui.Items, "Text", [](Scene& scene) {
					// RectTransform2D, not Transform2D: CreateWith avoids the conflicting default transform.
					Entity entity = EntityHelper::CreateWith<RectTransform2DComponent, TextRendererComponent>(scene);
					entity.GetComponent<RectTransform2DComponent>().SizeDelta = Vec2{ 100.0f, 100.0f };
					auto& text = entity.GetComponent<TextRendererComponent>();
					text.HAlign = TextAlignment::Center;
					text.FontSize = 32.0f;
					if (!entity.HasComponent<NameComponent>()) entity.AddComponent<NameComponent>("Text");
					return entity;
				});
				ui.Items.push_back(Kit::MenuItem::Sep());
				entry(ui.Items, "Button", named(&EntityHelper::CreateUIButton, "Button"));
				entry(ui.Items, "Slider", named(&EntityHelper::CreateUISlider, "Slider"));
				entry(ui.Items, "Progress Bar", named(&EntityHelper::CreateUIProgressBar, "Progress Bar"));
				entry(ui.Items, "Circular Slider", named(&EntityHelper::CreateUICircularSlider, "Circular Slider"));
				entry(ui.Items, "Scrollbar", named(&EntityHelper::CreateUIScrollbar, "Scrollbar"));
				entry(ui.Items, "Scroll View", named(&EntityHelper::CreateUIScrollRect, "Scroll View"));
				entry(ui.Items, "Input Field", named(&EntityHelper::CreateUIInputField, "Input Field"));
				entry(ui.Items, "Dropdown", named(&EntityHelper::CreateUIDropdown, "Dropdown"));
				entry(ui.Items, "Toggle", named(&EntityHelper::CreateUIToggle, "Toggle"));
				ui.Items.push_back(Kit::MenuItem::Sep());
				entry(ui.Items, "Horizontal Layout", named(&EntityHelper::CreateUIHorizontalLayout, "Horizontal Layout"));
				entry(ui.Items, "Vertical Layout", named(&EntityHelper::CreateUIVerticalLayout, "Vertical Layout"));
				entry(ui.Items, "Grid Layout", named(&EntityHelper::CreateUIGridLayout, "Grid Layout"));
				presets(presets, ui.Items, "UI");
				presets(presets, items, "");
				items.push_back(Kit::MenuItem::Sep());
				entry(items, "Camera", [in2D](Scene& scene) {
					Entity entity = in2D ? scene.CreateEntity("Camera") : Default3D(scene, "Camera");
					if (in2D) entity.AddComponent<Camera2DComponent>();
					else entity.AddComponent<Camera3DComponent>();
					return entity;
				}, "ui_camera");
				Kit::MenuItem light("Light");
				light.Glyph = EditorIcons::Get("ui_light_point", 16);
				for (const auto& preset : all) {
					if (!preset.IsModuleActive() || preset.MenuPath != "3D Entity") continue;
					if (preset.Label != "Directional Light" && preset.Label != "Point Light" && preset.Label != "Spot Light") continue;
					entry(light.Items, preset.Label, preset.Create, ComponentIcons::Resolve({}, preset.Label));
				}
				if (EngineModules::IsActive(EngineModule::TwoD)) {
					if (!light.Items.empty()) light.Items.push_back(Kit::MenuItem::Sep());
					const auto first2D = light.Items.size();
					for (const auto& preset : all) {
						// Funke.Lighting2D releases use both names for the package's preset group.
						if (!preset.IsModuleActive() || (preset.MenuPath != "2D Entity/Light" && preset.MenuPath != "2D Entity/Lighting")) continue;
						const auto icon = preset.Label == "Ambient Light 2D" ? "ui_light_sun"
							: preset.Label == "Shadow Occluder 2D" ? "ui_collider_box_2d" : "ui_light_point";
						entry(light.Items, preset.Label, preset.Create, icon);
					}
					if (first2D == light.Items.size()) {
						auto& packages = light.Add({ "Get 2D Lights...", [this] { m_Host.RunCommand("window.packages Funke.Lighting2D"); } });
						packages.Glyph = EditorIcons::Get("ui_package", 16, Kit::Icons::Prefab);
						packages.Tooltip = "Open Package Manager to install Funke.Lighting2D";
					}
				}
				if (!light.Items.empty()) items.push_back(std::move(light));
				entry(items, "Audio Source", [](Scene& scene) {
					Entity entity = scene.CreateEntity("Audio Source");
					entity.AddComponent<AudioSourceComponent>();
					return entity;
				}, "ui_audio");
				return items;
			}

			// The selected entities without the ones below another selected entity, in hierarchy order.
			std::vector<EntityHandle> SelectedRoots() {
				Scene* scene = m_Host.Context().GetEditedScene();
				std::vector<EntityHandle> selected;
				if (!scene) return selected;
				for (auto handle : m_Host.Context().GetSelectedEntities())
					if (scene->IsValid(handle)) selected.push_back(handle);
				std::vector<EntityHandle> roots;
				for (const EntityHandle entity : selected) {
					bool nested = false;
					for (Entity parent = scene->GetEntity(entity).GetParent(); parent.IsValid() && !nested; parent = parent.GetParent())
						nested = std::find(selected.begin(), selected.end(), parent.GetHandle()) != selected.end();
					if (!nested) roots.push_back(entity);
				}
				if (roots.size() < 2) return roots;
				// Read the order from the scene. After a drop the tree already shows the dragged row elsewhere.
				auto& registry = scene->GetRegistry();
				std::vector<EntityHandle> sorted, open;
				for (const auto [entity] : registry.storage<entt::entity>().each()) {
					const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
					if (!hierarchy || !registry.valid(hierarchy->Parent)) open.push_back(entity);
				}
				// Roots are stored last to first, so the first one is on top of the stack.
				while (!open.empty()) {
					const EntityHandle entity = open.back();
					open.pop_back();
					if (std::find(roots.begin(), roots.end(), entity) != roots.end()) { sorted.push_back(entity); continue; }
					if (const auto* hierarchy = registry.try_get<HierarchyComponent>(entity))
						open.insert(open.end(), hierarchy->Children.rbegin(), hierarchy->Children.rend());
				}
				return sorted.size() == roots.size() ? sorted : roots;
			}

			Kit::Icon EyeIcon(bool hidden) const {
				return EditorIcons::Get(hidden ? "eye_closed" : "eye_open", m_Tree.IconSize - 2,
					hidden ? Kit::Icons::EyeClosed : Kit::Icons::Eye);
			}

			void ToggleHidden(const std::string& key) {
				if (!ActivateRow(key)) return;
				auto& context = m_Host.Context();
				auto* scene = context.GetEditedScene();
				if (!scene) return;
				if (Header(key)) {
					// Include folded and filtered entities. Visit each once, without traversing child lists.
					auto& registry = scene->GetRegistry();
					const bool hide = (context.MultipleScenes() ? m_SceneRows[scene->GetName()] : m_Changes).HiddenCount == 0;
					for (const auto id : registry.view<EntityHandle>()) {
						if (context.IsEditorOnly(id)) continue;
						if (hide) registry.emplace_or_replace<EditorHiddenTag>(id);
						else registry.remove<EditorHiddenTag>(id);
					}
				} else {
					Entity entity = Resolve(key);
					if (!entity.IsValid()) return;
					SetHidden(*scene, entity.GetHandle(), !entity.HasComponent<EditorHiddenTag>());
				}
				context.NotifySceneChanged();
			}

			static void SetHidden(Scene& scene, EntityHandle handle, bool hidden) {
				auto& registry = scene.GetRegistry();
				if (!registry.valid(handle)) return;
				if (hidden) registry.emplace_or_replace<EditorHiddenTag>(handle);
				else registry.remove<EditorHiddenTag>(handle);
				if (const auto* hierarchy = registry.try_get<HierarchyComponent>(handle)) {
					const auto children = hierarchy->Children;
					for (const EntityHandle child : children) SetHidden(scene, child, hidden);
				}
			}

			// The Delete key and menu ask first while Preferences > Behavior asks to confirm; the entity.delete hook does not.
			void ConfirmDelete() {
				Scene* scene = m_Host.Context().GetEditedScene();
				const std::vector<EntityHandle> roots = scene ? SelectedRoots() : std::vector<EntityHandle>{};
				if (roots.empty() || !MayDelete(roots)) return;
				if (!Preferences::Get().ConfirmOnDeleteEntity) { DeleteSelected(); return; }
				const std::string what = roots.size() == 1 ? EntityName(*scene, roots[0]) : std::to_string(roots.size()) + " entities";
				m_Host.Confirm("Delete " + what, "Delete " + what + " and its children? Undo brings it back.", "Delete", [this] { DeleteSelected(); });
			}

			bool MayDelete(const std::vector<EntityHandle>& roots) {
				if (std::find(roots.begin(), roots.end(), m_Host.Context().PrefabRoot()) == roots.end()) return true;
				m_Host.ShowStatus("The prefab root cannot be removed.", StatusTone::Warning);
				return false;
			}

			void DeleteSelected() {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene) return;
				const std::vector<EntityHandle> roots = SelectedRoots();
				const size_t count = roots.size();
				if (!count || !MayDelete(roots)) return;
				const std::string label = count == 1 ? "Delete " + EntityName(*scene, roots[0]) : "Delete " + std::to_string(count) + " Entities";
				m_Host.Context().RecordStructure(label, roots, [&] {
					for (const EntityHandle handle : roots) if (scene->IsValid(handle)) scene->DestroyEntity(handle);
					return std::vector<EntityHandle>{};
				});
				m_Host.Context().Select(entt::null);
				m_Host.ShowStatus(count == 1 ? "Deleted 1 entity" : "Deleted " + std::to_string(count) + " entities");
			}

			// As the editor duplicates: each selected subtree through the clipboard form, next to its source.
			void Duplicate() {
				Scene* scene = m_Host.Context().GetEditedScene();
				const std::vector<EntityHandle> roots = SelectedRoots();
				if (!scene || roots.empty()) return;
				std::vector<Json::Value> copies;
				for (const EntityHandle entity : roots) copies.push_back(SceneSerializer::SerializeEntityForClipboard(*scene, entity));
				std::vector<EntityHandle> parents;
				for (const EntityHandle entity : roots) {
					const Entity parent = scene->GetEntity(entity).GetParent();
					parents.push_back(parent.IsValid() ? parent.GetHandle() : entt::null);
				}
				Paste(copies, parents, roots, roots.size() == 1 ? "Duplicate " + EntityName(*scene, roots[0]) : "Duplicate " + std::to_string(roots.size()) + " Entities");
			}

			void PasteSelection() {
				const auto& context = m_Host.Context();
				PasteUnder(context.IsSceneSelected() ? entt::null : context.GetSelection());
			}

			void PasteUnder(EntityHandle parent) {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene) return;
				// The rows just cut are usually still selected. Pasting into them would delete the copies too.
				for (EntityHandle up = parent; up != entt::null && scene->IsValid(up);) {
					const Entity above = scene->GetEntity(up).GetParent();
					const bool cut = IsCut(*scene, up);
					up = above.IsValid() ? above.GetHandle() : EntityHandle(entt::null);
					if (cut) parent = up;
				}
				std::vector<EntityHandle> cut;
				for (const auto& row : m_Cut) if (IsCut(*scene, row.Entity)) cut.push_back(row.Entity);
				Paste(m_Clipboard, std::vector<EntityHandle>(m_Clipboard.size(), parent), {}, cut.empty() ? "Paste" : "Cut & Paste", cut);
				if (!cut.empty()) ClearCut();
			}

			// Copies of serialized entities under the given parents (one per copy; missing ones go to the top), each
			// below its source when sources are given. The replaced entities go in the same undo step.
			void Paste(const std::vector<Json::Value>& copies, const std::vector<EntityHandle>& parents, const std::vector<EntityHandle>& sources,
				const std::string& label, const std::vector<EntityHandle>& replaced = {}) {
				Scene* scene = m_Host.Context().GetEditedScene();
				if (!scene || copies.empty()) return;
				std::vector<EntityHandle> created;
				std::vector<EntityHandle> before = parents;
				before.insert(before.end(), replaced.begin(), replaced.end());
				m_Host.Context().RecordStructure(label, before, [&] {
					std::vector<EntityHandle> after = parents;
					for (size_t i = 0; i < copies.size(); ++i) {
						if (!copies[i].IsObject()) continue;
						const EntityHandle clone = SceneSerializer::DeserializeEntityFromValue(*scene, copies[i]);
						if (clone == entt::null) continue;
						if (i < parents.size() && parents[i] != entt::null && scene->IsValid(parents[i])) {
							scene->GetEntity(clone).SetParent(scene->GetEntity(parents[i]));
							auto& children = scene->GetEntity(parents[i]).GetComponent<HierarchyComponent>().Children;
							if (const auto source = i < sources.size() ? std::find(children.begin(), children.end(), sources[i]) : children.end(); source != children.end()) {
								const EntityHandle above = *source;
								std::erase(children, clone);
								children.insert(std::find(children.begin(), children.end(), above) + 1, clone);
								scene->MarkHierarchyStructureDirty();
							}
						} else {
							if (m_Host.Context().IsEditingPrefab())
								scene->GetEntity(clone).SetParent(scene->GetEntity(m_Host.Context().PrefabRoot()));
							after.push_back(clone);
						}
						created.push_back(clone);
					}
					// Free the old names first, so a moved entity keeps its own.
					if (!created.empty()) for (const EntityHandle old : replaced) if (scene->IsValid(old)) scene->DestroyEntity(old);
					for (const EntityHandle clone : created) EditorNames::EnsureEditorUniqueEntityNames(*scene, { clone });
					return after;
				});
				if (created.empty()) { m_Host.ShowStatus("Nothing could be pasted", StatusTone::Warning); return; }
				m_Host.Context().SetSelection(created);
				m_Host.ShowStatus(label);
			}

			std::vector<EntityHandle> SelectedInstances() const {
				auto& context = m_Host.Context();
				Scene* scene = context.GetEditedScene();
				std::vector<EntityHandle> roots;
				if (!scene) return roots;
				for (const auto entity : context.GetSelectedEntities()) {
					if (!scene->IsValid(entity) || !scene->HasComponent<PrefabInstanceComponent>(entity)) continue;
					auto root = SceneSerializer::GetPrefabInstanceRoot(*scene, entity);
					if (root == entt::null) root = entity;
					if (root != context.PrefabRoot() && std::find(roots.begin(), roots.end(), root) == roots.end())
						roots.push_back(root);
				}
				return roots;
			}

			void UnpackSelected() {
				const auto roots = SelectedInstances();
				if (roots.empty()) return;
				auto& context = m_Host.Context();
				context.RecordStructure("Unpack Prefab", roots, [&] {
					for (const auto root : roots) EditorSceneEdit::UnpackPrefabInstance(*context.GetEditedScene(), root);
					return roots;
				});
			}

			// Writes the entity and its children to Assets/Prefabs/<name>.prefab; the scene keeps them as they are.
			void SavePrefab(const std::string& key) {
				Scene* scene = m_Host.Context().GetEditedScene();
				Entity entity = Resolve(key);
				if (!scene || !entity.IsValid()) return;
				std::string name = EntityName(*scene, entity.GetHandle());
				std::replace_if(name.begin(), name.end(), [](char c) { return std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos; }, '_');
				const std::filesystem::path folder = Path::FromUtf8(m_Host.Context().GetPaths().Assets) / "Prefabs";
				std::error_code error;
				std::filesystem::create_directories(folder, error);
				std::filesystem::path file = folder / Path::FromUtf8(name + ".prefab");
				for (int i = 2; std::filesystem::exists(file, error) || std::filesystem::exists(std::filesystem::path(file).concat(".meta"), error); ++i)
					file = folder / Path::FromUtf8(name + " " + std::to_string(i) + ".prefab");
				if (!SceneSerializer::SaveEntityToFile(*scene, entity.GetHandle(), Path::ToUtf8(file))) {
					m_Host.ShowStatus("Could not write " + Path::ToUtf8(file), StatusTone::Error);
					return;
				}
				const auto path = Path::ToUtf8(file);
				AssetRegistry::ImportAssetPathIncremental(path);
				m_Host.RunCommand("project.refresh");
				try {
					m_Host.Context().AssetHistory().RecordCreated({ path }, "Save as Prefab");
					m_Host.Context().AssetEditRecorded();
					m_Host.ShowStatus("Saved prefab " + path);
				} catch (const std::exception& e) {
					m_Host.ShowStatus("Saved prefab without undo: " + std::string(e.what()), StatusTone::Warning);
				}
			}

			void Copy() {
				Scene* scene = m_Host.Context().GetEditedScene();
				const std::vector<EntityHandle> roots = SelectedRoots();
				if (!scene || roots.empty()) return;
				ClearCut();
				m_Clipboard.clear();
				for (const EntityHandle entity : roots) m_Clipboard.push_back(SceneSerializer::SerializeEntityForClipboard(*scene, entity));
				m_Host.ShowStatus(roots.size() == 1 ? "Copied " + EntityName(*scene, roots[0]) : "Copied " + std::to_string(roots.size()) + " entities");
			}

			// The editor's row menu: its create entries (children of the row), then Delete, Cut, Duplicate, Rename;
			// the shell adds Copy, Paste, Frame, Save as Prefab and the Editor View eye after them.
			void OpenMenu(const std::string& key, float x, float y) {
				if (!ActivateRow(key)) return;
				if (Header(key)) {
					const auto name = m_Host.Context().EditName();
					auto items = CreateMenu(key);
					items.push_back(Kit::MenuItem::Sep());
					items.emplace_back("Save Scene", [this] { m_Host.RunCommand("scene.save"); });
					if (!m_Clipboard.empty()) items.emplace_back("Paste", [this] { PasteUnder(entt::null); });
					if (m_Host.Context().MultipleScenes()) {
						items.emplace_back("Move Scene Up", [this, name] { m_Host.RunCommand("scene.up " + name); });
						items.emplace_back("Move Scene Down", [this, name] { m_Host.RunCommand("scene.down " + name); });
						items.emplace_back("Remove Scene", [this, name] { m_Host.RunCommand("scene.remove " + name); });
					}
					m_Host.OpenContextMenu(std::move(items), x, y);
					return;
				}
				if (!m_Tree.IsSelected(key)) m_Tree.Select(key);
				std::vector<Kit::MenuItem> items = CreateMenu(key);
				items.push_back(Kit::MenuItem::Sep());
				const auto root = m_Host.Context().PrefabRoot();
				const bool canRemove = root == entt::null || !m_Host.Context().IsSelected(root);
				auto& remove = items.emplace_back("Delete", [this] { ConfirmDelete(); }, "Delete");
				remove.Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				remove.Enabled = canRemove;
				items.emplace_back("Cut", [this] { Cut(); }, "Ctrl+X").Enabled = canRemove;
				items.emplace_back("Duplicate", [this] { Duplicate(); }, "Ctrl+D").Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				items.emplace_back("Rename", [this, key] { m_Tree.BeginRename(key); }, "F2").Glyph = EditorIcons::Get("pen", 16, Kit::Icons::Pen);
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Copy", [this] { Copy(); }, "Ctrl+C").Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				Kit::MenuItem& paste = items.emplace_back("Paste", [this] { PasteSelection(); }, "Ctrl+V");
				paste.Glyph = EditorIcons::Get("ui_paste", 16, Kit::Icons::Copy);
				paste.Enabled = !m_Clipboard.empty();
				if (m_Host.Context().MultipleScenes() && !m_Host.Context().IsPlaying()) {
					auto& move = items.emplace_back("Move to Scene");
					for (auto* target : m_Host.Context().ProjectScenes())
						if (target != m_Host.Context().GetEditedScene())
							move.Add({ target->GetName(), [this, name = target->GetName()] { RunCommand("entity.move " + name); } });
				}
				items.emplace_back("Frame in Editor View", [this] { m_Host.RunCommand("view.frame"); }, "F").Glyph = EditorIcons::Get("zoom_in", 16, Kit::Icons::Target);
				if (!SelectedInstances().empty())
					items.emplace_back("Unpack Prefab", [this] { UnpackSelected(); }, "Shift+U").Glyph = EditorIcons::Get("prefab", 16, Kit::Icons::Prefab);
				items.emplace_back("Save as Prefab", [this, key] { SavePrefab(key); }).Glyph = EditorIcons::Get("prefab", 16, Kit::Icons::Prefab);
				const Entity entity = Resolve(key);
				const bool hidden = entity.IsValid() && entity.HasComponent<EditorHiddenTag>();
				items.emplace_back(hidden ? "Show in Editor View" : "Hide in Editor View", [this, key] { ToggleHidden(key); })
					.Glyph = EditorIcons::Get(hidden ? "eye_open" : "eye_closed", 16, Kit::Icons::Eye);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void MoveTo(Scene& target, const std::vector<EntityHandle>& roots, EntityHandle parent = entt::null, int index = -1) {
				auto& context = m_Host.Context();
				const auto name = target.GetName();
				if (context.MoveEntities(*context.GetEditedScene(), target, roots, parent, index))
					m_Host.ShowStatus("Moved selection to " + name);
				else {
					context.NotifySceneChanged();
					m_Host.ShowStatus("Could not move the selection to " + name, StatusTone::Warning);
				}
			}

			// The entities stay, dimmed, until they are pasted. Copy and Escape drop the mark.
			void Cut() {
				Scene* scene = m_Host.Context().GetEditedScene();
				const std::vector<EntityHandle> roots = SelectedRoots();
				if (!scene || roots.empty() || !MayDelete(roots)) return;
				Copy();
				m_CutScene = scene->GetName();
				for (const EntityHandle entity : roots) m_Cut.push_back({ entity, scene->GetEntityPersistentID(entity) });
				RefreshRows();
				m_Host.ShowStatus(roots.size() == 1 ? "Cut " + EntityName(*scene, roots[0]) : "Cut " + std::to_string(roots.size()) + " entities");
			}

			// Checks the ID as well, because undo and scene loads reuse handles.
			bool IsCut(const Scene& scene, EntityHandle entity) const {
				return !m_Cut.empty() && scene.GetName() == m_CutScene && std::any_of(m_Cut.begin(), m_Cut.end(), [&](const CutRow& row) {
					return row.Entity == entity && scene.IsValid(entity) && scene.GetEntityPersistentID(entity) == row.Id;
				});
			}

			void ClearCut() {
				if (m_Cut.empty()) return;
				m_Cut.clear();
				RefreshRows();
			}

			void RefreshRows() {
				m_Changes.Invalidate();
				for (auto& [name, rows] : m_SceneRows) rows.Invalidate();
				m_Poll = 0;
				m_Host.Invalidate();
			}

		public:
			bool RunCommand(std::string_view command) override {
				const std::string selected = m_Tree.Selected();
				if (command == "entity.create") CreateEntity({});
				else if (command == "entity.rename") { if (!selected.empty()) m_Tree.BeginRename(selected); }
				else if (command == "entity.duplicate") Duplicate();
				else if (command == "entity.delete") DeleteSelected();
				else if (command == "entity.confirmdelete") ConfirmDelete();
				else if (command == "entity.copy") Copy();
				else if (command.starts_with("entity.move ")) {
					for (auto* target : m_Host.Context().ProjectScenes()) if (target->GetName() == command.substr(12)) {
						MoveTo(*target, SelectedRoots());
						return true;
					}
					return false;
				}
				else if (command == "entity.cut") Cut();
				else if (command == "entity.paste") PasteSelection();
				else if (command == "entity.unpack") UnpackSelected();
				else if (command == "entity.prefab") { if (!selected.empty()) SavePrefab(selected); }
				else if (command.starts_with("entity.hide ")) {
					Scene* scene = m_Host.Context().GetEditedScene();
					for (const EntityHandle entity : scene->GetRegistry().view<EntityHandle>())
						if (!m_Host.Context().IsEditorOnly(entity) && EntityName(*scene, entity) == command.substr(12)) ToggleHidden(RowId(*scene, entity));
				}
				else if (command.starts_with("entity.create ")) {
					// "entity.create Point Light": any entry of the create menu or its submenus, by its text.
					const auto run = [&](auto& self, std::vector<Kit::MenuItem>& items) -> bool {
						for (Kit::MenuItem& item : items) {
							if (item.Text == command.substr(14) && item.Invoked) { item.Invoked(); return true; }
							if (self(self, item.Items)) return true;
						}
						return false;
					};
					std::vector<Kit::MenuItem> menu = CreateMenu(std::string(k_SceneKey));
					run(run, menu);
				}
				else if (command == "entity.menu") {
					// Opens the row menu of the selection, or the create menu, at the panel's top left (test hook).
					Rect bounds;
					m_Host.Context().GetDocument()->GetBounds(k_Column, bounds);
					if (!selected.empty() && !Header(selected)) OpenMenu(selected, bounds.X + 60, bounds.Y + 120);
					else m_Host.OpenContextMenu(CreateMenu({}), bounds.X + 60, bounds.Y + 200);
				}
				else return false;
				return true;
			}
			void AfterRebuild() override {
				if (m_PendingRename.empty() || !m_Tree.Find(m_PendingRename)) return;
				m_Tree.BeginRename(m_PendingRename);
				m_PendingRename.clear();
			}

		private:
			Kit::TreeView m_Tree;
			Kit::SearchField m_Search;
			std::string m_PendingRename, m_SceneFilter;
			bool m_InPrefab = false;
			std::vector<Json::Value> m_Clipboard;
			struct CutRow { EntityHandle Entity; uint64_t Id; };
			std::vector<CutRow> m_Cut;
			std::string m_CutScene;
			HierarchyChanges m_Changes;
			std::map<std::string, HierarchyChanges> m_SceneRows;
			bool m_Multiple = false;
			uint64_t m_SeenScene = ~0ull, m_SeenSelection = ~0ull;
			Key m_DropRow = 0, m_HoverRow = 0, m_FocusRow = 0;
			float m_Poll = 0, m_RowScale = 0;
			bool m_Syncing = false;
		};
	}

	std::unique_ptr<Panel> CreateHierarchyPanel(ShellHost& host) { return std::make_unique<HierarchyPanel>(host); }
}
