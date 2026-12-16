#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>

#if defined(_WIN32) && defined(FNK_IMPORT_DLL)
#if defined(FUNKE_UI_BUILD)
#define FUNKE_UI_API __declspec(dllexport)
#else
#define FUNKE_UI_API __declspec(dllimport)
#endif
#elif defined(__GNUC__)
#define FUNKE_UI_API __attribute__((visibility("default")))
#else
#define FUNKE_UI_API
#endif

namespace Funke { class Scene; }

namespace Funke::UI {
	using Key = uint64_t;
	enum class Kind : uint32_t { Stack, Row, Column, Scroll, Box, Text, Image, Button, Toggle, Slider, Progress, Spacer, RichText, TextField, Wrap, Grid, Dropdown };
	enum Flags : uint32_t {
		Disabled = 1, SafeArea = 2, BlockPointer = 4, Hidden = 8, ReadOnly = 16, Multiline = 32, Horizontal = 64,
		Draggable = 128, DropTarget = 256, ExcludeSemantics = 512
	};
	enum class EventType : uint32_t {
		Click, Change, Scroll, Focus, Blur, Cancel, Edited, Submitted, AnimationEnd,
		Opened, Closed, DragStart, DragEnter, DragLeave, Drop, DragEnd, DragCancel
	};
	enum class EditAction : uint32_t {
		Insert, Backspace, Delete, Left, Right, Home, End, SelectAll, Submit, NewLine, Up, Down, DocumentStart, DocumentEnd,
		WordLeft, WordRight, DeleteWordLeft, DeleteWordRight, Undo, Redo
	};
	// Anchor and caret are byte offsets in the focused field's UTF-8 string.
	struct TextSelection {
		int Anchor = 0, Caret = 0;
		uint32_t CanUndo = 0, CanRedo = 0;
	};
	struct ScrollMetrics {
		float Offset = 0, Limit = 0, Viewport = 0;
		uint32_t Horizontal = 0;
	};
	enum class Contact : uint32_t { Begin, Move, End, Cancel };
	enum class Curve : uint32_t { Linear, Smooth, EaseIn, EaseOut, BackOut };
	struct Pose {
		float X = 0, Y = 0, Scale = 1, Opacity = 1;
	};
	struct Animation {
		Pose To;
		float Duration = .25f, Delay = 0;
		Curve Easing = Curve::Smooth;
		uint32_t Cycles = 1, Alternate = 0;
	};
	struct Event {
		Key Id;
		EventType Type;
		float Value;
		Key Related = 0;
	};
	struct DragState { Key Source = 0, Target = 0; float X = 0, Y = 0; };
	struct DropdownState { int Count = 0, Selected = 0, Highlighted = -1; };
	struct Composition { std::string_view Text; int Start = 0, Length = 0; };
	// Surrounding text including preedit. All four offsets are UTF-8 bytes.
	struct KeyboardState {
		std::string_view Text;
		int Anchor = 0, Caret = 0, MarkStart = -1, MarkEnd = -1;
	};
	struct Rect {
		float X = 0, Y = 0, Width = 0, Height = 0;
		bool Contains(float x, float y) const {
			return x >= X && y >= Y && x < X + Width && y < Y + Height;
		}
		bool operator==(const Rect&) const = default;
	};
	struct Insets {
		float Left = 0, Top = 0, Right = 0, Bottom = 0;
		bool operator==(const Insets&) const = default;
	};
	enum class Role : uint32_t { Group, Label, Image, Button, Toggle, Slider, Progress, TextField, Scroll, Grid, Dropdown };
	enum SemanticState : uint32_t {
		IsDisabled = 1, IsFocused = 2, IsReadOnly = 4, IsChecked = 8, IsExpanded = 16, IsMultiline = 32,
		IsDraggable = 64, IsDropTarget = 128, IsOffscreen = 256
	};
	enum class Action : uint32_t { Focus = 1, Activate = 2, Increment = 4, Decrement = 8, Reveal = 16, PickUp = 32, Drop = 64, Cancel = 128 };
	struct SemanticNode {
		Key Id, Parent;
		Rect Bounds;
		Role Type;
		uint32_t State, Actions;
		float Value;
		std::string_view Name, Text;
	};
	struct Theme {
		uint32_t Surface = 0x263244ff, Foreground = 0xf3f6faff, Accent = 0x45c8aeff;
		uint32_t Hover = 0x405370ff, Pressed = 0x18202dff, Focus = 0xffce65ff;
		float FontSize = 18;
		bool operator==(const Theme&) const = default;
	};
	// Parent precedes child. Zero size fills available space, -1 measures content.
	struct Widget {
		Key Id = 0, Parent = 0;
		uint64_t Texture = 0;
		Kind Type = Kind::Stack;
		uint32_t Options = 0;
		float Width = 0, Height = 0, X = 0, Y = 0;
		float AlignX = 0, AlignY = 0, Padding = 0, Gap = 0, Weight = 1;
		float Value = 0, FontSize = 0, Duration = 0;
		uint32_t Background = 0, Foreground = 0, Accent = 0;
		uint32_t TextOffset = 0, TextLength = 0;
		uint64_t Material = 0;
		uint32_t Columns = 2;
		float RowHeight = 0;
		uint32_t DragGroup = 0, NameOffset = 0, NameLength = 0;
		bool operator==(const Widget&) const = default;
	};
	struct Input {
		float X = -1, Y = -1, Wheel = 0;
		bool Down = false, Held = false, Up = false;
		bool Next = false, Previous = false, Left = false, Right = false, Activate = false, Cancel = false;
		bool Enabled = true;
		bool Extend = false;
	};
	struct Capture { bool Pointer = false, Navigation = false; };
	struct Draw {
		Rect Bounds, Clip;
		uint32_t Color;
		uint64_t Texture = 0;
		std::string_view Text{};
		float FontSize = 0;
		uint64_t Material = 0;
		bool Rich = false, Left = false;
	};
	struct Stats {
		uint64_t Layouts = 0, Paints = 0, Patches = 0, DroppedEvents = 0;
	};
	using Measure = float (*)(std::string_view text, float size);
	using CaretStep = int (*)(std::string_view text, int offset, bool forward);

