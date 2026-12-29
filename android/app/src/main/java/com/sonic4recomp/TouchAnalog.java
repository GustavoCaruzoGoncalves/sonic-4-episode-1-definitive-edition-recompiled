package com.sonic4recomp;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.os.SystemClock;
import android.view.MotionEvent;

/**
 * 360-degree virtual stick with proportional CellPad axis output.
 */
class TouchAnalog extends TouchControlElement {
    private static final float STICK_TRAVEL = 0.52f;
    private static final long RETURN_DURATION_MS = 180;

    private float stickX;
    private float stickY;
    private float visualStickX;
    private float visualStickY;
    private float stickNormX;
    private float stickNormY;
    private float returnStartX;
    private float returnStartY;
    private long returnStartedAt;
    private boolean returningToCenter;
    // Where the stick is now: its place, or where the finger landed on a floating one.
    private float baseX;
    private float baseY;
    private boolean landed;

    TouchAnalog(TouchControlsView host, int id) {
        super(host, id);
    }

    @Override
    void layout(float usableLeft, float usableTop, float usableWidth,
                float usableHeight, float baseSize) {
        radius = baseSize * 0.16f * scale;
        centerX = usableLeft + relX * usableWidth;
        centerY = usableTop + relY * usableHeight;
        boundsLeft = centerX - radius * 1.25f;
        boundsTop = centerY - radius * 1.25f;
        boundsRight = centerX + radius * 1.25f;
        boundsBottom = centerY + radius * 1.25f;
        if (!landed) {
            baseX = centerX;
            baseY = centerY;
        }
    }

    /** The next touch puts the stick under the finger, until it is let go. */
    void land(float x, float y) {
        if (pointerId >= 0) return;
        landed = true;
        returningToCenter = false;
        baseX = x;
        baseY = y;
    }

    private void goHome() {
        if (!landed) return;
        landed = false;
        returningToCenter = false;
        stickX = 0;
        stickY = 0;
        baseX = centerX;
        baseY = centerY;
    }

    @Override
    void draw(Canvas canvas) {
        if (!visible) return;
        boolean pressed = active && outActive;
        Paint fill = host.getFillPaint();
        Paint stroke = host.getStrokePaint();
        float trackRadius = radius * 0.96f;

        fill.setStyle(Paint.Style.FILL);
        fill.setColor(Color.argb(effectiveOpacity() * 105 / 255, 12, 19, 34));
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(Math.max(2f, radius * 0.045f));
        stroke.setColor(Color.argb(effectiveOpacity() * (pressed ? 230 : 190) / 255,
                238, 244, 255));
        canvas.drawCircle(baseX, baseY, trackRadius, fill);
        canvas.drawCircle(baseX, baseY, trackRadius, stroke);
        stroke.setStyle(Paint.Style.FILL);

        updateVisualOffset();
        float stickCenterX = baseX + visualStickX;
        float stickCenterY = baseY + visualStickY;
        float iconSize = radius * 1.25f;
        iconBounds.set(stickCenterX - iconSize * 0.5f, stickCenterY - iconSize * 0.5f,
                stickCenterX + iconSize * 0.5f, stickCenterY + iconSize * 0.5f);
        iconPaint.setAlpha(pressed ? Math.min(255, effectiveOpacity() + 24) : effectiveOpacity());
        TouchControlsSvg.drawIcon(canvas, picture(), iconBounds, iconPaint);

        if (returningToCenter) host.postInvalidateOnAnimation();
        if (host.isEditMode()) drawEditDecoration(canvas, displayName());
    }

    private void updateVisualOffset() {
        if (!returningToCenter) {
            visualStickX = stickX;
            visualStickY = stickY;
            return;
        }
        float progress = (SystemClock.uptimeMillis() - returnStartedAt)
                / (float) RETURN_DURATION_MS;
        if (progress >= 1.0f) {
            returningToCenter = false;
            stickX = 0;
            stickY = 0;
            visualStickX = 0;
            visualStickY = 0;
            return;
        }
        float remaining = 1.0f - Math.max(0, progress);
        float easing = remaining * remaining;
        visualStickX = returnStartX * easing;
        visualStickY = returnStartY * easing;
    }

    @Override
    boolean hitTest(float x, float y) {
        float dx = x - centerX;
        float dy = y - centerY;
        float hitRadius = radius * 1.25f;
        return dx * dx + dy * dy <= hitRadius * hitRadius;
    }

    @Override
    boolean onTouchEvent(MotionEvent event, int action, int pointerIndex, float x, float y) {
        int pid = event.getPointerId(pointerIndex);
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                if (pointerId < 0) {
                    pointerId = pid;
                    active = true;
                    updateStick(x, y);
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (pointerId == pid) updateStick(x, y);
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                if (pointerId == pid) {
                    release();
                    onStateChanged();
                }
                break;
            case MotionEvent.ACTION_CANCEL:
                release();
                onStateChanged();
                break;
        }
        return true;
    }

    private void updateStick(float x, float y) {
        returningToCenter = false;
        float dx = x - baseX;
        float dy = y - baseY;
        float deadZone = radius * host.getConfig().deadZone / 100f;
        float distance = (float) Math.sqrt(dx * dx + dy * dy);
        float maxDeflection = radius * STICK_TRAVEL;
        float clampedDistance = Math.min(distance, maxDeflection);
        float directionX = distance == 0 ? 0 : dx / distance;
        float directionY = distance == 0 ? 0 : dy / distance;
        stickX = directionX * clampedDistance;
        stickY = directionY * clampedDistance;

        if (distance < deadZone) {
            stickNormX = 0;
            stickNormY = 0;
        } else {
            stickNormX = stickX / maxDeflection;
            stickNormY = stickY / maxDeflection;
        }

        outButtons = 0;
        outLx = Math.max(0, Math.min(255, 128 + Math.round(stickNormX * 127)));
        // Android screen Y grows downward (up => stickNormY < 0), matching CellPad (0 = up, 255 = down).
        outLy = Math.max(0, Math.min(255, 128 + Math.round(stickNormY * 127)));
        outActive = distance >= deadZone;
        onStateChanged();
    }

    @Override
    void release() {
        returnStartX = stickX;
        returnStartY = stickY;
        returningToCenter = returnStartX != 0 || returnStartY != 0;
        returnStartedAt = SystemClock.uptimeMillis();
        stickNormX = 0;
        stickNormY = 0;
        super.release();
        pointerId = -1;
        goHome();
        if (returningToCenter) host.postInvalidateOnAnimation();
    }

    @Override
    void forceRelease() {
        stickX = 0;
        stickY = 0;
        stickNormX = 0;
        stickNormY = 0;
        returningToCenter = false;
        goHome();
        super.forceRelease();
    }
}
