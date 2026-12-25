using System.Collections.Generic;
using Funke;

/// <summary>All weapons of the game, in the order of the keys 1 to 8. The first are the fists.</summary>
public class Armoury : EntityScript
{
    public List<WeaponData> Weapons = new();
    [ToolTip("What lies on the ground when somebody drops a weapon.")] public Entity? Pickup;
    public static Armoury? Current { get; private set; }
    public static WeaponData? Fists => Current is { Weapons.Count: > 0 } a ? a.Weapons[0] : null;
    [ResetOnPlay] private static void Forget() => Current = null;
    private float m_Next;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }
    // The engine drops a model that nobody has asked for in two seconds, and loading one again would be felt.
    public override void OnUpdate() { if ((m_Next -= Time.UnscaledDeltaTime) > 0f) return; m_Next = 0.8f; foreach (WeaponData w in Weapons) { _ = w.Held?.VertexCount; _ = w.Lying?.VertexCount; } }
    public void Drop(WeaponData w, Vector3 at, int rounds)
    {
        if (Pickup == null || w == Fists || Entity.Instantiate3D(Pickup, at).GetComponent<WeaponPickup>() is not { } p) return;
        p.Weapon = w; p.Rounds = rounds; p.Stays = false;
    }
}
