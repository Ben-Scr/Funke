using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Text.Json;
using Funke;
using Xunit;

namespace FunkeScriptCoreTests;

// AndroidBridge handlers and PlatformRequests.CallOverride are static: other tests that reset the bridge must not run meanwhile.
[CollectionDefinition(nameof(PlatformRequestsTests), DisableParallelization = true)]
public sealed class PlatformRequestsCollection { }

/// <summary>Share, pickers, camera, location, biometrics, speech and web view against a stand-in for the Java side.</summary>
[Collection(nameof(PlatformRequestsTests))]
public sealed class PlatformRequestsTests : IDisposable
{
    private readonly List<(string Class, string Method, string Argument)> m_Calls = new();
    private string? m_Answer = "ok";

    public PlatformRequestsTests()
    {
        PlatformRequests.CallOverride = (javaClass, method, argument) =>
        {
            m_Calls.Add((javaClass, method, argument));
            return m_Answer;
        };
    }

    public void Dispose() => PlatformRequests.CallOverride = null;

    private int LastId => int.Parse(m_Calls[^1].Argument.Split('\n')[0], CultureInfo.InvariantCulture);

    private JsonElement LastArgs()
    {
        string argument = m_Calls[^1].Argument;
        int newline = argument.IndexOf('\n');
        return JsonDocument.Parse(newline >= 0 ? argument[(newline + 1)..] : argument).RootElement.Clone();
    }

    private static void Answer(int id, string json) => AndroidBridge.Simulate(PlatformRequests.Channel, id + "\n" + json);

    [Fact]
    public void APickedFileReachesTheCallbackOnce()
    {
        int calls = 0;
        IReadOnlyList<PickedFile>? picked = null;
        Assert.True(FilePicker.Pick(files => { calls++; picked = files; }, new[] { "application/pdf" }, multiple: true));
        Assert.Equal(("dev.funke.player.FunkeFiles", "pick"), (m_Calls[^1].Class, m_Calls[^1].Method));
        JsonElement args = LastArgs();
        Assert.True(args.GetProperty("multiple").GetBoolean());
        Assert.False(args.GetProperty("images").GetBoolean());
        Assert.Equal("application/pdf", args.GetProperty("mimeTypes")[0].GetString());

        int id = LastId;
        Answer(id + 1000, "{\"status\":\"canceled\"}"); // someone else's request
        Assert.Equal(0, calls);
        Answer(id, "{\"status\":\"ok\",\"files\":[{\"path\":\"/cache/a/Rezept.pdf\",\"name\":\"Rezept.pdf\",\"mime\":\"application/pdf\",\"size\":1234}]}");
        Answer(id, "{\"status\":\"ok\",\"files\":[]}");
        Assert.Equal(1, calls);
        PickedFile file = Assert.Single(picked!);
        Assert.Equal("/cache/a/Rezept.pdf", file.Path);
        Assert.Equal("Rezept.pdf", file.Name);
        Assert.Equal("application/pdf", file.MimeType);
        Assert.Equal(1234, file.Size);
    }

    [Fact]
    public void ACanceledPickGivesAnEmptyList()
    {
        IReadOnlyList<PickedFile>? picked = null;
        Assert.True(FilePicker.PickImages(files => picked = files));
        Assert.True(LastArgs().GetProperty("images").GetBoolean());
        Answer(LastId, "{\"status\":\"canceled\"}");
        Assert.NotNull(picked);
        Assert.Empty(picked!);
    }

    [Fact]
    public void ARefusedRequestReturnsFalseAndNeverCallsBack()
    {
        m_Answer = "error:noActivity";
        bool called = false;
        Assert.False(DeviceCamera.TakePhoto(_ => called = true));
        Answer(LastId, "{\"status\":\"ok\",\"path\":\"/x.jpg\"}");
        Assert.False(called);

        m_Answer = null; // the Java call itself failed
        Assert.False(Biometrics.Authenticate("Kompass entsperren", _ => called = true));
        Assert.False(called);
    }

