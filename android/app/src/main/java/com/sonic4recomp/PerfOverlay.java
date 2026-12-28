package com.sonic4recomp;

import android.app.Activity;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Rect;
import android.os.BatteryManager;
import android.os.Handler;
import android.os.Looper;
import android.system.ErrnoException;
import android.system.Os;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

import java.nio.ByteBuffer;

/**
 * The Android side of the performance overlay. The runtime prepares the picture; this shows it
 * in the interface layer, which the system puts over the game anyway, so the game's own frames
 * carry no extra work. Also here: the two-finger double tap, the parts of the screen to keep
 * clear, and the battery temperature.
 */
final class PerfOverlay {
    // Many phones take three fingers for screenshots and cancel the touch.
    private static final int FINGERS = 2;
    private static final int DOWN_MS = 150, TAP_MS = 300, BETWEEN_MS = 350, SLOP_DP = 24;

    private static final int SHOWN_MS = 200, HIDDEN_MS = 500;

    private final Activity activity;
    private final Panel panel;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable tick = this::tick;
    private boolean running;
    private final float density;
    private final float[] downX = new float[FINGERS], downY = new float[FINGERS];
    private int fingers;
    private boolean possible;
    private long firstTap;
    private int cutoutLeft, cutoutRight;

    private final BroadcastReceiver battery = new BroadcastReceiver() {
        @Override
        public void onReceive(Context context, Intent intent) {
            int tenths = intent.getIntExtra(BatteryManager.EXTRA_TEMPERATURE, 0);
            if (tenths > 0) nativeSetBattery(tenths / 10f);
        }
    };

    PerfOverlay(Activity activity, ViewGroup root) {
        this.activity = activity;
        panel = new Panel(activity);
        root.addView(panel, new ViewGroup.LayoutParams(1, 1));
        density = activity.getResources().getDisplayMetrics().density;
        try {
            Os.setenv("PS3RECOMP_DISPLAY_DENSITY", Float.toString(density), true);
        } catch (ErrnoException ignored) {
            // The runtime then sizes the overlay by resolution alone.
        }
        activity.registerReceiver(battery, new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
    }

    void resume() {
        if (running) return;
        running = true;
        tick();
    }

    void pause() {
        running = false;
        handler.removeCallbacks(tick);
    }

    void toggle() {
        nativeToggle();
        if (running) tick();
    }

    private void tick() {
        handler.removeCallbacks(tick);
        boolean visible = nativeVisible();
        if (visible) panel.refresh();
        else panel.hide();
        handler.postDelayed(tick, visible ? SHOWN_MS : HIDDEN_MS);
    }

    void close() {
        pause();
        activity.unregisterReceiver(battery);
    }

    void setCutout(int left, int right) {
        cutoutLeft = left;
        cutoutRight = right;
        updateInsets();
    }

    /** Keeps the panel off the cutout, the settings button and any touch button in the corner. */
    void updateInsets() {
        TouchControlsView controls = Sonic4Activity.getControlsView();
        int button = Math.round(Sonic4Activity.SETTINGS_BUTTON_END_DP * density);
        int right = controls == null ? 0 : controls.topRightReserved();
        nativeSetInsets(cutoutLeft, cutoutRight, Math.max(0, button - cutoutLeft), Math.max(0, right - cutoutRight));
    }

    /**
     * Watches every touch without consuming any. The gesture is two quick taps, each with two
     * fingers that land together away from the touch controls and leave without moving.
     */
    void watch(MotionEvent event) {
        int action = event.getActionMasked();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
                fingers = 0;
                possible = nativeGestureOn();
                // fall through
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (!possible) return;
                int i = event.getActionIndex();
                TouchControlsView controls = Sonic4Activity.getControlsView();
                if (fingers == FINGERS || event.getEventTime() - event.getDownTime() > DOWN_MS
                        || (controls != null && (controls.isEditMode()
                                || controls.isControlAt(event.getX(i), event.getY(i))))) {
                    possible = false;
                    return;
                }
                downX[fingers] = event.getX(i);
                downY[fingers++] = event.getY(i);
                return;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; possible && i < event.getPointerCount(); i++)
                    possible = nearStart(event.getX(i), event.getY(i));
                return;
            case MotionEvent.ACTION_UP:
                boolean tap = possible && fingers == FINGERS
                        && event.getEventTime() - event.getDownTime() <= TAP_MS;
                possible = false;
                if (tap && firstTap != 0 && event.getDownTime() - firstTap <= BETWEEN_MS) {
                    firstTap = 0;
                    toggle();
                } else {
                    firstTap = tap ? event.getEventTime() : 0;
                }
                return;
            case MotionEvent.ACTION_CANCEL:
                possible = false;
                firstTap = 0;
                return;
            default:
        }
    }

    private boolean nearStart(float x, float y) {
        for (int i = 0; i < fingers; i++)
            if (Math.hypot(x - downX[i], y - downY[i]) < SLOP_DP * density) return true;
        return false;
    }

    /** The picture at its place; as large as itself, so that updates redraw nothing else. */
    private static final class Panel extends View {
        private final Paint paint = new Paint(Paint.FILTER_BITMAP_FLAG);
        private final Rect bounds = new Rect();
        private final int[] place = new int[6];
        private ByteBuffer pixels;
        private Bitmap bitmap;
        private int version;

        Panel(Context context) {
            super(context);
            setVisibility(GONE);
            setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);
        }

        void hide() {
            version = 0;
            if (getVisibility() != GONE) setVisibility(GONE);
        }

        void refresh() {
            int next = nativePicture(pixels, version, place);
            if (next < 0) {
                pixels = ByteBuffer.allocateDirect(place[2] * place[3] * 4);
                next = nativePicture(pixels, version, place);
            }
            if (next <= 0) return;
            version = next;
            int w = place[2], h = place[3];
            if (bitmap == null || bitmap.getWidth() != w || bitmap.getHeight() != h)
                bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
            pixels.rewind();
            bitmap.copyPixelsFromBuffer(pixels);

            // The picture is laid out in the pixels of the game's surface.
            View root = (View) getParent();
            float sx = root.getWidth() > 0 ? root.getWidth() / (float) place[4] : 1f;
            float sy = root.getHeight() > 0 ? root.getHeight() / (float) place[5] : 1f;
            int vw = Math.round(w * sx), vh = Math.round(h * sy);
            ViewGroup.LayoutParams size = getLayoutParams();
            if (size.width != vw || size.height != vh) {
                size.width = vw;
                size.height = vh;
                setLayoutParams(size);
            }
            setTranslationX(Math.round(place[0] * sx));
            setTranslationY(Math.round(place[1] * sy));
            if (getVisibility() != VISIBLE) setVisibility(VISIBLE);
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            if (bitmap == null) return;
            bounds.set(0, 0, getWidth(), getHeight());
            canvas.drawBitmap(bitmap, null, bounds, paint);
        }
    }

    private static native int nativePicture(ByteBuffer pixels, int shown, int[] place);

    private static native void nativeToggle();

    static native boolean nativeVisible();

    private static native boolean nativeGestureOn();

    private static native void nativeSetInsets(int left, int right, int topLeft, int topRight);

    private static native void nativeSetBattery(float celsius);
}
