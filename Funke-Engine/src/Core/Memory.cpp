#include "pch.hpp"
#include "Memory.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <mutex>

namespace Funke {

	static Funke::AllocationStats s_GlobalStats;
	// Dedicated stats mutex so the diagnostic snapshot accessor doesn't have to
	// hand out the per-allocator lock (which is owned by AllocatorData) or risk
	// reading torn size_t pairs on platforms where the pair isn't atomic.
	static std::mutex s_GlobalStatsMutex;
	static thread_local bool s_InInit = false;
	static std::atomic<bool> s_IsShutdown = false;
	static std::once_flag s_InitOnce;
	static std::atomic<size_t> s_BookkeepingHeapBytes = 0;
	static std::atomic<bool> s_ControlBlockConstructed = false;

	namespace {
		size_t NormalizeAllocationSize(size_t size)
		{
			return size == 0 ? 1 : size;
		}

		void* AllocateOrThrow(size_t size)
		{
			if (void* memory = std::malloc(NormalizeAllocationSize(size))) {
				return memory;
			}

			throw std::bad_alloc();
		}

		struct ScopedInitGuard
		{
			bool Previous = s_InInit;
			ScopedInitGuard() { s_InInit = true; }
			~ScopedInitGuard() { s_InInit = Previous; }
		};

#ifndef FNK_DIST
		void WriteMemoryReportLine(const char* message)
		{
			std::fputs(message, stderr);

#ifdef FNK_PLATFORM_WINDOWS
			OutputDebugStringA(message);
#endif
		}

		bool IsDetailedReportRequested()
		{
			const char* detailEnv = std::getenv("FUNKE_MEMORY_REPORT");
			return detailEnv && detailEnv[0] == '1';
		}

		// Only on request: every process would otherwise print the same constant.
		void WriteRetentionReport()
		{
			if (!IsDetailedReportRequested())
				return;

			const AllocatorRetention retention = Memory::GetAllocatorRetention();
			char buffer[256];
			std::snprintf(
				buffer,
				sizeof(buffer),
				"[Memory] Tracker keeps %zu byte(s) for process lifetime by design (control block %zu, map sentinels %zu).\n",
				retention.RetainedBookkeepingBytes(),
				retention.ControlBlockBytes,
				retention.BookkeepingHeapBytes);
			WriteMemoryReportLine(buffer);
		}

		void WriteLiveAllocationReport(const AllocatorData& data)
		{
			const auto& allocations = data.m_AllocationMap;
			if (allocations.empty())
				return;

			size_t totalLive = 0;
			for (const auto& [memory, allocation] : allocations)
				totalLive += allocation.Size;

			// Every dev process exits with a few static owners alive; one line is enough unless asked for detail.
			// The per-allocation list cost agents ~35 lines of output on every test or CLI run.
			const bool detail = IsDetailedReportRequested();
			char buffer[512];
			std::snprintf(
				buffer,
				sizeof(buffer),
				"[Memory] %zu live allocation(s), %zu byte(s) at allocator shutdown (static owners do not prove a leak%s).\n",
				allocations.size(),
				totalLive,
				detail ? "" : "; FUNKE_MEMORY_REPORT=1 lists them");
			WriteMemoryReportLine(buffer);
			if (!detail)
				return;

			constexpr size_t k_MaxReportedAllocations = 32;
			size_t reportedAllocations = 0;
			for (const auto& [memory, allocation] : allocations)
			{
				if (reportedAllocations >= k_MaxReportedAllocations)
					break;

				std::snprintf(
					buffer,
					sizeof(buffer),
					"[Memory]  live: address=%p size=%zu category=%s\n",
					memory,
					allocation.Size,
					allocation.Category ? allocation.Category : "<uncategorized>");
				WriteMemoryReportLine(buffer);
				++reportedAllocations;
			}

			if (allocations.size() > k_MaxReportedAllocations)
			{
				std::snprintf(
					buffer,
					sizeof(buffer),
					"[Memory]  ... showing first %zu of %zu total live allocation(s).\n",
					k_MaxReportedAllocations,
					allocations.size());
				WriteMemoryReportLine(buffer);
			}
		}
#endif

	}

	void Allocator::Init()
	{
		if (s_Data.load(std::memory_order_acquire) || s_IsShutdown.load(std::memory_order_acquire))
			return;

		std::call_once(s_InitOnce, []() {
			ScopedInitGuard guard;
			// Keep the mutex alive for late lockers without orphaning a heap allocation.
			alignas(AllocatorData) static std::byte storage[sizeof(AllocatorData)];
			AllocatorData* data = new(storage) AllocatorData();
			s_ControlBlockConstructed.store(true, std::memory_order_release);
			s_Data.store(data, std::memory_order_release);
		});
	}

