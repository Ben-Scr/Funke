#pragma once

#include "Audio/IAudioBackend.hpp"

#include <miniaudio.h>
#ifdef FNK_PLATFORM_ANDROID
#include <chrono>
#endif

namespace Funke {

	// Default IAudioBackend implementation. Wraps a single ma_engine instance and
	// owns its lifetime. Installed by AudioManager::Initialize() when no other
	// backend was registered first.
	class FUNKE_API MiniaudioBackend : public IAudioBackend {
	public:
		MiniaudioBackend() = default;
		// Headless: no output device, 48 kHz (stereo unless told otherwise) mixed only when ReadFrames pulls it, so tests measure what would be heard in silence.
		explicit MiniaudioBackend(bool headless, uint32_t channels = 2) : m_Headless(headless), m_HeadlessChannels(channels) {}
		~MiniaudioBackend() override = default;

		MiniaudioBackend(const MiniaudioBackend&) = delete;
		MiniaudioBackend& operator=(const MiniaudioBackend&) = delete;

		bool Initialize() override;
		void Shutdown() override;
		void SetMasterVolume(float volume) override;
		void SetSuspended(bool suspended) override;
#ifdef FNK_PLATFORM_ANDROID
		void UpdateOutput() override;
#endif
		ma_engine* GetMiniaudioEngine() override { return m_Initialized ? &m_Engine : nullptr; }

		// Headless only: mixes the next frames (interleaved float) and returns how many were read.
		uint64_t ReadFrames(float* interleaved, uint64_t frameCount);

	private:
#ifdef FNK_PLATFORM_ANDROID
		void CloseOutput();
		ma_device m_Output{};
		bool m_OutputOpen = false;
		bool m_Suspended = false;
		std::chrono::steady_clock::time_point m_NextAttempt{};
#endif
		ma_engine m_Engine{};
		bool m_Initialized = false;
		bool m_Headless = false;
		uint32_t m_HeadlessChannels = 2;
	};

}
