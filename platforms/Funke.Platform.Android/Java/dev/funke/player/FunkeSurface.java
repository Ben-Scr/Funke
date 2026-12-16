package dev.funke.player;

import android.content.Context;
import android.graphics.Insets;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

/**
 * SDL counts the back-gesture zones at the left and right edge as unsafe, which squeezed full-width UI by ~150 px
 * on gesture-navigation phones. Only bars and the camera cutout actually cover content, so report just those.
 */
public class FunkeSurface extends SDLSurface {
    private FunkeAccessibility reader;

    void updateAccessibility(long session, byte[] snapshot) {
        if (reader == null && snapshot.length > 0) reader = new FunkeAccessibility(this);
        if (reader == null) return;
        reader.update(session, snapshot);
        if (snapshot.length == 0) reader = null;
    }

    @Override public android.view.accessibility.AccessibilityNodeProvider getAccessibilityNodeProvider() {
        return reader != null ? reader : super.getAccessibilityNodeProvider();
    }

    @Override public boolean dispatchHoverEvent(android.view.MotionEvent event) {
        return (reader != null && reader.hover(event)) || super.dispatchHoverEvent(event);
    }

    public FunkeSurface(Context context) {
        super(context);
    }

    @Override
    public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
        WindowInsets result = super.onApplyWindowInsets(v, insets);
        if (Build.VERSION.SDK_INT >= 30) {
            Insets visible = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            SDLActivity.onNativeInsetsChanged(visible.left, visible.right, visible.top, visible.bottom);
        }
        return result;
    }
}
