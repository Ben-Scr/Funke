#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/UI/ButtonComponent.hpp"
#include "Components/UI/DropdownComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/InteractableComponent.hpp"
#include "Components/UI/SliderComponent.hpp"
#include "Components/UI/ToggleComponent.hpp"
#include "Graphics/TextureManager.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

	// ── UI: Interactable ────────────────────────────────────────────────

	static int Funke_Interactable_GetInteractable(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.Interactable ? 1 : 0;
	}
	static void Funke_Interactable_SetInteractable(uint64_t entityID, int value) {
		GET_COMPONENT(InteractableComponent, entityID, );
		comp.Interactable = value != 0;
	}
	static int Funke_Interactable_GetIsHovered(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.IsHovered ? 1 : 0;
	}
	static int Funke_Interactable_GetIsClicked(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.IsClicked ? 1 : 0;
	}
	static int Funke_Interactable_GetIsPressed(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.IsPressed ? 1 : 0;
	}
	static int Funke_Interactable_GetIsMouseDown(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.IsMouseDown ? 1 : 0;
	}
	static int Funke_Interactable_GetIsMouseUp(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.IsMouseUp ? 1 : 0;
	}
	static int Funke_Interactable_GetFocusable(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.Focusable ? 1 : 0;
	}
	static void Funke_Interactable_SetFocusable(uint64_t entityID, int value) {
		GET_COMPONENT(InteractableComponent, entityID, );
		comp.Focusable = value != 0;
		// When opting out at runtime, drop any leftover focus state so
		// the next UIFocusSystem tick doesn't see a stale "I'm focused"
		// flag on a non-focusable widget.
		if (!comp.Focusable) {
			comp.IsFocused = false;
		}
	}
	static int Funke_Interactable_GetIsFocused(uint64_t entityID) {
		GET_COMPONENT(InteractableComponent, entityID, 0);
		return comp.IsFocused ? 1 : 0;
	}
	static void Funke_Interactable_SetIsFocused(uint64_t entityID, int value) {
		GET_COMPONENT(InteractableComponent, entityID, );
		// Programmatic focus is honoured for one frame. UIFocusSystem
		// reconciles next tick — if the widget isn't Focusable, the
		// flag will be cleared and IsFocused will drop back to false.
		comp.IsFocused = (value != 0);
	}

	// ── UI: state-color bindings (Button / Toggle / Slider / InputField / Dropdown) ──

	#define WIDGET_COLOR_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static void GETTER(uint64_t entityID, float* r, float* g, float* b, float* a) { \
			GET_COMPONENT(COMP, entityID, (void)(*r = 1, *g = 1, *b = 1, *a = 1)); \
			*r = comp.MEMBER.r; *g = comp.MEMBER.g; *b = comp.MEMBER.b; *a = comp.MEMBER.a; \
		} \
		static void SETTER(uint64_t entityID, float r, float g, float b, float a) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = Color{ r, g, b, a }; \
		}

	WIDGET_COLOR_BINDING(ButtonComponent, NormalColor,   Funke_Button_GetNormalColor,   Funke_Button_SetNormalColor)
	WIDGET_COLOR_BINDING(ButtonComponent, HoveredColor,  Funke_Button_GetHoveredColor,  Funke_Button_SetHoveredColor)
	WIDGET_COLOR_BINDING(ButtonComponent, PressedColor,  Funke_Button_GetPressedColor,  Funke_Button_SetPressedColor)
	WIDGET_COLOR_BINDING(ButtonComponent, DisabledColor, Funke_Button_GetDisabledColor, Funke_Button_SetDisabledColor)

	WIDGET_COLOR_BINDING(SliderComponent, NormalColor,   Funke_Slider_GetNormalColor,   Funke_Slider_SetNormalColor)
	WIDGET_COLOR_BINDING(SliderComponent, HoveredColor,  Funke_Slider_GetHoveredColor,  Funke_Slider_SetHoveredColor)
	WIDGET_COLOR_BINDING(SliderComponent, PressedColor,  Funke_Slider_GetPressedColor,  Funke_Slider_SetPressedColor)
	WIDGET_COLOR_BINDING(SliderComponent, DisabledColor, Funke_Slider_GetDisabledColor, Funke_Slider_SetDisabledColor)

	WIDGET_COLOR_BINDING(ToggleComponent, NormalColor,   Funke_Toggle_GetNormalColor,   Funke_Toggle_SetNormalColor)
	WIDGET_COLOR_BINDING(ToggleComponent, HoveredColor,  Funke_Toggle_GetHoveredColor,  Funke_Toggle_SetHoveredColor)
	WIDGET_COLOR_BINDING(ToggleComponent, PressedColor,  Funke_Toggle_GetPressedColor,  Funke_Toggle_SetPressedColor)
	WIDGET_COLOR_BINDING(ToggleComponent, DisabledColor, Funke_Toggle_GetDisabledColor, Funke_Toggle_SetDisabledColor)

	WIDGET_COLOR_BINDING(InputFieldComponent, NormalColor,   Funke_InputField_GetNormalColor,   Funke_InputField_SetNormalColor)
	WIDGET_COLOR_BINDING(InputFieldComponent, HoveredColor,  Funke_InputField_GetHoveredColor,  Funke_InputField_SetHoveredColor)
	WIDGET_COLOR_BINDING(InputFieldComponent, PressedColor,  Funke_InputField_GetPressedColor,  Funke_InputField_SetPressedColor)
	WIDGET_COLOR_BINDING(InputFieldComponent, DisabledColor, Funke_InputField_GetDisabledColor, Funke_InputField_SetDisabledColor)

	WIDGET_COLOR_BINDING(DropdownComponent, NormalColor,   Funke_Dropdown_GetNormalColor,   Funke_Dropdown_SetNormalColor)
	WIDGET_COLOR_BINDING(DropdownComponent, HoveredColor,  Funke_Dropdown_GetHoveredColor,  Funke_Dropdown_SetHoveredColor)
	WIDGET_COLOR_BINDING(DropdownComponent, PressedColor,  Funke_Dropdown_GetPressedColor,  Funke_Dropdown_SetPressedColor)
	WIDGET_COLOR_BINDING(DropdownComponent, DisabledColor, Funke_Dropdown_GetDisabledColor, Funke_Dropdown_SetDisabledColor)

	// Optional focus-state tint — alpha == 0 sentinel = "skip", so
	// scripts can read / write a fully-zeroed color to opt out of any
	// visual focus indicator without affecting navigation.
	WIDGET_COLOR_BINDING(ButtonComponent,    FocusedColor, Funke_Button_GetFocusedColor,    Funke_Button_SetFocusedColor)
	WIDGET_COLOR_BINDING(ToggleComponent,    FocusedColor, Funke_Toggle_GetFocusedColor,    Funke_Toggle_SetFocusedColor)
	WIDGET_COLOR_BINDING(SliderComponent,    FocusedColor, Funke_Slider_GetFocusedColor,    Funke_Slider_SetFocusedColor)
	WIDGET_COLOR_BINDING(InputFieldComponent,FocusedColor, Funke_InputField_GetFocusedColor,Funke_InputField_SetFocusedColor)
	WIDGET_COLOR_BINDING(DropdownComponent,  FocusedColor, Funke_Dropdown_GetFocusedColor,  Funke_Dropdown_SetFocusedColor)
	#undef WIDGET_COLOR_BINDING

	// ── UI: TransitionMode + per-state sprite UUIDs ─────────────────

	#define WIDGET_TRANSITIONMODE_BINDING(COMP, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return static_cast<int>(comp.TransitionMode); \
		} \
		static void SETTER(uint64_t entityID, int mode) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.TransitionMode = static_cast<UITransitionMode>(mode); \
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

	WIDGET_TRANSITIONMODE_BINDING(ButtonComponent,    Funke_Button_GetTransitionMode,    Funke_Button_SetTransitionMode)
	WIDGET_TRANSITIONMODE_BINDING(ToggleComponent,    Funke_Toggle_GetTransitionMode,    Funke_Toggle_SetTransitionMode)
	WIDGET_TRANSITIONMODE_BINDING(SliderComponent,    Funke_Slider_GetTransitionMode,    Funke_Slider_SetTransitionMode)
	WIDGET_TRANSITIONMODE_BINDING(InputFieldComponent,Funke_InputField_GetTransitionMode,Funke_InputField_SetTransitionMode)
	WIDGET_TRANSITIONMODE_BINDING(DropdownComponent,  Funke_Dropdown_GetTransitionMode,  Funke_Dropdown_SetTransitionMode)

	WIDGET_SPRITE_BINDING(ButtonComponent, NormalSprite,   Funke_Button_GetNormalSprite,   Funke_Button_SetNormalSprite)
	WIDGET_SPRITE_BINDING(ButtonComponent, HoveredSprite,  Funke_Button_GetHoveredSprite,  Funke_Button_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(ButtonComponent, PressedSprite,  Funke_Button_GetPressedSprite,  Funke_Button_SetPressedSprite)
	WIDGET_SPRITE_BINDING(ButtonComponent, DisabledSprite, Funke_Button_GetDisabledSprite, Funke_Button_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(ButtonComponent, FocusedSprite,  Funke_Button_GetFocusedSprite,  Funke_Button_SetFocusedSprite)

	WIDGET_SPRITE_BINDING(ToggleComponent, NormalSprite,   Funke_Toggle_GetNormalSprite,   Funke_Toggle_SetNormalSprite)
	WIDGET_SPRITE_BINDING(ToggleComponent, HoveredSprite,  Funke_Toggle_GetHoveredSprite,  Funke_Toggle_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(ToggleComponent, PressedSprite,  Funke_Toggle_GetPressedSprite,  Funke_Toggle_SetPressedSprite)
	WIDGET_SPRITE_BINDING(ToggleComponent, DisabledSprite, Funke_Toggle_GetDisabledSprite, Funke_Toggle_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(ToggleComponent, FocusedSprite,  Funke_Toggle_GetFocusedSprite,  Funke_Toggle_SetFocusedSprite)

	WIDGET_SPRITE_BINDING(SliderComponent, NormalSprite,   Funke_Slider_GetNormalSprite,   Funke_Slider_SetNormalSprite)
	WIDGET_SPRITE_BINDING(SliderComponent, HoveredSprite,  Funke_Slider_GetHoveredSprite,  Funke_Slider_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(SliderComponent, PressedSprite,  Funke_Slider_GetPressedSprite,  Funke_Slider_SetPressedSprite)
	WIDGET_SPRITE_BINDING(SliderComponent, DisabledSprite, Funke_Slider_GetDisabledSprite, Funke_Slider_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(SliderComponent, FocusedSprite,  Funke_Slider_GetFocusedSprite,  Funke_Slider_SetFocusedSprite)

	WIDGET_SPRITE_BINDING(InputFieldComponent, NormalSprite,   Funke_InputField_GetNormalSprite,   Funke_InputField_SetNormalSprite)
	WIDGET_SPRITE_BINDING(InputFieldComponent, HoveredSprite,  Funke_InputField_GetHoveredSprite,  Funke_InputField_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(InputFieldComponent, PressedSprite,  Funke_InputField_GetPressedSprite,  Funke_InputField_SetPressedSprite)
	WIDGET_SPRITE_BINDING(InputFieldComponent, DisabledSprite, Funke_InputField_GetDisabledSprite, Funke_InputField_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(InputFieldComponent, FocusedSprite,  Funke_InputField_GetFocusedSprite,  Funke_InputField_SetFocusedSprite)

	WIDGET_SPRITE_BINDING(DropdownComponent, NormalSprite,   Funke_Dropdown_GetNormalSprite,   Funke_Dropdown_SetNormalSprite)
	WIDGET_SPRITE_BINDING(DropdownComponent, HoveredSprite,  Funke_Dropdown_GetHoveredSprite,  Funke_Dropdown_SetHoveredSprite)
	WIDGET_SPRITE_BINDING(DropdownComponent, PressedSprite,  Funke_Dropdown_GetPressedSprite,  Funke_Dropdown_SetPressedSprite)
	WIDGET_SPRITE_BINDING(DropdownComponent, DisabledSprite, Funke_Dropdown_GetDisabledSprite, Funke_Dropdown_SetDisabledSprite)
	WIDGET_SPRITE_BINDING(DropdownComponent, FocusedSprite,  Funke_Dropdown_GetFocusedSprite,  Funke_Dropdown_SetFocusedSprite)
	#undef WIDGET_TRANSITIONMODE_BINDING
	#undef WIDGET_SPRITE_BINDING

	// ── UI: IsReadOnly + entity-ref + popup-option-color bindings ──
	// Entity-ref fields marshal as persistent UUID so refs survive scene reload.
	#define WIDGET_BOOL_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static int GETTER(uint64_t entityID) { \
			GET_COMPONENT(COMP, entityID, 0); \
			return comp.MEMBER ? 1 : 0; \
		} \
		static void SETTER(uint64_t entityID, int value) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = (value != 0); \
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

	WIDGET_BOOL_BINDING(ToggleComponent,   IsReadOnly, Funke_Toggle_GetIsReadOnly,   Funke_Toggle_SetIsReadOnly)
	WIDGET_BOOL_BINDING(SliderComponent,   IsReadOnly, Funke_Slider_GetIsReadOnly,   Funke_Slider_SetIsReadOnly)
	WIDGET_BOOL_BINDING(DropdownComponent, IsReadOnly, Funke_Dropdown_GetIsReadOnly, Funke_Dropdown_SetIsReadOnly)

	WIDGET_ENTITYREF_BINDING(ButtonComponent,     TargetGraphic,    Funke_Button_GetTargetGraphic,        Funke_Button_SetTargetGraphic)
	WIDGET_ENTITYREF_BINDING(SliderComponent,     FillEntity,       Funke_Slider_GetFillEntity,           Funke_Slider_SetFillEntity)
	WIDGET_ENTITYREF_BINDING(SliderComponent,     HandleEntity,     Funke_Slider_GetHandleEntity,         Funke_Slider_SetHandleEntity)
	WIDGET_ENTITYREF_BINDING(SliderComponent,     BackgroundEntity, Funke_Slider_GetBackgroundEntity,     Funke_Slider_SetBackgroundEntity)
	WIDGET_ENTITYREF_BINDING(ToggleComponent,     CheckmarkEntity,  Funke_Toggle_GetCheckmarkEntity,      Funke_Toggle_SetCheckmarkEntity)
	WIDGET_ENTITYREF_BINDING(InputFieldComponent, TextEntity,       Funke_InputField_GetTextEntity,       Funke_InputField_SetTextEntity)
	WIDGET_ENTITYREF_BINDING(InputFieldComponent, VerticalScrollbarEntity, Funke_InputField_GetVerticalScrollbarEntity, Funke_InputField_SetVerticalScrollbarEntity)
	WIDGET_ENTITYREF_BINDING(DropdownComponent,   LabelEntity,      Funke_Dropdown_GetLabelEntity,        Funke_Dropdown_SetLabelEntity)

	// New per-state popup option colors. Reuse the existing color
	// macro so the marshalling shape stays identical.
	#define WIDGET_COLOR_BINDING(COMP, MEMBER, GETTER, SETTER) \
		static void GETTER(uint64_t entityID, float* r, float* g, float* b, float* a) { \
			GET_COMPONENT(COMP, entityID, (void)(*r = 1, *g = 1, *b = 1, *a = 1)); \
			*r = comp.MEMBER.r; *g = comp.MEMBER.g; *b = comp.MEMBER.b; *a = comp.MEMBER.a; \
		} \
		static void SETTER(uint64_t entityID, float r, float g, float b, float a) { \
			GET_COMPONENT(COMP, entityID, ); \
			comp.MEMBER = Color{ r, g, b, a }; \
		}

	WIDGET_COLOR_BINDING(DropdownComponent, OptionNormalColor,    Funke_Dropdown_GetOptionNormalColor,    Funke_Dropdown_SetOptionNormalColor)
	WIDGET_COLOR_BINDING(DropdownComponent, OptionHoverColor,     Funke_Dropdown_GetOptionHoverColor,     Funke_Dropdown_SetOptionHoverColor)
	WIDGET_COLOR_BINDING(DropdownComponent, OptionPressedColor,   Funke_Dropdown_GetOptionPressedColor,   Funke_Dropdown_SetOptionPressedColor)
	WIDGET_COLOR_BINDING(DropdownComponent, OptionSelectedColor,  Funke_Dropdown_GetOptionSelectedColor,  Funke_Dropdown_SetOptionSelectedColor)
	WIDGET_COLOR_BINDING(DropdownComponent, PopupBackgroundColor, Funke_Dropdown_GetPopupBackgroundColor, Funke_Dropdown_SetPopupBackgroundColor)
	WIDGET_COLOR_BINDING(DropdownComponent, OptionTextColor,      Funke_Dropdown_GetOptionTextColor,      Funke_Dropdown_SetOptionTextColor)
	#undef WIDGET_COLOR_BINDING
	#undef WIDGET_BOOL_BINDING
	#undef WIDGET_ENTITYREF_BINDING

	// ── UI: Slider ──────────────────────────────────────────────────────

	static float Funke_Slider_GetValue(uint64_t entityID) {
		GET_COMPONENT(SliderComponent, entityID, 0.0f);
		return comp.Value;
	}
	static void Funke_Slider_SetValue(uint64_t entityID, float value) {
		GET_COMPONENT(SliderComponent, entityID, );
		comp.Value = std::clamp(value, std::min(comp.MinValue, comp.MaxValue), std::max(comp.MinValue, comp.MaxValue));
	}
	static float Funke_Slider_GetMinValue(uint64_t entityID) {
		GET_COMPONENT(SliderComponent, entityID, 0.0f);
		return comp.MinValue;
	}
	static void Funke_Slider_SetMinValue(uint64_t entityID, float value) {
		GET_COMPONENT(SliderComponent, entityID, );
		comp.MinValue = value;
	}
	static float Funke_Slider_GetMaxValue(uint64_t entityID) {
		GET_COMPONENT(SliderComponent, entityID, 1.0f);
		return comp.MaxValue;
	}
	static void Funke_Slider_SetMaxValue(uint64_t entityID, float value) {
		GET_COMPONENT(SliderComponent, entityID, );
		comp.MaxValue = value;
	}
	static int Funke_Slider_GetWholeNumbers(uint64_t entityID) {
		GET_COMPONENT(SliderComponent, entityID, 0);
		return comp.WholeNumbers ? 1 : 0;
	}
	static void Funke_Slider_SetWholeNumbers(uint64_t entityID, int value) {
		GET_COMPONENT(SliderComponent, entityID, );
		comp.WholeNumbers = value != 0;
	}
	static int Funke_Slider_GetValueChangedThisFrame(uint64_t entityID) {
		GET_COMPONENT(SliderComponent, entityID, 0);
		return comp.ValueChangedThisFrame ? 1 : 0;
	}
	// Prevents duplicate value-change notifications when C# SetValue runs before the tick diff.
	static void Funke_Slider_MarkValueObserved(uint64_t entityID) {
		GET_COMPONENT(SliderComponent, entityID, );
		comp.LastObservedValue = comp.Value;
		comp.ValueObserved = true;
	}

	// ── UI: Toggle ──────────────────────────────────────────────────────

	static int Funke_Toggle_GetIsOn(uint64_t entityID) {
		GET_COMPONENT(ToggleComponent, entityID, 0);
		return comp.IsOn ? 1 : 0;
	}
	static void Funke_Toggle_SetIsOn(uint64_t entityID, int value) {
		GET_COMPONENT(ToggleComponent, entityID, );
		comp.IsOn = value != 0;
	}
	static int Funke_Toggle_GetValueChangedThisFrame(uint64_t entityID) {
		GET_COMPONENT(ToggleComponent, entityID, 0);
		return comp.ValueChangedThisFrame ? 1 : 0;
	}
	// See Funke_Slider_MarkValueObserved — same role for Toggle.IsOn.
	static void Funke_Toggle_MarkIsOnObserved(uint64_t entityID) {
		GET_COMPONENT(ToggleComponent, entityID, );
		comp.LastObservedIsOn = comp.IsOn;
		comp.ValueObserved = true;
	}

	// ── UI: InputField ──────────────────────────────────────────────────

	static int Funke_InputField_GetTextBuffer(uint64_t entityID, char* outBuffer, int capacity) {
		GET_COMPONENT(InputFieldComponent, entityID, ScriptInterop::CopyStringToBuffer({}, outBuffer, capacity));
		return ScriptInterop::CopyStringToBuffer(comp.Text, outBuffer, capacity);
	}
	static void Funke_InputField_SetText(uint64_t entityID, const char* text) {
		GET_COMPONENT(InputFieldComponent, entityID, );
		comp.Text = text ? text : "";
	}
	static int Funke_InputField_GetPlaceholderTextBuffer(uint64_t entityID, char* outBuffer, int capacity) {
		GET_COMPONENT(InputFieldComponent, entityID, ScriptInterop::CopyStringToBuffer({}, outBuffer, capacity));
		return ScriptInterop::CopyStringToBuffer(comp.PlaceholderText, outBuffer, capacity);
	}
	static void Funke_InputField_SetPlaceholderText(uint64_t entityID, const char* text) {
		GET_COMPONENT(InputFieldComponent, entityID, );
		comp.PlaceholderText = text ? text : "";
	}
	static int Funke_InputField_GetIsFocused(uint64_t entityID) {
		GET_COMPONENT(InputFieldComponent, entityID, 0);
		return comp.IsFocused ? 1 : 0;
	}
	static void Funke_InputField_SetIsFocused(uint64_t entityID, int value) {
		GET_COMPONENT(InputFieldComponent, entityID, );
		comp.IsFocused = value != 0;
	}
	static int Funke_InputField_GetSubmittedThisFrame(uint64_t entityID) {
		GET_COMPONENT(InputFieldComponent, entityID, 0);
		return comp.SubmittedThisFrame ? 1 : 0;
	}
	static int Funke_InputField_GetCharacterLimit(uint64_t entityID) {
		GET_COMPONENT(InputFieldComponent, entityID, 0);
		return comp.CharacterLimit;
	}
	static void Funke_InputField_SetCharacterLimit(uint64_t entityID, int value) {
		GET_COMPONENT(InputFieldComponent, entityID, );
		comp.CharacterLimit = value;
	}
	static int Funke_InputField_GetMultiline(uint64_t entityID) {
		GET_COMPONENT(InputFieldComponent, entityID, 0);
		return comp.Multiline ? 1 : 0;
	}
	static void Funke_InputField_SetMultiline(uint64_t entityID, int value) {
		GET_COMPONENT(InputFieldComponent, entityID, );
		comp.Multiline = value != 0;
	}

	// ── UI: Dropdown ────────────────────────────────────────────────────

	static int Funke_Dropdown_GetSelectedIndex(uint64_t entityID) {
		GET_COMPONENT(DropdownComponent, entityID, 0);
		return comp.SelectedIndex;
	}
	static void Funke_Dropdown_SetSelectedIndex(uint64_t entityID, int value) {
		GET_COMPONENT(DropdownComponent, entityID, );
		comp.SelectedIndex = value;
	}
	static int Funke_Dropdown_GetIsOpen(uint64_t entityID) {
		GET_COMPONENT(DropdownComponent, entityID, 0);
		return comp.IsOpen ? 1 : 0;
	}
	static void Funke_Dropdown_SetIsOpen(uint64_t entityID, int value) {
		GET_COMPONENT(DropdownComponent, entityID, );
		comp.IsOpen = value != 0;
	}
	static int Funke_Dropdown_GetSelectionChangedThisFrame(uint64_t entityID) {
		GET_COMPONENT(DropdownComponent, entityID, 0);
		return comp.SelectionChangedThisFrame ? 1 : 0;
	}
	// See Funke_Slider_MarkValueObserved — same role for Dropdown.SelectedIndex.
	static void Funke_Dropdown_MarkSelectedIndexObserved(uint64_t entityID) {
		GET_COMPONENT(DropdownComponent, entityID, );
		comp.LastObservedSelectedIndex = comp.SelectedIndex;
		comp.SelectionObserved = true;
	}
	static int Funke_Dropdown_GetOptionCount(uint64_t entityID) {
		GET_COMPONENT(DropdownComponent, entityID, 0);
		return static_cast<int>(comp.Options.size());
	}
	static int Funke_Dropdown_GetOptionBuffer(uint64_t entityID, int index, char* outBuffer, int capacity) {
		GET_COMPONENT(DropdownComponent, entityID, ScriptInterop::CopyStringToBuffer({}, outBuffer, capacity));
		if (index < 0 || index >= static_cast<int>(comp.Options.size())) {
			return ScriptInterop::CopyStringToBuffer({}, outBuffer, capacity);
		}
		return ScriptInterop::CopyStringToBuffer(comp.Options[index], outBuffer, capacity);
	}
	static void Funke_Dropdown_SetOption(uint64_t entityID, int index, const char* text) {
		GET_COMPONENT(DropdownComponent, entityID, );
		if (index < 0 || index >= static_cast<int>(comp.Options.size())) return;
		comp.Options[index] = text ? text : "";
	}
	static void Funke_Dropdown_AddOption(uint64_t entityID, const char* text) {
		GET_COMPONENT(DropdownComponent, entityID, );
		comp.Options.emplace_back(text ? text : "");
	}
	static void Funke_Dropdown_RemoveOption(uint64_t entityID, int index) {
		GET_COMPONENT(DropdownComponent, entityID, );
		if (index < 0 || index >= static_cast<int>(comp.Options.size())) return;
		comp.Options.erase(comp.Options.begin() + index);
	}
	static void Funke_Dropdown_ClearOptions(uint64_t entityID) {
		GET_COMPONENT(DropdownComponent, entityID, );
		comp.Options.clear();
	}

	void ScriptBindingDetail::PopulateWidgetsBindings(NativeBindings& b) {
		b.Interactable_GetInteractable = FNK_GUARDED_BINDING(Funke_Interactable_GetInteractable);
		b.Interactable_SetInteractable = FNK_GUARDED_BINDING(Funke_Interactable_SetInteractable);
		b.Interactable_GetIsHovered    = FNK_GUARDED_BINDING(Funke_Interactable_GetIsHovered);
		b.Interactable_GetIsClicked    = FNK_GUARDED_BINDING(Funke_Interactable_GetIsClicked);
		b.Interactable_GetIsPressed    = FNK_GUARDED_BINDING(Funke_Interactable_GetIsPressed);
		b.Interactable_GetIsMouseDown  = FNK_GUARDED_BINDING(Funke_Interactable_GetIsMouseDown);
		b.Interactable_GetIsMouseUp    = FNK_GUARDED_BINDING(Funke_Interactable_GetIsMouseUp);
		b.Interactable_GetFocusable    = FNK_GUARDED_BINDING(Funke_Interactable_GetFocusable);
		b.Interactable_SetFocusable    = FNK_GUARDED_BINDING(Funke_Interactable_SetFocusable);
		b.Interactable_GetIsFocused    = FNK_GUARDED_BINDING(Funke_Interactable_GetIsFocused);
		b.Interactable_SetIsFocused    = FNK_GUARDED_BINDING(Funke_Interactable_SetIsFocused);

		b.Button_GetNormalColor   = FNK_GUARDED_BINDING(Funke_Button_GetNormalColor);
		b.Button_SetNormalColor   = FNK_GUARDED_BINDING(Funke_Button_SetNormalColor);
		b.Button_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_Button_GetHoveredColor);
		b.Button_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_Button_SetHoveredColor);
		b.Button_GetPressedColor  = FNK_GUARDED_BINDING(Funke_Button_GetPressedColor);
		b.Button_SetPressedColor  = FNK_GUARDED_BINDING(Funke_Button_SetPressedColor);
		b.Button_GetDisabledColor = FNK_GUARDED_BINDING(Funke_Button_GetDisabledColor);
		b.Button_SetDisabledColor = FNK_GUARDED_BINDING(Funke_Button_SetDisabledColor);

		b.Slider_GetValue                 = FNK_GUARDED_BINDING(Funke_Slider_GetValue);
		b.Slider_SetValue                 = FNK_GUARDED_BINDING(Funke_Slider_SetValue);
		b.Slider_GetMinValue              = FNK_GUARDED_BINDING(Funke_Slider_GetMinValue);
		b.Slider_SetMinValue              = FNK_GUARDED_BINDING(Funke_Slider_SetMinValue);
		b.Slider_GetMaxValue              = FNK_GUARDED_BINDING(Funke_Slider_GetMaxValue);
		b.Slider_SetMaxValue              = FNK_GUARDED_BINDING(Funke_Slider_SetMaxValue);
		b.Slider_GetWholeNumbers          = FNK_GUARDED_BINDING(Funke_Slider_GetWholeNumbers);
		b.Slider_SetWholeNumbers          = FNK_GUARDED_BINDING(Funke_Slider_SetWholeNumbers);
		b.Slider_GetValueChangedThisFrame = FNK_GUARDED_BINDING(Funke_Slider_GetValueChangedThisFrame);
		b.Slider_MarkValueObserved        = FNK_GUARDED_BINDING(Funke_Slider_MarkValueObserved);
		b.Slider_GetNormalColor   = FNK_GUARDED_BINDING(Funke_Slider_GetNormalColor);
		b.Slider_SetNormalColor   = FNK_GUARDED_BINDING(Funke_Slider_SetNormalColor);
		b.Slider_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_Slider_GetHoveredColor);
		b.Slider_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_Slider_SetHoveredColor);
		b.Slider_GetPressedColor  = FNK_GUARDED_BINDING(Funke_Slider_GetPressedColor);
		b.Slider_SetPressedColor  = FNK_GUARDED_BINDING(Funke_Slider_SetPressedColor);
		b.Slider_GetDisabledColor = FNK_GUARDED_BINDING(Funke_Slider_GetDisabledColor);
		b.Slider_SetDisabledColor = FNK_GUARDED_BINDING(Funke_Slider_SetDisabledColor);

		b.Toggle_GetIsOn                  = FNK_GUARDED_BINDING(Funke_Toggle_GetIsOn);
		b.Toggle_SetIsOn                  = FNK_GUARDED_BINDING(Funke_Toggle_SetIsOn);
		b.Toggle_GetValueChangedThisFrame = FNK_GUARDED_BINDING(Funke_Toggle_GetValueChangedThisFrame);
		b.Toggle_MarkIsOnObserved         = FNK_GUARDED_BINDING(Funke_Toggle_MarkIsOnObserved);
		b.Toggle_GetNormalColor   = FNK_GUARDED_BINDING(Funke_Toggle_GetNormalColor);
		b.Toggle_SetNormalColor   = FNK_GUARDED_BINDING(Funke_Toggle_SetNormalColor);
		b.Toggle_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_Toggle_GetHoveredColor);
		b.Toggle_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_Toggle_SetHoveredColor);
		b.Toggle_GetPressedColor  = FNK_GUARDED_BINDING(Funke_Toggle_GetPressedColor);
		b.Toggle_SetPressedColor  = FNK_GUARDED_BINDING(Funke_Toggle_SetPressedColor);
		b.Toggle_GetDisabledColor = FNK_GUARDED_BINDING(Funke_Toggle_GetDisabledColor);
		b.Toggle_SetDisabledColor = FNK_GUARDED_BINDING(Funke_Toggle_SetDisabledColor);

		b.InputField_GetTextBuffer            = FNK_GUARDED_BINDING(Funke_InputField_GetTextBuffer);
		b.InputField_SetText                  = FNK_GUARDED_BINDING(Funke_InputField_SetText);
		b.InputField_GetPlaceholderTextBuffer = FNK_GUARDED_BINDING(Funke_InputField_GetPlaceholderTextBuffer);
		b.InputField_SetPlaceholderText       = FNK_GUARDED_BINDING(Funke_InputField_SetPlaceholderText);
		b.InputField_GetIsFocused             = FNK_GUARDED_BINDING(Funke_InputField_GetIsFocused);
		b.InputField_SetIsFocused             = FNK_GUARDED_BINDING(Funke_InputField_SetIsFocused);
		b.InputField_GetSubmittedThisFrame    = FNK_GUARDED_BINDING(Funke_InputField_GetSubmittedThisFrame);
		b.InputField_GetCharacterLimit        = FNK_GUARDED_BINDING(Funke_InputField_GetCharacterLimit);
		b.InputField_SetCharacterLimit        = FNK_GUARDED_BINDING(Funke_InputField_SetCharacterLimit);
		b.InputField_GetMultiline             = FNK_GUARDED_BINDING(Funke_InputField_GetMultiline);
		b.InputField_SetMultiline             = FNK_GUARDED_BINDING(Funke_InputField_SetMultiline);
		b.InputField_GetVerticalScrollbarEntity = FNK_GUARDED_BINDING(Funke_InputField_GetVerticalScrollbarEntity);
		b.InputField_SetVerticalScrollbarEntity = FNK_GUARDED_BINDING(Funke_InputField_SetVerticalScrollbarEntity);
		b.InputField_GetNormalColor   = FNK_GUARDED_BINDING(Funke_InputField_GetNormalColor);
		b.InputField_SetNormalColor   = FNK_GUARDED_BINDING(Funke_InputField_SetNormalColor);
		b.InputField_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_InputField_GetHoveredColor);
		b.InputField_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_InputField_SetHoveredColor);
		b.InputField_GetPressedColor  = FNK_GUARDED_BINDING(Funke_InputField_GetPressedColor);
		b.InputField_SetPressedColor  = FNK_GUARDED_BINDING(Funke_InputField_SetPressedColor);
		b.InputField_GetDisabledColor = FNK_GUARDED_BINDING(Funke_InputField_GetDisabledColor);
		b.InputField_SetDisabledColor = FNK_GUARDED_BINDING(Funke_InputField_SetDisabledColor);

		b.Dropdown_GetSelectedIndex             = FNK_GUARDED_BINDING(Funke_Dropdown_GetSelectedIndex);
		b.Dropdown_SetSelectedIndex             = FNK_GUARDED_BINDING(Funke_Dropdown_SetSelectedIndex);
		b.Dropdown_GetIsOpen                    = FNK_GUARDED_BINDING(Funke_Dropdown_GetIsOpen);
		b.Dropdown_SetIsOpen                    = FNK_GUARDED_BINDING(Funke_Dropdown_SetIsOpen);
		b.Dropdown_GetSelectionChangedThisFrame = FNK_GUARDED_BINDING(Funke_Dropdown_GetSelectionChangedThisFrame);
		b.Dropdown_MarkSelectedIndexObserved    = FNK_GUARDED_BINDING(Funke_Dropdown_MarkSelectedIndexObserved);
		b.Dropdown_GetOptionCount               = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionCount);
		b.Dropdown_GetOptionBuffer              = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionBuffer);
		b.Dropdown_SetOption                    = FNK_GUARDED_BINDING(Funke_Dropdown_SetOption);
		b.Dropdown_AddOption                    = FNK_GUARDED_BINDING(Funke_Dropdown_AddOption);
		b.Dropdown_RemoveOption                 = FNK_GUARDED_BINDING(Funke_Dropdown_RemoveOption);
		b.Dropdown_ClearOptions                 = FNK_GUARDED_BINDING(Funke_Dropdown_ClearOptions);
		b.Dropdown_GetNormalColor   = FNK_GUARDED_BINDING(Funke_Dropdown_GetNormalColor);
		b.Dropdown_SetNormalColor   = FNK_GUARDED_BINDING(Funke_Dropdown_SetNormalColor);
		b.Dropdown_GetHoveredColor  = FNK_GUARDED_BINDING(Funke_Dropdown_GetHoveredColor);
		b.Dropdown_SetHoveredColor  = FNK_GUARDED_BINDING(Funke_Dropdown_SetHoveredColor);
		b.Dropdown_GetPressedColor  = FNK_GUARDED_BINDING(Funke_Dropdown_GetPressedColor);
		b.Dropdown_SetPressedColor  = FNK_GUARDED_BINDING(Funke_Dropdown_SetPressedColor);
		b.Dropdown_GetDisabledColor = FNK_GUARDED_BINDING(Funke_Dropdown_GetDisabledColor);
		b.Dropdown_SetDisabledColor = FNK_GUARDED_BINDING(Funke_Dropdown_SetDisabledColor);

		b.Button_GetFocusedColor    = FNK_GUARDED_BINDING(Funke_Button_GetFocusedColor);
		b.Button_SetFocusedColor    = FNK_GUARDED_BINDING(Funke_Button_SetFocusedColor);
		b.Toggle_GetFocusedColor    = FNK_GUARDED_BINDING(Funke_Toggle_GetFocusedColor);
		b.Toggle_SetFocusedColor    = FNK_GUARDED_BINDING(Funke_Toggle_SetFocusedColor);
		b.Slider_GetFocusedColor    = FNK_GUARDED_BINDING(Funke_Slider_GetFocusedColor);
		b.Slider_SetFocusedColor    = FNK_GUARDED_BINDING(Funke_Slider_SetFocusedColor);
		b.InputField_GetFocusedColor= FNK_GUARDED_BINDING(Funke_InputField_GetFocusedColor);
		b.InputField_SetFocusedColor= FNK_GUARDED_BINDING(Funke_InputField_SetFocusedColor);
		b.Dropdown_GetFocusedColor  = FNK_GUARDED_BINDING(Funke_Dropdown_GetFocusedColor);
		b.Dropdown_SetFocusedColor  = FNK_GUARDED_BINDING(Funke_Dropdown_SetFocusedColor);

		b.Button_GetTransitionMode     = FNK_GUARDED_BINDING(Funke_Button_GetTransitionMode);
		b.Button_SetTransitionMode     = FNK_GUARDED_BINDING(Funke_Button_SetTransitionMode);
		b.Toggle_GetTransitionMode     = FNK_GUARDED_BINDING(Funke_Toggle_GetTransitionMode);
		b.Toggle_SetTransitionMode     = FNK_GUARDED_BINDING(Funke_Toggle_SetTransitionMode);
		b.Slider_GetTransitionMode     = FNK_GUARDED_BINDING(Funke_Slider_GetTransitionMode);
		b.Slider_SetTransitionMode     = FNK_GUARDED_BINDING(Funke_Slider_SetTransitionMode);
		b.InputField_GetTransitionMode = FNK_GUARDED_BINDING(Funke_InputField_GetTransitionMode);
		b.InputField_SetTransitionMode = FNK_GUARDED_BINDING(Funke_InputField_SetTransitionMode);
		b.Dropdown_GetTransitionMode   = FNK_GUARDED_BINDING(Funke_Dropdown_GetTransitionMode);
		b.Dropdown_SetTransitionMode   = FNK_GUARDED_BINDING(Funke_Dropdown_SetTransitionMode);

		b.Button_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_Button_GetNormalSprite);
		b.Button_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_Button_SetNormalSprite);
		b.Button_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Button_GetHoveredSprite);
		b.Button_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Button_SetHoveredSprite);
		b.Button_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_Button_GetPressedSprite);
		b.Button_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_Button_SetPressedSprite);
		b.Button_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_Button_GetDisabledSprite);
		b.Button_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_Button_SetDisabledSprite);
		b.Button_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Button_GetFocusedSprite);
		b.Button_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Button_SetFocusedSprite);

		b.Toggle_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_Toggle_GetNormalSprite);
		b.Toggle_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_Toggle_SetNormalSprite);
		b.Toggle_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Toggle_GetHoveredSprite);
		b.Toggle_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Toggle_SetHoveredSprite);
		b.Toggle_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_Toggle_GetPressedSprite);
		b.Toggle_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_Toggle_SetPressedSprite);
		b.Toggle_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_Toggle_GetDisabledSprite);
		b.Toggle_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_Toggle_SetDisabledSprite);
		b.Toggle_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Toggle_GetFocusedSprite);
		b.Toggle_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Toggle_SetFocusedSprite);

		b.Slider_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_Slider_GetNormalSprite);
		b.Slider_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_Slider_SetNormalSprite);
		b.Slider_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Slider_GetHoveredSprite);
		b.Slider_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Slider_SetHoveredSprite);
		b.Slider_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_Slider_GetPressedSprite);
		b.Slider_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_Slider_SetPressedSprite);
		b.Slider_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_Slider_GetDisabledSprite);
		b.Slider_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_Slider_SetDisabledSprite);
		b.Slider_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Slider_GetFocusedSprite);
		b.Slider_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Slider_SetFocusedSprite);

		b.InputField_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_InputField_GetNormalSprite);
		b.InputField_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_InputField_SetNormalSprite);
		b.InputField_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_InputField_GetHoveredSprite);
		b.InputField_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_InputField_SetHoveredSprite);
		b.InputField_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_InputField_GetPressedSprite);
		b.InputField_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_InputField_SetPressedSprite);
		b.InputField_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_InputField_GetDisabledSprite);
		b.InputField_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_InputField_SetDisabledSprite);
		b.InputField_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_InputField_GetFocusedSprite);
		b.InputField_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_InputField_SetFocusedSprite);

		b.Dropdown_GetNormalSprite   = FNK_GUARDED_BINDING(Funke_Dropdown_GetNormalSprite);
		b.Dropdown_SetNormalSprite   = FNK_GUARDED_BINDING(Funke_Dropdown_SetNormalSprite);
		b.Dropdown_GetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Dropdown_GetHoveredSprite);
		b.Dropdown_SetHoveredSprite  = FNK_GUARDED_BINDING(Funke_Dropdown_SetHoveredSprite);
		b.Dropdown_GetPressedSprite  = FNK_GUARDED_BINDING(Funke_Dropdown_GetPressedSprite);
		b.Dropdown_SetPressedSprite  = FNK_GUARDED_BINDING(Funke_Dropdown_SetPressedSprite);
		b.Dropdown_GetDisabledSprite = FNK_GUARDED_BINDING(Funke_Dropdown_GetDisabledSprite);
		b.Dropdown_SetDisabledSprite = FNK_GUARDED_BINDING(Funke_Dropdown_SetDisabledSprite);
		b.Dropdown_GetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Dropdown_GetFocusedSprite);
		b.Dropdown_SetFocusedSprite  = FNK_GUARDED_BINDING(Funke_Dropdown_SetFocusedSprite);

		b.Toggle_GetIsReadOnly   = FNK_GUARDED_BINDING(Funke_Toggle_GetIsReadOnly);
		b.Toggle_SetIsReadOnly   = FNK_GUARDED_BINDING(Funke_Toggle_SetIsReadOnly);
		b.Slider_GetIsReadOnly   = FNK_GUARDED_BINDING(Funke_Slider_GetIsReadOnly);
		b.Slider_SetIsReadOnly   = FNK_GUARDED_BINDING(Funke_Slider_SetIsReadOnly);
		b.Dropdown_GetIsReadOnly = FNK_GUARDED_BINDING(Funke_Dropdown_GetIsReadOnly);
		b.Dropdown_SetIsReadOnly = FNK_GUARDED_BINDING(Funke_Dropdown_SetIsReadOnly);

		b.Button_GetTargetGraphic     = FNK_GUARDED_BINDING(Funke_Button_GetTargetGraphic);
		b.Button_SetTargetGraphic     = FNK_GUARDED_BINDING(Funke_Button_SetTargetGraphic);
		b.Slider_GetFillEntity        = FNK_GUARDED_BINDING(Funke_Slider_GetFillEntity);
		b.Slider_SetFillEntity        = FNK_GUARDED_BINDING(Funke_Slider_SetFillEntity);
		b.Slider_GetHandleEntity      = FNK_GUARDED_BINDING(Funke_Slider_GetHandleEntity);
		b.Slider_SetHandleEntity      = FNK_GUARDED_BINDING(Funke_Slider_SetHandleEntity);
		b.Slider_GetBackgroundEntity  = FNK_GUARDED_BINDING(Funke_Slider_GetBackgroundEntity);
		b.Slider_SetBackgroundEntity  = FNK_GUARDED_BINDING(Funke_Slider_SetBackgroundEntity);
		b.Toggle_GetCheckmarkEntity   = FNK_GUARDED_BINDING(Funke_Toggle_GetCheckmarkEntity);
		b.Toggle_SetCheckmarkEntity   = FNK_GUARDED_BINDING(Funke_Toggle_SetCheckmarkEntity);
		b.InputField_GetTextEntity    = FNK_GUARDED_BINDING(Funke_InputField_GetTextEntity);
		b.InputField_SetTextEntity    = FNK_GUARDED_BINDING(Funke_InputField_SetTextEntity);
		b.Dropdown_GetLabelEntity     = FNK_GUARDED_BINDING(Funke_Dropdown_GetLabelEntity);
		b.Dropdown_SetLabelEntity     = FNK_GUARDED_BINDING(Funke_Dropdown_SetLabelEntity);

		b.Dropdown_GetOptionNormalColor   = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionNormalColor);
		b.Dropdown_SetOptionNormalColor   = FNK_GUARDED_BINDING(Funke_Dropdown_SetOptionNormalColor);
		b.Dropdown_GetOptionHoverColor    = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionHoverColor);
		b.Dropdown_SetOptionHoverColor    = FNK_GUARDED_BINDING(Funke_Dropdown_SetOptionHoverColor);
		b.Dropdown_GetOptionPressedColor  = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionPressedColor);
		b.Dropdown_SetOptionPressedColor  = FNK_GUARDED_BINDING(Funke_Dropdown_SetOptionPressedColor);
		b.Dropdown_GetOptionSelectedColor = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionSelectedColor);
		b.Dropdown_SetOptionSelectedColor = FNK_GUARDED_BINDING(Funke_Dropdown_SetOptionSelectedColor);
		b.Dropdown_GetPopupBackgroundColor = FNK_GUARDED_BINDING(Funke_Dropdown_GetPopupBackgroundColor);
		b.Dropdown_SetPopupBackgroundColor = FNK_GUARDED_BINDING(Funke_Dropdown_SetPopupBackgroundColor);
		b.Dropdown_GetOptionTextColor      = FNK_GUARDED_BINDING(Funke_Dropdown_GetOptionTextColor);
		b.Dropdown_SetOptionTextColor      = FNK_GUARDED_BINDING(Funke_Dropdown_SetOptionTextColor);
	}
} // namespace Funke
