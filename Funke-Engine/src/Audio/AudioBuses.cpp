#include "pch.hpp"
#include "Audio/AudioBuses.hpp"

#include "Audio/AudioManager.hpp"
#include "Audio/AudioStreams.hpp"
#include "Audio/IAudioBackend.hpp"
#include "Core/Application.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <numbers>
#include <unordered_map>

namespace Funke {

	namespace {
		constexpr float k_RampSeconds = 0.01f;
		// The filter is retuned once per block; a tangent per sample would cost more than the filter.
		constexpr uint32_t k_TuneFrames = 32;

		float Approach(float value, float target, float step) {
			return value < target ? std::min(value + step, target) : std::max(value - step, target);
		}

		struct Bus {
			// First, so the node pointer is the bus.
			ma_node_base Node{};
			std::atomic<float> TargetVolume{ 1.0f };
			std::atomic<float> TargetHz{ 0.0f };

			// Main thread.
			uint32_t Parent = AudioBuses::Output;
			AudioBusSettings Settings;

			// Audio thread, after Create.
			struct ChannelState { float A = 0.0f, B = 0.0f; };
			std::array<ChannelState, MA_MAX_CHANNELS> States{};
			uint32_t Channels = 0;
			float SampleRate = 0.0f;
			float RampStep = 0.0f;
			float TuneFactor = 0.0f;
			float Volume = 1.0f;
			float Wet = 0.0f;
			float LogHz = 0.0f;

			void Process(const float* input, float* output, uint32_t frames) {
				const float targetVolume = TargetVolume.load(std::memory_order_relaxed);
				const float targetHz = TargetHz.load(std::memory_order_relaxed);
				const float targetWet = targetHz > 0.0f ? 1.0f : 0.0f;
				if (Wet == 0.0f && targetWet == 0.0f) {
					for (uint32_t frame = 0; frame < frames; ++frame) {
						Volume = Approach(Volume, targetVolume, RampStep);
						for (uint32_t channel = 0; channel < Channels; ++channel) *output++ = *input++ * Volume;
					}
					return;
				}
				const float targetLog = targetHz > 0.0f ? std::log(targetHz) : LogHz;
				if (Wet == 0.0f) LogHz = targetLog;

				for (uint32_t done = 0; done < frames; done += k_TuneFrames) {
					LogHz += (targetLog - LogHz) * TuneFactor;
					// State-variable filter: stays stable while its frequency moves, which a biquad does not.
					const float g = std::tan(std::numbers::pi_v<float> * std::min(std::exp(LogHz), SampleRate * 0.45f) / SampleRate);
					const float a1 = 1.0f / (1.0f + g * (g + std::numbers::sqrt2_v<float>));
					const float a2 = g * a1;
					const float a3 = g * a2;
					const uint32_t end = std::min(frames, done + k_TuneFrames);
					for (uint32_t frame = done; frame < end; ++frame) {
						Volume = Approach(Volume, targetVolume, RampStep);
						Wet = Approach(Wet, targetWet, RampStep);
						for (uint32_t channel = 0; channel < Channels; ++channel) {
							ChannelState& state = States[channel];
							const float in = *input++;
							const float v3 = in - state.B;
							const float band = a1 * state.A + a2 * v3;
							const float low = state.B + a2 * state.A + a3 * v3;
							state.A = 2.0f * band - state.A;
							state.B = 2.0f * low - state.B;
							*output++ = std::lerp(in, low, Wet) * Volume;
						}
					}
					// A decaying tail would end in denormals, which are slow on x86.
					for (uint32_t channel = 0; channel < Channels; ++channel) {
						ChannelState& state = States[channel];
						if (std::abs(state.A) < 1e-15f) state.A = 0.0f;
						if (std::abs(state.B) < 1e-15f) state.B = 0.0f;
					}
				}
				if (Wet == 0.0f) States = {};
			}
		};

		std::unordered_map<uint32_t, std::unique_ptr<Bus>> s_Buses;
		uint32_t s_NextId = 1;

		ma_engine* GetEngine() {
			return AudioManager::IsInitialized() && AudioManager::GetBackend() ? AudioManager::GetBackend()->GetMiniaudioEngine() : nullptr;
		}

		Bus* Find(uint32_t id) {
			const auto it = s_Buses.find(id);
			return it != s_Buses.end() ? it->second.get() : nullptr;
		}

		AudioBusSettings Sanitize(AudioBusSettings settings) {
			settings.Volume = std::isfinite(settings.Volume) ? std::clamp(settings.Volume, 0.0f, AudioBuses::MaxVolume) : 0.0f;
			settings.LowPassHz = std::isfinite(settings.LowPassHz) && settings.LowPassHz > 0.0f ? std::clamp(settings.LowPassHz, 10.0f, 22000.0f) : 0.0f;
			return settings;
		}
	}

