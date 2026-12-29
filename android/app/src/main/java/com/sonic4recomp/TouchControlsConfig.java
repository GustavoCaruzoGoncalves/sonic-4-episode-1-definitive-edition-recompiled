package com.sonic4recomp;

import android.content.Context;
import android.content.SharedPreferences;
import android.util.Log;
import android.util.SparseArray;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileReader;
import java.io.FileWriter;

/**
 * Persistent configuration for the touch control overlay.
 *
 * Each button has: x/y (0-1 normalized), scale (0.25-3.0), opacity (0-255).
 * Layout mode: "dpad" or "analog".
 * Per-button visibility flags.
 */
public final class TouchControlsConfig {
    private static final String TAG = "TouchControls";
    private static final String PREFS_NAME = "touch_controls_config";
    private static final String KEY_CONFIG = "config_json";
    private static final String LEGACY_FILE_NAME = "touch_controls.json";

    public static final String MODE_DPAD = "dpad";
    public static final String MODE_ANALOG = "analog";

    // The rest is what the Switch has too (runtime/switch/touch/nx_touch.c). A file without
    // these keys, or with a value this version does not know, gets the default.
    public static final String SHOW_AUTO = "auto", SHOW_ALWAYS = "always", SHOW_OFF = "off";
    public static final String REAPPEAR_TOUCH = "touch", REAPPEAR_TIME = "time", REAPPEAR_MANUAL = "manual";
    public static final String SHORTCUT_NONE = "none", SHORTCUT_SELECT = "select", SHORTCUT_L3R3 = "l3r3",
            SHORTCUT_SELECT_R3 = "select_r3";
    static final String[] SHOW = {SHOW_AUTO, SHOW_ALWAYS, SHOW_OFF};
    static final String[] REAPPEAR = {REAPPEAR_TOUCH, REAPPEAR_TIME, REAPPEAR_MANUAL};
    static final String[] SHORTCUT = {SHORTCUT_NONE, SHORTCUT_SELECT, SHORTCUT_L3R3, SHORTCUT_SELECT_R3};
    static final int MAX_SECONDS = 60, MAX_DEAD_ZONE = 60;

    public String show;
    public boolean hideOnPad;
    public String reappear;
    public int reappearSeconds;
    public String shortcut;
    /** The analog stick starts where the finger lands. */
    public boolean floating;
    /** Of the analog stick, in percent of its radius. */
    public int deadZone;
    public boolean haptic;
    public int hapticStrength;

    public String layoutMode = MODE_DPAD;
    public int globalOpacity = 200;
    public boolean editEnabled = false;

    public static class ButtonConfig implements Cloneable {
        public String id;
        public float x;          // 0..1 normalized
        public float y;          // 0..1 normalized
        public float scale;      // 0.25..3.0
        public int opacity;      // 0..255
        public boolean visible = true;

        ButtonConfig(String id) { this.id = id; }

        ButtonConfig(String id, float x, float y, float scale, int opacity) {
            this.id = id;
            this.x = x; this.y = y; this.scale = scale; this.opacity = opacity;
        }

        @Override public ButtonConfig clone() {
            try { return (ButtonConfig) super.clone(); }
            catch (CloneNotSupportedException e) { return new ButtonConfig(id, x, y, scale, opacity); }
        }

        JSONObject toJson() throws JSONException {
            JSONObject o = new JSONObject();
            o.put("id", id);
            o.put("x", (double) x);
            o.put("y", (double) y);
            o.put("scale", (double) scale);
            o.put("opacity", opacity);
            o.put("visible", visible);
            return o;
        }

        static ButtonConfig fromJson(JSONObject o) throws JSONException {
            ButtonConfig b = new ButtonConfig(o.getString("id"));
            b.x = (float) o.optDouble("x", 0.5);
            b.y = (float) o.optDouble("y", 0.5);
            b.scale = (float) o.optDouble("scale", 1.0);
            b.opacity = o.optInt("opacity", 200);
            b.visible = o.optBoolean("visible", true);
            return b;
        }
    }

