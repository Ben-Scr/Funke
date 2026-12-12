package dev.funke.player;

import android.app.Activity;
import android.os.Build;
import android.view.HapticFeedbackConstants;
import android.view.View;

/**
 * C# Haptics.Play (through FunkeBridge): the system's own haptic feedback on the activity's view. Follows the user's
 * "touch feedback" setting and needs no VIBRATE permission; newer effects fall back on older Android versions.
 */
public final class FunkeHaptics {
    private FunkeHaptics() {}

    /** kind: tap, toggleOn, toggleOff, confirm, reject, tick, longPress -> "ok", or "off" when there is no view. */
    public static String perform(String kind) {
        final Activity activity = FunkeBridge.getActivity();
        if (activity == null) return "off";
        final int constant = constantFor(kind);
        activity.runOnUiThread(new Runnable() { @Override public void run() {
            View view = activity.getWindow() != null ? activity.getWindow().getDecorView() : null;
            if (view != null) view.performHapticFeedback(constant);
        }});
        return "ok";
    }

    static int constantFor(String kind) {
        boolean api30 = Build.VERSION.SDK_INT >= 30;
        boolean api34 = Build.VERSION.SDK_INT >= 34;
        switch (kind) {
            case "toggleOn":  return api34 ? HapticFeedbackConstants.TOGGLE_ON : HapticFeedbackConstants.CONTEXT_CLICK;
            case "toggleOff": return api34 ? HapticFeedbackConstants.TOGGLE_OFF : HapticFeedbackConstants.CLOCK_TICK;
            case "confirm":   return api30 ? HapticFeedbackConstants.CONFIRM : HapticFeedbackConstants.LONG_PRESS;
            case "reject":    return api30 ? HapticFeedbackConstants.REJECT : HapticFeedbackConstants.LONG_PRESS;
            case "tick":      return HapticFeedbackConstants.CLOCK_TICK;
            case "longPress": return HapticFeedbackConstants.LONG_PRESS;
            default:          return HapticFeedbackConstants.VIRTUAL_KEY;
        }
    }
}
