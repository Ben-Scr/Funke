#include "pch.hpp"

#include "Jobs/JobSystem.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Core/Platform.hpp"

#include "Profiling/Profiler.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include <blockingconcurrentqueue.h>


namespace Funke {

	namespace {

		struct JobEntry {
			std::function<void()> Work;
			std::shared_ptr<JobControlBlock> Completion;
		};

		moodycamel::BlockingConcurrentQueue<JobEntry> s_Queue;

		// Single PoolState atomic: previously two independent atomics let Shutdown flip Running between the Enqueue load and the actual insert, stranding jobs.
		enum class PoolState : uint8_t { Uninit = 0, Running = 1, ShuttingDown = 2 };
		std::atomic<PoolState>           s_State{ PoolState::Uninit };
		std::vector<std::thread>         s_Workers;

		// Hot-path readers (GetWorkerCount on the render thread, ParallelFor) must
		// NOT touch s_Workers — a concurrent Reconfigure/Shutdown mutates the vector.
		// Mirror the size into an atomic instead.
		std::atomic<int>                 s_WorkerCount{ 0 };
		std::atomic<uint32_t>            s_ParallelWorkloads{ k_AllParallelWorkloads };

		// Serializes the multi-step structural transitions (Initialize/Shutdown/
		// Reconfigure) against each other. Reconfigure re-enters Shutdown+Initialize,
		// so this is recursive. Hot-path readers stay lock-free via s_State/s_WorkerCount.
		std::recursive_mutex             s_LifecycleMutex;

		thread_local int                 t_WorkerIndex = -1;

		int ResolveAutoWorkerCount(int requested) {
			if (requested > 0) {
#if defined(__EMSCRIPTEN__)
				return std::min(requested, 8);
#else
				return std::min(requested, 32);
#endif
			}

			unsigned int hw = std::thread::hardware_concurrency();
			if (hw == 0) hw = 4; // hardware_concurrency may return 0 on unusual platforms.

			int autoCount = static_cast<int>(hw) - 1;
#if FUNKE_WITH_SCRIPTING
			// Cap at hw-2: leaves headroom for the .NET ThreadPool (Funke.Jobs) and main thread on 4-core hosts.
			autoCount = std::min(autoCount, static_cast<int>(hw) - 2);
#endif
#if defined(__EMSCRIPTEN__)
			// The page starts a fixed number of Web Workers (PTHREAD_POOL_SIZE in the Web CMakeLists).
			autoCount = std::min(autoCount, 8);
#endif
			if (autoCount < 2)  autoCount = 2;
			if (autoCount > 16) autoCount = 16;
			return autoCount;
		}

		void SetWorkerThreadName(int workerIndex) {
			char name[32];
			std::snprintf(name, sizeof(name), "Funke Worker %d", workerIndex);
			Platform::SetCurrentThreadName(name);
			FUNKE_PROFILE_THREAD_NAME(name);
		}

		template<class F>
		void InvokeGuarded(F&& invoke) {
			try {
				invoke();
			}
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("JobSystem", "Job failed: {}", e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("JobSystem", "Job failed: unknown exception");
			}
		}

		void ExecuteJob(JobEntry&& job) {
			FUNKE_PROFILE_SCOPE("JobSystem::Job");
			struct CompletionGuard {
				std::shared_ptr<JobControlBlock> Block;
				~CompletionGuard() { JobInternal::NotifyOne(Block); }
			} completion{std::move(job.Completion)};
			// Script DLLs may unload as soon as Wait returns; destroy their callable before signaling.
			auto work = std::move(job.Work);
			job.Work = nullptr;
			if (work) InvokeGuarded(work);
		}

		void WorkerMain(int workerIndex) {
			t_WorkerIndex = workerIndex;
			SetWorkerThreadName(workerIndex);

			JobEntry job;
			while (s_State.load(std::memory_order_acquire) == PoolState::Running) {
				if (s_Queue.wait_dequeue_timed(job, std::chrono::milliseconds(50))) {
					ExecuteJob(std::move(job));
				}
			}

			while (s_Queue.try_dequeue(job)) {
				ExecuteJob(std::move(job));
			}
		}

