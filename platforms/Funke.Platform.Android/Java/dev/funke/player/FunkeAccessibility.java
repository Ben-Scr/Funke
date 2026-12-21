package dev.funke.player;

import android.content.Context;
import android.graphics.Rect;
import android.os.Bundle;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import android.view.accessibility.AccessibilityNodeProvider;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.ArrayList;

/** TalkBack virtual descendants for the active screen canvas. Runs on the activity thread. */
final class FunkeAccessibility extends AccessibilityNodeProvider {
    private static native boolean nativeAction(long session, long id, int action);
    private static final String[] CLASSES = { "ViewGroup", "TextView", "ImageView", "Button", "CheckBox",
        "SeekBar", "ProgressBar", "EditText", "ScrollView", "GridView", "Spinner", "TextView" };
    private final View host;
    private final AccessibilityManager manager;
    private final SparseArray<Item> children = new SparseArray<>();
    private final ArrayList<Integer> order = new ArrayList<>();
    private final HashMap<Long,Integer> ids = new HashMap<>();
    private long session;
    private int next = 1, focused, hovered, input;

    private static String string(ByteBuffer data) {
        byte[] bytes = new byte[data.getInt()];
        data.get(bytes);
        return new String(bytes, StandardCharsets.UTF_8);
    }

    private static final class Item {
        final long key;
        final int role, state, actions;
        final String name, value;
        final Rect bounds;
        final float progress;
        final float[] polygon;
        Item(ByteBuffer data) {
            key = data.getLong();
            role = data.getInt();
            state = data.getInt();
            actions = data.getInt();
            float x = data.getFloat(), y = data.getFloat();
            bounds = new Rect(Math.round(x), Math.round(y), Math.round(x + data.getFloat()), Math.round(y + data.getFloat()));
            progress = data.getFloat();
            polygon = new float[data.getInt() * 2];
            for (int i = 0; i < polygon.length; ++i) polygon[i] = data.getFloat();
            name = string(data);
            value = string(data);
        }
        String type() { return role == 0 ? "android.view.ViewGroup" : "android.widget." + CLASSES[role]; }
        boolean contains(float x, float y) {
            if (polygon.length == 0) return bounds.contains((int)x, (int)y);
            boolean positive = false, negative = false;
            for (int i = 0, j = polygon.length - 2; i < polygon.length; j = i, i += 2) {
                float side = (polygon[i] - polygon[j]) * (y - polygon[j+1]) - (polygon[i+1] - polygon[j+1]) * (x - polygon[j]);
                positive |= side > 0;
                negative |= side < 0;
                if (positive && negative) return false;
            }
            return true;
        }
        int click() {
            if (role == 7) return actions & 1;
            if ((actions & 2) != 0) return 2;
            if ((actions & 64) != 0) return 64;
            return actions & 32;
        }
    }

    FunkeAccessibility(View view) {
        host = view;
        manager = (AccessibilityManager)view.getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
    }

