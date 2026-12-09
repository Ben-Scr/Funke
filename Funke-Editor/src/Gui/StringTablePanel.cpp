#include "Gui/StringTablePanel.hpp"
#include "Gui/EditorUI.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <imgui.h>

namespace Funke {
	void StringTablePanel::Shutdown() {
		m_History.Clear(); m_Directory.clear(); m_Document = {}; m_Selected.clear(); m_Text.clear();
	}
	void StringTablePanel::Scan() {
		m_Files.clear(); m_Keys.clear(); m_Diagnostics.clear();
		std::map<std::string, std::filesystem::path> codes;
		std::error_code ec;
		for (const auto& file : File::ListFiles(m_Directory, false, ec)) {
			auto extension = Path::ToUtf8(file.extension());
			std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (extension != ".json") continue;
			m_Files.push_back(file);
		}
		std::sort(m_Files.begin(), m_Files.end());
		for (const auto& file : m_Files) {
			StringTableDocument doc;
			if (!doc.Open(file)) { m_Diagnostics.push_back(Path::ToUtf8(file.filename()) + ": " + doc.Error()); continue; }
			Json::Value root;
			Json::TryParseUnique(File::ReadAllText(Path::ToUtf8(file)), root);
			std::string code = Path::ToUtf8(file.stem());
			if (const auto* meta = root.FindMember("meta"))
				if (const auto* value = meta->FindMember("code"); value && !value->AsStringOr().empty()) code = value->AsStringOr();
			if (!codes.emplace(code, file).second) m_Diagnostics.push_back("Duplicate language code: " + code);
			for (const auto& [key, value] : doc.Strings()->GetObject()) m_Keys.insert(key);
		}
		m_Document.Refresh();
		m_NextScan = std::chrono::steady_clock::now() + std::chrono::seconds(1);
	}
	void StringTablePanel::Render(bool* open) {
		if (!open || !*open) return;
		EditorUI::NextWindowDefaultSize();
		if (!ImGui::Begin("String Tables", open)) { ImGui::End(); return; }
		const auto* project = ProjectManager::GetCurrentProject();
		if (!project) { EditorUI::EmptyState("No project open.", "Open a project to edit translations."); ImGui::End(); return; }
		const auto directory = Path::FromUtf8(project->RootDirectory) / "Assets" / "Localization";
		if (directory != m_Directory) {
			Shutdown(); m_Directory = directory; m_History.Initialize(directory.parent_path()); Scan();
		}
		if (std::chrono::steady_clock::now() >= m_NextScan) {
			const auto before = m_Document.Strings() ? Json::Stringify(*m_Document.Strings()) : std::string{};
			Scan();
			if (!m_Document.IsDirty() && m_Document.Strings() && before != Json::Stringify(*m_Document.Strings())) m_Selected.clear();
		}
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();
		auto selectKey = [&](const std::string& key, const std::string& text) {
			m_Selected = key;
			m_Text.assign(std::max<size_t>(text.size() + 1, 256), 0);
			std::memcpy(m_Text.data(), text.data(), text.size());
			std::snprintf(m_RenameKey, sizeof(m_RenameKey), "%s", key.c_str());
		};

		// ── Toolbar: language, file actions, filter ─────────────────────
		EditorUI::BeginToolbar("##StringTableToolbar");
		ImGui::BeginDisabled(m_Document.IsDirty());
		ImGui::SetNextItemWidth(em * 11.0f);
		if (EditorUI::BeginCombo("##Language", m_Document.Path().empty() ? "No language" : Path::ToUtf8(m_Document.Path().stem()).c_str())) {
			for (const auto& file : m_Files) if (ImGui::Selectable(Path::ToUtf8(file.stem()).c_str(), file == m_Document.Path())) {
				m_Document.Open(file); m_Selected.clear();
			}
			EditorUI::EndCombo();
		}
		EditorUI::Tooltip(m_Document.IsDirty() ? "Save or reload before switching languages." : "Language file being edited");
		ImGui::SameLine();
		if (EditorUI::IconButton("##NewLanguage", "plus", "Add a language")) ImGui::OpenPopup("##NewLanguagePopup");
		ImGui::EndDisabled();
		if (ImGui::BeginPopup("##NewLanguagePopup")) {
			ImGui::TextDisabled("New language");
			ImGui::SetNextItemWidth(em * 14.0f);
			ImGui::InputTextWithHint("##Code", "Code, e.g. fr", m_NewCode, sizeof(m_NewCode));
			ImGui::SetNextItemWidth(em * 14.0f);
			ImGui::InputTextWithHint("##Name", "Display name, e.g. Français", m_NewName, sizeof(m_NewName));
			ImGui::BeginDisabled(!*m_NewCode);
			if (EditorUI::Button("Create", EditorUI::ButtonVariant::Primary, ImVec2(em * 14.0f, 0.0f))) {
				m_Document.Create(m_Directory, m_NewCode, m_NewName); m_Selected.clear();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::EndPopup();
		}
		EditorUI::ToolbarSeparator();
		ImGui::BeginDisabled(!m_Document.IsDirty() || !m_Document.IsValid() || m_Document.HasConflict());
		if (EditorUI::Button("Save", EditorUI::ButtonVariant::Primary)) { m_Document.Save(m_History); Scan(); }
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(m_Document.Path().empty());
		if (EditorUI::IconButton("##Reload", "reset", "Reload from disk and discard unsaved edits")) { m_Document.Open(m_Document.Path()); m_Selected.clear(); Scan(); }
		ImGui::EndDisabled();
		ImGui::BeginDisabled(m_Document.IsDirty());
		ImGui::SameLine(); ImGui::BeginDisabled(!m_History.CanUndo());
		if (EditorUI::IconButton("##Undo", "undo", "Undo the last saved change")) { try { m_Status = m_History.Undo(); m_Selected.clear(); Scan(); } catch (const std::exception& e) { m_Status = e.what(); } }
		ImGui::EndDisabled(); ImGui::SameLine(); ImGui::BeginDisabled(!m_History.CanRedo());
		if (EditorUI::IconButton("##Redo", "redo", "Redo")) { try { m_Status = m_History.Redo(); m_Selected.clear(); Scan(); } catch (const std::exception& e) { m_Status = e.what(); } }
		ImGui::EndDisabled(); ImGui::EndDisabled();
		EditorUI::ToolbarSeparator();
		const float missingWidth = ImGui::CalcTextSize("Missing only").x + style.FramePadding.x * 2.0f;
		EditorUI::SearchField("##search", m_Search, sizeof(m_Search), "Search keys or translations...",
			std::max(em * 6.0f, ImGui::GetContentRegionAvail().x - missingWidth - style.ItemSpacing.x));
		ImGui::SameLine();
		if (EditorUI::ToggleButton("Missing only", m_MissingOnly, "Show only keys without a translation in this language")) m_MissingOnly = !m_MissingOnly;
		EditorUI::EndToolbar();

		if (!m_Status.empty()) EditorUI::StatusText(EditorUI::Tone::Neutral, m_Status.c_str());
		if (!m_Document.Error().empty()) EditorUI::StatusText(EditorUI::Tone::Error, m_Document.Error().c_str());
		for (const auto& message : m_Diagnostics) EditorUI::StatusText(EditorUI::Tone::Warning, message.c_str());

		const auto* strings = m_Document.Strings();
		if (!strings) {
			EditorUI::EmptyState("No language file open", "Pick a language in the toolbar or add one with +.");
			ImGui::End();
			return;
		}
		std::set<std::string> keys = m_Keys;
		for (const auto& [key, value] : strings->GetObject()) keys.insert(key);
		const auto missing = std::count_if(keys.begin(), keys.end(), [&](const auto& key) { return !strings->FindMember(key); });

		// ── Body: key list left, editor for the selected key right ─────
		const float footerHeight = ImGui::GetTextLineHeightWithSpacing();
		if (ImGui::BeginTable("##StringTableBody", 2, ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV,
			ImVec2(0.0f, -footerHeight))) {
			ImGui::TableSetupColumn("##List", ImGuiTableColumnFlags_WidthStretch, 0.58f);
			ImGui::TableSetupColumn("##Editor", ImGuiTableColumnFlags_WidthStretch, 0.42f);
			ImGui::TableNextRow();

			ImGui::TableSetColumnIndex(0);
			const float addRowHeight = ImGui::GetFrameHeightWithSpacing();
			if (ImGui::BeginTable("##Keys", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable
				| ImGuiTableFlags_BordersInnerV, ImVec2(0.0f, -addRowHeight))) {
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch, 0.45f);
				ImGui::TableSetupColumn("Translation", ImGuiTableColumnFlags_WidthStretch, 0.55f);
				ImGui::TableHeadersRow();
				for (const auto& key : keys) {
					const auto* value = strings->FindMember(key);
					const std::string text = value ? value->AsStringOr() : std::string{};
					if (m_MissingOnly && value) continue;
					if (*m_Search && key.find(m_Search) == std::string::npos && text.find(m_Search) == std::string::npos) continue;
					ImGui::PushID(key.c_str());
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					if (ImGui::Selectable(key.c_str(), m_Selected == key, ImGuiSelectableFlags_SpanAllColumns)) selectKey(key, text);
					ImGui::TableSetColumnIndex(1);
					if (!value) ImGui::TextColored(EditorUI::ToneColor(EditorUI::Tone::Warning), "Missing");
					else if (text.empty()) ImGui::TextDisabled("(empty)");
					else {
						// One line per row: a multi-line translation shows its first line.
						const size_t lineEnd = text.find('\n');
						ImGui::TextUnformatted(text.c_str(), lineEnd == std::string::npos ? nullptr : text.c_str() + lineEnd);
					}
					ImGui::PopID();
				}
				ImGui::EndTable();
			}
			const float addWidth = ImGui::CalcTextSize("Add Key").x + style.FramePadding.x * 2.0f;
			ImGui::SetNextItemWidth(std::max(em * 4.0f, ImGui::GetContentRegionAvail().x - addWidth - style.ItemSpacing.x));
			const bool addByEnter = ImGui::InputTextWithHint("##NewKey", "New key, e.g. menu.play", m_NewKey, sizeof(m_NewKey),
				ImGuiInputTextFlags_EnterReturnsTrue);
			ImGui::SameLine();
			ImGui::BeginDisabled(!*m_NewKey);
			if ((EditorUI::Button("Add Key") || addByEnter) && *m_NewKey) {
				if (strings->FindMember(m_NewKey)) m_Status = "That key already exists.";
				else { m_Document.Set(m_NewKey, ""); selectKey(m_NewKey, ""); m_NewKey[0] = '\0'; m_Status.clear(); }
			}
			ImGui::EndDisabled();

			ImGui::TableSetColumnIndex(1);
			if (m_Selected.empty()) {
				EditorUI::EmptyState("No key selected", "Select a key on the left to edit its translation.");
			}
			else {
				const float deleteWidth = ImGui::CalcTextSize("Delete").x + style.FramePadding.x * 2.0f;
				const float renameWidth = ImGui::CalcTextSize("Rename").x + style.FramePadding.x * 2.0f;
				ImGui::TextDisabled("Key");
				ImGui::SetNextItemWidth(std::max(em * 4.0f,
					ImGui::GetContentRegionAvail().x - deleteWidth - renameWidth - style.ItemSpacing.x * 2.0f));
				ImGui::InputText("##RenameKey", m_RenameKey, sizeof(m_RenameKey));
				ImGui::SameLine();
				ImGui::BeginDisabled(!*m_RenameKey || m_Selected == m_RenameKey);
				if (EditorUI::Button("Rename") && m_Document.Rename(m_Selected, m_RenameKey)) m_Selected = m_RenameKey;
				ImGui::EndDisabled();
				ImGui::SameLine();
				const bool removed = EditorUI::Button("Delete", EditorUI::ButtonVariant::Danger);
				ImGui::Spacing();
				ImGui::TextDisabled("Translation");
				auto resize = [](ImGuiInputTextCallbackData* data) -> int {
					auto& buffer = *static_cast<std::vector<char>*>(data->UserData);
					buffer.resize(static_cast<size_t>(data->BufSize)); data->Buf = buffer.data(); return 0;
				};
				const float hintHeight = ImGui::GetTextLineHeightWithSpacing() * 2.0f;
				if (ImGui::InputTextMultiline("##Translation", m_Text.data(), m_Text.size(),
					ImVec2(-1.0f, std::max(em * 5.0f, ImGui::GetContentRegionAvail().y - hintHeight)),
					ImGuiInputTextFlags_CallbackResize, resize, &m_Text)) m_Document.Set(m_Selected, m_Text.data());
				ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
				ImGui::TextWrapped("Missing keys fall back to en (otherwise the first language by code). Rename and delete affect this language only.");
				ImGui::PopStyleColor();
				if (removed) { m_Document.Remove(m_Selected); m_Selected.clear(); }
			}
			ImGui::EndTable();
		}
		ImGui::TextDisabled("%zu keys  ·  %zu missing in this language%s", keys.size(), static_cast<size_t>(missing),
			m_Document.IsDirty() ? "  ·  unsaved changes" : "");
		ImGui::End();
	}
}
