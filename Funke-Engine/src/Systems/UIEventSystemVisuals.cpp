#include "pch.hpp"
#include "Systems/UIEventSystemInternal.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Collections/Viewport.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/ButtonComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/MaskComponent.hpp"
#include "Components/UI/ScrollRectComponent.hpp"
#include "Components/UI/ToggleComponent.hpp"
#include "Core/Application.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/CircularSliderGeometry.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include <algorithm>
#include <cmath>
#include <utility>

namespace Funke {
	using namespace UIEventDetail;

	using namespace InputFieldEditing;

	namespace UIEventDetail {
		// Alpha zero leaves focus styling to the existing hover tint.
		Color ResolveStateTint(const Color& normal, const Color& hovered,
			const Color& pressed, const Color& disabled,
			const Color& focused,
			const InteractableComponent& interact)
		{
			if (!interact.Interactable) return disabled;
			if (interact.IsPressed)     return pressed;
			if (interact.Focusable && interact.IsFocused) {
				return focused.a > 0.0f ? focused : hovered;
			}
			if (interact.IsHovered)     return hovered;
			return normal;
		}

		Color ResolveButtonTint(const ButtonComponent& btn,
			const InteractableComponent& interact)
		{
			return ResolveStateTint(btn.NormalColor, btn.HoveredColor,
				btn.PressedColor, btn.DisabledColor, btn.FocusedColor, interact);
		}

		// Unset focus sprites inherit hover; other unset states fall back to normal.
		UUID ResolveStateSprite(UUID normal, UUID hovered, UUID pressed,
			UUID disabled, UUID focused,
			const InteractableComponent& interact)
		{
			UUID candidate{ 0 };
			if (!interact.Interactable)                                  candidate = disabled;
			else if (interact.IsPressed)                                 candidate = pressed;
			else if (interact.Focusable && interact.IsFocused)           candidate = static_cast<uint64_t>(focused) != 0 ? focused : hovered;
			else if (interact.IsHovered)                                 candidate = hovered;
			else                                                         candidate = normal;
			if (static_cast<uint64_t>(candidate) == 0) candidate = normal;
			return candidate;
		}

		void ApplySpriteIfChanged(ImageComponent& image, UUID desired) {
			if (static_cast<uint64_t>(desired) == 0) {
				// State slot empty and no NormalSprite fallback: revert to the default
				// square so an unset state visibly clears instead of keeping whatever
				// sprite the previous state left on the image.
				const TextureHandle square = TextureManager::GetDefaultTexture(DefaultTexture::Square);
				if (static_cast<uint64_t>(image.TextureAssetId) == 0 && image.TextureHandle == square) return;
				image.TextureAssetId = UUID{ 0 };
				image.TextureHandle = square;
				return;
			}
			if (image.TextureAssetId == desired) return;
			image.TextureAssetId = desired;
			image.TextureHandle = TextureManager::LoadTextureByUUID(
				static_cast<uint64_t>(desired));
		}

		void ApplyWidgetVisualState(ImageComponent& image,
			const InteractableComponent& interact,
			UITransitionMode mode,
			const Color& normalC, const Color& hoveredC, const Color& pressedC,
			const Color& disabledC, const Color& focusedC,
			UUID normalS, UUID hoveredS, UUID pressedS,
			UUID disabledS, UUID focusedS)
		{
			switch (mode) {
			case UITransitionMode::ColorSwap:
				image.Color = ResolveStateTint(normalC, hoveredC, pressedC,
					disabledC, focusedC, interact);
				return;
			case UITransitionMode::SpriteSwap: {
				const UUID id = ResolveStateSprite(normalS, hoveredS, pressedS,
					disabledS, focusedS, interact);
				ApplySpriteIfChanged(image, id);
				return;
			}
			case UITransitionMode::None:
				return;
			}
		}

		// Prefers Image; falls back to TextRenderer. SpriteSwap is a no-op on text targets.
		void ApplyWidgetVisualToEntity(entt::registry& registry, EntityHandle target,
			const InteractableComponent& interact,
			UITransitionMode mode,
			const Color& normalC, const Color& hoveredC, const Color& pressedC,
			const Color& disabledC, const Color& focusedC,
			UUID normalS, UUID hoveredS, UUID pressedS,
			UUID disabledS, UUID focusedS)
		{
			if (target == entt::null || !registry.valid(target)) return;
			if (auto* img = registry.try_get<ImageComponent>(target)) {
				ApplyWidgetVisualState(*img, interact, mode,
					normalC, hoveredC, pressedC, disabledC, focusedC,
					normalS, hoveredS, pressedS, disabledS, focusedS);
				return;
			}
			if (auto* txt = registry.try_get<TextRendererComponent>(target)) {
				if (mode == UITransitionMode::ColorSwap) {
					txt->Color = ResolveStateTint(normalC, hoveredC, pressedC,
						disabledC, focusedC, interact);
				}
				// SpriteSwap and None are no-ops for text targets.
			}
		}

