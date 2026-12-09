using System;
using Funke;

// Negative case for the browser smoke: game code throws after the scene is running.
public class Thrower : EntityScript
{
    private int m_Frames;

    public override void OnUpdate()
    {
        if (++m_Frames == 30) throw new InvalidOperationException("WEBSMOKE deliberate script failure");
    }
}