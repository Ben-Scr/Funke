#include <doctest/doctest.h>
#include "Components/General/NameComponent.hpp"

#include "Audio/AudioManager.hpp"
#include "Audio/AudioSpatial.hpp"
#include "Audio/Backends/MiniaudioBackend.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "DevTools/DevConsole.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Systems/AudioUpdateSystem.hpp"

#if FUNKE_WITH_3D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#endif

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <vector>

using namespace Funke;

namespace {
	// Mono 48 kHz at a constant 0.5: each speaker then carries 0.5 times its gain.
	std::filesystem::path WriteConstantWav(const std::string& name, uint32_t frames) {
		const std::filesystem::path path = std::filesystem::temp_directory_path() / name;
		std::ofstream out(path, std::ios::binary);
		const auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
		const auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); };
		out.write("RIFF", 4); u32(36 + frames * 2); out.write("WAVE", 4);
		out.write("fmt ", 4); u32(16); u16(1); u16(1); u32(48000); u32(48000 * 2); u16(2); u16(16);
		out.write("data", 4); u32(frames * 2);
		const int16_t half = 16384;
		for (uint32_t i = 0; i < frames; ++i) out.write(reinterpret_cast<const char*>(&half), sizeof(half));
		return path;
	}

	struct Speakers {
		float Left = 0.0f;
		float Right = 0.0f;
	};

	// Mixes a whole clip and averages its second half, past miniaudio's gain smoothing.
	Speakers Mix(MiniaudioBackend& backend, uint32_t frames) {
		std::vector<float> mix(static_cast<size_t>(frames) * 2, 0.0f);
		REQUIRE(backend.ReadFrames(mix.data(), frames) == frames);
		Speakers out;
		for (uint32_t i = frames / 2; i < frames; ++i) {
			out.Left += mix[i * 2];
			out.Right += mix[i * 2 + 1];
		}
		out.Left /= static_cast<float>(frames / 2);
		out.Right /= static_cast<float>(frames / 2);
		return out;
	}

	struct AudioConcurrencyScope {
		MiniaudioBackend* Backend = nullptr;
		std::vector<std::filesystem::path> Files;
		float PreviousVolume = AudioManager::GetMasterVolume();
		bool PreviouslyMuted = AudioManager::IsMuted();

		AudioConcurrencyScope() {
			s_Now = {};
			AudioManager::SetTimeSourceForTests([] { return s_Now; });
			auto backend = std::make_unique<MiniaudioBackend>(true);
			Backend = backend.get();
			AudioManager::SetBackend(std::move(backend));
			AudioManager::SetMasterVolume(1.0f);
			AudioManager::SetMuted(false);
			AudioManager::SetMaxConcurrentSounds(1);
			AudioManager::SetMaxSoundsPerFrame(16);
		}

		~AudioConcurrencyScope() {
			if (AudioManager::IsInitialized()) AudioManager::Shutdown();
			AudioManager::SetTimeSourceForTests(nullptr);
			AudioManager::SetMaxConcurrentSounds(AudioManager::MAX_CONCURRENT_SOUNDS);
			AudioManager::SetMaxSoundsPerFrame(AudioManager::MAX_SOUNDS_PER_FRAME);
			AudioManager::SetMasterVolume(PreviousVolume);
			AudioManager::SetMuted(PreviouslyMuted);
			std::error_code ec;
			for (const auto& file : Files) std::filesystem::remove(file, ec);
		}

		AudioHandle Load(const char* name, uint32_t frames) {
			Files.push_back(WriteConstantWav(name, frames));
			return AudioManager::LoadAudio(Files.back().string());
		}

		void AdvanceTime(std::chrono::steady_clock::duration elapsed) {
			s_Now += elapsed;
		}

	private:
		static inline std::chrono::steady_clock::time_point s_Now;
	};
}

TEST_CASE("Audio decodes Ogg Vorbis clips through the headless backend") {
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
	const auto fixture = root / "External" / "miniaudio" / "data" / "48000-stereo.ogg";
	REQUIRE(std::filesystem::is_regular_file(fixture));

	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	const AudioHandle clip = AudioManager::LoadAudio(fixture.string());
	REQUIRE(clip.IsValid());
	REQUIRE(AudioManager::IsAudioLoaded(clip));
	AudioManager::PlayOneShot(clip);
	REQUIRE(AudioManager::GetActiveSoundCount() == 1);

	constexpr uint32_t k_Frames = 48000;
	std::vector<float> mixed(static_cast<size_t>(k_Frames) * 2, 0.0f);
	REQUIRE(audio.Backend->ReadFrames(mixed.data(), k_Frames) == k_Frames);
	double energy = 0.0;
	for (float sample : mixed) energy += static_cast<double>(sample) * sample;
	CHECK(std::isfinite(energy));
	CHECK(energy > 0.001);
}

