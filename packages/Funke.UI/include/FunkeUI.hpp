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

namespace Funke { class Scene; class UIWindow; }

namespace Funke::UI {
	using Key = uint64_t;
	// Segmented and Tabs take newline-separated choices like Dropdown; their value is the selected index.
	// The pointer shape a document asks for; hosts map it onto the OS cursor.
	enum class Cursor : uint8_t { Default, Text, Pointer, ResizeHorizontal, ResizeVertical, ResizeDiagonal, ResizeAntiDiagonal, Move, NotAllowed };

	enum class Kind : uint32_t {
		Stack, Row, Column, Scroll, Box, Text, Image, Button, Toggle, Slider, Progress, Spacer, RichText, TextField, Wrap, Grid, Dropdown,
		Checkbox, Radio, Segmented, Tabs, Spinner,
		// Underlined text in the theme's Link color that emits Click, like a hyperlink.
		Link,
		// Children share the space by Weight with draggable dividers between them; side by side with Horizontal,
		// otherwise stacked. Dragging emits Change with the divider's index as Value; GetSplitShares reads the sizes.
		// ReadOnly freezes the dividers.
		Split,
		// A stroke along the widget's diagonal, for charts and connectors: from the top left to the bottom right, or with
		// Value 1 from the bottom left to the top right. Sizes may be fractions of a pixel: a width or height of 0.01 draws it
		// straight (zero would fill the parent). BorderWidth is its
		// thickness (default 2) and Background its color (default the text color); the ends are round, or square with a
		// negative Radius.
		Line,
		// A vector shape from SVG path data in the widget's text (M L H V C S Q T A Z, absolute and relative). Coordinates
		// are canvas units from the widget's top left; with Fit Contain or Cover the shape's bounds scale into the widget
		// (moves count, so "M0 0M24 24" frames a 24-unit icon). Background fills it (BackgroundEnd and GradientAngle make
		// a gradient), BorderWidth strokes it with BorderColor (zero takes the text color) and round joins; Gap > 0 dashes
		// the stroke, shifted by Value. A size of -1 takes the shape's extent. Shadows follow the shape.
		Path
	};
	// Style bits of boxes and paths (text widgets read FontStyle there): a radial instead of a linear gradient, and
	// the even-odd fill rule instead of nonzero for paths. ConicGradient (paths) turns the fill around the center of the
	// shape's bounds: from Background at GradientAngle clockwise to BackgroundEnd over Slice degrees (zero is a full
	// turn); outside that span the nearer end's color holds. InnerShadow casts the shadow (ShadowColor, ShadowBlur,
	// ShadowX/Y) inside the shape instead of behind it. The blend bits mix the widget's own fill, image or shape with what
	// is behind: add, multiply or screen. A gradient's extra colors come from the hint of boxes and paths: "position
	// color" pairs such as "0.4 #ff8800, 0.7 #ffd34fcc" between Background (0) and BackgroundEnd (1).
	enum ShapeStyle : uint32_t {
		RadialGradient = 4, EvenOdd = 8, ConicGradient = 16, InnerShadow = 32,
		BlendAdd = 64, BlendMultiply = 128, BlendScreen = 192, BlendDarken = 256, BlendLighten = 320, BlendMask = 448,
		AlphaPreview = 512, // Show the exact fill over a gray checkerboard, including transparent black.
		CustomSelection = 1024, // Children draw the selected state. Keep Selected semantics and normal hover feedback.
		CustomFocus = 2048, // The control supplies its own focus indicator.
		FieldFrame = 4096, // A text field directly inside this container uses its outline, including any icons or prefix.
		PixelSnapImage = 8192 // Align screen-space image icons to physical pixels after fitting and display scaling.
	};
	enum Flags : uint32_t {
		Disabled = 1, SafeArea = 2, BlockPointer = 4, Hidden = 8, ReadOnly = 16, Multiline = 32, Horizontal = 64,
		Draggable = 128, DropTarget = 256, ExcludeSemantics = 512,
		// This widget and its descendants fade in when added, fade out when removed and slide when a submission moves them.
		Animated = 1024,
		// A text field shows bullets instead of its text and refuses to copy it.
		Password = 2048,
		// Any widget becomes touchable and reports PointerDown, PointerMove, PointerUp, LongPress, Swipe and Pinch.
		PointerEvents = 4096,
		// Children are clipped to this widget's rounded corners, not just its rectangle.
		ClipChildren = 8192,
		// Highlighted as the chosen item of a list; screen readers report it as selected.
		Selected = 16384,
		// Dims everything behind it with the theme's Scrim and takes all input; a tap outside or Escape emits Cancel on it.
		Modal = 32768,
		// Like Modal without the dimming: a tap outside closes it through Cancel.
		Popover = 65536,
		// This widget and its descendants lay out right to left: rows, alignment, sliders, switches and text mirror.
		RightToLeft = 131072,
		// A control that draws only its focus ring and takes no pointer input: focus, arrow keys and screen readers still
		// drive its value. Custom controls drawn from other widgets put one under their drawing for keyboard and
		// accessibility, and handle the pointer themselves.
		Headless = 262144,
		// A multiline text field whose characters carry their own style: bold, italic, underline, strikethrough, a color
		// and a highlight, set with Document::Format and Ctrl+B, I and U. Its text is markup: <b>, <i>, <u>, <s>,
		// <color=#rrggbb(aa)> and <mark=#rrggbb(aa)>, <size=N>, <h1> to <h3>, <link=url>, <img=uuid w=N h=N> and <li> (a
		// numbered paragraph), with &lt; &gt; &amp; for the literal characters. Kind::RichText labels read the same
		// markup. Submit, SetText and GetText use that markup; selections count bytes of the plain text. Needs Multiline.
		RichEditing = 524288,
		// Takes files dragged from the OS onto it: FileDragEnter and FileDragLeave while they hover, FilesDropped when they
		// land (DroppedFiles reads the paths). The innermost such widget under the point wins; Disabled and ReadOnly
		// refuse files, and a Modal or Popover keeps them inside.
		AcceptFiles = 1048576,
		// Folds open and closed: added under a parent that was already shown, the widget grows from zero height to its
		// content's; given Hidden, it shrinks to zero and then hides. Its children keep their full layout and are cut
		// at its edge, and the widgets after it move with it. Takes min(Transition, 0.2 s) with ease-out; Transition 0
		// snaps. Give it a content height (-1); nested folds entering together grow as one.
		Fold = 2097152,
		// A Scroll widget without its scrollbar, for views that draw their own.
		NoScrollbar = 4194304,
		// A horizontal drag handle for a numeric value. Shows the left/right cursor while hovered or held.
		ScrubHorizontal = 8388608,
		// A window button can take the same click that dismisses a dropdown or popover. Modals still block it.
		TitleBarButton = 16777216
	};
	enum class EventType : uint32_t {
		Click, Change, Scroll, Focus, Blur, Cancel, Edited, Submitted, AnimationEnd,
		// DragStart carries the initial press point in X/Y (Value 1 for keyboard pickup). GetDrag tracks the live point.
		Opened, Closed, DragStart, DragEnter, DragLeave, Drop, DragEnd, DragCancel,
		// Pointer events of PointerEvents widgets. X and Y are canvas units; Related is the finger (0 for the mouse).
		PointerDown, PointerMove, PointerUp,
		// Held 0.5 s without moving.
		LongPress,
		// Released while moving fast: Value is the speed, X and Y the velocity in canvas units per second.
		Swipe,
		// Two fingers on the widget: Value is the distance ratio to when the second finger landed, X and Y the midpoint.
		Pinch,
		// Right-click on any widget: X and Y are the pointer in canvas units.
		ContextMenu,
		// A choice of a menu opened with OpenMenu: Value is its index. The owner gets Closed afterwards.
		Select,
		// Files from the OS on AcceptFiles widgets: dragged over it, dragged away (or the drag ended elsewhere), and
		// dropped on it with Value the number of files and Related the OS drop serial when available. X and Y are canvas units.
		FileDragEnter, FileDragLeave, FilesDropped,
		// A link of a rich text was clicked (Ctrl+click while editing a field): Value is its index for GetLink.
		Link
	};
	enum class TextAlign : uint32_t { Auto, Left, Center, Right };
	// Clip cuts the text at the widget edge, Ellipsis ends it with "…", Wrap breaks it into lines.
	enum class TextOverflow : uint32_t { Clip, Ellipsis, Wrap };
	enum FontStyle : uint32_t { Bold = 1, Italic = 2 };
	// Contain fits the whole image inside the widget, Cover fills the widget and crops the image.
	enum class ImageFit : uint32_t { Stretch, Contain, Cover };
	// The on-screen keyboard a text field asks for; desktops ignore it.
	enum class InputType : uint32_t { Text, Number, Decimal, Email, Url, Phone };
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
	// Rotation is in degrees, clockwise, around the widget's center; it does not change layout.
	struct Pose {
		float X = 0, Y = 0, Scale = 1, Opacity = 1, Rotation = 0;
	};
	enum Channel : uint32_t { ChannelX = 1, ChannelY = 2, ChannelScale = 4, ChannelOpacity = 8, ChannelRotation = 16, AllChannels = 31 };
	// Each track animates only its channels; a new track replaces earlier ones only on the channels they share.
	struct Animation {
		Pose To;
		float Duration = .25f, Delay = 0;
		Curve Easing = Curve::Smooth;
		uint32_t Cycles = 1, Alternate = 0;
		// Channel bits; zero means all of them.
		uint32_t Channels = 0;
	};
	// Special values of Widget::Width and Height: Fill takes the parent's space (or a weighted share in a row or
	// column), Fit measures the content.
	namespace Size {
		inline constexpr float Fill = 0;
		inline constexpr float Fit = -1;
	}
	struct Event {
		Key Id;
		EventType Type;
		float Value;
		Key Related = 0;
		float X = 0, Y = 0;
		// Value as the chosen index of a Segmented, Tabs or Dropdown Change.
		int Index() const { return static_cast<int>(Value + .5f); }
	};
	struct DragState { Key Source = 0, Target = 0; float X = 0, Y = 0; };
	struct DropdownState { int Count = 0, Selected = 0, Highlighted = -1; };
	struct Composition { std::string_view Text; int Start = 0, Length = 0; };
	// Formatting of a RichEditing field. Bold to Strike toggle on the selection (or, with none, for the next typed
	// text); Color and Highlight set the value (zero removes it); Bullets toggles "• " and Numbers a counted "1. " in
	// front of the selected paragraphs; Clear removes all character styles from the selection. Heading makes the
	// selected paragraphs a heading of level 1 to 3 (0 is body text); Size sets the text size in canvas units (0 is
	// the field's).
	enum class FormatAction : uint32_t { Bold, Italic, Underline, Strike, Color, Highlight, Bullets, Clear, Numbers, Heading, Size };
	enum TextStyleBits : uint32_t { StyleBold = 1, StyleItalic = 2, StyleUnderline = 4, StyleStrike = 8 };
	// What the selection of a RichEditing field shares: style bits every character has, a color and highlight when
	// all have the same one (else zero), and whether every selected paragraph is a bullet.
	// Numbers likewise for numbered paragraphs, Heading the level every selected paragraph has (else zero), Size the
	// size all share (else zero) and Link the 1-based link they share (GetLink reads index Link - 1).
	struct TextFormat {
		uint32_t Styles = 0, Color = 0, Highlight = 0, Bullets = 0, Numbers = 0, Heading = 0, Link = 0;
		float Size = 0;
	};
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
	// Link is a link inside a rich text: a child node of its RichText or rich field, named by the link's text.
	enum class Role : uint32_t { Group, Label, Image, Button, Toggle, Slider, Progress, TextField, Scroll, Grid, Dropdown, Link };
	enum SemanticState : uint32_t {
		IsDisabled = 1, IsFocused = 2, IsReadOnly = 4, IsChecked = 8, IsExpanded = 16, IsMultiline = 32,
		IsDraggable = 64, IsDropTarget = 128, IsOffscreen = 256, IsSelected = 512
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
		// Defaults for buttons, toggles, sliders, progress bars, text fields and dropdowns.
		float Radius = 0, BorderWidth = 0;
		uint32_t Border = 0x5a6b88ff;
		// Seconds for enter, exit and move transitions of Animated widgets; 0 turns them and hover fades off.
		float Transition = .22f;
		// The dimming behind Modal widgets.
		uint32_t Scrim = 0x0000008c;
		// Text of Link widgets without a Foreground of their own.
		uint32_t Link = 0x6cb4ffff;
		// The scrollbar thumb of Scroll widgets, and while the mouse is over it or drags it; zero takes the Foreground
		// color, faint. ScrollbarWidth is its thickness in canvas units (zero is 6); hovered it grows by 3.
		uint32_t Scrollbar = 0, ScrollbarHover = 0;
		float ScrollbarWidth = 6;
		bool operator==(const Theme&) const = default;
	};
	// Project follows the project's UI reference resolution, Display the monitor's content scale.
	// Factor multiplies the result; Fixed with factor 1 lays out in window pixels.
	enum class ScaleMode : uint32_t { Project, Display, Fixed };
	struct Scaling {
		ScaleMode Mode = ScaleMode::Project;
		float Factor = 1;
		bool operator==(const Scaling&) const = default;
		bool IsValid() const { return uint32_t(Mode) <= uint32_t(ScaleMode::Fixed) && Factor > 0 && Factor <= 100; }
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
		// Positive sets the value, zero takes the theme's on controls and none elsewhere, negative forces none.
		float Radius = 0, BorderWidth = 0;
		// Zero takes the theme's border color.
		uint32_t BorderColor = 0;
		// Nonzero makes the background a linear gradient from Background to BackgroundEnd. Degrees: 0 runs left to
		// right, 90 top to bottom.
		uint32_t BackgroundEnd = 0;
		float GradientAngle = 0;
		// A soft shadow behind the widget's shape; zero color draws none.
		uint32_t ShadowColor = 0;
		float ShadowBlur = 0, ShadowX = 0, ShadowY = 0;
		// Images: Slice keeps that many texture pixels at each edge unstretched (9-slice). Fit applies without Slice.
		float Slice = 0;
		ImageFit Fit = ImageFit::Stretch;
		// Text: a font asset UUID (zero is the engine default), alignment, overflow and FontStyle bits.
		uint64_t Font = 0;
		TextAlign Align = TextAlign::Auto;
		TextOverflow Overflow = TextOverflow::Clip;
		uint32_t Style = 0;
		// Text fields: keyboard, a limit in characters (zero is none) and the placeholder shown while empty.
		InputType Input = InputType::Text;
		uint32_t MaxLength = 0;
		uint32_t HintOffset = 0, HintLength = 0;
		// Size limits and an aspect ratio (width / height); zero is none. Percent sizes are of the parent's inner
		// size and win over Width and Height.
		float MinWidth = 0, MaxWidth = 0, MinHeight = 0, MaxHeight = 0, Aspect = 0, WidthPercent = 0, HeightPercent = 0;
		// Siblings with a higher ZIndex paint and take input in front; equal values keep tree order.
		int32_t ZIndex = 0;
		// Text fields: caret color (zero is the text color) and seconds per blink cycle (zero is one second, negative
		// keeps the caret steady).
		uint32_t CaretColor = 0;
		float CaretBlink = 0;
		// Glass: what is drawn behind the widget's rounded box shows through blurred by BackdropBlur canvas units, and
		// Refraction bends it near the edges like a lens, by up to that many units. Background tints the glass;
		// overlapping or touching glass siblings melt into one shape. Hosts that cannot read the frame draw the tint.
		// Controls are glass all through (tracks, fills, knobs, boxes), their parts stacked rather than melted; a held
		// knob or a sliding pill stretches into a clear lens.
		float BackdropBlur = 0, Refraction = 0;
		// Corners of their own, clockwise from the top left: zero takes Radius, positive sets the corner, negative keeps
		// it square. Backgrounds, borders, shadows, glass, images and ClipChildren all follow them.
		float RadiusTopLeft = 0, RadiusTopRight = 0, RadiusBottomRight = 0, RadiusBottomLeft = 0;
		// Gradient outlines and text: BorderColor runs to BorderColorEnd, Foreground to ForegroundEnd, along the
		// background's GradientAngle (or radially or conically with those ShapeStyle bits). Zero is a single color.
		uint32_t BorderColorEnd = 0, ForegroundEnd = 0;
		// Dashes of this length (and gaps as long) in the border; zero is a solid border.
		float BorderDash = 0;
		// Filters on the widget and its children as drawn: a blur in canvas units, and color changes where zero is
		// none. Grayscale, Sepia and Invert go from 0 to 1; Brightness, Contrast and Saturation add to a factor of 1
		// (-1 removes it, 1 doubles it); HueRotate turns hues by degrees. They apply within the widget's rounded box to
		// everything drawn there, so give a filtered widget a background of its own.
		float FilterBlur = 0, Grayscale = 0, Sepia = 0, Invert = 0, Brightness = 0, Contrast = 0, Saturation = 0, HueRotate = 0;
		// A light running around the border, for work in progress: this many turns per second (negative runs the other
		// way). Its head is BorderColorEnd (the accent when zero) with a fading tail and a soft glow; BorderWidth is its
		// thickness (2 when zero). It follows the corners and keeps an even speed along long and short sides.
		float BorderSweep = 0;
		// An outline around the letters, this many canvas units wide on every side (at most 256), drawn behind the text and past the
		// widget's box where needed. It takes no room in the layout. Text drawn as glass has none.
		float TextOutline = 0;
		uint32_t TextOutlineColor = 0;
		bool operator==(const Widget&) const = default;
	};
	struct Input {
		float X = -1, Y = -1, Wheel = 0;
		bool Down = false, Held = false, Up = false;
		bool Next = false, Previous = false, Left = false, Right = false, Activate = false, Cancel = false;
		bool Enabled = true;
		bool Extend = false;
		// The secondary (right) mouse button went down this frame.
		bool Secondary = false;
		// Ctrl (Cmd on Apple) is held: a click on a link of a rich field being edited opens it.
		bool Command = false;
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
		// Corner radius, and for an outline its stroke width; both in canvas units. Hosts clamp to half the short side.
		float Radius = 0, Ring = 0;
		// Gradient end color and angle (see Widget::BackgroundEnd); a nonzero Blur makes this a soft shadow.
		uint32_t ColorEnd = 0;
		float Angle = 0, Blur = 0;
		// Images: 9-slice border in texture pixels and fit mode.
		float Slice = 0;
		ImageFit Fit = ImageFit::Stretch;
		// Text font asset (zero is the default) and FontStyle bits; Right aligns text to the bounds' right edge.
		uint64_t Font = 0;
		uint32_t Style = 0;
		bool Right = false;
		// A rounded clip from a ClipChildren ancestor; zero radius means none.
		Rect Mask;
		float MaskRadius = 0;
		// A clip from a ClipChildren path or image ancestor instead of a rounded box: the path data (in MaskView path
		// units over Mask), or an image texture's alpha over Mask.
		std::string_view MaskPath{};
		Rect MaskView;
		uint64_t MaskTexture = 0;
		bool MaskEvenOdd = false;
		// Degrees clockwise around the bounds' center, from the widget's and its ancestors' poses.
		float Rotation = 0;
		// Text of a RightToLeft widget: shape it with a right-to-left base direction.
		bool Rtl = false;
		// A Kind::Path shape: Text holds its path data and View the rectangle in path units that maps onto Bounds.
		// Color fills (ColorEnd, Angle and Radial make a gradient); Stroke and StrokeWidth outline it, dashed by Dash
		// from DashOffset. A path with Blur is its own soft shadow in Color. On text they outline the letters, StrokeWidth
		// on every side.
		bool Path = false, Radial = false, EvenOdd = false, Conic = false;
		Rect View;
		uint32_t Stroke = 0;
		float StrokeWidth = 0, Dash = 0, DashOffset = 0;
		// Glass over a blurred copy of what is behind: blur and lens bend in canvas units; Color is the tint.
		float Backdrop = 0, Refraction = 0;
		// Fades the glass as a whole, tint and backdrop together. Merge lets it melt into touching glass; the parts of
		// one glass control stack instead.
		float Opacity = 1;
		bool Merge = true;
		// 0 normal, 1 add, 2 multiply, 3 screen.
		uint32_t Blend = 0;
		// An inner shadow: Color inside the rounded box (or the path) by its own edge, offset by InsetX/Y, blurred by Blur.
		bool Inset = false;
		float InsetX = 0, InsetY = 0;
		// Extra gradient colors (ShapeStyle's hint format) between Color and ColorEnd.
		std::string_view Stops{};
		// Corners of their own (top left, top right, bottom right, bottom left) when Cornered; Radius otherwise.
		bool Cornered = false;
		float Corners[4] = {};
		// Outlines: Ring (or a path's Stroke) runs to StrokeEnd when nonzero, dashed by Dash.
		uint32_t StrokeEnd = 0;
		// A filter over what is drawn in the rounded box so far: Color is unused, FilterBlur blurs and ColorMatrix
		// (4x5, row-major, RGBA rows with an offset column) changes colors.
		bool Filter = false;
		float FilterBlur = 0;
		float ColorMatrix[20] = { 1, 0, 0, 0, 0,  0, 1, 0, 0, 0,  0, 0, 1, 0, 0,  0, 0, 0, 1, 0 };
		// The widget that drew it.
		Key Owner = 0;
		// A running border light (Widget::BorderSweep): Ring thick, head Color, tail StrokeEnd, at SweepPhase (0 to 1
		// around the outline from the top left, clockwise).
		bool Sweep = false;
		float SweepPhase = 0;
		// Opacity still to apply. Shapes that hosts bake into textures (paths, gradients, corners of their own, gradient
		// and dashed outlines) keep their full colors, so a fade tints one texture instead of baking one per step.
		float Fade = 1;
		// Whether hosts bake the draw's own colors into a texture.
		bool Baked() const {
			if (Backdrop > 0 || Refraction > 0 || Blur > 0 || Inset || Filter || Sweep || Texture) return false;
			return Path || (Text.empty() && (Cornered || ColorEnd || StrokeEnd || Dash > 0));
		}
		// Moves Fade into the colors, for consumers that draw each color directly.
		void ApplyFade() {
			for (uint32_t* rgba : { &Color, &ColorEnd, &Stroke, &StrokeEnd }) *rgba = (*rgba & ~255u) | uint32_t((*rgba & 255) * Fade);
			Fade = 1;
		}
	};
	struct Stats {
		uint64_t Layouts = 0, Paints = 0, Patches = 0, DroppedEvents = 0;
	};
	// A key used by two widgets of one submission. The later widget (at SecondIndex of the submission) is left out and
	// widgets naming the key as parent join the first one.
	struct DuplicateKey {
		Key Id = 0, FirstParent = 0, SecondParent = 0;
		Kind First = Kind::Stack, Second = Kind::Stack;
		uint32_t FirstIndex = 0, SecondIndex = 0;
	};
	using Measure = float (*)(std::string_view text, float size);
	using FontMeasure = float (*)(uint64_t font, std::string_view text, float size, bool rich);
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
		FUNKE_UI_API bool SetTheme(const Theme& theme, uint32_t tooltipBackground, uint32_t tooltipShadow);
		// Tool-window parts: dropdowns show a thin chevron and slider knobs take the accent color.
		FUNKE_UI_API void SetFlatControls(bool enabled);
		// Desktop scroll views get a persistent rounded track, a fixed-width thumb and repeating step buttons.
		FUNKE_UI_API void SetScrollbarArrows(bool enabled);
		// The theme's Transition in seconds (0 when transitions are off).
		FUNKE_UI_API float GetTransition() const;
		FUNKE_UI_API bool SetValue(Key id, float value);
		FUNKE_UI_API bool SetText(Key id, std::string_view text);
		FUNKE_UI_API bool GetText(Key id, std::string_view& text) const;
		FUNKE_UI_API Key Focused() const;
		FUNKE_UI_API bool SetFocus(Key id);
		FUNKE_UI_API Key FocusedField() const;
		// The cursor for the pointer's position: a split divider hovered or dragged, a widget given one with SetCursor
		// (while hovered or pressed), or a text field. ResizeDiagonal runs top-left to bottom-right.
		FUNKE_UI_API Cursor GetCursor() const;
		// Gives a widget a cursor by key; it survives rebuilds. Cursor::Default removes it.
		FUNKE_UI_API void SetCursor(Key id, Cursor cursor);
		FUNKE_UI_API bool CanEdit() const;
		FUNKE_UI_API bool IsMultiline() const;
		FUNKE_UI_API std::string_view Selection() const;
		FUNKE_UI_API bool GetSelection(TextSelection& range) const;
		FUNKE_UI_API bool SetSelection(int anchor, int caret);
		FUNKE_UI_API bool Edit(EditAction action, std::string_view text = {}, bool extend = false);
		// Edits of a text field between BeginEditGroup and EndEditGroup undo and redo as one step: undo restores the
		// text and selection from before the group, redo the text and selection it ended with. Groups nest (the outer
		// one counts). With joinLast the group continues the field's latest step, such as indentation added after Enter.
		FUNKE_UI_API bool BeginEditGroup(Key field, bool joinLast = false);
		FUNKE_UI_API bool EndEditGroup(Key field);
		FUNKE_UI_API bool SetComposition(std::string_view text, int start = -1, int length = 0);
		FUNKE_UI_API bool GetComposition(Composition& composition) const;
		FUNKE_UI_API bool CommitComposition(std::string_view text = {});
		FUNKE_UI_API bool CancelComposition();
		// Formats the selection of a RichEditing field and focuses it; a field that is not focused uses the selection
		// it had when it lost focus, so toolbar buttons can format it.
		FUNKE_UI_API bool Format(Key id, FormatAction action, uint32_t value = 0);
		FUNKE_UI_API bool GetFormat(Key id, TextFormat& format) const;
		// Links the selection of a RichEditing field to `url` (empty removes the link; with no selection, the link
		// around the caret). With no selection and a url, the url goes in as linked text.
		FUNKE_UI_API bool FormatLink(Key id, std::string_view url);
		// Puts an image (a texture asset UUID, its size in canvas units) in place of the selection of a RichEditing
		// field. It is one character on the baseline: the caret steps over it and Backspace removes it. Screen readers
		// say `alt` for it (markup alt="..."); an image without one is skipped.
		FUNKE_UI_API bool InsertImage(Key id, uint64_t texture, float width, float height, std::string_view alt = {});
		// The target of link `index` of a rich field or RichText label, as a Link event's Value or TextFormat::Link - 1.
		FUNKE_UI_API bool GetLink(Key id, uint32_t index, std::string_view& url) const;
		// The control under the pointer, zero when none: for menus that follow the pointer.
		FUNKE_UI_API Key Hovered() const;
		FUNKE_UI_API bool IsPressed(Key id) const;
		// Where the pointer (the mouse, or a finger while it touches) was at the latest Update, in canvas units;
		// false when there is none.
		FUNKE_UI_API bool GetPointer(float& x, float& y) const;
		FUNKE_UI_API bool GetKeyboardState(KeyboardState& state) const;
		FUNKE_UI_API bool ApplyKeyboardEdit(KeyboardState state);
		FUNKE_UI_API void SetScreenReaderEnabled(bool enabled);
		FUNKE_UI_API bool ScreenReaderEnabled() const;
		FUNKE_UI_API bool GetDropdown(Key id, DropdownState& state) const;
		// The visible children's shares of a Split (summing to one) in child order; returns how many there are and
		// fills at most shares.size().
		FUNKE_UI_API size_t GetSplitShares(Key id, std::span<float> shares) const;
		FUNKE_UI_API bool SetDropdownOpen(Key id, bool open);
		// Monochrome textures in choice order for the field and its popup. Pass an empty span to remove them.
		FUNKE_UI_API bool SetDropdownIcons(Key id, std::span<const uint64_t> icons);
		// A popup menu of newline-separated items at (x, y) in canvas units, owned by `owner`, which receives Select
		// with the chosen index and then Closed. `selected` marks an item, -1 none. Replaces any open popup.
		FUNKE_UI_API bool OpenMenu(Key owner, float x, float y, std::string_view items, int selected = -1);
		// Optional monochrome textures in item order. The menu copies the IDs and tints each icon like its label.
		FUNKE_UI_API bool OpenMenu(Key owner, float x, float y, std::string_view items, int selected, std::span<const uint64_t> icons);
		FUNKE_UI_API bool CloseMenu();
		FUNKE_UI_API DragState GetDrag() const;
		FUNKE_UI_API bool CancelDrag();
		// Files dragged from the OS, at (x, y) in canvas units. Begin and Move track the AcceptFiles widget under the
		// point (FileDragEnter, FileDragLeave); End drops `paths` (newline-separated) on it as FilesDropped; Cancel leaves.
		// Returns whether an AcceptFiles widget is under the point, so hosts can let a canvas behind take the drop.
		FUNKE_UI_API bool DragFiles(Contact phase, float x, float y, std::string_view paths = {});
		// The host supplies the drop serial so separate batches delivered before Poll can be identified.
		FUNKE_UI_API bool DragFiles(Contact phase, float x, float y, std::string_view paths, Key serial);
		// The AcceptFiles widget files hover over, zero when none.
		FUNKE_UI_API Key FileDragTarget() const;
		// The paths of the latest FilesDropped, newline-separated.
		FUNKE_UI_API std::string_view DroppedFiles() const;
		// A PointerEvents widget takes over the gestures it is tracking: enclosing scroll views stop following them and
		// no press under them becomes a click. Returns false when no pointer is on the widget.
		FUNKE_UI_API bool ClaimPointer(Key id);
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
		// The width of one line of plain text in a Widget::Font, 0 for the document's font, in the units of Widget::Width.
		FUNKE_UI_API float MeasureText(std::string_view text, float size, uint64_t font = 0) const;
		// Measures text of widgets with a Font of their own; others keep SetMeasure's callbacks.
		FUNKE_UI_API void SetFontMeasure(FontMeasure measure, uint64_t revision);
		// The focused text field's keyboard, and whether it hides its text. Text and false without a focused field.
		FUNKE_UI_API InputType FocusedInputType() const;
		FUNKE_UI_API bool IsPassword() const;
		// Whether the focused text field lays out right to left, so hosts can mirror arrow-key repeats.
		FUNKE_UI_API bool IsRightToLeft() const;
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
		// Keys submitted twice, each listed once for the document's lifetime, oldest first.
		FUNKE_UI_API std::span<const DuplicateKey> Duplicates() const;
		// Inspection: a widget as submitted (Value is its current value) with its label and accessible name.
		FUNKE_UI_API bool GetWidget(Key id, Widget& spec, std::string_view* label = nullptr, std::string_view* name = nullptr) const;
		// The children of `id` (zero: the root widgets) in tree order; returns how many there are, filling at most keys.size().
		FUNKE_UI_API size_t GetChildren(Key id, std::span<Key> keys) const;
		// Every widget under the point, front to back as HitTest sees them; returns the count, filling at most keys.size().
		FUNKE_UI_API size_t HitTestAll(float x, float y, std::span<Key> keys) const;

