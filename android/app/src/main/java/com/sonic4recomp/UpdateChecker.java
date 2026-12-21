package com.sonic4recomp;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageManager;
import android.content.pm.Signature;
import android.net.Uri;
import android.os.Build;
import android.provider.Settings;
import android.widget.Toast;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.util.Locale;

/**
 * Checks GitHub Releases for a newer Android APK, verifies SHA-256 and the
 * installed signing certificate, then asks Android to install. The existing
 * app is never uninstalled automatically.
 */
public final class UpdateChecker {
    private static final String API =
            "https://api.github.com/repos/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases?per_page=30";
    private static final String TRUSTED_PREFIX =
            "https://github.com/GustavoCaruzoGoncalves/sonic-4-episode-1-definitive-edition-recompiled/releases/download/";

    private UpdateChecker() {}

    public static void check(Activity activity) {
        Toast.makeText(activity, activity.getString(R.string.update_checking), Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            try {
                Offer offer = findOffer(activity);
                activity.runOnUiThread(() -> showResult(activity, offer, null));
            } catch (Exception e) {
                activity.runOnUiThread(() -> showResult(activity, null, e.getMessage()));
            }
        }, "sonic4-update-check").start();
    }

    private static void showResult(Activity activity, Offer offer, String error) {
        if (error != null) {
            new AlertDialog.Builder(activity)
                    .setTitle(R.string.update_title)
                    .setMessage(activity.getString(R.string.update_failed, error))
                    .setPositiveButton(R.string.close, null)
                    .show();
            return;
        }
        if (offer == null) {
            new AlertDialog.Builder(activity)
                    .setTitle(R.string.update_title)
                    .setMessage(R.string.update_none)
                    .setPositiveButton(R.string.close, null)
                    .show();
            return;
        }
        new AlertDialog.Builder(activity)
                .setTitle(R.string.update_title)
                .setMessage(activity.getString(R.string.update_available, offer.version, offer.notes))
                .setNegativeButton(R.string.dismiss, null)
                .setPositiveButton(R.string.update_install, (d, w) -> downloadAndInstall(activity, offer))
                .show();
    }

    private static void downloadAndInstall(Activity activity, Offer offer) {
        Toast.makeText(activity, activity.getString(R.string.update_downloading), Toast.LENGTH_SHORT).show();
        new Thread(() -> {
            File apk = new File(activity.getCacheDir(), "update/" + offer.assetName);
            File partial = new File(apk.getAbsolutePath() + ".partial");
            try {
                apk.getParentFile().mkdirs();
                download(offer.assetUrl, partial);
                String actual = sha256(partial);
                if (offer.sha256 == null || !offer.sha256.equalsIgnoreCase(actual)) {
                    partial.delete();
                    throw new Exception(activity.getString(R.string.update_bad_hash));
                }
                if (apk.exists()) apk.delete();
                if (!partial.renameTo(apk)) throw new Exception("rename failed");
                if (!sameSigner(activity, apk)) {
                    apk.delete();
                    throw new Exception(activity.getString(R.string.update_bad_signature));
                }
                activity.runOnUiThread(() -> launchInstaller(activity, apk));
            } catch (Exception e) {
                partial.delete();
                activity.runOnUiThread(() -> Toast.makeText(activity,
                        activity.getString(R.string.update_failed, e.getMessage()), Toast.LENGTH_LONG).show());
            }
        }, "sonic4-update-download").start();
    }

    private static void launchInstaller(Activity activity, File apk) {
        if (Build.VERSION.SDK_INT >= 26 && !activity.getPackageManager().canRequestPackageInstalls()) {
            Intent settings = new Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + activity.getPackageName()));
            activity.startActivity(settings);
            Toast.makeText(activity, activity.getString(R.string.update_need_permission), Toast.LENGTH_LONG).show();
            return;
        }
        Uri uri = UpdateFileProvider.uriFor(activity, apk);
        Intent intent = new Intent(Intent.ACTION_VIEW);
        intent.setDataAndType(uri, "application/vnd.android.package-archive");
        intent.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK);
        activity.startActivity(intent);
    }

    private static Offer findOffer(Activity activity) throws Exception {
        String body = get(API);
        JSONArray releases = new JSONArray(body);
        String installed = BuildConfig.VERSION_NAME;
        Offer best = null;
        for (int i = 0; i < releases.length(); i++) {
            JSONObject rel = releases.getJSONObject(i);
            if (rel.optBoolean("draft")) continue;
            String tag = rel.optString("tag_name");
            boolean platformTag = tag.endsWith("-linux") || tag.endsWith("-windows") || tag.endsWith("-android");
            if (platformTag && !tag.endsWith("-android")) continue;
            if (!platformTag && tag.contains("alpha") && !tag.equals("v0.1.0-alpha.1")) continue;
            String version = tag.startsWith("v") ? tag.substring(1) : tag;
            if (version.endsWith("-android")) version = version.substring(0, version.length() - 8);
            if (compareVersions(version, installed) <= 0) continue;
            JSONArray assets = rel.optJSONArray("assets");
            if (assets == null) continue;
            String apkName = "Sonic4-Recompiled-Android-ARM64-v" + version + ".apk";
            String legacy = "Sonic4Recomp_Android_ARM64_v" + version + ".apk";
            String apkUrl = null;
            String sumsUrl = null;
            for (int j = 0; j < assets.length(); j++) {
                JSONObject asset = assets.getJSONObject(j);
                String name = asset.optString("name");
                String url = asset.optString("browser_download_url");
                if (!url.startsWith(TRUSTED_PREFIX) || url.contains("..")) continue;
                if (name.equals(apkName) || name.equals(legacy)) apkUrl = url;
                if (name.equals("SHA256SUMS.txt") || name.equals("SHA256SUMS-android.txt")) sumsUrl = url;
            }
            if (apkUrl == null) continue;
            String sha = null;
            if (sumsUrl != null) sha = lookupSum(get(sumsUrl), apkName, legacy);
            Offer offer = new Offer(version, rel.optString("body"), apkName, apkUrl, sha);
            if (best == null || compareVersions(offer.version, best.version) > 0) best = offer;
        }
        return best;
    }

    private static boolean sameSigner(Activity activity, File apk) throws Exception {
        PackageManager pm = activity.getPackageManager();
        PackageInfo installed = pm.getPackageInfo(activity.getPackageName(),
                Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES : PackageManager.GET_SIGNATURES);
        PackageInfo incoming = pm.getPackageArchiveInfo(apk.getAbsolutePath(),
                Build.VERSION.SDK_INT >= 28 ? PackageManager.GET_SIGNING_CERTIFICATES : PackageManager.GET_SIGNATURES);
        if (incoming == null) return false;
        Signature[] a = signatures(installed);
        Signature[] b = signatures(incoming);
        if (a == null || b == null || a.length == 0 || b.length == 0) return false;
        return MessageDigest.isEqual(a[0].toByteArray(), b[0].toByteArray());
    }

    private static Signature[] signatures(PackageInfo info) {
        if (Build.VERSION.SDK_INT >= 28 && info.signingInfo != null) {
            return info.signingInfo.getApkContentsSigners();
        }
        return info.signatures;
    }

    private static String lookupSum(String sums, String... names) {
        for (String line : sums.split("\n")) {
            String trimmed = line.trim();
            for (String name : names) {
                if (trimmed.endsWith(" " + name) || trimmed.endsWith("  " + name)) {
                    return trimmed.split("\\s+")[0];
                }
            }
        }
        return null;
    }

    static int compareVersions(String a, String b) {
        String[] pa = a.split("[-.]");
        String[] pb = b.split("[-.]");
        int n = Math.max(pa.length, pb.length);
        for (int i = 0; i < n; i++) {
            String xa = i < pa.length ? pa[i] : "0";
            String xb = i < pb.length ? pb[i] : "0";
            int cmp;
            try {
                cmp = Integer.compare(Integer.parseInt(xa), Integer.parseInt(xb));
            } catch (NumberFormatException e) {
                cmp = xa.compareTo(xb);
            }
            if (cmp != 0) return cmp;
        }
        return 0;
    }

    private static String get(String url) throws Exception {
        HttpURLConnection conn = (HttpURLConnection) new URL(url).openConnection();
        conn.setConnectTimeout(15000);
        conn.setReadTimeout(20000);
        conn.setRequestProperty("Accept", "application/vnd.github+json");
        conn.setRequestProperty("User-Agent", "Sonic4Recomp-Android");
        try (InputStream in = conn.getInputStream()) {
            return new String(readAll(in), StandardCharsets.UTF_8);
        } finally {
            conn.disconnect();
        }
    }

    private static void download(String url, File dest) throws Exception {
        if (!url.startsWith("https://")) throw new Exception("HTTPS required");
        HttpURLConnection conn = (HttpURLConnection) new URL(url).openConnection();
        conn.setConnectTimeout(15000);
        conn.setReadTimeout(60000);
        conn.setInstanceFollowRedirects(true);
        conn.setRequestProperty("User-Agent", "Sonic4Recomp-Android");
        try (InputStream in = conn.getInputStream(); FileOutputStream out = new FileOutputStream(dest)) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        } finally {
            conn.disconnect();
        }
    }

    private static String sha256(File file) throws Exception {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        try (InputStream in = new java.io.FileInputStream(file)) {
            byte[] buf = new byte[8192];
            int n;
            while ((n = in.read(buf)) > 0) digest.update(buf, 0, n);
        }
        StringBuilder sb = new StringBuilder();
        for (byte b : digest.digest()) sb.append(String.format(Locale.US, "%02x", b));
        return sb.toString();
    }

    private static byte[] readAll(InputStream in) throws Exception {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] buf = new byte[8192];
        int n;
        while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
        return out.toByteArray();
    }

    private static final class Offer {
        final String version;
        final String notes;
        final String assetName;
        final String assetUrl;
        final String sha256;

        Offer(String version, String notes, String assetName, String assetUrl, String sha256) {
            this.version = version;
            this.notes = notes == null ? "" : notes;
            this.assetName = assetName;
            this.assetUrl = assetUrl;
            this.sha256 = sha256;
        }
    }
}
