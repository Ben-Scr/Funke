using Funke;

/// <summary>Lays banknotes on the ground: what people had on them.</summary>
public class CashDrops : EntityScript
{
    public Entity? Notes;
    [ToolTip("What somebody carries, in dollars.")] public int Least = 6, Most = 64;
    [ToolTip("How far a dropped bundle lies from whoever dropped it, in metres.")] public float Spread = 0.8f;
    public static CashDrops? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;
    public override void OnAwake() => Current = this;
    public override void OnDestroy() { if (Current == this) Current = null; }

    /// <summary>Everybody has only one purse: a second time nothing falls.</summary>
    public void From(Citizen c, Vector3 towards)
    {
        if (c.Broke) return; c.Broke = true; Vector3 way = towards - c.Position; way.Y = 0f; Drop(c.Position + (way.Length() > 0.1f ? way.Normalized() : c.Facing) * Spread, Least + (int)(Dice.Roll() * (Most - Least)));
    }
    public void Drop(Vector3 at, int amount) { if (Notes == null) return; at.Y = Ground.Height(at) + 0.03f; if (Entity.Instantiate3D(Notes, at, new Vector3(0f, Dice.Roll() * 360f, 0f)).GetComponent<CashPickup>() is { } p) p.Amount = amount; }
}