TEST_CASE("Audio one-shot concurrency limit holds across immediate starts") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle first = audio.Load("FunkeAudioLimitImmediateA.wav", k_Frames);
	const AudioHandle second = audio.Load("FunkeAudioLimitImmediateB.wav", k_Frames);
	REQUIRE(first.IsValid());
	REQUIRE(second.IsValid());

	AudioManager::PlayOneShot(first);
	AudioManager::PlayOneShot(second);
	CHECK(AudioManager::GetActiveSoundCount() == 1);
	const Speakers heard = Mix(*audio.Backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(0.5f).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("Audio one-shot concurrency limit counts queued starts before new requests") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle blocker = audio.Load("FunkeAudioLimitBlocker.wav", k_Frames);
	const AudioHandle queued = audio.Load("FunkeAudioLimitQueued.wav", k_Frames);
	const AudioHandle immediate = audio.Load("FunkeAudioLimitAfterQueue.wav", k_Frames);
	REQUIRE(blocker.IsValid());
	REQUIRE(queued.IsValid());
	REQUIRE(immediate.IsValid());
	AudioSourceComponent source(blocker);
	source.Play();
	AudioManager::Update();
	AudioManager::PlayOneShot(queued);
	source.Stop();
	AudioManager::Update();
	AudioManager::PlayOneShot(immediate);
	CHECK(AudioManager::GetActiveSoundCount() == 1);
	const Speakers heard = Mix(*audio.Backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(0.5f).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("Audio one-shot concurrency limit uses current AudioSource playback state") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle sourceAudio = audio.Load("FunkeAudioLimitSource.wav", k_Frames);
	const AudioHandle oneShot = audio.Load("FunkeAudioLimitSourceOneShot.wav", k_Frames);
	REQUIRE(sourceAudio.IsValid());
	REQUIRE(oneShot.IsValid());
	AudioSourceComponent source(sourceAudio);
	source.SetVolume(0.25f);
	float expected = 0.125f;

	SUBCASE("a source started this frame occupies the only voice") {
		source.Play();
	}
	SUBCASE("a source resumed this frame occupies the only voice") {
		source.Play();
		source.Pause();
		AudioManager::Update();
		source.Resume();
	}
	SUBCASE("pausing a source releases its voice immediately") {
		source.Play();
		AudioManager::Update();
		source.Pause();
		expected = 0.5f;
	}
	SUBCASE("stopping a source releases its voice immediately") {
		source.Play();
		AudioManager::Update();
		source.Stop();
		expected = 0.5f;
	}
	SUBCASE("a finished source releases its voice before the next frame update") {
		source.Play();
		AudioManager::Update();
		Mix(*audio.Backend, k_Frames + 1024);
		REQUIRE_FALSE(source.IsPlaying());
		expected = 0.5f;
	}

	AudioManager::PlayOneShot(oneShot);
	CHECK(AudioManager::GetActiveSoundCount() == 1);
	const Speakers heard = Mix(*audio.Backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(expected).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(expected).epsilon(0.001));
}

TEST_CASE("Audio queued one-shots expire while playback is blocked") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	const AudioHandle clip = audio.Load("FunkeAudioQueueExpiry.wav", 8192);
	REQUIRE(clip.IsValid());
	AudioSourceComponent source(clip);
	source.SetLoop(true);
	source.Play();

	SUBCASE("all voices are occupied") {}
	SUBCASE("the frame start budget is zero") {
		AudioManager::SetMaxConcurrentSounds(2);
		AudioManager::SetMaxSoundsPerFrame(0);
	}
	SUBCASE("the voice budget is zero") {
		AudioManager::SetMaxConcurrentSounds(0);
	}

	for (uint32_t i = 0; i < AudioManager::MAX_QUEUED_SOUNDS * 8; ++i) {
		AudioManager::PlayOneShot(clip);
	}
	CHECK(AudioManager::GetQueuedSoundCount() <= AudioManager::MAX_QUEUED_SOUNDS);
	REQUIRE(AudioManager::GetQueuedSoundCount() > 0);
	audio.AdvanceTime(std::chrono::milliseconds(200));
	AudioManager::Update();
	CHECK(AudioManager::GetQueuedSoundCount() == AudioManager::MAX_QUEUED_SOUNDS);
	audio.AdvanceTime(std::chrono::milliseconds(1));
	AudioManager::Update();
	CHECK(AudioManager::GetQueuedSoundCount() == 0);
	CHECK(AudioManager::GetActiveSoundCount() == 1);
}

