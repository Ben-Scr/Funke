#define FUNKE_UI_BUILD
#include "FunkeUI.hpp"
#include "Bridge.hpp"
#include "Canvas.hpp"
#include "PathShape.hpp"
#include "RoundedPixels.hpp"
#include "ScreenProjection.hpp"
#include "Core/Time.hpp"
#include "Core/Application.hpp"
#include "Core/FileDrop.hpp"
#include "Core/Input.hpp"
#include "Core/Platform.hpp"
#include "Core/Platform/Accessibility.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Components/Tags.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptEntityReference.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Core/Window.hpp"
#include "Graphics/Instance44.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Text/FontGlyphRaster.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Gui/UIWindow.hpp"
#include "Packages/PackageApi.hpp"
#include "Graphics/MaskSlice.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/SceneExtensions.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <chrono>
#include <future>
#include <cstring>
#include <string>
#include <functional>
#include <list>
#include <limits>
#include <unordered_map>

namespace Funke::UI {
	namespace {
		template<bool Rich>
		float MeasureLabel(std::string_view text, float size) {
			auto* font = FontManager::GetFont(FontManager::GetDefaultFont());
			if (!font || !font->IsLoaded() || !font->GetPixelSize()) return size * .6f * text.size();
			return TextRenderer::MeasureNaturalSize(*font, text, 0, 0, Rich, size).x * size / font->GetPixelSize();
		}
		Color Unpack(uint32_t c) {
			return { (c >> 24) / 255.f, ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f };
		}
		struct CachedTexture {
			TextureHandle Handle;
			bool Visible = false;
		};
		int CaretBoundary(std::string_view text, int pos, bool forward) {
			return forward ? InputFieldEditing::NextCaretStop(text, pos) : InputFieldEditing::PrevCaretStop(text, pos);
		}

#if defined(FNK_PLATFORM_WINDOWS)
		constexpr auto k_Adapter = ScreenReaderAdapter::WindowsMSAA;
#elif defined(FNK_PLATFORM_ANDROID)
		constexpr auto k_Adapter = ScreenReaderAdapter::Android;
#elif defined(FNK_PLATFORM_IOS)
		constexpr auto k_Adapter = ScreenReaderAdapter::VoiceOver;
#else
		constexpr auto k_Adapter = ScreenReaderAdapter::None;
#endif
		void DispatchReader(bool enabled);