		void EnqueueJob(JobEntry job) {
			if (!job.Work && !job.Completion) return;
			if (s_State.load(std::memory_order_acquire) != PoolState::Running) {
				ExecuteJob(std::move(job));
				return;
			}
			if (!s_Queue.enqueue(std::move(job))) {
				ExecuteJob(std::move(job));
				return;
			}
			if (s_State.load(std::memory_order_acquire) != PoolState::Running) {
				JobEntry drained;
				while (s_Queue.try_dequeue(drained)) ExecuteJob(std::move(drained));
			}
		}

	} // namespace

	void Detail::RunParallelChunks(size_t begin, size_t end, size_t grainSize, int workers,
		void* context, ChunkCallback callback) {
		FUNKE_PROFILE_SCOPE("JobSystem::ParallelFor");
		if (grainSize == 0) {
			grainSize = ComputeAutoGrainSize(end - begin, workers);
			// Keep the logical partitions, but don't wake a large pool for a small automatic loop.
			// Explicit grains (e.g. skinning batches) can use every worker even for tiny ranges.
			const size_t budget = std::max<size_t>(2, (end - begin) / 2048);
			workers = static_cast<int>(std::min<size_t>(workers, budget));
		}
		if (workers <= 0 || grainSize >= end - begin) {
			InvokeGuarded([&] { callback(context, begin, end); });
			return;
		}

		// Queue at most one participant per worker. The caller also drains partitions.
		// Claim the next range dynamically so slow partitions don't stall a static group.
		std::atomic<size_t> next{begin};
		auto drain = [&] {
			size_t lo = next.load(std::memory_order_relaxed);
			while (lo < end) {
				const size_t hi = lo + std::min(grainSize, end - lo);
				if (!next.compare_exchange_weak(lo, hi, std::memory_order_relaxed)) continue;
				InvokeGuarded([&] { callback(context, lo, hi); });
				lo = next.load(std::memory_order_relaxed);
			}
		};

		const int participants = static_cast<int>(std::min<size_t>(workers, (end - begin - 1) / grainSize));
		auto block = JobInternal::CreateBlock(participants);
		int submitted = 0;
		try {
			for (; submitted < participants; ++submitted) JobInternal::Enqueue(block, std::ref(drain));
			drain();
		}
		catch (...) {
			// Don't unwind the caller's stack until all accepted participants have released it.
			for (; submitted < participants; ++submitted) JobInternal::NotifyOne(block);
			Job::Wait(JobHandle(block));
			throw;
		}
		Job::Wait(JobHandle(std::move(block)));
	}

	void JobSystem::Initialize(const JobSystemSpec& spec) {
		std::lock_guard<std::recursive_mutex> lifecycle(s_LifecycleMutex);
		if (s_State.load(std::memory_order_acquire) != PoolState::Uninit) {
			FNK_CORE_WARN_TAG("JobSystem", "Initialize called twice — ignoring second call");
			return;
		}

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
		// Browser builds without SharedArrayBuffer have no threads; Enqueue runs jobs inline while the pool is down.
		(void)spec;
		FNK_CORE_INFO_TAG("JobSystem", "No thread support on this platform; jobs run inline");
		return;
#endif
		const int workerCount = ResolveAutoWorkerCount(spec.WorkerCount);

		s_Workers.reserve(static_cast<size_t>(workerCount));
		// Flip state to Running BEFORE spawning workers so the first thing
		// each WorkerMain sees is the live state, not Uninit.
		s_State.store(PoolState::Running, std::memory_order_release);
		for (int i = 0; i < workerCount; ++i) {
			s_Workers.emplace_back(WorkerMain, i);
		}
		s_WorkerCount.store(workerCount, std::memory_order_release);

		FNK_CORE_INFO_TAG("JobSystem", "Started with {} worker thread(s)", workerCount);
	}

