#include "pch.hpp"
#include "Profiling/Profiler.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/SceneTextureBatch.hpp"

#include "Core/Log.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/ImageData.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/PngDecoder.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/TextureSampling.hpp"
#include "Serialization/File.hpp"

#include <chrono>
#include <webgpu/webgpu_cpp.h>

#define STB_IMAGE_IMPLEMENTATION
#if defined(FNK_DEBUG)
// Debug builds compile stb_image at -O0; some compilers do not fold the
// SSE2 shift immediates early enough for the intrinsic wrappers.
#define STBI_NO_SIMD
#endif
#include <stb_image.h>

#include <cstring>
#include <limits>
#include <unordered_map>
#include <atomic>
#include <utility>
#include <vector>

// Texture2D WebGPU impl. m_Tex stores the raw WGPUTextureView pointer as uint64_t — this lets imgui_impl_wgpu receive a real Dawn handle directly from GetHandle() rather than a pool index it would crash dereferencing.

namespace Funke {

	thread_local SceneTextureBatch* SceneTextureBatch::Current = nullptr;

	struct SceneTextureBatch::Storage {
		struct Page {
			wgpu::Texture Texture;
			uint32_t Seen = 0;
			uint32_t Next = 0;
		};
		wgpu::Device Device;
		std::unordered_map<uint32_t, Page> Pages;

		wgpu::Texture Allocate(const wgpu::Device& device, wgpu::TextureDescriptor desc, uint32_t& layer) {
			if (Device.Get() != device.Get()) {
				Pages.clear();
				Device = device;
			}
			const uint32_t key = desc.size.width << 16 | desc.size.height;
			if (Pages.size() >= 16 && !Pages.contains(key)) return device.CreateTexture(&desc);
			auto& page = Pages[key];
			// Leave rare sizes alone. Eight RGBA8 layers at 32 x 32 with full
			// mip chains fit within 43 KiB of pixel data, even for a partial page.
			if (++page.Seen <= 3) return device.CreateTexture(&desc);
			constexpr uint32_t layers = 8;
			if (!page.Texture) {
				desc.size.depthOrArrayLayers = layers;
				page.Texture = device.CreateTexture(&desc);
				if (!page.Texture) return nullptr;
				page.Next = 0;
			}
			layer = page.Next++;
			if (page.Next == layers) return std::move(page.Texture);
			return page.Texture;
		}
	};

	SceneTextureBatch::SceneTextureBatch() : m_Previous(Current) { Current = this; }
	SceneTextureBatch::~SceneTextureBatch() { Current = m_Previous; }

	namespace {
		// ── Pool ────────────────────────────────────────────────────────────
		struct GpuTexture {
			wgpu::Texture     Texture;
			wgpu::TextureView View;
			wgpu::Sampler     Sampler;
			wgpu::Sampler     SceneSampler;
			uint32_t          Width  = 0;
			uint32_t          Height = 0;
			uint32_t          MipLevelCount = 1;
			uint32_t          ArrayLayer = 0;
			Filter            CachedFilter = Filter::Point;
			Wrap              CachedWrapU  = Wrap::Clamp;
			Wrap              CachedWrapV  = Wrap::Clamp;
			bool              Reusable = false;
		};
		std::unordered_map<uint64_t, GpuTexture> g_Textures;
		std::atomic<uint64_t> g_TextureRevision{ 1 };

		uint64_t RegisterTexture(GpuTexture&& tex) {
			const uint64_t key = reinterpret_cast<uint64_t>(tex.View.Get());
			if (key == 0) return 0;  // shouldn't happen; defensive
			g_Textures.emplace(key, std::move(tex));
			WebGPUBackend::BumpTextureRevision();
			return key;
		}

		// Creating a texture makes the D3D12 driver wait for the GPU's memory manager, 0.4 ms and more whatever the size.
		// Textures of runtime pixels often come and go at the same size, so a freed one is kept for a moment.
		struct ReusableTexture {
			wgpu::Texture Texture;
			WGPUDevice Device = nullptr;
			uint32_t Width = 0, Height = 0;
			uint64_t Serial = 0;
			std::chrono::steady_clock::time_point Freed;
		};
		std::vector<ReusableTexture> g_Reusable;
		size_t g_ReusableBytes = 0;
		constexpr size_t k_MaxReusableBytes = 48u << 20;
		// Commands recorded before the texture was freed must be submitted before new pixels go into it.
		constexpr uint64_t k_ReuseAfterSubmits = 2;

		void KeepForReuse(GpuTexture&& tex) {
			const size_t bytes = size_t(tex.Width) * tex.Height * 4;
			if (!WebGPUBackend::IsInitialized() || WebGPUBackend::IsDeviceLost() || bytes > k_MaxReusableBytes / 2) return;
			while (!g_Reusable.empty() && (g_ReusableBytes + bytes > k_MaxReusableBytes || g_Reusable.size() >= 256)) {
				g_ReusableBytes -= size_t(g_Reusable.front().Width) * g_Reusable.front().Height * 4;
				g_Reusable.erase(g_Reusable.begin());
			}
			g_Reusable.push_back({ std::move(tex.Texture), WebGPUBackend::GetDevice().Get(), tex.Width, tex.Height,
				WebGPUBackend::GetFrameSubmitSerial(), std::chrono::steady_clock::now() });
			g_ReusableBytes += bytes;
		}

		wgpu::Texture TakeReusable(uint32_t width, uint32_t height) {
			const uint64_t serial = WebGPUBackend::GetFrameSubmitSerial();
			for (auto it = g_Reusable.begin(); it != g_Reusable.end(); ++it) {
				if (it->Width != width || it->Height != height || serial < it->Serial + k_ReuseAfterSubmits
					|| it->Device != WebGPUBackend::GetDevice().Get()) continue;
				wgpu::Texture texture = std::move(it->Texture);
				g_ReusableBytes -= size_t(width) * height * 4;
				g_Reusable.erase(it);
				return texture;
			}
			return nullptr;
		}