		// White coverage masks for rounded corners in output pixels, shared by every canvas. The texture holds
		// all four corners; straight edges cover whole pixels and are drawn as plain quads.
		std::unordered_map<uint32_t, uint64_t> s_Shapes;
		uint64_t ShapeMask(int radius, int stroke) {
			const uint32_t key = uint32_t(radius) << 16 | uint32_t(stroke);
			if (auto it = s_Shapes.find(key); it != s_Shapes.end()) return it->second;
			const int corner = std::max(radius, stroke), size = corner * 2;
			const int inner = std::max(radius - stroke, 0);
			std::vector<uint8_t> rgba(size_t(size) * size * 4, 255);
			for (int y = 0; y < corner; ++y) {
				for (int x = 0; x < corner; ++x) {
					float cover = RoundedPixels::Coverage(x, y, radius);
					if (stroke) cover -= RoundedPixels::Coverage(x - stroke, y - stroke, inner);
					const auto alpha = uint8_t(cover * 255 + .5f);
					const int right = size - 1 - x, bottom = size - 1 - y;
					rgba[(y * size + x) * 4 + 3] = rgba[(y * size + right) * 4 + 3] = alpha;
					rgba[(bottom * size + x) * 4 + 3] = rgba[(bottom * size + right) * 4 + 3] = alpha;
				}
			}
			// A failed upload is cached as zero so it is not retried every frame.
			const auto id = TextureManager::CreateRuntimeTexture(size, size, rgba.data(), Filter::Bilinear);
			s_Shapes.emplace(key, id);
			return id;
		}
		// Soft shadow coverage: a rounded rect of `radius` blurred over `blur` pixels on each side of its edge,
		// laid out like ShapeMask with the original edge `blur` pixels in from the texture border.
		std::unordered_map<uint32_t, uint64_t> s_Shadows;
		uint64_t ShadowMask(int radius, int blur) {
			const uint32_t key = uint32_t(radius) << 16 | uint32_t(blur);
			if (auto it = s_Shadows.find(key); it != s_Shadows.end()) return it->second;
			const int corner = radius + 2 * blur, size = corner * 2;
			auto inside = [](float x, float y, float r) {
				return x < r && y < r ? r - std::hypot(r - x, r - y) : std::min(x, y);
			};
			std::vector<uint8_t> rgba(size_t(size) * size * 4, 255);
			for (int y = 0; y < size; ++y) {
				for (int x = 0; x < size; ++x) {
					const float px = std::min(x + .5f, size - x - .5f) - blur, py = std::min(y + .5f, size - y - .5f) - blur;
					const float t = std::clamp((inside(px, py, float(radius)) + blur) / (2.f * blur), 0.f, 1.f);
					rgba[(size_t(y) * size + x) * 4 + 3] = uint8_t(t * t * (3 - 2 * t) * 255 + .5f);
				}
			}
			const auto id = TextureManager::CreateRuntimeTexture(size, size, rgba.data(), Filter::Bilinear);
			s_Shadows.emplace(key, id);
			return id;
		}
		// Whether a canvas on screen draws this texture. A retained canvas does not touch the caches below while it stays
		// the same, so they ask before freeing an entry that looks unused.
		bool Shown(uint64_t texture);
		// 2x2 color textures: bilinear filtering across them is an exact linear gradient at any angle. Keyed by the
		// colors, the angle and the widget's aspect; entries unused for a while are freed.
		struct GradientEntry { uint64_t Id = 0, Used = 0; };
		std::unordered_map<uint64_t, GradientEntry> s_Gradients;
		uint64_t s_PaintFrame = 0;
		uint64_t GradientTexture(uint32_t from, uint32_t to, float angle, float aspect) {
			const auto degrees = int32_t(std::lround(std::fmod(angle, 360.f) * 2));
			const auto shape = int32_t(std::lround(std::log2(std::clamp(aspect, 1e-3f, 1e3f)) * 32));
			const uint64_t key = (uint64_t(from) * 0x9e3779b97f4a7c15ull) ^ (uint64_t(to) << 21) ^ (uint64_t(uint32_t(degrees)) << 7)
				^ (uint64_t(uint32_t(shape)) * 0xbf58476d1ce4e5b9ull);
			auto& entry = s_Gradients[key];
			entry.Used = s_PaintFrame;
			if (entry.Id) return entry.Id;
			const float radians = angle * 3.14159265f / 180.f, dx = std::cos(radians), dy = std::sin(radians);
			const float w = std::clamp(aspect, 1e-3f, 1e3f);
			const float corners[4][2] = { { 0, 0 }, { w, 0 }, { 0, 1 }, { w, 1 } };
			float lo = 1e9f, hi = -1e9f, along[4];
			for (int i = 0; i < 4; ++i) {
				along[i] = corners[i][0] * dx + corners[i][1] * dy;
				lo = std::min(lo, along[i]);
				hi = std::max(hi, along[i]);
			}
			uint8_t rgba[16];
			for (int i = 0; i < 4; ++i) {
				const float t = hi > lo ? (along[i] - lo) / (hi - lo) : 0.f;
				for (int c = 0; c < 4; ++c) {
					const float a = float((from >> (24 - 8 * c)) & 255), b = float((to >> (24 - 8 * c)) & 255);
					rgba[i * 4 + c] = uint8_t(a + (b - a) * t + .5f);
				}
			}
			entry.Id = TextureManager::CreateRuntimeTexture(2, 2, rgba, Filter::Bilinear);
			return entry.Id;
		}
		// 64x64 radial ramp from the center to the corners' inscribed ellipse; stretched over any box.
		uint64_t RadialTexture(uint32_t from, uint32_t to) {
			const uint64_t key = (uint64_t(from) * 0xc2b2ae3d27d4eb4full) ^ (uint64_t(to) << 13) ^ 0x5bd1e995ull;
			auto& entry = s_Gradients[key];
			entry.Used = s_PaintFrame;
			if (entry.Id) return entry.Id;
			constexpr int size = 64;
			std::vector<uint8_t> rgba(size * size * 4);
			for (int y = 0; y < size; ++y)
				for (int x = 0; x < size; ++x) {
					const float t = std::min(1.f, std::hypot((x + .5f) / (size * .5f) - 1, (y + .5f) / (size * .5f) - 1));
					for (int c = 0; c < 4; ++c) {
						const float a = float((from >> (24 - 8 * c)) & 255), b = float((to >> (24 - 8 * c)) & 255);
						rgba[(size_t(y) * size + x) * 4 + c] = uint8_t(a + (b - a) * t + .5f);
					}
				}
			entry.Id = TextureManager::CreateRuntimeTexture(size, size, rgba.data(), Filter::Bilinear);
			return entry.Id;
		}
		// Rasterized path shapes, keyed by everything that changes their pixels. Shapes unused for a while are freed,
		// sooner once they hold a lot of memory (live charts make a new shape whenever their data changes).
		// A mostly empty shape keeps only the tiles that hold ink: Cells lists them and the texture is their sheet.
		struct PathEntry {
			uint64_t Id = 0; int Used = 0; size_t Bytes = 0;
			int Width = 0, Height = 0, ShapeWidth = 0, ShapeHeight = 0, Columns = 0;
			std::vector<PathShape::Tile> Cells;
		};
		std::unordered_map<uint64_t, PathEntry> s_Paths;
		size_t s_PathBytes = 0;
		uint64_t Mix64(uint64_t h, uint64_t v) { return (h ^ (v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2))) * 0xbf58476d1ce4e5b9ull; }
		uint64_t Bits(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
		// The draw's shape in a texture of `width` x `height` pixels whose top left is (left, top) in the draw's own
		// output pixels; `unit` is output pixels per canvas unit.
		// A rounded box as path data in pixels, for boxes drawn through the path rasterizer (gradient stops, inner shadows).
		std::string RoundedBox(float w, float h, float r) {
			r = std::clamp(r, 0.f, std::min(w, h) * .5f);
			char text[320];
			if (r <= 0) std::snprintf(text, sizeof(text), "M0 0H%.3fV%.3fH0Z", w, h);
			else std::snprintf(text, sizeof(text), "M%.3f 0H%.3fA%.3f %.3f 0 0 1 %.3f %.3fV%.3fA%.3f %.3f 0 0 1 %.3f %.3fH%.3fA%.3f %.3f 0 0 1 0 %.3fV%.3fA%.3f %.3f 0 0 1 %.3f 0Z",
				r, w - r, r, r, w, r, h - r, r, r, w - r, h, r, r, r, h - r, r, r, r, r);
			return text;
		}
		// How a path draw is rasterized: its colors, a blurred shadow, an inner shadow, or a distance field for glass.
		enum class PathMode : uint64_t { Paint, Shadow, Inset, Glass };
		PathMode ModeOf(const Draw& draw) {
			return draw.Inset ? PathMode::Inset : (draw.Backdrop > 0 || draw.Refraction > 0) ? PathMode::Glass
				: draw.Blur > 0 ? PathMode::Shadow : PathMode::Paint;
		}
		// Distance range of a glass path's field in output pixels: as far as its lens bends.
		int GlassRange(const Draw& draw, float unit) { return std::clamp(int(std::ceil(draw.Refraction * unit * 1.2f)), 3, 32); }
		// Everything a path raster needs, owned, so it can run on a worker thread.
		struct PathRequest {
			std::string Text, Stops;
			PathMode Mode = PathMode::Paint;
			PathShape::Style Style;
			float Sx = 1, Sy = 1, Ox = 0, Oy = 0, InsetX = 0, InsetY = 0, Blur = 0, Range = 0;
			int Width = 0, Height = 0;
			// The caller can draw the shape in tiles.
			bool Tiled = false;
			// Memory of an earlier large shape: getting fresh pages for each costs more than filling them.
			std::vector<uint8_t> Buffer;
		};
		struct PathPixels {
			std::vector<uint8_t> Rgba;
			int Width = 0, Height = 0, ShapeWidth = 0, ShapeHeight = 0, Columns = 0;
			std::vector<PathShape::Tile> Cells;
		};
		std::vector<uint8_t> s_PathBuffer;
		PathPixels RenderPath(PathRequest& r) {
			PathShape::Outline outline;
			PathShape::Parse(r.Text, outline, .2f / std::max(std::max(r.Sx, r.Sy), 1e-4f));
			PathShape::Style style = r.Style;
			if (!r.Stops.empty()) PathShape::ParseStops(r.Stops, style.Stops);
			if (r.Tiled) {
				PathShape::Tiles tiles;
				if (PathShape::RasterizeTiles(outline, style, r.Sx, r.Sy, r.Ox, r.Oy, r.Width, r.Height, .6f, tiles)) {
					if (tiles.Cells.empty()) return { std::vector<uint8_t>(4, 0), 1, 1, r.Width, r.Height };
					return { std::move(tiles.Rgba), tiles.Width, tiles.Height, r.Width, r.Height, tiles.Columns, std::move(tiles.Cells) };
				}
			}
			std::vector<uint8_t> rgba = std::move(r.Buffer);
			PathShape::Rasterize(outline, style, r.Sx, r.Sy, r.Ox, r.Oy, r.Width, r.Height, rgba);
			if (r.Mode == PathMode::Shadow) PathShape::BlurAlpha(rgba, r.Width, r.Height, r.Blur);
			else if (r.Mode == PathMode::Inset || r.Mode == PathMode::Glass) {
				std::vector<uint8_t> coverage(size_t(r.Width) * r.Height);
				for (size_t i = 0; i < coverage.size(); ++i) coverage[i] = rgba[i * 4 + 3];
				if (r.Mode == PathMode::Inset) PathShape::InnerShadow(coverage, r.Width, r.Height, r.InsetX, r.InsetY, r.Blur, rgba);
				else PathShape::DistanceField(coverage, r.Width, r.Height, r.Range, rgba);
			}
			return { std::move(rgba), r.Width, r.Height, r.Width, r.Height };
		}
		uint64_t StorePath(uint64_t key, PathPixels&& pixels) {
			const auto id = TextureManager::CreateRuntimeTexture(pixels.Width, pixels.Height, pixels.Rgba.data(), Filter::Bilinear);
			s_Paths[key] = { id, Time::GetFrameCount(), pixels.Rgba.size(), pixels.Width, pixels.Height,
				pixels.ShapeWidth, pixels.ShapeHeight, pixels.Columns, std::move(pixels.Cells) };
			s_PathBytes += pixels.Rgba.size();
			if (pixels.Rgba.size() >= (1u << 20) && pixels.Rgba.capacity() <= (32u << 20)) s_PathBuffer = std::move(pixels.Rgba);
			return id;
		}
		// A widget whose shape keeps changing (a morphing path, a live chart) is rasterized on a worker thread while
		// its previous texture stays on screen, so the frame does not wait for it. One job per widget and draw kind.
		struct PathJob { uint64_t Key = 0, Scope = 0; std::future<PathPixels> Result; };
		std::unordered_map<uint64_t, PathJob> s_PathJobs;
		// The texture a widget showed last, valid only within one showing of its canvas: keys repeat between canvases,
		// and what a canvas showed before it was hidden is no stand-in for what it shows now.
		struct OwnerShape { uint64_t Key = 0, Scope = 0; };
		std::unordered_map<uint64_t, OwnerShape> s_OwnerShapes;
		uint64_t s_PathHost = 0, s_PathScope = 0;
		// Storing a finished shape moves the texture revision on, which makes a retained canvas paint again and show it.
		void FinishPathJobs() {
			for (auto it = s_PathJobs.begin(); it != s_PathJobs.end();) {
				if (it->second.Result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) { ++it; continue; }
				auto pixels = it->second.Result.get();
				if (!s_Paths.contains(it->second.Key)) StorePath(it->second.Key, std::move(pixels));
				s_OwnerShapes[it->first] = { it->second.Key, it->second.Scope };
				it = s_PathJobs.erase(it);
			}
		}
		uint64_t PathTexture(const Draw& draw, float unit, float sx, float sy, float left, float top, int width, int height,
			const PathEntry** tiles = nullptr) {
			// Positions and scales are rounded, so a shape that moves keeps its texture despite float noise in its view.
			auto fine = [](float v) { return uint64_t(std::llround(double(v) * 256)); };
			const PathMode mode = ModeOf(draw);
			// Shadows, inner shadows and glass need only the shape's coverage, in white.
			const bool shadow = mode != PathMode::Paint;
			const bool tiled = tiles && !shadow && size_t(width) * height >= 65536;
			auto show = [&](const PathEntry& entry) { if (tiles) *tiles = &entry; return entry.Id; };
			const uint64_t fill = shadow ? uint64_t(draw.Color != 0) : draw.Color, line = shadow ? uint64_t(draw.Stroke != 0) : draw.Stroke;
			uint64_t key = std::hash<std::string_view>{}(draw.Text);
			for (uint64_t v : { uint64_t(mode), uint64_t(std::hash<std::string_view>{}(draw.Stops)), fine(draw.InsetX * unit), fine(draw.InsetY * unit),
				uint64_t(mode == PathMode::Glass ? GlassRange(draw, unit) : 0), uint64_t(draw.StrokeEnd), uint64_t(tiled) })
				key = Mix64(key, v);
			for (uint64_t v : { fill, uint64_t(draw.ColorEnd), line, Bits(draw.Angle), fine(draw.StrokeWidth * unit),
				fine(draw.Dash * unit), fine(draw.DashOffset * unit), fine(draw.Blur * unit), uint64_t(draw.Radial | draw.EvenOdd << 1 | draw.Conic << 2), Bits(draw.Slice),
				uint64_t(std::llround(double(sx) * 65536)), uint64_t(std::llround(double(sy) * 65536)), fine(left), fine(top),
				uint64_t(width) << 32 | uint32_t(height), fine(draw.View.X * sx), fine(draw.View.Y * sy) })
				key = Mix64(key, v);
			const int frame = Time::GetFrameCount();
			const uint64_t owner = draw.Owner ? Mix64(Mix64(draw.Owner, uint64_t(mode) + 1), s_PathHost) : 0;
			if (auto it = s_Paths.find(key); it != s_Paths.end()) {
				it->second.Used = frame;
				if (owner) s_OwnerShapes[owner] = { key, s_PathScope };
				return show(it->second);
			}
			PathRequest request;
			request.Text = std::string(draw.Text);
			request.Mode = mode;
			auto& style = request.Style;
			style.Fill = shadow ? (draw.Color || mode != PathMode::Shadow ? 0xffffffffu : 0u) : draw.Color;
			style.FillEnd = shadow ? 0 : draw.ColorEnd;
			if (!shadow) request.Stops = std::string(draw.Stops);
			style.Angle = draw.Angle;
			style.Radial = draw.Radial;
			style.Conic = draw.Conic;
			style.Span = draw.Slice;
			style.EvenOdd = draw.EvenOdd;
			style.Stroke = shadow ? (draw.Stroke ? 0xffffffffu : 0u) : draw.Stroke;
			style.StrokeEnd = shadow ? 0 : draw.StrokeEnd;
			style.StrokeWidth = draw.StrokeWidth * unit;
			style.Dash = draw.Dash * unit;
			style.DashOffset = draw.DashOffset * unit;
			request.Sx = sx;
			request.Sy = sy;
			request.Ox = -draw.View.X * sx - left;
			request.Oy = -draw.View.Y * sy - top;
			request.InsetX = draw.InsetX * unit;
			request.InsetY = draw.InsetY * unit;
			request.Blur = draw.Blur * unit;
			request.Range = float(GlassRange(draw, unit));
			request.Width = width;
			request.Height = height;
			request.Tiled = tiled;
			// Large shapes that replace an earlier one of the same widget go to a worker; the earlier one stays meanwhile.
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
			// No threads on this web build: every shape rasterizes in the frame.
			constexpr bool k_Workers = false;
#else
			constexpr bool k_Workers = true;
#endif
			if (k_Workers && owner && size_t(width) * height >= 65536) {
				const auto last = s_OwnerShapes.find(owner);
				const auto shown = last == s_OwnerShapes.end() || last->second.Scope != s_PathScope ? s_Paths.end() : s_Paths.find(last->second.Key);
				if (shown != s_Paths.end()) {
					shown->second.Used = frame;
					if (!s_PathJobs.contains(owner)) {
						request.Buffer = std::move(s_PathBuffer);
						s_PathJobs[owner] = { key, s_PathScope, std::async(std::launch::async, [request = std::move(request)]() mutable { return RenderPath(request); }) };
					}
					return show(shown->second);
				}
			}
			StorePath(key, RenderPath(request));
			if (owner) s_OwnerShapes[owner] = { key, s_PathScope };
			return show(s_Paths[key]);
		}
		// A rounded box with corners of their own (top left, top right, bottom right, bottom left) as path data in pixels.
		// Boxes are redrawn every frame with the same sizes; formatting their path was a large share of painting.
		// The memo returns the text, valid until the next call; entries unused for a while are dropped.
		struct BoxText { float Key[6]; std::string Text; int Used = 0; };
		std::unordered_map<uint64_t, BoxText> s_BoxTexts;
		std::string_view CornerBox(float w, float h, const float c[4]) {
			const float key[6] = { w, h, c[0], c[1], c[2], c[3] };
			uint64_t hash = 0;
			for (const float v : key) hash = Mix64(hash, Bits(v));
			BoxText& entry = s_BoxTexts[hash];
			entry.Used = Time::GetFrameCount();
			if (!entry.Text.empty() && std::memcmp(entry.Key, key, sizeof(key)) == 0) return entry.Text;
			const float m = std::min(w, h) * .5f;
			const float tl = std::clamp(c[0], 0.f, m), tr = std::clamp(c[1], 0.f, m), br = std::clamp(c[2], 0.f, m), bl = std::clamp(c[3], 0.f, m);
			char text[400];
			std::snprintf(text, sizeof(text), "M%.3f 0H%.3fA%.3f %.3f 0 0 1 %.3f %.3fV%.3fA%.3f %.3f 0 0 1 %.3f %.3fH%.3fA%.3f %.3f 0 0 1 0 %.3fV%.3fA%.3f %.3f 0 0 1 %.3f 0Z",
				tl, w - tr, tr, tr, w, tr, h - br, br, br, w - br, h, bl, bl, bl, h - bl, tl, tl, tl, tl);
			std::memcpy(entry.Key, key, sizeof(key));
			entry.Text = text;
			return entry.Text;
		}
		void TrimBoxTexts() {
			if (s_BoxTexts.size() < 512) return;
			const int frame = Time::GetFrameCount();
			std::erase_if(s_BoxTexts, [&](const auto& pair) { return frame - pair.second.Used >= 120; });
		}
		// Gradient or blended text drawn as an image: the shaped line's coverage, colored along the gradient.
		struct TextImage { uint64_t Id = 0; int Used = 0; int Width = 0, Height = 0, Pad = 0; float Baseline = 0; };
		std::unordered_map<uint64_t, TextImage> s_TextImages;
		// Translucent text with an outline fades as one picture; drawn apart, the outline would show through the letters.
		struct FadedText { Draw Look; float PixelSize = 0, Scale = 1; uint32_t Tint = 0; };
		bool FadeAsOne(const Draw& draw, float pixelSize, FadedText& out) {
			const uint32_t ink = draw.Color & 255, edge = draw.Stroke & 255, most = std::max(ink, edge);
			if (draw.StrokeWidth <= 0 || !edge || ink == 255 || draw.Rich || draw.Text.find('\n') != std::string_view::npos) return false;
			// What the two alphas keep of the stronger one, in coarse steps: a fade then reuses one picture.
			auto part = [&](uint32_t a) { return uint32_t(std::lround(float(a) / most * 15)) * 17; };
			out.Look = draw;
			out.Look.Color = (draw.Color & ~255u) | part(ink);
			out.Look.Stroke = (draw.Stroke & ~255u) | part(edge);
			out.Tint = 0xffffff00u | most;
			// Text that grows while it fades steps through a few sizes instead of one picture per frame.
			out.PixelSize = pixelSize <= 64 ? float(FontManager::QuantizeBakeSize(pixelSize))
				: std::min(192.f, std::round(std::exp2(std::ceil(std::log2(pixelSize) * 4 - .01f) / 4)));
			out.Scale = pixelSize / out.PixelSize;
			return out.PixelSize > 0;
		}
		const TextImage* TextColors(Font& font, const Draw& draw, float pixelSize, float outline) {
			if (!(draw.Stroke & 255)) outline = 0;
			outline = std::clamp(std::round(outline * 8) / 8, 0.f, 256.f);
			uint64_t key = std::hash<std::string_view>{}(draw.Text);
			for (uint64_t v : { uint64_t(reinterpret_cast<uintptr_t>(&font)), uint64_t(std::llround(pixelSize * 8)), uint64_t(draw.Style & 3), Bits(outline), uint64_t(outline > 0 ? draw.Stroke : 0),
				uint64_t(draw.Color), uint64_t(draw.ColorEnd), Bits(draw.Angle), uint64_t(draw.Radial | draw.Conic << 1) }) key = Mix64(key, v);
			const int frame = Time::GetFrameCount();
			auto& entry = s_TextImages[key];
			entry.Used = frame;
			if (entry.Id || entry.Width < 0) return entry.Id ? &entry : nullptr;
			std::vector<uint8_t> alpha;
			int width = 0, height = 0;
			float baseline = 0;
			const int pad = 2 + int(std::ceil(outline));
			// Synthetic bold widens every letter to the right and spaces them by as much, like the text renderer's.
			const float bold = (draw.Style & Bold) ? pixelSize * .035f : 0.f;
			if (!font.RasterizeText(draw.Text, pixelSize, pad, alpha, width, height, baseline, (draw.Style & Italic) ? .2f : 0.f, bold)) { entry.Width = -1; return nullptr; }
			if (bold > 0) {
				// Each pixel takes the strongest coverage within that reach; the last one counts by its share.
				const int reach = int(std::ceil(bold));
				const float share = bold - float(reach - 1);
				std::vector<uint8_t> wide(alpha.size());
				for (int y = 0; y < height; ++y)
					for (int x = 0; x < width; ++x) {
						uint8_t m = 0;
						for (int k = 0; k <= reach && k <= x; ++k)
							m = std::max(m, uint8_t(alpha[size_t(y) * width + x - k] * (k == reach ? share : 1.f)));
						wide[size_t(y) * width + x] = m;
					}
				alpha.swap(wide);
			}
			// The color ramp across the text's box, as the path rasterizer would draw it.
			PathShape::Outline box;
			char frameText[96];
			std::snprintf(frameText, sizeof(frameText), "M0 0H%dV%dH0Z", width, height);
			PathShape::Parse(frameText, box);
			PathShape::Style ramp;
			ramp.Fill = draw.Color;
			ramp.FillEnd = draw.ColorEnd ? draw.ColorEnd : draw.Color;
			ramp.Angle = draw.Angle;
			ramp.Radial = draw.Radial;
			ramp.Conic = draw.Conic;
			std::vector<uint8_t> rgba;
			PathShape::Rasterize(box, ramp, 1, 1, 0, 0, width, height, rgba);
			for (size_t i = 0; i < alpha.size(); ++i) rgba[i * 4 + 3] = uint8_t(rgba[i * 4 + 3] * alpha[i] / 255);
			if (outline > 0) {
				// The colored letters over the grown ones.
				std::vector<uint8_t> grown;
				FontRaster::Grow(alpha, width, height, outline, grown);
				const float edge = float(draw.Stroke & 255) / 255;
				for (size_t i = 0; i < grown.size(); ++i) {
					const float over = rgba[i * 4 + 3] / 255.f, under = grown[i] / 255.f * edge * (1 - over), sum = over + under;
					if (sum <= 0) continue;
					for (int c = 0; c < 3; ++c)
						rgba[i * 4 + c] = uint8_t((rgba[i * 4 + c] * over + float((draw.Stroke >> (24 - 8 * c)) & 255) * under) / sum + .5f);
					rgba[i * 4 + 3] = uint8_t(sum * 255 + .5f);
				}
			}
			entry = { TextureManager::CreateRuntimeTexture(width, height, rgba.data(), Filter::Bilinear), frame, width, height, pad, baseline };
			return entry.Id ? &entry : nullptr;
		}
		void TrimTextImages() {
			if (s_TextImages.size() < 64) return;
			const int frame = Time::GetFrameCount();
			std::erase_if(s_TextImages, [&](auto& pair) {
				if (frame - pair.second.Used < 120) return false;
				if (Shown(pair.second.Id)) { pair.second.Used = frame; return false; }
				if (pair.second.Id) TextureManager::DestroyRuntimeTexture(pair.second.Id);
				return true;
			});
		}
		// Distance fields of glass text, keyed by font, text, size and range; freed like path shapes.
		struct TextMaskEntry { uint64_t Id = 0; int Used = 0; int Width = 0, Height = 0; float Baseline = 0; };
		std::unordered_map<uint64_t, TextMaskEntry> s_TextMasks;
		const TextMaskEntry* TextMask(Font& font, std::string_view text, float pixelSize, int range, uint32_t fontStyle) {
			uint64_t key = std::hash<std::string_view>{}(text);
			for (uint64_t v : { uint64_t(reinterpret_cast<uintptr_t>(&font)), uint64_t(std::llround(pixelSize * 8)), uint64_t(range), uint64_t(fontStyle & 3) }) key = Mix64(key, v);
			const int frame = Time::GetFrameCount();
			auto& entry = s_TextMasks[key];
			entry.Used = frame;
			if (entry.Id || entry.Width < 0) return entry.Id ? &entry : nullptr;
			std::vector<uint8_t> alpha, rgba;
			int width = 0, height = 0;
			float baseline = 0;
			// Synthetic italic leans the glyphs; synthetic bold moves the field's edge outwards, like the text renderer's.
			const float slant = (fontStyle & Italic) ? .2f : 0.f;
			if (!font.RasterizeText(text, pixelSize, range, alpha, width, height, baseline, slant)) { entry.Width = -1; return nullptr; }
			PathShape::DistanceField(alpha, width, height, float(range), rgba, (fontStyle & Bold) ? pixelSize * .03f : 0.f);
			entry = { TextureManager::CreateRuntimeTexture(width, height, rgba.data(), Filter::Bilinear), frame, width, height, baseline };
			return entry.Id ? &entry : nullptr;
		}
		void TrimTextMasks() {
			if (s_TextMasks.size() < 64) return;
			const int frame = Time::GetFrameCount();
			std::erase_if(s_TextMasks, [&](auto& pair) {
				if (frame - pair.second.Used < 120) return false;
				if (Shown(pair.second.Id)) { pair.second.Used = frame; return false; }
				if (pair.second.Id) TextureManager::DestroyRuntimeTexture(pair.second.Id);
				return true;
			});
		}
		void TrimPaths() {
			const int frame = Time::GetFrameCount();
			const bool full = s_PathBytes > (64u << 20) || s_Paths.size() > 512;
			if (!full && s_Paths.size() < 64) return;
			std::erase_if(s_Paths, [&](auto& pair) {
				const int idle = frame - pair.second.Used;
				if (idle < (full ? 2 : 600)) return false;
				if (Shown(pair.second.Id)) { pair.second.Used = frame; return false; }
				if (pair.second.Id) TextureManager::DestroyRuntimeTexture(pair.second.Id);
				s_PathBytes -= pair.second.Bytes;
				return true;
			});
		}
		void TrimGradients() {
			if (s_Gradients.size() <= 128) return;
			std::erase_if(s_Gradients, [](auto& pair) {
				if (pair.second.Used + 600 > s_PaintFrame) return false;
				if (Shown(pair.second.Id)) { pair.second.Used = s_PaintFrame; return false; }
				if (pair.second.Id) TextureManager::DestroyRuntimeTexture(pair.second.Id);
				return true;
			});
		}
		// Fonts by asset UUID at the default font's atlas size, loaded once.
		std::unordered_map<uint64_t, FontHandle> s_Fonts;
		Font* FontFor(uint64_t id) {
			if (!id) return nullptr;
			auto& handle = s_Fonts[id];
			if (auto* font = FontManager::GetFont(handle); font && font->IsLoaded()) return font;
			const auto* fallback = FontManager::GetFont(FontManager::GetDefaultFont());
			handle = FontManager::LoadFontByUUID(id, fallback && fallback->GetPixelSize() > 0 ? fallback->GetPixelSize() : 48.f);
			auto* font = FontManager::GetFont(handle);
			return font && font->IsLoaded() && font->GetPixelSize() > 0 ? font : nullptr;
		}
		float MeasureFontLabel(uint64_t id, std::string_view text, float size, bool rich) {
			auto* font = FontFor(id);
			if (!font) font = FontManager::GetFont(FontManager::GetDefaultFont());
			if (!font || !font->IsLoaded() || !font->GetPixelSize()) return size * .6f * text.size();
			return TextRenderer::MeasureNaturalSize(*font, text, 0, 0, rich, size).x * size / font->GetPixelSize();
		}
		// Fonts baked near the size they are drawn at, so large labels are not upscaled from a small atlas. Keyed by
		// asset and the engine's bake bucket; bakes load in the background and the caller's font stands in meanwhile.
		std::unordered_map<uint64_t, FontHandle> s_SizedFonts;
		Font* SizedFont(uint64_t id, float pixelSize, Font* standIn, bool& pending) {
			if (!(pixelSize > 0)) return standIn;
			if (!id) {
				const auto* project = ProjectManager::GetCurrentProject();
				id = project && project->DefaultFontAssetId ? project->DefaultFontAssetId : k_DefaultFontAssetId;
			}
			// Entity text caps its bakes here too; larger text scales the largest bake.
			const float bake = std::min(pixelSize, 192.f);
			const uint64_t key = id * 0x9e3779b97f4a7c15ull ^ uint64_t(uint32_t(FontManager::QuantizeBakeSize(bake)));
			auto& handle = s_SizedFonts[key];
			if (!FontManager::IsValid(handle)) handle = FontManager::LoadFontByUUIDAsync(id, bake);
			auto* font = FontManager::GetFont(handle);
			if (font && font->IsLoaded() && font->GetPixelSize() > 0) return font;
			pending = true;
			return standIn;
		}
		void ReleaseShapes() {
			for (auto* cache : { &s_Shapes, &s_Shadows })
				for (const auto& [key, id] : *cache)
					if (id) TextureManager::DestroyRuntimeTexture(id);
			for (const auto& [key, entry] : s_Gradients)
				if (entry.Id) TextureManager::DestroyRuntimeTexture(entry.Id);
			for (const auto& [key, entry] : s_Paths)
				if (entry.Id) TextureManager::DestroyRuntimeTexture(entry.Id);
			for (const auto& [key, entry] : s_TextMasks)
				if (entry.Id) TextureManager::DestroyRuntimeTexture(entry.Id);
			s_TextMasks.clear();
			for (auto& [owner, job] : s_PathJobs) if (job.Result.valid()) job.Result.wait();
			s_PathJobs.clear();
			s_OwnerShapes.clear();
			for (const auto& [key, entry] : s_TextImages)
				if (entry.Id) TextureManager::DestroyRuntimeTexture(entry.Id);
			s_TextImages.clear();
			s_BoxTexts.clear();
			s_Paths.clear();
			s_PathBuffer = {};
			s_PathBytes = 0;
			s_Shapes.clear();
			s_Shadows.clear();
			s_Gradients.clear();
			s_Fonts.clear();
			s_SizedFonts.clear();
		}

		struct Host;
		// Defined after the host list. A front layer that is visible, interactive and modal hides the ones behind it.
		bool BehindModal(const Host& host);
		void ReleaseOtherFocus(Host& host);
		SystemCursor SystemCursorOf(Cursor cursor) {
			switch (cursor) {
			case Cursor::Text: return SystemCursor::Text;
			case Cursor::Pointer: return SystemCursor::Pointer;
			case Cursor::ResizeHorizontal: return SystemCursor::ResizeHorizontal;
			case Cursor::ResizeVertical: return SystemCursor::ResizeVertical;
			case Cursor::ResizeDiagonal: return SystemCursor::ResizeDiagonal;
			case Cursor::ResizeAntiDiagonal: return SystemCursor::ResizeAntiDiagonal;
			case Cursor::Move: return SystemCursor::Move;
			case Cursor::NotAllowed: return SystemCursor::NotAllowed;
			default: return SystemCursor::None;
			}
		}

		uint64_t s_HostSerial = 0;
		struct Host final : ScreenOverlay {
			Scene& Owner;
			EntityHandle Entity;
			float Width, Height;
			uint64_t Revision = 0;
			uint64_t Showing = 1; // Counts up each time the canvas is hidden.
			LayerSettings Layer;
			// Focus seen at the end of the last update; a change claims keyboard focus for this canvas.
			Key LastFocus = 0;
			bool Blocking() const { return Layer.Visible && Layer.Interactive && Layer.Modal; }
			static constexpr int64_t k_None = std::numeric_limits<int64_t>::min();
			int64_t MouseFinger = k_None;
			Key KeyboardOwner = 0;
			ScreenReaderAdapter Adapter = ScreenReaderAdapter::None;
			bool Painted = false;
			// Unique per canvas; Epoch moves on when a paint had to leave out or stand in for something still loading.
			const uint64_t Serial = ++s_HostSerial;
			uint64_t Epoch = 0;
			bool Incomplete = false;
			// The last frame that showed this canvas, painted or retained: its textures must stay.
			int ShownFrame = -1000;
			uint64_t FocusCamera = 0;
			OverlayPresentation KeyboardView{};
			std::vector<int64_t> Captured;
			// The newest OS file drop this canvas has seen; earlier ones are not replayed.
			uint64_t FileSerial = FileDrop::GetLatestSerial();
			UI::Scaling Scaling;
			// Window pixels per layout unit. Always 1 on world canvases.
			float Scale = 1;
			Document Tree;
			// Set for documents in a secondary OS window: its keys, text, IME and display instead of the main window's.
			UIWindow* Native = nullptr;
			Host(Scene& scene, EntityHandle root, EntityHandle entity, float width, float height)
				: Owner(scene), Entity(entity), Width(width), Height(height), Native(UIWindow::FromScene(scene)) { WorldRoot = root; }
			bool KeyHeld(KeyCode key) const { return Native ? Native->GetKey(key) : Funke::Input::GetKey(key); }
			bool KeyPressed(KeyCode key) const { return Native ? Native->GetKeyDown(key) : Funke::Input::GetKeyDownForUI(key); }
			bool MousePressed(MouseButton button) const { return Native ? Native->GetMouseDown(int(button)) : Funke::Input::GetMouseDown(button); }
			std::string TypedText() const { return Native ? std::string(Native->GetTypedText()) : Funke::Input::GetTypedTextUtf8(); }

			bool Refresh() {
				const auto& registry = Owner.GetRegistry();
				if (WorldRoot != entt::null && (!registry.valid(WorldRoot) || registry.all_of<DisabledTag>(WorldRoot)
					|| WorldUI::FindRoot(registry, WorldRoot) != WorldRoot)) return false;
				if (Entity == entt::null) return true;
				if (!registry.valid(Entity) || registry.all_of<DisabledTag>(Entity)) return false;
				const auto* canvas = registry.try_get<Canvas>(Entity);
				if (!canvas) return false;
				if (canvas->Revision != Revision) {
					if (!canvas->Apply(Tree)) return false;
					Revision = canvas->Revision;
					Width = canvas->Width;
					Height = canvas->Height;
					Scaling = canvas->Scale;
				}
				return true;
			}
			std::unordered_map<uint64_t, CachedTexture> Textures;

			float ComputeScale(float width, float height, const Window::SafeAreaInsets& safe) const {
				float scale = Scaling.Factor;
				if (Scaling.Mode == ScaleMode::Display) {
					if (Native) scale *= Native->GetDisplayScale();
					else if (auto* window = Application::GetWindow()) scale *= window->GetDisplayScale();
				} else if (Scaling.Mode == ScaleMode::Project) {
					// Same rule as entity UI, so both layers line up over the safe area.
					if (const auto* project = ProjectManager::GetCurrentProject())
						scale *= project->ComputeUIScale(width - safe.Left - safe.Right, height - safe.Top - safe.Bottom);
				}
				return std::isfinite(scale) && scale > 1e-3f ? std::min(scale, 1e3f) : 1.f;
			}
			// Screen canvases receive window pixels and return the layout size in canvas units.
			Font* Prepare(float& width, float& height) {
				const auto handle = FontManager::GetDefaultFont();
				auto* font = FontManager::GetFont(handle);
				const bool ready = font && font->IsLoaded() && font->GetPixelSize() > 0;
				const auto revision = FontManager::GetFallbackRevision() * 0x9e3779b97f4a7c15ull
					^ (uint64_t(handle.generation) << 16) ^ handle.index;
				Tree.SetMeasure(ready ? MeasureLabel<false> : nullptr, revision,
					ready ? MeasureLabel<true> : nullptr, CaretBoundary);
				Tree.SetFontMeasure(ready ? MeasureFontLabel : nullptr, revision);
				if (WorldRoot != entt::null) {
					Scale = 1;
					width = Width;
					height = Height;
					Tree.Layout(Width, Height);
					return ready ? font : nullptr;
				}
				const auto safe = Native ? Window::SafeAreaInsets{} : Window::GetSafeAreaInsets();
				Scale = ComputeScale(width, height, safe);
				width /= Scale;
				height /= Scale;
				Tree.Layout(width, height, { safe.Left / Scale, safe.Top / Scale, safe.Right / Scale, safe.Bottom / Scale });
				return ready ? font : nullptr;
			}

			EntityHandle DesignOwner() const override { return Entity; }
			bool DesignSize(float& width, float& height) override {
				if (Entity == entt::null || !Refresh()) return false;
				Prepare(width, height);
				return true;
			}
			bool DesignItem(float x, float y, OverlayItem& item) override {
				if (!item.Id) item.Id = Tree.HitTest(x, y);
				Rect b;
				if (!Tree.GetBounds(item.Id, b)) return false;
				item = { item.Id, b.X, b.Y, b.Width, b.Height };
				return true;
			}
			bool CapturesTouch(int64_t id) const override {
				return Blocking() || std::find(Captured.begin(), Captured.end(), id) != Captured.end();
			}
			bool Local(const ScreenInput& input, float& x, float& y) {
				if (WorldRoot == entt::null) {
					if (x >= 0 && y >= 0) { x /= Scale; y /= Scale; }
					return true;
				}
				if (x < 0 || y < 0 || !Project(Owner, WorldRoot, input.Width, input.Height, x, y)) {
					x = y = -1;
					return false;
				}
				x += Width * .5f;
				y += Height * .5f;
				return true;
			}
			void ReleaseMissingContacts(int count) {
				// Focus loss can clear the platform's touch list without an Ended phase.
				for (auto id : Captured) {
					Funke::Touch touch;
					bool present = false;
					for (int i = 0; i < count; ++i) {
						if (Funke::Input::GetTouch(i, touch) && touch.Id == id) { present = true; break; }
					}
					if (!present) Tree.Touch(id, Contact::Cancel, 0, 0);
				}
				Captured.clear();
			}
			void Contacts(const ScreenInput& input) {
				const int count = Funke::Input::GetTouchCount();
				ReleaseMissingContacts(count);
				bool primary = false;
				for (int i = 0; i < count; ++i) {
					Funke::Touch t;
					if (!Funke::Input::GetTouch(i, t)) continue;
					if (MouseFinger == k_None && t.Phase == TouchPhase::Began) MouseFinger = t.Id;
					if (MouseFinger == t.Id) { primary = t.Phase != TouchPhase::Ended; continue; }
					bool blocked = false;
					for (auto* front : All(Owner)) {
						if (front == this) break;
						if (front->CapturesTouch(t.Id)) { blocked = true; break; }
					}
					float x = t.Position.x, y = t.Position.y;
					const bool enabled = !blocked && input.Enabled && Local(input, x, y);
					const Contact phase = !enabled ? Contact::Cancel : t.Phase == TouchPhase::Began ? Contact::Begin
						: t.Phase == TouchPhase::Ended ? Contact::End : Contact::Move;
					if (Tree.Touch(t.Id, phase, x, y)) Captured.push_back(t.Id);
				}
				if (!primary) MouseFinger = k_None;
			}
			// Files dragged from the OS. Canvases update front to back: the first with an AcceptFiles widget under the
			// files shows the hover this frame and takes the drop; canvases behind see neither.
			void Files(const ScreenInput& input) {
				static int s_HoverFrame = -1;
				const uint64_t latest = FileDrop::GetLatestSerial();
				for (uint64_t serial = FileSerial + 1; serial <= latest; ++serial) {
					const FileDrop::Drop* drop = FileDrop::Find(serial);
					if (!drop || !drop->InsideGame || !input.Enabled || FileDrop::IsClaimed(serial)) continue;
					float x = drop->X, y = drop->Y;
					if (!Local(input, x, y)) continue;
					std::string paths;
					for (const auto& path : drop->Paths) {
						if (!paths.empty()) paths += '\n';
						paths += path;
					}
					if (Tree.DragFiles(Contact::End, x, y, paths, serial)) FileDrop::Claim(serial);
				}
				FileSerial = latest;
				float x = -1, y = -1;
				const int frame = Time::GetFrameCount();
				if (FileDrop::GetHover(x, y) && input.Enabled && x >= 0 && s_HoverFrame != frame && Local(input, x, y)) {
					if (Tree.DragFiles(Contact::Move, x, y)) s_HoverFrame = frame;
				} else if (Tree.FileDragTarget()) Tree.DragFiles(Contact::Cancel, 0, 0);
			}
			void EndKeyboard() {
				if (!KeyboardOwner) return;
#if defined(FNK_PLATFORM_IOS) || defined(FNK_PLATFORM_ANDROID)
				Platform::EndKeyboardField(this);
#endif
				if (Native) Native->EndTextEditing(this);
				else if (auto* window = Application::GetWindow()) window->EndTextEditing(this);
				Tree.CancelComposition();
				KeyboardOwner = 0;
			}
			void SyncKeyboard(bool enabled) {
				auto* window = Application::GetWindow();
				if (!window && !Native) return;
				if (!Native && window->WasTextEditingDismissed(this)) Tree.SetFocus(0);
				const auto key = enabled && Tree.CanEdit() ? Tree.FocusedField() : 0;
				if (key != KeyboardOwner) EndKeyboard();
				if (!key) return;
				Rect b;
				if (!Tree.GetBounds(key, b)) return;
				if (WorldRoot != entt::null) {
					Platform::AccessibleShape shape;
					if (!KeyboardView.Layer || !ProjectWidget(KeyboardView, Width, Height, b, b, shape)) b = {};
#if !defined(FNK_PLATFORM_IOS)
					// Window::BeginTextEditing adds the viewport offset before converting to SDL units.
					else {
						const auto region = Window::GetUIRegion();
						const auto* viewport = Window::GetMainViewport();
						b.X -= region.IsActive() ? region.OffsetX : (viewport ? viewport->GetOffsetX() : 0);
						b.Y -= region.IsActive() ? region.OffsetY : (viewport ? viewport->GetOffsetY() : 0);
					}
#endif
				} else b = { b.X * Scale, b.Y * Scale, b.Width * Scale, b.Height * Scale };
				KeyboardOwner = key;
#if defined(FNK_PLATFORM_IOS) || defined(FNK_PLATFORM_ANDROID)
				KeyboardState field;
				if (Tree.GetKeyboardState(field)) Platform::SyncKeyboardField(this, key, field.Text, field.Anchor, field.Caret,
					Tree.IsMultiline(), field.MarkStart, field.MarkEnd);
#endif
#if defined(FNK_PLATFORM_IOS)
				Platform::MoveKeyboardArea(int(b.X), int(b.Y), int(b.Width), int(b.Height));
#else
				Window::TextEditRequest request;
				request.Multiline = Tree.IsMultiline();
				// The engine's keyboards cover numbers and passwords; email, URL and plain text share the text keyboard.
				switch (Tree.FocusedInputType()) {
				case InputType::Number: case InputType::Phone: request.Kind = Window::TextInputKind::Integer; break;
				case InputType::Decimal: request.Kind = Window::TextInputKind::Decimal; break;
				default: request.Kind = Window::TextInputKind::Text; break;
				}
				if (Tree.IsPassword()) request.Kind = Window::TextInputKind::Password;
				request.Left = b.X;
				request.Top = b.Y;
				request.Width = b.Width;
				request.Height = b.Height;
				if (Native) Native->BeginTextEditing(request, this);
				else window->BeginTextEditing(request, this);
#endif
			}
			bool Compose() {
#if defined(FNK_PLATFORM_IOS) || defined(FNK_PLATFORM_ANDROID)
				KeyboardState field;
				if (!KeyboardOwner || Tree.FocusedField() != KeyboardOwner || !Tree.GetKeyboardState(field)) return false;
				if (auto edit = Platform::PollKeyboardField(this, KeyboardOwner, field.Text, field.Anchor, field.Caret,
					field.MarkStart, field.MarkEnd)) {
					if (Tree.ApplyKeyboardEdit({ edit->Text, edit->Anchor, edit->Caret, edit->MarkStart, edit->MarkEnd })) {
						if (edit->Submit) Tree.Edit(EditAction::Submit);
						if (edit->Dismiss) Tree.SetFocus(0);
					}
				}
				Composition marked;
				return Tree.GetComposition(marked);
#else
				auto* window = Application::GetWindow();
				if ((!window && !Native) || !Tree.CanEdit()) return false;
				std::string_view text;
				int start, length;
				Composition current;
				const bool active = Tree.GetComposition(current);
				const bool changed = Native ? Native->GetTextComposition(text, start, length) : window->GetTextComposition(text, start, length);
				if (!active && !changed) return false;
				const auto typed = TypedText();
				if (!typed.empty()) {
					if (active) Tree.CommitComposition(typed);
					else Tree.Edit(EditAction::Insert, typed);
				}
				if (changed) {
					// SDL reports character counts. Document ranges use UTF-8 bytes.
					auto advance = [&](size_t at, int count) {
						while (count-- > 0 && at < text.size()) {
							do { ++at; } while (at < text.size() && (text[at] & 0xc0) == 0x80);
						}
						return at;
					};
					const size_t pos = start < 0 ? text.size() : advance(0, start);
					Tree.SetComposition(text, int(pos), int(advance(pos, std::max(0, length)) - pos));
				}
				return true;
#endif
			}
			// Held editing keys repeat like the OS: after 0.45 s, 12 times a second, speeding up to 30.
			struct HeldKey { float Time = -1, Next = 0; };
			std::unordered_map<int, HeldKey> HeldKeys;
			int Repeats(KeyCode key, float dt) {
				auto& held = HeldKeys[int(key)];
				if (KeyPressed(key)) { held = { 0, .45f }; return 0; }
				if (!KeyHeld(key)) { held.Time = -1; return 0; }
				if (held.Time < 0) return 0;
				held.Time += dt;
				int count = 0;
				while (held.Time >= held.Next && count < 6) {
					++count;
					held.Next += 1 / std::min(30.f, 12 + (held.Time - .45f) * 15);
				}
				return count;
			}
			void Keyboard(bool shift, float dt) {
				using K = KeyCode;
				using I = Funke::Input;
				const bool shortcut = KeyHeld(K::LeftControl) || KeyHeld(K::RightControl)
					|| KeyHeld(K::LeftSuper) || KeyHeld(K::RightSuper);
				if (KeyPressed(K::Home)) Tree.Edit(shortcut ? EditAction::DocumentStart : EditAction::Home, {}, shift);
				if (KeyPressed(K::End)) Tree.Edit(shortcut ? EditAction::DocumentEnd : EditAction::End, {}, shift);
				if (KeyPressed(K::Backspace)) Tree.Edit(shortcut ? EditAction::DeleteWordLeft : EditAction::Backspace);
				if (KeyPressed(K::Delete)) Tree.Edit(shortcut ? EditAction::DeleteWordRight : EditAction::Delete);
				// First presses of the arrows arrive as navigation input; only their repeats are added here. Right to
				// left, the arrow keys move the other way through the text.
				const bool rtl = Tree.IsRightToLeft();
				const K back = rtl ? K::Right : K::Left, ahead = rtl ? K::Left : K::Right;
				for (int n = Repeats(K::Backspace, dt); n > 0; --n) Tree.Edit(shortcut ? EditAction::DeleteWordLeft : EditAction::Backspace);
				for (int n = Repeats(K::Delete, dt); n > 0; --n) Tree.Edit(shortcut ? EditAction::DeleteWordRight : EditAction::Delete);
				for (int n = Repeats(back, dt); n > 0; --n) Tree.Edit(shortcut ? EditAction::WordLeft : EditAction::Left, {}, shift);
				for (int n = Repeats(ahead, dt); n > 0; --n) Tree.Edit(shortcut ? EditAction::WordRight : EditAction::Right, {}, shift);
				if (Tree.IsMultiline()) {
					for (int n = Repeats(K::Up, dt); n > 0; --n) Tree.Edit(EditAction::Up, {}, shift);
					for (int n = Repeats(K::Bottom, dt); n > 0; --n) Tree.Edit(EditAction::Down, {}, shift);
				}
				if (shortcut) {
					if (KeyPressed(K::Z)) Tree.Edit(shift ? EditAction::Redo : EditAction::Undo);
					if (KeyPressed(K::Y)) Tree.Edit(EditAction::Redo);
					if (KeyPressed(K::A)) Tree.Edit(EditAction::SelectAll);
					// Rich fields: bold, italic and underline, as in word processors.
					if (const Key field = Tree.FocusedField()) {
						if (KeyPressed(K::B)) Tree.Format(field, FormatAction::Bold);
						if (KeyPressed(K::I)) Tree.Format(field, FormatAction::Italic);
						if (KeyPressed(K::U)) Tree.Format(field, FormatAction::Underline);
					}
					auto* window = Application::GetWindow();
					if (!window) return;
					if ((KeyPressed(K::C) || KeyPressed(K::X)) && !Tree.Selection().empty()) {
						window->SetClipboardString(std::string(Tree.Selection()));
						if (KeyPressed(K::X)) Tree.Edit(EditAction::Delete);
					}
					if (KeyPressed(K::V)) Tree.Edit(EditAction::Insert, window->GetClipboardString());
				} else if (auto text = TypedText(); !text.empty()) Tree.Edit(EditAction::Insert, text);
			}
			void Update(const ScreenInput& frame) override {
				// Keep directional input and typing on the focused canvas, even when a HUD is in front.
				bool navigate = true;
				for (auto* layer : All(Owner)) {
					if (!layer->NavigationCaptured) continue;
					navigate = layer == this;
					break;
				}
				const bool typing = navigate;
				PointerCaptured = NavigationCaptured = false;
				if (!Layer.Visible || !Refresh()) {
					EndKeyboard();
					ReleaseMissingContacts(0);
					MouseFinger = k_None;
					return;
				}
				// Layers that let input through, or sit behind a modal one, see the frame as disabled.
				ScreenInput input = frame;
				if (!Layer.Interactive || BehindModal(*this)) input.Enabled = false;
				float layoutWidth = input.Width, layoutHeight = input.Height;
				Prepare(layoutWidth, layoutHeight);
				if (Adapter != ScreenReaderAdapter::None) DispatchReader(frame.Enabled);
				using I = Funke::Input;
				const bool shift = KeyHeld(KeyCode::LeftShift) || KeyHeld(KeyCode::RightShift);
				float x = input.X, y = input.Y;
				Local(input, x, y);
				const bool space = Tree.FocusedField() && KeyPressed(KeyCode::Space);
				const bool multi = Tree.IsMultiline() && input.Enabled;
				const bool vertical = multi && (KeyPressed(KeyCode::Up) || KeyPressed(KeyCode::Bottom));
				const bool enter = multi && input.Activate && (KeyPressed(KeyCode::Enter) || KeyPressed(KeyCode::KpEnter));
				const bool submit = KeyHeld(KeyCode::LeftControl) || KeyHeld(KeyCode::RightControl)
					|| KeyHeld(KeyCode::LeftSuper) || KeyHeld(KeyCode::RightSuper);
				const bool lostPress = !input.Down && input.Enabled && MousePressed(MouseButton::Left);
				const bool composing = input.Enabled && typing && Compose();
				if (composing) navigate = false;
				const bool word = navigate && input.Enabled && submit && Tree.FocusedField() && (input.Left || input.Right);
				const Capture result = Tree.Update({ x, y, input.Wheel, input.Down || lostPress, input.Held,
					input.Up, input.Next && navigate && !vertical, input.Previous && navigate && !vertical, input.Left && navigate && !word,
					input.Right && navigate && !word, !composing && input.Activate && !space && (!enter || submit),
					input.Cancel && !composing, input.Enabled, shift, input.Enabled && MousePressed(MouseButton::Right), submit }, input.Seconds);
				PointerCaptured = result.Pointer;
				NavigationCaptured = result.Navigation;
				if (Blocking() && input.Enabled) PointerCaptured = NavigationCaptured = true;
				// One canvas of the scene holds keyboard focus: a press taken here or a newly focused widget claims it.
				const Key focus = Tree.Focused();
				if ((input.Enabled && input.Down && result.Pointer) || (focus && focus != LastFocus)) ReleaseOtherFocus(*this);
				LastFocus = focus;
				// Touches and OS file drops are the main window's.
				if (!Native) {
					Contacts(input);
					Files(input);
				}
#if !defined(FNK_PLATFORM_IOS)
				if (input.Enabled && typing && !composing && Tree.FocusedField()) {
					if (word) Tree.Edit(input.Left != Tree.IsRightToLeft() ? EditAction::WordLeft : EditAction::WordRight, {}, shift);
					if (vertical) Tree.Edit(KeyPressed(KeyCode::Up) ? EditAction::Up : EditAction::Down, {}, shift);
					if (enter && !submit) Tree.Edit(EditAction::NewLine);
					Keyboard(shift, input.Seconds);
				}
#endif
				SyncKeyboard(input.Enabled);
				if (Native) Native->SetCursor(SystemCursorOf(Tree.GetCursor()));
			}

			uint64_t PaintToken(float width, float height) override {
				// A hidden canvas draws nothing until this says otherwise.
				if (!Layer.Visible || !Refresh()) return Mix64(Serial, ~0ull) | 1;
				const float w = width, h = height;
				Prepare(width, height);
				FinishPathJobs();
				Tree.Paint();
				Painted = true;
				ShownFrame = Time::GetFrameCount();
				const auto stats = Tree.GetStats();
				uint64_t token = Mix64(Serial, stats.Paints);
				for (const uint64_t v : { stats.Patches, Epoch, Bits(Scale), Bits(w), Bits(h), uint64_t(WorldRoot != entt::null) }) token = Mix64(token, v);
				return token ? token : 1;
			}
			void Paint(float width, float height, std::vector<GuiInstance>& images,
				std::vector<TextDrawCmd>& labels) override {
				if (!Layer.Visible || !Refresh()) return;
				auto* font = Prepare(width, height);
				// Canvas units to output pixels; world canvases keep their design units.
				const float s = Scale;
				const float halfW = width * s * .5f, halfH = height * s * .5f;
				uint32_t order = 0x80000000u;
				++s_PaintFrame;
				FinishPathJobs();
				for (auto& [id, texture] : Textures) texture.Visible = false;
				auto draws = Tree.Paint();
				Painted = true;
				ShownFrame = Time::GetFrameCount();
				Incomplete = !font;
				s_PathHost = Serial;
				s_PathScope = Showing;
				// The latest fill mask with an opaque center; see `solid` below.
				TextureHandle solidMask;
				const SpriteUVRect k_SolidUv{ .5f, .5f, .5f, .5f, false };
				for (const auto& draw : draws) {
					const bool glass = draw.Backdrop > 0 || draw.Refraction > 0;
					const bool ink = (draw.Color & 255) || (draw.ColorEnd & 255) || glass || (draw.Stroke & 255);
					if (!ink || draw.Fade <= 0 || draw.Bounds.Width <= 0 || draw.Bounds.Height <= 0) continue;
					Rect b{ draw.Bounds.X * s, draw.Bounds.Y * s, draw.Bounds.Width * s, draw.Bounds.Height * s };
					Rect clip{ draw.Clip.X * s, draw.Clip.Y * s, draw.Clip.Width * s, draw.Clip.Height * s };
					const bool screenAligned = WorldRoot == entt::null && draw.Rotation == 0;
					if (screenAligned && (draw.Radius > 0 || draw.Cornered) && !draw.Path && draw.Text.empty()) {
						b = RoundedPixels::Snap(b);
						// A fractional self-clip can otherwise shave off the last row or column.
						clip = RoundedPixels::Snap(clip);
						if (b.Width <= 0 || b.Height <= 0 || clip.Width <= 0 || clip.Height <= 0) continue;
					}
					// Tints a texture that already holds the draw's colors.
					const uint32_t faded = 0xffffff00u | uint32_t(std::lround(std::min(draw.Fade, 1.f) * 255));
					const float fontSize = draw.FontSize * s;
					const Vec2 center{ b.X + b.Width * .5f - halfW, halfH - b.Y - b.Height * .5f };
					// Rotated draws turn clockwise on screen around their center; every piece of a shape turns with it.
					// Output space is y-up, where clockwise is a negative angle.
					const float turn = draw.Rotation * 3.14159265f / 180.f, cosT = std::cos(turn), sinT = std::sin(turn);
					auto place = [&](const Rect& r) {
						const float dx = r.X + r.Width * .5f - (b.X + b.Width * .5f), dy = r.Y + r.Height * .5f - (b.Y + b.Height * .5f);
						if (turn == 0) return Vec2{ r.X + r.Width * .5f - halfW, halfH - r.Y - r.Height * .5f };
						return Vec2{ center.x + cosT * dx - sinT * dy, center.y - (sinT * dx + cosT * dy) };
					};
					auto finish = [&](auto& cmd, const Rect& r) {
						cmd.SortingLayer = 255;
						cmd.SortingOrder = 32767;
						cmd.DrawIndex = order++;
						cmd.HasClip = !draw.Text.empty() || turn != 0 || r.X < clip.X || r.Y < clip.Y
							|| r.X + r.Width > clip.X + clip.Width || r.Y + r.Height > clip.Y + clip.Height;
						cmd.ClipMin = { clip.X - halfW, halfH - clip.Y - clip.Height };
						cmd.ClipMax = { clip.X + clip.Width - halfW, halfH - clip.Y };
					};
					auto resolve = [&](uint64_t id) {
						auto& cached = Textures[id];
						if (!cached.Handle.IsValid() || !TextureManager::GetTexture(cached.Handle))
							cached.Handle = TextureManager::LoadTextureByUUID(id);
						cached.Visible = true;
						Incomplete |= !cached.Handle.IsValid();
						return cached.Handle;
					};
					// A sliced mask scales its four corners 1:1 and stretches the middle, so any rectangle gets them.
					auto applyMask = [&](auto& cmd, const Rect& r, TextureHandle mask, float corner) {
						cmd.HasTextureMask = true;
						cmd.MaskTextureHandle = mask;
						cmd.MaskUvRect = { 0, 0, 1, 1, false };
						cmd.MaskRectMin = { r.X - halfW, halfH - r.Y - r.Height };
						cmd.MaskRectMax = { r.X + r.Width - halfW, halfH - r.Y };
						cmd.MaskPivot = { r.X + r.Width * .5f - halfW, halfH - r.Y - r.Height * .5f };
						cmd.MaskRotation = -turn;
						const float cx = std::min(corner / std::max(r.Width, 1.f), .5f), cy = std::min(corner / std::max(r.Height, 1.f), .5f);
						cmd.MaskSlice = PackMaskSlice({ cx, 1 - cx, .5f, .5f }, { cy, 1 - cy, .5f, .5f });
					};
					// A ClipChildren ancestor's rounded corners, for draws without a mask of their own.
					auto clipToAncestor = [&](auto& cmd) {
						if (cmd.HasTextureMask || turn != 0) return;
						if (!draw.MaskPath.empty() || draw.MaskTexture) {
							// A path's, an image's or custom corners' shape clips the draw: its coverage is the mask.
							const Rect area{ draw.Mask.X * s, draw.Mask.Y * s, draw.Mask.Width * s, draw.Mask.Height * s };
							if (area.Width <= 0 || area.Height <= 0) return;
							TextureHandle handle;
							if (draw.MaskTexture) handle = resolve(draw.MaskTexture);
							else if (draw.MaskView.Width > 0 && draw.MaskView.Height > 0) {
								Draw shape{};
								shape.Text = draw.MaskPath;
								shape.Path = true;
								shape.View = draw.MaskView;
								shape.Color = 0xffffffffu;
								shape.EvenOdd = draw.MaskEvenOdd;
								// Past the texture limit the mask is drawn smaller and stretched.
								const float res = std::min({ 1.f, 4096 / std::max(area.Width, 1.f), 4096 / std::max(area.Height, 1.f) });
								const int w = std::max(1, int(std::ceil(area.Width * res))), h = std::max(1, int(std::ceil(area.Height * res)));
								const auto id = PathTexture(shape, s * res, w / draw.MaskView.Width, h / draw.MaskView.Height, 0, 0, w, h);
								if (id) handle = resolve(id);
							}
							if (handle.IsValid()) applyMask(cmd, area, handle, 0);
							return;
						}
						if (draw.MaskRadius <= 0) return;
						Rect area{ draw.Mask.X * s, draw.Mask.Y * s, draw.Mask.Width * s, draw.Mask.Height * s };
						if (screenAligned) area = RoundedPixels::Snap(area);
						const int r = std::clamp(int(std::lround(draw.MaskRadius * s)), 0, std::min(int(std::min(area.Width, area.Height) * .5f), 512));
						if (r <= 0) return;
						const auto mask = ShapeMask(r, 0);
						const auto handle = mask ? resolve(mask) : TextureHandle{};
						if (handle.IsValid()) applyMask(cmd, area, handle, float(r));
					};
					auto piece = [&](Rect r, TextureHandle texture = {}, SpriteUVRect uv = {}, uint32_t rgba = 0) {
						if (r.Width <= 0 || r.Height <= 0) return;
						auto& cmd = images.emplace_back(place(r), Vec2{ r.Width, r.Height }, -turn, Unpack(rgba ? rgba : draw.Color), texture, 0, 0);
						cmd.UvRect = uv;
						cmd.Material = draw.Material;
						cmd.Blend = std::uint8_t(draw.Blend);
						finish(cmd, r);
						clipToAncestor(cmd);
					};
					// One quad whose coverage comes from a sliced corner mask: rounded gradients, images and shadows.
					auto masked = [&](Rect r, TextureHandle texture, SpriteUVRect uv, uint32_t rgba, TextureHandle mask, float corner) {
						if (r.Width <= 0 || r.Height <= 0) return;
						auto& cmd = images.emplace_back(place(r), Vec2{ r.Width, r.Height }, -turn, Unpack(rgba), texture, 0, 0);
						cmd.UvRect = uv;
						cmd.Material = draw.Material;
						cmd.Blend = std::uint8_t(draw.Blend);
						finish(cmd, r);
						if (mask.IsValid()) applyMask(cmd, r, mask, corner);
					};
					const float shortSide = std::min(b.Width, b.Height);
					const int fillRadius = std::clamp(int(std::lround(draw.Radius * s)), 0, std::min(int(shortSide * .5f), 512));
					auto roundMask = [&](int r) { const auto id = r > 0 ? ShapeMask(r, 0) : 0; return id ? resolve(id) : TextureHandle{}; };
					if (draw.Path) {
						if (draw.Text.empty() || draw.View.Width <= 0 || draw.View.Height <= 0) continue;
						// One circular line (a dial, gauge or progress ring) is drawn by the GPU: its value can change every
						// frame without a new texture, and nothing trails behind the rest of the widget.
						if (PathShape::ArcLine arc; draw.StrokeWidth > 0 && (draw.Stroke & 255) && !draw.Color && !draw.ColorEnd && draw.Dash <= 0
							&& !draw.Material && ModeOf(draw) == PathMode::Paint && (!draw.StrokeEnd || draw.Conic) && PathShape::ParseArc(draw.Text, arc)
							&& (!draw.StrokeEnd || arc.Centered)) {
							const float sx = b.Width / draw.View.Width, sy = b.Height / draw.View.Height;
							if (std::abs(sx - sy) <= sx * .001f) {
								const float x = b.X + (arc.X - draw.View.X) * sx, y = b.Y + (arc.Y - draw.View.Y) * sx;
								const float radius = arc.Radius * sx, half = draw.StrokeWidth * s * .5f, extent = radius + half + 2;
								const Rect area{ x - extent, y - extent, extent * 2, extent * 2 };
								auto& cmd = images.emplace_back(place(area), Vec2{ area.Width, area.Height }, -turn - arc.Start * 3.14159265f / 180.f,
									Unpack(draw.Stroke), TextureManager::GetDefaultTexture(DefaultTexture::Square), 0, 0);
								cmd.Color.a *= std::min(draw.Fade, 1.f);
								cmd.Blend = std::uint8_t(draw.Blend);
								cmd.Arc.Radius = radius / extent;
								cmd.Arc.HalfWidth = half / extent;
								cmd.Arc.Sweep = -arc.Sweep * 3.14159265f / 180.f;
								if (draw.StrokeEnd) {
									cmd.Arc.EndColor = draw.StrokeEnd;
									cmd.Arc.EndAlpha = std::min(draw.Fade, 1.f);
									cmd.Arc.Span = draw.Slice > 0 && draw.Slice < 360 ? draw.Slice / 360 : 1.f;
									const float lead = (arc.Start - draw.Angle) / 360;
									cmd.Arc.Lead = lead - std::floor(lead);
								}
								finish(cmd, area);
								clipToAncestor(cmd);
								continue;
							}
						}
						// Rasterized in the draw's own pixels so moving it reuses the texture; huge shapes keep only their
						// visible part. Shadows grow by their blur.
						const PathMode mode = ModeOf(draw);
						const float blur = mode == PathMode::Shadow ? std::ceil(draw.Blur * s * 2) : mode == PathMode::Glass ? float(GlassRange(draw, s)) : 0.f;
						Rect area{ b.X - blur, b.Y - blur, b.Width + 2 * blur, b.Height + 2 * blur };
						constexpr float k_Max = 4096;
						if ((area.Width > k_Max || area.Height > k_Max || area.Width * area.Height > 8e6f) && turn == 0) {
							// A shadow at the edge of the visible part still depends on the shape its blur reaches.
							const float reach = mode != PathMode::Shadow && mode != PathMode::Inset ? 0.f
								: std::ceil(draw.Blur * s * 2 + std::max(std::abs(draw.InsetX), std::abs(draw.InsetY)) * s);
							const float x0 = std::max(area.X, clip.X - reach), y0 = std::max(area.Y, clip.Y - reach);
							const float x1 = std::min(area.X + area.Width, clip.X + clip.Width + reach), y1 = std::min(area.Y + area.Height, clip.Y + clip.Height + reach);
							if (x1 <= x0 || y1 <= y0) continue;
							area = { std::floor(x0), std::floor(y0), std::ceil(x1) - std::floor(x0), std::ceil(y1) - std::floor(y0) };
						}
						// Past the limit the shape is drawn at a lower resolution and stretched.
						const float res = std::min({ 1.f, k_Max / std::max(area.Width, 1.f), k_Max / std::max(area.Height, 1.f) });
						const int width = std::max(1, int(std::ceil(area.Width * res))), height = std::max(1, int(std::ceil(area.Height * res)));
						const float sx = b.Width / draw.View.Width * res, sy = b.Height / draw.View.Height * res;
						// Turned pieces would not meet exactly, and a material wants the whole shape's coordinates.
						const PathEntry* tiles = nullptr;
						const auto id = PathTexture(draw, s * res, sx, sy, (area.X - b.X) * res, (area.Y - b.Y) * res, width, height,
							turn == 0 && !draw.Material ? &tiles : nullptr);
						const auto texture = id ? resolve(id) : TextureHandle{};
						if (!texture.IsValid()) continue;
						const Rect quad{ area.X, area.Y, width / res, height / res };
						if (tiles && !tiles->Cells.empty()) {
							constexpr int k_Tile = PathShape::k_TileSize, k_Cell = k_Tile + 2;
							// An earlier shape that stands in is stretched to the new one's box.
							const float fx = quad.Width / tiles->ShapeWidth, fy = quad.Height / tiles->ShapeHeight;
							for (const auto& tile : tiles->Cells) {
								const float x = float(tile.X * k_Tile), y = float(tile.Y * k_Tile);
								const float w = std::min(float(tile.Span * k_Tile), tiles->ShapeWidth - x), h = std::min(float(k_Tile), tiles->ShapeHeight - y);
								if (w <= 0 || h <= 0) continue;
								const float u = float(tile.Cell % tiles->Columns * k_Cell + 1), v = float(tile.Cell / tiles->Columns * k_Cell + 1);
								const float du = tile.Solid ? 0.f : w, dv = tile.Solid ? 0.f : h;
								piece({ area.X + x * fx, area.Y + y * fy, w * fx, h * fy }, texture,
									{ u / tiles->Width, v / tiles->Height, (u + du) / tiles->Width, (v + dv) / tiles->Height, false }, faded);
							}
							continue;
						}
						if (mode == PathMode::Glass) {
							// A glass shape: its distance field shapes the glass like the glass letters' does.
							auto& cmd = images.emplace_back(place(quad), Vec2{ quad.Width, quad.Height }, -turn, Unpack(draw.Color), TextureHandle{}, 0, 0);
							finish(cmd, quad);
							cmd.GlassBlur = draw.Backdrop * s;
							cmd.GlassRefraction = draw.Refraction * s;
							cmd.GlassOpacity = draw.Opacity;
							cmd.GlassMerge = draw.Merge;
							cmd.GlassMask = texture;
							cmd.GlassMaskRange = float(GlassRange(draw, s)) / res;
							continue;
						}
						piece(quad, texture, {}, mode == PathMode::Paint ? faded : draw.Color);
						continue;
					}
					if (glass && !draw.Text.empty()) {
						// Glass letters: a distance field of the text at output resolution shapes the glass.
						auto* textFont = draw.Font ? FontFor(draw.Font) : nullptr;
						if (!textFont) textFont = font;
						if (!textFont) continue;
						// The field reaches about a stroke's width; a finer range keeps its 8-bit steps small.
						const int range = std::clamp(int(std::ceil(fontSize * .1f)), 3, 32);
						const auto* mask = TextMask(*textFont, draw.Text, fontSize, range, draw.Style);
						if (!mask) continue;
						const auto handle = resolve(mask->Id);
						if (!handle.IsValid()) continue;
						const float w = float(mask->Width), h = float(mask->Height);
						const float x = draw.Right ? b.X + b.Width - w + range : draw.Left ? b.X - range : b.X + (b.Width - w) * .5f;
						const Rect area{ x, b.Y + (b.Height - h) * .5f, w, h };
						auto& cmd = images.emplace_back(place(area), Vec2{ w, h }, -turn, Unpack(draw.Color), TextureHandle{}, 0, 0);
						finish(cmd, area);
						cmd.GlassBlur = draw.Backdrop * s;
						// Bending further than the field reaches would pull from across a whole letter; keep the lens inside it.
						cmd.GlassRefraction = std::min(draw.Refraction * s, range * 1.6f);
						cmd.GlassOpacity = draw.Opacity;
						cmd.GlassMerge = draw.Merge;
						cmd.GlassMask = handle;
						cmd.GlassMaskRange = float(range);
						continue;
					}
					if (draw.Sweep) {
						// A running border light, drawn by the engine's glass pass from the rounded box's outline.
						auto& cmd = images.emplace_back(place(b), Vec2{ b.Width, b.Height }, -turn, Unpack(draw.Color), TextureHandle{}, 0, 0);
						finish(cmd, b);
						cmd.GlassBlur = 0;
						cmd.GlassCorner = float(std::clamp(int(std::lround(draw.Radius * s)), 0, int(shortSide * .5f)));
						if (draw.Cornered) for (int k = 0; k < 4; ++k) cmd.GlassCorners[k] = draw.Corners[k] * s;
						cmd.GlassOpacity = draw.Opacity;
						cmd.GlassMerge = false;
						cmd.GlassSweep = true;
						cmd.SweepPhase = draw.SweepPhase;
						cmd.SweepWidth = draw.Ring * s;
						cmd.SweepTail = Unpack(draw.StrokeEnd);
						continue;
					}
					if (glass || draw.Filter) {
						// The engine draws it over a blurred copy of what is behind; the quad carries the tint. A filter
						// reads what is drawn there instead and changes its colors.
						const int corner = std::clamp(int(std::lround(draw.Radius * s)), 0, int(shortSide * .5f));
						auto& cmd = images.emplace_back(place(b), Vec2{ b.Width, b.Height }, -turn, Unpack(draw.Color), TextureHandle{}, 0, 0);
						finish(cmd, b);
						cmd.GlassBlur = (draw.Filter ? draw.FilterBlur : draw.Backdrop) * s;
						cmd.GlassRefraction = draw.Filter ? 0.f : draw.Refraction * s;
						cmd.GlassCorner = float(corner);
						cmd.GlassOpacity = draw.Opacity;
						cmd.GlassMerge = draw.Merge && !draw.Filter;
						cmd.GlassFilter = draw.Filter;
						if (draw.Filter) std::copy(std::begin(draw.ColorMatrix), std::end(draw.ColorMatrix), cmd.GlassMatrix);
						if (draw.Cornered) for (int k = 0; k < 4; ++k) cmd.GlassCorners[k] = draw.Corners[k] * s;
						continue;
					}
					if (!draw.Text.empty() && !draw.Rich && (draw.ColorEnd || draw.Blend)) {
						// Gradient or blended text is drawn as an image of its glyphs, so it takes ramps and blend modes.
						auto* textFont = draw.Font ? FontFor(draw.Font) : nullptr;
						if (!textFont) textFont = font;
						if (!textFont) continue;
						const auto* image = TextColors(*textFont, draw, fontSize, draw.StrokeWidth * s);
						if (!image) continue;
						const auto handle = resolve(image->Id);
						if (!handle.IsValid()) continue;
						const float w = float(image->Width), h = float(image->Height);
						const float x = draw.Right ? b.X + b.Width - w + image->Pad : draw.Left ? b.X - image->Pad : b.X + (b.Width - w) * .5f;
						piece({ x, b.Y + (b.Height - h) * .5f, w, h }, handle, {}, 0xffffffffu);
						continue;
					}
					if (!draw.Text.empty()) {
						auto* textFont = draw.Font ? FontFor(draw.Font) : nullptr;
						if (!textFont) textFont = font;
						if (!textFont) continue;
						textFont = SizedFont(draw.Font, fontSize, textFont, Incomplete);
						if (FadedText whole; FadeAsOne(draw, fontSize, whole)) {
							const auto* image = TextColors(*textFont, whole.Look, whole.PixelSize, draw.StrokeWidth * s / whole.Scale);
							if (const auto handle = image ? resolve(image->Id) : TextureHandle{}; handle.IsValid()) {
								const float k = whole.Scale, w = image->Width * k, h = image->Height * k, pad = image->Pad * k;
								const float x = draw.Right ? b.X + b.Width - w + pad : draw.Left ? b.X - pad : b.X + (b.Width - w) * .5f;
								// On the baseline the opaque letters stand on.
								piece({ x, b.Y + b.Height * .5f + fontSize * .35f - image->Baseline * k, w, h }, handle, {}, whole.Tint);
								continue;
							}
						}
						auto& cmd = labels.emplace_back();
						cmd.FontPtr = textFont;
						cmd.FontSize = fontSize;
						cmd.Text = draw.Text;
						cmd.RichText = draw.Rich;
						cmd.Bold = (draw.Style & Bold) != 0;
						cmd.Italic = (draw.Style & Italic) != 0;
						cmd.X = draw.Right ? b.X + b.Width - halfW : draw.Left ? b.X - halfW : center.x;
						cmd.Y = center.y - fontSize * .35f;
						cmd.Scale = fontSize / textFont->GetPixelSize();
						cmd.Tint = Unpack(draw.Color);
						if (draw.StrokeWidth > 0 && (draw.Stroke & 255)) {
							cmd.OutlineWidth = draw.StrokeWidth * s;
							cmd.OutlineColor = Unpack(draw.Stroke);
							// The renderer fades outlines with the text; the stroke's alpha already holds the widget's opacity.
							if (cmd.Tint.a > 0) cmd.OutlineColor.a /= cmd.Tint.a;
						}
						cmd.Align = draw.Right ? TextAlignment::Right : draw.Left ? TextAlignment::Left : TextAlignment::Center;
						cmd.VAlign = TextVerticalAlignment::Middle;
						cmd.Direction = draw.Rtl ? TextDirection::RightToLeft : TextDirection::Auto;
						if (turn != 0) {
							cmd.Rotation = -turn;
							cmd.Pivot = center;
						}
						finish(cmd, b);
						clipToAncestor(cmd);
					} else if (draw.Texture) {
						const auto texture = resolve(draw.Texture);
						if (!texture.IsValid()) continue;
						const auto* source = TextureManager::GetTexture(texture);
						const float tw = source ? source->GetWidth() : 0.f, th = source ? source->GetHeight() : 0.f;
						if (draw.Slice > 0 && tw > 0 && th > 0) {
							// 9-slice: the border keeps its texture pixels (times the canvas scale); the middle stretches.
							const float bx = std::min(draw.Slice * s, b.Width * .5f), by = std::min(draw.Slice * s, b.Height * .5f);
							const float u = std::min(draw.Slice / tw, .5f), v = std::min(draw.Slice / th, .5f);
							const float xs[4] = { b.X, b.X + bx, b.X + b.Width - bx, b.X + b.Width };
							const float ys[4] = { b.Y, b.Y + by, b.Y + b.Height - by, b.Y + b.Height };
							const float us[4] = { 0, u, 1 - u, 1 }, vs[4] = { 0, v, 1 - v, 1 };
							for (int row = 0; row < 3; ++row)
								for (int col = 0; col < 3; ++col)
									piece({ xs[col], ys[row], xs[col + 1] - xs[col], ys[row + 1] - ys[row] }, texture,
										{ us[col], vs[row], us[col + 1], vs[row + 1], false });
							continue;
						}
						Rect area = b;
						SpriteUVRect uv{};
						if (draw.Fit != ImageFit::Stretch && tw > 0 && th > 0) {
							const float image = tw / th, box = b.Width / b.Height;
							if (draw.Fit == ImageFit::Contain) {
								if (image > box) { area.Height = b.Width / image; area.Y += (b.Height - area.Height) * .5f; }
								else { area.Width = b.Height * image; area.X += (b.Width - area.Width) * .5f; }
							} else {
								uv.IsFullTexture = false;
								if (image > box) { const float cut = (1 - box / image) * .5f; uv.U0 = cut; uv.U1 = 1 - cut; }
								else { const float cut = (1 - image / box) * .5f; uv.V0 = cut; uv.V1 = 1 - cut; }
							}
						}
						// A fractional origin would bilinearly filter even an icon baked at exactly this size.
						if ((draw.Style & PixelSnapImage) && turn == 0 && WorldRoot == entt::null) {
							const float w = std::max(1.f, std::round(area.Width)), h = std::max(1.f, std::round(area.Height));
							area = { std::round(area.X + (area.Width - w) * .5f), std::round(area.Y + (area.Height - h) * .5f), w, h };
						}
						const int r = std::clamp(int(std::lround(draw.Radius * s)), 0, std::min(int(std::min(area.Width, area.Height) * .5f), 512));
						if (draw.Cornered && area.Width <= 4096 && area.Height <= 4096) {
							// Corners of their own: the rounded box's coverage masks the image.
							const int w = std::max(1, int(std::ceil(area.Width))), h = std::max(1, int(std::ceil(area.Height)));
							float corners[4];
							for (int k = 0; k < 4; ++k) corners[k] = draw.Corners[k] * s;
							const std::string_view shape = CornerBox(float(w), float(h), corners);
							Draw boxed{};
							boxed.Text = shape;
							boxed.Path = true;
							boxed.View = { 0, 0, float(w), float(h) };
							boxed.Color = 0xffffffffu;
							const auto id = PathTexture(boxed, s, 1, 1, 0, 0, w, h);
							masked(area, texture, uv, draw.Color, id ? resolve(id) : TextureHandle{}, 0);
						}
						else if (r > 0) masked(area, texture, uv, draw.Color, roundMask(r), float(r));
						else piece(area, texture, uv);
					} else if (draw.Inset || (draw.ColorEnd && !draw.Stops.empty()) || draw.Cornered
						|| (draw.Ring > 0 && (draw.StrokeEnd || draw.Dash > 0))) {
						// Boxes the corner masks cannot draw go through the path rasterizer as a rounded box: inner
						// shadows, gradients with stops, corners of their own, gradient or dashed outlines, and their shadows.
						const bool shade = draw.Blur > 0 && !draw.Inset;
						const float spread = shade ? std::ceil(draw.Blur * s * 2) : 0.f;
						const Rect full{ b.X - spread, b.Y - spread, b.Width + 2 * spread, b.Height + 2 * spread };
						// As for paths: a huge box keeps only its visible part, and past the limit a lower resolution.
						Rect area = full;
						constexpr float k_Max = 4096;
						if ((area.Width > k_Max || area.Height > k_Max) && turn == 0) {
							// A shadow at the edge of the visible part still depends on the shape its blur reaches.
							const float reach = std::ceil(draw.Blur * s * 2 + std::max(std::abs(draw.InsetX), std::abs(draw.InsetY)) * s);
							const float x0 = std::max(area.X, clip.X - reach), y0 = std::max(area.Y, clip.Y - reach);
							const float x1 = std::min(area.X + area.Width, clip.X + clip.Width + reach), y1 = std::min(area.Y + area.Height, clip.Y + clip.Height + reach);
							if (x1 <= x0 || y1 <= y0) continue;
							area = { std::floor(x0), std::floor(y0), std::ceil(x1) - std::floor(x0), std::ceil(y1) - std::floor(y0) };
						}
						const float res = std::min({ 1.f, k_Max / std::max(area.Width, 1.f), k_Max / std::max(area.Height, 1.f) });
						const int width = std::max(1, int(std::ceil(area.Width * res))), height = std::max(1, int(std::ceil(area.Height * res)));
						float corners[4];
						for (int k = 0; k < 4; ++k) corners[k] = draw.Cornered ? draw.Corners[k] * s : float(fillRadius);
						// An outline strokes the box inset by half its width, so the stroke stays inside like the ring masks.
						const float ring = draw.Ring > 0 ? draw.Ring * s : 0.f;
						float inner[4];
						for (int k = 0; k < 4; ++k) inner[k] = std::max(0.f, corners[k] - ring * .5f);
						const std::string_view shape = CornerBox(b.Width - ring, b.Height - ring, ring > 0 ? inner : corners);
						Draw boxed = draw;
						boxed.Text = shape;
						boxed.Path = true;
						boxed.View = { -spread - ring * .5f, -spread - ring * .5f, std::max(1.f, std::ceil(full.Width)), std::max(1.f, std::ceil(full.Height)) };
						if (ring > 0) {
							boxed.Stroke = draw.Color;
							boxed.StrokeWidth = draw.Ring;
							boxed.Color = 0;
							boxed.ColorEnd = 0;
						} else {
							boxed.StrokeWidth = 0;
							boxed.Stroke = 0;
						}
						const auto id = PathTexture(boxed, s * res, res, res, (area.X - full.X) * res, (area.Y - full.Y) * res, width, height);
						const auto texture = id ? resolve(id) : TextureHandle{};
						if (!texture.IsValid()) continue;
						piece({ area.X, area.Y, width / res, height / res }, texture, {}, draw.Inset || shade ? draw.Color : faded);
					} else if (draw.Blur > 0) {
						const int blur = std::clamp(int(std::lround(draw.Blur * s)), 1, 128);
						const int r = std::clamp(int(std::lround(draw.Radius * s)), 0, 256);
						const auto id = ShadowMask(r, blur);
						const auto mask = id ? resolve(id) : TextureHandle{};
						if (mask.IsValid()) masked({ b.X - blur, b.Y - blur, b.Width + 2.f * blur, b.Height + 2.f * blur }, {}, {},
							draw.Color, mask, float(r + 2 * blur));
					} else if (draw.ColorEnd) {
						const auto id = draw.Radial ? RadialTexture(draw.Color, draw.ColorEnd)
							: GradientTexture(draw.Color, draw.ColorEnd, draw.Angle, b.Width / std::max(b.Height, 1.f));
						const auto texture = id ? resolve(id) : TextureHandle{};
						if (!texture.IsValid()) { piece(b); continue; }
						// Texel centers of the 2x2 texture span the widget, so the ramp starts and ends at its edges.
						const SpriteUVRect uv = draw.Radial ? SpriteUVRect{} : SpriteUVRect{ .25f, .25f, .75f, .75f, false };
						if (fillRadius > 0) masked(b, texture, uv, faded, roundMask(fillRadius), float(fillRadius));
						else piece(b, texture, uv, faded);
					} else {
						// Whole output pixels keep corners crisp and the cached masks few.
						const int half = int(shortSide * .5f);
						const int radius = std::clamp(int(std::lround(draw.Radius * s)), 0, std::min(half, 512));
						int stroke = draw.Ring > 0 ? std::clamp(int(std::lround(draw.Ring * s)), 1, 512) : 0;
						if (2 * stroke >= shortSide) stroke = 0;
						const float x = b.X, y = b.Y, w = b.Width, h = b.Height;
						// Solid pieces sample the opaque center of the latest fill mask instead of the default texture, so
						// whole boxes and the plain quads around them stay one draw.
						auto solid = [&](Rect r) {
							if (solidMask.IsValid()) piece(r, solidMask, k_SolidUv);
							else piece(r);
						};
						if (!radius && !stroke) solid(b);
						else if (!radius) {
							const float t = float(stroke);
							solid({ x, y, w, t });
							solid({ x, y + h - t, w, t });
							solid({ x, y + t, t, h - 2 * t });
							solid({ x + w - t, y + t, t, h - 2 * t });
						} else {
							const auto mask = ShapeMask(radius, stroke);
							const auto texture = mask ? resolve(mask) : TextureHandle{};
							if (!texture.IsValid()) { solid(b); continue; }
							// A fill mask of radius two or more is fully opaque around its center.
							if (!stroke && radius >= 2) solidMask = texture;
							const float c = float(std::max(radius, stroke)), t = float(stroke);
							auto corner = [&](float px, float py, float u, float v) {
								piece({ px, py, c, c }, texture, { u, v, u + .5f, v + .5f, false });
							};
							corner(x, y, 0, 0);
							corner(x + w - c, y, .5f, 0);
							corner(x, y + h - c, 0, .5f);
							corner(x + w - c, y + h - c, .5f, .5f);
							if (!stroke) {
								solid({ x + c, y, w - 2 * c, h });
								solid({ x, y + c, c, h - 2 * c });
								solid({ x + w - c, y + c, c, h - 2 * c });
							} else {
								solid({ x + c, y, w - 2 * c, t });
								solid({ x + c, y + h - t, w - 2 * c, t });
								solid({ x, y + c, t, h - 2 * c });
								solid({ x + w - t, y + c, t, h - 2 * c });
							}
						}
					}
				}
				if (Incomplete) ++Epoch;
				std::erase_if(Textures, [](const auto& pair) { return !pair.second.Visible; });
				TrimGradients();
				TrimPaths();
				TrimTextMasks();
				TrimTextImages();
				TrimBoxTexts();
			}
		};
		std::list<Host> s_Hosts;
		std::unordered_map<ScreenOverlay*, Host*> s_Layers;

		bool Shown(uint64_t texture) {
			const int frame = Time::GetFrameCount();
			for (const auto& host : s_Hosts)
				if (texture && frame - host.ShownFrame <= 2 && host.Textures.contains(texture)) return true;
			return false;
		}

		bool BehindModal(const Host& host) {
			for (auto* layer : ScreenOverlay::All(host.Owner)) {
				if (layer == &host) return false;
				auto it = s_Layers.find(layer);
				if (it != s_Layers.end() && it->second->Blocking()) return true;
			}
			return false;
		}
		// Layers under a modal one keep their focus for when it closes; they get no input meanwhile.
		void ReleaseOtherFocus(Host& host) {
			for (auto& other : s_Hosts) {
				if (&other == &host || &other.Owner != &host.Owner || !other.Tree.Focused() || BehindModal(other)) continue;
				other.Tree.SetFocus(0);
				other.LastFocus = 0;
				other.NavigationCaptured = false;
				other.EndKeyboard();
			}
		}

		struct ReaderPass {
			Host* Layer = nullptr;
			uint64_t Revision = 0;
			OverlayPresentation View{};
			float Width = 0, Height = 0, Scale = 1;
			std::vector<Platform::AccessibleItem> Items;
			std::vector<Key> Keys;
			std::unordered_map<Key, uint64_t> Ids;

			bool Update(Host& host, const OverlayPresentation& pass, uint64_t& next) {
				const auto stats = host.Tree.GetStats();
				const auto revision = stats.Paints + stats.Patches;
				if (Layer && Revision == revision && View.CanvasToClip == pass.CanvasToClip &&
					View.X == pass.X && View.Y == pass.Y && View.Width == pass.Width && View.Height == pass.Height &&
					Width == host.Width && Height == host.Height && Scale == host.Scale) return false;
				Layer = &host;
				View = pass;
				Revision = revision;
				Width = host.Width;
				Height = host.Height;
				Scale = host.Scale;
				const bool world = host.WorldRoot != entt::null;
				Items.clear();
				Keys.clear();
				for (const auto& n : host.Tree.Semantics()) {
					if (n.Name.empty() && n.Text.empty() && (n.Type == Role::Group || n.Type == Role::Image ||
						n.Type == Role::Grid || n.Type == Role::Label) && !(n.Actions & uint32_t(Action::Focus))) continue;
					Rect b = n.Bounds;
					Platform::AccessibleShape shape;
					if (world) {
						if ((n.State & IsOffscreen) || !ProjectWidget(pass, Width, Height, n.Bounds, b, shape)) continue;
					} else b = { b.X * Scale + pass.X, b.Y * Scale + pass.Y, b.Width * Scale, b.Height * Scale };
					auto [it, added] = Ids.try_emplace(n.Id, next);
					if (added) ++next;
					Keys.push_back(n.Id);
					Items.push_back({ it->second, uint32_t(n.Type), n.State, n.Actions, b.X, b.Y,
						b.Width, b.Height, n.Value, std::string(n.Name), std::string(n.Text), shape });
					if (n.Type == Role::Slider || n.Type == Role::Progress)
						Items.back().Text = std::to_string(int(n.Value * 100 + .5f)) + "%";
				}
				// Retire disappeared keys so pending OS actions cannot reach replacement widgets.
				if (Ids.size() != Keys.size()) {
					Ids.clear();
					for (size_t i = 0; i < Keys.size(); ++i) Ids.emplace(Keys[i], Items[i].Id);
				}
				return true;
			}
		};

		// Native accessibility has a single window root, shared by every loaded scene.
		struct WindowReader {
			uint64_t Next = 1;
			std::vector<ReaderPass> Passes;
			std::vector<Platform::AccessibleItem> Snapshot;
			bool Attached = false;

			void Publish() {
				Snapshot.clear();
				for (const auto& pass : Passes)
					Snapshot.insert(Snapshot.end(), pass.Items.begin(), pass.Items.end());
				auto* window = Application::GetWindow();
				Attached = Platform::PublishAccessibility(this, window ? window->GetNativeWindow() : nullptr, Snapshot);
				for (auto& host : s_Hosts) host.Adapter = ScreenReaderAdapter::None;
				if (Attached) for (auto& pass : Passes)
					if (!pass.Items.empty()) pass.Layer->Adapter = k_Adapter;
			}

			void Present(std::span<const OverlayPresentation> presentations) {
				size_t count = 0;
				bool changed = false;
				for (auto& host : s_Hosts) host.KeyboardView.Layer = nullptr;
				for (const auto& view : presentations) {
					auto it = s_Layers.find(view.Layer);
					if (it == s_Layers.end()) continue;
					auto* host = it->second;
					// Readers see the layers in paint order; a modal layer hides the ones below it.
					if (!host->Painted || BehindModal(*host)) continue;
					if (host->WorldRoot != entt::null && (!host->KeyboardView.Layer || view.Camera == host->FocusCamera))
						host->KeyboardView = view;
					if (!host->Tree.ScreenReaderEnabled()) continue;
					auto first = Passes.begin() + count;
					auto found = std::find_if(first, Passes.end(), [&](const ReaderPass& p) {
						return p.Layer == host && p.View.Camera == view.Camera;
					});
					if (found == Passes.end()) {
						Passes.emplace_back();
						if (count + 1 < Passes.size()) std::swap(Passes[count], Passes.back());
					} else if (found != first) {
						std::iter_swap(first, found);
						changed = true;
					}
					changed |= Passes[count++].Update(*host, view, Next);
				}
				for (auto& host : s_Hosts) host.Painted = false;
				changed |= Passes.size() != count;
				Passes.resize(count);
				if (changed || (!Attached && !Snapshot.empty())) Publish();
			}

			void Forget(Host& host) {
				if (std::erase_if(Passes, [&](const auto& p) { return p.Layer == &host; })) Publish();
			}

			void Dispatch(bool enabled) {
				if (!Attached) return;
				Platform::AccessibleAction request;
				while (Platform::PollAccessibility(this, request)) {
					if (!enabled) continue;
					for (const auto& pass : Passes) {
						auto& host = *pass.Layer;
						auto item = std::find_if(pass.Items.begin(), pass.Items.end(), [&](const auto& n) { return n.Id == request.Id; });
						if (item == pass.Items.end()) continue;
						if (!host.Tree.ScreenReaderEnabled() || !host.Layer.Interactive || BehindModal(host) || !host.Refresh()) break;
						const Key key = pass.Keys[item - pass.Items.begin()];
						const auto action = Action(request.Action);
						if (!host.Tree.Perform(key, action)) break;
						if (host.Tree.Focused() == key && (action == Action::Focus || action == Action::Activate ||
							action == Action::PickUp || action == Action::Drop)) {
							for (auto& other : s_Hosts) {
								if (&other == &host || (&other.Owner != &host.Owner && other.Adapter == ScreenReaderAdapter::None)) continue;
								other.Tree.SetFocus(0);
								other.LastFocus = 0;
								other.NavigationCaptured = false;
								other.EndKeyboard();
							}
							host.LastFocus = key;
							host.FocusCamera = pass.View.Camera;
							host.KeyboardView = pass.View;
						}
						break;
					}
				}
			}
		};
		WindowReader s_Reader;
		void DispatchReader(bool enabled) { s_Reader.Dispatch(enabled); }
		void PresentReader(std::span<const OverlayPresentation> passes) { s_Reader.Present(passes); }

		uint32_t s_Provider = 0;
		Document* Attach(Scene& scene, EntityHandle root, EntityHandle entity, float width, float height) {
			auto& host = s_Hosts.emplace_back(scene, root, entity, width, height);
			if (!ScreenOverlay::Attach(scene, host)) {
				s_Hosts.pop_back();
				return nullptr;
			}
			s_Layers.emplace(&host, &host);
			return &host.Tree;
		}
		void Remove(Host& host) {
			s_Layers.erase(&host);
			s_Reader.Forget(host);
			host.EndKeyboard();
			ScreenOverlay::Detach(host.Owner, host);
			ForgetBinding(host.Tree);
		}
		void Removed(Scene& scene, entt::registry&, EntityHandle entity) {
			s_Hosts.remove_if([&](Host& host) {
				if (&host.Owner != &scene || host.Entity != entity) return false;
				Remove(host);
				return true;
			});
		}
		void Added(Scene& scene, entt::registry&, EntityHandle entity) {
			RefreshCanvas(scene, entity);
		}
		void Connect(Scene& scene) {
			BeginCanvasSession(scene);
			auto& r = scene.GetRegistry();
			r.on_construct<Canvas>().connect<&Added>(scene);
			r.on_destroy<Canvas>().connect<&Removed>(scene);
		}
		void Restore(Scene& scene) {
			for (auto entity : scene.GetRegistry().view<Canvas>()) RefreshCanvas(scene, entity);
		}
		void Disconnect(Scene& scene) {
			EndCanvasSession(scene);
			auto& r = scene.GetRegistry();
			r.on_construct<Canvas>().disconnect<&Added>(scene);
			r.on_destroy<Canvas>().disconnect<&Removed>(scene);
			Unmount(scene);
		}
	}

