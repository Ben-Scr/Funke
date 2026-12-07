#pragma once
#include "Core/Export.hpp"
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	struct LoadingPhaseStatistics {
		std::string Name;
		uint64_t Calls = 0, Units = 0, OverBudget = 0;
		double TotalMs = 0, MaxMs = 0, P95Ms = 0, P99Ms = 0;
		double LastBudgetMs = -1;
		size_t WindowSamples = 0;
	};

	// Explicit bounded capture, independent of the profiler's Play/panel/sampling gates.
	// Durations measure CPU wall time, including driver submission; never GPU execution.
	class FUNKE_API LoadingDiagnostics {
	public:
		static void SetEnabled(bool enabled);
		static bool IsEnabled();
		static void Reset();
		static void Record(const char* phase, double milliseconds, double budgetMs = -1, uint64_t units = 1);
		static std::vector<LoadingPhaseStatistics> Snapshot();
		// Oldest first: the phase's most recent durations (at most the 4096-sample window).
		static std::vector<double> RecentSamples(std::string_view phase);
		// phase,calls,units,total_ms,max_ms,p95_ms,p99_ms,last_budget_ms,over_budget,window_samples
		static std::string StatisticsCsv();
		// phase,index,ms for every phase's window, oldest first per phase.
		static std::string SamplesCsv();
	};

	class FUNKE_API LoadingScope {
	public:
		explicit LoadingScope(const char* phase, double budgetMs = -1, uint64_t units = 1);
		~LoadingScope();
		LoadingScope(const LoadingScope&) = delete;
		LoadingScope& operator=(const LoadingScope&) = delete;
	private:
		const char* m_Phase;
		double m_Budget;
		uint64_t m_Units;
		std::chrono::steady_clock::time_point m_Start;
	};
}
