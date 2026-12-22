#include "pch.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Gui/WidgetLocalization.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Gui/GlassPass.hpp"
#include "Gui/ScreenOverlay.hpp"

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#if FUNKE_WITH_2D
#include "Components/General/Transform2DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#endif
#include "Components/Graphics/ImageComponent.hpp"
#include "Gui/NineSlice.hpp"
#include "Gui/CircularSliderGeometry.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/CircularSliderComponent.hpp"
#include "Components/UI/DropdownComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/MaskComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/Log.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/GameViewsInternal.hpp"
#include "Graphics/Instance44.hpp"
#include "Graphics/QuadVisibility.hpp"
#include "Graphics/SpriteResources.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/CustomSpriteDrawer.hpp"
#include "Components/Graphics/MaterialInstanceValuesComponent.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/Texture2D.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Graphics/Text/TextBatch.hpp"
#include "Graphics/Text/TextLayout.hpp"
#include "Graphics/Text/TextSelection.hpp"
#include "Graphics/Text/TextEncoding.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/UIDrawOrder.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Systems/UILayoutSystem.hpp"
#if FUNKE_WITH_3D
#include "Components/General/Transform3DComponent.hpp"
#include "Graphics/Renderer3D.hpp"
#endif

#include <webgpu/webgpu_cpp.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

// GuiRenderer — WebGPU UI renderer. Hierarchy walk + sort drives a single RenderPassEncoder with
// per-batch SetScissorRect. GPU state (instance VBO, UBO, bind-group cache) is keyed by `this`
// so the editor's two FBO GuiRenderers don't trample each other.

namespace Funke {

	namespace {
		std::unordered_map<const Scene*, std::vector<ScreenOverlay*>> s_Overlays;
		ScreenOverlay::PresentationCallback s_Present = nullptr;
		std::vector<OverlayPresentation> s_Passes;
	}

	void ScreenOverlay::SetPresentationCallback(PresentationCallback callback) {
		s_Passes.clear();
		s_Present = callback;
	}

	bool ScreenOverlay::Attach(const Scene& scene, ScreenOverlay& overlay) {
		if (overlay.WorldRoot != entt::null && Find(scene, overlay.WorldRoot)) return false;
		auto& list = s_Overlays[&scene];
		if (std::find(list.begin(), list.end(), &overlay) != list.end()) return false;
		// Screen layers (null root, the largest value) come first, so they take input before world canvases.
		auto pos = std::find_if(list.begin(), list.end(), [&](auto* other) {
			const auto a = entt::to_integral(other->WorldRoot), b = entt::to_integral(overlay.WorldRoot);
			return a < b || (a == b && other->Order <= overlay.Order);
		});
		list.insert(pos, &overlay);
		return true;
	}

	void ScreenOverlay::SetOrder(const Scene& scene, ScreenOverlay& overlay, int order) {
		auto it = s_Overlays.find(&scene);
		if (it == s_Overlays.end() || std::find(it->second.begin(), it->second.end(), &overlay) == it->second.end()) {
			overlay.Order = order;
			return;
		}
		std::erase(it->second, &overlay);
		overlay.Order = order;
		Attach(scene, overlay);
	}

	void ScreenOverlay::Detach(const Scene& scene, ScreenOverlay& overlay) {
		std::erase_if(s_Passes, [&](const auto& pass) { return pass.Layer == &overlay; });
		auto it = s_Overlays.find(&scene);
		if (it == s_Overlays.end()) return;
		std::erase(it->second, &overlay);
		if (it->second.empty()) s_Overlays.erase(it);
	}

	std::span<ScreenOverlay* const> ScreenOverlay::All(const Scene& scene) {
		if (s_Overlays.empty()) return {};
		auto it = s_Overlays.find(&scene);
		if (it == s_Overlays.end()) return {};
		return it->second;
	}

	ScreenOverlay* ScreenOverlay::Find(const Scene& scene, EntityHandle root) {
		for (auto* layer : All(scene))
			if (layer->WorldRoot == root) return layer;
		return nullptr;
	}

	namespace {
		struct InputFieldOverlayLayout {
			bool Valid = false;
			float OriginX = 0.0f;
			float Scale = 1.0f;
			float LetterSpacing = 0.0f;
			bool Bold = false;
			float LineSpacing = 0.0f;
			Font* FontPtr = nullptr;
			TextAlignment Align = TextAlignment::Left;
			TextDirection Direction = TextDirection::Auto;
			TextVerticalAlignment VAlign = TextVerticalAlignment::Middle;
			Vec2 BL{};
			Vec2 TR{};
			float FontSize = 16.0f;
			TextWrapMode WrapMode = TextWrapMode::None;
			float WrapWidthPixels = 0.0f;
		};

		InputFieldOverlayLayout ResolveInputFieldOverlay(entt::registry& registry,
			const InputFieldComponent& field)
		{
			InputFieldOverlayLayout out{};
			if (field.TextEntity == entt::null || !registry.valid(field.TextEntity)) return out;
			if (!registry.all_of<RectTransform2DComponent, TextRendererComponent>(field.TextEntity)) return out;

			auto& rect = registry.get<RectTransform2DComponent>(field.TextEntity);
			auto& tc = registry.get<TextRendererComponent>(field.TextEntity);
			Font* font = TextRenderer::ResolveFontAtPixelSize(tc, tc.FontSize * std::max(0.01f, std::abs(rect.Scale.x))); // same bake as the text loop so GetLineHeight()/Scale match the render (fixes LineSpacing caret/selection drift)
			if (!font || !font->IsLoaded()) return out;

			const float uniformScale = rect.Scale.x;
			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const float w = tr.x - bl.x;
			float originX;
			switch (tc.HAlign) {
			case TextAlignment::Center: originX = bl.x + w * 0.5f;         break;
			case TextAlignment::Right:  originX = tr.x - 4.0f * uniformScale; break;
			case TextAlignment::Left:
			default:                    originX = bl.x + 4.0f * uniformScale; break;
			}

			const float bakedSize = font->GetPixelSize() > 0.0f ? font->GetPixelSize() : tc.FontSize;
			out.Valid = true;
			out.OriginX = originX;
			out.Scale = (tc.FontSize / bakedSize) * uniformScale;
			out.LetterSpacing = tc.LetterSpacing;
			out.Bold = tc.Bold;
			out.LineSpacing = tc.LineSpacing;
			out.FontPtr = font;
			out.Align = tc.HAlign;
			out.Direction = tc.Direction;
			out.VAlign = tc.VAlign;
			out.BL = bl;
			out.TR = tr;
			out.FontSize = tc.FontSize * uniformScale;
			out.WrapMode = tc.WrapMode;
			out.WrapWidthPixels = 0.0f;
			if (tc.WrapMode != TextWrapMode::None && out.Scale > 0.0f) {
				const float padPixels = 8.0f * uniformScale;
				const float marginPixels = (tc.Margin.x + tc.Margin.z) * uniformScale;
				out.WrapWidthPixels = std::max(0.0f, ((tr.x - bl.x) - padPixels - marginPixels) / out.Scale);
			}
			return out;
		}

		// Visual line byte-ranges for the field's text, wrap-aware (matches the renderer).
		std::vector<std::pair<int, int>> InputVisualLines(const InputFieldOverlayLayout& layout, std::string_view text) {
			std::vector<std::pair<size_t, size_t>> raw;
			TextRenderer::ComputeVisualLines(*layout.FontPtr, text, layout.LetterSpacing,
				layout.WrapMode, layout.WrapWidthPixels, raw, layout.Bold, layout.Direction);
			std::vector<std::pair<int, int>> lines;
			lines.reserve(raw.size());
			for (const auto& p : raw) lines.emplace_back(static_cast<int>(p.first), static_cast<int>(p.second));
			if (lines.empty()) lines.emplace_back(0, 0);
			return lines;
		}

		// Visual line for caret byte b: the latest line whose start <= b. Char-wrap ranges
		// touch, so this puts the caret on the lower line; a '\n'/word-wrap gap keeps the
		// byte before the break on the upper line. (Line starts are monotonic.)
		int VisualLineOfByte(const std::vector<std::pair<int, int>>& lines, int b) {
			int result = 0;
			for (int i = 0; i < static_cast<int>(lines.size()); ++i) {
				if (lines[i].first <= b) result = i;
				else break;
			}
			return result;
		}

		struct UIMaskClip {
			bool HasClip = false;
			Vec2 ClipMin{};
			Vec2 ClipMax{};
			bool HasTextureMask = false;
			TextureHandle MaskTextureHandle{};
			SpriteUVRect MaskUvRect{};
			Vec2 MaskRectMin{};
			Vec2 MaskRectMax{};
			Vec2 MaskPivot{};
			float MaskRotation = 0.0f;
			MaskSlice Slice{};
		};

		void ApplyMaskClipToInstance(const UIMaskClip& clip, Instance44& inst)
		{
			inst.MaskSlice = clip.Slice;
			inst.HasClip = clip.HasClip;
			inst.ClipMin = clip.ClipMin;
			inst.ClipMax = clip.ClipMax;
			inst.HasTextureMask = clip.HasTextureMask;
			inst.MaskTextureHandle = clip.MaskTextureHandle;
			inst.MaskUvRect = clip.MaskUvRect;
			inst.MaskRectMin = clip.MaskRectMin;
			inst.MaskRectMax = clip.MaskRectMax;
			inst.MaskPivot = clip.MaskPivot;
			inst.MaskRotation = clip.MaskRotation;
		}

		void ApplyMaskClipToText(const UIMaskClip& clip, TextDrawCmd& cmd)
		{
			cmd.MaskSlice = clip.Slice;
			cmd.HasClip = clip.HasClip;
			cmd.ClipMin = clip.ClipMin;
			cmd.ClipMax = clip.ClipMax;
			cmd.HasTextureMask = clip.HasTextureMask;
			cmd.MaskTextureHandle = clip.MaskTextureHandle;
			cmd.MaskUvRect = clip.MaskUvRect;
			cmd.MaskRectMin = clip.MaskRectMin;
			cmd.MaskRectMax = clip.MaskRectMax;
			cmd.MaskPivot = clip.MaskPivot;
			cmd.MaskRotation = clip.MaskRotation;
		}

		void ApplyImageSliceToInstance(Instance44& inst, const ImageComponent& image)
		{
			Texture2D* tex = TextureManager::GetTexture(image.TextureHandle);
			if (!tex) return;
			// Empty name resolves to the full texture; a named sprite to its slice rect.
			inst.UvRect = ResolveSpriteUVRect(image.TextureAssetId,
				image.SpriteName,
				static_cast<int>(tex->GetWidth()),
				static_cast<int>(tex->GetHeight()));
		}

		// Sprite size in texture pixels, undoing ResolveSpriteUVRect's half-texel inset.
		Vec2 SpritePixelSize(const SpriteUVRect& uv, const Texture2D& tex)
		{
			const Vec2 texSize{ static_cast<float>(tex.GetWidth()), static_cast<float>(tex.GetHeight()) };
			if (uv.IsFullTexture) return texSize;
			return { (uv.U1 - uv.U0) * texSize.x + 1.0f, (uv.V1 - uv.V0) * texSize.y + 1.0f };
		}

		// The image's own border, else the sprite's border from its .meta.
		NineSliceBorder ResolveImageBorder(const ImageComponent& image)
		{
			NineSliceBorder border{ image.BorderLeft, image.BorderBottom, image.BorderRight, image.BorderTop };
			if (border.Left == 0.0f && border.Bottom == 0.0f && border.Right == 0.0f && border.Top == 0.0f) {
				const SpriteBorder fromMeta = ResolveSpriteBorder(image.TextureAssetId, image.SpriteName);
				border = { static_cast<float>(fromMeta.Left), static_cast<float>(fromMeta.Bottom),
					static_cast<float>(fromMeta.Right), static_cast<float>(fromMeta.Top) };
			}
			return border;
		}

		// Narrows `clip` by mask entity `current`; its texture mask wins because callers go top-down, nearest last.
		void AddMaskToClip(entt::registry& registry, EntityHandle current, UIMaskClip& result)
		{
			const auto& rect = registry.get<RectTransform2DComponent>(current);
			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();

			if (!result.HasClip) {
				result.ClipMin = bl;
				result.ClipMax = tr;
				result.HasClip = true;
			}
			else {
				result.ClipMin.x = std::max(result.ClipMin.x, bl.x);
				result.ClipMin.y = std::max(result.ClipMin.y, bl.y);
				result.ClipMax.x = std::min(result.ClipMax.x, tr.x);
				result.ClipMax.y = std::min(result.ClipMax.y, tr.y);
			}

			if (const auto* image = registry.try_get<ImageComponent>(current)) {
				Texture2D* tex = TextureManager::GetTexture(image->GetRenderTexture());
				if (tex && tex->IsValid()) {
					result.HasTextureMask = true;
					result.MaskTextureHandle = image->GetRenderTexture();
					result.MaskUvRect = image->Video.Handle.IsValid() ? SpriteUVRect{} : ResolveSpriteUVRect(image->TextureAssetId,
						image->SpriteName,
						static_cast<int>(tex->GetWidth()),
						static_cast<int>(tex->GetHeight()));
					result.MaskRectMin = bl;
					result.MaskRectMax = tr;
					result.MaskPivot = rect.ResolvedPivot;
					result.MaskRotation = rect.Rotation;
					// A sliced mask clips by the image as drawn: corners keep their size instead of stretching.
					result.Slice = {};
					if (!image->Video.Handle.IsValid() && image->Type != ImageType::Simple) {
						const Vec2 borderScale = ResolveBorderScale(image->BorderScale,
							rect.ResolvedValid ? rect.Scale : rect.LocalScale);
						result.Slice = BuildNineSliceMask(Vec2{ tr.x - bl.x, tr.y - bl.y },
							SpritePixelSize(result.MaskUvRect, *tex), ResolveImageBorder(*image), borderScale);
					}
				}
			}
		}