		void FreeTextureSlot(uint64_t id) {
			if (id == 0) return;
			if (const auto it = g_Textures.find(id); it != g_Textures.end()) {
				if (it->second.Reusable) KeepForReuse(std::move(it->second));
				g_Textures.erase(it);
			}
			WebGPUBackend::BumpTextureRevision();
		}

		GpuTexture* TryLookup(uint64_t id) {
			if (id == 0) return nullptr;
			auto it = g_Textures.find(id);
			return (it == g_Textures.end()) ? nullptr : &it->second;
		}

		// ── Mip generation ──────────────────────────────────────────────────
		// Alpha-weighted 2x2 box filter: transparent texels don't darken the
		// colour of their opaque neighbours in lower levels (straight alpha).
		constexpr const char* k_MipDownsampleWGSL = R"WGSL(
@group(0) @binding(0) var t_src: texture_2d<f32>;

@vertex
fn vs_main(@builtin(vertex_index) idx: u32) -> @builtin(position) vec4<f32> {
	var pos = array<vec2<f32>, 3>(
		vec2<f32>(-1.0, -1.0),
		vec2<f32>( 3.0, -1.0),
		vec2<f32>(-1.0,  3.0),
	);
	return vec4<f32>(pos[idx], 0.0, 1.0);
}

@fragment
fn fs_main(@builtin(position) frag: vec4<f32>) -> @location(0) vec4<f32> {
	let maxCoord = vec2<i32>(textureDimensions(t_src, 0)) - vec2<i32>(1, 1);
	let base = vec2<i32>(floor(frag.xy)) * 2;
	var weighted = vec3<f32>(0.0);
	var plain = vec3<f32>(0.0);
	var alpha = 0.0;
	for (var y = 0; y < 2; y++) {
		for (var x = 0; x < 2; x++) {
			let c = textureLoad(t_src, min(base + vec2<i32>(x, y), maxCoord), 0);
			weighted += c.rgb * c.a;
			plain += c.rgb;
			alpha += c.a;
		}
	}
	if (alpha <= 0.0) {
		return vec4<f32>(plain * 0.25, 0.0);
	}
	return vec4<f32>(weighted / alpha, alpha * 0.25);
}
)WGSL";

		struct MipGenCache {
			wgpu::Device       Device;
			wgpu::ShaderModule Module;
			std::unordered_map<wgpu::TextureFormat, wgpu::RenderPipeline> Pipelines;
		};
		MipGenCache g_MipGen;
		uint32_t g_UploadBatchDepth = 0;
		wgpu::CommandEncoder g_MipUploadEncoder;

		bool IsMipRenderableFormat(wgpu::TextureFormat format) noexcept {
			switch (format) {
				case wgpu::TextureFormat::R8Unorm:
				case wgpu::TextureFormat::RG8Unorm:
				case wgpu::TextureFormat::RGBA8Unorm:
				case wgpu::TextureFormat::RGBA8UnormSrgb:
				case wgpu::TextureFormat::BGRA8Unorm:
				case wgpu::TextureFormat::BGRA8UnormSrgb:
				case wgpu::TextureFormat::RGBA16Float:
					return true;
				default:
					return false;
			}
		}

		// Null when the format can't be a render target or pipeline creation failed (cached either way).
		wgpu::RenderPipeline GetMipPipeline(wgpu::TextureFormat format) {
			if (!IsMipRenderableFormat(format)) return nullptr;
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!device) return nullptr;

			if (g_MipGen.Device.Get() != device.Get()) {
				g_MipGen = MipGenCache{};
				g_MipGen.Device = device;
			}

			if (auto it = g_MipGen.Pipelines.find(format); it != g_MipGen.Pipelines.end()) {
				return it->second;
			}

			if (!g_MipGen.Module) {
				wgpu::ShaderSourceWGSL src{};
				src.code = k_MipDownsampleWGSL;
				wgpu::ShaderModuleDescriptor moduleDesc{};
				moduleDesc.nextInChain = &src;
				moduleDesc.label = "texture2d-mipgen";
				g_MipGen.Module = device.CreateShaderModule(&moduleDesc);
				if (!g_MipGen.Module) {
					FNK_CORE_ERROR_TAG("Texture2D", "Mip downsample shader module creation failed");
					g_MipGen.Pipelines.emplace(format, nullptr);
					return nullptr;
				}
			}

			wgpu::VertexState vertexState{};
			vertexState.module     = g_MipGen.Module;
			vertexState.entryPoint = "vs_main";

			wgpu::ColorTargetState colorTarget{};
			colorTarget.format    = format;
			colorTarget.writeMask = wgpu::ColorWriteMask::All;

			wgpu::FragmentState fragmentState{};
			fragmentState.module      = g_MipGen.Module;
			fragmentState.entryPoint  = "fs_main";
			fragmentState.targetCount = 1;
			fragmentState.targets     = &colorTarget;

			wgpu::RenderPipelineDescriptor pipelineDesc{};
			pipelineDesc.label                  = "texture2d-mipgen-pipeline";
			pipelineDesc.layout                 = nullptr;  // auto layout; bind group built from GetBindGroupLayout(0)
			pipelineDesc.vertex                 = vertexState;
			pipelineDesc.fragment               = &fragmentState;
			pipelineDesc.primitive.topology     = wgpu::PrimitiveTopology::TriangleList;
			pipelineDesc.primitive.cullMode     = wgpu::CullMode::None;
			pipelineDesc.multisample.count      = 1;
			pipelineDesc.multisample.mask       = 0xFFFFFFFFu;

