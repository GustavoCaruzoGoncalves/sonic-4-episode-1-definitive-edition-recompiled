package com.sonic4recomp;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.MotionEvent;

/**
 * Digital four-direction control. Diagonal positions combine two CellPad bits.
 */
class TouchDpad extends TouchControlElement {
    private static final float DEAD_ZONE = 0.18f;
    private static final float DIRECTION_THRESHOLD = 0.35f;

    TouchDpad(TouchControlsView host, int id) {
        super(host, id);
    }

    @Override
    void layout(float usableLeft, float usableTop, float usableWidth,
                float usableHeight, float baseSize) {
        radius = baseSize * 0.16f * scale;
        centerX = usableLeft + relX * usableWidth;
        centerY = usableTop + relY * usableHeight;
        boundsLeft = centerX - radius * 1.15f;
        boundsTop = centerY - radius * 1.15f;
        boundsRight = centerX + radius * 1.15f;
        boundsBottom = centerY + radius * 1.15f;
    }

    @Override
    void draw(Canvas canvas) {
        if (!visible) return;
        boolean pressed = active && outActive;
        if (pressed) {
            Paint stroke = host.getStrokePaint();
            stroke.setStyle(Paint.Style.STROKE);
            stroke.setStrokeWidth(Math.max(2f, radius * 0.05f));
            stroke.setColor(Color.argb(effectiveOpacity(), 255, 255, 255));
            canvas.drawCircle(centerX, centerY, radius * 1.08f, stroke);
            stroke.setStyle(Paint.Style.FILL);
        }
        drawIcon(canvas, radius * 2.0f, radius * 2.0f, pressed);
        if (host.isEditMode()) drawEditDecoration(canvas, displayName());
    }

    @Override
    boolean hitTest(float x, float y) {
        float dx = x - centerX;
        float dy = y - centerY;
        float hitRadius = radius * 1.15f;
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
                    updateDirection(x, y);
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (pointerId == pid) updateDirection(x, y);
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

    private void updateDirection(float x, float y) {
        float dx = x - centerX;
        float dy = y - centerY;
        float distance = (float) Math.sqrt(dx * dx + dy * dy);
        float clampedX = dx;
        float clampedY = dy;
        if (distance > radius) {
            clampedX *= radius / distance;
            clampedY *= radius / distance;
        }

        outButtons = 0;
        if (distance >= radius * DEAD_ZONE) {
            if (clampedY < -radius * DIRECTION_THRESHOLD) outButtons |= host.UP;
            if (clampedY > radius * DIRECTION_THRESHOLD) outButtons |= host.DOWN;
            if (clampedX < -radius * DIRECTION_THRESHOLD) outButtons |= host.LEFT;
            if (clampedX > radius * DIRECTION_THRESHOLD) outButtons |= host.RIGHT;
        }
        outLx = 128;
        outLy = 128;
        outActive = outButtons != 0;
        onStateChanged();
    }

    @Override
    void release() {
        super.release();
        pointerId = -1;
    }
}
