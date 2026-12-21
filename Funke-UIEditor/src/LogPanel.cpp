// Log panel: the engine log in the kit's LogList (level toggles with counts, filter, Collapse, Clear), fed with only
// the lines that arrived since the last frame.
#include "Panels.hpp"

#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Editor/LogSource.hpp"

#include <ctime>

#include <algorithm>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;

		constexpr Key k_Column = k_LogFirst, k_ToolbarFirst = k_LogFirst + 1000;

		Kit::LogLevel LevelOf(Log::Level level) {
			if (level >= Log::Level::Error) return Kit::LogLevel::Error;
			return level == Log::Level::Warn ? Kit::LogLevel::Warning : Kit::LogLevel::Info;
		}

		class LogPanel final : public Panel {
		public:
			explicit LogPanel(ShellHost& host) : Panel(host), m_List(k_LogListFirst) {
				m_List.Changed = [this] { m_Host.Invalidate(); };
				// The editor's Log: filter, level counts, Collapse, Auto-scroll, trash and "..." in one bar; rows with a
				// large level icon and up to two lines; an "N messages" footer. Measured at 125 %.
				m_List.EditorLayout = true;
				m_List.RowHeight = 50;
				m_List.FontSize = 15;
				m_List.ToolbarHeight = 44;
				m_List.FilterWidth = 300;
				m_List.EntryActivated = [this](size_t entry) {
					if (entry >= m_List.Entries().size()) return;
					if (const auto location = SourceOf(m_List.Entries()[entry]))
						ExternalEditor::OpenFile(location->FilePath, location->Line);
					else m_Host.ShowStatus("No local source file found for this message", StatusTone::Warning);
				};
				m_List.EntryContextMenu = [this](size_t entry, float x, float y) { OpenEntryMenu(entry, x, y); };
				m_List.MoreRequested = [this](float x, float y) { OpenMoreMenu(x, y); };
			}

			void Build(WidgetTree& tree, Key content) override {
				Widget column = MakeWidget(k_Column, content, Kind::Column);
				column.Background = m_Host.Palette().PanelFill();
				tree.Add(column);
				m_List.Build(tree, k_Column);
			}

			bool HandleEvent(Document& document, const UI::Event& e) override {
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
				m_List.Update(document, dt);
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
					if (m_List.VisibleCount() && m_Host.Context().GetDocument()->GetBounds(m_List.RowKey(0), b))
						OpenEntryMenu(m_List.VisibleEntry(0), b.X + 80, b.Y + b.Height * .5f);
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

			void OpenEntryMenu(size_t entry, float x, float y) {
				if (entry >= m_List.Entries().size()) return;
				const Kit::LogEntry e = m_List.Entries()[entry];
				std::vector<Kit::MenuItem> items;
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
				items.emplace_back("Copy with Source and Time", [this, e] {
					Copy("[" + e.Source + "] " + e.Message);
					m_Host.ShowStatus("Copied the message");
				});
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Clear", [this] { m_List.Clear(); ClearAll(); m_Host.Invalidate(); }).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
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
				check("Auto-scroll", m_List.AutoScroll, [this] { m_List.AutoScroll = !m_List.AutoScroll; m_Host.Invalidate(); });
				items.push_back(Kit::MenuItem::Sep());
				items.emplace_back("Copy All Messages", [this] {
					std::string text;
					for (size_t i = 0; i < m_List.VisibleCount(); ++i) text += m_List.Entries()[m_List.VisibleEntry(i)].Message + "\n";
					Copy(text);
					m_Host.ShowStatus("Copied " + std::to_string(m_List.VisibleCount()) + " messages");
				}).Glyph = EditorIcons::Get("copy", 16, Kit::Icons::Copy);
				items.emplace_back("Clear", [this] { m_List.Clear(); ClearAll(); m_Host.Invalidate(); }).Glyph = EditorIcons::Get("delete", 16, Kit::Icons::Trash);
				m_Host.OpenContextMenu(std::move(items), std::max(0.f, x - 200), y);
			}

			Kit::LogList m_List;
			uint64_t m_Seen = 0;
			double m_ClockOffset = -1;
		};
	}

	std::unique_ptr<Panel> CreateLogPanel(ShellHost& host) { return std::make_unique<LogPanel>(host); }
}
