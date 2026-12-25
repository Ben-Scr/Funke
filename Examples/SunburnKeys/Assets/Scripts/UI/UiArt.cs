using System.Collections.Generic;
using Funke;

/// <summary>What all screens share, one asset.</summary>
[CreateDataAsset("Sunburn Keys/Interface Art")]
public class UiArt : DataAsset
{
    [ToolTip("Id of the font asset.")] public ulong Font;
    [ToolTip("The small arrow of the dialogue box.")] public Texture? Next;
    public Texture? Heart, Aim;
    [ToolTip("Arrows to a goal: east, north-east, north and so on.")] public List<Texture> Arrows = new();
}

/// <summary>Colours of the interface as 0xRRGGBBAA: night blue panels, cream text, sunset orange as the one way on, teal for what is good.</summary>
public static class Look
{
    public const uint Ink = 0x1b1833ff, Night = 0x100e20ff, Panel = 0x26224af2, Line = 0x5a5390ff, Button = 0x37316bff, Off = 0x2b2756ff;
    public const uint Paper = 0xfbf3dcff, Soft = 0xc3bcd6ff, Orange = 0xf59a3aff, Teal = 0x4fc0b4ff, Red = 0xe0504aff;
    public static uint Fade(uint color, float alpha) => color & 0xffffff00 | (uint)((color & 255u) * Mathf.Clamp01(alpha) + 0.5f);
    public static uint On(uint color) => color is Orange or Teal or Paper ? Ink : Paper;
}
