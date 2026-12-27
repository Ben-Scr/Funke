#include <doctest/doctest.h>

#include "Audio/AudioBuses.hpp"
#include "Audio/AudioManager.hpp"
#include "Audio/AudioStreams.hpp"
#include "Audio/Backends/MiniaudioBackend.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <string>
#include <thread>
#include <vector>

using namespace Funke;

namespace {
	constexpr uint32_t k_Rate = 48000;

	struct BusScope {
		MiniaudioBackend* Backend = nullptr;
		uint32_t Channels;
		std::vector<std::filesystem::path> Files;
		float PreviousVolume = AudioManager::GetMasterVolume();
		bool PreviouslyMuted = AudioManager::IsMuted();

		explicit BusScope(uint32_t channels = 2) : Channels(channels) {
			auto backend = std::make_unique<MiniaudioBackend>(true, channels);
			Backend = backend.get();
			AudioManager::SetBackend(std::move(backend));
			AudioManager::SetMasterVolume(1.0f);
			AudioManager::SetMuted(false);
			REQUIRE(AudioManager::Initialize());
			AudioManager::SetListener({});
		}

		~BusScope() {
			AudioManager::Shutdown();
			AudioManager::SetMasterVolume(PreviousVolume);
			AudioManager::SetMuted(PreviouslyMuted);
			std::error_code error;
			for (const auto& file : Files) std::filesystem::remove(file, error);
		}

		// Keep the tone short enough to decode synchronously. The headless mixer can outrun background decoding.
		std::string Tone(float hz) {
			const uint32_t frames = k_Rate;
			Files.push_back(std::filesystem::temp_directory_path() / ("FunkeBus" + std::to_string(static_cast<int>(hz)) + ".wav"));
			std::ofstream out(Files.back(), std::ios::binary);
			const auto number = [&](uint32_t v, int bytes) { out.write(reinterpret_cast<const char*>(&v), bytes); };
			out.write("RIFF", 4); number(36 + frames * 2, 4); out.write("WAVEfmt ", 8); number(16, 4); number(1, 2); number(1, 2);
			number(k_Rate, 4); number(k_Rate * 2, 4); number(2, 2); number(16, 2); out.write("data", 4); number(frames * 2, 4);
			for (uint32_t i = 0; i < frames; ++i) {
				number(static_cast<uint16_t>(static_cast<int16_t>(16384.0 * std::sin(2.0 * std::numbers::pi * hz * i / k_Rate))), 2);
			}
			return Files.back().string();
		}

		// Loudest first-channel sample after the glides have settled.
		float Peak() {
			std::vector<float> mix(static_cast<size_t>(4800) * Channels);
			Backend->ReadFrames(mix.data(), 4800);
			Backend->ReadFrames(mix.data(), 4800);
			float peak = 0.0f;
			for (size_t i = 0; i < mix.size(); i += Channels) peak = std::max(peak, std::abs(mix[i]));
			return peak;
		}
	};
}

TEST_CASE("Sources, streams and one-shots of every kind play through their audio bus") {
	BusScope audio;
	const std::string path = audio.Tone(440.0f);
	const AudioHandle clip = AudioManager::LoadAudio(path);
	REQUIRE(clip.IsValid());
	const uint32_t quiet = AudioBuses::Create(AudioBuses::Output, { 0.0f, 0.0f });
	REQUIRE(quiet != 0);
	AudioSpatialSettings hrtf;
	hrtf.Hrtf = true;

	SUBCASE("source") {
		AudioSourceComponent source(clip);
		source.SetBus(quiet);
		source.Play();
		CHECK(audio.Peak() == 0.0f);
		source.SetBus(AudioBuses::Output);
		CHECK(audio.Peak() == doctest::Approx(0.5f).epsilon(0.02));
		// Switching HRTF on while it plays inserts a node behind the sound; the bus stays.
		source.SetBus(quiet);
		source.SetSpatialSettings(hrtf);
		source.SetSpatial(true);
		CHECK(audio.Peak() == 0.0f);
		// The next Play keeps the bus as well.
		source.Stop();
		source.Play();
		CHECK(audio.Peak() == 0.0f);
		source.Destroy();
	}
	SUBCASE("stream") {
		const uint32_t stream = AudioStreams::Open(path);
		REQUIRE(stream != 0);
		AudioStreams::SetBus(stream, quiet);
		REQUIRE(AudioStreams::Play(stream));
		CHECK(audio.Peak() == 0.0f);
		AudioStreams::SetBus(stream, AudioBuses::Output);
		CHECK(audio.Peak() == doctest::Approx(0.5f).epsilon(0.02));
	}
	SUBCASE("one-shot") {
		const auto shot = AudioManager::PlayOneShot(clip, 1.0f, quiet);
		REQUIRE(shot != 0);
		CHECK(audio.Peak() == 0.0f);
		CHECK(AudioManager::SetOneShotBus(shot, AudioBuses::Output));
		CHECK(audio.Peak() == doctest::Approx(0.5f).epsilon(0.02));
	}
	SUBCASE("one-shot with HRTF") {
		const auto shot = AudioManager::PlayOneShotAt(clip, { 0.0f, 0.0f, -1.0f }, 1.0f, hrtf, quiet);
		REQUIRE(shot != 0);
		CHECK(audio.Peak() == 0.0f);
		CHECK(AudioManager::SetOneShotBus(shot, AudioBuses::Output));
		CHECK(audio.Peak() > 0.1f);
	}
}

