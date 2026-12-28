#include "pch.hpp"
#include "Video/VideoPlayers.hpp"
#include <cmath>

#include "Audio/AudioManager.hpp"
#include "Audio/IAudioBackend.hpp"
#include "Graphics/TextureManager.hpp"
#include "Video/VideoDecoder.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>

namespace Funke {

// The browser player (VideoPlayersWeb.cpp) decodes with the page's own <video> element instead.
#if !defined(FNK_PLATFORM_WEB)
	namespace {
		constexpr size_t k_MaxQueuedFrames = 4;
		constexpr double k_AudioBufferSeconds = 1.0;
		// A decoded audio chunk is read only when this much room is left, so a whole chunk fits.
		constexpr int k_AudioChunkRoomFrames = 8192;

		struct Player;

		// Pulls the decoded PCM out of the player's ring; silence on underrun so the sound never ends by itself.
		struct AudioSource {
			ma_data_source_base Base{};
			Player* Owner = nullptr;
		};

		struct Player {
			std::unique_ptr<VideoDecoder> Decoder;
			VideoStreamInfo StreamInfo;
			uint64_t TextureUuid = 0;

			std::thread Worker;
			std::atomic<bool> Quit{ false };
			std::mutex Mutex;
			std::condition_variable Wake;

			// Guarded by Mutex.
			std::deque<DecodedVideoFrame> Frames;
			std::vector<DecodedVideoFrame> FreeFrames;
			bool VideoEnded = false;
			bool AudioEnded = false;
			bool SeekPending = false;
			double SeekTarget = 0.0;

			// Guarded by AudioMutex; the audio thread only try-locks it.
			std::mutex AudioMutex;
			std::vector<float> Ring;
			size_t RingRead = 0;
			size_t RingCount = 0; // floats
			double AudioBaseTime = 0.0;
			uint64_t AudioFramesConsumed = 0;

			bool HasSound = false;
			AudioSource Source;
			ma_sound Sound{};

			// Main thread only.
			bool Playing = false;
			bool AtEnd = false;
			bool Looping = false;
			std::optional<DecodedVideoFrame> PendingUpload;
			bool HasFrame = false;
			float Volume = 1.0f;
			float PlaybackSpeed = 1.0f;
			double Clock = 0.0;
		};

		std::unordered_map<uint32_t, std::unique_ptr<Player>> s_Players;
		uint32_t s_NextPlayerId = 1;
		bool s_Suspended = false;

		Player* Find(uint32_t id) {
			const auto it = s_Players.find(id);
			return it != s_Players.end() ? it->second.get() : nullptr;
		}

		ma_engine* GetAudioEngine() {
			if (!AudioManager::IsInitialized() || !AudioManager::GetBackend()) {
				return nullptr;
			}
			return AudioManager::GetBackend()->GetMiniaudioEngine();
		}

		// ── miniaudio data source ─────────────────────────────────────────
		ma_result SourceRead(ma_data_source* source, void* out, ma_uint64 frameCount, ma_uint64* framesRead) {
			Player* p = reinterpret_cast<AudioSource*>(source)->Owner;
			float* dst = static_cast<float*>(out);
			const size_t channels = static_cast<size_t>(p->StreamInfo.Channels);
			size_t copied = 0;
			{
				std::unique_lock lock(p->AudioMutex, std::try_to_lock);
				if (lock.owns_lock() && !p->Ring.empty()) {
					const size_t wanted = static_cast<size_t>(frameCount) * channels;
					copied = std::min(wanted, p->RingCount);
					copied -= copied % channels;
					const size_t capacity = p->Ring.size();
					for (size_t i = 0; i < copied; ++i) {
						dst[i] = p->Ring[(p->RingRead + i) % capacity];
					}
					p->RingRead = (p->RingRead + copied) % capacity;
					p->RingCount -= copied;
					p->AudioFramesConsumed += copied / channels;
				}
			}
			std::fill(dst + copied, dst + static_cast<size_t>(frameCount) * channels, 0.0f);
			if (framesRead) {
				*framesRead = frameCount;
			}
			return MA_SUCCESS;
		}

		ma_result SourceSeek(ma_data_source*, ma_uint64) { return MA_SUCCESS; }