	void Allocator::Shutdown()
	{
		// Join a concurrent first initialization before closing its publication gate.
		Init();
		AllocatorData* data = s_Data.load(std::memory_order_acquire);
		if (!data) return;

		ScopedInitGuard guard;
		std::scoped_lock<std::mutex> lock(data->m_Mutex);
		if (s_IsShutdown.exchange(true, std::memory_order_acq_rel)) return;
#ifndef FNK_DIST
		WriteLiveAllocationReport(*data);
#endif
		s_Data.store(nullptr, std::memory_order_release);
		data->m_AllocationMap.clear();
		data->m_AllocationStatsMap.clear();
#ifndef FNK_DIST
		WriteRetentionReport();
#endif
	}

	void* Allocator::AllocateRaw(size_t size)
	{
		return AllocateOrThrow(size);
	}

	void* Allocator::Allocate(size_t size)
	{
		if (s_InInit || s_IsShutdown.load(std::memory_order_acquire))
			return AllocateRaw(size);

		if (!s_Data.load(std::memory_order_acquire))
			Init();

		// Re-check after Init: Init() short-circuits when s_IsShutdown is set,
		// leaving s_Data null. With Shutdown's flipped store order this is the
		// only case where data can be null here, and we must fall back to raw.
		AllocatorData* data = s_Data.load(std::memory_order_acquire);
		if (!data)
			return AllocateRaw(size);

		void* memory = AllocateOrThrow(size);

		{
			std::scoped_lock<std::mutex> lock(data->m_Mutex);
			// Shutdown closes the gate under this mutex before clearing the tracking maps.
			if (s_IsShutdown.load(std::memory_order_acquire))
				return memory;
			Allocation& alloc = data->m_AllocationMap[memory];
			alloc.Memory = memory;
			alloc.Size = size;
		}

		// s_GlobalStats has its own mutex so the diagnostic reader can take a
		// consistent snapshot without contending the per-allocator data lock.
		{
			std::scoped_lock<std::mutex> statsLock(s_GlobalStatsMutex);
			s_GlobalStats.TotalAllocated += size;
		}

#if FNK_ENABLE_PROFILING
		TracyAlloc(memory, size);
#endif

		return memory;
	}

	void* Allocator::Allocate(size_t size, const char* desc)
	{
		if (s_InInit || s_IsShutdown.load(std::memory_order_acquire))
			return AllocateRaw(size);

		if (!s_Data.load(std::memory_order_acquire))
			Init();

		AllocatorData* data = s_Data.load(std::memory_order_acquire);
		if (!data)
			return AllocateRaw(size);

		void* memory = AllocateOrThrow(size);

		{
			std::scoped_lock<std::mutex> lock(data->m_Mutex);
			// See note in Allocate(size_t) — re-check after lock acquisition
			// so we don't touch a draining AllocatorData.
			if (s_IsShutdown.load(std::memory_order_acquire))
				return memory;
			Allocation& alloc = data->m_AllocationMap[memory];
			alloc.Memory = memory;
			alloc.Size = size;
			alloc.Category = desc;

			if (desc)
				data->m_AllocationStatsMap[desc].TotalAllocated += size;
		}

		{
			std::scoped_lock<std::mutex> statsLock(s_GlobalStatsMutex);
			s_GlobalStats.TotalAllocated += size;
		}

#if FNK_ENABLE_PROFILING
		TracyAlloc(memory, size);
#endif

		return memory;
	}

	void* Allocator::Allocate(size_t size, const char* file, int line)
	{
		if (s_InInit || s_IsShutdown.load(std::memory_order_acquire))
			return AllocateRaw(size);

		if (!s_Data.load(std::memory_order_acquire))
			Init();

		AllocatorData* data = s_Data.load(std::memory_order_acquire);
		if (!data)
			return AllocateRaw(size);

		void* memory = AllocateOrThrow(size);

		{
			std::scoped_lock<std::mutex> lock(data->m_Mutex);
			// See note in Allocate(size_t) — re-check after lock acquisition
			// so we don't touch a draining AllocatorData.
			if (s_IsShutdown.load(std::memory_order_acquire))
				return memory;
			Allocation& alloc = data->m_AllocationMap[memory];
			alloc.Memory = memory;
			alloc.Size = size;
			alloc.Category = file;

			data->m_AllocationStatsMap[file].TotalAllocated += size;
		}

		{
			std::scoped_lock<std::mutex> statsLock(s_GlobalStatsMutex);
			s_GlobalStats.TotalAllocated += size;
		}

#if FNK_ENABLE_PROFILING
		TracyAlloc(memory, size);
#endif

		return memory;
	}