TEST_CASE("An audio bus low-pass reaches its own sounds and child buses only") {
	for (const uint32_t channels : { 1u, 2u, 6u }) {
		CAPTURE(channels);
		BusScope audio(channels);
		const AudioHandle low = AudioManager::LoadAudio(audio.Tone(100.0f));
		const AudioHandle high = AudioManager::LoadAudio(audio.Tone(8000.0f));
		const uint32_t master = AudioBuses::Create();
		const uint32_t music = AudioBuses::Create(master);
		const uint32_t layer = AudioBuses::Create(music);
		const uint32_t effects = AudioBuses::Create(master);
		REQUIRE(effects != 0);
		REQUIRE(AudioBuses::Configure(music, master, { 1.0f, 500.0f }));

		AudioSourceComponent source(high);
		source.SetLoop(true);
		source.SetBus(effects);
		source.Play();
		const float open = audio.Peak();
		CHECK(open > 0.3f);
		// Four octaves above the cutoff at 12 dB each.
		source.SetBus(music);
		CHECK(audio.Peak() < open * 0.01f);
		source.SetBus(layer);
		CHECK(audio.Peak() < open * 0.01f);
		REQUIRE(AudioBuses::Configure(music, master, { 1.0f, 0.0f }));
		CHECK(audio.Peak() == doctest::Approx(open).epsilon(0.02));

		REQUIRE(AudioBuses::Configure(music, master, { 0.5f, 500.0f }));
		source.SetAudioHandle(low);
		source.Play();
		CHECK(audio.Peak() == doctest::Approx(open * 0.5f).epsilon(0.05));
		source.Destroy();
	}
}

TEST_CASE("Audio buses reject loops, hand their sounds on and end with the audio system") {
	uint32_t stale = 0;
	{
		BusScope audio;
		const AudioHandle clip = AudioManager::LoadAudio(audio.Tone(440.0f));
		const uint32_t parent = AudioBuses::Create(AudioBuses::Output, { 0.5f, 0.0f });
		const uint32_t child = AudioBuses::Create(parent);
		const uint32_t grandchild = AudioBuses::Create(child);
		CHECK_FALSE(AudioBuses::Configure(parent, grandchild, {}));
		CHECK_FALSE(AudioBuses::Configure(parent, parent, {}));
		CHECK_FALSE(AudioBuses::Configure(parent, 999999, {}));
		CHECK(AudioBuses::Create(999999) == 0);
		CHECK(AudioBuses::GetSettings(parent).Volume == 0.5f);

		AudioSourceComponent source(clip);
		source.SetLoop(true);
		source.SetBus(child);
		source.Play();
		CHECK(audio.Peak() == doctest::Approx(0.25f).epsilon(0.02));
		REQUIRE(AudioBuses::Destroy(child));
		CHECK(AudioBuses::GetParent(grandchild) == parent);
		CHECK(audio.Peak() == doctest::Approx(0.25f).epsilon(0.02));
		CHECK_FALSE(AudioBuses::Destroy(child));

		while (AudioBuses::GetCount() < AudioBuses::MaxBuses) REQUIRE(AudioBuses::Create() != 0);
		CHECK(AudioBuses::Create() == 0);
		AudioBuses::DestroyAll();
		CHECK(audio.Peak() == doctest::Approx(0.5f).epsilon(0.02));
		stale = AudioBuses::Create();
		source.Destroy();
	}
	CHECK(AudioBuses::GetCount() == 0);
	CHECK(AudioBuses::Create() == 0);
	BusScope again;
	CHECK_FALSE(AudioBuses::IsValid(stale));
	CHECK(AudioBuses::Create() > stale);
}

TEST_CASE("Audio buses change while another thread mixes, without waits, clicks or lost sounds") {
	BusScope audio;
	const AudioHandle clip = AudioManager::LoadAudio(audio.Tone(440.0f));
	AudioSourceComponent source(clip);
	source.SetLoop(true);
	std::atomic<bool> stop{ false };
	std::atomic<uint32_t> blocks{ 0 };
	std::atomic<float> loudest{ 0.0f };
	std::thread mixer([&] {
		std::vector<float> mix(256 * 2);
		while (!stop) {
			audio.Backend->ReadFrames(mix.data(), 256);
			for (const float sample : mix) if (!(std::abs(sample) <= loudest)) loudest = std::isfinite(sample) ? std::abs(sample) : 1000.0f;
			++blocks;
		}
	});
	// Rounds are much shorter than a mixed block at first; go on until both threads have really overlapped.
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	int round = 0;
	for (; (round < 300 || blocks < 3000) && std::chrono::steady_clock::now() < deadline; ++round) {
		const uint32_t parent = AudioBuses::Create(AudioBuses::Output, { 1.0f, 300.0f });
		const uint32_t bus = AudioBuses::Create(parent);
		source.SetBus(bus);
		if (round % 3 == 0) source.Play();
		for (int step = 0; step < 20; ++step) {
			AudioBuses::Configure(bus, step % 2 ? parent : AudioBuses::Output, { step % 3 * 0.5f, step % 4 * 6000.0f });
		}
		if (round % 3 == 1) source.Stop();
		if (round % 3 == 2) AudioManager::PlayOneShot(clip, 0.1f, bus);
		AudioBuses::Destroy(round % 2 ? parent : bus);
		AudioBuses::Destroy(round % 2 ? bus : parent);
		if (round % 50 == 0) AudioManager::StopAllOneShots();
	}
	stop = true;
	mixer.join();
	CHECK(round >= 300);
	CHECK(blocks >= 3000);
	MESSAGE("rounds " << round << ", blocks " << blocks.load() << ", loudest " << loudest.load());
	CHECK(loudest < 3.0f);
	AudioManager::StopAllOneShots();
	source.Stop();
	source.Play();
	CHECK(audio.Peak() == doctest::Approx(0.5f).epsilon(0.02));
	source.Destroy();
}
