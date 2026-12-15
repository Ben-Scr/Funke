#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Collections/Viewport.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "Systems/UIEventSystem.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/FunkeProject.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/UI/InteractableComponent.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Text/FontManager.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

	// Front-most Interactable UI entity under the pointer (or 0). Reads UIEventSystem's per-frame
	// hover result, which is already gated on an enabled InteractableComponent.
	static int Funke_UI_GetHoveredEntity(uint64_t* outEntityID) {
		if (!outEntityID) return 0;
		*outEntityID = 0;

		Scene* scene = GetScene();
		if (!scene) return 0;

		auto* uiEvents = scene->GetSystem<UIEventSystem>();
		if (!uiEvents) return 0;

		EntityHandle hovered = uiEvents->GetHoveredEntity(*scene);
		if (hovered == entt::null || !scene->IsValid(hovered)) return 0;

		*outEntityID = GetEntityScriptId(*scene, hovered);
		return *outEntityID != 0 ? 1 : 0;
	}

	// ── TextRenderer ────────────────────────────────────────────────────

	static int Funke_TextRenderer_GetTextBuffer(uint64_t entityID, char* outBuffer, int capacity)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle) || !scene->HasComponent<TextRendererComponent>(handle)) {
			return CopyCStringToBuffer("", outBuffer, capacity);
		}
		return CopyCStringToBuffer(scene->GetComponent<TextRendererComponent>(handle).Text.c_str(), outBuffer, capacity);
	}

	static void Funke_TextRenderer_SetText(uint64_t entityID, const char* text)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.Text = text ? text : "";
	}

	static uint64_t Funke_TextRenderer_GetFont(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0);

		uint64_t assetId = static_cast<uint64_t>(comp.FontAssetId);
		if (assetId == 0 && FontManager::IsValid(comp.ResolvedFont)) {
			assetId = FontManager::GetFontAssetUUID(comp.ResolvedFont);
			if (assetId != 0) {
				comp.FontAssetId = UUID(assetId);
			}
		}
		return assetId;
	}

	static void Funke_TextRenderer_SetFont(uint64_t entityID, uint64_t assetId)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );

		comp.FontAssetId = UUID(assetId);
		// Force the renderer to re-resolve next frame at the current FontSize.
		comp.ResolvedFont = FontHandle{};
	}

	static float Funke_TextRenderer_GetFontSize(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 32.0f);
		return comp.FontSize;
	}

	static void Funke_TextRenderer_SetFontSize(uint64_t entityID, float size)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.FontSize = size;
		// A new pixel size needs a different atlas slot — invalidate the cache.
		comp.ResolvedFont = FontHandle{};
	}

	static void Funke_TextRenderer_GetColor(uint64_t entityID, float* r, float* g, float* b, float* a)
	{
		GET_COMPONENT(TextRendererComponent, entityID, (void)(*r = 1, *g = 1, *b = 1, *a = 1));
		*r = comp.Color.r; *g = comp.Color.g; *b = comp.Color.b; *a = comp.Color.a;
	}

	static void Funke_TextRenderer_SetColor(uint64_t entityID, float r, float g, float b, float a)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.Color = { r, g, b, a };
	}

	static float Funke_TextRenderer_GetLetterSpacing(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0.0f);
		return comp.LetterSpacing;
	}

	static void Funke_TextRenderer_SetLetterSpacing(uint64_t entityID, float spacing)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.LetterSpacing = spacing;
	}

	static float Funke_TextRenderer_GetLineSpacing(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0.0f);
		return comp.LineSpacing;
	}

	static void Funke_TextRenderer_SetLineSpacing(uint64_t entityID, float spacing)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.LineSpacing = spacing;
	}

	static int Funke_TextRenderer_GetBold(uint64_t entityID) {
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return comp.Bold ? 1 : 0;
	}

	static void Funke_TextRenderer_SetBold(uint64_t entityID, int enabled) {
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.Bold = enabled != 0;
	}

	static int Funke_TextRenderer_GetItalic(uint64_t entityID) {
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return comp.Italic ? 1 : 0;
	}

	static void Funke_TextRenderer_SetItalic(uint64_t entityID, int enabled) {
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.Italic = enabled != 0;
	}

	static int Funke_TextRenderer_GetRichText(uint64_t entityID) {
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return comp.RichText ? 1 : 0;
	}

	static void Funke_TextRenderer_SetRichText(uint64_t entityID, int enabled) {
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.RichText = enabled != 0;
	}

	// values: outlineWidth, outline r g b a, shadowOffsetX, shadowOffsetY, shadow r g b a.
	static void Funke_TextRenderer_GetEffects(uint64_t entityID, float* values, int count)
	{
		if (!values || count <= 0) return;
		GET_COMPONENT(TextRendererComponent, entityID, );
		const float all[] = {
			comp.OutlineWidth, comp.OutlineColor.r, comp.OutlineColor.g, comp.OutlineColor.b, comp.OutlineColor.a,
			comp.ShadowOffset.x, comp.ShadowOffset.y, comp.ShadowColor.r, comp.ShadowColor.g, comp.ShadowColor.b, comp.ShadowColor.a,
		};
		std::copy_n(all, std::min<int>(count, static_cast<int>(std::size(all))), values);
	}

	static void Funke_TextRenderer_SetEffects(uint64_t entityID, const float* values, int count)
	{
		if (!values || count < 11) return;
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.OutlineWidth = std::isfinite(values[0]) ? std::max(values[0], 0.0f) : 0.0f;
		comp.OutlineColor = Color{ values[1], values[2], values[3], values[4] };
		comp.ShadowOffset = Vec2{ values[5], values[6] };
		comp.ShadowColor = Color{ values[7], values[8], values[9], values[10] };
	}

	static int Funke_TextRenderer_GetHAlign(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return static_cast<int>(comp.HAlign);
	}

	static void Funke_TextRenderer_SetHAlign(uint64_t entityID, int align)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.HAlign = static_cast<TextAlignment>(align);
	}

	static int Funke_TextRenderer_GetVAlign(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return static_cast<int>(comp.VAlign);
	}

	static void Funke_TextRenderer_SetVAlign(uint64_t entityID, int align)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.VAlign = static_cast<TextVerticalAlignment>(align);
	}

	static int Funke_TextRenderer_GetWrapMode(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return static_cast<int>(comp.WrapMode);
	}

	static void Funke_TextRenderer_SetWrapMode(uint64_t entityID, int mode)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.WrapMode = static_cast<TextWrapMode>(mode);
	}

	// WrapWidth get/set thunks removed alongside the field. The C#
	// TextRenderer.WrapWidth property is gone too; use Margin to
	// inset wrapped text.

	static int Funke_TextRenderer_GetSortingOrder(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return comp.SortingOrder;
	}

	static void Funke_TextRenderer_SetSortingOrder(uint64_t entityID, int order)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.SortingOrder = static_cast<int16_t>(order);
	}

	static int Funke_TextRenderer_GetSortingLayer(uint64_t entityID)
	{
		GET_COMPONENT(TextRendererComponent, entityID, 0);
		return comp.SortingLayer;
	}

	static void Funke_TextRenderer_SetSortingLayer(uint64_t entityID, int layer)
	{
		GET_COMPONENT(TextRendererComponent, entityID, );
		comp.SortingLayer = static_cast<uint8_t>(layer);
	}

	// ── UI: RectTransform2D ─────────────────────────────────────────────

	struct RectLayoutReference {
		Vec2 Min{ 0.0f, 0.0f };
		Vec2 Max{ 0.0f, 0.0f };
		Vec2 Pivot{ 0.0f, 0.0f };
		Vec2 Scale{ 1.0f, 1.0f };
		float Rotation = 0.0f;
	};

	static bool TryGetUiViewportSize(int& outWidth, int& outHeight) {
		const Window::UIRegion uiRegion = Window::GetUIRegion();
		if (uiRegion.IsActive()) {
			outWidth = uiRegion.Width;
			outHeight = uiRegion.Height;
			return outWidth > 0 && outHeight > 0;
		}

		Viewport* viewport = Window::GetMainViewport();
		if (!viewport || viewport->GetWidth() <= 0 || viewport->GetHeight() <= 0) {
			outWidth = 0;
			outHeight = 0;
			return false;
		}

		outWidth = viewport->GetWidth();
		outHeight = viewport->GetHeight();
		return true;
	}

	static bool TryGetRootRectReference(RectLayoutReference& outReference) {
		int vpW = 0;
		int vpH = 0;
		if (!TryGetUiViewportSize(vpW, vpH)) {
			return false;
		}

		// Same parent rect and scale UILayoutSystem gives UI roots: the safe area of the UI surface.
		const float halfW = static_cast<float>(vpW) * 0.5f;
		const float halfH = static_cast<float>(vpH) * 0.5f;
		const Window::SafeAreaInsets insets = Window::GetSafeAreaInsets();
		outReference.Min = Vec2{ -halfW + insets.Left, -halfH + insets.Bottom };
		outReference.Max = Vec2{ halfW - insets.Right, halfH - insets.Top };
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		const float uiScale = project
			? project->ComputeUIScale(outReference.Max.x - outReference.Min.x, outReference.Max.y - outReference.Min.y)
			: 1.0f;
		outReference.Pivot = Vec2{ 0.0f, 0.0f };
		outReference.Scale = Vec2{ uiScale, uiScale };
		outReference.Rotation = 0.0f;
		return true;
	}

	static Vec2 ScreenPositionToUiSpace(float x, float y, int viewportWidth, int viewportHeight) {
		return Vec2{
			x - static_cast<float>(viewportWidth) * 0.5f,
			static_cast<float>(viewportHeight) * 0.5f - y
		};
	}

	static Vec2 UiSpaceToScreenPosition(const Vec2& position, int viewportWidth, int viewportHeight) {
		return Vec2{
			position.x + static_cast<float>(viewportWidth) * 0.5f,
			static_cast<float>(viewportHeight) * 0.5f - position.y
		};
	}

	static Vec2 RotateAround(const Vec2& point, const Vec2& pivot, float rotation) {
		if (rotation == 0.0f) return point;
		const float c = std::cos(rotation);
		const float s = std::sin(rotation);
		const float dx = point.x - pivot.x;
		const float dy = point.y - pivot.y;
		return Vec2{
			pivot.x + c * dx - s * dy,
			pivot.y + s * dx + c * dy
		};
	}

	static RectLayoutReference ResolveRectReference(
		const RectTransform2DComponent& rect,
		const RectLayoutReference& parent)
	{
		RectLayoutReference resolved;
		resolved.Rotation = parent.Rotation + rect.LocalRotation;
		resolved.Scale = Vec2{
			parent.Scale.x * rect.LocalScale.x,
			parent.Scale.y * rect.LocalScale.y
		};

		const Vec2 parentSize{ parent.Max.x - parent.Min.x, parent.Max.y - parent.Min.y };
		const Vec2 normMin{
			std::min(rect.AnchorMin.x, rect.AnchorMax.x),
			std::min(rect.AnchorMin.y, rect.AnchorMax.y)
		};
		const Vec2 normMax{
			std::max(rect.AnchorMin.x, rect.AnchorMax.x),
			std::max(rect.AnchorMin.y, rect.AnchorMax.y)
		};

		const Vec2 anchorBL{
			parent.Min.x + parentSize.x * normMin.x,
			parent.Min.y + parentSize.y * normMin.y
		};
		const Vec2 anchorTR{
			parent.Min.x + parentSize.x * normMax.x,
			parent.Min.y + parentSize.y * normMax.y
		};
		const Vec2 anchorCenter{
			(anchorBL.x + anchorTR.x) * 0.5f,
			(anchorBL.y + anchorTR.y) * 0.5f
		};

		Vec2 pivotWorld{
			anchorCenter.x + rect.AnchoredPosition.x * parent.Scale.x,
			anchorCenter.y + rect.AnchoredPosition.y * parent.Scale.y
		};
		pivotWorld = RotateAround(pivotWorld, parent.Pivot, parent.Rotation);

		const Vec2 finalSize{
			rect.SizeDelta.x * resolved.Scale.x,
			rect.SizeDelta.y * resolved.Scale.y
		};
		resolved.Min = Vec2{
			pivotWorld.x - finalSize.x * rect.Pivot.x,
			pivotWorld.y - finalSize.y * rect.Pivot.y
		};
		resolved.Max = Vec2{ resolved.Min.x + finalSize.x, resolved.Min.y + finalSize.y };
		resolved.Pivot = pivotWorld;
		return resolved;
	}

	static bool TryResolveRectReference(Scene& scene, EntityHandle entity, RectLayoutReference& outReference, int depth = 0);

	static bool TryResolveParentRectReference(Scene& scene, EntityHandle entity, RectLayoutReference& outReference, int depth) {
		EntityHandle parent = entt::null;
		if (scene.HasComponent<HierarchyComponent>(entity)) {
			parent = scene.GetComponent<HierarchyComponent>(entity).Parent;
		}

		if (parent != entt::null && scene.IsValid(parent) && scene.HasComponent<RectTransform2DComponent>(parent)) {
			return TryResolveRectReference(scene, parent, outReference, depth + 1);
		}

		return TryGetRootRectReference(outReference);
	}

	static bool TryResolveRectReference(Scene& scene, EntityHandle entity, RectLayoutReference& outReference, int depth) {
		if (depth > 128 || !scene.IsValid(entity) || !scene.HasComponent<RectTransform2DComponent>(entity)) {
			return false;
		}

		const auto& rect = scene.GetComponent<RectTransform2DComponent>(entity);
		if (rect.ResolvedValid) {
			outReference.Min = rect.ResolvedMin;
			outReference.Max = rect.ResolvedMax;
			outReference.Pivot = rect.ResolvedPivot;
			outReference.Scale = rect.Scale;
			outReference.Rotation = rect.Rotation;
			return true;
		}

		RectLayoutReference parent;
		if (!TryResolveParentRectReference(scene, entity, parent, depth)) {
			return false;
		}
		outReference = ResolveRectReference(rect, parent);
		return true;
	}

	static Vec2 ResolveAnchorCenter(const RectTransform2DComponent& rect, const RectLayoutReference& parent) {
		const Vec2 parentSize{ parent.Max.x - parent.Min.x, parent.Max.y - parent.Min.y };
		const Vec2 normMin{
			std::min(rect.AnchorMin.x, rect.AnchorMax.x),
			std::min(rect.AnchorMin.y, rect.AnchorMax.y)
		};
		const Vec2 normMax{
			std::max(rect.AnchorMin.x, rect.AnchorMax.x),
			std::max(rect.AnchorMin.y, rect.AnchorMax.y)
		};

		const Vec2 anchorBL{
			parent.Min.x + parentSize.x * normMin.x,
			parent.Min.y + parentSize.y * normMin.y
		};
		const Vec2 anchorTR{
			parent.Min.x + parentSize.x * normMax.x,
			parent.Min.y + parentSize.y * normMax.y
		};
		return Vec2{
			(anchorBL.x + anchorTR.x) * 0.5f,
			(anchorBL.y + anchorTR.y) * 0.5f
		};
	}

	static void Funke_RectTransform_GetScreenPosition(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 0.0f, *outY = 0.0f));

		int vpW = 0;
		int vpH = 0;
		if (!TryGetUiViewportSize(vpW, vpH)) {
			*outX = 0.0f;
			*outY = 0.0f;
			return;
		}

		RectLayoutReference resolved;
		if (!TryResolveRectReference(*scene, handle, resolved)) {
			*outX = 0.0f;
			*outY = 0.0f;
			return;
		}

		const Vec2 center{
			(resolved.Min.x + resolved.Max.x) * 0.5f,
			(resolved.Min.y + resolved.Max.y) * 0.5f
		};
		const Vec2 screenPosition = UiSpaceToScreenPosition(center, vpW, vpH);
		*outX = screenPosition.x;
		*outY = screenPosition.y;
	}

	static void Funke_RectTransform_SetScreenPosition(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );

		int vpW = 0;
		int vpH = 0;
		if (!TryGetUiViewportSize(vpW, vpH)) {
			return;
		}

		RectLayoutReference parent;
		if (!TryResolveParentRectReference(*scene, handle, parent, 0)) {
			return;
		}

		const Vec2 uiPosition = ScreenPositionToUiSpace(x, y, vpW, vpH);
		const Vec2 rectScale{
			parent.Scale.x * comp.LocalScale.x,
			parent.Scale.y * comp.LocalScale.y
		};
		const Vec2 finalSize{
			comp.SizeDelta.x * rectScale.x,
			comp.SizeDelta.y * rectScale.y
		};
		const Vec2 desiredPivot{
			uiPosition.x + finalSize.x * (comp.Pivot.x - 0.5f),
			uiPosition.y + finalSize.y * (comp.Pivot.y - 0.5f)
		};
		const Vec2 unrotated = RotateAround(desiredPivot, parent.Pivot, -parent.Rotation);
		const Vec2 anchorCenter = ResolveAnchorCenter(comp, parent);
		const float scaleX = parent.Scale.x != 0.0f ? parent.Scale.x : 1.0f;
		const float scaleY = parent.Scale.y != 0.0f ? parent.Scale.y : 1.0f;
		comp.AnchoredPosition = Vec2{
			(unrotated.x - anchorCenter.x) / scaleX,
			(unrotated.y - anchorCenter.y) / scaleY
		};

		const RectLayoutReference resolved = ResolveRectReference(comp, parent);
		comp.Rotation = resolved.Rotation;
		comp.Scale = resolved.Scale;
		comp.ResolvedMin = resolved.Min;
		comp.ResolvedMax = resolved.Max;
		comp.ResolvedPivot = resolved.Pivot;
		comp.ResolvedValid = true;
	}

	static void Funke_RectTransform_GetAnchorMin(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 0.5f, *outY = 0.5f));
		*outX = comp.AnchorMin.x; *outY = comp.AnchorMin.y;
	}
	static void Funke_RectTransform_SetAnchorMin(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.AnchorMin = { x, y };
	}
	static void Funke_RectTransform_GetAnchorMax(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 0.5f, *outY = 0.5f));
		*outX = comp.AnchorMax.x; *outY = comp.AnchorMax.y;
	}
	static void Funke_RectTransform_SetAnchorMax(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.AnchorMax = { x, y };
	}
	static void Funke_RectTransform_GetPivot(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 0.5f, *outY = 0.5f));
		*outX = comp.Pivot.x; *outY = comp.Pivot.y;
	}
	static void Funke_RectTransform_SetPivot(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.Pivot = { x, y };
	}
	static void Funke_RectTransform_GetAnchoredPosition(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 0.0f, *outY = 0.0f));
		*outX = comp.AnchoredPosition.x; *outY = comp.AnchoredPosition.y;
	}
	static void Funke_RectTransform_SetAnchoredPosition(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.AnchoredPosition = { x, y };
	}
	static void Funke_RectTransform_GetSizeDelta(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 100.0f, *outY = 100.0f));
		*outX = comp.SizeDelta.x; *outY = comp.SizeDelta.y;
	}
	static void Funke_RectTransform_SetSizeDelta(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.SizeDelta = { x, y };
	}
	// Get* returns world value (set by UILayoutSystem); Set* writes Local* — world writes would be overwritten on next layout pass.
	static float Funke_RectTransform_GetRotation(uint64_t entityID) {
		GET_COMPONENT(RectTransform2DComponent, entityID, 0.0f);
		return comp.Rotation;
	}
	static void Funke_RectTransform_SetRotation(uint64_t entityID, float rotation) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.LocalRotation = rotation;
	}
	static void Funke_RectTransform_GetScale(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 1.0f, *outY = 1.0f));
		*outX = comp.Scale.x; *outY = comp.Scale.y;
	}
	static void Funke_RectTransform_SetScale(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.LocalScale = { x, y };
	}
	static float Funke_RectTransform_GetLocalRotation(uint64_t entityID) {
		GET_COMPONENT(RectTransform2DComponent, entityID, 0.0f);
		return comp.LocalRotation;
	}
	static void Funke_RectTransform_SetLocalRotation(uint64_t entityID, float rotation) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.LocalRotation = rotation;
	}
	static void Funke_RectTransform_GetLocalScale(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outX = 1.0f, *outY = 1.0f));
		*outX = comp.LocalScale.x; *outY = comp.LocalScale.y;
	}
	static void Funke_RectTransform_SetLocalScale(uint64_t entityID, float x, float y) {
		GET_COMPONENT(RectTransform2DComponent, entityID, );
		comp.LocalScale = { x, y };
	}
	static void Funke_RectTransform_GetResolvedSize(uint64_t entityID, float* outW, float* outH) {
		GET_COMPONENT(RectTransform2DComponent, entityID, (void)(*outW = 0.0f, *outH = 0.0f));
		const Vec2 size = comp.GetSize();
		*outW = size.x; *outH = size.y;
	}

	// ── UI: Image ───────────────────────────────────────────────────────

	static void Funke_Image_GetColor(uint64_t entityID, float* r, float* g, float* b, float* a) {
		GET_COMPONENT(ImageComponent, entityID, (void)(*r = 1, *g = 1, *b = 1, *a = 1));
		*r = comp.Color.r; *g = comp.Color.g; *b = comp.Color.b; *a = comp.Color.a;
	}
	static void Funke_Image_SetColor(uint64_t entityID, float r, float g, float b, float a) {
		GET_COMPONENT(ImageComponent, entityID, );
		comp.Color = Color{ r, g, b, a };
	}
	static uint64_t Funke_Image_GetTexture(uint64_t entityID) {
		GET_COMPONENT(ImageComponent, entityID, 0ull);
		return static_cast<uint64_t>(comp.TextureAssetId);
	}
	static void Funke_Image_SetTexture(uint64_t entityID, uint64_t assetId) {
		GET_COMPONENT(ImageComponent, entityID, );
		comp.TextureAssetId = UUID(assetId);
		comp.TextureHandle = (assetId != 0)
			? TextureManager::LoadTextureByUUID(assetId)
			: TextureHandle{};
	}
	static int Funke_Image_GetSpriteNameBuffer(uint64_t entityID, char* outBuffer, int capacity) {
		GET_COMPONENT(ImageComponent, entityID, CopyCStringToBuffer("", outBuffer, capacity));
		return ScriptInterop::CopyStringToBuffer(comp.SpriteName, outBuffer, capacity);
	}
	static void Funke_Image_SetSpriteName(uint64_t entityID, const char* name) {
		GET_COMPONENT(ImageComponent, entityID, );
		comp.SpriteName = name ? name : "";
	}
	static int Funke_Image_GetSortingOrder(uint64_t entityID) {
		GET_COMPONENT(ImageComponent, entityID, 0);
		return comp.SortingOrder;
	}
	static void Funke_Image_SetSortingOrder(uint64_t entityID, int order) {
		GET_COMPONENT(ImageComponent, entityID, );
		comp.SortingOrder = static_cast<int16_t>(order);
	}
	static int Funke_Image_GetSortingLayer(uint64_t entityID) {
		GET_COMPONENT(ImageComponent, entityID, 0);
		return comp.SortingLayer;
	}
	static void Funke_Image_SetSortingLayer(uint64_t entityID, int layer) {
		GET_COMPONENT(ImageComponent, entityID, );
		comp.SortingLayer = static_cast<uint8_t>(layer);
	}
	static uint64_t Funke_Image_GetMaterial(uint64_t entityID) {
		GET_COMPONENT(ImageComponent, entityID, 0);
		return comp.Material;
	}
	static void Funke_Image_SetMaterial(uint64_t entityID, uint64_t materialGuid) {
		GET_COMPONENT(ImageComponent, entityID, );
		comp.Material = materialGuid;
	}
	static void Funke_Image_GetSlicing(uint64_t entityID, float* values, int count) {
		GET_COMPONENT(ImageComponent, entityID, );
		const float packed[6] = { static_cast<float>(comp.Type), comp.BorderLeft, comp.BorderBottom, comp.BorderRight, comp.BorderTop, comp.BorderScale };
		for (int i = 0; i < count && i < 6; ++i) values[i] = packed[i];
	}
	static void Funke_Image_SetSlicing(uint64_t entityID, const float* values, int count) {
		GET_COMPONENT(ImageComponent, entityID, );
		if (count < 6) return;
		comp.Type = static_cast<ImageType>(std::clamp(static_cast<int>(std::lround(values[0])), 0, static_cast<int>(ImageType::Tiled)));
		comp.BorderLeft = std::max(values[1], 0.0f);
		comp.BorderBottom = std::max(values[2], 0.0f);
		comp.BorderRight = std::max(values[3], 0.0f);
		comp.BorderTop = std::max(values[4], 0.0f);
		comp.BorderScale = std::max(values[5], 0.0f);
	}

	void ScriptBindingDetail::PopulatePresentationBindings(NativeBindings& b) {
		b.TextRenderer_GetTextBuffer = FNK_GUARDED_BINDING(Funke_TextRenderer_GetTextBuffer);
		b.TextRenderer_SetText = FNK_GUARDED_BINDING(Funke_TextRenderer_SetText);
		b.TextRenderer_GetFont = FNK_GUARDED_BINDING(Funke_TextRenderer_GetFont);
		b.TextRenderer_SetFont = FNK_GUARDED_BINDING(Funke_TextRenderer_SetFont);
		b.TextRenderer_GetFontSize = FNK_GUARDED_BINDING(Funke_TextRenderer_GetFontSize);
		b.TextRenderer_SetFontSize = FNK_GUARDED_BINDING(Funke_TextRenderer_SetFontSize);
		b.TextRenderer_GetColor = FNK_GUARDED_BINDING(Funke_TextRenderer_GetColor);
		b.TextRenderer_SetColor = FNK_GUARDED_BINDING(Funke_TextRenderer_SetColor);
		b.TextRenderer_GetLetterSpacing = FNK_GUARDED_BINDING(Funke_TextRenderer_GetLetterSpacing);
		b.TextRenderer_SetLetterSpacing = FNK_GUARDED_BINDING(Funke_TextRenderer_SetLetterSpacing);
		b.TextRenderer_GetLineSpacing = FNK_GUARDED_BINDING(Funke_TextRenderer_GetLineSpacing);
		b.TextRenderer_SetLineSpacing = FNK_GUARDED_BINDING(Funke_TextRenderer_SetLineSpacing);
		b.TextRenderer_GetBold = FNK_GUARDED_BINDING(Funke_TextRenderer_GetBold);
		b.TextRenderer_SetBold = FNK_GUARDED_BINDING(Funke_TextRenderer_SetBold);
		b.TextRenderer_GetItalic = FNK_GUARDED_BINDING(Funke_TextRenderer_GetItalic);
		b.TextRenderer_SetItalic = FNK_GUARDED_BINDING(Funke_TextRenderer_SetItalic);
		b.TextRenderer_GetRichText = FNK_GUARDED_BINDING(Funke_TextRenderer_GetRichText);
		b.TextRenderer_SetRichText = FNK_GUARDED_BINDING(Funke_TextRenderer_SetRichText);
		b.TextRenderer_GetEffects = FNK_GUARDED_BINDING(Funke_TextRenderer_GetEffects);
		b.TextRenderer_SetEffects = FNK_GUARDED_BINDING(Funke_TextRenderer_SetEffects);
		b.TextRenderer_GetHAlign = FNK_GUARDED_BINDING(Funke_TextRenderer_GetHAlign);
		b.TextRenderer_SetHAlign = FNK_GUARDED_BINDING(Funke_TextRenderer_SetHAlign);
		b.TextRenderer_GetVAlign = FNK_GUARDED_BINDING(Funke_TextRenderer_GetVAlign);
		b.TextRenderer_SetVAlign = FNK_GUARDED_BINDING(Funke_TextRenderer_SetVAlign);
		b.TextRenderer_GetWrapMode = FNK_GUARDED_BINDING(Funke_TextRenderer_GetWrapMode);
		b.TextRenderer_SetWrapMode = FNK_GUARDED_BINDING(Funke_TextRenderer_SetWrapMode);
		// WrapWidth get/set slots removed; the C# struct doesn't carry
		// them anymore.
		b.TextRenderer_GetSortingOrder = FNK_GUARDED_BINDING(Funke_TextRenderer_GetSortingOrder);
		b.TextRenderer_SetSortingOrder = FNK_GUARDED_BINDING(Funke_TextRenderer_SetSortingOrder);
		b.TextRenderer_GetSortingLayer = FNK_GUARDED_BINDING(Funke_TextRenderer_GetSortingLayer);
		b.TextRenderer_SetSortingLayer = FNK_GUARDED_BINDING(Funke_TextRenderer_SetSortingLayer);

		b.UI_GetHoveredEntity = FNK_GUARDED_BINDING(Funke_UI_GetHoveredEntity);
		b.RectTransform_GetScreenPosition = FNK_GUARDED_BINDING(Funke_RectTransform_GetScreenPosition);
		b.RectTransform_SetScreenPosition = FNK_GUARDED_BINDING(Funke_RectTransform_SetScreenPosition);

		// ── UI ──────────────────────────────────────────────────────
		b.RectTransform_GetAnchorMin        = FNK_GUARDED_BINDING(Funke_RectTransform_GetAnchorMin);
		b.RectTransform_SetAnchorMin        = FNK_GUARDED_BINDING(Funke_RectTransform_SetAnchorMin);
		b.RectTransform_GetAnchorMax        = FNK_GUARDED_BINDING(Funke_RectTransform_GetAnchorMax);
		b.RectTransform_SetAnchorMax        = FNK_GUARDED_BINDING(Funke_RectTransform_SetAnchorMax);
		b.RectTransform_GetPivot            = FNK_GUARDED_BINDING(Funke_RectTransform_GetPivot);
		b.RectTransform_SetPivot            = FNK_GUARDED_BINDING(Funke_RectTransform_SetPivot);
		b.RectTransform_GetAnchoredPosition = FNK_GUARDED_BINDING(Funke_RectTransform_GetAnchoredPosition);
		b.RectTransform_SetAnchoredPosition = FNK_GUARDED_BINDING(Funke_RectTransform_SetAnchoredPosition);
		b.RectTransform_GetSizeDelta        = FNK_GUARDED_BINDING(Funke_RectTransform_GetSizeDelta);
		b.RectTransform_SetSizeDelta        = FNK_GUARDED_BINDING(Funke_RectTransform_SetSizeDelta);
		b.RectTransform_GetRotation         = FNK_GUARDED_BINDING(Funke_RectTransform_GetRotation);
		b.RectTransform_SetRotation         = FNK_GUARDED_BINDING(Funke_RectTransform_SetRotation);
		b.RectTransform_GetScale            = FNK_GUARDED_BINDING(Funke_RectTransform_GetScale);
		b.RectTransform_SetScale            = FNK_GUARDED_BINDING(Funke_RectTransform_SetScale);
		b.RectTransform_GetLocalRotation    = FNK_GUARDED_BINDING(Funke_RectTransform_GetLocalRotation);
		b.RectTransform_SetLocalRotation    = FNK_GUARDED_BINDING(Funke_RectTransform_SetLocalRotation);
		b.RectTransform_GetLocalScale       = FNK_GUARDED_BINDING(Funke_RectTransform_GetLocalScale);
		b.RectTransform_SetLocalScale       = FNK_GUARDED_BINDING(Funke_RectTransform_SetLocalScale);
		b.RectTransform_GetResolvedSize     = FNK_GUARDED_BINDING(Funke_RectTransform_GetResolvedSize);

		b.Image_GetColor        = FNK_GUARDED_BINDING(Funke_Image_GetColor);
		b.Image_SetColor        = FNK_GUARDED_BINDING(Funke_Image_SetColor);
		b.Image_GetTexture      = FNK_GUARDED_BINDING(Funke_Image_GetTexture);
		b.Image_SetTexture      = FNK_GUARDED_BINDING(Funke_Image_SetTexture);
		b.Image_GetSpriteNameBuffer = FNK_GUARDED_BINDING(Funke_Image_GetSpriteNameBuffer);
		b.Image_SetSpriteName       = FNK_GUARDED_BINDING(Funke_Image_SetSpriteName);
		b.Image_GetSortingOrder = FNK_GUARDED_BINDING(Funke_Image_GetSortingOrder);
		b.Image_SetSortingOrder = FNK_GUARDED_BINDING(Funke_Image_SetSortingOrder);
		b.Image_GetSortingLayer = FNK_GUARDED_BINDING(Funke_Image_GetSortingLayer);
		b.Image_SetSortingLayer = FNK_GUARDED_BINDING(Funke_Image_SetSortingLayer);
		b.Image_GetSlicing      = FNK_GUARDED_BINDING(Funke_Image_GetSlicing);
		b.Image_SetSlicing      = FNK_GUARDED_BINDING(Funke_Image_SetSlicing);
		b.Image_GetMaterial     = FNK_GUARDED_BINDING(Funke_Image_GetMaterial);
		b.Image_SetMaterial     = FNK_GUARDED_BINDING(Funke_Image_SetMaterial);
	}
} // namespace Funke
