using System;
using System.Collections.Generic;
using Funke;

public enum Sky { Clear, Cloudy, Rain, Storm, Fog }

/// <summary>The weather over the town: light, clouds, rain, fog and thunder. It changes every few minutes by the clock, so everybody in a room has the same; the mod menu can hold one.
/// PixelLook.wgsl draws what is in the air, Swatch.wgsl the wet ground.</summary>
public class Weather : EntityScript
{
    public PixelCamera? View;
    public DirectionalLight? Sun;
    [ToolTip("A loop, silent at first.")] public AudioSource? Rain;
    [ToolTip("Minutes until it may change.")] public float Minutes = 3f;
    [ToolTip("Seconds from one weather to the next.")] public float Change = 7f;

    /// <summary>What is in the air, from 0 to 1, and the light: how strong the sun is, its colour and that of the shadows. Lamps: from 0.35 the street lights are on.</summary>
    private readonly record struct Look(float Rain, float Fog, float Clouds, float Wet, float Lamps, float Sun, Vector3 Color, Vector3 Shade)
    {
        public static Look Between(in Look a, in Look b, float t) => new(Mathf.Lerp(a.Rain, b.Rain, t), Mathf.Lerp(a.Fog, b.Fog, t), Mathf.Lerp(a.Clouds, b.Clouds, t), Mathf.Lerp(a.Wet, b.Wet, t), Mathf.Lerp(a.Lamps, b.Lamps, t), Mathf.Lerp(a.Sun, b.Sun, t), Vector3.Lerp(a.Color, b.Color, t), Vector3.Lerp(a.Shade, b.Shade, t));
    }
    private static readonly Look[] s_Looks =
    {
        new(0f, 0f, 0f, 0f, 0f, 1f, new(1f, 1f, 0.6118f), new(0.5843f, 0.5765f, 0.8941f)), new(0f, 0f, 1f, 0f, 0f, 0.74f, new(1f, 0.98f, 0.76f), new(0.62f, 0.63f, 0.86f)), new(0.6f, 0.08f, 0f, 0.85f, 0.4f, 0.3f, new(0.86f, 0.94f, 1f), new(0.62f, 0.68f, 0.86f)),
        new(1f, 0.12f, 0f, 1f, 0.55f, 0.16f, new(0.8f, 0.9f, 1f), new(0.44f, 0.5f, 0.72f)), new(0f, 0.85f, 0f, 0.2f, 0.4f, 0.34f, new(1f, 0.97f, 0.9f), new(0.78f, 0.78f, 0.9f)),
    };
    private static readonly int[] s_Often = { 40, 20, 18, 9, 13 };
    public static Weather? Current { get; private set; }
    /// <summary>What the mod menu holds. Null: the clock decides.</summary>
    public static Sky? Held { get; private set; }
    public static Sky Now { get; private set; }
    /// <summary>What is left of the grip of tyres, 1 when the road is dry.</summary>
    public static float Grip { get; private set; } = 1f;
    [ResetOnPlay] private static void Forget() { Current = null; Held = null; Now = Sky.Clear; Grip = 1f; }
    public static void Hold(Sky? sky) => Held = sky;

    private Look m_From = s_Looks[0], m_Now = s_Looks[0];
    private float m_Share = 1f, m_Dry = 1f, m_Wind, m_Flash, m_Next = 4f, m_Thunder = -1f;
    private bool m_Again;
    public override void OnAwake() => Current = this;
    public override void OnStart() { if (Rain != null) { Rain.Bus = Mix.Town; Rain.Play(); } Now = Wanted(); m_From = m_Now = s_Looks[(int)Now]; Tell(true); }
    public override void OnDestroy() { m_Now = s_Looks[0]; m_Flash = 0f; m_Dry = 1f; Tell(true); if (Current == this) Current = null; }

    private Sky Wanted()
    {
        if (Held is { } held) return held; if (Application.IsAutomatedRun) return Sky.Clear;
        // Scrambles the number of the time slot; the same all over the world.
        uint x = (uint)(DateTimeOffset.UtcNow.ToUnixTimeSeconds() / (long)MathF.Max(30f, Minutes * 60f)); x ^= x >> 16; x *= 0x45d9f3bu; x ^= x >> 16; x *= 0x45d9f3bu; x ^= x >> 16;
        int at = (int)(x % 100u); for (int i = 0; i < s_Often.Length; i++) if ((at -= s_Often[i]) < 0) return (Sky)i; return Sky.Clear;
    }
    public override void OnUpdate()
    {
        float dt = Time.DeltaTime; if (dt <= 0f) return;
        if (Wanted() is var to && to != Now) { Now = to; m_From = m_Now; m_Share = 0f; m_Next = Dice.Roll() * 4f + 3f; }
        if (m_Share < 1f) { m_Share = MathF.Min(1f, m_Share + dt / MathF.Max(0.1f, Held != null ? Change * 0.35f : Change)); m_Now = Look.Between(m_From, s_Looks[(int)Now], m_Share * m_Share * (3f - 2f * m_Share)); }
        // Under a roof it is dry, but one still hears it.
        m_Dry = Mathf.MoveTowards(m_Dry, Room.Current != null ? 0f : 1f, dt * 4f); m_Wind += dt * 34f; Grip = 1f - 0.24f * m_Now.Wet; Storm(dt); Tell(false);
        if (Rain != null) Rain.Volume = MathF.Min(1f, m_Now.Rain * 1.1f) * 0.42f * (0.45f + 0.55f * m_Dry) * GameSettings.Sound;
    }
    /// <summary>Lightning lights up everything twice, softly, and the thunder comes a moment later.</summary>
    private void Storm(float dt)
    {
        m_Flash = Mathf.MoveTowards(m_Flash, 0f, dt * 3.2f); if (m_Again && m_Flash < 0.35f) { m_Again = false; m_Flash = 0.75f; }
        if (m_Thunder > 0f && (m_Thunder -= dt) <= 0f) Sfx.Play("Thunder", 0.5f + Dice.Roll() * 0.4f);
        if (Now != Sky.Storm || m_Share < 0.7f || (m_Next -= dt) > 0f) return; m_Next = 7f + Dice.Roll() * 14f; m_Flash = 1f; m_Again = true; m_Thunder = 0.35f + Dice.Roll() * 1.8f;
    }
    private float m_Wet = -1f, m_Lamps = -1f, m_Sun = -1f;
    private void Tell(bool all)
    {
        if (View == null) return; View.Look?.SetVector("air", new Vector4(m_Now.Rain * m_Dry, m_Now.Fog * (0.25f + 0.75f * m_Dry), m_Now.Clouds * m_Dry, m_Flash * m_Dry)); View.Wind = m_Wind;
        if (all || m_Wet != m_Now.Wet || m_Lamps != m_Now.Lamps) { m_Wet = m_Now.Wet; m_Lamps = m_Now.Lamps; foreach (Material m in View.Surfaces) { m.SetFloat("wet", m_Wet); m.SetFloat("night", m_Lamps); } }
        float bright = m_Now.Sun + m_Now.Shade.X; if (Sun == null || !all && bright == m_Sun) return; m_Sun = bright; Sun.Intensity = m_Now.Sun; Sun.Color = Of(m_Now.Color); Sun.Ambient = Of(m_Now.Shade);
    }
    private static Color Of(Vector3 v) => new(v.X, v.Y, v.Z, 1f);
}
