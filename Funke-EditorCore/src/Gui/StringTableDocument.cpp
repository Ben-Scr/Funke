#include <pch.hpp>
#include "Gui/StringTableDocument.hpp"
#include "Gui/StringTableIndex.hpp"
#include "Undo/AssetFileHistory.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Localization/GameLocalization.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace Funke {
	bool StringTableDocument::Open(const std::filesystem::path& path) {
		return ParseContents(path, File::ReadAllText(Funke::Path::ToUtf8(path)));
	}

	bool StringTableDocument::ParseContents(const std::filesystem::path& path, std::string bytes) {
		++m_Revision;
		m_Path = path;
		m_Valid = m_Dirty = m_New = m_Conflict = false;
		m_Error.clear();
		m_Baseline = std::move(bytes);
		if (!Json::TryParseUnique(m_Baseline, m_Root, &m_Error) || !m_Root.IsObject()) {
			if (m_Error.empty()) m_Error = "The table must be a JSON object.";
			return false;
		}
		auto* strings = m_Root.FindMember("strings");
		if (!strings || !strings->IsObject()) { m_Error = "Missing strings object."; return false; }
		for (const auto& [key, value] : strings->EnsureObject()) {
			if (!value.IsString()) { m_Error = "Translation is not a string: " + key; return false; }
		}
		if (const auto* meta = m_Root.FindMember("meta")) {
			if (!meta->IsObject()) { m_Error = "Invalid language metadata."; return false; }
			for (const char* field : { "code", "displayName" })
				if (const auto* value = meta->FindMember(field); value && !value->IsString()) {
					m_Error = "Invalid language metadata field: " + std::string(field); return false;
				}
		}
		m_Valid = true;
		return true;
	}

	bool StringTableDocument::Create(const std::filesystem::path& directory, const std::string& code, const std::string& name) {
		if (code.empty() || code.size() > 32 || !std::all_of(code.begin(), code.end(), [](unsigned char c) {
			return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
		})) { m_Error = "Use a lowercase language code, for example en or pt-br."; return false; }
		const auto path = directory / (code + ".json");
		if (!AssetFileHistory::DestinationAvailable(path)) { m_Error = "That language file already exists."; return false; }
		m_Path = path;
		m_Root = Json::Value::MakeObject();
		auto meta = Json::Value::MakeObject();
		meta.AddMember("code", code);
		meta.AddMember("displayName", name.empty() ? code : name);
		m_Root.AddMember("meta", std::move(meta));
		m_Root.AddMember("strings", Json::Value::MakeObject());
		m_Baseline.clear(); m_Error.clear();
		++m_Revision;
		m_Valid = m_Dirty = m_New = true; m_Conflict = false;
		return true;
	}

	bool StringTableDocument::DiskUnchanged() const {
		return m_New ? AssetFileHistory::DestinationAvailable(m_Path)
			: File::IsRegularFile(m_Path) && File::ReadAllText(Funke::Path::ToUtf8(m_Path)) == m_Baseline;
	}
	bool StringTableDocument::Refresh() {
		if (m_Path.empty() || DiskUnchanged()) return true;
		if (m_Dirty) {
			m_Conflict = true; m_Error = "The file changed externally. Reload it before saving."; return false;
		}
		return Open(m_Path);
	}
	bool StringTableDocument::Save(AssetFileHistory& history) {
		if (!m_Valid || m_Conflict || !m_Dirty) return false;
		if (!DiskUnchanged()) { m_Conflict = true; m_Error = "The file changed externally. Reload it before saving."; return false; }
		try {
			std::filesystem::create_directories(m_Path.parent_path());
			auto change = history.Begin({ Funke::Path::ToUtf8(m_Path) }, "Edit String Table");
			if (!DiskUnchanged()) { m_Conflict = true; m_Error = "The file changed while preparing the save."; return false; }
			const auto text = Json::Stringify(m_Root, true) + "\n";
			if (!File::WriteAllText(Funke::Path::ToUtf8(m_Path), text)) { m_Error = "Could not write the string table."; return false; }
			// Keep runtime/preview tables in sync for save and both history directions.
			change->Applied = [](bool) { GameLocalization::Reload(); };
			const auto path = Funke::Path::ToUtf8(m_Path);
			bool registered = false;
			try {
				// Redo restores the exact asset identity, so capture the new table's sidecar with its JSON.
				if (m_New) registered = AssetRegistry::ImportAssetPathIncremental(path) != 0;
				if (registered && !File::IsRegularFile(Funke::Path::FromUtf8(AssetRegistry::GetMetaPath(path))))
					throw std::runtime_error("Could not write string table metadata.");
				history.Commit(change);
			} catch (...) {
				// Roll back only our write. Preserve a concurrent external replacement.
				bool restored = false;
				if (File::ReadAllText(path) == text) {
					if (m_New) {
						std::error_code ec;
						restored = std::filesystem::remove(m_Path, ec) && !ec;
						if (restored && registered) AssetRegistry::DeleteCompanionMetadata(path);
					} else restored = File::WriteAllText(path, m_Baseline);
				}
				if (!restored) { change->KeepRecoveryFiles = true; m_Conflict = true; }
				throw;
			}
			m_Baseline = text; m_Dirty = m_New = false; m_Error.clear();
			GameLocalization::Reload();
			return true;
		} catch (const std::exception& e) { m_Error = e.what(); return false; }
	}
	bool StringTableDocument::Set(const std::string& key, const std::string& value) {
		if (!m_Valid || key.empty()) return false;
		auto* strings = m_Root.FindMember("strings");
		if (const auto* old = strings->FindMember(key); old && old->AsStringOr() == value) return true;
		strings->AddMember(key, value); ++m_Revision; m_Dirty = true; return true;
	}
	bool StringTableDocument::Rename(const std::string& key, const std::string& next) {
		if (!m_Valid || next.empty() || key == next) return false;
		auto* strings = m_Root.FindMember("strings");
		if (strings->FindMember(next)) { m_Error = "That key already exists."; return false; }
		for (auto& [name, value] : strings->EnsureObject()) {
			if (name == key) { name = next; ++m_Revision; m_Dirty = true; m_Error.clear(); return true; }
		}
		return false;
	}
	bool StringTableDocument::Remove(const std::string& key) {
		if (!m_Valid) return false;
		auto& items = m_Root.FindMember("strings")->EnsureObject();
		const auto count = std::erase_if(items, [&](const auto& item) { return item.first == key; });
		if (count != 0) { ++m_Revision; m_Dirty = true; }
		return count != 0;
	}

	bool StringTableIndex::Scan(const std::filesystem::path& directory) {
		std::vector<std::filesystem::path> files;
		std::error_code ec;
		for (const auto& file : File::ListFiles(directory, false, ec)) {
			auto extension = Path::ToUtf8(file.extension());
			std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (extension == ".json") files.push_back(file);
		}
		std::sort(files.begin(), files.end());
		bool changed = files != m_Files;
		if (changed) {
			std::erase_if(m_Sources, [&](const auto& item) { return !std::binary_search(files.begin(), files.end(), item.first); });
			m_Files = std::move(files);
		}

		// Compare actual bytes so a same-size rewrite with a preserved timestamp is still detected.
		for (const auto& file : m_Files) {
			auto bytes = File::ReadAllText(Path::ToUtf8(file));
			auto [it, inserted] = m_Sources.try_emplace(file);
			auto& source = it->second;
			if (!inserted && source.Bytes == bytes) continue;
			changed = true;
			source = {};
			StringTableDocument doc;
			if (doc.ParseContents(file, std::move(bytes))) {
				if (const auto* meta = doc.m_Root.FindMember("meta")) {
					if (const auto* code = meta->FindMember("code")) source.Code = code->AsStringOr();
				}
				if (source.Code.empty()) source.Code = Path::ToUtf8(file.stem());
				source.Keys.reserve(doc.Strings()->GetObject().size());
				for (const auto& item : doc.Strings()->GetObject()) source.Keys.push_back(item.first);
			}
			else source.Error = doc.Error();
			source.Bytes = std::move(doc.m_Baseline);
		}
		if (!changed) return false;

		m_Document = nullptr;
		m_Keys.clear();
		m_Diagnostics.clear();
		std::unordered_set<std::string> codes;
		for (const auto& [file, source] : m_Sources) {
			if (!source.Error.empty()) {
				m_Diagnostics.push_back(Path::ToUtf8(file.filename()) + ": " + source.Error);
				continue;
			}
			if (!codes.insert(source.Code).second) m_Diagnostics.push_back("Duplicate language code: " + source.Code);
			m_Keys.insert(source.Keys.begin(), source.Keys.end());
		}
		return true;
	}

	const std::vector<StringTableIndex::Row>& StringTableIndex::Rows(const StringTableDocument& document,
		std::string_view search, bool missingOnly) {
		if (m_Document == &document && m_Revision == document.Revision() && m_Search == search && m_MissingOnly == missingOnly)
			return m_Rows;
		m_Document = &document;
		m_Revision = document.Revision();
		m_Search = search;
		m_MissingOnly = missingOnly;
		m_Rows.clear();
		m_Total = m_Missing = 0;
		const auto* strings = document.Strings();
		if (!strings) return m_Rows;

		// Unsaved keys join the disk union. A translation with an empty value is still present.
		std::unordered_set<std::string_view> present;
		present.reserve(strings->GetObject().size());
		for (const auto& [key, value] : strings->GetObject()) {
			present.insert(key);
			if (missingOnly) continue;
			std::string text = value.AsStringOr();
			if (!search.empty() && key.find(search) == std::string::npos && text.find(search) == std::string::npos) continue;
			m_Rows.push_back({ key, std::move(text), false });
		}
		for (const auto& key : m_Keys) {
			if (present.contains(key)) continue;
			++m_Missing;
			if (search.empty() || key.find(search) != std::string::npos) m_Rows.push_back({ key, {}, true });
		}
		m_Total = present.size() + m_Missing;
		std::sort(m_Rows.begin(), m_Rows.end(), [](const Row& a, const Row& b) { return a.Key < b.Key; });
		return m_Rows;
	}
}
