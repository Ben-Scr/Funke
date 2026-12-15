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
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.util.Log;

import java.io.File;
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
        FunkeRequestActivity.start(activity, request.id, FunkeRequestActivity.KIND_PICK, intent, null);
        return "ok";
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
