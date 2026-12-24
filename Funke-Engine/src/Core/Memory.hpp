#pragma once

#include "Core/Export.hpp"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <utility>

namespace Funke {

	struct AllocationStats
	{
		size_t TotalAllocated = 0;
		size_t TotalFreed = 0;
	};

	// Both counters are copied under the same lock.
	struct AllocationStatsSnapshot
	{
		size_t TotalAllocated = 0;
		size_t TotalFreed = 0;
	};

	struct Allocation
	{
		void* Memory = 0;
		size_t Size = 0;
		const char* Category = 0;
	};

	// Splits what the tracker holds into intended retention and leak candidates.
	// Live blocks that grow across equal cycles are leaks; the control block and
	// map sentinels stay for process lifetime by design (late lockers need them).
	struct AllocatorRetention
	{
		bool TrackingActive = false;
		size_t LiveAllocations = 0;
		size_t LiveBytes = 0;
		size_t Categories = 0;
		// Heap bytes of the tracker's own map nodes, sentinels included.
		size_t BookkeepingHeapBytes = 0;
		// Static AllocatorData storage; 0 until the first Init().
		size_t ControlBlockBytes = 0;

		size_t RetainedBookkeepingBytes() const { return BookkeepingHeapBytes + ControlBlockBytes; }
	};

	namespace Memory
	{
		[[deprecated("Races with concurrent allocations; use GetAllocationStatsSnapshot().")]]
		FUNKE_API const AllocationStats& GetAllocationStats();
		FUNKE_API AllocationStatsSnapshot GetAllocationStatsSnapshot();
		// Consistent under the tracker lock; also valid after Shutdown().
		FUNKE_API AllocatorRetention GetAllocatorRetention();

		namespace Detail
		{
			FUNKE_API void* AllocateBookkeeping(size_t bytes);
			FUNKE_API void FreeBookkeeping(void* memory, size_t bytes) noexcept;
		}
	}

	template <class T>
	struct Mallocator
	{
		typedef T value_type;

		Mallocator() = default;
		template <class U> constexpr Mallocator(const Mallocator <U>&) noexcept {}

		T* allocate(std::size_t n)
		{
#undef max
			if (n > std::numeric_limits<std::size_t>::max() / sizeof(T))
				throw std::bad_array_new_length();

			if (auto p = static_cast<T*>(std::malloc(n * sizeof(T)))) {
				return p;
			}

			throw std::bad_alloc();
		}

		void deallocate(T* p, std::size_t n) noexcept {
			std::free(p);
		}
	};

	// Counts the tracker's own nodes so retention is measured in bytes, not inferred.
	template <class T>
	struct BookkeepingAllocator
	{
		typedef T value_type;

		BookkeepingAllocator() = default;
		template <class U> constexpr BookkeepingAllocator(const BookkeepingAllocator<U>&) noexcept {}

		T* allocate(std::size_t n)
		{
			if (n > std::numeric_limits<std::size_t>::max() / sizeof(T))
				throw std::bad_array_new_length();
			return static_cast<T*>(Memory::Detail::AllocateBookkeeping(n * sizeof(T)));
		}

		void deallocate(T* p, std::size_t n) noexcept { Memory::Detail::FreeBookkeeping(p, n * sizeof(T)); }

		template <class U> bool operator==(const BookkeepingAllocator<U>&) const noexcept { return true; }
		template <class U> bool operator!=(const BookkeepingAllocator<U>&) const noexcept { return false; }
	};

	struct AllocatorData
	{
		using MapAlloc = BookkeepingAllocator<std::pair<const void* const, Allocation>>;
		using StatsMapAlloc = BookkeepingAllocator<std::pair<const char* const, AllocationStats>>;

		using AllocationStatsMap = std::map<const char*, AllocationStats, std::less<const char*>, StatsMapAlloc>;

		std::map<const void*, Allocation, std::less<const void*>, MapAlloc> m_AllocationMap;
		AllocationStatsMap m_AllocationStatsMap;

		std::mutex m_Mutex;
	};


	class FUNKE_API Allocator
	{
	public:
		static void Init();
		static void Shutdown();

		static void* AllocateRaw(size_t size);

		static void* Allocate(size_t size);
		static void* Allocate(size_t size, const char* desc);
		static void* Allocate(size_t size, const char* file, int line);
		static void Free(void* memory);

		static std::map<std::string, AllocationStats> GetAllocationStats();
	private:
		friend AllocatorRetention Memory::GetAllocatorRetention();
		inline static std::atomic<AllocatorData*> s_Data{ nullptr };
	};

}

#if defined(FNK_TRACK_MEMORY) && defined(FNK_DEBUG)

#ifdef FNK_PLATFORM_WINDOWS

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new(size_t size);

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new[](size_t size);

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new(size_t size, const char* desc);

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new[](size_t size, const char* desc);

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new(size_t size, const char* file, int line);

_NODISCARD _Ret_notnull_ _Post_writable_byte_size_(size) _VCRT_ALLOCATOR
void* __CRTDECL operator new[](size_t size, const char* file, int line);

void __CRTDECL operator delete(void* memory);
void __CRTDECL operator delete(void* memory, const char* desc);
void __CRTDECL operator delete(void* memory, const char* file, int line);
void __CRTDECL operator delete[](void* memory);
void __CRTDECL operator delete[](void* memory, const char* desc);
void __CRTDECL operator delete[](void* memory, const char* file, int line);

#define bnew new(__FILE__, __LINE__)
#define bdelete delete

#else
// No global replacement here: Diagnostics/MemoryReport.hpp reads the system allocator, and the sanitizer builds find leaks.
#define bnew new
#define bdelete delete

#endif

#else

#define bnew new
#define bdelete delete

#endif
