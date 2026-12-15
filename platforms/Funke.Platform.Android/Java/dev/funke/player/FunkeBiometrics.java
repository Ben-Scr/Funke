package dev.funke.player;

import android.Manifest;
import android.app.Activity;
import android.content.DialogInterface;
import android.content.pm.PackageManager;
import android.hardware.biometrics.BiometricManager;
import android.hardware.biometrics.BiometricPrompt;
import android.os.Build;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.util.concurrent.Executor;

/**
 * C# Biometrics: the system fingerprint / face prompt (framework BiometricPrompt, Android 9+), optionally with the
 * device PIN, pattern or password as fallback. Needs USE_BIOMETRIC from the Android build option biometrics.
 */
public final class FunkeBiometrics {
    private FunkeBiometrics() {}

    /** "available", "notEnrolled", "noHardware", "unavailable", "notDeclared" (USE_BIOMETRIC missing) or "unsupported". */
    public static String status(String unused) {
        Activity activity = FunkeBridge.getActivity();
        if (activity == null || Build.VERSION.SDK_INT < 28) return "unsupported";
        if (activity.checkSelfPermission(Manifest.permission.USE_BIOMETRIC) != PackageManager.PERMISSION_GRANTED) return "notDeclared";
        if (Build.VERSION.SDK_INT < 29) {
            PackageManager pm = activity.getPackageManager();
            return pm.hasSystemFeature(PackageManager.FEATURE_FINGERPRINT) ? "available" : "noHardware";
        }
        BiometricManager manager = activity.getSystemService(BiometricManager.class);
        if (manager == null) return "noHardware";
        int answer = Build.VERSION.SDK_INT >= 30
            ? manager.canAuthenticate(BiometricManager.Authenticators.BIOMETRIC_WEAK)
            : manager.canAuthenticate();
        switch (answer) {
            case BiometricManager.BIOMETRIC_SUCCESS: return "available";
            case BiometricManager.BIOMETRIC_ERROR_NONE_ENROLLED: return "notEnrolled";
            case BiometricManager.BIOMETRIC_ERROR_NO_HARDWARE: return "noHardware";
            default: return "unavailable";
        }
    }

    /**
     * "&lt;id&gt;\n{"title", "subtitle", "cancel", "allowDeviceCredential"}": answers {"status": "succeeded" | "canceled" |
     * "lockedOut" | "error"} once the prompt closes.
     */
    public static String authenticate(String argument) {
        final FunkeRequests.Request request = FunkeRequests.parse(argument);
        final Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        String status = status("");
        if (!"available".equals(status) && !"notEnrolled".equals(status)) return "error:" + status;
        activity.runOnUiThread(new Runnable() { @Override public void run() { show(activity, request); }});
        return "ok";
    }

    private static void show(Activity activity, final FunkeRequests.Request request) {
        final Handler handler = new Handler(Looper.getMainLooper());
        final Executor executor = new Executor() {
            @Override public void execute(Runnable command) { handler.post(command); }
        };
        final boolean[] done = { false };
        final Answer answer = new Answer() {
            @Override public void send(String status) {
                if (done[0]) return;
                done[0] = true;
                FunkeRequests.finish(request.id, status);
            }
        };
        String title = request.args.optString("title");
        BiometricPrompt.Builder builder = new BiometricPrompt.Builder(activity).setTitle(title.isEmpty() ? " " : title);
        String subtitle = request.args.optString("subtitle");
        if (!subtitle.isEmpty()) builder.setSubtitle(subtitle);
        boolean credential = request.args.optBoolean("allowDeviceCredential", true);
        if (credential && Build.VERSION.SDK_INT >= 30) {
            builder.setAllowedAuthenticators(BiometricManager.Authenticators.BIOMETRIC_WEAK
                | BiometricManager.Authenticators.DEVICE_CREDENTIAL);
        } else if (credential && Build.VERSION.SDK_INT == 29) {
            builder.setDeviceCredentialAllowed(true);
        } else {
            String cancel = request.args.optString("cancel");
            builder.setNegativeButton(cancel.isEmpty() ? activity.getString(android.R.string.cancel) : cancel, executor,
                new DialogInterface.OnClickListener() {
                    @Override public void onClick(DialogInterface dialog, int which) { answer.send("canceled"); }
                });
        }
        try {
            builder.build().authenticate(new CancellationSignal(), executor, new BiometricPrompt.AuthenticationCallback() {
                @Override public void onAuthenticationSucceeded(BiometricPrompt.AuthenticationResult result) {
                    answer.send("succeeded");
                }

                @Override public void onAuthenticationError(int code, CharSequence message) {
                    switch (code) {
                        case BiometricPrompt.BIOMETRIC_ERROR_USER_CANCELED:
                        case BiometricPrompt.BIOMETRIC_ERROR_CANCELED:
                        case BiometricPrompt.BIOMETRIC_ERROR_TIMEOUT:
                        case 13: // BIOMETRIC_ERROR_NEGATIVE_BUTTON
                            answer.send("canceled");
                            break;
                        case BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT:
                        case BiometricPrompt.BIOMETRIC_ERROR_LOCKOUT_PERMANENT:
                            answer.send("lockedOut");
                            break;
                        default:
                            Log.w("Funke", "Biometrics error " + code + ": " + message);
                            answer.send("error");
                            break;
                    }
                }
                // onAuthenticationFailed (one unrecognized finger) keeps the prompt open: nothing to answer yet.
            });
        } catch (RuntimeException e) {
            Log.w("Funke", "Biometrics: " + e);
            answer.send("error");
        }
    }

    private interface Answer {
        void send(String status);
    }
}
