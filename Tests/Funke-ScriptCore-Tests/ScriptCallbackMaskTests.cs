using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

public class ScriptCallbackMaskTests
{
    private sealed class Plain : EntityScript { }

    private sealed class EnterOnly : EntityScript
    {
        public override void OnCollisionEnter2D(Collision2D collision) { }
    }

    private sealed class StayOnly : EntityScript
    {
        public override void OnCollisionStay2D(Collision2D collision) { }
    }

    private sealed class TriggerOnly : EntityScript
    {
        public override void OnTriggerEnter2D(Collision2D other) { }
    }

    // Native reads this bit to warn when no collider reports contacts; a trigger-only script must not set it.
    [Fact]
    public void Collision2DBitFollowsTheCollisionOverrides()
    {
        Assert.Equal(0, ScriptCallbacks.ComputeMask(typeof(Plain), false) & ScriptCallbacks.Collision2D);
        Assert.NotEqual(0, ScriptCallbacks.ComputeMask(typeof(EnterOnly), false) & ScriptCallbacks.Collision2D);
        Assert.Equal(0, ScriptCallbacks.ComputeMask(typeof(EnterOnly), false) & ScriptCallbacks.CollisionStay2D);
        Assert.NotEqual(0, ScriptCallbacks.ComputeMask(typeof(StayOnly), false) & ScriptCallbacks.Collision2D);
        Assert.Equal(0, ScriptCallbacks.ComputeMask(typeof(TriggerOnly), false) & ScriptCallbacks.Collision2D);
    }
}
