package dev.funke.player;

import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Rect;
import android.util.Log;
import android.view.ActionMode;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;

import java.nio.charset.StandardCharsets;

import org.libsdl.app.FunkeTextEdit;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

/** Loads the Mono runtime, when the game ships one, before libmain.so, which links against it. */
public class FunkeActivity extends SDLActivity {
    @Override protected void onCreate(android.os.Bundle state) {
        super.onCreate(state);
        FunkeNotifications.onActivityIntent(getIntent());
        FunkeDeepLinks.onActivityIntent(getIntent());
        if (mLayout == null) return;
        mTextEdit = new FunkeTextEdit(this);
        mTextEdit.setVisibility(View.GONE);
        mLayout.addView(mTextEdit, 0, 0);
        addLaunchCover();
    }

    // The game surface stays black until the engine presents, which would flash between Android's launch screen
    // and the splash. A view in the launch colour (the builder's funke_launch_background) covers it until then.
    private static volatile boolean sFramesPresented;
    private View mLaunchCover;

    private void addLaunchCover() {
        if (sFramesPresented) return;
        int id = getResources().getIdentifier("funke_launch_background", "color", getPackageName());
        if (id == 0) return;
        mLaunchCover = new View(this);
        mLaunchCover.setBackgroundColor(getResources().getColor(id, getTheme()));
        mLayout.addView(mLaunchCover, new android.widget.RelativeLayout.LayoutParams(
            android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.MATCH_PARENT));
    }

    /** Called once from native code (Window::SwapBuffers) on the SDL main thread. */
    public void onFramesPresented() {
        sFramesPresented = true;
        runOnUiThread(new Runnable() { @Override public void run() {
            if (mLaunchCover == null) return;
            if (mLaunchCover.getParent() != null) mLayout.removeView(mLaunchCover);
            mLaunchCover = null;
        }});
    }

