package com.sonic4recomp;

import android.os.Build;
import android.os.CombinedVibration;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.os.VibratorManager;
import android.view.InputDevice;

/** Vibration of the game in the player's controller, which SDL 2 does not give on Android. */
final class ControllerRumble {
    private ControllerRumble() {}

    static InputDevice of(int vendor, int product) {
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice device = InputDevice.getDevice(id);
            if (device == null || device.isVirtual() || device.getVendorId() != vendor || device.getProductId() != product) continue;
            boolean can = Build.VERSION.SDK_INT >= 31
                    ? device.getVibratorManager().getVibratorIds().length > 0
                    : device.getVibrator().hasVibrator();
            if (can) return device;
        }
        return null;
    }

    static void play(int vendor, int product, int low, int high, int millis) {
        InputDevice device = of(vendor, product);
        if (device == null) return;
        if (Build.VERSION.SDK_INT >= 31) {
            VibratorManager all = device.getVibratorManager();
            int[] ids = all.getVibratorIds();
            CombinedVibration.ParallelCombination both = CombinedVibration.startParallel();
            boolean any = false;
            for (int i = 0; i < ids.length && i < 2; i++) {
                // The first motor is the heavy one; a controller with a single motor gets the stronger of the two.
                VibrationEffect effect = effect(ids.length == 1 ? Math.max(low, high) : i == 0 ? low : high, millis);
                if (effect == null) continue;
                both.addVibrator(ids[i], effect);
                any = true;
            }
            all.cancel();
            if (any) all.vibrate(both.combine());
            return;
        }
        Vibrator one = device.getVibrator();
        int level = Math.max(low, high);
        if (level <= 0 || millis <= 0) one.cancel();
        else if (Build.VERSION.SDK_INT >= 26) one.vibrate(effect(level, millis));
        else one.vibrate(millis);
    }

    private static VibrationEffect effect(int level, int millis) {
        if (level <= 0 || millis <= 0) return null;
        return VibrationEffect.createOneShot(millis, Math.max(1, Math.min(255, level >> 8)));
    }
}
