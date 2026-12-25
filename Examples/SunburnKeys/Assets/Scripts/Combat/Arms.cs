using System;
using System.Collections.Generic;
using Funke;

/// <summary>What a person holds and how they use it. The player and the people of the town use the same: Take puts something into the hand, Attack uses it.</summary>
public class Arms : EntityScript
{
    public Walker? Walker;
    public PersonLook? Look;
    public PersonHealth? Health;
    [ToolTip("The part on the skeleton that shows the weapon.")] public SkinnedMeshRenderer? Hand;

    public sealed class Owned { public WeaponData Data = null!; public int Loaded, Spare; }
    /// <summary>Everything in the pockets, without the fists.</summary>
    public readonly List<Owned> All = new();
    public WeaponData? Now { get; private set; }
    public Owned? Held => All.Find(o => o.Data == Now);
    public bool Endless { get; set; }
    /// <summary>How hard they hit with their hands, 1 is what the weapon says.</summary>
    public float Strength { get; set; } = 1f;
    /// <summary>In deep water nobody can use their hands for anything else.</summary>
    public bool Wet { get; set; }
    /// <summary>The weapon is up: they walk and look at what they aim at.</summary>
    public bool Raised { get; private set; }
    public float Reloading { get; private set; }
    public bool Ready => m_Wait <= 0f && Reloading <= 0f && m_Lands <= 0f;
    public event Action? Changed;
    private float m_Wait, m_Lands;
    private int m_Turn;

    public void Give(WeaponData w, int rounds)
    {
        Owned? o = All.Find(x => x.Data == w); if (o == null) { o = new Owned { Data = w, Loaded = Math.Min(rounds, w.Magazine) }; rounds -= o.Loaded; All.Add(o); }
        o.Spare = Math.Min(w.Most, o.Spare + Math.Max(rounds, 0)); Changed?.Invoke();
    }
    public void Empty() { All.Clear(); Take(null); }
    /// <summary>Puts a weapon into the hand, or nothing for fists.</summary>
    public void Take(WeaponData? w)
    {
        Now = w; Reloading = m_Lands = 0f; m_Wait = 0.15f; if (Hand != null) { if (w?.Held is { } model) Hand.Model = model; Hand.Entity.IsEnabled = w?.Held != null; }
        Raise(Raised); Changed?.Invoke();
    }
    public void Raise(bool up) { up &= !Wet; Raised = up; Look?.Hold(up && (Now ?? Armoury.Fists) is { } w ? w.Hold : ""); }

    /// <summary>One shot or blow towards a point. False when it is too soon or the magazine is empty.</summary>
    public bool Attack(Vector3 at, float unsteady = 0f)
    {
        if (!Ready || Wet || (Now ?? Armoury.Fists) is not { } w || Walker == null) return false;
        if (w.Kind == WeaponKind.Gun && !Spend(w)) return false;
        string[] clips = w.Attack.Split(' '); string clip = clips[m_Turn++ % clips.Length]; Look?.Strike(clip); m_Wait = w.Every;
        if (w.Kind != WeaponKind.Gun) { m_Lands = MathF.Max(0.02f, (Look?.Seconds(clip) ?? 0.3f) * w.LandsAt); Sfx.Play("Swing", 0.45f, Walker.Transform3D!.Position); return true; }
        Vector3 from = Walker.Transform3D!.Position + new Vector3(0f, 1.3f, 0f), way = (at - from).Normalized();
        Shots.Fire(from, way, 0.45f + w.Barrel, w, Health, null, unsteady); Changed?.Invoke(); return true;
    }
    /// <summary>The same out of a car.</summary>
    public bool AttackFrom(CarBody car, Vector3 at)
    {
        if (!Ready || Now is not { FromCar: true } w || !Spend(w)) return false;
        Vector3 from = car.Position + new Vector3(0f, 1.15f, 0f), way = (at - from).Normalized(); m_Wait = w.Every; Shots.Fire(from, way, 1.5f, w, Health, car, 1.5f); Changed?.Invoke(); return true;
    }
    private bool Spend(WeaponData w)
    {
        if (Held is not { } o) return false;
        if (o.Loaded <= 0) { if (!Reload()) { m_Wait = 0.35f; Sfx.Play("Empty", 0.6f, Walker!.Transform3D!.Position); } return false; }
        o.Loaded--; return true;
    }
    public bool Reload()
    {
        if (Held is not { } o || Reloading > 0f || o.Loaded >= o.Data.Magazine || o.Spare <= 0 && !Endless) return false;
        Reloading = o.Data.ReloadSeconds; Look?.Strike("Reload", o.Data.ReloadSeconds); Sfx.Play("Reload", 0.6f, Health?.Position ?? Vector3.Zero); return true;
    }

    public override void OnStart() { if (Hand != null && Now == null) Hand.Entity.IsEnabled = false; }
    public override void OnUpdate() => Pass(Time.DeltaTime);
    /// <summary>Time goes on. The player's car calls it, because the person in it is switched off.</summary>
    public void Pass(float dt)
    {
        m_Wait -= dt;
        if (Reloading > 0f && (Reloading -= dt) <= 0f && Held is { } o) { Reloading = 0f; int more = Math.Min(o.Data.Magazine - o.Loaded, Endless ? 999 : o.Spare); o.Loaded += more; if (!Endless) o.Spare -= more; Changed?.Invoke(); }
        if (m_Lands > 0f && (m_Lands -= dt) <= 0f && (Now ?? Armoury.Fists) is { } w && Health is { Dead: false } && Health.Fall is not { IsDown: true }) Melee.Land(this, w);
        if (Raised && Held is { Loaded: 0 } && Ready) Reload();
    }
}