		void SetEntityEnabled(Scene& scene, EntityHandle entity, bool enabled) {
			if (!scene.IsValid(entity)) return;
			scene.GetEntity(entity).SetEnabled(enabled);
		}

		template <typename Pred>
		EntityHandle FindFirstChildWith(entt::registry& registry,
			EntityHandle parent, Pred&& predicate, EntityHandle skip = entt::null)
		{
			if (!registry.valid(parent)) return entt::null;
			auto* hierarchy = registry.try_get<HierarchyComponent>(parent);
			if (!hierarchy) return entt::null;
			for (EntityHandle child : hierarchy->Children) {
				if (!registry.valid(child)) continue;
				if (child == skip) continue;
				if (predicate(child)) return child;
			}
			return entt::null;
		}

		// Name-first variant: presets tag children with stable names so reload resolves the right entity among same-shape siblings.
		template <typename Pred, typename... SkipEntities>
		EntityHandle FindFirstChildByNameOrPredicate(entt::registry& registry,
			EntityHandle parent, std::string_view preferredName,
			Pred&& predicate, SkipEntities... skipEntities)
		{
			if (!registry.valid(parent)) return entt::null;
			auto* hierarchy = registry.try_get<HierarchyComponent>(parent);
			if (!hierarchy) return entt::null;

			auto isSkipped = [&]([[maybe_unused]] EntityHandle child) {
				// [[maybe_unused]]: empty skip pack collapses to false, MSVC warns child unused without it.
				return ((child == skipEntities) || ...);
			};

			// First pass: name match wins.
			for (EntityHandle child : hierarchy->Children) {
				if (!registry.valid(child)) continue;
				if (isSkipped(child)) continue;
				if (auto* name = registry.try_get<NameComponent>(child)) {
					if (name->Name == preferredName && predicate(child)) {
						return child;
					}
				}
			}
			// Second pass: shape match (any child satisfying the predicate).
			for (EntityHandle child : hierarchy->Children) {
				if (!registry.valid(child)) continue;
				if (isSkipped(child)) continue;
				if (predicate(child)) return child;
			}
			return entt::null;
		}

		bool IsSliderHorizontal(SliderDirection dir) {
			return dir == SliderDirection::LeftToRight
				|| dir == SliderDirection::RightToLeft;
		}

		// True when the slider's Value=MinValue lives on the visual
		// end of the axis (Right or Top). Used to flip the handle/fill
		// geometry while keeping the value contract the same.
		bool IsSliderReversed(SliderDirection dir) {
			return dir == SliderDirection::RightToLeft
				|| dir == SliderDirection::TopToBottom;
		}

