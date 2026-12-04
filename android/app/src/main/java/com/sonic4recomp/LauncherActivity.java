package com.sonic4recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.os.StatFs;
import android.provider.OpenableColumns;
import android.util.TypedValue;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * First-run setup and home screen: keys file, game import (ZIP or PKG + RAP
 * through the Storage Access Framework), native preparation, Play, replace,
 * clear data and logs. No storage permission is requested.
 */
public class LauncherActivity extends Activity {
    private static final int REQ_KEYS = 1;
    private static final int REQ_ZIP = 2;
    private static final int REQ_PKG = 3;
    private static final int REQ_RAP = 4;
    private static final long MB = 1024L * 1024L;
    private static final int BG = 0xFF0E1320;
    private static final int CARD = 0xFF182033;
    private static final int ACCENT = 0xFF2F6BFF;
    private static final int GOLD = 0xFFF5B301;
    private static final int MUTED = 0xFF9AA6BF;
    private static final int ERROR = 0xFFFF6B6B;

    private boolean zipMode = true;
    private boolean replacing;
    private Uri zipUri, pkgUri, rapUri;
    private volatile boolean busy;
    private String lastError;
    private String progressText = "";
    private int progressValue;
    private ProgressBar progressBar;
    private TextView progressLabel;
    private StringBuilder prepLog;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        // The launcher icon must bring a running game back instead of stacking a new launcher on top.
        Intent start = getIntent();
        if (!isTaskRoot() && start != null && Intent.ACTION_MAIN.equals(start.getAction())
                && start.hasCategory(Intent.CATEGORY_LAUNCHER)) {
            finish();
            return;
        }
        getWindow().setStatusBarColor(BG);
        getWindow().setNavigationBarColor(BG);
        render();
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (!busy) render();
    }

    // ---- UI ---------------------------------------------------------------

    private void render() {
        ScrollView scroll = new ScrollView(this);
        scroll.setBackgroundColor(BG);
        scroll.setFillViewport(true);
        LinearLayout col = new LinearLayout(this);
        col.setOrientation(LinearLayout.VERTICAL);
        int pad = dp(20);
        col.setPadding(pad, dp(28), pad, pad);
        scroll.addView(col);

        TextView title = text(getString(R.string.app_name), 28, Color.WHITE, true);
        col.addView(title);
        col.addView(text(getString(R.string.subtitle, BuildConfig.VERSION_NAME), 14, GOLD, true));
        space(col, 12);

        if (GameInstall.isInstalled(this) && !replacing && !busy) renderHome(col);
        else renderSetup(col);

        space(col, 20);
        col.addView(text(getString(R.string.disclaimer), 12, MUTED, false));
        Button licenses = button(getString(R.string.licenses), BG, MUTED);
        licenses.setOnClickListener(v -> showLicenses());
        col.addView(licenses, fullWidth());
        // targetSdk 35 is edge-to-edge: keep content clear of the system bars and cutout.
        scroll.setOnApplyWindowInsetsListener((v, insets) -> {
            if (Build.VERSION.SDK_INT >= 30) {
                android.graphics.Insets b = insets.getInsets(
                        WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
                v.setPadding(b.left, b.top, b.right, b.bottom);
            } else {
                v.setPadding(insets.getSystemWindowInsetLeft(), insets.getSystemWindowInsetTop(),
                        insets.getSystemWindowInsetRight(), insets.getSystemWindowInsetBottom());
            }
            return insets;
        });
        setContentView(scroll);
    }

    private void renderHome(LinearLayout col) {
        LinearLayout card = card(col);
        card.addView(text(getString(R.string.installed_title), 20, Color.WHITE, true));
        JSONObject rec = GameInstall.record(this);
        if (rec != null) {
            card.addView(text(getString(R.string.installed_info,
                    rec.optString("title", "Sonic the Hedgehog 4"),
                    rec.optString("app_version", "01.00")), 14, MUTED, false));
        }
        space(card, 14);
        Button play = button(getString(R.string.play), GOLD, Color.BLACK);
        play.setTextSize(TypedValue.COMPLEX_UNIT_SP, 22);
        play.setMinHeight(dp(64));
        play.setOnClickListener(v -> startActivity(new Intent(this, Sonic4Activity.class)));
        card.addView(play, fullWidth());

        space(col, 12);
        LinearLayout tools = card(col);
        Button reimport = button(getString(R.string.reimport), CARD, Color.WHITE);
        reimport.setOnClickListener(v -> { replacing = true; render(); });
        tools.addView(reimport, fullWidth());
        Button log = button(getString(R.string.view_log), CARD, Color.WHITE);
        log.setOnClickListener(v -> showLogs());
        tools.addView(log, fullWidth());
        Button clear = button(getString(R.string.clear_data), CARD, ERROR);
        clear.setOnClickListener(v -> confirmClear());
        tools.addView(clear, fullWidth());
    }

    private void renderSetup(LinearLayout col) {
        boolean installed = GameInstall.isInstalled(this);
        LinearLayout card = card(col);
        card.addView(text(getString(replacing || installed ? R.string.replace_title : R.string.setup_title),
                20, Color.WHITE, true));
        space(card, 10);

        boolean keysOk = GameInstall.keys(this).isFile();
        card.addView(text(getString(R.string.step_keys), 16, Color.WHITE, true));
        card.addView(status(keysOk ? getString(R.string.keys_ok) : getString(R.string.keys_missing), keysOk));
        Button keys = button(getString(keysOk ? R.string.replace_keys : R.string.select_keys), ACCENT, Color.WHITE);
        keys.setOnClickListener(v -> pick(REQ_KEYS));
        keys.setEnabled(!busy);
        card.addView(keys, fullWidth());
        space(card, 14);

        card.addView(text(getString(R.string.step_game), 16, Color.WHITE, true));
        LinearLayout modes = new LinearLayout(this);
        modes.setOrientation(LinearLayout.HORIZONTAL);
        Button zip = button(getString(R.string.mode_zip), zipMode ? ACCENT : CARD, Color.WHITE);
        Button sep = button(getString(R.string.mode_separate), zipMode ? CARD : ACCENT, Color.WHITE);
        zip.setOnClickListener(v -> { zipMode = true; render(); });
        sep.setOnClickListener(v -> { zipMode = false; render(); });
        zip.setEnabled(!busy);
        sep.setEnabled(!busy);
        LinearLayout.LayoutParams half = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        half.setMargins(0, dp(6), dp(4), dp(6));
        modes.addView(zip, half);
        LinearLayout.LayoutParams half2 = new LinearLayout.LayoutParams(0, LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        half2.setMargins(dp(4), dp(6), 0, dp(6));
        modes.addView(sep, half2);
        card.addView(modes);

        if (zipMode) {
            fileRow(card, R.string.select_zip, zipUri, REQ_ZIP);
        } else {
            fileRow(card, R.string.select_pkg, pkgUri, REQ_PKG);
            fileRow(card, R.string.select_rap, rapUri, REQ_RAP);
        }
        space(card, 14);

        boolean ready = keysOk && (zipMode ? zipUri != null : (pkgUri != null && rapUri != null));
        if (busy) {
            progressLabel = text(progressText, 14, Color.WHITE, false);
            card.addView(progressLabel);
            progressBar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
            progressBar.setMax(1000);
            progressBar.setProgress(progressValue);
            card.addView(progressBar, fullWidth());
            Button cancel = button(getString(R.string.cancel), CARD, ERROR);
            cancel.setOnClickListener(v -> PrepNative.cancel());
            card.addView(cancel, fullWidth());
        } else {
            Button prep = button(getString(R.string.prepare), GOLD, Color.BLACK);
            prep.setEnabled(ready);
            prep.setAlpha(ready ? 1f : 0.45f);
            prep.setOnClickListener(v -> startPrepare());
            card.addView(prep, fullWidth());
            if (installed) {
                Button back = button(getString(R.string.back), CARD, Color.WHITE);
                back.setOnClickListener(v -> { replacing = false; render(); });
                card.addView(back, fullWidth());
            }
        }

        if (lastError != null && !busy) {
            space(col, 12);
            LinearLayout err = card(col);
            err.addView(text(getString(R.string.prep_failed), 16, ERROR, true));
            err.addView(text(lastError, 13, Color.WHITE, false));
            Button log = button(getString(R.string.view_log), CARD, Color.WHITE);
            log.setOnClickListener(v -> showLogs());
            err.addView(log, fullWidth());
        }
    }

    private void fileRow(LinearLayout parent, int labelRes, Uri uri, int req) {
        Button b = button(getString(labelRes), CARD, Color.WHITE);
        b.setOnClickListener(v -> pick(req));
        b.setEnabled(!busy);
        parent.addView(b, fullWidth());
        parent.addView(status(uri != null ? displayName(uri) : getString(R.string.not_selected), uri != null));
    }

    // ---- File selection (Storage Access Framework) --------------------------

    private void pick(int req) {
        Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        i.addCategory(Intent.CATEGORY_OPENABLE);
        i.setType(req == REQ_ZIP ? "application/zip" : "*/*");
        if (req == REQ_ZIP) i.putExtra(Intent.EXTRA_MIME_TYPES, new String[] {
                "application/zip", "application/x-zip-compressed", "application/octet-stream" });
        startActivityForResult(i, req);
    }

    @Override
    protected void onActivityResult(int req, int result, Intent data) {
        super.onActivityResult(req, result, data);
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        lastError = null;
        switch (req) {
            case REQ_KEYS: importKeys(uri); break;
            case REQ_ZIP: zipUri = uri; break;
            case REQ_PKG: pkgUri = uri; break;
            case REQ_RAP: rapUri = uri; break;
            default: break;
        }
        render();
    }

    private void importKeys(Uri uri) {
        File tmp = new File(getCacheDir(), "keys.tmp");
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(tmp)) {
            if (in == null) throw new IOException("no stream");
            byte[] buf = new byte[16384];
            long total = 0;
            int n;
            while ((n = in.read(buf)) > 0) {
                total += n;
                if (total > MB) throw new IOException("keys file is larger than 1 MiB");
                out.write(buf, 0, n);
            }
        } catch (IOException e) {
            GameInstall.deleteTree(tmp);
            lastError = getString(R.string.err_invalid_keys) + "\n" + e.getMessage();
            return;
        }
        String r = PrepNative.checkKeys(tmp.getAbsolutePath());
        if (r.startsWith("OK:")) {
            File dst = GameInstall.keys(this);
            GameInstall.deleteTree(dst);
            if (!tmp.renameTo(dst)) lastError = getString(R.string.err_io);
        } else {
            GameInstall.deleteTree(tmp);
            lastError = describeError(r.substring(4));
        }
    }

    // ---- Preparation ---------------------------------------------------------

    private void startPrepare() {
        busy = true;
        lastError = null;
        progressValue = 0;
        progressText = getString(R.string.stage_validating);
        prepLog = new StringBuilder();
        logLine("prepare start, mode=" + (zipMode ? "zip" : "pkg+rap") + ", prep " + PrepNative.version());
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        render();
        final boolean useZip = zipMode;
        final Uri z = zipUri, p = pkgUri, r = rapUri;
        new Thread(() -> {
            String outcome = runPrepare(useZip, z, p, r);
            runOnUiThread(() -> finishPrepare(outcome));
        }, "sonic4-prepare").start();
    }

    private String runPrepare(boolean useZip, Uri z, Uri p, Uri r) {
        ParcelFileDescriptor zipFd = null, pkgFd = null, rapFd = null;
        File copy = null;
        try {
            Uri big = useZip ? z : p;
            ParcelFileDescriptor bigFd = getContentResolver().openFileDescriptor(big, "r");
            if (bigFd == null) return "ERR:io: cannot open the selected file";
            long size = bigFd.getStatSize();
            if (size < 0) {
                // Not a seekable file (e.g. a streaming provider): copy it locally first.
                bigFd.close();
                post(getString(R.string.stage_copying), 0f);
                copy = new File(getCacheDir(), useZip ? "import.zip" : "import.pkg");
                size = copyUri(big, copy);
                bigFd = ParcelFileDescriptor.open(copy, ParcelFileDescriptor.MODE_READ_ONLY);
            }
            long need = (useZip ? size * 2 : size) + 128 * MB;
            long free = new StatFs(getFilesDir().getAbsolutePath()).getAvailableBytes()
                    + installedBytes();
            if (free < need) {
                bigFd.close();
                return "ERR:space:" + getString(R.string.low_space, need / MB, free / MB);
            }
            if (useZip) zipFd = bigFd;
            else {
                pkgFd = bigFd;
                rapFd = getContentResolver().openFileDescriptor(r, "r");
                if (rapFd == null) return "ERR:io: cannot open the .rap file";
            }
            GameInstall.removeGameFiles(this);
            return PrepNative.prepare(
                    zipFd != null ? zipFd.getFd() : -1,
                    pkgFd != null ? pkgFd.getFd() : -1,
                    rapFd != null ? rapFd.getFd() : -1,
                    GameInstall.keys(this).getAbsolutePath(),
                    GameInstall.root(this).getAbsolutePath(),
                    (stage, fraction, detail) -> post(stageLabel(stage), fraction));
        } catch (Throwable t) {
            return "ERR:io: " + t;
        } finally {
            closeQuietly(zipFd);
            closeQuietly(pkgFd);
            closeQuietly(rapFd);
            if (copy != null) GameInstall.deleteTree(copy);
        }
    }

    private long installedBytes() {
        File cpk = new File(GameInstall.root(this), "dev_hdd0/game/" + GameInstall.TITLE_ID + "/USRDIR/data.cpk");
        return (cpk.isFile() ? cpk.length() : 0) + GameInstall.elf(this).length();
    }

    private void finishPrepare(String outcome) {
        busy = false;
        getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        if (outcome != null && outcome.startsWith("OK:")) {
            logLine("prepare ok");
            replacing = false;
            zipUri = pkgUri = rapUri = null;
            Toast.makeText(this, R.string.prep_ok, Toast.LENGTH_SHORT).show();
        } else {
            String detail = outcome == null ? "" : outcome.substring(Math.min(4, outcome.length()));
            logLine("prepare failed: " + detail);
            lastError = detail.startsWith("space:") ? detail.substring(6) : describeError(detail);
        }
        writePrepLog();
        render();
    }

    private void post(String label, float fraction) {
        runOnUiThread(() -> {
            if (!label.equals(progressText)) logLine("stage: " + label);
            progressText = label;
            progressValue = Math.round(fraction * 1000f);
            if (progressLabel != null) progressLabel.setText(label);
            if (progressBar != null) progressBar.setProgress(progressValue);
        });
    }

    private String stageLabel(String stage) {
        switch (stage) {
            case "unpacking": return getString(R.string.stage_unpacking);
            case "decrypting": return getString(R.string.stage_decrypting);
            case "extracting": return getString(R.string.stage_extracting);
            case "installing": return getString(R.string.stage_installing);
            case "done": return getString(R.string.stage_done);
            default: return getString(R.string.stage_validating);
        }
    }

    /** "code: message" from the native side -> localized text plus the technical detail. */
    private String describeError(String detail) {
        String code = detail.contains(":") ? detail.substring(0, detail.indexOf(':')).trim() : detail;
        int res;
        switch (code) {
            case "missing_keys": res = R.string.err_missing_keys; break;
            case "invalid_keys": res = R.string.err_invalid_keys; break;
            case "invalid_pkg": res = R.string.err_invalid_pkg; break;
            case "unsupported_game": res = R.string.err_unsupported_game; break;
            case "invalid_rap":
            case "rap_mismatch": res = R.string.err_invalid_rap; break;
            case "hash_mismatch": res = R.string.err_hash_mismatch; break;
            case "decrypt_failed":
            case "invalid_self": res = R.string.err_decrypt_failed; break;
            case "invalid_zip": res = R.string.err_invalid_zip; break;
            case "missing_files": res = R.string.err_missing_files; break;
            case "cancelled": return getString(R.string.err_cancelled);
            case "io":
            case "unsafe_path": res = R.string.err_io; break;
            default: res = R.string.err_generic; break;
        }
        return getString(res) + "\n\n" + detail;
    }

    private long copyUri(Uri uri, File dst) throws IOException {
        long total = 0;
        try (InputStream in = getContentResolver().openInputStream(uri);
             OutputStream out = new FileOutputStream(dst)) {
            if (in == null) throw new IOException("no stream");
            byte[] buf = new byte[1 << 20];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
                total += n;
            }
        }
        return total;
    }

    // ---- Logs / clear data ------------------------------------------------------

    private void logLine(String s) {
        if (prepLog == null) prepLog = new StringBuilder();
        String ts = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(new Date());
        prepLog.append(ts).append("  ").append(s).append('\n');
    }

    private void writePrepLog() {
        try (OutputStream out = new FileOutputStream(GameInstall.prepLog(this))) {
            out.write(prepLog.toString().getBytes(java.nio.charset.StandardCharsets.UTF_8));
        } catch (IOException ignored) {
        }
    }

    private void showLogs() {
        String prep = GameInstall.tail(GameInstall.prepLog(this), 16 * 1024);
        File log = GameInstall.gameLog(this);
        String head = log.length() > 40 * 1024 ? GameInstall.head(log, 12 * 1024) : "";
        String game = GameInstall.tail(log, 40 * 1024);
        StringBuilder sb = new StringBuilder();
        if (!prep.isEmpty()) sb.append("== prepare.log\n").append(prep).append('\n');
        if (!head.isEmpty()) sb.append("== sonic4.log (start)\n").append(head).append('\n');
        if (!game.isEmpty()) sb.append("== sonic4.log (end)\n").append(game);
        showText(getString(R.string.log_title), sb.length() == 0 ? getString(R.string.log_empty) : sb.toString(), true);
    }

    private void showLicenses() {
        StringBuilder sb = new StringBuilder();
        try {
            String[] names = getAssets().list("licenses");
            if (names != null) {
                java.util.Arrays.sort(names);
                for (String n : names) {
                    sb.append("==== ").append(n).append("\n\n");
                    try (InputStream in = getAssets().open("licenses/" + n)) {
                        byte[] buf = new byte[8192];
                        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
                        int r;
                        while ((r = in.read(buf)) > 0) out.write(buf, 0, r);
                        sb.append(out.toString("UTF-8")).append("\n\n");
                    }
                }
            }
        } catch (IOException e) {
            sb.append(e);
        }
        showText(getString(R.string.licenses), sb.toString(), false);
    }

    private void showText(String title, String body, boolean scrollToEnd) {
        final String all = body;
        TextView tv = text(all, 11, Color.WHITE, false);
        tv.setTypeface(Typeface.MONOSPACE);
        tv.setTextIsSelectable(true);
        tv.setPadding(dp(12), dp(12), dp(12), dp(12));
        ScrollView sv = new ScrollView(this);
        sv.setBackgroundColor(BG);
        sv.addView(tv);
        if (scrollToEnd) sv.post(() -> sv.fullScroll(View.FOCUS_DOWN));
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(title)
                .setView(sv)
                .setPositiveButton(R.string.close, null)
                .setNeutralButton(R.string.copy, (d, w) -> {
                    ClipboardManager cm = (ClipboardManager) getSystemService(Context.CLIPBOARD_SERVICE);
                    cm.setPrimaryClip(ClipData.newPlainText("sonic4 log", all));
                    Toast.makeText(this, R.string.copied, Toast.LENGTH_SHORT).show();
                })
                .show();
    }

    private void confirmClear() {
        new AlertDialog.Builder(this, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                .setTitle(R.string.clear_confirm_title)
                .setMessage(R.string.clear_confirm_msg)
                .setNegativeButton(R.string.dismiss, null)
                .setPositiveButton(R.string.confirm_delete, (d, w) -> {
                    GameInstall.clearAll(this);
                    replacing = false;
                    lastError = null;
                    zipUri = pkgUri = rapUri = null;
                    Toast.makeText(this, R.string.clear_done, Toast.LENGTH_SHORT).show();
                    render();
                })
                .show();
    }

    // ---- Small view helpers --------------------------------------------------------

    private String displayName(Uri uri) {
        try (Cursor c = getContentResolver().query(uri, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) {
            if (c != null && c.moveToFirst()) return c.getString(0);
        } catch (Exception ignored) {
        }
        String s = uri.getLastPathSegment();
        return s != null ? s : uri.toString();
    }

    private static void closeQuietly(ParcelFileDescriptor fd) {
        if (fd == null) return;
        try {
            fd.close();
        } catch (IOException ignored) {
        }
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    private TextView text(String s, int sp, int color, boolean bold) {
        TextView t = new TextView(this);
        t.setText(s);
        t.setTextSize(TypedValue.COMPLEX_UNIT_SP, sp);
        t.setTextColor(color);
        if (bold) t.setTypeface(Typeface.DEFAULT_BOLD);
        t.setPadding(0, dp(2), 0, dp(2));
        return t;
    }

    private TextView status(String s, boolean ok) {
        TextView t = text((ok ? "✓ " : "• ") + s, 13, ok ? 0xFF55D68A : MUTED, false);
        t.setPadding(dp(4), 0, 0, dp(6));
        return t;
    }

    private Button button(String label, int bg, int fg) {
        Button b = new Button(this);
        b.setText(label);
        b.setAllCaps(false);
        b.setTextColor(fg);
        b.setTextSize(TypedValue.COMPLEX_UNIT_SP, 16);
        GradientDrawable d = new GradientDrawable();
        d.setColor(bg);
        d.setCornerRadius(dp(10));
        if (bg == CARD) d.setStroke(dp(1), 0xFF2C3756);
        b.setBackground(d);
        b.setMinHeight(dp(48));
        return b;
    }

    private LinearLayout card(LinearLayout parent) {
        LinearLayout c = new LinearLayout(this);
        c.setOrientation(LinearLayout.VERTICAL);
        c.setPadding(dp(16), dp(16), dp(16), dp(16));
        GradientDrawable d = new GradientDrawable();
        d.setColor(CARD);
        d.setCornerRadius(dp(14));
        c.setBackground(d);
        parent.addView(c, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return c;
    }

    private LinearLayout.LayoutParams fullWidth() {
        LinearLayout.LayoutParams lp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        lp.setMargins(0, dp(6), 0, dp(6));
        return lp;
    }

    private void space(LinearLayout parent, int dpH) {
        parent.addView(new View(this), new LinearLayout.LayoutParams(1, dp(dpH)));
    }
}