TEST_CASE("Audio queue overflow preserves the earliest equal-priority sound") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle blocker = audio.Load("FunkeAudioQueueOverflowBlocker.wav", k_Frames);
	const AudioHandle queued = audio.Load("FunkeAudioQueueOverflow.wav", k_Frames);
	REQUIRE(blocker.IsValid());
	REQUIRE(queued.IsValid());
	AudioSourceComponent source(blocker);
	source.Play();
	AudioManager::PlayOneShot(queued, 0.25f);
	for (uint32_t i = 0; i < AudioManager::MAX_QUEUED_SOUNDS * 8; ++i) {
		audio.AdvanceTime(std::chrono::microseconds(1));
		AudioManager::PlayOneShot(queued);
	}
	CHECK(AudioManager::GetQueuedSoundCount() == AudioManager::MAX_QUEUED_SOUNDS);
	source.Stop();
	AudioManager::Update();
	CHECK(AudioManager::GetActiveSoundCount() == 1);
	const Speakers heard = Mix(*audio.Backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(0.125f).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(0.125f).epsilon(0.001));
}

TEST_CASE("Audio queue releases requests for unloaded clips while voices are occupied") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	const AudioHandle blocker = audio.Load("FunkeAudioQueueUnloadBlocker.wav", 8192);
	const AudioHandle queued = audio.Load("FunkeAudioQueueUnload.wav", 8192);
	REQUIRE(blocker.IsValid());
	REQUIRE(queued.IsValid());
	AudioSourceComponent source(blocker);
	source.Play();
	AudioManager::PlayOneShot(queued);
	REQUIRE(AudioManager::GetQueuedSoundCount() == 1);
	AudioManager::UnloadAudio(queued);
	AudioManager::Update();
	CHECK(AudioManager::GetQueuedSoundCount() == 0);
	CHECK(AudioManager::GetActiveSoundCount() == 1);
}

TEST_CASE("A playing one-shot follows volume changes by id until it is stopped") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Chunk = 4096;
	const AudioHandle clip = audio.Load("FunkeAudioOneShotVolume.wav", 48000);
	REQUIRE(clip.IsValid());

	const AudioManager::OneShotId id = AudioManager::PlayOneShot(clip);
	REQUIRE(id != 0);
	CHECK(AudioManager::IsOneShotActive(id));
	CHECK(Mix(*audio.Backend, k_Chunk).Left == doctest::Approx(0.5f).epsilon(0.001));

	REQUIRE(AudioManager::SetOneShotVolume(id, 0.0f));
	CHECK(Mix(*audio.Backend, k_Chunk).Left == doctest::Approx(0.0f));
	CHECK(AudioManager::IsOneShotActive(id));

	// The new volume replaces the old one; repeating it must not compound.
	REQUIRE(AudioManager::SetOneShotVolume(id, 0.5f));
	REQUIRE(AudioManager::SetOneShotVolume(id, 0.5f));
	const Speakers half = Mix(*audio.Backend, k_Chunk);
	CHECK(half.Left == doctest::Approx(0.25f).epsilon(0.001));
	CHECK(half.Right == doctest::Approx(0.25f).epsilon(0.001));

	CHECK(AudioManager::StopOneShot(id));
	CHECK_FALSE(AudioManager::IsOneShotActive(id));
	CHECK_FALSE(AudioManager::SetOneShotVolume(id, 1.0f));
	CHECK_FALSE(AudioManager::StopOneShot(id));
	CHECK(AudioManager::GetActiveSoundCount() == 0);
}

TEST_CASE("An old one-shot id does not reach the sound that reused its voice") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle shortClip = audio.Load("FunkeAudioOneShotRecycleShort.wav", 256);
	const AudioHandle longClip = audio.Load("FunkeAudioOneShotRecycleLong.wav", k_Frames);
	REQUIRE(shortClip.IsValid());
	REQUIRE(longClip.IsValid());

	const AudioManager::OneShotId first = AudioManager::PlayOneShot(shortClip);
	REQUIRE(first != 0);
	Mix(*audio.Backend, 1024);
	AudioManager::Update();
	CHECK_FALSE(AudioManager::IsOneShotActive(first));

	// One voice allowed, so the second sound takes the first one's recycled slot.
	const AudioManager::OneShotId second = AudioManager::PlayOneShot(longClip);
	REQUIRE(second != 0);
	CHECK(second != first);
	CHECK_FALSE(AudioManager::SetOneShotVolume(first, 0.0f));
	CHECK_FALSE(AudioManager::StopOneShot(first));
	CHECK(AudioManager::IsOneShotActive(second));
	CHECK(Mix(*audio.Backend, k_Frames).Left == doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("A queued one-shot takes volume changes and can be cancelled before it starts") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle blocker = audio.Load("FunkeAudioOneShotQueueBlocker.wav", k_Frames);
	const AudioHandle queued = audio.Load("FunkeAudioOneShotQueued.wav", k_Frames);
	REQUIRE(blocker.IsValid());
	REQUIRE(queued.IsValid());
	AudioSourceComponent source(blocker);
	source.Play();

	const AudioManager::OneShotId id = AudioManager::PlayOneShot(queued);
	REQUIRE(id != 0);
	REQUIRE(AudioManager::GetQueuedSoundCount() == 1);
	CHECK(AudioManager::IsOneShotActive(id));

	SUBCASE("volume set while queued is used when it starts") {
		REQUIRE(AudioManager::SetOneShotVolume(id, 0.5f));
		source.Stop();
		AudioManager::Update();
		REQUIRE(AudioManager::GetQueuedSoundCount() == 0);
		CHECK(AudioManager::IsOneShotActive(id));
		CHECK(Mix(*audio.Backend, k_Frames).Left == doctest::Approx(0.25f).epsilon(0.001));
	}
	SUBCASE("stopped while queued never starts") {
		CHECK(AudioManager::StopOneShot(id));
		CHECK(AudioManager::GetQueuedSoundCount() == 0);
		CHECK_FALSE(AudioManager::IsOneShotActive(id));
		source.Stop();
		AudioManager::Update();
		CHECK(AudioManager::GetActiveSoundCount() == 0);
	}
}

