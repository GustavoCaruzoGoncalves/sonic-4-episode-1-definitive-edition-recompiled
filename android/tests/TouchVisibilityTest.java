package com.sonic4recomp;

/** The rules of TouchVisibility, on a PC. See run.sh. */
public final class TouchVisibilityTest {
    private static int bad;
    private static long now;
    private static TouchControlsConfig config;
    private static TouchVisibility v;

    private static final int CROSS = 1 << 14, SELECT = 1, L3 = 2, R3 = 4;

    private static void ok(boolean value, String what) {
        if (!value) { bad++; System.out.println("FAILED: " + what); }
    }

    private static void start(String show, String reappear, String shortcut) {
        config = new TouchControlsConfig();
        config.show = show; config.reappear = reappear; config.shortcut = shortcut;
        v = new TouchVisibility(config);
        now = 100000;
    }

    /** `ms` with the same buttons down, looking ten times a second. True when the settings changed. */
    private static boolean hold(boolean controller, int held, int ms) {
        boolean changed = false;
        for (int t = 0; t < ms; t += 100, now += 100) changed |= v.update(controller, held, false, now);
        return changed;
    }

    public static void main(String[] args) {
        // As it always was: hidden while a controller is the last thing used, back at a touch, which counts.
        start("auto", "touch", "none");
        hold(false, 0, 500); ok(v.shown(), "shown without a controller");
        hold(true, 0, 200); ok(!v.shown(), "hidden with a controller");
        ok(v.touched(now) && v.shown(), "a touch brings them back and presses");
        hold(true, CROSS, 2800); ok(v.shown(), "for three seconds");
        hold(true, CROSS, 400); ok(!v.shown(), "and away again");
        ok(!hold(true, SELECT, 2000) && config.show.equals("auto"), "no shortcut by default");
        config.hideOnPad = false; hold(true, CROSS, 200); ok(v.shown(), "not hidden when told not to");

        start("always", "manual", "none");
        hold(true, CROSS, 300); ok(v.shown(), "always");

        start("off", "touch", "none");
        hold(false, 0, 200); ok(!v.shown() && !v.touched(now), "off takes no touch");
        v.update(false, 0, true, now); ok(v.shown(), "arranging shows them");

        start("auto", "time", "none");
        config.reappearSeconds = 2;
        hold(true, CROSS, 200); ok(!v.shown() && !v.touched(now), "time: hidden, and a touch does nothing");
        hold(true, 0, 1500); ok(!v.shown(), "time: not yet");
        hold(true, 0, 700); ok(v.shown() && v.touched(now), "time: back");
        hold(true, TouchVisibility.STICK, 100); ok(!v.shown(), "a stick is use too");

        start("auto", "manual", "l3r3");
        hold(true, CROSS, 200); hold(true, 0, 90000); ok(!v.shown() && !v.touched(now), "manual: stays away");
        ok(!hold(true, L3 | R3, 800) && v.shown(), "manual: the shortcut brings them back");
        hold(true, 0, 1000); ok(v.shown(), "manual: and they stay");
        ok(hold(true, L3 | R3, 800) && !v.shown() && config.show.equals("off"), "the shortcut turns them off");
        ok(!hold(true, L3 | R3, 3000), "once each time it is held");
        hold(true, 0, 200);
        ok(hold(true, L3 | R3, 800) && v.shown() && config.show.equals("auto"), "and on again");
        hold(true, 0, 100); hold(true, CROSS, 100); ok(!v.shown(), "until the controller is used");
        hold(false, 0, 100); ok(v.shown(), "back when the controller is gone");

        start("auto", "manual", "select");
        hold(true, SELECT, 300); ok(v.shown(), "not the shortcut yet");
        hold(true, 0, 100); ok(!v.shown(), "a short press was use of the controller");
        start("auto", "touch", "select_r3");
        hold(true, 0, 200); hold(true, SELECT | R3, 700); hold(true, 0, 5000);
        ok(v.shown(), "touch: brought back by the shortcut, they stay");
        hold(true, CROSS, 100); ok(!v.shown(), "touch: until the controller is used");

        System.out.println(bad == 0 ? "touch visibility: all good" : bad + " failed");
        System.exit(bad == 0 ? 0 : 1);
    }
}
