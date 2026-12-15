package dev.funke.player;

import android.util.Log;

import java.io.File;

import org.json.JSONException;
import org.json.JSONObject;

/**
 * Asynchronous calls from C# (share, pickers, camera, location, biometrics, speech, web view): the argument is
 * "&lt;id&gt;\n&lt;json&gt;", and the answer is a JSON object with a "status" sent as "&lt;id&gt;\n&lt;json&gt;" on the channel
 * "funke.requests", where C# PlatformRequests routes it to the waiting callback.
 */
final class FunkeRequests {
    static final String CHANNEL = "funke.requests";
    private static final String TAG = "Funke";

    private FunkeRequests() {}

    static final class Request {
        final int id;
        final JSONObject args;

        Request(int id, JSONObject args) {
            this.id = id;
            this.args = args;
        }
    }

    /** Parses "&lt;id&gt;\n&lt;json&gt;"; null when malformed (logged). */
    static Request parse(String argument) {
        if (argument == null) return null;
        int newline = argument.indexOf('\n');
        try {
            int id = Integer.parseInt(newline >= 0 ? argument.substring(0, newline) : argument);
            String json = newline >= 0 ? argument.substring(newline + 1) : "";
            return new Request(id, json.isEmpty() ? new JSONObject() : new JSONObject(json));
        } catch (NumberFormatException | JSONException e) {
            Log.e(TAG, "FunkeRequests: malformed request " + e);
            return null;
        }
    }

    static void finish(int id, JSONObject result) {
        FunkeBridge.send(CHANNEL, id + "\n" + result.toString());
    }

    static void finish(int id, String status) {
        finish(id, status(status));
    }

    static void fail(int id, String message) {
        JSONObject result = status("error");
        try { result.put("message", message != null ? message : ""); } catch (JSONException ignored) {}
        finish(id, result);
    }

    static JSONObject status(String status) {
        JSONObject result = new JSONObject();
        try { result.put("status", status); } catch (JSONException ignored) {}
        return result;
    }

    /** Whether the app's manifest lists permission (build options add them); asking for an undeclared one fails silently. */
    static boolean isDeclared(android.content.Context context, String permission) {
        try {
            String[] declared = context.getPackageManager().getPackageInfo(context.getPackageName(),
                android.content.pm.PackageManager.GET_PERMISSIONS).requestedPermissions;
            if (declared != null) for (String name : declared) if (permission.equals(name)) return true;
        } catch (android.content.pm.PackageManager.NameNotFoundException ignored) {}
        return false;
    }

    /** Deletes what a previous session left in a cache folder (picked files, photos, shared copies) after a day. */
    static void pruneOlderThanADay(File folder) {
        File[] entries = folder.listFiles();
        if (entries == null) return;
        long cutoff = System.currentTimeMillis() - 24L * 60L * 60L * 1000L;
        for (File entry : entries) {
            if (entry.lastModified() < cutoff) deleteTree(entry);
        }
    }

    static void deleteTree(File file) {
        File[] children = file.listFiles();
        if (children != null) for (File child : children) deleteTree(child);
        if (!file.delete()) Log.w(TAG, "Could not delete " + file);
    }

    /** A file name safe to create (keeps letters, digits, dot, dash, underscore and space). */
    static String safeName(String name, String fallback) {
        if (name == null) name = "";
        StringBuilder safe = new StringBuilder();
        for (int i = 0; i < name.length() && safe.length() < 96; i++) {
            char c = name.charAt(i);
            safe.append(Character.isLetterOrDigit(c) || c == '.' || c == '-' || c == '_' || c == ' ' ? c : '_');
        }
        String result = safe.toString().trim();
        return result.isEmpty() || result.startsWith(".") ? fallback : result;
    }
}