	ScreenReaderAdapter GetScreenReaderAdapter(const Document& document) {
		for (const auto& host : s_Hosts)
			if (&host.Tree == &document) return host.Adapter;
		return ScreenReaderAdapter::None;
	}

	bool GetScreenReaderBounds(const Document& document, Key key, Rect& bounds, uint32_t view) {
		if (!s_Reader.Attached || !document.ScreenReaderEnabled()) return false;
		for (const auto& pass : s_Reader.Passes) {
			if (&pass.Layer->Tree != &document) continue;
			auto it = std::find(pass.Keys.begin(), pass.Keys.end(), key);
			if (it == pass.Keys.end()) continue;
			const auto& item = pass.Items[it - pass.Keys.begin()];
			if (item.State & IsOffscreen) continue;
			if (view) { --view; continue; }
			bounds = { item.X, item.Y, item.Width, item.Height };
			return true;
		}
		return false;
	}

	Key ScreenReaderHitTest(const Document& document, float x, float y) {
		if (!s_Reader.Attached || !document.ScreenReaderEnabled()) return 0;
		for (auto it = s_Reader.Passes.rbegin(); it != s_Reader.Passes.rend(); ++it) {
			if (&it->Layer->Tree != &document) continue;
			for (size_t i = it->Items.size(); i > 0; --i)
				if (it->Items[i - 1].Contains(x, y)) return it->Keys[i - 1];
		}
		return 0;
	}