	private:
		struct Data;
		std::unique_ptr<Data> m_Data;
	};

	// Any number of screen documents (layers) per scene and one per world canvas root.
	// Screen layers with a higher Order paint above the others and see input first; pointer input falls through
	// where a layer has no widget. Hidden layers neither paint nor take input, non-interactive ones paint and let
	// all input through, and a modal layer takes all input and hides the layers below it from screen readers.
	struct LayerSettings {
		int32_t Order = 0;
		uint8_t Visible = 1, Interactive = 1, Modal = 0, Reserved = 0;
		bool operator==(const LayerSettings&) const = default;
	};
	FUNKE_UI_API bool SetLayer(Document& document, const LayerSettings& layer);
	FUNKE_UI_API bool GetLayer(const Document& document, LayerSettings& layer);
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
	// Screen canvases only. An authored canvas returns to its component's scaling when the component changes.
	FUNKE_UI_API bool SetScaling(Document& document, const Scaling& scaling);
	FUNKE_UI_API bool GetScaling(const Document& document, Scaling& scaling);
	// Window pixels per layout unit at the latest layout; 1 for world and detached documents.
	FUNKE_UI_API float GetScale(const Document& document);

	// A secondary OS window (desktop): its own surface, input, IME, cursor and display scale. Sizes are layout units.
	struct WindowOptions {
		std::string_view Title = "Funke";
		int Width = 800, Height = 600, MinWidth = 320, MinHeight = 200;
		bool Resizable = true;
		// No OS frame: the document draws its own title bar. Within the top TitleBarHeight units, points over boxes,
		// rows, columns, stacks, spacers, text and images drag the window (a double click maximizes it); the edges resize it.
		bool CustomTitleBar = false;
		float TitleBarHeight = 32;
		// 0xRRGGBBAA behind the document.
		uint32_t Background = 0x1e1f22ff;
		// Kept above the main window.
		bool Owned = true;
	};
	// Opens the window with an empty screen document scaled to its display (ScaleMode::Display) and returns it; its
	// widgets, events and theme work like any document's, and the engine feeds it that window's input only. Null where
	// the platform has a single window (Android, iOS, Web) or the window could not be made.
	FUNKE_UI_API Document* OpenWindow(const WindowOptions& options);
	// Closes the window and its document. Other documents mounted on the window's scene go with it.
	FUNKE_UI_API void CloseWindow(Document& document);
	// The engine window of an OpenWindow document (close requests, focus, size, position, captures); null otherwise.
	FUNKE_UI_API UIWindow* GetWindow(const Document& document);
}
