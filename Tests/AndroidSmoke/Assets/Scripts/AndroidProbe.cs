using System;
using System.IO;
using Funke;

// QAL-014 device probe: each marker is logged only after the game itself observed the behaviour.
// scripts/ci/android_smoke_lane.py drives the device and checks the markers and pixels.
public class AndroidProbe : EntityScript
{
    private const ulong k_GreenTexture = 7600000000000000101;
    private const ulong k_SilentAudio = 7600000000000000201;
    private const string k_SaveFile = "androidsmoke-save.txt";

    private int m_Frames;
    private int m_Run;
    private string m_SaveCheck = "";
    private bool m_Tapped;
    private bool m_Paused;
    private int m_ResumeFrame = -1;
    private bool m_Quitting;
    private AudioOneShot m_Sound;

    public override void OnStart()
    {
        // Save/load: the run counter (PlayerPrefs) and a file both come from the previous run.
        m_Run = PlayerPrefs.GetInt("androidsmoke.runs") + 1;
        string path = Path.Combine(Application.PersistentDataPath, k_SaveFile);
        string expected = $"run={m_Run - 1}";
        string found = File.Exists(path) ? File.ReadAllText(path) : "none";
        m_SaveCheck = m_Run == 1 ? (found == "none" ? "fresh" : "stale:" + found) : (found == expected ? "ok" : "mismatch:" + found);
        PlayerPrefs.SetInt("androidsmoke.runs", m_Run);
        PlayerPrefs.Save();
        File.WriteAllText(path, $"run={m_Run}");
    }

    public override void OnUpdate()
    {
        m_Frames++;
        if (m_Frames == 30)
        {
            Texture? texture = AssetManager.LoadByGUID<Texture>(k_GreenTexture);
            Audio? clip = Audio.FromAssetUUID(k_SilentAudio);
            m_Sound = clip?.StartOneShot(1.0f) ?? default;
            Log.Info($"ANDROIDSMOKE ready run={m_Run} save={m_SaveCheck} frames={m_Frames} " +
                     $"texture={(texture is { IsValid: true } ? $"{texture.Width}x{texture.Height}" : "missing")} " +
                     $"audio={(m_Sound.IsActive ? "playing" : "silent")} platform={Engine.Platform}");
        }

        if (!m_Tapped && Input.TouchCount > 0)
        {
            Touch touch = Input.GetTouch(0);
            m_Tapped = true;
            SpriteRenderer? marker = Entity.GetComponent<SpriteRenderer>();
            if (marker != null)
                marker.Color = new Vector4(0, 1, 1, 1);
            Log.Info($"ANDROIDSMOKE touch phase={touch.Phase} frames={m_Frames}");
        }

        if (m_ResumeFrame >= 0 && m_Frames == m_ResumeFrame + 30)
            Log.Info($"ANDROIDSMOKE resumed run={m_Run} updates=30");

        if (!m_Quitting && Input.GetKeyDown(KeyCode.Escape))
        {
            m_Quitting = true;
            Log.Info("ANDROIDSMOKE back pressed");
            Application.Quit();
        }
    }

    public override void OnApplicationPaused()
    {
        m_Paused = true;
        Log.Info($"ANDROIDSMOKE paused run={m_Run}");
    }

    public override void OnFocusChanged(bool focused)
    {
        if (focused && m_Paused && m_ResumeFrame < 0)
        {
            m_ResumeFrame = m_Frames;
            Log.Info($"ANDROIDSMOKE focus regained run={m_Run}");
        }
    }

    public override void OnApplicationQuit()
    {
        Log.Info($"ANDROIDSMOKE quit run={m_Run}");
    }
}
