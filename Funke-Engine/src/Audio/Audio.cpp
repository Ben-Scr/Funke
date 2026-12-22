#include "pch.hpp"
#include "Audio/Audio.hpp"
#include "Audio/AudioDecodeQueue.hpp"
#include "Assets/AssetBundle.hpp"
#include "Serialization/File.hpp"

#include <algorithm>
#include <cctype>
#include <limits>

namespace Funke {
	namespace {
		// Miniaudio otherwise tries every decoder in turn, and its MP3 probe scans an Ogg file for sync words.
		ma_encoding_format EncodingFromPath(const std::string& path) {
			std::string extension = Path::ToUtf8(Path::FromUtf8(path).extension());
			std::transform(extension.begin(), extension.end(), extension.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			if (extension == ".wav") return ma_encoding_format_wav;
			if (extension == ".flac") return ma_encoding_format_flac;
			if (extension == ".mp3") return ma_encoding_format_mp3;
			if (extension == ".ogg") return ma_encoding_format_vorbis;
			return ma_encoding_format_unknown;
		}

		bool OpenDecoder(AudioPcm& pcm, const std::string& path) {
			ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);
			config.encodingFormat = EncodingFromPath(path);
			ma_result result = ma_decoder_init_memory(pcm.Encoded.data(), pcm.Encoded.size(), &config, &pcm.Decoder);
			if (result != MA_SUCCESS && config.encodingFormat != ma_encoding_format_unknown) {
				config.encodingFormat = ma_encoding_format_unknown; // wrong extension
				result = ma_decoder_init_memory(pcm.Encoded.data(), pcm.Encoded.size(), &config, &pcm.Decoder);
			}
			pcm.DecoderOpen = result == MA_SUCCESS;
			return pcm.DecoderOpen;
		}
	}

	Audio::~Audio() {
		Cleanup();
	}

	Audio::Audio(Audio&& other) noexcept
		: m_Pcm(std::move(other.m_Pcm))
		, m_Format(other.m_Format)
		, m_Channels(other.m_Channels)
		, m_SampleRate(other.m_SampleRate)
		, m_FrameCount(other.m_FrameCount)
		, m_IsLoaded(other.m_IsLoaded)
		, m_Filepath(std::move(other.m_Filepath))
	{
		other.m_Format = ma_format_unknown;
		other.m_Channels = 0;
		other.m_SampleRate = 0;
		other.m_FrameCount = 0;
		other.m_IsLoaded = false;
		other.m_Filepath.clear();
	}

	Audio& Audio::operator=(Audio&& other) noexcept {
		if (this != &other) {
			Cleanup();

			m_Pcm = std::move(other.m_Pcm);
			m_Format = other.m_Format;
			m_Channels = other.m_Channels;
			m_SampleRate = other.m_SampleRate;
			m_FrameCount = other.m_FrameCount;
			m_IsLoaded = other.m_IsLoaded;
			m_Filepath = std::move(other.m_Filepath);

			other.m_Format = ma_format_unknown;
			other.m_Channels = 0;
			other.m_SampleRate = 0;
			other.m_FrameCount = 0;
			other.m_IsLoaded = false;
			other.m_Filepath.clear();
		}
		return *this;
	}