    [Fact]
    public void APhotoArrivesWithItsSize()
    {
        CapturedPhoto? photo = null;
        bool answered = false;
        Assert.True(DeviceCamera.TakePhoto(p => { photo = p; answered = true; }, maxSize: 1024));
        Assert.Equal(1024, LastArgs().GetProperty("maxSize").GetInt32());
        Answer(LastId, "{\"status\":\"ok\",\"path\":\"/cache/photo.jpg\",\"width\":768,\"height\":1024}");
        Assert.True(answered);
        Assert.Equal("/cache/photo.jpg", photo!.Path);
        Assert.Equal((768, 1024), (photo.Width, photo.Height));

        Assert.True(DeviceCamera.TakePhoto(p => photo = p));
        Answer(LastId, "{\"status\":\"canceled\"}");
        Assert.Null(photo);
    }

    [Fact]
    public void LocationAnswersBecomePositionsOrFailures()
    {
        var results = new List<LocationResult>();
        Assert.True(GeoLocation.GetCurrent(results.Add, precise: false, timeoutSeconds: 5));
        JsonElement args = LastArgs();
        Assert.False(args.GetProperty("precise").GetBoolean());
        Assert.Equal(5000, args.GetProperty("timeoutMs").GetInt64());
        Answer(LastId, "{\"status\":\"ok\",\"latitude\":52.52,\"longitude\":13.405,\"accuracy\":12.5,\"time\":1765540800000,\"stale\":true}");

        Assert.True(GeoLocation.GetCurrent(results.Add));
        Answer(LastId, "{\"status\":\"error\",\"message\":\"timeout\"}");
        Assert.True(GeoLocation.GetCurrent(results.Add));
        Answer(LastId, "{\"status\":\"error\",\"message\":\"permission\"}");

        Assert.Equal(3, results.Count);
        Assert.True(results[0].Succeeded);
        Assert.Equal(52.52, results[0].Position.Latitude);
        Assert.Equal(13.405, results[0].Position.Longitude);
        Assert.Null(results[0].Position.Altitude);
        Assert.Equal(12.5f, results[0].Position.Accuracy);
        Assert.True(results[0].Position.IsStale);
        Assert.Equal(new DateTime(2025, 12, 12, 12, 0, 0, DateTimeKind.Utc), results[0].Position.Time);
        Assert.Equal(LocationFailure.Timeout, results[1].Failure);
        Assert.Equal(LocationFailure.Permission, results[2].Failure);
    }

    [Fact]
    public void LocationPermissionAndAccessAreRead()
    {
        LocationAccess? granted = null;
        Assert.True(GeoLocation.RequestPermission(access => granted = access, precise: true));
        Answer(LastId, "{\"status\":\"ok\",\"access\":\"approximate\"}");
        Assert.Equal(LocationAccess.Approximate, granted);

        m_Answer = "precise";
        Assert.Equal(LocationAccess.Precise, GeoLocation.Access);
        m_Answer = null;
        Assert.Equal(LocationAccess.None, GeoLocation.Access);
    }

    [Fact]
    public void DistancesFollowTheGreatCircle()
    {
        // Berlin -> Munich is about 504 km as the crow flies.
        double metres = GeoLocation.Distance(52.5200, 13.4050, 48.1351, 11.5820);
        Assert.InRange(metres, 503_000, 506_000);
        Assert.Equal(0, new GeoPosition(10, 20).DistanceTo(new GeoPosition(10, 20)), 6);
        // Half the equator.
        Assert.InRange(GeoLocation.Distance(0, 0, 0, 180), 20_015_000, 20_016_500);
    }

    [Fact]
    public void BiometricAnswersMapToResults()
    {
        BiometricResult? result = null;
        Assert.True(Biometrics.Authenticate("Kompass entsperren", r => result = r, subtitle: "Tagebuch", allowDeviceCredential: false));
        JsonElement args = LastArgs();
        Assert.Equal("Kompass entsperren", args.GetProperty("title").GetString());
        Assert.Equal("Tagebuch", args.GetProperty("subtitle").GetString());
        Assert.False(args.GetProperty("allowDeviceCredential").GetBoolean());
        Answer(LastId, "{\"status\":\"lockedOut\"}");
        Assert.Equal(BiometricResult.LockedOut, result);

        m_Answer = "notEnrolled";
        Assert.Equal(BiometricStatus.NotEnrolled, Biometrics.Status);
        m_Answer = null;
        Assert.Equal(BiometricStatus.Unsupported, Biometrics.Status);
        Assert.Equal(BiometricResult.Succeeded, Biometrics.ParseResult("succeeded"));
        Assert.Equal(BiometricResult.Canceled, Biometrics.ParseResult("canceled"));
        Assert.Equal(BiometricResult.Failed, Biometrics.ParseResult("error"));
    }