		void ApplySliderVisuals(entt::registry& registry,
			SliderComponent& slider, const RectTransform2DComponent& rect)
		{
			slider.Value = std::clamp(slider.Value,
				std::min(slider.MinValue, slider.MaxValue),
				std::max(slider.MinValue, slider.MaxValue));

			const float range = slider.MaxValue - slider.MinValue;
			const float t = (range != 0.0f) ? (slider.Value - slider.MinValue) / range : 0.0f;
			// Track size is the slider's own authored SizeDelta — not its
			// resolved size — so the fill / handle layout stays stable
			// even before the first layout pass writes ResolvedMin/Max.
			const float trackWidth  = rect.SizeDelta.x;
			const float trackHeight = rect.SizeDelta.y;

			const bool horizontal = IsSliderHorizontal(slider.Direction);
			const bool reversed   = IsSliderReversed(slider.Direction);

			// Visual t flips for reversed directions so Value=Min still
			// lands at the visual start of the chosen direction.
			const float visualT = reversed ? (1.0f - t) : t;

			if (slider.HandleEntity != entt::null
				&& registry.valid(slider.HandleEntity)
				&& registry.all_of<RectTransform2DComponent>(slider.HandleEntity))
			{
				auto& handleRect = registry.get<RectTransform2DComponent>(slider.HandleEntity);
				if (horizontal) {
					// Handle's centre tracks the track's centred axis from
					// left edge (visualT=0) to right edge (visualT=1).
					handleRect.AnchoredPosition.x = -trackWidth * 0.5f + trackWidth * visualT;
				}
				else {
					handleRect.AnchoredPosition.y = -trackHeight * 0.5f + trackHeight * visualT;
				}
			}

			if (slider.FillEntity != entt::null
				&& registry.valid(slider.FillEntity)
				&& registry.all_of<RectTransform2DComponent>(slider.FillEntity))
			{
				auto& fillRect = registry.get<RectTransform2DComponent>(slider.FillEntity);
				// Anchor + Pivot are set each frame — slider system owns fill geometry regardless of authored values.
				switch (slider.Direction) {
				case SliderDirection::LeftToRight:
					fillRect.AnchorMin = Vec2{ 0.0f, 0.5f };
					fillRect.AnchorMax = Vec2{ 0.0f, 0.5f };
					fillRect.Pivot = Vec2{ 0.0f, 0.5f };
					fillRect.AnchoredPosition = Vec2{ 0.0f, 0.0f };
					fillRect.SizeDelta = Vec2{ trackWidth * t, trackHeight };
					break;
				case SliderDirection::RightToLeft:
					fillRect.AnchorMin = Vec2{ 1.0f, 0.5f };
					fillRect.AnchorMax = Vec2{ 1.0f, 0.5f };
					fillRect.Pivot = Vec2{ 1.0f, 0.5f };
					fillRect.AnchoredPosition = Vec2{ 0.0f, 0.0f };
					fillRect.SizeDelta = Vec2{ trackWidth * t, trackHeight };
					break;
				case SliderDirection::BottomToTop:
					fillRect.AnchorMin = Vec2{ 0.5f, 0.0f };
					fillRect.AnchorMax = Vec2{ 0.5f, 0.0f };
					fillRect.Pivot = Vec2{ 0.5f, 0.0f };
					fillRect.AnchoredPosition = Vec2{ 0.0f, 0.0f };
					fillRect.SizeDelta = Vec2{ trackWidth, trackHeight * t };
					break;
				case SliderDirection::TopToBottom:
					fillRect.AnchorMin = Vec2{ 0.5f, 1.0f };
					fillRect.AnchorMax = Vec2{ 0.5f, 1.0f };
					fillRect.Pivot = Vec2{ 0.5f, 1.0f };
					fillRect.AnchoredPosition = Vec2{ 0.0f, 0.0f };
					fillRect.SizeDelta = Vec2{ trackWidth, trackHeight * t };
					break;
				}
			}

			// Optional percent label (Progress Bar preset): writes "{N}%" only when changed.
			if (slider.LabelEntity != entt::null
				&& registry.valid(slider.LabelEntity)
				&& registry.all_of<TextRendererComponent>(slider.LabelEntity))
			{
				auto& tc = registry.get<TextRendererComponent>(slider.LabelEntity);
				const int percent = static_cast<int>(std::round(t * 100.0f));
				std::string next = std::to_string(percent) + "%";
				if (tc.Text != next) {
					tc.Text = std::move(next);
				}
			}
		}

		void ApplyCircularSliderVisuals(entt::registry& registry,
			CircularSliderComponent& slider, const RectTransform2DComponent& rect)
		{
			slider.Value = std::clamp(slider.Value,
				std::min(slider.MinValue, slider.MaxValue), std::max(slider.MinValue, slider.MaxValue));
			if (!registry.valid(slider.HandleEntity)) return;
			auto* handleRect = registry.try_get<RectTransform2DComponent>(slider.HandleEntity);
			if (!handleRect) return;
			const auto shape = CircularSliderGeometry::Resolve(slider, rect);
			const float angle = shape.StartRadians - rect.Rotation + shape.SweepRadians * shape.NormalizedValue;
			const Vec2 scale = rect.ResolvedValid ? rect.Scale : rect.LocalScale;
			handleRect->AnchorMin = handleRect->AnchorMax = handleRect->Pivot = Vec2{ 0.5f, 0.5f };
			// Layout reapplies the parent's scale; divide per axis to keep the thumb on the circular track.
			handleRect->AnchoredPosition = {
				scale.x != 0.0f ? std::cos(angle) * shape.Radius / scale.x : 0.0f,
				scale.y != 0.0f ? std::sin(angle) * shape.Radius / scale.y : 0.0f
			};
		}

		void ResolveCircularSliderHandles(entt::registry& registry) {
			for (auto&& [entity, slider] : registry.view<CircularSliderComponent>().each()) {
				if (!registry.valid(slider.HandleEntity)) {
					slider.HandleEntity = FindFirstChildByNameOrPredicate(registry, entity, "Handle",
						[&registry](EntityHandle child) { return registry.all_of<RectTransform2DComponent, ImageComponent>(child); });
				}
			}
		}

		void ResolveSliderChildrenForPreview(entt::registry& registry)
		{
			const auto childHasImage = [&registry](EntityHandle e) {
				return registry.all_of<RectTransform2DComponent, ImageComponent>(e);
			};
			auto sliderResolveView = registry.view<SliderComponent>();
			for (auto&& [entity, slider] : sliderResolveView.each()) {
				if (slider.FillEntity == entt::null || !registry.valid(slider.FillEntity)) {
					slider.FillEntity = FindFirstChildByNameOrPredicate(
						registry, entity, "Fill", childHasImage, slider.HandleEntity);
				}
				if (slider.HandleEntity == entt::null || !registry.valid(slider.HandleEntity)) {
					slider.HandleEntity = FindFirstChildByNameOrPredicate(
						registry, entity, "Handle", childHasImage, slider.FillEntity);
				}
			}
		}

