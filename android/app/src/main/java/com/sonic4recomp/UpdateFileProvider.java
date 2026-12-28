package com.sonic4recomp;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;

import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;

/**
 * Minimal content provider: hands the verified APK to the system installer and the
 * diagnostic files to the share sheet. Serves only those two folders, by file name.
 */
public class UpdateFileProvider extends ContentProvider {
    static final String AUTHORITY = "com.sonic4recomp.updates";

    static Uri uriFor(File file) {
        return new Uri.Builder()
                .scheme("content")
                .authority(AUTHORITY)
                .appendPath(file.getName())
                .build();
    }

    @Override
    public boolean onCreate() {
        return true;
    }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        String name = uri.getLastPathSegment();
        if (name == null || name.contains("..") || name.contains("/")) {
            throw new FileNotFoundException("invalid file name");
        }
        Context context = getContext();
        File folder = name.endsWith(".apk")
                ? new File(context.getFilesDir(), "Launcher/Updates/downloads")
                : new File(context.getCacheDir(), "share");
        File file = new File(folder, name);
        if (!file.isFile()) throw new FileNotFoundException(name);
        return ParcelFileDescriptor.open(file, ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) {
        return mimeType(uri.getLastPathSegment());
    }

    static String mimeType(String name) {
        if (name != null && name.endsWith(".apk")) return "application/vnd.android.package-archive";
        if (name != null && name.endsWith(".zip")) return "application/zip";
        return "text/plain";
    }

    /** Receiving apps ask for the name and size of a shared file. */
    @Override
    public Cursor query(Uri uri, String[] projection, String selection, String[] selectionArgs, String sortOrder) {
        String name = uri.getLastPathSegment();
        MatrixCursor cursor = new MatrixCursor(
                new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE});
        try (ParcelFileDescriptor file = openFile(uri, "r")) {
            cursor.addRow(new Object[] {name, file.getStatSize()});
        } catch (IOException ignored) {
            return null;
        }
        return cursor;
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) {
        return null;
    }

    @Override
    public int delete(Uri uri, String selection, String[] selectionArgs) {
        return 0;
    }

    @Override
    public int update(Uri uri, ContentValues values, String selection, String[] selectionArgs) {
        return 0;
    }
}