	bool SetScaling(Document& document, const Scaling& scaling) {
		if (!scaling.IsValid()) return false;
		for (auto& host : s_Hosts) {
			if (&host.Tree != &document) continue;
			if (host.WorldRoot != entt::null) return false;
			host.Scaling = scaling;
			return true;
		}
		return false;
	}
	bool SetLayer(Document& document, const LayerSettings& layer) {
		for (auto& host : s_Hosts) {
			if (&host.Tree != &document) continue;
			LayerSettings next = layer;
			next.Visible = next.Visible != 0;
			next.Interactive = next.Interactive != 0;
			next.Modal = next.Modal != 0;
			next.Reserved = 0;
			if (next.Order != host.Layer.Order) ScreenOverlay::SetOrder(host.Owner, host, next.Order);
			if (host.Layer.Visible && !next.Visible) {
				// A hidden layer gives up focus, the keyboard and its touches; showing it again starts fresh.
				++host.Showing;
				host.Tree.SetFocus(0);
				host.LastFocus = 0;
				host.EndKeyboard();
				host.ReleaseMissingContacts(0);
				host.MouseFinger = Host::k_None;
				host.PointerCaptured = host.NavigationCaptured = false;
			}
			host.Layer = next;
			return true;
		}
		return false;
	}
	bool GetLayer(const Document& document, LayerSettings& layer) {
		for (const auto& host : s_Hosts) {
			if (&host.Tree != &document) continue;
			layer = host.Layer;
			return true;
		}
		return false;
	}
	bool GetScaling(const Document& document, Scaling& scaling) {
		for (const auto& host : s_Hosts) {
			if (&host.Tree != &document || host.WorldRoot != entt::null) continue;
			scaling = host.Scaling;
			return true;
		}
		return false;
	}
	float GetScale(const Document& document) {
		for (const auto& host : s_Hosts)
			if (&host.Tree == &document) return host.Scale;
		return 1;
	}

