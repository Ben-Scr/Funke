#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <map>
#include <optional>
#include <unordered_map>

namespace Funke {
	// Each cache stamps inserts and touches with the current steady time.
	// Between sweeps its oldest timestamp can only move forward.
	class IdleCacheSweep {
	public:
		using Clock = std::chrono::steady_clock;

		template<class Cache, class Timestamp>
		size_t Purge(Cache& entries, Clock::time_point now, std::chrono::milliseconds maxIdle, Timestamp lastUse) {
			if (m_Oldest && now - *m_Oldest < maxIdle) return 0;

			m_Oldest = now;
			return std::erase_if(entries, [&](const auto& entry) {
				const auto used = lastUse(entry.second);
				if (now - used >= maxIdle) return true;
				m_Oldest = std::min(*m_Oldest, used);
				return false;
			});
		}

	private:
		std::optional<Clock::time_point> m_Oldest;
	};
}
