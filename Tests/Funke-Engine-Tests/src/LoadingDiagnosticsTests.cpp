#include <doctest/doctest.h>
#include "Diagnostics/LoadingDiagnostics.hpp"
#include <limits>
#include <string>
#include <thread>
#include <vector>
using namespace Funke;
TEST_CASE("Loading capture retains every sample independently of profiler gates") {
	LoadingDiagnostics::Reset(); LoadingDiagnostics::SetEnabled(false);
	LoadingDiagnostics::Record("ignored", 1); CHECK(LoadingDiagnostics::Snapshot().empty());
	LoadingDiagnostics::SetEnabled(true);
	for (int i = 1; i <= 100; ++i) LoadingDiagnostics::Record("phase", i, 0, 1024);
	LoadingDiagnostics::Record("phase", std::numeric_limits<double>::quiet_NaN());
	auto result = LoadingDiagnostics::Snapshot(); REQUIRE(result.size() == 1);
	CHECK(result[0].Calls == 100); CHECK(result[0].Units == 102400); CHECK(result[0].TotalMs == 5050);
	CHECK(result[0].P95Ms == 95); CHECK(result[0].P99Ms == 99); CHECK(result[0].MaxMs == 100); CHECK(result[0].OverBudget == 100);
	LoadingDiagnostics::SetEnabled(false); LoadingDiagnostics::Reset();
}
TEST_CASE("Loading capture bounds quantile memory and accepts concurrent worker phases") {
	LoadingDiagnostics::Reset(); LoadingDiagnostics::SetEnabled(true);
	LoadingDiagnostics::Record("worker", 99);
	std::thread first([] { for (int i = 0; i < 5000; ++i) LoadingDiagnostics::Record("worker", 1); });
	std::thread second([] { for (int i = 0; i < 5000; ++i) LoadingDiagnostics::Record("worker", 1); });
	first.join(); second.join();
	const auto result = LoadingDiagnostics::Snapshot(); REQUIRE(result.size() == 1);
	CHECK(result[0].Calls == 10001); CHECK(result[0].WindowSamples == 4096); CHECK(result[0].P99Ms == 1); CHECK(result[0].MaxMs == 99);
	LoadingDiagnostics::SetEnabled(false); LoadingDiagnostics::Reset();
}

TEST_CASE("Loading capture exports raw samples oldest first and both CSV tables") {
	LoadingDiagnostics::Reset(); LoadingDiagnostics::SetEnabled(true);
	for (int i = 1; i <= 3; ++i) LoadingDiagnostics::Record("short", i);
	CHECK(LoadingDiagnostics::RecentSamples("short") == std::vector<double>{ 1, 2, 3 });
	CHECK(LoadingDiagnostics::RecentSamples("missing").empty());
	// Past the 4096-sample window the oldest kept value comes first.
	for (int i = 1; i <= 4100; ++i) LoadingDiagnostics::Record("long", i);
	const std::vector<double> window = LoadingDiagnostics::RecentSamples("long");
	REQUIRE(window.size() == 4096);
	CHECK(window.front() == 5); CHECK(window.back() == 4100);
	const std::string stats = LoadingDiagnostics::StatisticsCsv();
	CHECK(stats.starts_with("phase,calls,units,total_ms,max_ms,p95_ms,p99_ms,last_budget_ms,over_budget,window_samples\n"));
	CHECK(stats.find("\nshort,3,3,6,3,") != std::string::npos);
	const std::string samples = LoadingDiagnostics::SamplesCsv();
	CHECK(samples.starts_with("phase,index,ms\n"));
	CHECK(samples.find("\nshort,0,1\nshort,1,2\nshort,2,3\n") != std::string::npos);
	LoadingDiagnostics::SetEnabled(false); LoadingDiagnostics::Reset();
}
