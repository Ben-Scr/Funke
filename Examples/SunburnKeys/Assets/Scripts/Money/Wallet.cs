using System;
using Funke;

/// <summary>The cash of the player.</summary>
public class Wallet : EntityScript
{
    [ToolTip("What a new game begins with.")] public int Start = 80;
    [ToolTip("Share that is gone after being knocked out.")] [ClampValue(0f, 1f)] public float LostWhenOut = 0.1f;
    public int Cash { get; private set; }
    /// <summary>How much came or went.</summary>
    public event Action<int>? Changed;
    public static Wallet? Current { get; private set; }
    [ResetOnPlay] private static void Forget() => Current = null;

    public override void OnAwake() { Current = this; Cash = Start; }
    public override void OnDestroy() { if (Current == this) Current = null; }
    public void Earn(int amount) { if (amount <= 0) return; Cash += amount; Changed?.Invoke(amount); Sfx.Play("Cash", 0.6f); }
    /// <summary>False when it is not enough; then nothing is taken.</summary>
    public bool Pay(int amount) { if (amount > Cash) { Sfx.Play("UiNo", 0.7f); return false; } if (amount <= 0) return true; Cash -= amount; Changed?.Invoke(-amount); Sfx.Play("Till", 0.7f); return true; }
    public int Lose(float share) { int gone = (int)(Cash * share); if (gone > 0) { Cash -= gone; Changed?.Invoke(-gone); } return gone; }
    public void Set(int amount) { Cash = Math.Max(0, amount); Changed?.Invoke(0); }
}