		// Per-pass scratch shared by both GuiRenderers; CollectAndDraw is not re-entrant.
		UIDrawOrder::OrderLookup s_OrderLookup;
		std::vector<UIMaskClip> s_ClipByOrder;
		std::unordered_map<uint32_t, glm::vec4> s_ArcByDrawIndex;
		// Instance44::InstanceValues - 1 of this pass; the components stay put until it is encoded.
		std::vector<const MaterialInstanceValuesComponent*> s_InstanceValues;
		std::vector<glm::vec4> s_EncodedInstanceValues;

		// Clip of every entry in `order`, inherited from its nearest drawn rect ancestor (already resolved: the
		// order is a pre-order DFS) instead of walking every ancestor per entity.
		void BuildClipTable(entt::registry& registry, const std::vector<std::pair<EntityHandle, int>>& order)
		{
			s_ClipByOrder.resize(order.size());
			for (size_t i = 0; i < order.size(); ++i) {
				UIMaskClip clip{};
				EntityHandle current = order[i].first;
				for (int hop = 0; hop < 4096; ++hop) {
					const HierarchyComponent* h = registry.try_get<HierarchyComponent>(current);
					if (!h || h->Parent == entt::null || !registry.valid(h->Parent)) break;
					current = h->Parent;
					const uint32_t slot = s_OrderLookup.SlotOf(current);
					if (slot == UIDrawOrder::OrderLookup::k_None) continue;
					clip = s_ClipByOrder[slot];
					if (registry.all_of<MaskComponent>(current)) AddMaskToClip(registry, current, clip);
					break;
				}
				s_ClipByOrder[i] = clip;
			}
		}

		const UIMaskClip& ClipForEntity(EntityHandle entity)
		{
			static const UIMaskClip k_NoClip{};
			const uint32_t slot = s_OrderLookup.SlotOf(entity);
			return slot == UIDrawOrder::OrderLookup::k_None ? k_NoClip : s_ClipByOrder[slot];
		}

		bool ResolveUICanvasSize(int& outW, int& outH) {
			const Window::UIRegion uiRegion = Window::GetUIRegion();
			if (uiRegion.IsActive()) {
				outW = uiRegion.Width;
				outH = uiRegion.Height;
				return outW > 0 && outH > 0;
			}
			Viewport* vp = Window::GetMainViewport();
			if (!vp || vp->GetWidth() <= 0 || vp->GetHeight() <= 0) {
				return false;
			}
			outW = vp->GetWidth();
			outH = vp->GetHeight();
			return true;
		}

		// One recorded draw of a canvas, in paint order.
		struct CanvasDraw {
			enum class Kind : uint8_t { Image, Text, Glass };
			Kind Type = Kind::Image;
			bool HasClip = false;
			ScissorPx Scissor{};
			// Instances of the canvas's image or text buffer; for glass, First is an index into CanvasDraws::Glass.
			uint32_t First = 0, Count = 0;
			wgpu::RenderPipeline Pipeline;
			wgpu::BindGroup Group, Custom;
			// Set for shaders with per-instance properties; only read while building.
			const ShaderDescription* InstanceShader = nullptr;
			// What it covers (x0, y0, x1, y1) in canvas units, within its clip. Only while building.
			glm::vec4 Box{ 0.0f };
		};
		struct GlassRun {
			std::vector<GlassPass::Shape> Shapes;
			GlassPass::Scissor Area{};
		};
		// Everything besides the overlays' own content that a canvas's recorded draws depend on.
		struct CanvasKey {
			std::vector<uint64_t> Tokens;
			glm::mat4 Mvp{ 0.0f };
			float HalfW = 0, HalfH = 0;
			wgpu::TextureFormat Format = wgpu::TextureFormat::Undefined;
			bool HasDepth = false;
			uint32_t Width = 0, Height = 0, Samples = 0, ViewX = 0, ViewY = 0, ViewWidth = 0, ViewHeight = 0;
			uint64_t Textures = 0, Fonts = 0;
			WGPUDevice Device = nullptr;
			bool operator==(const CanvasKey&) const = default;
		};
		// The GPU data and draws of one canvas (a scene's screen or one world root). They stay valid across frames, so
		// a canvas that looks the same as last frame is only recorded again: no painting, encoding or uploads.
		struct CanvasDraws {
			wgpu::Buffer InstanceBuffer;
			uint32_t     InstanceBufferCapacity = 0;
			// One vec4 per instance for custom shaders with per-instance properties; empty until one is drawn.
			wgpu::Buffer InstanceValuesBuffer;
			uint32_t     InstanceValuesCapacity = 0;
			wgpu::Buffer UniformBuffer;
			// Stores Sampler+View so a mid-frame Texture2D::SetFilter (which rebuilds the GPU sampler) invalidates the cached bind group.
			struct BindGroupKey {
				uint64_t TexturePoolId = 0;
				uint64_t MaskPoolId = 0;

				bool operator==(const BindGroupKey& other) const {
					return TexturePoolId == other.TexturePoolId
						&& MaskPoolId == other.MaskPoolId;
				}
			};

			struct BindGroupKeyHash {
				size_t operator()(const BindGroupKey& key) const noexcept {
					const uint64_t mixed = key.TexturePoolId
						^ (key.MaskPoolId + 0x9e3779b97f4a7c15ull
							+ (key.TexturePoolId << 6)
							+ (key.TexturePoolId >> 2));
					return static_cast<size_t>(mixed);
				}
			};

			struct CachedBindGroup {
				wgpu::BindGroup   Group;
				wgpu::Sampler     Sampler;
				wgpu::TextureView View;
				wgpu::Sampler     MaskSampler;
				wgpu::TextureView MaskView;
				uint64_t LastUsed = 0;
			};
			// Kept across frames (rebuilding every bind group each frame dominated UI submission); entries idle for a
			// while are dropped so retired textures are not held.
			std::unordered_map<BindGroupKey, CachedBindGroup, BindGroupKeyHash> BindGroups;
			// Counts builds, not frames: a retained canvas keeps its groups for its next build.
			uint64_t Builds = 0;
			// Submit serial of the last build that wrote the instance and uniform buffers.
			uint64_t WriteSerial = ~0ull;
			uint64_t LastFrame = 0;
			TextBatch Text;
			std::vector<CanvasDraw> Draws;
			std::vector<GlassRun> Glass;
			CanvasKey Key;
			wgpu::RenderPipeline ImagePipeline;
			bool Retained = false;
		};
		struct CanvasId {
			const Scene* Owner = nullptr;
			EntityHandle Root = entt::null;
			bool operator==(const CanvasId&) const = default;
		};
		struct CanvasIdHash {
			size_t operator()(const CanvasId& id) const noexcept {
				return std::hash<const void*>{}(id.Owner) ^ (static_cast<size_t>(entt::to_integral(id.Root)) * 0x9e3779b97f4a7c15ull);
			}
		};

		// ── WebGPU per-GuiRenderer GPU state ────────────────────────────────
		// Keyed by `this` so the editor's two FBO GuiRenderers don't trample each other. Cleared on Shutdown.
		struct GuiRendererWebGPUState {
			std::unordered_map<CanvasId, CanvasDraws, CanvasIdHash> Canvases;
			uint64_t LastSweepFrame = 0;
			uint64_t CustomSerial = ~0ull;
			CanvasKey KeyScratch;
			std::vector<uint8_t> NeedsClip;
			// Draw grouping scratch: groups in paint order, each a list of the draws it replaces.
			struct DrawGroup { uint32_t First, Last; glm::vec4 Box; };
			std::vector<DrawGroup> Groups;
			std::vector<uint32_t> NextInGroup;
			std::vector<CanvasDraw> Grouped;
			std::vector<uint32_t> ImageOrder;
			std::vector<TextVertex> TextScratch;
			std::vector<WebGPUSpriteResources::SpriteInstance> EncodedScratch;
			// Overlap batching scratch: draw bounds (x0, y0, x1, y1) in canvas units and a coarse grid of text stamps.
			std::vector<glm::vec4> ImageBounds, TextBounds;
			std::vector<uint32_t> TextGrid;
			std::vector<uint32_t> SegmentTexts;
			uint32_t GridStamp = 0;
			// Images with a UI material; per GuiRenderer, since its globals hold this renderer's view.
			std::unique_ptr<CustomSpriteDrawer> CustomImages;
			bool CustomImagesFailed = false;
		};
		std::unordered_map<const GuiRenderer*, GuiRendererWebGPUState> g_State;

		GuiRendererWebGPUState& GetState(const GuiRenderer* self) {
			return g_State[self];
		}

		bool EnsureUniformBuffer(wgpu::Device device, CanvasDraws& state) {
			if (state.UniformBuffer) return true;
			wgpu::BufferDescriptor desc{};
			desc.size  = 64;
			desc.usage = wgpu::BufferUsage::Uniform | wgpu::BufferUsage::CopyDst;
			desc.label = "guirenderer-viewproj-ubo";
			state.UniformBuffer = device.CreateBuffer(&desc);
			return static_cast<bool>(state.UniformBuffer);
		}

		bool EnsureInstanceBuffer(wgpu::Device device, CanvasDraws& state,
			uint32_t neededInstances)
		{
			if (state.InstanceBufferCapacity >= neededInstances && state.InstanceBuffer) return true;
			uint32_t newCapacity = state.InstanceBufferCapacity > 0 ? state.InstanceBufferCapacity : 256;
			while (newCapacity < neededInstances) newCapacity *= 2;

			wgpu::BufferDescriptor desc{};
			desc.size  = static_cast<uint64_t>(newCapacity)
				* sizeof(WebGPUSpriteResources::SpriteInstance);
			desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
			desc.label = "guirenderer-instance-vbo";
			wgpu::Buffer buf = device.CreateBuffer(&desc);
			if (!buf) {
				FNK_CORE_ERROR_TAG("GuiRenderer",
					"Failed to create instance buffer (cap={})", newCapacity);
				return false;
			}
			state.InstanceBuffer         = std::move(buf);
			state.InstanceBufferCapacity = newCapacity;
			return true;
		}

		bool EnsureInstanceValuesBuffer(wgpu::Device device, CanvasDraws& canvas, uint32_t count) {
			if (canvas.InstanceValuesBuffer && canvas.InstanceValuesCapacity >= count) return true;
			const uint32_t capacity = std::max(count, std::max(canvas.InstanceValuesCapacity * 2, 64u));
			wgpu::BufferDescriptor desc{};
			desc.size = static_cast<uint64_t>(capacity) * sizeof(glm::vec4);
			desc.usage = wgpu::BufferUsage::Vertex | wgpu::BufferUsage::CopyDst;
			desc.label = "guirenderer-instance-values-vbo";
			wgpu::Buffer buffer = device.CreateBuffer(&desc);
			if (!buffer) return false;
			canvas.InstanceValuesBuffer = std::move(buffer);
			canvas.InstanceValuesCapacity = capacity;
			return true;
		}

		wgpu::BindGroup ResolveBindGroup(wgpu::Device device, CanvasDraws& state,
			TextureHandle handle,
			TextureHandle maskHandle)
		{
			Texture2D* tex = TextureManager::GetTexture(handle);
			Texture2D* maskTex = TextureManager::GetTexture(maskHandle);
			if (!tex || !tex->IsValid() || !maskTex || !maskTex->IsValid()) return nullptr;
			const uint64_t poolId = tex->GetHandle();
			const uint64_t maskPoolId = maskTex->GetHandle();

			const auto lookup = WebGPUBackend::LookupTexture2D(poolId);
			const auto maskLookup = WebGPUBackend::LookupTexture2D(maskPoolId);
			if (!lookup.Valid || !lookup.View || !lookup.Sampler
				|| !maskLookup.Valid || !maskLookup.View || !maskLookup.Sampler) return nullptr;

			const CanvasDraws::BindGroupKey key{ poolId, maskPoolId };
			auto cacheIt = state.BindGroups.find(key);
			if (cacheIt != state.BindGroups.end()) {
				auto& cached = cacheIt->second;
				// The cache holds references, so an equal pointer is the same live object.
				if (cached.Sampler.Get() == lookup.Sampler.Get()
					&& cached.View.Get() == lookup.View.Get()
					&& cached.MaskSampler.Get() == maskLookup.Sampler.Get()
					&& cached.MaskView.Get() == maskLookup.View.Get()) {
					cached.LastUsed = state.Builds;
					return cached.Group;
				}
				state.BindGroups.erase(cacheIt);
			}

			wgpu::BindGroupEntry entries[5] = {};
			entries[0].binding = 0;
			entries[0].buffer  = state.UniformBuffer;
			entries[0].offset  = 0;
			entries[0].size    = 64;
			entries[1].binding     = 1;
			entries[1].textureView = lookup.View;
			entries[2].binding = 2;
			entries[2].sampler = lookup.Sampler;
			entries[3].binding     = 3;
			entries[3].textureView = maskLookup.View;
			entries[4].binding = 4;
			entries[4].sampler = maskLookup.Sampler;

			wgpu::BindGroupDescriptor desc{};
			desc.layout     = WebGPUSpriteResources::GetBindGroupLayout();
			desc.entryCount = 5;
			desc.entries    = entries;
			desc.label      = "guirenderer-ui-bindgroup";

			wgpu::BindGroup bg = device.CreateBindGroup(&desc);
			if (!bg) return nullptr;
			state.BindGroups.emplace(key,
				CanvasDraws::CachedBindGroup{
					bg, lookup.Sampler, lookup.View, maskLookup.Sampler, maskLookup.View, state.Builds });
			return bg;
		}

		bool ClipsEqual(bool aHas, const Vec2& aMin, const Vec2& aMax,
			bool bHas, const Vec2& bMin, const Vec2& bMax)
		{
			if (aHas != bHas) return false;
			if (!aHas) return true;
			return aMin.x == bMin.x && aMin.y == bMin.y
				&& aMax.x == bMax.x && aMax.y == bMax.y;
		}

