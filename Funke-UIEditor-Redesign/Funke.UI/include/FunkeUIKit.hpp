#pragma once
// Ready-made editor-grade controls for C++: menus, shortcuts, toolbars, tabs, docking, trees, property grids, logs and
// asset browsers, drawn with Funke.UI widgets. Every control follows the same pattern as the C# controls:
//   - construct it with the first widget key of its range (each class documents the size of its range);
//   - Build(tree, parent) adds its widgets, BuildPopup(tree, overlay) its menus and popups on a Stack covering the screen;
//   - pass every polled Event to HandleEvent (true when it was the control's), call Update every frame and, for
//     keyboard controls, HandleKeys with the frame's Keys;
//   - Changed fires when the control needs a rebuild: rebuild the tree and submit it.
// Colors are 0xRRGGBBAA. Sizes are canvas units; defaults match the C# ready-made controls (Palette::Dark, 17 to 19-unit text).
#include "FunkeUI.hpp"
#include "WidgetTree.hpp"
#include <array>
#include <bitset>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

namespace Funke::UI::Kit {
	// ---- palette ----

	// The framework's colors for the ready-made controls, the same as the C# UiPalette (Dark and Light), plus the
	// derived tones the controls use: hover and highlight rows, menus and popups, status tones and axis letters.
	struct Palette {
		uint32_t Background = 0x10161fff, Panel = 0x1a2232ff, Surface = 0x233048ff;
		uint32_t Text = 0xeef2f8ff, MutedText = 0x8e9bb0ff, Accent = 0x45c8aeff, OnAccent = 0x0f141cff;
		uint32_t Border = 0x3a4a66ff, Line = 0xffffff14;
		bool IsDark = true;
		uint32_t Highlight = 0x2e3e5aff, Popup = 0x1f2839ff, Shadow = 0x00000090;
		uint32_t Success = 0x45c8aeff, Warning = 0xf2c14eff, Error = 0xe25c5cff, Info = 0x6cb4ffff;
		uint32_t AxisX = 0xe25c5cff, AxisY = 0x5ccb7aff, AxisZ = 0x6cb4ffff, AxisW = 0xb59cf0ff;
		// The theme's hover, pressed, link and focus-ring colors; zero takes the document theme's defaults.
		uint32_t Hover = 0, Pressed = 0, Link = 0, Focus = 0;
		// Liquid glass. A nonzero Glass makes the controls' outer surfaces glass: dock groups and windows, the menu bar
		// and its menus, toolbars, tab and status bars, popups and drop targets blur what is behind them by that many
		// units, tinted by their (translucent) palette colors. GlassRefraction bends the edges like a lens; GlassEdge is
		// the light rim, brightest at the top left. Content inside a glass surface drops its own fill (PanelFill).
		float Glass = 0, GlassRefraction = 0;
		uint32_t GlassEdge = 0;
		// Scales the controls' corner radii; above 1.5 tabs, toolbar buttons and selection rows become pills.
		float Roundness = 1;
		// The colors AddBackdrop paints behind glass as soft light; zero entries are skipped. A nonzero BackdropEnd makes
		// the ground under them a radial gradient from Background in the middle to BackdropEnd at the edges.
		uint32_t Backdrop[5] = {};
		uint32_t BackdropEnd = 0;
		// Wells for typed values and the seams between docked panels; zero falls back to Surface and Border.
		uint32_t Field = 0, Seam = 0;
		uint32_t FieldFill() const { return Field ? Field : Surface; }
		// The quiet band behind section titles: a component in the Inspector, a scene in Entities.
		uint32_t Band() const { return IsGlass() ? Highlight : IsDark ? 0x292a2eff : 0xe9eaedff; }
		FUNKE_UI_API static Palette Dark();
		FUNKE_UI_API static Palette Light();
		// The Funke editor's colors (its ImGui theme: grey chrome and panels, blue accent), for editor-like apps.
		FUNKE_UI_API static Palette FunkeEditorDark();
		FUNKE_UI_API static Palette FunkeEditorLight();
		// The Funke editor's Liquid Glass theme: frosted navy glass over a soft colored backdrop, larger radii and pills.
		FUNKE_UI_API static Palette FunkeEditorLiquid();
		// The document theme for the native controls, as UiPalette.ToTheme.
		FUNKE_UI_API Theme ToTheme() const;
		bool IsGlass() const { return Glass > 0; }
		bool IsPill() const { return Roundness >= 1.5f; }
		// The background for content inside a panel: the panel color, or clear on glass so the panel's glass shows.
		uint32_t PanelFill() const { return Glass > 0 ? 0u : Panel; }
	};

	// Paints Palette::Backdrop as soft radial light over the palette's Background, filling parent: the colorful scene
	// that glass surfaces blur. Uses the keys [first, first + 8); a palette without Backdrop colors paints Background only.
	FUNKE_UI_API void AddBackdrop(WidgetTree& tree, Funke::UI::Key first, Funke::UI::Key parent, const Palette& palette);

	// On a glass palette, makes every control of a built tree liquid glass, as the showcase's liquid controls: buttons,
	// text fields, dropdowns, toggles, sliders, segmented controls, checkbox and radio marks and progress bars, plus
	// boxes and rows filled with the palette's Surface, Highlight, Hover or Pressed tone (selection and tab pills).
	// Their bodies are clear glass that bends what is behind with a light rim (it is usually a panel's glass, already
	// frosted), knobs and pills turn to lenses while held, and borders go. A field inside such a pill becomes part of
	// it. Boxes and rows in the Popup tint (bars floating over a view) are frosted like panels. Widgets that are already
	// glass, headless or nearly clear keep their look. Call it before Submit; a palette without Glass leaves the tree as
	// it is.
	FUNKE_UI_API void Liquefy(WidgetTree& tree, const Palette& palette);

	// The color with its alpha replaced.
	constexpr uint32_t Fade(uint32_t color, uint32_t alpha) { return (color & 0xffffff00u) | (alpha & 255u); }

	// ---- built-in strings ----

	// Built-in labels ("Close", "Search...", tooltips, screen reader names) go through this hook, so apps can
	// translate them: it gets a key such as "dock.close" and the English text, and returns the text to show. The
	// returned view must stay valid until the next call with the same key.
	using Translator = std::string_view (*)(std::string_view key, std::string_view english);
	FUNKE_UI_API void SetTranslator(Translator translator);
	FUNKE_UI_API std::string_view Text(std::string_view key, std::string_view english);

	// ---- icons ----

	// A glyph: either a vector path or an image. A path is SVG path data framed as a 24-unit square ("M0 0M24 24...");
	// line glyphs are stroked, Filled ones are filled with the icon color. An image (Icon::Image) is a texture id as
	// Widget::Texture takes it, drawn Fit Contain in the icon box: tinted with the icon color like a monochrome mask, or,
	// when Colored, in its own colors (only the alpha of the icon color applies, so dimmed states still fade).
	struct Icon {
		std::string_view Path;
		bool Filled = false;
		uint64_t Texture = 0;
		bool Colored = false;
		bool Empty() const { return Path.empty() && !Texture; }
		static constexpr Icon Image(uint64_t texture, bool colored = false) { return { {}, false, texture, colored }; }
	};
	namespace Icons {
		inline constexpr Icon None{};
		inline constexpr Icon Grip{ "M0 0M24 24M9 5.01V5M15 5.01V5M9 12.01V12M15 12.01V12M9 19.01V19M15 19.01V19" };
		inline constexpr Icon FolderSolid{ "M0 0M24 24M3 7A2 2 0 0 1 5 5H9.5L11.5 7.5H19A2 2 0 0 1 21 9.5V17A2 2 0 0 1 19 19H5A2 2 0 0 1 3 17Z", true };
		inline constexpr Icon Play{ "M0 0M24 24M7 4.5L19.5 12L7 19.5Z", true };
		inline constexpr Icon Pause{ "M0 0M24 24M6 4.5H10V19.5H6ZM14 4.5H18V19.5H14Z", true };
		inline constexpr Icon Stop{ "M0 0M24 24M5.5 5.5H18.5V18.5H5.5Z", true };
		inline constexpr Icon Step{ "M0 0M24 24M5 4.5L15 12L5 19.5ZM16 4.5H19.5V19.5H16Z", true };
		inline constexpr Icon External{ "M0 0M24 24M14 4H20V10M20 4L11 13M18 14V19A1 1 0 0 1 17 20H5A1 1 0 0 1 4 19V7A1 1 0 0 1 5 6H10" };
		inline constexpr Icon Search{ "M0 0M24 24M10.5 4A6.5 6.5 0 1 1 10.49 4ZM15.5 15.5L20.5 20.5" };
		inline constexpr Icon Plus{ "M0 0M24 24M12 5V19M5 12H19" };
		inline constexpr Icon Minus{ "M0 0M24 24M5 12H19" };
		inline constexpr Icon Close{ "M0 0M24 24M6 6L18 18M18 6L6 18" };
		inline constexpr Icon Check{ "M0 0M24 24M4.5 12.5L9.5 17.5L19.5 6.5" };
		inline constexpr Icon Folder{ "M0 0M24 24M3 7A2 2 0 0 1 5 5H9.5L11.5 7.5H19A2 2 0 0 1 21 9.5V17A2 2 0 0 1 19 19H5A2 2 0 0 1 3 17Z" };
		inline constexpr Icon FolderOpen{ "M0 0M24 24M3 17V7A2 2 0 0 1 5 5H9.5L11.5 7.5H17A2 2 0 0 1 19 9.5V10.5M3 17L6 11H21L18 17A2 2 0 0 1 16.3 18.5H4.5A1.5 1.5 0 0 1 3 17Z" };
		inline constexpr Icon File{ "M0 0M24 24M6 3H14L19 8V20A1 1 0 0 1 18 21H6A1 1 0 0 1 5 20V4A1 1 0 0 1 6 3ZM14 3V8H19" };
		inline constexpr Icon Scene{ "M0 0M24 24M4 5H20V19H4ZM4 9H20M8 5V9M13 13L17 16L13 19Z" };
		inline constexpr Icon Camera{ "M0 0M24 24M3 8H15V18H3ZM15 11L21 8V18L15 15" };
		inline constexpr Icon Light{ "M0 0M24 24M12 8A4 4 0 1 1 11.99 8ZM12 2V4.5M12 19.5V22M2 12H4.5M19.5 12H22M4.9 4.9L6.7 6.7M17.3 17.3L19.1 19.1M4.9 19.1L6.7 17.3M17.3 6.7L19.1 4.9" };
		inline constexpr Icon Cube{ "M0 0M24 24M12 3L20 7.5V16.5L12 21L4 16.5V7.5ZM4 7.5L12 12L20 7.5M12 12V21" };
		inline constexpr Icon Info{ "M0 0M24 24M12 3A9 9 0 1 1 11.99 3ZM12 11V17M12 7.5V8" };
		inline constexpr Icon Warning{ "M0 0M24 24M12 3.5L21.5 20H2.5ZM12 10V14.5M12 17V17.5" };
		inline constexpr Icon Error{ "M0 0M24 24M12 3A9 9 0 1 1 11.99 3ZM8.5 8.5L15.5 15.5M15.5 8.5L8.5 15.5" };
		inline constexpr Icon Trash{ "M0 0M24 24M4 6.5H20M9 6.5V4H15V6.5M6.5 6.5L7.5 20H16.5L17.5 6.5M10 10.5V16M14 10.5V16" };
		inline constexpr Icon ChevronRight{ "M0 0M24 24M9 5L16 12L9 19" };
		inline constexpr Icon ChevronDown{ "M0 0M24 24M5 9L12 16L19 9" };
		inline constexpr Icon ChevronLeft{ "M0 0M24 24M15 5L8 12L15 19" };
		inline constexpr Icon ChevronUp{ "M0 0M24 24M5 15L12 8L19 15" };
		inline constexpr Icon Eye{ "M0 0M24 24M2 12C5 6.5 8.5 5 12 5S19 6.5 22 12C19 17.5 15.5 19 12 19S5 17.5 2 12ZM12 9A3 3 0 1 1 11.99 9Z" };
		inline constexpr Icon EyeClosed{ "M0 0M24 24M3 10C6 14 9 15.5 12 15.5S18 14 21 10M5.5 13.5L3.5 16M9.5 15.3L8.5 18.5M14.5 15.3L15.5 18.5M18.5 13.5L20.5 16" };
		inline constexpr Icon Lock{ "M0 0M24 24M5.5 11H18.5V20H5.5ZM8 11V8A4 4 0 0 1 16 8V11" };
		inline constexpr Icon Unlock{ "M0 0M24 24M5.5 11H18.5V20H5.5ZM8 11V8A4 4 0 0 1 15.7 6.5" };
		inline constexpr Icon Gear{ "M0 0M24 24M12 9A3 3 0 1 1 11.99 9ZM12 2.5V5.5M12 18.5V21.5M2.5 12H5.5M18.5 12H21.5M5.3 5.3L7.4 7.4M16.6 16.6L18.7 18.7M5.3 18.7L7.4 16.6M16.6 7.4L18.7 5.3" };
		inline constexpr Icon Filter{ "M0 0M24 24M3.5 5H20.5L14 12.5V19L10 17V12.5Z" };
		inline constexpr Icon More{ "M0 0M24 24M5 12.01V12M12 12.01V12M19 12.01V12" };
		inline constexpr Icon Move{ "M0 0M24 24M12 3V21M3 12H21M12 3L9.5 5.5M12 3L14.5 5.5M12 21L9.5 18.5M12 21L14.5 18.5M3 12L5.5 9.5M3 12L5.5 14.5M21 12L18.5 9.5M21 12L18.5 14.5" };
		inline constexpr Icon Rotate{ "M0 0M24 24M19.5 12A7.5 7.5 0 1 1 17 6.5M19.5 3.5V7.5H15.5" };
		inline constexpr Icon Scale{ "M0 0M24 24M4 4H11V11H4ZM13 20H20V13M20 20L11 11" };
		inline constexpr Icon Rect{ "M0 0M24 24M6 6H18V18H6ZM4 4.01V4M20 4.01V4M4 20.01V20M20 20.01V20" };
		inline constexpr Icon Grid{ "M0 0M24 24M4 4H10V10H4ZM14 4H20V10H14ZM4 14H10V20H4ZM14 14H20V20H14Z" };
		inline constexpr Icon List{ "M0 0M24 24M8 6H20M8 12H20M8 18H20M4 6.01V6M4 12.01V12M4 18.01V18" };
		inline constexpr Icon Refresh{ "M0 0M24 24M19.5 12A7.5 7.5 0 1 1 17 6.5M19.5 3.5V7.5H15.5" };
		inline constexpr Icon Undo{ "M0 0M24 24M9 5L4 10L9 15M4 10H14A6 6 0 0 1 14 22H11" };
		inline constexpr Icon Redo{ "M0 0M24 24M15 5L20 10L15 15M20 10H10A6 6 0 0 0 10 22H13" };
		inline constexpr Icon Save{ "M0 0M24 24M5 4H16L20 8V20H4V4ZM8 4V9H15V4M8 20V14H16V20" };
		inline constexpr Icon Copy{ "M0 0M24 24M8 8H19V19H8ZM5 15H4V4H15V5" };
		inline constexpr Icon Pen{ "M0 0M24 24M4 20L5 15.5L15.5 5L19 8.5L8.5 19ZM13.5 7L17 10.5" };
		inline constexpr Icon Link{ "M0 0M24 24M10 14L14 10M8.5 11.5L6 14A3.5 3.5 0 0 0 10 18.5L12.5 16M15.5 12.5L18 10A3.5 3.5 0 0 0 14 5.5L11.5 8" };
		inline constexpr Icon Target{ "M0 0M24 24M12 4A8 8 0 1 1 11.99 4ZM12 10A2 2 0 1 1 11.99 10Z" };
		inline constexpr Icon Script{ "M0 0M24 24M9 7L4 12L9 17M15 7L20 12L15 17" };
		inline constexpr Icon Image{ "M0 0M24 24M4 5H20V19H4ZM4 16L9 11L14 16L16.5 13.5L20 17M15.5 8.5V8.51" };
		inline constexpr Icon Audio{ "M0 0M24 24M4 9.5H8L13 5V19L8 14.5H4ZM16.5 9A4 4 0 0 1 16.5 15M19 6.5A7.5 7.5 0 0 1 19 17.5" };
		inline constexpr Icon Prefab{ "M0 0M24 24M12 3L20 7.5V16.5L12 21L4 16.5V7.5ZM8 9.8L12 12L16 9.8M12 12V16.5" };
		inline constexpr Icon Layout{ "M0 0M24 24M4 4H20V20H4ZM4 9H20M10 9V20" };
	}

