#include "pch.hpp"
#include "Systems/UIEventSystem.hpp"
#include "Graphics/GameViews.hpp"
#include "Systems/UIEventSystemInternal.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Collections/Viewport.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/ButtonComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/ScrollRectComponent.hpp"
#include "Components/UI/ToggleComponent.hpp"
#include "Core/Application.hpp"
#include "Core/KeyCodes.hpp"
#include "Core/Log.hpp"
#include "Core/Time.hpp"
#include "Core/Platform.hpp"
#include "Core/Window.hpp"
#include "Gui/CircularSliderGeometry.hpp"
#include "Gui/UIDrawOrder.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptEngine.hpp"
#include <unordered_map>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace Funke {
	using namespace UIEventDetail;

	using namespace InputFieldEditing;

	namespace {
		// Convert raw window pixel coords (top-left origin, +Y down) to the
		// centred-origin, +Y-up screen space the layout system uses.
		Vec2 ScreenPixelToUiSpace(const Vec2& mouseRaw, int viewportWidth, int viewportHeight) {
			return Vec2{
				mouseRaw.x - static_cast<float>(viewportWidth) * 0.5f,
				static_cast<float>(viewportHeight) * 0.5f - mouseRaw.y
			};
		}

		bool IsDescendantOf(const entt::registry& registry, EntityHandle entity, EntityHandle ancestor) {
			EntityHandle current = entity;
			for (int depth = 0; depth < 256 && registry.valid(current); ++depth) {
				const auto* hierarchy = registry.try_get<HierarchyComponent>(current);
				if (!hierarchy || hierarchy->Parent == entt::null) return false;
				if (hierarchy->Parent == ancestor) return true;
				current = hierarchy->Parent;
			}
			return false;
		}

		UiPointer ResolveUiPointer(const Vec2& mousePosition) {
			UiPointer out;
			const Window::UIRegion uiRegion = Window::GetUIRegion();
			if (uiRegion.IsActive()) {
				// Editor input stays confined to the Game View instead of leaking through other panels.
				out.OverSurface =
					mousePosition.x >= 0.0f && mousePosition.y >= 0.0f &&
					mousePosition.x < static_cast<float>(uiRegion.Width) &&
					mousePosition.y < static_cast<float>(uiRegion.Height);
				out.SurfaceWidth = uiRegion.Width;
				out.SurfaceHeight = uiRegion.Height;
			}
			else {
				Viewport* viewport = Window::GetMainViewport();
				if (!viewport || viewport->GetWidth() <= 0 || viewport->GetHeight() <= 0) return out;
				out.SurfaceWidth = viewport->GetWidth();
				out.SurfaceHeight = viewport->GetHeight();
				// Without a Game View region, the editor window is not a game input surface.
				out.OverSurface = !Application::IsEditor();
			}
			out.HasSurface = true;
			// The lowest() sentinel avoids repeating the viewport gate at every hit-test site.
			if (out.OverSurface) out.Ui = ScreenPixelToUiSpace(mousePosition, out.SurfaceWidth, out.SurfaceHeight);
			return out;
		}

		Vec2 PointerForCanvas(Scene& scene, EntityHandle root, const Vec2& screenUi) {
			const auto& registry = scene.GetRegistry();
			if (root == entt::null) return screenUi;
			const Vec2 miss{ std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
			const auto surface = ResolveUiPointer(Vec2{});
			if (!surface.HasSurface || surface.SurfaceWidth <= 0 || surface.SurfaceHeight <= 0) return miss;
			Vec2 ndc{ screenUi.x * 2.0f / surface.SurfaceWidth, screenUi.y * 2.0f / surface.SurfaceHeight };
			if (!std::isfinite(ndc.x) || !std::isfinite(ndc.y)) return miss;
			glm::mat4 vp;
#if FUNKE_WITH_RENDER
			const auto camera = GameViews::WorldPointer(scene, surface.SurfaceWidth, surface.SurfaceHeight,
				{ screenUi.x + surface.SurfaceWidth * 0.5f, surface.SurfaceHeight * 0.5f - screenUi.y }, vp, ndc);
			if (camera == GameViews::PointerView::Miss) return miss;
			if (camera == GameViews::PointerView::Automatic)
#endif
			{
				if (!WorldUI::CameraViewProjection(scene, static_cast<float>(surface.SurfaceWidth) / surface.SurfaceHeight, vp)) return miss;
			}
			Vec2 canvas;
			return WorldUI::ProjectPointer(vp * WorldUI::CanvasToWorld(registry, root), ndc, canvas) ? canvas : miss;
		}
	}

	bool ScreenOverlay::Project(Scene& scene, EntityHandle root, float width, float height, float& x, float& y) {
		if (root == entt::null) return true;
		auto& registry = scene.GetRegistry();
		if (!registry.valid(root) || registry.all_of<DisabledTag>(root) || WorldUI::FindRoot(registry, root) != root)
			return false;
		const auto p = PointerForCanvas(scene, root, { x - width * .5f, height * .5f - y });
		if (p.x == std::numeric_limits<float>::lowest()) return false;
		x = p.x;
		y = -p.y;
		return true;
	}

	namespace UIEventDetail {
		Vec2 PointerForEntity(Scene& scene, EntityHandle entity, const Vec2& screenUi) {
			return PointerForCanvas(scene, WorldUI::FindRoot(scene.GetRegistry(), entity), screenUi);
		}
	}

	namespace {
	struct PointerDrawOrder {
		std::vector<std::pair<EntityHandle, int>> Entities;
		UIDrawOrder::OrderLookup Lookup;

		void Rebuild(entt::registry& registry) {
			FUNKE_PROFILE_SCOPE("UIEvent.DrawOrder");
			Entities.clear();
			UIDrawOrder::Build(registry, Entities);
			Lookup.Rebuild(Entities);
		}
	};

	struct DrawnSort {
		int Layer = 0;
		int Order = 0;
		bool Found = false;

		void Raise(int layer, int order) {
			if (Found && (layer < Layer || (layer == Layer && order <= Order))) return;
			Layer = layer;
			Order = order;
			Found = true;
		}
	};

	bool RaiseByOwnGraphic(const entt::registry& registry, EntityHandle entity, DrawnSort& sort) {
		if (const auto* image = registry.try_get<ImageComponent>(entity)) sort.Raise(image->SortingLayer, image->SortingOrder);
		else if (const auto* text = registry.try_get<TextRendererComponent>(entity)) sort.Raise(text->SortingLayer, text->SortingOrder);
		else return false;
		return true;
	}

	// False when another control sits below: ranked by its content, a container would take its children's clicks.
	bool RaiseByParts(const entt::registry& registry, EntityHandle entity, const UIDrawOrder::OrderLookup& drawn, DrawnSort& sort) {
		const auto* hierarchy = registry.try_get<HierarchyComponent>(entity);
		if (!hierarchy) return true;
		for (const EntityHandle child : hierarchy->Children) {
			if (!registry.valid(child) || !drawn.DrawIndexOf(child)) continue;
			if (registry.all_of<InteractableComponent>(child)) return false;
			RaiseByOwnGraphic(registry, child, sort);
			if (!RaiseByParts(registry, child, drawn, sort)) return false;
		}
		return true;
	}

	EntityHandle PickInDrawOrder(Scene& scene, const Vec2& screenUi, const PointerDrawOrder& order) {
		auto& registry = scene.GetRegistry();
		// All controls on a canvas share the projection; refresh on every pick to observe direct edits.
		thread_local std::unordered_map<EntityHandle, Vec2> t_CanvasPointers;
		t_CanvasPointers.clear();
		auto pointerForCanvas = [&](EntityHandle root) {
			if (root == entt::null) return screenUi;
			auto [it, inserted] = t_CanvasPointers.try_emplace(root);
			if (inserted) it->second = PointerForCanvas(scene, root, screenUi);
			return it->second;
		};

		struct SortKey {
			uint64_t Canvas = 0;
			int Layer = 0;
			int Order = 0;
			int DrawIndex = 0;
		};
		auto keyFor = [&](EntityHandle entity, EntityHandle root, int drawIndex) {
			// A slider counts as drawn at its front-most part, so a thumb overhanging a later sibling still wins.
			if (const auto* slider = registry.try_get<SliderComponent>(entity)) {
				if (const int* handleIndex = order.Lookup.DrawIndexOf(slider->HandleEntity)) {
					drawIndex = std::max(drawIndex, *handleIndex);
				}
			}
			SortKey k;
			k.Canvas = root == entt::null ? UINT64_MAX : static_cast<uint64_t>(entt::to_integral(root));
			k.DrawIndex = drawIndex;
			// A control without a graphic of its own (a slider made of track and thumb) ranks by its front-most part.
			DrawnSort sort;
			if (RaiseByOwnGraphic(registry, entity, sort) || RaiseByParts(registry, entity, order.Lookup, sort)) {
				k.Layer = sort.Layer;
				k.Order = sort.Order;
			}
			return k;
		};
		auto less = [](const SortKey& a, const SortKey& b) {
			if (a.Canvas != b.Canvas) return a.Canvas < b.Canvas;
			if (a.Layer != b.Layer) return a.Layer < b.Layer;
			if (a.Order != b.Order) return a.Order < b.Order;
			return a.DrawIndex < b.DrawIndex;
		};

		EntityHandle hovered = entt::null;
		SortKey bestKey;
		bool haveHit = false;
		auto hitView = registry.view<RectTransform2DComponent, InteractableComponent>(entt::exclude<DisabledTag>);
		for (auto&& [entity, rect, interact] : hitView.each()) {
			if (!interact.Interactable) continue;
			const int* drawIndex = order.Lookup.DrawIndexOf(entity);
			if (!drawIndex) continue;
			const EntityHandle root = WorldUI::FindRoot(registry, entity);
			const Vec2 mouseUi = pointerForCanvas(root);
			if (mouseUi.x == std::numeric_limits<float>::lowest()) continue;
			const bool handleHit = UIEventSystem::SliderHandleContains(registry, entity, mouseUi);
			if (const auto* cs = registry.try_get<CircularSliderComponent>(entity)) {
				const bool ringHit = CircularSliderGeometry::Contains(CircularSliderGeometry::Resolve(*cs, rect), mouseUi)
					&& UIDrawOrder::PassesAncestorMasks(registry, entity, mouseUi);
				if (!ringHit && !handleHit) continue;
			}
			else if (!UIDrawOrder::HitTest(registry, entity, rect, mouseUi) && !handleHit) continue;

			SortKey key = keyFor(entity, root, *drawIndex);
			if (!haveHit || less(bestKey, key)) {
				hovered = entity;
				bestKey = key;
				haveHit = true;
			}
		}
		return hovered;
	}
	}

	EntityHandle UIEventSystem::PickInteractable(Scene& scene, const Vec2& screenUi) {
		thread_local PointerDrawOrder t_Order;
		t_Order.Rebuild(scene.GetRegistry());
		return PickInDrawOrder(scene, screenUi, t_Order);
	}

	EntityHandle UIEventSystem::GetHoveredEntity(Scene& scene) const {
		Application* app = Application::GetInstance();
		if (!app) return m_HoveredEntity;
		const Vec2 mousePosition = app->GetInput().GetMousePosition();
		// Scripts run before this system, so on a touch screen the finger has already jumped to where it
		// lands while the last result still names what was under it before. Re-pick at the current position.
		if (mousePosition.x == m_HoveredAtMouse.x && mousePosition.y == m_HoveredAtMouse.y) return m_HoveredEntity;
		// An open dropdown popup swallows the pointer; only Update resolves its rows.
		for (auto&& [entity, dd] : scene.GetRegistry().view<DropdownComponent>(entt::exclude<DisabledTag>).each()) {
			if (dd.IsOpen) return m_HoveredEntity;
		}
		const UiPointer pointer = ResolveUiPointer(mousePosition);
		if (!pointer.HasSurface || !pointer.OverSurface) return entt::null;
		return PickInteractable(scene, pointer.Ui);
	}

	void UIEventSystem::SelectWordAt(InputFieldComponent& field, int byte) {
		InputFieldEditing::SelectWordAt(field, byte);
	}

	EntityHandle UIEventSystem::WheelScrollTarget(const entt::registry& registry, EntityHandle hovered) {
		if (!registry.valid(hovered)) return entt::null;
		// A multiline field scrolls its own text with the wheel.
		if (const auto* field = registry.try_get<InputFieldComponent>(hovered); field && field->Multiline) return entt::null;
		EntityHandle firstHorizontal = entt::null;
		EntityHandle current = hovered;
		for (int depth = 0; depth < 256 && registry.valid(current); ++depth) {
			if (const auto* sr = registry.try_get<ScrollRectComponent>(current)) {
				if (sr->Vertical) return current;
				if (sr->Horizontal && firstHorizontal == entt::null) firstHorizontal = current;
			}
			const auto* hierarchy = registry.try_get<HierarchyComponent>(current);
			if (!hierarchy) break;
			current = hierarchy->Parent;
		}
		return firstHorizontal;
	}

	bool UIEventSystem::SliderHandleContains(entt::registry& registry, EntityHandle sliderEntity, const Vec2& point) {
		EntityHandle handle = entt::null;
		if (const auto* slider = registry.try_get<SliderComponent>(sliderEntity)) {
			if (slider->IsReadOnly) return false;
			handle = slider->HandleEntity;
		}
		else if (const auto* circularSlider = registry.try_get<CircularSliderComponent>(sliderEntity)) {
			if (circularSlider->IsReadOnly) return false;
			handle = circularSlider->HandleEntity;
		}
		if (!registry.valid(handle) || registry.all_of<DisabledTag>(handle)) return false;
		const auto* handleRect = registry.try_get<RectTransform2DComponent>(handle);
		return handleRect && UIDrawOrder::HitTest(registry, handle, *handleRect, point);
	}

	bool UIEventSystem::CanScrollRectTakeOverPress(const entt::registry& registry, EntityHandle pressed, EntityHandle scrollRect) {
		if (pressed == scrollRect || !registry.valid(pressed) || !registry.valid(scrollRect)) return false;
		if (registry.any_of<SliderComponent, ScrollbarComponent, CircularSliderComponent, ScrollRectComponent, InputFieldComponent>(pressed)) {
			return false;
		}
		// The handle of a scrollbar or slider takes the press itself and still belongs to the widget that drags it.
		const auto* hierarchy = registry.try_get<HierarchyComponent>(pressed);
		if (hierarchy && registry.valid(hierarchy->Parent)
			&& registry.any_of<SliderComponent, ScrollbarComponent, CircularSliderComponent>(hierarchy->Parent)) {
			return false;
		}
		return IsDescendantOf(registry, pressed, scrollRect);
	}

	int64_t UIEventSystem::TrackMouseFinger(int64_t current, std::span<const FingerSample> fingers) {
		if (current != k_NoFinger) {
			for (const FingerSample& finger : fingers) {
				if (finger.Id == current) return current;
			}
		}
		for (const FingerSample& finger : fingers) {
			if (finger.Phase == TouchPhase::Began) return finger.Id;
		}
		return k_NoFinger;
	}

	void UIEventSystem::UpdateFingerPresses(entt::registry& registry, std::span<const FingerSample> fingers,
		int64_t mouseFinger, EntityHandle mousePressed, const std::function<EntityHandle(Vec2)>& pick,
		std::vector<FingerPress>& presses, std::vector<EntityHandle>& clicked)
	{
		auto heldInteractable = [&](EntityHandle entity) -> InteractableComponent* {
			if (!registry.valid(entity) || registry.all_of<DisabledTag>(entity)) return nullptr;
			auto* interact = registry.try_get<InteractableComponent>(entity);
			return interact && interact->Interactable ? interact : nullptr;
		};
		auto release = [&](const FingerPress& press, const FingerSample* finger) {
			InteractableComponent* interact = heldInteractable(press.Entity);
			if (!interact) return;
			interact->IsMouseUp = true;
			if (press.Entity != mousePressed) interact->IsPressed = false;
			if (finger && finger->OverSurface && pick(finger->Ui) == press.Entity) {
				interact->IsClicked = true;
				clicked.push_back(press.Entity);
			}
		};

		// Fingers that vanished without an Ended phase (focus loss, cleared input) let go without a click.
		std::erase_if(presses, [&](const FingerPress& press) {
			const bool present = std::any_of(fingers.begin(), fingers.end(), [&](const FingerSample& f) { return f.Id == press.FingerId; });
			if (!present) release(press, nullptr);
			return !present;
		});

		for (const FingerSample& finger : fingers) {
			if (finger.Id == mouseFinger) continue;
			auto it = std::find_if(presses.begin(), presses.end(), [&](const FingerPress& p) { return p.FingerId == finger.Id; });
			if (finger.Phase == TouchPhase::Began) {
				if (it != presses.end() || !finger.OverSurface) continue;
				const EntityHandle target = pick(finger.Ui);
				if (target == entt::null || target == mousePressed) continue;
				if (registry.any_of<SliderComponent, ScrollbarComponent, CircularSliderComponent, ScrollRectComponent,
					InputFieldComponent, DropdownComponent>(target)) continue;
				InteractableComponent* interact = heldInteractable(target);
				if (!interact) continue;
				interact->IsMouseDown = true;
				interact->IsPressed = true;
				presses.push_back({ finger.Id, target });
				continue;
			}
			if (it == presses.end()) continue;
			if (finger.Phase == TouchPhase::Ended) {
				release(*it, &finger);
				presses.erase(it);
			}
			else if (InteractableComponent* interact = heldInteractable(it->Entity)) {
				// The mouse pass clears IsPressed when the mouse is up; a held finger keeps it.
				interact->IsPressed = true;
			}
		}
	}

	void UIEventSystem::Update(Scene& scene) {
		FUNKE_PROFILE_SCOPE("UIEvent.Update");
		// Cleared each frame so early-outs (no app / no game-view surface) correctly report nothing hovered to scripts.
		m_HoveredEntity = entt::null;
		Application* app = Application::GetInstance();
		if (!app) return;
		Input& input = app->GetInput();

		const Vec2 mousePosition = input.GetMousePosition();
		const UiPointer pointer = ResolveUiPointer(mousePosition);
		if (!pointer.HasSurface) return;

		const auto overlays = ScreenOverlay::All(scene);
		const bool captured = std::any_of(overlays.begin(), overlays.end(), [](auto* layer) { return layer->PointerCaptured; });
		const bool cursorOverUiSurface = pointer.OverSurface && !captured;
		const Vec2 screenUi = pointer.Ui;
		m_HoveredAtMouse = mousePosition;

		// Held and release stay ungated so drags leaving the viewport can finish cleanly.
		const bool mouseDownThisFrame = cursorOverUiSurface && input.GetMouseDown(MouseButton::Left);
		const bool mouseUpThisFrame   = input.GetMouseUp(MouseButton::Left);
		const bool mouseHeld          = input.GetMouse(MouseButton::Left);

		auto& registry = scene.GetRegistry();

		// Hoisted so section 9 (dropdown label sync) can reuse the view after the HitTest block ends.
		auto dropdownView = registry.view<RectTransform2DComponent, DropdownComponent>(entt::exclude<DisabledTag>);
		bool popupConsumes = false;

		ResolveWidgetReferences(registry);

		// Script-facing UI dispatches are COLLECTED during the widget views below and
		// REPLAYED once at the end (just before RaiseUiEventDispatch). Firing a script
		// handler mid-view is UB: the handler can DestroyEntity / Add-Remove a component
		// the view tracks, invalidating the in-progress EnTT iteration. Bindings are
		// copied so the snapshot is self-contained, and the owner is re-validated at
		// replay (an earlier handler may have destroyed it).
		std::vector<DeferredUiDispatch> deferredUiDispatches;

		{
		FUNKE_PROFILE_SCOPE("UIEvent.HitTest");
		thread_local PointerDrawOrder t_PointerOrder;
		bool orderReady = false;
		auto pick = [&](const Vec2& ui) {
			if (!orderReady) {
				t_PointerOrder.Rebuild(registry);
				orderReady = true;
			}
			return PickInDrawOrder(scene, ui, t_PointerOrder);
		};
		// ── 1. Resolve dropdown popup hits FIRST ─────────────────────
		// Popup row hit consumes the click — rects underneath must not react.
		struct DropdownHit {
			EntityHandle Entity = entt::null;
			int RowIndex = -1; // -1 = no popup hit
		};
		DropdownHit dropdownHit;

		// dropdownView is hoisted to function scope above so Widgets section 9
		// can reuse it after this Group 2 block ends.
		for (auto&& [entity, rect, dd] : dropdownView.each()) {
			dd.SelectionChangedThisFrame = false;
			if (captured) continue;
			if (!dd.IsOpen || input.GetMouseDelta().x != 0.0f || input.GetMouseDelta().y != 0.0f || mouseDownThisFrame) {
				dd.NavigationIndex = -1;
			}
			if (!dd.SelectionObserved) {
				dd.LastObservedSelectedIndex = dd.SelectedIndex;
				dd.SelectionObserved = true;
			}
			if (!dd.IsOpen || dd.Options.empty()) continue;
			const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
			if (mouseUi.x == std::numeric_limits<float>::lowest()) continue;

			const Vec2 bl = rect.GetBottomLeft();
			const Vec2 tr = rect.GetTopRight();
			const float width = tr.x - bl.x;
			const float topOfPopup = bl.y;
			// Match GuiRenderer: rows scale with the canvas, so the hit-test must too.
			const float rowH = dd.OptionRowHeight * rect.Scale.x;

			for (int i = 0; i < static_cast<int>(dd.Options.size()); ++i) {
				const float rowTop = topOfPopup - rowH * static_cast<float>(i);
				const float rowBottom = rowTop - rowH;
				if (mouseUi.x >= bl.x && mouseUi.x <= bl.x + width
					&& mouseUi.y >= rowBottom && mouseUi.y <= rowTop)
				{
					dropdownHit.Entity = entity;
					dropdownHit.RowIndex = i;
					// Don't break — last (front-most) dropdown wins. Today
					// only one dropdown is typically open at a time; if
					// multiple are, the iteration order acts as tiebreak.
				}
			}
		}

		// ── 2. Hit-test interactable rects (skip when popup consumed) ─
		// Front-most wins using the same (SortingLayer, SortingOrder, DrawIndex) key as GuiRenderer.
		EntityHandle hovered = entt::null;
		popupConsumes = dropdownHit.Entity != entt::null;

		auto hitView = registry.view<RectTransform2DComponent, InteractableComponent>(entt::exclude<DisabledTag>);
		if (!popupConsumes && !captured) {
			hovered = pick(screenUi);
		}

		// ── 3. Per-entity interaction state machine ──────────────────
		// Hidden widgets drop their edge flags; C# dispatch also queries disabled entities and would re-raise a stale click every frame.
		for (auto&& [entity, interact] : registry.view<InteractableComponent, DisabledTag>().each()) {
			interact.IsHovered = interact.IsMouseDown = interact.IsMouseUp = interact.IsClicked = interact.IsPressed = false;
			interact.ActivatedThisFrame = false;
		}
		for (auto&& [entity, rect, interact] : hitView.each()) {
			interact.IsHovered     = (entity == hovered);
			interact.IsMouseDown   = false;
			interact.IsMouseUp     = false;
			interact.IsClicked     = false;

			if (!interact.Interactable) {
				interact.IsPressed = false;
				continue;
			}

			if (interact.IsHovered && mouseDownThisFrame) {
				interact.IsMouseDown = true;
				interact.IsPressed = true;
				m_PressedEntity = entity;
			}

			if (!mouseHeld) {
				interact.IsPressed = false;
			}

			if (mouseUpThisFrame) {
				// IsMouseUp fires on the pressed entity regardless of cursor position (drag widgets must see "let go").
				// registry.valid + all_of guard prevents phantom clicks from entity handle reuse after mid-press destruction.
				const bool isPressEntity =
					(m_PressedEntity == entity)
					&& registry.valid(m_PressedEntity)
					&& registry.all_of<InteractableComponent>(m_PressedEntity);

				if (isPressEntity) {
					interact.IsMouseUp = true;
					if (interact.IsHovered) {
						interact.IsClicked = true;
						if (auto* btn = registry.try_get<ButtonComponent>(entity)) {
							if (!btn->OnClick.Bindings.empty()) {
								deferredUiDispatches.push_back({ entity, btn->OnClick.Bindings, false, {} });
							}
						}
					}
				}
			}
		}

		// ── 3c. Further fingers (the mouse follows only the first) ─────
		{
			std::vector<FingerSample> fingers;
			const int touchCount = Input::GetTouchCount();
			fingers.reserve(static_cast<size_t>(touchCount));
			for (int i = 0; i < touchCount; ++i) {
				Touch touch;
				if (!Input::GetTouch(i, touch)) continue;
				if (std::any_of(overlays.begin(), overlays.end(), [&](auto* layer) { return layer->CapturesTouch(touch.Id); })) continue;
				const UiPointer fingerPointer = ResolveUiPointer(touch.Position);
				fingers.push_back({ touch.Id, touch.Phase, fingerPointer.Ui, fingerPointer.OverSurface });
			}
			m_MouseFinger = TrackMouseFinger(m_MouseFinger, fingers);
			if (popupConsumes) fingers.erase(std::remove_if(fingers.begin(), fingers.end(),
				[](const FingerSample& f) { return f.Phase == TouchPhase::Began; }), fingers.end());
			std::vector<EntityHandle> fingerClicks;
			UpdateFingerPresses(registry, fingers, m_MouseFinger, m_PressedEntity,
				pick, m_FingerPresses, fingerClicks);
			for (EntityHandle entity : fingerClicks) {
				if (auto* btn = registry.try_get<ButtonComponent>(entity); btn && !btn->OnClick.Bindings.empty()) {
					deferredUiDispatches.push_back({ entity, btn->OnClick.Bindings, false, {} });
				}
			}
		}

		if (mouseUpThisFrame) {
			m_PressedEntity = entt::null;
		}

		// Front-most hovered Interactable this frame; surfaced to C# via UIEventSystem::GetHoveredEntity.
		m_HoveredEntity = hovered;

		// ── 3a. Cursor swap (UI hover variant) ──────────────────────
		if (Window* win = Application::GetWindow()) {
			bool overInteractable = false;
			if (hovered != entt::null) {
				if (auto* h = registry.try_get<InteractableComponent>(hovered)) {
					overInteractable = h->Interactable;
				}
			}
			win->SetCursorOverUI(overInteractable || captured);
		}

		// ── 3b. Synthesise a click for keyboard / controller activate ──
		// Stamps the same edge flags as a mouse click so widget reactions require no separate focus pathway.
		for (auto&& [entity, rect, interact] : hitView.each()) {
			if (interact.ActivatedThisFrame) {
				if (interact.Interactable) {
					interact.IsClicked   = true;
					interact.IsMouseDown = true;
					// Keyboard activate collapses press-and-release to one tick; stamp both edges to keep the pair invariant.
					interact.IsMouseUp   = true;
					interact.IsPressed   = true;
					if (auto* btn = registry.try_get<ButtonComponent>(entity)) {
						if (!btn->OnClick.Bindings.empty()) {
							deferredUiDispatches.push_back({ entity, btn->OnClick.Bindings, false, {} });
						}
					}
				}
				interact.ActivatedThisFrame = false;
			}
		}

		// ── 4. Dropdown popup actions ────────────────────────────────
		// Done before button/etc. so that closing a dropdown via outside
		// click doesn't also trigger a click on whatever's underneath.
		if (mouseDownThisFrame) {
			// Click outside any open dropdown closes it (without changing
			// selection). This matches OS-typical combo-box behaviour.
			if (!popupConsumes) {
				for (auto&& [entity, rect, dd] : dropdownView.each()) {
					const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
					if (mouseUi.x == std::numeric_limits<float>::lowest()) continue;
					if (dd.IsOpen && !UIDrawOrder::HitTest(registry, entity, rect, mouseUi)) {
						dd.IsOpen = false;
					}
				}
			}
		}
		if (mouseUpThisFrame && popupConsumes) {
			if (registry.valid(dropdownHit.Entity)
				&& registry.all_of<DropdownComponent>(dropdownHit.Entity))
			{
				auto& dd = registry.get<DropdownComponent>(dropdownHit.Entity);
				// Read-only dropdowns ignore selection clicks. We still
				// close the popup so it isn't stuck open after a stray
				// click — UX matches "you can look but can't pick".
				if (!dd.IsReadOnly
					&& dropdownHit.RowIndex >= 0
					&& dropdownHit.RowIndex < static_cast<int>(dd.Options.size()))
				{
					dd.SelectedIndex = dropdownHit.RowIndex;
				}
				dd.IsOpen = false;
			}
		}

		for (auto&& [entity, rect, dd] : dropdownView.each()) {
			if (dd.SelectedIndex != dd.LastObservedSelectedIndex) {
				dd.SelectionChangedThisFrame = true;
				dd.LastObservedSelectedIndex = dd.SelectedIndex;

				if (!dd.OnValueChanged.Bindings.empty()) {
					InspectorEvents::DynamicArg dyn;
					dyn.Kind = InspectorEventArgKind::Int;
					dyn.Encoded = std::to_string(dd.SelectedIndex);
					deferredUiDispatches.push_back({ entity, dd.OnValueChanged.Bindings, true, dyn });
				}
			}
		}
		} // end UIEvent.HitTest scope
		UpdateWidgetVisuals(registry);

		{
		FUNKE_PROFILE_SCOPE("UIEvent.Widgets");
		const WidgetFrame frame{ scene, input, pointer, mouseDownThisFrame, mouseHeld, deferredUiDispatches };
		UpdateControls(frame);
		UpdateInputFields(frame);

		// ── 9. Dropdowns: open/close, sync label ─────────────────────
		for (auto&& [entity, rect, dd] : dropdownView.each()) {
			InteractableComponent* interact = registry.try_get<InteractableComponent>(entity);
			// IsReadOnly: popup refuses to open via user input; IsOpen still settable programmatically.
			if (interact && interact->IsClicked && !popupConsumes && !dd.IsReadOnly) {
				dd.IsOpen = !dd.IsOpen;
			}
			ApplyDropdownVisuals(registry, dd);
		}

		// ── 10. Replay deferred script dispatches (no view is iterating now) ──
		// Collected during the widget views above; firing them here means a handler
		// that destroys an entity / mutates a tracked component can't corrupt an
		// in-progress EnTT iteration. Re-validate each owner — an earlier handler in
		// this same loop may have destroyed it.
		for (const auto& d : deferredUiDispatches) {
			if (!registry.valid(d.Entity)) continue;
			if (d.HasArg) {
				InspectorEvents::FireAllWithDynamicArg(scene, d.Entity, d.Bindings, d.Arg);
			}
			else {
				InspectorEvents::FireAll(scene, d.Entity, d.Bindings);
			}
		}

		// ── 11. Fan out UI events to managed subscribers ─────────────
		ScriptEngine::RaiseUiEventDispatch(scene);
		} // end UIEvent.Widgets scope
	}

	void UIEventSystem::OnDestroy(Scene&) {
		m_PressedEntity = entt::null;
		m_MouseFinger = k_NoFinger;
		m_FingerPresses.clear();
		m_HoveredEntity = entt::null;
#if defined(FNK_PLATFORM_ANDROID)
		Platform::EndKeyboardField(this);
#endif
		// A scene unloaded mid-edit must not leave the on-screen keyboard open.
		if (Window* window = Application::GetWindow()) window->EndTextEditing(this);
		if (m_TextActionsField != entt::null) {
			Platform::HideTextActions();
			m_TextActionsField = entt::null;
		}
	}
} // namespace Funke
