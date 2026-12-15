#pragma once

#include "Core/Log.hpp"
#include "Utils/CaseInsensitiveSearch.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {
	// Entries are append-only until a clear or a trim changes their indices.
	class EditorLogView {
	public:
		struct Row { int Index; int LastIndex; int Count; };
		struct Filters {
			bool Info, Warn, Error, Collapse;
			bool operator==(const Filters&) const = default;
		};

		void Reset() {
			m_Processed = 0;
			m_Visible.clear();
			m_Rows.clear();
			InfoCount = WarnCount = ErrorCount = 0;
			m_Counted = 0;
		}

		template<class Entries>
		void CountLevels(const Entries& entries) {
			for (; m_Counted < entries.size(); ++m_Counted) {
				const auto level = entries[m_Counted].Level;
				if (level <= Log::Level::Info) ++InfoCount;
				else if (level == Log::Level::Warn) ++WarnCount;
				else ++ErrorCount;
			}
		}

		template<class Entries>
		const std::vector<Row>& Update(const Entries& entries, std::string_view query, Filters filters) {
			if (filters != m_Filters || query != m_Query) {
				m_Query = query;
				m_Filters = filters;
				m_Processed = 0;
				m_Visible.clear();
				m_Rows.clear();
			}
			if (m_Processed == entries.size()) return m_Rows;

			const CaseInsensitiveSearch search(query);
			for (; m_Processed < entries.size(); ++m_Processed) {
				const auto& entry = entries[m_Processed];
				const bool enabled = entry.Level <= Log::Level::Info ? filters.Info
					: entry.Level == Log::Level::Warn ? filters.Warn : filters.Error;
				if (!enabled || !search.Contains(entry.Message)) continue;
				const int index = static_cast<int>(m_Processed);
				m_Visible.push_back(index);
				if (filters.Collapse && !m_Rows.empty()) {
					auto& row = m_Rows.back();
					const auto& previous = entries[row.Index];
					if (entry.Level == previous.Level && entry.Message == previous.Message
						&& entry.SourceIdentity == previous.SourceIdentity && entry.SourceLine == previous.SourceLine) {
						row.LastIndex = index;
						++row.Count;
						continue;
					}
				}
				m_Rows.push_back({ index, index, 1 });
			}
			return m_Rows;
		}

		const std::vector<int>& VisibleIndices() const { return m_Visible; }
		bool Contains(int index) const { return std::binary_search(m_Visible.begin(), m_Visible.end(), index); }

		int InfoCount = 0, WarnCount = 0, ErrorCount = 0;

	private:
		size_t m_Counted = 0, m_Processed = 0;
		std::string m_Query;
		Filters m_Filters{};
		std::vector<int> m_Visible;
		std::vector<Row> m_Rows;
	};
}
