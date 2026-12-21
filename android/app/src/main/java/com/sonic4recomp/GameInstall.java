package com.sonic4recomp;

import android.content.Context;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;

/**
 * On-disk layout shared with the native runtime (android_sdl_main.cpp):
 * files/EBOOT.elf, files/vfs/PS3_GAME, files/dev_hdd0, files/platform_runtime.ini,
 * files/install.json (written by the preparation step), files/sonic4.log.
 */
final class GameInstall {
    static final String TITLE_ID = "NPEB00153";

    private GameInstall() {}

    static File root(Context c) { return c.getFilesDir(); }
    static File elf(Context c) { return new File(root(c), "EBOOT.elf"); }
    static File runtimeIni(Context c) { return new File(root(c), "platform_runtime.ini"); }
    static File marker(Context c) { return new File(root(c), "install.json"); }
    static File gameLog(Context c) { return new File(root(c), "sonic4.log"); }
    static File prepLog(Context c) { return new File(root(c), "prepare.log"); }

    static boolean isInstalled(Context c) {
        return marker(c).isFile() && elf(c).isFile()
                && new File(root(c), "vfs/PS3_GAME/PARAM.SFO").isFile();
    }

    static JSONObject record(Context c) {
        try {
            return new JSONObject(readText(marker(c), 64 * 1024));
        } catch (Exception e) {
            return null;
        }
    }

    /** Removes the previous game files; saves under dev_hdd0/home are kept. */
    static void removeGameFiles(Context c) {
        File r = root(c);
        deleteTree(marker(c));
        deleteTree(elf(c));
        deleteTree(new File(r, "vfs"));
        deleteTree(new File(r, "dev_hdd0/game/" + TITLE_ID));
        deleteTree(new File(r, "import.pkg.tmp"));
        deleteTree(new File(r, "spirv_cache"));
        deleteTree(new File(r, "ps3recomp_pipeline.cache"));
    }

    /** Removes everything the app stored, including saves and the generated runtime material. */
    static void clearAll(Context c) {
        File[] children = root(c).listFiles();
        if (children != null) for (File f : children) deleteTree(f);
        File[] cache = c.getCacheDir().listFiles();
        if (cache != null) for (File f : cache) deleteTree(f);
    }

    static void deleteTree(File f) {
        if (f == null) return;
        // Symlinks (data.cpk) are removed without following them.
        if (f.isDirectory() && !isSymlink(f)) {
            File[] kids = f.listFiles();
            if (kids != null) for (File k : kids) deleteTree(k);
        }
        //noinspection ResultOfMethodCallIgnored
        f.delete();
    }

    private static boolean isSymlink(File f) {
        try {
            return java.nio.file.Files.isSymbolicLink(f.toPath());
        } catch (Exception e) {
            return false;
        }
    }

    /** Last {@code maxBytes} of a text file. */
    static String tail(File f, int maxBytes) {
        if (!f.isFile()) return "";
        try (RandomAccessFile raf = new RandomAccessFile(f, "r")) {
            long len = raf.length();
            long start = Math.max(0, len - maxBytes);
            byte[] buf = new byte[(int) (len - start)];
            raf.seek(start);
            raf.readFully(buf);
            return new String(buf, StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "";
        }
    }

    /** First {@code maxBytes} of a text file. */
    static String head(File f, int maxBytes) {
        if (!f.isFile()) return "";
        try {
            return readText(f, maxBytes);
        } catch (IOException e) {
            return "";
        }
    }

    static String readText(File f, int maxBytes) throws IOException {
        try (FileInputStream in = new FileInputStream(f)) {
            byte[] buf = new byte[(int) Math.min(f.length(), maxBytes)];
            int n = 0;
            while (n < buf.length) {
                int r = in.read(buf, n, buf.length - n);
                if (r < 0) break;
                n += r;
            }
            return new String(buf, 0, n, StandardCharsets.UTF_8);
        }
    }
}