		ScissorPx ComputeScissor(const glm::mat4& mvp,
			const Vec2& clipMin, const Vec2& clipMax,
			uint32_t targetW, uint32_t targetH)
		{
			ScissorPx out{};
			const glm::vec4 corners[4] = {
				mvp * glm::vec4(clipMin.x, clipMin.y, 0.0f, 1.0f),
				mvp * glm::vec4(clipMax.x, clipMin.y, 0.0f, 1.0f),
				mvp * glm::vec4(clipMin.x, clipMax.y, 0.0f, 1.0f),
				mvp * glm::vec4(clipMax.x, clipMax.y, 0.0f, 1.0f),
			};
			const float invW0 = corners[0].w != 0.0f ? 1.0f / corners[0].w : 1.0f;
			float ndcMinX = corners[0].x * invW0;
			float ndcMaxX = ndcMinX;
			float ndcMinY = corners[0].y * invW0;
			float ndcMaxY = ndcMinY;
			for (int i = 1; i < 4; ++i) {
				const float invW = corners[i].w != 0.0f ? 1.0f / corners[i].w : 1.0f;
				const float x = corners[i].x * invW;
				const float y = corners[i].y * invW;
				ndcMinX = std::min(ndcMinX, x);
				ndcMaxX = std::max(ndcMaxX, x);
				ndcMinY = std::min(ndcMinY, y);
				ndcMaxY = std::max(ndcMaxY, y);
			}
			ndcMinX = std::clamp(ndcMinX, -1.0f, 1.0f);
			ndcMaxX = std::clamp(ndcMaxX, -1.0f, 1.0f);
			ndcMinY = std::clamp(ndcMinY, -1.0f, 1.0f);
			ndcMaxY = std::clamp(ndcMaxY, -1.0f, 1.0f);

			// NDC maps onto the pass viewport, not the whole target: letterboxed output offsets and scales it.
			uint32_t vpX = 0, vpY = 0, vpW = targetW, vpH = targetH;
			WebGPUBackend::GetCachedViewport(vpX, vpY, vpW, vpH);
			const float fX = static_cast<float>(vpX);
			const float fY = static_cast<float>(vpY);
			const float fW = static_cast<float>(vpW);
			const float fH = static_cast<float>(vpH);
			const float xMin = fX + (ndcMinX * 0.5f + 0.5f) * fW;
			const float xMax = fX + (ndcMaxX * 0.5f + 0.5f) * fW;
			// Y flip: NDC +Y up -> screen +Y down for top-left origin.
			const float yMinTop = fY + (1.0f - (ndcMaxY * 0.5f + 0.5f)) * fH;
			const float yMaxTop = fY + (1.0f - (ndcMinY * 0.5f + 0.5f)) * fH;
			const float sx = std::floor(std::min(xMin, xMax));
			const float sy = std::floor(std::min(yMinTop, yMaxTop));
			const float sw = std::ceil(std::abs(xMax - xMin));
			const float sh = std::ceil(std::abs(yMaxTop - yMinTop));
			if (sw <= 0.0f || sh <= 0.0f) return out;

			const uint32_t ix = static_cast<uint32_t>(std::max(0.0f, sx));
			const uint32_t iy = static_cast<uint32_t>(std::max(0.0f, sy));
			uint32_t iw = static_cast<uint32_t>(std::max(0.0f, sw));
			uint32_t ih = static_cast<uint32_t>(std::max(0.0f, sh));
			// Clamp to target bounds so SetScissorRect doesn't trip Dawn's
			// validation (the spec requires x+w <= targetW, y+h <= targetH).
			if (ix >= targetW || iy >= targetH) return out;
			if (ix + iw > targetW) iw = targetW - ix;
			if (iy + ih > targetH) ih = targetH - iy;
			out.X = ix; out.Y = iy; out.W = iw; out.H = ih; out.Valid = true;
			return out;
		}

	}  // anonymous namespace

	void GuiRenderer::Initialize() {
		if (m_IsInitialized) return;

		WebGPUSpriteResources::Acquire();

		m_TextRenderer = std::make_unique<TextRenderer>();
		m_TextRenderer->Initialize();

		(void)GetState(this);  // ensure per-instance state entry exists

		m_IsInitialized = true;
	}

	namespace {
		// Interfaces repeat small stacks: a row's fill, its outline, its icon, its label, then the next row's. Each step
		// changes the texture. A draw joins an earlier one with the same state when nothing painted between them
		// touches it, so all rows' fills become one draw, all icons another, and the picture stays the same.
		// Fills ImageOrder with the image instances in their new order and moves the text vertices along.
		void GroupDraws(GuiRendererWebGPUState& state, CanvasDraws& canvas) {
			auto& draws = canvas.Draws;
			auto& groups = state.Groups;
			auto& next = state.NextInGroup;
			constexpr uint32_t k_End = ~0u;
			// Bounds the search on interfaces that really are one long stack.
			constexpr size_t k_LookBack = 48;
			groups.clear();
			next.assign(draws.size(), k_End);
			auto touches = [](const glm::vec4& a, const glm::vec4& b) { return a.x < b.z && b.x < a.z && a.y < b.w && b.y < a.w; };
			auto sameState = [](const CanvasDraw& a, const CanvasDraw& b) {
				return a.Type == b.Type && a.Group.Get() == b.Group.Get() && a.Pipeline.Get() == b.Pipeline.Get()
					&& a.Custom.Get() == b.Custom.Get() && a.HasClip == b.HasClip && (!a.HasClip || (a.Scissor.X == b.Scissor.X
						&& a.Scissor.Y == b.Scissor.Y && a.Scissor.W == b.Scissor.W && a.Scissor.H == b.Scissor.H));
			};
			size_t barrier = 0;
			for (uint32_t i = 0; i < draws.size(); ++i) {
				const CanvasDraw& draw = draws[i];
				if (draw.Type == CanvasDraw::Kind::Glass) {
					// Glass shows everything painted before it.
					groups.push_back({ i, i, draw.Box });
					barrier = groups.size();
					continue;
				}
				GuiRendererWebGPUState::DrawGroup* join = nullptr;
				const size_t stop = std::max(barrier, groups.size() > k_LookBack ? groups.size() - k_LookBack : 0);
				for (size_t g = groups.size(); g-- > stop;) {
					auto& group = groups[g];
					if (sameState(draws[group.First], draw)) { join = &group; break; }
					if (!touches(group.Box, draw.Box)) continue;
					bool blocked = false;
					for (uint32_t k = group.First; k != k_End && !blocked; k = next[k]) blocked = touches(draws[k].Box, draw.Box);
					if (blocked) break;
				}
				if (!join) { groups.push_back({ i, i, draw.Box }); continue; }
				next[join->Last] = i;
				join->Last = i;
				join->Box = { std::min(join->Box.x, draw.Box.x), std::min(join->Box.y, draw.Box.y),
					std::max(join->Box.z, draw.Box.z), std::max(join->Box.w, draw.Box.w) };
			}

			auto& grouped = state.Grouped;
			grouped.clear();
			state.ImageOrder.clear();
			state.TextScratch.clear();
			for (const auto& group : groups) {
				const auto type = draws[group.First].Type;
				const uint32_t first = type == CanvasDraw::Kind::Glass ? draws[group.First].First
					: uint32_t(type == CanvasDraw::Kind::Text ? state.TextScratch.size() : state.ImageOrder.size());
				uint32_t count = 0;
				for (uint32_t k = group.First; k != k_End && type != CanvasDraw::Kind::Glass; k = next[k]) {
					const CanvasDraw& draw = draws[k];
					if (type == CanvasDraw::Kind::Text) {
						const auto from = canvas.Text.Vertices.begin() + draw.First;
						state.TextScratch.insert(state.TextScratch.end(), from, from + draw.Count);
					} else {
						for (uint32_t q = 0; q < draw.Count; ++q) state.ImageOrder.push_back(draw.First + q);
					}
					count += draw.Count;
				}
				auto& draw = grouped.emplace_back(std::move(draws[group.First]));
				draw.First = first;
				draw.Count = count;
			}
			draws.swap(grouped);
			grouped.clear();
			canvas.Text.Vertices.swap(state.TextScratch);
		}

		// Records a canvas's draws in one render pass; only glass, which reads what is drawn so far, splits it.
		void RecordCanvas(const WebGPUBackend::CurrentTargetInfo& target, const CanvasDraws& canvas) {
			wgpu::RenderPassEncoder pass;
			std::optional<GpuPassTrace> trace;
			auto close = [&] {
				if (!pass) return;
				pass.End();
				trace->Resolve();
				trace.reset();
				pass = nullptr;
				if (target.IsSwapChain) WebGPUBackend::MarkSwapChainRendered();
			};
			WGPURenderPipeline pipeline = nullptr;
			std::optional<CanvasDraw::Kind> buffers;
			bool scissorIsFull = true;
			auto open = [&] {
				// Glass may have submitted the previous encoder.
				wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
				if (!encoder) return false;
				wgpu::RenderPassColorAttachment colorAtt{};
				colorAtt.view       = target.ColorView;
				colorAtt.loadOp     = wgpu::LoadOp::Load;
				colorAtt.storeOp    = wgpu::StoreOp::Store;
				colorAtt.depthSlice = wgpu::kDepthSliceUndefined;
				wgpu::RenderPassDepthStencilAttachment depthAtt{};
				if (target.HasDepth) {
					depthAtt.view              = target.DepthView;
					depthAtt.depthLoadOp       = wgpu::LoadOp::Load;
					// Ignored for Load, but browsers reject the non-finite default.
					depthAtt.depthClearValue   = 1.0f;
					depthAtt.depthStoreOp      = wgpu::StoreOp::Store;
					depthAtt.stencilLoadOp     = wgpu::LoadOp::Load;
					depthAtt.stencilStoreOp    = wgpu::StoreOp::Store;
				}
				wgpu::RenderPassDescriptor passDesc{};
				passDesc.label                  = "guirenderer-ui";
				passDesc.colorAttachmentCount   = 1;
				passDesc.colorAttachments       = &colorAtt;
				passDesc.depthStencilAttachment = target.HasDepth ? &depthAtt : nullptr;
				trace.emplace(encoder, passDesc);
				pass = encoder.BeginRenderPass(&passDesc);
				WebGPUBackend::ApplyCachedViewportToPass(pass);
				pass.SetScissorRect(0, 0, target.Width, target.Height);
				scissorIsFull = true;
				pipeline = nullptr;
				buffers.reset();
				return true;
			};
			for (const CanvasDraw& draw : canvas.Draws) {
				if (draw.Type == CanvasDraw::Kind::Glass) {
					close();
					const GlassRun& glass = canvas.Glass[draw.First];
					GlassPass::Draw(target, glass.Shapes, glass.Area);
					continue;
				}
				if (!pass && !open()) return;
				if (draw.Pipeline.Get() != pipeline) {
					pass.SetPipeline(draw.Pipeline);
					pipeline = draw.Pipeline.Get();
				}
				const bool text = draw.Type == CanvasDraw::Kind::Text;
				if (buffers != draw.Type) {
					if (text) {
						pass.SetVertexBuffer(0, canvas.Text.VertexBuffer);
						pass.SetIndexBuffer(canvas.Text.IndexBuffer, wgpu::IndexFormat::Uint32);
					} else {
						pass.SetVertexBuffer(0, WebGPUSpriteResources::GetQuadVertexBuffer());
						pass.SetVertexBuffer(1, canvas.InstanceBuffer);
						if (canvas.InstanceValuesBuffer) pass.SetVertexBuffer(2, canvas.InstanceValuesBuffer);
						pass.SetIndexBuffer(WebGPUSpriteResources::GetQuadIndexBuffer(), wgpu::IndexFormat::Uint16);
					}
					buffers = draw.Type;
				}
				if (draw.HasClip) {
					pass.SetScissorRect(draw.Scissor.X, draw.Scissor.Y, draw.Scissor.W, draw.Scissor.H);
					scissorIsFull = false;
				} else if (!scissorIsFull) {
					pass.SetScissorRect(0, 0, target.Width, target.Height);
					scissorIsFull = true;
				}
				if (draw.Custom) pass.SetBindGroup(1, draw.Custom);
				pass.SetBindGroup(0, draw.Group);
				pass.DrawIndexed(6, draw.Count, 0, 0, draw.First);
			}
			close();
		}
	}

	void GuiRenderer::Shutdown() {
		if (!m_IsInitialized) return;

		g_State.erase(this);

		if (m_TextRenderer) {
			m_TextRenderer->Shutdown();
			m_TextRenderer.reset();
		}
		WebGPUSpriteResources::Release();
		GlassPass::Shutdown();
		m_IsInitialized = false;
	}

	void GuiRenderer::BeginFrame() {
		if (!m_IsInitialized || m_SkipBeginFrameRender) return;
		bool renderWorld = true;
#if FUNKE_WITH_3D
		if (auto* renderer = Application::GetInstance()->GetRenderer3D()) renderWorld = !renderer->HasRenderedThisFrame();
#endif
		SceneManager::ForeachLoadedScene([&](const Scene& scene) {
			if (!m_FrameSceneFilter || m_FrameSceneFilter(scene)) RenderScene(scene, renderWorld);
		});
	}
	void GuiRenderer::EndFrame() {
		if (!s_Present || Application::IsEditor()) return;
		s_Present(s_Passes);
		s_Passes.clear();
	}

	float GuiRenderer::ComputeWorldUIPixelScale() {
		int canvasW = 0;
		int canvasH = 0;
		if (!ResolveUICanvasSize(canvasW, canvasH)) return 0.01f;
#if FUNKE_WITH_2D
		if (Camera2DComponent* cam = Camera2DComponent::GetMain()) {
			const float worldHeight = 2.0f * cam->GetOrthographicSize() * cam->GetZoom();
			if (worldHeight > 0.0f) return worldHeight / static_cast<float>(canvasH);
		}
#endif
		return 0.01f;
	}

	void GuiRenderer::RenderScene(const Scene& scene, bool renderWorld) {
		if (!m_IsInitialized) return;
		UpdateUILayout(const_cast<Scene&>(scene));

		int w = 0, h = 0;
		if (!ResolveUICanvasSize(w, h)) return;

		const float halfW = 0.5f * w;
		const float halfH = 0.5f * h;
		glm::mat4 worldVP;
		const bool hasWorldVP = renderWorld && WorldUI::CameraViewProjection(const_cast<Scene&>(scene), static_cast<float>(w) / h, worldVP);
		const glm::mat4 mvp = glm::ortho(-halfW, +halfW, -halfH, +halfH, -1.0f, 1.0f);
		DrawCanvases(scene, mvp, hasWorldVP ? &worldVP : nullptr, halfW, halfH);
	}