	// ---- keyboard ----

	// Key codes with the engine's values (Funke::KeyCode), so hosts can cast between them.
	enum class KeyCode : uint16_t {
		Space = 32, Apostrophe = 39, Comma = 44, Minus = 45, Period = 46, Slash = 47,
		D0 = 48, D1, D2, D3, D4, D5, D6, D7, D8, D9, Semicolon = 59, Equal = 61,
		A = 65, B, C, D, E, F, G, H, I, J, K, L, M, N, O, P, Q, R, S, T, U, V, W, X, Y, Z,
		LeftBracket = 91, Backslash = 92, RightBracket = 93, GraveAccent = 96,
		Escape = 256, Enter = 257, Tab = 258, Backspace = 259, Insert = 260, Delete = 261,
		Right = 262, Left = 263, Down = 264, Up = 265, PageUp = 266, PageDown = 267, Home = 268, End = 269,
		F1 = 290, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12,
		KpEnter = 335, LeftShift = 340, LeftControl = 341, LeftAlt = 342, LeftSuper = 343,
		RightShift = 344, RightControl = 345, RightAlt = 346, RightSuper = 347
	};
	// The keyboard of one frame: keys held, and keys that went down this frame. Hosts fill it from the engine with
	// ReadEngineKeys (or by hand, as tests do).
	struct Keys {
		static constexpr size_t k_Count = 512;
		std::bitset<k_Count> Held, Pressed;
		bool IsHeld(KeyCode key) const { return size_t(key) < k_Count && Held[size_t(key)]; }
		bool WasPressed(KeyCode key) const { return size_t(key) < k_Count && Pressed[size_t(key)]; }
		// Ctrl is also Cmd (Super) for Apple keyboards.
		bool Ctrl() const { return IsHeld(KeyCode::LeftControl) || IsHeld(KeyCode::RightControl) || IsHeld(KeyCode::LeftSuper) || IsHeld(KeyCode::RightSuper); }
		bool Shift() const { return IsHeld(KeyCode::LeftShift) || IsHeld(KeyCode::RightShift); }
		bool Alt() const { return IsHeld(KeyCode::LeftAlt) || IsHeld(KeyCode::RightAlt); }
		bool Any() const { return Pressed.any(); }
		Keys& Press(KeyCode key) { Held.set(size_t(key)); Pressed.set(size_t(key)); return *this; }
		Keys& Hold(KeyCode key) { Held.set(size_t(key)); return *this; }
		// Starts the next frame: keys stay held, nothing is newly pressed.
		void NextFrame() { Pressed.reset(); }
	};
	// Reads the engine's keyboard (Funke::Input) for this frame. Only in builds with the engine.
	FUNKE_UI_API void ReadEngineKeys(Keys& keys);
	// The keyboard of the OS window that shows the document: its own for UI::OpenWindow documents, else the engine's.
	FUNKE_UI_API void ReadEngineKeys(Keys& keys, const Document& document);

	// A key with modifiers, such as Ctrl+Shift+S. Ctrl also matches Cmd.
	struct KeyChord {
		KeyCode Key = KeyCode::Space;
		bool Ctrl = false, Shift = false, Alt = false;
		bool operator==(const KeyChord&) const = default;
		// Reads "Ctrl+S", "Ctrl+Shift+Z", "Alt+F4", "F5", "Delete", "Ctrl+1" or "Ctrl+=" (case ignored, Cmd is Ctrl).
		FUNKE_UI_API static bool TryParse(std::string_view text, KeyChord& chord);
		FUNKE_UI_API std::string ToString() const;
		// Keys a focused text field uses itself: shortcuts on them wait while a field is being edited.
		FUNKE_UI_API bool EditingKey() const;
	};

	// Keyboard shortcuts: chords such as "Ctrl+S" run actions. While a text field is being edited, keys the field
	// needs (typing, Ctrl+C/V/X/Z/A, arrows) stay with it; other chords such as Ctrl+S still run.
	class FUNKE_UI_API Shortcuts {
	public:
		struct Binding { KeyChord Chord; std::function<void()> Action; std::string Name; };
		bool Enabled = true;
		// A shortcut ran: its chord and name.
		std::function<void(const KeyChord&, std::string_view)> Ran;
		// A later binding of the same chord replaces the earlier one. False when the chord text does not parse.
		bool Add(std::string_view chord, std::function<void()> action, std::string_view name = {});
		void Add(const KeyChord& chord, std::function<void()> action, std::string_view name = {});
		bool Remove(std::string_view chord);
		void Clear() { m_Bindings.clear(); }
		const std::vector<Binding>& Bindings() const { return m_Bindings; }
		// Runs the binding of the chord; `editing` tells that a text field is being edited. True when one ran.
		bool Handle(const KeyChord& chord, bool editing = false);
		// Runs the shortcuts pressed this frame; a document's focused text field counts as editing.
		bool Update(const Document& document, const Keys& keys);
	private:
		std::vector<Binding> m_Bindings;
	};

	// ---- shared control base ----

	class FUNKE_UI_API Control {
	public:
		// The control uses the keys [first, first + range).
		Control(Key first, Key range);
		virtual ~Control() = default;
		Control(const Control&) = delete;
		Control& operator=(const Control&) = delete;

		// The control needs a rebuild: rebuild the tree and submit it.
		std::function<void()> Changed;
		Key First() const { return m_First; }
		Key Range() const { return m_Range; }
		bool Owns(Key id) const { return id >= m_First && id - m_First < m_Range; }
		// False dims the control and it takes no input.
		bool Enabled() const { return m_Enabled; }
		void SetEnabled(bool enabled);
		// Values can be seen and chosen but not changed by the user. Code can still change them.
		bool ReadOnly() const { return m_ReadOnly; }
		void SetReadOnly(bool readOnly);

		virtual void Build(WidgetTree& tree, Key parent) = 0;
		// Menus and popups, under a Stack covering the screen; most controls have none.
		virtual void BuildPopup(WidgetTree&, Key) {}
		virtual bool HandleEvent(Document&, const Event&) { return false; }
		virtual void Update(Document&, float) {}
		virtual bool HandleKeys(Document&, const Keys&) { return false; }
		virtual void Apply(const Palette&) {}
		void Notify() { if (Changed) Changed(); }

		// The glass and corner scale the last applied palette asked for (Palette::Glass, Roundness).
		float GlassBlur() const { return m_Glass; }

	protected:
		// Disabled for the control's root widget when the control is disabled.
		uint32_t RootOptions(uint32_t options = 0) const { return m_Enabled ? options : options | Disabled; }
		// Takes the palette's glass settings; every Apply calls it.
		void ApplyGlass(const Palette& p) { m_Glass = p.Glass; m_Refraction = p.GlassRefraction; m_GlassEdge = p.GlassEdge; m_Round = p.Roundness > 0 ? p.Roundness : 1.f; }
		// Makes w glass when the palette is: its Background becomes the tint, blur scaled by strength, with the light rim.
		// rim false keeps w a plain tint (full-width bars, whose glass edges would outline the window).
		void MakeGlass(Funke::UI::Widget& w, float strength = 1, bool rim = true) const;
		Key m_First, m_Range;
		bool m_Enabled = true, m_ReadOnly = false;
		float m_Glass = 0, m_Refraction = 0, m_Round = 1;
		uint32_t m_GlassEdge = 0;
	};

	// Adds a widget with a tooltip (the hint the document shows when the pointer rests on it).
	inline WidgetTree& AddTip(WidgetTree& tree, const Widget& widget, std::string_view text, std::string_view tooltip, std::string_view name = {}) {
		return tree.Add(widget, text, name, tooltip);
	}
	// Adds an icon as a Path widget sized `size` (Fit Contain); a zero color takes the text color.
	FUNKE_UI_API void AddIcon(WidgetTree& tree, Key id, Key parent, Icon icon, float size, uint32_t color, float stroke = 2);

	// Floating popup windows have a drag grip by default. Pass a styled column and three spare keys
	// starting at first. Add controls to the returned content key, and rebuild when HandleEvent or
	// Update returns true. The window receives Cancel on Escape or an outside press.
	class FUNKE_UI_API PopupWindow {
	public:
		bool Movable = true;
		void Place(float x, float y);
		Key Build(WidgetTree& tree, Widget box, Key first, std::string_view name, uint32_t mutedText);
		bool HandleEvent(Document& document, const Event& event);
		bool Update(Document& document);

