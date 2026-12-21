#include "Systems/ImGuiEditorLayer.hpp"
#include "Editor/EditorPreferences.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Editor/LogSource.hpp"
#include "Gui/EditorIcons.hpp"
#include "Gui/EditorTheme.hpp"
#include "Gui/EditorUI.hpp"
#include "Core/Platform.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SpecialFolder.hpp"
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <optional>

namespace Funke {
	namespace {
		const char* GetLogLevelPrefix(Log::Level level) {
			if (level <= Log::Level::Info) return "[Info] ";
			if (level == Log::Level::Warn) return "[Warn] ";
			return "[Error] ";
		}

		// EditorIcons key matching the level — same icons as the filter buttons above the list.
		const char* GetLogLevelIconName(Log::Level level) {
			if (level <= Log::Level::Info) return "info";
			if (level == Log::Level::Warn) return "warning";
			return "error";
		}

		// Info lines stay body-text coloured (the row icon carries the level); only warnings/errors are tinted.
		ImVec4 GetLogLevelColor(Log::Level level) {
			if (level <= Log::Level::Info) return ImGui::GetStyleColorVec4(ImGuiCol_Text);
			if (level == Log::Level::Warn) return EditorUI::ToneColor(EditorUI::Tone::Warning);
			return EditorUI::ToneColor(EditorUI::Tone::Error);
		}

		// Log console view state. File-static so the panel's look can evolve without touching the layer header.
		std::string s_LogFilter;
		float s_LogDetailHeight = 0.0f; // 0 = default; set by dragging the splitter
		bool s_LogCollapse = false;
		// Clicking a row only selects it; the details pane opens on request (context menu, double-click).
		bool s_LogDetailsOpen = false;
		// Frame from which the list scrolls the selected row into view (-1 = none); one frame late so the
		// list has its final height once the details pane appears.
		int s_LogRevealSelectionFrame = -1;

		// The editor's own rotating log file ("{LocalAppData}/Funke/Logs/{exe}.log"), as Log::Initialize names it.
		std::filesystem::path GetEditorLogFilePath() {
			const std::string base = Path::GetSpecialFolderPath(SpecialFolder::LocalAppData);
			if (base.empty()) return {};
			const std::filesystem::path executable = Platform::GetExecutablePath();
			return Path::FromUtf8(base) / "Funke" / "Logs"
				/ ((executable.empty() ? std::filesystem::path("Funke") : executable.stem()).native() + std::filesystem::path(".log").native());
		}

		struct LogMessageParts {
			std::string_view Source;
			std::string_view Body;
		};

		LogMessageParts SplitLogMessage(std::string_view message) {
			if (!message.empty() && message.front() == '[') {
				const size_t end = message.find(']');
				if (end > 1 && end < 64 && message.substr(0, end).find('\n') == std::string_view::npos) {
					size_t bodyStart = end + 1;
					while (bodyStart < message.size() && message[bodyStart] == ' ') ++bodyStart;
					return { message.substr(1, end - 1), message.substr(bodyStart) };
				}
			}
			return { {}, message };
		}

