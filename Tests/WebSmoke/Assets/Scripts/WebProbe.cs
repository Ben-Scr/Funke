using Funke;

// Web smoke marker: C# runs in the browser, the scene and its text renderers loaded.
public class WebProbe : EntityScript
{
    private int m_Frames;

    public override void OnUpdate()
    {
        if (++m_Frames != 60) return;
        int texts = 0;
        foreach (string name in new[] { "ArabicDigits", "LatinWithArabic", "HebrewWithLatin" })
            if (Entity.FindByName(name)?.GetComponent<TextRenderer>() != null) texts++;
        Log.Info($"WEBSMOKE ready frames={m_Frames} texts={texts} scene={SceneManager.GetActiveScene()?.Name}");
    }
}