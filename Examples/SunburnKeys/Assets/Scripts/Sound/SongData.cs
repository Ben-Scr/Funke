using Funke;

public enum SongPlace { OnFoot, InCar, Trouble }

/// <summary>A song and when it is played.</summary>
public class SongData : DataAsset
{
    public string Title = "";
    public Audio? Clip;
    [ToolTip("Songs of the same place take turns.")] public SongPlace Place;
    [ClampValue(0f, 1.5f)] public float Volume = 1f;
}
