#include "pch.hpp"
#include "Audio/Backends/MiniaudioBackend.hpp"

#ifdef FNK_PLATFORM_WEB
#include <emscripten/emscripten.h>
#endif

namespace Funke {

#ifdef FNK_PLATFORM_WEB
	namespace {
		ma_result InitializeWebOutput(ma_engine& engine) {
			ma_engine_config config = ma_engine_config_init();
			config.noAutoStart = MA_TRUE;
			const ma_result initialized = ma_engine_init(&config, &engine);
			if (initialized != MA_SUCCESS) return initialized;

			// Autoplay can leave miniaudio's resume promise pending until shutdown closes the context.
			ma_device* device = ma_engine_get_device(&engine);
			if (device && device->pContext->backend == ma_backend_webaudio) {
				EM_ASM({
					const output = window.miniaudio.get_device_by_index($0);
					const context = output.webaudio;
					const resume = context.resume.bind(context);
					context.resume = () => {
						const pending = resume();
						pending.catch(error => {
							if (error.name === 'InvalidStateError' && context.state === 'closed' && !output.webaudio) return;
							console.error('Funke could not resume audio', error);
						});
						return pending;
					};
				}, device->webaudio.deviceIndex);
			}
			const ma_result started = ma_engine_start(&engine);
			if (started != MA_SUCCESS) ma_engine_uninit(&engine);
			return started;
		}
	}
#endif

	bool MiniaudioBackend::Initialize() {
		if (m_Initialized) {
			return true;
		}

		ma_engine_config headless = ma_engine_config_init();
		headless.noDevice = MA_TRUE;
		headless.channels = m_HeadlessChannels;
		headless.sampleRate = 48000;
#ifdef FNK_PLATFORM_ANDROID
		// Android can disconnect a stopped AAudio stream. Keep sounds and their
		// cursors on a persistent mixer and replace only the output device.
		const ma_result result = ma_engine_init(&headless, &m_Engine);
#elif defined(FNK_PLATFORM_WEB)
		const ma_result result = m_Headless ? ma_engine_init(&headless, &m_Engine) : InitializeWebOutput(m_Engine);
#else
		const ma_result result = ma_engine_init(m_Headless ? &headless : nullptr, &m_Engine);
#endif
		if (result != MA_SUCCESS) {
			FNK_CORE_ERROR("[{}] MiniaudioBackend: ma_engine_init failed. Error: {}",
				ErrorCodeToString(FunkeErrorCode::LoadFailed), static_cast<int>(result));
			return false;
		}

		m_Initialized = true;
#ifdef FNK_PLATFORM_ANDROID
		m_Suspended = false;
		m_NextAttempt = {};
		UpdateOutput();
#endif
		return true;
	}

	void MiniaudioBackend::Shutdown() {
		if (!m_Initialized) {
			return;
		}

#ifdef FNK_PLATFORM_ANDROID
		CloseOutput();
#endif
		ma_engine_uninit(&m_Engine);
		m_Initialized = false;
	}

	uint64_t MiniaudioBackend::ReadFrames(float* interleaved, uint64_t frameCount) {
		if (!m_Initialized || !m_Headless) {
			return 0;
		}

		ma_uint64 read = 0;
		ma_engine_read_pcm_frames(&m_Engine, interleaved, frameCount, &read);
		return read;
	}

	void MiniaudioBackend::SetMasterVolume(float volume) {
		if (!m_Initialized) {
			return;
		}

		ma_engine_set_volume(&m_Engine, volume);
	}

	void MiniaudioBackend::SetSuspended(bool suspended) {
		if (!m_Initialized) {
			return;
		}

#ifdef FNK_PLATFORM_ANDROID
		m_Suspended = suspended;
		if (suspended) {
			CloseOutput();
		}
		else {
			m_NextAttempt = {};
			UpdateOutput();
		}
#else
		// Stop/start the device thread so playback freezes in place and later resumes from the same cursor.
		ma_device* device = ma_engine_get_device(&m_Engine);
		if (!device) {
			return;
		}

		if (suspended) {
			if (ma_device_is_started(device)) {
				ma_device_stop(device);
			}
		}
		else if (!ma_device_is_started(device)) {
			ma_device_start(device);
		}
#endif
	}

#ifdef FNK_PLATFORM_ANDROID
	void MiniaudioBackend::CloseOutput() {
		if (m_OutputOpen) {
			ma_device_uninit(&m_Output);
			m_OutputOpen = false;
		}
	}

	void MiniaudioBackend::UpdateOutput() {
		if (!m_Initialized || m_Headless || m_Suspended || (m_OutputOpen && ma_device_is_started(&m_Output))) {
			return;
		}

		if (std::chrono::steady_clock::now() < m_NextAttempt) {
			return;
		}
		CloseOutput();

		ma_device_config config = ma_device_config_init(ma_device_type_playback);
		config.playback.format = ma_format_f32;
		config.playback.channels = ma_engine_get_channels(&m_Engine);
		config.sampleRate = ma_engine_get_sample_rate(&m_Engine);
		config.pUserData = &m_Engine;
		config.dataCallback = [](ma_device* device, void* output, const void*, ma_uint32 frames) {
			ma_engine_read_pcm_frames(static_cast<ma_engine*>(device->pUserData), output, frames, nullptr);
		};

		ma_result result = ma_device_init(nullptr, &config, &m_Output);
		if (result == MA_SUCCESS) {
			m_OutputOpen = true;
			result = ma_device_start(&m_Output);
		}
		if (result != MA_SUCCESS) {
			CloseOutput();
			FNK_CORE_WARN("Android audio output unavailable ({}), retrying", static_cast<int>(result));
			m_NextAttempt = std::chrono::steady_clock::now() + std::chrono::seconds(2);
		}
	}
#endif

}
