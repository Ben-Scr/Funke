#include "pch.hpp"
#include "Video/VideoDecoder.hpp"

#ifdef FNK_PLATFORM_ANDROID

#include <android/native_window.h>
#include <media/NdkImage.h>
#include <media/NdkImageReader.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaExtractor.h>
#include <media/NdkMediaFormat.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <thread>

namespace Funke {

	namespace {
		constexpr int64_t k_DequeueTimeoutUs = 2000;

		// One extractor + codec per track: the tracks are pulled independently, so a full frame queue never
		// starves the sound (the clock) and the other way round.
		struct Track {
			AMediaExtractor* Extractor = nullptr;
			AMediaCodec* Codec = nullptr;
			bool InputDone = false;
			bool OutputDone = false;

			bool Feed() {
				if (InputDone) {
					return false;
				}
				const ssize_t index = AMediaCodec_dequeueInputBuffer(Codec, k_DequeueTimeoutUs);
				if (index < 0) {
					return false;
				}
				size_t capacity = 0;
				uint8_t* buffer = AMediaCodec_getInputBuffer(Codec, static_cast<size_t>(index), &capacity);
				const ssize_t size = buffer ? AMediaExtractor_readSampleData(Extractor, buffer, capacity) : -1;
				if (size < 0) {
					AMediaCodec_queueInputBuffer(Codec, static_cast<size_t>(index), 0, 0, 0, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM);
					InputDone = true;
					return true;
				}
				const int64_t time = AMediaExtractor_getSampleTime(Extractor);
				AMediaCodec_queueInputBuffer(Codec, static_cast<size_t>(index), 0, static_cast<size_t>(size), static_cast<uint64_t>(std::max<int64_t>(time, 0)), 0);
				AMediaExtractor_advance(Extractor);
				return true;
			}

			void Seek(double seconds) {
				AMediaExtractor_seekTo(Extractor, static_cast<int64_t>(seconds * 1e6), AMEDIAEXTRACTOR_SEEK_PREVIOUS_SYNC);
				AMediaCodec_flush(Codec);
				InputDone = OutputDone = false;
			}

			void Release() {
				if (Codec) {
					AMediaCodec_stop(Codec);
					AMediaCodec_delete(Codec);
					Codec = nullptr;
				}
				if (Extractor) {
					AMediaExtractor_delete(Extractor);
					Extractor = nullptr;
				}
			}
		};

		inline uint8_t Clamp255(int v) {
			return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
		}

		class AndroidVideoDecoder final : public VideoDecoder {
		public:
			~AndroidVideoDecoder() override {
				m_Video.Release();
				m_Audio.Release();
				if (m_Reader) {
					AImageReader_delete(m_Reader);
				}
				if (m_Fd >= 0) {
					close(m_Fd);
				}
			}

			bool Open(const std::string& utf8Path, bool wantVideo, VideoStreamInfo& info, std::string& error) override {
				m_Fd = open(utf8Path.c_str(), O_RDONLY | O_CLOEXEC);
				struct stat st{};
				if (m_Fd < 0 || fstat(m_Fd, &st) != 0) {
					error = "cannot open file";
					return false;
				}
				m_FileSize = st.st_size;

				AMediaExtractor* probe = NewExtractor();
				if (!probe) {
					error = "unsupported container";
					return false;
				}
				const size_t tracks = AMediaExtractor_getTrackCount(probe);
				int videoTrack = -1;
				int audioTrack = -1;
				for (size_t i = 0; i < tracks; ++i) {
					AMediaFormat* format = AMediaExtractor_getTrackFormat(probe, i);
					const char* mime = nullptr;
					AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime);
					int64_t duration = 0;
					if (AMediaFormat_getInt64(format, AMEDIAFORMAT_KEY_DURATION, &duration)) {
						info.Duration = std::max(info.Duration, static_cast<double>(duration) / 1e6);
					}
					if (mime && videoTrack < 0 && std::strncmp(mime, "video/", 6) == 0) {
						videoTrack = static_cast<int>(i);
					}
					else if (mime && audioTrack < 0 && std::strncmp(mime, "audio/", 6) == 0) {
						audioTrack = static_cast<int>(i);
					}
					AMediaFormat_delete(format);
				}
				AMediaExtractor_delete(probe);

