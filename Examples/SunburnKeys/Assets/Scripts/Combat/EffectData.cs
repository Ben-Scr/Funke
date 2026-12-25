using System.Collections.Generic;
using Funke;

public enum PuffShape { Square, Cloud, Ball, Flame }

/// <summary>A kind of small flying thing: smoke, sparks, splinters, flames. One asset for each. Puffs draws them all.</summary>
[CreateDataAsset("Sunburn Keys/Effect")]
public class EffectData : DataAsset
{
    [ToolTip("Scripts ask for it by this name.")] public string Title = "Effect";
    public PuffShape Shape = PuffShape.Cloud;
    [ToolTip("One after the other during its life. The colours change in steps, like drawn pictures.")] public List<Color> Colors = new() { Color.White };
    [Header("One of them")]
    [ToolTip("Seconds.")] public float Life = 0.6f;
    [ToolTip("Metres, before SizeAt...")] public float Size = 0.5f;
    [ToolTip("How much life, size and speed differ.")] [ClampValue(0f, 1f)] public float Varies = 0.35f;
    [ToolTip("Share of the size at the beginning, in the middle and at the end.")] public float SizeAtStart = 0.5f, SizeAtMiddle = 1f, SizeAtEnd = 1.2f;
    [ToolTip("From this share of its life on it falls apart into single texels.")] [ClampValue(0f, 1f)] public float FadesFrom = 0.5f;
    [Header("How they fly")]
    [ToolTip("Metres per second.")] public float Speed = 2f;
    [ToolTip("Degrees to each side of the direction it is thrown in.")] public float Cone = 35f;
    [ToolTip("Metres around the point where they begin.")] public float Radius = 0.1f;
    [ToolTip("How quickly the air stops them.")] public float Drag = 1.4f;
    [ToolTip("Metres per second squared: below 0 it falls, above 0 it rises.")] public float Lift;
    [ToolTip("Jumps up from the ground a few times.")] public bool Bounces;
}