TEST_CASE("A source paused before its first mixed frame is paused") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	AudioSourceComponent source(audio.Load("FunkeAudioPauseAtOnce.wav", 48000));
	source.Play();
	source.Pause();
	CHECK_FALSE(source.IsPlaying());
	CHECK(source.IsPaused());
	source.Resume();
	CHECK(source.IsPlaying());
	CHECK_FALSE(source.IsPaused());
}

TEST_CASE("Purging clips removes their path aliases and keeps aliases of playing one-shots") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	const auto first = audio.Load("FunkeAudioAliasFirst.wav", 4096);
	const auto second = audio.Load("FunkeAudioAliasSecond.wav", 4096);
	const auto kept = audio.Load("FunkeAudioAliasKept.wav", 4096);
	const auto alias = [&](size_t i) {
		const auto& path = audio.Files[i];
		return (path.parent_path() / "." / path.filename()).string();
	};
	REQUIRE(first.IsValid());
	REQUIRE(second.IsValid());
	REQUIRE(kept.IsValid());
	REQUIRE(AudioManager::FindLoadedAudio(alias(0)) == first);
	REQUIRE(AudioManager::FindLoadedAudio(alias(1)) == second);
	REQUIRE(AudioManager::FindLoadedAudio(alias(2)) == kept);
	REQUIRE(AudioManager::PlayOneShot(kept) != 0);
	CHECK(AudioManager::PurgeUnreferenced() == 2);
	CHECK_FALSE(AudioManager::FindLoadedAudio(alias(0)).IsValid());
	CHECK_FALSE(AudioManager::FindLoadedAudio(alias(1)).IsValid());
	CHECK(AudioManager::FindLoadedAudio(alias(2)) == kept);
	AudioManager::UnloadAllAudio();
	const auto replacement = audio.Load("FunkeAudioAliasReplacement.wav", 4096);
	REQUIRE(replacement == first);
	CHECK_FALSE(AudioManager::FindLoadedAudio(alias(0)).IsValid());
	CHECK_FALSE(AudioManager::FindLoadedAudio(alias(2)).IsValid());
}

TEST_CASE("The purge after a scene change keeps clips of unfinished one-shots") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	const AudioHandle playing = audio.Load("FunkeAudioPurgePlaying.wav", 4096);
	const AudioHandle queued = audio.Load("FunkeAudioPurgeQueued.wav", 4096);
	const AudioHandle unused = audio.Load("FunkeAudioPurgeUnused.wav", 4096);
	const AudioManager::OneShotId id = AudioManager::PlayOneShot(playing);
	REQUIRE(AudioManager::PlayOneShot(queued) != 0);
	REQUIRE(AudioManager::GetQueuedSoundCount() == 1);

	CHECK(AudioManager::PurgeUnreferenced() == 1);
	CHECK_FALSE(AudioManager::IsAudioLoaded(unused));
	CHECK(AudioManager::IsOneShotActive(id));

	AudioManager::StopAllOneShots();
	CHECK_FALSE(AudioManager::IsOneShotActive(id));
	CHECK(AudioManager::GetQueuedSoundCount() == 0);
	CHECK(AudioManager::PurgeUnreferenced() == 2);
}

TEST_CASE("Unloading a clip ends its one-shot ids") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	const AudioHandle clip = audio.Load("FunkeAudioOneShotUnload.wav", 48000);
	REQUIRE(clip.IsValid());
	const AudioManager::OneShotId id = AudioManager::PlayOneShot(clip);
	REQUIRE(AudioManager::IsOneShotActive(id));
	AudioManager::UnloadAudio(clip);
	CHECK_FALSE(AudioManager::IsOneShotActive(id));
	CHECK_FALSE(AudioManager::SetOneShotVolume(id, 1.0f));
	CHECK_FALSE(AudioManager::StopOneShot(id));
}

