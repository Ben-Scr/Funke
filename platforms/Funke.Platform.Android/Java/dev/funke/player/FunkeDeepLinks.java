package dev.funke.player;

import android.content.Intent;
import android.net.Uri;

/**
 * Links that opened the app through the intent-filters of the build's deepLinks option. C# DeepLinks.TryTakeOpened
 * reads the latest one through takeOpened; while the game runs it is also sent on the channel "funke.deeplinks".
 */
public final class FunkeDeepLinks {
    static final String MESSAGE_CHANNEL = "funke.deeplinks";

    private static final Object sLock = new Object();
    private static String sOpened;

    private FunkeDeepLinks() {}

    static void onActivityIntent(Intent intent) {
        if (intent == null || !Intent.ACTION_VIEW.equals(intent.getAction())) return;
        Uri data = intent.getData();
        if (data == null) return;
        intent.setData(null); // a recreated activity must not report the same link again
        String url = data.toString();
        synchronized (sLock) { sOpened = url; }
        FunkeBridge.send(MESSAGE_CHANNEL, url);
    }

    /** The link that opened the app since the last call, or "" when there is none. */
    public static String takeOpened(String unused) {
        synchronized (sLock) {
            String url = sOpened;
            sOpened = null;
            return url != null ? url : "";
        }
    }
}
