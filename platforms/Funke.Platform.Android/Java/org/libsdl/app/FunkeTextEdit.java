package org.libsdl.app;

import android.content.Context;
import android.text.Editable;
import android.text.Selection;
import android.view.KeyEvent;
import android.view.inputmethod.BaseInputConnection;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputMethodManager;
import java.nio.charset.StandardCharsets;

/** SDL's keyboard anchor with the focused Funke field as its surrounding text. */
public final class FunkeTextEdit extends SDLDummyEdit {
    private long revision;
    private String text = "";
    private int anchor, caret;
    private int composingStart = -1, composingEnd = -1;
    private boolean trackComposition;
    private FieldConnection connection;

    public FunkeTextEdit(Context context) { super(context); }

    private static native void nativeFieldEdit(long revision, byte[] text, int anchor, int caret, int start, int end, boolean submit);

    public void setField(long revision, byte[] bytes, int anchorBytes, int caretBytes, int markStart, int markEnd, boolean track) {
        this.revision = revision;
        trackComposition = track;
        text = new String(bytes, StandardCharsets.UTF_8);
        anchor = utf16Offset(bytes, anchorBytes);
        caret = utf16Offset(bytes, caretBytes);
        composingStart = markStart < 0 ? -1 : utf16Offset(bytes, markStart);
        composingEnd = markEnd < 0 ? -1 : utf16Offset(bytes, markEnd);
        connection = null;
        if (hasFocus()) keyboard().restartInput(this);
    }

    private InputMethodManager keyboard() {
        return (InputMethodManager)getContext().getSystemService(Context.INPUT_METHOD_SERVICE);
    }

    private static int utf16Offset(byte[] bytes, int index) {
        index = Math.max(0, Math.min(bytes.length, index));
        while (index < bytes.length && (bytes[index] & 0xc0) == 0x80) --index;
        return new String(bytes, 0, index, StandardCharsets.UTF_8).length();
    }

    private static int byteOffset(String value, int index) {
        if (index > 0 && index < value.length() && Character.isLowSurrogate(value.charAt(index))) --index;
        return value.substring(0, index).getBytes(StandardCharsets.UTF_8).length;
    }

    @Override public InputConnection onCreateInputConnection(EditorInfo attrs) {
        if (revision == 0) return super.onCreateInputConnection(attrs);
        if (connection != null) connection.publish();
        attrs.inputType = input_type;
        attrs.imeOptions = EditorInfo.IME_FLAG_NO_EXTRACT_UI | EditorInfo.IME_FLAG_NO_FULLSCREEN;
        if (trackComposition && (input_type & android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE) == 0)
            attrs.imeOptions |= EditorInfo.IME_ACTION_DONE;
        attrs.initialSelStart = anchor;
        attrs.initialSelEnd = caret;
        connection = new FieldConnection();
        ic = connection;
        return connection;
    }

    private final class FieldConnection extends BaseInputConnection implements Runnable {
        private int batchDepth;
        private boolean posted;

        FieldConnection() {
            super(FunkeTextEdit.this, true);
            Editable content = super.getEditable();
            content.replace(0, content.length(), text);
            Selection.setSelection(content, anchor, caret);
            if (composingStart >= 0 && composingEnd > composingStart) setComposingRegion(composingStart, composingEnd);
        }

        // Every mutation, including newer IME operations, goes through this editable.
        // Publish after the operation has set both selection spans and closed its batch.
        @Override public Editable getEditable() {
            if (connection == this && !posted && batchDepth == 0) {
                posted = true;
                post(this);
            }
            return super.getEditable();
        }
        @Override public boolean commitText(CharSequence value, int newCursorPosition) {
            if ("\n".contentEquals(value) && (input_type & android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE) == 0) {
                if (trackComposition) return performEditorAction(EditorInfo.IME_ACTION_DONE);
                if (!SDLActivity.onNativeSoftReturnKey()) performEditorAction(EditorInfo.IME_ACTION_DONE);
                return true;
            }
            return super.commitText(value, newCursorPosition);
        }

        @Override public boolean performEditorAction(int actionCode) {
            if (connection != this) return false;
            if (!trackComposition || (input_type & android.text.InputType.TYPE_TEXT_FLAG_MULTI_LINE) != 0)
                return super.performEditorAction(actionCode);
            finishComposingText();
            publish(true);
            return true;
        }

        // Delete keys from the keyboard edit this text directly. As engine Backspace presses they came back
        // through setField, and its restartInput ended the keyboard's key repeat after one character.
        @Override public boolean sendKeyEvent(KeyEvent event) {
            int code = event.getKeyCode();
            if (code != KeyEvent.KEYCODE_DEL && code != KeyEvent.KEYCODE_FORWARD_DEL) return super.sendKeyEvent(event);
            if (event.getAction() == KeyEvent.ACTION_DOWN) deleteAtCaret(code == KeyEvent.KEYCODE_DEL);
            return true;
        }

        private void deleteAtCaret(boolean backward) {
            beginBatchEdit();
            Editable content = getEditable();
            int start = Selection.getSelectionStart(content), end = Selection.getSelectionEnd(content);
            if (start >= 0 && end >= 0) {
                int from = Math.min(start, end), to = Math.max(start, end);
                if (from == to && backward && from > 0) from = Character.offsetByCodePoints(content, from, -1);
                else if (from == to && !backward && to < content.length()) to = Character.offsetByCodePoints(content, to, 1);
                if (from < to) content.delete(from, to);
            }
            endBatchEdit();
        }

        @Override public boolean beginBatchEdit() { ++batchDepth; return true; }
        @Override public boolean endBatchEdit() {
            if (batchDepth > 0 && --batchDepth == 0) publish();
            return batchDepth > 0;
        }
        @Override public void run() {
            posted = false;
            if (batchDepth == 0) publish();
        }

        void publish() { publish(false); }

        private void publish(boolean submit) {
            if (connection != this) return;
            Editable content = super.getEditable();
            int start = Selection.getSelectionStart(content), end = Selection.getSelectionEnd(content);
            if (start < 0 || end < 0) return;
            String value = content.toString();
            int compStart = getComposingSpanStart(content), compEnd = getComposingSpanEnd(content);
            boolean changed = start != anchor || end != caret || !value.equals(text);
            if (!submit && !changed && compStart == composingStart && compEnd == composingEnd) return;
            text = value;
            anchor = start;
            caret = end;
            composingStart = compStart;
            composingEnd = compEnd;
            keyboard().updateSelection(FunkeTextEdit.this, start, end, compStart, compEnd);
            boolean marked = compStart >= 0 && compEnd > compStart;
            nativeFieldEdit(revision, value.getBytes(StandardCharsets.UTF_8),
                byteOffset(value, start), byteOffset(value, end),
                marked ? byteOffset(value, compStart) : -1, marked ? byteOffset(value, compEnd) : -1, submit);
        }
    }
}