	private:
		Key m_Box = 0, m_Overlay = 0, m_Handle = 0;
		float m_X = 0, m_Y = 0, m_GrabX = 0, m_GrabY = 0;
		float m_MaxWidth = 0, m_MaxHeight = 0;
		bool m_Moving = false;
		bool Move(Document& document, float x, float y);
	};

	// ---- folding ----

	// Path data of a chevron in a 10 x 10 box (Fit Contain), turned `degrees` clockwise from pointing right: 90 points
	// down. Written into `buffer`, so it allocates nothing.
	FUNKE_UI_API std::string_view ChevronPath(float degrees, char (&buffer)[128]);
	// Animates the sections a control opens and closes. Toggle(content, chevron, open) when the user opens or closes
	// one; build its content with ContentOptions(content) and, while Closing(content), keep building it although it is
	// collapsed (the document shrinks it before it hides). Its chevron takes ChevronPath(Angle(content, open)).
	// Update(document, dt) turns the chevrons each frame and returns true when a fold ended (rebuild then).
	// Untouched sections get no Fold option, so a rebuild with other content (another selection) never animates.
	class FUNKE_UI_API FoldTracker {
	public:
		void Toggle(Key content, Key chevron, bool open);
		uint32_t ContentOptions(Key content) const;
		bool Closing(Key content) const;
		bool Active() const { return !m_Items.empty(); }
		// The chevron's angle: 90 open, 0 closed, between while folding.
		float Angle(Key content, bool open) const;
		bool Update(Document& document, float dt);
		void Clear() { m_Items.clear(); }

	private:
		struct Item { Key Content, Chevron; float Time; bool Open; float From; };
		const Item* Find(Key content) const;
		std::vector<Item> m_Items;
		// The document's fold time, min(Transition, 0.2 s), as last seen.
		float m_Seconds = .2f;
	};

	// ---- menus ----

	// An entry of a menu: a command, a check item, a submenu (with Items) or a separator.
	struct MenuItem {
		std::string Text;
		// Shown dim at the right, such as "Ctrl+S"; MenuBar::BindShortcuts makes the keys run the item.
		std::string Shortcut, Tooltip;
		std::function<void()> Invoked;
		bool Checked = false, Checkable = false, Enabled = true, Separator = false;
		Icon Glyph;
		std::vector<MenuItem> Items;
		uint64_t Tag = 0;
		MenuItem() = default;
		MenuItem(std::string text, std::function<void()> invoked = {}, std::string shortcut = {})
			: Text(std::move(text)), Shortcut(std::move(shortcut)), Invoked(std::move(invoked)) {}
		static MenuItem Sep() { MenuItem item; item.Separator = true; return item; }
		// Adds a child (making this a submenu) and returns it.
		MenuItem& Add(MenuItem item) { Items.push_back(std::move(item)); return Items.back(); }
	};

	// A menu bar as in desktop apps: titles in a row, each opening a menu of commands, check items, separators and
	// submenus beside their item. While a menu is open, the pointer over another title switches to it and over a
	// submenu item opens it. A click outside or Escape closes the menus. Keys [first, first + 8192).
	class FUNKE_UI_API MenuBar : public Control {
	public:
		static constexpr Key k_Range = 8192;
		explicit MenuBar(Key first);
		// Each entry's Text is a title and its Items the menu.
		std::vector<MenuItem> Menus;
		// A command or check item was chosen, after its Invoked ran.
		std::function<void(MenuItem&)> Chosen;
		float Height = 44, FontSize = 17, RowHeight = 38, MenuWidth = 260;
		uint32_t Background, MenuBackground, TextColor, MutedTextColor, AccentColor, BorderColor, LineColor, HighlightColor;
		// An app logo before the titles, LogoSize units square (colored images keep their colors); none when empty.
		Icon Logo;
		float LogoSize = 22;

		bool IsOpen() const { return !m_Path.empty(); }
		Key Bar() const { return m_First; }
		void Open(int menu);
		// Opens items as a menu at (x, y) in canvas units, such as a ContextMenu event's X and Y.
		void OpenAt(std::vector<MenuItem>* items, float x, float y);
		void Close();
		// Every item with a Shortcut runs on its keys as if chosen. Bind again after changing Menus.
		void BindShortcuts(Shortcuts& shortcuts);
		// The key of an open menu's entry (depth 0 is the menu under the title), for tests and automation.
		Key EntryKey(int depth, int index) const { return m_First + 1024 + Key(depth % k_VisiblePanels) * 1792 + Key(index) * 4; }
		Key TitleKey(int menu) const { return m_First + 16 + Key(menu); }

		void Build(WidgetTree& tree, Key parent) override;
		void BuildPopup(WidgetTree& tree, Key overlay) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;

	private:
		std::vector<MenuItem>* RootItems();
		std::vector<MenuItem>* ItemsAt(int depth);
		bool Locate(Key id, int& depth, int& index) const;
		bool Measure(Document& document);
		void BuildPanel(WidgetTree& tree, int depth, std::vector<MenuItem>& items, float x, float y);
		// keepOpen leaves the menu open (check items clicked in it); otherwise it closes before the item runs.
		void Run(MenuItem& item, bool keepOpen = false);
		float RowOf(const MenuItem& item) const { return item.Separator ? 9.f : RowHeight; }
		Key Layer() const { return m_First + 1; }
		Key Catcher() const { return m_First + 2; }
		Key TitleProxy(int i) const { return m_First + 64 + Key(i); }
		// Reuse the oldest panel's keys when a project-defined menu path goes deeper.
		static constexpr int k_VisiblePanels = 4;
		Key Panel(int depth) const { return m_First + 128 + Key(depth % k_VisiblePanels); }
		std::vector<int> m_Path;
		Key m_LastHover = 0;
		double m_Clock = 0, m_HoverSwitched = -1;
		float m_OverlayX = 0, m_OverlayY = 0, m_OverlayWidth = 4000, m_OverlayHeight = 4000, m_BarBottom = 0;
		float m_TitleX[32] = {}, m_TitleWidth[32] = {};
		std::vector<MenuItem>* m_Context = nullptr;
		float m_ContextX = 0, m_ContextY = 0;
		// The keyboard highlight in the deepest open menu, -1 none.
		int m_KeyRow = -1;
	};

	// A context menu with the menu bar's items (submenus, checks, shortcuts), opened at a point. Keys [first, first + 8192).
	class FUNKE_UI_API ContextMenu : public Control {
	public:
		static constexpr Key k_Range = 8192;
		explicit ContextMenu(Key first);
		std::vector<MenuItem> Items;
		std::function<void(MenuItem&)> Chosen;
		bool IsOpen() const { return m_Menu.IsOpen(); }
		// Opens Items at (x, y) in canvas units.
		void Open(float x, float y);
		void Close() { m_Menu.Close(); }
		MenuBar& Menu() { return m_Menu; }
		Key EntryKey(int depth, int index) const { return m_Menu.EntryKey(depth, index); }
		void Build(WidgetTree&, Key) override {}
		void BuildPopup(WidgetTree& tree, Key overlay) override { m_Menu.BuildPopup(tree, overlay); }
		bool HandleEvent(Document& document, const Event& e) override { return m_Menu.HandleEvent(document, e); }
		void Update(Document& document, float dt) override { m_Menu.Update(document, dt); }
		bool HandleKeys(Document& document, const Keys& keys) override { return m_Menu.HandleKeys(document, keys); }
		void Apply(const Palette& palette) override { m_Menu.Apply(palette); }
	private:
		MenuBar m_Menu;
	};

	// ---- toolbar ----

	enum class ToolKind : uint8_t { Button, Toggle, Separator, Dropdown, Switch, Label, Spacer, Hidden };
	struct ToolItem {
		ToolKind Type = ToolKind::Button;
		Icon Glyph;
		// A button's or dropdown's text (beside the icon), a switch's label, or a label's text.
		std::string Text, Tooltip;
		// Toggles and switches: on. Dropdowns: Choices (newline-separated) and the Selected index, shown as Text when
		// Text is empty.
		bool On = false, Enabled = true;
		std::string Choices;
		int Selected = 0;
		// Neighbours with the same nonzero Group join into one segmented pill, like the play controls.
		int Group = 0;
		// Zero takes the text color; an "on" toggle takes the highlight.
		uint32_t IconColor = 0;
		uint64_t Tag = 0;
		// Dropdown texture masks in Choices order, also used for the selected icon on the button.
		std::vector<uint64_t> ChoiceTextures;
	};
	// A row of icon buttons, toggles, separators, dropdown buttons (such as "16:9"), labelled switches (such as
	// VSync), labels and flexible spacers. Keys [first, first + 4096), at most 250 items.
	class FUNKE_UI_API Toolbar : public Control {
	public:
		static constexpr Key k_Range = 4096;
		explicit Toolbar(Key first);
		std::vector<ToolItem> Items;
		std::function<void(int item)> Clicked;
		std::function<void(int item, bool on)> Toggled;
		std::function<void(int item, int choice)> Chosen;
		float Height = 52, ButtonSize = 40, ButtonWidth = 0, IconSize = 20, FontSize = 17;
		uint32_t Background, TextColor, MutedTextColor, AccentColor, HighlightColor, ButtonColor, ActiveColor, LineColor;
		// The bar's own box: 0 fills the parent's width, -1 fits the items (a floating pill); X, Y and AlignX place it
		// in a Stack; Radius rounds it; Floating makes it a glass or shadowed pill over content.
		float Width = 0, X = 0, Y = 0, AlignX = 0, Radius = 0;
		bool Floating = false;
		// A floating bar can reserve a move handle above its items. The host chooses how it docks.
		bool ShowGrip = false;
		uint32_t GripColor = 0;
		Key GripKey() const { return m_First + 1; }
		void Update(Document& document, float) override {
			if (Floating && ShowGrip) document.SetCursor(GripKey(), Cursor::Move);
		}
		// Buttons outside a group get their own ButtonColor body, like a row of separate keys; off, they are clear.
		bool FilledButtons = false;
		Key ItemKey(int item) const { return m_First + 16 + Key(item) * 8; }
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Apply(const Palette& palette) override;
	private:
		int ItemOf(Key id) const;
	};

	// ---- tabs ----

	struct Tab { std::string Title, Tooltip; Icon Glyph; uint32_t IconColor = 0; bool Closable = false, Dirty = false; uint64_t Tag = 0; };
	// A row of tabs: one active, optional close buttons and a dirty mark. Without enough room the titles shorten,
	// then tabs show only their icons, and at last a button with the number of hidden tabs opens a menu of all. Keys [first, first + 4096), at most 200 tabs.
	class FUNKE_UI_API TabBar : public Control {
	public:
		static constexpr Key k_Range = 4096;
		explicit TabBar(Key first);
		std::vector<Tab> Tabs;
		int Active = 0;
		std::function<void(int tab)> ActiveChanged;
		// The close button was pressed; the bar does not remove the tab itself.
		std::function<void(int tab)> CloseRequested;
		float Height = 42, FontSize = 18, MaxTitleWidth = 220;
		uint32_t Background, TabColor, ActiveTabColor, TextColor, MutedTextColor, AccentColor, HighlightColor;
		Key TabKey(int tab) const { return m_First + 16 + Key(tab) * 16; }
		Key CloseKey(int tab) const { return TabKey(tab) + 1; }
		Key OverflowKey() const { return m_First + 8; }
		int HiddenCount() const { return int(m_Hidden.size()); }
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		void Apply(const Palette& palette) override;
	private:
		void Choose(int tab);
		std::vector<int> m_Hidden, m_NextHidden;
		// What every tab wants: its width, the close button's part of it, and its width as an icon.
		struct Size { float Width = 0, Close = 0, Icon = 0; };
		std::vector<Size> m_Sizes;
		// How the tabs adapt to the room (see TabFit).
		bool m_Compact = false, m_Squeezed = false, m_IconsOnly = false;
		float m_Chosen = 0;
		std::string m_MenuText;
	};

	// ---- docking ----