		void ApplyDropdownVisuals(entt::registry& registry, const DropdownComponent& dd)
		{
			if (dd.LabelEntity == entt::null
				|| !registry.valid(dd.LabelEntity)
				|| !registry.all_of<TextRendererComponent>(dd.LabelEntity))
			{
				return;
			}
			auto& tc = registry.get<TextRendererComponent>(dd.LabelEntity);
			if (!dd.Options.empty()) {
				const int idx = std::clamp(dd.SelectedIndex, 0,
					static_cast<int>(dd.Options.size()) - 1);
				tc.Text = dd.Options[idx];
			}
			else {
				tc.Text.clear();
			}
		}

		// True when the scrollbar's value axis runs along X. Vertical
		// scrollbars (BottomToTop / TopToBottom) walk along Y.
		bool IsScrollbarHorizontal(ScrollbarDirection dir) {
			return dir == ScrollbarDirection::LeftToRight
				|| dir == ScrollbarDirection::RightToLeft;
		}

		// True when the scrollbar's Value=0 lives on the visual end of
		// the axis (Right or Top). Used to flip the geometry math while
		// keeping the value contract the same.
		bool IsScrollbarReversed(ScrollbarDirection dir) {
			return dir == ScrollbarDirection::RightToLeft
				|| dir == ScrollbarDirection::TopToBottom;
		}

		namespace {
			// Content starts at the left and the top, so Value counts backwards on bars that start at the right or the bottom.
			bool CountsBackwards(ScrollbarDirection dir) {
				return dir == ScrollbarDirection::RightToLeft || dir == ScrollbarDirection::BottomToTop;
			}
		}

		float ScrollbarContentOffset(const ScrollbarComponent& sb) {
			const float value = std::clamp(sb.Value, 0.0f, 1.0f);
			return CountsBackwards(sb.Direction) ? 1.0f - value : value;
		}

		void SetScrollbarContentOffset(ScrollbarComponent& sb, float offset) {
			sb.Value = CountsBackwards(sb.Direction) ? 1.0f - offset : offset;
		}

		bool ScrollbarDrivesContent(const ScrollbarComponent& sb, float contentOffset) {
			return sb.IsDragging || (sb.ValueChangedThisFrame && std::abs(ScrollbarContentOffset(sb) - contentOffset) > 0.0005f);
		}

		// Round Value to the nearest of (NumberOfSteps - 1) equal divisions.
		// Pass-through when NumberOfSteps <= 1.
		float SnapScrollbarValue(float value, int numberOfSteps) {
			if (numberOfSteps <= 1) return std::clamp(value, 0.0f, 1.0f);
			const int divisions = numberOfSteps - 1;
			const float snapped = std::round(value * static_cast<float>(divisions)) / static_cast<float>(divisions);
			return std::clamp(snapped, 0.0f, 1.0f);
		}

		// Auto-swaps the track's SizeDelta when Direction and rect orientation disagree; handle is point-anchored via SizeDelta.
		void ApplyScrollbarVisuals(entt::registry& registry,
			ScrollbarComponent& sb, RectTransform2DComponent& rect)
		{
			sb.Value = std::clamp(sb.Value, 0.0f, 1.0f);
			sb.Size  = std::clamp(sb.Size, 0.0f, 1.0f);

			const bool horizontal = IsScrollbarHorizontal(sb.Direction);
			const bool reversed   = IsScrollbarReversed(sb.Direction);

			if (horizontal && rect.SizeDelta.y > rect.SizeDelta.x) {
				std::swap(rect.SizeDelta.x, rect.SizeDelta.y);
			}
			else if (!horizontal && rect.SizeDelta.x > rect.SizeDelta.y) {
				std::swap(rect.SizeDelta.x, rect.SizeDelta.y);
			}

			if (sb.HandleEntity == entt::null
				|| !registry.valid(sb.HandleEntity)
				|| !registry.all_of<RectTransform2DComponent>(sb.HandleEntity))
			{
				return;
			}
			auto& handle = registry.get<RectTransform2DComponent>(sb.HandleEntity);

			// Track dimensions in the scrollbar's own authored frame
			// (LocalScale=1 typical case). Using SizeDelta directly keeps
			// the layout stable even before the first ResolveRect tick.
			const float trackWidth  = rect.SizeDelta.x;
			const float trackHeight = rect.SizeDelta.y;

			const float visualValue = reversed ? (1.0f - sb.Value) : sb.Value;
			const float spanStart = visualValue * (1.0f - sb.Size);

			if (horizontal) {
				handle.AnchorMin = Vec2{ 0.0f, 0.5f };
				handle.AnchorMax = Vec2{ 0.0f, 0.5f };
				handle.Pivot = Vec2{ 0.0f, 0.5f };
				handle.AnchoredPosition = Vec2{ trackWidth * spanStart, 0.0f };
				handle.SizeDelta = Vec2{ trackWidth * sb.Size, trackHeight };
			}
			else {
				handle.AnchorMin = Vec2{ 0.5f, 0.0f };
				handle.AnchorMax = Vec2{ 0.5f, 0.0f };
				handle.Pivot = Vec2{ 0.5f, 0.0f };
				handle.AnchoredPosition = Vec2{ 0.0f, trackHeight * spanStart };
				handle.SizeDelta = Vec2{ trackWidth, trackHeight * sb.Size };
			}
		}
	}