TEST_CASE("Spatial audio fades like miniaudio's inverse and linear models") {
	AudioSpatialSettings log;
	log.MinDistance = 2.0f;
	log.MaxDistance = 20.0f;
	CHECK(AudioSpatial::Attenuation(1.0f, log) == doctest::Approx(1.0f));
	CHECK(AudioSpatial::Attenuation(2.0f, log) == doctest::Approx(1.0f));
	CHECK(AudioSpatial::Attenuation(4.0f, log) == doctest::Approx(0.5f));
	CHECK(AudioSpatial::Attenuation(10.0f, log) == doctest::Approx(0.2f));
	// Held from Max Distance on.
	CHECK(AudioSpatial::Attenuation(400.0f, log) == doctest::Approx(0.1f));

	AudioSpatialSettings linear = log;
	linear.Rolloff = AudioRolloff::Linear;
	CHECK(AudioSpatial::Attenuation(2.0f, linear) == doctest::Approx(1.0f));
	CHECK(AudioSpatial::Attenuation(11.0f, linear) == doctest::Approx(0.5f));
	CHECK(AudioSpatial::Attenuation(20.0f, linear) == doctest::Approx(0.0f));
	CHECK(AudioSpatial::Attenuation(25.0f, linear) == doctest::Approx(0.0f));

	AudioSpatialSettings flat;
	flat.MinDistance = flat.MaxDistance = 5.0f;
	CHECK(AudioSpatial::Attenuation(50.0f, flat) == doctest::Approx(1.0f));
}

TEST_CASE("Spatial audio pans to the side the sound is on") {
	AudioListenerState listener;   // at the origin, looking down -Z
	AudioSpatialSettings settings;
	settings.MinDistance = 1.0f;
	settings.MaxDistance = 50.0f;
	settings.Panning = 0.8f;

	const AudioSpatial::Result right = AudioSpatial::Evaluate(listener, { 5.0f, 0.0f, 0.0f }, settings);
	CHECK(right.Distance == doctest::Approx(5.0f));
	CHECK(right.Gain == doctest::Approx(0.2f));
	CHECK(right.Pan == doctest::Approx(0.8f));
	CHECK(right.Right == doctest::Approx(0.2f));
	CHECK(right.Left == doctest::Approx(0.2f * 0.2f));

	const AudioSpatial::Result left = AudioSpatial::Evaluate(listener, { -5.0f, 0.0f, 0.0f }, settings);
	CHECK(left.Pan == doctest::Approx(-0.8f));
	CHECK(left.Left > left.Right);

	// In front and behind: both ears at full gain, unlike miniaudio's own panning which halves a sound in front.
	const AudioSpatial::Result front = AudioSpatial::Evaluate(listener, { 0.0f, 0.0f, -2.0f }, settings);
	CHECK(front.Pan == doctest::Approx(0.0f));
	CHECK(front.Left == doctest::Approx(0.5f));
	CHECK(front.Right == doctest::Approx(0.5f));
	CHECK(AudioSpatial::Evaluate(listener, { 0.0f, 0.0f, 2.0f }, settings).Pan == doctest::Approx(0.0f));

	// Halfway to the side: half the panning.
	CHECK(AudioSpatial::Pan(listener, { 3.0f, 0.0f, -3.0f * std::sqrt(3.0f) }, 1.0f) == doctest::Approx(0.5f));

	// The listener turned to face +X: +Z is now on its right.
	AudioListenerState turned;
	turned.Forward = { 1.0f, 0.0f, 0.0f };
	CHECK(AudioSpatial::Pan(turned, { 0.0f, 0.0f, 4.0f }, 0.8f) == doctest::Approx(0.8f));

	CHECK(AudioSpatial::Pan(listener, { 5.0f, 0.0f, 0.0f }, 0.0f) == doctest::Approx(0.0f));
	const AudioSpatial::Result atListener = AudioSpatial::Evaluate(listener, { 0.0f, 0.0f, 0.0f }, settings);
	CHECK(atListener.Pan == doctest::Approx(0.0f));
	CHECK(atListener.Gain == doctest::Approx(1.0f));
}

TEST_CASE("Spatial audio settings are made usable") {
	AudioSpatialSettings broken;
	broken.MinDistance = -3.0f;
	broken.MaxDistance = std::nanf("");
	broken.Panning = 7.0f;
	broken.DopplerLevel = -1.0f;
	broken.Rolloff = static_cast<AudioRolloff>(9);
	const AudioSpatialSettings fixed = AudioSpatial::Sanitize(broken);
	CHECK(fixed.MinDistance == doctest::Approx(0.01f));
	CHECK(fixed.MaxDistance == doctest::Approx(AudioSpatialSettings{}.MaxDistance));
	CHECK(fixed.Panning == doctest::Approx(1.0f));
	CHECK(fixed.DopplerLevel == doctest::Approx(0.0f));
	CHECK(fixed.Rolloff == AudioRolloff::Logarithmic);

	AudioSpatialSettings inverted;
	inverted.MinDistance = 10.0f;
	inverted.MaxDistance = 4.0f;
	CHECK(AudioSpatial::Sanitize(inverted).MaxDistance == doctest::Approx(10.0f));
}

