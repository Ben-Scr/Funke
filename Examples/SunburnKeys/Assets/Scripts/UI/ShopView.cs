using System;
using Funke;

/// <summary>Buying food, weapons or a doctor's help over the counter.</summary>
public sealed class ShopView : ScreenView
{
    private const float k_Wide = 660f;
    private readonly Player m_Player;
    private ShopData? m_Shop; private string m_Line = "";
    public ShopView(UiArt art, Player player) : base(art, 5) { m_Player = player; }
    public void Enter(ShopData shop) { m_Shop = shop; m_Line = shop.Hello; }
    public override void Show(bool on) { base.Show(on); if (on) Focus("row0"); }
    private void Say(string line) { m_Line = line; Redraw(); }

    protected override void Layout()
    {
        if (m_Shop is not { } shop) return; Cover(); bool guns = shop.Kind == ShopKind.Weapons; int rows = guns ? shop.Weapons.Count + (shop.VestPrice > 0 ? 1 : 0) : shop.Goods.Count; float high = guns ? 58f : 46f, tall = 112f + rows * high + (guns ? 0f : 44f) + 74f;
        ulong p = Plate(Root, "shop", new At(0f, 0f, k_Wide, Even(tall), 0.5f, 0.5f)); Head(p, shop.Title, m_Line, k_Wide); float y = 110f; int i = 0, cash = Wallet.Current?.Cash ?? 0; At Place() => new(28f, y, k_Wide - 60f, high - 8f);
        if (guns)
        {
            foreach (WeaponData w in shop.Weapons)
            {
                Arms.Owned? own = m_Player.Arms?.All.Find(o => o.Data == w); bool gun = w.Kind == WeaponKind.Gun; int price = own == null ? w.Price : w.RoundsPrice; bool full = own != null && (!gun || own.Spare >= w.Most);
                Row(p, "row" + i++, w.Title.ToUpperInvariant(), full ? own != null && !gun ? "YOURS" : "FULL" : MoneyView.Of(price), Place(), () => Buy(w, own != null, price, full), !full && cash >= price, Green, w.Icon, own == null ? gun ? $"WITH {w.Found} ROUNDS" : "" : gun ? $"{w.Magazine} MORE ROUNDS, {own.Loaded + own.Spare} LEFT" : ""); y += high;
            }
            if (shop.VestPrice > 0) { bool whole = m_Player.Health is { Vest: >= 100f }; Row(p, "row" + i, "ARMOUR VEST", whole ? "WORN" : MoneyView.Of(shop.VestPrice), Place(), () => Vest(shop.VestPrice), !whole && cash >= shop.VestPrice, below: "TAKES MOST OF A BULLET"); y += high; }
        }
        else
        {
            float share = m_Player.Health?.Share ?? 1f; Text(p, "shop/how", "HEALTH", 16f, Look.Soft, new At(28f, y + 4f, 120f, 16f)); Tile(p, "shop/empty", new At(140f, y + 4f, 300f, 14f), 0x5b2c46ff); if (share > 0f) Tile(p, "shop/bar", new At(140f, y + 4f, Even(300f * share), 14f), Look.Red); y += 40f;
            foreach (FoodRow f in shop.Goods) { Row(p, "row" + i++, f.Name, MoneyView.Of(f.Price), Place(), () => Eat(f), cash >= f.Price && share < 1f); y += high; }
        }
        Button(p, "back", "LEAVE", new At(28f, -26f, k_Wide - 60f, 40f, 0f, 1f), Leave, Look.Orange);
    }
    private void Buy(WeaponData w, bool owned, int price, bool full)
    {
        if (full) { Say(w.Kind == WeaponKind.Gun ? "YOU CAN'T CARRY MORE." : "YOU HAVE ONE ALREADY."); return; }
        if (Wallet.Current?.Pay(price) != true) { Say("COME BACK WITH MONEY."); return; }
        m_Player.Arms?.Give(w, owned ? w.Magazine : w.Found); if (!owned && m_Player.Arms is { } arms) arms.Take(w); Say(owned ? "THERE YOU GO." : "GOOD CHOICE. BE CAREFUL.");
    }
    private void Vest(int price) { if (m_Player.Health is not { } h || h.Vest >= 100f) { Say("YOU WEAR ONE ALREADY."); return; } if (Wallet.Current?.Pay(price) != true) { Say("COME BACK WITH MONEY."); return; } h.Vest = 100f; Say("FITS YOU WELL."); }
    private void Eat(FoodRow f)
    {
        if (m_Player.Health is not { } h || h.Share >= 1f) { Say(m_Shop!.Kind == ShopKind.Doctor ? "YOU ARE FINE. GO HOME." : "YOU ARE NOT HUNGRY."); return; }
        if (Wallet.Current?.Pay(f.Price) != true) { Say("THAT'S NOT ENOUGH, SORRY."); return; } h.Heal(f.Health); Say(m_Shop!.Kind == ShopKind.Doctor ? "GOOD AS NEW." : "ENJOY!");
    }
}
