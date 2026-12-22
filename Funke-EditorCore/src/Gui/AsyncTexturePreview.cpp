#include <pch.hpp>
#include "Gui/AsyncTexturePreview.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Serialization/Path.hpp"
#include "Video/VideoDecoder.hpp"
#include "Video/VideoFile.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <numeric>
#ifdef _WIN32
#include <objbase.h>
#pragma comment(lib, "ole32.lib")
#endif

namespace Funke {
	namespace {
		std::unique_ptr<ImageData> FrameVideo(const ImageData& video, int limit) {
			static const auto film = []() -> std::unique_ptr<ImageData> {
				const auto textures = Path::ResolveFunkeAssets("Textures");
				if (textures.empty()) return {};
				auto frame = ImageProcessing::LoadFile(Path::FromUtf8(textures) / "Editor/FileIcons/file_video/video_frame.png");
				return frame ? ImageProcessing::FitWithin(*frame, 512) : nullptr;
			}();
			if (!film) return ImageProcessing::FitWithin(video, limit);

			// Scale the transparent opening to the video. For portrait clips the perforations run down the sides.
			const bool portrait = video.Height > video.Width;
			const double aspect = double(std::min(video.Width, video.Height)) / std::max(video.Width, video.Height);
			// The opening in video_frame.png is x=43..1517, y=147..863 on a 1559 x 1009 canvas.
			const double ratio = aspect * (1475.0 / 1559) / (717.0 / 1009);
			const int w = std::max(1, int(std::round(limit / std::max(1.0, ratio))));
			const int h = std::clamp(int(std::round(w * ratio)), 1, limit);
			auto border = ImageProcessing::Resize(*film, w, h);
			if (!border) return {};
			const int width = portrait ? h : w, height = portrait ? w : h;
			const int dx = int(w * 42.0 / 1559), dy = int(h * 146.0 / 1009);
			const int x0 = portrait ? dy : dx, y0 = portrait ? dx : dy;
			auto picture = ImageProcessing::Resize(video, width - 2 * x0, height - 2 * y0);
			if (!picture) return {};
			std::vector<uint8_t> pixels(size_t(width) * height * 4);
			for (int y = 0; y < height; ++y) {
				for (int x = 0; x < width; ++x) {
					const auto* rim = border->Pixels + 4 * (portrait ? x * w + y : y * w + x);
					auto* out = pixels.data() + 4 * (y * width + x);
					if (x < x0 || y < y0 || x >= width - x0 || y >= height - y0) {
						std::memcpy(out, rim, 4);
						continue;
					}
					const auto* rgb = picture->Pixels + 4 * ((y - y0) * picture->Width + x - x0);
					for (int c = 0; c < 3; ++c)
						out[c] = uint8_t((rim[c] * rim[3] + rgb[c] * (255 - rim[3]) + 127) / 255);
					out[3] = 255;
				}
			}
			return std::make_unique<ImageData>(width, height, std::move(pixels));
		}

		std::unique_ptr<ImageData> DecodeVideo(const std::string& path, int limit, int& width, int& height) {
#ifdef _WIN32
			// Media Foundation runs on the preview worker, independently of the playback service.
			struct Apartment {
				HRESULT Result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
				~Apartment() { if (SUCCEEDED(Result)) CoUninitialize(); }
			} apartment;
#endif
			auto decoder = VideoDecoder::Create();
			VideoStreamInfo info;
			std::string error;
			if (!decoder || !decoder->Open(path, true, info, error) || !info.HasVideo || info.Width <= 0 || info.Height <= 0)
				return {};
			width = info.Width;
			height = info.Height;
			if (uint64_t(width) * height > 8192u * 4320u) return {};
			// Seek past opening fades. Some codecs land on an earlier keyframe, so skip
			// black lead-in frames with a bounded amount of work even for all-black clips.
			const double target = std::min({ 3.0, info.Duration * .4, std::max(.45, info.Duration * .15) });
			if (target > .1) decoder->Seek(target);
			DecodedVideoFrame frame;
			int decoded = 0;
			for (int attempt = 0; attempt < 32; ++attempt) {
				const auto result = decoder->ReadVideo(frame);
				if (result == VideoDecoder::Result::Again) continue;
				if (result != VideoDecoder::Result::Ok) break;
				if (frame.Rgba.size() != size_t(width) * height * 4) return {};
				if (++decoded < 10 && frame.Time < target) continue;
				bool dark = true;
				const size_t stride = 4 * std::max<size_t>(1, frame.Rgba.size() / (4 * 512));
				for (size_t i = 0; i < frame.Rgba.size(); i += stride) {
					if (std::max({ frame.Rgba[i], frame.Rgba[i + 1], frame.Rgba[i + 2] }) > 24) {
						dark = false;
						break;
					}
				}
				if (!dark) break;
			}
			if (frame.Rgba.size() != size_t(width) * height * 4) return {};
			return FrameVideo(ImageData(width, height, std::move(frame.Rgba)), std::min(limit, 512));
		}

