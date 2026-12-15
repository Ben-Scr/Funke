#include "pch.hpp"
#include "Video/VideoDecoder.hpp"

#ifdef FNK_PLATFORM_WINDOWS

#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <atomic>
#include <cstring>
#include <mutex>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

namespace Funke {

	namespace {
		template <typename T>
		void SafeRelease(T*& p) {
			if (p) {
				p->Release();
				p = nullptr;
			}
		}

		// Media Foundation stays started for the rest of the process once a video was opened.
		bool EnsureMediaFoundation() {
			static std::once_flag once;
			static bool started = false;
			std::call_once(once, [] { started = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE)); });
			return started;
		}

		std::wstring Widen(const std::string& utf8) {
			if (utf8.empty()) {
				return {};
			}
			const int length = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
			std::wstring wide(static_cast<size_t>(length), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), wide.data(), length);
			return wide;
		}

		constexpr DWORD k_VideoStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
		constexpr DWORD k_AudioStream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

		class WindowsVideoDecoder final : public VideoDecoder {
		public:
			~WindowsVideoDecoder() override { SafeRelease(m_Reader); }

			bool Open(const std::string& utf8Path, bool wantVideo, VideoStreamInfo& info, std::string& error) override {
				if (!EnsureMediaFoundation()) {
					error = "Media Foundation is not available";
					return false;
				}
				IMFAttributes* attributes = nullptr;
				MFCreateAttributes(&attributes, 2);
				// Software YUV -> RGB32 conversion inside the reader; frames come out as plain BGRX.
				attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
				const std::wstring path = Widen(utf8Path);
				const HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), attributes, &m_Reader);
				SafeRelease(attributes);
				if (FAILED(hr)) {
					error = "unsupported or unreadable file (HRESULT " + std::to_string(static_cast<long>(hr)) + ")";
					return false;
				}
				m_Reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);

				info.HasVideo = wantVideo && ConfigureVideo();
				info.HasAudio = ConfigureAudio();
				if (info.HasVideo) {
					info.Width = static_cast<int>(m_Width);
					info.Height = static_cast<int>(m_Height);
				}
				if (info.HasAudio) {
					info.SampleRate = static_cast<int>(m_SampleRate);
					info.Channels = static_cast<int>(m_Channels);
				}

				PROPVARIANT duration;
				PropVariantInit(&duration);
				if (SUCCEEDED(m_Reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &duration))
					&& duration.vt == VT_UI8) {
					info.Duration = static_cast<double>(duration.uhVal.QuadPart) / 1e7;
				}
				PropVariantClear(&duration);
				return true;
			}

			Result ReadVideo(DecodedVideoFrame& frame) override {
				DWORD flags = 0;
				LONGLONG timestamp = 0;
				IMFSample* sample = nullptr;
				if (FAILED(m_Reader->ReadSample(k_VideoStream, 0, nullptr, &flags, &timestamp, &sample))) {
					return Result::Error;
				}
				if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
					ReadVideoLayout();
				}
				if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
					SafeRelease(sample);
					return Result::End;
				}
				if (!sample) {
					return Result::Again; // stream tick or gap
				}
				const bool copied = CopyFrame(sample, frame);
				SafeRelease(sample);
				frame.Time = static_cast<double>(timestamp) / 1e7;
				return copied ? Result::Ok : Result::Again;
			}

			Result ReadAudio(std::vector<float>& samples, double& time) override {
				DWORD flags = 0;
				LONGLONG timestamp = 0;
				IMFSample* sample = nullptr;
				if (FAILED(m_Reader->ReadSample(k_AudioStream, 0, nullptr, &flags, &timestamp, &sample))) {
					return Result::Error;
				}
				if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
					SafeRelease(sample);
					return Result::End;
				}
				if (!sample) {
					return Result::Again;
				}
				IMFMediaBuffer* buffer = nullptr;
				Result result = Result::Again;
				if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer))) {
					BYTE* data = nullptr;
					DWORD length = 0;
					if (SUCCEEDED(buffer->Lock(&data, nullptr, &length))) {
						samples.resize(length / sizeof(float));
						std::memcpy(samples.data(), data, samples.size() * sizeof(float));
						buffer->Unlock();
						result = Result::Ok;
					}
					SafeRelease(buffer);
				}
				SafeRelease(sample);
				time = static_cast<double>(timestamp) / 1e7;
				return result;
			}

			bool Seek(double seconds) override {
				PROPVARIANT position;
				PropVariantInit(&position);
				position.vt = VT_I8;
				position.hVal.QuadPart = static_cast<LONGLONG>(seconds * 1e7);
				const HRESULT hr = m_Reader->SetCurrentPosition(GUID_NULL, position);
				PropVariantClear(&position);
				return SUCCEEDED(hr);
			}

		private:
			bool ConfigureVideo() {
				IMFMediaType* type = nullptr;
				MFCreateMediaType(&type);
				type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
				type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
				m_Reader->SetStreamSelection(k_VideoStream, TRUE);
				const HRESULT hr = m_Reader->SetCurrentMediaType(k_VideoStream, nullptr, type);
				SafeRelease(type);
				if (FAILED(hr) || !ReadVideoLayout()) {
					m_Reader->SetStreamSelection(k_VideoStream, FALSE);
					return false;
				}
				return true;
			}

			bool ReadVideoLayout() {
				IMFMediaType* current = nullptr;
				if (FAILED(m_Reader->GetCurrentMediaType(k_VideoStream, &current))) {
					return false;
				}
				UINT32 width = 0;
				UINT32 height = 0;
				MFGetAttributeSize(current, MF_MT_FRAME_SIZE, &width, &height);
				m_BufferWidth = width;
				m_BufferHeight = height;
				// Coded frames are padded (1920x1088); the aperture is the picture.
				MFVideoArea area{};
				UINT32 size = 0;
				if (SUCCEEDED(current->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area), &size))
					&& area.Area.cx > 0 && area.Area.cy > 0) {
					m_OffsetX = static_cast<UINT32>(area.OffsetX.value);
					m_OffsetY = static_cast<UINT32>(area.OffsetY.value);
					width = static_cast<UINT32>(area.Area.cx);
					height = static_cast<UINT32>(area.Area.cy);
				}
				else {
					m_OffsetX = m_OffsetY = 0;
				}
				SafeRelease(current);
				if (m_Width == 0) {
					m_Width = width;
					m_Height = height;
				}
				return m_Width > 0 && m_Height > 0;
			}

			bool ConfigureAudio() {
				IMFMediaType* type = nullptr;
				MFCreateMediaType(&type);
				type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
				type->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
				m_Reader->SetStreamSelection(k_AudioStream, TRUE);
				HRESULT hr = m_Reader->SetCurrentMediaType(k_AudioStream, nullptr, type);
				SafeRelease(type);
				IMFMediaType* current = nullptr;
				if (SUCCEEDED(hr)) {
					hr = m_Reader->GetCurrentMediaType(k_AudioStream, &current);
				}
				if (FAILED(hr)) {
					m_Reader->SetStreamSelection(k_AudioStream, FALSE);
					return false;
				}
				m_Channels = MFGetAttributeUINT32(current, MF_MT_AUDIO_NUM_CHANNELS, 0);
				m_SampleRate = MFGetAttributeUINT32(current, MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
				SafeRelease(current);
				if (m_Channels == 0 || m_SampleRate == 0) {
					m_Reader->SetStreamSelection(k_AudioStream, FALSE);
					return false;
				}
				return true;
			}

			bool CopyFrame(IMFSample* sample, DecodedVideoFrame& frame) {
				IMFMediaBuffer* buffer = nullptr;
				if (FAILED(sample->GetBufferByIndex(0, &buffer))) {
					return false;
				}
				BYTE* scan0 = nullptr;
				LONG pitch = 0;
				IMF2DBuffer* buffer2D = nullptr;
				BYTE* locked = nullptr;
				DWORD lockedLength = 0;
				if (SUCCEEDED(buffer->QueryInterface(IID_PPV_ARGS(&buffer2D))) && SUCCEEDED(buffer2D->Lock2D(&scan0, &pitch))) {
					// pitch is negative for bottom-up buffers; scan0 is always the top row.
				}
				else if (SUCCEEDED(buffer->Lock(&locked, nullptr, &lockedLength))) {
					scan0 = locked;
					pitch = static_cast<LONG>(m_BufferWidth * 4);
				}
				const bool ok = scan0 != nullptr;
				if (ok) {
					frame.Rgba.resize(static_cast<size_t>(m_Width) * m_Height * 4);
					const UINT32 rows = std::min(m_Height, m_BufferHeight > m_OffsetY ? m_BufferHeight - m_OffsetY : 0u);
					const UINT32 cols = std::min(m_Width, m_BufferWidth > m_OffsetX ? m_BufferWidth - m_OffsetX : 0u);
					for (UINT32 y = 0; y < rows; ++y) {
						const BYTE* src = scan0 + static_cast<ptrdiff_t>(pitch) * (y + m_OffsetY) + m_OffsetX * 4;
						uint8_t* dst = frame.Rgba.data() + static_cast<size_t>(y) * m_Width * 4;
						for (UINT32 x = 0; x < cols; ++x) {
							dst[0] = src[2];
							dst[1] = src[1];
							dst[2] = src[0];
							dst[3] = 255;
							src += 4;
							dst += 4;
						}
					}
				}
				if (buffer2D) {
					if (!locked && scan0) {
						buffer2D->Unlock2D();
					}
					SafeRelease(buffer2D);
				}
				if (locked) {
					buffer->Unlock();
				}
				SafeRelease(buffer);
				return ok;
			}

			IMFSourceReader* m_Reader = nullptr;
			UINT32 m_Width = 0;
			UINT32 m_Height = 0;
			UINT32 m_BufferWidth = 0;
			UINT32 m_BufferHeight = 0;
			UINT32 m_OffsetX = 0;
			UINT32 m_OffsetY = 0;
			UINT32 m_SampleRate = 0;
			UINT32 m_Channels = 0;
		};
	}

	std::unique_ptr<VideoDecoder> CreateWindowsVideoDecoder() {
		return std::make_unique<WindowsVideoDecoder>();
	}

}

#endif
