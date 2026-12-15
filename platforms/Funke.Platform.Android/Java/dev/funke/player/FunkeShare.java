package dev.funke.player;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

import org.json.JSONException;
import org.json.JSONObject;

/** C# Share: the system share sheet for text and files. Answers "ok" or "error:&lt;reason&gt;" right away. */
public final class FunkeShare {
    private FunkeShare() {}

    /** {"text", "subject", "title"} */
    public static String text(String json) {
        final Activity activity = FunkeBridge.getActivity();
        if (activity == null) return "error:noActivity";
        try {
            JSONObject args = new JSONObject(json);
            Intent send = new Intent(Intent.ACTION_SEND);
            send.setType("text/plain");
            send.putExtra(Intent.EXTRA_TEXT, args.optString("text"));
            String subject = args.optString("subject");
            if (!subject.isEmpty()) send.putExtra(Intent.EXTRA_SUBJECT, subject);
            return show(activity, send, args.optString("title"));
        } catch (JSONException e) {
            return "error:" + e.getMessage();
        }
    }

    /** {"path", "mime", "text", "title"}: shares a copy of the file, so the original may change or go away. */
    public static String file(String json) {
        final Activity activity = FunkeBridge.getActivity();
        if (activity == null) return "error:noActivity";
        try {
            JSONObject args = new JSONObject(json);
            File source = new File(args.optString("path"));
            if (!source.isFile()) return "error:notFound";
            File folder = new File(activity.getCacheDir(), FunkeFileProvider.SHARE_FOLDER);
            FunkeRequests.pruneOlderThanADay(folder);
            File copy = new File(new File(folder, Long.toString(System.nanoTime())), FunkeRequests.safeName(source.getName(), "file"));
            copyFile(source, copy);
            Uri uri = FunkeFileProvider.uriFor(activity, FunkeFileProvider.SHARE_FOLDER, copy);
            String mime = args.optString("mime");
            if (mime.isEmpty()) mime = FunkeFileProvider.mimeTypeFor(copy.getName());

            Intent send = new Intent(Intent.ACTION_SEND);
            send.setType(mime);
            send.putExtra(Intent.EXTRA_STREAM, uri);
            String text = args.optString("text");
            if (!text.isEmpty()) send.putExtra(Intent.EXTRA_TEXT, text);
            // ClipData carries the read grant through the chooser to the app the user picks.
            send.setClipData(ClipData.newRawUri(copy.getName(), uri));
            send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
            return show(activity, send, args.optString("title"));
        } catch (JSONException | IOException e) {
            Log.w("Funke", "Share.File: " + e);
            return "error:" + e.getMessage();
        }
    }

    private static String show(final Activity activity, Intent send, String title) {
        final Intent chooser = Intent.createChooser(send, title.isEmpty() ? null : title);
        if ((send.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION) != 0) chooser.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        activity.runOnUiThread(new Runnable() { @Override public void run() {
            try {
                activity.startActivity(chooser);
            } catch (ActivityNotFoundException e) {
                Log.w("Funke", "Share: no share sheet: " + e);
            }
        }});
        return "ok";
    }

    static void copyFile(File source, File target) throws IOException {
        File parent = target.getParentFile();
        if (parent != null && !parent.isDirectory() && !parent.mkdirs()) throw new IOException("cannot create " + parent);
        try (InputStream in = new FileInputStream(source)) {
            copy(in, target);
        }
    }

    static long copy(InputStream in, File target) throws IOException {
        long total = 0;
        try (OutputStream out = new FileOutputStream(target)) {
            byte[] buffer = new byte[64 * 1024];
            for (int read; (read = in.read(buffer)) > 0; total += read) out.write(buffer, 0, read);
        }
        return total;
    }
}
