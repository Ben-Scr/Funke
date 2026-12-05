package app.fokus.mobile;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
/** The OS can instantiate this receiver even if the Funke runtime is no longer running. */
public final class FocusAlarmReceiver extends BroadcastReceiver {
    @Override public void onReceive(Context context, Intent intent) {
        if (intent != null) FokusBridge.deliver(context.getApplicationContext(), intent.getLongExtra("deadline", -1));
    }
}
