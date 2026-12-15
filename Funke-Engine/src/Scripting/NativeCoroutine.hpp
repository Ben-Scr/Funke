#pragma once

#include "Core/Export.hpp"
#include <coroutine>
#include <cstdint>
#include <exception>
#include <functional>
#include <utility>

namespace Funke {
	class NativeScript;

	struct WaitForNextFrame {};
	struct WaitForFixedUpdate {};
	struct WaitForFrames { uint32_t Count; };
	struct WaitForSeconds { float Seconds; };
	struct WaitUntil { std::function<bool()> Predicate; };

	// Only the script host may resume a suspended frame. No continuation can outlive its DLL.
	class Coroutine {
	public:
		struct promise_type {
			enum class Phase { Update, Fixed, Time, Predicate };
			Phase Next = Phase::Update;
			uint32_t Frames = 1;
			float Seconds = 0;
			std::function<bool()> Predicate;
			std::exception_ptr Error;

			Coroutine get_return_object() noexcept { return Coroutine(Handle::from_promise(*this)); }
			std::suspend_always initial_suspend() const noexcept { return {}; }
			std::suspend_always final_suspend() const noexcept { return {}; }
			void return_void() const noexcept {}
			void unhandled_exception() noexcept { Error = std::current_exception(); }

			std::suspend_always await_transform(WaitForFrames wait) noexcept {
				Next = Phase::Update;
				Frames = wait.Count;
				return {};
			}
			std::suspend_always await_transform(WaitForNextFrame) noexcept { return await_transform(WaitForFrames{1}); }
			std::suspend_always await_transform(WaitForFixedUpdate) noexcept {
				Next = Phase::Fixed;
				return {};
			}
			std::suspend_always await_transform(WaitForSeconds wait) noexcept {
				Next = Phase::Time;
				Seconds = wait.Seconds;
				return {};
			}
			std::suspend_always await_transform(WaitUntil wait) noexcept {
				Next = Phase::Predicate;
				Predicate = std::move(wait.Predicate);
				return {};
			}
		};
		using Handle = std::coroutine_handle<promise_type>;
		Coroutine(Coroutine&& other) noexcept : m_Handle(std::exchange(other.m_Handle, {})) {}
		~Coroutine() { if (m_Handle) m_Handle.destroy(); }

	private:
		friend class NativeScriptHost;
		explicit Coroutine(Handle handle) : m_Handle(handle) {}
		Handle m_Handle;
	};

	namespace NativeCoroutines {
		FUNKE_API uint64_t Run(NativeScript* owner, Coroutine routine);
		FUNKE_API void Cancel(NativeScript* owner, uint64_t id);
	}
}
