// Native heap trace (PERF-15): import-slot hooks count allocations per frame and call stack without admin rights.

#include <doctest/doctest.h>

#if defined(FNK_PLATFORM_WINDOWS) && !defined(FNK_DIST)

#include "Profiling/HeapTrace.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace Funke;

namespace {
	void* volatile g_Sink = nullptr;

	__declspec(noinline) void HeapTraceProbeAllocate(int count, size_t size) {
		for (int i = 0; i < count; ++i) {
			void* memory = std::malloc(size);
			g_Sink = memory;
			std::free(memory);
		}
	}

	__declspec(noinline) void HeapTraceProbeReallocate(int count) {
		void* memory = std::malloc(16);
		for (int i = 1; i <= count; ++i) {
			memory = std::realloc(memory, 16 + static_cast<size_t>(i) * 4096);
			g_Sink = memory;
		}
		std::free(memory);
	}

	std::string ReadAll(const std::filesystem::path& path) {
		std::ifstream file(path);
		std::stringstream text;
		text << file.rdbuf();
		return text.str();
	}
}

TEST_CASE("HeapTrace — counts allocations per frame and call stack through the import-slot hooks") {
	const auto directory = std::filesystem::temp_directory_path() / ("funke-heaptrace-" +
		std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	REQUIRE(HeapTrace::Start(directory));
	CHECK(HeapTrace::IsActive());
	CHECK_FALSE(HeapTrace::Start(directory));

	HeapTrace::BeginFrame(7);
	HeapTraceProbeAllocate(100, 4096);
	HeapTrace::BeginFrame(8);
	HeapTraceProbeReallocate(20);
	HeapTrace::BeginFrame(9);

	const HeapTraceTotals totals = HeapTrace::GetTotals();
	CHECK(totals.Allocations >= 121);
	CHECK(totals.Bytes >= 100u * 4096u);
	CHECK(totals.Reallocations >= 20);
	CHECK(totals.DroppedSites == 0);

	HeapTrace::Finish();
	CHECK_FALSE(HeapTrace::IsActive());

	// Frame 7 holds at least the probe's 100 blocks.
	std::istringstream frames(ReadAll(directory / "heap-frames.csv"));
	std::string line;
	bool sawFrame7 = false;
	while (std::getline(frames, line)) {
		if (line.rfind("7,", 0) != 0) continue;
		sawFrame7 = true;
		unsigned long long frame = 0, allocations = 0, bytes = 0;
		REQUIRE(std::sscanf(line.c_str(), "%llu,%llu,%llu", &frame, &allocations, &bytes) == 3);
		CHECK(allocations >= 100);
		CHECK(bytes >= 100u * 4096u);
	}
	CHECK(sawFrame7);

	const std::string sites = ReadAll(directory / "heap-sites.json");
	CHECK(sites.find("HeapTraceProbeAllocate") != std::string::npos);
	CHECK(sites.find("HeapTraceProbeReallocate") != std::string::npos);
	CHECK(sites.find("\"maxFrameAllocations\":100,") != std::string::npos);
	CHECK(ReadAll(directory / "heap-summary.json").find("\"symbolized\": true") != std::string::npos);

	// Hooks are restored: allocations after Finish are not recorded and a new trace can start.
	HeapTraceProbeAllocate(10, 64);
	const auto second = directory / "second";
	REQUIRE(HeapTrace::Start(second));
	HeapTrace::Finish(false);
	std::error_code error;
	std::filesystem::remove_all(directory, error);
}

#endif
