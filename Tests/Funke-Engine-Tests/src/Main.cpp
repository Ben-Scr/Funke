// The forced test PCH already included doctest's interface; DOCTEST_CONFIG_IMPLEMENT makes this second
// include emit the implementation, which doctest keeps outside its include guard for this case.
#define DOCTEST_CONFIG_IMPLEMENT
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "Core/Memory.hpp"
#include "Serialization/Path.hpp"
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <thread>
#include <vector>

TEST_CASE("AllocatorShutdownProbe" * doctest::skip()) {
	Funke::Allocator::Init();
	const Funke::AllocatorRetention initial = Funke::Memory::GetAllocatorRetention();
	REQUIRE(initial.TrackingActive);
	CHECK(initial.ControlBlockBytes == sizeof(Funke::AllocatorData));
	const size_t baseline = initial.LiveAllocations;

	// Balanced cycles return the bookkeeping to its category-sized plateau; a dropped block shows up as live.
	Funke::AllocatorRetention plateau;
	for (int cycle = 0; cycle < 8; ++cycle) {
		std::vector<void*> blocks;
		for (int i = 0; i < 1000; ++i) blocks.push_back(Funke::Allocator::Allocate(64, "probe"));
		CHECK(Funke::Memory::GetAllocatorRetention().LiveAllocations == baseline + 1000);
		for (void* block : blocks) Funke::Allocator::Free(block);
		const Funke::AllocatorRetention sample = Funke::Memory::GetAllocatorRetention();
		CHECK(sample.LiveAllocations == baseline);
		CHECK(sample.Categories == initial.Categories + 1);
		if (cycle == 0) plateau = sample;
		CHECK(sample.BookkeepingHeapBytes == plateau.BookkeepingHeapBytes);
	}
	void* leaked = Funke::Allocator::Allocate(48, "leak");
	const Funke::AllocatorRetention withLeak = Funke::Memory::GetAllocatorRetention();
	CHECK(withLeak.LiveAllocations == baseline + 1);
	CHECK(withLeak.LiveBytes == plateau.LiveBytes + 48);
	CHECK(withLeak.BookkeepingHeapBytes > plateau.BookkeepingHeapBytes);
	Funke::Allocator::Free(leaked);

	std::vector<void*> late;
	for (int i = 0; i < 32; ++i) late.push_back(Funke::Allocator::Allocate(32, "late"));
	std::atomic<bool> start{ false };
	std::vector<std::thread> racers;
	for (int i = 0; i < 4; ++i) racers.emplace_back([&] {
		while (!start.load()) std::this_thread::yield();
		for (int n = 0; n < 1000; ++n) {
			auto* block = Funke::Allocator::Allocate(16, "racer");
			Funke::Allocator::Free(block);
			(void)Funke::Allocator::GetAllocationStats();
		}
	});
	start.store(true);
	Funke::Allocator::Shutdown();
	for (auto& racer : racers) racer.join();
	for (void* block : late) Funke::Allocator::Free(block);
	const Funke::AllocatorRetention retained = Funke::Memory::GetAllocatorRetention();
	CHECK_FALSE(retained.TrackingActive);
	CHECK(retained.LiveAllocations == 0);
	CHECK(retained.Categories == 0);
	// Windows Debug tracks startup allocations. Measure just the empty maps' sentinels after shutdown.
	{
		[[maybe_unused]] Funke::AllocatorData emptyMaps;
		const auto withEmptyMaps = Funke::Memory::GetAllocatorRetention();
		CHECK(withEmptyMaps.BookkeepingHeapBytes - retained.BookkeepingHeapBytes == retained.BookkeepingHeapBytes);
	}
	for (int i = 0; i < 50; ++i) {
		Funke::Allocator::Init();
		Funke::Allocator::Free(Funke::Allocator::Allocate(64));
		Funke::Allocator::Shutdown();
		CHECK(Funke::Allocator::GetAllocationStats().empty());
		CHECK(Funke::Memory::GetAllocatorRetention().RetainedBookkeepingBytes() == retained.RetainedBookkeepingBytes());
	}
	MESSAGE("Allocator retention after shutdown: ", retained.RetainedBookkeepingBytes(), " bytes (control block ",
		retained.ControlBlockBytes, ", map sentinels ", retained.BookkeepingHeapBytes, "); plateau with 1 category ",
		plateau.BookkeepingHeapBytes, " bytes, +1 live block ", withLeak.BookkeepingHeapBytes - plateau.BookkeepingHeapBytes,
		" bytes of tracking");
}

TEST_CASE("Allocator lifecycle runs in an isolated process") {
#ifdef _WIN32
	const auto name = "Funke-Engine-Tests.exe";
#else
	const auto name = "Funke-Engine-Tests";
#endif
	const auto executable = std::filesystem::path(Funke::Path::ExecutableDir()) / name;
	std::string command = "\"" + executable.string() + "\" --no-skip=true --test-case=\"AllocatorShutdownProbe\"";
#ifdef _WIN32
	command = "\"" + command + "\"";
#endif
	CHECK(std::system(command.c_str()) == 0);
}
