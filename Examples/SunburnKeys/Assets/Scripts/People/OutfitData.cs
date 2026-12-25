using Funke;

/// <summary>What a person wears: four parts from Assets/Models/People and their colours. A new look is a new asset of this kind.</summary>
[CreateDataAsset("Sunburn Keys/Outfit")]
public class OutfitData : DataAsset
{
    public Color Skin = new(0.85f, 0.6f, 0.42f);
    [ToolTip("The second colour of a part: prints, stripes, ties, and the hair under a hat.")] public Color Second = new(0.95f, 0.93f, 0.88f);
    [Header("Head, with hair or hat")] public Mesh? Head;
    public Color HeadColor = new(0.29f, 0.18f, 0.16f);
    [Header("Top")] public Mesh? Top;
    public Color TopColor = new(0.91f, 0.33f, 0.25f);
    [Header("Legs")] public Mesh? Legs;
    public Color LegsColor = new(0.28f, 0.41f, 0.64f);
    [Header("Feet")] public Mesh? Feet;
    public Color FeetColor = new(0.91f, 0.89f, 0.81f);
}
