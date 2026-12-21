package dev.funke.player;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import android.util.Log;

/**
 * Invisible activity that starts a picker or the camera for a result and passes the answer on. The game's activity is
 * singleInstance, so anything it starts runs in another task, where Android may cancel results at once; this activity
 * waits for the result in that task instead.
 */
public final class FunkeRequestActivity extends Activity {
    static final String EXTRA_TARGET = "dev.funke.request.target";
    static final String EXTRA_ID = "dev.funke.request.id";
    static final String EXTRA_KIND = "dev.funke.request.kind";
    static final String KIND_PICK = "pick";
    static final String KIND_PHOTO = "photo";
    static final String KIND_SAVE = "save";
    static final String KIND_CREATE = "create";
    static final String KIND_FOLDER = "folder";

    private static final int REQUEST = 1;

    /** Starts target for a result; the answer goes to FunkeFiles.onResult with the request id. */
    static void start(Context context, int id, String kind, Intent target, Bundle extras) {
        Intent intent = new Intent(context, FunkeRequestActivity.class);
        intent.putExtra(EXTRA_TARGET, target);
        intent.putExtra(EXTRA_ID, id);
        intent.putExtra(EXTRA_KIND, kind);
        if (extras != null) intent.putExtras(extras);
        if (!(context instanceof Activity)) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        context.startActivity(intent);
    }

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        if (state != null) return; // recreated while the picker is open: the result still comes to this instance
        Intent target = getIntent().getParcelableExtra(EXTRA_TARGET);
        int id = getIntent().getIntExtra(EXTRA_ID, -1);
        if (target == null) {
            finish();
            return;
        }
        try {
            startActivityForResult(target, REQUEST);
        } catch (ActivityNotFoundException | SecurityException e) {
            Log.w("Funke", "No app handles " + target.getAction() + ": " + e);
            FunkeRequests.fail(id, "noApp");
            finish();
        }
    }

    @Override protected void onActivityResult(int requestCode, final int resultCode, final Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode != REQUEST) return;
        final Intent request = getIntent();
        final Context context = getApplicationContext();
        // Copying picked files and scaling photos can take a while; the game hears back on its own thread anyway.
        new Thread(new Runnable() { @Override public void run() {
            FunkeFiles.onResult(context, request, resultCode, data);
        }}, "FunkeRequest").start();
        finish();
    }
}