	enum class DockSide : uint8_t { Center, Left, Right, Top, Bottom };
	// Dockable panels like an IDE's: panels sit as tabs in groups, groups share the space in resizable splits, and a
	// dragged tab joins a group or splits it off to a side through a cross of drop targets with a preview of the
	// space it takes; on the dock's outer targets it takes a whole edge, on a tab it is inserted there, elsewhere it
	// floats as a window (movable and resizable). Panels can be locked in place. SaveLayout/LoadLayout keep the
	// arrangement as text: H(w:area,...) and V(...) splits, [key,key|active] groups and ;F(x,y,w,h)[...] windows.
	// Keys [first, first + 65536).
	class FUNKE_UI_API DockSpace : public Control {
	public:
		static constexpr Key k_Range = 65536;
		using PanelBuilder = std::function<void(WidgetTree& tree, Key content)>;
		struct Panel {
			std::string Key, Title, Tooltip;
			Icon Glyph;
			uint32_t IconColor = 0;
			PanelBuilder Build;
			bool Closable = false, Floatable = true, Movable = true;
		};
		explicit DockSpace(Funke::UI::Key first);

		// A panel was closed with its close button or Close.
		std::function<void(const std::string&)> PanelClosed;
		// The panel the user works in changed: a tab was chosen, dropped or opened.
		std::function<void(const std::string&)> ActivePanelChanged;

		float TabHeight = 42, FontSize = 19, TabRadius = 7, GroupRadius = 10, WindowRadius = 12, ZoneSize = 46;
		float MaxTitleWidth = 220, MinWindowWidth = 220, MinWindowHeight = 140, OuterShare = .28f, DividerGap = 6;
		uint32_t PanelColor, TabBarColor, TabColor, TextColor, MutedTextColor, AccentColor, HighlightColor, GroupBorder, WindowBorder,
			WindowShadow, DropZoneColor, PreviewColor;
		// The shown tab's fill; zero takes PanelColor, so tab and panel read as one sheet.
		uint32_t ActiveTabColor = 0;
		bool AllowFloating = true, AllowSplitting = true, ResizableWindows = true;
		// Require a visible docking target, including when dragging over a tab strip.
		bool DockOnIconsOnly = false;
		// Turn off docking by proximity inside panel bodies while keeping tab strips and icons as targets.
		bool AllowBodyDrops = true;
		// No tab can be dragged and floating windows stay put; panels can still be chosen and closed.
		bool Locked = false;
		// Dividers and window edges take no drags.
		bool LockSizes = false;
		uint32_t DragGroup = 0xD0C0;

		// Adds a panel (keys must be non-empty without any of "[]|(),:;"). Returns it to set the rest.
		Panel& AddPanel(std::string_view key, std::string_view title, PanelBuilder build, bool closable = false);
		Panel* GetPanel(std::string_view key);
		bool IsOpen(std::string_view key) const;
		bool IsFloating(std::string_view key) const;
		// The shown panel of the group the user last worked in; empty when nothing is open.
		std::string ActivePanel() const;
		const std::string& DraggedPanel() const;
		// Puts a panel next to target's group, or with no target into the main area (its first group for Center,
		// a whole edge otherwise).
		void Dock(std::string_view key, std::string_view target = {}, DockSide side = DockSide::Center);
		void Float(std::string_view key, float x, float y, float width = 420, float height = 300);
		// Shows a panel: chooses its tab and raises its window; a closed panel opens where it was.
		void Open(std::string_view key);
		void Activate(std::string_view key);
		void Close(std::string_view key);
		std::string SaveLayout() const;
		// Normalized pane rectangles for a thumbnail of the docked part of a saved layout.
		struct PreviewPane { Rect Bounds; std::string Active; };
		static std::vector<PreviewPane> PreviewLayout(std::string_view layout);
		// Restores a SaveLayout string. Unknown panels are dropped; false keeps the layout when the text is malformed.
		bool LoadLayout(std::string_view layout);
		// The key of a named part ("t:<panel>" tab, "x:<panel>" close, "p:<panel>" content, "g<n>/body", "b<n>"
		// split, "outer/<side>" or "g<n>/zone<side>" targets), 0 when not built yet. For tests and automation.
		Funke::UI::Key PartKey(std::string_view name) const;
		// The number of the group holding a panel in the last build, 0 when none.
		int GroupNumber(std::string_view key) const;

		void Build(WidgetTree& tree, Funke::UI::Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		// Holding Ctrl while dropping a tab floats it instead of docking where the preview shows.
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;
		~DockSpace() override;

	private:
		struct Impl;
		Impl* m_Impl;
	};

	// ---- tree ----

	enum class TreeDrop : uint8_t { Before, Inside, After };
	struct TreeNode {
		std::string Key, Label;
		Icon Glyph;
		uint32_t IconColor = 0;
		// Dim text at the right end of the row, such as a count.
		std::string Detail;
		bool Expanded = false, Movable = true, AcceptsChildren = true;
		// Drawn dim, like a disabled entity.
		bool Dimmed = false;
		// Optional button at the end of the row or in the leading column with BuildWithActionColumn.
		// Clicking it reports NodeAction without selecting the row. A zero color takes the muted text color.
		Icon Action;
		uint32_t ActionColor = 0;
		std::string ActionTip;
		uint64_t Tag = 0;
		TreeNode* Parent = nullptr;
		std::vector<TreeNode*> Children;
		int Depth() const { int d = 0; for (auto* p = Parent; p; p = p->Parent) ++d; return d; }
		bool IsAncestorOf(const TreeNode* node) const { for (auto* p = node ? node->Parent : nullptr; p; p = p->Parent) if (p == this) return true; return false; }
	private:
		friend class TreeView;
		size_t SelectionSlot = 0;
		size_t ActiveSlot = 0;
		size_t VisibleEnd = 0;
		bool HasNextVisibleSibling = false;
	};
	// A virtualised tree like the Entities panel: expand arrows, icons, single and Ctrl/Shift multi-selection, rename in
	// place (F2 or double click on a selected row), rows dragged before, after or into others with a drop mark,
	// keyboard navigation (arrows, Home/End, Enter, Delete) and a filter that highlights what matched.
	// Keys [first, first + 2^25), at most 2^20 visible rows.
	class FUNKE_UI_API TreeView : public Control {
	public:
		static constexpr Funke::UI::Key k_Range = Funke::UI::Key(1) << 25;
		explicit TreeView(Funke::UI::Key first);
		~TreeView() override;

		std::function<void()> SelectionChanged;
		// Double click or Enter.
		std::function<void(const std::string&)> NodeActivated;
		std::function<void(const std::string&, bool expanded)> NodeToggled;
		// A dragged node moved: its key, its new parent (empty at the top) and its index there.
		std::function<void(const std::string&, const std::string& parent, int index)> NodeMoved;
		// Asked before a drop: node, new parent (null at the top), index. False refuses.
		std::function<bool(const TreeNode&, const TreeNode*, int)> CanMove;
		std::function<void(const std::string&, float x, float y)> NodeContextMenu;
		// A rename was committed with Enter or by leaving the field: key and new label (already applied).
		std::function<void(const std::string&, const std::string&)> NodeRenamed;
		// Delete was pressed with rows selected.
		std::function<void()> DeleteRequested;
		// The row's Action button was clicked.
		std::function<void(const std::string&)> NodeAction;

		float RowHeight = 36, Indent = 22, FontSize = 18, IconSize = 20;
		uint32_t Background, TextColor, MutedTextColor, AccentColor, SelectionColor, GuideColor, MatchColor, FieldColor;
		bool MultiSelect = true, AllowDragging = true, AllowRename = true, ShowGuides = true;
		bool ClearOnEmptyClick = false;
		// In a single-root tree, keep the root above the scrolling children.
		bool PinRoot = false;
		// Treat the pinned root as a heading outside the indented tree.
		bool RootIsHeader = false;
		// One guide per expanded group, turning only at its last visible child.
		bool CompactGuides = false;
		// Optional pinned heading. Zero sizes inherit the regular row metrics.
		float PinnedRootHeight = 0, PinnedRootFontSize = 0;
		bool BoldPinnedRoot = false;
		std::string PinnedRootTooltip;
		// A double click renames the row (with AllowRename); false makes it activate the node instead.
		bool RenameOnDoubleClick = true;
		std::string EmptyText;
		uint32_t DragGroup = 0x7EE0;

		TreeNode& Add(std::string_view key, std::string_view label, std::string_view parent = {}, Icon icon = {});
		TreeNode& AddChild(TreeNode& parent, std::string_view key);
		// Populate with Add and AddChild. Preserve expansion by key and notify once after the last row.
		void Rebuild(const std::function<void()>& populate);
		bool Remove(std::string_view key);
		void Clear();
		TreeNode* Find(std::string_view key);
		const std::vector<TreeNode*>& Roots() const { return m_Roots; }
		size_t Count() const { return m_Active.size(); }
		bool Move(std::string_view key, std::string_view parent, int index);
		void Expand(std::string_view key, bool expanded = true);
		void ExpandAll();
		void CollapseAll();
		// Expands the ancestors and scrolls the row into view.
		void Reveal(std::string_view key);
		void Select(std::string_view key, bool add = false);
		// Preserves key order. The last resolved key becomes the primary selection.
		void SelectKeys(std::span<const std::string> keys);
		void ClearSelection();
		bool IsSelected(std::string_view key) const;
		// The last chosen node; empty when none.
		const std::string& Selected() const { return m_Selected; }
		std::vector<std::string> SelectedKeys() const;
		// Shows nodes whose label contains the text (case ignored) with their ancestors, highlighting the match.
		void SetFilter(std::string_view filter);
		const std::string& Filter() const { return m_Filter; }
		void BeginRename(std::string_view key);
		bool Renaming() const { return !m_Renaming.empty(); }
		size_t VisibleCount() const { return m_Visible.size(); }
		const TreeNode* VisibleNode(size_t row) const { return row < m_Visible.size() ? m_Visible[row] : nullptr; }
		Funke::UI::Key RowKey(size_t row) const { return m_First + 64 + Funke::UI::Key(row); }
		Funke::UI::Key ArrowKey(size_t row) const { return PartKey(row, 2); }
		Funke::UI::Key ActionKey(size_t row) const { return PartKey(row, 10); }
		Funke::UI::Key RenameKey() const { return m_First + 7; }
		Funke::UI::Key ScrollKey() const { return m_First + 1; }
		void Refresh() { if (!m_Filter.empty()) m_FlatDirty = true; Notify(); }

		void Build(WidgetTree& tree, Funke::UI::Key parent) override;
		// Reserve a leading column for node actions, independent of tree depth and scroll position.
		void BuildWithActionColumn(WidgetTree& tree, Funke::UI::Key parent, float width, uint32_t background);
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;

	private:
		Funke::UI::Key PartKey(size_t row, int part) const { return m_First + (Funke::UI::Key(1) << 21) + Funke::UI::Key(row) * 16 + Funke::UI::Key(part); }
		int RowOf(Funke::UI::Key id) const;
		int RowOfPart(Funke::UI::Key id, int part) const;
		int PinnedRows() const { return PinRoot && m_Roots.size() == 1 ? 1 : 0; }
		float PinnedHeight() const { return PinnedRows() ? (PinnedRootHeight > 0 ? PinnedRootHeight : RowHeight) : 0; }
		void Flatten(const std::vector<TreeNode*>& list);
		void Reflatten();
		void BuildRow(WidgetTree& tree, size_t index, Widget row, float actionWidth);
		TreeDrop Position(const TreeNode& node, const Rect& bounds, float y) const;
		bool Destination(TreeNode& target, TreeDrop position, TreeNode*& parent, int& index);
		bool Allowed(TreeNode& node, TreeNode& target, TreeDrop position);
		void ClickRow(int row, bool ctrl, bool shift);
		void CommitRename(Document& document, bool focusRow = false);
		void SetSelection(std::vector<TreeNode*> nodes, TreeNode* last);
		void AppendSelected(TreeNode* node);
		void PublishSelection(TreeNode* last);
		void ScrollTo(int row);
		void Unlink(TreeNode* node);
		struct KeyHash {
			using is_transparent = void;
			size_t operator()(std::string_view key) const { return std::hash<std::string_view>{}(key); }
		};
		using NodeMap = std::unordered_map<std::string, TreeNode, KeyHash, std::equal_to<>>;
		NodeMap m_Nodes;
		std::vector<TreeNode*> m_Active;
		std::vector<TreeNode*> m_Previous;
		size_t m_NextPrevious = 0;
		std::unordered_set<std::string> m_Collapsed;
		bool m_Rebuilding = false;
		TreeNode& AddNode(TreeNode* owner, std::string_view key, std::string_view label, Icon icon);
		void ResetRows();
		bool Active(const TreeNode& node) const {
			return node.ActiveSlot < m_Active.size() && m_Active[node.ActiveSlot] == &node;
		}
		void ReleaseUnused();
		std::vector<TreeNode*> m_Roots, m_Visible;
		std::vector<TreeNode*> m_SelectedNodes;
		size_t m_IndexedSelection = 0;
		std::string m_Selected, m_Filter, m_Renaming, m_RenameText, m_Reveal;
		TreeNode* m_Anchor = nullptr;
		TreeNode* m_Dragged = nullptr;
		int m_LandingRow = -1;
		TreeDrop m_Landing = TreeDrop::Inside;
		float m_Offset = 0, m_Viewport = 300, m_GhostX = 0, m_GhostY = 0;
		int m_FirstShown = 0;
		double m_Clock = 0, m_LastClickTime = -1;
		int m_LastClickRow = -1;
		bool m_PendingScroll = false, m_FlatDirty = true, m_RenameFocus = false;
		bool m_CtrlHeld = false, m_ShiftHeld = false;
		bool m_EmptyPressed = false;
		float m_EmptyX = 0, m_EmptyY = 0;
		int m_FocusRow = -1;
		// A node opening or closing: its descendants' rows [m_FoldRow + 1, m_FoldRow + m_FoldCount] stay listed while
		// they slide open or shut under a clip, and the rows below follow. Openness eases from m_FoldFrom.
		void BeginFold(TreeNode* node, bool open);
		float FoldOpenness() const;
		void PlaceFold(Document& document);
		std::string m_FoldKey;
		int m_FoldRow = -1, m_FoldCount = 0, m_BuiltFirst = 0, m_BuiltEnd = 0;
		float m_FoldTime = 0, m_FoldFrom = 0, m_FoldSeconds = .2f;
		bool m_FoldOpen = false, m_FoldBuilt = false;
	};

