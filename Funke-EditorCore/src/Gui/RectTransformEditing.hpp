#pragma once
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/UI/ContentSizeFitterComponent.hpp"
#include "Components/UI/SliderComponent.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include <algorithm>
#include <array>
#include <span>

namespace Funke::RectEditing {
	inline bool IsEntitySliderFill(const Entity& entity) {
		const Scene* scene = entity.GetScene();
		if (!scene) return false;
		entt::registry& registry = const_cast<entt::registry&>(scene->GetRegistry());
		const EntityHandle target = entity.GetHandle();
		auto view = registry.view<SliderComponent>();
		for (auto&& [_, slider] : view.each()) {
			if (slider.FillEntity == target) return true;
		}
		return false;
	}

	inline bool AnyEntitySliderFill(std::span<const Entity> entities) {
		for (const auto& e : entities) {
			if (IsEntitySliderFill(e)) return true;
		}
		return false;
	}

	inline std::array<bool, 2> SizeLocks(std::span<const Entity> entities) {
		std::array<bool, 2> sizeAxisDisabled = { false, false };
		for (const Entity& e : entities) {
			if (e.HasComponent<ContentSizeFitterComponent>()) {
				const auto& csf = e.GetComponent<ContentSizeFitterComponent>();
				if (csf.HorizontalFit) sizeAxisDisabled[0] = true;
				if (csf.VerticalFit)   sizeAxisDisabled[1] = true;
			}
			if (e.HasComponent<TextRendererComponent>()) {
				const auto& text = e.GetComponent<TextRendererComponent>();
				if (text.WrapMode == TextWrapMode::None && text.AutoSize) {
					// FitTextNaturalSize (only while AutoSize is on) overwrites both axes.
					sizeAxisDisabled[0] = true;
					sizeAxisDisabled[1] = true;
				}
				else {
					// Wrap active: width drives the wrap boundary (user must
					// set it), height is conceptually owned by the wrapped
					// line count — locking the field avoids a misleading
					// "fixed height" authoring surface for content that
					// auto-flows vertically.
					sizeAxisDisabled[1] = true;
				}
			}
		}

		return sizeAxisDisabled;
	}

	struct AnchorPreset {
		const char* Label;
		Vec2 Anchor;
	};
	inline const AnchorPreset kAnchorPresets[] = {
		{ "Top Left", { 0.0f, 1.0f } },
		{ "Middle Top", { 0.5f, 1.0f } },
		{ "Top Right", { 1.0f, 1.0f } },
		{ "Middle Left", { 0.0f, 0.5f } },
		{ "Center", { 0.5f, 0.5f } },
		{ "Middle Right", { 1.0f, 0.5f } },
		{ "Bottom Left", { 0.0f, 0.0f } },
		{ "Middle Bottom", { 0.5f, 0.0f } },
		{ "Bottom Right", { 1.0f, 0.0f } },
	};

	inline void ApplyPreset(RectTransform2DComponent& rect, Vec2 anchor) {
		rect.AnchorMin = rect.AnchorMax = rect.Pivot = anchor;
	}

	// Only change the edited axis. The other axis may be owned by a layout component.
	inline void SetEdge(RectTransform2DComponent& rect, char edge, float value) {
		const Vec2 lo = rect.GetAuthoredBottomLeft(), hi = rect.GetAuthoredTopRight();
		const bool horizontal = edge == 'L' || edge == 'R';
		float start = horizontal ? lo.x : lo.y;
		float end = horizontal ? hi.x : hi.y;
		if (edge == 'L' || edge == 'B') start = std::min(value, end);
		else end = std::max(value, start);
		float& size = horizontal ? rect.SizeDelta.x : rect.SizeDelta.y;
		float& position = horizontal ? rect.AnchoredPosition.x : rect.AnchoredPosition.y;
		const float scale = horizontal ? rect.LocalScale.x : rect.LocalScale.y;
		const float pivot = horizontal ? rect.Pivot.x : rect.Pivot.y;
		size = scale != 0 ? (end - start) / scale : end - start;
		position = start + (end - start) * pivot;
	}
}
