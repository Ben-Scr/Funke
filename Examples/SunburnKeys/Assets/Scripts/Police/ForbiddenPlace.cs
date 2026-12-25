using System;
using Funke;

/// <summary>A place where nobody may be, such as behind the front desk or on the army base. A moment to turn around, then the alarm goes off. Move, turn and copy it freely.</summary>
public class ForbiddenPlace : EntityScript
{
    [ToolTip("Width and depth in metres.")] public Vector2 Size = new(10f, 10f);
    [ToolTip("At least so many stars.")] public int Stars = 1;
    [ToolTip("Seconds until the alarm.")] public float After = 1.6f;
    [ToolTip("Only cars are watched here: people may walk through.")] public bool OnlyCars;
    [ToolTip("What the radio calls it.")] public string Name = "THE STATION";
    private float m_Inside;

    public override void OnUpdate()
    {
        if (Transform3D is not { } t || Player.Current is not { Health.Dead: false, HasControl: true } p || Wanted.Current is not { } w) return;
        Vector3 d = p.Position - t.WorldPosition, f = t.WorldRotation * new Vector3(0f, 0f, -1f); bool inside = MathF.Abs(d.X * -f.Z + d.Z * f.X) < Size.X * 0.5f && MathF.Abs(d.X * f.X + d.Z * f.Z) < Size.Y * 0.5f && MathF.Abs(d.Y) < 4f && (!OnlyCars || p.Car is { Data.Official: true });
        if (!inside || Mods.NoPolice) { m_Inside = 0f; return; } if (m_Inside == 0f && w.Stars < Stars) Screens.Current?.Say(OnlyCars ? "THAT CAR IS NOT YOURS" : "NOBODY MAY BE HERE", 2f);
        if ((m_Inside += Time.DeltaTime) < After || w.Stars >= Stars) return; m_Inside = 0.01f; Crimes.Diary.Add($"alarm at {Name}"); Sfx.Play("Alarm", 0.7f, t.WorldPosition); w.Set(Stars); Radio.Alarm(Name);
    }
}