	// ---- property grid ----

	enum class PropertyType : uint8_t { Float, Int, Bool, String, Vector2, Vector3, Vector4, Color, Enum, Asset, Entity, Slider, Label, Graph };
	// Graph uses Text as a local path in the FieldKey canvas. The host can patch it at GraphPathKey during a drag.
	// A number a float cannot hold exactly. Empty means Values holds it.
	using ExactNumber = std::variant<std::monostate, double, int64_t, uint64_t>;
	struct Property {
		std::string Name, Tooltip;
		PropertyType Type = PropertyType::Float;
		// Float, Int, Slider and Bool use Values[0]; vectors use as many as they have; Color is RGBA 0..1.
		float Values[4] = {};
		// String text; Asset and Entity: the referenced name (empty shows "None"); Label: the shown text.
		std::string Text;
		// Enum choices, newline-separated; the chosen index is Values[0].
		std::string Choices;
		// Sliders and drag limits; Min == Max means unlimited drags. Step is the drag change per canvas unit.
		float Min = 0, Max = 0, Step = .05f;
		// Bit per component whose value differs across the selection: shows "—" until edited.
		uint8_t Mixed = 0;
		bool ReadOnly = false;
		uint64_t Tag = 0;
		// Enum only: an icon per choice, shown before the text in the field and in its list (which then marks the
		// chosen entry with a check). Empty keeps the plain dropdown.
		std::vector<Icon> ChoiceIcons;
		// Asset or entity field with a single centered button instead of separate reveal and pick targets.
		bool PlainPicker = false;
		// Optional button beside the value, also available on a label row.
		std::string ActionLabel, ActionTooltip;
		// The width of this row's name, without the grid's indent; 0 shares the grid's name column.
		float NameWidth = 0;
		// Per component of a number field: shown and edited instead of Values, which follows it rounded to float.
		// Set these for 32 and 64 bit integers and doubles; typed numbers outside the integer type are clamped to it.
		std::array<ExactNumber, 4> Exact;
	};
	struct PropertySection {
		std::string Title;
		Icon Glyph;
		uint32_t IconColor = 0;
		bool Expanded = true;
		// Shows an enable checkbox in the header holding Enabled.
		bool Toggle = false, Enabled = true;
		// Shows the "..." button in the header.
		bool Menu = true;
		// Shows a grip in the header that drags the section onto another movable section (SectionMoved).
		bool Movable = false;
		// Nonzero: the header itself can be dragged onto drop targets of this group; the drag's source is HeaderKey.
		uint32_t DragGroup = 0;
		std::vector<Property> Rows;
		uint64_t Tag = 0;
	};
	// An inspector: collapsible component headers with an enable checkbox and a "..." menu; rows of a label and an
	// editor: float and int fields (drag the label to scrub, click the field to type), vectors with colored axis
	// letters (each letter scrubs its axis), checkboxes, color swatches with a picker popup, enum dropdowns, text
	// fields, asset and entity references with a picker button, sliders and read-only rows. Edits report
	// EditBegan, ValueChanged (live) and EditEnded, so hosts can group undo steps.
	// Reserve k_Range for 250 sections of 120 rows, or k_LargeRange for 250 sections of 32766 rows.
	class FUNKE_UI_API PropertyGrid : public Control {
	public:
		static constexpr Key k_Range = Key(1) << 20;
		static constexpr Key k_LargeRange = Key(1) << 28;
		enum class Capacity { Standard, Large };
		explicit PropertyGrid(Key first);
		PropertyGrid(Key first, Capacity capacity);
		std::vector<PropertySection> Sections;
		std::function<void(int section, int row)> EditBegan, EditEnded;
		// After the row's Values or Text changed; component is the changed axis (0 for scalars).
		std::function<void(int section, int row, int component)> ValueChanged;
		std::function<void(int section, bool enabled)> SectionToggled;
		std::function<void(int section, bool expanded)> SectionExpanded;
		// The header's "..." button: x and y below it, for a ContextMenu.
		std::function<void(int section, float x, float y)> SectionMenu;
		// Capture once. Offset the canvas point by physical pixels, returning opaque RGBA or zero outside the frame.
		using ColorSampler = std::function<uint32_t(float x, float y, int dx, int dy)>;
		std::function<ColorSampler(Document&)> CaptureColors;
		static ColorSampler CaptureWindowColors(Document& document);
		// The main asset field, the entity picker button, or a plain picker.
		std::function<void(int section, int row)> PickRequested;
		std::function<void(int section, int row)> ActionRequested;
		// The asset's reveal button, a read-only asset field, or the body of an entity row.
		std::function<void(int section, int row)> ReferenceClicked;
		// Right-click on an editable reference, including its icon, text and reveal button.
		std::function<void(int section, int row, float x, float y)> ReferenceMenu;
		// Right-click on a color swatch, also a read-only one. SetColor pastes a color as one edit.
		std::function<void(int section, int row, float x, float y)> ColorMenu;
		void SetColor(int section, int row, const float (&rgba)[4]);
		// Reads typed text that is not a plain number, such as "2*3" or "/2" with the value before the edit.
		std::function<bool(std::string_view text, double current, double& value)> Evaluate;
		// Something dragged with AssetDragGroup (an AssetGrid tile) was dropped on an Asset or Entity row: the dragged
		// widget's key, which AssetGrid::ItemOfKey turns into its item. Read-only rows take no drops.
		std::function<void(int section, int row, Key source)> AssetDropped;
		uint32_t AssetDragGroup = 0xA55E;
		// A Movable section's grip was dropped on another Movable section's header: section should take target's place.
		// The grid does not reorder Sections itself. A right click on a header reports SectionMenu at the pointer.
		std::function<void(int section, int target)> SectionMoved;
		uint32_t SectionDragGroup = 0x5EC7;
		// Widgets after the last section inside the scrolled column, such as an "Add Component" button; parent is a
		// Column the host fills (keys outside the grid's range).
		std::function<void(WidgetTree& tree, Key parent)> Footer;
		// Section titles in bold; false draws them regular, as the Funke editor does.
		bool BoldHeaders = true;
		float RowHeight = 40, FontSize = 17, LabelWidth = 170, HeaderHeight = 46, Indent = 12;
		uint32_t Background, HeaderColor, FieldColor, ButtonColor, TextColor, MutedTextColor, AccentColor, LineColor, PopupColor, BorderColor;
		uint32_t AxisColors[4];
		// Icons of reference rows: an asset, an entity and the picker button.
		Icon AssetIcon = Icons::File, EntityIcon = Icons::Cube, PickIcon = Icons::Target;
		Icon PipetteIcon; // Falls back to the localized Pick label when no icon is supplied.

		Key RowKey(int section, int row) const { return HeaderKey(section) + 64 + Key(row) * 32; }
		Key HeaderKey(int section) const { return m_First + 16 + Key(section) * SectionStride(); }
		// The scrub handle (the label, or the axis letter of a component) and the text field of a component.
		Key ScrubKey(int section, int row, int component = -1) const { return component < 0 ? RowKey(section, row) + 2 : RowKey(section, row) + 8 + Key(component) * 4; }
		Key FieldKey(int section, int row, int component = 0) const { return RowKey(section, row) + 9 + Key(component) * 4; }
		Key GraphPathKey(int section, int row) const { return FieldKey(section, row) + 1; }
		Key EditorKey(int section, int row) const { return RowKey(section, row) + 3; }
		Key PickKey(int section, int row) const { return RowKey(section, row) + 4; }
		Key RevealKey(int section, int row) const { return RowKey(section, row) + 28; }
		Key ActionKey(int section, int row) const { return RowKey(section, row) + 29; }
		Key GripKey(int section) const { return HeaderKey(section) + 13; }
		Key MenuKey(int section) const { return HeaderKey(section) + 7; }
		Key FooterKey() const { return m_First + 2; }
		// A section's box: its separator line, header and rows. While its grip is dragged the box lifts and follows the
		// pointer and the other sections slide aside to where it would land.
		Key SectionKey(int section) const { return HeaderKey(section) + 15; }
		// The section being dragged by its grip and the index it would land at, -1 when none.
		int DraggedSection() const { return m_DragSection; }
		int DropSection() const { return m_DropSection; }
		Key PopupKey() const { return m_First + Range() - 1024; }
		bool PopupOpen() const { return m_PopupSection >= 0; }
		// Commit live changes before a history step or before replacing the property bindings.
		void FinishEdit(bool closePopup = false);
		// An entry of the open choice list of an Enum row with ChoiceIcons (at most 120 entries).
		Key ChoiceKey(int choice) const { return PopupKey() + 16 + Key(choice) * 8; }

		void Build(WidgetTree& tree, Key parent) override;
		void Build(WidgetTree& tree, Key parent, Icon reorderIcon);
		// Insert content before a property or return false to replace or hide it.
		// Row indices and edit callbacks stay stable while a group is collapsed.
		using BeforeRow = std::function<bool(WidgetTree&, Key parent, int section, int row)>;
		void Build(WidgetTree& tree, Key parent, Icon reorderIcon, const BeforeRow& beforeRow);
		// Adds one row under a parent of the host's, for a BeforeRow that returns false. Keys RowKey + 30 and + 31 are free.
		void BuildRow(WidgetTree& tree, int s, int r, Key parent);
		void BuildPopup(WidgetTree& tree, Key overlay) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		void Apply(const Palette& palette) override;

	private:
		Key SectionStride() const { return Range() / 256; }
		int RowLimit() const { return Range() == k_Range ? 120 : int((SectionStride() - 64) / 32); }
		bool Locate(Key id, int& section, int& row, Key& part) const;
		void BuildNumber(WidgetTree& tree, Key handle, Key field, Key parent, const Property& p, int component, float weight, std::string_view letter, uint32_t letterColor);
		float FieldRadius() const;
		void Outline(Widget& field) const;
		void Begin(int s, int r);
		void End(int s, int r);
		void Set(Document& document, int s, int r, int component, float value);
		void SetExact(Document& document, int s, int r, int component, ExactNumber value);
		void CommitField(Document& document, int s, int r, int component);
		void PickColor(Document& document, const Event& e);
		Property* At(int s, int r);
		std::string Format(const Property& p, int component) const;
		// The edit in progress: a scrub (pointer held on a handle) or a typed field.
		int m_EditSection = -1, m_EditRow = -1, m_EditComponent = -1;
		bool m_Scrubbing = false;
		float m_ScrubX = 0, m_ScrubStart = 0;
		ExactNumber m_ScrubExact;
		Key m_TypingField = 0;
		bool m_FieldEdited = false;
		std::string m_TypedText;
		// The color popup: which row, where, and the picked HSV.
		int m_PopupSection = -1, m_PopupRow = -1;
		PopupWindow m_Popup;
		float m_Hue = 0, m_Sat = 0, m_Val = 0;
		int m_PopupDrag = 0;
		float m_ContentWidth = 0;
		Key m_Overlay = 0;
		ColorSampler m_Sampler;
		void BuildMagnifier(WidgetTree& tree, Key target);
		float m_SampleX = 0, m_SampleY = 0;
		float m_LensX = 0, m_LensY = 0;
		uint32_t m_Sample = 0;
		// The open popup is an Enum row's choice list (not the color picker), as wide as its field.
		bool m_ChoicePopup = false;
		float m_ChoiceWidth = 0;
		void BuildChoicePopup(WidgetTree& tree, Key overlay, const Property& p);
		std::string m_Scratch;
		int m_DragSection = -1, m_DropSection = -1;
		// The dragged box's offset from its slot and where the pointer holds it; Settle keeps the boxes sliding after a
		// cancelled drag.
		float m_LiftY = 0, m_Grab = 0, m_Settle = 0;
		int m_SettleSection = -1;
		bool m_GrabPending = false;
		std::vector<int> m_Order;
		std::vector<float> m_Heights;
		FoldTracker m_Folds;
	};

