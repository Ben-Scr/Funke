using System;
using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

public sealed class MaterialInstanceValuesTests
{
    [Fact]
    public void PropertyNamesHashLikeTheEngine()
    {
        Assert.Equal(0xAAD01878F02A7608ul, MaterialInstanceValues.Hash("fill"));
        Assert.Throws<ArgumentException>(() => MaterialInstanceValues.Hash(""));
    }

    [Fact]
    public void NonFiniteValuesThrow()
    {
        Assert.Throws<ArgumentOutOfRangeException>(() => default(MaterialInstanceValues).SetFloat("fill", float.NaN));
    }
}
