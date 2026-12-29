package com.sonic4recomp;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.util.Log;
import android.util.SparseArray;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.util.Scanner;

/**
 * How buttons are drawn: the icons of the game's instructions and the look of the on-screen
 * buttons. Both are lines of files/glyphs.conf, which the runtime and the launcher read too
 * (runtime/common/glyphs), so a change shows up in a running game. Looks only, never input.
 */
final class ButtonLook {
    private static final String TAG = "ButtonLook";

    /** GSTYLE_* and GTOUCH_* of glyphs.h, in the same order. */
    static final String[] STYLES = {"auto", "switch", "xbox360", "xboxone", "xboxseries", "xbox",
            "ps3", "ps4", "ps5", "playstation", "generic", "letters"};
    static final String[] TOUCH = {"classic", "nintendo", "xbox", "playstation", "generic"};
    static final int CLASSIC = 0;

    /** By design, then by TouchControlsConfig.ID_* - 1. */
    private static final int[][] PICTURES = {
            {R.raw.icon_dpd, R.raw.icon_analog, R.raw.icon_jump, R.raw.icon_action, 0, R.raw.icon_pause, R.raw.icon_super},
            {R.raw.pad_nintendo_dpad, R.raw.pad_nintendo_stick, R.raw.pad_nintendo_jump, R.raw.pad_nintendo_action,
                    R.raw.pad_nintendo_back, R.raw.pad_nintendo_pause, R.raw.pad_nintendo_super},
            {R.raw.pad_xbox_dpad, R.raw.pad_xbox_stick, R.raw.pad_xbox_jump, R.raw.pad_xbox_action,
                    R.raw.pad_xbox_back, R.raw.pad_xbox_pause, R.raw.pad_xbox_super},
            {R.raw.pad_playstation_dpad, R.raw.pad_playstation_stick, R.raw.pad_playstation_jump, R.raw.pad_playstation_action,
                    R.raw.pad_playstation_back, R.raw.pad_playstation_pause, R.raw.pad_playstation_super},
            {R.raw.pad_generic_dpad, R.raw.pad_generic_stick, R.raw.pad_generic_jump, R.raw.pad_generic_action,
                    R.raw.pad_generic_back, R.raw.pad_generic_pause, R.raw.pad_generic_super},
    };
    /** The HUD button by design: as it is, and while the buttons are being arranged. */
    private static final int[][] HUD = {
            {R.raw.hud_classic, R.raw.hud_classic_done}, {R.raw.hud_dark, R.raw.hud_dark_done}, {R.raw.hud_dark, R.raw.hud_dark_done},
            {R.raw.hud_light, R.raw.hud_light_done}, {R.raw.hud_dark, R.raw.hud_dark_done},
    };
    /** Pictures of the last design asked for: one design at a time is on the screen. */
    private static final SparseArray<Bitmap> pictures = new SparseArray<>();
    private static int picturesOf = -1;

    int style;
    int touch;

    static ButtonLook load(Context context) {
        ButtonLook look = new ButtonLook();
        try (Scanner lines = new Scanner(file(context), "UTF-8")) {
            while (lines.hasNextLine()) {
                String line = lines.nextLine().trim();
                if (line.startsWith("style=")) look.style = index(STYLES, line.substring(6));
                else if (line.startsWith("touch=")) look.touch = index(TOUCH, line.substring(6));
            }
        } catch (IOException ignored) {
            // Never changed: automatic and classic.
        }
        return look;
    }

    void save(Context context) {
        File to = file(context), part = new File(to.getPath() + ".new");
        try (Writer out = new OutputStreamWriter(new FileOutputStream(part), StandardCharsets.UTF_8)) {
            out.write("style=" + STYLES[style] + "\ntouch=" + TOUCH[touch] + "\n");
        } catch (IOException e) {
            Log.e(TAG, "not saved", e);
            return;
        }
        if (!part.renameTo(to)) Log.e(TAG, "not saved: rename failed");
    }

    /** Picture of an on-screen button; null when it is drawn by hand (the classic back arrow). */
    static Bitmap picture(Context context, int design, int id) {
        if (design < 0 || design >= PICTURES.length || id < 1 || id > PICTURES[design].length) return null;
        return bitmap(context, design, PICTURES[design][id - 1]);
    }

    /** What is printed on L1 and R1, which are drawn by hand. */
    static String shoulder(int design, boolean right) {
        String side = right ? "R" : "L";
        return "nintendo".equals(TOUCH[design]) ? side : "xbox".equals(TOUCH[design]) ? side + "B" : side + "1";
    }

    static Bitmap hud(Context context, int design, boolean editing) {
        return bitmap(context, design, HUD[design < 0 || design >= HUD.length ? CLASSIC : design][editing ? 1 : 0]);
    }

    private static Bitmap bitmap(Context context, int design, int resource) {
        if (resource == 0) return null;
        if (design != picturesOf) {
            pictures.clear();
            picturesOf = design;
        }
        Bitmap bitmap = pictures.get(resource);
        if (bitmap == null) {
            Resources resources = context.getApplicationContext().getResources();
            bitmap = BitmapFactory.decodeResource(resources, resource);
            if (bitmap == null) Log.e(TAG, "no picture for design " + design + " resource " + resource);
            else pictures.put(resource, bitmap);
        }
        return bitmap;
    }

    private static File file(Context context) {
        return new File(context.getFilesDir(), "glyphs.conf");
    }

    private static int index(String[] names, String name) {
        for (int i = 0; i < names.length; i++) if (names[i].equals(name.trim())) return i;
        return 0;
    }
}