	void GuiRenderer::RenderScene(const Scene& scene,
		const glm::mat4& worldVP, float pixelToWorldScale, bool renderWorld)
	{
		if (!m_IsInitialized) return;
		UpdateUILayout(const_cast<Scene&>(scene));

		int w = 0, h = 0;
		if (!ResolveUICanvasSize(w, h)) return;

		const glm::mat4 uiToWorld = glm::scale(glm::mat4(1.0f),
			glm::vec3(pixelToWorldScale, pixelToWorldScale, 1.0f));
		const glm::mat4 mvp = worldVP * uiToWorld;

		const float halfW = 0.5f * w;
		const float halfH = 0.5f * h;
		DrawCanvases(scene, mvp, renderWorld ? &worldVP : nullptr, halfW, halfH);
	}

	void GuiRenderer::RenderWorldScene(const Scene& scene, const glm::mat4& vp) {
		if (!m_IsInitialized) return;
		UpdateUILayout(const_cast<Scene&>(scene));
		int width = 0, height = 0;
		if (!ResolveUICanvasSize(width, height)) return;
		FontManager::PollAsync();
		auto& registry = const_cast<entt::registry&>(scene.GetRegistry());
		// Keep layout/font updates above: repeated layout passes can settle content fitters.
		// WorldUI::FindRoot only returns entities with a rect and a 2D or 3D transform.
		bool hasWorldCanvas = false;
#if FUNKE_WITH_3D
		const auto canvases3D = registry.view<const RectTransform2DComponent, const Transform3DComponent>();
		hasWorldCanvas = canvases3D.begin() != canvases3D.end();
#endif
#if FUNKE_WITH_2D
		if (!hasWorldCanvas) {
			const auto canvases2D = registry.view<const RectTransform2DComponent, const Transform2DComponent>();
			hasWorldCanvas = canvases2D.begin() != canvases2D.end();
		}
#endif
		if (!hasWorldCanvas) return;
		m_CanvasOrders.Rebuild(registry);
		for (const auto& [root, order] : m_CanvasOrders.GetCanvases()) {
			if (root != entt::null)
				CollectAndDraw(scene, vp * WorldUI::CanvasToWorld(registry, root), width * 0.5f, height * 0.5f, root, order);
		}
	}

	void GuiRenderer::DrawCanvases(const Scene& scene, const glm::mat4& screenMVP,
		const glm::mat4* worldVP, float halfW, float halfH)
	{
		// UI-only scenes also need completed font bakes published.
		FontManager::PollAsync();
		auto& registry = const_cast<entt::registry&>(scene.GetRegistry());
		m_CanvasOrders.Rebuild(registry);
		const auto& canvases = m_CanvasOrders.GetCanvases();
		if (worldVP) {
			for (const auto& [root, order] : canvases) {
				if (root != entt::null)
					CollectAndDraw(scene, *worldVP * WorldUI::CanvasToWorld(registry, root), halfW, halfH, root, order);
			}
		}
		if (auto screen = canvases.find(entt::null); screen != canvases.end())
			CollectAndDraw(scene, screenMVP, halfW, halfH, entt::null, screen->second);
		else if (ScreenOverlay::Find(scene))
			CollectAndDraw(scene, screenMVP, halfW, halfH, entt::null, {});
	}

	void GuiRenderer::CollectAndDraw(const Scene& scene, const glm::mat4& mvp,
		float halfW, float halfH, EntityHandle worldRoot,
		const std::vector<std::pair<EntityHandle, int>>& fullDrawOrder)
	{
		FUNKE_PROFILE_SCOPE("UI.CollectAndDraw");
		entt::registry& registry = const_cast<entt::registry&>(scene.GetRegistry());
		// Editor View only: drop what the Hierarchy's eye hid.
		std::vector<std::pair<EntityHandle, int>> visibleDrawOrder;
		const bool filterHidden = EditorVisibility::IsFilterActive() && !registry.view<EditorHiddenTag>().empty();
		if (filterHidden) {
			visibleDrawOrder.reserve(fullDrawOrder.size());
			for (const auto& item : fullDrawOrder)
				if (!registry.all_of<EditorHiddenTag>(item.first)) visibleDrawOrder.push_back(item);
		}
		const std::vector<std::pair<EntityHandle, int>>& drawOrder = filterHidden ? visibleDrawOrder : fullDrawOrder;

		// ── 1. Build hierarchy draw order ────────────────────────────
		s_OrderLookup.Rebuild(drawOrder);
		BuildClipTable(registry, drawOrder);
		auto* overlay = ScreenOverlay::Find(scene, worldRoot);
		if (drawOrder.empty() && !overlay) return;
		auto target = WebGPUBackend::BeginRenderToCurrentTarget();
		if (!target.Valid) return;
		uint32_t viewportX = 0, viewportY = 0, viewportWidth = target.Width, viewportHeight = target.Height;
		WebGPUBackend::GetCachedViewport(viewportX, viewportY, viewportWidth, viewportHeight);
		auto quadCorners = [](const Instance44& instance) -> std::array<Vec2, 4> {
			const float c = std::cos(instance.Rotation);
			const float s = std::sin(instance.Rotation);
			auto corner = [&](float x, float y) -> Vec2 {
				x *= instance.Scale.x;
				y = y * instance.Scale.y + x * instance.Shear;
				return { instance.Position.x + c * x - s * y, instance.Position.y + s * x + c * y };
			};
			return { corner(-0.5f, -0.5f), corner(0.5f, -0.5f), corner(0.5f, 0.5f), corner(-0.5f, 0.5f) };
		};
		auto imageVisible = [&](const Instance44& instance) {
			QuadVisibility::Clip clip;
			if (instance.HasClip) {
				const ScissorPx sc = ComputeScissor(mvp, instance.ClipMin, instance.ClipMax, target.Width, target.Height);
				if (!sc.Valid) return false;
				clip = QuadVisibility::FromScissor(sc.X, sc.Y, sc.W, sc.H,
					viewportX, viewportY, viewportWidth, viewportHeight);
			}
			// Custom vertex shaders can move geometry outside the authored rectangle.
			if (instance.Material != 0) return true;
			return QuadVisibility::IsVisible(quadCorners(instance), mvp, clip);
		};

		int counter = drawOrder.empty()
			? 0
			: drawOrder.back().second + UIDrawOrder::k_HierarchyStep;

		// ── 2. Image instances ───────────────────────────────────────
		m_InstancesScratch.clear();
		m_InstancesScratch.reserve(drawOrder.size());

		// Replaces `whole` by 9-slice or tiled quads sharing its sort keys and clip; false = draw it as one quad.
		std::vector<NineSliceQuad> tiles;
		auto emitSlicedOrTiled = [&](const Instance44& whole, const ImageComponent& image,
			const RectTransform2DComponent& rect, Vec2 size) {
			const Texture2D* tex = TextureManager::GetTexture(image.TextureHandle);
			if (!tex) return false;
			const Vec2 borderScale = ResolveBorderScale(image.BorderScale,
				rect.ResolvedValid ? rect.Scale : rect.LocalScale);
			const NineSliceBorder border = ResolveImageBorder(image);
			const Vec2 spritePixels = SpritePixelSize(whole.UvRect, *tex);
			int count = 0;
			const NineSliceQuad* quads = nullptr;
			std::array<NineSliceQuad, 9> nine;
			if (image.Type == ImageType::Tiled) {
				count = BuildTiled(size, spritePixels, border, borderScale, whole.UvRect, tiles);
				quads = tiles.data();
			}
			else {
				count = BuildNineSlice(size, spritePixels, border, borderScale, whole.UvRect, nine);
				quads = nine.data();
			}
			if (count == 0) return false;
			const float c = std::cos(whole.Rotation);
			const float s = std::sin(whole.Rotation);
			for (int i = 0; i < count; ++i) {
				Instance44 part = whole;
				part.Position = { whole.Position.x + c * quads[i].Center.x - s * quads[i].Center.y,
					whole.Position.y + s * quads[i].Center.x + c * quads[i].Center.y };
				part.Scale = quads[i].Size;
				part.UvRect = quads[i].Uv;
				m_InstancesScratch.push_back(part);
			}
			return true;
		};

		s_InstanceValues.clear();
		for (const auto& [entity, drawIndex] : drawOrder) {
			if (!registry.all_of<RectTransform2DComponent, ImageComponent>(entity)) continue;
			if (const auto* mask = registry.try_get<MaskComponent>(entity)) {
				if (!mask->ShowMaskGraphic) continue;
			}

			const auto& rect = registry.get<RectTransform2DComponent>(entity);
			const auto& image = registry.get<ImageComponent>(entity);

			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const Vec2 size{ tr.x - bl.x, tr.y - bl.y };
			Vec2 spritePos{ bl.x + size.x * 0.5f, bl.y + size.y * 0.5f };

			if (rect.Rotation != 0.0f && rect.ResolvedValid) {
				const Vec2 fromPivot{
					spritePos.x - rect.ResolvedPivot.x,
					spritePos.y - rect.ResolvedPivot.y
				};
				const float c = std::cos(rect.Rotation);
				const float s = std::sin(rect.Rotation);
				spritePos = {
					rect.ResolvedPivot.x + c * fromPivot.x - s * fromPivot.y,
					rect.ResolvedPivot.y + s * fromPivot.x + c * fromPivot.y
				};
			}

			Instance44 inst(
				spritePos,
				size,
				rect.Rotation,
				image.Color,
				image.GetRenderTexture(),
				image.SortingOrder,
				image.SortingLayer,
				static_cast<std::uint32_t>(drawIndex));
			if (!image.Video.Handle.IsValid()) ApplyImageSliceToInstance(inst, image);
			inst.Material = image.Material;
			if (image.Material != 0) {
				if (const auto* values = registry.try_get<MaterialInstanceValuesComponent>(entity)) {
					s_InstanceValues.push_back(values);
					inst.InstanceValues = static_cast<uint32_t>(s_InstanceValues.size());
				}
			}
			ApplyMaskClipToInstance(ClipForEntity(entity), inst);
			if (!imageVisible(inst)) continue;
			if (!image.Video.Handle.IsValid() && image.Type != ImageType::Simple && emitSlicedOrTiled(inst, image, rect, size)) continue;
			m_InstancesScratch.push_back(inst);
		}

		s_ArcByDrawIndex.clear();
		uint32_t arcViewportX = 0, arcViewportY = 0, arcViewportWidth = 0, arcViewportHeight = 0;
		WebGPUBackend::GetCachedViewport(arcViewportX, arcViewportY, arcViewportWidth, arcViewportHeight);
		const float arcPixelsPerUnit = std::min(
			std::hypot(mvp[0][0] * arcViewportWidth, mvp[0][1] * arcViewportHeight),
			std::hypot(mvp[1][0] * arcViewportWidth, mvp[1][1] * arcViewportHeight)) * 0.5f;
		const float arcPadding = arcPixelsPerUnit > 0.0f ? 2.0f / arcPixelsPerUnit : 2.0f;
		const TextureHandle defaultWhite = TextureManager::GetDefaultTexture(DefaultTexture::Square);
		for (const auto& [entity, drawIndex] : drawOrder) {
			if (!registry.all_of<RectTransform2DComponent, CircularSliderComponent>(entity)) continue;
			const auto& rect = registry.get<RectTransform2DComponent>(entity);
			const auto& cs = registry.get<CircularSliderComponent>(entity);
			const auto shape = CircularSliderGeometry::Resolve(cs, rect);
			if (shape.OuterRadius <= 0.0f || shape.Thickness <= 0.0f || shape.SweepRadians == 0.0f) continue;

			// The antialiasing fringe needs screen pixels even when the editor zooms out.
			const float extent = shape.OuterRadius + arcPadding;
			const UIMaskClip& clip = ClipForEntity(entity);
			auto emitArc = [&](const Color& color, float sweep, uint32_t index) {
				if (color.a <= 0.0f || std::abs(sweep) < 1e-6f) return;
				Instance44 arc(shape.Center, Vec2{ extent * 2.0f, extent * 2.0f },
					shape.StartRadians, color, defaultWhite, cs.SortingOrder, cs.SortingLayer, index);
				ApplyMaskClipToInstance(clip, arc);
				m_InstancesScratch.push_back(arc);
				s_ArcByDrawIndex.emplace(index,
					glm::vec4{ shape.Radius / extent, shape.Thickness * 0.5f / extent, sweep, 0.0f });
			};
			emitArc(cs.BackgroundColor, shape.SweepRadians, static_cast<uint32_t>(drawIndex) + 1u);
			emitArc(cs.FillColor, shape.SweepRadians * shape.NormalizedValue, static_cast<uint32_t>(drawIndex) + 2u);
		}

		// ── 3. UI text instances (collect into m_TextScratch; submitted later in the merge walk) ──
		m_TextScratch.clear();
		m_TextScratch.reserve(drawOrder.size());

		// Input-field text children scroll horizontally and clip to their rect so an
		// overflowing field keeps the caret visible instead of spilling text outside.
		std::unordered_map<EntityHandle, const InputFieldComponent*> inputFieldTextChildren;
		for (auto&& [ifEntity, ifField] : registry.view<InputFieldComponent>().each()) {
			if (ifField.TextEntity != entt::null) inputFieldTextChildren.emplace(ifField.TextEntity, &ifField);
		}

		for (const auto& [entity, drawIndex] : drawOrder) {
			if (!registry.all_of<RectTransform2DComponent, TextRendererComponent>(entity)) continue;
			auto& text = registry.get<TextRendererComponent>(entity);
			if (text.GetDisplayText().empty()) continue;

			const auto& rect = registry.get<RectTransform2DComponent>(entity);

			const float effectivePixelSize = text.FontSize * std::max(0.01f, std::abs(rect.Scale.x));
			Font* font = TextRenderer::ResolveFontAtPixelSize(text, effectivePixelSize);
			if (!font || !font->IsLoaded()) continue;
			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const Vec2 size{ tr.x - bl.x, tr.y - bl.y };

			const float uniformScale = rect.Scale.x;
			const float bakedSize = font->GetPixelSize() > 0.0f ? font->GetPixelSize() : text.FontSize;
			const float drawScale = (text.FontSize / bakedSize) * uniformScale;

			const float marginLeftWorld   = text.Margin.x * uniformScale;
			const float marginTopWorld    = text.Margin.y * uniformScale;
			const float marginRightWorld  = text.Margin.z * uniformScale;
			const float marginBottomWorld = text.Margin.w * uniformScale;

			// Pick the baseline of the alignment-anchoring line within the rect;
			// EmitText then distributes the rest of a multi-line block from here.
			// Top: first line's ascent meets the top inset. Bottom: last line's
			// descender (GetDescent() is negative) rests on the bottom inset.
			const float ascentWorld  = font->GetAscent()  * drawScale;
			const float descentWorld = font->GetDescent() * drawScale;
			float baselineY;
			switch (text.VAlign) {
			case TextVerticalAlignment::Top:
				baselineY = tr.y - marginTopWorld - ascentWorld;
				break;
			case TextVerticalAlignment::Bottom:
				baselineY = bl.y + marginBottomWorld - descentWorld;
				break;
			case TextVerticalAlignment::Middle:
			default:
				baselineY = bl.y + size.y * 0.5f
					- text.FontSize * 0.35f * uniformScale
					- marginTopWorld;
				break;
			}

			float originX;
			switch (text.HAlign) {
			case TextAlignment::Center: originX = bl.x + size.x * 0.5f;                      break;
			case TextAlignment::Right:  originX = tr.x - 4.0f * uniformScale - marginRightWorld; break;
			case TextAlignment::Left:
			default:                    originX = bl.x + 4.0f * uniformScale + marginLeftWorld;  break;
			}

			TextDrawCmd cmd;
			cmd.FontPtr = font;
			cmd.Text = std::string_view(text.GetDisplayText());
			cmd.RichText = text.RichText;
			cmd.Bold = text.Bold;
			cmd.Italic = text.Italic;
			cmd.FontSize = text.FontSize;
			cmd.X = originX;
			cmd.Y = baselineY;
			cmd.Scale = drawScale;
			cmd.LetterSpacing = text.LetterSpacing;
			cmd.LineSpacing = text.LineSpacing;
			cmd.Tint = text.Color;
			cmd.Align = text.HAlign;
			cmd.Direction = text.Direction;
			cmd.VAlign = text.VAlign;
			cmd.Wrap = text.WrapMode;
			if (text.WrapMode != TextWrapMode::None) {
				const float padPixels = 8.0f * uniformScale;
				const float marginPixels = marginLeftWorld + marginRightWorld;
				// EmitText accumulates raw `g->XAdvance` (baked-atlas pixel
				// units, unscaled) and compares against wrapWidthPixels — so
				// the available rect width has to be converted from UI
				// pixels back to baked-glyph pixels via /drawScale, not
				// /uniformScale. With the wrong divisor the wrap point
				// moves by (bakedSize / text.FontSize): a 16pt-on-32pt-bake
				// wrapped roughly twice as early as the rect actually
				// allowed, a 64pt-on-32pt-bake overflowed.
				cmd.WrapWidthPixels = drawScale > 0.0f
					? std::max(0.0f, (size.x - padPixels - marginPixels) / drawScale)
					: 0.0f;
			}
			cmd.SortingOrder = text.SortingOrder;
			cmd.SortingLayer = text.SortingLayer;
			cmd.DrawIndex = static_cast<std::uint32_t>(drawIndex);
			ApplyMaskClipToText(ClipForEntity(entity), cmd);
			cmd.Rotation = rect.Rotation;
			cmd.Pivot = rect.ResolvedPivot;
			cmd.SetEffects(text, uniformScale);
			auto ifIt = inputFieldTextChildren.find(entity);
			const InputFieldComponent* ifField = (ifIt != inputFieldTextChildren.end()) ? ifIt->second : nullptr;
			cmd.RichText = text.RichText && !ifField;
			if (cmd.RichText) {
				const auto& layout = TextRenderer::GetLayout(cmd);
				if (text.VAlign == TextVerticalAlignment::Top)
					cmd.Y = tr.y - marginTopWorld - layout.Top * drawScale;
				else if (text.VAlign == TextVerticalAlignment::Bottom)
					cmd.Y = bl.y + marginBottomWorld - layout.Bottom * drawScale;
				else cmd.Y = (bl.y + marginBottomWorld + tr.y - marginTopWorld) * 0.5f
					- (layout.Top + layout.Bottom) * 0.5f * drawScale;
			}
			bool clipToField = false;
			if (ifField && !ifField->Multiline) {
				cmd.X -= ifField->ScrollOffsetX;
				clipToField = true;
			}
			else if (ifField && ifField->Multiline && ifField->VerticalScrollbarEntity != entt::null) {
				// Scrollable multiline: top-anchor line 0 at the top inset and shift the block
				// up by ScrollOffsetY; clip to the field so scrolled-out rows don't spill out.
				cmd.Y = (tr.y - marginTopWorld - ascentWorld) + ifField->ScrollOffsetY;
				cmd.VAlign = TextVerticalAlignment::Top;
				clipToField = true;
			}
			if (clipToField) {
				Vec2 fieldClipMin = bl;
				Vec2 fieldClipMax = tr;
				if (cmd.HasClip) {
					fieldClipMin.x = std::max(fieldClipMin.x, cmd.ClipMin.x);
					fieldClipMin.y = std::max(fieldClipMin.y, cmd.ClipMin.y);
					fieldClipMax.x = std::min(fieldClipMax.x, cmd.ClipMax.x);
					fieldClipMax.y = std::min(fieldClipMax.y, cmd.ClipMax.y);
				}
				cmd.HasClip = true;
				cmd.ClipMin = fieldClipMin;
				cmd.ClipMax = fieldClipMax;
			}
			m_TextScratch.push_back(cmd);
		}

		// ── 4. Dropdown popups ───────────────────────────────────────
		Application* app = Application::GetInstance();
		const Vec2 mousePosition = app ? app->GetInput().GetMousePosition() : Vec2{ 0, 0 };
		Vec2 mouseUi{ mousePosition.x - halfW, halfH - mousePosition.y };
		if (worldRoot != entt::null && halfW > 0.0f && halfH > 0.0f) {
			if (!WorldUI::ProjectPointer(mvp, { mouseUi.x / halfW, mouseUi.y / halfH }, mouseUi))
				mouseUi = { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
		}
		const bool mouseHeld = app && app->GetInput().GetMouse(MouseButton::Left);

		auto resolveOptionColor = [](const DropdownComponent& dd, bool hovered, bool pressed, bool selected) -> Color {
			if (pressed && dd.OptionPressedColor.a > 0.f)  return dd.OptionPressedColor;
			if (hovered && dd.OptionHoverColor.a > 0.f)    return dd.OptionHoverColor;
			if (selected && dd.OptionSelectedColor.a > 0.f) return dd.OptionSelectedColor;
			if (dd.OptionNormalColor.a > 0.f)              return dd.OptionNormalColor;
			return dd.PopupBackgroundColor;
		};

		auto popupView = registry.view<RectTransform2DComponent, DropdownComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, rect, dd] : popupView.each()) {
			if (WorldUI::FindRoot(registry, entity) != worldRoot) continue;
			if (!dd.IsOpen || dd.Options.empty()) continue;

			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const float width = tr.x - bl.x;
			const float topOfPopup = bl.y;

			Font* dropdownFont = nullptr;
			float fontPx = 16.0f;
			if (dd.LabelEntity != entt::null && registry.valid(dd.LabelEntity)
				&& registry.all_of<TextRendererComponent>(dd.LabelEntity))
			{
				auto& labelText = registry.get<TextRendererComponent>(dd.LabelEntity);
				dropdownFont = TextRenderer::ResolveFont(labelText);
				fontPx = labelText.FontSize;
			}
			else {
				FontHandle dh = FontManager::GetDefaultFont();
				dropdownFont = FontManager::GetFont(dh);
			}
			// Option-row quads emit regardless (textureless); labels only when the font is loaded.
			const float bakedSize = (dropdownFont && dropdownFont->GetPixelSize() > 0.0f)
				? dropdownFont->GetPixelSize() : fontPx;
			const float uniformScale = rect.Scale.x;
			const float textScale = (fontPx / bakedSize) * uniformScale;
			// Rows are authored in reference-res units like the button — scale with the canvas.
			// A raw OptionRowHeight was a fixed pixel height that only matched at viewport==reference
			// (looked right in the Game view, wrong in the Scene view + standalone).
			const float rowH = dd.OptionRowHeight * uniformScale;

			const int popupDraw = ++counter;
			for (int i = 0; i < static_cast<int>(dd.Options.size()); ++i) {
				const float rowTop = topOfPopup - rowH * static_cast<float>(i);
				const float rowBottom = rowTop - rowH;
				const Vec2 rowBL{ bl.x, rowBottom };
				const Vec2 rowSize{ width, rowH };

				const bool pointerHovered = mouseUi.x >= rowBL.x && mouseUi.x <= rowBL.x + rowSize.x
					&& mouseUi.y >= rowBL.y && mouseUi.y <= rowBL.y + rowSize.y;
				const bool hovered = dd.NavigationIndex >= 0 ? i == dd.NavigationIndex : pointerHovered;
				const bool pressed = pointerHovered && mouseHeld;
				const bool selected = (i == dd.SelectedIndex);

				const Color rowColor = resolveOptionColor(dd, hovered, pressed, selected);

				const Vec2 rowCenter{ rowBL.x + rowSize.x * 0.5f, rowBL.y + rowSize.y * 0.5f };
				m_InstancesScratch.emplace_back(
					rowCenter,
					rowSize,
					0.0f,
					rowColor,
					TextureHandle{},
					static_cast<short>((popupDraw + i) & 0x7fff),
					static_cast<std::uint8_t>(10),
					static_cast<std::uint32_t>(popupDraw + i));

				if (dropdownFont && dropdownFont->IsLoaded()) {
					TextDrawCmd cmd;
					cmd.FontPtr = dropdownFont;
					cmd.Text = WidgetLocalization::Option(registry, entity, dd, static_cast<size_t>(i), Application::GetIsPlaying());
					cmd.X = rowBL.x + 8.0f * uniformScale;
					cmd.Y = rowBL.y + rowSize.y * 0.5f - fontPx * 0.35f * uniformScale;
					cmd.Scale = textScale;
					cmd.LetterSpacing = 0.0f;
					cmd.Tint = dd.OptionTextColor;
					cmd.Align = TextAlignment::Left;
					cmd.SortingOrder = static_cast<int16_t>((popupDraw + i) & 0x7fff);
					cmd.SortingLayer = 11;
					cmd.DrawIndex = static_cast<std::uint32_t>(popupDraw + i);
					m_TextScratch.push_back(cmd);
				}
			}
			counter += static_cast<int>(dd.Options.size());
		}

