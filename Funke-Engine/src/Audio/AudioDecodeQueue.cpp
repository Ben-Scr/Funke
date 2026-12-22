#include "pch.hpp"
#include "Audio/AudioDecodeQueue.hpp"

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <limits>
#include <mutex>
#include <system_error>
#include <thread>

namespace Funke {

	AudioPcm::~AudioPcm() {
		CloseDecoder();
		std::free(Samples);
	}

	bool AudioPcm::Allocate(ma_uint64 frameCount, ma_uint32 channels) {
		if (channels == 0 || frameCount == 0
			|| frameCount > std::numeric_limits<size_t>::max() / sizeof(float) / channels) return false;
		Samples = static_cast<float*>(std::calloc(static_cast<size_t>(frameCount * channels), sizeof(float)));
		if (!Samples) return false;
		FrameCount = frameCount;
		Channels = channels;
		return true;
	}

	bool AudioPcm::DecodeMore(ma_uint64 maxFrames) {
		if (Finished.load(std::memory_order_relaxed)) return false;
		ma_uint64 decoded = DecodedFrames.load(std::memory_order_relaxed);
		const ma_uint64 end = decoded + std::min(maxFrames, FrameCount - decoded);
		bool more = true;
		while (decoded < end) {
			ma_uint64 read = 0;
			const ma_result result = ma_decoder_read_pcm_frames(&Decoder, Samples + static_cast<size_t>(decoded * Channels), end - decoded, &read);
			// Count before checking: the final read can deliver frames together with MA_AT_END.
			decoded += read;
			if (result != MA_SUCCESS || read == 0) {
				more = false;
				break;
			}
		}
		DecodedFrames.store(decoded, std::memory_order_release);
		if (more && decoded < FrameCount) return true;
		CloseDecoder();
		Finished.store(true, std::memory_order_release);
		return false;
	}

	void AudioPcm::CloseDecoder() {
		if (DecoderOpen) ma_decoder_uninit(&Decoder);
		DecoderOpen = false;
		std::vector<std::uint8_t>().swap(Encoded);
	}

#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
	bool AudioDecodeQueue::IsAvailable() { return false; }
	void AudioDecodeQueue::Enqueue(const std::shared_ptr<AudioPcm>& pcm) {
		while (pcm->DecodeMore(std::numeric_limits<ma_uint64>::max())) {}
	}
	void AudioDecodeQueue::Shutdown() {}
#else
	namespace {
		constexpr size_t k_MaxDecodeThreads = 4;
		// About a second of audio per turn, so every clip that just started keeps ahead of its playback.
		constexpr ma_uint64 k_SliceFrames = 48000;

		struct DecodeQueue {
			std::mutex Mutex;
			std::condition_variable Wake;
			std::deque<std::weak_ptr<AudioPcm>> Pending;
			std::vector<std::thread> Threads;
			size_t Idle = 0;
			bool Stop = false;
		};

		// Leaked on purpose: a static destructor would run under the loader lock with threads still waiting.
		DecodeQueue& Queue() {
			static DecodeQueue* queue = new DecodeQueue();
			return *queue;
		}

		void DecodeLoop() {
			DecodeQueue& queue = Queue();
			std::unique_lock lock(queue.Mutex);
			while (true) {
				++queue.Idle;
				queue.Wake.wait(lock, [&] { return queue.Stop || !queue.Pending.empty(); });
				--queue.Idle;
				if (queue.Stop) return;
				std::weak_ptr<AudioPcm> next = std::move(queue.Pending.front());
				queue.Pending.pop_front();
				lock.unlock();
				bool more = false;
				if (const auto pcm = next.lock()) more = pcm->DecodeMore(k_SliceFrames);
				lock.lock();
				if (more) queue.Pending.push_back(std::move(next));
			}
		}
	}

	bool AudioDecodeQueue::IsAvailable() { return true; }

	void AudioDecodeQueue::Enqueue(const std::shared_ptr<AudioPcm>& pcm) {
		DecodeQueue& queue = Queue();
		std::unique_lock lock(queue.Mutex);
		queue.Pending.push_back(pcm);
		const size_t limit = std::clamp<size_t>(std::thread::hardware_concurrency() / 4, 1, k_MaxDecodeThreads);
		if (queue.Pending.size() > queue.Idle && queue.Threads.size() < limit) {
			try {
				queue.Threads.emplace_back(DecodeLoop);
			}
			catch (const std::system_error&) {
				if (queue.Threads.empty()) {
					queue.Pending.pop_back();
					lock.unlock();
					while (pcm->DecodeMore(k_SliceFrames)) {}
					return;
				}
			}
		}
		lock.unlock();
		queue.Wake.notify_one();
	}

	void AudioDecodeQueue::Shutdown() {
		DecodeQueue& queue = Queue();
		std::vector<std::thread> threads;
		{
			std::lock_guard lock(queue.Mutex);
			queue.Stop = true;
			queue.Pending.clear();
			threads.swap(queue.Threads);
		}
		queue.Wake.notify_all();
		for (std::thread& thread : threads) thread.join();
		std::lock_guard lock(queue.Mutex);
		queue.Pending.clear();
		queue.Stop = false;
	}
#endif
}
