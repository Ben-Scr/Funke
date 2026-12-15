package dev.funke.player;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.os.CancellationSignal;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;

import java.util.concurrent.Executor;

import org.json.JSONException;
import org.json.JSONObject;

/**
 * C# GeoLocation: one position fix from the platform LocationManager (no Play services needed). The permissions come
 * from the Android build option location; FunkeActivity forwards the answer to requestPermission here.
 */
public final class FunkeLocation {
    static final int PERMISSION_REQUEST = 0x4655; // "FU"; SDL's own requests count up from 1
    private static final String TAG = "Funke";
    private static final Object sLock = new Object();
    private static int sPermissionRequest = -1;

    private FunkeLocation() {}

    /** "precise", "approximate" or "none". */
    public static String access(String unused) {
        Activity activity = FunkeBridge.getActivity();
        if (activity == null) return "none";
        if (activity.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED) return "precise";
        if (activity.checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED) return "approximate";
        return "none";
    }

    /** "&lt;id&gt;\n{"precise": bool}": the system dialog; answers {"status": "ok", "access": ...} once the user chose. */
    public static String requestPermission(String argument) {
        final FunkeRequests.Request request = FunkeRequests.parse(argument);
        final Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        if (!FunkeRequests.isDeclared(activity, Manifest.permission.ACCESS_COARSE_LOCATION)) return "error:notDeclared";
        // Android 12+ ignores a request for precise location that does not also ask for approximate.
        final String[] permissions = request.args.optBoolean("precise", true)
            ? new String[] { Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION }
            : new String[] { Manifest.permission.ACCESS_COARSE_LOCATION };
        synchronized (sLock) {
            if (sPermissionRequest >= 0) FunkeRequests.finish(sPermissionRequest, accessResult());
            sPermissionRequest = request.id;
        }
        activity.runOnUiThread(new Runnable() { @Override public void run() {
            activity.requestPermissions(permissions, PERMISSION_REQUEST);
        }});
        return "ok";
    }

    /** FunkeActivity.onRequestPermissionsResult for PERMISSION_REQUEST. */
    static void onPermissionResult(Activity activity) {
        int id;
        synchronized (sLock) {
            id = sPermissionRequest;
            sPermissionRequest = -1;
        }
        if (id >= 0) FunkeRequests.finish(id, accessResult());
    }

    private static JSONObject accessResult() {
        JSONObject result = FunkeRequests.status("ok");
        try { result.put("access", access("")); } catch (JSONException ignored) {}
        return result;
    }

    /** "&lt;id&gt;\n{"precise": bool, "timeoutMs": int}": answers {"status": "ok", "latitude", ...} or an error. */
    public static String current(String argument) {
        final FunkeRequests.Request request = FunkeRequests.parse(argument);
        final Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        final String access = access("");
        if ("none".equals(access)) {
            FunkeRequests.fail(request.id, "permission");
            return "ok";
        }
        final LocationManager manager = (LocationManager)activity.getSystemService(Context.LOCATION_SERVICE);
        if (manager == null || (Build.VERSION.SDK_INT >= 28 && !manager.isLocationEnabled())) {
            FunkeRequests.fail(request.id, "disabled");
            return "ok";
        }
        boolean gps = "precise".equals(access) && request.args.optBoolean("precise", true)
            && manager.isProviderEnabled(LocationManager.GPS_PROVIDER);
        String provider = gps ? LocationManager.GPS_PROVIDER
            : manager.isProviderEnabled(LocationManager.NETWORK_PROVIDER) ? LocationManager.NETWORK_PROVIDER
            : LocationManager.PASSIVE_PROVIDER;
        long timeout = Math.max(1000L, request.args.optLong("timeoutMs", 15000L));
        new Fix(activity, manager, provider, request.id, timeout).start();
        return "ok";
    }

    /** One request; whichever of fix or timeout comes first answers. */
    private static final class Fix implements LocationListener {
        private final Activity mActivity;
        private final LocationManager mManager;
        private final String mProvider;
        private final int mId;
        private final long mTimeout;
        private final Handler mHandler = new Handler(Looper.getMainLooper());
        private final CancellationSignal mCancel = new CancellationSignal();
        private boolean mDone;

        Fix(Activity activity, LocationManager manager, String provider, int id, long timeout) {
            mActivity = activity;
            mManager = manager;
            mProvider = provider;
            mId = id;
            mTimeout = timeout;
        }

        void start() {
            mHandler.post(new Runnable() { @Override public void run() {
                try {
                    if (Build.VERSION.SDK_INT >= 30) {
                        mManager.getCurrentLocation(mProvider, mCancel, new Executor() {
                            @Override public void execute(Runnable command) { mHandler.post(command); }
                        }, new java.util.function.Consumer<Location>() {
                            @Override public void accept(Location location) { answer(location, false); }
                        });
                    } else {
                        mManager.requestSingleUpdate(mProvider, Fix.this, Looper.getMainLooper());
                    }
                } catch (SecurityException | IllegalArgumentException e) {
                    Log.w(TAG, "GeoLocation: " + e);
                    answer(null, false);
                    return;
                }
                mHandler.postDelayed(new Runnable() { @Override public void run() { answer(null, true); }}, mTimeout);
            }});
        }

        private void answer(Location location, boolean timedOut) {
            if (mDone) return;
            mDone = true;
            mCancel.cancel();
            if (Build.VERSION.SDK_INT < 30) mManager.removeUpdates(this);
            boolean stale = false;
            if (location == null) {
                location = lastKnown();
                stale = location != null;
            }
            if (location == null) {
                FunkeRequests.fail(mId, timedOut ? "timeout" : "unavailable");
                return;
            }
            JSONObject result = FunkeRequests.status("ok");
            try {
                result.put("latitude", location.getLatitude());
                result.put("longitude", location.getLongitude());
                if (location.hasAltitude()) result.put("altitude", location.getAltitude());
                if (location.hasAccuracy()) result.put("accuracy", location.getAccuracy());
                result.put("time", location.getTime());
                result.put("stale", stale);
            } catch (JSONException ignored) {}
            FunkeRequests.finish(mId, result);
        }

        private Location lastKnown() {
            Location best = null;
            for (String provider : mManager.getProviders(true)) {
                try {
                    Location candidate = mManager.getLastKnownLocation(provider);
                    if (candidate != null && (best == null || candidate.getTime() > best.getTime())) best = candidate;
                } catch (SecurityException ignored) {}
            }
            return best;
        }

        @Override public void onLocationChanged(Location location) { answer(location, false); }
        @Override public void onStatusChanged(String provider, int status, Bundle extras) {}
        @Override public void onProviderEnabled(String provider) {}
        @Override public void onProviderDisabled(String provider) {}
    }
}