TEST_CASE("audio.spatial tells how a sound at a position would be heard") {
	DevConsole::ResetForTests();
	DevConsole::RegisterBuiltInCommands();
	const AudioListenerState previous = AudioManager::GetListener();
	AudioManager::SetListener(AudioListenerState{});

	const DevCommandResult probe = DevConsole::Execute("audio.spatial 5 0 0");
	CHECK(probe.Result == DevCommandResult::Status::Ok);
	CHECK(probe.Output.find("probe at (5.00, 0.00, 0.00): distance 5.00, gain 0.200, pan +0.80, left 0.040, right 0.200") != std::string::npos);

	const DevCommandResult linear = DevConsole::Execute("audio.spatial -9 0 0 1 17 linear 1");
	CHECK(linear.Output.find("distance 9.00, gain 0.500, pan -1.00, left 0.500, right 0.000") != std::string::npos);

	CHECK(DevConsole::Execute("audio.spatial 1 2").Result == DevCommandResult::Status::Error);
	CHECK(DevConsole::Execute("audio.spatial 1 2 3 1 16 cubic").Result == DevCommandResult::Status::Error);
	// Without a position: the listener and the playing sounds.
	CHECK(DevConsole::Execute("audio.spatial").Output.find("no spatial sound playing") != std::string::npos);

	AudioManager::SetListener(previous);
	DevConsole::ResetForTests();
}

TEST_CASE("Spatial sounds reach the speakers with the gains audio.spatial reports") {
	// Headless miniaudio: nothing is played, the mix is read back.
	AudioConcurrencyScope audio;
	AudioManager::SetMaxConcurrentSounds(AudioManager::MAX_CONCURRENT_SOUNDS);
	MiniaudioBackend& backend = *audio.Backend;
	REQUIRE(AudioManager::Initialize());
	const AudioListenerState previous = AudioManager::GetListener();
	AudioManager::SetListener(AudioListenerState{});

	// One clip per case: the same clip twice in a row would be throttled.
	constexpr uint32_t k_Frames = 8192;
	const AudioHandle right = audio.Load("FunkeSpatialRight.wav", k_Frames);
	const AudioHandle left = audio.Load("FunkeSpatialLeft.wav", k_Frames);
	const AudioHandle outOfReach = audio.Load("FunkeSpatialOutOfReach.wav", k_Frames);
	const AudioHandle flat = audio.Load("FunkeSpatialFlat.wav", k_Frames);
	REQUIRE(right.IsValid());
	REQUIRE(flat.IsValid());

	// Logarithmic 1..50 with panning 0.8, five blocks to the right.
	const AudioSpatialSettings settings;
	AudioManager::PlayOneShotAt(right, { 5.0f, 0.0f, 0.0f }, 1.0f, settings);
	const AudioSpatial::Result expected = AudioSpatial::Evaluate(AudioManager::GetListener(), { 5.0f, 0.0f, 0.0f }, settings);
	Speakers heard = Mix(backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(0.5f * expected.Left).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(0.5f * expected.Right).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(0.1f).epsilon(0.001));

	// Linear, fully to the left, halfway out: half the volume on the left, nothing on the right.
	AudioSpatialSettings linear;
	linear.MinDistance = 1.0f;
	linear.MaxDistance = 17.0f;
	linear.Rolloff = AudioRolloff::Linear;
	linear.Panning = 1.0f;
	AudioManager::Update();
	AudioManager::PlayOneShotAt(left, { -9.0f, 0.0f, 0.0f }, 1.0f, linear);
	heard = Mix(backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(0.25f).epsilon(0.001));
	CHECK(std::abs(heard.Right) < 0.001f);

	// Past Max Distance a Linear sound isn't started at all.
	AudioManager::Update();
	AudioManager::PlayOneShotAt(outOfReach, { 0.0f, 0.0f, -30.0f }, 1.0f, linear);
	heard = Mix(backend, k_Frames);
	CHECK(std::abs(heard.Left) < 0.001f);
	CHECK(std::abs(heard.Right) < 0.001f);

	// A plain one-shot stays as authored, wherever the listener is.
	AudioListenerState away;
	away.Position = { 100.0f, 0.0f, 0.0f };
	away.Forward = { 1.0f, 0.0f, 0.0f };
	AudioManager::SetListener(away);
	AudioManager::Update();
	AudioManager::PlayOneShot(flat, 1.0f);
	heard = Mix(backend, k_Frames);
	CHECK(heard.Left == doctest::Approx(0.5f).epsilon(0.001));
	CHECK(heard.Right == doctest::Approx(0.5f).epsilon(0.001));

	AudioManager::SetListener(previous);
}