    // singleInstance: a notification tap or link while the game runs arrives here instead of onCreate.
    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        FunkeNotifications.onActivityIntent(intent);
        FunkeDeepLinks.onActivityIntent(intent);
    }

    // GeoLocation asks for precise and approximate location together, which SDL's one-permission requests cannot.
    @Override public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        if (requestCode == FunkeLocation.PERMISSION_REQUEST) {
            FunkeLocation.onPermissionResult(this);
            return;
        }
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
    }

    public void updateAccessibility(final long session, final byte[] snapshot) {
        runOnUiThread(new Runnable() { @Override public void run() {
            if (mSurface instanceof FunkeSurface) ((FunkeSurface)mSurface).updateAccessibility(session, snapshot);
        }});
    }

    public void setTextField(final long revision, final byte[] text, final int anchor, final int caret,
                             final int markStart, final int markEnd, final boolean trackComposition) {
        runOnUiThread(new Runnable() { @Override public void run() {
            if (mTextEdit instanceof FunkeTextEdit)
                ((FunkeTextEdit)mTextEdit).setField(revision, text, anchor, caret, markStart, markEnd, trackComposition);
        }});
    }

    @Override
    protected String[] getLibraries() {
        // A game with C# scripting switched off has no managed payload and no libmonosgen to load.
        boolean mono = true;
        try {
            String[] managed = getAssets().list("payload/managed");
            mono = managed != null && managed.length > 0;
        } catch (java.io.IOException e) {
            Log.w("Funke", "Could not list the managed payload; loading Mono", e);
        }
        return mono ? new String[] { "SDL3", "monosgen-2.0", "main" } : new String[] { "SDL3", "main" };
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new FunkeSurface(context);
    }

    public void moveKeyboardArea(final int x, final int y, final int width, final int height) {
        runOnUiThread(new Runnable() { @Override public void run() {
            if (mTextEdit == null || !mTextEdit.hasFocus()) return;
            final View anchor = mTextEdit;
            android.widget.RelativeLayout.LayoutParams params =
                new android.widget.RelativeLayout.LayoutParams(Math.max(1, width), Math.max(1, height));
            params.leftMargin = x;
            params.topMargin = y;
            anchor.setLayoutParams(params);
            anchor.post(new Runnable() { @Override public void run() {
                if (anchor.hasFocus()) anchor.requestRectangleOnScreen(new Rect(0, 0, width, height), true);
            }});
        }});
    }

    // Must match Platform::TextAction / TextActionFlags.
    private static final int TEXT_CUT = 1, TEXT_COPY = 2, TEXT_PASTE = 3, TEXT_SELECT_ALL = 4;
    private static native void nativeTextAction(int action);

    private ActionMode mTextActions;
    private final Rect mTextActionsRect = new Rect();

    /** Called from native code (Platform::ShowTextActions): the system's floating Cut / Copy / Paste toolbar. */
    public void showTextActions(final int x, final int y, final int width, final int height, final int flags) {
        // Plain Runnables: the player's javac step has no lambda support.
        runOnUiThread(new Runnable() { @Override public void run() {
            if (mTextActions != null) mTextActions.finish();
            mTextActionsRect.set(x, y, x + width, y + height);
            View anchor = mSurface;
            if (anchor == null) return;
            mTextActions = anchor.startActionMode(new ActionMode.Callback2() {
                @Override
                public boolean onCreateActionMode(ActionMode mode, Menu menu) {
                    // System strings, so the labels follow the phone's language.
                    if ((flags & 1) != 0) menu.add(Menu.NONE, TEXT_CUT, 0, android.R.string.cut);
                    if ((flags & 2) != 0) menu.add(Menu.NONE, TEXT_COPY, 1, android.R.string.copy);
                    if ((flags & 4) != 0) menu.add(Menu.NONE, TEXT_PASTE, 2, android.R.string.paste);
                    if ((flags & 8) != 0) menu.add(Menu.NONE, TEXT_SELECT_ALL, 3, android.R.string.selectAll);
                    return menu.size() > 0;
                }

                @Override
                public boolean onPrepareActionMode(ActionMode mode, Menu menu) {
                    return false;
                }

                @Override
                public boolean onActionItemClicked(ActionMode mode, MenuItem item) {
                    nativeTextAction(item.getItemId());
                    mode.finish();
                    return true;
                }

                @Override
                public void onDestroyActionMode(ActionMode mode) {
                    if (mTextActions == mode) mTextActions = null;
                }

                @Override
                public void onGetContentRect(ActionMode mode, View view, Rect outRect) {
                    outRect.set(mTextActionsRect);
                }
            }, ActionMode.TYPE_FLOATING);
        }});
    }

    /** Called from native code (Platform::HideTextActions). */
    public void hideTextActions() {
        runOnUiThread(new Runnable() { @Override public void run() {
            if (mTextActions != null) {
                mTextActions.finish();
                mTextActions = null;
            }
        }});
    }

    /** Called from native code (Platform::SetMediaNowPlaying). Strings arrive as UTF-8 bytes; argb may be null. */
    public void setMediaNowPlaying(byte[] title, byte[] artist, byte[] album, long durationMs, int[] argb, int width, int height) {
        Bitmap art = null;
        if (argb != null && width > 0 && height > 0 && argb.length >= width * height) {
            art = Bitmap.createBitmap(argb, width, height, Bitmap.Config.ARGB_8888);
        }
        FunkeAudioService.setNowPlaying(new String(title, StandardCharsets.UTF_8), new String(artist, StandardCharsets.UTF_8),
            new String(album, StandardCharsets.UTF_8), durationMs, art);
    }

    /** Called from native code (Platform::SetMediaPlaybackState). */
    public void setMediaPlaybackState(boolean playing, long positionMs) {
        FunkeAudioService.setPlaybackState(playing, positionMs);
    }

    /** Called from native code (Platform::SetBackgroundAudioService) on the SDL main thread. */
    public void setBackgroundAudio(boolean enabled) {
        Intent service = new Intent(this, FunkeAudioService.class);
        try {
            if (enabled) {
                startForegroundService(service);
            } else {
                stopService(service);
            }
        } catch (RuntimeException e) {
            // Undeclared service or a start the OS refuses (e.g. from the background): audio still plays while the process lives.
            Log.w("Funke", "Background audio service: " + e);
        }
    }
}