    [Fact]
    public void SpeechSendsItsSettingsAndReportsTheEnd()
    {
        var ends = new List<SpeechResult>();
        Assert.True(TextToSpeech.Speak("Guten Morgen", "de-DE", rate: 1.25f, queue: true, onDone: ends.Add));
        JsonElement args = LastArgs();
        Assert.Equal("Guten Morgen", args.GetProperty("text").GetString());
        Assert.Equal("de-DE", args.GetProperty("language").GetString());
        Assert.Equal(1.25, args.GetProperty("rate").GetDouble(), 3);
        Assert.True(args.GetProperty("queue").GetBoolean());
        Answer(LastId, "{\"status\":\"done\"}");

        Assert.True(TextToSpeech.Speak("Hallo"));
        Answer(LastId, "{\"status\":\"noLanguage\"}"); // no callback given: nothing to report

        Assert.Equal(new[] { SpeechResult.Done }, ends);
        Assert.Throws<ArgumentOutOfRangeException>(() => TextToSpeech.Speak("x", rate: 0));
        m_Answer = "1";
        Assert.True(TextToSpeech.IsSpeaking);
    }

    [Fact]
    public void WebViewOpensWebPagesOnlyAndReportsTheClose()
    {
        bool closed = false;
        Assert.True(WebView.Open(" https://example.com/datenschutz ", "Datenschutz", () => closed = true));
        Assert.Equal("https://example.com/datenschutz", LastArgs().GetProperty("url").GetString());
        Answer(LastId, "{\"status\":\"closed\"}");
        Assert.True(closed);

        Assert.Throws<ArgumentException>(() => WebView.Open("javascript:alert(1)"));
        Assert.Throws<ArgumentException>(() => WebView.Open("file:///data/secret.txt"));
        Assert.Throws<ArgumentException>(() => WebView.Open("example.com"));
    }

    [Fact]
    public void ShareSendsTextAndExistingFilesOnly()
    {
        Assert.True(Share.Text("Meine Woche: 5 von 7 Tagen", subject: "Wochenrückblick"));
        Assert.Equal(("dev.funke.player.FunkeShare", "text"), (m_Calls[^1].Class, m_Calls[^1].Method));
        JsonElement args = JsonDocument.Parse(m_Calls[^1].Argument).RootElement;
        Assert.Equal("Meine Woche: 5 von 7 Tagen", args.GetProperty("text").GetString());
        Assert.Equal("Wochenrückblick", args.GetProperty("subject").GetString());

        int before = m_Calls.Count;
        Assert.False(Share.File(Path.Combine(Path.GetTempPath(), "funke-missing-" + Guid.NewGuid() + ".csv")));
        Assert.Equal(before, m_Calls.Count);

        string file = Path.Combine(Path.GetTempPath(), "funke-share-" + Guid.NewGuid() + ".csv");
        File.WriteAllText(file, "Tag;Stimmung\n");
        try
        {
            m_Answer = "error:notFound";
            Assert.False(Share.File(file, "text/csv"));
            args = JsonDocument.Parse(m_Calls[^1].Argument).RootElement;
            Assert.Equal(Path.GetFullPath(file), args.GetProperty("path").GetString());
            Assert.Equal("text/csv", args.GetProperty("mime").GetString());
        }
        finally
        {
            File.Delete(file);
        }
    }

    [Fact]
    public void MalformedAnswersAreIgnored()
    {
        Assert.False(PlatformRequests.TryParseAnswer("no newline", out _, out _));
        Assert.False(PlatformRequests.TryParseAnswer("x\n{}", out _, out _));
        Assert.False(PlatformRequests.TryParseAnswer("3\n[1,2]", out _, out _));
        Assert.False(PlatformRequests.TryParseAnswer("3\n{broken", out _, out _));
        Assert.True(PlatformRequests.TryParseAnswer("3\n{\"status\":\"ok\"}", out int id, out JsonElement result));
        Assert.Equal(3, id);
        Assert.Equal("ok", PlatformRequests.Status(result));
    }
}