    void update(long token, byte[] bytes) {
        if (token != session) {
            session = token;
            ids.clear();
            focused = hovered = input = 0;
        }
        int previous = input;
        input = 0;
        children.clear();
        order.clear();
        ByteBuffer data = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
        HashMap<Long,Integer> current = new HashMap<>();
        while (data.hasRemaining()) {
            Item item = new Item(data);
            Integer id = ids.get(item.key);
            if (id == null) id = next++;
            children.put(id, item);
            order.add(id);
            current.put(item.key, id);
            if ((item.state & 2) != 0) input = id;
        }
        ids.clear();
        ids.putAll(current);
        if (children.get(focused) == null) focused = 0;
        if (children.get(hovered) == null) hovered = 0;
        host.setImportantForAccessibility(children.size() == 0 ? View.IMPORTANT_FOR_ACCESSIBILITY_AUTO : View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        host.sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
        if (previous != input) send(input, AccessibilityEvent.TYPE_VIEW_FOCUSED);
    }

    @Override public AccessibilityNodeInfo createAccessibilityNodeInfo(int id) {
        if (id == HOST_VIEW_ID) {
            AccessibilityNodeInfo root = AccessibilityNodeInfo.obtain(host);
            host.onInitializeAccessibilityNodeInfo(root);
            for (int child : order) root.addChild(host, child);
            return root;
        }
        Item item = children.get(id);
        if (item == null) return null;
        AccessibilityNodeInfo node = AccessibilityNodeInfo.obtain(host, id);
        node.setParent(host);
        node.setPackageName(host.getContext().getPackageName());
        node.setClassName(item.type());
        node.setBoundsInParent(item.bounds);
        int[] location = new int[2];
        host.getLocationOnScreen(location);
        Rect rect = new Rect(item.bounds);
        rect.offset(location[0], location[1]);
        node.setBoundsInScreen(rect);
        node.setVisibleToUser(host.isShown() && (item.state & 256) == 0);
        node.setEnabled((item.state & 1) == 0);
        if (!item.name.isEmpty()) node.setContentDescription(item.name);
        // Links inside rich text: TalkBack reads the role description AndroidX uses ("Link").
        if (item.role == 11) node.getExtras().putCharSequence("AccessibilityNodeInfo.roleDescription", "Link");
        if (!item.value.isEmpty()) node.setText(item.value);
        node.setCheckable(item.role == 4);
        node.setChecked((item.state & 8) != 0);
        node.setEditable(item.role == 7 && (item.state & 5) == 0);
        node.setMultiLine((item.state & 32) != 0);
        node.setFocusable((item.actions & 1) != 0);
        node.setFocused(input == id);
        node.setAccessibilityFocused(focused == id);
        node.addAction(focused == id ? AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS : AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS);
        if (node.isFocusable()) node.addAction(AccessibilityNodeInfo.ACTION_FOCUS);
        if (item.click() != 0) {
            node.setClickable(true);
            node.addAction(AccessibilityNodeInfo.ACTION_CLICK);
        }
        if (item.role == 5 || item.role == 6)
            node.setRangeInfo(AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0, 1, item.progress));
        node.setScrollable((item.actions & 12) != 0);
        if ((item.actions & 4) != 0) node.addAction(AccessibilityNodeInfo.ACTION_SCROLL_FORWARD);
        if ((item.actions & 8) != 0) node.addAction(AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD);
        if ((item.actions & 16) != 0) node.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SHOW_ON_SCREEN);
        return node;
    }

    @Override public AccessibilityNodeInfo findFocus(int type) {
        return createAccessibilityNodeInfo(type == AccessibilityNodeInfo.FOCUS_ACCESSIBILITY ? focused : input);
    }

    @Override public boolean performAction(int id, int action, Bundle args) {
        if (id == HOST_VIEW_ID) return host.performAccessibilityAction(action, args);
        Item item = children.get(id);
        if (item == null) return false;
        switch (action) {
            case AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS:
                if (focused == id) return false;
                send(focused, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                focused = id;
                if ((item.state & 256) != 0) nativeAction(session, item.key, 16);
                send(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED);
                return true;
            case AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS:
                if (focused != id) return false;
                focused = 0;
                send(id, AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED);
                return true;
            case AccessibilityNodeInfo.ACTION_FOCUS: return nativeAction(session, item.key, 1);
            case AccessibilityNodeInfo.ACTION_CLICK:
                if (!nativeAction(session, item.key, item.click())) return false;
                send(id, AccessibilityEvent.TYPE_VIEW_CLICKED);
                return true;
            case AccessibilityNodeInfo.ACTION_SCROLL_FORWARD: return nativeAction(session, item.key, 4);
            case AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD: return nativeAction(session, item.key, 8);
            default: return action == AccessibilityNodeInfo.AccessibilityAction.ACTION_SHOW_ON_SCREEN.getId()
                && nativeAction(session, item.key, 16);
        }
    }

    private void send(int id, int type) {
        Item item = children.get(id);
        if (item == null || !manager.isEnabled() || host.getParent() == null) return;
        AccessibilityEvent event = AccessibilityEvent.obtain(type);
        event.setSource(host, id);
        event.setPackageName(host.getContext().getPackageName());
        event.setClassName(item.type());
        event.setContentDescription(item.name);
        if (!item.value.isEmpty()) event.getText().add(item.value);
        host.getParent().requestSendAccessibilityEvent(host, event);
    }

    boolean hover(MotionEvent event) {
        if (!manager.isTouchExplorationEnabled()) return false;
        int id = 0;
        if (event.getActionMasked() != MotionEvent.ACTION_HOVER_EXIT)
            for (int i = order.size() - 1; i >= 0; --i)
                if (children.get(order.get(i)).contains(event.getX(), event.getY())) { id = order.get(i); break; }
        if (hovered != id) {
            send(id, AccessibilityEvent.TYPE_VIEW_HOVER_ENTER);
            send(hovered, AccessibilityEvent.TYPE_VIEW_HOVER_EXIT);
            hovered = id;
        }
        return id != 0;
    }
}