	namespace {
		struct OpenedWindow { Document* Tree; UIWindow* Window; };
		std::vector<OpenedWindow> s_Windows;
		bool Alive(const UIWindow* window) {
			const auto all = UIWindow::All();
			return std::find(all.begin(), all.end(), window) != all.end();
		}
		// Plain surfaces of the title bar move the window; a point over anything that takes the pointer keeps it.
		UIWindowHit TitleBarHit(const Document& tree, float barHeight, float x, float y) {
			const float scale = GetScale(tree);
			if (scale <= 0 || y >= barHeight * scale) return UIWindowHit::Normal;
			Key hits[32];
			const size_t count = std::min(tree.HitTestAll(x / scale, y / scale, hits), std::size(hits));
			for (size_t i = 0; i < count; ++i) {
				Widget spec;
				if (!tree.GetWidget(hits[i], spec) || (spec.Options & (PointerEvents | Draggable | DropTarget | AcceptFiles))) return UIWindowHit::Normal;
				switch (spec.Type) {
				case Kind::Stack: case Kind::Row: case Kind::Column: case Kind::Box: case Kind::Text: case Kind::Image:
				case Kind::Spacer: case Kind::Path: case Kind::RichText:
					break;
				default:
					return UIWindowHit::Normal;
				}
			}
			return UIWindowHit::Drag;
		}
	}

