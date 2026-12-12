using System;
using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

public class DeepLinksTests
{
    [Fact]
    public void ACustomSchemeLinkSplitsIntoItsParts()
    {
        Assert.True(DeepLinks.TryParse("Kompass://checkin/evening/?day=3&mood=good#top", out DeepLink link));
        Assert.Equal("kompass", link.Scheme);
        Assert.Equal("checkin", link.Host);
        Assert.Equal("/evening/", link.Path);
        Assert.Equal(new[] { "evening" }, link.Segments);
        Assert.Equal("3", link.GetQuery("day"));
        Assert.Equal("good", link.GetQuery("mood"));
        Assert.Equal("top", link.Fragment);
        Assert.Equal("Kompass://checkin/evening/?day=3&mood=good#top", link.Url);
    }

    [Fact]
    public void AHostOnlyLinkHasNoPathOrQuery()
    {
        Assert.True(DeepLinks.TryParse("kompass://checkin", out DeepLink link));
        Assert.Equal("checkin", link.Host);
        Assert.Equal("", link.Path);
        Assert.Empty(link.Segments);
        Assert.Empty(link.Query);
        Assert.Equal("fallback", link.GetQuery("day", "fallback"));
    }

    [Fact]
    public void AnOpaqueLinkKeepsItsTargetInThePath()
    {
        Assert.True(DeepLinks.TryParse("kompass:checkin", out DeepLink link));
        Assert.Equal("", link.Host);
        Assert.Equal("/checkin", link.Path);
        Assert.Equal(new[] { "checkin" }, link.Segments);
    }

    [Fact]
    public void AWebLinkKeepsHostAndSegments()
    {
        Assert.True(DeepLinks.TryParse("https://example.com/app/habit/42", out DeepLink link));
        Assert.Equal("https", link.Scheme);
        Assert.Equal("example.com", link.Host);
        Assert.Equal(new[] { "app", "habit", "42" }, link.Segments);
    }

    [Fact]
    public void QueryAndPathArePercentDecoded()
    {
        Assert.True(DeepLinks.TryParse("kompass://note/Gr%C3%BC%C3%9Fe?text=Hallo+Welt%21&empty&a=1&a=2", out DeepLink link));
        Assert.Equal(new[] { "Grüße" }, link.Segments);
        Assert.Equal("Hallo Welt!", link.GetQuery("text"));
        Assert.Equal("", link.GetQuery("empty", "missing"));
        Assert.Equal("2", link.GetQuery("a"));
    }

    [Theory]
    [InlineData("")]
    [InlineData("   ")]
    [InlineData("checkin")]
    [InlineData("://checkin")]
    [InlineData("1kompass://checkin")]
    [InlineData("kom pass://checkin")]
    public void TextWithoutAValidSchemeIsNoLink(string url)
    {
        Assert.False(DeepLinks.TryParse(url, out _));
    }

    [Fact]
    public void SimulatedLinksArriveOnceInOrder()
    {
        // Simulated links are answered before the platform is asked, so this needs no native host.
        DeepLinks.Simulate("kompass://checkin");
        DeepLinks.Simulate(" kompass://review ");
        Assert.True(DeepLinks.TryTakeOpened(out string first));
        Assert.True(DeepLinks.TryTakeOpened(out string second));
        Assert.Equal("kompass://checkin", first);
        Assert.Equal("kompass://review", second);
        Assert.Throws<ArgumentException>(() => DeepLinks.Simulate(" "));
    }
}
