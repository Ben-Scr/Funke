using System;
using Funke;

/// <summary>A weapon that lies around. Whoever walks over it as the player takes it.</summary>
public class WeaponPickup : EntityScript
{
    public WeaponData? Weapon;
    public Entity? Visual, Marker;
    [ToolTip("Rounds in it. 0 takes the number of the weapon.")] public int Rounds;
    [ToolTip("It belongs here and is back after a while. Dropped ones are not.")] public bool Stays = true;
    public float BackAfter = 75f, GoneAfter = 60f, Reach = 1.15f;
    /// <summary>The player took one: what, and how many rounds.</summary>
    public static event Action<WeaponData, int>? Taken;
    [ResetOnPlay] private static void Forget() => Taken = null;
    private float m_Time, m_Away;

    public override void OnStart() { if (Visual?.GetComponent<MeshRenderer>() is { } r && Weapon?.Lying is { } model) r.CustomMesh = model; m_Time = (Transform3D?.WorldPosition.X ?? 0f) * 0.7f; }
    public override void OnUpdate()
    {
        if (Weapon == null || Visual?.Transform3D is not { } look || Transform3D == null) return;
        float dt = Time.DeltaTime; m_Time += dt; if (m_Away > 0f) { if ((m_Away -= dt) <= 0f) Show(true); return; }
        if (!Stays && (GoneAfter -= dt) <= 0f) { Entity.Destroy(); return; }
        // Turns in steps like a drawn picture and hovers by whole texels.
        look.LocalRotation = Quaternion.Euler(0f, MathF.Floor(m_Time * 7f) * 22.5f, 0f); look.LocalPosition = new Vector3(0f, 0.62f + MathF.Round(MathF.Sin(m_Time * 3f) * 1.5f) * 0.075f, 0f);
        if (Player.Current is not { OnFoot: true, HasControl: true, Arms: { } arms } p || Vector3.Distance(p.Position, Transform3D.WorldPosition) > Reach) return;
        bool first = arms.All.Find(o => o.Data == Weapon) is not { } own; int rounds = Rounds > 0 ? Rounds : Weapon.Found; if (!first && (Weapon.Kind != WeaponKind.Gun || arms.All.Find(o => o.Data == Weapon)!.Spare >= Weapon.Most)) return;
        arms.Give(Weapon, rounds); if (first && arms.Now == null) arms.Take(Weapon); Sfx.Play("PickUp", 0.6f); Taken?.Invoke(Weapon, rounds);
        if (Stays) { m_Away = BackAfter; Show(false); } else Entity.Destroy();
    }
    private void Show(bool on) { Visual!.IsEnabled = on; if (Marker != null) Marker.IsEnabled = on; }
}
