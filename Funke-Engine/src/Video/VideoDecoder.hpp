#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Funke {

	struct VideoStreamInfo {
		int Width = 0;
		int Height = 0;
		double Duration = 0.0;
		bool HasVideo = false;
		bool HasAudio = false;
		int SampleRate = 0;
		int Channels = 0;
	};

	struct DecodedVideoFrame {
		double Time = 0.0;
		std::vector<uint8_t> Rgba; // Width * Height * 4, top row first
	};

	// Platform decoder behind VideoPlayers. Open runs on the main thread; every other call comes from the player's
	// worker thread, one at a time.
	class FUNKE_API VideoDecoder {
	public:
		enum class Result { Ok, Again, End, Error };

		virtual ~VideoDecoder() = default;

		// wantVideo false skips the picture track entirely (audio-only listening, no decoding cost).
		virtual bool Open(const std::string& utf8Path, bool wantVideo, VideoStreamInfo& info, std::string& error) = 0;
		// Again: nothing ready yet, call again (lets the worker react to seeks and shutdown).
		virtual Result ReadVideo(DecodedVideoFrame& frame) = 0;
		// Replaces samples with interleaved float PCM in the format Open reported; time is its first sample's.
		virtual Result ReadAudio(std::vector<float>& samples, double& time) = 0;
		// Lands on the key frame at or before seconds; the player drops what comes before the target.
		virtual bool Seek(double seconds) = 0;

		// nullptr on platforms without a decoder.
		static std::unique_ptr<VideoDecoder> Create();
	};

}