		ma_result SourceGetFormat(ma_data_source* source, ma_format* format, ma_uint32* channels, ma_uint32* sampleRate,
			ma_channel* channelMap, size_t channelMapCap) {
			const Player* p = reinterpret_cast<AudioSource*>(source)->Owner;
			if (format) *format = ma_format_f32;
			if (channels) *channels = static_cast<ma_uint32>(p->StreamInfo.Channels);
			if (sampleRate) *sampleRate = static_cast<ma_uint32>(p->StreamInfo.SampleRate);
			if (channelMap) {
				ma_channel_map_init_standard(ma_standard_channel_map_default, channelMap, channelMapCap,
					static_cast<ma_uint32>(p->StreamInfo.Channels));
			}
			return MA_SUCCESS;
		}

		ma_result SourceGetCursor(ma_data_source*, ma_uint64* cursor) {
			if (cursor) *cursor = 0;
			return MA_NOT_IMPLEMENTED;
		}

		ma_result SourceGetLength(ma_data_source*, ma_uint64* length) {
			if (length) *length = 0;
			return MA_NOT_IMPLEMENTED;
		}

		ma_data_source_vtable s_SourceVTable = { SourceRead, SourceSeek, SourceGetFormat, SourceGetCursor, SourceGetLength, nullptr, 0 };

		// ── worker ────────────────────────────────────────────────────────
		void PushAudio(Player& p, const std::vector<float>& samples, double time, double dropBefore) {
			const size_t channels = static_cast<size_t>(p.StreamInfo.Channels);
			size_t skip = 0;
			if (time < dropBefore) {
				skip = static_cast<size_t>((dropBefore - time) * p.StreamInfo.SampleRate) * channels;
				if (skip >= samples.size()) {
					return;
				}
				time = dropBefore;
			}
			std::lock_guard lock(p.AudioMutex);
			if (p.RingCount == 0 && p.AudioFramesConsumed == 0) {
				p.AudioBaseTime = time;
			}
			const size_t capacity = p.Ring.size();
			const size_t room = capacity - p.RingCount;
			const size_t count = std::min(samples.size() - skip, room - room % channels);
			size_t write = (p.RingRead + p.RingCount) % capacity;
			for (size_t i = 0; i < count; ++i) {
				p.Ring[write] = samples[skip + i];
				write = write + 1 == capacity ? 0 : write + 1;
			}
			p.RingCount += count;
		}

		void WorkerMain(Player* p) {
			std::vector<float> audio;
			std::optional<DecodedVideoFrame> preroll;
			double dropVideoBefore = 0.0;
			double dropAudioBefore = 0.0;
			while (!p->Quit.load()) {
				{
					std::unique_lock lock(p->Mutex);
					if (p->SeekPending) {
						const double target = p->SeekTarget;
						lock.unlock();
						p->Decoder->Seek(target);
						lock.lock();
						if (p->SeekPending && p->SeekTarget != target) {
							continue; // a newer seek arrived meanwhile
						}
						for (DecodedVideoFrame& frame : p->Frames) {
							p->FreeFrames.push_back(std::move(frame));
						}
						p->Frames.clear();
						preroll.reset();
						p->VideoEnded = !p->StreamInfo.HasVideo;
						p->AudioEnded = !p->StreamInfo.HasAudio;
						p->SeekPending = false;
						dropVideoBefore = dropAudioBefore = target;
						lock.unlock();
						std::lock_guard audioLock(p->AudioMutex);
						p->RingRead = p->RingCount = 0;
						p->AudioFramesConsumed = 0;
						p->AudioBaseTime = target;
					}
				}

				bool progressed = false;

				DecodedVideoFrame frame;
				bool wantVideo = false;
				{
					std::lock_guard lock(p->Mutex);
					wantVideo = !p->VideoEnded && p->Frames.size() < k_MaxQueuedFrames;
					if (wantVideo && !p->FreeFrames.empty()) {
						frame = std::move(p->FreeFrames.back());
						p->FreeFrames.pop_back();
					}
				}
				if (wantVideo) {
					const VideoDecoder::Result result = p->Decoder->ReadVideo(frame);
					std::lock_guard lock(p->Mutex);
					if (p->SeekPending) {
						p->FreeFrames.push_back(std::move(frame));
						continue;
					}
					if (result == VideoDecoder::Result::Ok) {
						progressed = true;
						// A seek into the final frame can have no timestamp at or beyond the target.
						// Keep just the last preroll picture until we know whether another exists.
						if (preroll) p->FreeFrames.push_back(std::move(*preroll));
						if (frame.Time + 0.001 < dropVideoBefore) {
							preroll = std::move(frame);
						}
						else {
							preroll.reset();
							p->Frames.push_back(std::move(frame));
						}
					}
					else {
						if (result == VideoDecoder::Result::End && preroll) {
							p->Frames.push_back(std::move(*preroll));
							preroll.reset();
						}
						if (result == VideoDecoder::Result::End || result == VideoDecoder::Result::Error) {
							p->VideoEnded = true;
							progressed = true;
						}
						p->FreeFrames.push_back(std::move(frame));
					}
				}

				bool wantAudio = false;
				{
					std::lock_guard lock(p->Mutex);
					wantAudio = !p->AudioEnded;
				}
				if (wantAudio) {
					std::unique_lock audioLock(p->AudioMutex);
					const size_t room = p->Ring.size() - p->RingCount;
					audioLock.unlock();
					if (room >= static_cast<size_t>(k_AudioChunkRoomFrames * p->StreamInfo.Channels)) {
						double time = 0.0;
						const VideoDecoder::Result result = p->Decoder->ReadAudio(audio, time);
						std::lock_guard lock(p->Mutex);
						if (!p->SeekPending) {
							if (result == VideoDecoder::Result::Ok) {
								PushAudio(*p, audio, time, dropAudioBefore);
								progressed = true;
							}
							else if (result == VideoDecoder::Result::End || result == VideoDecoder::Result::Error) {
								p->AudioEnded = true;
								progressed = true;
							}
						}
					}
				}

				if (!progressed) {
					std::unique_lock lock(p->Mutex);
					p->Wake.wait_for(lock, std::chrono::milliseconds(4), [p] { return p->Quit.load() || p->SeekPending; });
				}
			}
		}

