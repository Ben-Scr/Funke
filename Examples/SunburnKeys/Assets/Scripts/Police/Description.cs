using System;
using Funke;

/// <summary>What the police know about how the player looks: the car, or the shirt. Everything else about them is a guess.</summary>
public sealed class Description
{
    public string Kind = "";
    public Color Paint, Shirt;
    public bool KnowsCar, KnowsShirt;
    private static readonly (string Name, float R, float G, float B)[] s_Names =
    {
        ("RED", .80f, .26f, .22f), ("ORANGE", .93f, .55f, .22f), ("YELLOW", .94f, .76f, .30f), ("GREEN", .33f, .60f, .33f), ("MINT", .60f, .82f, .72f), ("TEAL", .18f, .60f, .58f), ("LIGHT BLUE", .60f, .78f, .88f), ("BLUE", .24f, .44f, .77f), ("DARK BLUE", .2f, .25f, .44f),
        ("PURPLE", .60f, .54f, .77f), ("PINK", .91f, .56f, .62f), ("WHITE", .95f, .93f, .88f), ("CREAM", .93f, .86f, .70f), ("GREY", .60f, .62f, .68f), ("DARK", .16f, .15f, .22f), ("BROWN", .58f, .40f, .26f), ("OLIVE", .42f, .48f, .30f), ("DARK RED", .60f, .20f, .25f),
    };
    /// <summary>The word for a colour.</summary>
    public static string Name(Color c) { string best = ""; float near = float.MaxValue; foreach (var (name, r, g, b) in s_Names) if ((c.R - r) * (c.R - r) + (c.G - g) * (c.G - g) + (c.B - b) * (c.B - b) is var d && d < near) { near = d; best = name; } return best; }
    private static bool Same(Color a, Color b) => MathF.Abs(a.R - b.R) + MathF.Abs(a.G - b.G) + MathF.Abs(a.B - b.B) < 0.3f || Name(a) == Name(b);
    private static Color PaintOf(CarBody car) => car.Entity.GetComponent<CarLook>() is { Body: { } r } ? r.Color : default;
    private static string KindOf(CarBody car) => car.Data?.Title ?? "CAR";
    private static Color? Top(Player p) => p.Person?.Entity.GetComponent<Outfit>() is { } o ? o.Now.TopColor : null;

    /// <summary>Somebody looks at the player now. In a car only the car is seen.</summary>
    public void Look(Player p)
    {
        if (p.Car is { } car) { KnowsCar = true; Kind = KindOf(car); Paint = PaintOf(car); return; }
        if (Top(p) is { } shirt) { KnowsShirt = true; Shirt = shirt; KnowsCar = false; }
    }
    public void Take(Description from) { (Kind, Paint, Shirt, KnowsCar, KnowsShirt) = (from.Kind, from.Paint, from.KnowsShirt ? from.Shirt : Shirt, from.KnowsCar, KnowsShirt || from.KnowsShirt); }
    public void Forget() => KnowsCar = KnowsShirt = false;
    /// <summary>Does the player look like that right now?</summary>
    public bool Fits(Player p) => p.Car is { } car ? KnowsCar && KindOf(car) == Kind && Same(PaintOf(car), Paint) : KnowsShirt && Top(p) is { } shirt && Same(shirt, Shirt);
    public string Words => KnowsCar ? $"{Name(Paint)} {Kind.ToUpperInvariant()}" : KnowsShirt ? $"{Name(Shirt)} SHIRT" : "UNKNOWN PERSON";
}
