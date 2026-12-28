#pragma once

#include "Systems/UIEventSystem.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/UI/DropdownComponent.hpp"
#include "Components/UI/InteractableComponent.hpp"
#include "Components/UI/CircularSliderComponent.hpp"
#include "Components/UI/ScrollbarComponent.hpp"
#include "Components/UI/SliderComponent.hpp"
#include "Components/UI/UITransitionMode.hpp"
#include "Core/Input.hpp"
#include "Core/UUID.hpp"
#include "Scripting/InspectorEventDispatch.hpp"
#include <vector>

namespace Funke {
	namespace UIEventDetail {
		struct UiPointer {
			bool HasSurface = false;   // false: no viewport at all, nothing to hit-test against
			bool OverSurface = false;  // pointer is over the game's UI surface (not an editor panel)
			int SurfaceWidth = 0;
			int SurfaceHeight = 0;
			Vec2 Ui{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
		};

		struct DeferredUiDispatch {
			EntityHandle Entity;
			std::vector<InspectorEventBinding> Bindings;
			bool HasArg = false;
			InspectorEvents::DynamicArg Arg;
		};

		void ApplyWidgetVisualState(ImageComponent& image,
			const InteractableComponent& interact,
			UITransitionMode mode,
			const Color& normalC, const Color& hoveredC, const Color& pressedC,
			const Color& disabledC, const Color& focusedC,
			UUID normalS, UUID hoveredS, UUID pressedS,
			UUID disabledS, UUID focusedS);
		void SetEntityEnabled(Scene& scene, EntityHandle entity, bool enabled);
		bool IsSliderHorizontal(SliderDirection dir);
		bool IsSliderReversed(SliderDirection dir);
		void ApplySliderVisuals(entt::registry& registry,
			SliderComponent& slider, const RectTransform2DComponent& rect);
		void ApplyCircularSliderVisuals(entt::registry& registry,
			CircularSliderComponent& slider, const RectTransform2DComponent& rect);
		void ApplyDropdownVisuals(entt::registry& registry, const DropdownComponent& dd);
		bool IsScrollbarHorizontal(ScrollbarDirection dir);
		bool IsScrollbarReversed(ScrollbarDirection dir);
		// How far the scrolled content is from its left or top edge, 0..1, whichever way the bar runs.
		float ScrollbarContentOffset(const ScrollbarComponent& sb);
		void SetScrollbarContentOffset(ScrollbarComponent& sb, float offset);
		// True while the bar moves the content: its handle is dragged, or its Value was changed (track click, script)
		// away from the offset the content has.
		bool ScrollbarDrivesContent(const ScrollbarComponent& sb, float contentOffset);
		float SnapScrollbarValue(float value, int numberOfSteps);
		void ApplyScrollbarVisuals(entt::registry& registry,
			ScrollbarComponent& sb, RectTransform2DComponent& rect);
		Vec2 PointerForEntity(Scene& scene, EntityHandle entity, const Vec2& screenUi);

		void ResolveWidgetReferences(entt::registry& registry);
		void UpdateWidgetVisuals(entt::registry& registry);
	}

	struct UIEventSystem::WidgetFrame {
		Scene& Target;
		Input& Events;
		const UIEventDetail::UiPointer& Pointer;
		bool MouseDown;
		bool MouseHeld;
		std::vector<UIEventDetail::DeferredUiDispatch>& Dispatches;
	};
} // namespace Funke
