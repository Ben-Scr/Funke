package dev.funke.player;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/**
 * Declared by the Android build option "notifications": turns FunkeNotifications' alarms into notifications and
 * re-arms every reminder after a reboot or an app update (both clear all alarms). Runs without the game's process.
 */
public final class FunkeNotificationReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context context, Intent intent) {
        String action = intent != null ? intent.getAction() : null;
        if (FunkeNotifications.ACTION_FIRE.equals(action)) {
            int id = intent.getIntExtra(FunkeNotifications.EXTRA_ID, -1);
            if (id >= 0) FunkeNotifications.fire(context, id);
        } else if (Intent.ACTION_BOOT_COMPLETED.equals(action) || Intent.ACTION_MY_PACKAGE_REPLACED.equals(action)) {
            FunkeNotifications.restoreAll(context);
        }
    }
}