		void RequestSeek(Player& p, double seconds) {
			if (p.StreamInfo.Duration > 0.0) {
				seconds = std::min(seconds, p.StreamInfo.Duration);
			}
			seconds = std::max(0.0, seconds);
			{
				std::lock_guard lock(p.Mutex);
				p.SeekPending = true;
				p.SeekTarget = seconds;
			}
			p.Wake.notify_all();
			p.Clock = seconds;
			p.PendingUpload.reset();
			p.HasFrame = false;
			p.AtEnd = false;
		}

		void Destroy(Player& p) {
			p.Quit.store(true);
			p.Wake.notify_all();
			if (p.Worker.joinable()) {
				p.Worker.join();
			}
			if (p.HasSound) {
				ma_sound_uninit(&p.Sound);
				ma_data_source_uninit(&p.Source.Base);
				p.HasSound = false;
			}
			if (p.TextureUuid != 0) {
				TextureManager::DestroyRuntimeTexture(p.TextureUuid);
				p.TextureUuid = 0;
			}
		}

		void UpdatePlayer(Player& p, float deltaTime, bool uploadFrames) {
			bool seeking = false;
			bool videoEnded = false;
			bool audioEnded = false;
			{
				std::lock_guard lock(p.Mutex);
				seeking = p.SeekPending;
				videoEnded = p.VideoEnded;
				audioEnded = p.AudioEnded;
			}

			bool audioDrained = true;
			if (!seeking && p.HasSound) {
				std::lock_guard lock(p.AudioMutex);
				audioDrained = audioEnded && p.RingCount == 0;
				if (!audioDrained) {
					p.Clock = p.AudioBaseTime + static_cast<double>(p.AudioFramesConsumed) / p.StreamInfo.SampleRate;
				}
			}
			// Without sound (or once it ran out before the picture) the frame clock is the clock.
			if (!seeking && p.Playing && (!p.HasSound || audioDrained)) {
				p.Clock += deltaTime * p.PlaybackSpeed;
			}
			if (p.StreamInfo.Duration > 0.0) {
				p.Clock = std::min(p.Clock, p.StreamInfo.Duration);
			}

			// A paused seek can land between timestamps. Hold the first picture even when it
			// is ahead of the clock. Background playback can supersede it with a newer due picture.
			auto& due = p.PendingUpload;
			{
				std::lock_guard lock(p.Mutex);
				while (!p.SeekPending && !p.Frames.empty()) {
					const bool first = !p.HasFrame && !due;
					if (!first && p.Frames.front().Time > p.Clock + 0.002) break;
					if (due) p.FreeFrames.push_back(std::move(*due));
					due = std::move(p.Frames.front());
					p.Frames.pop_front();
					p.Wake.notify_one();
				}
			}
			if (due && uploadFrames && p.TextureUuid != 0 &&
				TextureManager::UpdateRuntimeTexture(p.TextureUuid, due->Rgba.data(), due->Rgba.size())) {
				p.HasFrame = true;
				std::lock_guard lock(p.Mutex);
				p.FreeFrames.push_back(std::move(*due));
				due.reset();
			}

			if (!p.Playing || seeking) {
				return;
			}
			bool framesLeft = false;
			{
				std::lock_guard lock(p.Mutex);
				framesLeft = !p.Frames.empty();
			}
			const bool pictureDone = !p.StreamInfo.HasVideo || (videoEnded && !framesLeft);
			if (pictureDone && audioDrained) {
				if (p.Looping) {
					RequestSeek(p, 0.0);
					return;
				}
				p.Playing = false;
				p.AtEnd = true;
				if (p.HasSound) {
					ma_sound_stop(&p.Sound);
				}
			}
		}
	}

