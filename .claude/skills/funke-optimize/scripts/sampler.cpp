// Sampling CPU profiler for Windows x64 that needs no admin rights:
//   sampler.exe <pid> <seconds> <out.txt> [--wall]
// Samples the threads that computed since the last tick and writes time per function, own and inclusive, for the
// whole process and its busiest thread. <out.txt>.stacks holds one stack per line, innermost function first.
// --wall also samples the process's first thread while it waits. Symbols come from the PDBs next to the modules.
// Build: cl /O2 /EHsc /std:c++20 sampler.cpp
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#include <timeapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "winmm.lib")

namespace {
	constexpr SIZE_T k_StackBytes = 48 * 1024;
	constexpr ULONG64 k_MinCycles = 200'000; // about 0.05 ms, so threads that only woke up briefly are skipped
	constexpr int k_ThreadRefreshTicks = 25;

	struct Sample {
		DWORD Thread = 0;
		CONTEXT Context{};
		std::vector<char> Stack;
		std::vector<DWORD64> Frames;
	};

	struct Thread {
		HANDLE Handle = nullptr;
		ULONG64 Cycles = 0;
		ULONGLONG Created = 0;
	};

	const Sample* s_Unwinding = nullptr;

	ULONGLONG ToTicks(FILETIME time) { return ULONGLONG(time.dwHighDateTime) << 32 | time.dwLowDateTime; }

	// The stack was copied while the thread stood still; by now the live one has changed.
	BOOL CALLBACK ReadCopiedStack(HANDLE process, DWORD64 address, PVOID buffer, DWORD size, LPDWORD read) {
		const DWORD64 low = s_Unwinding->Context.Rsp;
		if (address >= low && address + size <= low + s_Unwinding->Stack.size()) {
			std::memcpy(buffer, s_Unwinding->Stack.data() + (address - low), size);
			*read = size;
			return TRUE;
		}
		SIZE_T got = 0;
		const BOOL ok = ReadProcessMemory(process, reinterpret_cast<void*>(address), buffer, size, &got);
		*read = DWORD(got);
		return ok;
	}

	void AddNewThreads(DWORD pid, std::unordered_map<DWORD, Thread>& threads) {
		const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		if (snapshot == INVALID_HANDLE_VALUE) return;
		THREADENTRY32 entry{ sizeof(entry) };
		for (BOOL ok = Thread32First(snapshot, &entry); ok; ok = Thread32Next(snapshot, &entry)) {
			if (entry.th32OwnerProcessID != pid || threads.count(entry.th32ThreadID)) continue;
			Thread thread;
			thread.Handle = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, entry.th32ThreadID);
			if (!thread.Handle) continue;
			FILETIME created, exited, kernel, user;
			if (GetThreadTimes(thread.Handle, &created, &exited, &kernel, &user)) thread.Created = ToTicks(created);
			QueryThreadCycleTime(thread.Handle, &thread.Cycles);
			threads[entry.th32ThreadID] = thread;
		}
		CloseHandle(snapshot);
	}

	DWORD FirstThread(const std::unordered_map<DWORD, Thread>& threads) {
		DWORD first = 0;
		ULONGLONG oldest = ~0ull;
		for (const auto& [id, thread] : threads)
			if (thread.Created < oldest) { oldest = thread.Created; first = id; }
		return first;
	}

	// Only copies while the thread is suspended; unwinding there could deadlock and slows the program down.
	bool Capture(HANDLE process, HANDLE thread, Sample& sample) {
		sample.Stack.resize(k_StackBytes);
		if (SuspendThread(thread) == DWORD(-1)) return false;
		sample.Context.ContextFlags = CONTEXT_FULL;
		const bool ok = GetThreadContext(thread, &sample.Context) != 0;
		SIZE_T got = 0;
		if (ok) {
			// A read past the end of the stack fails completely, so try smaller pieces.
			for (SIZE_T want = k_StackBytes; want >= 1024; want /= 2) {
				if (ReadProcessMemory(process, reinterpret_cast<void*>(sample.Context.Rsp), sample.Stack.data(), want, &got)) break;
				got = 0;
			}
		}
		ResumeThread(thread);
		sample.Stack.resize(got);
		return ok;
	}

	void Unwind(HANDLE process, Sample& sample) {
		s_Unwinding = &sample;
		CONTEXT context = sample.Context;
		STACKFRAME64 frame{};
		frame.AddrPC = { context.Rip, 0, AddrModeFlat };
		frame.AddrFrame = { context.Rbp, 0, AddrModeFlat };
		frame.AddrStack = { context.Rsp, 0, AddrModeFlat };
		for (int depth = 0; depth < 128; ++depth) {
			if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, GetCurrentThread(), &frame, &context, ReadCopiedStack,
				SymFunctionTableAccess64, SymGetModuleBase64, nullptr) || !frame.AddrPC.Offset) break;
			sample.Frames.push_back(frame.AddrPC.Offset);
		}
		std::vector<char>().swap(sample.Stack);
	}

	class SymbolNames {
	public:
		explicit SymbolNames(HANDLE process) : m_Process(process) {}
		const std::string& Of(DWORD64 address) {
			if (const auto found = m_Names.find(address); found != m_Names.end()) return found->second;
			alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512]{};
			auto* symbol = reinterpret_cast<SYMBOL_INFO*>(buffer);
			symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
			symbol->MaxNameLen = 511;
			IMAGEHLP_MODULE64 module{};
			module.SizeOfStruct = sizeof(module);
			std::string name = SymGetModuleInfo64(m_Process, address, &module) ? module.ModuleName : "?";
			DWORD64 offset = 0;
			name += SymFromAddr(m_Process, address, &offset, symbol) ? std::string("!") + symbol->Name : "!<unknown>";
			return m_Names[address] = std::move(name);
		}
	private:
		HANDLE m_Process;
		std::unordered_map<DWORD64, std::string> m_Names;
	};

	void WriteTable(FILE* out, const char* title, const std::unordered_map<std::string, size_t>& counts, size_t total) {
		std::vector<std::pair<size_t, std::string>> rows;
		for (const auto& [name, count] : counts) rows.push_back({ count, name });
		std::sort(rows.rbegin(), rows.rend());
		std::fprintf(out, "\n## %s (%zu samples)\n", title, total);
		for (size_t i = 0; i < rows.size() && i < 90; ++i)
			std::fprintf(out, "%6.2f%% %6zu %s\n", 100.0 * double(rows[i].first) / double(std::max<size_t>(total, 1)), rows[i].first, rows[i].second.c_str());
	}

	void WriteReport(FILE* out, const char* title, const std::vector<Sample>& samples, SymbolNames& names, DWORD only) {
		std::unordered_map<std::string, size_t> inclusive, exclusive;
		size_t total = 0;
		for (const Sample& sample : samples) {
			if (only && sample.Thread != only) continue;
			++total;
			std::set<std::string> seen; // a recursive function counts once per sample
			for (size_t i = 0; i < sample.Frames.size(); ++i) {
				const std::string& name = names.Of(sample.Frames[i]);
				if (i == 0) ++exclusive[name];
				if (seen.insert(name).second) ++inclusive[name];
			}
		}
		WriteTable(out, (std::string(title) + ", own time").c_str(), exclusive, total);
		WriteTable(out, (std::string(title) + ", including callees").c_str(), inclusive, total);
	}
}