		std::unique_ptr<ImageData> DecodePreview(const PreviewDecodeQueue::Decoder& decoder,
			const std::string& path, Filter filter, int limit, int& width, int& height) {
			if (!decoder && limit > 0) {
				std::string ext = Path::ToUtf8(Path::FromUtf8(path).extension());
				std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
				if (IsVideoFileExtension(ext)) return DecodeVideo(path, limit, width, height);
			}
			if (!decoder && limit > 0 && filter != Filter::Point)
				return ImageProcessing::LoadTexturePreview(path.c_str(), limit, false, &width, &height);

			auto image = decoder ? decoder(path) : Texture2D::DecodeFileToCpu(path.c_str(), false);
			if (!image || !image->Pixels) return nullptr;
			width = image->Width;
			height = image->Height;
			if (limit <= 0 || std::max(width, height) <= limit) return image;
			if (filter != Filter::Point) return ImageProcessing::FitWithin(*image, limit);

			// Only remove exactly repeated pixel blocks; thin details must survive unchanged.
			int grid = std::gcd(width, height);
			for (int y = 0; y < height && grid > 1; ++y) {
				const auto* row = image->Pixels + static_cast<size_t>(y) * width * 4;
				if (y != 0 && std::memcmp(row, row - static_cast<size_t>(width) * 4, static_cast<size_t>(width) * 4) != 0)
					grid = std::gcd(grid, y);
				for (int x = 1; x < width && grid > 1; ++x)
					if (std::memcmp(row + static_cast<size_t>(x) * 4, row + static_cast<size_t>(x - 1) * 4, 4) != 0)
						grid = std::gcd(grid, x);
			}
			if (grid <= 1) return image;
			const int outWidth = width / grid;
			const int outHeight = height / grid;
			std::vector<unsigned char> pixels(static_cast<size_t>(outWidth) * outHeight * 4);
			for (int y = 0; y < outHeight; ++y) {
				const auto* row = image->Pixels + static_cast<size_t>(y) * grid * width * 4;
				for (int x = 0; x < outWidth; ++x) {
					auto* target = pixels.data() + (static_cast<size_t>(y) * outWidth + x) * 4;
					std::memcpy(target, row + static_cast<size_t>(x) * grid * 4, 4);
				}
			}
			return std::make_unique<ImageData>(outWidth, outHeight, std::move(pixels));
		}
	}

	PreviewDecodeQueue::PreviewDecodeQueue(Decoder decoder) : m_Decoder(std::move(decoder)) {}

	PreviewDecodeQueue::~PreviewDecodeQueue() { Shutdown(); }

	void PreviewDecodeQueue::Enqueue(const std::shared_ptr<TexturePreview>& request, bool priority) {
		std::lock_guard lock(m_Mutex);
		std::erase_if(m_Pending, [](const auto& pending) { return pending.expired(); });
#if FNK_PLATFORM_HAS_THREADS
		if (!m_Worker.joinable()) {
			m_Stop = false;
			m_Worker = std::thread([this] { Run(); });
		}
#endif
		if (priority) m_Pending.push_front(request);
		else m_Pending.push_back(request);
		m_Wake.notify_one();
	}

	bool PreviewDecodeQueue::Take(Result& result) {
		std::lock_guard lock(m_Mutex);
#if !FNK_PLATFORM_HAS_THREADS
		// Decode at most one preview per frame on hosts without native workers.
		while (!m_Pending.empty()) {
			auto weak = m_Pending.front();
			m_Pending.pop_front();
			auto request = weak.lock();
			if (!request) continue;
			std::unique_ptr<ImageData> image;
			int width = 0, height = 0;
			try {
				image = DecodePreview(m_Decoder, request->Path, request->Sampling,
					request->KeepPixels ? 0 : request->MaxDimension, width, height);
			} catch (...) {}
			result = {weak, std::move(image), width, height};
			return true;
		}
#endif
		if (!m_HasReady) return false;
		result = std::move(m_Ready);
		m_HasReady = false;
		m_Wake.notify_one();
		return true;
	}

