using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>A key with modifiers, such as Ctrl+Shift+S. Ctrl also matches Cmd on macOS.</summary>
public readonly record struct KeyChord(KeyCode Key, bool Ctrl = false, bool Shift = false, bool Alt = false)
{
    /// <summary>Reads "Ctrl+S", "Ctrl+Shift+Z", "Alt+F4", "F5", "Delete", "Ctrl+1" or "Ctrl+=" (case is ignored; Cmd is Ctrl).</summary>
    public static bool TryParse(string text, out KeyChord chord)
    {
        chord = default;
        if (string.IsNullOrWhiteSpace(text)) return false;
        bool ctrl = false, shift = false, alt = false;
        KeyCode? key = null;
        // "Ctrl++" ends in the plus key itself.
        string spec = text.Trim();
        var parts = new List<string>(spec.EndsWith("++", StringComparison.Ordinal)
            ? [.. spec[..^2].Split('+', StringSplitOptions.RemoveEmptyEntries), "+"]
            : spec.Split('+', StringSplitOptions.RemoveEmptyEntries));
        foreach (string raw in parts)
        {
            string part = raw.Trim();
            switch (part.ToLowerInvariant())
            {
                case "ctrl" or "control" or "cmd" or "command" or "meta" or "super": ctrl = true; continue;
                case "shift": shift = true; continue;
                case "alt" or "option": alt = true; continue;
            }
            // Written by ToString in the language set now.
            if (part.Equals(UiStrings.Get("key.ctrl"), StringComparison.OrdinalIgnoreCase)) { ctrl = true; continue; }
            if (part.Equals(UiStrings.Get("key.shift"), StringComparison.OrdinalIgnoreCase)) { shift = true; continue; }
            if (part.Equals(UiStrings.Get("key.alt"), StringComparison.OrdinalIgnoreCase)) { alt = true; continue; }
            if (key is not null || KeyOf(part) is not { } k) return false;
            key = k;
        }
        if (key is null) return false;
        chord = new KeyChord(key.Value, ctrl, shift, alt);
        return true;
    }

    public static KeyChord Parse(string text) =>
        TryParse(text, out var chord) ? chord : throw new FormatException($"Not a key chord: '{text}'");

    private static KeyCode? KeyOf(string name)
    {
        if (name.Length == 1)
        {
            char c = char.ToUpperInvariant(name[0]);
            if (c is >= 'A' and <= 'Z') return (KeyCode)c;
            if (c is >= '0' and <= '9') return (KeyCode)c;
            return c switch
            {
                '=' => KeyCode.Equal, '-' => KeyCode.Minus, '+' => KeyCode.Equal, ',' => KeyCode.Comma, '.' => KeyCode.Period,
                '/' => KeyCode.Slash, ';' => KeyCode.Semicolon, '[' => KeyCode.LeftBracket, ']' => KeyCode.RightBracket, '\\' => KeyCode.Backslash,
                '`' => KeyCode.GraveAccent, '\'' => KeyCode.Apostrophe, _ => null
            };
        }
        string lower = name.ToLowerInvariant();
        switch (lower)
        {
            case "esc": return KeyCode.Escape;
            case "del": return KeyCode.Delete;
            case "ins": return KeyCode.Insert;
            case "return": return KeyCode.Enter;
            case "pgup": return KeyCode.PageUp;
            case "pgdn" or "pgdown": return KeyCode.PageDown;
            case "plus": return KeyCode.Equal;
        }
        // TryParse alone also takes numbers and lists of names.
        return char.IsLetter(name[0]) && !name.Contains(',') && Enum.TryParse<KeyCode>(name, true, out var key) ? key : null;
    }

    public override string ToString()
    {
        string key = Key switch
        {
            >= KeyCode.A and <= KeyCode.Z => ((char)Key).ToString(),
            >= (KeyCode)'0' and <= (KeyCode)'9' => ((char)Key).ToString(),
            KeyCode.Equal => "=", KeyCode.Minus => "-", KeyCode.Comma => ",", KeyCode.Period => ".", KeyCode.Slash => "/",
            KeyCode.Semicolon => ";", KeyCode.LeftBracket => "[", KeyCode.RightBracket => "]", KeyCode.Backslash => "\\",
            KeyCode.GraveAccent => "`", KeyCode.Apostrophe => "'",
            _ => Key.ToString()
        };
        return $"{(Ctrl ? UiStrings.Get("key.ctrl") + "+" : "")}{(Shift ? UiStrings.Get("key.shift") + "+" : "")}{(Alt ? UiStrings.Get("key.alt") + "+" : "")}{key}";
    }

    // Keys that a focused text field uses itself: shortcuts on them wait while a field is being edited.
    internal bool EditingKey => !Ctrl && !Alt
        ? Key is not (>= KeyCode.F1 and <= KeyCode.F12) && Key != KeyCode.Escape
        : Ctrl && !Alt && Key is KeyCode.A or KeyCode.C or KeyCode.V or KeyCode.X or KeyCode.Z or KeyCode.Y or KeyCode.B or KeyCode.I or KeyCode.U
            or KeyCode.Left or KeyCode.Right or KeyCode.Up or KeyCode.Down or KeyCode.Home or KeyCode.End or KeyCode.Backspace or KeyCode.Delete;
}

