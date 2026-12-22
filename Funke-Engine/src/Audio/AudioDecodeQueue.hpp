#pragma once
#include <miniaudio.h>

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

namespace Funke {

	// Decoded samples of one clip. Long clips play while their tail is still being decoded, so the buffer
	// has its final size and address from the start and the part not decoded yet is silence.
	struct AudioPcm {
		float* Samples = nullptr;
		ma_uint64 FrameCount = 0;
		ma_uint32 Channels = 0;

		// Only the thread that currently decodes this clip touches these.
		std::vector<std::uint8_t> Encoded;
		ma_decoder Decoder{};
		bool DecoderOpen = false;

		std::atomic<ma_uint64> DecodedFrames{ 0 };
		std::atomic<bool> Finished{ false };

		AudioPcm() = default;
		AudioPcm(const AudioPcm&) = delete;
		AudioPcm& operator=(const AudioPcm&) = delete;
		~AudioPcm();

		// Zeroed lazily by the OS: untouched pages of a long clip cost nothing until they are decoded.
		bool Allocate(ma_uint64 frameCount, ma_uint32 channels);
		// Decodes up to maxFrames more; false once nothing is left.
		bool DecodeMore(ma_uint64 maxFrames);
		void CloseDecoder();
	};

	// Threads of its own instead of the job pool: a clip is already audible while it decodes, so it can't wait
	// behind loading jobs, and a main thread waiting for jobs must not pick up a long decode.
	class AudioDecodeQueue {
	public:
		AudioDecodeQueue() = delete;

		static bool IsAvailable();
		// The queue holds only a weak reference, so an unloaded clip is dropped at its next slice.
		static void Enqueue(const std::shared_ptr<AudioPcm>& pcm);
		// Ends the threads; a later Enqueue starts them again.
		static void Shutdown();
	};
}