				if (wantVideo && videoTrack >= 0 && OpenVideo(static_cast<size_t>(videoTrack))) {
					info.HasVideo = true;
					info.Width = m_Width;
					info.Height = m_Height;
				}
				if (audioTrack >= 0 && OpenAudio(static_cast<size_t>(audioTrack))) {
					info.HasAudio = true;
					info.SampleRate = m_SampleRate;
					info.Channels = m_Channels;
				}
				if (!info.HasVideo && !info.HasAudio) {
					error = "no decodable track";
					return false;
				}
				return true;
			}

			Result ReadVideo(DecodedVideoFrame& frame) override {
				if (m_Video.OutputDone) {
					return Result::End;
				}
				m_Video.Feed();
				AMediaCodecBufferInfo bufferInfo{};
				const ssize_t index = AMediaCodec_dequeueOutputBuffer(m_Video.Codec, &bufferInfo, k_DequeueTimeoutUs);
				if (index < 0) {
					return Result::Again;
				}
				const bool endOfStream = (bufferInfo.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
				if (bufferInfo.size <= 0) {
					AMediaCodec_releaseOutputBuffer(m_Video.Codec, static_cast<size_t>(index), false);
					m_Video.OutputDone = endOfStream;
					return endOfStream ? Result::End : Result::Again;
				}
				AMediaCodec_releaseOutputBuffer(m_Video.Codec, static_cast<size_t>(index), true);
				m_Video.OutputDone = endOfStream;

				// The rendered buffer reaches the reader asynchronously.
				AImage* image = nullptr;
				for (int attempt = 0; attempt < 100; ++attempt) {
					if (AImageReader_acquireNextImage(m_Reader, &image) == AMEDIA_OK) {
						break;
					}
					image = nullptr;
					std::this_thread::sleep_for(std::chrono::microseconds(500));
				}
				if (!image) {
					return Result::Again;
				}
				ConvertImage(image, frame);
				AImage_delete(image);
				frame.Time = static_cast<double>(bufferInfo.presentationTimeUs) / 1e6;
				return Result::Ok;
			}

			Result ReadAudio(std::vector<float>& samples, double& time) override {
				if (m_Audio.OutputDone) {
					return Result::End;
				}
				m_Audio.Feed();
				AMediaCodecBufferInfo bufferInfo{};
				const ssize_t index = AMediaCodec_dequeueOutputBuffer(m_Audio.Codec, &bufferInfo, k_DequeueTimeoutUs);
				if (index == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
					ReadAudioFormat();
					return Result::Again;
				}
				if (index < 0) {
					return Result::Again;
				}
				const bool endOfStream = (bufferInfo.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) != 0;
				size_t capacity = 0;
				const uint8_t* data = AMediaCodec_getOutputBuffer(m_Audio.Codec, static_cast<size_t>(index), &capacity);
				Result result = Result::Again;
				if (data && bufferInfo.size > 0) {
					data += bufferInfo.offset;
					if (m_FloatPcm) {
						samples.resize(static_cast<size_t>(bufferInfo.size) / sizeof(float));
						std::memcpy(samples.data(), data, samples.size() * sizeof(float));
					}
					else {
						const size_t count = static_cast<size_t>(bufferInfo.size) / sizeof(int16_t);
						samples.resize(count);
						const int16_t* pcm = reinterpret_cast<const int16_t*>(data);
						for (size_t i = 0; i < count; ++i) {
							samples[i] = static_cast<float>(pcm[i]) / 32768.0f;
						}
					}
					time = static_cast<double>(bufferInfo.presentationTimeUs) / 1e6;
					result = Result::Ok;
				}
				AMediaCodec_releaseOutputBuffer(m_Audio.Codec, static_cast<size_t>(index), false);
				m_Audio.OutputDone = endOfStream;
				if (result != Result::Ok && endOfStream) {
					return Result::End;
				}
				return result;
			}

			bool Seek(double seconds) override {
				if (m_Video.Codec) {
					m_Video.Seek(seconds);
					// Frames rendered before the flush may still sit in the reader.
					AImage* image = nullptr;
					while (AImageReader_acquireNextImage(m_Reader, &image) == AMEDIA_OK) {
						AImage_delete(image);
					}
				}
				if (m_Audio.Codec) {
					m_Audio.Seek(seconds);
				}
				return true;
			}

		private:
			AMediaExtractor* NewExtractor() {
				AMediaExtractor* extractor = AMediaExtractor_new();
				if (AMediaExtractor_setDataSourceFd(extractor, m_Fd, 0, m_FileSize) != AMEDIA_OK) {
					AMediaExtractor_delete(extractor);
					return nullptr;
				}
				return extractor;
			}

			bool OpenTrack(Track& track, size_t index, AMediaFormat*& format, const char*& mime) {
				track.Extractor = NewExtractor();
				if (!track.Extractor || AMediaExtractor_selectTrack(track.Extractor, index) != AMEDIA_OK) {
					return false;
				}
				format = AMediaExtractor_getTrackFormat(track.Extractor, index);
				AMediaFormat_getString(format, AMEDIAFORMAT_KEY_MIME, &mime);
				track.Codec = mime ? AMediaCodec_createDecoderByType(mime) : nullptr;
				return track.Codec != nullptr;
			}

			bool OpenVideo(size_t index) {
				AMediaFormat* format = nullptr;
				const char* mime = nullptr;
				if (!OpenTrack(m_Video, index, format, mime)) {
					if (format) AMediaFormat_delete(format);
					FNK_CORE_WARN_TAG("Video", "No decoder for video format '{}'.", mime ? mime : "?");
					m_Video.Release();
					return false;
				}
				int32_t width = 0;
				int32_t height = 0;
				AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_WIDTH, &width);
				AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_HEIGHT, &height);
				m_Width = width;
				m_Height = height;
				bool ok = width > 0 && height > 0
					&& AImageReader_new(width, height, AIMAGE_FORMAT_YUV_420_888, 3, &m_Reader) == AMEDIA_OK;
				ANativeWindow* window = nullptr;
				ok = ok && AImageReader_getWindow(m_Reader, &window) == AMEDIA_OK;
				ok = ok && AMediaCodec_configure(m_Video.Codec, format, window, nullptr, 0) == AMEDIA_OK
					&& AMediaCodec_start(m_Video.Codec) == AMEDIA_OK;
				AMediaFormat_delete(format);
				if (!ok) {
					m_Video.Release();
				}
				return ok;
			}

