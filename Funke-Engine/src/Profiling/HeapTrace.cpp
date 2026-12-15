#include "pch.hpp"
#include "Profiling/HeapTrace.hpp"

#include "Serialization/Path.hpp"

#if defined(FNK_PLATFORM_WINDOWS) && !defined(FNK_DIST)
#  define FNK_HEAP_TRACE_SUPPORTED 1
#  include <dbghelp.h>
#  include <psapi.h>
#  pragma comment(lib, "dbghelp.lib")
#else
#  define FNK_HEAP_TRACE_SUPPORTED 0
#endif

#include <atomic>
#include <cstring>
#include <fstream>
#include <locale>
#include <unordered_map>

namespace Funke {

#if FNK_HEAP_TRACE_SUPPORTED
	namespace {
		constexpr uint32_t k_MaxDepth = 32;
		constexpr uint64_t k_SiteCapacity = 1u << 16;
		constexpr uint32_t k_MaxProbe = 128;
		// Frame numbers at or above the last slot share it; the summary reports how many did.
		constexpr uint64_t k_FrameCapacity = 8192;
		constexpr uint64_t k_SiteFrameCapacity = 1u << 21;
		constexpr size_t k_SlotCapacity = 4096;
		constexpr size_t k_ModuleCapacity = 2048;

		using AllocateFn = PVOID(NTAPI*)(PVOID heap, ULONG flags, SIZE_T size);
		using ReAllocateFn = PVOID(NTAPI*)(PVOID heap, ULONG flags, PVOID memory, SIZE_T size);

		struct Site {
			uint64_t Hash;
			uint32_t Depth;
			uint32_t Used;
			void* Frames[k_MaxDepth];
			uint64_t Allocations, Bytes, Reallocations, MainAllocations, MainBytes;
			uint64_t FramesSeen, FirstFrame, LastFrame;
			uint64_t CurrentFrame, CurrentAllocations, CurrentBytes;
			uint64_t MaxFrameAllocations, MaxFrameBytes;
		};

		struct FrameTotals {
			uint64_t Allocations, Bytes, MainAllocations, MainBytes, Reallocations;
		};

		struct SiteFrame {
			uint32_t Site;
			uint32_t Padding;
			uint64_t Frame, Allocations, Bytes;
		};

		struct PatchedSlot {
			void** Slot;
			void* Original;
		};

		std::atomic<bool> g_Recording{ false };
		std::atomic<bool> g_Installed{ false };
		std::atomic<uint64_t> g_Frame{ 0 };
		SRWLOCK g_Lock = SRWLOCK_INIT;
		DWORD g_MainThread = 0;
		AllocateFn g_Allocate = nullptr;
		ReAllocateFn g_ReAllocate = nullptr;
		void* g_AllocateTargets[3]{};
		void* g_ReAllocateTargets[3]{};

		Site* g_Sites = nullptr;
		FrameTotals* g_Frames = nullptr;
		SiteFrame* g_SiteFrames = nullptr;
		uint64_t g_SiteFrameCount = 0;
		HeapTraceTotals g_Totals{};
		uint64_t g_FrameOverflowAllocations = 0;
		uint64_t g_MaxFrame = 0;

		PatchedSlot g_Slots[k_SlotCapacity]{};
		size_t g_SlotCount = 0;
		size_t g_SlotOverflow = 0;
		HMODULE g_Modules[k_ModuleCapacity]{};
		// Driver DLLs unload with the device before Finish symbolizes, so names and ranges are kept from patch time.
		struct ModuleRange { uintptr_t Base, Size; char Name[64]; };
		ModuleRange g_ModuleRanges[k_ModuleCapacity]{};
		size_t g_ModuleCount = 0;
		DWORD g_LastModuleBytes = 0;

		std::filesystem::path g_Output;

		thread_local bool t_InHook = false;

		uint64_t HashFrames(void* const* frames, uint32_t depth) {
			uint64_t hash = 1469598103934665603ull ^ depth;
			for (uint32_t i = 0; i < depth; ++i) {
				hash ^= reinterpret_cast<uintptr_t>(frames[i]);
				hash *= 1099511628211ull;
			}
			return hash;
		}

