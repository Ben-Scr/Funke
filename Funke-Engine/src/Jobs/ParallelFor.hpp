#pragma once

#include "Jobs/Job.hpp"
#include "Jobs/JobSystem.hpp"

#include <cstddef>
#include <memory>
#include <type_traits>
#include <utility>

namespace Funke {

	FUNKE_API size_t ComputeAutoGrainSize(size_t rangeLength, int workerCount);

	namespace Detail {

		using ChunkCallback = void (*)(void*, size_t, size_t);
		FUNKE_API void RunParallelChunks(size_t begin, size_t end, size_t grainSize, int workers,
			void* context, ChunkCallback callback);

		template <typename F>
		inline void InvokeParallelChunk(F& fn, size_t lo, size_t hi) {
			if constexpr (std::is_invocable_v<F&, size_t, size_t>) {
				fn(lo, hi);
			}
			else if constexpr (std::is_invocable_v<F&, size_t>) {
				for (size_t i = lo; i < hi; ++i) {
					fn(i);
				}
			}
			else {
				static_assert(sizeof(F) == 0,
					"ParallelFor body must be callable with (size_t) or (size_t, size_t)");
			}
		}

	} // namespace Detail

	template <typename F>
	JobHandle ParallelForAsync(size_t begin, size_t end, F&& fn, size_t grainSize = 0) {
		if (begin >= end) {
			return JobHandle{};
		}

		const int workers = JobSystem::GetWorkerCount();
		const size_t rangeLength = end - begin;

		if (grainSize == 0) {
			grainSize = ComputeAutoGrainSize(rangeLength, workers > 0 ? workers : 1);
		}
		if (grainSize == 0) {
			grainSize = 1;
		}

		const size_t numChunks = 1 + (rangeLength - 1) / grainSize;

		// Degenerate cases (single chunk, or no pool available): run
		// through the normal job path. If the pool is unavailable,
		// JobSystem::Enqueue runs inline and still completes the handle.
		if (numChunks <= 1 || workers <= 0) {
			auto fnPtr = std::make_shared<std::decay_t<F>>(std::forward<F>(fn));
			auto block = JobInternal::CreateBlock(1);
			JobInternal::Enqueue(block, [fnPtr, begin, end]() {
				Detail::InvokeParallelChunk(*fnPtr, begin, end);
			});
			return JobHandle(std::move(block));
		}

		auto fnPtr = std::make_shared<std::decay_t<F>>(std::forward<F>(fn));
		auto block = JobInternal::CreateBlock(static_cast<int>(numChunks));

		size_t submitted = 0;
		try {
			for (; submitted < numChunks; ++submitted) {
				const size_t lo = begin + submitted * grainSize;
				const size_t hi = grainSize < end - lo ? lo + grainSize : end;
				JobInternal::Enqueue(block, [fnPtr, lo, hi]() {
					Detail::InvokeParallelChunk(*fnPtr, lo, hi);
				});
			}
		}
		catch (...) {
			// Accepted partitions still own the caller's captures until they finish.
			for (; submitted < numChunks; ++submitted) JobInternal::NotifyOne(block);
			Job::Wait(JobHandle(block));
			throw;
		}

		return JobHandle(std::move(block));
	}

	template <typename F>
	void ParallelFor(size_t begin, size_t end, F&& fn, size_t grainSize = 0) {
		if (begin >= end) return;

		const int workers = JobSystem::GetWorkerCount();
		// All participants finish before this call returns, so even move-only bodies can live on the stack.
		using Body = std::decay_t<F>;
		Body body(std::forward<F>(fn));
		Detail::RunParallelChunks(begin, end, grainSize, workers, &body, [](void* context, size_t lo, size_t hi) {
			Detail::InvokeParallelChunk(*static_cast<Body*>(context), lo, hi);
		});
	}

} // namespace Funke
