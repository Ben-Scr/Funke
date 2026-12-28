---
title: Day and night cycle
group: World
order: 100
summary: Turns and colors the sun over a day, with darker nights and a changing sky.
---
The script drives a `DirectionalLight` from sunrise to sunset and back. Use it in any outdoor 3D scene.

## Set it up

1. Create a Directional Light (3D Entity). It should be the only one, or the first one, in the scene.
2. Add the script below to it.
3. Set the Camera 3D background to Skybox if you want the sky colors to change too.

```csharp DayNightCycle.cs
using Funke;

public class DayNightCycle : EntityScript
{
    public float DayLength = 120f;              // seconds for a full day
    public float TimeOfDay = 0.3f;              // 0 midnight, 0.25 sunrise, 0.5 noon, 0.75 sunset
    public float Heading = 30f;                 // turns the sun's path around the vertical axis
    public float NoonIntensity = 1.2f;
    public Color NoonColor = new Color(1f, 0.96f, 0.9f);
    public Color HorizonColor = new Color(1f, 0.5f, 0.2f);
    public Color DayAmbient = new Color(0.35f, 0.4f, 0.5f);
    public Color NightAmbient = new Color(0.04f, 0.06f, 0.12f);
    public Color DaySky = new Color(0.3f, 0.55f, 0.9f);
    public Color NightSky = new Color(0.01f, 0.02f, 0.06f);

    private DirectionalLight? m_Sun;

    public override void OnStart()
    {
        m_Sun = GetComponent<DirectionalLight>();
        if (m_Sun == null) Log.Warn("DayNightCycle belongs on a Directional Light.");
        Apply();
    }

    public override void OnUpdate()
    {
        if (DayLength > 0f) TimeOfDay = Mathf.Repeat(TimeOfDay + Time.DeltaTime / DayLength, 1f);
        Apply();
    }

    private void Apply()
    {
        if (m_Sun == null || Transform3D == null) return;

        float cycle = (TimeOfDay - 0.25f) * Mathf.TwoPI;
        float height = Mathf.Sin(cycle);        // 1 at noon, -1 at midnight
        float daylight = Mathf.Clamp01((height + 0.1f) / 0.35f);

        // The light shines along its forward axis. A negative X rotation points it down.
        Transform3D.Rotation = new Vector3(-Mathf.ToDegrees(cycle), Heading, 0f);

        m_Sun.Intensity = NoonIntensity * Mathf.Clamp01(height * 4f);
        m_Sun.Color = Color.Lerp(HorizonColor, NoonColor, Mathf.Clamp01(height * 2f));
        m_Sun.Ambient = Color.Lerp(NightAmbient, DayAmbient, daylight);
        m_Sun.CastShadows = height > 0.02f;

        if (Camera3D.Main is { } camera)
        {
            Color sky = Color.Lerp(NightSky, DaySky, daylight);
            camera.SkyTopColor = sky;
            camera.SkyHorizonColor = Color.Lerp(sky, HorizonColor, daylight * Mathf.Clamp01(1f - height * 3f));
        }
    }
}
```

## How it works

- `TimeOfDay` is a fraction of a day, so changing `DayLength` does not move the sun.
- `Mathf.Sin` takes radians, `Transform3D.Rotation` takes degrees.
- The light fades to zero as the sun reaches the horizon, so it never lights the world from below. The ambient color keeps the night visible.

## Make it yours

- Enable lamps when the height drops below zero.
- Turn on `Camera3D.FogEnabled` and set `FogColor` to the horizon color each frame.
