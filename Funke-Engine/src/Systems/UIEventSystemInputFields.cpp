#include "pch.hpp"
#include "Systems/UIEventSystemInternal.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/ScrollRectComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCodes.hpp"
#include "Core/Log.hpp"
#include "Core/Time.hpp"
#include "Core/Platform.hpp"
#include "Core/PlatformShortcuts.hpp"
#include "Core/Window.hpp"
#include "Graphics/Text/Font.hpp"
#include "Graphics/Text/TextRenderer.hpp"
#include "Graphics/Text/TextEncoding.hpp"
#include "Gui/InputFieldEditing.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Funke {
	using namespace UIEventDetail;

	using namespace InputFieldEditing;

	namespace {
		constexpr float k_KeyHoldDelay = 0.4f;
		constexpr float k_KeyHoldRate = 0.04f;
	}

	void UIEventSystem::UpdateInputFields(const WidgetFrame& frame) {
		Scene& scene = frame.Target;
		auto& registry = scene.GetRegistry();
		Input& input = frame.Events;
		const Vec2 screenUi = frame.Pointer.Ui;
		const bool mouseDownThisFrame = frame.MouseDown;
		const bool mouseHeld = frame.MouseHeld;
		auto& deferredUiDispatches = frame.Dispatches;
		const int vpW = frame.Pointer.SurfaceWidth;
		const int vpH = frame.Pointer.SurfaceHeight;

		auto inputView = registry.view<InteractableComponent, InputFieldComponent>(entt::exclude<DisabledTag>);
		const float dt = Time::GetUnscaledDeltaTime();
		const bool shortcutDown = PlatformShortcuts::IsPrimaryDown();
		const bool shiftDown = input.GetKey(KeyCode::LeftShift) || input.GetKey(KeyCode::RightShift);

		// First pass: figure out which field (if any) was just clicked.
		EntityHandle clickedField = entt::null;
		// Soft-keyboard typing and deleting arrive as whole-field text edits, not as key presses.
		bool keyboardEdited = false;
		for (auto&& [entity, interact, field] : inputView.each()) {
#if defined(FNK_PLATFORM_ANDROID)
			if (field.IsFocused && !field.IsReadOnly) {
				if (auto edit = Platform::PollKeyboardField(this, static_cast<uint32_t>(entity), field.Text,
					field.SelectionAnchorBytePos, field.CaretBytePos)) {
					keyboardEdited |= edit->Text != field.Text;
					ApplyKeyboardSelection(field, edit->Text, edit->Anchor, edit->Caret);
				}
			}
#endif
			field.SubmittedThisFrame = false;
			if (interact.IsMouseDown) {
				clickedField = entity;
			}
		}

		// Apply focus / start-of-drag for the clicked field, defocus the
		// rest. A click anywhere outside any field also defocuses all.
		if (clickedField != entt::null) {
			for (auto&& [entity, interact, field] : inputView.each()) {
				if (entity == clickedField) {
					const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
					if (mouseUi.x == std::numeric_limits<float>::lowest()) continue;
					field.IsFocused = true;
					ClampCaret(field);
					const int byte = ByteFromMouseX(registry, field, mouseUi);
					field.CaretBytePos = byte;
					if (!shiftDown) {
						field.SelectionAnchorBytePos = byte;
					}
					field.MouseSelecting = true;
					field.MouseDownX = mouseUi.x;
					field.MouseDownY = mouseUi.y;
					field.PressHoldTime = 0.0f;
					field.LongPressFired = false;
				}
				else {
					field.IsFocused = false;
					field.MouseSelecting = false;
				}
			}
		}
		else if (mouseDownThisFrame) {
			for (auto&& [entity, interact, field] : inputView.each()) {
				field.IsFocused = false;
				field.MouseSelecting = false;
			}
		}

		// Drag-to-select: while the mouse is held and we started inside the
		// field's rect, every frame's cursor position updates the caret.
		// The anchor stays put, so the selection grows / shrinks naturally.
		// Phones: holding still on a field selects the word under the finger and opens the system's
		// Cut / Copy / Paste toolbar; releasing a drag-selection opens it too.
		constexpr bool k_TouchTextActions = FNK_PLATFORM_MOBILE != 0;
		constexpr float k_LongPressSeconds = 0.45f;
		EntityHandle showTextActionsFor = entt::null;
		for (auto&& [entity, interact, field] : inputView.each()) {
			const Vec2 mouseUi = PointerForEntity(scene, entity, screenUi);
			const bool hasPointer = mouseUi.x != std::numeric_limits<float>::lowest();
			if (hasPointer && field.MouseSelecting && mouseHeld) {
				// Only extend the selection once the cursor moves past a few pixels (or a
				// selection already exists). A jittery click otherwise creates a tiny
				// unintended selection that the next keystroke would replace, snapping the caret back.
				const float ddx = mouseUi.x - field.MouseDownX;
				const float ddy = mouseUi.y - field.MouseDownY;
				const float moved = ddx * ddx + ddy * ddy;
				if (k_TouchTextActions && moved <= 100.0f && !HasSelection(field)) {
					field.PressHoldTime += dt;
					if (field.PressHoldTime >= k_LongPressSeconds && !field.LongPressFired) {
						field.LongPressFired = true;
						field.MouseSelecting = false;
						SelectWordAt(field, field.CaretBytePos);
						showTextActionsFor = entity;
						continue;
					}
				}
				if (moved > 16.0f || field.CaretBytePos != field.SelectionAnchorBytePos) {
					field.CaretBytePos = ByteFromMouseX(registry, field, mouseUi);
					field.CaretDesiredX = -1.0f; // mouse caret move resets the vertical goal column
				}
			}
			if (!mouseHeld) {
				if (k_TouchTextActions && field.MouseSelecting && field.IsFocused && HasSelection(field)) {
					showTextActionsFor = entity;
				}
				field.MouseSelecting = false;
			}
		}
		const Platform::TextAction textAction = Platform::PollTextAction();

		// Per-frame typed text + special keys. We drain the char buffer
		// once per frame and only apply it to the focused field; the same
		// goes for shortcut keys.
		const std::string typedText = input.GetTypedTextUtf8();
		const bool enterPressed = input.GetKeyDownForUI(KeyCode::Enter)
			|| input.GetKeyDownForUI(KeyCode::KpEnter);

		for (auto&& [entity, interact, field] : inputView.each()) {
			if (!field.IsFocused) {
				// Reset hold-to-repeat timers so refocusing the field
				// doesn't immediately fire a leftover repeat.
				field.BackspaceHoldTime = 0.0f;
				field.BackspaceRepeatAccumulator = 0.0f;
				field.DeleteHoldTime = 0.0f;
				field.DeleteRepeatAccumulator = 0.0f;
				field.LeftHoldTime = 0.0f;
				field.LeftRepeatAccumulator = 0.0f;
				field.RightHoldTime = 0.0f;
				field.RightRepeatAccumulator = 0.0f;
				field.UpHoldTime = 0.0f;
				field.UpRepeatAccumulator = 0.0f;
				field.DownHoldTime = 0.0f;
				field.DownRepeatAccumulator = 0.0f;
				field.CaretDesiredX = -1.0f;
				continue;
			}

			ClampCaret(field);

			// ── Shortcuts ─────────────────────────────────────────
			// Goal-column bookkeeping: the goal column survives consecutive Up/Down
				// presses but is invalidated by any horizontal caret change or edit, which
				// we detect at the end of the block by diffing against this snapshot.
				const int caretBefore = field.CaretBytePos;
				const size_t textSizeBefore = field.Text.size();
				bool didVerticalNav = false;

				// Keyboard shortcuts and the phone's text toolbar share one path.
				const Platform::TextAction fieldAction = entity == m_TextActionsField ? textAction : Platform::TextAction::None;
				const bool wantSelectAll = (shortcutDown && input.GetKeyDown(KeyCode::A)) || fieldAction == Platform::TextAction::SelectAll;
				const bool wantCut = (shortcutDown && input.GetKeyDown(KeyCode::X)) || fieldAction == Platform::TextAction::Cut;
				const bool wantCopy = (shortcutDown && input.GetKeyDown(KeyCode::C)) || fieldAction == Platform::TextAction::Copy || wantCut;
				const bool wantPaste = (shortcutDown && input.GetKeyDown(KeyCode::V)) || fieldAction == Platform::TextAction::Paste;
				{
				if (wantSelectAll) {
					field.SelectionAnchorBytePos = 0;
					field.CaretBytePos = static_cast<int>(field.Text.size());
					// The toolbar closes on a tap; reopen it for the new selection like Android does.
					if (fieldAction == Platform::TextAction::SelectAll && !field.Text.empty()) showTextActionsFor = entity;
				}
				// Password fields never leave the field.
				if (wantCopy && !field.IsSecret) {
					auto [lo, hi] = SelectionRange(field);
					if (lo != hi) {
						if (Window* w = Application::GetWindow()) {
							w->SetClipboardString(field.Text.substr(lo, hi - lo));
						}
						// Cut mutates Text — read-only fields stay
						// copy-only.
						if (wantCut && !field.IsReadOnly) {
							DeleteSelection(field);
						}
					}
				}
				if (wantPaste && !field.IsReadOnly) {
					if (Window* w = Application::GetWindow()) {
						const std::string clip = w->GetClipboardString();
						if (!clip.empty()) {
							// Only multiline Standard fields keep line breaks; CR, LF and
							// CRLF all normalise to a single '\n'. Every other field type
							// (and non-multiline) is single-line, so breaks are dropped.
							const bool keepNewlines = field.Multiline
								&& field.ContentType == InputContentType::Standard;
							// The paste replaces the active selection; simulate that deletion up front so both
							// the content-type filter and the line-limit budget see the post-delete text.
							auto [lo, hi] = SelectionRange(field);
							std::string existingAfterDelete = field.Text;
							int caretAfterDelete = field.CaretBytePos;
							if (lo != hi) {
								existingAfterDelete.erase(lo, hi - lo);
								caretAfterDelete = lo;
							}
							// Multiline LineLimit: a paste may add at most (LineLimit - lines after delete) breaks.
							const int maxNewBreaks = (field.LineLimit > 0)
								? std::max(0, field.LineLimit - LineCount(existingAfterDelete))
								: -1; // -1 = unlimited
							int addedBreaks = 0;
							std::string sanitized;
							sanitized.reserve(clip.size());
							for (size_t ci = 0; ci < clip.size(); ++ci) {
								const char c = clip[ci];
								if (c == '\r') {
									if (keepNewlines && (maxNewBreaks < 0 || addedBreaks < maxNewBreaks)) { sanitized.push_back('\n'); ++addedBreaks; }
									if (ci + 1 < clip.size() && clip[ci + 1] == '\n') ++ci; // swallow LF of CRLF
									continue;
								}
								if (c == '\n') { if (keepNewlines && (maxNewBreaks < 0 || addedBreaks < maxNewBreaks)) { sanitized.push_back('\n'); ++addedBreaks; } continue; }
								sanitized.push_back(c);
							}
							const std::string filtered = FilterByContentType(
								field.ContentType, sanitized,
								existingAfterDelete, caretAfterDelete, keepNewlines);
							if (!filtered.empty()) {
								InsertAtCaret(field, filtered);
							}
						}
					}
				}
			}

			// ── Caret navigation ──────────────────────────────────
			auto moveLeftOnce = [&]() {
				if (HasSelection(field) && !shiftDown) {
					const int lo = std::min(field.CaretBytePos, field.SelectionAnchorBytePos);
					field.CaretBytePos = lo;
					field.SelectionAnchorBytePos = lo;
				}
				else {
					field.CaretBytePos = PrevCaretStop(field.Text, field.CaretBytePos);
					if (!shiftDown) field.SelectionAnchorBytePos = field.CaretBytePos;
				}
			};
			auto moveRightOnce = [&]() {
				if (HasSelection(field) && !shiftDown) {
					const int hi = std::max(field.CaretBytePos, field.SelectionAnchorBytePos);
					field.CaretBytePos = hi;
					field.SelectionAnchorBytePos = hi;
				}
				else {
					field.CaretBytePos = NextCaretStop(field.Text, field.CaretBytePos);
					if (!shiftDown) field.SelectionAnchorBytePos = field.CaretBytePos;
				}
			};

			// Up/Down: move the caret to the visual line above/below, keeping the goal
				// column (CaretDesiredX). dir = -1 (up) / +1 (down). Past the first/last line
				// the caret snaps to the very start/end, mirroring common text editors.
				auto moveVerticalOnce = [&](int dir) {
					didVerticalNav = true;
					const InputTextLayout layout = ResolveInputTextLayout(registry, field);
					if (!layout.Valid) return; // font not ready this frame; skip the move
					std::vector<std::pair<int, int>> lines = InputVisualLines(layout, field.Text);
					const int li = VisualLineOfByte(lines, std::clamp(field.CaretBytePos, 0, static_cast<int>(field.Text.size())));
					const int targetLine = li + dir;
					if (targetLine < 0) {
						field.CaretBytePos = 0;
						if (!shiftDown) field.SelectionAnchorBytePos = field.CaretBytePos;
						return;
					}
					if (targetLine > static_cast<int>(lines.size()) - 1) {
						field.CaretBytePos = static_cast<int>(field.Text.size());
						if (!shiftDown) field.SelectionAnchorBytePos = field.CaretBytePos;
						return;
					}
					const auto [curStart, curEnd] = lines[li];
					const auto [tStart, tEnd] = lines[targetLine];
					// Establish the goal column (where the caret is drawn, bidi-aware) on the first vertical move, then reuse it.
					if (field.CaretDesiredX < 0.0f) {
						const int caret = std::clamp(field.CaretBytePos, curStart, curEnd);
						field.CaretDesiredX = TextShaping::CaretX(*layout.FontPtr, field.Text,
							{ static_cast<size_t>(curStart), static_cast<size_t>(curEnd) }, static_cast<size_t>(caret),
							layout.LetterSpacing, layout.Bold, layout.Direction) * layout.Scale;
					}
					const int newCaret = ByteFromRelativeX(*layout.FontPtr, field.Text, field.CaretDesiredX, layout.Scale,
						layout.LetterSpacing, layout.Bold, layout.Direction, static_cast<size_t>(tStart), static_cast<size_t>(tEnd));
					field.CaretBytePos = std::clamp(newCaret, tStart, tEnd);
					if (!shiftDown) field.SelectionAnchorBytePos = field.CaretBytePos;
				};

				if (input.GetKeyDown(KeyCode::Left)) {
					moveLeftOnce();
					field.LeftHoldTime = 0.0f;
					field.LeftRepeatAccumulator = 0.0f;
				}
			else if (input.GetKey(KeyCode::Left)) {
				field.LeftHoldTime += dt;
				if (field.LeftHoldTime >= k_KeyHoldDelay) {
					field.LeftRepeatAccumulator += dt;
					while (field.LeftRepeatAccumulator >= k_KeyHoldRate) {
						field.LeftRepeatAccumulator -= k_KeyHoldRate;
						moveLeftOnce();
					}
				}
			}
			else {
				field.LeftHoldTime = 0.0f;
				field.LeftRepeatAccumulator = 0.0f;
			}

			if (input.GetKeyDown(KeyCode::Right)) {
				moveRightOnce();
				field.RightHoldTime = 0.0f;
				field.RightRepeatAccumulator = 0.0f;
			}
			else if (input.GetKey(KeyCode::Right)) {
				field.RightHoldTime += dt;
				if (field.RightHoldTime >= k_KeyHoldDelay) {
					field.RightRepeatAccumulator += dt;
					while (field.RightRepeatAccumulator >= k_KeyHoldRate) {
						field.RightRepeatAccumulator -= k_KeyHoldRate;
						moveRightOnce();
					}
				}
			}
			else {
				field.RightHoldTime = 0.0f;
				field.RightRepeatAccumulator = 0.0f;
			}
			if (input.GetKeyDown(KeyCode::Up)) {
					moveVerticalOnce(-1);
					field.UpHoldTime = 0.0f;
					field.UpRepeatAccumulator = 0.0f;
				}
				else if (input.GetKey(KeyCode::Up)) {
					didVerticalNav = true; // hold keeps the goal column alive between repeats
					field.UpHoldTime += dt;
					if (field.UpHoldTime >= k_KeyHoldDelay) {
						field.UpRepeatAccumulator += dt;
						while (field.UpRepeatAccumulator >= k_KeyHoldRate) {
							field.UpRepeatAccumulator -= k_KeyHoldRate;
							moveVerticalOnce(-1);
						}
					}
				}
				else {
					field.UpHoldTime = 0.0f;
					field.UpRepeatAccumulator = 0.0f;
				}

				// Down arrow is KeyCode::Bottom (value 264).
				if (input.GetKeyDown(KeyCode::Bottom)) {
					moveVerticalOnce(1);
					field.DownHoldTime = 0.0f;
					field.DownRepeatAccumulator = 0.0f;
				}
				else if (input.GetKey(KeyCode::Bottom)) {
					didVerticalNav = true;
					field.DownHoldTime += dt;
					if (field.DownHoldTime >= k_KeyHoldDelay) {
						field.DownRepeatAccumulator += dt;
						while (field.DownRepeatAccumulator >= k_KeyHoldRate) {
							field.DownRepeatAccumulator -= k_KeyHoldRate;
							moveVerticalOnce(1);
						}
					}
				}
				else {
					field.DownHoldTime = 0.0f;
					field.DownRepeatAccumulator = 0.0f;
				}

				if (input.GetKeyDown(KeyCode::Home)) {
					field.CaretBytePos = 0;
					if (!shiftDown) field.SelectionAnchorBytePos = 0;
				}
			if (input.GetKeyDown(KeyCode::End)) {
				field.CaretBytePos = static_cast<int>(field.Text.size());
				if (!shiftDown) field.SelectionAnchorBytePos = field.CaretBytePos;
			}

			// ── Backspace (one-shot + hold-to-repeat) ─────────────
			if (input.GetKeyDown(KeyCode::Backspace)) {
				if (!field.IsReadOnly) BackspaceOnce(field);
				field.BackspaceHoldTime = 0.0f;
				field.BackspaceRepeatAccumulator = 0.0f;
			}
			else if (input.GetKey(KeyCode::Backspace) && !field.IsReadOnly) {
				field.BackspaceHoldTime += dt;
				if (field.BackspaceHoldTime >= k_KeyHoldDelay) {
					field.BackspaceRepeatAccumulator += dt;
					while (field.BackspaceRepeatAccumulator >= k_KeyHoldRate) {
						field.BackspaceRepeatAccumulator -= k_KeyHoldRate;
						BackspaceOnce(field);
					}
				}
			}
			else {
				field.BackspaceHoldTime = 0.0f;
				field.BackspaceRepeatAccumulator = 0.0f;
			}

			// ── Delete (mirror of Backspace) ──────────────────────
			if (input.GetKeyDown(KeyCode::Delete)) {
				if (!field.IsReadOnly) DeleteOnce(field);
				field.DeleteHoldTime = 0.0f;
				field.DeleteRepeatAccumulator = 0.0f;
			}
			else if (input.GetKey(KeyCode::Delete) && !field.IsReadOnly) {
				field.DeleteHoldTime += dt;
				if (field.DeleteHoldTime >= k_KeyHoldDelay) {
					field.DeleteRepeatAccumulator += dt;
					while (field.DeleteRepeatAccumulator >= k_KeyHoldRate) {
						field.DeleteRepeatAccumulator -= k_KeyHoldRate;
						DeleteOnce(field);
					}
				}
			}
			else {
				field.DeleteHoldTime = 0.0f;
				field.DeleteRepeatAccumulator = 0.0f;
			}

			// ── Typed characters ──────────────────────────────────
			if (!typedText.empty() && !shortcutDown && !field.IsReadOnly) {
				auto [lo, hi] = SelectionRange(field);
				std::string existingAfterDelete = field.Text;
				int caretAfterDelete = field.CaretBytePos;
				if (lo != hi) {
					existingAfterDelete.erase(lo, hi - lo);
					caretAfterDelete = lo;
				}
				const std::string filtered = FilterByContentType(
					field.ContentType, typedText,
					existingAfterDelete, caretAfterDelete, (field.Multiline && field.ContentType == InputContentType::Standard));
				if (!filtered.empty()) {
					InsertAtCaret(field, filtered);
				}
			}

			if (enterPressed) {
				if (field.Multiline && !field.IsReadOnly && field.ContentType == InputContentType::Standard) {
					// Multiline Standard fields: Enter inserts a newline (no-op once the line limit is hit).
					// Enter replaces the selection with a newline; count lines after that deletion so
					// replacing a multi-line selection at the limit isn't wrongly blocked.
					auto [elo, ehi] = SelectionRange(field);
					std::string afterDelete = field.Text;
					if (elo != ehi) afterDelete.erase(elo, ehi - elo);
					if (field.LineLimit <= 0 || LineCount(afterDelete) < field.LineLimit) {
						InsertAtCaret(field, "\n");
					}
				}
				else {
					field.SubmittedThisFrame = true;
				}
			}

				// Any non-vertical caret move or edit this frame drops the goal column;
				// idle frames and consecutive Up/Down keep it (see moveVerticalOnce).
				if (!didVerticalNav
					&& (field.CaretBytePos != caretBefore || field.Text.size() != textSizeBefore)) {
					field.CaretDesiredX = -1.0f;
				}

				ClampCaret(field);
		}

		// ── Input field event dispatch ────────────────────────────────
		for (auto&& [entity, interact, field] : inputView.each()) {
			if (!field.ValueObserved) {
				field.LastObservedText = field.Text;
				field.ValueObserved = true;
			}

			if (field.Text != field.LastObservedText) {
				if (!field.OnValueChanged.Bindings.empty()) {
					InspectorEvents::DynamicArg dyn;
					dyn.Kind = InspectorEventArgKind::String;
					dyn.Encoded = field.Text;
					deferredUiDispatches.push_back({ entity, field.OnValueChanged.Bindings, true, dyn });
				}
				field.LastObservedText = field.Text;
			}

			if (field.SubmittedThisFrame && !field.OnSubmitted.Bindings.empty()) {
				InspectorEvents::DynamicArg dyn;
				dyn.Kind = InspectorEventArgKind::String;
				dyn.Encoded = field.Text;
				deferredUiDispatches.push_back({ entity, field.OnSubmitted.Bindings, true, dyn });
			}
		}

		// Caret/selection are painted as separate quads by GuiRenderer — not injected into Text — so layout stays stable.
			std::vector<std::pair<EntityHandle, bool>> deferredInputScrollbarEnable;
		for (auto&& [entity, interact, field] : inputView.each()) {
			field.ScrollOffsetX = ComputeInputScrollX(registry, field);
			UpdateInputVerticalScroll(registry, input, field, interact.IsHovered, deferredInputScrollbarEnable);
			if (field.TextEntity == entt::null || !registry.valid(field.TextEntity)) continue;
			if (!registry.all_of<TextRendererComponent>(field.TextEntity)) continue;
			auto& tc = registry.get<TextRendererComponent>(field.TextEntity);

			const bool hasContent = !field.Text.empty();
			const bool useText = hasContent || field.IsFocused;
			if (useText && hasContent && field.IsSecret) {
				tc.Text = MaskTextForSecret(field.Text);
			}
			else {
				tc.Text = useText ? field.Text : field.PlaceholderText;
			}
			tc.Color = useText ? field.TextColor : field.PlaceholderColor;
		}

			// Apply scrollbar auto-hide after the inputView iteration (SetEnabled toggles
			// DisabledTag, a structural change unsafe mid view-iteration). Mirrors ScrollRect.
			for (const auto& [scrollbar, desiredEnabled] : deferredInputScrollbarEnable) {
				SetEntityEnabled(scene, scrollbar, desiredEnabled);
			}

		// On-screen keyboard (phones/tablets): open while an editable field is focused; closing it ends editing.
		if (Window* window = Application::GetWindow()) {
			InputFieldComponent* edited = nullptr;
			InteractableComponent* editedInteract = nullptr;
			const RectTransform2DComponent* editedRect = nullptr;
			EntityHandle editedEntity = entt::null;
			for (auto&& [entity, interact, field] : inputView.each()) {
				if (!field.IsFocused || field.IsReadOnly) continue;
				edited = &field;
				editedInteract = &interact;
				editedRect = registry.try_get<RectTransform2DComponent>(entity);
				editedEntity = entity;
				break;
			}
			if (edited && window->WasTextEditingDismissed(this)) {
				edited->IsFocused = false;
				edited->MouseSelecting = false;
				// UIFocusSystem re-focuses the field from its navigation focus unless the Interactable lets go too.
				editedInteract->IsFocused = false;
				edited = nullptr;
			}
			// The text toolbar belongs to one field and one moment: a new tap, typing or losing focus closes it.
			if (m_TextActionsField != entt::null
				&& (editedEntity != m_TextActionsField || mouseDownThisFrame || !typedText.empty() || keyboardEdited
					|| input.GetKeyDown(KeyCode::Backspace) || textAction != Platform::TextAction::None))
			{
				Platform::HideTextActions();
				m_TextActionsField = entt::null;
			}
#if defined(FNK_PLATFORM_ANDROID)
			if (edited && !edited->IsSecret) Platform::SyncKeyboardField(this, static_cast<uint32_t>(editedEntity), edited->Text,
				edited->SelectionAnchorBytePos, edited->CaretBytePos);
			else Platform::EndKeyboardField(this);
#endif
			if (!edited) {
				window->EndTextEditing(this);
			}
			else {
				Window::TextEditRequest request;
				request.Multiline = edited->Multiline;
				if (edited->IsSecret) request.Kind = Window::TextInputKind::Password;
				else if (edited->ContentType == InputContentType::IntegerNumber) request.Kind = Window::TextInputKind::Integer;
				else if (edited->ContentType == InputContentType::DecimalNumber) request.Kind = Window::TextInputKind::Decimal;
				if (editedRect && editedRect->ResolvedValid) {
					// UI space is centred and y-up; the request wants top-left surface pixels.
					request.Left = editedRect->ResolvedMin.x + static_cast<float>(vpW) * 0.5f;
					request.Top = static_cast<float>(vpH) * 0.5f - editedRect->ResolvedMax.y;
					request.Width = editedRect->ResolvedMax.x - editedRect->ResolvedMin.x;
					request.Height = editedRect->ResolvedMax.y - editedRect->ResolvedMin.y;
				}
				auto keyboardRequest = request;
#if defined(FNK_PLATFORM_ANDROID)
				// Android pans the surface to expose its native focus rectangle. A tall editor
				// can exceed the remaining window height, so track the actual visual line.
				if (edited->Multiline && editedRect && editedRect->ResolvedValid) {
					const auto layout = ResolveInputTextLayout(registry, *edited);
					if (layout.Valid && layout.LineHeight > 0) {
						const auto lines = InputVisualLines(layout, edited->Text);
						const int line = VisualLineOfByte(lines, edited->CaretBytePos);
						const float center = layout.CenterY - line * layout.LineHeight;
						keyboardRequest.Height = std::min(request.Height, 2.0f * layout.LineHeight);
						keyboardRequest.Top = std::clamp(vpH * 0.5f - center - keyboardRequest.Height * 0.5f,
							request.Top, request.Top + request.Height - keyboardRequest.Height);
					}
				}
#endif
				window->BeginTextEditing(keyboardRequest, this);

				if (showTextActionsFor == editedEntity) {
					const bool hasSelection = HasSelection(*edited);
					const bool canCopy = hasSelection && !edited->IsSecret;
					int flags = 0;
					if (canCopy) flags |= Platform::TextActionCut | Platform::TextActionCopy;
					if (!window->GetClipboardString().empty()) flags |= Platform::TextActionPaste;
					auto [lo, hi] = SelectionRange(*edited);
					if (!edited->Text.empty() && (hi - lo) < static_cast<int>(edited->Text.size())) flags |= Platform::TextActionSelectAll;
					if (window->ShowTextActions(request, flags)) m_TextActionsField = editedEntity;
				}
			}
		}
	}
} // namespace Funke
