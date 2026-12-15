#pragma once

#include "Project/LauncherRegistry.hpp"
#include "Systems/LauncherSettings.hpp"
#include "Utils/CaseInsensitiveSearch.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	inline std::optional<std::time_t> ParseProjectTime(const std::string& iso8601) {
		if (iso8601.empty()) return std::nullopt;

		std::tm tm{};
		std::istringstream ss(iso8601);
		ss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%S");
		if (ss.fail()) return std::nullopt;

		return std::mktime(&tm);
	}

	inline std::string FormatRelativeTime(std::time_t then, std::time_t now) {
		double seconds = std::difftime(now, then);

		if (seconds < 5) return "Now";
		if (seconds < 60) return std::to_string(static_cast<int>(seconds)) + "s ago";

		int minutes = static_cast<int>(seconds / 60);
		if (minutes < 60) return std::to_string(minutes) + "m ago";

		int hours = minutes / 60;
		if (hours < 24) return std::to_string(hours) + "h ago";

		int days = hours / 24;
		if (days < 30) return std::to_string(days) + "d ago";

		int months = days / 30;
		int remainingDays = days % 30;
		if (months < 12) {
			if (remainingDays > 0)
				return std::to_string(months) + "mo " + std::to_string(remainingDays) + "d ago";
			return std::to_string(months) + "mo ago";
		}

		int years = months / 12;
		int remainingMonths = months % 12;
		if (remainingMonths > 0)
			return std::to_string(years) + "y " + std::to_string(remainingMonths) + "mo ago";
		return std::to_string(years) + "y ago";
	}

	// Owned by one launcher alongside its registry. Every registry mutation invalidates entry pointers.
	class LauncherProjectView {
	public:
		using Entries = std::vector<const LauncherProjectEntry*>;

		template<class CreatedAt>
		const Entries& Sorted(const LauncherRegistry& registry, const LauncherSettings& settings, CreatedAt createdAt) {
			if (m_Revision == registry.GetRevision() && m_Sort == settings.Sort && m_Reverse == settings.SortReverse)
				return m_Sorted;

			m_Sorted.clear();
			m_Filtered.clear();
			m_Search.clear();
			m_Sorted.reserve(registry.GetProjects().size());
			for (const auto& entry : registry.GetProjects()) m_Sorted.push_back(&entry);
			switch (settings.Sort) {
				case SortMode::LastOpened:
					std::sort(m_Sorted.begin(), m_Sorted.end(),
						[](const auto* a, const auto* b) { return a->LastOpened > b->LastOpened; });
					break;
				case SortMode::Name: {
					std::array<unsigned char, 256> lower;
					for (size_t i = 0; i < lower.size(); ++i)
						lower[i] = static_cast<unsigned char>(std::tolower(static_cast<int>(i)));
					std::sort(m_Sorted.begin(), m_Sorted.end(), [&](const auto* a, const auto* b) {
						return std::lexicographical_compare(a->Name.begin(), a->Name.end(), b->Name.begin(), b->Name.end(),
							[&](unsigned char x, unsigned char y) { return lower[x] < lower[y]; });
					});
					break;
				}
				case SortMode::CreatedAt: {
					// Resolve each path once, outside the sort comparator.
					struct DatedProject { const LauncherProjectEntry* Entry; std::int64_t Created; };
					std::vector<DatedProject> dated;
					dated.reserve(m_Sorted.size());
					for (const auto* entry : m_Sorted) dated.push_back({entry, createdAt(entry)});
					std::sort(dated.begin(), dated.end(),
						[](const auto& a, const auto& b) { return a.Created > b.Created; });
					for (size_t i = 0; i < dated.size(); ++i) m_Sorted[i] = dated[i].Entry;
					break;
				}
			}
			if (settings.SortReverse) std::reverse(m_Sorted.begin(), m_Sorted.end());
			m_Revision = registry.GetRevision();
			m_Sort = settings.Sort;
			m_Reverse = settings.SortReverse;
			return m_Sorted;
		}

		const Entries& Filter(std::string_view search) {
			if (search.empty()) return m_Sorted;
			if (m_Search == search) return m_Filtered;

			const CaseInsensitiveSearch query(search);
			m_Filtered.clear();
			for (const auto* entry : m_Sorted) {
				if (query.Contains(entry->Name) || query.Contains(entry->Path)) m_Filtered.push_back(entry);
			}
			m_Search = search;
			return m_Filtered;
		}

	private:
		using SortMode = LauncherSettings::SortMode;
		uint64_t m_Revision = UINT64_MAX;
		SortMode m_Sort = SortMode::LastOpened;
		bool m_Reverse = false;
		Entries m_Sorted;
		Entries m_Filtered;
		std::string m_Search;
	};
}
