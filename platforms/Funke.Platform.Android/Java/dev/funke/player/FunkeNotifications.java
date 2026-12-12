package dev.funke.player;

import android.Manifest;
import android.app.Activity;
import android.app.AlarmManager;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.os.Build;
import android.util.Log;

import java.util.Calendar;
import java.util.Map;

import org.json.JSONException;
import org.json.JSONObject;

/**
 * Local notifications for C# Notifications (called through FunkeBridge): every reminder is a JSON record in
 * SharedPreferences plus an inexact, doze-safe alarm that FunkeNotificationReceiver turns into a notification.
 * The records survive app restarts; the receiver re-arms them after a reboot or an app update.
 */
public final class FunkeNotifications {
    static final String TAG = "Funke";
    static final String ACTION_FIRE = "dev.funke.player.NOTIFICATION";
    static final String EXTRA_ID = "dev.funke.notification.id";
    private static final String PREFS = "funke.notifications";
    private static final String CHANNEL_ID = "funke.reminders";
    private static final String MESSAGE_CHANNEL = "funke.notifications";

    /** The id of the notification the app was last opened from, until C# takes it; -1 = none. */
    private static volatile int sOpened = -1;

    private FunkeNotifications() {}

    private static Context context() {
        Activity activity = FunkeBridge.getActivity();
        return activity != null ? activity.getApplicationContext() : null;
    }

    private static SharedPreferences prefs(Context context) {
        return context.getSharedPreferences(PREFS, Context.MODE_PRIVATE);
    }

    // ---------------------------------------------------------------- C# entry points (String in, String out)

    /** {"id","title","body","at" (epoch ms),"repeat" ("none"|"daily"|"weekly"),"channel"} -> "ok" or an error. */
    public static String schedule(String json) {
        Context context = context();
        if (context == null) return "error: no activity";
        try {
            JSONObject record = new JSONObject(json);
            int id = record.getInt("id");
            prefs(context).edit().putString(Integer.toString(id), record.toString()).apply();
            arm(context, record);
            return "ok";
        } catch (JSONException e) {
            return "error: " + e.getMessage();
        }
    }

    public static String cancel(String id) {
        Context context = context();
        if (context == null) return "error: no activity";
        try {
            int value = Integer.parseInt(id.trim());
            disarm(context, value);
            prefs(context).edit().remove(Integer.toString(value)).apply();
            manager(context).cancel(value);
            return "ok";
        } catch (NumberFormatException e) {
            return "error: bad id";
        }
    }

    public static String cancelAll(String unused) {
        Context context = context();
        if (context == null) return "error: no activity";
        for (String key : prefs(context).getAll().keySet()) {
            try { disarm(context, Integer.parseInt(key)); } catch (NumberFormatException ignored) { }
        }
        prefs(context).edit().clear().apply();
        manager(context).cancelAll();
        return "ok";
    }

    /** Ids of every scheduled notification, comma separated. */
    public static String scheduled(String unused) {
        Context context = context();
        if (context == null) return "";
        return String.join(",", prefs(context).getAll().keySet());
    }

    /** The id the app was opened from (tap on a notification), once; "" when none. */
    public static String takeOpened(String unused) {
        int id = sOpened;
        sOpened = -1;
        return id >= 0 ? Integer.toString(id) : "";
    }

    // ---------------------------------------------------------------- activity and receiver side

    /** FunkeActivity hands over every launch intent; one from a notification tap carries its id. */
    static void onActivityIntent(Intent intent) {
        if (intent == null || !intent.hasExtra(EXTRA_ID)) return;
        int id = intent.getIntExtra(EXTRA_ID, -1);
        intent.removeExtra(EXTRA_ID); // a recreated activity must not report the same tap again
        if (id < 0) return;
        sOpened = id;
        FunkeBridge.send(MESSAGE_CHANNEL, "opened:" + id);
    }

    /** Alarm went off: post the notification, then re-arm a repeating one or forget a one-shot. */
    static void fire(Context context, int id) {
        SharedPreferences prefs = prefs(context);
        String json = prefs.getString(Integer.toString(id), null);
        if (json == null) return; // cancelled meanwhile
        try {
            JSONObject record = new JSONObject(json);
            post(context, record);
            FunkeBridge.send(MESSAGE_CHANNEL, "fired:" + id);
            long next = nextTime(record.getLong("at"), record.optString("repeat", "none"), System.currentTimeMillis());
            if (next > 0) {
                record.put("at", next);
                prefs.edit().putString(Integer.toString(id), record.toString()).apply();
                arm(context, record);
            } else {
                prefs.edit().remove(Integer.toString(id)).apply();
            }
        } catch (JSONException e) {
            Log.e(TAG, "FunkeNotifications: bad record " + id, e);
            prefs.edit().remove(Integer.toString(id)).apply();
        }
    }

