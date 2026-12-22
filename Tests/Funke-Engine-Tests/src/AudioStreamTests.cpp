#include <doctest/doctest.h>

#include "Audio/Audio.hpp"
#include "Audio/AudioStreams.hpp"
#include "Core/Platform.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

using namespace Funke;

TEST_CASE("Audio streams fail closed without an audio device")
{
	CHECK(AudioStreams::Open("missing.mp3") == 0);
	CHECK(AudioStreams::Open("") == 0);

	// Every call on an unknown id is a harmless no-op, so scripts holding a stale handle can't crash the player.
	constexpr uint32_t unknown = 12345;
	CHECK_FALSE(AudioStreams::IsValid(unknown));
	CHECK_FALSE(AudioStreams::Play(unknown));
	CHECK_FALSE(AudioStreams::IsPlaying(unknown));
	CHECK_FALSE(AudioStreams::IsAtEnd(unknown));
	CHECK(AudioStreams::GetLengthSeconds(unknown) == 0.0f);
	CHECK(AudioStreams::GetCursorSeconds(unknown) == 0.0f);
	AudioStreams::Seek(unknown, 10.0f);
	AudioStreams::SetVolume(unknown, 0.5f);
	AudioStreams::Pause(unknown);
	AudioStreams::Stop(unknown);
	AudioStreams::Close(unknown);
	AudioStreams::CloseAll();
}

#if !defined(FNK_PLATFORM_ANDROID)
TEST_CASE("Runtime permissions are granted up front outside Android")
{
	const std::string permission = "android.permission.READ_MEDIA_AUDIO";
	CHECK(Platform::GetPermissionState(permission) == Platform::PermissionState::Granted);
	Platform::RequestPermission(permission);
	CHECK(Platform::GetPermissionState(permission) == Platform::PermissionState::Granted);
}
#endif

namespace {
	// 16-bit mono PCM whose value at a frame is known.
	std::int16_t RampSample(std::uint32_t frame) {
		return static_cast<std::int16_t>(static_cast<int>(frame % 60000u) - 30000);
	}

	std::vector<std::uint8_t> RampWav(std::uint32_t frames, std::uint32_t rate) {
		std::vector<std::uint8_t> bytes;
		auto text = [&](const char* value) { while (*value) bytes.push_back(static_cast<std::uint8_t>(*value++)); };
		auto number = [&](std::uint32_t value, int count) { for (int i = 0; i < count; ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (i * 8))); };
		text("RIFF"); number(36 + frames * 2, 4); text("WAVEfmt "); number(16, 4); number(1, 2); number(1, 2);
		number(rate, 4); number(rate * 2, 4); number(2, 2); number(16, 2); text("data"); number(frames * 2, 4);
		for (std::uint32_t i = 0; i < frames; ++i) number(static_cast<std::uint16_t>(RampSample(i)), 2);
		return bytes;
	}
}

TEST_CASE("Long audio clips report their length at once and finish decoding in the background") {
	const auto root = std::filesystem::temp_directory_path() / ("FunkeAudioDecode_" +
		std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(root);
	constexpr std::uint32_t rate = 48000;
	// An Ogg name on WAV data also covers the fallback from the extension's decoder.
	const std::string longPath = Path::ToUtf8(root / "long.ogg");
	const std::string shortPath = Path::ToUtf8(root / "short.wav");
	REQUIRE(File::WriteAllBytes(longPath, RampWav(rate * 30, rate)));
	REQUIRE(File::WriteAllBytes(shortPath, RampWav(rate / 4, rate)));

	Audio effect;
	REQUIRE(effect.LoadFromFile(shortPath));
	CHECK(effect.IsFullyDecoded());
	CHECK(effect.GetFrameCount() == rate / 4);

	Audio music;
	REQUIRE(music.LoadFromFile(longPath));
	CHECK(music.GetFrameCount() == rate * 30);
	CHECK(music.GetDurationSeconds() == doctest::Approx(30.0f));
	const auto* samples = static_cast<const float*>(music.GetData());
	REQUIRE(samples != nullptr);
	CHECK(samples[rate / 4] == doctest::Approx(RampSample(rate / 4) / 32768.0f));

	// Dropping clips while they decode must neither block nor touch freed samples.
	for (int i = 0; i < 8; ++i) {
		Audio dropped;
		REQUIRE(dropped.LoadFromFile(longPath));
	}

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
	while (!music.IsFullyDecoded() && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	REQUIRE(music.IsFullyDecoded());
	CHECK(music.GetData() == samples);
	bool exact = true;
	for (std::uint32_t i = 0; i < rate * 30; ++i) exact = exact && std::abs(samples[i] - RampSample(i) / 32768.0f) < 1e-4f;
	CHECK(exact);

	std::error_code error;
	std::filesystem::remove_all(root, error);
}
