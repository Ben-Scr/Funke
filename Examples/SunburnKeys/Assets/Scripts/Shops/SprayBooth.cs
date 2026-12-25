using Funke;

/// <summary>Drive in, choose a colour: the car is repaired and looks like another one.</summary>
public class SprayBooth : Usable
{
    public int Price = 120;
    public SprayBooth() { Reach = 2.8f; }
    public override bool ByCar => true;
    public override string Label => "RESPRAY";
    public override void Use() => Screens.Current?.Enter(this);
    public bool Spray(CarBody car, Color paint)
    {
        if (Wallet.Current is not { } w || !w.Pay(Price)) return false;
        if (car.Entity.GetComponent<CarLook>() is { Body: { } r }) r.Color = paint; car.Damage?.Repair(); Sfx.Play("Spray", 0.8f); Effects.Play("Puff", car.Position + new Vector3(0f, 1f, 0f), Vector3.Up, 12); return true;
    }
}
