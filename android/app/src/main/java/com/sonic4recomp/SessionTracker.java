package com.sonic4recomp;

import android.content.Context;
import android.os.Process;

import org.json.JSONException;
import org.json.JSONObject;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;

/**
 * Tells the launcher, which runs in another process, when a game session starts and ends.
 * Read by launcher/src/runtime_android.rs.
 */
final class SessionTracker {
    private static long startedAt;

    private SessionTracker() {}

    static void start(Context context) {
        startedAt = System.currentTimeMillis();
        write(context, "active", 0L);
    }

    static void end(Context context) {
        if (startedAt != 0) write(context, "last", System.currentTimeMillis());
    }

    private static void write(Context context, String state, long endedAt) {
        File target = new File(context.getFilesDir(), "runtime_session.json");
        File partial = new File(context.getFilesDir(), "runtime_session.json.tmp");
        try {
            JSONObject session = new JSONObject()
                    .put("state", state)
                    .put("started_at", startedAt)
                    .put("ended_at", endedAt)
                    .put("title_id", Sonic4Activity.installedEdition(context))
                    .put("pid", Process.myPid());
            try (FileOutputStream out = new FileOutputStream(partial)) {
                out.write(session.toString().getBytes(StandardCharsets.UTF_8));
            }
            if (!partial.renameTo(target)) partial.delete();
        } catch (JSONException | IOException ignored) {
            // The launcher then only misses the session status.
        }
    }
}