	uint32_t AudioBuses::Create(uint32_t parent, const AudioBusSettings& requested) {
		FNK_CORE_ASSERT(Application::IsMainThread(), FunkeErrorCode::Undefined, "AudioBuses must be used on the main thread");
		ma_engine* engine = GetEngine();
		if (!engine || (parent != Output && !Find(parent))) return Output;
		if (s_Buses.size() >= MaxBuses) {
			FNK_CORE_WARN_TAG("Audio", "Not creating another audio bus: {} exist already.", MaxBuses);
			return Output;
		}

		auto bus = std::make_unique<Bus>();
		bus->Settings = Sanitize(requested);
		bus->Channels = ma_engine_get_channels(engine);
		bus->SampleRate = static_cast<float>(ma_engine_get_sample_rate(engine));
		bus->RampStep = 1.0f / (k_RampSeconds * bus->SampleRate);
		bus->TuneFactor = 1.0f - std::exp(-static_cast<float>(k_TuneFrames) * bus->RampStep);
		// Starts at its settings: a bus created muted must not let the first milliseconds through.
		bus->Volume = bus->Settings.Volume;
		bus->Wet = bus->Settings.LowPassHz > 0.0f ? 1.0f : 0.0f;
		bus->LogHz = std::log(std::max(bus->Settings.LowPassHz, 10.0f));
		bus->TargetVolume.store(bus->Settings.Volume, std::memory_order_relaxed);
		bus->TargetHz.store(bus->Settings.LowPassHz, std::memory_order_relaxed);

		static const ma_node_vtable vtable{
			[](ma_node* node, const float** input, ma_uint32* inputFrames, float** output, ma_uint32* outputFrames) {
				const ma_uint32 frames = std::min(*inputFrames, *outputFrames);
				static_cast<Bus*>(node)->Process(input[0], output[0], frames);
				*inputFrames = *outputFrames = frames;
			},
			nullptr, 1, 1, MA_NODE_FLAG_CONTINUOUS_PROCESSING };
		ma_node_config config = ma_node_config_init();
		config.vtable = &vtable;
		const ma_uint32 channels = bus->Channels;
		config.pInputChannels = &channels;
		config.pOutputChannels = &channels;
		const ma_result result = ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr, &bus->Node);
		if (result != MA_SUCCESS) {
			FNK_CORE_WARN_TAG("Audio", "Could not create an audio bus (miniaudio error {}); its sounds play without it.", static_cast<int>(result));
			return Output;
		}

		bus->Parent = parent;
		Route(&bus->Node, parent);
		const uint32_t id = s_NextId++;
		s_Buses.emplace(id, std::move(bus));
		return id;
	}

	bool AudioBuses::Configure(uint32_t id, uint32_t parent, const AudioBusSettings& requested) {
		FNK_CORE_ASSERT(Application::IsMainThread(), FunkeErrorCode::Undefined, "AudioBuses must be used on the main thread");
		Bus* bus = Find(id);
		if (!bus) return false;
		for (uint32_t above = parent; above != Output;) {
			const Bus* ancestor = Find(above);
			if (!ancestor || above == id) return false;
			above = ancestor->Parent;
		}
		bus->Settings = Sanitize(requested);
		bus->TargetVolume.store(bus->Settings.Volume, std::memory_order_relaxed);
		bus->TargetHz.store(bus->Settings.LowPassHz, std::memory_order_relaxed);
		if (bus->Parent != parent) {
			bus->Parent = parent;
			Route(&bus->Node, parent);
		}
		return true;
	}

	bool AudioBuses::Destroy(uint32_t id) {
		FNK_CORE_ASSERT(Application::IsMainThread(), FunkeErrorCode::Undefined, "AudioBuses must be used on the main thread");
		Bus* bus = Find(id);
		if (!bus) return false;
		for (auto& [childId, child] : s_Buses) {
			if (child->Parent != id) continue;
			child->Parent = bus->Parent;
			Route(&child->Node, bus->Parent);
		}
		AudioManager::MoveBus(id, bus->Parent);
		AudioStreams::MoveBus(id, bus->Parent);
		// Waits until the audio thread has left the node.
		ma_node_uninit(&bus->Node, nullptr);
		s_Buses.erase(id);
		return true;
	}

	void AudioBuses::DestroyAll() {
		while (!s_Buses.empty()) Destroy(s_Buses.begin()->first);
	}

	bool AudioBuses::IsValid(uint32_t bus) { return Find(bus) != nullptr; }

	uint32_t AudioBuses::GetParent(uint32_t bus) {
		const Bus* found = Find(bus);
		return found ? found->Parent : Output;
	}

	AudioBusSettings AudioBuses::GetSettings(uint32_t bus) {
		const Bus* found = Find(bus);
		return found ? found->Settings : AudioBusSettings{};
	}

	uint32_t AudioBuses::GetCount() { return static_cast<uint32_t>(s_Buses.size()); }

	void AudioBuses::Route(void* node, uint32_t id) {
		ma_engine* engine = GetEngine();
		if (!engine || !node) return;
		Bus* bus = Find(id);
		ma_node* target = bus ? static_cast<ma_node*>(&bus->Node) : ma_engine_get_endpoint(engine);
		if (const ma_result result = ma_node_attach_output_bus(node, 0, target, 0); result != MA_SUCCESS) {
			FNK_CORE_WARN_TAG("Audio", "Could not route a sound to audio bus {} (miniaudio error {}).", id, static_cast<int>(result));
			if (bus) ma_node_attach_output_bus(node, 0, ma_engine_get_endpoint(engine), 0);
		}
	}

}
