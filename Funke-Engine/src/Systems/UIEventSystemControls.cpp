#include "pch.hpp"
#include "Systems/UIEventSystemInternal.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/ScrollRectComponent.hpp"
#include "Components/UI/ToggleComponent.hpp"
#include "Core/Time.hpp"
#include "Gui/CircularSliderGeometry.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Funke {
	using namespace UIEventDetail;

	namespace {
		// Dead-zone prevents a tap from snapping the slider value when the click lands slightly off-centre on the handle.
		constexpr float k_SliderDragThresholdPx = 4.0f;

		constexpr float k_ScrollbarDragThresholdPx = 4.0f;
		// Larger than the slider dead-zone: a finger tap on a list row wobbles a few units and must still click.
		constexpr float k_ScrollRectPassthroughThresholdUi = 14.0f;
	}

	void UIEventSystem::UpdateControls(const WidgetFrame& frame) {
		Scene& scene = frame.Target;
		auto& registry = scene.GetRegistry();
		Input& input = frame.Events;
		const Vec2 screenUi = frame.Pointer.Ui;
		const bool mouseDownThisFrame = frame.MouseDown;
		const bool mouseHeld = frame.MouseHeld;
		auto& deferredUiDispatches = frame.Dispatches;

		auto sliderView = registry.view<SliderComponent, RectTransform2DComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, slider, rect] : sliderView.each()) {
			const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
			const bool hasPointer = mouseUi.x != std::numeric_limits<float>::lowest();
			slider.ValueChangedThisFrame = false;
			// Sync the diff baseline on first observation so a scene-load
			// deserialised Value doesn't fire a spurious event against the
			// default-init LastObservedValue.
			if (!slider.ValueObserved) {
				slider.LastObservedValue = slider.Value;
				slider.ValueObserved = true;
			}

			// Both the handle and the track take presses: the handle drags relative to where it was
			// grabbed, the bare track jumps the value to the pointer first.
			InteractableComponent* handleInteract = nullptr;
			if (slider.HandleEntity != entt::null
				&& registry.valid(slider.HandleEntity))
			{
				handleInteract = registry.try_get<InteractableComponent>(slider.HandleEntity);
			}
			InteractableComponent* trackInteract = registry.try_get<InteractableComponent>(entity);
			const bool handlePressed = handleInteract && handleInteract->Interactable && handleInteract->IsPressed;
			const bool trackPressed = trackInteract && trackInteract->Interactable && trackInteract->IsPressed;

			if (slider.IsReadOnly || !hasPointer) {
				slider.IsDragging = false;
			}
			else if (handlePressed || trackPressed) {
				const bool sliderHorizontal = IsSliderHorizontal(slider.Direction);
				const bool sliderReversed   = IsSliderReversed(slider.Direction);
				const float mouseAxis = sliderHorizontal ? mouseUi.x : mouseUi.y;

				const bool pressStarted = handlePressed ? handleInteract->IsMouseDown : trackInteract->IsMouseDown;
				if (pressStarted) {
					slider.PressMouseAxis = mouseAxis;
					slider.PressValue = slider.Value;
					slider.IsDragging = false;
					if (!handlePressed && !UIEventSystem::SliderHandleContains(registry, entity, mouseUi)) {
						const Vec2 bl = rect.GetBottomLeft();
						const Vec2 tr = rect.GetTopRight();
						const float start = sliderHorizontal ? bl.x : bl.y;
						const float trackLen = sliderHorizontal ? (tr.x - bl.x) : (tr.y - bl.y);
						if (trackLen > 0.0f) {
							float t = std::clamp((mouseAxis - start) / trackLen, 0.0f, 1.0f);
							if (sliderReversed) t = 1.0f - t;
							float jumped = slider.MinValue + t * (slider.MaxValue - slider.MinValue);
							if (slider.WholeNumbers) jumped = std::round(jumped);
							slider.Value = jumped;
							slider.PressValue = jumped;
							slider.IsDragging = true;
						}
					}
				}

				if (!slider.IsDragging
					&& std::abs(mouseAxis - slider.PressMouseAxis) >= k_SliderDragThresholdPx)
				{
					slider.IsDragging = true;
				}

				if (slider.IsDragging) {
					const Vec2 bl = rect.GetBottomLeft();
					const Vec2 tr = rect.GetTopRight();
					const float trackLen = sliderHorizontal ? (tr.x - bl.x) : (tr.y - bl.y);
					if (trackLen > 0.0f) {
						const float delta = mouseAxis - slider.PressMouseAxis;
						const float range = slider.MaxValue - slider.MinValue;
						const float signedDelta = sliderReversed ? -delta : delta;
						float newValue = slider.PressValue + (signedDelta / trackLen) * range;
						const float lo = std::min(slider.MinValue, slider.MaxValue);
						const float hi = std::max(slider.MinValue, slider.MaxValue);
						newValue = std::clamp(newValue, lo, hi);
						if (slider.WholeNumbers) {
							newValue = std::round(newValue);
						}
						slider.Value = newValue;
					}
				}
			}
			else {
				slider.IsDragging = false;
			}

			// Visual sync (clamp + handle/fill geometry) is shared with
			// OnPreRender's edit-mode preview path so a single helper owns
			// the slider's visual contract.
			ApplySliderVisuals(registry, slider, rect);

			if (slider.Value != slider.LastObservedValue) {
				slider.ValueChangedThisFrame = true;
				slider.LastObservedValue = slider.Value;

				if (!slider.OnValueChanged.Bindings.empty()) {
					InspectorEvents::DynamicArg dyn;
					dyn.Kind = InspectorEventArgKind::Float;
					char buf[32];
					std::snprintf(buf, sizeof(buf), "%g", slider.Value);
					dyn.Encoded = buf;
					deferredUiDispatches.push_back({ entity, slider.OnValueChanged.Bindings, true, dyn });
				}
			}
		}

		// ── 6a. Circular sliders ─────────────────────────────────────
		// Angular delta from press angle, not absolute angle — prevents handle teleport on initial click.
		{
			constexpr float k_CircularSliderDragThresholdRad = 0.005f; // ~0.3°
			constexpr float k_Pi = 3.14159265358979323846f;
			auto circularView = registry.view<CircularSliderComponent, RectTransform2DComponent, InteractableComponent>(entt::exclude<DisabledTag>);
			for (auto&& [entity, cs, rect, interact] : circularView.each()) {
				const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
				const bool hasPointer = mouseUi.x != std::numeric_limits<float>::lowest();
				cs.ValueChangedThisFrame = false;
				if (!cs.ValueObserved) {
					cs.LastObservedValue = cs.Value;
					cs.ValueObserved = true;
				}

				// Keep Value within [MinValue, MaxValue] however it was set (inspector, script,
				// deserialize). Drag already clamps; a direct write would otherwise persist out
				// of range (e.g. Value 2.885 with Max 1).
				cs.Value = std::clamp(cs.Value,
					std::min(cs.MinValue, cs.MaxValue),
					std::max(cs.MinValue, cs.MaxValue));

				// Handle press OR ring press both start drag: handle hovering suppresses ring's annulus hit, leaving thumb inert otherwise.
				InteractableComponent* handleInteract = nullptr;
				if (registry.valid(cs.HandleEntity) && !registry.all_of<DisabledTag>(cs.HandleEntity)) {
					handleInteract = registry.try_get<InteractableComponent>(cs.HandleEntity);
				}
				const bool handlePressed = handleInteract && handleInteract->Interactable && handleInteract->IsPressed;
				const bool ringPressed   = interact.Interactable && interact.IsPressed;
				const bool isPressed     = interact.Interactable && (handlePressed || ringPressed);
				const bool isMouseDown   = (handleInteract && handleInteract->IsMouseDown) || interact.IsMouseDown;

				const auto shape = CircularSliderGeometry::Resolve(cs, rect);
				const Vec2 centre = shape.Center;
				const float dx = mouseUi.x - centre.x;
				const float dy = mouseUi.y - centre.y;
				const float cursorAngle = std::atan2(dy, dx);

				if (cs.IsReadOnly || !hasPointer) {
					cs.IsDragging = false;
				}
				else if (isPressed) {
					if (isMouseDown) {
						cs.PressMouseAngle = cursorAngle;
						cs.PressValue = cs.Value;
						cs.DragAccumAngle = 0.0f;
						cs.IsDragging = false;
					}

					// Accumulate per-frame steps (each wrapped into [-π, π]) into an
					// UNWRAPPED total. Wrapping only the tiny frame step — never the whole
					// press-to-cursor delta — lets travel exceed ±π smoothly; otherwise the
					// atan2-bounded total aliases past 180° and Value flips by the full range
					// (the 0→1 jump across the ring seam). Rebuilding Value from PressValue
					// each frame keeps WholeNumbers from losing sub-step progress.
					float step = cursorAngle - cs.PressMouseAngle;
					while (step >  k_Pi) step -= 2.0f * k_Pi;
					while (step < -k_Pi) step += 2.0f * k_Pi;
					cs.PressMouseAngle = cursorAngle;
					cs.DragAccumAngle += step;

					if (!cs.IsDragging && std::abs(cs.DragAccumAngle) >= k_CircularSliderDragThresholdRad) {
						cs.IsDragging = true;
					}
					if (cs.IsDragging) {
						const float sweepRad = std::abs(shape.SweepRadians);
						if (sweepRad > 0.0f) {
							const float range = cs.MaxValue - cs.MinValue;
							const float signedDelta = cs.Clockwise ? -cs.DragAccumAngle : cs.DragAccumAngle;
							float newValue = cs.PressValue + (signedDelta / sweepRad) * range;
							const float lo = std::min(cs.MinValue, cs.MaxValue);
							const float hi = std::max(cs.MinValue, cs.MaxValue);
							newValue = std::clamp(newValue, lo, hi);
							if (cs.WholeNumbers) {
								newValue = std::round(newValue);
							}
							cs.Value = std::clamp(newValue, lo, hi);
						}
					}
				}
				else {
					cs.IsDragging = false;
				}

				ApplyCircularSliderVisuals(registry, cs, rect);

				if (cs.Value != cs.LastObservedValue) {
					cs.ValueChangedThisFrame = true;
					cs.LastObservedValue = cs.Value;
				}

				// Preserve handle pointer feedback while inheriting ring focus and disabled state.
				if (cs.HandleEntity != entt::null
					&& registry.valid(cs.HandleEntity))
				{
					ImageComponent* handleImage = registry.try_get<ImageComponent>(cs.HandleEntity);
					if (handleImage) {
						InteractableComponent effectiveInteract = handleInteract ? *handleInteract : interact;
						effectiveInteract.Interactable = effectiveInteract.Interactable && interact.Interactable;
						effectiveInteract.IsPressed = effectiveInteract.IsPressed || interact.IsPressed;
						effectiveInteract.IsHovered = effectiveInteract.IsHovered || interact.IsHovered;
						if (interact.Focusable && interact.IsFocused) {
							effectiveInteract.Focusable = true;
							effectiveInteract.IsFocused = true;
						}
						ApplyWidgetVisualState(*handleImage, effectiveInteract, cs.TransitionMode,
							cs.NormalColor, cs.HoveredColor, cs.PressedColor, cs.DisabledColor, cs.FocusedColor,
							cs.NormalSprite, cs.HoveredSprite, cs.PressedSprite, cs.DisabledSprite, cs.FocusedSprite);
					}
				}
			}
		}

		// ── 6b. Scrollbars ───────────────────────────────────────────
		auto scrollbarView = registry.view<ScrollbarComponent, RectTransform2DComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, sb, rect] : scrollbarView.each()) {
			const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
			const bool hasPointer = mouseUi.x != std::numeric_limits<float>::lowest();
			sb.ValueChangedThisFrame = false;
			if (!sb.ValueObserved) {
				sb.LastObservedValue = sb.Value;
				sb.ValueObserved = true;
			}

			InteractableComponent* handleInteract = nullptr;
			if (sb.HandleEntity != entt::null && registry.valid(sb.HandleEntity)) {
				handleInteract = registry.try_get<InteractableComponent>(sb.HandleEntity);
			}
			InteractableComponent* trackInteract = registry.try_get<InteractableComponent>(entity);

			const bool horizontal = IsScrollbarHorizontal(sb.Direction);
			const bool reversed   = IsScrollbarReversed(sb.Direction);
			const float mouseAxis = horizontal ? mouseUi.x : mouseUi.y;
			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const float trackLen = horizontal ? (tr.x - bl.x) : (tr.y - bl.y);

			if (sb.IsReadOnly || !hasPointer) {
				sb.IsDragging = false;
			}
			else if (handleInteract && handleInteract->Interactable && handleInteract->IsPressed) {
				if (handleInteract->IsMouseDown) {
					sb.PressMouseAxis = mouseAxis;
					sb.PressValue = sb.Value;
					sb.IsDragging = false;
				}
				if (!sb.IsDragging
					&& std::abs(mouseAxis - sb.PressMouseAxis) >= k_ScrollbarDragThresholdPx)
				{
					sb.IsDragging = true;
				}
				if (sb.IsDragging && trackLen > 0.0f) {
					const float effectiveLen = trackLen * std::max(0.0001f, 1.0f - sb.Size);
					const float delta = mouseAxis - sb.PressMouseAxis;
					float newValue = sb.PressValue + (reversed ? -delta : delta) / effectiveLen;
					if (!horizontal) newValue = sb.PressValue + (reversed ? -delta : delta) / effectiveLen;
					newValue = std::clamp(newValue, 0.0f, 1.0f);
					sb.Value = SnapScrollbarValue(newValue, sb.NumberOfSteps);
				}
			}
			else {
				sb.IsDragging = false;
				// Page-click: pressing on the track (not the handle)
				// jumps Value by one Size in the direction of the click.
				if (trackInteract && trackInteract->IsMouseDown && trackInteract->Interactable
					&& (!handleInteract || !handleInteract->IsHovered))
				{
					if (trackLen > 0.0f) {
						float t = horizontal
							? (mouseAxis - bl.x) / trackLen
							: (mouseAxis - bl.y) / trackLen;
						t = std::clamp(t, 0.0f, 1.0f);
						if (reversed) t = 1.0f - t;
						const float page = std::max(0.05f, sb.Size);
						float newValue = (t > sb.Value) ? sb.Value + page : sb.Value - page;
						newValue = std::clamp(newValue, 0.0f, 1.0f);
						sb.Value = SnapScrollbarValue(newValue, sb.NumberOfSteps);
					}
				}
			}

			ApplyScrollbarVisuals(registry, sb, rect);

			if (sb.Value != sb.LastObservedValue) {
				sb.ValueChangedThisFrame = true;
				sb.LastObservedValue = sb.Value;
			}
		}

		// ── 6c. Scrollbar handle tint ────────────────────────────────
		auto scrollbarTintView = registry.view<ScrollbarComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, sb] : scrollbarTintView.each()) {
			ImageComponent* targetImage = nullptr;
			InteractableComponent* targetInteract = nullptr;
			if (sb.HandleEntity != entt::null && registry.valid(sb.HandleEntity)) {
				targetImage = registry.try_get<ImageComponent>(sb.HandleEntity);
				targetInteract = registry.try_get<InteractableComponent>(sb.HandleEntity);
			}
			if (!targetImage || !targetInteract) {
				targetImage = registry.try_get<ImageComponent>(entity);
				targetInteract = registry.try_get<InteractableComponent>(entity);
			}
			if (targetImage && targetInteract) {
				ApplyWidgetVisualState(*targetImage, *targetInteract, sb.TransitionMode,
					sb.NormalColor, sb.HoveredColor, sb.PressedColor, sb.DisabledColor, sb.FocusedColor,
					sb.NormalSprite, sb.HoveredSprite, sb.PressedSprite, sb.DisabledSprite, sb.FocusedSprite);
			}
		}

		// ── 6d. Scroll Rects ─────────────────────────────────────────
		auto scrollRectView = registry.view<ScrollRectComponent, RectTransform2DComponent>(entt::exclude<DisabledTag>);
		std::vector<std::pair<EntityHandle, bool>> deferredScrollbarEnable;
		// The wheel goes to the scroll rect around whatever is under the cursor; list rows are buttons that
		// cover the whole viewport, so requiring the viewport itself to be hovered only scrolled in the gaps.
		const EntityHandle wheelTarget = WheelScrollTarget(registry, m_HoveredEntity);
		for (auto&& [entity, sr, viewportRect] : scrollRectView.each()) {
			const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
			// Without a pointer, inertia, scripted positions and the scrollbars still have to advance.
			const bool hasPointer = mouseUi.x != std::numeric_limits<float>::lowest();
			sr.ValueChangedThisFrame = false;
			if (!sr.ValueObserved) {
				sr.LastObservedNormalizedPosition = sr.NormalizedPosition;
				sr.ValueObserved = true;
			}

			if (sr.Content == entt::null || !registry.valid(sr.Content)
				|| !registry.all_of<RectTransform2DComponent>(sr.Content))
			{
				continue;
			}
			auto& contentRect = registry.get<RectTransform2DComponent>(sr.Content);

			// Resolve viewport rect: explicit Viewport entity wins, else
			// the ScrollRect entity itself acts as the viewport.
			const RectTransform2DComponent* effectiveViewport = &viewportRect;
			if (sr.Viewport != entt::null && registry.valid(sr.Viewport)
				&& registry.all_of<RectTransform2DComponent>(sr.Viewport))
			{
				effectiveViewport = &registry.get<RectTransform2DComponent>(sr.Viewport);
			}

			const Vec2 vbl = effectiveViewport->GetBottomLeft();
			const Vec2 vtr = effectiveViewport->GetTopRight();
			// Resolved corners and the pointer are in canvas pixels; content offsets and SizeDelta are in the content's
			// parent units. They only match at a UI scale of 1 (e.g. a 540-wide window on a 1080 canvas is 0.5).
			const Vec2 parentScale{
				contentRect.LocalScale.x != 0.0f && contentRect.Scale.x > 0.0f ? contentRect.Scale.x / contentRect.LocalScale.x : 1.0f,
				contentRect.LocalScale.y != 0.0f && contentRect.Scale.y > 0.0f ? contentRect.Scale.y / contentRect.LocalScale.y : 1.0f };
			const float viewportW = (vtr.x - vbl.x) / parentScale.x;
			const float viewportH = (vtr.y - vbl.y) / parentScale.y;
			const float contentW = contentRect.SizeDelta.x;
			const float contentH = contentRect.SizeDelta.y;
			const float maxScrollX = std::max(0.0f, contentW - viewportW);
			const float maxScrollY = std::max(0.0f, contentH - viewportH);

			// The position is derived from the content offset below, so a script-set value only sticks if the content moves.
			if (sr.NormalizedPositionPending && !sr.IsDragging && viewportH > 0.0f) {
				sr.NormalizedPositionPending = false;
				if (sr.Horizontal && maxScrollX > 0.0f)
					contentRect.AnchoredPosition.x = -std::clamp(sr.NormalizedPosition.x, 0.0f, 1.0f) * maxScrollX;
				if (sr.Vertical && maxScrollY > 0.0f)
					contentRect.AnchoredPosition.y = (1.0f - std::clamp(sr.NormalizedPosition.y, 0.0f, 1.0f)) * maxScrollY;
				sr.Velocity = Vec2{ 0.0f, 0.0f };
				sr.PreviousContentPosition = contentRect.AnchoredPosition;
			}

			InteractableComponent* viewInteract = registry.try_get<InteractableComponent>(entity);
			const bool wheelHere = entity == wheelTarget;

			// ── Drag inside viewport ────────────────────────────────
			if (hasPointer && viewInteract && viewInteract->Interactable) {
				if (viewInteract->IsMouseDown) {
					sr.IsDragging = true;
					sr.PressMouseUi = mouseUi;
					sr.PressContentPosition = contentRect.AnchoredPosition;
					sr.Velocity = Vec2{ 0.0f, 0.0f };
				}
			}
			// Touch lists are covered by row buttons, so a press on one of them must still be able to scroll.
			if (hasPointer && !sr.IsDragging && !sr.DragPending && mouseDownThisFrame && CanScrollRectTakeOverPress(registry, m_PressedEntity, entity))
			{
				sr.DragPending = true;
				sr.PressMouseUi = mouseUi;
				sr.Velocity = Vec2{ 0.0f, 0.0f };
			}
			if (sr.DragPending) {
				const float moved = !hasPointer ? 0.0f : std::max(sr.Horizontal ? std::abs(mouseUi.x - sr.PressMouseUi.x) : 0.0f,
					sr.Vertical ? std::abs(mouseUi.y - sr.PressMouseUi.y) : 0.0f);
				if (!mouseHeld) {
					sr.DragPending = false;
				}
				else if (moved >= k_ScrollRectPassthroughThresholdUi) {
					sr.DragPending = false;
					sr.IsDragging = true;
					sr.PressMouseUi = mouseUi;
					sr.PressContentPosition = contentRect.AnchoredPosition;
					// Cancelling the press means the release no longer clicks the row the drag started on.
					if (registry.valid(m_PressedEntity)) {
						if (auto* pressed = registry.try_get<InteractableComponent>(m_PressedEntity)) {
							pressed->IsPressed = false;
						}
					}
					m_PressedEntity = entt::null;
				}
			}
			if (sr.IsDragging) {
				if (mouseHeld && !hasPointer) {
					// Outside the canvas: hold the content until the pointer returns.
				}
				else if (mouseHeld) {
					const Vec2 delta{ (mouseUi.x - sr.PressMouseUi.x) / parentScale.x,
					                  (mouseUi.y - sr.PressMouseUi.y) / parentScale.y };
					Vec2 next = sr.PressContentPosition;
					if (sr.Horizontal) next.x = sr.PressContentPosition.x + delta.x;
					if (sr.Vertical)   next.y = sr.PressContentPosition.y + delta.y;
					contentRect.AnchoredPosition = next;
				}
				else {
					sr.IsDragging = false;
				}
			}

			// ── Mouse wheel ─────────────────────────────────────────
			if (wheelHere) {
				const float wheel = input.ScrollValue();
				if (wheel != 0.0f) {
					// ScrollSensitivity is in whole-number inspector units; * 0.01 converts to calibrated speed (5 = default).
					const float pixels = wheel * 60.0f * (sr.ScrollSensitivity * 0.01f);
					// The glide a notch starts is calibrated at 60 fps; dividing by the real frame time made it grow with the frame rate.
					constexpr float k_WheelGlideSeconds = 1.0f / 60.0f;
					if (sr.Vertical && maxScrollY > 0.0f) {
						contentRect.AnchoredPosition.y -= pixels;
						sr.Velocity.y = -pixels / k_WheelGlideSeconds;
					}
					else if (sr.Horizontal && maxScrollX > 0.0f) {
						contentRect.AnchoredPosition.x += pixels;
						sr.Velocity.x = pixels / k_WheelGlideSeconds;
					}
				}
			}

			// Track velocity from drag for inertia + elastic rebound.
			const float dtScroll = Time::GetUnscaledDeltaTime();
			if (sr.IsDragging && dtScroll > 0.0f) {
				const Vec2 dragV{
					(contentRect.AnchoredPosition.x - sr.PreviousContentPosition.x) / dtScroll,
					(contentRect.AnchoredPosition.y - sr.PreviousContentPosition.y) / dtScroll
				};
				sr.Velocity = dragV;
			}
			sr.PreviousContentPosition = contentRect.AnchoredPosition;

			// ── Apply movement type clamping ────────────────────────
			// In-bounds: x ∈ [-maxScrollX, 0] (horizontal), y ∈ [0, maxScrollY] (vertical).
			Vec2 pos = contentRect.AnchoredPosition;

			// Inertia drift — apply when not dragging.
			if (!sr.IsDragging && sr.Inertia) {
				const float decay = std::pow(sr.DecelerationRate, dtScroll);
				sr.Velocity.x *= decay;
				sr.Velocity.y *= decay;
				if (sr.Horizontal) pos.x += sr.Velocity.x * dtScroll;
				if (sr.Vertical)   pos.y += sr.Velocity.y * dtScroll;
				if (std::abs(sr.Velocity.x) < 1.0f) sr.Velocity.x = 0.0f;
				if (std::abs(sr.Velocity.y) < 1.0f) sr.Velocity.y = 0.0f;
			}

			auto clampAxis = [](float v, float lo, float hi, ScrollRectMovementType mode, float elasticity, float dt, float& vel) {
				if (mode == ScrollRectMovementType::Unrestricted) return v;
				if (mode == ScrollRectMovementType::Clamped) return std::clamp(v, lo, hi);
				// Elastic: rubber-band toward the nearest edge.
				if (v < lo) {
					const float overshoot = lo - v;
					const float pull = overshoot * (1.0f - std::pow(elasticity, dt));
					v += pull;
					vel *= 0.5f;
				}
				else if (v > hi) {
					const float overshoot = v - hi;
					const float pull = overshoot * (1.0f - std::pow(elasticity, dt));
					v -= pull;
					vel *= 0.5f;
				}
				return v;
			};
			if (sr.Horizontal && maxScrollX > 0.0f) {
				pos.x = clampAxis(pos.x, -maxScrollX, 0.0f, sr.MovementType, sr.Elasticity, dtScroll, sr.Velocity.x);
			}
			else {
				pos.x = 0.0f;
			}
			if (sr.Vertical && maxScrollY > 0.0f) {
				pos.y = clampAxis(pos.y, 0.0f, maxScrollY, sr.MovementType, sr.Elasticity, dtScroll, sr.Velocity.y);
			}
			else {
				pos.y = 0.0f;
			}
			contentRect.AnchoredPosition = pos;
			sr.PreviousContentPosition = pos;

			// ── Compute NormalizedPosition from current offset ──────
			Vec2 normalized = sr.NormalizedPosition;
			normalized.x = (maxScrollX > 0.0f) ? std::clamp(-pos.x / maxScrollX, 0.0f, 1.0f) : 0.0f;
			normalized.y = (maxScrollY > 0.0f) ? std::clamp(1.0f - (pos.y / maxScrollY), 0.0f, 1.0f) : 1.0f;
			sr.NormalizedPosition = normalized;

			// ── Mirror state to attached scrollbars ─────────────────
			auto syncScrollbar = [&](EntityHandle sbEntity, bool isHorizontal) {
				if (sbEntity == entt::null || !registry.valid(sbEntity)) return;
				auto* sb = registry.try_get<ScrollbarComponent>(sbEntity);
				if (!sb) return;
				const float visible = isHorizontal
					? ((contentW > 0.0f) ? std::clamp(viewportW / contentW, 0.05f, 1.0f) : 1.0f)
					: ((contentH > 0.0f) ? std::clamp(viewportH / contentH, 0.05f, 1.0f) : 1.0f);
				sb->Size = visible;
				const float target = isHorizontal ? sr.NormalizedPosition.x : (1.0f - sr.NormalizedPosition.y);
				// If the user is dragging the scrollbar, let it drive
				// the content instead of the other way around.
				if (sb->IsDragging) {
					if (isHorizontal && maxScrollX > 0.0f) {
						const float driven = std::clamp(sb->Value, 0.0f, 1.0f);
						contentRect.AnchoredPosition.x = -driven * maxScrollX;
					}
					else if (!isHorizontal && maxScrollY > 0.0f) {
						// No `1 - driven`: a previous inversion caused double-flip and snapped the handle to the top on the next tick.
						const float driven = std::clamp(sb->Value, 0.0f, 1.0f);
						contentRect.AnchoredPosition.y = driven * maxScrollY;
					}
				}
				else if (std::abs(sb->Value - target) > 0.0005f) {
					sb->Value = target;
					sb->LastObservedValue = target;
				}
			};
			syncScrollbar(sr.HorizontalScrollbar, true);
			syncScrollbar(sr.VerticalScrollbar, false);

			// ── Visibility rules for attached scrollbars ────────────
			auto applyVisibility = [&](EntityHandle sbEntity, ScrollbarVisibility vis, bool isHorizontal) {
				if (sbEntity == entt::null || !registry.valid(sbEntity)) return;
				const bool needed = isHorizontal ? (maxScrollX > 0.0f) : (maxScrollY > 0.0f);
				bool show = true;
				if (vis == ScrollbarVisibility::AutoHide
					|| vis == ScrollbarVisibility::AutoHideAndExpandViewport)
				{
					show = needed;
				}
				// Defer: SetEnabled toggles DisabledTag — a structural change to the
				// pool scrollRectView excludes — so mutating it mid-iteration is UB.
				deferredScrollbarEnable.emplace_back(sbEntity, show);
			};
			applyVisibility(sr.HorizontalScrollbar, sr.HorizontalScrollbarVisibility, true);
			applyVisibility(sr.VerticalScrollbar,   sr.VerticalScrollbarVisibility,   false);

			if (sr.NormalizedPosition.x != sr.LastObservedNormalizedPosition.x
				|| sr.NormalizedPosition.y != sr.LastObservedNormalizedPosition.y)
			{
				sr.ValueChangedThisFrame = true;
				sr.LastObservedNormalizedPosition = sr.NormalizedPosition;
			}
		}

		// Apply scrollbar enable/disable now the scrollRectView iteration is done
		// (SetEnabled toggles DisabledTag, which the view excludes). Mirrors the
		// deferredCheckmarkEnable pattern in the toggle section below.
		for (const auto& [scrollbar, desiredEnabled] : deferredScrollbarEnable) {
			SetEntityEnabled(scene, scrollbar, desiredEnabled);
		}

		// ── 7. Toggles ───────────────────────────────────────────────
		auto toggleView = registry.view<InteractableComponent, ToggleComponent>(entt::exclude<DisabledTag>);
		std::vector<std::pair<EntityHandle, bool>> deferredCheckmarkEnable;
		for (auto&& [entity, interact, toggle] : toggleView.each()) {
			toggle.ValueChangedThisFrame = false;
			if (!toggle.ValueObserved) {
				toggle.LastObservedIsOn = toggle.IsOn;
				toggle.ValueObserved = true;
			}
			// Read-only toggles still receive hover / press visuals
			// (so the widget feels alive) but their IsOn never flips
			// from user input. Programmatic writes still work.
			if (interact.IsClicked && !toggle.IsReadOnly) {
				toggle.IsOn = !toggle.IsOn;
			}

			// Diff catches click-driven flips AND inspector / programmatic
			// IsOn writes. C# SetValue calls Toggle_MarkIsOnObserved when
			// it raises the event immediately so we don't double-fire.
			if (toggle.IsOn != toggle.LastObservedIsOn) {
				toggle.ValueChangedThisFrame = true;
				toggle.LastObservedIsOn = toggle.IsOn;

				if (!toggle.OnValueChanged.Bindings.empty()) {
					InspectorEvents::DynamicArg dyn;
					dyn.Kind = InspectorEventArgKind::Bool;
					dyn.Encoded = toggle.IsOn ? "1" : "0";
					deferredUiDispatches.push_back({ entity, toggle.OnValueChanged.Bindings, true, dyn });
				}
			}

			if (toggle.CheckmarkEntity != entt::null && registry.valid(toggle.CheckmarkEntity)) {
				deferredCheckmarkEnable.emplace_back(toggle.CheckmarkEntity, toggle.IsOn);
			}
		}
		for (const auto& [checkmark, desiredEnabled] : deferredCheckmarkEnable) {
			SetEntityEnabled(scene, checkmark, desiredEnabled);
		}
	}
} // namespace Funke
