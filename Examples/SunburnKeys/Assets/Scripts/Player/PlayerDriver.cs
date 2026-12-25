using Funke;

/// <summary>Keys and gamepad for what the player drives. In the air the handbrake key climbs.</summary>
public class PlayerDriver : EntityScript
{
    public Player? Player;
    /// <summary>Tests drive with this instead of the keys.</summary>
    public (float Throttle, float Steering, bool Handbrake)? Script { get; set; }
    public float ScriptLift { get; set; }

    public override void OnUpdate()
    {
        if (Player?.Car is not { } car) return;
        float throttle = Keys.Axis(KeyCode.W, KeyCode.Up, KeyCode.S, KeyCode.Down) + Input.GetGamepadTrigger(GamepadAxis.RightTrigger) - Input.GetGamepadTrigger(GamepadAxis.LeftTrigger) + (Pad.Held(PadKey.Gas) ? 1f : 0f) - (Pad.Held(PadKey.Brake) ? 1f : 0f);
        float steering = Keys.Axis(KeyCode.D, KeyCode.Right, KeyCode.A, KeyCode.Left) + Input.GetLeftStick().X + Pad.Stick.X; bool hand = Input.GetKey(KeyCode.Space) || Input.GetGamepadButton(GamepadButton.X) || Pad.Held(PadKey.Drift);
        bool flies = car.Kind is VehicleKind.Helicopter or VehicleKind.Plane; float lift = (Input.GetKey(KeyCode.Space) || Input.GetGamepadButton(GamepadButton.A) || Pad.Held(PadKey.Up) ? 1f : 0f) - (Input.GetKey(KeyCode.LeftControl) || Input.GetKey(KeyCode.C) || Input.GetGamepadButton(GamepadButton.B) || Pad.Held(PadKey.Down) ? 1f : 0f);
        if (Script is { } s) { (throttle, steering, hand) = s; lift = ScriptLift; }
        if (!Player.HasControl) { throttle = steering = lift = 0f; hand = true; }
        car.Throttle = Mathf.Clamp(throttle, -1f, 1f); car.Steering = Mathf.Clamp(steering, -1f, 1f); car.Handbrake = hand && !flies; car.Lift = flies ? lift : 0f;
    }
}
