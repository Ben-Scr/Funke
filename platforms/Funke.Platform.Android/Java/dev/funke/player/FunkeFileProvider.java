package dev.funke.player;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.webkit.MimeTypeMap;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.util.List;

/**
 * Hands single files to other apps without androidx: shared copies (Share.File) and the camera's output file
 * (DeviceCamera.TakePhoto). Not exported; other apps only reach a URI the app granted them with an intent flag, and
 * only inside the two cache folders below.
 */
public final class FunkeFileProvider extends ContentProvider {
    static final String SHARE_FOLDER = "funke-share";
    static final String CAPTURE_FOLDER = "funke-capture";

    static String authority(Context context) {
        return context.getPackageName() + ".funke.files";
    }

    /** content:// URI for a file inside one of the provider's folders. */
    static Uri uriFor(Context context, String folder, File file) {
        File root = new File(context.getCacheDir(), folder);
        String relative = root.toURI().relativize(file.toURI()).getPath();
        return new Uri.Builder().scheme("content").authority(authority(context))
            .appendPath(folder).appendEncodedPath(Uri.encode(relative, "/")).build();
    }

    @Override public boolean onCreate() {
        return true;
    }

    private File fileFor(Uri uri) throws FileNotFoundException {
        Context context = getContext();
        List<String> segments = uri.getPathSegments();
        if (context == null || segments.size() < 2) throw new FileNotFoundException(uri.toString());
        String folder = segments.get(0);
        if (!SHARE_FOLDER.equals(folder) && !CAPTURE_FOLDER.equals(folder)) throw new FileNotFoundException(uri.toString());
        try {
            File root = new File(context.getCacheDir(), folder).getCanonicalFile();
            File file = new File(root, uri.getPath().substring(folder.length() + 2)).getCanonicalFile();
            // "..": nothing outside the folder is served.
            if (!file.getPath().startsWith(root.getPath() + File.separator)) throw new FileNotFoundException(uri.toString());
            return file;
        } catch (IOException e) {
            throw new FileNotFoundException(uri.toString());
        }
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        File file = fileFor(uri);
        int flags = ParcelFileDescriptor.parseMode(mode);
        if ((flags & ParcelFileDescriptor.MODE_WRITE_ONLY) != 0 || (flags & ParcelFileDescriptor.MODE_READ_WRITE) != 0) {
            File parent = file.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs()) throw new FileNotFoundException(uri.toString());
        }
        return ParcelFileDescriptor.open(file, flags);
    }

    @Override public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        File file;
        try { file = fileFor(uri); } catch (FileNotFoundException e) { return null; }
        String[] columns = projection != null ? projection : new String[] { OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE };
        MatrixCursor cursor = new MatrixCursor(columns, 1);
        Object[] row = new Object[columns.length];
        for (int i = 0; i < columns.length; i++) {
            if (OpenableColumns.DISPLAY_NAME.equals(columns[i])) row[i] = file.getName();
            else if (OpenableColumns.SIZE.equals(columns[i])) row[i] = file.length();
        }
        cursor.addRow(row);
        return cursor;
    }

    @Override public String getType(Uri uri) {
        return mimeTypeFor(uri.getLastPathSegment());
    }

    static String mimeTypeFor(String name) {
        int dot = name != null ? name.lastIndexOf('.') : -1;
        String type = dot >= 0 ? MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substring(dot + 1).toLowerCase(java.util.Locale.ROOT)) : null;
        return type != null ? type : "application/octet-stream";
    }

    @Override public Uri insert(Uri uri, ContentValues values) {
        throw new UnsupportedOperationException("FunkeFileProvider is read/write by URI only");
    }

    @Override public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
