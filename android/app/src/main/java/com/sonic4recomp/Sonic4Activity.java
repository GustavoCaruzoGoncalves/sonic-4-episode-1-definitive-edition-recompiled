package com.sonic4recomp;

import android.content.pm.ActivityInfo;
import android.os.Build;
import android.os.Bundle;
import android.os.Process;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;

import org.libsdl.app.SDLActivity;

/**
 * Hosts the native runtime (libmain.so). Runs in its own ":game" process
 * because the runtime cannot be started twice in one process.
 */
public class Sonic4Activity extends SDLActivity {
    private TouchControlsView controls;

    @Override
    protected String[] getLibraries() {
        return new String[] { "SDL2", "main" };
    }

    @Override
    public void setOrientationBis(int w, int h, boolean resizable, String hint) {
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
    }

    @Override
    protected String[] getArguments() {
        return new String[] { GameInstall.elf(this).getAbsolutePath() };
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        if (!GameInstall.isInstalled(this)) {
            super.onCreate(savedInstanceState);
            finish();
            return;
        }
        super.onCreate(savedInstanceState);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        applyImmersive();
        prefer60Hz();
        lockSurfaceFrameRate();
        View content = getContentView();
        if (content instanceof ViewGroup) {
            controls = new TouchControlsView(this);
            ((ViewGroup) content).addView(controls, new ViewGroup.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
        }
        getWindow().getDecorView().post(this::applyImmersive);
    }

    @Override
    protected void onResume() {
        super.onResume();
        applyImmersive();
        prefer60Hz();
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) applyImmersive();
        else if (controls != null) controls.releaseAll();
    }

    @Override
    protected void onPause() {
        if (controls != null) controls.releaseAll();
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        boolean finishing = isFinishing();
        super.onDestroy();
        // The guest has no clean shutdown path; end the game process with the activity.
        if (finishing) Process.killProcess(Process.myPid());
    }

    private void prefer60Hz() {
        Display display = Build.VERSION.SDK_INT >= 30 ? getDisplay() : getWindowManager().getDefaultDisplay();
        if (display == null) return;
        Display.Mode best = null;
        for (Display.Mode mode : display.getSupportedModes()) {
            if (Math.abs(mode.getRefreshRate() - 60f) > 1.5f) continue;
            if (best == null || mode.getPhysicalWidth() * mode.getPhysicalHeight()
                    > best.getPhysicalWidth() * best.getPhysicalHeight())
                best = mode;
        }
        if (best == null) return;
        WindowManager.LayoutParams params = getWindow().getAttributes();
        params.preferredDisplayModeId = best.getModeId();
        getWindow().setAttributes(params);
        if (Build.VERSION.SDK_INT >= 35) getWindow().setFrameRateBoostOnTouchEnabled(false);
    }

    // preferredDisplayModeId only fixes the base mode; without a vote on the
    // game surface SurfaceFlinger's content heuristic may still pick 120 Hz.
    private void lockSurfaceFrameRate() {
        if (Build.VERSION.SDK_INT < 30 || mSurface == null) return;
        mSurface.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override
            public void surfaceCreated(SurfaceHolder holder) { voteFrameRate(holder); }

            @Override
            public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                voteFrameRate(holder);
            }

            @Override
            public void surfaceDestroyed(SurfaceHolder holder) {}
        });
    }

    private static void voteFrameRate(SurfaceHolder holder) {
        Surface surface = holder.getSurface();
        if (surface == null || !surface.isValid()) return;
        if (Build.VERSION.SDK_INT >= 31)
            surface.setFrameRate(60f, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,
                    Surface.CHANGE_FRAME_RATE_ALWAYS);
        else
            surface.setFrameRate(60f, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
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

    static native void nativeSetPad(int buttons, int lx, int ly);
}
