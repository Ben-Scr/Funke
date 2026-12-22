#include "pch.hpp"
#include "Systems/UIFocusSystem.hpp"
#include "Systems/UIEventSystem.hpp"

#include "Collections/Viewport.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/DropdownComponent.hpp"
#include "Components/UI/SliderComponent.hpp"
#include "Components/UI/CircularSliderComponent.hpp"
#include "DevTools/DevConsole.hpp"
#include "Components/UI/InteractableComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Window.hpp"
#include "Gui/UIDrawOrder.hpp"
#include "Gui/SpatialNavigation.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Core/Time.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <utility>
#include <vector>

namespace Funke {

	namespace {
		// Keep mouse-focus hit-tests in the same centered, Y-up space as UI events.
		Vec2 ScreenPixelToUiSpace(const Vec2& mousePosition, int viewportWidth, int viewportHeight) {
			return Vec2{
				mousePosition.x - static_cast<float>(viewportWidth) * 0.5f,
				static_cast<float>(viewportHeight) * 0.5f - mousePosition.y
			};
		}

		constexpr float k_StickNavThreshold = 0.5f;

		template<typename TSlider>
		void ApplySliderNavigation(TSlider& slider, int direction, const UIFocusSystem::NavigationInput& navigation) {
			if (!navigation.Enabled || navigation.Tab || slider.IsReadOnly || slider.IsDragging
				|| !(direction || navigation.Home || navigation.End)) return;
			if (!slider.ValueObserved) {
				slider.LastObservedValue = slider.Value;
				slider.ValueObserved = true;
			}
			const float range = slider.MaxValue - slider.MinValue;
			const float step = slider.WholeNumbers ? (range < 0.0f ? -1.0f : 1.0f) : range * 0.01f;
			float value = slider.Value + direction * step;
			if (navigation.Home) value = slider.MinValue;
			if (navigation.End) value = slider.MaxValue;
			if (slider.WholeNumbers) value = std::round(value);
			slider.Value = std::clamp(value, std::min(slider.MinValue, slider.MaxValue), std::max(slider.MinValue, slider.MaxValue));
		}

		bool AnyPadPushed(GamepadAxis axis, float sign, GamepadButton dpad) {
			for (int i = 0; i < Input::k_MaxGamepads; ++i) {
				if (!Input::IsGamepadConnected(i)) continue;
				if (Input::GetGamepadButton(dpad, i)) return true;
				const float v = Input::GetGamepadAxis(axis, i);
				if (sign > 0.f && v >  k_StickNavThreshold) return true;
				if (sign < 0.f && v < -k_StickNavThreshold) return true;
			}
			return false;
		}

		bool AnyPadButtonDown(GamepadButton button) {
			for (int i = 0; i < Input::k_MaxGamepads; ++i) {
				if (!Input::IsGamepadConnected(i)) continue;
				if (Input::GetGamepadButtonDown(button, i) && !Input::IsGamepadButtonConsumed(button, i)) return true;
			}
			return false;
		}

		bool AnyPadConsumed(GamepadButton button) {
			for (int i = 0; i < Input::k_MaxGamepads; ++i) {
				if (Input::IsGamepadButtonConsumed(button, i)) return true;
			}
			return false;
		}
	}

	static void BuildNavigationOrder(Scene& scene, std::vector<EntityHandle>& focusables) {
		auto& registry = scene.GetRegistry();
		if (registry.view<InteractableComponent>().empty()) return;
		thread_local std::vector<std::pair<EntityHandle, int>> t_DrawOrder;
		t_DrawOrder.clear();
		UIDrawOrder::Build(registry, t_DrawOrder);
		for (const auto& [entity, index] : t_DrawOrder) {
			const auto* interact = registry.try_get<InteractableComponent>(entity);
			if (interact && interact->Focusable && interact->Interactable) focusables.push_back(entity);
		}
	}

	std::vector<EntityHandle> UIFocusSystem::NavigationOrder(Scene& scene) {
		std::vector<EntityHandle> focusables;
		BuildNavigationOrder(scene, focusables);
		return focusables;
	}

	EntityHandle UIFocusSystem::PickFocusable(Scene& scene, const Vec2& screenUi) {
		const auto hit = UIEventSystem::PickInteractable(scene, screenUi);
		const auto* interact = scene.GetRegistry().try_get<InteractableComponent>(hit);
		return interact && interact->Focusable ? hit : entt::null;
	}

