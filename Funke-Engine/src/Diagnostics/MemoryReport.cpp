#include "pch.hpp"
#include "Diagnostics/MemoryReport.hpp"

#include "Core/Memory.hpp"
#include "Core/Platform.hpp"
#include "Memory/FrameArenas.hpp"
#if FUNKE_WITH_APPLICATION
#include "Graphics/Backend/WebGPUBackend.hpp"
#if FUNKE_WITH_SCRIPTING
#include "Scripting/ScriptEngine.hpp"
#endif
#if !defined(FNK_PLATFORM_WEB)
#include <dawn/native/DawnNative.h>
#endif
#endif

#include <format>

#if defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_IOS)
#include <malloc/malloc.h>
#elif defined(FNK_PLATFORM_LINUX) || defined(FNK_PLATFORM_ANDROID)
#include <malloc.h>
#endif

// __GLIBC_PREREQ exists only in glibc, so it needs an #if of its own.
#if defined(FNK_PLATFORM_ANDROID)
#define FNK_HAS_MALLINFO
#elif defined(FNK_PLATFORM_LINUX) && defined(__GLIBC__)
#if __GLIBC_PREREQ(2, 33)
#define FNK_HAS_MALLINFO
#endif
#endif

namespace Funke::Diagnostics {
    namespace {
        MemoryDomainInfo Unknown(const char* name, const char* reason) {
            MemoryDomainInfo info;
            info.Name = name;
            info.Note = reason;
            return info;
        }
        MemoryDomainInfo Measured(const char* name, uint64_t used, uint64_t reserved, const char* source, const char* note) {
            return { name, true, used, reserved, source, note };
        }

        MemoryDomainInfo QueryProcess() {
            const Platform::ProcessMemory memory = Platform::QueryProcessMemory();
            if (memory.ResidentBytes == 0) return Unknown("Process", "this system does not report it");
            return Measured("Process", memory.ResidentBytes, memory.PrivateBytes, "operating system",
                "used is resident memory, held is private memory");
        }

        MemoryDomainInfo QueryTrackedNew() {
#if defined(FNK_TRACK_MEMORY) && defined(FNK_DEBUG) && defined(FNK_PLATFORM_WINDOWS)
            const AllocatorRetention tracked = Memory::GetAllocatorRetention();
            if (!tracked.TrackingActive) return Unknown("TrackedNew", "the tracker has not started or has shut down");
            return Measured("TrackedNew", tracked.LiveBytes, 0, "global operator new", "only new in Funke-Engine.dll, not malloc or other modules");
#else
            return Unknown("TrackedNew", "only Windows Debug builds replace operator new; use NativeHeap or a sanitizer");
#endif
        }

        MemoryDomainInfo QueryArenas() {
            if (!FrameArenas::IsInitialized()) return Unknown("Arenas", "the frame arenas are not initialized");
            return Measured("Arenas", FrameArenas::Frame().Used() + FrameArenas::Persistent().Used(),
                FrameArenas::Frame().Capacity() + FrameArenas::Persistent().Capacity(), "frame and persistent arena", "part of NativeHeap");
        }

        MemoryDomainInfo QueryGpu() {
#if FUNKE_WITH_APPLICATION && !defined(FNK_PLATFORM_WEB)
            const wgpu::Device device = WebGPUBackend::GetDevice();
            if (!device || WebGPUBackend::IsDeviceLost()) return Unknown("Gpu", "no graphics device");
            const uint64_t used = dawn::native::ComputeEstimatedMemoryUsageInfo(device.Get()).totalUsage;
            const uint64_t reserved = dawn::native::GetAllocatorMemoryInfo(device.Get()).totalAllocatedMemory;
            return Measured("Gpu", used, reserved, "Dawn estimate", "textures and buffers; without driver overhead, swap chains and pipelines");
#elif FUNKE_WITH_APPLICATION
            return Unknown("Gpu", "browsers do not report it");
#else
            return Unknown("Gpu", "this build has no renderer");
#endif
        }

        MemoryDomainInfo QueryManaged() {
#if FUNKE_WITH_APPLICATION && FUNKE_WITH_SCRIPTING
            uint64_t used = 0, committed = 0;
            if (!ScriptEngine::TryGetManagedMemory(used, committed)) return Unknown("ManagedHeap", "C# is not running");
            return Measured("ManagedHeap", used, committed, ".NET garbage collector",
                "used includes garbage not collected yet; held is as of the last collection");
#else
            return Unknown("ManagedHeap", "this build has no scripting");
#endif
        }
    }

    MemoryDomainInfo QueryNativeHeap() {
        constexpr const char* k_Name = "NativeHeap";
#if defined(FNK_PLATFORM_WINDOWS)
        HANDLE heaps[256];
        const DWORD count = GetProcessHeaps(static_cast<DWORD>(std::size(heaps)), heaps);
        if (count == 0 || count > std::size(heaps)) return Unknown(k_Name, "the process heaps could not be listed");
        uint64_t used = 0, reserved = 0;
        for (DWORD i = 0; i < count; ++i) {
            HEAP_SUMMARY summary{};
            summary.cb = sizeof(summary);
            if (!HeapSummary(heaps[i], 0, &summary)) return Unknown(k_Name, "a process heap could not be read");
            used += summary.cbAllocated;
            reserved += summary.cbCommitted;
        }
        return Measured(k_Name, used, reserved, "HeapSummary", "all process heaps; without VirtualAlloc, driver and .NET heap memory");
#elif defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_IOS)
        malloc_statistics_t statistics{};
        malloc_zone_statistics(nullptr, &statistics);
        if (statistics.size_in_use == 0) return Unknown(k_Name, "malloc_zone_statistics returned nothing");
        return Measured(k_Name, statistics.size_in_use, statistics.size_allocated, "malloc_zone_statistics",
            "all malloc zones; without mmap, driver and .NET heap memory");
#elif defined(FNK_HAS_MALLINFO)
#if defined(FNK_PLATFORM_ANDROID)
        const auto info = mallinfo();
#else
        const auto info = mallinfo2();
#endif
        const uint64_t used = static_cast<uint64_t>(info.uordblks) + static_cast<uint64_t>(info.hblkhd);
        // A sanitizer or a preloaded allocator answers with zeros.
        if (used == 0) return Unknown(k_Name, "another allocator replaced malloc and reports nothing");
        return Measured(k_Name, used, static_cast<uint64_t>(info.arena) + static_cast<uint64_t>(info.hblkhd), "mallinfo",
            "all malloc arenas; without direct mmap, driver and .NET heap memory");
#else
        return Unknown(k_Name, "this system's allocator has no statistics");
#endif
    }

    MemoryReport CaptureMemoryReport() {
        return { QueryProcess(), QueryNativeHeap(), QueryTrackedNew(), QueryArenas(), QueryGpu(), QueryManaged() };
    }

    std::string FormatMemoryReport(const MemoryReport& report) {
        constexpr double k_MiB = 1024.0 * 1024.0;
        std::string text;
        for (const MemoryDomainInfo& domain : report) {
            if (!text.empty()) text += '\n';
            if (!domain.Known) {
                text += std::format("{}: unknown ({})", domain.Name, domain.Note);
                continue;
            }
            text += std::format("{}: {:.2f} MiB used", domain.Name, static_cast<double>(domain.UsedBytes) / k_MiB);
            if (domain.ReservedBytes != 0) text += std::format(", {:.2f} MiB held", static_cast<double>(domain.ReservedBytes) / k_MiB);
            text += std::format(" ({}: {})", domain.Source, domain.Note);
        }
        return text;
    }
}
