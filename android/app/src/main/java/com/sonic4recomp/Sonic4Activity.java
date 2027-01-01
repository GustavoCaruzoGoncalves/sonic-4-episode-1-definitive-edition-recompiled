package com.sonic4recomp;

import android.app.AlertDialog;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ActivityInfo;
import android.os.Build;
import android.os.Bundle;
import android.os.PowerManager;
import android.os.Process;
import android.system.ErrnoException;
import android.system.Os;
import android.view.DisplayCutout;
import android.view.Display;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.ImageView;
import android.widget.RelativeLayout;

import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLControllerManager;

import java.io.File;
import java.io.IOException;
import java.util.Scanner;

/**
 * Hosts the native runtime (libmain.so). Runs in its own ":game" process
 * because the runtime cannot be started twice in one process.
 *
 * Hosts the touch control overlay with customizable layout.
 */
public class Sonic4Activity extends SDLActivity {
    static final String ACTION_STOP = "com.sonic4recomp.STOP_GAME";
    private static final int HUD_MIN_OPACITY = 90;
    private static final int SETTINGS_BUTTON_SIZE_DP = 44;
    /** Right edge of that button, with a little room. */
    static final int SETTINGS_BUTTON_END_DP = 8 + SETTINGS_BUTTON_SIZE_DP + 4;

    public static TouchControlsView sControlsView;
    private BroadcastReceiver stopReceiver;
    private BroadcastReceiver powerReceiver;
    private AlertDialog menu;
    private PerfOverlay overlay;
    private ImageView hudButton;

    @Override
    protected String[] getLibraries() {
        String title = installedEdition(this);
        boolean own = new File(getApplicationInfo().nativeLibraryDir, "libmain_" + title + ".so").isFile();
        return new String[] { "SDL2", own ? "main_" + title : "main" };
    }

    /** Title ID of the game in the files folder, which holds one edition at a time. docs/REGIONS.md */
    static String installedEdition(Context context) {
        String[] games = new File(context.getFilesDir(), "dev_hdd0/game").list();
        if (games != null) {
            for (String game : games) {
                if (game.matches("NP[A-Z]B[0-9]{5}")) return game;
            }
        }
        return "NPEB00153";
    }

    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected String[] getArguments() {
        return new String[] { new File(getFilesDir(), "EBOOT.elf").getAbsolutePath() };
    }

    private int displayHz = 60, voteHz = 60;
    private MotionSensors motion;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        // The launcher validates and prepares the game before starting this activity; this
        // only covers Android restoring it after the files were removed.
        if (!new File(getFilesDir(), "EBOOT.elf").isFile()) {
            super.onCreate(savedInstanceState);
            finish();
            return;
        }
        super.onCreate(savedInstanceState);
        SessionTracker.start(this);
        listenForStop();
        overlay = new PerfOverlay(this, (ViewGroup) getContentView());
        motion = new MotionSensors(this);
        reportCutout();
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        applyImmersive();
        applyDisplayMode();
        lockSurfaceFrameRate();
        View content = getContentView();
        if (content instanceof ViewGroup) {
            ((ViewGroup) content).setMotionEventSplittingEnabled(true);
            TouchControlsConfig config = TouchControlsConfig.load(this);
            sControlsView = new TouchControlsView(this, config);
            ((ViewGroup) content).addView(sControlsView, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
            sControlsView.addOnLayoutChangeListener((v, l, t, r, b, ol, ot, or, ob) -> overlay.updateInsets());

            // The menu button (top left corner)
            addSettingsButton((ViewGroup) content);
        }
        getWindow().getDecorView().post(this::applyImmersive);
        // SECURITY: Removed FLAG_SECURE in TouchControlsView to test touch pass-through
    }

