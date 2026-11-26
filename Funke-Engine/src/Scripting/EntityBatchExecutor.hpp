#pragma once

#include "Core/Log.hpp"
#include "Jobs/JobSystem.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <type_traits>
#include <utility>

namespace Funke {
	inline bool EcbEnvironmentFlag(const char* name) {
#ifdef FNK_PLATFORM_WINDOWS
		char* value = nullptr;
		size_t length = 0;
		_dupenv_s(&value, &length, name);
		const bool enabled = value && value[0] == '1';
		std::free(value);
		return enabled;
#else
		const char* value = std::getenv(name);
		return value && value[0] == '1';
#endif
	}

	inline bool EcbParallelDiagnosticsEnabled() {
		static const bool enabled = EcbEnvironmentFlag("FUNKE_ECB_PARALLEL_DIAGNOSTICS");
		return enabled;
	}

	inline void EcbReportOrderedPlayback(int mode, size_t entities, size_t commands, const char* reason,
		uint32_t command = UINT32_MAX, uint32_t typeId = 0) {
		if (EcbParallelDiagnosticsEnabled()) FNK_CORE_INFO_TAG("EcbParallel",
			"mode={} path=ordered reason={} entities={} commands={} command={} type_id={}",
			mode, reason, entities, commands, command, typeId);
	}

	class EcbExecutor {
	public:
		explicit EcbExecutor(bool parallel) : m_Parallel(parallel) {
			static const bool serialKernels = EcbEnvironmentFlag("FUNKE_ECB_SERIAL_KERNELS");
			m_Diagnostics = EcbParallelDiagnosticsEnabled();
			m_Parallel &= !serialKernels;
			m_InlineReason = serialKernels ? "serial_kernels" : !parallel ? "auto_inline_threshold"
				: !JobSystem::IsInitialized() || JobSystem::GetWorkerCount() == 0 ? "workers_unavailable" : "below_kernel_grain";
		}

		template<typename Kernel>
		void operator()(size_t count, Kernel&& kernel) noexcept {
			Run(count, std::forward<Kernel>(kernel), 2048);
		}

		template<typename Kernel>
		void RunTasks(size_t count, Kernel&& kernel) noexcept {
			Run(count, std::forward<Kernel>(kernel), 1);
		}

		template<typename Kernel>
		void Run(size_t count, Kernel&& kernel, size_t grain) noexcept {
			static_assert(std::is_nothrow_invocable_v<Kernel&, size_t>);
			const size_t workers = m_Parallel && JobSystem::IsInitialized() && !JobSystem::IsCallerWorker()
				? std::min(static_cast<size_t>(JobSystem::GetWorkerCount()), count / grain) : 0;
			if (workers == 0) {
				for (size_t index = 0; index < count; ++index) kernel(index);
				return;
			}
			std::atomic<size_t> next{ 0 };
			std::shared_ptr<std::atomic<size_t>> pending;
			try { pending = std::make_shared<std::atomic<size_t>>(0); }
			catch (...) {
				m_InlineReason = "dispatch_unavailable";
				for (size_t index = 0; index < count; ++index) kernel(index);
				return;
			}
			auto run = [&]() noexcept {
				const int worker = JobSystem::GetWorkerIndex();
				for (;;) {
					const size_t begin = next.fetch_add(grain, std::memory_order_relaxed);
					if (begin >= count) break;
					const size_t end = std::min(count, begin + grain);
					if (m_Diagnostics) {
						const size_t active = m_Active.fetch_add(1, std::memory_order_relaxed) + 1;
						size_t maximum = m_MaxActive.load(std::memory_order_relaxed);
						while (maximum < active && !m_MaxActive.compare_exchange_weak(maximum, active, std::memory_order_relaxed)) {}
						if (worker >= 0) {
							m_WorkerItems.fetch_add(end - begin, std::memory_order_relaxed);
							if (grain == 1) m_WorkerPoolTasks.fetch_add(end - begin, std::memory_order_relaxed);
							m_WorkerMask.fetch_or(uint64_t{ 1 } << worker, std::memory_order_relaxed);
						}
					}
					for (size_t index = begin; index < end; ++index) kernel(index);
					if (m_Diagnostics) m_Active.fetch_sub(1, std::memory_order_relaxed);
				}
			};
			for (size_t worker = 0; worker < workers; ++worker) {
				pending->fetch_add(1, std::memory_order_relaxed);
				try {
					JobSystem::Enqueue([&, pending]() noexcept {
						run();
						pending->fetch_sub(1, std::memory_order_release);
						pending->notify_all();
					});
					m_InlineReason = "caller_completed_work";
				}
				catch (...) {
					m_InlineReason = "dispatch_unavailable";
					pending->fetch_sub(1, std::memory_order_release);
					break;
				}
			}
			run();
			// Waiting must not steal unrelated jobs while component objects are being constructed.
			for (size_t remaining = pending->load(std::memory_order_acquire); remaining != 0;
				remaining = pending->load(std::memory_order_acquire)) pending->wait(remaining, std::memory_order_acquire);
		}

		void Report(int mode, size_t entities, size_t commands) const {
			if (m_Diagnostics) FNK_CORE_INFO_TAG("EcbParallel",
				"mode={} path=staged execution={} reason={} entities={} commands={} worker_items={} worker_pool_tasks={} worker_mask={} max_active={}",
				mode, m_WorkerItems.load() != 0 ? "workers" : "inline", m_WorkerItems.load() != 0 ? "none" : m_InlineReason,
				entities, commands, m_WorkerItems.load(), m_WorkerPoolTasks.load(), m_WorkerMask.load(), m_MaxActive.load());
		}

	private:
		bool m_Parallel;
		bool m_Diagnostics;
		const char* m_InlineReason;
		std::atomic<size_t> m_WorkerItems{ 0 };
		std::atomic<size_t> m_WorkerPoolTasks{ 0 };
		std::atomic<uint64_t> m_WorkerMask{ 0 };
		std::atomic<size_t> m_Active{ 0 };
		std::atomic<size_t> m_MaxActive{ 0 };
	};

	struct EcbSerialExecutor {
		template<typename Kernel>
		void operator()(size_t count, Kernel&& kernel) const noexcept {
			for (size_t index = 0; index < count; ++index) kernel(index);
		}
	};
}
