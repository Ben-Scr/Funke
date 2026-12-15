#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <string_view>

namespace Funke {
	// Use the same byte-wise C locale mapping for every candidate in one search.
	class CaseInsensitiveSearch {
	public:
		explicit CaseInsensitiveSearch(std::string_view query) : m_Needle(query) {
			if (query.empty()) return;
			for (size_t i = 0; i < m_Lower.size(); ++i)
				m_Lower[i] = static_cast<unsigned char>(std::tolower(static_cast<int>(i)));
			for (char& c : m_Needle) c = static_cast<char>(m_Lower[static_cast<unsigned char>(c)]);
			if (query.size() < 4) return;

			// Horspool shifts skip impossible matches in long paths and log messages.
			m_Shift.fill(query.size());
			for (size_t i = 0; i + 1 < query.size(); ++i)
				m_Shift[static_cast<unsigned char>(m_Needle[i])] = query.size() - 1 - i;
		}

		bool Contains(std::string_view text) const {
			const size_t n = m_Needle.size();
			if (n == 0) return true;
			if (n > text.size()) return false;
			if (n < 4) {
				return std::search(text.begin(), text.end(), m_Needle.begin(), m_Needle.end(),
					[&](unsigned char c, unsigned char folded) { return m_Lower[c] == folded; }) != text.end();
			}
			for (size_t start = 0; start <= text.size() - n;) {
				const auto last = m_Lower[static_cast<unsigned char>(text[start + n - 1])];
				if (last == static_cast<unsigned char>(m_Needle.back())) {
					size_t i = 0;
					while (i + 1 < n && m_Lower[static_cast<unsigned char>(text[start + i])]
						== static_cast<unsigned char>(m_Needle[i])) ++i;
					if (i + 1 == n) return true;
				}
				start += m_Shift[last];
			}
			return false;
		}

	private:
		std::string m_Needle;
		std::array<unsigned char, 256> m_Lower;
		std::array<size_t, 256> m_Shift;
	};
}
