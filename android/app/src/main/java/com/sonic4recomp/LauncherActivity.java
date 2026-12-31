package com.sonic4recomp;

import android.app.AlertDialog;
import android.app.NativeActivity;
import android.content.ClipData;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.os.Process;
import android.provider.OpenableColumns;
import android.provider.Settings;
import android.text.InputType;
import android.view.Display;
import android.view.View;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.EditText;
import android.widget.FrameLayout;

import java.io.File;
import java.security.MessageDigest;

/**
 * Android host for the Rust launcher (libsonic4launcher.so, crate android/launcher).
 *
 * NativeActivity gives the Vulkan surface, input and lifecycle to Rust. This class only
 * opens system screens Rust cannot open by itself; Rust calls the package-private methods
 * below by name (launcher/src/platform/android.rs).
 */
public final class LauncherActivity extends NativeActivity {
    static {
        System.loadLibrary("sonic4launcher");
    }

    private static final int PICK_REQUEST = 100;
    /** Same order as PickKind in launcher/src/platform/mod.rs. */
    private static final int PICK_SAVE_DIAGNOSTICS = 5;

    private ControllerProbe controllers;

    private static native void nativeOnDocument(int kind, int fd, String nameOrError);
    private static native void nativeOnInsets(int left, int top, int right, int bottom);
    static native void nativeOnBack();
    private static native void nativeOnText(String id, String value);
    private static native void nativeOnFatalClosed();
    static native void nativeOnPadConnected(int id, String name, String descriptor, int vendor, int product);
    static native void nativeOnPadRemoved(int id);
    static native void nativeOnPadState(int id, int buttons, float lx, float ly,
                                        float rx, float ry, float lt, float rt);

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        controllers = new ControllerProbe(this);
        drawBehindSystemBars();
    }

    @Override
    protected void onDestroy() {
        // The Rust event loop can exist once per process and NativeActivity would wait for
        // it forever. Settings are written when they change, so nothing is lost; if Android
        // is recreating the activity it starts a new process.
        Process.killProcess(Process.myPid());
    }

    private void drawBehindSystemBars() {
        Window window = getWindow();
        WindowManager.LayoutParams attrs = window.getAttributes();
        attrs.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        window.setAttributes(attrs);
        View decor = window.getDecorView();
        if (Build.VERSION.SDK_INT >= 30) {
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController bars = window.getInsetsController();
            if (bars != null) {
                bars.setSystemBarsAppearance(0,
                        WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                                | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS);
            }
        } else {
            decor.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                    | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
        }
        window.setStatusBarColor(0);
        window.setNavigationBarColor(0);
        decor.setOnApplyWindowInsetsListener((view, insets) -> {
            int left, top, right, bottom;
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets safe = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                left = safe.left;
                top = safe.top;
                right = safe.right;
                bottom = safe.bottom;
            } else {
                left = insets.getSystemWindowInsetLeft();
                top = insets.getSystemWindowInsetTop();
                right = insets.getSystemWindowInsetRight();
                bottom = insets.getSystemWindowInsetBottom();
            }
            nativeOnInsets(left, top, right, bottom);
            return insets;
        });
    }

    // ------------------------------------------------------------------ device

    String nativeLibraryDir() {
        return getApplicationInfo().nativeLibraryDir;
    }

    String displayInfo() {
        Display display = Build.VERSION.SDK_INT >= 30
                ? getDisplay() : getWindowManager().getDefaultDisplay();
        if (display == null) return null;
        Display.Mode mode = display.getMode();
        return mode.getPhysicalWidth() + "×" + mode.getPhysicalHeight()
                + "@" + Math.round(mode.getRefreshRate());
    }

    String recompLauncherSession() {
        Intent intent = getIntent();
        return intent == null ? null : intent.getStringExtra("RL_SESSION");
    }

    String recompLauncherExtra() {
        Intent intent = getIntent();
        return intent == null ? null : intent.getStringExtra("RECOMPLAUNCHER");
    }

    void moveToBackground() {
        moveTaskToBack(true);
    }

    // ------------------------------------------------------------------ documents

    void pickDocument(int kind, String suggestedName) {
        boolean save = kind == PICK_SAVE_DIAGNOSTICS;
        Intent intent = new Intent(save
                ? Intent.ACTION_CREATE_DOCUMENT : Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(save ? "application/zip" : "*/*");
        if (save) intent.putExtra(Intent.EXTRA_TITLE, suggestedName);
        runOnUiThread(() -> {
            try {
                startActivityForResult(intent, PICK_REQUEST + kind);
            } catch (RuntimeException e) {
                nativeOnDocument(kind, -1, e.getLocalizedMessage());
            }
        });
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        int kind = requestCode - PICK_REQUEST;
        if (resultCode != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        // Cloud providers may download the file before returning it.
        new Thread(() -> {
            try {
                ParcelFileDescriptor file = getContentResolver().openFileDescriptor(uri,
                        kind == PICK_SAVE_DIAGNOSTICS ? "rwt" : "r");
                if (file == null) throw new java.io.FileNotFoundException(uri.toString());
                nativeOnDocument(kind, file.detachFd(), displayName(uri));
            } catch (Exception e) {
                nativeOnDocument(kind, -1, e.getLocalizedMessage());
            }
        }, "open-document").start();
    }

    private String displayName(Uri uri) {
        String[] columns = {OpenableColumns.DISPLAY_NAME};
        try (Cursor c = getContentResolver().query(uri, columns, null, null, null)) {
            if (c != null && c.moveToFirst() && !c.isNull(0)) return c.getString(0);
        } catch (RuntimeException ignored) {
            // Some providers answer openFileDescriptor only.
        }
        String last = uri.getLastPathSegment();
        return last == null ? "document" : last;
    }

    // ------------------------------------------------------------------ other apps
    // These return null on success or a message.

    String openUrl(String url) {
        return open(new Intent(Intent.ACTION_VIEW, Uri.parse(url)));
    }

    String shareFile(String path) {
        File file = new File(path);
        Uri uri = UpdateFileProvider.uriFor(file);
        Intent send = new Intent(Intent.ACTION_SEND);
        send.setType(UpdateFileProvider.mimeType(file.getName()));
        send.putExtra(Intent.EXTRA_STREAM, uri);
        send.setClipData(ClipData.newRawUri(file.getName(), uri));
        send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        return open(Intent.createChooser(send, file.getName()));
    }

    String installApk(String path) {
        File apk = new File(path);
        if (!sameSigner(apk)) return "signature";
        if (!getPackageManager().canRequestPackageInstalls()) {
            String error = open(new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + getPackageName())));
            return error == null ? "permission" : error;
        }
        Intent intent = new Intent(Intent.ACTION_VIEW);
        intent.setDataAndType(UpdateFileProvider.uriFor(apk),
                UpdateFileProvider.mimeType(apk.getName()));
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        return open(intent);
    }

    private String open(Intent intent) {
        try {
            startActivity(intent);
            return null;
        } catch (RuntimeException e) {
            return e.getLocalizedMessage();
        }
    }

    private boolean sameSigner(File apk) {
        try {
            PackageManager pm = getPackageManager();
            byte[] installed = signer(pm.getPackageInfo(getPackageName(),
                    PackageManager.GET_SIGNING_CERTIFICATES));
            byte[] incoming = signer(pm.getPackageArchiveInfo(apk.getAbsolutePath(),
                    PackageManager.GET_SIGNING_CERTIFICATES));
            return installed != null && incoming != null
                    && MessageDigest.isEqual(installed, incoming);
        } catch (PackageManager.NameNotFoundException e) {
            return false;
        }
    }

    private static byte[] signer(PackageInfo info) {
        if (info == null || info.signingInfo == null) return null;
        Signature[] signers = info.signingInfo.getApkContentsSigners();
        return signers == null || signers.length == 0 ? null : signers[0].toByteArray();
    }

    // ------------------------------------------------------------------ dialogs

    void editText(String id, String hint, String value, boolean password) {
        runOnUiThread(() -> {
            EditText input = new EditText(this);
            input.setSingleLine(true);
            input.setInputType(InputType.TYPE_CLASS_TEXT | (password
                    ? InputType.TYPE_TEXT_VARIATION_PASSWORD
                    : InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS));
            input.setText(value);
            input.setSelection(input.length());
            FrameLayout frame = new FrameLayout(this);
            int pad = Math.round(20 * getResources().getDisplayMetrics().density);
            frame.setPadding(pad, pad / 2, pad, 0);
            frame.addView(input);
            AlertDialog dialog = new AlertDialog.Builder(this, R.style.LauncherDialog)
                    .setTitle(hint)
                    .setView(frame)
                    .setPositiveButton(android.R.string.ok,
                            (d, which) -> nativeOnText(id, input.getText().toString()))
                    .setNegativeButton(android.R.string.cancel, null)
                    .create();
            input.setOnEditorActionListener((v, action, event) -> {
                dialog.getButton(AlertDialog.BUTTON_POSITIVE).performClick();
                return true;
            });
            dialog.getWindow().setSoftInputMode(
                    WindowManager.LayoutParams.SOFT_INPUT_STATE_ALWAYS_VISIBLE);
            dialog.show();
            input.requestFocus();
        });
    }

    void showFatal(String title, String message) {
        runOnUiThread(() -> new AlertDialog.Builder(this, R.style.LauncherDialog)
                .setTitle(title)
                .setMessage(message)
                .setPositiveButton(android.R.string.ok, null)
                .setOnDismissListener(d -> nativeOnFatalClosed())
                .show());
    }

    // ------------------------------------------------------------------ game

    void startGame(String language) {
        // Reordering returns to a game that is already running instead of starting a second one.
        startActivity(new Intent(this, Sonic4Activity.class)
                .addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT)
                .putExtra(TouchControlsSettingsActivity.EXTRA_LANGUAGE, language));
    }

    void stopGame() {
        sendBroadcast(new Intent(Sonic4Activity.ACTION_STOP).setPackage(getPackageName()));
    }

    void openTouchControls(String language) {
        startActivity(new Intent(this, TouchControlsSettingsActivity.class)
                .putExtra(TouchControlsSettingsActivity.EXTRA_LANGUAGE, language));
    }

    void setControllerProbe(boolean on) {
        runOnUiThread(() -> controllers.setActive(on));
    }
}
