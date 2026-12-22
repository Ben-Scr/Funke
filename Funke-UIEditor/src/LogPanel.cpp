// Log panel: the engine log in the kit's LogList (level toggles with counts, filter, Collapse, Clear), fed with only
// the lines that arrived since the last frame.
#include "Panels.hpp"
#include "Preferences.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Editor/LogSource.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SpecialFolder.hpp"

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <filesystem>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;

		constexpr Key k_Column = k_LogFirst, k_Splitter = k_Column + 1, k_Details = k_Column + 2, k_Header = k_Column + 3,
			k_Heading = k_Column + 4, k_Location = k_Column + 5, k_Message = k_Column + 100, k_Expand = k_Column + 10,
			k_Source = k_Column + 12, k_Copy = k_Column + 14, k_Close = k_Column + 16;

		std::string Timestamp(const Kit::LogEntry& entry) {
			const auto time = int64_t(entry.Time) % 86400;
			char stamp[16];
			std::snprintf(stamp, sizeof(stamp), "%02d:%02d:%02d", int(time / 3600), int(time / 60 % 60), int(time % 60));
			return stamp;
		}

		std::string FormatEntry(const Kit::LogEntry& entry) {
			const char* level = entry.Level == Kit::LogLevel::Error ? "Error" : entry.Level == Kit::LogLevel::Warning ? "Warn" : "Info";
			return "[" + Timestamp(entry) + "] [" + level + "] [" + entry.Source + "] " + entry.Message;
		}

		Kit::LogLevel LevelOf(Log::Level level) {
			if (level >= Log::Level::Error) return Kit::LogLevel::Error;
			return level == Log::Level::Warn ? Kit::LogLevel::Warning : Kit::LogLevel::Info;
		}

		class LogPanel final : public Panel {
		public:
			explicit LogPanel(ShellHost& host) : Panel(host), m_List(k_LogListFirst) {
				m_List.Changed = [this] { m_Host.Invalidate(); };
				m_List.EditorLayout = true;
				m_List.RowHeight = 50;
				m_List.FontSize = 15;
				m_List.ToolbarHeight = 44;
				m_List.FilterWidth = 300;
				m_List.EntrySelected = [this](size_t) { m_CachedEntry = -1; };
				m_List.EntryActivated = [this](size_t entry) {
					if (entry >= m_List.Entries().size()) return;
					if (const auto location = SourceOf(m_List.Entries()[entry]))
						ExternalEditor::OpenFile(location->FilePath, location->Line);
					else OpenDetails();
				};
				m_List.EntryContextMenu = [this](size_t entry, float x, float y) { OpenEntryMenu(entry, x, y); };
				m_List.MoreRequested = [this](float x, float y) { OpenMoreMenu(x, y); };
			}

			void Build(WidgetTree& tree, Key content) override {
				Widget column = MakeWidget(k_Column, content, Kind::Column);
				column.Background = m_Host.Palette().PanelFill();
				tree.Add(column);
				const int lines = Preferences::Get().LogMessageLines;
				m_List.RowHeight = lines == 1 ? 34.f : 10.f + 20.f * lines;
				m_List.Build(tree, k_Column);
				if (m_Open && m_Height >= 170) {
					if (const auto* entry = Selected()) BuildDetails(tree, *entry);
				}
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
				if (e.Id == k_Splitter) {
					if (e.Type == UI::EventType::PointerDown && document.ClaimPointer(k_Splitter)) {
						m_Dragging = true;
						m_DragStart = e.Y + DetailHeight();
					} else if (e.Type == UI::EventType::PointerMove && m_Dragging) {
						m_RequestedHeight = std::clamp(m_DragStart - e.Y, 85.f, std::max(85.f, m_Height * .5f));
						m_Host.Invalidate();
					} else if (e.Type == UI::EventType::PointerUp || e.Type == UI::EventType::Cancel) m_Dragging = false;
					return true;
				}
				if (e.Type == UI::EventType::Click) {
					if (e.Id == k_Close) { m_Open = false; m_Host.Invalidate(); return true; }
					if (e.Id == k_Expand) { ToggleExpanded(); return true; }
					if (e.Id == k_Copy || e.Id == k_Source) {
						if (const auto* entry = Selected()) {
							if (e.Id == k_Copy) CopySelected(*entry);
							else if (m_Location) ExternalEditor::OpenFile(m_Location->FilePath, m_Location->Line);
						}
						return true;
					}
				}
				// Clear empties the engine buffer too, so the lines do not come back.
				if (e.Id == m_List.ClearKey() && e.Type == UI::EventType::Click) ClearAll();
				return m_List.HandleEvent(document, e);
			}

			void Update(Document& document, float dt) override {
				LogBuffer& logs = m_Host.Context().GetLogs();
				const uint64_t revision = logs.GetRevision();
				if (revision != m_Seen) {
					// Every Push bumps the revision by one, so the difference is the number of new lines.
					const uint64_t fresh = revision > m_Seen ? revision - m_Seen : 0;
					m_Seen = revision;
					for (const LogLine& line : logs.Snapshot(size_t(std::min<uint64_t>(fresh, 2000)))) {
						// "[Tag] text": the tag is the source column, as the editor's log shows it.
						std::string_view text = line.Text, source = line.Source == Log::Type::Client ? "Game" : "Engine";
						if (const size_t close = text.find("] "); text.starts_with('[') && close != std::string_view::npos && close < 48) {
							source = text.substr(1, close - 1);
							text.remove_prefix(close + 2);
						}
						m_List.Add(LevelOf(line.Level), text, source, line.Time + ClockOffset(), line.SourceFile, line.SourceLine);
					}
					m_Host.Invalidate();
				}
				Rect bounds;
				if (document.GetBounds(k_Column, bounds) && (bounds.Height != m_Height || bounds.Width != m_Width)) {
					m_Height = bounds.Height;
					m_Width = bounds.Width;
					if (m_Open) m_Host.Invalidate();
				}
				if (document.GetBounds(k_Splitter, bounds)) document.SetCursor(k_Splitter, UI::Cursor::ResizeVertical);
				m_List.Update(document, dt);
				if (m_Reveal && document.GetBounds(k_Details, bounds)) {
					m_List.RevealSelection();
					m_Reveal = false;
				}
			}

			void Apply(const Kit::Palette& palette) override {
				m_List.Apply(palette);
				// The editor's log level icons, in their own colors, drawn as large as the rows show them.
				const float size = std::min(m_List.RowHeight - 20, m_List.FontSize * 1.8f);
				m_List.LevelIcons[0] = EditorIcons::Get("info", size, Kit::Icons::Info);
				m_List.LevelIcons[1] = EditorIcons::Get("warning", size, Kit::Icons::Warning);
				m_List.LevelIcons[2] = EditorIcons::Get("error", size, Kit::Icons::Error);
				m_List.SearchIcon = EditorIcons::Get("search", m_List.FontSize, Kit::Icons::Search);
				m_List.ClearIcon = EditorIcons::Get("delete", m_List.FontSize, Kit::Icons::Trash);
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				parts.emplace_back("log.filter", m_List.FilterKey());
				parts.emplace_back("log.clear", m_List.ClearKey());
				parts.emplace_back("log.collapse", m_List.CollapseKey());
				parts.emplace_back("log.info", m_List.LevelKey(Kit::LogLevel::Info));
				parts.emplace_back("log.warnings", m_List.LevelKey(Kit::LogLevel::Warning));
				parts.emplace_back("log.errors", m_List.LevelKey(Kit::LogLevel::Error));
				parts.emplace_back("log.follow", m_List.AutoScrollKey());
				parts.emplace_back("log.more", m_List.MoreKey());
				parts.emplace_back("log.details", k_Details);
				parts.emplace_back("log.resize", k_Splitter);
				parts.emplace_back("log.expand", k_Expand);
				parts.emplace_back("log.source", k_Source);
				parts.emplace_back("log.copy", k_Copy);
				parts.emplace_back("log.close", k_Close);
				for (size_t row = 0; row < std::min<size_t>(m_List.VisibleCount(), 3); ++row) parts.emplace_back("log.row" + std::to_string(row), m_List.RowKey(row));
			}

			bool RunCommand(std::string_view command) override {
				if (command == "log.more") {
					Rect b;
					if (m_Host.Context().GetDocument()->GetBounds(m_List.MoreKey(), b)) OpenMoreMenu(b.X, b.Y + b.Height);
					return true;
				}
				if (command == "log.rowmenu") {
					Rect b;
					auto& doc = *m_Host.Context().GetDocument();
					if (m_List.VisibleCount() && doc.GetBounds(m_List.RowKey(0), b))
						m_List.HandleEvent(doc, { m_List.RowKey(0), UI::EventType::ContextMenu, 0, 0, b.X + 80, b.Y + b.Height * .5f });
					return true;
				}
				if (!command.starts_with("log.filter")) return false;
				m_List.SetFilter(command.size() > 11 ? command.substr(11) : std::string_view());
				return true;
			}

		private:
			// Lines carry seconds since startup; the list shows the time of day, as the editor's log does.
			double ClockOffset() {
				if (m_ClockOffset < 0) {
					const std::time_t now = std::time(nullptr);
					std::tm local{};
#ifdef _WIN32
					localtime_s(&local, &now);
#else
					localtime_r(&now, &local);
#endif
					m_ClockOffset = std::max(0.0, double(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec) - double(Time::GetRealtimeSinceStartup()));
				}
				return m_ClockOffset;
			}

			void ClearAll() {
				m_CachedEntry = -1;
				m_Open = m_Reveal = m_Dragging = false;
				m_Host.Context().GetLogs().Clear();
				m_Seen = m_Host.Context().GetLogs().GetRevision();
			}

			static void Copy(const std::string& text) {
				if (Window* window = Application::GetWindow()) window->SetClipboardString(text);
			}

			static std::optional<LogSource::Location> SourceOf(const Kit::LogEntry& entry) {
				return LogSource::Resolve(entry.Message, entry.SourceFile, entry.SourceLine,
					entry.Level != Kit::LogLevel::Info || entry.Source == "ScriptCompiler");
			}

			const Kit::LogEntry* Selected() const {
				const int selected = m_List.SelectedEntry();
				const auto& matches = m_List.MatchingEntries();
				if (selected < 0 || !std::binary_search(matches.begin(), matches.end(), size_t(selected))) return nullptr;
				return &m_List.Entries()[size_t(selected)];
			}

			void OpenDetails() {
				m_Open = m_Expanded = m_Reveal = true;
				m_CachedEntry = -1;
				m_Host.Invalidate();
			}

			void ToggleExpanded() {
				m_Expanded = !m_Expanded;
				m_Reveal = true;
				m_Host.Invalidate();
			}

			float DetailHeight() const { return m_Expanded ? std::min(m_RequestedHeight, m_Height * .5f) : 34.f; }

			void BuildDetails(WidgetTree& tree, const Kit::LogEntry& entry) {
				const auto& palette = m_Host.Palette();
				if (m_CachedEntry != m_List.SelectedEntry()) {
					m_Location = SourceOf(entry);
					m_CachedEntry = m_List.SelectedEntry();
				}
				if (m_Expanded) {
					auto grip = MakeWidget(k_Splitter, k_Column, Kind::Box);
					grip.Height = 6;
					grip.Background = m_Dragging ? palette.Accent : palette.Line;
					grip.Options = PointerEvents;
					tree.Add(grip, {}, "Resize message details");
				}
				auto pane = MakeWidget(k_Details, k_Column, Kind::Column);
				pane.Height = DetailHeight();
				pane.Background = palette.PanelFill();
				pane.Options = ClipChildren;
				tree.Add(pane);
				auto bar = MakeWidget(k_Header, k_Details, Kind::Row);
				bar.Height = 34;
				bar.Padding = 3;
				bar.Gap = 4;
				bar.Background = palette.Surface;
				tree.Add(bar);
				auto button = [&](Key id, Kit::Icon icon, const char* tip, uint32_t color) {
					auto b = MakeWidget(id, k_Header, Kind::Button);
					b.Width = b.Height = 28;
					b.BorderWidth = -1;
					b.Padding = 0;
					b.Radius = 5;
					Kit::AddTip(tree, b, {}, tip, tip);
					Kit::AddIcon(tree, id + 1, id, icon, 16, color);
				};
				const auto color = entry.Level == Kit::LogLevel::Error ? palette.Error :
					entry.Level == Kit::LogLevel::Warning ? palette.Warning : palette.Text;
				button(k_Expand, m_List.LevelIcons[size_t(entry.Level)], m_Expanded ? "Collapse message details" : "Expand message details", color);
				auto heading = MakeLabel(k_Heading, k_Header, palette.Text, 14);
				heading.Width = 0;
				tree.Add(heading, entry.Source + (m_Width > 270 ? "    " + Timestamp(entry) : ""));
				if (m_Location) button(k_Source, EditorIcons::Get("link", 16, Kit::Icons::File), "Open source file", palette.Text);
				button(k_Copy, EditorIcons::Get("copy", 16, Kit::Icons::Copy), "Copy message", palette.Text);
				button(k_Close, Kit::Icons::Close, "Close message details", palette.Text);
				if (!m_Expanded) return;
				auto location = MakeLabel(k_Location, k_Details, palette.MutedText, 13);
				location.Height = 23;
				location.Width = 0;
				location.Padding = 6;
				tree.Add(location, m_Location ? m_Location->LinkText : "No source location available");
				// A fresh field per selection starts at the top and keeps text selection local to the message.
				auto message = MakeWidget(k_Message + Key(m_List.SelectedEntry()), k_Details, Kind::TextField);
				message.Options = Multiline | ReadOnly;
				message.Foreground = palette.Text;
				message.Background = palette.PanelFill();
				message.Padding = 6;
				message.FontSize = 15;
				message.BorderWidth = -1;
				message.Overflow = TextOverflow::Wrap;
				tree.Add(message, entry.Message);
			}

			void CopySelected(const Kit::LogEntry& entry) {
				Copy(FormatEntry(entry));
				m_Host.ShowStatus("Copied the message with source and time");
			}

			void AddLogActions(std::vector<Kit::MenuItem>& items) {
				items.emplace_back("Copy All Visible", [this] {
					std::string text;
					for (const auto i : m_List.MatchingEntries()) text += FormatEntry(m_List.Entries()[i]) + "\n";
					if (text.empty()) return;
					Copy(text);
					m_Host.ShowStatus("Copied " + std::to_string(m_List.MatchingEntries().size()) + " messages");
				}).Enabled = !m_List.MatchingEntries().empty();
				items.emplace_back("Clear", [this] { m_List.Clear(); ClearAll(); m_Host.Invalidate(); }).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				items.push_back(Kit::MenuItem::Sep());
				const auto base = Path::GetSpecialFolderPath(SpecialFolder::LocalAppData);
				const auto exe = Platform::GetExecutablePath();
				auto file = Path::FromUtf8(base) / "Funke" / "Logs" / (exe.empty() ? std::filesystem::path("Funke") : exe.stem());
				file += ".log";
				std::error_code ec;
				const bool available = !base.empty() && std::filesystem::is_regular_file(file, ec);
				items.emplace_back("Open Log File", [file] { Platform::OpenPath(file); }).Enabled = available;
				items.emplace_back(Platform::RevealInFileManagerLabel(), [file] { Platform::RevealInFileManager(file); }).Enabled = available;
			}

			void OpenEntryMenu(size_t entry, float x, float y) {
				if (entry >= m_List.Entries().size()) return;
				const Kit::LogEntry e = m_List.Entries()[entry];
				std::vector<Kit::MenuItem> items;
				items.emplace_back("Open Details", [this] { OpenDetails(); });
				// Capture the resolved location, as new messages may trim or reorder the visible list.
				const auto location = SourceOf(e);
				auto& open = items.emplace_back("Open Source File", [location] {
					if (location) ExternalEditor::OpenFile(location->FilePath, location->Line);
				});
				open.Enabled = location.has_value();
				if (location && location->Line) open.Shortcut = "Line " + std::to_string(location->Line);
				open.Glyph = EditorIcons::Get("ui_script", 16, Kit::Icons::File);
				if (location) items.emplace_back("Copy " + location->LinkText, [this, location] {
					Copy(location->FilePath + (location->Line ? ":" + std::to_string(location->Line) : ""));
					m_Host.ShowStatus("Copied the source location");
				});
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Copy Message", [this, e] { Copy(e.Message); m_Host.ShowStatus("Copied the message"); })
					.Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				items.emplace_back("Copy with Source and Time", [this, e] { CopySelected(e); });
				items.push_back(Kit::MenuItem::Sep());
				AddLogActions(items);
				m_Host.OpenContextMenu(std::move(items), x, y);
			}

			void OpenMoreMenu(float x, float y) {
				std::vector<Kit::MenuItem> items;
				const auto check = [&](std::string text, bool on, std::function<void()> run) {
					Kit::MenuItem& item = items.emplace_back(std::move(text), std::move(run));
					item.Checkable = true;
					item.Checked = on;
				};
				check("Messages", m_List.ShowInfo, [this] { m_List.SetLevelShown(Kit::LogLevel::Info, !m_List.ShowInfo); });
				check("Warnings", m_List.ShowWarnings, [this] { m_List.SetLevelShown(Kit::LogLevel::Warning, !m_List.ShowWarnings); });
				check("Errors", m_List.ShowErrors, [this] { m_List.SetLevelShown(Kit::LogLevel::Error, !m_List.ShowErrors); });
				items.push_back(Kit::MenuItem::Sep());
				check("Collapse", m_List.Collapse, [this] { m_List.SetCollapse(!m_List.Collapse); });
				check("Auto-scroll", m_List.AutoScroll, [this] { m_List.SetAutoScroll(!m_List.AutoScroll); });
				check("Expand message details", m_Expanded, [this] { ToggleExpanded(); });
				auto& lines = items.emplace_back("Lines per message");
				for (int n = 1; n <= Preferences::k_MaxLogMessageLines; ++n) {
					auto& option = lines.Items.emplace_back(std::to_string(n), [this, n] {
						Preferences::Get().LogMessageLines = n;
						Preferences::Changed();
						m_List.RevealSelection();
						m_Host.Invalidate();
					});
					option.Checkable = true;
					option.Checked = Preferences::Get().LogMessageLines == n;
				}
				items.push_back(Kit::MenuItem::Sep());
				AddLogActions(items);
				m_Host.OpenContextMenu(std::move(items), std::max(0.f, x - 200), y);
			}

			Kit::LogList m_List;
			std::optional<LogSource::Location> m_Location;
			int m_CachedEntry = -1;
			float m_Height = 0, m_Width = 0, m_RequestedHeight = 124, m_DragStart = 0;
			bool m_Open = false, m_Expanded = true, m_Dragging = false, m_Reveal = false;
			uint64_t m_Seen = 0;
			double m_ClockOffset = -1;
		};
	}

	std::unique_ptr<Panel> CreateLogPanel(ShellHost& host) { return std::make_unique<LogPanel>(host); }
}
