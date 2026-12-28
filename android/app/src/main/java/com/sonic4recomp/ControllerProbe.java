package com.sonic4recomp;

import android.app.Activity;
import android.content.Context;
import android.graphics.PixelFormat;
import android.hardware.input.InputManager;
import android.util.SparseArray;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;

/**
 * Reports connected controllers and their live state to the Rust controller tester.
 *
 * NativeActivity takes the whole input queue and its Rust event loop has no joystick
 * axes. While the tester is open, this 1×1 window holds the key focus instead; touches
 * still reach the launcher underneath.
 */
final class ControllerProbe implements InputManager.InputDeviceListener {
    private static final class State {
        int buttons;
        int hat;
        float lx, ly, rx, ry, lt, rt;
    }

    private final Activity activity;
    private final InputManager input;
    private final SparseArray<State> states = new SparseArray<>();
    private View window;

    ControllerProbe(Activity activity) {
        this.activity = activity;
        this.input = (InputManager) activity.getSystemService(Context.INPUT_SERVICE);
    }

    void setActive(boolean on) {
        if (on == (window != null)) return;
        WindowManager wm = activity.getWindowManager();
        if (!on) {
            input.unregisterInputDeviceListener(this);
            wm.removeViewImmediate(window);
            window = null;
            states.clear();
            return;
        }
        window = new Probe(activity);
        WindowManager.LayoutParams params = new WindowManager.LayoutParams(1, 1,
                WindowManager.LayoutParams.TYPE_APPLICATION,
                WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL
                        | WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE,
                PixelFormat.TRANSLUCENT);
        wm.addView(window, params);
        window.requestFocus();
        input.registerInputDeviceListener(this, null);
        for (int id : input.getInputDeviceIds()) onInputDeviceAdded(id);
    }

    @Override
    public void onInputDeviceAdded(int id) {
        InputDevice device = input.getInputDevice(id);
        if (isController(device)) {
            LauncherActivity.nativeOnPadConnected(id, device.getName(), device.getDescriptor(),
                    device.getVendorId(), device.getProductId());
        }
    }

    @Override
    public void onInputDeviceRemoved(int id) {
        states.remove(id);
        LauncherActivity.nativeOnPadRemoved(id);
    }

    @Override
    public void onInputDeviceChanged(int id) {
        onInputDeviceAdded(id);
    }

    private static boolean isController(InputDevice device) {
        if (device == null || device.isVirtual()) return false;
        int sources = device.getSources();
        return (sources & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD
                || (sources & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    private State state(int id) {
        State s = states.get(id);
        if (s == null) states.put(id, s = new State());
        return s;
    }

    private static void report(int id, State s) {
        LauncherActivity.nativeOnPadState(id, s.buttons | s.hat,
                s.lx, s.ly, s.rx, s.ry, s.lt, s.rt);
    }

    /** XInput bits, the layout the Rust tester uses on every platform. */
    private static int bit(int keyCode) {
        switch (keyCode) {
            case KeyEvent.KEYCODE_DPAD_UP: return 0x0001;
            case KeyEvent.KEYCODE_DPAD_DOWN: return 0x0002;
            case KeyEvent.KEYCODE_DPAD_LEFT: return 0x0004;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return 0x0008;
            case KeyEvent.KEYCODE_BUTTON_START: return 0x0010;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return 0x0020;
            case KeyEvent.KEYCODE_BUTTON_THUMBL: return 0x0040;
            case KeyEvent.KEYCODE_BUTTON_THUMBR: return 0x0080;
            case KeyEvent.KEYCODE_BUTTON_L1: return 0x0100;
            case KeyEvent.KEYCODE_BUTTON_R1: return 0x0200;
            case KeyEvent.KEYCODE_BUTTON_A: return 0x1000;
            case KeyEvent.KEYCODE_BUTTON_B: return 0x2000;
            case KeyEvent.KEYCODE_BUTTON_X: return 0x4000;
            case KeyEvent.KEYCODE_BUTTON_Y: return 0x8000;
            default: return 0;
        }
    }

    private final class Probe extends View {
        Probe(Context context) {
            super(context);
            setFocusable(true);
            setFocusableInTouchMode(true);
        }

        @Override
        public boolean dispatchKeyEvent(KeyEvent event) {
            boolean down = event.getAction() == KeyEvent.ACTION_DOWN;
            if (isController(event.getDevice())) {
                State s = state(event.getDeviceId());
                int bit = bit(event.getKeyCode());
                if (bit != 0) {
                    s.buttons = down ? s.buttons | bit : s.buttons & ~bit;
                } else if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_L2) {
                    s.lt = down ? Math.max(s.lt, 1f) : 0f;
                } else if (event.getKeyCode() == KeyEvent.KEYCODE_BUTTON_R2) {
                    s.rt = down ? Math.max(s.rt, 1f) : 0f;
                } else {
                    return super.dispatchKeyEvent(event);
                }
                report(event.getDeviceId(), s);
                return true;
            }
            if (event.getKeyCode() == KeyEvent.KEYCODE_BACK) {
                if (!down && !event.isCanceled()) LauncherActivity.nativeOnBack();
                return true;
            }
            return super.dispatchKeyEvent(event);
        }

        @Override
        public boolean onGenericMotionEvent(MotionEvent e) {
            if (!isController(e.getDevice()) || e.getActionMasked() != MotionEvent.ACTION_MOVE) {
                return super.onGenericMotionEvent(e);
            }
            State s = state(e.getDeviceId());
            s.lx = e.getAxisValue(MotionEvent.AXIS_X);
            s.ly = e.getAxisValue(MotionEvent.AXIS_Y);
            s.rx = e.getAxisValue(MotionEvent.AXIS_Z);
            s.ry = e.getAxisValue(MotionEvent.AXIS_RZ);
            s.lt = Math.max(e.getAxisValue(MotionEvent.AXIS_LTRIGGER),
                    e.getAxisValue(MotionEvent.AXIS_BRAKE));
            s.rt = Math.max(e.getAxisValue(MotionEvent.AXIS_RTRIGGER),
                    e.getAxisValue(MotionEvent.AXIS_GAS));
            float hx = e.getAxisValue(MotionEvent.AXIS_HAT_X);
            float hy = e.getAxisValue(MotionEvent.AXIS_HAT_Y);
            s.hat = (hy < -0.5f ? 0x1 : 0) | (hy > 0.5f ? 0x2 : 0)
                    | (hx < -0.5f ? 0x4 : 0) | (hx > 0.5f ? 0x8 : 0);
            report(e.getDeviceId(), s);
            return true;
        }
    }
}