int main(int argc, char** argv) {
	if (argc < 4) {
		std::printf("usage: sampler <pid> <seconds> <out.txt> [--wall]\n");
		return 1;
	}
	const DWORD pid = std::strtoul(argv[1], nullptr, 10);
	const double seconds = std::atof(argv[2]);
	const bool wall = argc > 4 && std::string(argv[4]) == "--wall";

	const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
	if (!process) {
		std::printf("cannot open process %lu (error %lu)\n", pid, GetLastError());
		return 1;
	}
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
	if (!SymInitialize(process, nullptr, TRUE)) {
		std::printf("cannot load symbols (error %lu)\n", GetLastError());
		return 1;
	}

	timeBeginPeriod(1);
	std::unordered_map<DWORD, Thread> threads;
	std::vector<Sample> samples;
	const ULONGLONG end = GetTickCount64() + ULONGLONG(seconds * 1000);
	for (int tick = 0; GetTickCount64() < end; ++tick) {
		if (tick % k_ThreadRefreshTicks == 0) AddNewThreads(pid, threads);
		DWORD code = 0;
		if (GetExitCodeProcess(process, &code) && code != STILL_ACTIVE) break;
		const DWORD first = wall ? FirstThread(threads) : 0;
		for (auto& [id, thread] : threads) {
			ULONG64 cycles = 0;
			if (!QueryThreadCycleTime(thread.Handle, &cycles)) continue;
			const bool computed = cycles - thread.Cycles > k_MinCycles;
			thread.Cycles = cycles;
			if (!computed && id != first) continue;
			Sample sample;
			sample.Thread = id;
			if (Capture(process, thread.Handle, sample)) samples.push_back(std::move(sample));
		}
		Sleep(1);
	}
	timeEndPeriod(1);

	SymRefreshModuleList(process);
	for (Sample& sample : samples) Unwind(process, sample);

	FILE* out = nullptr;
	FILE* stacks = nullptr;
	if (fopen_s(&out, argv[3], "w") || fopen_s(&stacks, (std::string(argv[3]) + ".stacks").c_str(), "w")) {
		std::printf("cannot write %s\n", argv[3]);
		return 1;
	}
	std::map<DWORD, size_t> perThread;
	for (const Sample& sample : samples) ++perThread[sample.Thread];
	DWORD busiest = 0;
	size_t most = 0;
	std::fprintf(out, "# %zu samples%s\n\n# samples per thread\n", samples.size(), wall ? ", first thread also while waiting" : "");
	for (const auto& [id, count] : perThread) {
		std::fprintf(out, "T%lu %zu\n", id, count);
		if (count > most) { most = count; busiest = id; }
	}
	SymbolNames names(process);
	WriteReport(out, "All threads", samples, names, 0);
	if (busiest) WriteReport(out, ("Busiest thread T" + std::to_string(busiest)).c_str(), samples, names, busiest);
	for (const Sample& sample : samples) {
		if (sample.Thread != busiest) continue;
		for (const DWORD64 address : sample.Frames) std::fprintf(stacks, "%s;", names.Of(address).c_str());
		std::fprintf(stacks, "\n");
	}
	std::fclose(stacks);
	std::fclose(out);
	std::printf("wrote %s (%zu samples)\n", argv[3], samples.size());
	return 0;
}