	void UIEventDetail::ResolveWidgetReferences(entt::registry& registry) {
		FUNKE_PROFILE_SCOPE("UIEvent.RefResolve");
		// ── 0. Auto-resolve cross-entity references each frame ──────
		// Refs aren't serialized; re-resolved by child-shape each frame — survives scene reload and copy-entity editor flows.

		const auto childHasImage = [&registry](EntityHandle e) {
			return registry.all_of<RectTransform2DComponent, ImageComponent>(e);
		};
		const auto childHasText = [&registry](EntityHandle e) {
			return registry.all_of<RectTransform2DComponent, TextRendererComponent>(e);
		};

		auto sliderResolveView = registry.view<SliderComponent>();
		for (auto&& [entity, slider] : sliderResolveView.each()) {
			if (slider.FillEntity == entt::null || !registry.valid(slider.FillEntity)) {
				slider.FillEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Fill", childHasImage, slider.HandleEntity);
			}
			if (slider.HandleEntity == entt::null || !registry.valid(slider.HandleEntity)) {
				slider.HandleEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Handle", childHasImage, slider.FillEntity);
			}
			if (slider.BackgroundEntity == entt::null || !registry.valid(slider.BackgroundEntity)) {
				// Skip the fill / handle children when probing — same
				// guard the other two slots use so we don't accidentally
				// triple-claim a single image child.
				slider.BackgroundEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Background", childHasImage,
					slider.FillEntity, slider.HandleEntity);
			}
		}

		ResolveCircularSliderHandles(registry);

		// Scrollbars: HandleEntity (image, named "Handle" by default —
		// resolves the same way the slider's Handle does).
		auto scrollbarResolveView = registry.view<ScrollbarComponent>();
		for (auto&& [entity, sb] : scrollbarResolveView.each()) {
			if (sb.HandleEntity == entt::null || !registry.valid(sb.HandleEntity)) {
				sb.HandleEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Handle", childHasImage);
			}
		}

		// Scroll Rects: Content and Viewport by structure, optional scrollbars by name.
		auto scrollRectResolveView = registry.view<ScrollRectComponent>();
		for (auto&& [entity, sr] : scrollRectResolveView.each()) {
			UIEventSystem::ResolveScrollRectReferences(registry, entity, sr);
			if (sr.HorizontalScrollbar == entt::null || !registry.valid(sr.HorizontalScrollbar)) {
				sr.HorizontalScrollbar = FindFirstChildByNameOrPredicate(
					registry, entity, "Scrollbar Horizontal",
					[&](EntityHandle e) { return registry.all_of<ScrollbarComponent>(e); });
			}
			if (sr.VerticalScrollbar == entt::null || !registry.valid(sr.VerticalScrollbar)) {
				sr.VerticalScrollbar = FindFirstChildByNameOrPredicate(
					registry, entity, "Scrollbar Vertical",
					[&](EntityHandle e) { return registry.all_of<ScrollbarComponent>(e); });
			}
		}

		// Toggles: CheckmarkEntity (image, named "Checkmark" by default).
		auto toggleResolveView = registry.view<ToggleComponent>();
		for (auto&& [entity, toggle] : toggleResolveView.each()) {
			if (toggle.CheckmarkEntity == entt::null || !registry.valid(toggle.CheckmarkEntity)) {
				toggle.CheckmarkEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Checkmark", childHasImage);
			}
		}

		// Input fields: TextEntity (text renderer, named "Text" by default).
		auto inputResolveView = registry.view<InputFieldComponent>();
		for (auto&& [entity, field] : inputResolveView.each()) {
			if (field.TextEntity == entt::null || !registry.valid(field.TextEntity)) {
				field.TextEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Text", childHasText);
			}
		}