	uint32_t VideoPlayers::Open(std::string_view path, bool audioOnly) {
		if (path.empty()) {
			return 0;
		}
		auto player = std::make_unique<Player>();
		player->Decoder = VideoDecoder::Create();
		if (!player->Decoder) {
			FNK_CORE_WARN_TAG("Video", "Video playback isn't available on this platform.");
			return 0;
		}
		std::string error;
		if (!player->Decoder->Open(std::string(path), !audioOnly, player->StreamInfo, error)) {
			FNK_CORE_WARN_TAG("Video", "Could not open video '{}': {}", path, error);
			return 0;
		}
		VideoStreamInfo& info = player->StreamInfo;
		if (!info.HasVideo && !info.HasAudio) {
			FNK_CORE_WARN_TAG("Video", "'{}' has no playable video or audio track.", path);
			return 0;
		}

		if (info.HasVideo) {
			std::vector<uint8_t> black(static_cast<size_t>(info.Width) * info.Height * 4, 0);
			for (size_t i = 3; i < black.size(); i += 4) {
				black[i] = 255;
			}
			player->TextureUuid = TextureManager::CreateRuntimeTexture(info.Width, info.Height, black.data(), Filter::Bilinear);
		}

		ma_engine* engine = GetAudioEngine();
		if (info.HasAudio && engine && info.Channels > 0 && info.SampleRate > 0) {
			player->Ring.resize(static_cast<size_t>(info.SampleRate * k_AudioBufferSeconds) * info.Channels);
			player->Source.Owner = player.get();
			ma_data_source_config config = ma_data_source_config_init();
			config.vtable = &s_SourceVTable;
			if (ma_data_source_init(&config, &player->Source.Base) == MA_SUCCESS) {
				if (ma_sound_init_from_data_source(engine, &player->Source, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &player->Sound) == MA_SUCCESS) {
					player->HasSound = true;
				}
				else {
					ma_data_source_uninit(&player->Source.Base);
				}
			}
		}
		if (info.HasAudio && !player->HasSound) {
			// Muted runs and audio-less builds still play the picture; the audio track is skipped.
			info.HasAudio = false;
		}
		if (!info.HasVideo && !info.HasAudio) {
			return 0;
		}
		player->VideoEnded = !info.HasVideo;
		player->AudioEnded = !info.HasAudio;

		Player* raw = player.get();
		raw->Worker = std::thread(WorkerMain, raw);
		const uint32_t id = s_NextPlayerId++;
		s_Players.emplace(id, std::move(player));
		return id;
	}

	void VideoPlayers::Close(uint32_t player) {
		const auto it = s_Players.find(player);
		if (it == s_Players.end()) {
			return;
		}
		Destroy(*it->second);
		s_Players.erase(it);
	}

	void VideoPlayers::CloseAll() {
		for (auto& [id, player] : s_Players) {
			Destroy(*player);
		}
		s_Players.clear();
		s_Suspended = false;
	}

	void VideoPlayers::SetSuspended(bool suspended) {
		if (s_Suspended == suspended) return;
		s_Suspended = suspended;
		for (auto& [id, player] : s_Players) {
			if (!player->Playing || !player->HasSound) continue;
			if (suspended) ma_sound_stop(&player->Sound);
			else ma_sound_start(&player->Sound);
		}
	}

	bool VideoPlayers::IsValid(uint32_t player) {
		return Find(player) != nullptr;
	}

