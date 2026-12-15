#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Funke {
	// Preserve selection order for range, clipboard and drag operations. Large
	// selections also need fast membership checks for each visible tile.
	class AssetPathList {
	public:
		AssetPathList() = default;
		AssetPathList(const AssetPathList&) = delete;
		AssetPathList& operator=(const AssetPathList&) = delete;

		const std::vector<std::string>& Values() const { return m_Paths; }
		bool Empty() const { return m_Paths.empty(); }

		bool Contains(const std::string& path) const {
			if (m_Paths.size() < 32)
				return std::find(m_Paths.begin(), m_Paths.end(), path) != m_Paths.end();
			if (m_Index.empty()) {
				m_Index.reserve(m_Paths.size());
				for (const auto& value : m_Paths) m_Index.emplace(value);
			}
			return m_Index.contains(path);
		}

		void Set(std::vector<std::string> paths) {
			m_Index.clear();
			m_Paths = std::move(paths);
		}

		void Append(const std::string& path) {
			m_Index.clear();
			m_Paths.push_back(path);
		}

		bool Remove(const std::string& path) {
			m_Index.clear();
			return std::erase(m_Paths, path) != 0;
		}

		void Rename(const std::string& path, const std::string& renamed) {
			m_Index.clear();
			std::replace(m_Paths.begin(), m_Paths.end(), path, renamed);
		}

	private:
		std::vector<std::string> m_Paths;
		mutable std::unordered_set<std::string_view> m_Index;
	};
}