	Document* OpenWindow(const WindowOptions& options) {
		std::erase_if(s_Windows, [](const OpenedWindow& opened) { return !Alive(opened.Window); });
		UIWindowSpec spec;
		spec.Title = std::string(options.Title);
		spec.Width = options.Width;
		spec.Height = options.Height;
		spec.MinWidth = options.MinWidth;
		spec.MinHeight = options.MinHeight;
		spec.Resizable = options.Resizable;
		spec.Borderless = options.CustomTitleBar;
		spec.Owned = options.Owned;
		const uint32_t c = options.Background;
		spec.ClearColor = Color(float(c >> 24 & 255) / 255.f, float(c >> 16 & 255) / 255.f, float(c >> 8 & 255) / 255.f, float(c & 255) / 255.f);
		UIWindow* window = UIWindow::Open(spec);
		if (!window) return nullptr;
		Document* tree = Mount(window->GetScene());
		if (!tree) {
			UIWindow::Close(window);
			return nullptr;
		}
		SetScaling(*tree, { ScaleMode::Display, 1 });
		if (options.CustomTitleBar) {
			const float bar = std::max(options.TitleBarHeight, 0.f);
			window->SetHitTest([tree, bar](float x, float y) { return TitleBarHit(*tree, bar, x, y); });
		}
		s_Windows.push_back({ tree, window });
		return tree;
	}