TEST_CASE("HRTF AudioSources preserve attenuation bypass pause and slot recycling") {
	AudioConcurrencyScope audio;
	REQUIRE(AudioManager::Initialize());
	AudioManager::SetListener({});
	const AudioHandle clip = audio.Load("FunkeHrtfSource.wav", 8192);
	REQUIRE(clip.IsValid());
	AudioSourceComponent source(clip);
	source.SetSpatial(true);
	source.SetLoop(true);
	source.SetWorldPosition({ 5, 0, 0 }, {});
	AudioSpatialSettings settings;
	settings.Hrtf = true;
	settings.Panning = 1;
	source.SetSpatialSettings(settings);
	source.Play();
	auto* instance = AudioManager::GetSoundInstance(source.GetInstanceId());
	REQUIRE(instance);
	REQUIRE(instance->Hrtf);
	REQUIRE(AudioManager::GetSpatialSounds().size() == 1);
	CHECK(AudioManager::GetSpatialSounds()[0].Hrtf);
	const auto closeMix = Mix(*audio.Backend, 2048);
	source.SetWorldPosition({ 10, 0, 0 }, {});
	AudioManager::UpdateSourceSpatial(source);
	const auto distantMix = Mix(*audio.Backend, 2048);
	CHECK(std::abs(closeMix.Left) > 0.001f);
	CHECK(distantMix.Left == doctest::Approx(closeMix.Left * 0.5f).epsilon(0.01));
	CHECK(distantMix.Right == doctest::Approx(closeMix.Right * 0.5f).epsilon(0.01));
	source.Pause();
	const auto paused = Mix(*audio.Backend, 512);
	CHECK(paused.Left == 0.0f);
	CHECK(paused.Right == 0.0f);
	source.Resume();
	const auto resumed = Mix(*audio.Backend, 2048);
	CHECK(resumed.Left == doctest::Approx(distantMix.Left).epsilon(0.01));
	settings.Hrtf = false;
	source.SetSpatialSettings(settings);
	const auto panned = Mix(*audio.Backend, 2048);
	CHECK(std::abs(panned.Left) < 0.0001f);
	CHECK(panned.Right == doctest::Approx(0.05f).epsilon(0.01));
	const uint32_t oldId = source.GetInstanceId();
	source.Stop();
	CHECK(AudioManager::GetSoundInstance(oldId) == nullptr);
	source.SetSpatial(false);
	source.Play();
	instance = AudioManager::GetSoundInstance(source.GetInstanceId());
	REQUIRE(instance);
	CHECK_FALSE(instance->Hrtf);
	const auto dry = Mix(*audio.Backend, 2048);
	CHECK(dry.Left == doctest::Approx(0.5f).epsilon(0.001));
	CHECK(dry.Right == doctest::Approx(0.5f).epsilon(0.001));
	source.Stop();
}

TEST_CASE("AudioSource spatial fields round-trip and are only written when set") {
	auto scene = Scene::CreateDetachedScene("SpatialAudioSerialize");
	Entity source = scene->CreateEntity("Torch");
	auto& audio = source.AddComponent<AudioSourceComponent>();
	const Json::Value plain = SceneSerializer::SerializeComponent(*scene, source.GetHandle(), "AudioSource");
	CHECK(plain.FindMember("spatial") == nullptr);
	CHECK(plain.FindMember("minDistance") == nullptr);
	CHECK(plain.FindMember("panning") == nullptr);
	CHECK(plain.FindMember("hrtf") == nullptr);

	AudioSpatialSettings settings;
	settings.MinDistance = 3.0f;
	settings.MaxDistance = 30.0f;
	settings.Rolloff = AudioRolloff::Linear;
	settings.Panning = 0.5f;
	settings.DopplerLevel = 1.0f;
	settings.Hrtf = true;
	audio.SetSpatialSettings(settings);
	audio.SetSpatial(true);

	// Scene load path.
	const Json::Value full = SceneSerializer::SerializeEntityFull(*scene, source.GetHandle());
	const EntityHandle loaded = SceneSerializer::DeserializeEntityFromValue(*scene, full);
	REQUIRE(loaded != entt::null);
	REQUIRE(scene->HasComponent<AudioSourceComponent>(loaded));
	CHECK(scene->GetComponent<AudioSourceComponent>(loaded).IsSpatial());
	CHECK(scene->GetComponent<AudioSourceComponent>(loaded).GetSpatialSettings() == settings);

	// Inspector paste path.
	const Json::Value component = SceneSerializer::SerializeComponent(*scene, source.GetHandle(), "AudioSource");
	Entity pasted = scene->CreateEntity("Pasted");
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, pasted.GetHandle(), "AudioSource", component));
	CHECK(pasted.GetComponent<AudioSourceComponent>().IsSpatial());
	CHECK(pasted.GetComponent<AudioSourceComponent>().GetSpatialSettings() == settings);

	// Reset: everything back to a plain 2D sound.
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, pasted.GetHandle(), "AudioSource", Json::Value::MakeObject()));
	CHECK_FALSE(pasted.GetComponent<AudioSourceComponent>().IsSpatial());
	CHECK(pasted.GetComponent<AudioSourceComponent>().GetSpatialSettings() == AudioSpatialSettings{});
}

