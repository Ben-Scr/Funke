#pragma once

#ifdef FNK_PLATFORM_WINDOWS
#include <windows.h>
#include <chrono>

namespace Funke {
	// Back-to-back boosts can starve a runnable worker on the same logical CPU.
	// Allow short bursts, then leave time at normal priority. A pacing gap
	// already gives workers time, so paced frames can start a fresh burst.
	class FramePriorityPacing {
	public:
		using Clock = std::chrono::steady_clock;

		bool Begin(Clock::time_point start) {
			using namespace std::chrono_literals;
			if (start >= m_RetryAt || start - m_LastEnd >= 2ms)
				m_BurstEnd = start + 10ms;
			return start < m_BurstEnd;
		}

		void Finish(Clock::time_point end, bool boosted) {
			m_LastEnd = end;
			if (boosted) m_RetryAt = end + std::chrono::milliseconds(48);
		}

	private:
		Clock::time_point m_BurstEnd{};
		Clock::time_point m_LastEnd{};
		Clock::time_point m_RetryAt{};
	};

	// Give foreground frame work one scheduler step over normal background work.
	// Leave host-defined priorities alone and release the boost before frame pacing.
	class ScopedFramePriority {
	public:
		explicit ScopedFramePriority(bool foreground, FramePriorityPacing* pacing = nullptr) {
			if (!foreground || GetThreadPriority(GetCurrentThread()) != THREAD_PRIORITY_NORMAL) return;
			m_Pacing = pacing;
			if (!pacing || pacing->Begin(FramePriorityPacing::Clock::now()))
				m_Changed = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL) != FALSE;
		}

		~ScopedFramePriority() {
			if (m_Changed && GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_ABOVE_NORMAL)
				SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
			if (m_Pacing) m_Pacing->Finish(FramePriorityPacing::Clock::now(), m_Changed);
		}

		ScopedFramePriority(const ScopedFramePriority&) = delete;
		ScopedFramePriority& operator=(const ScopedFramePriority&) = delete;

	private:
		FramePriorityPacing* m_Pacing = nullptr;
		bool m_Changed = false;
	};
}
#endif
