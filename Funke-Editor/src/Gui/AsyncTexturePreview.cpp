#include <pch.hpp>
#include "Gui/AsyncTexturePreview.hpp"
#include "Graphics/ImageProcessing.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <numeric>

namespace Funke {
	namespace {
		std::unique_ptr<ImageData> DecodePreview(const PreviewDecodeQueue::Decoder& decoder,
			const std::string& path, Filter filter, int limit, int& width, int& height) {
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
