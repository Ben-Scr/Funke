using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe class SpatialAudioTests
{
    private static readonly float[] s_Packed = new float[10];
    private static int s_Count;
    [Fact]
    public void RolloffValuesMatchNative()
    {
        // Mirrors Funke-Engine/src/Audio/AudioSpatial.hpp; scenes store the integers.
        Assert.Equal(0, (int)AudioRolloff.Logarithmic);
        Assert.Equal(1, (int)AudioRolloff.Linear);
    }

    [Fact]
    public void PackedLayoutsMatchScriptBindings()
    {
        Assert.Equal(7, InternalCalls.AudioSourceSpatialValueCount);
    }

    [Fact]
    public void HrtfOneShotsAppendTheFlagAndLegacyCallsKeepItDisabled()
    {
        NativeBindingsStruct previous = NativeCallbacks.Bindings;
        try
        {
            NativeBindingsStruct bindings = previous;
            bindings.Audio_PlayOneShotAt = &CaptureOneShot;
            NativeCallbacks.Bindings = bindings;
            var clip = new Audio(42);
            clip.PlayOneShotAt(new Vector3(1, 2, 3), hrtf: true, volume: 0.25f, minDistance: 2, maxDistance: 80,
                rolloff: AudioRolloff.Linear, panning: 0.4f, dopplerLevel: 0.5f);
            Assert.Equal(10, s_Count);
            Assert.Equal(new float[] { 1, 2, 3, 0.25f, 2, 80, 1, 0.4f, 0.5f, 1 }, s_Packed);
            clip.PlayOneShotAt(Vector3.Zero);
            Assert.Equal(0, s_Packed[9]);
            Audio.PlayOneShotAt(clip, Vector3.Zero, hrtf: true);
            Assert.Equal(1, s_Packed[9]);
        }
        finally { NativeCallbacks.Bindings = previous; }
    }

    [Fact]
    public void OneShotHandlesReachOnlyTheirOwnNativeSound()
    {
        NativeBindingsStruct previous = NativeCallbacks.Bindings;
        try
        {
            NativeBindingsStruct bindings = previous;
            bindings.Audio_PlayOneShotAsset = &StartOneShot;
            bindings.Audio_PlayOneShotAt = &CaptureOneShot;
            bindings.Audio_SetOneShotVolume = &SetOneShotVolume;
            bindings.Audio_StopOneShot = &StopOneShot;
            bindings.Audio_IsOneShotActive = &IsOneShotActive;
            NativeCallbacks.Bindings = bindings;
            s_Calls = 0;
            s_StoppedId = 0;

            AudioOneShot shot = new Audio(42).StartOneShot(0.5f);
            Assert.True(shot.IsValid);
            Assert.True(shot.IsActive);
            Assert.True(shot.SetVolume(0.25f));
            Assert.Equal(k_LiveId, s_VolumeId);
            Assert.Equal(0.25f, s_Volume);
            Assert.True(shot.Stop());
            Assert.Equal(k_LiveId, s_StoppedId);
            Assert.False(shot.IsActive);

            Assert.Equal(new AudioOneShot(k_SpatialId), new Audio(42).StartOneShotAt(Vector3.Zero));

            // Invalid handles never reach native code, so they cannot touch another sound.
            int calls = s_Calls;
            Assert.False(default(AudioOneShot).SetVolume(1f));
            Assert.False(default(AudioOneShot).Stop());
            Assert.False(default(AudioOneShot).IsActive);
            Assert.False(new Audio(0).StartOneShot().IsValid);
            Assert.Equal(calls, s_Calls);
        }
        finally { NativeCallbacks.Bindings = previous; }
    }

    private const ulong k_LiveId = 7;
    private const ulong k_SpatialId = 8;
    private static int s_Calls;
    private static ulong s_VolumeId;
    private static float s_Volume;
    private static ulong s_StoppedId;

    [UnmanagedCallersOnly]
    private static ulong StartOneShot(ulong asset, float volume) { s_Calls++; return k_LiveId; }

    [UnmanagedCallersOnly]
    private static int SetOneShotVolume(ulong id, float volume)
    {
        s_Calls++;
        s_VolumeId = id;
        s_Volume = volume;
        return id == k_LiveId && s_StoppedId != id ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int StopOneShot(ulong id) { s_Calls++; s_StoppedId = id; return id == k_LiveId ? 1 : 0; }

    [UnmanagedCallersOnly]
    private static int IsOneShotActive(ulong id) { s_Calls++; return id == k_LiveId && s_StoppedId != id ? 1 : 0; }

    [UnmanagedCallersOnly]
    private static ulong CaptureOneShot(ulong asset, float* values, int count)
    {
        s_Calls++;
        s_Count = count;
        for (int i = 0; i < Math.Min(count, s_Packed.Length); ++i) s_Packed[i] = values[i];
        return k_SpatialId;
    }
}
