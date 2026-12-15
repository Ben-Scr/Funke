using System;
using System.Collections.Generic;
using System.Text.Json;

namespace Funke;

/// <summary>How much location access the user granted.</summary>
public enum LocationAccess
{
    /// <summary>None (not asked yet, denied, or no location support).</summary>
    None = 0,
    /// <summary>Approximate: about a city block to a few kilometres.</summary>
    Approximate = 1,
    /// <summary>Precise: GPS accuracy.</summary>
    Precise = 2,
}

/// <summary>Why <see cref="GeoLocation.GetCurrent"/> found no position.</summary>
public enum LocationFailure
{
    /// <summary>A position was found.</summary>
    None = 0,
    /// <summary>The user has not granted location access.</summary>
    Permission = 1,
    /// <summary>Location is switched off in the phone's settings.</summary>
    Disabled = 2,
    /// <summary>No fix within the timeout and no earlier position to fall back on.</summary>
    Timeout = 3,
    /// <summary>No location provider could answer.</summary>
    Unavailable = 4,
}

/// <summary>A point on Earth (WGS 84) with how and when it was measured.</summary>
public readonly struct GeoPosition
{
    public GeoPosition(double latitude, double longitude, double? altitude = null, float? accuracy = null, DateTime time = default, bool isStale = false)
    {
        Latitude = latitude;
        Longitude = longitude;
        Altitude = altitude;
        Accuracy = accuracy;
        Time = time;
        IsStale = isStale;
    }

    /// <summary>Degrees north (negative: south).</summary>
    public double Latitude { get; }
    /// <summary>Degrees east (negative: west).</summary>
    public double Longitude { get; }
    /// <summary>Metres above the WGS 84 ellipsoid, when the provider reports it.</summary>
    public double? Altitude { get; }
    /// <summary>Radius in metres the true position lies within (68 % confidence), when known.</summary>
    public float? Accuracy { get; }
    /// <summary>When the position was measured (UTC).</summary>
    public DateTime Time { get; }
    /// <summary>True when no fresh fix came in time and this is the phone's last known position.</summary>
    public bool IsStale { get; }

    /// <summary>Great-circle distance in metres (haversine on a sphere of the Earth's mean radius).</summary>
    public double DistanceTo(GeoPosition other) => GeoLocation.Distance(Latitude, Longitude, other.Latitude, other.Longitude);

    public override string ToString() => FormattableString.Invariant($"{Latitude:F6}, {Longitude:F6}");
}

/// <summary>The answer to <see cref="GeoLocation.GetCurrent"/>.</summary>
public readonly struct LocationResult
{
    internal LocationResult(GeoPosition position, LocationFailure failure)
    {
        Position = position;
        Failure = failure;
    }

    public bool Succeeded => Failure == LocationFailure.None;
    /// <summary>The position; only meaningful when <see cref="Succeeded"/>.</summary>
    public GeoPosition Position { get; }
    public LocationFailure Failure { get; }
}

/// <summary>
/// The phone's position, one fix at a time (no background tracking). Android: needs the build option
/// <c>location</c> (<c>precise</c> or <c>approximate</c>) and the user's consent through
/// <see cref="RequestPermission"/>; uses the platform location service, no Google Play services. Elsewhere
/// <see cref="Access"/> is <see cref="LocationAccess.None"/> and every request returns false.
/// </summary>
public static class GeoLocation
{
    internal const string JavaClass = "dev.funke.player.FunkeLocation";
    private const double k_EarthRadius = 6371008.8;

    /// <summary>True where positions can be requested (Android builds).</summary>
    public static bool IsSupported => PlatformRequests.IsAvailable;

    /// <summary>What the user granted so far.</summary>
    public static LocationAccess Access => ParseAccess(PlatformRequests.Call(JavaClass, "access"));

    /// <summary>
    /// Shows the system dialog (Android 12+ lets the user downgrade precise to approximate). <paramref name="onDone"/>
    /// gets what was granted. Returns false when the dialog could not open; already granted access answers at once.
    /// </summary>
    public static bool RequestPermission(Action<LocationAccess> onDone, bool precise = true)
    {
        if (onDone == null) throw new ArgumentNullException(nameof(onDone));
        if (!IsSupported) return false;
        var args = new Dictionary<string, object?> { ["precise"] = precise };
        return PlatformRequests.Start("GeoLocation", JavaClass, "requestPermission", args,
            result => onDone(ParseAccess(PlatformRequests.String(result, "access"))));
    }

    /// <summary>
    /// Measures the current position. <paramref name="precise"/> false answers faster from the network provider; after
    /// <paramref name="timeoutSeconds"/> the last known position is used (<see cref="GeoPosition.IsStale"/>). Returns
    /// false (and never calls back) when the request could not start.
    /// </summary>
    public static bool GetCurrent(Action<LocationResult> onDone, bool precise = true, float timeoutSeconds = 15f)
    {
        if (onDone == null) throw new ArgumentNullException(nameof(onDone));
        if (!(timeoutSeconds > 0)) throw new ArgumentOutOfRangeException(nameof(timeoutSeconds), "The timeout must be positive.");
        if (!IsSupported) return false;
        var args = new Dictionary<string, object?> { ["precise"] = precise, ["timeoutMs"] = (long)(timeoutSeconds * 1000f) };
        return PlatformRequests.Start("GeoLocation", JavaClass, "current", args, result => onDone(ReadResult(result)));
    }

    /// <summary>Great-circle distance in metres between two latitude/longitude pairs in degrees.</summary>
    public static double Distance(double latitudeA, double longitudeA, double latitudeB, double longitudeB)
    {
        double toRadians = Math.PI / 180.0;
        double dLat = (latitudeB - latitudeA) * toRadians;
        double dLon = (longitudeB - longitudeA) * toRadians;
        double a = Math.Sin(dLat / 2) * Math.Sin(dLat / 2)
                 + Math.Cos(latitudeA * toRadians) * Math.Cos(latitudeB * toRadians) * Math.Sin(dLon / 2) * Math.Sin(dLon / 2);
        return 2 * k_EarthRadius * Math.Asin(Math.Min(1.0, Math.Sqrt(a)));
    }

    internal static LocationAccess ParseAccess(string? value) => value switch
    {
        "precise" => LocationAccess.Precise,
        "approximate" => LocationAccess.Approximate,
        _ => LocationAccess.None,
    };

    internal static LocationResult ReadResult(JsonElement result)
    {
        if (PlatformRequests.Status(result) != "ok")
        {
            LocationFailure failure = PlatformRequests.String(result, "message") switch
            {
                "permission" => LocationFailure.Permission,
                "disabled" => LocationFailure.Disabled,
                "timeout" => LocationFailure.Timeout,
                _ => LocationFailure.Unavailable,
            };
            return new LocationResult(default, failure);
        }
        double? time = PlatformRequests.Number(result, "time");
        double? accuracy = PlatformRequests.Number(result, "accuracy");
        var position = new GeoPosition(
            PlatformRequests.Number(result, "latitude") ?? 0, PlatformRequests.Number(result, "longitude") ?? 0,
            PlatformRequests.Number(result, "altitude"), accuracy.HasValue ? (float)accuracy.Value : null,
            time.HasValue ? DateTimeOffset.FromUnixTimeMilliseconds((long)time.Value).UtcDateTime : default,
            PlatformRequests.Bool(result, "stale"));
        return new LocationResult(position, LocationFailure.None);
    }
}