	bool Audio::LoadFromFile(const std::string& filepath) {
		if (filepath.empty()) {
			FNK_CORE_WARN_TAG("Audio", "Empty audio file path");
			return false;
		}

		Cleanup();

		auto pcm = std::make_shared<AudioPcm>();
		if (!AssetBundle::ReadMounted(Path::FromUtf8(filepath), pcm->Encoded)) {
			pcm->Encoded = File::ReadAllBytes(filepath);
		}
		if (pcm->Encoded.empty() || !OpenDecoder(*pcm, filepath)) {
			FNK_CORE_ERROR_TAG("Audio", "Failed to load audio: {}", filepath);
			return false;
		}

		const ma_uint32 channels = pcm->Decoder.outputChannels;
		const ma_uint32 sampleRate = pcm->Decoder.outputSampleRate;
		const ma_format format = pcm->Decoder.outputFormat;

		ma_uint64 frameCount = 0;
		if (ma_decoder_get_length_in_pcm_frames(&pcm->Decoder, &frameCount) == MA_SUCCESS && frameCount > 0) {
			if (!pcm->Allocate(frameCount, channels)) {
				FNK_CORE_ERROR_TAG("Audio", "Audio file is too large to cache in memory: {}", filepath);
				return false;
			}

			// Short effects are complete here. A longer clip gets a head start and decodes on while it plays,
			// far faster than playback; music alone used to add half a second to a game's first frames.
			const ma_uint64 second = std::max<ma_uint64>(sampleRate, 1);
			const bool background = frameCount > 2 * second && AudioDecodeQueue::IsAvailable();
			const bool more = pcm->DecodeMore(background ? second / 2 : frameCount);
			const ma_uint64 decoded = pcm->DecodedFrames.load(std::memory_order_relaxed);
			if (decoded == 0) {
				FNK_CORE_ERROR_TAG("Audio", "Failed to decode audio frames: {}", filepath);
				return false;
			}
			if (more) AudioDecodeQueue::Enqueue(pcm);
			else frameCount = decoded;
		}
		else {
			// Unknown-length stream: decode it all into a growing buffer.
			constexpr ma_uint64 chunkFrames = 4096;
			const size_t chunkSampleCount = static_cast<size_t>(chunkFrames * static_cast<ma_uint64>(channels));
			std::vector<float> decodedFrames;
			decodedFrames.reserve(chunkSampleCount * 16);

			while (true) {
				const size_t oldSize = decodedFrames.size();
				if (oldSize + chunkSampleCount > decodedFrames.capacity()) {
					decodedFrames.reserve(std::max(decodedFrames.capacity() * 2,
						oldSize + chunkSampleCount));
				}
				decodedFrames.resize(oldSize + chunkSampleCount);

				ma_uint64 framesRead = 0;
				const ma_result result = ma_decoder_read_pcm_frames(&pcm->Decoder, decodedFrames.data() + oldSize, chunkFrames, &framesRead);
				// MA_AT_END is the normal end of stream (the final read returns it), not a decode failure.
				if (result != MA_SUCCESS && result != MA_AT_END) {
					decodedFrames.clear();
					break;
				}

				decodedFrames.resize(oldSize + static_cast<size_t>(framesRead * channels));
				if (framesRead == 0 || result == MA_AT_END) {
					break;
				}
			}

			frameCount = channels ? static_cast<ma_uint64>(decodedFrames.size() / channels) : 0;
			if (!pcm->Allocate(frameCount, channels)) {
				FNK_CORE_ERROR_TAG("Audio", "Failed to decode audio frames: {}", filepath);
				return false;
			}
			std::copy(decodedFrames.begin(), decodedFrames.end(), pcm->Samples);
			pcm->CloseDecoder();
			pcm->DecodedFrames = frameCount;
			pcm->Finished = true;
		}

		m_Pcm = std::move(pcm);
		m_Format = format;
		m_Channels = channels;
		m_SampleRate = sampleRate;
		m_FrameCount = frameCount;
		m_Filepath = filepath;
		m_IsLoaded = true;

		return true;
	}

	const void* Audio::GetData() const {
		return m_Pcm ? m_Pcm->Samples : nullptr;
	}

	bool Audio::IsFullyDecoded() const {
		return m_IsLoaded && m_Pcm && m_Pcm->Finished.load(std::memory_order_acquire);
	}

	uint32_t Audio::GetSampleRate() const {
		return m_IsLoaded ? m_SampleRate : 0;
	}

	uint32_t Audio::GetChannels() const {
		return m_IsLoaded ? m_Channels : 0;
	}

	uint64_t Audio::GetFrameCount() const {
		return m_IsLoaded ? m_FrameCount : 0;
	}

	float Audio::GetDurationSeconds() const {
		if (!m_IsLoaded) {
			return 0.0f;
		}

		uint64_t frameCount = GetFrameCount();
		uint32_t sampleRate = GetSampleRate();

		if (sampleRate == 0) {
			return 0.0f;
		}

		return static_cast<float>(frameCount) / static_cast<float>(sampleRate);
	}

	void Audio::Cleanup() {
		m_Pcm.reset();
		m_Format = ma_format_unknown;
		m_Channels = 0;
		m_SampleRate = 0;
		m_FrameCount = 0;
		m_IsLoaded = false;
		m_Filepath.clear();
	}
}
