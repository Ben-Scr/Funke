using System;
using System.Collections.Generic;
using System.Text;
using Funke.Interop;

namespace Funke;

/// <summary>Files the user dropped onto the game window.</summary>
public sealed class DroppedFiles
{
    internal DroppedFiles(IReadOnlyList<string> paths, Vector2 position, bool onGameSurface, bool takenByUI)
    {
        Paths = paths;
        Position = position;
        OnGameSurface = onGameSurface;
        TakenByUI = takenByUI;
    }

    /// <summary>Full paths of the files and folders. Web: copies in the virtual file system (/tmp/filedrop/...).</summary>
    public IReadOnlyList<string> Paths { get; }
    /// <summary>Where they were dropped, in the space of <see cref="Input.MousePosition"/>.</summary>
    public Vector2 Position { get; }
    /// <summary>False when the drop landed outside the game surface (in the editor: outside the Game View).</summary>
    public bool OnGameSurface { get; }
    /// <summary>A Funke.UI widget that accepts files already took them.</summary>
    public bool TakenByUI { get; }
}

/// <summary>
/// Files dragged from the operating system onto the game window: Explorer and Finder on desktop, the page on Web
/// (the files are copied into the virtual file system first). Phones have no such drag. Funke.UI widgets with the
/// AcceptFiles option receive drops under them as events; this class sees every drop, for games without widgets.
/// </summary>
public static class FileDrop
{
    private static ulong s_Raised, s_Seen;

    /// <summary>
    /// Raised on the main thread one frame after the drop, so <see cref="DroppedFiles.TakenByUI"/> is known.
    /// </summary>
    public static event Action<DroppedFiles>? Dropped;

    /// <summary>True while files are dragged over the window. Platforms that report no drag position (Linux X11
    /// without XDND, some Windows setups) deliver drops without hovering first.</summary>
    public static unsafe bool IsHovering
    {
        get
        {
            var fn = NativeCallbacks.Bindings.FileDrop_GetHover;
            float x, y;
            return fn != null && fn(&x, &y) != 0;
        }
    }

    /// <summary>The pointer while files are dragged over the game surface, in the space of
    /// <see cref="Input.MousePosition"/>; (-1, -1) otherwise.</summary>
    public static unsafe Vector2 HoverPosition
    {
        get
        {
            var fn = NativeCallbacks.Bindings.FileDrop_GetHover;
            float x = -1, y = -1;
            if (fn == null || fn(&x, &y) == 0) return new Vector2(-1, -1);
            return new Vector2(x, y);
        }
    }

    /// <summary>The newest drop, or null before the first.</summary>
    public static DroppedFiles? Latest
    {
        get
        {
            ulong serial = LatestSerial();
            return serial == 0 ? null : Read(serial);
        }
    }

    internal static void Pump()
    {
        ulong latest = LatestSerial();
        // Drops seen at the previous pump are raised now, after the UI had a frame to take them.
        if (Dropped != null)
        {
            for (ulong serial = Math.Max(s_Raised, s_Seen > 16 ? s_Seen - 16 : 0) + 1; serial <= s_Seen; ++serial)
            {
                DroppedFiles? drop = Read(serial);
                if (drop == null) continue;
                try { Dropped.Invoke(drop); }
                catch (Exception error) { Log.Error($"[FileDrop] Dropped handler failed: {error}"); }
            }
        }
        s_Raised = Math.Max(s_Raised, s_Seen);
        s_Seen = latest;
    }

    private static unsafe ulong LatestSerial()
    {
        var fn = NativeCallbacks.Bindings.FileDrop_GetLatestSerial;
        return fn == null ? 0 : fn();
    }

    private static unsafe DroppedFiles? Read(ulong serial)
    {
        var fn = NativeCallbacks.Bindings.FileDrop_Get;
        if (fn == null) return null;
        float x, y;
        int flags;
        int required = fn(serial, &x, &y, &flags, null, 0);
        if (required < 0) return null;
        byte[] buffer = new byte[required + 1];
        fixed (byte* p = buffer) required = fn(serial, &x, &y, &flags, p, buffer.Length);
        if (required < 0) return null;
        string text = Encoding.UTF8.GetString(buffer, 0, Math.Clamp(required, 0, buffer.Length - 1));
        return new DroppedFiles(text.Split('\n', StringSplitOptions.RemoveEmptyEntries), new Vector2(x, y),
            (flags & 1) != 0, (flags & 2) != 0);
    }
}