	// ---- log ----

	enum class LogLevel : uint8_t { Info, Warning, Error };
	struct LogEntry {
		LogLevel Level = LogLevel::Info;
		std::string Message, Source;
		double Time = 0;
		// Identical entries folded into this one while Collapse is on.
		uint32_t Count = 1;
		// The call site is independent of the human-readable source column.
		std::string SourceFile;
		int SourceLine = 0;
	};
	// A virtualised log like the Log panel: rows with a level icon, a two-line message, source and time columns; a
	// toolbar with Clear, Collapse, a filter field and level toggles with counts; collapsing of identical entries and
	// auto-scroll while at the bottom. Keys [first, first + 2^24), at most MaxEntries (default 20000) kept.
	class FUNKE_UI_API LogList : public Control {
	public:
		static constexpr Key k_Range = Key(1) << 24;
		explicit LogList(Key first);
		std::function<void(size_t entry)> EntrySelected, EntryActivated;
		float RowHeight = 56, FontSize = 16, ToolbarHeight = 48;
		size_t MaxEntries = 20000;
		uint32_t Background, AltRowColor, TextColor, MutedTextColor, AccentColor, SelectionColor, InfoColor, WarningColor, ErrorColor, LineColor, FieldColor;
		bool ShowInfo = true, ShowWarnings = true, ShowErrors = true, Collapse = false, AutoScroll = true;
		// The level icons by LogLevel (rows and toggles); Colored image icons skip the level tint.
		Icon LevelIcons[3] = { Icons::Info, Icons::Warning, Icons::Error };
		// The Funke editor's arrangement: a filter field with a magnifier, flat level counts, Collapse and Auto-scroll
		// text toggles, a trash button and a "..." button in the toolbar; rows with a large level icon, the message on
		// as many lines as fit and source and time at the right. Collapse groups consecutive matches in this layout.
		bool EditorLayout = false;
		float FilterWidth = 300;
		Icon SearchIcon = Icons::Search, ClearIcon = Icons::Trash;
		// Right click on a row (the entry is selected first) and the "..." button (EditorLayout): where to open a menu.
		std::function<void(size_t entry, float x, float y)> EntryContextMenu;
		std::function<void(float x, float y)> MoreRequested;

		void Add(LogLevel level, std::string_view message, std::string_view source = {}, double time = 0,
			std::string_view sourceFile = {}, int sourceLine = 0);
		void Clear();
		void SetFilter(std::string_view filter);
		const std::string& Filter() const { return m_Filter; }
		void SetCollapse(bool collapse);
		void SetAutoScroll(bool follow);
		void RevealSelection();
		// In the editor layout this includes every filtered message, even inside a collapsed row.
		const std::vector<size_t>& MatchingEntries() const { return m_Matches; }
		void SetLevelShown(LogLevel level, bool shown);
		// Entries in order of arrival; with Collapse the first of identical ones carries their Count.
		const std::vector<LogEntry>& Entries() const { return m_Entries; }
		size_t CountOf(LogLevel level) const { return m_Counts[size_t(level)]; }
		size_t VisibleCount() const { return m_Visible.size(); }
		// The entry index of a visible row.
		size_t VisibleEntry(size_t row) const { return m_Visible[row]; }
		int SelectedEntry() const { return m_SelectedEntry; }
		Key RowKey(size_t row) const { return m_First + 4096 + Key(row); }
		Key ScrollKey() const { return m_First + 1; }
		Key ClearKey() const { return m_First + 16; }
		Key CollapseKey() const { return m_First + 17; }
		Key FilterKey() const { return m_First + 18; }
		Key LevelKey(LogLevel level) const { return m_First + 20 + Key(level) * 4; }
		Key AutoScrollKey() const { return m_First + 48; }
		Key MoreKey() const { return m_First + 49; }

		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		void Apply(const Palette& palette) override;

	private:
		Key PartKey(size_t row, int part) const { return m_First + (Key(1) << 22) + Key(row) * 8 + Key(part); }
		void BuildEditorToolbar(WidgetTree& tree);
		void AppendVisible(size_t index);
		bool Passes(size_t entry) const;
		void Refilter();
		void Trim();
		void Fold(LogEntry& entry, size_t index);
		std::vector<LogEntry> m_Entries;
		std::vector<size_t> m_Matches;
		bool m_Reveal = false;
		std::vector<size_t> m_Visible;
		std::unordered_map<std::string, size_t> m_Folded;
		size_t m_Counts[3] = {};
		std::string m_Filter, m_FilterLower, m_KeyScratch;
		float m_Offset = 0, m_Viewport = 300;
		bool m_ShortToolbar = false, m_MinimalToolbar = false;
		int m_FirstShown = -1, m_SelectedEntry = -1;
		bool m_AtBottom = true, m_ScrollPending = false;
		double m_Clock = 0, m_LastClickTime = -1;
		int m_LastClickEntry = -1;
	};

	// ---- asset browser ----

	struct AssetItem {
		std::string Name, Path;
		bool Folder = false;
		Icon Glyph;
		uint32_t IconColor = 0;
		// A thumbnail texture, zero for the icon.
		uint64_t Texture = 0;
		uint64_t Tag = 0;
		// A short label over the lower edge of the picture, such as a warning, and the tooltip instead of the name.
		std::string Note, Tooltip;
		uint32_t NoteColor = 0;
	};
	// A project browser like the Project panel: a folder tree on the left (Folders(), a TreeView keyed by path) and on
	// the right a breadcrumb path, a search field, a zoom slider and a virtualised grid of tiles (icon or thumbnail
	// and label) with single and Ctrl/Shift selection and double click to open. The host fills Items for the current
	// path when PathChanged fires. Keys [first, first + 2^26).
	class FUNKE_UI_API AssetGrid : public Control {
	public:
		static constexpr Key k_Range = Key(1) << 26;
		explicit AssetGrid(Key first);
		std::vector<AssetItem> Items;
		std::function<void(const std::string& path)> PathChanged;
		// Double click or Enter on a tile; folders open by default after this (set OpenFolders false to stop that).
		std::function<void(int item)> ItemActivated;
		std::function<void()> SelectionChanged;
		std::function<void(int item, float x, float y)> ItemContextMenu;
		std::function<void(const std::string& search)> SearchChanged;
		// A tile was picked up to drag (onto a PropertyGrid asset row or any DropTarget of DragGroup); DragEnded with
		// whether it landed on a target.
		std::function<void(int item)> DragStarted;
		std::function<void(int item, bool dropped)> DragEnded;
		bool AllowDragging = true;
		uint32_t DragGroup = 0xA55E;
		float TileSize = 112, MinTile = 72, MaxTile = 200, FontSize = 15, TreeWidth = 260, HeaderHeight = 48, Gap = 10;
		bool OpenFolders = true;
		uint32_t Background, TileColor, TextColor, MutedTextColor, AccentColor, SelectionColor, FieldColor, LineColor;
		uint32_t SelectedNameColor, SelectedNameTextColor;
		// Editor layout: search and folder trail above the tiles, zoom and refresh in a fixed footer.
		// Each chevron lists the parent folder's children from Folders(), including collapsed branches.
		bool EditorLayout = false;
		// The share of a tile its icon or thumbnail takes.
		float ArtShare = .62f;
		Icon SearchIcon = Icons::Search, RefreshIcon = Icons::Refresh;
		// The refresh button (EditorLayout).
		std::function<void()> RefreshRequested;
		// A right click on empty space of the grid.
		std::function<void(float x, float y)> EmptyContextMenu;
		// Dragging in empty space draws a box and selects every tile it touches; Ctrl or Shift adds to the selection.
		// A click on empty space clears the selection.
		bool BoxSelect = true;

		TreeView& Folders() { return m_Folders; }
		// Shows a folder: "Assets/Textures" splits into breadcrumbs at '/'.
		void SetPath(std::string_view path);
		const std::string& Path() const { return m_Path; }
		const std::string& Search() const { return m_Search; }
		void SetSearch(std::string_view text);
		// Items passing the search, in order.
		size_t VisibleCount() const { return m_Shown.size(); }
		int VisibleItem(size_t index) const { return m_Shown[index]; }
		bool IsSelected(int item) const;
		const std::vector<int>& Selection() const { return m_Selection; }
		void Select(int item, bool add = false);
		// Select the item, clearing a conflicting filter and scrolling its tile into view.
		void Reveal(int item);
		void ClearSelection();
		// The item of a tile key (such as a Drop event's Related), -1 for other keys.
		int ItemOfKey(Key id) const;
		// The item being dragged, -1 when none.
		int DraggedItem() const { return m_Dragged; }
		Key TileKey(size_t visible) const { return m_First + (Key(1) << 22) + Key(visible) * 4; }
		Key NoteKey(size_t visible) const { return m_First + (Key(3) << 23) + Key(visible); }
		Key CrumbKey(int segment) const { return m_First + 64 + Key(segment); }
		Key CrumbArrowKey(int segment) const { return m_First + 128 + Key(segment); }
		Key SearchKey() const { return m_First + 16; }
		Key ZoomKey() const { return m_First + 17; }
		Key ScrollKey() const { return m_First + 18; }
		Key BackKey() const { return m_First + 30; }
		Key ZoomOutKey() const { return m_First + 31; }
		Key ZoomInKey() const { return m_First + 32; }
		Key RefreshKey() const { return m_First + 33; }
		// The empty space behind the tiles (box selection, EmptyContextMenu) and the selection box.
		Key BackgroundKey() const { return m_First + 4; }
		Key BoxKey() const { return m_First + 10; }
		bool BoxSelecting() const { return m_Boxing; }

		void Build(WidgetTree& tree, Key parent) override;
		void BuildPopup(WidgetTree& tree, Key overlay) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;

	private:
		void BuildEditorHeader(WidgetTree& tree);
		void BuildEditorTrail(WidgetTree& tree, Funke::UI::Key parent, float width);
		void BuildEditorFooter(WidgetTree& tree);
		void OpenFolderMenu(Document& document, int segment);
		float TileWidth() const;
		float LabelHeight() const;
		float RowStep() const;
		void UpdateBox();
		bool OverTile(float x, float y) const;
		void SetZoom(float tile);
		bool m_Boxing = false, m_BoxMoved = false;
		float m_BoxX0 = 0, m_BoxY0 = 0, m_BoxX1 = 0, m_BoxY1 = 0;
		std::vector<int> m_BoxBase;
		float m_BodyX = 0, m_BodyY = 0, m_BoxStartOffset = 0;
		int TileOf(Key id) const;
		void Refilter();
		void Activate(int item);
		int Columns() const;
		TreeView m_Folders;
		std::string m_Path, m_Search;
		std::vector<std::string_view> m_Crumbs;
		std::vector<std::string> m_MenuFolders;
		std::vector<int> m_Shown, m_Selection;
		int m_Anchor = -1, m_Dragged = -1, m_RevealItem = -1;
		bool m_RevealPlaced = false;
		Key m_PreviewLayer = 0;
		float m_PreviewX = 0, m_PreviewY = 0;
		float m_Offset = 0, m_Viewport = 300, m_GridWidth = 600, m_PanelWidth = 600;
		int m_FirstShown = -1;
		size_t m_ItemsSeen = 0;
		double m_Clock = 0, m_LastClickTime = -1;
		int m_LastClick = -1;
		bool m_Ctrl = false, m_Shift = false;
	};

