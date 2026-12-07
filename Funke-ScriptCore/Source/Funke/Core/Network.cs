namespace Funke;

/// <summary>Platform switches that socket code needs and .NET does not offer on every player.</summary>
public static class Network
{
    private const string AndroidClass = "dev.funke.player.FunkeNetwork";

    /// <summary>
    /// Lets UDP multicast and broadcast packets (LAN discovery) reach the game. Android drops them on Wi-Fi unless the
    /// app holds a Wi-Fi MulticastLock, which this takes and releases; it needs <c>CHANGE_WIFI_MULTICAST_STATE</c> in
    /// the Android build profile's permissions. The lock costs battery, so enable it only while a lobby is listening.
    /// Other platforms always receive these packets: there the call does nothing and returns true.
    /// Returns false when Android refused the change (the reason is in logcat).
    /// </summary>
    public static bool SetMulticastReception(bool enabled)
    {
        if (!AndroidBridge.IsAvailable) return true;
        return AndroidBridge.Call(AndroidClass, "setMulticastReception", enabled ? "1" : "0") == "1";
    }
}
