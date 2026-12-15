using Funke;

[CreateDataAsset("Bell Run/Ball")]
public sealed class BallSettings : DataAsset
{
    public float Speed = 6;
    public float Acceleration = 24;
    public float Hop = 5;
    public float Steering = 5;
    public float Braking = 2;
    public float AirControl = 0.4f;
}
