#pragma once
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Graphics/Filter.hpp"
#include "Graphics/ImageData.hpp"
#include "Graphics/Wrap.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

namespace Funke {
	// Main-thread uploads only; finish the scope before encoding draws that sample its textures.
	class FUNKE_API TextureUploadBatch {
	public:
		TextureUploadBatch();
		~TextureUploadBatch();
		TextureUploadBatch(const TextureUploadBatch&) = delete;
		TextureUploadBatch& operator=(const TextureUploadBatch&) = delete;
	};

	class FUNKE_API Texture2D {
	public:
		Texture2D() = default;
		Texture2D(const char* path,
			Filter filter = Filter::Point,
			Wrap wrapU = Wrap::Clamp,
			Wrap wrapV = Wrap::Clamp,
			bool generateMipmaps = true,
			bool srgb = false,
			bool flipVertical = true);

		~Texture2D();

		Texture2D(const Texture2D&) = delete;
		Texture2D& operator=(const Texture2D&) = delete;
		Texture2D(Texture2D&&) noexcept;
		Texture2D& operator=(Texture2D&&) noexcept;

		void Destroy();

		// generateMipmaps builds the full chain on the GPU (alpha-weighted 2x2 box downsample).
		// Point-filtered samplers still read only level 0 so pixel art stays crisp.
		bool Load(const char* path,
			bool generateMipmaps = true,
			bool srgb = false,
			bool flipVertical = true);

		// Main thread only; flipVertical describes the already-decoded pixel orientation.
		bool LoadFromImage(const ImageData& image, const std::string& sourcePath,
			bool generateMipmaps = true, bool srgb = false, bool flipVertical = false);

		// floor(log2(max(w,h))) + 1; 0 for an empty extent.
		static constexpr uint32_t ComputeMipLevelCount(uint32_t width, uint32_t height) noexcept {
			uint32_t largest = width > height ? width : height;
			uint32_t levels = 0;
			while (largest > 0) {
				++levels;
				largest >>= 1;
			}
			return levels;
		}

		// Create a GPU texture from raw RGBA8 bytes (w*h*4). Used by the
		// runtime/procedural texture path (script-created textures). The
		// texture is created with CopyDst usage so UploadPixels can re-upload
		// after the CPU-side buffer changes.
		bool CreateFromPixels(int width, int height, const uint8_t* rgba,
			Filter filter = Filter::Point, Wrap wrapU = Wrap::Clamp, Wrap wrapV = Wrap::Clamp);

		// allowReuse: the texture may start with old pixels, for callers that write all of them before anything draws it.
		// Main thread only; publish the view only after all rows have been uploaded.
		bool CreateForUpload(int width, int height, Filter filter = Filter::Point,
			Wrap wrapU = Wrap::Clamp, Wrap wrapV = Wrap::Clamp, bool generateMipmaps = false,
			bool allowReuse = false);
		// Call after the final row; mip generation remains one measured driver operation.
		bool FinishUpload();
		bool IsUploadComplete() const { return IsValid() && m_UploadedRows == m_Height && !m_UploadNeedsFinish; }
		bool UploadRows(int firstRow, int rowCount, const uint8_t* rgba, size_t byteCount);

		// Re-upload the full image to the existing GPU texture. byteCount must
		// equal width*height*4. No-op (returns false) if the texture wasn't
		// created with CreateFromPixels / a CopyDst-capable path. Regenerates
		// the mip chain when the texture has one.
		bool UploadPixels(const uint8_t* rgba, size_t byteCount);

		void Submit(uint8_t unit) const;

		void SetFilter(Filter filter);
		void SetWrapU(Wrap u);
		void SetWrapV(Wrap v);
		void SetSampler(Filter filter, Wrap u = Wrap::Clamp, Wrap v = Wrap::Clamp);

		Filter GetFilter() const { return m_Filter; }
		Wrap GetWrapU() const { return m_WrapU; }
		Wrap GetWrapV() const { return m_WrapV; }

		// Texture quality and anisotropy of the scene samplers (TextureLookup::SceneSampler) of every texture, now and
		// later; UI keeps each texture's own sampler. True when the values changed.
		static bool SetSceneSampling(TextureQualityLevel quality, AnisotropicFilteringLevel anisotropy);
		static TextureQualityLevel GetSceneTextureQuality();
		static AnisotropicFilteringLevel GetSceneAnisotropy();

		bool IsValid() const { return m_Tex != 0; }

		std::unique_ptr<ImageData> GetImageData() const;

		// Worker-safe; does not access GPU state or change stb's global decode settings.
		// The fixed policy keeps both stb's allocation and the owned RGBA copy bounded;
		// maxPixels may impose a smaller caller-specific limit but cannot relax it.
		static constexpr size_t k_MaxDecodedDimension = 8192u;
		static constexpr size_t k_MaxDecodedPixels = 4096u * 4096u;
		static constexpr size_t k_MaxDecodedBytes = 64u * 1024u * 1024u;
		static constexpr bool IsDecodeSizeAllowed(int width, int height,
			size_t maxPixels = k_MaxDecodedPixels) noexcept {
			if (width <= 0 || height <= 0) return false;
			const size_t w = static_cast<size_t>(width);
			const size_t h = static_cast<size_t>(height);
			if (w > k_MaxDecodedDimension || h > k_MaxDecodedDimension
				|| w > k_MaxDecodedPixels / h) return false;
			const size_t pixelCount = w * h;
			if ((maxPixels != 0 && pixelCount > maxPixels)
				|| pixelCount > k_MaxDecodedBytes / 4u) return false;
			return true;
		}
		static std::unique_ptr<ImageData> DecodeFileToCpu(const char* path,
			bool flipVertical = false, size_t maxPixels = k_MaxDecodedPixels);
		// Drops the cached mip-generation pipelines (and their device ref); called from RenderApi::Shutdown.
		static void ReleaseMipGenResources();
		// Once per presented frame: lets go of freed textures that nothing took over.
		static void TrimReusable();
		// GPU texture slots alive in this module, including private uploads not yet published (leak checks).
		static size_t GetLiveTextureCount();
		// Returns the raw WGPUTextureView pointer cast to uint64_t — ImGui reinterpret-casts ImTextureID directly to WGPUTextureView, so this must not be a pool index.
		uint64_t GetHandle() const { return m_Tex; }
		Vec2 Size() const { return Vec2{ float(m_Width), float(m_Height) }; }
		float GetWidth() const { return m_Width; }
		float GetHeight() const { return m_Height; }

		float AspectRatio() const { return m_Height != 0 ? float(m_Width) / float(m_Height) : 0.0f; }

		bool IsFlippedY() const { return m_FlippedY; }

	private:
		friend class TextureManager;
		uint64_t m_Tex = 0;
		int m_UploadedRows = 0;
		bool m_UploadNeedsFinish = false;
		int m_Width = 0, m_Height = 0, m_Channels = 0;

		Filter m_Filter = Filter::Point;
		Wrap   m_WrapU = Wrap::Clamp;
		Wrap   m_WrapV = Wrap::Clamp;
		bool   m_HasMips = true;
		bool   m_FlippedY = false;
		std::string m_SourcePath;
		void ApplySamplerParams() const;
	};

} // namespace Funke