		// Dropdowns: LabelEntity (text renderer, named "Label" by default).
		auto dropdownResolveView = registry.view<DropdownComponent>();
		for (auto&& [entity, dropdown] : dropdownResolveView.each()) {
			if (dropdown.LabelEntity == entt::null || !registry.valid(dropdown.LabelEntity)) {
				dropdown.LabelEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Label", childHasText);
			}
		}
	}

	void UIEventDetail::UpdateWidgetVisuals(entt::registry& registry) {
		FUNKE_PROFILE_SCOPE("UIEvent.Visuals");
		// ── 5. Widget visual state (color swap OR sprite swap) ──────
		// Interactable is resolved from button entity first, then TargetGraphic — a button wrapping an Image+Interactable child would stay locked at NormalColor without the fallthrough.
		auto buttonView = registry.view<ButtonComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, btn] : buttonView.each()) {
			const EntityHandle target = (btn.TargetGraphic != entt::null && registry.valid(btn.TargetGraphic))
				? btn.TargetGraphic : entity;
			InteractableComponent* interact = registry.try_get<InteractableComponent>(entity);
			if (!interact && target != entity && registry.valid(target)) {
				interact = registry.try_get<InteractableComponent>(target);
			}
			if (!interact) continue;
			ApplyWidgetVisualToEntity(registry, target, *interact, btn.TransitionMode,
				btn.NormalColor, btn.HoveredColor, btn.PressedColor, btn.DisabledColor, btn.FocusedColor,
				btn.NormalSprite, btn.HoveredSprite, btn.PressedSprite, btn.DisabledSprite, btn.FocusedSprite);
		}
		auto toggleTintView = registry.view<InteractableComponent, ToggleComponent, ImageComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, interact, toggle, image] : toggleTintView.each()) {
			ApplyWidgetVisualState(image, interact, toggle.TransitionMode,
				toggle.NormalColor, toggle.HoveredColor, toggle.PressedColor, toggle.DisabledColor, toggle.FocusedColor,
				toggle.NormalSprite, toggle.HoveredSprite, toggle.PressedSprite, toggle.DisabledSprite, toggle.FocusedSprite);
		}
		auto inputTintView = registry.view<InteractableComponent, InputFieldComponent, ImageComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, interact, field, image] : inputTintView.each()) {
			ApplyWidgetVisualState(image, interact, field.TransitionMode,
				field.NormalColor, field.HoveredColor, field.PressedColor, field.DisabledColor, field.FocusedColor,
				field.NormalSprite, field.HoveredSprite, field.PressedSprite, field.DisabledSprite, field.FocusedSprite);
		}
		auto dropdownTintView = registry.view<InteractableComponent, DropdownComponent, ImageComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, interact, dd, image] : dropdownTintView.each()) {
			ApplyWidgetVisualState(image, interact, dd.TransitionMode,
				dd.NormalColor, dd.HoveredColor, dd.PressedColor, dd.DisabledColor, dd.FocusedColor,
				dd.NormalSprite, dd.HoveredSprite, dd.PressedSprite, dd.DisabledSprite, dd.FocusedSprite);
		}

		// ── 5c. Slider handle tint ──────────────────────────────────
		auto sliderTintView = registry.view<SliderComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, slider] : sliderTintView.each()) {
			ImageComponent* targetImage = nullptr;
			InteractableComponent* targetInteract = nullptr;
			if (slider.HandleEntity != entt::null
				&& registry.valid(slider.HandleEntity))
			{
				targetImage = registry.try_get<ImageComponent>(slider.HandleEntity);
				targetInteract = registry.try_get<InteractableComponent>(slider.HandleEntity);
			}
			if (!targetImage || !targetInteract) {
				targetImage = registry.try_get<ImageComponent>(entity);
				targetInteract = registry.try_get<InteractableComponent>(entity);
			}
			if (targetImage && targetInteract) {
				if (auto* track = registry.try_get<InteractableComponent>(entity); track && track->IsFocused) {
					targetInteract = track;
				}
				ApplyWidgetVisualState(*targetImage, *targetInteract, slider.TransitionMode,
					slider.NormalColor, slider.HoveredColor, slider.PressedColor, slider.DisabledColor, slider.FocusedColor,
					slider.NormalSprite, slider.HoveredSprite, slider.PressedSprite, slider.DisabledSprite, slider.FocusedSprite);
			}
		}
	}

	void UIEventSystem::OnPreRender(Scene& scene) {
		// Skip in play mode: Update already ran; re-running would overwrite per-frame hover/caret state with edit-mode values.
		if (Application* app = Application::GetInstance(); app && app->GetIsPlaying()) {
			return;
		}

		if (!scene.IsUIDirty()) {
			return;
		}

		auto& registry = scene.GetRegistry();

		if (registry.view<SliderComponent>().size() == 0
			&& registry.view<CircularSliderComponent>().size() == 0
			&& registry.view<ToggleComponent>().size() == 0
			&& registry.view<DropdownComponent>().size() == 0
			&& registry.view<InputFieldComponent>().size() == 0
			&& registry.view<ScrollbarComponent>().size() == 0
			&& registry.view<ButtonComponent>().size() == 0)
		{
			scene.ClearUIDirty();
			return;
		}

		// Refs aren't serialized; Update normally re-resolves them, but in edit mode Update never ran.
		const auto childHasImage = [&registry](EntityHandle e) {
			return registry.all_of<RectTransform2DComponent, ImageComponent>(e);
		};
		const auto childHasText = [&registry](EntityHandle e) {
			return registry.all_of<RectTransform2DComponent, TextRendererComponent>(e);
		};

		ResolveSliderChildrenForPreview(registry);
		ResolveCircularSliderHandles(registry);
		for (auto&& [entity, toggle] : registry.view<ToggleComponent>().each()) {
			if (toggle.CheckmarkEntity == entt::null || !registry.valid(toggle.CheckmarkEntity)) {
				toggle.CheckmarkEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Checkmark", childHasImage);
			}
		}
		for (auto&& [entity, field] : registry.view<InputFieldComponent>().each()) {
			if (field.TextEntity == entt::null || !registry.valid(field.TextEntity)) {
				field.TextEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Text", childHasText);
			}
		}
		for (auto&& [entity, dd] : registry.view<DropdownComponent>().each()) {
			if (dd.LabelEntity == entt::null || !registry.valid(dd.LabelEntity)) {
				dd.LabelEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Label", childHasText);
			}
		}

		// ── Sliders: Fill stretch + Handle position from Value ────
		auto sliderView = registry.view<SliderComponent, RectTransform2DComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, slider, rect] : sliderView.each()) {
			ApplySliderVisuals(registry, slider, rect);
		}

		for (auto&& [entity, slider, rect] : registry.view<CircularSliderComponent, RectTransform2DComponent>(entt::exclude<DisabledTag>).each()) {
			ApplyCircularSliderVisuals(registry, slider, rect);
		}

		// ── Scrollbars: Handle position + size from Value / Size ──
		for (auto&& [entity, sb] : registry.view<ScrollbarComponent>().each()) {
			if (sb.HandleEntity == entt::null || !registry.valid(sb.HandleEntity)) {
				sb.HandleEntity = FindFirstChildByNameOrPredicate(
					registry, entity, "Handle", childHasImage);
			}
		}
		auto scrollbarView = registry.view<ScrollbarComponent, RectTransform2DComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, sb, rect] : scrollbarView.each()) {
			ApplyScrollbarVisuals(registry, sb, rect);
		}

		// ── Toggles: Checkmark visibility from IsOn ───────────────
		auto toggleView = registry.view<ToggleComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, toggle] : toggleView.each()) {
			if (toggle.CheckmarkEntity != entt::null && registry.valid(toggle.CheckmarkEntity)) {
				scene.GetEntity(toggle.CheckmarkEntity).SetEnabled(toggle.IsOn);
			}
		}

		// ── Dropdowns: Label text from SelectedIndex ──────────────
		auto dropdownView = registry.view<DropdownComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, dd] : dropdownView.each()) {
			ApplyDropdownVisuals(registry, dd);
		}

		// ── Input fields: TextEntity content from Text/Placeholder ─
		auto inputView = registry.view<InputFieldComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, field] : inputView.each()) {
			ApplyInputFieldVisuals(registry, field);
		}

		// ── Buttons: NormalColor preview tint ─────────────────────
		// TargetGraphic is respected so preview tints the correct child entity, not always the button wrapper itself.
		auto buttonView = registry.view<ButtonComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, btn] : buttonView.each()) {
			InteractableComponent* interact = registry.try_get<InteractableComponent>(entity);
			const EntityHandle target = (btn.TargetGraphic != entt::null && registry.valid(btn.TargetGraphic))
				? btn.TargetGraphic : entity;
			if (!interact && target != entity && registry.valid(target)) {
				interact = registry.try_get<InteractableComponent>(target);
			}
			const bool interactable = interact ? interact->Interactable : true;
			const Color tint = interactable ? btn.NormalColor : btn.DisabledColor;
			if (auto* targetImage = registry.try_get<ImageComponent>(target)) {
				targetImage->Color = tint;
			}
			else if (auto* targetText = registry.try_get<TextRendererComponent>(target)) {
				targetText->Color = tint;
			}
		}

		// ── Toggle / InputField / Dropdown: NormalColor preview ───
		auto togglePrevView = registry.view<ToggleComponent, ImageComponent, InteractableComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, toggle, image, interact] : togglePrevView.each()) {
			image.Color = interact.Interactable ? toggle.NormalColor : toggle.DisabledColor;
		}
		auto inputPrevView = registry.view<InputFieldComponent, ImageComponent, InteractableComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, field, image, interact] : inputPrevView.each()) {
			image.Color = interact.Interactable ? field.NormalColor : field.DisabledColor;
		}
		auto dropdownPrevView = registry.view<DropdownComponent, ImageComponent, InteractableComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, dd, image, interact] : dropdownPrevView.each()) {
			image.Color = interact.Interactable ? dd.NormalColor : dd.DisabledColor;
		}

		// ── Slider handle: NormalColor preview ────────────────────
		auto sliderPrevView = registry.view<SliderComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, slider] : sliderPrevView.each()) {
			ImageComponent* targetImage = nullptr;
			InteractableComponent* targetInteract = nullptr;
			if (slider.HandleEntity != entt::null
				&& registry.valid(slider.HandleEntity))
			{
				targetImage = registry.try_get<ImageComponent>(slider.HandleEntity);
				targetInteract = registry.try_get<InteractableComponent>(slider.HandleEntity);
			}
			if (!targetImage || !targetInteract) {
				targetImage = registry.try_get<ImageComponent>(entity);
				targetInteract = registry.try_get<InteractableComponent>(entity);
			}
			if (targetImage && targetInteract) {
				targetImage->Color = targetInteract->Interactable ? slider.NormalColor : slider.DisabledColor;
			}
		}

		// ── Circular slider handle: NormalColor preview ──────────
		auto circularPrevView = registry.view<CircularSliderComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, cs] : circularPrevView.each()) {
			if (cs.HandleEntity == entt::null
				|| !registry.valid(cs.HandleEntity)) continue;
			ImageComponent* targetImage = registry.try_get<ImageComponent>(cs.HandleEntity);
			if (!targetImage) continue;
			InteractableComponent* targetInteract = registry.try_get<InteractableComponent>(cs.HandleEntity);
			if (!targetInteract) targetInteract = registry.try_get<InteractableComponent>(entity);
			if (!targetInteract) continue;
			targetImage->Color = targetInteract->Interactable ? cs.NormalColor : cs.DisabledColor;
		}

		scene.ClearUIDirty();
	}

	void UIEventSystem::ResolveScrollRectReferences(const entt::registry& registry, EntityHandle scrollRect,
		ScrollRectComponent& sr)
	{
		const auto isRect = [&](EntityHandle e) {
			return e != entt::null && registry.valid(e) && registry.all_of<RectTransform2DComponent>(e);
		};
		const auto parentOf = [&](EntityHandle e) {
			const auto* h = registry.try_get<HierarchyComponent>(e);
			return h ? h->Parent : EntityHandle{ entt::null };
		};
		// Named child first, else the first child the predicate accepts.
		const auto findChild = [&](EntityHandle parent, std::string_view name, auto&& accept) {
			const auto* h = registry.try_get<HierarchyComponent>(parent);
			if (!h) return EntityHandle{ entt::null };
			for (EntityHandle child : h->Children) {
				const auto* n = registry.valid(child) ? registry.try_get<NameComponent>(child) : nullptr;
				if (n && n->Name == name && accept(child)) return child;
			}
			for (EntityHandle child : h->Children) {
				if (registry.valid(child) && accept(child)) return child;
			}
			return EntityHandle{ entt::null };
		};

		// Saved scenes can hold refs from the old first-child fallback (viewport == content); the scroll rect
		// never scrolls itself, and content equal to its viewport has nothing to scroll in.
		if (!isRect(sr.Content) || sr.Content == scrollRect) sr.Content = entt::null;
		if (!isRect(sr.Viewport) || sr.Viewport == scrollRect || sr.Viewport == sr.Content) sr.Viewport = entt::null;

		if (sr.Viewport == entt::null) {
			if (sr.Content != entt::null) {
				// The viewport is whatever holds the content directly under the scroll rect.
				EntityHandle holder = sr.Content;
				for (int hop = 0; hop < 64; ++hop) {
					const EntityHandle parent = parentOf(holder);
					if (parent == entt::null || !registry.valid(parent)) { holder = entt::null; break; }
					if (parent == scrollRect) break;
					holder = parent;
				}
				if (holder != sr.Content) sr.Viewport = holder;
			}
			else {
				sr.Viewport = findChild(scrollRect, "Viewport", [&](EntityHandle e) {
					const auto* n = registry.try_get<NameComponent>(e);
					return isRect(e) && ((n && n->Name == "Viewport") || registry.all_of<MaskComponent>(e))
						&& !registry.all_of<ScrollbarComponent>(e);
				});
			}
		}

		if (sr.Content == entt::null) {
			const EntityHandle holder = sr.Viewport != entt::null ? sr.Viewport : scrollRect;
			sr.Content = findChild(holder, "Content", [&](EntityHandle e) {
				return isRect(e) && e != sr.Viewport && !registry.all_of<ScrollbarComponent>(e);
			});
		}
	}
} // namespace Funke