			wgpu::RenderPipeline pipeline = device.CreateRenderPipeline(&pipelineDesc);
			if (!pipeline) {
				FNK_CORE_ERROR_TAG("Texture2D",
					"Mip downsample pipeline creation failed for format={}", static_cast<int>(format));
			}
			g_MipGen.Pipelines.emplace(format, pipeline);
			return pipeline;
		}

		// Queue ordering places mip generation after the uploads to level zero.
		bool GenerateMipChain(const wgpu::Texture& texture, wgpu::TextureFormat format, uint32_t mipLevelCount, uint32_t layer) {
			if (!texture || mipLevelCount <= 1 || RenderApi::IsHeadless()) return true;
			wgpu::RenderPipeline pipeline = GetMipPipeline(format);
			if (!pipeline) return false;

			wgpu::Device device = WebGPUBackend::GetDevice();
			wgpu::Queue  queue  = WebGPUBackend::GetQueue();
			if (!device || !queue) return false;

			wgpu::BindGroupLayout layout = pipeline.GetBindGroupLayout(0);

			wgpu::CommandEncoderDescriptor encoderDesc{};
			encoderDesc.label = "texture2d-mipgen";
			wgpu::CommandEncoder encoder;
			if (g_UploadBatchDepth != 0) {
				if (!g_MipUploadEncoder) g_MipUploadEncoder = device.CreateCommandEncoder(&encoderDesc);
				encoder = g_MipUploadEncoder;
			}
			else encoder = device.CreateCommandEncoder(&encoderDesc);
			if (!encoder) return false;

			wgpu::TextureViewDescriptor levelDesc{};
			levelDesc.format          = format;
			levelDesc.dimension       = wgpu::TextureViewDimension::e2D;
			levelDesc.mipLevelCount   = 1;
			levelDesc.baseArrayLayer  = layer;
			levelDesc.arrayLayerCount = 1;
			levelDesc.aspect          = wgpu::TextureAspect::All;

			for (uint32_t level = 1; level < mipLevelCount; ++level) {
				levelDesc.baseMipLevel = level - 1;
				wgpu::TextureView srcView = texture.CreateView(&levelDesc);
				levelDesc.baseMipLevel = level;
				wgpu::TextureView dstView = texture.CreateView(&levelDesc);

				wgpu::BindGroupEntry entry{};
				entry.binding     = 0;
				entry.textureView = srcView;

				wgpu::BindGroupDescriptor bgDesc{};
				bgDesc.label      = "texture2d-mipgen-bg";
				bgDesc.layout     = layout;
				bgDesc.entryCount = 1;
				bgDesc.entries    = &entry;
				wgpu::BindGroup bindGroup = device.CreateBindGroup(&bgDesc);

				wgpu::RenderPassColorAttachment colorAtt{};
				colorAtt.view       = dstView;
				colorAtt.loadOp     = wgpu::LoadOp::Clear;
				colorAtt.storeOp    = wgpu::StoreOp::Store;
				colorAtt.clearValue = wgpu::Color{ 0.0, 0.0, 0.0, 0.0 };
				colorAtt.depthSlice = wgpu::kDepthSliceUndefined;

				wgpu::RenderPassDescriptor passDesc{};
				passDesc.label                = "texture2d-mipgen-pass";
				passDesc.colorAttachmentCount = 1;
				passDesc.colorAttachments     = &colorAtt;

				wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
				pass.SetPipeline(pipeline);
				pass.SetBindGroup(0, bindGroup);
				pass.Draw(3, 1, 0, 0);
				pass.End();
			}

			if (g_UploadBatchDepth == 0) {
				wgpu::CommandBuffer commands = encoder.Finish();
				queue.Submit(1, &commands);
			}
			return true;
		}

		// ── Enum mapping ────────────────────────────────────────────────────
		using WB = ::Funke::WebGPUBackend::FilterMode;
		using WW = ::Funke::WebGPUBackend::WrapMode;

		WB ToBackendFilter(Filter f) noexcept {
			switch (f) {
				case Filter::Point:       return WB::Point;
				case Filter::Bilinear:    return WB::Bilinear;
				case Filter::Trilinear:   return WB::Trilinear;
				case Filter::Anisotropic: return WB::Anisotropic;
				case Filter::Default:     return WB::Point;  // sentinel; normally resolved before sampler creation — safety net (no-meta default is Point)
			}
			return WB::Point;
		}
		WW ToBackendWrap(Wrap w) noexcept {
			switch (w) {
				case Wrap::Repeat: return WW::Repeat;
				case Wrap::Clamp:  return WW::Clamp;
				case Wrap::Mirror: return WW::Mirror;
				case Wrap::Border: return WW::Border;
			}
			return WW::Clamp;
		}

		wgpu::Sampler MakeSamplerFor(Filter f, Wrap u, Wrap v) {
			return WebGPUBackend::CreateSampler(
				ToBackendFilter(f), ToBackendWrap(u), ToBackendWrap(v));
		}

		TextureQualityLevel g_SceneTextureQuality = GraphicsSettings{}.TextureQuality;
		AnisotropicFilteringLevel g_SceneAnisotropy = GraphicsSettings{}.AnisotropicFiltering;

		// Shares the texture's own sampler when the settings leave it alone.
		void AssignSceneSampler(GpuTexture& slot) {
			const TextureSamplingQuality scene = ResolveTextureSampling(slot.CachedFilter, g_SceneTextureQuality, g_SceneAnisotropy);
			const uint16_t ownAnisotropy = slot.CachedFilter == Filter::Anisotropic ? 16 : 1;
			slot.SceneSampler = scene.LodMinClamp == 0.0f && scene.MaxAnisotropy == ownAnisotropy
				? slot.Sampler
				: WebGPUBackend::CreateSampler(ToBackendFilter(slot.CachedFilter), ToBackendWrap(slot.CachedWrapU),
					ToBackendWrap(slot.CachedWrapV), scene.LodMinClamp, scene.MaxAnisotropy);
		}

		void AssignSamplers(GpuTexture& slot) {
			slot.Sampler = MakeSamplerFor(slot.CachedFilter, slot.CachedWrapU, slot.CachedWrapV);
			AssignSceneSampler(slot);
			WebGPUBackend::BumpTextureRevision();
		}
	}


	namespace WebGPUBackend {

		uint64_t GetTextureRevision() { return g_TextureRevision.load(std::memory_order_relaxed); }
		void BumpTextureRevision() { g_TextureRevision.fetch_add(1, std::memory_order_relaxed); }

		TextureLookup LookupTexture2D(uint64_t backendId) {
			GpuTexture* slot = TryLookup(backendId);
			if (!slot) return TextureLookup{};
			TextureLookup out;
			out.View   = slot->View;
			out.Sampler= slot->Sampler;
			out.SceneSampler = slot->SceneSampler;
			out.Width  = slot->Width;
			out.Height = slot->Height;
			out.Valid  = true;
			return out;
		}

		wgpu::Texture LookupTexture2DTexture(uint64_t backendId) {
			GpuTexture* slot = TryLookup(backendId);
			return slot ? slot->Texture : wgpu::Texture{};
		}

		wgpu::Sampler CreateSampler(FilterMode filter, WrapMode wrapU, WrapMode wrapV) {
			return CreateSampler(filter, wrapU, wrapV, 0.0f, filter == FilterMode::Anisotropic ? 16 : 1);
		}

		wgpu::Sampler CreateSampler(FilterMode filter, WrapMode wrapU, WrapMode wrapV, float lodMinClamp, uint16_t maxAnisotropy) {
			wgpu::Device device = GetDevice();
			if (!device) return nullptr;

			auto toAddress = [](WrapMode w) {
				switch (w) {
					case WrapMode::Repeat: return wgpu::AddressMode::Repeat;
					case WrapMode::Clamp:  return wgpu::AddressMode::ClampToEdge;
					case WrapMode::Mirror: return wgpu::AddressMode::MirrorRepeat;
					case WrapMode::Border: return wgpu::AddressMode::ClampToEdge;  // WebGPU has no border-color mode
				}
				return wgpu::AddressMode::ClampToEdge;
			};

			wgpu::SamplerDescriptor desc{};
			desc.addressModeU = toAddress(wrapU);
			desc.addressModeV = toAddress(wrapV);
			desc.addressModeW = wgpu::AddressMode::ClampToEdge;

			switch (filter) {
				case FilterMode::Point:
					desc.magFilter    = wgpu::FilterMode::Nearest;
					desc.minFilter    = wgpu::FilterMode::Nearest;
					desc.mipmapFilter = wgpu::MipmapFilterMode::Nearest;
					desc.lodMaxClamp  = 0.0f;  // base level only: minified pixel art stays crisp
					desc.maxAnisotropy = 1;
					break;
				case FilterMode::Bilinear:
					desc.magFilter    = wgpu::FilterMode::Linear;
					desc.minFilter    = wgpu::FilterMode::Linear;
					desc.mipmapFilter = wgpu::MipmapFilterMode::Nearest;
					desc.lodMinClamp  = lodMinClamp;
					desc.maxAnisotropy = 1;
					break;
				case FilterMode::Trilinear:
				case FilterMode::Anisotropic:
					// maxAnisotropy > 1 requires linear filtering on all axes per the spec.
					desc.magFilter    = wgpu::FilterMode::Linear;
					desc.minFilter    = wgpu::FilterMode::Linear;
					desc.mipmapFilter = wgpu::MipmapFilterMode::Linear;
					desc.lodMinClamp  = lodMinClamp;
					desc.maxAnisotropy = std::max<uint16_t>(maxAnisotropy, 1);
					break;
			}

			return device.CreateSampler(&desc);
		}

	}  // namespace WebGPUBackend

	// ── Texture2D ───────────────────────────────────────────────────────────

	TextureUploadBatch::TextureUploadBatch() {
		++g_UploadBatchDepth;
	}

	TextureUploadBatch::~TextureUploadBatch() {
		if (g_UploadBatchDepth == 0 || --g_UploadBatchDepth != 0 || !g_MipUploadEncoder) return;
		wgpu::CommandBuffer commands = g_MipUploadEncoder.Finish();
		g_MipUploadEncoder = nullptr;
		if (const wgpu::Queue queue = WebGPUBackend::GetQueue()) queue.Submit(1, &commands);
	}

	size_t Texture2D::GetLiveTextureCount() {
		return g_Textures.size();
	}

	void Texture2D::ReleaseMipGenResources() {
		g_MipUploadEncoder = nullptr;
		g_UploadBatchDepth = 0;
		g_MipGen = MipGenCache{};
		g_Reusable.clear();
		g_ReusableBytes = 0;
	}

	void Texture2D::TrimReusable() {
		if (g_Reusable.empty()) return;
		const auto now = std::chrono::steady_clock::now();
		std::erase_if(g_Reusable, [&](const ReusableTexture& entry) {
			if (now - entry.Freed < std::chrono::seconds(1)) return false;
			g_ReusableBytes -= size_t(entry.Width) * entry.Height * 4;
			return true;
		});
	}

	Texture2D::Texture2D(const char* path,
		Filter filter, Wrap wrapU, Wrap wrapV,
		bool generateMipmaps, bool srgb, bool flipVertical)
		: m_Filter(filter), m_WrapU(wrapU), m_WrapV(wrapV), m_HasMips(generateMipmaps)
	{
		if (path != nullptr) {
			Load(path, generateMipmaps, srgb, flipVertical);
		}
	}

	Texture2D::~Texture2D() {
		Destroy();
	}

	Texture2D::Texture2D(Texture2D&& other) noexcept
		: m_Tex(other.m_Tex)
		, m_UploadedRows(other.m_UploadedRows)
		, m_UploadNeedsFinish(other.m_UploadNeedsFinish)
		, m_Width(other.m_Width)
		, m_Height(other.m_Height)
		, m_Channels(other.m_Channels)
		, m_Filter(other.m_Filter)
		, m_WrapU(other.m_WrapU)
		, m_WrapV(other.m_WrapV)
		, m_HasMips(other.m_HasMips)
		, m_FlippedY(other.m_FlippedY)
		, m_SourcePath(std::move(other.m_SourcePath))
	{
		other.m_Tex = 0;
		other.m_Width = 0;
		other.m_Height = 0;
		other.m_Channels = 0;
		other.m_SourcePath.clear();
	}

	Texture2D& Texture2D::operator=(Texture2D&& other) noexcept {
		if (this == &other) return *this;
		Destroy();
		m_Tex      = other.m_Tex;
		m_UploadedRows = other.m_UploadedRows;
		m_UploadNeedsFinish = other.m_UploadNeedsFinish;
		m_Width    = other.m_Width;
		m_Height   = other.m_Height;
		m_Channels = other.m_Channels;
		m_Filter   = other.m_Filter;
		m_WrapU    = other.m_WrapU;
		m_WrapV    = other.m_WrapV;
		m_HasMips  = other.m_HasMips;
		m_FlippedY = other.m_FlippedY;
		m_SourcePath = std::move(other.m_SourcePath);
		other.m_Tex = 0;
		other.m_Width = 0;
		other.m_Height = 0;
		other.m_Channels = 0;
		other.m_SourcePath.clear();
		return *this;
	}

	void Texture2D::Destroy() {
		m_UploadedRows = 0;
		m_UploadNeedsFinish = false;
		if (m_Tex != 0) {
			FreeTextureSlot(m_Tex);
			m_Tex = 0;
		}
		m_Width = 0;
		m_Height = 0;
		m_Channels = 0;
		m_SourcePath.clear();
	}

	bool Texture2D::Load(const char* path, bool generateMipmaps, bool srgb, bool flipVertical) {
		Destroy();
		m_FlippedY = flipVertical;
		if (path == nullptr || *path == '\0') return false;

		if (!WebGPUBackend::IsInitialized()) {
			FNK_CORE_WARN_TAG("Texture2D",
				"Load called before WebGPU backend initialized: {}", path);
			return false;
		}

		auto image = DecodeFileToCpu(path, flipVertical);
		if (!image) {
			FNK_CORE_WARN_TAG("Texture2D", "Failed to load texture: {}", path);
			return false;
		}
		return LoadFromImage(*image, path, generateMipmaps, srgb, flipVertical);
	}

	bool Texture2D::LoadFromImage(const ImageData& image, const std::string& sourcePath,
		bool generateMipmaps, bool srgb, bool flipVertical)
	{
		Destroy();
		m_FlippedY = flipVertical;
		(void)srgb;
		const int w = image.Width;
		const int h = image.Height;
		if (w <= 0 || h <= 0 || !image.Pixels) return false;
		if (static_cast<size_t>(w) > std::numeric_limits<size_t>::max() / 4u / static_cast<size_t>(h)) return false;
		const size_t byteCount = static_cast<size_t>(w) * static_cast<size_t>(h) * 4u;
		if (!image.OwnedPixels.empty() && image.OwnedPixels.size() < byteCount) return false;
		if (!WebGPUBackend::IsInitialized()) return false;

		// Over the device limit Dawn hands back an error texture, and every pass sampling it drops the frame.
		const uint32_t maxDimension = WebGPUBackend::GetMaxTextureDimension2D();
		if (static_cast<uint32_t>(w) > maxDimension || static_cast<uint32_t>(h) > maxDimension) {
			FNK_CORE_ERROR_TAG("Texture2D", "Texture {}x{} exceeds the GPU limit of {}px per side: {}",
				w, h, maxDimension, sourcePath);
			return false;
		}

		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::Queue  queue  = WebGPUBackend::GetQueue();

		constexpr wgpu::TextureFormat format = wgpu::TextureFormat::RGBA8Unorm;
		uint32_t mipLevelCount = 1;
		if (generateMipmaps && GetMipPipeline(format)) {
			mipLevelCount = ComputeMipLevelCount(static_cast<uint32_t>(w), static_cast<uint32_t>(h));
		}

		wgpu::TextureDescriptor texDesc{};
		texDesc.dimension       = wgpu::TextureDimension::e2D;
		texDesc.size            = { static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1 };
		texDesc.format          = format;
		texDesc.usage           = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
		if (mipLevelCount > 1) {
			texDesc.usage |= wgpu::TextureUsage::RenderAttachment;
		}
		texDesc.mipLevelCount   = mipLevelCount;
		texDesc.sampleCount     = 1;
		texDesc.viewFormatCount = 0;

		uint32_t layer = 0;
		wgpu::Texture texture;
		// D3D12 allocation dominates tiny scene textures. Each layer has its own
		// 2D view and mip chain. Runtime textures and larger images stay separate.
		auto* batch = SceneTextureBatch::Current;
		if (batch && w <= 32 && h <= 32 && mipLevelCount > 1 && RenderApi::GetGraphicsApi() == GraphicsApi::Direct3D12) {
			if (!batch->m_Storage) batch->m_Storage = std::make_unique<SceneTextureBatch::Storage>();
			texture = batch->m_Storage->Allocate(device, texDesc, layer);
		}
		else texture = device.CreateTexture(&texDesc);
		if (!texture) {
			FNK_CORE_WARN_TAG("Texture2D", "wgpu::Device::CreateTexture failed: {}", sourcePath);
			return false;
		}

		wgpu::TexelCopyTextureInfo dst{};
		dst.texture  = texture;
		dst.mipLevel = 0;
		dst.origin   = { 0, 0, layer };
		dst.aspect   = wgpu::TextureAspect::All;

		wgpu::TexelCopyBufferLayout layout{};
		layout.offset        = 0;
		layout.bytesPerRow   = static_cast<uint32_t>(w) * 4u;
		layout.rowsPerImage  = static_cast<uint32_t>(h);

		wgpu::Extent3D writeSize{ static_cast<uint32_t>(w), static_cast<uint32_t>(h), 1 };

		WebGPUBackend::WriteTexture(dst, image.Pixels, byteCount, layout, writeSize);
		FUNKE_PROFILE_VALUE("GPU.TextureUploadBytes", float(byteCount));

		if (!GenerateMipChain(texture, format, mipLevelCount, layer)) {
			FNK_CORE_WARN_TAG("Texture2D", "Mip generation failed, sampling level 0 only: {}", sourcePath);
			mipLevelCount = 1;  // the view below hides the never-written levels
		}

		wgpu::TextureViewDescriptor viewDesc{};
		viewDesc.format          = format;
		viewDesc.dimension       = wgpu::TextureViewDimension::e2D;
		viewDesc.mipLevelCount   = mipLevelCount;
		viewDesc.baseArrayLayer  = layer;
		viewDesc.arrayLayerCount = 1;
		viewDesc.aspect          = wgpu::TextureAspect::All;
		wgpu::TextureView view = texture.CreateView(&viewDesc);

		GpuTexture slot;
		slot.Texture      = std::move(texture);
		slot.View         = std::move(view);
		slot.Width        = static_cast<uint32_t>(w);
		slot.Height       = static_cast<uint32_t>(h);
		slot.MipLevelCount = mipLevelCount;
		slot.ArrayLayer = layer;
		slot.CachedFilter = m_Filter;
		slot.CachedWrapU  = m_WrapU;
		slot.CachedWrapV  = m_WrapV;
		AssignSamplers(slot);

		m_Tex      = RegisterTexture(std::move(slot));
		m_Width    = w;
		m_Height   = h;
		m_Channels = 4;
		m_HasMips  = mipLevelCount > 1;
		m_SourcePath = sourcePath;
		return m_Tex != 0;
	}

	bool Texture2D::CreateFromPixels(int width, int height, const uint8_t* rgba,
		Filter filter, Wrap wrapU, Wrap wrapV)
	{
		if (!rgba) { Destroy(); return false; }
		// All pixels are written below, so a used texture is as good as a new one.
		return CreateForUpload(width, height, filter, wrapU, wrapV, false, true)
			&& UploadRows(0, height, rgba, static_cast<size_t>(width) * height * 4u);
	}

	bool Texture2D::UploadRows(int firstRow, int rowCount, const uint8_t* rgba, size_t byteCount) {
		if (!rgba || firstRow < 0 || rowCount <= 0 || firstRow > m_Height
			|| rowCount > m_Height - firstRow) return false;
		const size_t rowBytes = static_cast<size_t>(m_Width) * 4u;
		if (byteCount != rowBytes * rowCount) return false;
		GpuTexture* slot = TryLookup(m_Tex);
		if (!slot || !slot->Texture) return false;
		wgpu::TexelCopyTextureInfo dst{};
		dst.texture = slot->Texture;
		dst.origin = { 0, static_cast<uint32_t>(firstRow), slot->ArrayLayer };
		wgpu::TexelCopyBufferLayout layout{};
		layout.bytesPerRow = static_cast<uint32_t>(rowBytes);
		layout.rowsPerImage = static_cast<uint32_t>(rowCount);
		wgpu::Extent3D size{ static_cast<uint32_t>(m_Width), static_cast<uint32_t>(rowCount), 1 };
		const auto queue = WebGPUBackend::GetQueue();
        // A lost device drops WriteTexture silently; the half-written texture must not count as uploaded.
        if (!queue || !WebGPUBackend::IsInitialized() || WebGPUBackend::IsDeviceLost()) return false;
        WebGPUBackend::WriteTexture(dst, rgba, byteCount, layout, size);
		FUNKE_PROFILE_VALUE("GPU.TextureUploadBytes", float(byteCount));
		if (firstRow == m_UploadedRows) m_UploadedRows += rowCount;
		return true;
	}

	bool Texture2D::FinishUpload() {
		if (!IsValid() || m_UploadedRows != m_Height || !WebGPUBackend::IsInitialized()
			|| WebGPUBackend::IsDeviceLost()) return false;
		if (!m_UploadNeedsFinish) return true;
		auto* slot = TryLookup(m_Tex);
		if (!slot || !GenerateMipChain(slot->Texture, slot->Texture.GetFormat(), slot->MipLevelCount, slot->ArrayLayer)) return false;
		m_UploadNeedsFinish = false;
		return true;
	}

	bool Texture2D::CreateForUpload(int width, int height,
		Filter filter, Wrap wrapU, Wrap wrapV, bool generateMipmaps, bool allowReuse)
	{
		Destroy();
		if (width <= 0 || height <= 0) return false;
		if (!WebGPUBackend::IsInitialized()) {
			FNK_CORE_WARN_TAG("Texture2D", "CreateFromPixels called before WebGPU backend initialized");
			return false;
		}
		if (WebGPUBackend::IsDeviceLost()) return false;

		const uint32_t maxDimension = WebGPUBackend::GetMaxTextureDimension2D();
		if (static_cast<uint32_t>(width) > maxDimension || static_cast<uint32_t>(height) > maxDimension) {
			FNK_CORE_ERROR_TAG("Texture2D", "CreateFromPixels: {}x{} exceeds the GPU limit of {}px per side",
				width, height, maxDimension);
			return false;
		}

		m_Filter = filter;
		m_WrapU  = wrapU;
		m_WrapV  = wrapV;
		m_FlippedY = false;

		wgpu::Device device = WebGPUBackend::GetDevice();

		const uint32_t levels = generateMipmaps && GetMipPipeline(wgpu::TextureFormat::RGBA8Unorm)
			? ComputeMipLevelCount(width, height) : 1;
		wgpu::TextureDescriptor texDesc{};
		texDesc.dimension       = wgpu::TextureDimension::e2D;
		texDesc.size            = { static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1 };
		texDesc.format          = wgpu::TextureFormat::RGBA8Unorm;
		texDesc.usage           = wgpu::TextureUsage::TextureBinding | wgpu::TextureUsage::CopyDst;
		if (levels > 1) texDesc.usage |= wgpu::TextureUsage::RenderAttachment;
#if defined(FNK_PLATFORM_WEB)
		// copyExternalImageToTexture (web video frames) writes only to render-attachment textures.
		texDesc.usage |= wgpu::TextureUsage::RenderAttachment;
#endif
		texDesc.mipLevelCount   = levels;
		texDesc.sampleCount     = 1;
		texDesc.viewFormatCount = 0;

		wgpu::Texture texture = allowReuse && levels == 1 ? TakeReusable(texDesc.size.width, texDesc.size.height) : nullptr;
		if (!texture) {
			texture = device.CreateTexture(&texDesc);
			FUNKE_PROFILE_VALUE("GPU.TexturesCreated", 1);
		}
		if (!texture) {
			FNK_CORE_WARN_TAG("Texture2D", "CreateFromPixels: device.CreateTexture failed");
			return false;
		}

		wgpu::TextureViewDescriptor viewDesc{};
		viewDesc.format          = wgpu::TextureFormat::RGBA8Unorm;
		viewDesc.dimension       = wgpu::TextureViewDimension::e2D;
		viewDesc.mipLevelCount   = levels;
		viewDesc.arrayLayerCount = 1;
		viewDesc.aspect          = wgpu::TextureAspect::All;
		wgpu::TextureView view = texture.CreateView(&viewDesc);

		GpuTexture slot;
		slot.Texture      = std::move(texture);
		slot.View         = std::move(view);
		slot.Width        = static_cast<uint32_t>(width);
		slot.Height       = static_cast<uint32_t>(height);
		slot.MipLevelCount = levels;
		slot.CachedFilter = m_Filter;
		slot.CachedWrapU  = m_WrapU;
		slot.CachedWrapV  = m_WrapV;
		slot.Reusable     = levels == 1;
		AssignSamplers(slot);

		m_Tex      = RegisterTexture(std::move(slot));
		m_Width    = width;
		m_Height   = height;
		m_Channels = 4;
		m_HasMips = levels > 1;
		m_UploadNeedsFinish = levels > 1;
		m_SourcePath.clear();
		return m_Tex != 0;
	}

	bool Texture2D::UploadPixels(const uint8_t* rgba, size_t byteCount) {
		if (rgba == nullptr || !IsValid()) return false;
		const size_t expected = static_cast<size_t>(m_Width) * static_cast<size_t>(m_Height) * 4;
		if (byteCount != expected) {
			FNK_CORE_WARN_TAG("Texture2D",
				"UploadPixels byte count {} != expected {} ({}x{} RGBA8)",
				byteCount, expected, m_Width, m_Height);
			return false;
		}
		GpuTexture* slot = TryLookup(m_Tex);
		if (!slot || !slot->Texture) return false;

		wgpu::Queue queue = WebGPUBackend::GetQueue();

		wgpu::TexelCopyTextureInfo dst{};
		dst.texture  = slot->Texture;
		dst.mipLevel = 0;
		dst.origin   = { 0, 0, slot->ArrayLayer };
		dst.aspect   = wgpu::TextureAspect::All;

		wgpu::TexelCopyBufferLayout layout{};
		layout.offset       = 0;
		layout.bytesPerRow  = static_cast<uint32_t>(m_Width) * 4u;
		layout.rowsPerImage = static_cast<uint32_t>(m_Height);

		wgpu::Extent3D writeSize{ static_cast<uint32_t>(m_Width), static_cast<uint32_t>(m_Height), 1 };
		WebGPUBackend::WriteTexture(dst, rgba, byteCount, layout, writeSize);
		FUNKE_PROFILE_VALUE("GPU.TextureUploadBytes", float(byteCount));
		if (slot->MipLevelCount > 1) {
			GenerateMipChain(slot->Texture, slot->Texture.GetFormat(), slot->MipLevelCount, slot->ArrayLayer);
		}
		return true;
	}

	void Texture2D::Submit(uint8_t /*unit*/) const {}

	// WebGPU samplers are immutable; SetFilter/SetWrapU/V replace the pool entry sampler rather than modifying it.
	void Texture2D::SetFilter(Filter filter) {
		SetSampler(filter, m_WrapU, m_WrapV);
	}
	void Texture2D::SetWrapU(Wrap u) {
		SetSampler(m_Filter, u, m_WrapV);
	}
	void Texture2D::SetWrapV(Wrap v) {
		SetSampler(m_Filter, m_WrapU, v);
	}
	void Texture2D::SetSampler(Filter filter, Wrap u, Wrap v) {
		m_Filter = filter;
		m_WrapU  = u;
		m_WrapV  = v;
		if (GpuTexture* slot = TryLookup(m_Tex)) {
			slot->CachedFilter = m_Filter;
			slot->CachedWrapU  = m_WrapU;
			slot->CachedWrapV  = m_WrapV;
			AssignSamplers(*slot);
		}
	}
	void Texture2D::ApplySamplerParams() const {}

	bool Texture2D::SetSceneSampling(TextureQualityLevel quality, AnisotropicFilteringLevel anisotropy) {
		if (quality == g_SceneTextureQuality && anisotropy == g_SceneAnisotropy) return false;
		g_SceneTextureQuality = quality;
		g_SceneAnisotropy = anisotropy;
		// Bind groups compare sampler handles, so the renderers rebuild theirs on the next draw.
		for (auto& [id, slot] : g_Textures) {
			AssignSceneSampler(slot);
		}
		return true;
	}

	TextureQualityLevel Texture2D::GetSceneTextureQuality() {
		return g_SceneTextureQuality;
	}

	AnisotropicFilteringLevel Texture2D::GetSceneAnisotropy() {
		return g_SceneAnisotropy;
	}

	std::unique_ptr<ImageData> Texture2D::GetImageData() const {
		if (m_SourcePath.empty()) return nullptr;
		return DecodeFileToCpu(m_SourcePath.c_str(), m_FlippedY);
	}

	static std::unique_ptr<ImageData> DecodeTextureBytes(std::span<const uint8_t> bytes, bool flipVertical,
		size_t maxPixels, int previewLimit, int* sourceWidth, int* sourceHeight,
		std::unique_ptr<PngDecodeJob>* deferred = nullptr, bool fallback = false) {
		int w = 0, h = 0, n = 0;
		if (bytes.empty() || bytes.size() > static_cast<size_t>(std::numeric_limits<int>::max())) return nullptr;
		if (!stbi_info_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n)
			|| !Texture2D::IsDecodeSizeAllowed(w, h, maxPixels)) return nullptr;
		const int expectedWidth = w;
		const int expectedHeight = h;
		const bool preview = previewLimit > 0 && std::max(w, h) > previewLimit;
		if (deferred && size_t(w) * h >= PngDecodeJob::MinPixels) {
			*deferred = PngDecodeJob::Start(bytes, w, h);
			if (*deferred) return nullptr;
			fallback = true;
		}
		if (std::vector<unsigned char> rgba; !fallback && DecodePngFast(bytes, flipVertical && !preview, rgba, w, h)) {
			if (w != expectedWidth || h != expectedHeight) return nullptr;
			if (sourceWidth) *sourceWidth = w;
			if (sourceHeight) *sourceHeight = h;
			auto image = std::make_unique<ImageData>(w, h, std::move(rgba));
			if (!preview) return image;
			image = ImageProcessing::FitWithin(*image, previewLimit);
			if (image && flipVertical) image->FlipVerticalRGBA();
			return image;
		}
		std::unique_ptr<unsigned char, decltype(&stbi_image_free)> pixels(
			stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4), &stbi_image_free);
		if (!pixels || w != expectedWidth || h != expectedHeight || !Texture2D::IsDecodeSizeAllowed(w, h, maxPixels)) return nullptr;
		if (static_cast<size_t>(w) > std::numeric_limits<size_t>::max() / 4u / static_cast<size_t>(h)) return nullptr;

		if (sourceWidth) *sourceWidth = w;
		if (sourceHeight) *sourceHeight = h;
		std::unique_ptr<ImageData> image;
		if (preview) {
			image = ImageProcessing::FitWithin(ImageData(w, h, pixels.get()), previewLimit);
			if (!image) return nullptr;
		}
		else {
			const size_t byteCount = static_cast<size_t>(w) * h * 4;
			std::vector<unsigned char> owned(pixels.get(), pixels.get() + byteCount);
			image = std::make_unique<ImageData>(w, h, std::move(owned));
		}
		if (flipVertical) image->FlipVerticalRGBA();
		return image;
	}

	std::unique_ptr<ImageData> DecodeTextureStep(std::span<const uint8_t> bytes, std::unique_ptr<PngDecodeJob>& job) {
		if (!job) return DecodeTextureBytes(bytes, false, Texture2D::k_MaxDecodedPixels, 0, nullptr, nullptr, &job);
		if (!job->Step()) return {};
		auto finished = std::move(job);
		if (finished->Pixels.empty()) {
			finished.reset();
			return DecodeTextureBytes(bytes, false, Texture2D::k_MaxDecodedPixels, 0, nullptr, nullptr, nullptr, true);
		}
		return std::make_unique<ImageData>(finished->Width, finished->Height, std::move(finished->Pixels));
	}

	std::unique_ptr<ImageData> Texture2D::DecodeFileToCpu(const char* path,
		bool flipVertical, size_t maxPixels)
	{
		if (!path || !*path) return nullptr;
		return DecodeTextureBytes(File::ReadAllBytes(path), flipVertical, maxPixels, 0, nullptr, nullptr);
	}

	std::unique_ptr<ImageData> ImageProcessing::LoadTexturePreview(const char* path, int maxDimension,
		bool flipVertical, int* sourceWidth, int* sourceHeight) {
		if (maxDimension <= 0 || !path || !*path) return nullptr;
		return DecodeTextureBytes(File::ReadAllBytes(path), flipVertical, Texture2D::k_MaxDecodedPixels, maxDimension, sourceWidth, sourceHeight);
	}

}  // namespace Funke
