using System;
using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

public class HapticsTests
{
    [Fact]
    public void EveryFeedbackHasTheNameJavaExpects()
    {
        // Must match the switch in platforms/Funke.Platform.Android/Java/dev/funke/player/FunkeHaptics.java.
        Assert.Equal("tap", Haptics.Name(HapticFeedback.Tap));
        Assert.Equal("toggleOn", Haptics.Name(HapticFeedback.ToggleOn));
        Assert.Equal("toggleOff", Haptics.Name(HapticFeedback.ToggleOff));
        Assert.Equal("confirm", Haptics.Name(HapticFeedback.Confirm));
        Assert.Equal("reject", Haptics.Name(HapticFeedback.Reject));
        Assert.Equal("tick", Haptics.Name(HapticFeedback.Tick));
        Assert.Equal("longPress", Haptics.Name(HapticFeedback.LongPress));
        Assert.Equal(7, Enum.GetValues<HapticFeedback>().Length);
    }

    [Fact]
    public void DisabledHapticsNeverReachThePlatform()
    {
        // With Enabled off, Play returns before asking the platform, so it is safe without a native host.
        Haptics.Enabled = false;
        try { Haptics.Play(HapticFeedback.Confirm); }
        finally { Haptics.Enabled = true; }
    }
}
