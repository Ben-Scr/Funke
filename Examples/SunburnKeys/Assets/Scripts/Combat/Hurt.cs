using Funke;

public enum Blow { Fist, Club, Blade, Bullet, Blast, Car, Fire }

/// <summary>One hit: how much, of what kind, where, in which direction, and from whom.</summary>
public readonly record struct Hurt(float Amount, Blow How, Vector3 At, Vector3 Way, PersonHealth? By = null)
{
    /// <summary>The player did it, on foot or with a car.</summary>
    public bool ByPlayer => By != null && By == Player.Current?.Health;
}