    /** After a reboot or an update every alarm is gone: re-arm all records, moving repeating ones past now. */
    static void restoreAll(Context context) {
        SharedPreferences prefs = prefs(context);
        long now = System.currentTimeMillis();
        SharedPreferences.Editor edit = prefs.edit();
        for (Map.Entry<String, ?> entry : prefs.getAll().entrySet()) {
            try {
                JSONObject record = new JSONObject(String.valueOf(entry.getValue()));
                long at = record.getLong("at");
                if (at <= now) {
                    long next = nextTime(at, record.optString("repeat", "none"), now);
                    if (next <= 0) { edit.remove(entry.getKey()); continue; } // a one-shot missed while the phone was off
                    record.put("at", next);
                    edit.putString(entry.getKey(), record.toString());
                }
                arm(context, record);
            } catch (JSONException e) {
                edit.remove(entry.getKey());
            }
        }
        edit.apply();
    }

    /** The first daily/weekly repetition of `at` after `now` in local time (keeps the wall-clock time across DST); 0 for one-shots. */
    static long nextTime(long at, String repeat, long now) {
        int field;
        int step;
        if ("daily".equals(repeat)) { field = Calendar.DAY_OF_YEAR; step = 1; }
        else if ("weekly".equals(repeat)) { field = Calendar.DAY_OF_YEAR; step = 7; }
        else return 0;
        Calendar calendar = Calendar.getInstance();
        calendar.setTimeInMillis(at);
        do calendar.add(field, step); while (calendar.getTimeInMillis() <= now);
        return calendar.getTimeInMillis();
    }

    // ---------------------------------------------------------------- helpers

    private static NotificationManager manager(Context context) {
        return (NotificationManager) context.getSystemService(Context.NOTIFICATION_SERVICE);
    }

    private static PendingIntent alarmIntent(Context context, int id, int flags) {
        Intent intent = new Intent(context, FunkeNotificationReceiver.class).setAction(ACTION_FIRE).putExtra(EXTRA_ID, id);
        return PendingIntent.getBroadcast(context, id, intent, flags | PendingIntent.FLAG_IMMUTABLE);
    }

    private static void arm(Context context, JSONObject record) throws JSONException {
        AlarmManager alarms = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
        if (alarms == null) return;
        // Inexact but doze-safe: exact alarms need the user-granted SCHEDULE_EXACT_ALARM, minutes don't matter here.
        alarms.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, record.getLong("at"),
            alarmIntent(context, record.getInt("id"), PendingIntent.FLAG_UPDATE_CURRENT));
    }

    private static void disarm(Context context, int id) {
        AlarmManager alarms = (AlarmManager) context.getSystemService(Context.ALARM_SERVICE);
        PendingIntent pending = alarmIntent(context, id, PendingIntent.FLAG_NO_CREATE);
        if (alarms != null && pending != null) {
            alarms.cancel(pending);
            pending.cancel();
        }
    }

    private static void post(Context context, JSONObject record) throws JSONException {
        if (Build.VERSION.SDK_INT >= 33
                && context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            Log.w(TAG, "FunkeNotifications: POST_NOTIFICATIONS not granted, notification " + record.getInt("id") + " dropped");
            return;
        }
        NotificationManager manager = manager(context);
        if (manager == null) return;
        String channelName = record.optString("channel", "Reminders");
        NotificationChannel channel = manager.getNotificationChannel(CHANNEL_ID);
        if (channel == null || !channelName.contentEquals(channel.getName())) {
            // Creating an existing channel only updates its name; the user's own settings for it stay.
            manager.createNotificationChannel(new NotificationChannel(CHANNEL_ID, channelName, NotificationManager.IMPORTANCE_DEFAULT));
        }

        int id = record.getInt("id");
        Intent open = new Intent(context, FunkeActivity.class).putExtra(EXTRA_ID, id);
        open.setFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP | Intent.FLAG_ACTIVITY_REORDER_TO_FRONT);
        PendingIntent contentIntent = PendingIntent.getActivity(context, id, open,
            PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);

        String body = record.optString("body", "");
        Notification notification = new Notification.Builder(context, CHANNEL_ID)
            .setContentTitle(record.optString("title", ""))
            .setContentText(body)
            .setStyle(new Notification.BigTextStyle().bigText(body))
            .setSmallIcon(android.R.drawable.ic_popup_reminder) // status bar icons must be monochrome; app icons aren't
            .setContentIntent(contentIntent)
            .setAutoCancel(true)
            .setCategory(Notification.CATEGORY_REMINDER)
            .build();
        manager.notify(id, notification);
    }
}
