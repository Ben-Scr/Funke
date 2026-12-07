package dev.funke.player;

import android.content.Context;
import android.net.wifi.WifiManager;
import android.util.Log;

/**
 * Network services of the Android player, reached from C# through Funke.Network. Android drops multicast and
 * broadcast packets on Wi-Fi to save power unless an app holds a MulticastLock.
 */
public final class FunkeNetwork {
    private static final String TAG = "Funke";
    private static WifiManager.MulticastLock s_MulticastLock;

    private FunkeNetwork() {}

    /** "1" holds the lock, anything else releases it. Answers "1" when the requested state is in effect. */
    public static synchronized String setMulticastReception(String enabled) {
        final boolean on = "1".equals(enabled);
        try {
            if (!on) {
                if (s_MulticastLock != null && s_MulticastLock.isHeld()) s_MulticastLock.release();
                return "1";
            }
            if (s_MulticastLock == null) {
                Context context = FunkeBridge.getActivity();
                WifiManager wifi = context != null
                    ? (WifiManager) context.getApplicationContext().getSystemService(Context.WIFI_SERVICE) : null;
                if (wifi == null) return "0";
                s_MulticastLock = wifi.createMulticastLock("FunkeMulticastReception");
                // One owner: repeated enables must not need as many disables.
                s_MulticastLock.setReferenceCounted(false);
            }
            if (!s_MulticastLock.isHeld()) s_MulticastLock.acquire();
            return "1";
        } catch (SecurityException e) {
            Log.e(TAG, "Multicast reception needs CHANGE_WIFI_MULTICAST_STATE in the Android build profile's permissions", e);
        } catch (RuntimeException e) {
            Log.e(TAG, "Multicast reception could not be changed", e);
        }
        return "0";
    }
}