	void UIFocusSystem::ReadNavigation(NavigationInput& navigation) {
		// Stick / D-pad rising edges — fire once per push.
		const bool padUpPushed    = AnyPadPushed(GamepadAxis::LeftY, -1.f, GamepadButton::DPadUp);
		const bool padDownPushed  = AnyPadPushed(GamepadAxis::LeftY,  1.f, GamepadButton::DPadDown);
		const bool padLeftPushed  = AnyPadPushed(GamepadAxis::LeftX, -1.f, GamepadButton::DPadLeft);
		const bool padRightPushed = AnyPadPushed(GamepadAxis::LeftX,  1.f, GamepadButton::DPadRight);

		const bool padUpEdge    = padUpPushed    && !m_PrevAxisUpPushed && !AnyPadConsumed(GamepadButton::DPadUp);
		const bool padDownEdge  = padDownPushed  && !m_PrevAxisDownPushed && !AnyPadConsumed(GamepadButton::DPadDown);
		const bool padLeftEdge  = padLeftPushed  && !m_PrevAxisLeftPushed && !AnyPadConsumed(GamepadButton::DPadLeft);
		const bool padRightEdge = padRightPushed && !m_PrevAxisRightPushed && !AnyPadConsumed(GamepadButton::DPadRight);

		m_PrevAxisUpPushed    = padUpPushed;
		m_PrevAxisDownPushed  = padDownPushed;
		m_PrevAxisLeftPushed  = padLeftPushed;
		m_PrevAxisRightPushed = padRightPushed;

		navigation.Tab = Input::GetKeyDownForUI(KeyCode::Tab);
		navigation.Shift = Input::GetKey(KeyCode::LeftShift) || Input::GetKey(KeyCode::RightShift);
		navigation.Left = Input::GetKeyDownForUI(KeyCode::Left) || padLeftEdge;
		navigation.Right = Input::GetKeyDownForUI(KeyCode::Right) || padRightEdge;
		navigation.Up = Input::GetKeyDownForUI(KeyCode::Up) || padUpEdge;
		navigation.Down = Input::GetKeyDownForUI(KeyCode::Bottom) || padDownEdge;
		navigation.Home = Input::GetKeyDownForUI(KeyCode::Home);
		navigation.End = Input::GetKeyDownForUI(KeyCode::End);
		navigation.Activate = Input::GetKeyDownForUI(KeyCode::Enter) || Input::GetKeyDownForUI(KeyCode::KpEnter)
			|| Input::GetKeyDownForUI(KeyCode::Space) || AnyPadButtonDown(GamepadButton::A);
		navigation.Cancel = Input::GetKeyDownForUI(KeyCode::Esc) || AnyPadButtonDown(GamepadButton::B);
	}

	void UIFocusSystem::Update(Scene& scene) {
		Application* app = Application::GetInstance();
		if (!app) return;
		FUNKE_PROFILE_SCOPE("UIFocus");
		Input& input = app->GetInput();

		NavigationInput navigation;
		navigation.Enabled = app->IsGameInputEnabled() && !DevConsole::IsOpen();
		// ── 3. Mouse-focus promotion ────────────────────────────────
		const bool mouseDownThisFrame = navigation.Enabled && input.GetMouseDown(MouseButton::Left);
		if (mouseDownThisFrame) {
			const Window::UIRegion uiRegion = Window::GetUIRegion();
			const Vec2 mousePosition = input.GetMousePosition();
			int vpW = 0, vpH = 0;
			if (uiRegion.IsActive()) {
				vpW = uiRegion.Width;
				vpH = uiRegion.Height;
			}
			else if (Viewport* viewport = Window::GetMainViewport()) {
				vpW = viewport->GetWidth();
				vpH = viewport->GetHeight();
			}
			const bool cursorOverUiSurface = vpW > 0 && vpH > 0
				&& (!Application::IsEditor() || uiRegion.IsActive())
				&& mousePosition.x >= 0.0f && mousePosition.y >= 0.0f
				&& mousePosition.x < static_cast<float>(vpW)
				&& mousePosition.y < static_cast<float>(vpH);
			if (cursorOverUiSurface) {
				const Vec2 mouseUi = ScreenPixelToUiSpace(mousePosition, vpW, vpH);
				navigation.PointerPressed = true;
				navigation.PointerTarget = PickFocusable(scene, mouseUi);
			}
		}

		ReadNavigation(navigation);
		const auto overlays = ScreenOverlay::All(scene);
		if (!overlays.empty()) {
			const auto region = Window::GetUIRegion();
			auto* viewport = Window::GetMainViewport();
			const float width = float(region.IsActive() ? region.Width : viewport ? viewport->GetWidth() : 0);
			const float height = float(region.IsActive() ? region.Height : viewport ? viewport->GetHeight() : 0);
			const Vec2 p = input.GetMousePosition();
			ScreenInput frame{ width, height, p.x, p.y, input.ScrollValue(), Time::GetUnscaledDeltaTime(),
				navigation.Enabled && (!Application::IsEditor() || region.IsActive()),
				mouseDownThisFrame, input.GetMouse(MouseButton::Left), input.GetMouseUp(MouseButton::Left),
				navigation.Down || (navigation.Tab && !navigation.Shift),
				navigation.Up || (navigation.Tab && navigation.Shift),
				navigation.Left, navigation.Right, navigation.Activate, navigation.Cancel };
			bool keyboard = false;
			for (auto* overlay : overlays) {
				overlay->Update(frame);
				if (overlay->PointerCaptured) {
					navigation.PointerTarget = entt::null;
					frame.X = frame.Y = -1;
					frame.Down = false;
					frame.Wheel = 0;
				}
				if (overlay->NavigationCaptured) {
					keyboard = true;
					frame.Next = frame.Previous = frame.Left = frame.Right = frame.Activate = frame.Cancel = false;
				}
			}
			if (keyboard) {
				navigation = {};
				navigation.PointerPressed = true;
			}
		}
		UpdateNavigation(scene, navigation);
	}

