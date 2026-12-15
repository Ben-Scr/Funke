#pragma once

#include "Core/Export.hpp"

#include <cstdint>
#include <filesystem>

namespace Funke {

	struct HeapTraceTotals {
		uint64_t Allocations = 0;
		uint64_t Bytes = 0;
		uint64_t Reallocations = 0;
		uint64_t Sites = 0;
		uint64_t DroppedSites = 0;
		uint64_t DroppedSiteFrames = 0;
	};

	// Opt-in native heap profile (FUNKE_HEAP_TRACE=<directory>) that needs no admin rights: it patches the
	// HeapAlloc/HeapReAlloc import slots of every loaded module in-process instead of using ETW heap tracing,
	// which needs an HKLM Image File Execution Options entry. Counts allocations and requested bytes per call
	// stack and per frame; frees and live size are not tracked (retention is the allocator report's job).
	class FUNKE_API HeapTrace {
	public:
		// Installs the hooks; false when unsupported (non-Windows, Dist) or already active.
		static bool Start(const std::filesystem::path& outputDirectory);
		static bool StartFromEnvironment();
		static bool IsActive() noexcept;
		// Tags following allocations with this frame number; also patches modules loaded since the last call.
		static void BeginFrame(uint64_t frame) noexcept;
		static HeapTraceTotals GetTotals() noexcept;
		// Stops recording, restores the import slots and writes heap-frames.csv, heap-sites.csv,
		// heap-site-frames.csv and heap-summary.json. Symbolizes stacks with DbgHelp unless symbolize is false.
		static void Finish(bool symbolize = true);
	};

}