    public final SparseArray<ButtonConfig> buttonConfigs = new SparseArray<>();

    public static final int ID_DPAD = 1;
    public static final int ID_ANALOG = 2;
    public static final int ID_JUMP = 3;
    public static final int ID_ACTION = 4;
    public static final int ID_B = 5;
    public static final int ID_PAUSE = 6;
    public static final int ID_SUPER = 7;
    /** Only on the screen while the game has a use for them: TouchControlsView.offers. */
    public static final int ID_L1 = 8;
    public static final int ID_R1 = 9;

    public TouchControlsConfig() {
        setDefaults();
    }

    private void setDefaults() {
        layoutMode = MODE_DPAD;
        globalOpacity = 200;
        editEnabled = false;
        show = SHOW_AUTO;
        hideOnPad = true;
        reappear = REAPPEAR_TOUCH;
        reappearSeconds = 5;
        shortcut = SHORTCUT_NONE;
        floating = false;
        deadZone = 10;
        haptic = false;
        hapticStrength = 40;
        buttonConfigs.clear();
        putDefault(ID_DPAD, "dpad", 0.14f, 0.72f, 1.0f);
        putDefault(ID_ANALOG, "analog", 0.14f, 0.72f, 1.0f);
        putDefault(ID_JUMP, "jump", 0.88f, 0.72f, 1.0f);
        putDefault(ID_ACTION, "action", 0.79f, 0.84f, 1.0f);
        putDefault(ID_B, "b", 0.96f, 0.57f, 1.0f);
        putDefault(ID_PAUSE, "pause", 0.95f, 0.12f, 0.8f);
        putDefault(ID_SUPER, "super", 0.79f, 0.48f, 0.9f);
        putDefault(ID_L1, "l1", 0.14f, 0.34f, 0.9f);
        putDefault(ID_R1, "r1", 0.88f, 0.34f, 0.9f);
    }

    private void putDefault(int id, String name, float x, float y, float scale) {
        ButtonConfig button = new ButtonConfig(name, x, y, scale, 255);
        buttonConfigs.put(id, button);
    }

    public void resetToDefaults() {
        setDefaults();
    }

    public ButtonConfig getButtonConfig(int id) {
        return buttonConfigs.get(id);
    }

    public void setButtonConfig(int id, ButtonConfig config) {
        buttonConfigs.put(id, config);
    }

    public void removeButtonConfig(int id) {
        buttonConfigs.remove(id);
    }

    // ---- JSON Serialization ----

    public String toJson() {
        try {
            JSONObject root = new JSONObject();
            root.put("layoutMode", layoutMode);
            root.put("globalOpacity", globalOpacity);
            root.put("editEnabled", editEnabled);
            root.put("show", show);
            root.put("hideOnPad", hideOnPad);
            root.put("reappear", reappear);
            root.put("reappearSeconds", reappearSeconds);
            root.put("shortcut", shortcut);
            root.put("floating", floating);
            root.put("deadZone", deadZone);
            root.put("haptic", haptic);
            root.put("hapticStrength", hapticStrength);

            JSONArray buttons = new JSONArray();
            for (int i = 0; i < buttonConfigs.size(); i++) {
                buttons.put(buttonConfigs.valueAt(i).toJson());
            }
            root.put("buttons", buttons);
            return root.toString();
        } catch (JSONException e) {
            Log.e(TAG, "serialize failed", e);
            return "{}";
        }
    }

