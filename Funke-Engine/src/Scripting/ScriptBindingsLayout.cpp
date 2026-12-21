#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/UI/CircularSliderComponent.hpp"
#include "Components/UI/ContentSizeFitterComponent.hpp"
#include "Components/UI/GridLayoutGroupComponent.hpp"
#include "Components/UI/HorizontalLayoutGroupComponent.hpp"
#include "Components/UI/InteractableComponent.hpp"
#include "Components/UI/MaskComponent.hpp"
#include "Components/UI/ScrollRectComponent.hpp"
#include "Components/UI/ScrollbarComponent.hpp"
#include "Components/UI/VerticalLayoutGroupComponent.hpp"
#include "Components/UI/WidthConstraintComponent.hpp"
#include "Graphics/TextureManager.hpp"
#include "Systems/UIEventSystem.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

	// ── UI: Scrollbar / ScrollRect / Mask / CircularSlider / Layout Groups / ContentSizeFitter / WidthConstraint ──

	#define WIDGET_FLOAT_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static float GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0.0f); \
			return comp.MEMBER; \
		} \
		static void SETTER(uint64_t entityID, float value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = value; \
		}

	// Like WIDGET_FLOAT_BINDING but clamps the value to [MINV, MAXV] so a scripted set
	// can't push the field outside the range the inspector already enforces.
	#define WIDGET_FLOAT_BINDING_CLAMPED(COMP, MEMBER, MINV, MAXV, GETTER, SETTER) \
		static float GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0.0f); \
			return comp.MEMBER; \
		} \
		static void SETTER(uint64_t entityID, float value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = std::clamp(value, static_cast<float>(MINV), static_cast<float>(MAXV)); \
		}

	#define WIDGET_INT_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return comp.MEMBER; \
		} \
		static void SETTER(uint64_t entityID, int value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = value; \
		}

	// Like WIDGET_INT_BINDING but clamps the value to [MINV, MAXV] (same as the inspector).
	#define WIDGET_INT_BINDING_CLAMPED(COMP, MEMBER, MINV, MAXV, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return comp.MEMBER; \
		} \
		static void SETTER(uint64_t entityID, int value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = std::clamp(value, static_cast<int>(MINV), static_cast<int>(MAXV)); \
		}

	#define WIDGET_BOOL_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return comp.MEMBER ? 1 : 0; \
		} \
		static void SETTER(uint64_t entityID, int value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = (value != 0); \
		}

	#define WIDGET_ENUM_BINDING(COMP, MEMBER, ENUM_TYPE, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return static_cast<int>(comp.MEMBER); \
		} \
		static void SETTER(uint64_t entityID, int value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = static_cast<ENUM_TYPE>(value); \
		}

	#define WIDGET_VEC2_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static void GETTER(uint64_t entityID, float* outX, float* outY) { \
			GET_COMPONENT(COMP, entityID, (void)(*outX = 0, *outY = 0)); \
			*outX = comp.MEMBER.x; *outY = comp.MEMBER.y; \
		} \
		static void SETTER(uint64_t entityID, float x, float y) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = Vec2{ x, y }; \
		}

	#define WIDGET_COLOR_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static void GETTER(uint64_t entityID, float* r, float* g, float* b, float* a) { \
			GET_COMPONENT(COMP, entityID, (void)(*r = 1, *g = 1, *b = 1, *a = 1)); \
			*r = comp.MEMBER.r; *g = comp.MEMBER.g; *b = comp.MEMBER.b; *a = comp.MEMBER.a; \
		} \
		static void SETTER(uint64_t entityID, float r, float g, float b, float a) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = Color{ r, g, b, a }; \
		}

	#define WIDGET_SPRITE_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static uint64_t GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0ull); \
			return static_cast<uint64_t>(comp.MEMBER); \
		} \
		static void SETTER(uint64_t entityID, uint64_t uuid) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = UUID(uuid); \
		}

	#define WIDGET_TRANSITIONMODE_BINDING(COMP, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return static_cast<int>(comp.TransitionMode); \
		} \
		static void SETTER(uint64_t entityID, int mode) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.TransitionMode = static_cast<UITransitionMode>(mode); \
		}

	#define WIDGET_ENTITYREF_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static uint64_t GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0ull); \
			if (comp.MEMBER == entt::null) return 0ull; \
			return scene->GetEntityPersistentID(comp.MEMBER); \
		} \
		static void SETTER(uint64_t entityID, uint64_t refUuid) { \
			GET_COMPONENT(COMP, entityID, ); \
			if (refUuid == 0) { comp.MEMBER = entt::null; return; } \
			EntityHandle resolved = entt::null; \
			if (scene->TryResolveEntityRef(refUuid, resolved)) { \
				comp.MEMBER = resolved; \
			} \
		}

	// ── Scrollbar ───────────────────────────────────────────────────────
	WIDGET_FLOAT_BINDING_CLAMPED(ScrollbarComponent, Value, 0.0f, 1.0f, Funke_Scrollbar_GetValue, Funke_Scrollbar_SetValue)
	WIDGET_FLOAT_BINDING_CLAMPED(ScrollbarComponent, Size, 0.0f, 1.0f, Funke_Scrollbar_GetSize, Funke_Scrollbar_SetSize)
	WIDGET_INT_BINDING_CLAMPED(ScrollbarComponent, NumberOfSteps, 0, 11, Funke_Scrollbar_GetNumberOfSteps, Funke_Scrollbar_SetNumberOfSteps)
	WIDGET_ENUM_BINDING (ScrollbarComponent, Direction, ScrollbarDirection, Funke_Scrollbar_GetDirection, Funke_Scrollbar_SetDirection)
	WIDGET_BOOL_BINDING (ScrollbarComponent, IsReadOnly,    Funke_Scrollbar_GetIsReadOnly,    Funke_Scrollbar_SetIsReadOnly)
	WIDGET_ENTITYREF_BINDING(ScrollbarComponent, HandleEntity, Funke_Scrollbar_GetHandleEntity, Funke_Scrollbar_SetHandleEntity)

	static int  Funke_Scrollbar_GetValueChangedThisFrame(uint64_t entityID) {
		GET_COMPONENT(ScrollbarComponent, entityID, 0);
		return comp.ValueChangedThisFrame ? 1 : 0;
	}
	static void Funke_Scrollbar_MarkValueObserved(uint64_t entityID) {
		GET_COMPONENT(ScrollbarComponent, entityID, );
		comp.LastObservedValue = comp.Value;
		comp.ValueObserved = true;
	}

	WIDGET_COLOR_BINDING(ScrollbarComponent, NormalColor,   Funke_Scrollbar_GetNormalColor,   Funke_Scrollbar_SetNormalColor)
	WIDGET_COLOR_BINDING(ScrollbarComponent, HoveredColor,  Funke_Scrollbar_GetHoveredColor,  Funke_Scrollbar_SetHoveredColor)
	WIDGET_COLOR_BINDING(ScrollbarComponent, PressedColor,  Funke_Scrollbar_GetPressedColor,  Funke_Scrollbar_SetPressedColor)
	WIDGET_COLOR_BINDING(ScrollbarComponent, DisabledColor, Funke_Scrollbar_GetDisabledColor, Funke_Scrollbar_SetDisabledColor)
	WIDGET_COLOR_BINDING(ScrollbarComponent, FocusedColor,  Funke_Scrollbar_GetFocusedColor,  Funke_Scrollbar_SetFocusedColor)
	WIDGET_TRANSITIONMODE_BINDING(ScrollbarComponent, Funke_Scrollbar_GetTransitionMode, Funke_Scrollbar_SetTransitionMode)
	WIDGET_SPRITE_BINDING(ScrollbarComponent, NormalSprite,   Funke_Scrollbar_GetNormalSprite,   Funke_Scrollbar_SetNormalSprite)
	WIDGET_SPRITE_BINDING(ScrollbarComponent, HoveredSprite,  Funke_Scrollbar_GetHoveredSprite,  Funke_Scrollbar_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(ScrollbarComponent, PressedSprite,  Funke_Scrollbar_GetPressedSprite,  Funke_Scrollbar_SetPressedSprite)
	WIDGET_SPRITE_BINDING(ScrollbarComponent, DisabledSprite, Funke_Scrollbar_GetDisabledSprite, Funke_Scrollbar_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(ScrollbarComponent, FocusedSprite,  Funke_Scrollbar_GetFocusedSprite,  Funke_Scrollbar_SetFocusedSprite)

	// ── ScrollRect ──────────────────────────────────────────────────────
	// Content and Viewport resolve here too, so a script's Start sees them before the UI system's first update.
	#define SCROLLRECT_RESOLVED_REF_BINDING(MEMBER, GETTER, SETTER) \
		static uint64_t GETTER(uint64_t entityID) { \
			GET_COMPONENT(ScrollRectComponent, entityID, 0ull); \
			UIEventSystem::ResolveScrollRectReferences(scene->GetRegistry(), handle, comp); \
			return comp.MEMBER == entt::null ? 0ull : scene->GetEntityPersistentID(comp.MEMBER); \
		} \
		static void SETTER(uint64_t entityID, uint64_t refUuid) { \
			GET_COMPONENT(ScrollRectComponent, entityID, ); \
			EntityHandle resolved = entt::null; \
			if (refUuid != 0 && !scene->TryResolveEntityRef(refUuid, resolved)) return; \
			comp.MEMBER = resolved; \
		}
	SCROLLRECT_RESOLVED_REF_BINDING(Content,  Funke_ScrollRect_GetContent,  Funke_ScrollRect_SetContent)
	SCROLLRECT_RESOLVED_REF_BINDING(Viewport, Funke_ScrollRect_GetViewport, Funke_ScrollRect_SetViewport)
	#undef SCROLLRECT_RESOLVED_REF_BINDING
	WIDGET_ENTITYREF_BINDING(ScrollRectComponent, HorizontalScrollbar, Funke_ScrollRect_GetHorizontalScrollbar, Funke_ScrollRect_SetHorizontalScrollbar)
	WIDGET_ENTITYREF_BINDING(ScrollRectComponent, VerticalScrollbar,   Funke_ScrollRect_GetVerticalScrollbar,   Funke_ScrollRect_SetVerticalScrollbar)
	WIDGET_BOOL_BINDING (ScrollRectComponent, Horizontal,           Funke_ScrollRect_GetHorizontal,           Funke_ScrollRect_SetHorizontal)
	WIDGET_BOOL_BINDING (ScrollRectComponent, Vertical,             Funke_ScrollRect_GetVertical,             Funke_ScrollRect_SetVertical)
	WIDGET_BOOL_BINDING (ScrollRectComponent, Inertia,              Funke_ScrollRect_GetInertia,              Funke_ScrollRect_SetInertia)
	WIDGET_ENUM_BINDING (ScrollRectComponent, MovementType, ScrollRectMovementType, Funke_ScrollRect_GetMovementType, Funke_ScrollRect_SetMovementType)
	WIDGET_ENUM_BINDING (ScrollRectComponent, HorizontalScrollbarVisibility, ScrollbarVisibility, Funke_ScrollRect_GetHorizontalScrollbarVisibility, Funke_ScrollRect_SetHorizontalScrollbarVisibility)
	WIDGET_ENUM_BINDING (ScrollRectComponent, VerticalScrollbarVisibility,   ScrollbarVisibility, Funke_ScrollRect_GetVerticalScrollbarVisibility,   Funke_ScrollRect_SetVerticalScrollbarVisibility)
	WIDGET_FLOAT_BINDING_CLAMPED(ScrollRectComponent, Elasticity,       0.0f, 1.0f, Funke_ScrollRect_GetElasticity,       Funke_ScrollRect_SetElasticity)
	WIDGET_FLOAT_BINDING_CLAMPED(ScrollRectComponent, DecelerationRate, 0.0f, 1.0f, Funke_ScrollRect_GetDecelerationRate, Funke_ScrollRect_SetDecelerationRate)
	WIDGET_FLOAT_BINDING(ScrollRectComponent, ScrollSensitivity,           Funke_ScrollRect_GetScrollSensitivity,           Funke_ScrollRect_SetScrollSensitivity)
	WIDGET_FLOAT_BINDING(ScrollRectComponent, HorizontalScrollbarSpacing,  Funke_ScrollRect_GetHorizontalScrollbarSpacing,  Funke_ScrollRect_SetHorizontalScrollbarSpacing)
	WIDGET_FLOAT_BINDING(ScrollRectComponent, VerticalScrollbarSpacing,    Funke_ScrollRect_GetVerticalScrollbarSpacing,    Funke_ScrollRect_SetVerticalScrollbarSpacing)
	static void Funke_ScrollRect_GetNormalizedPosition(uint64_t entityID, float* outX, float* outY) {
		GET_COMPONENT(ScrollRectComponent, entityID, (void)(*outX = 0, *outY = 0));
		*outX = comp.NormalizedPosition.x; *outY = comp.NormalizedPosition.y;
	}
	static void Funke_ScrollRect_SetNormalizedPosition(uint64_t entityID, float x, float y) {
		GET_COMPONENT(ScrollRectComponent, entityID, );
		comp.NormalizedPosition = Vec2{ std::clamp(x, 0.0f, 1.0f), std::clamp(y, 0.0f, 1.0f) };
		comp.NormalizedPositionPending = true;
	}

	static int  Funke_ScrollRect_GetValueChangedThisFrame(uint64_t entityID) {
		GET_COMPONENT(ScrollRectComponent, entityID, 0);
		return comp.ValueChangedThisFrame ? 1 : 0;
	}
	static void Funke_ScrollRect_MarkValueObserved(uint64_t entityID) {
		GET_COMPONENT(ScrollRectComponent, entityID, );
		comp.LastObservedNormalizedPosition = comp.NormalizedPosition;
		comp.ValueObserved = true;
	}

	// ── Mask ────────────────────────────────────────────────────────────
	WIDGET_BOOL_BINDING(MaskComponent, ShowMaskGraphic, Funke_Mask_GetShowMaskGraphic, Funke_Mask_SetShowMaskGraphic)

	// ── CircularSlider ──────────────────────────────────────────────────
	static float Funke_CircularSlider_GetValue(uint64_t entityID) {
		GET_COMPONENT(CircularSliderComponent, entityID, 0.0f);
		return comp.Value;
	}
	static void Funke_CircularSlider_SetValue(uint64_t entityID, float value) {
		GET_COMPONENT(CircularSliderComponent, entityID, );
		comp.Value = std::clamp(value, std::min(comp.MinValue, comp.MaxValue), std::max(comp.MinValue, comp.MaxValue));
	}
	WIDGET_FLOAT_BINDING(CircularSliderComponent, MinValue,          Funke_CircularSlider_GetMinValue,          Funke_CircularSlider_SetMinValue)
	WIDGET_FLOAT_BINDING(CircularSliderComponent, MaxValue,          Funke_CircularSlider_GetMaxValue,          Funke_CircularSlider_SetMaxValue)
	WIDGET_BOOL_BINDING (CircularSliderComponent, WholeNumbers,      Funke_CircularSlider_GetWholeNumbers,      Funke_CircularSlider_SetWholeNumbers)
	WIDGET_BOOL_BINDING (CircularSliderComponent, IsReadOnly,        Funke_CircularSlider_GetIsReadOnly,        Funke_CircularSlider_SetIsReadOnly)
	WIDGET_FLOAT_BINDING(CircularSliderComponent, StartAngleDegrees, Funke_CircularSlider_GetStartAngleDegrees, Funke_CircularSlider_SetStartAngleDegrees)
	WIDGET_FLOAT_BINDING_CLAMPED(CircularSliderComponent, SweepDegrees, 1.0f, 360.0f, Funke_CircularSlider_GetSweepDegrees, Funke_CircularSlider_SetSweepDegrees)
	WIDGET_BOOL_BINDING (CircularSliderComponent, Clockwise,         Funke_CircularSlider_GetClockwise,         Funke_CircularSlider_SetClockwise)
	WIDGET_FLOAT_BINDING_CLAMPED(CircularSliderComponent, RingThickness, 0.5f, 1024.0f, Funke_CircularSlider_GetRingThickness, Funke_CircularSlider_SetRingThickness)
	WIDGET_INT_BINDING_CLAMPED(CircularSliderComponent, RingSegments, 8, 256, Funke_CircularSlider_GetRingSegments, Funke_CircularSlider_SetRingSegments)
	WIDGET_COLOR_BINDING(CircularSliderComponent, BackgroundColor,   Funke_CircularSlider_GetBackgroundColor,   Funke_CircularSlider_SetBackgroundColor)
	WIDGET_COLOR_BINDING(CircularSliderComponent, FillColor,         Funke_CircularSlider_GetFillColor,         Funke_CircularSlider_SetFillColor)
	WIDGET_ENTITYREF_BINDING(CircularSliderComponent, HandleEntity,  Funke_CircularSlider_GetHandleEntity,      Funke_CircularSlider_SetHandleEntity)

	static int  Funke_CircularSlider_GetValueChangedThisFrame(uint64_t entityID) {
		GET_COMPONENT(CircularSliderComponent, entityID, 0);
		return comp.ValueChangedThisFrame ? 1 : 0;
	}
	static void Funke_CircularSlider_MarkValueObserved(uint64_t entityID) {
		GET_COMPONENT(CircularSliderComponent, entityID, );
		comp.LastObservedValue = comp.Value;
		comp.ValueObserved = true;
	}

	WIDGET_COLOR_BINDING(CircularSliderComponent, NormalColor,   Funke_CircularSlider_GetNormalColor,   Funke_CircularSlider_SetNormalColor)
	WIDGET_COLOR_BINDING(CircularSliderComponent, HoveredColor,  Funke_CircularSlider_GetHoveredColor,  Funke_CircularSlider_SetHoveredColor)
	WIDGET_COLOR_BINDING(CircularSliderComponent, PressedColor,  Funke_CircularSlider_GetPressedColor,  Funke_CircularSlider_SetPressedColor)
	WIDGET_COLOR_BINDING(CircularSliderComponent, DisabledColor, Funke_CircularSlider_GetDisabledColor, Funke_CircularSlider_SetDisabledColor)
	WIDGET_COLOR_BINDING(CircularSliderComponent, FocusedColor,  Funke_CircularSlider_GetFocusedColor,  Funke_CircularSlider_SetFocusedColor)
	WIDGET_TRANSITIONMODE_BINDING(CircularSliderComponent, Funke_CircularSlider_GetTransitionMode, Funke_CircularSlider_SetTransitionMode)
	WIDGET_SPRITE_BINDING(CircularSliderComponent, NormalSprite,   Funke_CircularSlider_GetNormalSprite,   Funke_CircularSlider_SetNormalSprite)
	WIDGET_SPRITE_BINDING(CircularSliderComponent, HoveredSprite,  Funke_CircularSlider_GetHoveredSprite,  Funke_CircularSlider_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(CircularSliderComponent, PressedSprite,  Funke_CircularSlider_GetPressedSprite,  Funke_CircularSlider_SetPressedSprite)
	WIDGET_SPRITE_BINDING(CircularSliderComponent, DisabledSprite, Funke_CircularSlider_GetDisabledSprite, Funke_CircularSlider_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(CircularSliderComponent, FocusedSprite,  Funke_CircularSlider_GetFocusedSprite,  Funke_CircularSlider_SetFocusedSprite)

	// ── HorizontalLayoutGroup ───────────────────────────────────────────
	WIDGET_FLOAT_BINDING(HorizontalLayoutGroupComponent, PaddingLeft,             Funke_HorizontalLayoutGroup_GetPaddingLeft,             Funke_HorizontalLayoutGroup_SetPaddingLeft)
	WIDGET_FLOAT_BINDING(HorizontalLayoutGroupComponent, PaddingRight,            Funke_HorizontalLayoutGroup_GetPaddingRight,            Funke_HorizontalLayoutGroup_SetPaddingRight)
	WIDGET_FLOAT_BINDING(HorizontalLayoutGroupComponent, PaddingTop,              Funke_HorizontalLayoutGroup_GetPaddingTop,              Funke_HorizontalLayoutGroup_SetPaddingTop)
	WIDGET_FLOAT_BINDING(HorizontalLayoutGroupComponent, PaddingBottom,           Funke_HorizontalLayoutGroup_GetPaddingBottom,           Funke_HorizontalLayoutGroup_SetPaddingBottom)
	WIDGET_FLOAT_BINDING(HorizontalLayoutGroupComponent, Spacing,                 Funke_HorizontalLayoutGroup_GetSpacing,                 Funke_HorizontalLayoutGroup_SetSpacing)
	WIDGET_ENUM_BINDING (HorizontalLayoutGroupComponent, ChildAlignment, UIAlignment, Funke_HorizontalLayoutGroup_GetChildAlignment, Funke_HorizontalLayoutGroup_SetChildAlignment)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, ReverseArrangement,      Funke_HorizontalLayoutGroup_GetReverseArrangement,      Funke_HorizontalLayoutGroup_SetReverseArrangement)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, ControlChildWidth,       Funke_HorizontalLayoutGroup_GetControlChildWidth,       Funke_HorizontalLayoutGroup_SetControlChildWidth)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, ControlChildHeight,      Funke_HorizontalLayoutGroup_GetControlChildHeight,      Funke_HorizontalLayoutGroup_SetControlChildHeight)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, UseChildScaleWidth,      Funke_HorizontalLayoutGroup_GetUseChildScaleWidth,      Funke_HorizontalLayoutGroup_SetUseChildScaleWidth)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, UseChildScaleHeight,     Funke_HorizontalLayoutGroup_GetUseChildScaleHeight,     Funke_HorizontalLayoutGroup_SetUseChildScaleHeight)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, ChildForceExpandWidth,   Funke_HorizontalLayoutGroup_GetChildForceExpandWidth,   Funke_HorizontalLayoutGroup_SetChildForceExpandWidth)
	WIDGET_BOOL_BINDING (HorizontalLayoutGroupComponent, ChildForceExpandHeight,  Funke_HorizontalLayoutGroup_GetChildForceExpandHeight,  Funke_HorizontalLayoutGroup_SetChildForceExpandHeight)

	// ── VerticalLayoutGroup ─────────────────────────────────────────────
	WIDGET_FLOAT_BINDING(VerticalLayoutGroupComponent, PaddingLeft,             Funke_VerticalLayoutGroup_GetPaddingLeft,             Funke_VerticalLayoutGroup_SetPaddingLeft)
	WIDGET_FLOAT_BINDING(VerticalLayoutGroupComponent, PaddingRight,            Funke_VerticalLayoutGroup_GetPaddingRight,            Funke_VerticalLayoutGroup_SetPaddingRight)
	WIDGET_FLOAT_BINDING(VerticalLayoutGroupComponent, PaddingTop,              Funke_VerticalLayoutGroup_GetPaddingTop,              Funke_VerticalLayoutGroup_SetPaddingTop)
	WIDGET_FLOAT_BINDING(VerticalLayoutGroupComponent, PaddingBottom,           Funke_VerticalLayoutGroup_GetPaddingBottom,           Funke_VerticalLayoutGroup_SetPaddingBottom)
	WIDGET_FLOAT_BINDING(VerticalLayoutGroupComponent, Spacing,                 Funke_VerticalLayoutGroup_GetSpacing,                 Funke_VerticalLayoutGroup_SetSpacing)
	WIDGET_ENUM_BINDING (VerticalLayoutGroupComponent, ChildAlignment, UIAlignment, Funke_VerticalLayoutGroup_GetChildAlignment, Funke_VerticalLayoutGroup_SetChildAlignment)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, ReverseArrangement,      Funke_VerticalLayoutGroup_GetReverseArrangement,      Funke_VerticalLayoutGroup_SetReverseArrangement)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, ControlChildWidth,       Funke_VerticalLayoutGroup_GetControlChildWidth,       Funke_VerticalLayoutGroup_SetControlChildWidth)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, ControlChildHeight,      Funke_VerticalLayoutGroup_GetControlChildHeight,      Funke_VerticalLayoutGroup_SetControlChildHeight)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, UseChildScaleWidth,      Funke_VerticalLayoutGroup_GetUseChildScaleWidth,      Funke_VerticalLayoutGroup_SetUseChildScaleWidth)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, UseChildScaleHeight,     Funke_VerticalLayoutGroup_GetUseChildScaleHeight,     Funke_VerticalLayoutGroup_SetUseChildScaleHeight)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, ChildForceExpandWidth,   Funke_VerticalLayoutGroup_GetChildForceExpandWidth,   Funke_VerticalLayoutGroup_SetChildForceExpandWidth)
	WIDGET_BOOL_BINDING (VerticalLayoutGroupComponent, ChildForceExpandHeight,  Funke_VerticalLayoutGroup_GetChildForceExpandHeight,  Funke_VerticalLayoutGroup_SetChildForceExpandHeight)

	// ── GridLayoutGroup ─────────────────────────────────────────────────
	WIDGET_FLOAT_BINDING(GridLayoutGroupComponent, PaddingLeft,     Funke_GridLayoutGroup_GetPaddingLeft,     Funke_GridLayoutGroup_SetPaddingLeft)
	WIDGET_FLOAT_BINDING(GridLayoutGroupComponent, PaddingRight,    Funke_GridLayoutGroup_GetPaddingRight,    Funke_GridLayoutGroup_SetPaddingRight)
	WIDGET_FLOAT_BINDING(GridLayoutGroupComponent, PaddingTop,      Funke_GridLayoutGroup_GetPaddingTop,      Funke_GridLayoutGroup_SetPaddingTop)
	WIDGET_FLOAT_BINDING(GridLayoutGroupComponent, PaddingBottom,   Funke_GridLayoutGroup_GetPaddingBottom,   Funke_GridLayoutGroup_SetPaddingBottom)
	WIDGET_VEC2_BINDING (GridLayoutGroupComponent, CellSize,        Funke_GridLayoutGroup_GetCellSize,        Funke_GridLayoutGroup_SetCellSize)
	WIDGET_VEC2_BINDING (GridLayoutGroupComponent, Spacing,         Funke_GridLayoutGroup_GetSpacing,         Funke_GridLayoutGroup_SetSpacing)
	WIDGET_ENUM_BINDING (GridLayoutGroupComponent, StartCorner,    GridLayoutStartCorner, Funke_GridLayoutGroup_GetStartCorner,    Funke_GridLayoutGroup_SetStartCorner)
	WIDGET_ENUM_BINDING (GridLayoutGroupComponent, StartAxis,      GridLayoutStartAxis,   Funke_GridLayoutGroup_GetStartAxis,      Funke_GridLayoutGroup_SetStartAxis)
	WIDGET_ENUM_BINDING (GridLayoutGroupComponent, ChildAlignment, UIAlignment,           Funke_GridLayoutGroup_GetChildAlignment, Funke_GridLayoutGroup_SetChildAlignment)
	WIDGET_ENUM_BINDING (GridLayoutGroupComponent, Constraint,     GridLayoutConstraint,  Funke_GridLayoutGroup_GetConstraint,     Funke_GridLayoutGroup_SetConstraint)
	WIDGET_INT_BINDING  (GridLayoutGroupComponent, ConstraintCount, Funke_GridLayoutGroup_GetConstraintCount, Funke_GridLayoutGroup_SetConstraintCount)
	WIDGET_BOOL_BINDING (GridLayoutGroupComponent, Reverse,         Funke_GridLayoutGroup_GetReverse,         Funke_GridLayoutGroup_SetReverse)

	// ── ContentSizeFitter ───────────────────────────────────────────────
	WIDGET_BOOL_BINDING (ContentSizeFitterComponent, HorizontalFit,  Funke_ContentSizeFitter_GetHorizontalFit,  Funke_ContentSizeFitter_SetHorizontalFit)
	WIDGET_BOOL_BINDING (ContentSizeFitterComponent, VerticalFit,    Funke_ContentSizeFitter_GetVerticalFit,    Funke_ContentSizeFitter_SetVerticalFit)
	WIDGET_FLOAT_BINDING(ContentSizeFitterComponent, PaddingLeft,    Funke_ContentSizeFitter_GetPaddingLeft,    Funke_ContentSizeFitter_SetPaddingLeft)
	WIDGET_FLOAT_BINDING(ContentSizeFitterComponent, PaddingRight,   Funke_ContentSizeFitter_GetPaddingRight,   Funke_ContentSizeFitter_SetPaddingRight)
	WIDGET_FLOAT_BINDING(ContentSizeFitterComponent, PaddingTop,     Funke_ContentSizeFitter_GetPaddingTop,     Funke_ContentSizeFitter_SetPaddingTop)
	WIDGET_FLOAT_BINDING(ContentSizeFitterComponent, PaddingBottom,  Funke_ContentSizeFitter_GetPaddingBottom,  Funke_ContentSizeFitter_SetPaddingBottom)

	// ── WidthConstraint ─────────────────────────────────────────────────
	WIDGET_FLOAT_BINDING(WidthConstraintComponent, MinWidth, Funke_WidthConstraint_GetMinWidth, Funke_WidthConstraint_SetMinWidth)
	WIDGET_FLOAT_BINDING(WidthConstraintComponent, MaxWidth, Funke_WidthConstraint_GetMaxWidth, Funke_WidthConstraint_SetMaxWidth)

	#undef WIDGET_FLOAT_BINDING
	#undef WIDGET_INT_BINDING
	#undef WIDGET_BOOL_BINDING
	#undef WIDGET_ENUM_BINDING
	#undef WIDGET_VEC2_BINDING
	#undef WIDGET_COLOR_BINDING
	#undef WIDGET_SPRITE_BINDING
	#undef WIDGET_TRANSITIONMODE_BINDING
	#undef WIDGET_ENTITYREF_BINDING

	void ScriptBindingDetail::PopulateLayoutBindings(NativeBindings& b) {
		// Scrollbar
		b.Scrollbar_GetValue                 = FNK_GUARDED_BINDING(Funke_Scrollbar_GetValue);
		b.Scrollbar_SetValue                 = FNK_GUARDED_BINDING(Funke_Scrollbar_SetValue);
		b.Scrollbar_GetSize                  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetSize);
		b.Scrollbar_SetSize                  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetSize);
		b.Scrollbar_GetNumberOfSteps         = FNK_GUARDED_BINDING(Funke_Scrollbar_GetNumberOfSteps);
		b.Scrollbar_SetNumberOfSteps         = FNK_GUARDED_BINDING(Funke_Scrollbar_SetNumberOfSteps);
		b.Scrollbar_GetDirection             = FNK_GUARDED_BINDING(Funke_Scrollbar_GetDirection);
		b.Scrollbar_SetDirection             = FNK_GUARDED_BINDING(Funke_Scrollbar_SetDirection);
		b.Scrollbar_GetIsReadOnly            = FNK_GUARDED_BINDING(Funke_Scrollbar_GetIsReadOnly);
		b.Scrollbar_SetIsReadOnly            = FNK_GUARDED_BINDING(Funke_Scrollbar_SetIsReadOnly);
		b.Scrollbar_GetHandleEntity          = FNK_GUARDED_BINDING(Funke_Scrollbar_GetHandleEntity);
		b.Scrollbar_SetHandleEntity          = FNK_GUARDED_BINDING(Funke_Scrollbar_SetHandleEntity);
		b.Scrollbar_GetValueChangedThisFrame = FNK_GUARDED_BINDING(Funke_Scrollbar_GetValueChangedThisFrame);
		b.Scrollbar_MarkValueObserved        = FNK_GUARDED_BINDING(Funke_Scrollbar_MarkValueObserved);
		b.Scrollbar_GetNormalColor   = FNK_GUARDED_BINDING(Funke_Scrollbar_GetNormalColor);
		b.Scrollbar_SetNormalColor   = FNK_GUARDED_BINDING(Funke_Scrollbar_SetNormalColor);
		b.Scrollbar_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetHoveredColor);
		b.Scrollbar_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetHoveredColor);
		b.Scrollbar_GetPressedColor  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetPressedColor);
		b.Scrollbar_SetPressedColor  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetPressedColor);
		b.Scrollbar_GetDisabledColor = FNK_GUARDED_BINDING(Funke_Scrollbar_GetDisabledColor);
		b.Scrollbar_SetDisabledColor = FNK_GUARDED_BINDING(Funke_Scrollbar_SetDisabledColor);
		b.Scrollbar_GetFocusedColor  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetFocusedColor);
		b.Scrollbar_SetFocusedColor  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetFocusedColor);
		b.Scrollbar_GetTransitionMode = FNK_GUARDED_BINDING(Funke_Scrollbar_GetTransitionMode);
		b.Scrollbar_SetTransitionMode = FNK_GUARDED_BINDING(Funke_Scrollbar_SetTransitionMode);
		b.Scrollbar_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_Scrollbar_GetNormalSprite);
		b.Scrollbar_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_Scrollbar_SetNormalSprite);
		b.Scrollbar_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetHoveredSprite);
		b.Scrollbar_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetHoveredSprite);
		b.Scrollbar_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetPressedSprite);
		b.Scrollbar_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetPressedSprite);
		b.Scrollbar_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_Scrollbar_GetDisabledSprite);
		b.Scrollbar_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_Scrollbar_SetDisabledSprite);
		b.Scrollbar_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Scrollbar_GetFocusedSprite);
		b.Scrollbar_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Scrollbar_SetFocusedSprite);

		// ScrollRect
		b.ScrollRect_GetContent                       = FNK_GUARDED_BINDING(Funke_ScrollRect_GetContent);
		b.ScrollRect_SetContent                       = FNK_GUARDED_BINDING(Funke_ScrollRect_SetContent);
		b.ScrollRect_GetViewport                      = FNK_GUARDED_BINDING(Funke_ScrollRect_GetViewport);
		b.ScrollRect_SetViewport                      = FNK_GUARDED_BINDING(Funke_ScrollRect_SetViewport);
		b.ScrollRect_GetHorizontal                    = FNK_GUARDED_BINDING(Funke_ScrollRect_GetHorizontal);
		b.ScrollRect_SetHorizontal                    = FNK_GUARDED_BINDING(Funke_ScrollRect_SetHorizontal);
		b.ScrollRect_GetVertical                      = FNK_GUARDED_BINDING(Funke_ScrollRect_GetVertical);
		b.ScrollRect_SetVertical                      = FNK_GUARDED_BINDING(Funke_ScrollRect_SetVertical);
		b.ScrollRect_GetMovementType                  = FNK_GUARDED_BINDING(Funke_ScrollRect_GetMovementType);
		b.ScrollRect_SetMovementType                  = FNK_GUARDED_BINDING(Funke_ScrollRect_SetMovementType);
		b.ScrollRect_GetElasticity                    = FNK_GUARDED_BINDING(Funke_ScrollRect_GetElasticity);
		b.ScrollRect_SetElasticity                    = FNK_GUARDED_BINDING(Funke_ScrollRect_SetElasticity);
		b.ScrollRect_GetInertia                       = FNK_GUARDED_BINDING(Funke_ScrollRect_GetInertia);
		b.ScrollRect_SetInertia                       = FNK_GUARDED_BINDING(Funke_ScrollRect_SetInertia);
		b.ScrollRect_GetDecelerationRate              = FNK_GUARDED_BINDING(Funke_ScrollRect_GetDecelerationRate);
		b.ScrollRect_SetDecelerationRate              = FNK_GUARDED_BINDING(Funke_ScrollRect_SetDecelerationRate);
		b.ScrollRect_GetScrollSensitivity             = FNK_GUARDED_BINDING(Funke_ScrollRect_GetScrollSensitivity);
		b.ScrollRect_SetScrollSensitivity             = FNK_GUARDED_BINDING(Funke_ScrollRect_SetScrollSensitivity);
		b.ScrollRect_GetHorizontalScrollbar           = FNK_GUARDED_BINDING(Funke_ScrollRect_GetHorizontalScrollbar);
		b.ScrollRect_SetHorizontalScrollbar           = FNK_GUARDED_BINDING(Funke_ScrollRect_SetHorizontalScrollbar);
		b.ScrollRect_GetVerticalScrollbar             = FNK_GUARDED_BINDING(Funke_ScrollRect_GetVerticalScrollbar);
		b.ScrollRect_SetVerticalScrollbar             = FNK_GUARDED_BINDING(Funke_ScrollRect_SetVerticalScrollbar);
		b.ScrollRect_GetHorizontalScrollbarVisibility = FNK_GUARDED_BINDING(Funke_ScrollRect_GetHorizontalScrollbarVisibility);
		b.ScrollRect_SetHorizontalScrollbarVisibility = FNK_GUARDED_BINDING(Funke_ScrollRect_SetHorizontalScrollbarVisibility);
		b.ScrollRect_GetVerticalScrollbarVisibility   = FNK_GUARDED_BINDING(Funke_ScrollRect_GetVerticalScrollbarVisibility);
		b.ScrollRect_SetVerticalScrollbarVisibility   = FNK_GUARDED_BINDING(Funke_ScrollRect_SetVerticalScrollbarVisibility);
		b.ScrollRect_GetHorizontalScrollbarSpacing    = FNK_GUARDED_BINDING(Funke_ScrollRect_GetHorizontalScrollbarSpacing);
		b.ScrollRect_SetHorizontalScrollbarSpacing    = FNK_GUARDED_BINDING(Funke_ScrollRect_SetHorizontalScrollbarSpacing);
		b.ScrollRect_GetVerticalScrollbarSpacing      = FNK_GUARDED_BINDING(Funke_ScrollRect_GetVerticalScrollbarSpacing);
		b.ScrollRect_SetVerticalScrollbarSpacing      = FNK_GUARDED_BINDING(Funke_ScrollRect_SetVerticalScrollbarSpacing);
		b.ScrollRect_GetNormalizedPosition            = FNK_GUARDED_BINDING(Funke_ScrollRect_GetNormalizedPosition);
		b.ScrollRect_SetNormalizedPosition            = FNK_GUARDED_BINDING(Funke_ScrollRect_SetNormalizedPosition);
		b.ScrollRect_GetValueChangedThisFrame         = FNK_GUARDED_BINDING(Funke_ScrollRect_GetValueChangedThisFrame);
		b.ScrollRect_MarkValueObserved                = FNK_GUARDED_BINDING(Funke_ScrollRect_MarkValueObserved);

		// Mask
		b.Mask_GetShowMaskGraphic = FNK_GUARDED_BINDING(Funke_Mask_GetShowMaskGraphic);
		b.Mask_SetShowMaskGraphic = FNK_GUARDED_BINDING(Funke_Mask_SetShowMaskGraphic);

		// CircularSlider
		b.CircularSlider_GetValue                 = FNK_GUARDED_BINDING(Funke_CircularSlider_GetValue);
		b.CircularSlider_SetValue                 = FNK_GUARDED_BINDING(Funke_CircularSlider_SetValue);
		b.CircularSlider_GetMinValue              = FNK_GUARDED_BINDING(Funke_CircularSlider_GetMinValue);
		b.CircularSlider_SetMinValue              = FNK_GUARDED_BINDING(Funke_CircularSlider_SetMinValue);
		b.CircularSlider_GetMaxValue              = FNK_GUARDED_BINDING(Funke_CircularSlider_GetMaxValue);
		b.CircularSlider_SetMaxValue              = FNK_GUARDED_BINDING(Funke_CircularSlider_SetMaxValue);
		b.CircularSlider_GetWholeNumbers          = FNK_GUARDED_BINDING(Funke_CircularSlider_GetWholeNumbers);
		b.CircularSlider_SetWholeNumbers          = FNK_GUARDED_BINDING(Funke_CircularSlider_SetWholeNumbers);
		b.CircularSlider_GetIsReadOnly            = FNK_GUARDED_BINDING(Funke_CircularSlider_GetIsReadOnly);
		b.CircularSlider_SetIsReadOnly            = FNK_GUARDED_BINDING(Funke_CircularSlider_SetIsReadOnly);
		b.CircularSlider_GetStartAngleDegrees     = FNK_GUARDED_BINDING(Funke_CircularSlider_GetStartAngleDegrees);
		b.CircularSlider_SetStartAngleDegrees     = FNK_GUARDED_BINDING(Funke_CircularSlider_SetStartAngleDegrees);
		b.CircularSlider_GetSweepDegrees          = FNK_GUARDED_BINDING(Funke_CircularSlider_GetSweepDegrees);
		b.CircularSlider_SetSweepDegrees          = FNK_GUARDED_BINDING(Funke_CircularSlider_SetSweepDegrees);
		b.CircularSlider_GetClockwise             = FNK_GUARDED_BINDING(Funke_CircularSlider_GetClockwise);
		b.CircularSlider_SetClockwise             = FNK_GUARDED_BINDING(Funke_CircularSlider_SetClockwise);
		b.CircularSlider_GetRingThickness         = FNK_GUARDED_BINDING(Funke_CircularSlider_GetRingThickness);
		b.CircularSlider_SetRingThickness         = FNK_GUARDED_BINDING(Funke_CircularSlider_SetRingThickness);
		b.CircularSlider_GetRingSegments          = FNK_GUARDED_BINDING(Funke_CircularSlider_GetRingSegments);
		b.CircularSlider_SetRingSegments          = FNK_GUARDED_BINDING(Funke_CircularSlider_SetRingSegments);
		b.CircularSlider_GetBackgroundColor       = FNK_GUARDED_BINDING(Funke_CircularSlider_GetBackgroundColor);
		b.CircularSlider_SetBackgroundColor       = FNK_GUARDED_BINDING(Funke_CircularSlider_SetBackgroundColor);
		b.CircularSlider_GetFillColor             = FNK_GUARDED_BINDING(Funke_CircularSlider_GetFillColor);
		b.CircularSlider_SetFillColor             = FNK_GUARDED_BINDING(Funke_CircularSlider_SetFillColor);
		b.CircularSlider_GetHandleEntity          = FNK_GUARDED_BINDING(Funke_CircularSlider_GetHandleEntity);
		b.CircularSlider_SetHandleEntity          = FNK_GUARDED_BINDING(Funke_CircularSlider_SetHandleEntity);
		b.CircularSlider_GetValueChangedThisFrame = FNK_GUARDED_BINDING(Funke_CircularSlider_GetValueChangedThisFrame);
		b.CircularSlider_MarkValueObserved        = FNK_GUARDED_BINDING(Funke_CircularSlider_MarkValueObserved);
		b.CircularSlider_GetNormalColor   = FNK_GUARDED_BINDING(Funke_CircularSlider_GetNormalColor);
		b.CircularSlider_SetNormalColor   = FNK_GUARDED_BINDING(Funke_CircularSlider_SetNormalColor);
		b.CircularSlider_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_CircularSlider_GetHoveredColor);
		b.CircularSlider_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_CircularSlider_SetHoveredColor);
		b.CircularSlider_GetPressedColor  = FNK_GUARDED_BINDING(Funke_CircularSlider_GetPressedColor);
		b.CircularSlider_SetPressedColor  = FNK_GUARDED_BINDING(Funke_CircularSlider_SetPressedColor);
		b.CircularSlider_GetDisabledColor = FNK_GUARDED_BINDING(Funke_CircularSlider_GetDisabledColor);
		b.CircularSlider_SetDisabledColor = FNK_GUARDED_BINDING(Funke_CircularSlider_SetDisabledColor);
		b.CircularSlider_GetFocusedColor  = FNK_GUARDED_BINDING(Funke_CircularSlider_GetFocusedColor);
		b.CircularSlider_SetFocusedColor  = FNK_GUARDED_BINDING(Funke_CircularSlider_SetFocusedColor);
		b.CircularSlider_GetTransitionMode = FNK_GUARDED_BINDING(Funke_CircularSlider_GetTransitionMode);
		b.CircularSlider_SetTransitionMode = FNK_GUARDED_BINDING(Funke_CircularSlider_SetTransitionMode);
		b.CircularSlider_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_CircularSlider_GetNormalSprite);
		b.CircularSlider_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_CircularSlider_SetNormalSprite);
		b.CircularSlider_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_CircularSlider_GetHoveredSprite);
		b.CircularSlider_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_CircularSlider_SetHoveredSprite);
		b.CircularSlider_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_CircularSlider_GetPressedSprite);
		b.CircularSlider_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_CircularSlider_SetPressedSprite);
		b.CircularSlider_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_CircularSlider_GetDisabledSprite);
		b.CircularSlider_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_CircularSlider_SetDisabledSprite);
		b.CircularSlider_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_CircularSlider_GetFocusedSprite);
		b.CircularSlider_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_CircularSlider_SetFocusedSprite);

		// HorizontalLayoutGroup
		b.HorizontalLayoutGroup_GetPaddingLeft            = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetPaddingLeft);
		b.HorizontalLayoutGroup_SetPaddingLeft            = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetPaddingLeft);
		b.HorizontalLayoutGroup_GetPaddingRight           = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetPaddingRight);
		b.HorizontalLayoutGroup_SetPaddingRight           = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetPaddingRight);
		b.HorizontalLayoutGroup_GetPaddingTop             = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetPaddingTop);
		b.HorizontalLayoutGroup_SetPaddingTop             = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetPaddingTop);
		b.HorizontalLayoutGroup_GetPaddingBottom          = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetPaddingBottom);
		b.HorizontalLayoutGroup_SetPaddingBottom          = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetPaddingBottom);
		b.HorizontalLayoutGroup_GetSpacing                = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetSpacing);
		b.HorizontalLayoutGroup_SetSpacing                = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetSpacing);
		b.HorizontalLayoutGroup_GetChildAlignment         = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetChildAlignment);
		b.HorizontalLayoutGroup_SetChildAlignment         = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetChildAlignment);
		b.HorizontalLayoutGroup_GetReverseArrangement     = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetReverseArrangement);
		b.HorizontalLayoutGroup_SetReverseArrangement     = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetReverseArrangement);
		b.HorizontalLayoutGroup_GetControlChildWidth      = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetControlChildWidth);
		b.HorizontalLayoutGroup_SetControlChildWidth      = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetControlChildWidth);
		b.HorizontalLayoutGroup_GetControlChildHeight     = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetControlChildHeight);
		b.HorizontalLayoutGroup_SetControlChildHeight     = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetControlChildHeight);
		b.HorizontalLayoutGroup_GetUseChildScaleWidth     = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetUseChildScaleWidth);
		b.HorizontalLayoutGroup_SetUseChildScaleWidth     = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetUseChildScaleWidth);
		b.HorizontalLayoutGroup_GetUseChildScaleHeight    = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetUseChildScaleHeight);
		b.HorizontalLayoutGroup_SetUseChildScaleHeight    = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetUseChildScaleHeight);
		b.HorizontalLayoutGroup_GetChildForceExpandWidth  = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetChildForceExpandWidth);
		b.HorizontalLayoutGroup_SetChildForceExpandWidth  = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetChildForceExpandWidth);
		b.HorizontalLayoutGroup_GetChildForceExpandHeight = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_GetChildForceExpandHeight);
		b.HorizontalLayoutGroup_SetChildForceExpandHeight = FNK_GUARDED_BINDING(Funke_HorizontalLayoutGroup_SetChildForceExpandHeight);

		// VerticalLayoutGroup
		b.VerticalLayoutGroup_GetPaddingLeft            = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetPaddingLeft);
		b.VerticalLayoutGroup_SetPaddingLeft            = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetPaddingLeft);
		b.VerticalLayoutGroup_GetPaddingRight           = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetPaddingRight);
		b.VerticalLayoutGroup_SetPaddingRight           = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetPaddingRight);
		b.VerticalLayoutGroup_GetPaddingTop             = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetPaddingTop);
		b.VerticalLayoutGroup_SetPaddingTop             = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetPaddingTop);
		b.VerticalLayoutGroup_GetPaddingBottom          = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetPaddingBottom);
		b.VerticalLayoutGroup_SetPaddingBottom          = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetPaddingBottom);
		b.VerticalLayoutGroup_GetSpacing                = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetSpacing);
		b.VerticalLayoutGroup_SetSpacing                = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetSpacing);
		b.VerticalLayoutGroup_GetChildAlignment         = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetChildAlignment);
		b.VerticalLayoutGroup_SetChildAlignment         = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetChildAlignment);
		b.VerticalLayoutGroup_GetReverseArrangement     = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetReverseArrangement);
		b.VerticalLayoutGroup_SetReverseArrangement     = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetReverseArrangement);
		b.VerticalLayoutGroup_GetControlChildWidth      = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetControlChildWidth);
		b.VerticalLayoutGroup_SetControlChildWidth      = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetControlChildWidth);
		b.VerticalLayoutGroup_GetControlChildHeight     = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetControlChildHeight);
		b.VerticalLayoutGroup_SetControlChildHeight     = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetControlChildHeight);
		b.VerticalLayoutGroup_GetUseChildScaleWidth     = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetUseChildScaleWidth);
		b.VerticalLayoutGroup_SetUseChildScaleWidth     = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetUseChildScaleWidth);
		b.VerticalLayoutGroup_GetUseChildScaleHeight    = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetUseChildScaleHeight);
		b.VerticalLayoutGroup_SetUseChildScaleHeight    = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetUseChildScaleHeight);
		b.VerticalLayoutGroup_GetChildForceExpandWidth  = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetChildForceExpandWidth);
		b.VerticalLayoutGroup_SetChildForceExpandWidth  = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetChildForceExpandWidth);
		b.VerticalLayoutGroup_GetChildForceExpandHeight = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_GetChildForceExpandHeight);
		b.VerticalLayoutGroup_SetChildForceExpandHeight = FNK_GUARDED_BINDING(Funke_VerticalLayoutGroup_SetChildForceExpandHeight);

		// GridLayoutGroup
		b.GridLayoutGroup_GetPaddingLeft     = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetPaddingLeft);
		b.GridLayoutGroup_SetPaddingLeft     = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetPaddingLeft);
		b.GridLayoutGroup_GetPaddingRight    = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetPaddingRight);
		b.GridLayoutGroup_SetPaddingRight    = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetPaddingRight);
		b.GridLayoutGroup_GetPaddingTop      = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetPaddingTop);
		b.GridLayoutGroup_SetPaddingTop      = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetPaddingTop);
		b.GridLayoutGroup_GetPaddingBottom   = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetPaddingBottom);
		b.GridLayoutGroup_SetPaddingBottom   = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetPaddingBottom);
		b.GridLayoutGroup_GetCellSize        = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetCellSize);
		b.GridLayoutGroup_SetCellSize        = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetCellSize);
		b.GridLayoutGroup_GetSpacing         = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetSpacing);
		b.GridLayoutGroup_SetSpacing         = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetSpacing);
		b.GridLayoutGroup_GetStartCorner     = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetStartCorner);
		b.GridLayoutGroup_SetStartCorner     = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetStartCorner);
		b.GridLayoutGroup_GetStartAxis       = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetStartAxis);
		b.GridLayoutGroup_SetStartAxis       = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetStartAxis);
		b.GridLayoutGroup_GetChildAlignment  = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetChildAlignment);
		b.GridLayoutGroup_SetChildAlignment  = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetChildAlignment);
		b.GridLayoutGroup_GetConstraint      = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetConstraint);
		b.GridLayoutGroup_SetConstraint      = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetConstraint);
		b.GridLayoutGroup_GetConstraintCount = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetConstraintCount);
		b.GridLayoutGroup_SetConstraintCount = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetConstraintCount);
		b.GridLayoutGroup_GetReverse         = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_GetReverse);
		b.GridLayoutGroup_SetReverse         = FNK_GUARDED_BINDING(Funke_GridLayoutGroup_SetReverse);

		// ContentSizeFitter
		b.ContentSizeFitter_GetHorizontalFit  = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_GetHorizontalFit);
		b.ContentSizeFitter_SetHorizontalFit  = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_SetHorizontalFit);
		b.ContentSizeFitter_GetVerticalFit    = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_GetVerticalFit);
		b.ContentSizeFitter_SetVerticalFit    = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_SetVerticalFit);
		b.ContentSizeFitter_GetPaddingLeft    = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_GetPaddingLeft);
		b.ContentSizeFitter_SetPaddingLeft    = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_SetPaddingLeft);
		b.ContentSizeFitter_GetPaddingRight   = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_GetPaddingRight);
		b.ContentSizeFitter_SetPaddingRight   = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_SetPaddingRight);
		b.ContentSizeFitter_GetPaddingTop     = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_GetPaddingTop);
		b.ContentSizeFitter_SetPaddingTop     = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_SetPaddingTop);
		b.ContentSizeFitter_GetPaddingBottom  = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_GetPaddingBottom);
		b.ContentSizeFitter_SetPaddingBottom  = FNK_GUARDED_BINDING(Funke_ContentSizeFitter_SetPaddingBottom);

		// WidthConstraint
		b.WidthConstraint_GetMinWidth = FNK_GUARDED_BINDING(Funke_WidthConstraint_GetMinWidth);
		b.WidthConstraint_SetMinWidth = FNK_GUARDED_BINDING(Funke_WidthConstraint_SetMinWidth);
		b.WidthConstraint_GetMaxWidth = FNK_GUARDED_BINDING(Funke_WidthConstraint_GetMaxWidth);
		b.WidthConstraint_SetMaxWidth = FNK_GUARDED_BINDING(Funke_WidthConstraint_SetMaxWidth);
	}
} // namespace Funke
