using System;
using Funke;

/// <summary>Banknotes on the ground. The player takes them by walking over them.</summary>
public class CashPickup : EntityScript
{
    public int Amount = 10;
    public Entity? Visual;
    [ToolTip("Seconds until they are gone, and metres in which they are taken.")] public float GoneAfter = 60f, Reach = 1.2f;
    private float m_Time;

    public override void OnUpdate()
    {
        if (Transform3D is not { } t) return; m_Time += Time.DeltaTime; if (m_Time > GoneAfter) { Entity.Destroy(); return; }
        // Blinks before it goes.
        if (Visual?.Transform3D is { } look) look.Scale = m_Time > GoneAfter - 5f && (int)(m_Time * 6f) % 2 == 0 ? Vector3.Zero : Vector3.One * 1.5f;
        if (m_Time < 0.35f || Player.Current is not { OnFoot: true, HasControl: true } p || CarEyes.Flat(p.Position, t.WorldPosition) > Reach) return;
        Wallet.Current?.Earn(Amount); Entity.Destroy();
    }
}