	void JobSystem::Shutdown() {
		// A worker joining itself throws resource_deadlock_would_occur and would wedge the pool in ShuttingDown.
		if (IsCallerWorker()) {
			FNK_CORE_ERROR_TAG("JobSystem", "Shutdown/Reconfigure cannot be called from a job worker thread");
			return;
		}
		std::lock_guard<std::recursive_mutex> lifecycle(s_LifecycleMutex);
		if (s_State.load(std::memory_order_acquire) != PoolState::Running) {
			return;
		}

		s_State.store(PoolState::ShuttingDown, std::memory_order_release);

		// Poison-pill wake: N empty jobs unblock workers so the Running check fires promptly; genuine work that slipped in is drained by WorkerMain's post-loop.
		const size_t workerCount = s_Workers.size();
		for (size_t i = 0; i < workerCount; ++i) {
			s_Queue.enqueue(JobEntry{});
		}

		for (auto& worker : s_Workers) {
			if (worker.joinable()) {
				worker.join();
			}
		}
		s_Workers.clear();
		s_WorkerCount.store(0, std::memory_order_release);

		// Run (not discard) anything that slipped in after the workers drained: a dropped job never signals its handle, so Job::Wait would spin forever.
		// Jobs enqueued from here on see ShuttingDown and run inline.
		JobEntry leftover;
		while (s_Queue.try_dequeue(leftover)) {
			ExecuteJob(std::move(leftover));
		}

		s_State.store(PoolState::Uninit, std::memory_order_release);
		FNK_CORE_INFO_TAG("JobSystem", "Stopped");
	}

	int JobSystem::Reconfigure(int workerCount) {
		if (IsCallerWorker()) {
			FNK_CORE_ERROR_TAG("JobSystem", "Reconfigure cannot be called from a job worker thread");
			return GetWorkerCount();
		}
		std::lock_guard<std::recursive_mutex> lifecycle(s_LifecycleMutex);
		Shutdown();
		JobSystemSpec spec;
		spec.WorkerCount = workerCount;
		Initialize(spec);
		return GetWorkerCount();
	}

	void JobSystem::SetParallelWorkloads(uint32_t workloads) {
		s_ParallelWorkloads.store(workloads & k_AllParallelWorkloads, std::memory_order_relaxed);
	}

	uint32_t JobSystem::GetParallelWorkloads() {
		return s_ParallelWorkloads.load(std::memory_order_relaxed);
	}

	bool JobSystem::CanParallelize(ParallelWorkload workload) {
		return (GetParallelWorkloads() & static_cast<uint32_t>(workload)) != 0 && GetWorkerCount() > 1;
	}

	bool JobSystem::IsInitialized() {
		return s_State.load(std::memory_order_acquire) == PoolState::Running;
	}

	int JobSystem::GetWorkerCount() {
		// Lock-free read of the mirrored count; never touches s_Workers (which a
		// concurrent Reconfigure/Shutdown may be mutating).
		return s_WorkerCount.load(std::memory_order_acquire);
	}

	bool JobSystem::IsCallerWorker() {
		return t_WorkerIndex >= 0;
	}

	int JobSystem::GetWorkerIndex() {
		return t_WorkerIndex;
	}

	void JobSystem::Enqueue(std::function<void()> work) {
		EnqueueJob({std::move(work), {}});
	}

	void JobInternal::Enqueue(const std::shared_ptr<JobControlBlock>& block, std::function<void()> work) {
		EnqueueJob({std::move(work), block});
	}

	bool JobSystem::TryPopAndRun() {
		JobEntry job;
		if (!s_Queue.try_dequeue(job)) {
			return false;
		}
		ExecuteJob(std::move(job));
		return true;
	}

} // namespace Funke