		void DrawLogCell(std::string_view text, float width, const ImVec4& color) {
			text = text.substr(0, text.find_first_of("\r\n"));
			if (text.empty() || width <= 0.0f) return;
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			ImDrawList* drawList = ImGui::GetWindowDrawList();
			drawList->PushClipRect(pos, ImVec2(pos.x + width, pos.y + ImGui::GetTextLineHeight()), true);
			const char* end = text.data() + text.size();
			const bool truncated = ImGui::CalcTextSize(text.data(), end).x > width;
			if (truncated) {
				const float ellipsisWidth = ImGui::CalcTextSize("...").x;
				ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), std::max(1.0f, width - ellipsisWidth),
					0.0f, text.data(), end, &end);
				const float textWidth = ImGui::CalcTextSize(text.data(), end).x;
				drawList->AddText(ImVec2(pos.x + textWidth, pos.y), ImGui::GetColorU32(color), "...");
			}
			drawList->AddText(pos, ImGui::GetColorU32(color), text.data(), end);
			drawList->PopClipRect();
		}

		// Word-wraps text (explicit line breaks included) into at most maxLines lines; text past the last line ends in "...".
		void DrawLogText(ImVec2 pos, std::string_view text, float width, int maxLines, const ImVec4& color) {
			if (text.empty() || width <= 0.0f || maxLines <= 0) return;
			ImFont* font = ImGui::GetFont();
			const float fontSize = ImGui::GetFontSize();
			const float lineHeight = ImGui::GetTextLineHeight();
			const ImU32 col = ImGui::GetColorU32(color);
			ImDrawList* drawList = ImGui::GetWindowDrawList();
			drawList->PushClipRect(pos, ImVec2(pos.x + width, pos.y + lineHeight * static_cast<float>(maxLines)), true);
			const char* p = text.data();
			const char* const end = p + text.size();
			for (int line = 0; line < maxLines && p < end; ++line) {
				const char* lineEnd = std::find(p, end, '\n');
				const char* trimmedEnd = lineEnd > p && lineEnd[-1] == '\r' ? lineEnd - 1 : lineEnd;
				const char* wrap = font->CalcWordWrapPosition(fontSize, p, trimmedEnd, width);
				if (wrap <= p && p < trimmedEnd) wrap = p + ImTextCountUtf8BytesFromChar(p, trimmedEnd);
				// Paths have no spaces, so ImGui would cut them mid-name; break after their last separator that fits.
				if (wrap < trimmedEnd && wrap[-1] != ' ' && *wrap != ' ') {
					for (const char* sep = wrap - 1; sep > p; --sep) {
						if (*sep == ' ') break;
						if (*sep == '\\' || *sep == '/') { wrap = sep + 1; break; }
					}
				}
				const char* next = wrap >= trimmedEnd ? (lineEnd < end ? lineEnd + 1 : end) : wrap;
				while (next < end && next == wrap && *next == ' ') wrap = ++next;
				const ImVec2 at(pos.x, pos.y + lineHeight * static_cast<float>(line));
				if (line == maxLines - 1 && next < end) {
					// Last allowed line with more to come: fit what remains of it before an ellipsis.
					const float ellipsisWidth = ImGui::CalcTextSize("...").x;
					const char* fit = trimmedEnd;
					font->CalcTextSizeA(fontSize, std::max(1.0f, width - ellipsisWidth), 0.0f, p, trimmedEnd, &fit);
					const float textWidth = ImGui::CalcTextSize(p, fit).x;
					drawList->AddText(at, col, p, fit);
					drawList->AddText(ImVec2(at.x + textWidth, at.y), col, "...");
					break;
				}
				drawList->AddText(at, col, p, wrap >= trimmedEnd ? trimmedEnd : wrap);
				p = next;
			}
			drawList->PopClipRect();
		}

		void DrawLogSeverity(ImVec2 pos, float size, Log::Level level) {
			ImDrawList* drawList = ImGui::GetWindowDrawList();
			const uint64_t icon = EditorIcons::Get(GetLogLevelIconName(level), static_cast<int>(std::ceil(size)));
			if (icon) {
				drawList->AddImage(static_cast<ImTextureID>(static_cast<intptr_t>(icon)), pos,
					ImVec2(pos.x + size, pos.y + size), ImVec2(0, 1), ImVec2(1, 0));
			}
			else {
				drawList->AddText(pos, ImGui::GetColorU32(GetLogLevelColor(level)), level <= Log::Level::Info ? "i" : "!");
			}
		}

		EditorUI::Tone GetLogLevelTone(Log::Level level) {
			if (level <= Log::Level::Info) return EditorUI::Tone::Neutral;
			if (level == Log::Level::Warn) return EditorUI::Tone::Warning;
			return EditorUI::Tone::Error;
		}

		void LogLevelToggle(const char* id, const char* iconName, const char* label, int count, bool& shown, Log::Level level) {
			char tooltip[64];
			std::snprintf(tooltip, sizeof(tooltip), "%s %s (%d)", shown ? "Hide" : "Show", label, count);
			const std::string countText = count > 999 ? "999+" : std::to_string(count);
			const ImGuiStyle& style = ImGui::GetStyle();
			const float iconSize = ImGui::GetFontSize();
			const float height = ImGui::GetFrameHeight();
			const ImVec2 pos = ImGui::GetCursorScreenPos();
			const float width = iconSize + style.ItemInnerSpacing.x + ImGui::CalcTextSize(countText.c_str()).x + style.FramePadding.x * 2.0f;
			if (EditorUI::Button(id, shown ? EditorUI::ButtonVariant::Default : EditorUI::ButtonVariant::Ghost, ImVec2(width, height))) {
				shown = !shown;
			}
			EditorUI::Tooltip(tooltip);
			ImDrawList* drawList = ImGui::GetWindowDrawList();
			const ImVec2 iconPos(pos.x + style.FramePadding.x, pos.y + (height - iconSize) * 0.5f);
			const uint64_t icon = EditorIcons::Get(iconName, static_cast<int>(iconSize));
			if (icon) {
				drawList->AddImage(static_cast<ImTextureID>(static_cast<intptr_t>(icon)), iconPos,
					ImVec2(iconPos.x + iconSize, iconPos.y + iconSize), ImVec2(0, 1), ImVec2(1, 0),
					ImGui::GetColorU32(ImVec4(1, 1, 1, shown ? 1.0f : 0.35f)));
			}
			else {
				drawList->AddText(iconPos, ImGui::GetColorU32(GetLogLevelColor(level)), level <= Log::Level::Info ? "i" : "!");
			}
			const ImVec4 countColor = (!shown || count == 0) ? ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)
				: (level <= Log::Level::Info ? ImGui::GetStyleColorVec4(ImGuiCol_Text) : EditorUI::ToneColor(GetLogLevelTone(level)));
			drawList->AddText(ImVec2(iconPos.x + iconSize + style.ItemInnerSpacing.x, iconPos.y),
				ImGui::GetColorU32(countColor), countText.c_str());
		}
	}

	void ImGuiEditorLayer::DrainPendingLogEntries() {
		if (!m_LogDispatchState) {
			return;
		}

		std::vector<LogEntry> pendingEntries;
		{
			std::scoped_lock lock(m_LogDispatchState->Mutex);
			if (m_LogDispatchState->PendingEntries.empty()) {
				return;
			}

			pendingEntries.swap(m_LogDispatchState->PendingEntries);
		}

		for (LogEntry& entry : pendingEntries) {
			AppendLogEntry(std::move(entry));
		}
	}

	void ImGuiEditorLayer::AppendLogEntry(LogEntry entry) {
		if (auto location = LogSource::Resolve(entry.Message, entry.SourceFilePath, entry.SourceLine,
			entry.Message.starts_with("[ScriptCompiler]") || entry.Level >= Log::Level::Warn)) {
			entry.SourceFilePath = std::move(location->FilePath);
			entry.SourceIdentity = entry.SourceFilePath;
			entry.SourceLinkText = std::move(location->LinkText);
			entry.SourceLine = location->Line;
			entry.SourceLinkStart = location->MessageStart;
			entry.SourceLinkEnd = location->MessageEnd;
		} else entry.SourceFilePath.clear();

		m_LogEntries.push_back(std::move(entry));
		if (m_LogEntries.size() > 2000) {
			m_LogEntries.erase(m_LogEntries.begin(), m_LogEntries.begin() + 500);
			m_LogView.Reset();
			// The erase shifts every surviving entry down by 500; re-pin the selection to the same
			// log line (or drop it if that line was trimmed) so the highlight and Copy stay correct.
			if (m_SelectedLogIndex >= 0) {
				m_SelectedLogIndex = m_SelectedLogIndex >= 500 ? m_SelectedLogIndex - 500 : -1;
			}
		}
	}

	void ImGuiEditorLayer::ClearLogEntries() {
		m_LogEntries.clear();
		m_LogView.Reset();
		m_SelectedLogIndex = -1;
		if (m_LogDispatchState) {
			std::scoped_lock lock(m_LogDispatchState->Mutex);
			m_LogDispatchState->PendingEntries.clear();
		}
	}

	void ImGuiEditorLayer::RenderLogPanel() {
		DrainPendingLogEntries();
		if (!ImGui::Begin("Log")) {
			ImGui::End();
			return;
		}

		const ImGuiStyle& style = ImGui::GetStyle();
		const float fontSize = ImGui::GetFontSize();
		const float frameHeight = ImGui::GetFrameHeight();
		const float gap = style.ItemSpacing.x;
		const float followWidth = ImGui::CalcTextSize("Auto-scroll").x + style.FramePadding.x * 2.0f;
		const ImVec4 muted = ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
		const ImVec4 bodyColor = ImGui::GetStyleColorVec4(ImGuiCol_Text);
		const ImVec4 listSurface = style.Colors[ImGuiCol_ChildBg];
		const ImVec4 detailSurface = ImLerp(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_FrameBg], 0.35f);
		const ImVec4 headerSurface = ImLerp(style.Colors[ImGuiCol_WindowBg], style.Colors[ImGuiCol_FrameBg], 0.65f);
		const float regionBorder = std::max(1.0f, style.ChildBorderSize);
		const ImVec2 detailPadding(std::round(fontSize * 0.65f), std::round(fontSize * 0.45f));
		m_LogView.CountLevels(m_LogEntries);

		auto copyText = [this](const std::string& text) {
			if (text.empty()) return;
			ImGui::SetClipboardText(text.c_str());
			m_LogCopiedAt = ImGui::GetTime();
		};
		auto copyEntry = [&](const LogEntry& entry) {
			const std::string text = (entry.Timestamp.empty() ? "" : "[" + entry.Timestamp + "] ")
				+ GetLogLevelPrefix(entry.Level) + entry.Message;
			copyText(text);
		};
		auto countWidth = [&](int count) {
			return ImGui::CalcTextSize(count > 999 ? "999+" : std::to_string(count).c_str()).x;
		};
		bool scrollToEnd = m_LogScrollToEnd;
		m_LogScrollToEnd = false;
		bool copyVisible = false;
		EditorUI::BeginToolbar("##LogToolbar");
		const float toolbarWidth = ImGui::GetContentRegionAvail().x;
		const float levelsWidth = (fontSize + style.ItemInnerSpacing.x + style.FramePadding.x * 2.0f) * 3.0f + countWidth(m_LogView.InfoCount)
			+ countWidth(m_LogView.WarnCount) + countWidth(m_LogView.ErrorCount) + gap * 3.0f;
		const float actionsWidth = ImGui::CalcTextSize("Collapse").x + style.FramePadding.x * 2.0f
			+ frameHeight + gap * 3.0f + 7.0f;
		const bool showFollow = toolbarWidth > followWidth + frameHeight * 3.0f + gap * 2.0f;
		const float followReservedWidth = showFollow ? followWidth + gap : 0.0f;
		const bool showLevels = toolbarWidth > levelsWidth + followReservedWidth + frameHeight + gap + fontSize * 9.0f;
		const bool showActions = showLevels && toolbarWidth > levelsWidth + actionsWidth + followReservedWidth
			+ frameHeight + gap + fontSize * 12.0f;
		const float reservedWidth = frameHeight + gap + (showLevels ? levelsWidth : 0.0f)
			+ (showActions ? actionsWidth : 0.0f) + followReservedWidth;
		EditorUI::SearchField("##LogFilter", s_LogFilter, "Filter messages...",
			std::max(frameHeight, toolbarWidth - reservedWidth));
		if (showLevels) {
			ImGui::SameLine();
			LogLevelToggle("##FilterInfo", "info", "Info", m_LogView.InfoCount, m_ShowLogInfo, Log::Level::Info);
			ImGui::SameLine();
			LogLevelToggle("##FilterWarn", "warning", "Warnings", m_LogView.WarnCount, m_ShowLogWarn, Log::Level::Warn);
			ImGui::SameLine();
			LogLevelToggle("##FilterError", "error", "Errors", m_LogView.ErrorCount, m_ShowLogError, Log::Level::Error);
		}
		if (showActions) {
			EditorUI::ToolbarSeparator();
			if (EditorUI::ToggleButton("Collapse", s_LogCollapse, "Merge consecutive identical messages")) {
				s_LogCollapse = !s_LogCollapse;
			}
		}
		if (showFollow) {
			ImGui::SameLine();
			if (EditorUI::ToggleButton("Auto-scroll##LogToolbar", m_LogAutoScroll, "Follow new messages")) {
				m_LogAutoScroll = !m_LogAutoScroll;
				scrollToEnd = m_LogAutoScroll;
			}
		}
		if (showActions) {
			ImGui::SameLine();
			if (EditorUI::IconButton("##ClearLog", "delete", "Clear messages")) ClearLogEntries();
		}
		ImGui::SameLine();
		if (EditorUI::Button("...##LogOptions", EditorUI::ButtonVariant::Ghost, ImVec2(frameHeight, frameHeight))) {
			ImGui::OpenPopup("##LogOptionsMenu");
		}
		EditorUI::Tooltip("Console options");
		if (ImGui::BeginPopup("##LogOptionsMenu")) {
			ImGui::MenuItem("Info", nullptr, &m_ShowLogInfo);
			ImGui::MenuItem("Warnings", nullptr, &m_ShowLogWarn);
			ImGui::MenuItem("Errors", nullptr, &m_ShowLogError);
			ImGui::Separator();
			ImGui::MenuItem("Collapse repeats", nullptr, &s_LogCollapse);
			if (ImGui::MenuItem("Auto-scroll", nullptr, &m_LogAutoScroll)) scrollToEnd = m_LogAutoScroll;
			ImGui::MenuItem("Expand message details", nullptr, &m_LogDetailsExpanded);
			int lines = EditorPreferences::GetLogMessageLines();
			ImGui::SetNextItemWidth(fontSize * 6.0f);
			if (ImGui::SliderInt("Lines per message", &lines, 1, EditorPreferences::k_MaxLogMessageLines)) {
				EditorPreferences::SetLogMessageLines(lines);
			}
			EditorUI::Tooltip("Longer messages wrap up to this many lines and end in \"...\". Hover or open the details for the full text.");
			ImGui::Separator();
			copyVisible = ImGui::MenuItem("Copy all visible");
			if (ImGui::MenuItem("Clear messages")) ClearLogEntries();
			ImGui::EndPopup();
		}
		EditorUI::EndToolbar();

		const auto& rows = m_LogView.Update(m_LogEntries, s_LogFilter,
			{ m_ShowLogInfo, m_ShowLogWarn, m_ShowLogError, s_LogCollapse });
		const bool hasSelection = m_SelectedLogIndex >= 0 && m_LogView.Contains(m_SelectedLogIndex);
		const float availableHeight = ImGui::GetContentRegionAvail().y;
		const float footerHeight = availableHeight > frameHeight * 4.0f
			? fontSize + style.FramePadding.y * 2.0f + style.ItemSpacing.y : 0.0f;
		// The details pane is as tall as the user dragged it, at most half the panel; the list takes the rest.
		// The list always keeps a few rows (plus its footer) visible so the selected row stays in sight.
		// Rows share one height so the list clipper keeps working: as many lines as the preference allows, icon beside them.
		const int messageLines = EditorPreferences::GetLogMessageLines();
		const float iconSize = std::round(fontSize * (messageLines >= 2 ? 2.0f : 1.4f));
		const float rowContentHeight = std::max(ImGui::GetTextLineHeight() * static_cast<float>(messageLines), iconSize);
		const float rowHeight = rowContentHeight + fontSize * 0.35f * 2.0f;
		const float minListHeight = rowHeight * 4.0f + footerHeight + style.ItemSpacing.y;
		const float compactDetailHeight = frameHeight + detailPadding.y * 2.0f + regionBorder * 2.0f;
		const float maxDetailHeight = std::min(availableHeight * 0.5f, availableHeight - minListHeight);
		const float expandedDetailHeight = std::min(std::max(fontSize * 4.0f,
			s_LogDetailHeight > 0.0f ? s_LogDetailHeight : fontSize * 8.0f), maxDetailHeight);
		const bool showDetails = hasSelection && s_LogDetailsOpen && maxDetailHeight >= compactDetailHeight;
		const bool detailsExpanded = m_LogDetailsExpanded && expandedDetailHeight >= fontSize * 4.0f;
		const float detailHeight = showDetails ? (detailsExpanded ? expandedDetailHeight : compactDetailHeight) : 0.0f;
		const float listHeight = std::max(1.0f, availableHeight
			- (detailHeight > 0.0f ? detailHeight + style.ItemSpacing.y : 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
		ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, style.FrameRounding);
		ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, regionBorder);
		ImGui::PushStyleColor(ImGuiCol_ChildBg, listSurface);
		ImGui::BeginChild("##LogListRegion", ImVec2(0.0f, listHeight), ImGuiChildFlags_None,
			ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		ImGui::PopStyleVar(3);
		const float listWidth = ImGui::GetContentRegionAvail().x;
		const float tableHeight = std::max(1.0f, ImGui::GetContentRegionAvail().y - footerHeight);
		const bool showTime = listWidth >= fontSize * 24.0f;
		const bool showSource = listWidth >= fontSize * 34.0f;
		// Free-flowing rows: no header or grid, the message leads and source + time sit dimmed at the right edge.
		const ImGuiTableFlags tableFlags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_NoBordersInBody
			| ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_SizingStretchProp;
		ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(fontSize * 0.4f, fontSize * 0.35f));
		// The context menu opens inside this scope; it needs the theme's hover colors back.
		const ImVec4 themeHeaderColors[3] = { style.Colors[ImGuiCol_Header], style.Colors[ImGuiCol_HeaderHovered], style.Colors[ImGuiCol_HeaderActive] };
		ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_HeaderActive, ImVec4(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_TableBorderLight, ImVec4(0, 0, 0, 0));
		ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, style.Colors[ImGuiCol_Border]);
		if (ImGui::BeginTable("##LogEntries", 3, tableFlags, ImVec2(0.0f, tableHeight))) {
			ImGui::TableSetupColumn("##Severity", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize, iconSize + fontSize * 0.5f);
			ImGui::TableSetupColumn("##Message", ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("##Meta", ImGuiTableColumnFlags_WidthFixed | (showTime ? 0 : ImGuiTableColumnFlags_Disabled),
				fontSize * (showSource ? 12.0f : 5.0f));
			const bool wasAtBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - style.CellPadding.y;
			const bool scrollKey = ImGui::IsWindowFocused() && (ImGui::IsKeyPressed(ImGuiKey_PageUp)
				|| ImGui::IsKeyPressed(ImGuiKey_Home) || ImGui::IsKeyPressed(ImGuiKey_UpArrow));
			const bool scrollbarPressed = ImGui::IsMouseDown(ImGuiMouseButton_Left)
				&& ImGui::GetIO().MousePos.x >= ImGui::GetWindowPos().x + ImGui::GetWindowSize().x - style.ScrollbarSize;
			const bool scrollingAway = ImGui::GetScrollMaxY() > 0.0f && (scrollKey
				|| (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)
					&& (ImGui::GetIO().MouseWheel > 0.0f || (scrollbarPressed && !wasAtBottom))));
			if (scrollingAway) m_LogAutoScroll = false;
			const bool revealSelection = hasSelection && s_LogRevealSelectionFrame >= 0
				&& ImGui::GetFrameCount() >= s_LogRevealSelectionFrame;
			bool revealedSelection = false;
			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(rows.size()));
			if (revealSelection) {
				for (int rowIndex = 0; rowIndex < static_cast<int>(rows.size()); ++rowIndex) {
					if (m_SelectedLogIndex >= rows[rowIndex].Index && m_SelectedLogIndex <= rows[rowIndex].LastIndex) {
						clipper.IncludeItemByIndex(rowIndex);
						break;
					}
				}
			}
			while (clipper.Step()) {
				for (int rowIndex = clipper.DisplayStart; rowIndex < clipper.DisplayEnd; ++rowIndex) {
					const auto& row = rows[rowIndex];
					const LogEntry& entry = m_LogEntries[row.Index];
					const LogMessageParts parts = SplitLogMessage(entry.Message);
					const bool selected = hasSelection && m_SelectedLogIndex >= row.Index && m_SelectedLogIndex <= row.LastIndex;
					ImGui::PushID(row.Index);
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					const ImVec2 rowStart = ImGui::GetCursorScreenPos();
					const float iconOffset = std::max(0.0f, (ImGui::GetContentRegionAvail().x - iconSize) * 0.5f);
					if (ImGui::Selectable("##LogRow", selected, ImGuiSelectableFlags_SpanAllColumns
						| ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick,
						ImVec2(0.0f, rowContentHeight))) {
						m_SelectedLogIndex = row.Index;
						// Following new output would push the picked row out of view.
						if (row.LastIndex + 1 < static_cast<int>(m_LogEntries.size())) m_LogAutoScroll = false;
						if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
							if (!entry.SourceFilePath.empty()) ExternalEditor::OpenFile(entry.SourceFilePath, entry.SourceLine);
							else {
								s_LogDetailsOpen = true;
								s_LogRevealSelectionFrame = ImGui::GetFrameCount() + 1;
							}
						}
					}
					if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) m_SelectedLogIndex = row.Index;
					const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_NoNavOverride);
					const bool focused = ImGui::IsItemFocused();
					const bool rowSelected = m_SelectedLogIndex >= row.Index && m_SelectedLogIndex <= row.LastIndex;
					if (revealSelection && rowSelected && !revealedSelection) {
						ImGui::ScrollToRect(ImGui::GetCurrentWindow(), ImRect(ImVec2(rowStart.x, rowStart.y - style.CellPadding.y),
							ImVec2(rowStart.x + 1.0f, rowStart.y + rowContentHeight + style.CellPadding.y)), ImGuiScrollFlags_KeepVisibleEdgeY);
						revealedSelection = true;
					}
					if (rowSelected || hovered || focused) {
						const ImGuiTable* table = ImGui::GetCurrentTable();
						const float inset = std::max(1.0f, fontSize * 0.1f);
						const ImVec2 min(table->WorkRect.Min.x + inset, rowStart.y - style.CellPadding.y + inset);
						const ImVec2 max(table->WorkRect.Max.x - inset, rowStart.y + rowContentHeight + style.CellPadding.y - inset);
						ImGui::TablePushBackgroundChannel();
						ImDrawList* drawList = ImGui::GetWindowDrawList();
						const ImVec4 fill = rowSelected ? EditorTheme::Colors::RowSelection(ImGui::IsItemActive())
							: ImGui::GetStyleColorVec4(ImGuiCol_FrameBgHovered);
						drawList->AddRectFilled(min, max, ImGui::GetColorU32(fill), style.FrameRounding);
						if (focused) drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_NavCursor), style.FrameRounding);
						ImGui::TablePopBackgroundChannel();
					}
					if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
						const ImVec2 workSize = ImGui::GetWindowViewport()->WorkSize;
						const float tooltipWidth = std::max(1.0f, std::min(fontSize * 40.0f, workSize.x * 0.8f) - style.WindowPadding.x * 2.0f);
						const float tooltipHeight = std::max(1.0f, std::min(fontSize * 16.0f, workSize.y * 0.6f) - style.WindowPadding.y * 2.0f);
						const ImVec2 textSize = ImGui::CalcTextSize(entry.Message.c_str(), nullptr, false, tooltipWidth);
						const bool clipped = textSize.y > tooltipHeight;
						if (ImGui::BeginTooltip()) {
							if (clipped) {
								const char* hint = "Preview truncated. Right-click > Open Details for the full message.";
								const float hintHeight = ImGui::CalcTextSize(hint, nullptr, false, tooltipWidth).y;
								const float previewHeight = std::max(1.0f, tooltipHeight - hintHeight - style.ItemSpacing.y);
								ImGui::BeginChild("##LogTooltipPreview", ImVec2(tooltipWidth, previewHeight), ImGuiChildFlags_None,
									ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
								ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + tooltipWidth);
								ImGui::TextUnformatted(entry.Message.c_str());
								ImGui::PopTextWrapPos();
								ImGui::EndChild();
								ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + tooltipWidth);
								ImGui::TextDisabled("%s", hint);
								ImGui::PopTextWrapPos();
							}
							else {
								ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + tooltipWidth);
								ImGui::TextUnformatted(entry.Message.c_str());
								ImGui::PopTextWrapPos();
							}
							ImGui::EndTooltip();
						}
					}
					DrawLogSeverity(ImVec2(rowStart.x + iconOffset, rowStart.y + (rowContentHeight - iconSize) * 0.5f), iconSize, entry.Level);
					if (ImGui::TableSetColumnIndex(2)) {
						std::string meta(showSource ? parts.Source : std::string_view());
						if (!meta.empty() && !entry.Timestamp.empty()) meta += "   ";
						meta += entry.Timestamp;
						const float metaAvail = ImGui::GetContentRegionAvail().x - style.ScrollbarSize * 0.5f;
						const float metaWidth = std::min(metaAvail, ImGui::CalcTextSize(meta.c_str()).x);
						ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, metaAvail - metaWidth));
						DrawLogCell(meta, metaWidth, muted);
						// DrawLogCell only paints; the moved cursor needs an item behind it.
						ImGui::Dummy(ImVec2(std::max(0.0f, metaWidth), ImGui::GetTextLineHeight()));
					}
					ImGui::TableSetColumnIndex(1);
					const float messageWidth = ImGui::GetContentRegionAvail().x;
					const std::string repeats = row.Count > 1 ? "x" + std::to_string(row.Count) : std::string();
					const float repeatWidth = repeats.empty() ? 0.0f : ImGui::CalcTextSize(repeats.c_str()).x;
					DrawLogText(ImGui::GetCursorScreenPos(), showSource ? parts.Body : std::string_view(entry.Message),
						messageWidth - (repeats.empty() ? 0.0f : repeatWidth + gap), messageLines, bodyColor);
					if (!repeats.empty()) {
						ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, messageWidth - repeatWidth));
						ImGui::TextColored(muted, "%s", repeats.c_str());
					}
					ImGui::PopID();
				}
			}
			if (rows.empty()) {
				ImGui::TableNextRow();
				ImGui::TableSetColumnIndex(1);
				ImGui::TextColored(muted, "%s", m_LogEntries.empty() ? "No messages" : "No messages match the filter");
			}
			if (revealSelection) s_LogRevealSelectionFrame = -1;
			if (!revealedSelection && (scrollToEnd || (m_LogAutoScroll && !scrollingAway))) ImGui::SetScrollY(ImGui::GetCursorPosY());
			if (ImGui::BeginPopupContextWindow("##LogTextCtx")) {
				ImGui::PushStyleColor(ImGuiCol_Header, themeHeaderColors[0]);
				ImGui::PushStyleColor(ImGuiCol_HeaderHovered, themeHeaderColors[1]);
				ImGui::PushStyleColor(ImGuiCol_HeaderActive, themeHeaderColors[2]);
				const bool canUseSelection = m_SelectedLogIndex >= 0 && m_SelectedLogIndex < static_cast<int>(m_LogEntries.size());
				const LogEntry* contextEntry = canUseSelection ? &m_LogEntries[m_SelectedLogIndex] : nullptr;
				if (ImGui::MenuItem("Open Details", nullptr, false, canUseSelection)) {
					s_LogDetailsOpen = true;
					m_LogDetailsExpanded = true;
					s_LogRevealSelectionFrame = ImGui::GetFrameCount() + 1;
				}
				if (ImGui::MenuItem("Open Source File", nullptr, false, contextEntry && !contextEntry->SourceFilePath.empty())) {
					ExternalEditor::OpenFile(contextEntry->SourceFilePath, contextEntry->SourceLine);
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Copy Selected", nullptr, false, canUseSelection)) copyEntry(*contextEntry);
				if (ImGui::MenuItem("Copy All Visible")) copyVisible = true;
				ImGui::Separator();
				const std::filesystem::path logFile = GetEditorLogFilePath();
				std::error_code ec;
				const bool logFileExists = !logFile.empty() && std::filesystem::exists(logFile, ec);
				if (ImGui::MenuItem("Open Log File", nullptr, false, logFileExists)) Platform::OpenPath(logFile);
				if (ImGui::MenuItem(Platform::RevealInFileManagerLabel(), nullptr, false, logFileExists)) Platform::RevealInFileManager(logFile);
				ImGui::PopStyleColor(3);
				ImGui::EndPopup();
			}
			ImGui::EndTable();
		}
		ImGui::PopStyleColor(5);
		ImGui::PopStyleVar();
		if (footerHeight > 0.0f) {
			const ImVec2 pos = ImGui::GetWindowPos();
			const ImVec2 size = ImGui::GetWindowSize();
			const float footerY = size.y - footerHeight;
			ImGui::GetWindowDrawList()->AddLine(ImVec2(pos.x + regionBorder, pos.y + footerY),
				ImVec2(pos.x + size.x - regionBorder, pos.y + footerY), ImGui::GetColorU32(ImGuiCol_Border));
			ImGui::SetCursorPos(ImVec2(detailPadding.x, footerY + style.FramePadding.y));
			const int visibleCount = static_cast<int>(m_LogView.VisibleIndices().size());
			ImGui::TextColored(muted, "%d messages", visibleCount);
			if (s_LogCollapse) {
				ImGui::SameLine();
				ImGui::TextColored(muted, " / %d rows", static_cast<int>(rows.size()));
			}
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();

		if (detailHeight > 0.0f && m_SelectedLogIndex >= 0) {
			if (detailsExpanded) {
				// Drag the gap between list and details to resize them.
				ImGui::SetCursorPosY(ImGui::GetCursorPosY() - style.ItemSpacing.y);
				const ImVec2 gripMin = ImGui::GetCursorScreenPos();
				ImGui::InvisibleButton("##LogDetailSplitter", ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x), style.ItemSpacing.y));
				const bool gripActive = ImGui::IsItemActive();
				if (gripActive) s_LogDetailHeight = expandedDetailHeight - ImGui::GetIO().MouseDelta.y;
				if (gripActive || ImGui::IsItemHovered()) {
					ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
					const float y = std::floor(gripMin.y + style.ItemSpacing.y * 0.5f);
					ImGui::GetWindowDrawList()->AddLine(ImVec2(gripMin.x, y), ImVec2(gripMin.x + ImGui::GetItemRectSize().x, y),
						ImGui::GetColorU32(gripActive ? ImGuiCol_SeparatorActive : ImGuiCol_SeparatorHovered), 2.0f);
				}
				ImGui::SetCursorPosY(ImGui::GetCursorPosY() - style.ItemSpacing.y);
			}
			LogEntry& selected = m_LogEntries[m_SelectedLogIndex];
			const LogMessageParts parts = SplitLogMessage(selected.Message);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, detailPadding);
			ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, style.FrameRounding);
			ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, regionBorder);
			ImGui::PushStyleColor(ImGuiCol_ChildBg, detailSurface);
			ImGui::BeginChild("##LogDetails", ImVec2(0.0f, detailHeight),
				ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
			ImGui::PopStyleColor();
			ImGui::PopStyleVar(3);
			const ImVec2 detailPos = ImGui::GetWindowPos();
			const float detailWidth = ImGui::GetWindowSize().x;
			const float headerBottom = ImGui::GetCursorScreenPos().y + frameHeight + detailPadding.y;
			ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(detailPos.x + regionBorder, detailPos.y + regionBorder),
				ImVec2(detailPos.x + detailWidth - regionBorder, headerBottom), ImGui::GetColorU32(headerSurface),
				style.FrameRounding, ImDrawFlags_RoundCornersTop);
			const float right = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
			const bool hasSource = !selected.SourceFilePath.empty();
			const float detailActionsWidth = frameHeight * (hasSource ? 3.0f : 2.0f) + gap * (hasSource ? 2.0f : 1.0f);
			ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
			if (EditorUI::IconButton("##ExpandLogDetails", GetLogLevelIconName(selected.Level),
				detailsExpanded ? "Collapse message details" : "Expand message details", true, true)) {
				m_LogDetailsExpanded = !detailsExpanded;
			}
			ImGui::SameLine();
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + style.FramePadding.y);
			const float headingWidth = std::max(0.0f, right - detailActionsWidth - gap - ImGui::GetCursorPosX());
			const float timeWidth = ImGui::CalcTextSize(selected.Timestamp.c_str()).x;
			const bool showDetailTime = headingWidth > timeWidth + fontSize * 5.0f;
			const std::string_view sourceLabel = parts.Source.empty() ? std::string_view("Message") : parts.Source;
			const float sourceWidth = std::min(ImGui::CalcTextSize(sourceLabel.data(), sourceLabel.data() + sourceLabel.size()).x,
				std::max(0.0f, headingWidth - (showDetailTime ? timeWidth + gap : 0.0f)));
			DrawLogCell(sourceLabel, sourceWidth, bodyColor);
			ImGui::Dummy(ImVec2(sourceWidth, fontSize));
			if (showDetailTime) {
				ImGui::SameLine();
				ImGui::TextColored(muted, "%s", selected.Timestamp.c_str());
			}
			ImGui::SameLine(std::max(ImGui::GetCursorPosX(), right - detailActionsWidth));
			if (hasSource) {
				if (EditorUI::IconButton("##OpenLogSource", "link", "Open source file")) {
					ExternalEditor::OpenFile(selected.SourceFilePath, selected.SourceLine);
				}
				ImGui::SameLine();
			}
			if (EditorUI::IconButton("##CopyLogDetails", "copy", "Copy message")) copyEntry(selected);
			ImGui::SameLine();
			const bool closeDetails = EditorUI::IconButton("##CloseLogDetails", "clear", "Close message details");
			ImGui::PopStyleColor();
			if (detailsExpanded) {
				ImGui::GetWindowDrawList()->AddLine(ImVec2(detailPos.x + regionBorder, headerBottom),
					ImVec2(detailPos.x + detailWidth - regionBorder, headerBottom), ImGui::GetColorU32(ImGuiCol_Border));
				ImGui::SetCursorPosY(headerBottom - detailPos.y + detailPadding.y);
				if (hasSource) {
					DrawLogCell(selected.SourceLinkText, ImGui::GetContentRegionAvail().x, muted);
					ImGui::Dummy(ImVec2(0.0f, fontSize));
				}
				else {
					ImGui::TextColored(muted, "No source location available");
				}
				ImGui::PushID(m_SelectedLogIndex);
				ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
				ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
				ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, style.FramePadding.y));
				ImGui::InputTextMultiline("##MessageText", selected.Message.data() + selected.Message.size() - parts.Body.size(), parts.Body.size() + 1,
					ImVec2(-1.0f, std::max(frameHeight, ImGui::GetContentRegionAvail().y)),
					ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap);
				ImGui::PopStyleVar(2);
				ImGui::PopStyleColor();
				ImGui::PopID();
			}
			ImGui::EndChild();
			if (closeDetails) s_LogDetailsOpen = false;
		}

		if (copyVisible) {
			std::string text;
			for (int index : m_LogView.VisibleIndices()) {
				const LogEntry& entry = m_LogEntries[index];
				if (!entry.Timestamp.empty()) text += "[" + entry.Timestamp + "] ";
				text += std::string(GetLogLevelPrefix(entry.Level)) + entry.Message + "\n";
			}
			copyText(text);
		}
		if (m_LogCopiedAt >= 0.0) {
			const ImVec2 pos = ImGui::GetWindowPos();
			EditorUI::DrawToast("Copied", "copy", static_cast<float>(ImGui::GetTime() - m_LogCopiedAt),
				ImVec2(pos.x + ImGui::GetWindowWidth() * 0.5f, ImGui::GetCursorStartPos().y + pos.y));
		}
		ImGui::End();
	}
}
