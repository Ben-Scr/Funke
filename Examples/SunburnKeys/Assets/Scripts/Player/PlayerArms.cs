using System;
using Funke;

/// <summary>Mouse, keys and gamepad for weapons: aim, shoot, reload and choose, on foot and out of a car.</summary>
public class PlayerArms : EntityScript
{
    public Player? Player;
    [ToolTip("How slow the game runs while the weapon wheel is open.")] public float WheelPace = 0.15f;
    [ToolTip("Seconds that a weapon stays up after a shot.")] public float StaysUp = 1.1f;
    [ToolTip("Texels around the cursor in which a person is aimed at exactly.")] public float Help = 13f;
    [ToolTip("Crosshairs for one, two, three pixels to a texel and so on.")] public System.Collections.Generic.List<Texture> Crosshairs = new();

    /// <summary>Where the player aims, and whether they do. By stick, the interface draws the crosshair.</summary>
    public Vector3 Target { get; private set; }
    public bool Aims { get; private set; }
    public bool ByStick { get; private set; }
    public bool WheelOpen { get; private set; }
    /// <summary>What the wheel points at, a place in the Armoury.</summary>
    public int Choice { get; private set; }
    /// <summary>Tests aim at a point of the world with this instead of the mouse, and hold the trigger.</summary>
    public (Vector3 At, bool Fire)? Script { get; set; }
    public static PlayerArms? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    private float m_Up;
    private bool m_Held;
    private Texture? m_Cursor;

    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (m_Cursor != null) Cursor.SetTexture(null, Vector2.Zero); if (Current == this) Current = null; }

    public override void OnUpdate()
    {
        if (Player is not { Arms: { } arms, Person: { } person, Health: { } health }) return;
        bool may = Player.HasControl && !health.Dead && (Player.OnFoot || Player.Car != null) && Player.Fall is not { IsDown: true }; arms.Endless = Mods.Endless; health.Safe = Mods.Safe;
        Wheel(arms, may); if (!may || WheelOpen) { Lower(arms, person); m_Held = false; Point(false); return; }
        Choose(arms); if (Player.Car != null) arms.Pass(Time.DeltaTime);
        if (Input.GetKeyDown(KeyCode.R) || Input.GetGamepadButtonDown(GamepadButton.X) && Player.Car == null || Pad.Pressed(PadKey.Reload)) arms.Reload();

        bool gun = arms.Now is { Kind: WeaponKind.Gun }, car = Player.Car != null, mine = !Pad.On && Screens.Current?.Holds(Input.MousePosition) != true; Vector2 stick = Pad.On ? Pad.Aim : Input.GetRightStick();
        bool fire = mine && Input.GetMouseButton(MouseButton.Left) || (car ? Input.GetGamepadButton(GamepadButton.RightBumper) : Input.GetGamepadTrigger(GamepadAxis.RightTrigger) > 0.35f) || Pad.Held(PadKey.Fire), aim = mine && Input.GetMouseButton(MouseButton.Right) || stick.Length() > 0.3f;
        if (stick.Length() > 0.3f || Pad.On) ByStick = true; else if (Input.GetMouseButton(MouseButton.Left) || Input.GetMouseButton(MouseButton.Right)) ByStick = false;
        Vector3 at = ByStick ? AlongStick(stick, person) : Aim.At(Input.MousePosition, Help, health, Player.Car);
        if (Script is { } s) { at = s.At; fire = s.Fire; aim = true; ByStick = true; }
        if (car && arms.Now is not { FromCar: true }) { Lower(arms, person); m_Held = fire; Point(false); return; }
        Target = at; m_Up = fire || aim ? StaysUp : m_Up - Time.DeltaTime; Aims = aim || m_Up > 0f; Point(gun);
        if (!car) { if (Aims) { Vector3 d = at - Player.Position; d.Y = 0f; if (d.Length() > 0.2f) person.Eyes = d.Normalized(); if (!arms.Raised) arms.Raise(true); } else Lower(arms, person); }
        // Automatic weapons and fists go on while the button is held, the others want a click for every shot. A thumb only has to stay.
        if (fire && (!m_Held || !gun || Pad.On || arms.Now!.Automatic)) { bool did = Player.Car is { } from ? arms.AttackFrom(from, at) : arms.Attack(at); m_Held = did || m_Held || arms.Reloading > 0f; }
        if (!fire) m_Held = false;
    }
    private void Lower(Arms arms, Walker person) { Aims = false; m_Up = 0f; person.Eyes = null; if (arms.Raised) arms.Raise(false); }
    private Vector3 AlongStick(Vector2 stick, Walker person)
    {
        // A thumb that only presses gets help: whoever is nearest in front of the player.
        if (Pad.On && stick == Vector2.Zero) { Vector3 way = Player!.Car?.Forward ?? person.Facing; return Aim.Nearest(Player.Position, way, Player.Car != null ? -1f : 0.2f, Player.Health) ?? Aim.Along(Player.Position, way, 14f, Player.Health, Player.Car); }
        Vector3 d = stick.Length() > 0.3f && PixelCamera.Current is { } view ? view.OnGround(new Vector2(stick.X, -stick.Y)).Normalized() : (Target - Player!.Position) is var t && t.Length() > 1f ? new Vector3(t.X, 0f, t.Z).Normalized() : person.Facing;
        return Aim.Along(Player!.Position, d, 14f, Player.Health, Player.Car);
    }

    private void Choose(Arms arms)
    {
        if (Armoury.Current is not { } all) return;
        for (int i = 0; i < Math.Min(all.Weapons.Count, 9); i++) if (Input.GetKeyDown((KeyCode)((int)KeyCode.D1 + i))) Take(arms, i);
        float roll = Input.GetScrollWheelDelta(); if (MathF.Abs(roll) < 0.1f) return;
        int now = Math.Max(0, arms.Now == null ? 0 : all.Weapons.IndexOf(arms.Now)); for (int k = 0; k < all.Weapons.Count; k++) { now = (now + (roll > 0f ? -1 : 1) + all.Weapons.Count) % all.Weapons.Count; if (now == 0 || arms.All.Exists(o => o.Data == all.Weapons[now])) break; }
        Take(arms, now);
    }
    /// <summary>A weapon by its number in the Armoury, when the player has it. 0 are the fists.</summary>
    public static bool Take(Arms arms, int index)
    {
        if (Armoury.Current is not { } all || index < 0 || index >= all.Weapons.Count) return false; WeaponData w = all.Weapons[index]; bool fists = index == 0;
        if (!fists && !arms.All.Exists(o => o.Data == w)) return false; if ((fists ? null : w) != arms.Now) { arms.Take(fists ? null : w); Sfx.Play("UiMove", 0.5f); } return true;
    }
    private void Wheel(Arms arms, bool may)
    {
        bool open = may && (Input.GetKey(KeyCode.Tab) || Input.GetGamepadButton(GamepadButton.LeftBumper) || Pad.Wheel); if (Armoury.Current is not { } all) return;
        if (open && !WheelOpen) { Choice = arms.Now == null ? 0 : all.Weapons.IndexOf(arms.Now); Sfx.Play("UiMove", 0.5f); }
        if (open)
        {
            Vector2 d = Input.GetRightStick() * 200f; if (d.Length() < 60f) { Vector2 middle = new Vector2(Application.ScreenWidth, Application.ScreenHeight) * 0.5f; d = Pad.On ? (Pad.WheelAt ?? middle) - middle : Input.MousePosition - middle; }
            if (d.Length() > 40f && !Application.IsAutomatedRun) { int n = all.Weapons.Count, i = (int)MathF.Round((MathF.Atan2(d.X, -d.Y) / MathF.Tau + 1f) * n) % n; if (i != Choice) { Choice = i; Sfx.Play("UiMove", 0.3f); } }
        }
        else if (WheelOpen) Take(arms, Choice);
        if (open != WheelOpen) { WheelOpen = open; GameTime.Slow(open ? WheelPace : 1f); }
    }
    /// <summary>The mouse becomes a crosshair while a gun is ready.</summary>
    private void Point(bool cross)
    {
        Texture? want = cross && !Pad.On && Crosshairs.Count > 0 && Player is { HasControl: true } && Screens.Current?.Holds(Input.MousePosition) != true ? Crosshairs[Math.Clamp((PixelCamera.Current?.PixelSize ?? 2) - 1, 0, Crosshairs.Count - 1)] : null;
        if (want == m_Cursor) return; m_Cursor = want; Cursor.SetTexture(want, want == null ? Vector2.Zero : new Vector2(want.Width, want.Height) * 0.5f);
    }
}
