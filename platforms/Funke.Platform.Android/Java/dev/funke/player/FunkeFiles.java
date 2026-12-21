package dev.funke.player;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Matrix;
import android.media.ExifInterface;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.provider.DocumentsContract;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * C# FilePicker and DeviceCamera. Picked files are copied into the app's cache (the system only lends access to the
 * originals), and photos are taken by the phone's camera app into a cache file; C# gets plain file paths either way.
 * Copies older than a day are deleted at the next request, so apps keep what they need somewhere else.
 *
 * C# SavedDocument and PickedFolder work on the documents themselves: createDocument and pickFolder keep a persisted
 * permission for the content URI the user chose, and the synchronous document and folder calls copy between it and a
 * file C# reads or writes.
 *
 * Automation: when the app's external files folder holds funke-file-dialog-response.txt ("cancel", or file paths
 * separated by '|'), every picker answers from it without showing anything, with file: URIs in place of documents.
 * Only the app itself and adb can write that folder.
 */
public final class FunkeFiles {
    private static final String TAG = "Funke";
    static final String PICK_FOLDER = "funke-picked";
    private static final String EXTRA_PATH = "dev.funke.request.path";
    private static final String EXTRA_MAX_SIZE = "dev.funke.request.maxSize";

    private FunkeFiles() {}