	// ---- navigation list ----

	struct NavigationItem { std::string Title, Tooltip; Icon Glyph; uint32_t IconColor = 0; uint64_t Tag = 0; };
	// A vertical list of categories, as the left side of a settings window: an icon and a title a row, one row
	// chosen. Click, or Up/Down/Home/End while a row has keyboard focus, chooses. Keys [first, first + 2048), at most 250 rows.
	class FUNKE_UI_API NavigationList : public Control {
	public:
		static constexpr Key k_Range = 2048;
		explicit NavigationList(Key first);
		std::vector<NavigationItem> Items;
		int Selected = 0;
		// A row was chosen by the user (not by Select): its index.
		std::function<void(int)> Chosen;
		float RowHeight = 30, FontSize = 14, IconSize = 16, Width = 0, Gap = 2;
		uint32_t TextColor, MutedTextColor, SelectedColor, SelectedTextColor, IconTint, AccentTint;
		Key RowKey(int index) const { return m_First + 16 + Key(index) * 8; }
		// Chooses a row without reporting Chosen.
		void Select(int index);
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;
	private:
		void Choose(int index);
		float m_Round = 1;
	};

	// ---- small controls ----

	// A text field with a magnifier and a clear button. Keys [first, first + 8).
	class FUNKE_UI_API SearchField : public Control {
	public:
		static constexpr Key k_Range = 8;
		explicit SearchField(Key first);
		std::string Text, Placeholder;
		std::function<void(const std::string&)> TextChanged;
		std::function<void(const std::string&)> Submitted;
		float Height = 44, FontSize = 18, Width = 0;
		uint32_t FieldColor, TextColor, MutedTextColor, AccentColor;
		uint32_t OutlineColor = 0, LineColor = 0; // A single outline around the magnifier, field and clear button.
		Key FieldKey() const { return m_First + 1; }
		Key ClearKey() const { return m_First + 3; }
		void SetText(std::string_view text);
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Apply(const Palette& palette) override;
	};

	// A searchable, keyboard-driven popup of commands. Rows retain their keys when filtered.
	class FUNKE_UI_API CommandPalette : public Control {
	public:
		static constexpr Key k_Range = 4096;
		explicit CommandPalette(Key first);
		void Open(std::vector<MenuItem> commands);
		void Close();
		bool IsOpen() const { return m_Open; }
		Key FieldKey() const { return m_Search.FieldKey(); }
		Key ItemKey(size_t index) const { return m_First + 16 + Key(index) * 4; }
		void Build(WidgetTree&, Key) override {}
		void BuildPopup(WidgetTree& tree, Key overlay) override;
		bool HandleEvent(Document& document, const Event& e) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Update(Document& document, float dt) override;
		void Apply(const Palette& palette) override;
	private:
		void Filter();
		void Invoke(Document& document, size_t index);
		SearchField m_Search;
		Palette m_Palette;
		std::vector<MenuItem> m_Commands;
		std::vector<size_t> m_Matches;
		Key m_Overlay = 0;
		float m_Width = 0, m_Height = 0, m_LastX = -1, m_LastY = -1;
		int m_Selected = -1;
		bool m_Open = false, m_Reveal = false;
	};

	// A dropdown (combo box) of choices. Keys [first, first + 4).
	class FUNKE_UI_API Dropdown : public Control {
	public:
		static constexpr Key k_Range = 4;
		explicit Dropdown(Key first);
		std::vector<std::string> Choices;
		int Selected = 0;
		std::function<void(int)> SelectionChanged;
		float Width = 0, Height = 44, FontSize = 18;
		uint32_t FieldColor, TextColor;
		std::string Name;
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Apply(const Palette& palette) override;
	private:
		std::string m_Text;
	};

	// A temporary, non-interactive message over content. Keys [first, first + 3).
	// Update after submitting the tree so a newly shown message can start its entrance.
	class FUNKE_UI_API Snackbar : public Control {
	public:
		explicit Snackbar(Key first);
		void Show(std::string_view message, Icon glyph = {});
		void Dismiss();
		bool Visible() const { return !m_Text.empty(); }
		float MaxWidth = 0, Y = 18;
		void Build(WidgetTree& tree, Key parent) override;
		void Update(Document& document, float dt) override;
		void Apply(const Palette& palette) override;
	private:
		std::string m_Text;
		Icon m_Glyph;
		uint32_t m_Background, m_Line, m_Ink;
		float m_Elapsed = 0;
		bool m_Starting = false;
	};

	struct StatusItem { Icon Glyph; uint32_t IconColor = 0; std::string Text, Tooltip; bool Clickable = false; uint64_t Tag = 0; };
	// A status bar: items on the left and right, each an icon and text, optionally clickable. Keys [first, first + 1024), at most 120 items a side.
	class FUNKE_UI_API StatusBar : public Control {
	public:
		static constexpr Key k_Range = 1024;
		explicit StatusBar(Key first);
		std::vector<StatusItem> Left, Right;
		// Index into Left, or into Right as -1 - index.
		std::function<void(int)> Clicked;
		float Height = 34, FontSize = 15;
		uint32_t Background, TextColor, MutedTextColor, LineColor;
		Key ItemKey(bool right, int index) const { return m_First + 8 + (right ? 120 : 0) + Key(index); }
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Apply(const Palette& palette) override;
	};

	// Panes side by side (Horizontal) or stacked with draggable dividers; the dragged sizes stay as Weights. Build adds
	// the split and its panes: put each pane's content under Pane(i). Keys [first, first + 64), at most 60 panes.
	class FUNKE_UI_API Splitter : public Control {
	public:
		static constexpr Key k_Range = 64;
		Splitter(Key first, bool horizontal, int panes);
		bool Horizontal;
		std::vector<float> Weights;
		std::vector<float> MinSizes;
		float Gap = 6;
		std::function<void()> Resized;
		Key SplitKey() const { return m_First; }
		Key Pane(int index) const { return m_First + 2 + Key(index); }
		void Build(WidgetTree& tree, Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
	};

	// ---- animation ----

	// A key of a Dopesheet row or a CurveEditor curve.
	struct KeyRef {
		int Row = -1, Key = -1;
		bool operator==(const KeyRef&) const = default;
	};

	struct DopesheetRow {
		std::string Label;
		// Dim text at the right of the label, such as the value at the playhead.
		std::string Detail, Tooltip;
		// A group header (an entity and component): a band whose keys summarise the tracks below and are not selectable.
		bool Group = false;
		// Keys drawn as squares (stepped values such as sprites) instead of diamonds.
		bool Discrete = false;
		// The label in the warning color, such as a track that cannot be applied.
		bool Warning = false;
		// A dot before the label; zero draws none.
		uint32_t Color = 0;
		// Key times in seconds.
		std::vector<float> Keys;
		uint64_t Tag = 0;
	};

	// A keyframe dopesheet like an animation editor's: a time ruler with a playhead, a column of row labels and lanes of
	// key diamonds. Drag the ruler to scrub; click a key to choose it (Ctrl adds), drag chosen keys in time, drag empty
	// lane space to box-select, click it to move the playhead, double-click a row's lane to ask for a key there. Times
	// snap to frames of SampleRate unless Shift is held. Labels choose rows (Ctrl adds). Zooming and panning are the
	// host's (ZoomAt, Pan from the wheel or a middle drag). Moving keys changes Rows in place and reports MoveBegan,
	// KeysMoved and MoveEnded with the time delta. With Lanes set the key lanes give way to host content (a CurveEditor
	// on the same time axis) under the ruler. Keys [first, first + 2^20), at most about 130000 rows.
	class FUNKE_UI_API Dopesheet : public Control {
	public:
		static constexpr Funke::UI::Key k_Range = Funke::UI::Key(1) << 20;
		explicit Dopesheet(Funke::UI::Key first);
		std::vector<DopesheetRow> Rows;
		// The playhead and the clip's end (past it the lanes dim), in seconds; SampleRate is frames per second.
		float Time = 0, Length = 1, SampleRate = 60;
		// The view: the time at the lanes' left edge and the zoom.
		float ViewStart = -.05f, PixelsPerSecond = 200;
		float LabelWidth = 260, RowHeight = 26, RulerHeight = 28, FontSize = 14;
		bool Snap = true;
		std::string EmptyText;
		uint32_t Background, RulerColor, GroupColor, TextColor, MutedTextColor, KeyColor, SelectedKeyColor, SelectionColor,
			LineColor, PlayheadColor, WarningColor, BoxColor;
		// Widgets left of the ruler (an "Add Property" button); parent is a Row LabelWidth wide.
		std::function<void(WidgetTree& tree, Funke::UI::Key parent)> Header;
		// When set, replaces the key lanes: parent is a Stack right of the labels under the ruler.
		std::function<void(WidgetTree& tree, Funke::UI::Key parent)> Lanes;
		// The playhead was scrubbed or clicked to a new time.
		std::function<void(float time)> TimeChanged;
		std::function<void()> SelectionChanged, RowSelectionChanged;
		// Chosen keys start moving, moved (live) and were let go; delta is seconds from where they started.
		std::function<void()> MoveBegan;
		std::function<void(float delta)> KeysMoved, MoveEnded;
		// A double click on a row's lane where it has no key.
		std::function<void(int row, float time)> KeyRequested;
		// Right click on a key (chosen first) or on a row's label or empty lane: x and y for a ContextMenu.
		std::function<void(int row, int key, float x, float y)> KeyContextMenu;
		std::function<void(int row, float x, float y)> RowContextMenu;

		const std::vector<KeyRef>& Selection() const { return m_Selection; }
		bool IsSelected(int row, int key) const;
		void SetSelection(std::vector<KeyRef> keys);
		void ClearSelection();
		const std::vector<int>& SelectedRows() const { return m_SelectedRows; }
		bool IsRowSelected(int row) const;
		void SetSelectedRows(std::vector<int> rows);
		// Lane units (from the lanes' left edge) and seconds.
		float TimeToX(float time) const { return (time - ViewStart) * PixelsPerSecond; }
		float XToTime(float x) const { return ViewStart + x / PixelsPerSecond; }
		// The time on the frame grid (unless Shift is held or Snap is off), never below zero.
		float SnapTime(float time) const;
		// Fits 0 to `end` seconds into the lanes (after the first layout if there is none yet).
		void FrameAll(float end);
		// Zooms the time axis by factor around a canvas x; Pan moves the view by canvas units.
		void ZoomAt(float factor, float canvasX);
		void Pan(float dx);
		// The width of the lanes at the last layout.
		float LaneWidth() const { return m_LaneWidth; }
		// The point (canvas units) is over the ruler or the lanes.
		bool OverTimeline(const Document& document, float x, float y) const;
		Funke::UI::Key RulerKey() const { return m_First + 3; }
		Funke::UI::Key ScrollKey() const { return m_First + 10; }
		Funke::UI::Key LanesKey() const { return m_First + 13; }
		Funke::UI::Key LanesHostKey() const { return m_First + 20; }
		Funke::UI::Key LabelKey(int row) const { return m_First + 4096 + Funke::UI::Key(row) * 8; }
		// Where a key is drawn, in canvas units; false when the row or key does not exist or is not laid out.
		bool KeyPosition(const Document& document, int row, int key, float& x, float& y) const;

		void Build(WidgetTree& tree, Funke::UI::Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;

	private:
		enum class Mode : uint8_t { None, Scrub, Keys, Box };
		void BuildRuler(WidgetTree& tree);
		void BuildLanes(WidgetTree& tree, float height);
		bool KeyAt(float x, float y, int& row, int& key) const;
		float KeyRadius() const { return RowHeight * .26f > 4.f ? RowHeight * .26f : 4.f; }
		void Select(int row, int key, bool add);
		void Scrub(float x);
		std::vector<KeyRef> m_Selection;
		std::vector<int> m_SelectedRows;
		std::vector<float> m_Origins;
		Mode m_Mode = Mode::None;
		bool m_Moved = false, m_Ctrl = false, m_Shift = false;
		float m_DownX = 0, m_DownY = 0, m_BoxX = 0, m_BoxY = 0, m_Delta = 0;
		float m_LaneX = 0, m_LaneWidth = 0, m_ViewHeight = 0, m_PendingFrame = -1;
		double m_Clock = 0, m_LastDown = -1;
		float m_LastDownX = 0, m_LastDownY = 0;
	};

