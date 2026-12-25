using System.Collections.Generic;
using Funke;
using Random = Funke.Random;

/// <summary>Parts and colours that a kind of people picks from. One asset for beach guests, one for office workers and so on; every seed gives another look.</summary>
[CreateDataAsset("Sunburn Keys/Wardrobe")]
public class WardrobeData : DataAsset
{
    public List<Color> Skins = new(), Hairs = new(), Seconds = new();
    [Header("Heads")]
    [ToolTip("They take a colour of Hairs.")] public List<Mesh> Heads = new();
    [ToolTip("They take a colour of HatColors, and the hair below them one of Hairs.")] public List<Mesh> Hats = new();
    public List<Color> HatColors = new();
    [ClampValue(0f, 1f)] public float HatShare = 0.25f;
    [Header("Clothes")]
    public List<Mesh> Tops = new(), Legs = new(), Feet = new();
    public List<Color> TopColors = new(), LegsColors = new(), FeetColors = new();

    public Clothes Pick(uint seed)
    {
        Random r = new(seed * 2654435761u + 1u); bool hat = Hats.Count > 0 && r.NextFloat() < HatShare; Color hair = One(Hairs, r);
        return new Clothes
        {
            Skin = One(Skins, r), Second = hat ? hair : One(Seconds, r), Head = hat ? One(Hats, r) : One(Heads, r), HeadColor = hat ? One(HatColors, r) : hair,
            Top = One(Tops, r), TopColor = One(TopColors, r), Legs = One(Legs, r), LegsColor = One(LegsColors, r), Feet = One(Feet, r), FeetColor = One(FeetColors, r), TopSecond = One(Seconds, r),
        };
    }
    private static T One<T>(List<T> of, Random r) => of.Count == 0 ? default! : of[r.NextInt(0, of.Count)];
}

/// <summary>One finished look, from an outfit or a wardrobe.</summary>
public struct Clothes
{
    public Mesh? Head, Top, Legs, Feet;
    public Color Skin, Second, TopSecond, HeadColor, TopColor, LegsColor, FeetColor;
    public static Clothes From(OutfitData o) => new() { Skin = o.Skin, Second = o.Second, TopSecond = o.Second, Head = o.Head, HeadColor = o.HeadColor, Top = o.Top, TopColor = o.TopColor, Legs = o.Legs, LegsColor = o.LegsColor, Feet = o.Feet, FeetColor = o.FeetColor };
}
