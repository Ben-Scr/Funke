using Funke;

/// <summary>Sleeping in a bed of one's own saves the game and heals.</summary>
public class Bed : Usable
{
    public Bed() { Reach = 1.9f; }
    private HomeRow? Home => Homes.At(At, 14f);
    public override string Label => Home is not { } h ? "" : Homes.Has(h) ? Wanted.Current is { Stars: > 0 } ? "NO SLEEP WHILE THEY LOOK FOR YOU" : "SLEEP AND SAVE" : $"BUY THIS PLACE ${h.Price}";
    public override void Use()
    {
        if (Home is not { } h) return;
        if (Homes.Has(h)) { if (Wanted.Current is not { Stars: > 0 }) Rest.Current?.Sleep(h); } else if (Homes.Buy(h)) { Screens.Current?.Say($"{h.Name} IS YOURS"); SaveGame.Current?.Save(h); } else Screens.Current?.Say("NOT ENOUGH MONEY");
    }
}
