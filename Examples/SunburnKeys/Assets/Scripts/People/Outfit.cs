using Funke;

/// <summary>Dresses a person: a fixed outfit, a look from a wardrobe, or nothing by itself, when somebody else calls Wear. Wear changes clothes at any time.</summary>
public class Outfit : EntityScript
{
    [ToolTip("The four parts of the person.")] public SkinnedMeshRenderer? Head, Top, Legs, Feet;
    [ToolTip("What to wear. Without one, the wardrobe is used.")] public OutfitData? Data;
    public WardrobeData? Wardrobe;
    [ToolTip("Which look of the wardrobe. 0 takes one that belongs to the place where the person stands at the start, so it is the same one after coming back.")] public int Seed;

    public override void OnStart()
    {
        if (Data != null) Wear(Clothes.From(Data));
        else if (Wardrobe != null) Wear(Wardrobe.Pick(Seed != 0 ? (uint)Seed : Place()));
    }
    private uint Place() { Vector3 p = Transform3D?.Position ?? Vector3.Zero; return (uint)(int)(p.X * 8f) * 73856093u ^ (uint)(int)(p.Z * 8f) * 19349663u; }
    /// <summary>What they have on.</summary>
    public Clothes Now { get; private set; }
    public void Wear(Clothes c) { Now = c; Dress(Head, c.Head, c.HeadColor, c.Skin, c.Second); Dress(Top, c.Top, c.TopColor, c.Skin, c.TopSecond); Dress(Legs, c.Legs, c.LegsColor, c.Skin, c.Second); Dress(Feet, c.Feet, c.FeetColor, c.Skin, c.Second); }

    private static void Dress(SkinnedMeshRenderer? part, Mesh? model, Color color, Color skin, Color second)
    {
        if (part == null) return;
        if (model != null && part.Model != model) part.Model = model;
        part.Color = color; part.InstanceValues.SetVector("own", new Vector4(0f, Tint.Pack(skin), Tint.Pack(second), 0f));
    }
}

/// <summary>Colours in one number, for the values that a renderer hands to Swatch.wgsl.</summary>
public static class Tint
{
    public static float Pack(Color c) => (Byte(c.R) << 16) + (Byte(c.G) << 8) + Byte(c.B);
    private static int Byte(float v) => (int)(Mathf.Clamp01(v) * 255f + 0.5f);
}