	void CloseWindow(Document& document) {
		for (auto it = s_Windows.begin(); it != s_Windows.end(); ++it) {
			if (it->Tree != &document) continue;
			UIWindow* window = it->Window;
			s_Windows.erase(it);
			if (Alive(window)) UIWindow::Close(window);
			return;
		}
	}

	UIWindow* GetWindow(const Document& document) {
		for (const auto& opened : s_Windows)
			if (opened.Tree == &document) return Alive(opened.Window) ? opened.Window : nullptr;
		return nullptr;
	}

	void RefreshCanvas(Scene& scene, EntityHandle owner) {
		const auto root = WorldUI::FindRoot(scene.GetRegistry(), owner);
		for (auto& host : s_Hosts) {
			if (&host.Owner != &scene || host.Entity != owner) continue;
			if (host.WorldRoot == root) { host.Revision = 0; host.Refresh(); return; }
			Removed(scene, scene.GetRegistry(), owner);
			break;
		}
		Attach(scene, root, owner, 0, 0);
	}

	Document* Authored(Scene& scene, uint64_t entityId) {
		EntityHandle entity;
		if (!entityId || !scene.TryResolveEntityRef(entityId, entity)) return nullptr;
		for (auto& host : s_Hosts)
			if (&host.Owner == &scene && host.Entity == entity && host.Refresh()) return &host.Tree;
		return nullptr;
	}
	Document* Mount(Scene& scene) {
		return Attach(scene, entt::null, entt::null, 0, 0);
	}
	Document* MountWorld(Scene& scene, uint64_t entityId, float width, float height) {
		Scene* source = nullptr;
		EntityHandle root;
		if (!(width > 0 && width <= 1e7f && height > 0 && height <= 1e7f)
			|| !ResolveEntityReference(entityId, source, root) || source != &scene
			|| WorldUI::FindRoot(scene.GetRegistry(), root) != root) return nullptr;
		return Attach(scene, root, entt::null, width, height);
	}
	void Unmount(Document& tree) {
		s_Hosts.remove_if([&](Host& host) {
			if (&host.Tree != &tree || host.Entity != entt::null) return false;
			Remove(host);
			return true;
		});
	}
	void Unmount(Scene& scene) {
		s_Hosts.remove_if([&](Host& host) {
			if (&host.Owner != &scene) return false;
			Remove(host);
			return true;
		});
	}
	bool RestoreAuthored(Scene& scene) {
		auto& registry = scene.GetRegistry();
		bool complete = true;
		for (auto owner : registry.view<Canvas>()) {
			if (std::any_of(s_Hosts.begin(), s_Hosts.end(), [&](const Host& host) {
				return &host.Owner == &scene && host.Entity == owner;
			})) continue;
			if (!Attach(scene, WorldUI::FindRoot(registry, owner), owner, 0, 0)) complete = false;
		}
		return complete;
	}
}