	void Allocator::Free(void* memory)
	{
		if (memory == nullptr)
			return;

		AllocatorData* data = s_Data.load(std::memory_order_acquire);
		if (s_InInit || !data || s_IsShutdown.load(std::memory_order_acquire)) {
			free(memory);
			return;
		}

		{
			bool found = false;
			size_t freedSize = 0;
			{
				std::scoped_lock<std::mutex> lock(data->m_Mutex);
				if (s_IsShutdown.load(std::memory_order_acquire)) {
					std::free(memory);
					return;
				}
				auto allocMapIt = data->m_AllocationMap.find(memory);
				found = allocMapIt != data->m_AllocationMap.end();
				if (found)
				{
					const Allocation& alloc = allocMapIt->second;
					freedSize = alloc.Size;
					if (alloc.Category)
						data->m_AllocationStatsMap[alloc.Category].TotalFreed += alloc.Size;

					data->m_AllocationMap.erase(memory);
				}
			}

			// Update the global counter under its own mutex so readers see a
			// consistent (TotalAllocated, TotalFreed) pair.
			if (found) {
				std::scoped_lock<std::mutex> statsLock(s_GlobalStatsMutex);
				s_GlobalStats.TotalFreed += freedSize;
			}

#if FNK_ENABLE_PROFILING
			TracyFree(memory);
#endif

#ifndef FNK_DIST
			if (!found)
			{
				//FNK_CORE_WARN_TAG("Memory", "Memory block {0} not present in alloc map", memory);
			}
#endif
		}

		free(memory);
	}

	std::map<std::string, AllocationStats> Allocator::GetAllocationStats()
	{
		ScopedInitGuard guard;
		std::map<std::string, AllocationStats> result;
		AllocatorData* data = s_Data.load(std::memory_order_acquire);
		if (!data)
			return result;

		std::scoped_lock<std::mutex> lock(data->m_Mutex);
		if (s_IsShutdown.load(std::memory_order_acquire)) return result;
		for (const auto& [category, stats] : data->m_AllocationStatsMap) {
			result.emplace(category ? category : "<uncategorized>", stats);
		}
		return result;
	}

	namespace Memory {
		const AllocationStats& GetAllocationStats() { return s_GlobalStats; }

		AllocationStatsSnapshot GetAllocationStatsSnapshot() {
			std::scoped_lock<std::mutex> lock(s_GlobalStatsMutex);
			AllocationStatsSnapshot snapshot;
			snapshot.TotalAllocated = s_GlobalStats.TotalAllocated;
			snapshot.TotalFreed = s_GlobalStats.TotalFreed;
			return snapshot;
		}

		AllocatorRetention GetAllocatorRetention() {
			AllocatorRetention retention;
			if (s_ControlBlockConstructed.load(std::memory_order_acquire))
				retention.ControlBlockBytes = sizeof(AllocatorData);

			if (AllocatorData* data = Allocator::s_Data.load(std::memory_order_acquire)) {
				std::scoped_lock<std::mutex> lock(data->m_Mutex);
				if (!s_IsShutdown.load(std::memory_order_acquire)) {
					retention.TrackingActive = true;
					retention.LiveAllocations = data->m_AllocationMap.size();
					for (const auto& [memory, allocation] : data->m_AllocationMap)
						retention.LiveBytes += allocation.Size;
					retention.Categories = data->m_AllocationStatsMap.size();
				}
				retention.BookkeepingHeapBytes = s_BookkeepingHeapBytes.load(std::memory_order_relaxed);
				return retention;
			}

			// Shutdown cleared the maps under the lock; only the sentinels remain counted.
			retention.BookkeepingHeapBytes = s_BookkeepingHeapBytes.load(std::memory_order_acquire);
			return retention;
		}

		namespace Detail {
			void* AllocateBookkeeping(size_t bytes) {
				void* memory = AllocateOrThrow(bytes);
				s_BookkeepingHeapBytes.fetch_add(bytes, std::memory_order_relaxed);
				return memory;
			}

			void FreeBookkeeping(void* memory, size_t bytes) noexcept {
				if (!memory)
					return;
				s_BookkeepingHeapBytes.fetch_sub(bytes, std::memory_order_relaxed);
				std::free(memory);
			}
		}
	}
}

#if defined(FNK_TRACK_MEMORY) && defined(FNK_DEBUG) && defined(FNK_PLATFORM_WINDOWS)

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new(size_t size)
{
	return Funke::Allocator::Allocate(size);
}

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new[](size_t size)
{
	return Funke::Allocator::Allocate(size);
}

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new(size_t size, const char* desc)
{
	return Funke::Allocator::Allocate(size, desc);
}

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new[](size_t size, const char* desc)
{
	return Funke::Allocator::Allocate(size, desc);
}

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new(size_t size, const char* file, int line)
{
	return Funke::Allocator::Allocate(size, file, line);
}

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new[](size_t size, const char* file, int line)
{
	return Funke::Allocator::Allocate(size, file, line);
}

void __CRTDECL operator delete(void* memory)
{
	return Funke::Allocator::Free(memory);
}

void __CRTDECL operator delete(void* memory, const char* desc)
{
	return Funke::Allocator::Free(memory);
}

void __CRTDECL operator delete(void* memory, const char* file, int line)
{
	return Funke::Allocator::Free(memory);
}

void __CRTDECL operator delete[](void* memory)
{
	return Funke::Allocator::Free(memory);
}

void __CRTDECL operator delete[](void* memory, const char* desc)
{
	return Funke::Allocator::Free(memory);
}

void __CRTDECL operator delete[](void* memory, const char* file, int line)
{
	return Funke::Allocator::Free(memory);
}

#endif