    public void fromJson(String json) {
        try {
            JSONObject root = new JSONObject(json);
            String savedMode = root.optString("layoutMode", MODE_DPAD);
            layoutMode = MODE_ANALOG.equals(savedMode) ? MODE_ANALOG : MODE_DPAD;
            globalOpacity = clamp(root.optInt("globalOpacity", 200), 0, 255);
            editEnabled = root.optBoolean("editEnabled", false);
            show = oneOf(SHOW, root.optString("show"));
            hideOnPad = root.optBoolean("hideOnPad", true);
            reappear = oneOf(REAPPEAR, root.optString("reappear"));
            reappearSeconds = clamp(root.optInt("reappearSeconds", 5), 1, MAX_SECONDS);
            shortcut = oneOf(SHORTCUT, root.optString("shortcut"));
            floating = root.optBoolean("floating", false);
            deadZone = clamp(root.optInt("deadZone", 10), 0, MAX_DEAD_ZONE);
            haptic = root.optBoolean("haptic", false);
            hapticStrength = clamp(root.optInt("hapticStrength", 40), 0, 100);

            buttonConfigs.clear();
            JSONArray buttons = root.optJSONArray("buttons");
            if (buttons != null) {
                for (int i = 0; i < buttons.length(); i++) {
                    JSONObject o = buttons.getJSONObject(i);
                    ButtonConfig bc = ButtonConfig.fromJson(o);
                    int id = buttonIdFromString(bc.id);
                    if (id == 0) continue;
                    bc.x = clamp(bc.x, 0.0f, 1.0f);
                    bc.y = clamp(bc.y, 0.0f, 1.0f);
                    bc.scale = clamp(bc.scale, 0.25f, 3.0f);
                    bc.opacity = clamp(bc.opacity, 0, 255);
                    buttonConfigs.put(id, bc);
                }
            }
            addMissingDefaults();
        } catch (JSONException e) {
            Log.e(TAG, "deserialize failed", e);
            setDefaults();
        }
    }

    /** `value` when it is in the list, else the first one, which is the default. */
    private static String oneOf(String[] known, String value) {
        for (String one : known) if (one.equals(value)) return one;
        return known[0];
    }

    private void addMissingDefaults() {
        TouchControlsConfig defaults = new TouchControlsConfig();
        for (int i = 0; i < defaults.buttonConfigs.size(); i++) {
            int id = defaults.buttonConfigs.keyAt(i);
            if (buttonConfigs.get(id) == null) {
                buttonConfigs.put(id, defaults.buttonConfigs.get(id).clone());
            }
        }
    }

    private static int buttonIdFromString(String id) {
        switch (id) {
            case "dpad": return ID_DPAD;
            case "analog": return ID_ANALOG;
            case "jump": return ID_JUMP;
            case "action": return ID_ACTION;
            case "b": return ID_B;
            case "pause": return ID_PAUSE;
            case "super": return ID_SUPER;
            case "l1": return ID_L1;
            case "r1": return ID_R1;
            default: return 0;
        }
    }

    // ---- Persistence ----

    public void save(Context context) {
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
                .edit()
                .putString(KEY_CONFIG, toJson())
                .apply();
    }

    public static TouchControlsConfig load(Context context) {
        TouchControlsConfig config = new TouchControlsConfig();
        SharedPreferences preferences =
                context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
        String saved = preferences.getString(KEY_CONFIG, null);
        if (saved != null) {
            config.fromJson(saved);
            return config;
        }

        File file = new File(context.getFilesDir(), LEGACY_FILE_NAME);
        if (!file.exists()) return config;
        try (BufferedReader br = new BufferedReader(new FileReader(file))) {
            StringBuilder sb = new StringBuilder();
            String line;
            while ((line = br.readLine()) != null) sb.append(line);
            config.fromJson(sb.toString());
            config.save(context);
        } catch (Exception e) {
            Log.e(TAG, "load failed", e);
        }
        return config;
    }

    public static boolean hasSavedConfig(Context context) {
        return context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
                .contains(KEY_CONFIG)
                || new File(context.getFilesDir(), LEGACY_FILE_NAME).exists();
    }

    private static int clamp(int value, int min, int max) {
        return Math.max(min, Math.min(max, value));
    }

    private static float clamp(float value, float min, float max) {
        if (Float.isNaN(value) || Float.isInfinite(value)) return min;
        return Math.max(min, Math.min(max, value));
    }
}
