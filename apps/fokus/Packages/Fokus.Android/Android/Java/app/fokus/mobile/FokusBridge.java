package app.fokus.mobile;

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
import android.view.WindowManager;
import dev.funke.player.FunkeBridge;

/** Android OS adapter. No wake lock, foreground service, network or exact-alarm permission. */
public final class FokusBridge {
    private static final String CHANNEL = "fokus.timer";
    private static final String KEY = "deadline";
    private static final int ALARM_ID = 1817;
    private static final int NOTICE_ID = 1818;
    private FokusBridge() {}
    private static Context context() {
        Activity a = FunkeBridge.getActivity();
        return a == null ? null : a.getApplicationContext();
    }
    private static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("fokus_timer", Context.MODE_PRIVATE);
    }
    private static PendingIntent alarm(Context c, long deadline) {
        Intent i = new Intent(c, FocusAlarmReceiver.class).putExtra(KEY, deadline);
        return PendingIntent.getBroadcast(c, ALARM_ID, i, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
    }
    private static void cancelAlarm(Context c) {
        AlarmManager m = (AlarmManager) c.getSystemService(Context.ALARM_SERVICE);
        PendingIntent p = PendingIntent.getBroadcast(c, ALARM_ID, new Intent(c, FocusAlarmReceiver.class), PendingIntent.FLAG_NO_CREATE | PendingIntent.FLAG_IMMUTABLE);
        if (p != null) { if (m != null) m.cancel(p); p.cancel(); }
    }
    public static synchronized String schedule(String value) {
        Context c = context(); if (c == null) return "no-context";
        long deadline = Long.parseLong(value);
        if (deadline <= System.currentTimeMillis()) return complete(value);
        cancelAlarm(c);
        prefs(c).edit().putLong(KEY, deadline).remove("delivered").commit();
        NotificationManager n = (NotificationManager) c.getSystemService(Context.NOTIFICATION_SERVICE);
        if (n != null) n.cancel(NOTICE_ID);
        AlarmManager m = (AlarmManager) c.getSystemService(Context.ALARM_SERVICE);
        if (m == null) return "no-alarm-service";
        PendingIntent p = alarm(c, deadline);
        // Inexact by design: Android can defer delivery in Doze. The persisted in-app timer is exact to the wall clock.
        if (Build.VERSION.SDK_INT >= 23) m.setAndAllowWhileIdle(AlarmManager.RTC_WAKEUP, deadline, p);
        else m.set(AlarmManager.RTC_WAKEUP, deadline, p);
        return "scheduled";
    }
    public static synchronized String cancel(String ignored) {
        Context c = context(); if (c == null) return "no-context";
        cancelAlarm(c);
        prefs(c).edit().remove(KEY).remove("delivered").commit();
        NotificationManager n = (NotificationManager) c.getSystemService(Context.NOTIFICATION_SERVICE);
        if (n != null) n.cancel(NOTICE_ID);
        return "cancelled";
    }
    public static synchronized String complete(String value) {
        Context c = context(); if (c == null) return "no-context";
        long deadline = Long.parseLong(value);
        if (deadline > System.currentTimeMillis()) return "early";
        // Also handles sessions that expire while the app process is stopped and then restarted.
        if (prefs(c).getLong(KEY, -1) != deadline) prefs(c).edit().putLong(KEY, deadline).commit();
        cancelAlarm(c);
        deliver(c, deadline);
        return "completed";
    }
    static synchronized void deliver(Context c, long deadline) {
        SharedPreferences p = prefs(c);
        if (deadline <= 0 || p.getLong(KEY, -1) != deadline || p.getLong("delivered", -1) == deadline) return;
        if (System.currentTimeMillis() < deadline) return;
        if (Build.VERSION.SDK_INT >= 33 && c.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) return;
        NotificationManager m = (NotificationManager) c.getSystemService(Context.NOTIFICATION_SERVICE);
        if (m == null || (Build.VERSION.SDK_INT >= 24 && !m.areNotificationsEnabled())) return;
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationChannel channel = new NotificationChannel(CHANNEL, "Fokuszeit", NotificationManager.IMPORTANCE_DEFAULT);
            channel.setDescription("Hinweis, wenn deine freiwillig gestartete Fokuszeit endet.");
            m.createNotificationChannel(channel); b = new Notification.Builder(c, CHANNEL);
        } else b = new Notification.Builder(c);
        Intent launch = c.getPackageManager().getLaunchIntentForPackage(c.getPackageName());
        if (launch != null) {
            launch.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
            b.setContentIntent(PendingIntent.getActivity(c, NOTICE_ID, launch, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE));
        }
        b.setSmallIcon(android.R.drawable.ic_lock_idle_alarm).setContentTitle("Fokuszeit beendet")
            .setContentText("Öffne Fokus, um abzuschließen oder zu verlängern.")
            .setAutoCancel(true).setOnlyAlertOnce(true).setVisibility(Notification.VISIBILITY_PRIVATE);
        m.notify(NOTICE_ID, b.build());
        p.edit().putLong("delivered", deadline).apply();
    }
    public static String screen(String flag) {
        Activity a = FunkeBridge.getActivity(); if (a == null) return "no-context";
        final boolean on = "1".equals(flag);
        // Funke's javac uses android.jar as its boot classpath, which lacks the
        // LambdaMetafactory bootstrap needed for Java lambda expressions.
        a.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                if (on) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
                else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
            }
        });
        return "ok";
    }
}
