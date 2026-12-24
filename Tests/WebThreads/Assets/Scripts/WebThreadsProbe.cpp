// QAL-020: the same job workloads in the sequential and the threaded Web player. Every result is compared with a
// plain loop on the main thread, so a wrong order, a lost job or a job that never ran fails instead of looking fast.
#include <Funke/Scripting.hpp>
#include <Jobs/Job.hpp>
#include <Jobs/JobSystem.hpp>
#include <Jobs/ParallelFor.hpp>
#include <Serialization/Path.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	void Emit(const std::string& json) {
		std::printf("WEBTHREADS %s\n", json.c_str());
		std::fflush(stdout);
	}

	void Check(const char* key, bool ok) {
		Emit(std::string("{\"kind\":\"check\",\"key\":\"") + key + "\",\"ok\":" + (ok ? "true" : "false") + "}");
	}

	// Heavy per item: rows of a Mandelbrot picture, uneven cost like real gameplay jobs.
	uint64_t Row(size_t y) {
		uint64_t sum = 0;
		for (int x = 0; x < 512; ++x) {
			const double cx = -2.0 + x * (3.0 / 512), cy = -1.5 + static_cast<double>(y) * (3.0 / 512);
			double zx = 0, zy = 0;
			int i = 0;
			for (; i < 96 && zx * zx + zy * zy < 4; ++i) {
				const double next = zx * zx - zy * zy + cx;
				zy = 2 * zx * zy + cy;
				zx = next;
			}
			sum += static_cast<uint64_t>(i) * (x + 1);
		}
		return sum;
	}

	// Light per item: the scheduling overhead dominates.
	uint64_t Light(size_t i) { return (i * 2654435761u) >> 7; }

	uint64_t Sequential(size_t count, uint64_t (*body)(size_t)) {
		uint64_t sum = 0;
		for (size_t i = 0; i < count; ++i) sum += body(i);
		return sum;
	}

	uint64_t Jobs(size_t count, uint64_t (*body)(size_t), size_t grain) {
		std::atomic<uint64_t> sum{ 0 };
		ParallelFor(0, count, [&](size_t lo, size_t hi) {
			uint64_t part = 0;
			for (size_t i = lo; i < hi; ++i) part += body(i);
			sum.fetch_add(part, std::memory_order_relaxed);
		}, grain);
		return sum.load();
	}
}

class WebThreadsProbe : public NativeScript {
	struct Workload {
		const char* Name;
		size_t Count;
		uint64_t (*Body)(size_t);
		size_t Grain;
	};
	static constexpr int k_Warmup = 5, k_Samples = 30;
	std::vector<double> m_Plain, m_Jobs;
	size_t m_Current = 0;
	int m_Frame = 0;
	bool m_Same = true;

	void RunChecks() {
		const int workers = JobSystem::GetWorkerCount();
		Emit("{\"kind\":\"start\",\"workers\":" + std::to_string(workers) + ",\"parallel\":"
			+ (JobSystem::IsParallel() ? "true" : "false") + "}");
		Check("capability", JobSystem::IsParallel() == (workers > 0));

		// Completion order: the second job reads what the first wrote.
		int value = 0;
		JobHandle first = Job::Schedule([&] { value = 20; });
		Job::Wait(first);
		JobHandle second = Job::Schedule([&] { value += 22; });
		Job::Wait(second);
		Check("dependency", value == 42 && first.IsComplete() && second.IsComplete());

		// A job that itself forks: with all workers busy the waits must still make progress.
		std::atomic<int> nested{ 0 };
		ParallelFor(0, 32, [&](size_t) { ParallelFor(0, 100, [&](size_t) { nested.fetch_add(1); }, 1); }, 1);
		Check("nested", nested.load() == 3200);

		// Worker file access is forwarded to the browser's main thread, which is waiting for this very job.
		const std::string file = (std::filesystem::path(Path::ExecutableDir()) / "project.json").string();
		size_t bytes = 0;
		Job::Wait(Job::Schedule([&] {
			std::ifstream in(file, std::ios::binary);
			bytes = std::string(std::istreambuf_iterator<char>(in), {}).size();
		}));
		Check("file-in-job", bytes > 0 && bytes == std::filesystem::file_size(file));

		JobHandle failing = Job::Schedule([] { throw std::runtime_error("expected by WebThreads"); });
		Job::Wait(failing);
		bool after = false;
		Job::Wait(Job::Schedule([&] { after = true; }));
		Check("job-after-exception", failing.IsComplete() && after);

		// Which threads did the work: several with a pool, none without.
		std::vector<std::atomic<int>> seen(33);
		std::atomic<uint64_t> work{ 0 }; // used, so the compiler keeps the rows: an empty loop ends before a worker wakes up
		ParallelFor(0, 256, [&](size_t y) { work.fetch_add(Row(y)); seen[static_cast<size_t>(JobSystem::GetWorkerIndex() + 1)].fetch_add(1); }, 1);
		const auto used = std::count_if(seen.begin() + 1, seen.end(), [](const auto& n) { return n.load() > 0; });
		Check("work-is-spread", work.load() == Sequential(256, Row) && (workers > 0 ? used > 1 : used == 0));
		Emit("{\"kind\":\"spread\",\"workersUsed\":" + std::to_string(used) + "}");
	}

public:
	void Start() override { RunChecks(); }

	void Update() override {
		static constexpr Workload k_Workloads[] = {
			{ "mandelbrot", 512, &Row, 8 },
			{ "light", 1'000'000, &Light, 16'384 },
			{ "small", 2'000, &Light, 64 },
		};
		if (m_Current >= std::size(k_Workloads)) return;
		const Workload& load = k_Workloads[m_Current];
		const auto now = [] { return std::chrono::steady_clock::now(); };
		const auto ms = [](auto from, auto to) { return std::chrono::duration<double, std::milli>(to - from).count(); };
		const auto a = now();
		const uint64_t expected = Sequential(load.Count, load.Body);
		const auto b = now();
		const uint64_t actual = Jobs(load.Count, load.Body, load.Grain);
		const auto c = now();
		m_Same = m_Same && expected == actual;
		if (++m_Frame <= k_Warmup) return;
		m_Plain.push_back(ms(a, b));
		m_Jobs.push_back(ms(b, c));
		if (m_Frame < k_Warmup + k_Samples) return;

		const auto median = [](std::vector<double>& v) { std::sort(v.begin(), v.end()); return v[v.size() / 2]; };
		char line[256];
		std::snprintf(line, sizeof(line), "{\"kind\":\"workload\",\"name\":\"%s\",\"plainMs\":%.4f,\"jobsMs\":%.4f,\"result\":\"%llu\"}",
			load.Name, median(m_Plain), median(m_Jobs), static_cast<unsigned long long>(actual));
		Emit(line);
		Check(load.Name, m_Same);
		m_Plain.clear();
		m_Jobs.clear();
		m_Frame = 0;
		m_Same = true;
		if (++m_Current == std::size(k_Workloads)) Emit("{\"kind\":\"done\"}");
	}
};

REGISTER_SCRIPT(WebThreadsProbe)
