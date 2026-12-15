#include <doctest/doctest.h>

#include "Video/VideoDecoder.hpp"
#include "Video/VideoPlayers.hpp"

#include <cmath>
#include <filesystem>

using namespace Funke;

namespace {
	// 64x48, 10 fps solid red with a 440 Hz tone, 1 s (H.264 baseline + AAC), made with ffmpeg lavfi.
	std::string FixturePath() {
		const auto root = std::filesystem::path(__FILE__).parent_path().parent_path();
		return (root / "fixtures" / "video" / "red-64x48-1s.mp4").string();
	}

	VideoDecoder::Result ReadVideoFrame(VideoDecoder& decoder, DecodedVideoFrame& frame) {
		for (int attempt = 0; attempt < 500; ++attempt) {
			const VideoDecoder::Result result = decoder.ReadVideo(frame);
			if (result != VideoDecoder::Result::Again) {
				return result;
			}
		}
		return VideoDecoder::Result::Again;
	}
}

TEST_CASE("VideoDecoder decodes size, colour, audio and seeks") {
	std::unique_ptr<VideoDecoder> decoder = VideoDecoder::Create();
	if (!decoder) {
		MESSAGE("No video decoder on this platform");
		return;
	}
	VideoStreamInfo info;
	std::string error;
	REQUIRE_MESSAGE(decoder->Open(FixturePath(), true, info, error), error);
	CHECK(info.HasVideo);
	CHECK(info.HasAudio);
	CHECK(info.Width == 64);
	CHECK(info.Height == 48);
	CHECK(info.Duration == doctest::Approx(1.0).epsilon(0.1));
	CHECK(info.SampleRate == 48000);
	CHECK(info.Channels >= 1);

	DecodedVideoFrame frame;
	REQUIRE(ReadVideoFrame(*decoder, frame) == VideoDecoder::Result::Ok);
	REQUIRE(frame.Rgba.size() == 64u * 48u * 4u);
	CHECK(frame.Time == doctest::Approx(0.0).epsilon(0.05));
	const uint8_t* centre = frame.Rgba.data() + (24 * 64 + 32) * 4;
	CHECK(centre[0] > 200); // red, through YUV 4:2:0 and back
	CHECK(centre[1] < 60);
	CHECK(centre[2] < 60);
	CHECK(centre[3] == 255);

	std::vector<float> samples;
	double audioTime = -1.0;
	VideoDecoder::Result audio = VideoDecoder::Result::Again;
	for (int attempt = 0; attempt < 500 && audio == VideoDecoder::Result::Again; ++attempt) {
		audio = decoder->ReadAudio(samples, audioTime);
	}
	REQUIRE(audio == VideoDecoder::Result::Ok);
	CHECK(!samples.empty());
	CHECK(audioTime >= 0.0);

	CHECK(decoder->Seek(0.5));
	REQUIRE(ReadVideoFrame(*decoder, frame) == VideoDecoder::Result::Ok);
	CHECK(frame.Time <= 0.55); // key frame at or before the target

	int frames = 1;
	VideoDecoder::Result result = VideoDecoder::Result::Ok;
	while (frames < 100 && (result = ReadVideoFrame(*decoder, frame)) == VideoDecoder::Result::Ok) {
		++frames;
	}
	CHECK(result == VideoDecoder::Result::End);
	CHECK(frame.Time < 1.05);
}

TEST_CASE("VideoDecoder audio-only open skips the picture") {
	std::unique_ptr<VideoDecoder> decoder = VideoDecoder::Create();
	if (!decoder) {
		return;
	}
	VideoStreamInfo info;
	std::string error;
	REQUIRE_MESSAGE(decoder->Open(FixturePath(), false, info, error), error);
	CHECK_FALSE(info.HasVideo);
	CHECK(info.HasAudio);
	CHECK(info.Width == 0);
}

TEST_CASE("VideoPlayers rejects missing files") {
	CHECK(VideoPlayers::Open("") == 0);
	CHECK(VideoPlayers::Open("definitely/missing/video.mp4") == 0);
	CHECK_FALSE(VideoPlayers::IsValid(0));
}
