#pragma once

#include "Core/Export.hpp"
#include <array>
#include <cstdint>
#include <string>

namespace Funke::Diagnostics {

    // Memory by owner. The domains are measured by different facilities, overlap in part and do not add up to the
    // process total; what no facility reports stays unknown. Documentation: Github-Docs/Documentation/Engine-Core/Debug-Statistics.md (Memory by owner)
    enum class MemoryDomain { Process, NativeHeap, TrackedNew, Arenas, Gpu, ManagedHeap, Count };

    struct MemoryDomainInfo {
        const char* Name = "";
        bool Known = false;
        uint64_t UsedBytes = 0;
        // Held from the system, used parts included. 0 when the source has no such figure.
        uint64_t ReservedBytes = 0;
        const char* Source = "";
        // What the figure leaves out, or why there is none.
        const char* Note = "";
    };
    using MemoryReport = std::array<MemoryDomainInfo, static_cast<size_t>(MemoryDomain::Count)>;

    // Main thread, on demand only: reading the native heap visits its blocks. No allocator is replaced for it.
    FUNKE_API MemoryReport CaptureMemoryReport();
    FUNKE_API MemoryDomainInfo QueryNativeHeap();
    // One line per domain: "NativeHeap: 12.3 MiB used, 15.0 MiB held (HeapSummary)" or "Gpu: unknown (no graphics device)".
    FUNKE_API std::string FormatMemoryReport(const MemoryReport& report);
}
