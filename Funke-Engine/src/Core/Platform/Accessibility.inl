#include "Core/Platform/Accessibility.hpp"
#include <memory>

namespace Funke::Platform {
	namespace {
		using Items = std::vector<AccessibleItem>;
		std::mutex s_AccessMutex;
		const void* s_AccessOwner = nullptr;
		uint64_t s_AccessSession = 0;
		std::shared_ptr<const Items> s_AccessItems;
		std::deque<AccessibleAction> s_AccessActions;
	}

	bool RequestAccessibility(uint64_t session, uint64_t id, uint32_t action) {
		std::lock_guard lock(s_AccessMutex);
		if (!s_AccessItems || session != s_AccessSession || !action || (action & (action - 1)) || s_AccessActions.size() >= 64) return false;
		for (const auto& item : *s_AccessItems) {
			if (item.Id != id || !(item.Actions & action)) continue;
			s_AccessActions.push_back({ id, action });
			return true;
		}
		return false;
	}

	bool PollAccessibility(const void* owner, AccessibleAction& action) {
		std::lock_guard lock(s_AccessMutex);
		if (owner != s_AccessOwner || s_AccessActions.empty()) return false;
		action = s_AccessActions.front();
		s_AccessActions.pop_front();
		return true;
	}
}

#if defined(FNK_PLATFORM_WINDOWS)
#include "Core/Platform/AccessibilityWindows.inl"
#elif defined(FNK_PLATFORM_ANDROID)
extern "C" JNIEXPORT jboolean JNICALL Java_dev_funke_player_FunkeAccessibility_nativeAction(
	JNIEnv*, jclass, jlong session, jlong id, jint action) {
	return Funke::Platform::RequestAccessibility(session, id, action);
}
#endif

namespace Funke::Platform {
	namespace {
		bool UpdateAdapter(SDL_Window* window, uint64_t session, const Items& items, const Items* old) {
#if defined(FNK_PLATFORM_WINDOWS)
			auto hwnd = window ? static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
				SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)) : nullptr;
			return UpdateMSAA(hwnd, session, items, old);
#elif defined(FNK_PLATFORM_ANDROID)
			// One JNI call per changed snapshot. Android ABIs are little endian.
			std::string bytes;
			auto write = [&](const auto& value) { bytes.append(reinterpret_cast<const char*>(&value), sizeof(value)); };
			for (const auto& item : items) {
				write(item.Id); write(item.Role); write(item.State); write(item.Actions);
				write(item.X); write(item.Y); write(item.Width); write(item.Height); write(item.Value);
				write(item.Shape.Count);
				for (uint32_t i = 0; i < item.Shape.Count; ++i) {
					write(item.Shape.Points[i].X);
					write(item.Shape.Points[i].Y);
				}
				for (auto* text : { &item.Name, &item.Text }) {
					write(uint32_t(text->size()));
					bytes.append(*text);
				}
			}
			bool sent = false;
			WithActivityMethod("updateAccessibility", "(J[B)V", [&](JNIEnv* env, jobject activity, jmethodID method) {
				jbyteArray data = ToJavaBytes(env, bytes);
				env->CallVoidMethod(activity, method, jlong(session), data);
				sent = !env->ExceptionCheck();
				env->DeleteLocalRef(data);
			});
			return sent;
#elif defined(FNK_PLATFORM_IOS)
			auto* ui = window ? SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr) : nullptr;
			UpdateVoiceOver(ui, session, items);
			return ui != nullptr;
#else
			return false;
#endif
		}
	}

	bool PublishAccessibility(const void* owner, SDL_Window* window, const Items& items) {
		if (!owner || !window || items.empty()) { ClearAccessibility(owner); return false; }
		std::shared_ptr<const Items> old;
		uint64_t session;
		{
			std::lock_guard lock(s_AccessMutex);
			if (s_AccessOwner == owner && s_AccessItems && *s_AccessItems == items) return true;
			if (s_AccessOwner != owner) {
				++s_AccessSession;
				s_AccessActions.clear();
			} else old = s_AccessItems;
			session = s_AccessSession;
			s_AccessOwner = owner;
			s_AccessItems = std::make_shared<const Items>(items);
		}
		// Native notifications may synchronously query the tree or dispatch actions.
		if (UpdateAdapter(window, session, items, old.get())) return true;
		ClearAccessibility(owner);
		return false;
	}

	void ClearAccessibility(const void* owner) {
		{
			std::lock_guard lock(s_AccessMutex);
			if (!owner || s_AccessOwner != owner) return;
			++s_AccessSession;
			s_AccessOwner = nullptr;
			s_AccessItems.reset();
			s_AccessActions.clear();
		}
		UpdateAdapter(nullptr, 0, {}, nullptr);
	}
}