			bool OpenAudio(size_t index) {
				AMediaFormat* format = nullptr;
				const char* mime = nullptr;
				if (!OpenTrack(m_Audio, index, format, mime)) {
					if (format) AMediaFormat_delete(format);
					m_Audio.Release();
					return false;
				}
				AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &m_SampleRate);
				AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &m_Channels);
				const bool ok = AMediaCodec_configure(m_Audio.Codec, format, nullptr, nullptr, 0) == AMEDIA_OK
					&& AMediaCodec_start(m_Audio.Codec) == AMEDIA_OK;
				AMediaFormat_delete(format);
				if (!ok) {
					m_Audio.Release();
					return false;
				}
				// HE-AAC doubles the rate the container states: decode until the real output format is known.
				for (int i = 0; i < 400 && !m_AudioFormatKnown; ++i) {
					m_Audio.Feed();
					AMediaCodecBufferInfo bufferInfo{};
					const ssize_t out = AMediaCodec_dequeueOutputBuffer(m_Audio.Codec, &bufferInfo, k_DequeueTimeoutUs);
					if (out == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
						ReadAudioFormat();
					}
					else if (out >= 0) {
						ReadAudioFormat();
						AMediaCodec_releaseOutputBuffer(m_Audio.Codec, static_cast<size_t>(out), false);
					}
				}
				m_Audio.Seek(0.0);
				return m_SampleRate > 0 && m_Channels > 0;
			}

			void ReadAudioFormat() {
				AMediaFormat* format = AMediaCodec_getOutputFormat(m_Audio.Codec);
				if (!format) {
					return;
				}
				int32_t rate = 0;
				int32_t channels = 0;
				int32_t encoding = 2; // ENCODING_PCM_16BIT
				AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_SAMPLE_RATE, &rate);
				AMediaFormat_getInt32(format, AMEDIAFORMAT_KEY_CHANNEL_COUNT, &channels);
				AMediaFormat_getInt32(format, "pcm-encoding", &encoding);
				AMediaFormat_delete(format);
				if (!m_AudioFormatKnown) {
					if (rate > 0) m_SampleRate = rate;
					if (channels > 0) m_Channels = channels;
				}
				m_FloatPcm = encoding == 4; // ENCODING_PCM_FLOAT
				m_AudioFormatKnown = true;
			}

			void ConvertImage(AImage* image, DecodedVideoFrame& frame) {
				uint8_t* planes[3] = {};
				int lengths[3] = {};
				int32_t rowStride[3] = {};
				int32_t pixelStride[3] = { 1, 1, 1 };
				for (int i = 0; i < 3; ++i) {
					AImage_getPlaneData(image, i, &planes[i], &lengths[i]);
					AImage_getPlaneRowStride(image, i, &rowStride[i]);
					if (i > 0) AImage_getPlanePixelStride(image, i, &pixelStride[i]);
				}
				AImageCropRect crop{ 0, 0, m_Width, m_Height };
				AImage_getCropRect(image, &crop);
				const int width = std::min(m_Width, crop.right - crop.left);
				const int height = std::min(m_Height, crop.bottom - crop.top);
				frame.Rgba.resize(static_cast<size_t>(m_Width) * m_Height * 4);
				if (!planes[0] || !planes[1] || !planes[2] || width <= 0 || height <= 0) {
					return;
				}
				// BT.709 for HD, BT.601 below, limited range; 8.8 fixed point.
				const bool hd = m_Height >= 720;
				const int rv = hd ? 459 : 409;
				const int gu = hd ? 55 : 100;
				const int gv = hd ? 136 : 208;
				const int bu = hd ? 541 : 516;
				for (int y = 0; y < height; ++y) {
					const uint8_t* yRow = planes[0] + static_cast<size_t>(y + crop.top) * rowStride[0] + crop.left;
					const int cy = (y + crop.top) / 2;
					const uint8_t* uRow = planes[1] + static_cast<size_t>(cy) * rowStride[1];
					const uint8_t* vRow = planes[2] + static_cast<size_t>(cy) * rowStride[2];
					uint8_t* dst = frame.Rgba.data() + static_cast<size_t>(y) * m_Width * 4;
					for (int x = 0; x < width; ++x) {
						const int cx = (x + crop.left) / 2;
						const int c = 298 * (yRow[x] - 16) + 128;
						const int u = uRow[cx * pixelStride[1]] - 128;
						const int v = vRow[cx * pixelStride[2]] - 128;
						dst[0] = Clamp255((c + rv * v) >> 8);
						dst[1] = Clamp255((c - gu * u - gv * v) >> 8);
						dst[2] = Clamp255((c + bu * u) >> 8);
						dst[3] = 255;
						dst += 4;
					}
				}
			}

			int m_Fd = -1;
			off64_t m_FileSize = 0;
			Track m_Video;
			Track m_Audio;
			AImageReader* m_Reader = nullptr;
			int32_t m_Width = 0;
			int32_t m_Height = 0;
			int32_t m_SampleRate = 0;
			int32_t m_Channels = 0;
			bool m_FloatPcm = false;
			bool m_AudioFormatKnown = false;
		};
	}

	std::unique_ptr<VideoDecoder> CreateAndroidVideoDecoder() {
		return std::make_unique<AndroidVideoDecoder>();
	}

}

#endif