    /** Lets the launcher, which runs in another process, close the game cleanly. */
    private void listenForStop() {
        stopReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                finish();
            }
        };
        IntentFilter filter = new IntentFilter(ACTION_STOP);
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(stopReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(stopReceiver, filter);
        }
        powerReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                reportPowerSave();
            }
        };
        registerReceiver(powerReceiver, new IntentFilter(PowerManager.ACTION_POWER_SAVE_MODE_CHANGED));
        reportPowerSave();
    }

    /** Battery saver holds the clocks down: the automatic resolution then does not climb. */
    private void reportPowerSave() {
        PowerManager power = (PowerManager) getSystemService(POWER_SERVICE);
        nativeSetPowerSave(power != null && power.isPowerSaveMode());
    }

    /** Back opens a menu; the game itself would swallow the key. Gamepads keep theirs. */
    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_GAMEPAD)) {
            padUsed(event.getDeviceId());
            if (menuShortcut(event)) {
                showGameMenu();
                return true;
            }
        }
        if (event.getKeyCode() == KeyEvent.KEYCODE_BACK
                && !event.isFromSource(InputDevice.SOURCE_GAMEPAD)
                && !event.isFromSource(InputDevice.SOURCE_JOYSTICK)) {
            if (event.getAction() == KeyEvent.ACTION_UP && !event.isCanceled()) showGameMenu();
            return true;
        }
        return super.dispatchKeyEvent(event);
    }

    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if (event.isFromSource(InputDevice.SOURCE_JOYSTICK)) padUsed(event.getDeviceId());
        return super.dispatchGenericMotionEvent(event);
    }

    private void padUsed(int deviceId) {
        if (motion != null && deviceId >= 0) motion.used(deviceId);
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        if (overlay != null) overlay.watch(event);
        return super.dispatchTouchEvent(event);
    }

    private boolean startHeld, selectHeld;

    /** Start and Select together, as + and - on the Switch. */
    private boolean menuShortcut(KeyEvent event) {
        boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
        if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_START) startHeld = down;
        else if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_SELECT) selectHeld = down;
        else return false;
        return down && event.getRepeatCount() == 0 && startHeld && selectHeld;
    }

    /** What was chosen goes elsewhere: the stage stays paused. */
    private boolean menuLeaves;

    private void showGameMenu() {
        if (menu != null && menu.isShowing()) return;
        Context texts = TouchControlsSettingsActivity.localized(this, getIntent());
        CharSequence[] items = {
                texts.getString(R.string.game_resume),
                texts.getString(PerfOverlay.nativeVisible() ? R.string.overlay_hide : R.string.overlay_show),
                texts.getString(R.string.touch_title),
                texts.getString(R.string.game_launcher),
                texts.getString(R.string.game_quit),
        };
        menuLeaves = false;
        menu = new AlertDialog.Builder(this, R.style.LauncherDialog)
                .setItems(items, (dialog, which) -> {
                    menuLeaves = which > 1;
                    if (which == 1) overlay.toggle();
                    else if (which == 2) openTouchSettings();
                    else if (which == 3) startActivity(new Intent(this, LauncherActivity.class)
                            .addFlags(Intent.FLAG_ACTIVITY_REORDER_TO_FRONT));
                    else if (which == 4) finish();
                })
                .create();
        // What is still held when the menu opens is let go over the menu: the game has to know.
        menu.setOnKeyListener((dialog, key, event) -> {
            if (event.isFromSource(InputDevice.SOURCE_GAMEPAD) && event.getAction() == KeyEvent.ACTION_UP) {
                menuShortcut(event);
                SDLControllerManager.onNativePadUp(event.getDeviceId(), key);
            }
            return false;
        });
        menu.setOnDismissListener(dialog -> nativeMenuOpen(menuLeaves ? -1 : 0));
        nativeMenuOpen(1);
        menu.show();
    }

    private void openTouchSettings() {
        startActivity(new Intent(this, TouchControlsSettingsActivity.class)
                .putExtra(TouchControlsSettingsActivity.EXTRA_LANGUAGE,
                        getIntent().getStringExtra(TouchControlsSettingsActivity.EXTRA_LANGUAGE)));
    }

    private void addSettingsButton(ViewGroup root) {
        int sizeDp = SETTINGS_BUTTON_SIZE_DP;
        int sizePx = (int) (sizeDp * getResources().getDisplayMetrics().density);
        ImageView btn = new ImageView(this);
        hudButton = btn;
        updateHudButton();
        if (sControlsView != null) sControlsView.setLookListener(this::updateHudButton);
        btn.setElevation(8);
        RelativeLayout.LayoutParams lp = new RelativeLayout.LayoutParams(sizePx, sizePx);
        lp.addRule(RelativeLayout.ALIGN_PARENT_TOP);
        lp.addRule(RelativeLayout.ALIGN_PARENT_START);
        lp.setMargins(dp(8), dp(24), dp(8), dp(8));
        btn.setLayoutParams(lp);
        btn.setContentDescription(TouchControlsSettingsActivity.localized(this, getIntent())
                .getString(R.string.game_menu));
        btn.setOnClickListener(v -> showGameMenu());
        btn.setOnLongClickListener(v -> {
            // Quick toggle edit mode
            if (sControlsView != null) {
                boolean editing = !sControlsView.isEditMode();
                sControlsView.setEditMode(editing);
                TouchControlsConfig cfg = sControlsView.getConfig();
                cfg.editEnabled = editing;
                cfg.save(Sonic4Activity.this);
                sControlsView.saveConfig();
            }
            return true;
        });
        btn.setOnTouchListener((v, event) -> {     // smaller while held, as the other buttons
            int action = event.getActionMasked();
            if (action == MotionEvent.ACTION_DOWN) pressHud(v, 0.94f);
            else if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_CANCEL) pressHud(v, 1f);
            return false;
        });
        root.addView(btn);
    }

    private static void pressHud(View button, float scale) {
        button.setScaleX(scale);
        button.setScaleY(scale);
    }

    /** The HUD button in the design and opacity of the others, but never too faint to be found again. */
    private void updateHudButton() {
        if (hudButton == null || sControlsView == null) return;
        boolean editing = sControlsView.isEditMode();
        // Off is off: the menu of the Back gesture still opens the touch options.
        hudButton.setVisibility(sControlsView.isOff() ? View.GONE : View.VISIBLE);
        if (overlay != null) overlay.updateInsets();
        hudButton.setImageBitmap(ButtonLook.hud(this, sControlsView.getDesign(), editing));
        hudButton.setImageAlpha(editing ? 255 : Math.max(HUD_MIN_OPACITY, sControlsView.getGlobalOpacity()));
    }

    public static TouchControlsView getControlsView() {
        return sControlsView;
    }

    @Override
    protected void onResume() {
        super.onResume();
        applyImmersive();
        applyDisplayMode();
        if (sControlsView != null) sControlsView.invalidate();
        if (motion != null) motion.resume();
        if (overlay != null) {
            overlay.updateInsets();   // the buttons may have been moved
            overlay.resume();
        }
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersive();
        else if (sControlsView != null) sControlsView.releaseAll();
    }

    @Override
    protected void onPause() {
        if (sControlsView != null) {
            sControlsView.releaseAll();
            sControlsView.saveConfig();
        }
        if (motion != null) motion.pause();
        if (overlay != null) overlay.pause();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        boolean finishing = isFinishing();
        SessionTracker.end(this);
        if (stopReceiver != null) unregisterReceiver(stopReceiver);
        if (powerReceiver != null) unregisterReceiver(powerReceiver);
        if (overlay != null) overlay.close();
        if (motion != null) motion.close();
        if (menu != null) menu.dismiss();
        super.onDestroy();
        if (finishing) Process.killProcess(Process.myPid());
    }

    /** PS3RECOMP_FPS_LIMIT as the runtime will read it: 0 is unlimited, 60 when absent. */
    private int fpsLimit() {
        int limit = 60;
        for (File root : new File[] {getFilesDir(), getExternalFilesDir(null)}) {
            if (root == null) continue;
            try (Scanner lines = new Scanner(new File(root, "bench.env"), "UTF-8")) {
                while (lines.hasNextLine()) {
                    String line = lines.nextLine().trim();
                    if (line.startsWith("PS3RECOMP_FPS_LIMIT="))
                        limit = Integer.parseInt(line.substring(line.indexOf('=') + 1).trim());
                }
            } catch (IOException | NumberFormatException ignored) {
                // No file or no usable value: keep what we have.
            }
        }
        return limit;
    }

    /**
     * Picks the display mode for the chosen frame rate limit: the slowest one that
     * covers it, or the fastest one there is. The runtime presents no faster than
     * that; the game's own speed does not depend on it.
     */
    private void applyDisplayMode() {
        Display display = Build.VERSION.SDK_INT >= 30 ? getDisplay() : getWindowManager().getDefaultDisplay();
        if (display == null) return;
        int limit = fpsLimit();
        float wanted = limit <= 0 ? Float.MAX_VALUE : Math.max(limit, 60);
        Display.Mode best = null;
        for (Display.Mode mode : display.getSupportedModes())
            if (best == null || betterMode(mode, best, wanted)) best = mode;
        if (best == null) return;
        displayHz = Math.max(60, Math.round(best.getRefreshRate()));
        voteHz = limit <= 0 ? displayHz : Math.min(Math.max(limit, 60), displayHz);
        try {
            Os.setenv("PS3RECOMP_DISPLAY_HZ", Integer.toString(displayHz), true);
        } catch (ErrnoException ignored) {
            // The runtime then uses the limit as it is.
        }
        WindowManager.LayoutParams params = getWindow().getAttributes();
        params.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(params);
        if (Build.VERSION.SDK_INT >= 35) getWindow().setFrameRateBoostOnTouchEnabled(false);
    }

    private static boolean betterMode(Display.Mode a, Display.Mode b, float wanted) {
        float ra = a.getRefreshRate(), rb = b.getRefreshRate();
        if (Math.abs(ra - rb) > 1.5f) {
            boolean coversA = ra >= wanted - 1.5f, coversB = rb >= wanted - 1.5f;
            if (coversA != coversB) return coversA;
            return coversA ? ra < rb : ra > rb;
        }
        return a.getPhysicalWidth() * a.getPhysicalHeight() > b.getPhysicalWidth() * b.getPhysicalHeight();
    }

    private void lockSurfaceFrameRate() {
        if (Build.VERSION.SDK_INT < 30 || mSurface == null) return;
        mSurface.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) { voteFrameRate(holder); }
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                voteFrameRate(holder);
            }
            @Override public void surfaceDestroyed(SurfaceHolder holder) {}
        });
    }

    private void voteFrameRate(SurfaceHolder holder) {
        Surface surface = holder.getSurface();
        if (surface == null || !surface.isValid()) return;
        if (Build.VERSION.SDK_INT >= 31)
            surface.setFrameRate(voteHz, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,
                    Surface.CHANGE_FRAME_RATE_ALWAYS);
        else
            surface.setFrameRate(voteHz, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
    }

    private void applyImmersive() {
        Window window = getWindow();
        WindowManager.LayoutParams attrs = window.getAttributes();
        attrs.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        window.setAttributes(attrs);
        if (Build.VERSION.SDK_INT >= 30) {
            window.setDecorFitsSystemWindows(false);
            WindowInsetsController controller = window.getInsetsController();
            if (controller != null) {
                controller.hide(WindowInsets.Type.statusBars() | WindowInsets.Type.navigationBars());
                controller.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            }
        }
        View decor = window.getDecorView();
        decor.setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                        | View.SYSTEM_UI_FLAG_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                        | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                        | View.SYSTEM_UI_FLAG_LAYOUT_STABLE);
    }

    /**
     * Tells the renderer how much of each side the camera cutout covers. The scene still fills
     * the whole display; only the HUD is kept clear. Also called when the phone is turned over.
     */
    private void reportCutout() {
        getWindow().getDecorView().setOnApplyWindowInsetsListener((view, insets) -> {
            DisplayCutout cutout = insets.getDisplayCutout();
            int left = cutout == null ? 0 : cutout.getSafeInsetLeft();
            int right = cutout == null ? 0 : cutout.getSafeInsetRight();
            nativeSetCutout(left, right);
            overlay.setCutout(left, right);
            return view.onApplyWindowInsets(insets);
        });
    }

    private int dp(int v) {
        return Math.round(v * getResources().getDisplayMetrics().density);
    }

    /** Called by the game (android_sdl_main.cpp): the controller with this vendor and product can vibrate. */
    boolean controllerHasRumble(int vendor, int product) {
        return ControllerRumble.of(vendor, product) != null;
    }

    /** Called by the game: both motors, 0 to 65535, for so long; 0 and 0 stop them. */
    void controllerRumble(int vendor, int product, int low, int high, int millis) {
        ControllerRumble.play(vendor, product, low, high, millis);
    }

    static native void nativeSetPad(int buttons, int lx, int ly);

    /** Look of the on-screen buttons * 2, plus 1 while a controller is in use; -1 before the game reads input. */
    static native int nativeButtonLook();

    /** CELL_PAD_CTRL_* bits held on the controllers, plus TouchVisibility.STICK. */
    static native int nativePadHeld();

    /** The game shows L1 or R1 on the screen it is on. */
    static native boolean nativeShouldersWanted();

    private static native void nativeMenuOpen(int state);
    private static native void nativeSetPowerSave(boolean on);

    private static native void nativeSetCutout(int left, int right);
}