	enum class CurveInterpolation : uint8_t { Linear, Step, Bezier };
	// Tangents are slopes in value per second; a key's interpolation applies to the segment after it.
	struct CurveKey {
		float Time = 0, Value = 0, InTangent = 0, OutTangent = 0;
		CurveInterpolation Interpolation = CurveInterpolation::Linear;
		bool operator==(const CurveKey&) const = default;
	};
	struct CurveTrack {
		std::string Label;
		uint32_t Color = 0;
		// Sorted by time.
		std::vector<CurveKey> Keys;
		uint64_t Tag = 0;
	};
	// The curve's value at time: clamped outside its keys, linear, stepped or cubic Hermite through the tangents.
	FUNKE_UI_API float EvaluateCurve(std::span<const CurveKey> keys, float time);

	// A curve editor for animation curves on a time axis: value grid with labels, the curves, their keys as dots and the
	// tangent handles of a single chosen Bezier key. Click a key to choose it (Ctrl adds) and drag chosen keys in time
	// and value; drag a handle to shape the curve (both sides stay aligned unless Ctrl is held); click empty space to
	// move the playhead. Edits change Curves in place and report EditBegan, Edited (live) and EditEnded; moved keys are
	// sorted again when let go. Zoom and pan are the host's (ZoomAt, Pan). Keys [first, first + 4096), at most 500 curves.
	class FUNKE_UI_API CurveEditor : public Control {
	public:
		static constexpr Funke::UI::Key k_Range = 4096;
		explicit CurveEditor(Funke::UI::Key first);
		std::vector<CurveTrack> Curves;
		float Time = 0, Length = 0;
		// Moved keys land on multiples of SnapStep seconds unless Shift is held; zero places them freely.
		float SnapStep = 0;
		float ViewStart = -.05f, PixelsPerSecond = 200, ValueMin = -1, ValueMax = 1;
		float FontSize = 12, KeyRadius = 4.5f, HandleLength = 42, LineWidth = 1.6f;
		std::string EmptyText;
		uint32_t Background, GridColor, AxisColor, MutedTextColor, SelectedKeyColor, HandleColor, PlayheadColor, DimColor;
		// Values for drawing instead of EvaluateCurve (such as an engine curve with a rotation mode); optional.
		std::function<float(int curve, float time)> Sampler;
		std::function<void()> EditBegan, Edited, EditEnded, SelectionChanged;
		std::function<void(float time)> TimeChanged;
		std::function<void(int curve, int key, float x, float y)> KeyContextMenu;

		const std::vector<KeyRef>& Selection() const { return m_Selection; }
		bool IsSelected(int curve, int key) const;
		void SetSelection(std::vector<KeyRef> keys);
		void ClearSelection();
		float TimeToX(float time) const { return (time - ViewStart) * PixelsPerSecond; }
		float XToTime(float x) const { return ViewStart + x / PixelsPerSecond; }
		float ValueToY(float value) const;
		float YToValue(float y) const;
		// Fits the keys' times (and with values their value range) into the view.
		void FrameAll(bool values = true);
		// Zooms around a canvas point: time with values false, the value axis with values true. Pan moves by canvas units.
		void ZoomAt(float factor, float canvasX, float canvasY, bool values = false);
		void Pan(float dx, float dy);
		Funke::UI::Key CanvasKey() const { return m_First; }
		bool KeyPosition(const Document& document, int curve, int key, float& x, float& y) const;
		// The ends of the chosen key's in (side -1) and out (side 1) handles, in canvas units.
		bool HandlePosition(const Document& document, int side, float& x, float& y) const;

		void Build(WidgetTree& tree, Funke::UI::Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;

	private:
		enum class Mode : uint8_t { None, Keys, InTangent, OutTangent };
		float Sample(int curve, float time) const;
		bool KeyAt(float x, float y, int& curve, int& key) const;
		bool HandleOffset(int side, float& dx, float& dy) const;
		void Select(int curve, int key, bool add);
		void SortKeys();
		std::vector<KeyRef> m_Selection;
		std::vector<float> m_OriginTimes, m_OriginValues;
		Mode m_Mode = Mode::None;
		bool m_Started = false, m_Ctrl = false, m_Shift = false;
		float m_DownX = 0, m_DownY = 0, m_Width = 0, m_Height = 0, m_X = 0, m_Y = 0;
		bool m_PendingFrame = false, m_PendingValues = false;
	};

	// ---- node graph ----

	// A box of a NodeGraph. Edges join nodes directly (border to border), as in a state machine.
	struct GraphNode {
		std::string Title, Subtitle;
		// The node's center in graph units.
		float X = 0, Y = 0;
		// Zero takes the graph's NodeWidth and NodeHeight.
		float Width = 0, Height = 0;
		// Fill, title and outline colors; zero takes the graph's.
		uint32_t Color = 0, TextColor = 0, BorderColor = 0;
		// A bar along the left edge, such as a default state's mark; zero draws none.
		uint32_t Stripe = 0;
		Icon Glyph;
		uint32_t IconColor = 0;
		// Outlined like a chosen node, such as the state that is playing.
		bool Highlighted = false;
		// A bar along the bottom edge filled from 0 to 1; negative draws none.
		float Progress = -1;
		bool Movable = true;
		// Edges may start from it (its handle, BeginConnect) and end on it.
		bool CanConnectFrom = true, CanConnectTo = true;
		uint64_t Tag = 0;
	};
	// An arrow from one node to another, curved so that edges both ways between two nodes stay apart.
	struct GraphEdge {
		int From = 0, To = 0;
		// Zero takes the graph's EdgeColor.
		uint32_t Color = 0;
		bool Dashed = false;
		// False: drawn only, never chosen (such as an entry's arrow).
		bool Selectable = true;
		uint64_t Tag = 0;
	};
	// A node graph editor on a gridded canvas: nodes as rounded boxes with a title and an optional subtitle, joined by
	// curved arrows. Click a node to choose it (Ctrl adds or removes), drag chosen nodes to move them, drag empty space
	// to box-select, click an arrow to choose it. Drag the handle on the right edge of the hovered or chosen node onto
	// another node to ask for an edge (ConnectRequested), or start one with BeginConnect and click the target. A
	// double click on a node reports NodeActivated; a right click reports ContextMenu with what is under the pointer.
	// Zooming and panning are the host's (ZoomAt and Pan from the wheel or a middle drag) or the zoom buttons'. Moving
	// changes Nodes in place and reports MoveBegan, NodesMoved (live) and MoveEnded. The graph never adds or removes
	// nodes or edges itself. Keys [first, first + 2^20): at most 60000 nodes and 15000 edges.
	class FUNKE_UI_API NodeGraph : public Control {
	public:
		static constexpr Funke::UI::Key k_Range = Funke::UI::Key(1) << 20;
		explicit NodeGraph(Funke::UI::Key first);
		std::vector<GraphNode> Nodes;
		std::vector<GraphEdge> Edges;
		// Where the graph's origin is on the canvas (canvas units from its top left) and the zoom.
		float PanX = 0, PanY = 0, Zoom = 1, MinZoom = .3f, MaxZoom = 2.5f;
		float NodeWidth = 170, NodeHeight = 44, FontSize = 14, GridSize = 24, EdgeWidth = 1.8f;
		// Moved nodes land on multiples of Snap graph units; zero places them freely.
		float Snap = 0;
		bool ShowGrid = true, MultiSelect = true, ShowZoomButtons = true, AllowConnect = true;
		std::string EmptyText;
		// Nonzero: things dragged with this drag group (AssetGrid tiles) can be dropped on the canvas (Dropped).
		uint32_t DropGroup = 0;
		uint32_t Background, GridColor, GridMajorColor, NodeColor, TextColor, MutedTextColor, BorderColor, AccentColor, EdgeColor,
			BoxColor, ShadowColor, ButtonColor;
		std::function<void()> SelectionChanged;
		std::function<void()> MoveBegan, NodesMoved, MoveEnded;
		// An edge was asked for from a node to another (the handle dragged onto it, or BeginConnect and a click).
		std::function<void(int from, int to)> ConnectRequested;
		// A double click on a node.
		std::function<void(int node)> NodeActivated;
		// A right click: the node or edge under the pointer (-1 when none; it is chosen first), the canvas point for a
		// ContextMenu and the graph point (to create something there).
		std::function<void(int node, int edge, float x, float y, float graphX, float graphY)> ContextMenu;
		// A drag of DropGroup was let go on the canvas: the graph point and the dragged widget's key.
		std::function<void(float graphX, float graphY, Funke::UI::Key source)> Dropped;

		const std::vector<int>& SelectedNodes() const { return m_SelectedNodes; }
		int SelectedEdge() const { return m_SelectedEdge; }
		bool IsNodeSelected(int node) const;
		// Choosing in code reports nothing.
		void SetSelection(std::vector<int> nodes, int edge = -1);
		void ClearSelection() { SetSelection({}, -1); }
		// Starts an edge from node: it follows the pointer until a click on a node asks for it, Escape or a click
		// elsewhere cancels.
		void BeginConnect(int node);
		void CancelConnect();
		bool Connecting() const { return m_Wire >= 0; }
		int ConnectSource() const { return m_Wire; }
		// Canvas-local units and graph units.
		float ToScreenX(float graphX) const { return graphX * Zoom + PanX; }
		float ToScreenY(float graphY) const { return graphY * Zoom + PanY; }
		float ToGraphX(float localX) const { return (localX - PanX) / Zoom; }
		float ToGraphY(float localY) const { return (localY - PanY) / Zoom; }
		// Zooms by factor around a canvas point (such as the pointer); Pan moves the view by canvas units.
		void ZoomAt(float factor, float canvasX, float canvasY);
		void Pan(float dx, float dy);
		// Fits every node into the view (after the first layout if there is none yet), zooming in no further than 1.
		void FrameAll(float margin = 40);
		// What is under a canvas-local point: a node (front first) or an edge; -1 when none.
		int NodeAt(float localX, float localY) const;
		int EdgeAt(float localX, float localY) const;
		// The point (canvas units) is over the canvas.
		bool Contains(const Document& document, float x, float y) const;
		// Where a node's center, an edge's middle and a node's connect handle are drawn, in canvas units.
		bool NodePosition(const Document& document, int node, float& x, float& y) const;
		bool EdgePosition(const Document& document, int edge, float& x, float& y) const;
		bool HandlePosition(const Document& document, int node, float& x, float& y) const;
		// The canvas under the nodes, which takes the pointer; the zoom buttons sit over it.
		Funke::UI::Key CanvasKey() const { return m_First + 1; }
		Funke::UI::Key NodeKey(int node) const { return m_First + 65536 + Funke::UI::Key(node) * 16; }
		Funke::UI::Key EdgeKey(int edge) const { return m_First + 4096 + Funke::UI::Key(edge) * 4; }
		Funke::UI::Key ZoomOutKey() const { return m_First + 17; }
		Funke::UI::Key ZoomResetKey() const { return m_First + 18; }
		Funke::UI::Key ZoomInKey() const { return m_First + 19; }
		Funke::UI::Key FitKey() const { return m_First + 20; }

		void Build(WidgetTree& tree, Funke::UI::Key parent) override;
		bool HandleEvent(Document& document, const Event& e) override;
		void Update(Document& document, float dt) override;
		bool HandleKeys(Document& document, const Keys& keys) override;
		void Apply(const Palette& palette) override;

	private:
		enum class Mode : uint8_t { None, Move, Box, Wire };
		struct Curve { float X0, Y0, CX, CY, X1, Y1; };
		float WidthOf(const GraphNode& node) const { return node.Width > 0 ? node.Width : NodeWidth; }
		float HeightOf(const GraphNode& node) const { return node.Height > 0 ? node.Height : NodeHeight; }
		// An edge's curve in canvas-local units (end at the target's border); false when its nodes overlap.
		bool EdgeCurve(int edge, Curve& curve) const;
		bool HandleShown(int node) const;
		void Choose(int node, bool add);
		void FinishWire(int target);
		std::vector<int> m_SelectedNodes, m_BoxBase;
		std::vector<float> m_Origins;
		int m_SelectedEdge = -1, m_Wire = -1, m_Hover = -1, m_Pressed = -1;
		Mode m_Mode = Mode::None;
		bool m_Started = false, m_Ctrl = false, m_WireByClick = false, m_PendingFrame = false;
		float m_DownX = 0, m_DownY = 0, m_PointerX = 0, m_PointerY = 0, m_PendingMargin = 40;
		float m_X = 0, m_Y = 0, m_Width = 0, m_Height = 0;
		double m_Clock = 0, m_LastDown = -1;
		int m_LastDownNode = -1;
	};
}