	class WidgetTree;
	class Document {
	public:
		FUNKE_UI_API Document();
		FUNKE_UI_API ~Document();
		Document(const Document&) = delete;
		Document& operator=(const Document&) = delete;

		FUNKE_UI_API bool Submit(std::span<const Widget> widgets, std::string_view utf8 = {});
		FUNKE_UI_API Theme Snapshot(WidgetTree& output) const;
		FUNKE_UI_API bool SetTheme(const Theme& theme);
		FUNKE_UI_API bool SetValue(Key id, float value);
		FUNKE_UI_API bool SetText(Key id, std::string_view text);
		FUNKE_UI_API bool GetText(Key id, std::string_view& text) const;
		FUNKE_UI_API Key Focused() const;
		FUNKE_UI_API bool SetFocus(Key id);
		FUNKE_UI_API Key FocusedField() const;
		FUNKE_UI_API bool CanEdit() const;
		FUNKE_UI_API bool IsMultiline() const;
		FUNKE_UI_API std::string_view Selection() const;
		FUNKE_UI_API bool GetSelection(TextSelection& range) const;
		FUNKE_UI_API bool SetSelection(int anchor, int caret);
		FUNKE_UI_API bool Edit(EditAction action, std::string_view text = {}, bool extend = false);
		FUNKE_UI_API bool SetComposition(std::string_view text, int start = -1, int length = 0);
		FUNKE_UI_API bool GetComposition(Composition& composition) const;
		FUNKE_UI_API bool CommitComposition(std::string_view text = {});
		FUNKE_UI_API bool CancelComposition();
		FUNKE_UI_API bool GetKeyboardState(KeyboardState& state) const;
		FUNKE_UI_API bool ApplyKeyboardEdit(KeyboardState state);
		FUNKE_UI_API void SetScreenReaderEnabled(bool enabled);
		FUNKE_UI_API bool ScreenReaderEnabled() const;
		FUNKE_UI_API bool GetDropdown(Key id, DropdownState& state) const;
		FUNKE_UI_API bool SetDropdownOpen(Key id, bool open);
		FUNKE_UI_API DragState GetDrag() const;
		FUNKE_UI_API bool CancelDrag();
		FUNKE_UI_API std::span<const SemanticNode> Semantics();
		FUNKE_UI_API bool Perform(Key id, Action action);
		FUNKE_UI_API bool Touch(int64_t finger, Contact phase, float x, float y);
		FUNKE_UI_API bool Animate(Key id, const Animation& animation);
		FUNKE_UI_API bool StopAnimation(Key id, bool finish = false);
		FUNKE_UI_API bool GetPose(Key id, Pose& pose) const;
		FUNKE_UI_API bool SetScroll(Key id, float offset);
		FUNKE_UI_API bool GetScroll(Key id, ScrollMetrics& metrics) const;
		FUNKE_UI_API bool ScrollIntoView(Key id);
		FUNKE_UI_API void SetMeasure(Measure measure, uint64_t revision, Measure rich = nullptr, CaretStep step = nullptr);
		FUNKE_UI_API void Layout(float width, float height, Insets safe = {});
		FUNKE_UI_API Capture Update(const Input& input, float seconds);
		FUNKE_UI_API std::span<const Draw> Paint();
		FUNKE_UI_API size_t Poll(std::span<Event> output);
		FUNKE_UI_API Key HitTest(float x, float y) const;
		FUNKE_UI_API bool GetGeometry(Key id, Rect& geometry) const;
		FUNKE_UI_API bool SetGeometry(Key id, Rect geometry);
		FUNKE_UI_API bool GetBounds(Key id, Rect& bounds) const;
		FUNKE_UI_API bool GetValue(Key id, float& value) const;
		FUNKE_UI_API Stats GetStats() const;

	private:
		struct Data;
		std::unique_ptr<Data> m_Data;
	};

	// One screen document per scene and one per world canvas root.
	enum class ScreenReaderAdapter : uint32_t { None, WindowsMSAA, Android, VoiceOver };
	FUNKE_UI_API ScreenReaderAdapter GetScreenReaderAdapter(const Document& document);
	// Window pixels from the latest native presentation. Views are indexed back to front.
	FUNKE_UI_API bool GetScreenReaderBounds(const Document& document, Key key, Rect& bounds, uint32_t view = 0);
	FUNKE_UI_API Key ScreenReaderHitTest(const Document& document, float x, float y);
	FUNKE_UI_API Document* Mount(Scene& scene);
	FUNKE_UI_API void Unmount(Scene& scene);
	// Remount missing scene components without resetting existing live documents.
	FUNKE_UI_API bool RestoreAuthored(Scene& scene);
	FUNKE_UI_API Document* MountWorld(Scene& scene, uint64_t entityId, float width, float height);
	FUNKE_UI_API void Unmount(Document& document);
	FUNKE_UI_API Document* Authored(Scene& scene, uint64_t entityId);
}