	void UIFocusSystem::UpdateNavigation(Scene& scene, const NavigationInput& navigation) {
		auto& registry = scene.GetRegistry();
		thread_local std::vector<EntityHandle> t_Focusables;
		std::vector<EntityHandle> focusables;
		focusables.swap(t_Focusables);
		BuildNavigationOrder(scene, focusables);

		// ── 1. Validate the persisted focus target ──────────────────
		auto IsValidFocusTarget = [&](EntityHandle e) {
			if (e == entt::null) return false;
			if (!registry.valid(e)) return false;
			if (std::find(focusables.begin(), focusables.end(), e) == focusables.end()) return false;
			auto* interact = registry.try_get<InteractableComponent>(e);
			if (!interact) return false;
			return interact->Focusable && interact->Interactable;
		};
		if (!IsValidFocusTarget(m_FocusedEntity)) {
			m_FocusedEntity = entt::null;
		}

		// ── 1b. Honour programmatic focus writes ────────────────────
		// Detect IsFocused writes from scripts/inspector before we overwrite it below: a new IsFocused=true adopts focus; tracked-target IsFocused=false relinquishes it.
		{
			EntityHandle externallyFocused = entt::null;
			for (EntityHandle entity : focusables) {
				const auto& interact = registry.get<InteractableComponent>(entity);
				if (interact.IsFocused && entity != m_FocusedEntity) {
					externallyFocused = entity;
					break;
				}
			}
			if (externallyFocused != entt::null) {
				m_FocusedEntity = externallyFocused;
			}
			else if (m_FocusedEntity != entt::null) {
				if (auto* interact = registry.try_get<InteractableComponent>(m_FocusedEntity);
					interact && !interact->IsFocused)
				{
					m_FocusedEntity = entt::null;
				}
			}
		}

		if (navigation.Enabled && navigation.PointerPressed) {
			m_FocusedEntity = IsValidFocusTarget(navigation.PointerTarget) ? navigation.PointerTarget : entt::null;
		}

		bool left = navigation.Enabled && navigation.Left;
		bool right = navigation.Enabled && navigation.Right;
		bool up = navigation.Enabled && navigation.Up;
		bool down = navigation.Enabled && navigation.Down;
		bool wantActivate = navigation.Enabled && navigation.Activate;
		bool wantCancel = navigation.Enabled && navigation.Cancel;
		const bool tabPressed = navigation.Enabled && navigation.Tab;
		if (tabPressed) wantActivate = false;

		for (auto&& [entity, dropdown] : registry.view<DropdownComponent>().each()) {
			if (dropdown.NavigationIndex >= 0 && (!IsValidFocusTarget(entity) || dropdown.IsReadOnly
				|| dropdown.Options.empty() || (entity != m_FocusedEntity && !navigation.PointerPressed))) {
				dropdown.IsOpen = false;
			}
			if (!dropdown.IsOpen) dropdown.NavigationIndex = -1;
		}

		if (m_FocusedEntity != entt::null) {
			if (auto* field = registry.try_get<InputFieldComponent>(m_FocusedEntity); field && field->IsFocused) {
				left = right = up = down = false;
			}
			if (auto* dropdown = registry.try_get<DropdownComponent>(m_FocusedEntity)) {
				const bool activate = std::exchange(wantActivate, false);
				if (dropdown->IsOpen) {
					if (wantCancel || tabPressed) {
						dropdown->IsOpen = false;
						dropdown->NavigationIndex = -1;
						wantCancel = false;
					}
					else if (navigation.Enabled && !dropdown->IsReadOnly && !dropdown->Options.empty()) {
						const int last = static_cast<int>(dropdown->Options.size()) - 1;
						int index = std::clamp(dropdown->NavigationIndex < 0 ? dropdown->SelectedIndex : dropdown->NavigationIndex, 0, last);
						if (up || down || navigation.Home || navigation.End || activate) {
							index = std::clamp(index + static_cast<int>(down) - static_cast<int>(up), 0, last);
							if (navigation.Home) index = 0;
							if (navigation.End) index = last;
							dropdown->NavigationIndex = index;
						}
						if (activate) {
							if (!dropdown->SelectionObserved) {
								dropdown->LastObservedSelectedIndex = dropdown->SelectedIndex;
								dropdown->SelectionObserved = true;
							}
							dropdown->SelectedIndex = index;
							dropdown->IsOpen = false;
							dropdown->NavigationIndex = -1;
						}
					}
					left = right = up = down = false;
				}
				else if (activate && !dropdown->IsReadOnly && !dropdown->Options.empty()) {
					dropdown->IsOpen = true;
					dropdown->NavigationIndex = std::clamp(dropdown->SelectedIndex, 0, static_cast<int>(dropdown->Options.size()) - 1);
				}
			}

			SliderComponent* slider = registry.try_get<SliderComponent>(m_FocusedEntity);
			if (!slider) {
				for (auto&& [entity, candidate] : registry.view<SliderComponent>().each()) {
					if (candidate.HandleEntity == m_FocusedEntity && IsValidFocusTarget(entity)) {
						slider = &candidate;
						break;
					}
				}
			}
			if (slider) {
				// A synthetic pointer press would jump the value to the mouse position.
				wantActivate = false;
				const bool horizontal = slider->Direction == SliderDirection::LeftToRight || slider->Direction == SliderDirection::RightToLeft;
				const bool reversed = slider->Direction == SliderDirection::RightToLeft || slider->Direction == SliderDirection::TopToBottom;
				int direction = horizontal ? static_cast<int>(right) - static_cast<int>(left) : static_cast<int>(up) - static_cast<int>(down);
				if (horizontal) left = right = false;
				else up = down = false;
				if (reversed) direction = -direction;
				ApplySliderNavigation(*slider, direction, navigation);
			}

			CircularSliderComponent* circular = registry.try_get<CircularSliderComponent>(m_FocusedEntity);
			if (!circular) {
				for (auto&& [entity, candidate] : registry.view<CircularSliderComponent>().each()) {
					if (candidate.HandleEntity == m_FocusedEntity && IsValidFocusTarget(entity)) {
						circular = &candidate;
						break;
					}
				}
			}
			if (circular) {
				wantActivate = false;
				const int direction = static_cast<int>(right || up) - static_cast<int>(left || down);
				left = right = up = down = false;
				ApplySliderNavigation(*circular, direction, navigation);
			}
		}
		// Widgets consume their editing keys above. Only the remaining arrows navigate.
		if (!tabPressed && (left || right || up || down) && m_FocusedEntity != entt::null) {
			const auto& source = registry.get<InteractableComponent>(m_FocusedEntity);
			if (source.SpatialNavigation) {
				// Scripts run after the initial layout pass; refresh their same-frame edits.
				UpdateUILayout(scene);
				const auto* origin = registry.try_get<RectTransform2DComponent>(m_FocusedEntity);
				const int dx = static_cast<int>(right) - static_cast<int>(left);
				const int dy = static_cast<int>(up) - static_cast<int>(down);
				// Deterministic vertical precedence for diagonal input; opposing inputs cancel.
				const Vec2 direction = dy ? Vec2{ 0, static_cast<float>(dy) } : Vec2{ static_cast<float>(dx), 0 };
				const EntityHandle linked = dy > 0 ? source.NavigationUp : dy < 0 ? source.NavigationDown
					: dx > 0 ? source.NavigationRight : source.NavigationLeft;
				std::vector<EntityHandle> targets;
				std::vector<SpatialNavigation::Point> centers;
				const EntityHandle canvas = WorldUI::FindRoot(registry, m_FocusedEntity);
				for (EntityHandle entity : focusables) {
					if (entity == m_FocusedEntity || WorldUI::FindRoot(registry, entity) != canvas) continue;
					const auto* rect = registry.try_get<RectTransform2DComponent>(entity);
					if (!rect) continue;
					const Vec2 center = rect->GetCenter();
					const Vec2 size = rect->GetSize();
					if (!(size.x > 0 && size.y > 0) || !std::isfinite(center.x) || !std::isfinite(center.y)
						|| !UIDrawOrder::PassesAncestorMasks(registry, entity, center)) continue;
					targets.push_back(entity);
					centers.push_back({ center.x, center.y });
				}
				if (origin && (dx || dy)) {
					const auto explicitTarget = std::find(targets.begin(), targets.end(), linked);
					if (explicitTarget != targets.end()) m_FocusedEntity = linked;
					else {
						const Vec2 center = origin->GetCenter();
						const size_t selected = SpatialNavigation::Pick({ center.x, center.y }, { direction.x, direction.y }, centers, source.NavigationWrap);
						if (selected != SpatialNavigation::None) m_FocusedEntity = targets[selected];
					}
				}
				left = right = up = down = false;
			}
		}
		const bool wantNext = (tabPressed && !navigation.Shift) || (!tabPressed && (down || right));
		const bool wantPrev = (tabPressed && navigation.Shift) || (!tabPressed && (up || left));

		// ── 5. Apply navigation actions ─────────────────────────────
		if (!focusables.empty() && (wantNext || wantPrev)) {
			int currentIdx = -1;
			if (m_FocusedEntity != entt::null) {
				for (size_t i = 0; i < focusables.size(); ++i) {
					if (focusables[i] == m_FocusedEntity) {
						currentIdx = static_cast<int>(i);
						break;
					}
				}
			}
			const int n = static_cast<int>(focusables.size());
			int nextIdx = currentIdx;
			if (wantNext) {
				nextIdx = (currentIdx < 0) ? 0 : (currentIdx + 1) % n;
			}
			else if (wantPrev) {
				nextIdx = (currentIdx < 0) ? (n - 1) : (currentIdx - 1 + n) % n;
			}
			m_FocusedEntity = focusables[nextIdx];
		}

		focusables.clear();
		focusables.swap(t_Focusables);

		if (wantCancel) {
			m_FocusedEntity = entt::null;
		}

		// ── 6. Apply Activate ───────────────────────────────────────
		// Write ActivatedThisFrame (not IsClicked/IsMouseDown) so UIEventSystem's subsequent hit-test doesn't overwrite it.
		if (wantActivate && m_FocusedEntity != entt::null) {
			if (auto* interact = registry.try_get<InteractableComponent>(m_FocusedEntity)) {
				interact->ActivatedThisFrame = true;
			}
		}

		// ── 7. Sync InputField.IsFocused with the navigation focus ──
		auto fieldView = registry.view<InteractableComponent, InputFieldComponent>();
		for (auto&& [entity, interact, field] : fieldView.each()) {
			const bool shouldBeFocused = (entity == m_FocusedEntity);
			if (shouldBeFocused && !field.IsFocused) {
				field.IsFocused = true;
				// Place the caret at the end on tab-in — common UX, and
				// keeps the existing click-to-place-caret path untouched
				// (mouse focus still uses ByteFromMouseX in UIEventSystem).
				field.CaretBytePos = static_cast<int>(field.Text.size());
				field.SelectionAnchorBytePos = field.CaretBytePos;
			}
			else if (!shouldBeFocused && field.IsFocused) {
				// UIEventSystem's defocus loop only fires on click-outside; clear here on tab-away.
				field.IsFocused = false;
			}
		}

		// ── 8. Write the IsFocused flag every frame ─────────────────
		// Reconcile unconditionally to clear stale IsFocused=true if Focusable was flipped off mid-session.
		for (auto&& [entity, interact] : registry.view<InteractableComponent>().each()) {
			const bool nowFocused = interact.Focusable
				&& interact.Interactable
				&& (entity == m_FocusedEntity);
			interact.IsFocused = nowFocused;
		}
	}

}
