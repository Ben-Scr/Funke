#pragma once
#include "Gui/StringTableDocument.hpp"

#include <map>
#include <string_view>
#include <unordered_set>

namespace Funke {
	class StringTableIndex {
	public:
		struct Row {
			std::string Key, Text;
			bool Missing;
		};

		void Scan(const std::filesystem::path& directory);
		const std::vector<std::filesystem::path>& Files() const { return m_Files; }
		const std::vector<std::string>& Diagnostics() const { return m_Diagnostics; }
		size_t DiskKeyCount() const { return m_Keys.size(); }
		size_t Total() const { return m_Total; }
		size_t Missing() const { return m_Missing; }
		const std::vector<Row>& Rows(const StringTableDocument& document, std::string_view search, bool missingOnly);

	private:
		struct Source {
			std::string Bytes, Code, Error;
			std::vector<std::string> Keys;
		};
		std::map<std::filesystem::path, Source> m_Sources;
		std::vector<std::filesystem::path> m_Files;
		std::vector<std::string> m_Diagnostics;
		std::unordered_set<std::string> m_Keys;

		const StringTableDocument* m_Document = nullptr;
		size_t m_Revision = 0, m_Total = 0, m_Missing = 0;
		std::string m_Search;
		bool m_MissingOnly = false;
		std::vector<Row> m_Rows;
	};
}