#if FUNKE_WITH_3D
TEST_CASE("The audio listener follows the main Camera3D") {
	auto scene = Scene::CreateDetachedScene("SpatialAudioListener");
	AudioListenerState listener;
	CHECK_FALSE(AudioUpdateSystem::FindListener(*scene, listener));

	Entity camera = scene->CreateEmptyEntity();

	camera.AddComponent<NameComponent>("Camera");
	auto& transform = camera.AddComponent<Transform3DComponent>();
	transform.Position = { 1.0f, 2.0f, 3.0f };
	transform.Rotation = { 0.0f, 90.0f, 0.0f };
	camera.AddComponent<Camera3DComponent>();
	REQUIRE(AudioUpdateSystem::FindListener(*scene, listener));
	CHECK(listener.Position.x == doctest::Approx(1.0f));
	CHECK(listener.Position.y == doctest::Approx(2.0f));
	CHECK(listener.Position.z == doctest::Approx(3.0f));
	// Yawed 90 degrees left: looking down -X.
	CHECK(listener.Forward.x == doctest::Approx(-1.0f).epsilon(1e-4));
	CHECK(listener.Forward.z == doctest::Approx(0.0f).epsilon(1e-4));
	CHECK(listener.Up.y == doctest::Approx(1.0f).epsilon(1e-4));
	// A sound further down -Z is now on the listener's right.
	CHECK(AudioSpatial::Pan(listener, { 1.0f, 2.0f, -10.0f }, 1.0f) == doctest::Approx(1.0f).epsilon(1e-4));
}

TEST_CASE("A spatial AudioSource that awakes before the hierarchy pass starts at its current position") {
	auto scene = Scene::CreateDetachedScene("SpatialAudioAwake");
	Entity parent = scene->CreateEmptyEntity();
	parent.AddComponent<Transform3DComponent>().Position = { 10.0f, 0.0f, 0.0f };
	Entity child = scene->CreateEmptyEntity();
	child.AddComponent<Transform3DComponent>().Position = { 0.0f, 2.0f, 0.0f };
	child.SetParent(parent);
	auto& audio = child.AddComponent<AudioSourceComponent>();
	audio.SetSpatial(true);
	AudioUpdateSystem::PlayOnAwake(scene->GetRegistry(), child.GetHandle(), audio);
	CHECK(audio.GetWorldPosition().x == doctest::Approx(10.0f));
	CHECK(audio.GetWorldPosition().y == doctest::Approx(2.0f));
#if FUNKE_WITH_2D
	Entity parent2D = scene->CreateEntity("Parent");
	Entity child2D = scene->CreateEntity("Child");
	child2D.SetParent(parent2D);
	parent2D.GetComponent<Transform2DComponent>().SetPosition({ 10.0f, 0.0f });
	child2D.GetComponent<Transform2DComponent>().SetPosition({ 0.0f, 2.0f });
	auto& audio2D = child2D.AddComponent<AudioSourceComponent>();
	audio2D.SetSpatial(true);
	AudioUpdateSystem::PlayOnAwake(scene->GetRegistry(), child2D.GetHandle(), audio2D);
	CHECK(audio2D.GetWorldPosition().x == doctest::Approx(10.0f));
	CHECK(audio2D.GetWorldPosition().y == doctest::Approx(2.0f));
#endif
}

TEST_CASE("Spatial AudioSources take their entity's position and velocity") {
	auto scene = Scene::CreateDetachedScene("SpatialAudioSync");
	Entity entity = scene->CreateEmptyEntity();
	auto& transform = entity.AddComponent<Transform3DComponent>();
	auto& audio = entity.AddComponent<AudioSourceComponent>();
	transform.Position = { 1.0f, 0.0f, 0.0f };
	Transform3DHierarchySystem::Propagate(*scene);
	AudioUpdateSystem::SyncPosition(scene->GetRegistry(), entity.GetHandle(), audio, 0.0f);
	CHECK(audio.GetWorldPosition().x == doctest::Approx(1.0f));
	CHECK(glm::length(audio.GetVelocity()) == doctest::Approx(0.0f));

	transform.Position = { 3.0f, 0.0f, 0.0f };
	Transform3DHierarchySystem::Propagate(*scene);
	AudioUpdateSystem::SyncPosition(scene->GetRegistry(), entity.GetHandle(), audio, 0.5f);
	CHECK(audio.GetVelocity().x == doctest::Approx(4.0f));

	// A teleport is not supersonic motion for the doppler effect.
	transform.Position = { 3000.0f, 0.0f, 0.0f };
	Transform3DHierarchySystem::Propagate(*scene);
	AudioUpdateSystem::SyncPosition(scene->GetRegistry(), entity.GetHandle(), audio, 0.016f);
	CHECK(glm::length(audio.GetVelocity()) == doctest::Approx(100.0f));
}
#endif