		void FlushSiteFrame(Site& site, uint32_t index) {
			if (site.CurrentAllocations == 0) return;
			if (g_SiteFrameCount < k_SiteFrameCapacity)
				g_SiteFrames[g_SiteFrameCount++] = { index, 0, site.CurrentFrame, site.CurrentAllocations, site.CurrentBytes };
			else
				++g_Totals.DroppedSiteFrames;
			site.CurrentAllocations = 0;
			site.CurrentBytes = 0;
		}

		// noinline keeps the skip count of the stack capture exact.
		__declspec(noinline) void Record(SIZE_T size, bool reallocation) {
			t_InHook = true;
			void* frames[k_MaxDepth];
			// Skip Record and the hook itself: frame 0 is then the caller of HeapAlloc (normally ucrtbase!malloc).
			const uint32_t depth = RtlCaptureStackBackTrace(2, k_MaxDepth, frames, nullptr);
			const uint64_t hash = HashFrames(frames, depth);
			const uint64_t frame = g_Frame.load(std::memory_order_relaxed);
			const bool main = GetCurrentThreadId() == g_MainThread;
			const uint64_t bytes = size;

			AcquireSRWLockExclusive(&g_Lock);
			if (g_Recording.load(std::memory_order_relaxed)) {
				++g_Totals.Allocations;
				g_Totals.Bytes += bytes;
				if (reallocation) ++g_Totals.Reallocations;
				if (frame >= k_FrameCapacity - 1) ++g_FrameOverflowAllocations;
				if (frame > g_MaxFrame) g_MaxFrame = frame;
				FrameTotals& totals = g_Frames[frame < k_FrameCapacity ? frame : k_FrameCapacity - 1];
				++totals.Allocations;
				totals.Bytes += bytes;
				if (reallocation) ++totals.Reallocations;
				if (main) { ++totals.MainAllocations; totals.MainBytes += bytes; }

				uint64_t slot = hash & (k_SiteCapacity - 1);
				Site* site = nullptr;
				for (uint32_t probe = 0; probe < k_MaxProbe; ++probe, slot = (slot + 1) & (k_SiteCapacity - 1)) {
					Site& candidate = g_Sites[slot];
					if (!candidate.Used) {
						candidate.Used = 1;
						candidate.Hash = hash;
						candidate.Depth = depth;
						std::memcpy(candidate.Frames, frames, depth * sizeof(void*));
						candidate.FirstFrame = frame;
						candidate.CurrentFrame = frame;
						++g_Totals.Sites;
						site = &candidate;
						break;
					}
					if (candidate.Hash == hash && candidate.Depth == depth && std::memcmp(candidate.Frames, frames, depth * sizeof(void*)) == 0) {
						site = &candidate;
						break;
					}
				}
				if (site) {
					if (site->CurrentFrame != frame) {
						FlushSiteFrame(*site, static_cast<uint32_t>(slot));
						site->CurrentFrame = frame;
					}
					if (site->CurrentAllocations == 0) ++site->FramesSeen;
					++site->CurrentAllocations;
					site->CurrentBytes += bytes;
					site->MaxFrameAllocations = std::max(site->MaxFrameAllocations, site->CurrentAllocations);
					site->MaxFrameBytes = std::max(site->MaxFrameBytes, site->CurrentBytes);
					++site->Allocations;
					site->Bytes += bytes;
					if (reallocation) ++site->Reallocations;
					if (main) { ++site->MainAllocations; site->MainBytes += bytes; }
					site->LastFrame = frame;
				}
				else {
					++g_Totals.DroppedSites;
				}
			}
			ReleaseSRWLockExclusive(&g_Lock);
			t_InHook = false;
		}

		PVOID NTAPI HookAllocate(PVOID heap, ULONG flags, SIZE_T size) {
			PVOID result = g_Allocate(heap, flags, size);
			if (result && !t_InHook && g_Recording.load(std::memory_order_relaxed)) Record(size, false);
			return result;
		}

		PVOID NTAPI HookReAllocate(PVOID heap, ULONG flags, PVOID memory, SIZE_T size) {
			PVOID result = g_ReAllocate(heap, flags, memory, size);
			if (result && !t_InHook && g_Recording.load(std::memory_order_relaxed)) Record(size, true);
			return result;
		}

