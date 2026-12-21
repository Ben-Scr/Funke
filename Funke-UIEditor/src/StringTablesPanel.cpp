#include "ToolWidgets.hpp"
#include "Gui/StringTableIndex.hpp"
#include "Undo/AssetFileHistory.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <chrono>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;
		namespace fs = std::filesystem;
		enum : Key {
			Viewport = k_StringsFirst, Root, Actions, Language, NewLanguage, SaveFile, Reload, UndoFile, RedoFile, Space,
			NewForm, Code, DisplayName, Create, Cancel, Filter, Search, MissingOnly, Body, Left, Header, KeyTitle,
			TextTitle, List, Stack, Right, EditTitle, EditRow, RenameField, Rename, Remove, TextTitleRight, Translation,
			Hint, AddRow, NewKey, AddKey, Status, EmptyList, Separator, Empty, Rows = k_StringsFirst + 100
		};
		constexpr float k_RowHeight = 29;
		using Clock = std::chrono::steady_clock;

		class Tables final : public StringTablesPanel {
		public:
			using StringTablesPanel::StringTablesPanel;

			bool Dirty() const override { return m_Table.IsDirty(); }

			bool Save() override {
				if (!Dirty()) return true;
				const bool ok = m_Table.Save(m_History);
				if (ok) {
					m_Restore.clear();
					m_Index.Scan(m_Directory);
					m_Host.ShowStatus("Saved " + Path::ToUtf8(m_Table.Path().filename()));
				} else m_Host.ShowStatus(m_Table.Error(), StatusTone::Error);
				m_Host.Invalidate();
				return ok;
			}

			void History(bool redo) {
				if (Dirty() || !(redo ? m_History.CanRedo() : m_History.CanUndo())) return;
				try {
					const auto file = m_Table.Path();
					m_Host.ShowStatus((redo ? "Redo: " : "Undo: ") + (redo ? m_History.Redo() : m_History.Undo()));
					ReloadTable();
					if (!redo && file != m_Table.Path()) m_Restore = file;
					if (redo && std::ranges::find(m_Index.Files(), m_Restore) != m_Index.Files().end()) {
						Open(m_Restore);
						m_Restore.clear();
					}
				} catch (const std::exception& e) { m_Host.ShowStatus(e.what(), StatusTone::Error); }
			}

			void Update(Document& doc, float) override {
				if (!m_Host.IsPanelShown("StringTables") || m_Directory.empty()) return;
				ScrollMetrics metrics;
				if (doc.GetScroll(List, metrics) && (metrics.Offset != m_Offset || metrics.Viewport != m_Height)) {
					m_Offset = metrics.Offset;
					m_Height = metrics.Viewport;
					m_Host.Invalidate();
				}
				if (Clock::now() < m_NextScan) return;
				const auto revision = m_Table.Revision();
				const bool conflict = m_Table.HasConflict();
				const bool changed = m_Index.Scan(m_Directory);
				m_Table.Refresh();
				if (revision != m_Table.Revision()) Select({}, {});
				if (m_Table.Path().empty() && !m_Index.Files().empty()) Open(m_Index.Files().front());
				m_NextScan = Clock::now() + std::chrono::seconds(1);
				if (changed || revision != m_Table.Revision() || conflict != m_Table.HasConflict()) m_Host.Invalidate();
			}

			void Build(WidgetTree& tree, Key content) override {
				const auto& p = m_Host.Palette();
				ToolWidgets ui{ tree, p };
				ui.Workspace(Viewport, Root, content);
				if (m_Directory.empty()) {
					const auto& assets = m_Host.Context().GetPaths().Assets;
					if (assets.empty()) {
						BuildEmptyState(tree, Empty, Root, p, Kit::Icons::List, "No project open", "Open a project to edit translations.");
						return;
					}
					m_Directory = Path::FromUtf8(assets) / "Localization";
					m_History.Initialize(m_Directory.parent_path());
					ReloadTable();
				}
				const auto& files = m_Index.Files();
				ui.Group(Actions, Root, Kind::Row, 30);
				auto language = MakeWidget(Language, Actions, Kind::Dropdown);
				language.Width = 142;
				language.Accent = p.Accent;
				language.Padding = 8;
				language.Background = p.Surface;
				language.Foreground = p.Text;
				language.FontSize = 14;
				language.Radius = p.IsPill() ? 15.f : 6.f;
				std::string choices;
				for (size_t i = 0; i < files.size(); ++i) {
					if (i) choices += '\n';
					choices += Path::ToUtf8(files[i].stem());
					if (files[i] == m_Table.Path()) language.Value = float(i);
				}
				if (Dirty() || files.empty() || m_Creating) {
					language.Options = Disabled;
					language.Value = 0;
					choices = m_Table.Path().empty() ? "No language" : Path::ToUtf8(m_Table.Path().stem());
				}
				tree.Add(language, choices, "Language", Dirty() ? "Save or reload before switching languages." : "Choose the language to edit");
				ui.Button(NewLanguage, Actions, "+ Language", 100, "Add a language", !Dirty() && !m_Creating);
				tree.Add(MakeWidget(Space, Actions, Kind::Spacer));
				ui.Button(UndoFile, Actions, "Undo", 60, "Undo the last saved string table change", !Dirty() && m_History.CanUndo());
				ui.Button(RedoFile, Actions, "Redo", 60, "Redo the last string table change", !Dirty() && m_History.CanRedo());
				ui.Button(Reload, Actions, "Reload", 68, "Reload from disk and discard unsaved changes", !m_Table.Path().empty());
				ui.Button(SaveFile, Actions, "Save", 76, "Save this language and reload translations (Ctrl+S)", Dirty() && !m_Table.HasConflict(), true);
				if (m_Creating) {
					ui.Group(NewForm, Root, Kind::Row, 30);
					ui.Field(Code, NewForm, m_Code, "Language code, e.g. fr", 160);
					ui.Field(DisplayName, NewForm, m_Name, "Display name, e.g. Français");
					ui.Button(Cancel, NewForm, "Cancel", 76, "Cancel language creation");
					ui.Button(Create, NewForm, "Create", 80, "Start a new language table", !m_Code.empty(), true);
				}
				if (m_Creating || !m_Table.IsValid()) {
					BuildEmptyState(tree, Empty, Root, p, EditorIcons::Get("translate", 28, Kit::Icons::List),
						m_Creating ? "New language" : "No language open",
						m_Creating ? "Enter a language code and display name above." : "Choose a language or add one to start translating.");
				} else {
					ui.Group(Filter, Root, Kind::Row, 30, 14);
					ui.Field(Search, Filter, m_Search, "Search keys or translations...");
					ui.Check(MissingOnly, Filter, "Missing only", m_Missing, 118, "Show only keys without a translation in this language");
					ui.Group(Body, Root, Kind::Row, 0, 14);
					ui.Group(Left, Body, Kind::Column);
					ui.Group(Header, Left, Kind::Row, 22);
					ui.Label(KeyTitle, Header, "  Key", p.MutedText);
					ui.Label(TextTitle, Header, "Translation", p.MutedText);
					BuildList(ui);
					ui.Group(AddRow, Left, Kind::Row, 30);
					ui.Field(NewKey, AddRow, m_NewKey, "New key, e.g. menu.play");
					ui.Button(AddKey, AddRow, "Add Key", 82, "Add a key to this language (Enter)", !m_NewKey.empty());
					auto divider = MakeWidget(Separator, Body, Kind::Box);
					divider.Width = 1;
					divider.Background = p.Line;
					tree.Add(divider);
					ui.Group(Right, Body, Kind::Column);
					if (m_Selected.empty()) {
						BuildEmptyState(tree, Empty, Right, p, Kit::Icons::List, "No key selected", "Choose a key to edit its translation.");
					} else {
						const bool present = m_Table.Strings()->FindMember(m_Selected) != nullptr;
						ui.Label(EditTitle, Right, "Key", p.MutedText);
						ui.Group(EditRow, Right, Kind::Row, 30);
						ui.Field(RenameField, EditRow, m_Rename, "Key");
						ui.Button(Rename, EditRow, "Rename", 76, "Rename this key in the current language", present && !m_Rename.empty() && m_Rename != m_Selected);
						ui.Button(Remove, EditRow, "Delete", 68, "Remove this translation from the current language", present, false, p.Error);
						ui.Label(TextTitleRight, Right, "Translation", p.MutedText);
						ui.Field(Translation, Right, m_Text, "Enter a translation...", 0, true);
						ui.Label(Hint, Right, "Rename and delete affect this language only. Missing keys fall back to English or the first available language.", p.MutedText, 0, 13, true);
					}
				}
				std::string status = m_Table.Error();
				const bool error = !status.empty();
				if (!error) {
					if (m_Table.IsValid()) status = std::to_string(m_Index.Total()) + (m_Index.Total() == 1 ? " key" : " keys") + "    ·    " + std::to_string(m_Index.Missing()) + " missing";
					else status = "Assets/Localization";
					if (Dirty()) status += "    ·    Unsaved changes";
					for (const auto& issue : m_Index.Diagnostics()) status += "    ·    " + issue;
				}
				ui.Label(Status, Root, status, error ? p.Error : m_Index.Diagnostics().empty() ? p.MutedText : p.Warning);
			}

			bool HandleEvent(Document& doc, const UI::Event& e) override {
				if (e.Id < Root || e.Id >= k_TreeFirst) return false;
				if (e.Type == UI::EventType::Edited) {
					std::string_view text;
					if (!doc.GetText(e.Id, text)) return false;
					switch (e.Id) {
					case Search: m_Search = text; ResetList(); break;
					case NewKey: m_NewKey = text; break;
					case RenameField: m_Rename = text; break;
					case Code: m_Code = text; break;
					case DisplayName: m_Name = text; break;
					case Translation: m_Text = text; m_Table.Set(m_Selected, m_Text); break;
					default: return false;
					}
				} else if (e.Id == MissingOnly && e.Type == UI::EventType::Change) {
					m_Missing = e.Value > .5f;
					ResetList();
				} else if (e.Id == Language && e.Type == UI::EventType::Change && !Dirty()) {
					if (size_t(e.Value) < m_Index.Files().size()) Open(m_Index.Files()[size_t(e.Value)]);
				} else if (e.Type == UI::EventType::Click || e.Type == UI::EventType::Submitted) {
					if (e.Type == UI::EventType::Click && (e.Id == NewKey || e.Id == RenameField || e.Id == DisplayName)) return false;
					switch (e.Id) {
					case NewLanguage: m_Creating = true; m_Focus = Code; break;
					case Cancel:
						m_Creating = false;
						if (!m_Table.Error().empty()) ReloadTable();
						break;
					case DisplayName: case Create:
						if (!Dirty() && m_Table.Create(m_Directory, m_Code, m_Name)) {
							m_Creating = false;
							m_Code.clear(); m_Name.clear();
							Select({}, {});
							ResetList();
							m_Focus = NewKey;
						}
						break;
					case SaveFile: Save(); break;
					case Reload:
						if (Dirty()) m_Host.Confirm("Discard changes?", "Reload the language from disk and lose unsaved translations?", "Reload", [this] { ReloadTable(); });
						else ReloadTable();
						break;
					case UndoFile: case RedoFile: History(e.Id == RedoFile); break;
					case NewKey: case AddKey:
						if (m_NewKey.empty() || !m_Table.Strings()) break;
						if (m_Table.Strings()->FindMember(m_NewKey)) m_Host.ShowStatus("That key already exists.", StatusTone::Warning);
						else if (m_Table.Set(m_NewKey, "")) {
							Select(m_NewKey, {});
							m_NewKey.clear();
							m_Search.clear(); m_Missing = false;
							m_Focus = Translation;
						}
						break;
					case Rename: case RenameField:
						if (m_Table.Rename(m_Selected, m_Rename)) m_Selected = m_Rename;
						break;
					case Remove:
						m_Host.Confirm("Delete " + m_Selected, "Remove this translation from the current language?", "Delete", [this] {
							m_Table.Remove(m_Selected);
							Select({}, {});
							m_Host.Invalidate();
						});
						break;
					default:
						if (e.Id < Rows) return false;
						const size_t i = (e.Id - Rows) / 4;
						const auto& rows = m_Index.Rows(m_Table, m_Search, m_Missing);
						if (i < rows.size()) Select(rows[i].Key, rows[i].Text);
					}
				} else return false;
				m_Host.Invalidate();
				return true;
			}

			void AfterRebuild() override {
				if (m_Focus) { m_Host.Context().GetDocument()->SetFocus(m_Focus); m_Focus = 0; }
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				for (const auto& [name, id] : std::initializer_list<std::pair<const char*, Key>>{
					{"language", Language}, {"new", NewLanguage}, {"code", Code}, {"name", DisplayName}, {"create", Create},
					{"key", NewKey}, {"add", AddKey}, {"text", Translation}, {"save", SaveFile}, {"missing", MissingOnly},
					{"search", Search}, {"rename", RenameField}, {"undo", UndoFile}, {"redo", RedoFile}, {"reload", Reload} })
					parts.emplace_back(std::string("strings:") + name, id);
			}

		private:
			void ResetList() {
				m_Offset = 0;
				m_Host.Context().GetDocument()->SetScroll(List, 0);
			}

			void Select(const std::string& key, const std::string& text) {
				m_Selected = m_Rename = key;
				m_Text = text;
			}

			void Open(const fs::path& file) {
				m_Table.Open(file);
				Select({}, {});
				ResetList();
			}

			void ReloadTable() {
				m_Index.Scan(m_Directory);
				const auto file = m_Table.Path();
				if (std::ranges::find(m_Index.Files(), file) != m_Index.Files().end()) Open(file);
				else if (!m_Index.Files().empty()) Open(m_Index.Files().front());
				else { m_Table = {}; Select({}, {}); }
				m_NextScan = Clock::now() + std::chrono::seconds(1);
				m_Host.Invalidate();
			}

			void BuildList(ToolWidgets& ui) {
				const auto& rows = m_Index.Rows(m_Table, m_Search, m_Missing);
				const auto& p = ui.Colors;
				ui.Group(List, Left, Kind::Scroll, 0, 0);
				if (rows.empty()) {
					ui.Label(EmptyList, List, m_Index.Total() ? "No matching keys" : "Add a key below to get started.", p.MutedText);
					return;
				}
				ListRange range;
				GetListRange(m_Height, m_Offset, uint32_t(rows.size()), k_RowHeight, 3, range);
				ui.Group(Stack, List, Kind::Stack, range.ContentHeight, 0);
				for (auto i = range.First; i < range.End; ++i) {
					const auto& entry = rows[i];
					const Key id = Rows + Key(i) * 4;
					const bool selected = m_Selected == entry.Key;
					auto button = MakeWidget(id, Stack, Kind::Button);
					button.Y = i * k_RowHeight;
					button.Height = k_RowHeight;
					button.Background = selected ? Kit::Fade(p.Accent, 0x58) : 1;
					button.Radius = 6;
					button.Padding = 5;
					button.BorderWidth = -1;
					ui.Tree.Add(button, {}, entry.Key);
					ui.Group(id + 1, id, Kind::Row, 0, 8);
					ui.Label(id + 2, id + 1, entry.Key, p.Text);
					ui.Label(id + 3, id + 1, entry.Missing ? "Missing" : entry.Text.empty() ? "(empty)" : entry.Text.substr(0, entry.Text.find('\n')),
						entry.Missing ? p.Warning : selected ? p.Text : p.MutedText);
				}
			}

			StringTableIndex m_Index;
			StringTableDocument m_Table;
			AssetFileHistory m_History;
			fs::path m_Directory, m_Restore;
			Clock::time_point m_NextScan{};
			std::string m_Search, m_Code, m_Name, m_NewKey, m_Rename, m_Selected, m_Text;
			bool m_Missing = false, m_Creating = false;
			float m_Offset = 0, m_Height = 600;
			Key m_Focus = 0;
		};
	}

	std::unique_ptr<StringTablesPanel> CreateStringTablesPanel(ShellHost& host) { return std::make_unique<Tables>(host); }
}
