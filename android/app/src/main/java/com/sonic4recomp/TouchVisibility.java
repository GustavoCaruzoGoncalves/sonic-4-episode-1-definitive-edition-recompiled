package com.sonic4recomp;

/**
 * Whether the touch controls are on the screen: the player's choice, a controller in use, and
 * the shortcut on that controller. The same rules as runtime/switch/touch/nx_touch.c. Knows
 * nothing of Android, so it can be tested on a PC (android/tests).
 */
final class TouchVisibility {
    /** Added to the buttons by the runtime while a stick is off its centre. */
    static final int STICK = 1 << 16;
    static final long SHOWN_AFTER_TOUCH_MS = 3000, HOLD_MS = 600;

    private static final int SELECT = 1, L3 = 1 << 1, R3 = 1 << 2;

    private final TouchControlsConfig config;
    private boolean shown = true, hidden, forced;
    private long lastTouch = -SHOWN_AFTER_TOUCH_MS, lastPad;
    private boolean comboHeld, comboDone, ignorePad;
    private long comboSince;

    TouchVisibility(TouchControlsConfig config) { this.config = config; }

    boolean shown() { return shown; }

    /** Whether the first touch on hidden controls brings them back and presses what is under it. */
    private boolean wakesOnTouch() {
        return !TouchControlsConfig.SHOW_OFF.equals(config.show)
                && TouchControlsConfig.REAPPEAR_TOUCH.equals(config.reappear);
    }

    /** A finger is on the screen. False when it must not press anything. */
    boolean touched(long now) {
        lastTouch = now;
        if (wakesOnTouch()) shown = true;
        return shown;
    }

    private static int combo(String shortcut) {
        switch (shortcut) {
            case TouchControlsConfig.SHORTCUT_SELECT: return SELECT;
            case TouchControlsConfig.SHORTCUT_L3R3: return L3 | R3;
            case TouchControlsConfig.SHORTCUT_SELECT_R3: return SELECT | R3;
            default: return 0;
        }
    }

    /**
     * One look at the controllers.
     *
     * @param controller a controller is what the player uses now
     * @param held       its buttons that are down (CELL_PAD_CTRL_* bits), and {@link #STICK}
     * @return true when the shortcut changed the settings, which then have to be saved
     */
    boolean update(boolean controller, int held, boolean editing, long now) {
        int combo = combo(config.shortcut), buttons = held & ~STICK;
        boolean all = combo != 0 && (buttons & combo) == combo, changed = false, tapped = false;
        if (all && !comboHeld) comboSince = now;
        comboHeld = all;
        // Part of the shortcut, or what is still held after it, is not yet use of the
        // controller. Let go too early to be the shortcut, it was.
        if (buttons != 0 && (buttons & ~combo) == 0) {
            ignorePad = true;
        } else if (buttons == 0) {
            tapped = ignorePad && !comboDone;
            ignorePad = false;
            comboDone = false;
        } else if (!comboDone) {
            ignorePad = false;
        }
        boolean pad = ((buttons != 0 || tapped) && !ignorePad) || (held & STICK) != 0;
        if (pad) {
            lastPad = now;
            forced = false;
        }

        if (all && !comboDone && now - comboSince >= HOLD_MS && !editing) {
            comboDone = true;
            if (TouchControlsConfig.SHOW_OFF.equals(config.show)) {
                config.show = TouchControlsConfig.SHOW_AUTO;
                changed = forced = true;
                hidden = false;
            } else if (!shown) {
                forced = true;
                hidden = false;
            } else {
                config.show = TouchControlsConfig.SHOW_OFF;
                changed = true;
            }
        }

        if (!controller || !config.hideOnPad || !TouchControlsConfig.SHOW_AUTO.equals(config.show)) {
            hidden = false;
        } else if (TouchControlsConfig.REAPPEAR_TOUCH.equals(config.reappear)) {
            hidden = !forced && now >= lastTouch + SHOWN_AFTER_TOUCH_MS;
        } else if (pad) {
            hidden = true;
        } else if (TouchControlsConfig.REAPPEAR_TIME.equals(config.reappear)
                && now - lastPad >= config.reappearSeconds * 1000L) {
            hidden = false;
        }
        shown = editing || !hidden && !TouchControlsConfig.SHOW_OFF.equals(config.show);
        return changed;
    }
}