	void PreviewDecodeQueue::Run() {
		std::unique_lock lock(m_Mutex);
		while (!m_Stop) {
			// One completed image provides backpressure while the GPU upload catches up.
			if (m_HasReady && m_Ready.Request.expired()) {
				m_Ready = {};
				m_HasReady = false;
			}
			if (m_HasReady || m_Pending.empty()) {
				m_Wake.wait_for(lock, std::chrono::milliseconds(20));
				continue;
			}
			auto weak = m_Pending.front();
			m_Pending.pop_front();
			auto request = weak.lock();
			if (!request) continue;
			const std::string path = request->Path;
			const int limit = request->KeepPixels ? 0 : request->MaxDimension;
			const Filter sampling = request->Sampling;
			request.reset();
			lock.unlock();
			std::unique_ptr<ImageData> image;
			int sourceWidth = 0, sourceHeight = 0;
			try {
				image = DecodePreview(m_Decoder, path, sampling, limit, sourceWidth, sourceHeight);
			}
			catch (...) {}
			lock.lock();
			if (!m_Stop && !weak.expired()) {
				m_Ready = { weak, std::move(image), sourceWidth, sourceHeight };
				m_HasReady = true;
			}
		}
	}

	void PreviewDecodeQueue::Shutdown() {
		{
			std::lock_guard lock(m_Mutex);
			m_Stop = true;
			m_Pending.clear();
			m_Wake.notify_one();
		}
		if (m_Worker.joinable()) m_Worker.join();
		m_Ready = {};
		m_HasReady = false;
	}

	AsyncTexturePreviews& AsyncTexturePreviews::Get() {
		static AsyncTexturePreviews previews;
		return previews;
	}

	std::shared_ptr<TexturePreview> AsyncTexturePreviews::Request(const std::string& path,
		Filter filter, bool keepPixels, bool priority, int maxDimension) {
		auto request = std::make_shared<TexturePreview>(path, filter, keepPixels, maxDimension);
		m_Decode.Enqueue(request, priority);
		return request;
	}

	void AsyncTexturePreviews::Retire(std::shared_ptr<TexturePreview> preview) {
		if (preview) m_Retired.push_back(std::move(preview));
	}

	void AsyncTexturePreviews::Pump() {
		// Previous-frame ImGui commands may still reference a replaced sprite preview.
		m_Retired.clear();
		if (m_Upload.Request.expired()) m_Upload = {};
		if (!m_Upload.Image) {
			if (!m_Decode.Take(m_Upload)) return;
			m_UploadedRows = 0;
		}
		auto request = m_Upload.Request.lock();
		if (!request) { m_Upload = {}; return; }
		auto& image = m_Upload.Image;
		request->SourceWidth = m_Upload.SourceWidth;
		request->SourceHeight = m_Upload.SourceHeight;
		if (!image || !image->Pixels || image->Width <= 0 || image->Height <= 0) {
			request->State = TexturePreview::Status::Failed;
			m_Upload = {};
			return;
		}
		if (!request->Texture) {
			request->Texture = std::make_unique<Texture2D>();
			if (!request->Texture->CreateForUpload(image->Width, image->Height, request->Sampling)) {
				request->State = TexturePreview::Status::Failed;
				request->Texture.reset();
				m_Upload = {};
				return;
			}
		}
		constexpr size_t kUploadBytesPerFrame = 4 * 1024 * 1024;
		const size_t rowBytes = static_cast<size_t>(image->Width) * 4u;
		const int rows = std::min(image->Height - m_UploadedRows,
			static_cast<int>(std::max(size_t{1}, kUploadBytesPerFrame / rowBytes)));
		if (!request->Texture->UploadRows(m_UploadedRows, rows,
			image->Pixels + rowBytes * m_UploadedRows, rowBytes * rows)) {
			request->State = TexturePreview::Status::Failed;
			request->Texture.reset();
			m_Upload = {};
			return;
		}
		m_UploadedRows += rows;
		if (m_UploadedRows == image->Height) {
			request->State = TexturePreview::Status::Ready;
			if (request->KeepPixels) request->Pixels = std::move(image);
			m_Upload = {};
		}
	}

	void AsyncTexturePreviews::Shutdown() {
		m_Retired.clear();
		m_Decode.Shutdown();
		m_Upload = {};
		m_UploadedRows = 0;
	}
}
