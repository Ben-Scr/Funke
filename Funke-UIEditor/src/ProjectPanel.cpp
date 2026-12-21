// Project panel: the project's Assets folder as a folder tree and a tile grid (breadcrumbs, search and zoom come with
// the kit's AssetGrid). It rescans when the shown folder changes on disk; a double-clicked scene opens in the editor.
#include "Graphics/SpriteUVResolver.hpp"
#include "Panels.hpp"
#include "AssetPlacement.hpp"
#include "Preferences.hpp"
#include "PrefabDrop.hpp"

#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Core/FileDrop.hpp"
#include "Core/Platform.hpp"
#include "Core/Window.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Graphics/CustomShader.hpp"
#include "Graphics/GltfImporter.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Gui/AssetPreview3DCache.hpp"
#include "Gui/PrefabThumbnailCache.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/ProjectTooling.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#ifdef GetObject
#undef GetObject
#endif
#include "Serialization/SceneSerializerShared.hpp"
#include "Serialization/SceneSerializerStorage.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <regex>
#include <system_error>
#include <unordered_set>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#endif

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;
		namespace fs = std::filesystem;
		namespace Scripts = EditorScriptDiscovery;
		using Item = Kit::MenuItem;

		constexpr Key k_Column = k_ProjectFirst, k_Fold = k_ProjectFirst + 1;

		bool IsHidden(const fs::path& path) {
			const std::string name = Path::ToUtf8(path.filename());
			if (name.empty() || name[0] == '.') return true;
			const std::string extension = Path::ToUtf8(path.extension());
			return extension == ".corrupt" || AssetRegistry::IsMetaFilePath(name);
		}

		bool IsPicture(std::string_view extension) {
			return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga" || extension == ".bmp";
		}

		// To the Recycle Bin where the platform has one, so a deleted asset can be brought back; elsewhere removed.
		bool MoveToTrash(const fs::path& path, std::string& error) {
#ifdef _WIN32
			std::wstring from = path.wstring();
			from.push_back(L'\0');
			from.push_back(L'\0');
			SHFILEOPSTRUCTW operation{};
			operation.wFunc = FO_DELETE;
			operation.pFrom = from.c_str();
			operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;
			const int result = SHFileOperationW(&operation);
			if (result != 0 || operation.fAnyOperationsAborted) { error = "the Recycle Bin refused it (code " + std::to_string(result) + ")"; return false; }
			return true;
#else
			std::error_code code;
			fs::remove_all(path, code);
			if (code) error = code.message();
			return !code;
#endif
		}

		class ProjectPanel final : public Panel {
		public:
			explicit ProjectPanel(ShellHost& host) : Panel(host), m_Grid(k_AssetsFirst) {
				m_Grid.DragGroup = k_AssetDragGroup;
				m_Grid.Changed = [this] { m_Host.Invalidate(); };
				m_Grid.PathChanged = [this](const std::string& path) { m_Host.Context().SelectAsset({}); ShowFolder(path); };
				m_Grid.SelectionChanged = [this] {
					// Drags and reference reveals must leave the Inspector's drop target intact.
					if (m_Restoring || m_Grid.DraggedItem() >= 0) return;
					const auto& selected = m_Grid.Selection();
					if (selected.empty()) m_Host.Context().SelectAsset({});
					else if (size_t(selected.back()) < m_Grid.Items.size())
						m_Host.Context().SelectAsset(Path::ToUtf8(ToDisk(m_Grid.Items[size_t(selected.back())].Path)), selected.size());
				};
				m_Grid.ItemActivated = [this](int item) { Activate(item); };
				m_Grid.ItemContextMenu = [this](int item, float x, float y) { OpenMenu(item, x, y); };
				// Keep stable paths for folder moves. Reference fields take just the file under the pointer.
				m_Grid.DragStarted = [this](int item) {
					m_DragPaths.clear();
					std::vector<std::string> files;
					for (int index : m_Grid.Selection()) {
						if (size_t(index) >= m_Grid.Items.size() || m_Slices.contains(index) || m_Slices.contains(item)) continue;
						const auto& selected = m_Grid.Items[size_t(index)];
						m_DragPaths.push_back(selected.Path);
						if (!selected.Folder) files.push_back(Path::ToUtf8(ToDisk(selected.Path)));
					}
					const auto& source = m_Grid.Items[size_t(item)];
					if (m_Slices.contains(item)) files.push_back(Path::ToUtf8(ToDisk(source.Path)));
					m_Host.Context().SetDraggedAsset(source.Folder ? std::string() : Path::ToUtf8(ToDisk(source.Path)), std::move(files),
						m_Slices.contains(item) ? m_Slices.at(item).Name : std::string{});
				};
				m_Grid.DragEnded = [this](int, bool) {
					m_Host.Context().SetDraggedAsset({});
					m_DragPaths.clear();
				};
				// The editor's Project panel: search across the top, breadcrumbs with zoom and refresh below it, 80 px tiles
				// with one-line names. Measured at 125 %.
				m_Grid.EditorLayout = true;
				m_Grid.TileSize = 80;
				m_Grid.MinTile = 48;
				m_Grid.ArtShare = .74f;
				m_Grid.Gap = 8;
				m_Grid.TreeWidth = 170;
				m_Grid.FontSize = 14;
				m_Grid.HeaderHeight = 42;
				m_Grid.RefreshRequested = [this] { RefreshProject(); m_Host.ShowStatus("Project folders scanned"); };
				m_Grid.EmptyContextMenu = [this](float x, float y) { OpenFolderMenu(x, y); };
				m_Grid.Folders().NodeContextMenu = [this](const std::string& key, float x, float y) { OpenTreeMenu(key, x, y); };
			}

			void Build(WidgetTree& tree, Key content) override {
				if (!m_Scanned) { ScanFolders(); ShowFolder("Assets"); }
				Widget column = MakeWidget(k_Column, content, Kind::Column);
				column.Background = m_Host.Palette().PanelFill();
				const size_t start = tree.Count();
				tree.Add(column);
				m_Grid.Build(tree, k_Column);

				// Bind paths to the displayed rows, so a rescan between drops cannot change their destinations.
				m_DropFolders.clear();
				m_Folds.clear();
				m_OnScreenSlices.clear();
				std::vector<size_t> visible;
				visible.reserve(m_VisiblePreviews.size());
				const auto& folders = m_Grid.Folders();
				const auto& document = *m_Host.Context().GetDocument();
				const Key hovered = document.FileDragTarget();
				const Key internal = document.GetDrag().Target;
				const bool entityDrag = m_Host.DraggedEntity.Source != 0;
				const auto& path = m_Grid.Path();
				for (Widget& w : tree.MutableNodes().subspan(start)) {
					if ((hovered == k_Column || internal == k_Column) && w.Id == m_Grid.BackgroundKey()) {
						w.Background = (m_Host.Palette().Accent & 0xffffff00u) | 0x22;
						w.BorderColor = m_Host.Palette().Accent;
						w.BorderWidth = 2;
					}
					if (w.Id == k_Column) m_DropFolders[w.Id] = path;
					else if (w.Id == m_Grid.BackKey()) m_DropFolders[w.Id] = path.substr(0, path.rfind('/'));
					else if (w.Id >= m_Grid.CrumbKey(0) && w.Id < m_Grid.CrumbKey(64)) {
						size_t end = path.find('/');
						for (Key i = m_Grid.CrumbKey(0); i < w.Id && end != path.npos; ++i) end = path.find('/', end + 1);
						m_DropFolders[w.Id] = path.substr(0, end);
					} else if (w.Id >= folders.RowKey(0) && w.Id < folders.RowKey(folders.VisibleCount())) {
						const auto* node = folders.VisibleNode(size_t(w.Id - folders.RowKey(0)));
						if (!node) continue;
						m_DropFolders[w.Id] = node->Key;
					} else {
						const int item = m_Grid.ItemOfKey(w.Id);
						if (item < 0) continue;
						const auto& tile = m_Grid.Items[size_t(item)];
						if (m_Sheets.contains(item)) m_Folds.emplace_back(w.Id, item);
						if (m_Slices.contains(item)) m_OnScreenSlices.push_back(item);
						if (tile.Tag) {
							const size_t index = size_t(tile.Tag - 1);
							m_Previews[index].Visible = true;
							visible.push_back(index);
						}
						if (!tile.Folder) continue;
						m_DropFolders[w.Id] = tile.Path;
					}
					w.Options |= AcceptFiles;
					const auto& destination = m_DropFolders.at(w.Id);
					if (entityDrag || (destination != path && std::none_of(m_DragPaths.begin(), m_DragPaths.end(), [&](const auto& source) {
						return destination == source || destination.starts_with(source + "/");
					}))) {
						w.Options |= DropTarget;
						w.DragGroup = entityDrag ? k_EntityDragGroup : m_Grid.DragGroup;
						w.Accent = m_Host.Palette().Accent & 0xffffff00u;
					}
					if ((hovered == w.Id || internal == w.Id) && w.Id != k_Column) {
						w.Background = (m_Host.Palette().Accent & 0xffffff00u) | 0x32;
						w.BorderColor = m_Host.Palette().Accent;
						w.BorderWidth = 2;
					}
				}
				// Offscreen tiles can outlive their cache entry. Drop their borrowed IDs
				// before scrolling back can submit a texture that has been evicted.
				for (size_t index : m_VisiblePreviews) {
					const auto& preview = m_Previews[index];
					if (!preview.Visible) m_Grid.Items[preview.Item].Texture = 0;
				}
				for (size_t i = 0; i < m_Folds.size(); ++i) {
					const auto [parent, item] = m_Folds[i];
					const bool open = m_OpenSheets.contains(m_Grid.Items[item].Path);
					auto fold = MakeWidget(k_Fold + i, parent, Kind::Button);
					fold.AlignX = 1;
					fold.X = -2;
					fold.Y = 2;
					fold.Width = fold.Height = 20;
					fold.Padding = 0;
					fold.Radius = 4;
					fold.FontSize = 17;
					fold.Background = m_Host.Palette().Popup;
					fold.Foreground = m_Host.Palette().Text;
					tree.Add(fold, open ? "-" : "+", {}, open ? "Collapse sprites" : "Expand sprites");
				}
				m_VisiblePreviews.swap(visible);
				for (size_t index : m_VisiblePreviews) m_Previews[index].Visible = false;
			}

			void BuildPopup(WidgetTree& tree, Key overlay) override { m_Grid.BuildPopup(tree, overlay); }

			void AfterRebuild() override {
				// Position a newly created preview before its first paint.
				if (m_Grid.DraggedItem() >= 0) m_Grid.Update(*m_Host.Context().GetDocument(), 0);
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (e.Id >= k_Fold && e.Id - k_Fold < m_Folds.size()) {
					if (e.Type == UI::EventType::Click) ToggleSprites(m_Folds[e.Id - k_Fold].second);
					return true;
				}
				if (e.Type == UI::EventType::DragEnter || e.Type == UI::EventType::DragLeave || e.Type == UI::EventType::Drop) {
					const auto target = m_DropFolders.find(e.Id);
					if (target != m_DropFolders.end() && e.Related == m_Host.DraggedEntity.Source && e.Related) {
						m_Host.Invalidate();
						if (e.Type == UI::EventType::Drop) CreatePrefab(target->second, e.Related);
						return true;
					}
					if (target != m_DropFolders.end() && m_Grid.ItemOfKey(e.Related) >= 0) {
						m_Host.Invalidate();
						if (e.Type == UI::EventType::Drop) MoveSelection(target->second);
						return true;
					}
				}
				if (e.Type == UI::EventType::FileDragEnter || e.Type == UI::EventType::FileDragLeave || e.Type == UI::EventType::FilesDropped) {
					const auto target = m_DropFolders.find(e.Id);
					if (target == m_DropFolders.end()) return false;
					m_Host.Invalidate();
					if (e.Type == UI::EventType::FilesDropped) {
						if (const auto* drop = FileDrop::Find(e.Related)) ImportFiles(target->second, drop->Paths);
					}
					return true;
				}
				return m_Grid.HandleEvent(document, e);
			}

			void HandleKeys(Document& document, const Kit::Keys& keys) override { m_Grid.HandleKeys(document, keys); }

			void Update(Document& document, float dt) override {
				m_Grid.Update(document, dt);
				if (m_Grid.DraggedItem() >= 0) return;
				if (!m_Host.IsPanelShown("Project")) return;
				if (m_SliceEpoch != GetSpriteSliceEpoch() && m_Scanned) ShowFolder(m_Grid.Path());
				UpdatePreviews();
				// Tiles get icons made for their size: the zoom slider makes them again.
				if (m_Scanned && TileArt() != m_TileArt) ShowFolder(m_Grid.Path());
				// Cheap watch: the shown folder's modification time, twice a second, while the panel is visible.
				m_Poll -= dt;
				if (m_Poll > 0 || !m_Scanned) return;
				m_Poll = .5f;
				std::error_code error;
				const auto stamp = fs::last_write_time(ToDisk(m_Grid.Path()), error);
				if (!error && stamp != m_Stamp) ShowFolder(m_Grid.Path());
			}

			void Apply(const Kit::Palette& palette) override {
				m_Grid.Apply(palette);
				m_Grid.SearchIcon = EditorIcons::Get("search", m_Grid.FontSize + 1, Kit::Icons::Search);
				m_Grid.RefreshIcon = EditorIcons::Get("reset", m_Grid.FontSize + 1, Kit::Icons::Refresh);
				if (m_Scanned) { ScanFolders(); ShowFolder(m_Grid.Path()); }
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				for (size_t i = 0; i < m_Folds.size(); ++i) parts.emplace_back("sprites:" + m_Grid.Items[m_Folds[i].second].Name, k_Fold + i);
				parts.emplace_back("project.search", m_Grid.SearchKey());
				parts.emplace_back("project.zoom", m_Grid.ZoomKey());
				parts.emplace_back("project.refresh", m_Grid.RefreshKey());
				parts.emplace_back("project.back", m_Grid.BackKey());
				parts.emplace_back("project.body", m_Grid.BackgroundKey());
				for (size_t i = 0; i < m_Grid.VisibleCount(); ++i) {
					const int item = m_Grid.VisibleItem(i);
					parts.emplace_back("tile:" + m_Grid.Items[size_t(item)].Name, m_Grid.TileKey(i));
				}
				Kit::TreeView& folders = m_Grid.Folders();
				for (size_t row = 0; row < folders.VisibleCount(); ++row)
					if (const Kit::TreeNode* node = folders.VisibleNode(row)) parts.emplace_back("folder:" + node->Key, folders.RowKey(row));
			}

			bool RunCommand(std::string_view command) override {
				if (command.starts_with("project.sprites ")) {
					for (int index : m_Sheets) if (m_Grid.Items[index].Name == command.substr(16)) { ToggleSprites(index); break; }
					return true;
				}
				if (!m_Grid.Selection().empty() && m_Slices.contains(m_Grid.Selection().front())
					&& (command == "project.rename" || command == "project.delete" || command == "project.duplicate")) {
					m_Host.RunCommand("window.sprite");
					return true;
				}
				if (command == "project.open.selected") {
					auto& context = m_Host.Context();
					if (context.SelectedAssetCount() != 1) return false;
					const auto disk = Path::FromUtf8(context.SelectedAsset());
					std::error_code ec;
					if (fs::is_directory(disk, ec)) {
						Navigate(AssetKey(context.SelectedAsset()));
					} else OpenFile(disk);
					return true;
				}
				if (command == "project.history.refresh") {
					auto path = m_Grid.Path();
					std::error_code error;
					while (path.size() > 6 && !fs::is_directory(ToDisk(path), error)) {
						const auto slash = path.find_last_of('/');
						path = slash == std::string::npos ? "Assets" : path.substr(0, slash);
					}
					if (m_Host.Context().SelectedAsset().empty()) m_Grid.ClearSelection();
					Scripts::MarkDirty();
					ScanFolders();
					ShowFolder(path.empty() ? "Assets" : path);
					return true;
				}
				if (command == "project.copy") { CopySelection(); return true; }
				if (command == "project.paste") { if (!m_Clipboard.empty()) PasteAssets(); return true; }
				if (command == "project.duplicate") { if (!m_Grid.Selection().empty()) Duplicate(m_Grid.Selection().front()); return true; }
				if (command == "project.refresh") { RefreshProject(); return true; }
				if (command.starts_with("project.open ")) { const std::string path(command.substr(13)); Navigate(path); return true; }
				if (command == "project.newfolder") { CreateFolder(); return true; }
				// Test hooks: the empty-space and item menus at the grid's top left.
				if (command == "project.menu" || command == "project.itemmenu") {
					Rect b;
					if (!m_Host.Context().GetDocument()->GetBounds(m_Grid.BackgroundKey(), b)) return true;
					if (command == "project.menu") OpenFolderMenu(b.X + b.Width * .5f, b.Y + b.Height * .5f);
					else if (m_Grid.VisibleCount()) OpenMenu(m_Grid.VisibleItem(0), b.X + 40, b.Y + 60);
					return true;
				}
				// Opens the folder holding a file (absolute, or under Assets/) and selects it there, as references point to it.
				if (command.starts_with("project.reveal ")) { Reveal(std::string(command.substr(15))); return true; }
				if (command.starts_with("project.select ")) {
					m_Host.Context().UseAssetHistory(true);
					for (size_t i = 0; i < m_Grid.Items.size(); ++i) if (m_Grid.Items[i].Name == command.substr(15)) m_Grid.Select(int(i));
					return true;
				}
				if (command == "project.rename") { if (!m_Grid.Selection().empty()) Rename(m_Grid.Selection().front()); return true; }
				if (command == "project.delete") { if (!m_Grid.Selection().empty()) Delete(m_Grid.Selection().front()); return true; }
				return false;
			}

		private:
			void Reveal(const std::string& file) {
				const fs::path assets = Path::FromUtf8(m_Host.Context().GetPaths().Assets);
				fs::path disk = Path::FromUtf8(file);
				if (!disk.is_absolute()) disk = assets.parent_path() / disk;
				std::error_code error;
				const fs::path relative = fs::relative(disk.parent_path(), assets, error);
				if (error || relative.empty() || *relative.begin() == "..") { m_Host.ShowStatus(Path::ToUtf8(disk.filename()) + " is not in Assets", StatusTone::Warning); return; }
				std::string folder = relative == "." ? std::string("Assets") : "Assets/" + Path::ToUtf8(relative);
				std::replace(folder.begin(), folder.end(), '\\', '/');
				if (!m_Scanned) ScanFolders();
				m_Grid.SetPath(folder);
				ShowFolder(folder);
				m_Grid.Folders().Reveal(folder);
				const std::string name = Path::ToUtf8(disk.filename());
				for (size_t i = 0; i < m_Grid.Items.size(); ++i) {
					if (m_Grid.Items[i].Name != name) continue;
					m_Restoring = true;
					m_Grid.Reveal(int(i));
					m_Restoring = false;
					return;
				}
				m_Grid.ClearSelection();
				m_Host.ShowStatus(name + " is missing", StatusTone::Warning);
			}

			// "Assets/Textures" to the folder on disk.
			fs::path ToDisk(const std::string& path) const {
				const std::string& assets = m_Host.Context().GetPaths().Assets;
				fs::path disk = Path::FromUtf8(assets);
				if (path.size() > 6) disk /= Path::FromUtf8(path.substr(7));
				return disk;
			}

			void ScanFolders() {
				m_Scanned = true;
				Kit::TreeView& folders = m_Grid.Folders();
				const auto remember = [&](auto& self, const Kit::TreeNode* node) -> void {
					m_Expanded[node->Key] = node->Expanded;
					for (const Kit::TreeNode* child : node->Children) self(self, child);
				};
				for (const Kit::TreeNode* node : folders.Roots()) remember(remember, node);
				folders.Clear();
				uint32_t color = 0;
				const Kit::Palette& palette = m_Host.Palette();
				Kit::TreeNode& root = folders.Add("Assets", "Assets", {}, FileIcon({}, true, palette, color, folders.IconSize));
				root.IconColor = color;
				root.Expanded = true;
				const fs::path assets = Path::FromUtf8(m_Host.Context().GetPaths().Assets);
				std::error_code error;
				std::vector<fs::path> dirs;
				for (fs::recursive_directory_iterator it(assets, fs::directory_options::skip_permission_denied, error), end; !error && it != end; it.increment(error)) {
					if (IsHidden(it->path())) { if (it->is_directory(error)) it.disable_recursion_pending(); continue; }
					if (it->is_directory(error)) dirs.push_back(it->path());
				}
				std::sort(dirs.begin(), dirs.end());
				for (const fs::path& dir : dirs) {
					std::string key = "Assets/" + Path::ToUtf8(fs::relative(dir, assets, error));
					std::replace(key.begin(), key.end(), '\\', '/');
					const std::string parent = key.substr(0, key.rfind('/'));
					Kit::TreeNode& node = folders.Add(key, Path::ToUtf8(dir.filename()), parent, FileIcon({}, true, palette, color, folders.IconSize));
					node.IconColor = color;
					const auto known = m_Expanded.find(key);
					node.Expanded = known != m_Expanded.end() && known->second;
				}
			}

			std::string AssetKey(const std::string& disk) const {
				auto relative = Path::ToUtf8(Path::FromUtf8(disk).lexically_relative(Path::FromUtf8(m_Host.Context().GetPaths().Assets)));
				std::replace(relative.begin(), relative.end(), '\\', '/');
				return "Assets/" + relative;
			}

			void RefreshProject() {
				m_Prefabs.MarkAllStale();
				m_Models.MarkAllStale();
				ScanFolders();
				ShowFolder(m_Grid.Path());
			}

			// AssetGrid virtualizes the rows. Only the tiles built into the document should
			// keep previews resident or request another frame while a prefab's fonts bake.
			void UpdatePreviews() {
				int budget = 8;
				for (int index : m_OnScreenSlices) {
					auto& tile = m_Grid.Items[index];
					if (tile.Texture || !m_Attempted.insert(index).second) continue;
					tile.Texture = EditorIcons::SliceThumbnail(Path::ToUtf8(ToDisk(tile.Path)), m_Slices.at(index), TileArt());
					if (tile.Texture) m_Host.Invalidate();
					if (!--budget) break;
				}
				m_Prefabs.Update();
				m_Models.Update();
				for (size_t index : m_VisiblePreviews) {
					const auto& preview = m_Previews[index];
					auto& tile = m_Grid.Items[preview.Item];
					const uint64_t texture = preview.Prefab ? m_Prefabs.GetThumbnail(preview.Path)
						: m_Models.GetThumbnail(preview.Path);
					if (tile.Texture == texture) continue;
					tile.Texture = texture;
					m_Host.Invalidate();
				}
			}

			void ToggleSprites(int item) {
				const std::string path = m_Grid.Items[item].Path;
				if (!m_OpenSheets.erase(path)) m_OpenSheets.insert(path);
				ShowFolder(m_Grid.Path());
			}

			void ShowFolder(const std::string& path) {
				const fs::path disk = ToDisk(path);
				std::error_code error;
				m_Stamp = fs::last_write_time(disk, error);
				// A new scene or a file change can shift the sorted tiles under the selection.
				std::unordered_map<std::string, size_t> selected;
				for (int index : m_Grid.Selection()) {
					if (size_t(index) < m_Grid.Items.size()) selected.emplace(m_Grid.Items[size_t(index)].Path, selected.size());
				}
				std::vector<int> restored(selected.size(), -1);
				m_SliceEpoch = GetSpriteSliceEpoch();
				m_Sheets.clear();
				m_Slices.clear();
				m_Folds.clear();
				m_Attempted.clear();
				m_OnScreenSlices.clear();
				m_Grid.Items.clear();
				m_VisiblePreviews.clear();
				m_Previews.clear();
				std::vector<fs::directory_entry> entries;
				for (fs::directory_iterator it(disk, error), end; !error && it != end; it.increment(error))
					if (!IsHidden(it->path())) entries.push_back(*it);
				// Folders first, then by name.
				std::sort(entries.begin(), entries.end(), [](const fs::directory_entry& a, const fs::directory_entry& b) {
					std::error_code e;
					const bool da = a.is_directory(e), db = b.is_directory(e);
					return da != db ? da : a.path().filename() < b.path().filename();
				});
				const Kit::Palette& palette = m_Host.Palette();
				m_TileArt = TileArt();
				int thumbnails = 0;
				for (const fs::directory_entry& entry : entries) {
					Kit::AssetItem& item = m_Grid.Items.emplace_back();
					item.Folder = entry.is_directory(error);
					item.Name = Path::ToUtf8(entry.path().filename());
					item.Path = path + "/" + item.Name;
					if (auto it = selected.find(item.Path); it != selected.end()) restored[it->second] = int(m_Grid.Items.size()) - 1;
					item.Glyph = FileIcon(entry.path(), item.Folder, palette, item.IconColor, TileArt());
					if (item.Folder) continue;
					std::string extension = Path::ToUtf8(entry.path().extension());
					std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
					if (extension == ".prefab" || extension == k_MaterialExtension || IsMeshFileExtension(extension)) {
						m_Previews.push_back({ m_Grid.Items.size() - 1, Path::ToUtf8(entry.path()), extension == ".prefab" });
						item.Tag = m_Previews.size();
					} else if (IsPicture(extension)) {
						if (++thumbnails <= 200) item.Texture = EditorIcons::Thumbnail(entry.path(), TileArt());
						const auto meta = AssetRegistry::ReadTextureMeta(Path::ToUtf8(entry.path()));
						if (meta.Sprites.empty()) continue;
						m_Sheets.insert(int(m_Grid.Items.size() - 1));
						const auto parent = item.Path;
						if (!m_OpenSheets.contains(parent)) continue;
						for (const auto& slice : meta.Sprites) {
							m_Slices.emplace(int(m_Grid.Items.size()), slice);
							auto& child = m_Grid.Items.emplace_back();
							child.Name = slice.Name;
							child.Path = parent;
							child.Glyph = EditorIcons::Get("image", TileArt(), Kit::Icons::File);
						}
					}
				}
				if (m_Grid.Path() != path || m_Grid.Folders().Selected() != path) m_Grid.SetPath(path);
				if (restored != m_Grid.Selection()) {
					m_Restoring = true;
					m_Grid.ClearSelection();
					for (int index : restored) if (index >= 0) m_Grid.Select(index, true);
					m_Restoring = false;
					if (!m_Host.Context().SelectedAsset().empty() && selected.contains(AssetKey(m_Host.Context().SelectedAsset())))
						m_Grid.SelectionChanged();
				}
				m_Host.Invalidate();
			}

			void Navigate(std::string path) {
				m_Grid.SetPath(path);
				m_Grid.PathChanged(path);
			}

			void Activate(int item) {
				if (item < 0 || size_t(item) >= m_Grid.Items.size()) return;
				if (m_Slices.contains(item)) { m_Host.RunCommand("window.sprite"); return; }
				const Kit::AssetItem& asset = m_Grid.Items[size_t(item)];
				if (asset.Folder) return;
				OpenFile(ToDisk(asset.Path));
			}

			void OpenFile(const fs::path& disk) {
				std::string extension = Path::ToUtf8(disk.extension());
				std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
				if (extension == ".animctrl") {
					const auto id = AssetRegistry::GetOrCreateAssetUUID(Path::ToUtf8(disk));
					m_Host.FocusPanel("Animator");
					m_Host.RunCommand("animator.open " + std::to_string(id));
					return;
				}
				if (extension == k_MaterialExtension || IsMeshFileExtension(extension)) {
					m_Host.FocusPanel("EditorView");
					m_Host.RunCommand("view.preview " + Path::ToUtf8(disk));
					return;
				}
				if (extension == ".anim") {
					const auto id = AssetRegistry::GetOrCreateAssetUUID(Path::ToUtf8(disk));
					m_Host.FocusPanel("Animation");
					m_Host.RunCommand("anim.openclip " + std::to_string(id));
					return;
				}
				if (extension == ".prefab") { m_Host.RunCommand("prefab.open " + Path::ToUtf8(disk)); return; }
				if (extension == ".scene") { m_Host.RequestSceneLoad(Path::ToUtf8(disk.stem())); return; }
				if (ExternalEditor::IsScriptExtension(extension)) { ExternalEditor::OpenFile(Path::ToUtf8(disk)); return; }
				if (!Platform::OpenPath(disk)) m_Host.ShowStatus("No app opens " + Path::ToUtf8(disk.filename()), StatusTone::Warning);
			}

			// The editor's item menu (AssetBrowserMenus.cpp: RenderItemContextMenu).
			void OpenMenu(int item, float x, float y) {
				if (item < 0 || size_t(item) >= m_Grid.Items.size()) return;
				if (m_Slices.contains(item)) {
					m_Host.OpenContextMenu({ Item("Open Sprite Editor", [this] { m_Host.RunCommand("window.sprite"); }) }, x, y);
					return;
				}
				const Kit::AssetItem asset = m_Grid.Items[size_t(item)];
				const fs::path disk = ToDisk(asset.Path);
				std::vector<Kit::MenuItem> items;
				if (m_Sheets.contains(item)) items.emplace_back(m_OpenSheets.contains(asset.Path) ? "Collapse Sprites" : "Expand Sprites",
					[this, item] { if (m_Sheets.contains(item)) ToggleSprites(item); });
				items.emplace_back("Copy", [this] { CopySelection(); }, "Ctrl+C").Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				items.emplace_back("Copy Path", [this, disk] { Clipboard(Path::ToUtf8(disk)); m_Host.ShowStatus("Copied the path"); });
				items.emplace_back("Open", [this, item] {
					if (size_t(item) >= m_Grid.Items.size()) return;
					if (m_Grid.Items[size_t(item)].Folder) { const std::string path = m_Grid.Items[size_t(item)].Path; Navigate(path); }
					else Activate(item);
				}, "Enter");
				items.emplace_back(Platform::RevealInFileManagerLabel(), [disk] { Platform::RevealInFileManager(disk); });
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Delete", [this, item] { Delete(item); }, "Delete").Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				Kit::MenuItem& rename = items.emplace_back("Rename", [this, item] { Rename(item); }, "F2");
				rename.Glyph = EditorIcons::Get("pen", 16, Kit::Icons::Pen);
				rename.Enabled = m_Grid.Selection().size() <= 1;
				if (!asset.Folder && EngineModules::IsActive(EngineModule::ThreeD) && (disk.extension() == ".gltf" || disk.extension() == ".glb"))
					items.emplace_back("Import Scene as Prefab", [this, disk] { ImportPrefab(disk); }).Glyph = EditorIcons::Get("entity", 16);
				if (!asset.Folder && disk.extension() == ".prefab")
					items.emplace_back("Create Variant", [this, disk] { CreateVariant(disk); }).Glyph = EditorIcons::Get("entity", 16);
				Kit::MenuItem& duplicate = items.emplace_back("Duplicate", [this, item] { Duplicate(item); }, "Ctrl+D");
				duplicate.Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			// The editor's menu on empty space of a folder (AssetBrowserMenus.cpp: the grid's context menu).
			void OpenFolderMenu(float x, float y) {
				const fs::path folder = ToDisk(m_Grid.Path());
				std::vector<Kit::MenuItem> items;
				if (!m_Clipboard.empty()) {
					items.emplace_back("Paste Asset", [this] { PasteAssets(); }, "Ctrl+V").Glyph = EditorIcons::Get("ui_paste", 16, Kit::Icons::Copy);
					items.push_back(Kit::MenuItem::Sep());
				}
				items.emplace_back("Entity Prefab", [this] { CreateFile("NewPrefab.prefab", k_EmptyPrefab); }).Glyph = EditorIcons::Get("entity", 16, Kit::Icons::Cube);
				Kit::MenuItem& create = items.emplace_back("Create");
				create.Glyph = EditorIcons::Get("plus", 16, Kit::Icons::Plus);
				BuildCreateMenu(create);
				items.emplace_back(Platform::RevealInFileManagerLabel(), [folder] { Platform::OpenPath(folder); }).Glyph = EditorIcons::Get("ui_folder", 16, Kit::Icons::Folder);
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("New Scene", [this] { CreateScene(); }).Glyph = EditorIcons::Get("ui_scene_file", 16, Kit::Icons::Scene);
				items.emplace_back("New Folder", [this] { CreateFolder(); }, "Shift + F").Glyph = EditorIcons::Get("ui_folder", 16, Kit::Icons::Folder);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void BuildCreateMenu(Item& create) {
				auto group = [](Item& parent, const char* label, const char* icon) -> Item& {
					Item& item = parent.Add({ label });
					item.Glyph = EditorIcons::Get(icon, 16, Kit::Icons::File);
					return item;
				};
				Item& textures = group(create, "Texture", "image");
				for (const auto& [label, name] : std::initializer_list<std::pair<const char*, const char*>>{
					{ "Square", "Square" }, { "Circle", "Circle" }, { "Capsule", "Capsule" }, { "9-Sliced", "9Sliced" },
					{ "Hexagon (Flat-Top)", "HexagonFlatTop" }, { "Hexagon (Pointed-Top)", "HexagonPointedTop" },
					{ "Isometric Diamond", "IsometricDiamond" }, { "Pixel", "Pixel" }, { "Invisible", "Invisible" } }) {
					textures.Add({ label, [this, file = std::string(name) + ".png"] {
						const auto directory = Path::ResolveFunkeAssets("Textures/Default");
						if (directory.empty()) { m_Host.ShowStatus("Default textures are missing", StatusTone::Error); return; }
						const auto source = Path::FromUtf8(directory) / file;
						CreateAsset(file, [source](const std::string& path) {
							std::error_code error;
							return fs::copy_file(source, Path::FromUtf8(path), error);
						});
					} });
				}
				const auto code = EditorIcons::Get("ui_script", 16, Kit::Icons::File);
				const auto data = EditorIcons::Get("ui_data", 16, Kit::Icons::File);
				const bool project = ProjectManager::GetCurrentProject() != nullptr;
				if (EngineModules::IsActive(EngineModule::CSharp)) {
					using Kind = Scripts::CSharpTemplate;
					Item& cs = group(create, "C# Scripting", "ui_script");
					auto add = [&](const char* label, const char* name, Kind kind) {
						cs.Add({ label, [this, name, kind] {
							CreateScript(name, ".cs", [kind](const std::string& id) { return Scripts::BuildCSharpScriptSource(id, kind); });
						} }).Glyph = kind == Kind::DataAsset ? data : code;
					};
					add("EntityScript", "NewEntityScript", Kind::Entity);
					add("SceneSystem", "NewSceneSystem", Kind::SceneSystem);
					add("GlobalSystem", "NewGlobalSystem", Kind::GlobalSystem);
					add("Empty C# Script", "NewScript", Kind::Empty);
					cs.Add(Item::Sep());
					add("Component", "NewComponent", Kind::Component);
					add("Native Component", "NewNativeComponent", Kind::NativeComponent);
					cs.Add(Item::Sep());
					add("DataAsset", "NewDataAsset", Kind::DataAsset);
				}
				using Native = Scripts::NativeTemplate;
				Item& cpp = group(create, "C++ Scripting", "ui_script");
				auto native = [&](const char* label, const char* name, Native kind) {
					Item& item = cpp.Add({ label, [this, name, kind] {
						CreateScript(name, ".cpp", [kind](const std::string& id) { return Scripts::BuildNativeScriptSource(id, kind); });
					} });
					item.Enabled = project;
					item.Glyph = code;
				};
				native("C++ Script", "NewNativeScript", Native::Entity);
				native("SceneSystem", "NewSceneSystem", Native::SceneSystem);
				native("GlobalSystem", "NewGlobalSystem", Native::GlobalSystem);
				native("Empty C++ Script", "NewNativeScript", Native::Empty);
				cpp.Add(Item::Sep());
				native("Script Component", "NewComponent", Native::Component);
				native("DataAsset", "NewDataAsset", Native::DataAsset);
				native("EditorWindow", "NewEditorWindow", Native::EditorWindow);
				if (EngineModules::IsActive(EngineModule::Bolt)) {
					Item& bolt = group(create, "Bolt Script", "script_bolt");
					bolt.Enabled = project;
					bolt.Invoked = [this] { CreateScript("NewBoltScript", ".bolt", Scripts::BuildBoltScriptSource); };
				}
				BuildDataMenu(group(create, "Data Assets", "ui_data"));
				const bool threeD = EngineModules::IsActive(EngineModule::ThreeD);
				if (threeD) group(create, "Material", "ui_material").Invoked = [this] {
					CreateAsset(std::string("NewMaterial") + k_MaterialExtension, [](const std::string& path) {
						return MaterialLibrary::SaveToFile(path, Material{});
					});
				};
				Item& animation = group(create, "Animation", "ui_animation");
				group(animation, "Animation Clip", "ui_animation").Invoked = [this] {
					CreateAsset(std::string("NewAnimation") + k_AnimationClipExtension, [](const std::string& path) {
						return AnimationClipLibrary::SaveToFile(path, AnimationClip{});
					});
				};
				group(animation, "Animator Controller", "ui_animator").Invoked = [this] {
					CreateAsset(std::string("NewAnimator") + k_AnimatorControllerExtension, [](const std::string& path) {
						return AnimatorControllerLibrary::SaveToFile(path, AnimatorController{});
					});
				};
				if (threeD) {
					Item& sky = group(create, "Skybox Shader", "ui_script");
					for (const auto& shader : GetSkyboxShaderTemplates())
						sky.Add({ shader.MenuName, [this, shader] { CreateFile(std::string(shader.FileName) + ".wgsl", shader.Source); } });
				}
				Item& file = group(create, "File", "ui_file");
				group(file, "Empty File", "ui_file").Invoked = [this] { CreateFile("NewFile", ""); };
				group(file, "Text File", "ui_text").Invoked = [this] { CreateFile("NewFile.txt", ""); };
				group(file, "Binary File", "ui_binary").Invoked = [this] { CreateFile("NewFile.bin", ""); };
				group(file, "JSON File", "ui_json").Invoked = [this] { CreateFile("NewFile.json", "{\n}\n"); };
			}

			// Include new DataAsset declarations while the assembly is still being built.
			static std::map<std::string, std::string> DataAssetTypes() {
				std::map<std::string, std::string> types;
				std::vector<char> buffer(8192);
				const int required = ScriptEngine::GetDataAssetTypes(buffer.data(), int(buffer.size()));
				if (required > int(buffer.size())) {
					buffer.resize(size_t(required));
					ScriptEngine::GetDataAssetTypes(buffer.data(), int(buffer.size()));
				}
				Json::Value catalog;
				if (Json::TryParse(buffer.data(), catalog) && catalog.IsArray()) {
					for (const auto& entry : catalog.GetArray()) {
						const auto* type = entry.FindMember("type");
						if (!type || type->AsStringOr().empty()) continue;
						const auto* menu = entry.FindMember("menu");
						types[type->AsStringOr()] = menu ? menu->AsStringOr() : std::string();
					}
				}
				static const std::regex k_Namespace(R"(\bnamespace\s+([\w.]+))");
				static const std::regex k_Class(R"(\bclass\s+(\w+)\s*:\s*(?:Funke\.)?DataAsset\b)");
				static const std::regex k_Attribute(R"attr(CreateDataAsset(?:Attribute)?\s*\(\s*"([^"]+)")attr");
				for (const auto& script : AssetRegistry::FindAll(AssetKind::Script)) {
					const auto path = Path::FromUtf8(script.Path);
					const auto ext = path.extension();
					const bool bolt = ext == ".bolt";
					if (!bolt && ext != ".cs") {
						if (Scripts::IsNativeScriptSourceExtension(Path::ToUtf8(ext)))
							for (const auto& name : Scripts::ExtractRegisteredNativeDataAssets(path)) types.try_emplace("cpp:data:" + name, name);
						continue;
					}
					if (!EngineModules::IsActive(bolt ? EngineModule::Bolt : EngineModule::CSharp)) continue;
					const auto source = File::ReadAllText(script.Path);
					if (source.find("DataAsset") == std::string::npos) continue;
					const auto code = Scripts::NativeSourceWithoutCommentsAndLiterals(source);
					std::smatch ns;
					const std::string prefix = std::regex_search(code, ns, k_Namespace) ? ns[1].str() + "." : "";
					for (auto it = std::sregex_iterator(code.begin(), code.end(), k_Class); it != std::sregex_iterator(); ++it) {
						const auto pos = size_t(it->position());
						const auto start = code.find_last_of("{};", pos) + 1;
						const auto modifiers = code.substr(start, pos - start);
						if (modifiers.find("abstract") != std::string::npos) continue;
						const std::string name = (*it)[1].str();
						const auto type = bolt ? "bolt:" + std::to_string(script.Id) : "type:" + prefix + name;
						const auto attributes = source.substr(start, pos - start);
						std::smatch menu;
						types.try_emplace(type, std::regex_search(attributes, menu, k_Attribute) ? menu[1].str() : name);
					}
				}
				return types;
			}

			void BuildDataMenu(Item& menu) {
				for (const auto& [type, label] : DataAssetTypes()) {
					const auto name = Scripts::ClassDisplayName(type);
					const auto stem = name.substr(name.find_last_of(":.") + 1);
					std::string path = label.empty() ? stem : label;
					Item* parent = &menu;
					while (true) {
						const auto slash = path.find('/');
						if (slash == std::string::npos) break;
						const auto group = path.substr(0, slash);
						path.erase(0, slash + 1);
						if (group.empty()) continue;
						auto& children = parent->Items;
						auto found = std::find_if(children.begin(), children.end(), [&](const Item& i) { return !i.Invoked && i.Text == group; });
						parent = found == children.end() ? &parent->Add({ group }) : &*found;
						parent->Glyph = EditorIcons::Get("ui_folder", 16, Kit::Icons::Folder);
					}
					parent->Add({ path.empty() ? stem : path, [this, type, stem] {
						CreateAsset(stem + ".dataasset", [&](const std::string& file) { return DataAssetManager::Create(file, type) != 0; });
					} }).Glyph = EditorIcons::Get(type.starts_with("bolt:") ? "script_bolt" : "ui_data", 16);
				}
				if (menu.Items.empty()) menu.Add({ "No DataAsset types" }).Enabled = false;
			}

			// Folder rows of the tree: show the folder, reveal it, make a folder in it.
			void OpenTreeMenu(const std::string& key, float x, float y) {
				const fs::path disk = ToDisk(key);
				std::vector<Kit::MenuItem> items;
				items.emplace_back("Open", [this, key] { Navigate(key); });
				items.emplace_back("Copy Path", [this, disk] { Clipboard(Path::ToUtf8(disk)); m_Host.ShowStatus("Copied the path"); });
				items.emplace_back(Platform::RevealInFileManagerLabel(), [disk] { Platform::OpenPath(disk); }).Glyph = EditorIcons::Get("ui_folder", 16, Kit::Icons::Folder);
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("New Folder", [this, key] { Navigate(key); CreateFolder(); }, "Shift + F")
					.Glyph = EditorIcons::Get("ui_folder", 16, Kit::Icons::Folder);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			static void Clipboard(const std::string& text) {
				if (Window* window = Application::GetWindow()) window->SetClipboardString(text);
			}

			void CopySelection() {
				m_Clipboard.clear();
				for (const int item : m_Grid.Selection())
					if (!m_Slices.contains(item) && size_t(item) < m_Grid.Items.size()) m_Clipboard.push_back(ToDisk(m_Grid.Items[size_t(item)].Path));
				m_Host.ShowStatus(m_Clipboard.size() == 1 ? "Copied " + Path::ToUtf8(m_Clipboard[0].filename()) : "Copied " + std::to_string(m_Clipboard.size()) + " assets");
			}

			static fs::path MetaPath(fs::path file) { file += ".meta"; return file; }

			// A leftover sidecar also reserves a name. Reusing it could silently redirect existing references.
			static fs::path FreeName(const fs::path& folder, const fs::path& name, const char* separator = " ") {
				auto vacant = [](const fs::path& path) {
					std::error_code error;
					return fs::symlink_status(path, error).type() == fs::file_type::not_found;
				};
				fs::path candidate = folder / name;
				for (int i = 1; i <= 10000; ++i) {
					if (vacant(candidate) && vacant(MetaPath(candidate))) return candidate;
					candidate = folder / Path::FromUtf8(Path::ToUtf8(name.stem()) + separator + std::to_string(i) + Path::ToUtf8(name.extension()));
				}
				return {};
			}

			static bool Within(const fs::path& folder, const fs::path& parent) {
				std::error_code error;
				const auto relative = fs::relative(folder, parent, error);
				return !error && !relative.empty() && *relative.begin() != "..";
			}

			static bool CopyFileAsset(const fs::path& from, const fs::path& to, bool importing, std::error_code& error) {
				if (!fs::copy_file(from, to, error)) return false;
				// External Funke assets can carry import settings and references. Duplicates always get fresh IDs.
				if (importing) {
					std::error_code check;
					const auto meta = MetaPath(from);
					if (fs::is_regular_file(fs::symlink_status(meta, check))) fs::copy_file(meta, MetaPath(to), error);
				}
				const auto guid = AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(to));
				return guid && !error;
			}

			// Register every file in a folder, never the directory itself. Do not follow links out of the source tree.
			static bool CopyContents(const fs::path& from, const fs::path& to, bool importing, std::error_code& error) {
				const auto source = fs::symlink_status(from, error);
				if (fs::is_regular_file(source)) return CopyFileAsset(from, to, importing, error);
				if (!fs::is_directory(source) || Within(to.parent_path(), from) || !fs::create_directory(to, error)) return false;
				for (fs::recursive_directory_iterator it(from, error), end; !error && it != end; it.increment(error)) {
					const auto status = it->symlink_status(error);
					if (error) return false;
					if (IsHidden(it->path()) || fs::is_symlink(status)) {
						it.disable_recursion_pending();
						continue;
					}
					const auto dest = to / it->path().lexically_relative(from);
					if (fs::is_directory(status)) {
						if (!fs::create_directory(dest, error)) return false;
					} else if (fs::is_regular_file(status) && !CopyFileAsset(it->path(), dest, importing, error)) return false;
				}
				return !error;
			}

			fs::path CopyAsset(const fs::path& from, const fs::path& folder, bool importing = false) {
				const fs::path to = FreeName(folder, from.filename());
				std::error_code error;
				if (to.empty() || !CopyContents(from, to, importing, error)) {
					m_Host.ShowStatus("Could not copy " + Path::ToUtf8(from.filename()) + (error ? ": " + error.message() : ""), StatusTone::Error);
					return {};
				}
				return to;
			}

			// A single history step includes all affected files and their .meta sidecars.
			using FileChange = std::shared_ptr<AssetFileHistory::Change>;

			FileChange BeginChange(const std::vector<std::string>& paths, const char* label) {
				try { return m_Host.Context().AssetHistory().Begin(paths, label); }
				catch (const std::exception& e) {
					m_Host.ShowStatus("Cannot prepare asset undo: " + std::string(e.what()), StatusTone::Error);
					return {};
				}
			}

			void CommitChange(const FileChange& change) {
				auto& context = m_Host.Context();
				try {
					context.AssetHistory().Commit(change);
					context.AssetEditRecorded();
				} catch (const std::exception& e) {
					change->KeepRecoveryFiles = true;
					m_Host.ShowStatus("Asset history failed: " + std::string(e.what()) + ". Recovery files in " +
						Path::ToUtf8(change->Storage), StatusTone::Error);
				}
			}

			void RecordCreated(const std::vector<std::string>& paths, const char* label) {
				if (paths.empty()) return;
				auto& context = m_Host.Context();
				try {
					context.AssetHistory().RecordCreated(paths, label);
					context.AssetEditRecorded();
				} catch (const std::exception& e) {
					m_Host.ShowStatus("Could not record " + std::string(label) + ": " + e.what(), StatusTone::Error);
				}
			}

			void CreatePrefab(const std::string& path, Key source) {
				auto& context = m_Host.Context();
				const auto handle = m_Host.DraggedEntity.Resolve(context, source);
				if (handle == entt::null) return;
				if (context.IsPlaying()) {
					m_Host.ShowStatus("Stop Play Mode before creating a prefab", StatusTone::Warning);
					return;
				}
				const auto folder = ToDisk(path);
				std::error_code error;
				if (!fs::is_directory(folder, error) || !Within(folder, ToDisk("Assets"))) {
					m_Host.ShowStatus("Choose a folder inside Assets", StatusTone::Error);
					return;
				}
				auto name = EntityName(*context.GetEditedScene(), handle);
				std::replace_if(name.begin(), name.end(), [](unsigned char c) {
					return c < 32 || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos;
				}, '_');
				if (name.empty()) name = "Entity";
				const auto file = FreeName(folder, Path::FromUtf8(name + ".prefab"));
				if (file.empty()) { m_Host.ShowStatus("Could not choose a prefab name", StatusTone::Error); return; }
				const auto disk = Path::ToUtf8(file);
				auto change = BeginChange({ disk }, "Create Prefab");
				if (!change) return;
				if (!PrefabDrop::Create(context, handle, disk, *change)) {
					m_Host.ShowStatus("Could not create " + disk, StatusTone::Error);
					return;
				}
				AssetRegistry::ImportAssetPathIncremental(disk);
				Reveal(disk);
				m_Host.ShowStatus("Created " + Path::ToUtf8(file.filename()));
				CommitChange(change);
			}

			void ImportFiles(const std::string& path, const std::vector<std::string>& paths) {
				const fs::path folder = ToDisk(path);
				std::error_code error;
				if (!fs::is_directory(folder, error) || !Within(folder, ToDisk("Assets"))) {
					m_Host.ShowStatus("Choose a folder inside Assets", StatusTone::Error);
					return;
				}
				std::unordered_set<std::string> imported;
				std::vector<std::string> created;
				int failed = 0;
				for (const auto& file : paths) {
					fs::path source = Path::FromUtf8(file);
					if (!source.has_filename()) source = source.parent_path();
					if (IsHidden(source)) continue;
					if (fs::equivalent(source.parent_path(), folder, error) && fs::exists(source, error)) {
						imported.insert(Path::ToUtf8(source.filename()));
						continue;
					}
					const auto to = CopyAsset(source, folder, true);
					if (to.empty()) ++failed;
					else { imported.insert(Path::ToUtf8(to.filename())); created.push_back(Path::ToUtf8(to)); }
				}
				RecordCreated(created, "Import Assets");
				if (imported.empty() && !failed) return;
				ScanFolders();
				ShowFolder(m_Grid.Path());
				if (path == m_Grid.Path()) {
					m_Grid.ClearSelection();
					for (size_t i = 0; i < m_Grid.Items.size(); ++i)
						if (imported.contains(m_Grid.Items[i].Name))
							m_Grid.Select(int(i), true);
				}
				if (!imported.empty()) {
					std::string message = "Imported " + std::to_string(imported.size()) + (imported.size() == 1 ? " item into " : " items into ") + path;
					if (failed) message += " (" + std::to_string(failed) + " failed)";
					m_Host.ShowStatus(message, failed ? StatusTone::Warning : StatusTone::Info);
				}
			}

			void PasteAssets() {
				const fs::path folder = ToDisk(m_Grid.Path());
				std::vector<std::string> pastedFiles;
				for (const auto& from : m_Clipboard) {
					const auto to = CopyAsset(from, folder);
					if (!to.empty()) pastedFiles.push_back(Path::ToUtf8(to));
				}
				RecordCreated(pastedFiles, "Paste Assets");
				const size_t pasted = pastedFiles.size();
				ScanFolders();
				ShowFolder(m_Grid.Path());
				m_Host.ShowStatus("Pasted " + std::to_string(pasted) + (pasted == 1 ? " asset" : " assets"));
			}

			void Duplicate(int item) {
				if (size_t(item) >= m_Grid.Items.size()) return;
				const fs::path from = ToDisk(m_Grid.Items[size_t(item)].Path);
				const auto copy = CopyAsset(from, from.parent_path());
				if (copy.empty()) return;
				RecordCreated({ Path::ToUtf8(copy) }, "Duplicate Asset");
				ScanFolders();
				ShowFolder(m_Grid.Path());
				m_Host.ShowStatus("Duplicated " + Path::ToUtf8(from.filename()));
			}

			void ShowCreated(const fs::path& file, bool rename) {
				const auto guid = AssetRegistry::ImportAssetPathIncremental(Path::ToUtf8(file));
				RecordCreated({ Path::ToUtf8(file) }, "Create Asset");
				if (!guid) {
					m_Host.ShowStatus("Could not register " + Path::ToUtf8(file.filename()), StatusTone::Error);
					return;
				}
				ShowFolder(m_Grid.Path());
				const std::string created = Path::ToUtf8(file.filename());
				for (size_t i = 0; i < m_Grid.Items.size(); ++i) {
					if (m_Grid.Items[i].Name != created) continue;
					m_Grid.Select(int(i));
					if (rename) Rename(int(i), true);
					break;
				}
			}

			template<class Write>
			void CreateAsset(const std::string& name, Write write) {
				const fs::path file = FreeName(ToDisk(m_Grid.Path()), Path::FromUtf8(name).filename());
				if (file.empty() || !write(Path::ToUtf8(file))) {
					m_Host.ShowStatus("Could not create " + name, StatusTone::Error);
					return;
				}
				ShowCreated(file, true);
			}

			void CreateFile(const std::string& name, const std::string& content) {
				CreateAsset(name, [&](const std::string& path) { return File::WriteAllText(path, content); });
			}

			// A script's final name is also its class and registration token. Ask before generating the source.
			void CreateScript(const std::string& name, const std::string& ext, std::function<std::string(const std::string&)> generate) {
				const auto folder = ToDisk(m_Grid.Path());
				const auto suggestion = FreeName(folder, name + ext, "");
				if (suggestion.empty()) { m_Host.ShowStatus("Could not choose a script name", StatusTone::Error); return; }
				const auto initial = Scripts::SanitizeIdentifier(Path::ToUtf8(suggestion.stem()), name);
				m_Host.AskText("Create Script", "Class name for the new " + ext + " file", initial, [this, folder, ext, generate](std::string value) {
					if (value.ends_with(ext)) value.resize(value.size() - ext.size());
					const auto id = Scripts::SanitizeIdentifier(value, {});
					if (id.empty()) { m_Host.ShowStatus("Enter a class name", StatusTone::Warning); return; }
					const auto file = folder / (id + ext);
					if (FreeName(folder, file.filename()) != file) {
						m_Host.ShowStatus(id + ext + " or its metadata already exists", StatusTone::Warning);
						return;
					}
					if (!File::WriteAllText(Path::ToUtf8(file), generate(id))) {
						m_Host.ShowStatus("Could not create " + id + ext, StatusTone::Error);
						return;
					}
					if (ext == ".cpp") {
						if (auto* project = ProjectManager::GetCurrentProject()) project->EnsureNativeScriptProjectFiles();
					}
					Scripts::MarkDirty();
					ShowCreated(file, false);
				});
			}

			void CreateScene() {
				const bool threeD = !m_Host.Context().IsEditorView2D();
				std::unordered_set<std::string> names;
				for (const auto& scene : AssetRegistry::FindAll(AssetKind::Scene))
					names.insert(Path::ToUtf8(Path::FromUtf8(scene.Path).stem()));
				std::string name = "NewScene";
				for (int i = 1; names.contains(name); ++i) name = "NewScene" + std::to_string(i);
				CreateAsset(name + ".scene", [threeD](const std::string& path) {
					const auto scene = ProjectTooling::BuildDefaultScene(Path::ToUtf8(Path::FromUtf8(path).stem()), threeD);
					return File::WriteAllText(path, Json::Stringify(scene, true) + "\n");
				});
			}

			void CreateVariant(const fs::path& base) {
				const uint64_t guid = AssetRegistry::GetOrCreateAssetUUID(Path::ToUtf8(base));
				Json::Value expanded;
				if (!guid || !SceneSerializer::ResolvePrefabSource(guid, expanded)) {
					m_Host.ShowStatus("Could not read the base prefab", StatusTone::Error);
					return;
				}
				CreateAsset(Path::ToUtf8(base.stem()) + " Variant.prefab", [guid](const std::string& path) {
					auto root = Json::Value::MakeObject();
					root.AddMember("version", Json::Value(SceneSerializerInternal::k_SceneFormatVersion));
					root.AddMember("type", Json::Value("Prefab"));
					root.AddMember("PrefabRef", Json::Value(std::to_string(guid)));
					root.AddMember("Overrides", Json::Value::MakeObject());
					return SceneSerializerStorage::WriteRootToFile(path, root, SceneSerializationFormat::Json);
				});
			}

			void ImportPrefab(const fs::path& model) {
				const auto file = FreeName(model.parent_path(), Path::FromUtf8(Path::ToUtf8(model.stem()) + ".prefab"));
				std::string error;
				if (file.empty() || !ImportGltfPrefab(Path::ToUtf8(model), Path::ToUtf8(file), error)) {
					m_Host.ShowStatus("Could not import prefab: " + error, StatusTone::Error);
					return;
				}
				ShowCreated(file, false);
			}

			static constexpr const char* k_EmptyPrefab =
				"{\n  \"version\": 1,\n  \"type\": \"Prefab\",\n  \"Entity\": {\n    \"Transform2D\": {}\n  },\n  \"prefab\": {\n    \"Transform2D\": {}\n  }\n}\n";

			void CreateFolder() {
				const fs::path parent = ToDisk(m_Grid.Path());
				std::string name = "New Folder";
				std::error_code error;
				for (int i = 2; fs::exists(parent / Path::FromUtf8(name), error) || fs::exists(MetaPath(parent / Path::FromUtf8(name)), error); ++i) name = "New Folder " + std::to_string(i);
				if (!fs::create_directory(parent / Path::FromUtf8(name), error)) {
					m_Host.ShowStatus("Could not create the folder: " + error.message(), StatusTone::Error);
					return;
				}
				RecordCreated({ Path::ToUtf8(parent / Path::FromUtf8(name)) }, "Create Folder");
				ScanFolders();
				ShowFolder(m_Grid.Path());
				for (size_t i = 0; i < m_Grid.Items.size(); ++i) if (m_Grid.Items[i].Name == name) { m_Grid.Select(int(i)); Rename(int(i)); }
			}

			// A new name in the same folder; its .meta moves along so the asset keeps its GUID.
			struct AssetMove {
				fs::path From, To;
				bool Folder = false;
			};

			// Preflight the entire selection, including sidecars. Do not publish registry changes until all renames succeed.
			bool MoveAssets(std::vector<AssetMove> moves) {
				const fs::path root = ToDisk("Assets");
				std::vector<std::pair<fs::path, fs::path>> files;
				std::error_code error;
				for (auto& move : moves) {
					const auto& from = move.From;
					const auto& to = move.To;
					const auto status = fs::symlink_status(from, error);
					move.Folder = fs::is_directory(status);
					if ((!move.Folder && !fs::is_regular_file(status)) || !Within(from, root)
						|| !fs::is_directory(to.parent_path(), error) || !Within(to.parent_path(), root)) {
						m_Host.ShowStatus("Choose an existing file or folder inside Assets", StatusTone::Warning);
						return false;
					}
					if (move.Folder && Within(to.parent_path(), from)) {
						m_Host.ShowStatus("A folder cannot be moved inside itself", StatusTone::Warning);
						return false;
					}
					if (FreeName(to.parent_path(), to.filename()) != to) {
						m_Host.ShowStatus(Path::ToUtf8(to.filename()) + " or its metadata already exists", StatusTone::Warning);
						return false;
					}
					files.emplace_back(from, to);
					const auto meta = fs::symlink_status(MetaPath(from), error);
					if (fs::is_regular_file(meta)) files.emplace_back(MetaPath(from), MetaPath(to));
					else if (meta.type() != fs::file_type::not_found) {
						m_Host.ShowStatus("Cannot move metadata for " + Path::ToUtf8(from.filename()), StatusTone::Error);
						return false;
					}
				}
				std::vector<std::string> affected;
				for (const auto& move : moves) {
					affected.push_back(Path::ToUtf8(move.From));
					affected.push_back(Path::ToUtf8(move.To));
				}
				auto change = BeginChange(affected, moves.size() == 1 && moves[0].From.parent_path() == moves[0].To.parent_path()
					? "Rename Asset" : "Move Assets");
				if (!change) return false;
				change->Applied = [context = &m_Host.Context(), moves](bool redo) {
					for (const auto& move : moves)
						context->AssetMoved(Path::ToUtf8(redo ? move.From : move.To), Path::ToUtf8(redo ? move.To : move.From));
				};
				for (size_t i = 0; i < files.size(); ++i) {
					fs::rename(files[i].first, files[i].second, error);
					if (!error) continue;
					std::string message = "Could not move " + Path::ToUtf8(files[i].first.filename()) + ": " + error.message();
					while (i > 0) {
						--i;
						fs::rename(files[i].second, files[i].first, error);
						if (error) {
							message += " (could not restore " + Path::ToUtf8(files[i].first.filename()) + ")";
							AssetRegistry::MarkDirty();
						}
					}
					m_Host.ShowStatus(message, StatusTone::Error);
					return false;
				}
				for (const auto& move : moves) {
					const auto from = Path::ToUtf8(move.From), to = Path::ToUtf8(move.To);
					if (move.Folder) AssetRegistry::MarkDirty();
					else AssetRegistry::MoveAssetPathIncremental(from, to);
					m_Host.Context().AssetMoved(from, to);
				}
				Scripts::MarkDirty();
				CommitChange(change);
				return true;
			}

			void MoveSelection(const std::string& destination) {
				if (m_DragPaths.empty() || destination == m_Grid.Path()) return;
				const auto folder = ToDisk(destination);
				std::vector<AssetMove> moves;
				for (const auto& path : m_DragPaths) {
					const auto from = ToDisk(path);
					moves.push_back({ from, folder / from.filename() });
				}
				if (!MoveAssets(std::move(moves))) return;
				const std::string what = m_DragPaths.size() == 1 ? Path::ToUtf8(ToDisk(m_DragPaths.front()).filename())
					: std::to_string(m_DragPaths.size()) + " items";
				m_Host.ShowStatus("Moved " + what + " to " + destination);
				m_Grid.ClearSelection();
				ScanFolders();
				ShowFolder(m_Grid.Path());
			}

			void Rename(int item, bool keepExtension = false) {
				if (size_t(item) >= m_Grid.Items.size()) return;
				const Kit::AssetItem asset = m_Grid.Items[size_t(item)];
				const auto filename = Path::FromUtf8(asset.Name);
				const auto suffix = keepExtension ? Path::ToUtf8(filename.extension()) : std::string();
				const auto initial = keepExtension ? Path::ToUtf8(filename.stem()) : asset.Name;
				m_Host.AskText("Rename", "New name of " + asset.Name + ":", initial, [this, asset, suffix](std::string name) {
					if (!name.empty() && !name.ends_with(suffix)) name += suffix;
					if (name.empty() || name == asset.Name || name.find_first_of("/\\:*?\"<>|") != std::string::npos) {
						if (name != asset.Name) m_Host.ShowStatus("'" + name + "' is not a file name", StatusTone::Warning);
						return;
					}
					const fs::path from = ToDisk(asset.Path), to = from.parent_path() / Path::FromUtf8(name);
					if (!MoveAssets({ { from, to } })) return;
					m_Host.ShowStatus("Renamed " + asset.Name + " to " + name);
					ScanFolders();
					ShowFolder(m_Grid.Path());
					for (size_t i = 0; i < m_Grid.Items.size(); ++i)
						if (m_Grid.Items[i].Name == name) { m_Grid.Select(int(i)); break; }
				});
			}

			void Delete(int item) {
				if (size_t(item) >= m_Grid.Items.size()) return;
				const Kit::AssetItem asset = m_Grid.Items[size_t(item)];
				const auto& context = m_Host.Context();
				if (context.IsEditingPrefab() && Within(Path::FromUtf8(context.EditPath()), ToDisk(asset.Path))) {
					m_Host.ShowStatus("Close the open prefab before deleting it.", StatusTone::Warning);
					return;
				}
#ifdef _WIN32
				const std::string where = "Move " + asset.Name + " to the Recycle Bin? Scenes and prefabs that use it will show it as missing.";
#else
				const std::string where = "Delete " + asset.Name + "? You can undo this deletion in Project.";
#endif
				auto remove = [this, asset] {
					const fs::path disk = ToDisk(asset.Path);
					auto change = BeginChange({ Path::ToUtf8(disk) }, "Delete Asset");
					if (!change) return;
					std::string error;
					if (!MoveToTrash(disk, error)) { m_Host.ShowStatus("Could not delete " + asset.Name + ": " + error, StatusTone::Error); return; }
					std::error_code code;
					if (fs::exists(MetaPath(disk), code)) MoveToTrash(MetaPath(disk), error);
					CommitChange(change);
					AssetRegistry::MarkDirty();
					Scripts::MarkDirty();
					m_Host.ShowStatus("Deleted " + asset.Name);
					ScanFolders();
					ShowFolder(m_Grid.Path());
				};
				// Preferences > Behavior > Confirm before deleting asset.
				if (Preferences::Get().ConfirmOnDeleteAsset) m_Host.Confirm("Delete " + asset.Name, where, "Delete", std::move(remove));
				else remove();
			}

			// The tile icon box (AssetGrid draws art at ArtShare of the tile), in steps of 8 so zooming makes few textures.
			float TileArt() const { return std::ceil(m_Grid.TileSize * m_Grid.ArtShare / 8) * 8; }

			uint64_t m_SliceEpoch = 0;
			std::unordered_set<int> m_Sheets, m_Attempted;
			std::unordered_set<std::string> m_OpenSheets;
			std::unordered_map<int, SpriteSlice> m_Slices;
			std::vector<std::pair<Key, int>> m_Folds;
			std::vector<int> m_OnScreenSlices;
			Kit::AssetGrid m_Grid;
			struct PreviewTile {
				size_t Item;
				std::string Path;
				bool Prefab;
				bool Visible = false;
			};
			PrefabThumbnailCache m_Prefabs{ ThumbnailOutput::RuntimeTexture };
			AssetPreview3DCache m_Models{ ThumbnailOutput::RuntimeTexture };
			std::vector<PreviewTile> m_Previews;
			std::vector<size_t> m_VisiblePreviews;
			bool m_Restoring = false;
			std::unordered_map<Key, std::string> m_DropFolders;
			std::vector<std::string> m_DragPaths;
			std::vector<fs::path> m_Clipboard;
			std::unordered_map<std::string, bool> m_Expanded;
			fs::file_time_type m_Stamp{};
			float m_Poll = 0, m_TileArt = 0;
			bool m_Scanned = false;
		};
	}

	std::unique_ptr<Panel> CreateProjectPanel(ShellHost& host) { return std::make_unique<ProjectPanel>(host); }
}