		// ── 4.5 Input field overlays (selection + caret) ────────────
		const float elapsedSeconds = Time::GetElapsedTime();

		// At least one logical pixel: a 1 px caret is invisible on a ~400 dpi phone.
		const Window* caretWindow = Application::GetWindow();
		const float minCaretWidth = std::max(1.0f, caretWindow ? caretWindow->GetDisplayScale() : 1.0f);

		auto inputView = registry.view<RectTransform2DComponent, InputFieldComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, fieldRect, field] : inputView.each()) {
			if (WorldUI::FindRoot(registry, entity) != worldRoot) continue;
			const bool hasSelection = field.SelectionAnchorBytePos != field.CaretBytePos;
			if (!field.IsFocused && !hasSelection) continue;

			InputFieldOverlayLayout layout = ResolveInputFieldOverlay(registry, field);
			if (!layout.Valid) continue;  // font failed to load

			const int* fieldIt = s_OrderLookup.DrawIndexOf(entity);
			const int* textIt = s_OrderLookup.DrawIndexOf(field.TextEntity);
			if (!fieldIt || !textIt) continue;

			const std::uint32_t fieldDI = static_cast<std::uint32_t>(*fieldIt);
			const std::uint32_t textDI = static_cast<std::uint32_t>(*textIt);

			// Overlays join the sorting bucket of what they sit on: with order 0 they vanished behind any
			// raised panel, e.g. a field in a popup. Selection sits over the field's image, the caret over the text.
			const auto* textSort = registry.try_get<TextRendererComponent>(field.TextEntity);
			const auto* fieldImageSort = registry.try_get<ImageComponent>(entity);
			const std::int16_t caretOrder = textSort ? textSort->SortingOrder : std::int16_t{ 0 };
			const std::uint8_t caretLayer = textSort ? textSort->SortingLayer : std::uint8_t{ 0 };
			const std::int16_t selectionOrder = fieldImageSort ? fieldImageSort->SortingOrder : caretOrder;
			const std::uint8_t selectionLayer = fieldImageSort ? fieldImageSort->SortingLayer : caretLayer;

			const UIMaskClip& fieldClip = ClipForEntity(entity);
			// Single-line fields also clip the caret/selection to the field's text rect so
			// scrolled-out glyphs and the highlight don't spill past the edges. Multiline
			// fields don't clip (they show all lines); inherited masks still apply.
			UIMaskClip fieldClipRect = fieldClip;
			if (!field.Multiline || field.VerticalScrollbarEntity != entt::null) {
				if (!fieldClipRect.HasClip) {
					fieldClipRect.HasClip = true;
					fieldClipRect.ClipMin = layout.BL;
					fieldClipRect.ClipMax = layout.TR;
				} else {
					fieldClipRect.ClipMin.x = std::max(fieldClipRect.ClipMin.x, layout.BL.x);
					fieldClipRect.ClipMin.y = std::max(fieldClipRect.ClipMin.y, layout.BL.y);
					fieldClipRect.ClipMax.x = std::min(fieldClipRect.ClipMax.x, layout.TR.x);
					fieldClipRect.ClipMax.y = std::min(fieldClipRect.ClipMax.y, layout.TR.y);
				}
			}

			// Caret/selection rows must follow the text's vertical alignment so they
			// land on the lines TextRenderer actually draws. Reproduce the text-loop
			// baseline math per alignment, then lift to the caret box's centre by the
			// same cap-height offset the Middle case bakes in. Margins are ignored to
			// match the rest of this overlay (input-field text uses zero margin).
			// Returns the caret centre Y of the first (top) line for a `lineCount` block.
			const float overlayLineHeight = (layout.FontPtr->GetLineHeight() + layout.LineSpacing) * layout.Scale;
			const float overlayCapOffset  = layout.FontSize * 0.35f;
			auto firstLineCaretCenterY = [&](int lineCount) -> float {
				const float ascentWorld  = layout.FontPtr->GetAscent()  * layout.Scale;
				const float descentWorld = layout.FontPtr->GetDescent() * layout.Scale; // negative (below baseline)
				const float blockSpan = static_cast<float>(std::max(0, lineCount - 1)) * overlayLineHeight;
				// Scrollable multiline: top-anchor + shift up by ScrollOffsetY (matches the text
				// render and ResolveInputTextLayout); per-VAlign anchoring otherwise.
				if (field.Multiline && field.VerticalScrollbarEntity != entt::null) {
					return layout.TR.y - ascentWorld + overlayCapOffset + field.ScrollOffsetY;
				}
				switch (layout.VAlign) {
				case TextVerticalAlignment::Top:
					return layout.TR.y - ascentWorld + overlayCapOffset;
				case TextVerticalAlignment::Bottom:
					return layout.BL.y - descentWorld + overlayCapOffset + blockSpan;
				case TextVerticalAlignment::Middle:
				default:
					return layout.BL.y + (layout.TR.y - layout.BL.y) * 0.5f + blockSpan * 0.5f;
				}
			};

			// ── Multiline overlay ───────────────────────────────────────
			// Visual lines come from TextRenderer's wrap (hard '\n' + soft word/char wrap),
			// so the caret/selection track the rows actually drawn. Each line steps down by
			// one line height from the alignment-anchored first line. Secret masking is
			// intentionally skipped — secret multiline is nonsensical.
			if (field.Multiline) {
				const float lineHeight = (layout.FontPtr->GetLineHeight() + layout.LineSpacing) * layout.Scale;
				const float verticalPad = 2.0f;
				const float halfHeight = layout.FontSize * 0.5f + verticalPad;

				std::vector<std::pair<int, int>> lines = InputVisualLines(layout, field.Text);

				// Anchor line 0 to match TextRenderer's per-alignment baseline; each
				// subsequent line steps down by one line height.
				const float firstCenterY = firstLineCaretCenterY(static_cast<int>(lines.size()));
				auto lineCenterY = [&](int lineIdx) {
					return firstCenterY - static_cast<float>(lineIdx) * lineHeight;
				};
				// Left edge of a line as drawn (after alignment and scroll).
				auto lineLeftX = [&](float lineW) {
					float shift = 0.0f;
					if (layout.Align == TextAlignment::Center) shift = -lineW * 0.5f;
					else if (layout.Align == TextAlignment::Right) shift = -lineW;
					return layout.OriginX + shift - field.ScrollOffsetX;
				};
				// Absolute X of the caret at a global byte offset that lies within `lineIdx` (bidi-aware).
				auto byteToAbsX = [&](int lineIdx, int byte) {
					const auto [ls, le] = lines[lineIdx];
					const float width = TextShaping::MeasureRange(*layout.FontPtr, field.Text, static_cast<size_t>(ls),
						static_cast<size_t>(le), layout.LetterSpacing, layout.Bold, layout.Direction) * layout.Scale;
					return lineLeftX(width) + TextShaping::CaretX(*layout.FontPtr, field.Text,
						{ static_cast<size_t>(ls), static_cast<size_t>(le) }, static_cast<size_t>(std::clamp(byte, ls, le)),
						layout.LetterSpacing, layout.Bold, layout.Direction) * layout.Scale;
				};

				if (hasSelection) {
					const int lo = std::min(field.SelectionAnchorBytePos, field.CaretBytePos);
					const int hi = std::max(field.SelectionAnchorBytePos, field.CaretBytePos);
					const TextShaping::SelectionMetrics metrics(*layout.FontPtr, field.Text, layout.LetterSpacing,
						layout.Bold, layout.Direction);
					std::vector<std::pair<float, float>> spans;
					for (int li = 0; li < static_cast<int>(lines.size()); ++li) {
						const auto [ls, le] = lines[li];
						const int a = std::max(lo, ls);
						const int b = std::min(hi, le);
						const bool spansNewline = hi > le; // selection continues onto the next line
						if (a > b) continue;
						if (a == b && !spansNewline) continue;
						const auto line = metrics.Measure({ static_cast<size_t>(ls), static_cast<size_t>(le) },
							static_cast<size_t>(a), static_cast<size_t>(b), spans);
						const float left = lineLeftX(line.Width * layout.Scale);
						for (auto& [x0, x1] : spans) {
							x0 = left + x0 * layout.Scale;
							x1 = left + x1 * layout.Scale;
						}
						// The line break is selected too: a small nub where the line ends in reading order.
						if (spansNewline) {
							const float end = left + line.EndCaretX * layout.Scale;
							spans.emplace_back(end, end + std::max(2.0f, layout.FontSize * 0.25f));
						}
						for (const auto& [xA, xB] : spans) {
							const float selW = std::max(0.0f, xB - xA);
							if (selW <= 0.0f) continue;
							const Vec2 selCenter{ xA + selW * 0.5f, lineCenterY(li) };
							const Vec2 selSize{ selW, halfHeight * 2.0f };
							Instance44 selInst(selCenter, selSize, 0.0f, field.SelectionColor,
								TextureHandle{}, selectionOrder, selectionLayer, fieldDI + 1u);
							ApplyMaskClipToInstance(fieldClipRect, selInst);
							m_InstancesScratch.push_back(selInst);
						}
					}
				}

				const bool caretBlinkOnMl = (field.CaretBlinkRate <= 0.0f)
					? true
					: (std::fmod(elapsedSeconds * field.CaretBlinkRate, 1.0f) < 0.5f);
				if (field.IsFocused && caretBlinkOnMl && !field.IsReadOnly) {
					int caretLine = VisualLineOfByte(lines, std::clamp(field.CaretBytePos, 0, static_cast<int>(field.Text.size())));
					caretLine = std::clamp(caretLine, 0, static_cast<int>(lines.size()) - 1);
					const float caretX = byteToAbsX(caretLine, field.CaretBytePos);
					const float caretWidth = std::max(minCaretWidth, field.CaretWidth * fieldRect.Scale.x);
					const Vec2 caretCenter{ caretX + caretWidth * 0.5f, lineCenterY(caretLine) };
					const Vec2 caretSize{ caretWidth, halfHeight * 2.0f };
					Instance44 caretInst(caretCenter, caretSize, 0.0f, field.CaretColor,
						TextureHandle{}, caretOrder, caretLayer, textDI + 1u);
					ApplyMaskClipToInstance(fieldClipRect, caretInst);
					m_InstancesScratch.push_back(caretInst);
				}
				continue;
			}

			const auto& tc = registry.get<TextRendererComponent>(field.TextEntity);
			// Secret fields draw one '*' per grapheme cluster (same mask as InputFieldEditing).
			std::string secretMaskBuffer;
			if (field.IsSecret && !field.Text.empty()) secretMaskBuffer = InputFieldEditing::MaskTextForSecret(field.Text);
			const std::string& measureText = field.IsSecret ? secretMaskBuffer : field.Text;

			auto convertByte = [&](int byteInOriginal) -> int {
				if (!field.IsSecret) return byteInOriginal;
				return InputFieldEditing::SecretMaskByte(field.Text, byteInOriginal);
			};

			const float verticalPad = 2.0f;
			const float halfHeight = layout.FontSize * 0.5f + verticalPad;
			const float centerY = firstLineCaretCenterY(1);

			const float fullLineW = TextShaping::MeasureRange(*layout.FontPtr, measureText, 0, measureText.size(),
				layout.LetterSpacing, layout.Bold, layout.Direction) * layout.Scale;
			float alignShift = 0.0f;
			if (layout.Align == TextAlignment::Center) alignShift = -fullLineW * 0.5f;
			else if (layout.Align == TextAlignment::Right) alignShift = -fullLineW;

			const float lineLeft = layout.OriginX + alignShift - field.ScrollOffsetX;
			// Visual caret position: bidi-aware, so it sits where the character is drawn in right-to-left runs.
			auto byteToAbsX = [&](int byte) {
				return lineLeft + TextShaping::CaretX(*layout.FontPtr, measureText, {}, static_cast<size_t>(convertByte(byte)),
					layout.LetterSpacing, layout.Bold, layout.Direction) * layout.Scale;
			};

			if (hasSelection) {
				const int lo = std::min(field.SelectionAnchorBytePos, field.CaretBytePos);
				const int hi = std::max(field.SelectionAnchorBytePos, field.CaretBytePos);
				// Mixed-direction text can select several visual pieces; one rect each.
				std::vector<std::pair<float, float>> spans;
				TextShaping::SelectionSpans(*layout.FontPtr, measureText, {}, static_cast<size_t>(convertByte(lo)),
					static_cast<size_t>(convertByte(hi)), layout.LetterSpacing, layout.Bold, layout.Direction, spans);
				for (const auto& [x0, x1] : spans) {
					const float selW = (x1 - x0) * layout.Scale;
					if (selW <= 0.0f) continue;
					const Vec2 selCenter{ lineLeft + x0 * layout.Scale + selW * 0.5f, centerY };
					const Vec2 selSize{ selW, halfHeight * 2.0f };
					Instance44 selInst(
						selCenter, selSize, 0.0f,
						field.SelectionColor,
						TextureHandle{},
						selectionOrder, selectionLayer,
						fieldDI + 1u);
					ApplyMaskClipToInstance(fieldClipRect, selInst);
					m_InstancesScratch.push_back(selInst);
				}
			}

			const bool caretBlinkOn = (field.CaretBlinkRate <= 0.0f)
				? true
				: (std::fmod(elapsedSeconds * field.CaretBlinkRate, 1.0f) < 0.5f);
			if (field.IsFocused && caretBlinkOn && !field.IsReadOnly) {
				const float caretX = byteToAbsX(field.CaretBytePos);
				const float caretWidth = std::max(minCaretWidth, field.CaretWidth * fieldRect.Scale.x);
				const Vec2 caretCenter{ caretX + caretWidth * 0.5f, centerY };
				const Vec2 caretSize{ caretWidth, halfHeight * 2.0f };
				Instance44 caretInst(
					caretCenter, caretSize, 0.0f,
					field.CaretColor,
					TextureHandle{},
					caretOrder, caretLayer,
					textDI + 1u);
				ApplyMaskClipToInstance(fieldClipRect, caretInst);
				m_InstancesScratch.push_back(caretInst);
			}
			(void)tc;
		}

		// ── 5. Sort image and text instances by unified key ──────────
		std::erase_if(m_InstancesScratch, [&](const Instance44& instance) { return !imageVisible(instance); });
		std::sort(m_InstancesScratch.begin(), m_InstancesScratch.end(),
			[](const Instance44& a, const Instance44& b) {
				if (a.SortingLayer != b.SortingLayer)
					return a.SortingLayer < b.SortingLayer;
				if (a.SortingOrder != b.SortingOrder)
					return a.SortingOrder < b.SortingOrder;
				return a.DrawIndex < b.DrawIndex;
			});
		std::sort(m_TextScratch.begin(), m_TextScratch.end(),
			[](const TextDrawCmd& a, const TextDrawCmd& b) {
				if (a.SortingLayer != b.SortingLayer)
					return a.SortingLayer < b.SortingLayer;
				if (a.SortingOrder != b.SortingOrder)
					return a.SortingOrder < b.SortingOrder;
				return a.DrawIndex < b.DrawIndex;
			});

		auto& state = GetState(this);
		const uint64_t currentFrame = app ? Time::GetFrameCount() : 0;
		if (currentFrame - state.LastSweepFrame >= 60 || currentFrame < state.LastSweepFrame) {
			// Canvases of unloaded scenes and removed roots free their buffers.
			state.LastSweepFrame = currentFrame;
			std::erase_if(state.Canvases, [&](const auto& entry) {
				return currentFrame - entry.second.LastFrame > 120 || entry.second.LastFrame > currentFrame;
			});
		}
		CanvasDraws& canvas = state.Canvases[{ &scene, worldRoot }];
		canvas.LastFrame = currentFrame;
		CanvasKey& key = state.KeyScratch;
		key.Tokens.clear();
		bool retain = false;
		if (overlay) {
			const auto layers = ScreenOverlay::All(scene);
			if (s_Present && m_PresentsOverlays && !Application::IsEditor()) {
				const auto* output = GameViews::CurrentOutput();
				const auto area = output ? output->Window : CameraPixels{
					int(viewportX), int(viewportY), int(viewportWidth), int(viewportHeight) };
				if (area.Width > 0 && area.Height > 0)
					for (auto it = layers.rbegin(); it != layers.rend(); ++it)
						if ((*it)->WorldRoot == worldRoot)
							s_Passes.push_back({ *it, mvp, output ? output->Camera : 0, area.X, area.Y, area.Width, area.Height });
			}
			// Without entity widgets the layers decide alone whether anything changed since the last build.
			retain = m_InstancesScratch.empty() && m_TextScratch.empty();
			for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
				if ((*it)->WorldRoot != worldRoot) continue;
				const uint64_t token = retain ? (*it)->PaintToken(2 * halfW, 2 * halfH) : 0;
				if (!token) { retain = false; break; }
				key.Tokens.push_back(token);
			}
			if (retain) {
				key.Mvp = mvp;
				key.HalfW = halfW;
				key.HalfH = halfH;
				key.Format = target.ColorFormat;
				key.HasDepth = target.HasDepth;
				key.Width = target.Width;
				key.Height = target.Height;
				key.Samples = target.SampleCount;
				key.ViewX = viewportX;
				key.ViewY = viewportY;
				key.ViewWidth = viewportWidth;
				key.ViewHeight = viewportHeight;
				key.Textures = WebGPUBackend::GetTextureRevision();
				key.Fonts = FontManager::GetFallbackRevision();
				key.Device = WebGPUBackend::GetDevice().Get();
				const bool depthTest = worldRoot != entt::null;
				if (canvas.Retained && key == canvas.Key && WebGPUSpriteResources::IsReady()
					&& (!canvas.ImagePipeline || canvas.ImagePipeline.Get() == WebGPUSpriteResources::GetSpritePipeline(target.ColorFormat,
						target.HasDepth, WebGPUSpriteResources::SpritePipelineMode::Filled, depthTest, target.SampleCount).Get())
					&& TextRenderer::IsBatchCurrent(canvas.Text, target, depthTest)) {
					RecordCanvas(target, canvas);
					return;
				}
			}
			// Screen layers paint back to front. Each numbers its draws from the same base, so later layers are
			// shifted above the earlier ones; glass on an upper layer then sees the layers below it.
			uint32_t next = 0;
			for (auto it = layers.rbegin(); it != layers.rend(); ++it) {
				auto* layer = *it;
				if (layer->WorldRoot != worldRoot) continue;
				const size_t images = m_InstancesScratch.size(), labels = m_TextScratch.size();
				layer->Paint(2 * halfW, 2 * halfH, m_InstancesScratch, m_TextScratch);
				uint32_t lowest = UINT32_MAX, highest = 0;
				for (size_t i = images; i < m_InstancesScratch.size(); ++i) {
					lowest = std::min(lowest, m_InstancesScratch[i].DrawIndex);
					highest = std::max(highest, m_InstancesScratch[i].DrawIndex);
				}
				for (size_t i = labels; i < m_TextScratch.size(); ++i) {
					lowest = std::min(lowest, m_TextScratch[i].DrawIndex);
					highest = std::max(highest, m_TextScratch[i].DrawIndex);
				}
				if (lowest != UINT32_MAX) {
					const uint32_t shift = next > lowest ? next - lowest : 0;
					if (shift) {
						for (size_t i = images; i < m_InstancesScratch.size(); ++i) m_InstancesScratch[i].DrawIndex += shift;
						for (size_t i = labels; i < m_TextScratch.size(); ++i) m_TextScratch[i].DrawIndex += shift;
					}
					next = highest + shift + 1;
				}
			}
			// Painting may itself have created textures; the ones it handed out are current from here on.
			key.Textures = WebGPUBackend::GetTextureRevision();
			key.Fonts = FontManager::GetFallbackRevision();
		}
		canvas.Retained = false;
		canvas.Draws.clear();
		canvas.Glass.clear();
		if (m_InstancesScratch.empty() && m_TextScratch.empty()) {
			return;
		}

		// ── WebGPU submit setup ──────────────────────────────────────
		if (!WebGPUSpriteResources::IsReady()) return;

		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::Queue  queue  = WebGPUBackend::GetQueue();
		if (!device || !queue) return;
		// Dawn applies every WriteBuffer of a submit before its passes run, so this call's uploads would overwrite
		// the instance and view data of passes still pending from an earlier call. Submit those first, only then.
		const bool anyCustom = std::any_of(m_InstancesScratch.begin(), m_InstancesScratch.end(),
			[](const Instance44& instance) { return instance.Material != 0; });
		if (const uint64_t serial = WebGPUBackend::GetFrameSubmitSerial();
			canvas.WriteSerial == serial || (anyCustom && state.CustomSerial == serial)) WebGPUBackend::FlushCommands();
		canvas.WriteSerial = WebGPUBackend::GetFrameSubmitSerial();
		if (anyCustom) state.CustomSerial = canvas.WriteSerial;
		if (++canvas.Builds % 60 == 0) {
			// A bind group keeps its texture alive; drop the ones the last builds did not use.
			std::erase_if(canvas.BindGroups, [&](const auto& entry) { return canvas.Builds - entry.second.LastUsed > 120; });
		}
		TextRenderer::ResetBatch(canvas.Text);

		const size_t n = m_InstancesScratch.size();
		wgpu::RenderPipeline pipeline;
		if (n > 0) {
			pipeline = WebGPUSpriteResources::GetSpritePipeline(
				target.ColorFormat, target.HasDepth, WebGPUSpriteResources::SpritePipelineMode::Filled, worldRoot != entt::null, target.SampleCount);
			if (!pipeline) {
				FNK_CORE_WARN_TAG("GuiRenderer",
					"No pipeline for color-format {} hasDepth={} — image quads skipped",
					static_cast<int>(target.ColorFormat), target.HasDepth);
				// Don't return — text might still want to render below.
			} else {
				if (!EnsureUniformBuffer(device, canvas)) return;
				queue.WriteBuffer(canvas.UniformBuffer, 0, glm::value_ptr(mvp), 64);
			}
		}

		const TextureHandle defaultTexture = TextureManager::GetDefaultTexture(DefaultTexture::Square);
		auto resolveHandle = [&](TextureHandle h) {
			return TextureManager::IsValid(h) ? h : defaultTexture;
		};
		auto resolveMaskHandle = [&](const Instance44& inst) {
			return inst.HasTextureMask && TextureManager::IsValid(inst.MaskTextureHandle)
				? inst.MaskTextureHandle
				: defaultTexture;
		};

		if (anyCustom && !state.CustomImages && !state.CustomImagesFailed) {
			state.CustomImages = std::make_unique<CustomSpriteDrawer>();
			if (!state.CustomImages->Initialize("guirenderer-custom", false)) {
				FNK_CORE_WARN_TAG("GuiRenderer", "Custom shader resources unavailable; image materials draw with the standard shader");
				state.CustomImages.reset();
				state.CustomImagesFailed = true;
			}
		}
		const bool drawCustom = anyCustom && state.CustomImages;
		if (drawCustom) {
			state.CustomImages->WriteGlobals(CustomMaterialBindings::MakeGlobals(glm::mat4(1.0f), mvp, glm::vec3(0.0f),
				target.Width, target.Height));
		}

		// A quad inside its clip needs no scissor, so quads of different containers share a draw. The scissor covers whole
		// pixels, which also frees icons snapped to pixels inside a fractional clip.
		auto& needsClip = state.NeedsClip;
		needsClip.resize(n);
		for (size_t k = 0; k < n; ++k) {
			const Instance44& inst = m_InstancesScratch[k];
			needsClip[k] = inst.HasClip;
			if (!inst.HasClip || inst.Material != 0) continue;
			const ScissorPx sc = ComputeScissor(mvp, inst.ClipMin, inst.ClipMax, target.Width, target.Height);
			if (!sc.Valid) continue;
			QuadVisibility::Clip clip = QuadVisibility::FromScissor(sc.X, sc.Y, sc.W, sc.H, viewportX, viewportY, viewportWidth, viewportHeight);
			// A hundredth of a pixel or so: rounding may put an edge that lies on the scissor's just outside.
			constexpr float k_Rounding = 1e-5f;
			clip.Min = { clip.Min.x - k_Rounding, clip.Min.y - k_Rounding };
			clip.Max = { clip.Max.x + k_Rounding, clip.Max.y + k_Rounding };
			needsClip[k] = QuadVisibility::Classify(quadCorners(inst), mvp, clip) != QuadVisibility::Visibility::Inside;
		}

		auto& imageBounds = state.ImageBounds;
		auto addPlainPhase = [&](size_t start, size_t end) {
			if (!pipeline || start >= end) return;
			size_t i = start;
			while (i < end) {
				const Instance44& first = m_InstancesScratch[i];
				const TextureHandle runHandle = resolveHandle(first.TextureHandle);
				const TextureHandle runMaskHandle = resolveMaskHandle(first);
				const uint64_t runMaterial = drawCustom ? first.Material : 0;
				size_t runEnd = i + 1;
				while (runEnd < end) {
					const Instance44& other = m_InstancesScratch[runEnd];
					if (drawCustom && other.Material != runMaterial) break;
					if (other.Blend != first.Blend) break;
					const TextureHandle h = resolveHandle(other.TextureHandle);
					if (!(h.index == runHandle.index && h.generation == runHandle.generation)) break;
					const TextureHandle maskH = resolveMaskHandle(other);
					if (!(maskH.index == runMaskHandle.index && maskH.generation == runMaskHandle.generation)) break;
					if (!ClipsEqual(needsClip[i], first.ClipMin, first.ClipMax, needsClip[runEnd], other.ClipMin, other.ClipMax)) break;
					++runEnd;
				}
				CanvasDraw draw;
				draw.First = static_cast<uint32_t>(i);
				draw.Count = static_cast<uint32_t>(runEnd - i);
				draw.HasClip = needsClip[i] != 0;
				draw.Box = imageBounds[i];
				for (size_t k = i + 1; k < runEnd; ++k) draw.Box = { std::min(draw.Box.x, imageBounds[k].x), std::min(draw.Box.y, imageBounds[k].y),
					std::max(draw.Box.z, imageBounds[k].z), std::max(draw.Box.w, imageBounds[k].w) };
				i = runEnd;
				if (draw.HasClip) {
					draw.Scissor = ComputeScissor(mvp, first.ClipMin, first.ClipMax, target.Width, target.Height);
					if (!draw.Scissor.Valid) continue;
				}
				draw.Group = ResolveBindGroup(device, canvas, runHandle, runMaskHandle);
				if (!draw.Group) continue;

				CustomSpriteDrawer::Draw custom = runMaterial != 0
					? state.CustomImages->Resolve(runMaterial, ShaderTarget::UI, target.ColorFormat, target.HasDepth, worldRoot != entt::null, target.SampleCount)
					: CustomSpriteDrawer::Draw{};
				if (custom.Pipeline) {
					draw.Pipeline = custom.Pipeline;
					draw.Custom = custom.Group;
					if (custom.Shader && custom.Shader->InstanceFloats > 0) draw.InstanceShader = custom.Shader;
				} else {
					// Add, multiply and screen quads use their own blend pipelines.
					if (first.Blend >= 1 && first.Blend <= 5)
						draw.Pipeline = WebGPUSpriteResources::GetSpritePipeline(target.ColorFormat, target.HasDepth,
							WebGPUSpriteResources::SpritePipelineMode(std::uint8_t(WebGPUSpriteResources::SpritePipelineMode::Additive) + first.Blend - 1),
							worldRoot != entt::null, target.SampleCount);
					if (!draw.Pipeline) draw.Pipeline = pipeline;
				}
				canvas.Draws.push_back(std::move(draw));
			}
		};

		// Glass quads read what is drawn so far, so they split the image phase; each run of them is drawn by GlassPass.
		auto addGlass = [&](size_t start, size_t end) {
			uint32_t vpX = 0, vpY = 0, vpW = target.Width, vpH = target.Height;
			WebGPUBackend::GetCachedViewport(vpX, vpY, vpW, vpH);
			auto toPixel = [&](glm::vec2 p) {
				const glm::vec4 c = mvp * glm::vec4(p.x, p.y, 0.0f, 1.0f);
				const float w = c.w != 0.0f ? c.w : 1.0f;
				return glm::vec2(vpX + (c.x / w * .5f + .5f) * vpW, vpY + (.5f - c.y / w * .5f) * vpH);
			};
			// A run of glass draws is one batch, so shapes melt across containers; each keeps its own clip, and the
			// batch is scissored to their union.
			std::vector<GlassPass::Shape> shapes;
			size_t i = start;
			while (i < end) {
				shapes.clear();
				float ux0 = 1e9f, uy0 = 1e9f, ux1 = -1e9f, uy1 = -1e9f;
				size_t j = i;
				for (; j < end; ++j) {
					const auto& inst = m_InstancesScratch[j];
					glm::vec4 clipPx{ 0.0f, 0.0f, float(target.Width), float(target.Height) };
					if (inst.HasClip) {
						const ScissorPx sc = ComputeScissor(mvp, inst.ClipMin, inst.ClipMax, target.Width, target.Height);
						if (!sc.Valid) continue;
						clipPx = { float(sc.X), float(sc.Y), float(sc.X + sc.W), float(sc.Y + sc.H) };
					}
					ux0 = std::min(ux0, clipPx.x); uy0 = std::min(uy0, clipPx.y); ux1 = std::max(ux1, clipPx.z); uy1 = std::max(uy1, clipPx.w);
					const glm::vec2 center(inst.Position.x, inst.Position.y);
					const glm::vec2 axisX(std::cos(inst.Rotation) * inst.Scale.x * .5f, std::sin(inst.Rotation) * inst.Scale.x * .5f);
					const glm::vec2 axisY(-std::sin(inst.Rotation) * inst.Scale.y * .5f, std::cos(inst.Rotation) * inst.Scale.y * .5f);
					const glm::vec2 c = toPixel(center), u = toPixel(center + axisX) - c, v = toPixel(center + axisY) - c;
					GlassPass::Shape shape;
					shape.Center = c;
					shape.Half = { glm::length(u), glm::length(v) };
					shape.Rotation = std::atan2(u.y, u.x);
					// Output pixels to target pixels, for views drawn scaled.
					const float unit = inst.Scale.x > 0 ? shape.Half.x / (inst.Scale.x * .5f) : 1.0f;
					shape.Corner = inst.GlassCorner * unit;
					shape.Blur = inst.GlassBlur * unit;
					// The bend stays a rim: on a thin shape a strong refraction would otherwise bend its whole inside.
					shape.Refraction = std::min(inst.GlassRefraction * unit, std::min(shape.Half.x, shape.Half.y) * 0.6f);
					shape.Opacity = inst.GlassOpacity;
					shape.Merge = inst.GlassMerge && !inst.GlassFilter;
					if (inst.GlassCorners[0] >= 0.0f)
						shape.Corners = glm::vec4(inst.GlassCorners[0], inst.GlassCorners[1], inst.GlassCorners[2], inst.GlassCorners[3]) * unit;
					shape.Filter = inst.GlassFilter;
					shape.Sweep = inst.GlassSweep;
					shape.SweepPhase = inst.SweepPhase;
					shape.SweepWidth = inst.SweepWidth * unit;
					shape.SweepTail = { inst.SweepTail.r, inst.SweepTail.g, inst.SweepTail.b, inst.SweepTail.a };
					std::copy(std::begin(inst.GlassMatrix), std::end(inst.GlassMatrix), shape.Matrix.begin());
					if (TextureManager::IsValid(inst.GlassMask)) {
						if (Texture2D* mask = TextureManager::GetTexture(inst.GlassMask); mask && mask->IsValid()) {
							const auto lookup = WebGPUBackend::LookupTexture2D(mask->GetHandle());
							if (lookup.Valid && lookup.View) {
								shape.Mask = lookup.View;
								shape.MaskRange = inst.GlassMaskRange * unit;
							}
						}
					}
					// The color's alpha is how strongly it tints what shows through.
					shape.Tint = { inst.Color.r, inst.Color.g, inst.Color.b, inst.Color.a };
					shape.Clip = clipPx;
					shapes.push_back(shape);
				}
				if (!shapes.empty() && ux1 > ux0 && uy1 > uy0) {
					const GlassPass::Scissor scissor{ uint32_t(ux0), uint32_t(uy0), uint32_t(ux1 - ux0), uint32_t(uy1 - uy0) };
					CanvasDraw draw;
					draw.Type = CanvasDraw::Kind::Glass;
					draw.First = static_cast<uint32_t>(canvas.Glass.size());
					canvas.Glass.push_back({ shapes, scissor });
					canvas.Draws.push_back(std::move(draw));
				}
				i = j;
			}
		};
		auto addImagePhase = [&](size_t start, size_t end) {
			size_t i = start;
			while (i < end) {
				const bool glass = m_InstancesScratch[i].GlassBlur >= 0.0f;
				size_t j = i + 1;
				while (j < end && (m_InstancesScratch[j].GlassBlur >= 0.0f) == glass) ++j;
				if (glass) addGlass(i, j);
				else addPlainPhase(i, j);
				i = j;
			}
		};

		auto addTextPhase = [&](size_t start, size_t end) {
			if (!m_TextRenderer || start >= end) return;
			const size_t firstRun = canvas.Text.Runs.size();
			if (!m_TextRenderer->AppendBatch(canvas.Text, { m_TextScratch.data() + start, end - start }, mvp, target, worldRoot != entt::null)) return;
			for (size_t i = firstRun; i < canvas.Text.Runs.size(); ++i) {
				const auto& run = canvas.Text.Runs[i];
				if (!run.Group) continue;
				CanvasDraw draw;
				draw.Type = CanvasDraw::Kind::Text;
				draw.HasClip = run.HasClip;
				draw.Scissor = run.Scissor;
				draw.First = static_cast<uint32_t>(run.VertexStart);
				draw.Count = static_cast<uint32_t>(run.VertexCount);
				draw.Pipeline = canvas.Text.Pipeline;
				draw.Group = run.Group;
				draw.Box = run.Box;
				canvas.Draws.push_back(std::move(draw));
			}
		};

		// ── Merge walk: segments of images, then their text ──────────
		// Paint order interleaves images and text (a button's box, then its label), and every switch between them costs
		// a pipeline, buffers and a draw. A segment is a run of the merged order drawn as all its images, then all its text; an image may join
		// only if it overlaps none of the segment's earlier text, so the result looks the same as strict order. Glass
		// reads what is already drawn, so it joins only before any of the segment's text. `<=` prefers images so text
		// at equal DrawIndex renders behind.
		auto imgKey = [&](size_t k) {
			const auto& inst = m_InstancesScratch[k];
			return std::make_tuple(inst.SortingLayer, inst.SortingOrder, inst.DrawIndex);
		};
		auto txtKey = [&](size_t k) {
			const auto& cmd = m_TextScratch[k];
			return std::make_tuple(cmd.SortingLayer, cmd.SortingOrder, cmd.DrawIndex);
		};

		const size_t nTxt = m_TextScratch.size();
		constexpr float k_Huge = 3.0e38f;
		const glm::vec4 everywhere{ -k_Huge, -k_Huge, k_Huge, k_Huge };
		auto clipped = [](glm::vec4 box, bool hasClip, const Vec2& clipMin, const Vec2& clipMax) {
			if (!hasClip) return box;
			return glm::vec4(std::max(box.x, std::min(clipMin.x, clipMax.x)), std::max(box.y, std::min(clipMin.y, clipMax.y)),
				std::min(box.z, std::max(clipMin.x, clipMax.x)), std::min(box.w, std::max(clipMin.y, clipMax.y)));
		};
		const bool batch = n > 0 && nTxt > 0;
		auto& textBounds = state.TextBounds;
		glm::vec4 all{ k_Huge, k_Huge, -k_Huge, -k_Huge };
		auto grow = [&](const glm::vec4& box) {
			if (box.x >= box.z || box.y >= box.w || box.x <= -k_Huge || box.z >= k_Huge) return;
			all = { std::min(all.x, box.x), std::min(all.y, box.y), std::max(all.z, box.z), std::max(all.w, box.w) };
		};
		imageBounds.resize(n);
		{
			for (size_t k = 0; k < n; ++k) {
				const Instance44& inst = m_InstancesScratch[k];
				// Custom vertex shaders can move geometry anywhere.
				if (inst.Material != 0) { imageBounds[k] = everywhere; continue; }
				const float c = std::cos(inst.Rotation), s = std::sin(inst.Rotation);
				float x0 = k_Huge, y0 = k_Huge, x1 = -k_Huge, y1 = -k_Huge;
				for (const float cx : { -0.5f, 0.5f }) {
					for (const float cy : { -0.5f, 0.5f }) {
						const float x = cx * inst.Scale.x, y = cy * inst.Scale.y + x * inst.Shear;
						const float px = inst.Position.x + c * x - s * y, py = inst.Position.y + s * x + c * y;
						x0 = std::min(x0, px); y0 = std::min(y0, py); x1 = std::max(x1, px); y1 = std::max(y1, py);
					}
				}
				imageBounds[k] = clipped({ x0, y0, x1, y1 }, inst.HasClip, inst.ClipMin, inst.ClipMax);
				grow(imageBounds[k]);
			}
		}
		if (batch) {
			textBounds.resize(nTxt);
			for (size_t k = 0; k < nTxt; ++k) {
				const TextDrawCmd& cmd = m_TextScratch[k];
				if (!cmd.FontPtr || cmd.Text.empty()) { textBounds[k] = { 0, 0, 0, 0 }; continue; }
				const auto& layout = TextRenderer::GetLayout(cmd);
				if (layout.Glyphs.empty()) { textBounds[k] = { 0, 0, 0, 0 }; continue; }
				// The layout box as EmitText places it, grown by effects and a filtering margin.
				const float pad = cmd.OutlineWidth + std::max(std::abs(cmd.ShadowOffset.x), std::abs(cmd.ShadowOffset.y)) + 2.0f * std::abs(cmd.Scale) + 1.0f;
				const float c = std::cos(cmd.Rotation), s = std::sin(cmd.Rotation);
				float x0 = k_Huge, y0 = k_Huge, x1 = -k_Huge, y1 = -k_Huge;
				for (const float lx : { layout.Min.x, layout.Max.x }) {
					for (const float ly : { layout.Min.y, layout.Max.y }) {
						float px = cmd.X + lx * cmd.Scale, py = cmd.Y + ly * cmd.Scale;
						if (cmd.Rotation != 0.0f) {
							const float dx = px - cmd.Pivot.x, dy = py - cmd.Pivot.y;
							px = cmd.Pivot.x + c * dx - s * dy;
							py = cmd.Pivot.y + s * dx + c * dy;
						}
						x0 = std::min(x0, px); y0 = std::min(y0, py); x1 = std::max(x1, px); y1 = std::max(y1, py);
					}
				}
				textBounds[k] = clipped({ x0 - pad, y0 - pad, x1 + pad, y1 + pad }, cmd.HasClip, cmd.ClipMin, cmd.ClipMax);
				grow(textBounds[k]);
			}
		}
		// A coarse grid answers "may this touch the segment's text?"; a hit is confirmed against the text boxes.
		constexpr int k_Cells = 96;
		const bool gridded = batch && all.x < all.z && all.y < all.w;
		const float cellW = gridded ? (all.z - all.x) / k_Cells : 1.0f, cellH = gridded ? (all.w - all.y) / k_Cells : 1.0f;
		auto& grid = state.TextGrid;
		if (gridded && grid.size() != size_t(k_Cells) * k_Cells) grid.assign(size_t(k_Cells) * k_Cells, 0);
		auto cells = [&](const glm::vec4& box, int& cx0, int& cy0, int& cx1, int& cy1) {
			cx0 = std::clamp(int((std::max(box.x, all.x) - all.x) / cellW), 0, k_Cells - 1);
			cy0 = std::clamp(int((std::max(box.y, all.y) - all.y) / cellH), 0, k_Cells - 1);
			cx1 = std::clamp(int((std::min(box.z, all.z) - all.x) / cellW), 0, k_Cells - 1);
			cy1 = std::clamp(int((std::min(box.w, all.w) - all.y) / cellH), 0, k_Cells - 1);
		};
		auto& segmentTexts = state.SegmentTexts;
		auto overlapsSegmentText = [&](size_t image) {
			if (segmentTexts.empty()) return false;
			const glm::vec4& box = imageBounds[image];
			if (box.x >= box.z || box.y >= box.w) return false;
			if (box.x > -k_Huge && box.z < k_Huge && gridded) {
				int cx0, cy0, cx1, cy1;
				cells(box, cx0, cy0, cx1, cy1);
				bool hit = false;
				for (int y = cy0; y <= cy1 && !hit; ++y)
					for (int x = cx0; x <= cx1 && !hit; ++x)
						hit = grid[size_t(y) * k_Cells + x] == state.GridStamp;
				if (!hit) return false;
			}
			for (const uint32_t t : segmentTexts) {
				const glm::vec4& other = textBounds[t];
				if (box.x < other.z && other.x < box.z && box.y < other.w && other.y < box.w) return true;
			}
			return false;
		};
		auto addSegmentText = [&](size_t text) {
			const glm::vec4& box = textBounds[text];
			if (box.x >= box.z || box.y >= box.w) return;
			segmentTexts.push_back(uint32_t(text));
			if (!gridded) return;
			int cx0, cy0, cx1, cy1;
			cells(box, cx0, cy0, cx1, cy1);
			for (int y = cy0; y <= cy1; ++y)
				for (int x = cx0; x <= cx1; ++x)
					grid[size_t(y) * k_Cells + x] = state.GridStamp;
		};

		size_t imgPos = 0;
		size_t txtPos = 0;
		while (imgPos < n || txtPos < nTxt) {
			const size_t imgStart = imgPos, txtStart = txtPos;
			segmentTexts.clear();
			if (++state.GridStamp == 0) {
				std::fill(grid.begin(), grid.end(), 0u);
				state.GridStamp = 1;
			}
			while (imgPos < n || txtPos < nTxt) {
				bool drawImage;
				if (imgPos >= n)        drawImage = false;
				else if (txtPos >= nTxt) drawImage = true;
				else drawImage = imgKey(imgPos) <= txtKey(txtPos);

				if (drawImage) {
					const bool started = imgPos > imgStart || txtPos > txtStart;
					if (started) {
						if (m_InstancesScratch[imgPos].GlassBlur >= 0.0f ? txtPos > txtStart : overlapsSegmentText(imgPos)) break;
					}
					++imgPos;
				} else {
					if (batch) addSegmentText(txtPos);
					++txtPos;
				}
			}
			addImagePhase(imgStart, imgPos);
			addTextPhase(txtStart, txtPos);
		}

		GroupDraws(state, canvas);
		if (const size_t count = state.ImageOrder.size(); count > 0) {
			if (!EnsureInstanceBuffer(device, canvas, static_cast<uint32_t>(count))) return;
			state.EncodedScratch.resize(count);
			for (size_t k = 0; k < count; ++k) {
				const Instance44& instance = m_InstancesScratch[state.ImageOrder[k]];
				WebGPUSpriteResources::EncodeInstance44(instance, state.EncodedScratch[k]);
				if (s_ArcByDrawIndex.empty()) continue;
				if (const auto arc = s_ArcByDrawIndex.find(instance.DrawIndex); arc != s_ArcByDrawIndex.end()) {
					// UI arcs reuse the UV payload; ordinary sprites keep the shared instance layout.
					state.EncodedScratch[k].Rot[3] = 1.0f;
					std::memcpy(state.EncodedScratch[k].Uv, glm::value_ptr(arc->second), sizeof(float) * 4);
				}
			}
			queue.WriteBuffer(canvas.InstanceBuffer, 0, state.EncodedScratch.data(),
				count * sizeof(WebGPUSpriteResources::SpriteInstance));
			s_EncodedInstanceValues.clear();
			for (const CanvasDraw& draw : canvas.Draws) {
				if (draw.Type != CanvasDraw::Kind::Image || !draw.InstanceShader) continue;
				s_EncodedInstanceValues.resize(count);
				const Material* material = MaterialLibrary::Get(m_InstancesScratch[state.ImageOrder[draw.First]].Material);
				const glm::vec4 shared = material ? PackInstanceValues(*material, *draw.InstanceShader) : glm::vec4(0.0f);
				for (uint32_t k = draw.First; k < draw.First + draw.Count; ++k) {
					s_EncodedInstanceValues[k] = shared;
					if (const uint32_t own = m_InstancesScratch[state.ImageOrder[k]].InstanceValues) {
						ApplyInstanceValues(*draw.InstanceShader, *s_InstanceValues[own - 1], s_EncodedInstanceValues[k]);
					}
				}
			}
			if (!s_EncodedInstanceValues.empty()) {
				if (!EnsureInstanceValuesBuffer(device, canvas, static_cast<uint32_t>(count))) return;
				queue.WriteBuffer(canvas.InstanceValuesBuffer, 0, s_EncodedInstanceValues.data(), count * sizeof(glm::vec4));
			}
		}
		if (!TextRenderer::UploadBatch(canvas.Text, mvp))
			std::erase_if(canvas.Draws, [](const CanvasDraw& draw) { return draw.Type == CanvasDraw::Kind::Text; });
		canvas.ImagePipeline = pipeline;
		canvas.Retained = retain && !anyCustom && (n == 0 || pipeline);
		if (canvas.Retained) std::swap(canvas.Key, key);
		RecordCanvas(target, canvas);
		// No flush here: the next build that writes this canvas's buffers in the same submit flushes first (see WriteSerial).
	}

}  // namespace Funke
