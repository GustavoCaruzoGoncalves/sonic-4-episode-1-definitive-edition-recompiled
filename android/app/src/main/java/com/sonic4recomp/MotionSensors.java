package com.sonic4recomp;

import android.app.Activity;
import android.content.Context;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorManager;
import android.hardware.display.DisplayManager;
import android.hardware.input.InputManager;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.system.Os;
import android.util.Log;
import android.view.Display;
import android.view.InputDevice;

/**
 * Motion controls: the sensors of the phone, or those of the controller connected to it.
 *
 * Everything happens on a thread of its own, and the sensors are only on while the game's own
 * option asks for them and the game is on the screen. SONIC4_MOTION_SOURCE is what the player
 * prefers ("controller" or "device"); the other one serves when that one has no sensor.
 * The axes are turned into the shared ones in runtime/common/motion.
 */
final class MotionSensors implements SensorEventListener, InputManager.InputDeviceListener,
        DisplayManager.DisplayListener {
    private static final String TAG = "Sonic4Motion";
    private static final int LOOK_MS = 250;
    /** 200 Hz: as fast as Android goes without a permission, and three samples for each step of the game. */
    private static final int PERIOD_US = 5000;
    private static final int NOTHING = 0, PHONE = 1, CONTROLLERS = 2;

    private final InputManager input;
    private final DisplayManager displays;
    private final SensorManager phone;
    private final Display display;
    private final HandlerThread thread = new HandlerThread("motion");
    private final Handler handler;
    private volatile int lastPad = -1;          // the controller last used

    // The sensor thread only.
    private boolean shown, decided, gyro;
    private int source = NOTHING, rotation, padSeen = -1;
    private String wish = "";
    private SensorManager from;
    private float gx, gy, gz;

    MotionSensors(Activity activity) {
        input = (InputManager) activity.getSystemService(Context.INPUT_SERVICE);
        displays = (DisplayManager) activity.getSystemService(Context.DISPLAY_SERVICE);
        phone = (SensorManager) activity.getSystemService(Context.SENSOR_SERVICE);
        display = Build.VERSION.SDK_INT >= 30 ? activity.getDisplay() : activity.getWindowManager().getDefaultDisplay();
        thread.start();
        handler = new Handler(thread.getLooper());
        input.registerInputDeviceListener(this, handler);
        displays.registerDisplayListener(this, handler);
    }

    void resume() {
        handler.post(() -> {
            if (shown) return;
            shown = true;
            tick();
        });
    }

    void pause() {
        handler.post(() -> {
            shown = false;
            stop();
        });
    }

    void close() {
        input.unregisterInputDeviceListener(this);
        displays.unregisterDisplayListener(this);
        pause();
        thread.quitSafely();
    }

    /** From the activity, with each event of a controller. */
    void used(int deviceId) {
        lastPad = deviceId;
    }

    private void tick() {
        handler.removeCallbacks(look);
        if (!shown) return;
        try {
            if (nativeWanted()) {
                choose();
                nativeSource(source);
            } else stop();
        } catch (RuntimeException e) {          // a driver that misbehaves is no reason to stop the game
            Log.w(TAG, "sensors", e);
            stop();
        }
        handler.postDelayed(look, LOOK_MS);
    }

    private final Runnable look = this::tick;

    private void choose() {
        final int pad = lastPad;
        final String now = "device".equals(Os.getenv("SONIC4_MOTION_SOURCE")) ? "device" : "controller";
        if (!decided || pad != padSeen || !now.equals(wish)) {
            decided = true;
            padSeen = pad;
            wish = now;
            InputDevice controller = controller(pad);
            boolean own = phone != null && phone.getDefaultSensor(Sensor.TYPE_ACCELEROMETER) != null;
            boolean pads = controller != null && !(own && now.equals("device"));
            if (pads) use(CONTROLLERS + controller.getId(), sensorsOf(controller), controller.getName());
            if (pads && from != null) return;               // else it refused: the phone may still serve
            if (own) use(PHONE, phone, "this device");
            else use(NOTHING, null, "nothing here");
        }
    }

    private void use(int id, SensorManager sensors, String name) {
        if (from != null && id == source) return;
        release();
        if (sensors != null) {
            Sensor accelerometer = sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
            Sensor gyroscope = sensors.getDefaultSensor(Sensor.TYPE_GYROSCOPE);
            if (accelerometer != null && sensors.registerListener(this, accelerometer, PERIOD_US, handler)) {
                from = sensors;
                source = id;
                gyro = gyroscope != null && sensors.registerListener(this, gyroscope, PERIOD_US, handler);
            }
        }
        rotation = display == null ? 0 : display.getRotation();
        Log.i(TAG, "sensors of " + name + (from == null ? ": not available" : gyro ? "" : " (no gyroscope)"));
    }

    private void release() {
        if (from != null) from.unregisterListener(this);
        from = null;
        source = NOTHING;
        gyro = false;
        gx = gy = gz = 0;
    }

    private void stop() {
        release();
        decided = false;
    }

    private static SensorManager sensorsOf(InputDevice device) {
        if (Build.VERSION.SDK_INT < 31 || device == null || device.isVirtual()) return null;
        SensorManager sensors = device.getSensorManager();
        return sensors.getDefaultSensor(Sensor.TYPE_ACCELEROMETER) == null ? null : sensors;
    }

    /** The controller in use, if it has sensors; before any is used, the first that has. */
    private InputDevice controller(int used) {
        if (Build.VERSION.SDK_INT < 31) return null;
        InputDevice playing = used < 0 ? null : input.getInputDevice(used);
        if (sensorsOf(playing) != null) return playing;
        for (int id : input.getInputDeviceIds()) {
            InputDevice other = input.getInputDevice(id);
            if (sensorsOf(other) == null) continue;
            // The sensors may be a device of their own, beside the buttons.
            if (playing == null || (other.getVendorId() == playing.getVendorId()
                    && other.getProductId() == playing.getProductId())) return other;
        }
        return null;
    }

    @Override
    public void onSensorChanged(SensorEvent event) {
        final float[] v = event.values;
        if (event.sensor.getType() == Sensor.TYPE_GYROSCOPE) {
            gx = v[0]; gy = v[1]; gz = v[2];
        } else if (source != NOTHING) {
            nativeSample(source, source == PHONE ? rotation : -1, v[0], v[1], v[2], gyro, gx, gy, gz);
        }
    }

    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) {}
    @Override public void onInputDeviceAdded(int id) { decided = false; }
    @Override public void onInputDeviceChanged(int id) { decided = false; }
    @Override public void onInputDeviceRemoved(int id) {
        if (lastPad == id) lastPad = -1;
        decided = false;
        if (source == CONTROLLERS + id) release();
    }
    @Override public void onDisplayAdded(int id) {}
    @Override public void onDisplayRemoved(int id) {}
    @Override public void onDisplayChanged(int id) {
        if (display != null && id == display.getDisplayId()) rotation = display.getRotation();
    }

    private static native boolean nativeWanted();
    private static native void nativeSource(int source);
    /** rotation: Surface.ROTATION_*, or -1 for a controller. */
    private static native void nativeSample(int source, int rotation, float ax, float ay, float az,
            boolean gyro, float gx, float gy, float gz);
}