/// <summary>
/// Keyboard shortcuts for an app or game screen: chords such as "Ctrl+S" run actions. While a text field is being
/// edited, keys the field needs (plain typing, Ctrl+C/V/X/Z/A, arrows) stay with it; other chords such as Ctrl+S
/// still run. <see cref="MenuBar.BindShortcuts"/> registers a menu bar's items. Call Update every frame.
/// </summary>
public sealed class Shortcuts
{
    private readonly List<(KeyChord Chord, Action Action, string Name)> bindings = [];

    /// <summary>False ignores every shortcut, for example while a modal dialog is open.</summary>
    public bool Enabled { get; set; } = true;
    /// <summary>A shortcut ran: its chord and name.</summary>
    public event Action<KeyChord, string>? Ran;

    public IReadOnlyList<(KeyChord Chord, Action Action, string Name)> Bindings => bindings;

    public Shortcuts Add(string chord, Action action, string name = "") => Add(KeyChord.Parse(chord), action, name);

    /// <summary>Binds <paramref name="chord"/>; a later binding of the same chord replaces the earlier one.</summary>
    public Shortcuts Add(KeyChord chord, Action action, string name = "")
    {
        ArgumentNullException.ThrowIfNull(action);
        bindings.RemoveAll(b => b.Chord == chord);
        bindings.Add((chord, action, name ?? ""));
        return this;
    }

    public bool Remove(string chord) => KeyChord.TryParse(chord, out var c) && bindings.RemoveAll(b => b.Chord == c) > 0;
    public void Clear() => bindings.Clear();

    /// <summary>Runs the shortcut for <paramref name="chord"/>; <paramref name="editing"/> tells that a text field is
    /// being edited. True when one ran.</summary>
    public bool Handle(KeyChord chord, bool editing = false)
    {
        if (!Enabled || (editing && chord.EditingKey)) return false;
        foreach (var binding in bindings)
        {
            if (binding.Chord != chord) continue;
            binding.Action();
            Ran?.Invoke(chord, binding.Name);
            return true;
        }
        return false;
    }

    /// <summary>Reads the keyboard and runs the shortcuts pressed this frame.</summary>
    public void Update(WidgetCanvas canvas)
    {
        ArgumentNullException.ThrowIfNull(canvas);
        if (!Enabled || bindings.Count == 0) return;
        bool ctrl = global::Funke.Input.GetKey(KeyCode.LeftControl) || global::Funke.Input.GetKey(KeyCode.RightControl)
            || global::Funke.Input.GetKey(KeyCode.LeftSuper) || global::Funke.Input.GetKey(KeyCode.RightSuper);
        bool shift = global::Funke.Input.GetKey(KeyCode.LeftShift) || global::Funke.Input.GetKey(KeyCode.RightShift);
        bool alt = global::Funke.Input.GetKey(KeyCode.LeftAlt) || global::Funke.Input.GetKey(KeyCode.RightAlt);
        bool editing = canvas.FocusedField != 0;
        // Copy: an action may change the bindings.
        foreach (var binding in bindings.ToArray())
        {
            var c = binding.Chord;
            if (c.Ctrl != ctrl || c.Shift != shift || c.Alt != alt || !global::Funke.Input.GetKeyDown(c.Key)) continue;
            if (Handle(c, editing)) return;
        }
    }
}
