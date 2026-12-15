using System;
using Funke;
using Funke.UI;

public sealed class RunHud : EntityScript
{
    public Entity First = null!;
    public Entity Second = null!;
    public Entity Third = null!;
    public Entity Result = null!;
    public Entity Hint = null!;
    public Entity Missed = null!;
    public Texture Lit = null!;
    private RectTransform? pulse;
    private float elapsed;

    public void Ring(int index)
    {
        var icon = index == 0 ? First : index == 1 ? Second : Third;
        icon.GetComponent<Image>()!.Texture = Lit;
        pulse = icon.GetComponent<RectTransform>();
        elapsed = 0;
    }

    public void ShowMiss(bool visible)
    {
        if (Missed.IsEnabled != visible) Missed.IsEnabled = visible;
    }

    public void ShowFinish()
    {
        Result.IsEnabled = true;
        ShowMiss(false);
    }

    public override void OnUpdate()
    {
        if (Hint.IsEnabled && Input.GetAxis().LengthSquared() > 0) Hint.IsEnabled = false;
        if (pulse == null) return;
        elapsed = MathF.Min(1, elapsed + Time.DeltaTime / .18f);
        pulse.LocalScale = Vector2.One * (1 + .18f * MathF.Sin(elapsed * MathF.PI));
        if (elapsed >= 1) pulse = null;
    }
}