extern "C" FUNKE_PACKAGE_API int FunkePackage_OnLoad() {
	using namespace Funke;
	UI::RegisterCanvas();
	if constexpr (UI::k_Adapter != UI::ScreenReaderAdapter::None) ScreenOverlay::SetPresentationCallback(UI::PresentReader);
	SceneExtensions::Register({ "Funke.UI", UI::Connect, UI::Restore, UI::Disconnect });
	UI::s_Provider = TextureManager::AddReferenceProvider([](const TextureManager::ReferenceEmitter& emit) {
		for (const auto& host : UI::s_Hosts)
			for (const auto& [id, entry] : host.Textures)
				if (entry.Handle.IsValid()) emit(entry.Handle);
	});
	return 0;
}

extern "C" FUNKE_PACKAGE_API void FunkePackage_OnUnload() {
	using namespace Funke;
	TextureManager::RemoveReferenceProvider(UI::s_Provider);
	if constexpr (UI::k_Adapter != UI::ScreenReaderAdapter::None) ScreenOverlay::SetPresentationCallback(nullptr);
	SceneExtensions::Unregister("Funke.UI");
	while (!UI::s_Hosts.empty()) UI::Unmount(UI::s_Hosts.front().Owner);
	UI::ReleaseShapes();
	UI::ClearBindings();
}