	bool VideoPlayers::GetInfo(uint32_t player, Info& info) {
		const Player* p = Find(player);
		if (!p) {
			return false;
		}
		info.Width = p->StreamInfo.Width;
		info.Height = p->StreamInfo.Height;
		info.Length = static_cast<float>(p->StreamInfo.Duration);
		info.HasVideo = p->StreamInfo.HasVideo;
		info.HasAudio = p->StreamInfo.HasAudio;
		return true;
	}

	bool VideoPlayers::Play(uint32_t player) {
		Player* p = Find(player);
		if (!p) {
			return false;
		}
		if (p->AtEnd) {
			RequestSeek(*p, 0.0);
		}
		p->Playing = true;
		p->AtEnd = false;
		if (p->HasSound) {
			ma_sound_set_volume(&p->Sound, p->Volume);
			if (!s_Suspended) ma_sound_start(&p->Sound);
		}
		return true;
	}

	void VideoPlayers::Pause(uint32_t player) {
		if (Player* p = Find(player)) {
			p->Playing = false;
			if (p->HasSound) {
				ma_sound_stop(&p->Sound);
			}
		}
	}

	void VideoPlayers::Stop(uint32_t player) {
		if (Player* p = Find(player)) {
			Pause(player);
			RequestSeek(*p, 0.0);
		}
	}

	bool VideoPlayers::IsPlaying(uint32_t player) {
		const Player* p = Find(player);
		return p && p->Playing;
	}

	bool VideoPlayers::IsAtEnd(uint32_t player) {
		const Player* p = Find(player);
		return p && p->AtEnd;
	}

	bool VideoPlayers::HasFrame(uint32_t player) {
		const Player* p = Find(player);
		return p && p->HasFrame;
	}

	float VideoPlayers::GetTime(uint32_t player) {
		const Player* p = Find(player);
		return p ? static_cast<float>(p->Clock) : 0.0f;
	}

	void VideoPlayers::Seek(uint32_t player, float seconds) {
		if (Player* p = Find(player)) {
			RequestSeek(*p, seconds);
		}
	}

	void VideoPlayers::SetVolume(uint32_t player, float volume) {
		if (Player* p = Find(player)) {
			p->Volume = std::max(0.0f, volume);
			if (p->HasSound) {
				ma_sound_set_volume(&p->Sound, p->Volume);
			}
		}
	}

	float VideoPlayers::GetVolume(uint32_t player) {
		const Player* p = Find(player);
		return p ? p->Volume : 0.0f;
	}

	void VideoPlayers::SetPlaybackSpeed(uint32_t player, float speed) {
		if (Player* p = Find(player)) {
			p->PlaybackSpeed = std::isfinite(speed) ? std::clamp(speed, MinPlaybackSpeed, MaxPlaybackSpeed) : 1.0f;
			// The sound clock already counts source frames consumed at this rate.
			if (p->HasSound) ma_sound_set_pitch(&p->Sound, p->PlaybackSpeed);
		}
	}

	float VideoPlayers::GetPlaybackSpeed(uint32_t player) {
		const Player* p = Find(player);
		return p ? p->PlaybackSpeed : 0.0f;
	}

	void VideoPlayers::SetLooping(uint32_t player, bool looping) {
		if (Player* p = Find(player)) {
			p->Looping = looping;
		}
	}

	bool VideoPlayers::IsLooping(uint32_t player) {
		const Player* p = Find(player);
		return p && p->Looping;
	}

	uint64_t VideoPlayers::GetTexture(uint32_t player) {
		const Player* p = Find(player);
		return p ? p->TextureUuid : 0;
	}

	void VideoPlayers::Update(float deltaTime, bool uploadFrames) {
		if (s_Suspended) return;
		for (auto& [id, player] : s_Players) {
			UpdatePlayer(*player, deltaTime, uploadFrames);
		}
	}

#endif

	std::unique_ptr<VideoDecoder> CreateWindowsVideoDecoder();
	std::unique_ptr<VideoDecoder> CreateAndroidVideoDecoder();
	// AVFoundation; lives in the iOS platform package (Native/UIKitVideo.mm), which links it into the app.
	std::unique_ptr<VideoDecoder> CreateAppleVideoDecoder();

	std::unique_ptr<VideoDecoder> VideoDecoder::Create() {
#if defined(FNK_PLATFORM_WINDOWS)
		return CreateWindowsVideoDecoder();
#elif defined(FNK_PLATFORM_ANDROID)
		return CreateAndroidVideoDecoder();
#elif defined(FNK_PLATFORM_IOS)
		return CreateAppleVideoDecoder();
#else
		return nullptr;
#endif
	}

}
