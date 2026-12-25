using System;
using Funke;

/// <summary>A figure on a turntable, far above the town, that shows clothes before they are bought. The interface shows its picture.</summary>
public class ChangingRoom : EntityScript
{
    [ToolTip("The figure, its camera and nothing else. Off while no shop is open.")] public Entity? Stage;
    public Entity? Doll;
    public Outfit? Clothes;
    public Camera3D? View;
    [ToolTip("The picture in texels.")] public int Wide = 120, High = 190;
    [ToolTip("Degrees a second.")] public float Turns = 34f;
    public static ChangingRoom? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    private CameraTexture? m_Picture; private float m_Angle;
    public Texture? Picture => m_Picture?.Texture;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { m_Picture?.Dispose(); if (Current == this) Current = null; }
    public void Open(Clothes look) { if (Stage == null) return; Stage.IsEnabled = true; m_Picture ??= View?.RenderToTexture(Wide, High); m_Angle = 25f; Clothes?.Wear(look); }
    public void Close() { if (Stage != null) Stage.IsEnabled = false; }
    public override void OnUpdate() { if (Stage is not { IsEnabled: true } || Doll?.Transform3D is not { } t) return; m_Angle += Turns * MathF.Min(Time.UnscaledDeltaTime, 0.05f); t.LocalRotation = Quaternion.Euler(0f, m_Angle, 0f); }
}