		bool Contains(void* const (&targets)[3], void* value) {
			for (void* target : targets) if (target && target == value) return true;
			return false;
		}

		// No C++ objects here: __try needs a frame without unwinding.
		void PatchModule(HMODULE module) {
			__try {
				auto* base = reinterpret_cast<BYTE*>(module);
				auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
				if (dos->e_magic != IMAGE_DOS_SIGNATURE) return;
				auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
				if (nt->Signature != IMAGE_NT_SIGNATURE) return;
				const IMAGE_DATA_DIRECTORY& imports = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
				if (!imports.VirtualAddress || !imports.Size) return;
				for (auto* descriptor = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + imports.VirtualAddress); descriptor->Name; ++descriptor) {
					if (!descriptor->FirstThunk) continue;
					for (auto* thunk = reinterpret_cast<IMAGE_THUNK_DATA*>(base + descriptor->FirstThunk); thunk->u1.Function; ++thunk) {
						void* target = reinterpret_cast<void*>(thunk->u1.Function);
						void* hook = Contains(g_AllocateTargets, target) ? reinterpret_cast<void*>(&HookAllocate)
							: Contains(g_ReAllocateTargets, target) ? reinterpret_cast<void*>(&HookReAllocate) : nullptr;
						if (!hook) continue;
						if (g_SlotCount >= k_SlotCapacity) { ++g_SlotOverflow; continue; }
						void** slot = reinterpret_cast<void**>(&thunk->u1.Function);
						DWORD protection = 0;
						if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &protection)) continue;
						g_Slots[g_SlotCount++] = { slot, target };
						InterlockedExchangePointer(slot, hook);
						VirtualProtect(slot, sizeof(void*), protection, &protection);
					}
				}
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
			}
		}

		void PatchNewModules() {
			HMODULE modules[1024];
			DWORD needed = 0;
			if (!K32EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed)) return;
			if (needed == g_LastModuleBytes) return;
			g_LastModuleBytes = needed;
			const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
			const DWORD count = std::min<DWORD>(needed / sizeof(HMODULE), 1024);
			for (DWORD i = 0; i < count; ++i) {
				bool known = false;
				for (size_t m = 0; m < g_ModuleCount && !known; ++m) known = g_Modules[m] == modules[i];
				if (known || g_ModuleCount >= k_ModuleCapacity) continue;
				MODULEINFO info{};
				ModuleRange& range = g_ModuleRanges[g_ModuleCount];
				range = {};
				if (K32GetModuleInformation(GetCurrentProcess(), modules[i], &info, sizeof(info))) {
					range.Base = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
					range.Size = info.SizeOfImage;
				}
				K32GetModuleBaseNameA(GetCurrentProcess(), modules[i], range.Name, sizeof(range.Name));
				g_Modules[g_ModuleCount++] = modules[i];
				// ntdll is the hook target itself; it only gets a range for symbolization.
				if (modules[i] != ntdll) PatchModule(modules[i]);
			}
		}

		std::string Describe(HANDLE process, void* address) {
			const uintptr_t value = reinterpret_cast<uintptr_t>(address);
			std::string moduleName = "?";
			uintptr_t moduleBase = 0;
			for (size_t m = g_ModuleCount; m-- > 0;) {
				const ModuleRange& range = g_ModuleRanges[m];
				if (value >= range.Base && value < range.Base + range.Size) { moduleName = range.Name; moduleBase = range.Base; break; }
			}
			// Return addresses point past the call; look up the call instruction's line.
			const DWORD64 lookup = reinterpret_cast<DWORD64>(address) - 1;
			alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 1024];
			auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
			symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
			symbol->MaxNameLen = 1024;
			DWORD64 displacement = 0;
			std::string text = moduleName + "!";
			bool named = process && SymFromAddr(process, lookup, &displacement, symbol);
			if (named) {
				// Without a PDB DbgHelp names the nearest export (coreclr_set_error_writer for most of coreclr), which misleads.
				IMAGEHLP_MODULE64 moduleInfo{};
				moduleInfo.SizeOfStruct = sizeof(moduleInfo);
				named = SymGetModuleInfo64(process, lookup, &moduleInfo) && moduleInfo.SymType != SymExport && moduleInfo.SymType != SymNone;
			}
			if (named)
				text.append(symbol->Name, symbol->NameLen);
			else
				text += fmt::format("+0x{:x}", value - moduleBase);
			IMAGEHLP_LINE64 line{};
			line.SizeOfStruct = sizeof(line);
			DWORD lineDisplacement = 0;
			if (process && SymGetLineFromAddr64(process, lookup, &lineDisplacement, &line) && line.FileName)
				text += fmt::format(" ({}:{})", line.FileName, line.LineNumber);
			return text;
		}

		void WriteJsonString(std::ostream& out, std::string_view text) {
			out << '"';
			for (const char c : text) {
				switch (c) {
				case '"': out << "\\\""; break;
				case '\\': out << "\\\\"; break;
				case '\n': out << "\\n"; break;
				case '\r': out << "\\r"; break;
				case '\t': out << "\\t"; break;
				default:
					if (static_cast<unsigned char>(c) < 0x20) out << fmt::format("\\u{:04x}", static_cast<unsigned>(c));
					else out << c;
				}
			}
			out << '"';
		}

		void* ReserveZeroed(size_t bytes) {
			return VirtualAlloc(nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		}
	}

	bool HeapTrace::Start(const std::filesystem::path& outputDirectory) {
		if (g_Installed.load()) return false;
		std::error_code error;
		if (std::filesystem::exists(outputDirectory / "heap-summary.json", error)) {
			FNK_CORE_ERROR_TAG("HeapTrace", "Output already contains a heap trace: {}", Path::ToUtf8(outputDirectory));
			return false;
		}
		std::filesystem::create_directories(outputDirectory, error);
		g_Output = outputDirectory;

		const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
		const HMODULE kernel32 = GetModuleHandleW(L"kernel32.dll");
		const HMODULE kernelbase = GetModuleHandleW(L"kernelbase.dll");
		g_Allocate = reinterpret_cast<AllocateFn>(GetProcAddress(ntdll, "RtlAllocateHeap"));
		g_ReAllocate = reinterpret_cast<ReAllocateFn>(GetProcAddress(ntdll, "RtlReAllocateHeap"));
		if (!g_Allocate || !g_ReAllocate) return false;
		// HeapAlloc/HeapReAlloc are forwarders, so these usually resolve to the ntdll entry points; keep all spellings.
		g_AllocateTargets[0] = reinterpret_cast<void*>(g_Allocate);
		g_AllocateTargets[1] = kernel32 ? reinterpret_cast<void*>(GetProcAddress(kernel32, "HeapAlloc")) : nullptr;
		g_AllocateTargets[2] = kernelbase ? reinterpret_cast<void*>(GetProcAddress(kernelbase, "HeapAlloc")) : nullptr;
		g_ReAllocateTargets[0] = reinterpret_cast<void*>(g_ReAllocate);
		g_ReAllocateTargets[1] = kernel32 ? reinterpret_cast<void*>(GetProcAddress(kernel32, "HeapReAlloc")) : nullptr;
		g_ReAllocateTargets[2] = kernelbase ? reinterpret_cast<void*>(GetProcAddress(kernelbase, "HeapReAlloc")) : nullptr;

		g_Sites = static_cast<Site*>(ReserveZeroed(sizeof(Site) * k_SiteCapacity));
		g_Frames = static_cast<FrameTotals*>(ReserveZeroed(sizeof(FrameTotals) * k_FrameCapacity));
		g_SiteFrames = static_cast<SiteFrame*>(ReserveZeroed(sizeof(SiteFrame) * k_SiteFrameCapacity));
		if (!g_Sites || !g_Frames || !g_SiteFrames) {
			FNK_CORE_ERROR_TAG("HeapTrace", "Cannot reserve trace tables");
			return false;
		}
		g_MainThread = GetCurrentThreadId();
		g_Totals = {};
		g_SiteFrameCount = 0;
		g_FrameOverflowAllocations = 0;
		g_MaxFrame = 0;
		g_Frame.store(0);
		g_Installed.store(true);
		g_Recording.store(true);
		t_InHook = true;
		PatchNewModules();
		t_InHook = false;
		FNK_CORE_INFO_TAG("HeapTrace", "Recording native heap allocations ({} import slots in {} modules) into {}",
			g_SlotCount, g_ModuleCount, Path::ToUtf8(outputDirectory));
		return true;
	}

	bool HeapTrace::StartFromEnvironment() {
		const char* value = std::getenv("FUNKE_HEAP_TRACE");
		if (!value || !*value) return false;
		return Start(Path::FromUtf8(value));
	}

	bool HeapTrace::IsActive() noexcept { return g_Recording.load(std::memory_order_relaxed); }

	void HeapTrace::BeginFrame(uint64_t frame) noexcept {
		if (!g_Recording.load(std::memory_order_relaxed)) return;
		g_Frame.store(frame, std::memory_order_relaxed);
		const bool previous = t_InHook;
		t_InHook = true;
		PatchNewModules();
		t_InHook = previous;
	}

	HeapTraceTotals HeapTrace::GetTotals() noexcept {
		AcquireSRWLockShared(&g_Lock);
		const HeapTraceTotals totals = g_Totals;
		ReleaseSRWLockShared(&g_Lock);
		return totals;
	}

	void HeapTrace::Finish(bool symbolize) {
		if (!g_Installed.load() || !g_Recording.load()) return;
		AcquireSRWLockExclusive(&g_Lock);
		g_Recording.store(false);
		for (uint64_t i = 0; i < k_SiteCapacity; ++i)
			if (g_Sites[i].Used) FlushSiteFrame(g_Sites[i], static_cast<uint32_t>(i));
		ReleaseSRWLockExclusive(&g_Lock);
		for (size_t i = 0; i < g_SlotCount; ++i) {
			DWORD protection = 0;
			if (!VirtualProtect(g_Slots[i].Slot, sizeof(void*), PAGE_READWRITE, &protection)) continue;
			InterlockedExchangePointer(g_Slots[i].Slot, g_Slots[i].Original);
			VirtualProtect(g_Slots[i].Slot, sizeof(void*), protection, &protection);
		}
		const size_t restoredSlots = g_SlotCount;
		g_SlotCount = 0;

		try {
			HANDLE process = nullptr;
			if (symbolize) {
				wchar_t exePath[MAX_PATH];
				const DWORD length = GetModuleFileNameW(nullptr, exePath, MAX_PATH);
				const std::wstring searchPath = std::filesystem::path(std::wstring(exePath, length)).parent_path().wstring();
				SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS);
				if (SymInitializeW(GetCurrentProcess(), searchPath.c_str(), TRUE)) process = GetCurrentProcess();
				else FNK_CORE_WARN_TAG("HeapTrace", "DbgHelp unavailable; stacks keep module offsets only");
			}

			std::unordered_map<void*, std::string> names;
			auto name = [&](void* address) -> const std::string& {
				auto [it, inserted] = names.try_emplace(address);
				if (inserted) it->second = Describe(process, address);
				return it->second;
			};

			std::ofstream frames(g_Output / "heap-frames.csv");
			frames.imbue(std::locale::classic());
			frames << "frame,allocations,bytes,main_allocations,main_bytes,reallocations\n";
			const uint64_t lastFrame = std::min<uint64_t>(g_MaxFrame, k_FrameCapacity - 1);
			for (uint64_t f = 0; f <= lastFrame; ++f) {
				const FrameTotals& t = g_Frames[f];
				if (!t.Allocations) continue;
				frames << f << ',' << t.Allocations << ',' << t.Bytes << ',' << t.MainAllocations << ',' << t.MainBytes << ',' << t.Reallocations << '\n';
			}

			std::ofstream siteFrames(g_Output / "heap-site-frames.csv");
			siteFrames.imbue(std::locale::classic());
			siteFrames << "site,frame,allocations,bytes\n";
			for (uint64_t i = 0; i < g_SiteFrameCount; ++i) {
				const SiteFrame& sf = g_SiteFrames[i];
				siteFrames << sf.Site << ',' << sf.Frame << ',' << sf.Allocations << ',' << sf.Bytes << '\n';
			}

			std::ofstream sites(g_Output / "heap-sites.json");
			sites.imbue(std::locale::classic());
			sites << "[\n";
			bool first = true;
			for (uint64_t i = 0; i < k_SiteCapacity; ++i) {
				const Site& s = g_Sites[i];
				if (!s.Used) continue;
				sites << (first ? "" : ",\n") << "{\"site\":" << i << ",\"allocations\":" << s.Allocations << ",\"bytes\":" << s.Bytes
					<< ",\"reallocations\":" << s.Reallocations << ",\"mainAllocations\":" << s.MainAllocations << ",\"mainBytes\":" << s.MainBytes
					<< ",\"framesSeen\":" << s.FramesSeen << ",\"firstFrame\":" << s.FirstFrame << ",\"lastFrame\":" << s.LastFrame
					<< ",\"maxFrameAllocations\":" << s.MaxFrameAllocations << ",\"maxFrameBytes\":" << s.MaxFrameBytes << ",\"stack\":[";
				for (uint32_t d = 0; d < s.Depth; ++d) {
					if (d) sites << ',';
					WriteJsonString(sites, name(s.Frames[d]));
				}
				sites << "]}";
				first = false;
			}
			sites << "\n]\n";

			std::ofstream summary(g_Output / "heap-summary.json");
			summary.imbue(std::locale::classic());
			summary << "{\n  \"method\": \"in-process import-slot hook of HeapAlloc/HeapReAlloc (RtlAllocateHeap/RtlReAllocateHeap)\",\n"
				<< "  \"allocations\": " << g_Totals.Allocations << ",\n  \"bytes\": " << g_Totals.Bytes
				<< ",\n  \"reallocations\": " << g_Totals.Reallocations << ",\n  \"sites\": " << g_Totals.Sites
				<< ",\n  \"droppedSiteAllocations\": " << g_Totals.DroppedSites << ",\n  \"droppedSiteFrames\": " << g_Totals.DroppedSiteFrames
				<< ",\n  \"frameOverflowAllocations\": " << g_FrameOverflowAllocations << ",\n  \"maxFrame\": " << g_MaxFrame
				<< ",\n  \"patchedSlots\": " << restoredSlots << ",\n  \"slotOverflow\": " << g_SlotOverflow
				<< ",\n  \"symbolized\": " << (process ? "true" : "false") << ",\n  \"modules\": [";
			for (size_t m = 0; m < g_ModuleCount; ++m) {
				if (m) summary << ',';
				WriteJsonString(summary, g_ModuleRanges[m].Name);
			}
			summary << "]\n}\n";
			if (process) SymCleanup(process);
			summary.flush();
			if (!frames.good() || !siteFrames.good() || !sites.good() || !summary.good()) throw std::runtime_error("Cannot write heap trace");
			FNK_CORE_INFO_TAG("HeapTrace", "Wrote {} allocations / {} bytes in {} call stacks to {}",
				g_Totals.Allocations, g_Totals.Bytes, g_Totals.Sites, Path::ToUtf8(g_Output));
		}
		catch (const std::exception& error) {
			FNK_CORE_ERROR_TAG("HeapTrace", "{}", error.what());
		}
		// Hooks are restored and recording is off, so nothing reads the tables any more.
		VirtualFree(g_Sites, 0, MEM_RELEASE);
		VirtualFree(g_Frames, 0, MEM_RELEASE);
		VirtualFree(g_SiteFrames, 0, MEM_RELEASE);
		g_Sites = nullptr;
		g_Frames = nullptr;
		g_SiteFrames = nullptr;
		g_ModuleCount = 0;
		g_LastModuleBytes = 0;
		g_SlotOverflow = 0;
		g_Installed.store(false);
	}
#else
	bool HeapTrace::Start(const std::filesystem::path&) {
		FNK_CORE_WARN_TAG("HeapTrace", "Native heap tracing is only available in Windows non-Dist builds");
		return false;
	}
	bool HeapTrace::StartFromEnvironment() {
		const char* value = std::getenv("FUNKE_HEAP_TRACE");
		return value && *value ? Start(value) : false;
	}
	bool HeapTrace::IsActive() noexcept { return false; }
	void HeapTrace::BeginFrame(uint64_t) noexcept {}
	HeapTraceTotals HeapTrace::GetTotals() noexcept { return {}; }
	void HeapTrace::Finish(bool) {}
#endif

}
