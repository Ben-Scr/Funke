using Funke;

/// <summary>Letter keys and arrow keys as one axis.</summary>
public static class Keys
{
    public static float Axis(KeyCode plus, KeyCode plusArrow, KeyCode minus, KeyCode minusArrow) => (Input.GetKey(plus) || Input.GetKey(plusArrow) ? 1f : 0f) - (Input.GetKey(minus) || Input.GetKey(minusArrow) ? 1f : 0f);
}