    /** "&lt;id&gt;\n{"mimeTypes": [...], "multiple": bool, "images": bool}" -> "ok" once the picker is starting. */
    public static String pick(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        boolean multiple = request.args.optBoolean("multiple");
        JSONArray types = request.args.optJSONArray("mimeTypes");
        String[] mimeTypes = new String[types != null ? types.length() : 0];
        for (int i = 0; i < mimeTypes.length; i++) mimeTypes[i] = types.optString(i, "*/*");

        Intent intent;
        if (request.args.optBoolean("images") && Build.VERSION.SDK_INT >= 33) {
            // The system photo picker: no storage permission, and the user picks from their gallery.
            intent = new Intent(MediaStore.ACTION_PICK_IMAGES);
            if (multiple) intent.putExtra(MediaStore.EXTRA_PICK_IMAGES_MAX, MediaStore.getPickImagesMaxLimit());
        } else {
            intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            intent.addCategory(Intent.CATEGORY_OPENABLE);
            if (request.args.optBoolean("images") && mimeTypes.length == 0) mimeTypes = new String[] { "image/*" };
            intent.setType(mimeTypes.length == 1 ? mimeTypes[0] : "*/*");
            if (mimeTypes.length > 1) intent.putExtra(Intent.EXTRA_MIME_TYPES, mimeTypes);
            intent.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, multiple);
        }
        launch(activity, request.id, FunkeRequestActivity.KIND_PICK, intent, null);
        return "ok";
    }

    /**
     * C# FileDialog.SaveFile: "&lt;id&gt;\n{"source": path, "name": str, "mime": str}" -> "ok" once the system's save
     * screen is starting. The staged source file is copied into the document the user creates.
     */
    public static String save(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        String source = request.args.optString("source", "");
        if (source.isEmpty() || !new File(source).isFile()) return "error:noSource";
        String mime = request.args.optString("mime", "");
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(mime.isEmpty() ? "application/octet-stream" : mime);
        intent.putExtra(Intent.EXTRA_TITLE, FunkeRequests.safeName(request.args.optString("name", ""), "file"));
        Bundle extras = new Bundle();
        extras.putString(EXTRA_PATH, source);
        launch(activity, request.id, FunkeRequestActivity.KIND_SAVE, intent, extras);
        return "ok";
    }

    /**
     * C# FileDialog.SaveDocument: "&lt;id&gt;\n{"name": str, "mime": str}" -> "ok" once the system's save screen is
     * starting. Answers {"uri", "name"}; the app keeps write access to the new (empty) document across restarts.
     */
    public static String createDocument(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        String mime = request.args.optString("mime", "");
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(mime.isEmpty() ? "application/octet-stream" : mime);
        intent.putExtra(Intent.EXTRA_TITLE, FunkeRequests.safeName(request.args.optString("name", ""), "file"));
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
            | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        launch(activity, request.id, FunkeRequestActivity.KIND_CREATE, intent, null);
        return "ok";
    }

    /**
     * C# FileDialog.PickFolderAccess: "&lt;id&gt;\n{}" -> "ok" once the system's folder picker is starting. Answers
     * {"tree", "name"}; the app keeps read and write access to the folder across restarts.
     */
    public static String pickFolder(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT_TREE);
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION
            | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
        launch(activity, request.id, FunkeRequestActivity.KIND_FOLDER, intent, null);
        return "ok";
    }

    // ── Synchronous document and folder calls (C# SavedDocument, PickedFolder) ─────
    // Argument and answer are JSON; answers carry "status": "ok", "missing" or "error" with a "message".

    /** {"uri", "source"}: replaces the document's content with the source file. */
    public static String documentWrite(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            Uri uri = Uri.parse(args.getString("uri"));
            try (InputStream in = new FileInputStream(args.getString("source"))) {
                writeDocument(context.getContentResolver(), uri, in);
            }
            return FunkeRequests.status("ok");
        }});
    }

    /** {"uri", "target"}: copies the document's content into the target file. */
    public static String documentRead(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            Uri uri = Uri.parse(args.getString("uri"));
            try (InputStream in = context.getContentResolver().openInputStream(uri)) {
                if (in == null) return FunkeRequests.status("missing");
                FunkeShare.copy(in, new File(args.getString("target")));
            }
            return FunkeRequests.status("ok");
        }});
    }

    /** {"uri"}: {"name"} while the app still has access to the document, else "missing". */
    public static String documentInfo(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            Uri uri = Uri.parse(args.getString("uri"));
            if (isFile(uri)) {
                File file = new File(uri.getPath());
                return named(file.isFile() ? "ok" : "missing", file.getName());
            }
            if (!hasPersistedAccess(context, uri)) return FunkeRequests.status("missing");
            String name = displayName(context.getContentResolver(), uri);
            return name != null ? named("ok", name) : FunkeRequests.status("missing");
        }});
    }

    /** {"tree"}: {"name"} while the app still has access to the folder, else "missing". */
    public static String folderInfo(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            Uri tree = Uri.parse(args.getString("tree"));
            if (isFile(tree)) {
                File folder = new File(tree.getPath());
                return named(folder.isDirectory() ? "ok" : "missing", folder.getName());
            }
            if (!hasPersistedAccess(context, tree)) return FunkeRequests.status("missing");
            String name = displayName(context.getContentResolver(), folderDocument(tree));
            return name != null ? named("ok", name) : FunkeRequests.status("missing");
        }});
    }

    /** {"tree"}: {"files": [{"name", "size", "mime"}]}, the files directly in the folder (no subfolders). */
    public static String folderList(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            Uri tree = Uri.parse(args.getString("tree"));
            JSONArray files = new JSONArray();
            if (isFile(tree)) {
                File[] entries = new File(tree.getPath()).listFiles();
                if (entries == null) return FunkeRequests.status("missing");
                for (File entry : entries) {
                    if (entry.isFile()) files.put(fileEntry(entry.getName(), entry.length(), FunkeFileProvider.mimeTypeFor(entry.getName())));
                }
            } else {
                Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
                try (Cursor cursor = context.getContentResolver().query(children, CHILD_COLUMNS, null, null, null)) {
                    if (cursor == null) return FunkeRequests.status("missing");
                    while (cursor.moveToNext()) {
                        if (DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(2)) || cursor.isNull(1)) continue;
                        files.put(fileEntry(cursor.getString(1), cursor.isNull(3) ? 0 : cursor.getLong(3), cursor.getString(2)));
                    }
                }
            }
            JSONObject result = FunkeRequests.status("ok");
            result.put("files", files);
            return result;
        }});
    }

    /** {"tree", "name", "target"}: copies the named file into the target file, or "missing". */
    public static String folderRead(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            Uri tree = Uri.parse(args.getString("tree"));
            Uri file = child(context.getContentResolver(), tree, checkedName(args));
            if (file == null) return FunkeRequests.status("missing");
            try (InputStream in = context.getContentResolver().openInputStream(file)) {
                if (in == null) return FunkeRequests.status("missing");
                FunkeShare.copy(in, new File(args.getString("target")));
            }
            return FunkeRequests.status("ok");
        }});
    }

    /** {"tree", "name", "source", "mime"}: creates or replaces the named file with the source file's content. */
    public static String folderWrite(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            ContentResolver resolver = context.getContentResolver();
            Uri tree = Uri.parse(args.getString("tree"));
            String name = checkedName(args);
            Uri file = child(resolver, tree, name);
            if (file == null) {
                if (isFile(tree)) {
                    file = Uri.fromFile(new File(tree.getPath(), name));
                } else {
                    String mime = args.optString("mime", "");
                    file = DocumentsContract.createDocument(resolver, folderDocument(tree),
                        mime.isEmpty() ? FunkeFileProvider.mimeTypeFor(name) : mime, name);
                    if (file == null) throw new IOException("cannot create " + name);
                }
            }
            try (InputStream in = new FileInputStream(args.getString("source"))) {
                writeDocument(resolver, file, in);
            }
            return FunkeRequests.status("ok");
        }});
    }

    /** {"tree", "name"}: deletes the named file; "missing" when there is none. */
    public static String folderDelete(String argument) {
        return run(argument, new Op() { @Override public JSONObject apply(Context context, JSONObject args) throws Exception {
            ContentResolver resolver = context.getContentResolver();
            Uri file = child(resolver, Uri.parse(args.getString("tree")), checkedName(args));
            if (file == null) return FunkeRequests.status("missing");
            boolean deleted = isFile(file) ? new File(file.getPath()).delete() : DocumentsContract.deleteDocument(resolver, file);
            return deleted ? FunkeRequests.status("ok") : error("cannot delete");
        }});
    }

    private interface Op {
        JSONObject apply(Context context, JSONObject args) throws Exception;
    }

    private static final String[] CHILD_COLUMNS = {
        DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME,
        DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.COLUMN_SIZE };

    private static String run(String argument, Op op) {
        Activity activity = FunkeBridge.getActivity();
        if (activity == null) return error("noActivity").toString();
        try {
            JSONObject args = new JSONObject(argument != null ? argument : "{}");
            return op.apply(activity.getApplicationContext(), args).toString();
        } catch (Exception e) {
            Log.w(TAG, "Document access: " + e);
            return error(e.toString()).toString();
        }
    }

    private static JSONObject error(String message) {
        JSONObject result = FunkeRequests.status("error");
        try { result.put("message", message); } catch (JSONException ignored) {}
        return result;
    }

    private static JSONObject named(String status, String name) throws JSONException {
        JSONObject result = FunkeRequests.status(status);
        result.put("name", name);
        return result;
    }

    private static JSONObject fileEntry(String name, long size, String mime) throws JSONException {
        JSONObject file = new JSONObject();
        file.put("name", name);
        file.put("size", size);
        file.put("mime", mime != null ? mime : "application/octet-stream");
        return file;
    }

    private static boolean isFile(Uri uri) {
        return ContentResolver.SCHEME_FILE.equals(uri.getScheme());
    }

    /** A plain file name: no folders, nothing hidden by the picker's own rules. */
    private static String checkedName(JSONObject args) throws IOException {
        String name = args.optString("name", "");
        if (name.isEmpty() || name.equals(".") || name.equals("..") || name.indexOf('/') >= 0 || name.indexOf('\\') >= 0)
            throw new IOException("bad file name '" + name + "'");
        return name;
    }

    private static Uri folderDocument(Uri tree) {
        return DocumentsContract.buildDocumentUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
    }

    /** The document for a file directly in the folder; null when there is none. */
    private static Uri child(ContentResolver resolver, Uri tree, String name) {
        if (isFile(tree)) {
            File file = new File(tree.getPath(), name);
            return file.isFile() ? Uri.fromFile(file) : null;
        }
        Uri children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, DocumentsContract.getTreeDocumentId(tree));
        try (Cursor cursor = resolver.query(children, CHILD_COLUMNS, null, null, null)) {
            while (cursor != null && cursor.moveToNext()) {
                if (name.equals(cursor.getString(1)) && !DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(2)))
                    return DocumentsContract.buildDocumentUriUsingTree(tree, cursor.getString(0));
            }
        }
        return null;
    }

    private static String displayName(ContentResolver resolver, Uri uri) {
        try (Cursor cursor = resolver.query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) return cursor.getString(0);
        } catch (RuntimeException e) {
            Log.w(TAG, "No name for " + uri + ": " + e);
        }
        return null;
    }

    private static boolean hasPersistedAccess(Context context, Uri uri) {
        for (android.content.UriPermission permission : context.getContentResolver().getPersistedUriPermissions()) {
            if (permission.getUri().equals(uri) && permission.isWritePermission()) return true;
        }
        return false;
    }

    /** Truncates and rewrites; some providers only know "w", which truncates as well. */
    private static void writeDocument(ContentResolver resolver, Uri uri, InputStream in) throws IOException {
        OutputStream out;
        try {
            out = resolver.openOutputStream(uri, "wt");
        } catch (IllegalArgumentException | UnsupportedOperationException | java.io.FileNotFoundException e) {
            out = resolver.openOutputStream(uri, "w");
        }
        if (out == null) throw new IOException("cannot write " + uri);
        try (OutputStream target = out) {
            byte[] buffer = new byte[64 * 1024];
            for (int read; (read = in.read(buffer)) > 0; ) target.write(buffer, 0, read);
        }
    }

    private static void persist(ContentResolver resolver, Uri uri, Intent data) {
        if (isFile(uri)) return;
        int flags = data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        try {
            resolver.takePersistableUriPermission(uri, flags != 0 ? flags
                : Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
        } catch (SecurityException e) {
            Log.w(TAG, "No lasting access to " + uri + ": " + e);
        }
    }

    // ── Starting pickers, or answering them from the automation file ─────

    static final String RESPONSE_FILE = "funke-file-dialog-response.txt";

    private static void launch(Activity activity, final int id, final String kind, Intent target, Bundle extras) {
        final String scripted = scriptedResponse(activity);
        if (scripted == null) {
            FunkeRequestActivity.start(activity, id, kind, target, extras);
            return;
        }
        Log.i(TAG, "File dialog " + id + " (" + kind + ") answered by " + RESPONSE_FILE + ": " + scripted);
        final Context context = activity.getApplicationContext();
        final Intent request = new Intent();
        request.putExtra(FunkeRequestActivity.EXTRA_ID, id);
        request.putExtra(FunkeRequestActivity.EXTRA_KIND, kind);
        if (extras != null) request.putExtras(extras);
        new Thread(new Runnable() { @Override public void run() {
            Intent data = null;
            if (!scripted.equals("cancel") && !scripted.isEmpty()) {
                data = new Intent();
                String[] paths = scripted.split("\\|");
                data.setData(Uri.fromFile(new File(paths[0])));
                if (paths.length > 1 && FunkeRequestActivity.KIND_PICK.equals(kind)) {
                    ClipData clip = ClipData.newRawUri("picked", Uri.fromFile(new File(paths[0])));
                    for (int i = 1; i < paths.length; i++) clip.addItem(new ClipData.Item(Uri.fromFile(new File(paths[i]))));
                    data.setClipData(clip);
                }
            }
            onResult(context, request, data != null ? Activity.RESULT_OK : Activity.RESULT_CANCELED, data);
        }}, "FunkeRequest").start();
    }

    private static String scriptedResponse(Context context) {
        File folder = context.getExternalFilesDir(null);
        File file = folder != null ? new File(folder, RESPONSE_FILE) : null;
        if (file == null || !file.isFile()) return null;
        try (InputStream in = new FileInputStream(file)) {
            byte[] bytes = new byte[(int)Math.min(file.length(), 64 * 1024)];
            int length = 0;
            for (int read; length < bytes.length && (read = in.read(bytes, length, bytes.length - length)) > 0; ) length += read;
            return new String(bytes, 0, length, "UTF-8").trim();
        } catch (IOException e) {
            Log.w(TAG, "Cannot read " + file + ": " + e);
            return null;
        }
    }

    /** "&lt;id&gt;\n{"maxSize": int}" -> "ok" once the camera app is starting. */
    public static String takePhoto(String argument) {
        FunkeRequests.Request request = FunkeRequests.parse(argument);
        Activity activity = FunkeBridge.getActivity();
        if (request == null) return "error:arguments";
        if (activity == null) return "error:noActivity";
        File folder = new File(activity.getCacheDir(), FunkeFileProvider.CAPTURE_FOLDER);
        FunkeRequests.pruneOlderThanADay(folder);
        if (!folder.isDirectory() && !folder.mkdirs()) return "error:storage";
        File photo = new File(folder, "photo-" + System.currentTimeMillis() + "-" + request.id + ".jpg");
        Uri uri = FunkeFileProvider.uriFor(activity, FunkeFileProvider.CAPTURE_FOLDER, photo);

        Intent intent = new Intent(MediaStore.ACTION_IMAGE_CAPTURE);
        intent.putExtra(MediaStore.EXTRA_OUTPUT, uri);
        intent.setClipData(ClipData.newRawUri(photo.getName(), uri));
        intent.addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_READ_URI_PERMISSION);
        Bundle extras = new Bundle();
        extras.putString(EXTRA_PATH, photo.getAbsolutePath());
        extras.putInt(EXTRA_MAX_SIZE, request.args.optInt("maxSize", 0));
        FunkeRequestActivity.start(activity, request.id, FunkeRequestActivity.KIND_PHOTO, intent, extras);
        return "ok";
    }

    /** FunkeRequestActivity's result, on a worker thread. */
    static void onResult(Context context, Intent request, int resultCode, Intent data) {
        int id = request.getIntExtra(FunkeRequestActivity.EXTRA_ID, -1);
        try {
            String kind = request.getStringExtra(FunkeRequestActivity.EXTRA_KIND);
            if (FunkeRequestActivity.KIND_CREATE.equals(kind) || FunkeRequestActivity.KIND_FOLDER.equals(kind)) {
                Uri uri = resultCode == Activity.RESULT_OK && data != null ? data.getData() : null;
                if (uri == null) {
                    FunkeRequests.finish(id, "canceled");
                    return;
                }
                ContentResolver resolver = context.getContentResolver();
                persist(resolver, uri, data);
                boolean folder = FunkeRequestActivity.KIND_FOLDER.equals(kind);
                String name = isFile(uri) ? new File(uri.getPath()).getName()
                    : displayName(resolver, folder ? folderDocument(uri) : uri);
                if (folder && isFile(uri) && !new File(uri.getPath()).isDirectory()) throw new IOException("not a folder: " + uri);
                if (!folder && isFile(uri)) {
                    // The system's save screen creates the (empty) document; the automation answer does the same.
                    File file = new File(uri.getPath());
                    if (!file.isFile() && !file.createNewFile()) throw new IOException("cannot create " + file);
                }
                JSONObject result = FunkeRequests.status("ok");
                result.put(folder ? "tree" : "uri", uri.toString());
                result.put("name", name != null ? name : uri.getLastPathSegment());
                FunkeRequests.finish(id, result);
                return;
            }
            if (FunkeRequestActivity.KIND_SAVE.equals(request.getStringExtra(FunkeRequestActivity.EXTRA_KIND))) {
                Uri target = resultCode == Activity.RESULT_OK && data != null ? data.getData() : null;
                if (target == null) {
                    FunkeRequests.finish(id, "canceled");
                    return;
                }
                ContentResolver resolver = context.getContentResolver();
                File source = new File(request.getStringExtra(EXTRA_PATH));
                try (InputStream in = new java.io.FileInputStream(source); OutputStream out = resolver.openOutputStream(target, "wt")) {
                    if (out == null) throw new IOException("cannot write " + target);
                    byte[] buffer = new byte[64 * 1024];
                    for (int read; (read = in.read(buffer)) > 0; ) out.write(buffer, 0, read);
                }
                String name = null;
                try (Cursor cursor = resolver.query(target, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
                    if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) name = cursor.getString(0);
                }
                JSONObject result = FunkeRequests.status("ok");
                result.put("name", name != null ? name : target.getLastPathSegment());
                result.put("uri", target.toString());
                FunkeRequests.finish(id, result);
                return;
            }
            if (FunkeRequestActivity.KIND_PHOTO.equals(request.getStringExtra(FunkeRequestActivity.EXTRA_KIND))) {
                File photo = new File(request.getStringExtra(EXTRA_PATH));
                if (resultCode != Activity.RESULT_OK || !photo.isFile() || photo.length() == 0) {
                    if (photo.isFile() && !photo.delete()) Log.w(TAG, "Could not delete " + photo);
                    FunkeRequests.finish(id, "canceled");
                    return;
                }
                int[] size = normalizePhoto(photo, request.getIntExtra(EXTRA_MAX_SIZE, 0));
                JSONObject result = FunkeRequests.status("ok");
                result.put("path", photo.getAbsolutePath());
                result.put("width", size[0]);
                result.put("height", size[1]);
                FunkeRequests.finish(id, result);
                return;
            }
            List<Uri> uris = new ArrayList<>();
            if (resultCode == Activity.RESULT_OK && data != null) {
                ClipData clip = data.getClipData();
                if (clip != null) for (int i = 0; i < clip.getItemCount(); i++) uris.add(clip.getItemAt(i).getUri());
                else if (data.getData() != null) uris.add(data.getData());
            }
            if (uris.isEmpty()) {
                FunkeRequests.finish(id, "canceled");
                return;
            }
            File root = new File(context.getCacheDir(), PICK_FOLDER);
            FunkeRequests.pruneOlderThanADay(root);
            File folder = new File(root, System.currentTimeMillis() + "-" + id);
            JSONArray files = new JSONArray();
            ContentResolver resolver = context.getContentResolver();
            for (int i = 0; i < uris.size(); i++) files.put(copyPicked(resolver, uris.get(i), folder, i));
            JSONObject result = FunkeRequests.status("ok");
            result.put("files", files);
            FunkeRequests.finish(id, result);
        } catch (IOException | JSONException | RuntimeException e) {
            Log.w(TAG, "Picker result: " + e);
            FunkeRequests.fail(id, e.toString());
        }
    }

    private static JSONObject copyPicked(ContentResolver resolver, Uri uri, File folder, int index) throws IOException, JSONException {
        String name = null;
        try (Cursor cursor = resolver.query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (cursor != null && cursor.moveToFirst() && !cursor.isNull(0)) name = cursor.getString(0);
        }
        if (name == null && isFile(uri)) name = uri.getLastPathSegment();
        String mime = resolver.getType(uri);
        File folderForFile = new File(folder, Integer.toString(index));
        if (!folderForFile.isDirectory() && !folderForFile.mkdirs()) throw new IOException("cannot create " + folderForFile);
        File target = new File(folderForFile, FunkeRequests.safeName(name, "file-" + index));
        long size;
        try (InputStream in = resolver.openInputStream(uri)) {
            if (in == null) throw new IOException("cannot open " + uri);
            size = FunkeShare.copy(in, target);
        }
        JSONObject file = new JSONObject();
        file.put("path", target.getAbsolutePath());
        file.put("name", name != null ? name : target.getName());
        file.put("mime", mime != null ? mime : FunkeFileProvider.mimeTypeFor(target.getName()));
        file.put("size", size);
        return file;
    }

    /** Applies the EXIF rotation and scales the longer side down to maxSize (0 = keep), rewriting the JPEG in place. */
    static int[] normalizePhoto(File photo, int maxSize) throws IOException {
        int rotation = 0;
        try {
            switch (new ExifInterface(photo.getAbsolutePath()).getAttributeInt(ExifInterface.TAG_ORIENTATION, ExifInterface.ORIENTATION_NORMAL)) {
                case ExifInterface.ORIENTATION_ROTATE_90:  rotation = 90; break;
                case ExifInterface.ORIENTATION_ROTATE_180: rotation = 180; break;
                case ExifInterface.ORIENTATION_ROTATE_270: rotation = 270; break;
                default: break;
            }
        } catch (IOException e) {
            Log.w(TAG, "No EXIF in " + photo + ": " + e);
        }
        BitmapFactory.Options bounds = new BitmapFactory.Options();
        bounds.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(photo.getAbsolutePath(), bounds);
        int width = bounds.outWidth, height = bounds.outHeight;
        if (width <= 0 || height <= 0) throw new IOException("not an image: " + photo);
        boolean scale = maxSize > 0 && Math.max(width, height) > maxSize;
        if (!scale && rotation == 0) return rotation % 180 == 0 ? new int[] { width, height } : new int[] { height, width };

        BitmapFactory.Options options = new BitmapFactory.Options();
        options.inSampleSize = 1;
        if (scale) while (Math.max(width, height) / (options.inSampleSize * 2) >= maxSize) options.inSampleSize *= 2;
        Bitmap bitmap = BitmapFactory.decodeFile(photo.getAbsolutePath(), options);
        if (bitmap == null) throw new IOException("cannot decode " + photo);
        Matrix matrix = new Matrix();
        float factor = scale ? Math.min(1f, maxSize / (float)Math.max(bitmap.getWidth(), bitmap.getHeight())) : 1f;
        matrix.postScale(factor, factor);
        matrix.postRotate(rotation);
        Bitmap result = Bitmap.createBitmap(bitmap, 0, 0, bitmap.getWidth(), bitmap.getHeight(), matrix, true);
        try (OutputStream out = new FileOutputStream(photo)) {
            result.compress(Bitmap.CompressFormat.JPEG, 90, out);
        }
        int[] size = { result.getWidth(), result.getHeight() };
        if (result != bitmap) result.recycle();
        bitmap.recycle();
        return size;
    }
}
