package com.sonic4recomp;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Path;
import android.graphics.Paint;
import android.view.MotionEvent;

/**
 * One mapped CellPad action rendered with its supplied Sonic 4 icon.
 */
class TouchButton extends TouchControlElement {
    private final Path backArrow = new Path();

    TouchButton(TouchControlsView host, int id) {
        super(host, id);
    }

    @Override
    void layout(float usableLeft, float usableTop, float usableWidth,
                float usableHeight, float baseSize) {
        radius = baseSize * 0.095f * scale;
        centerX = usableLeft + relX * usableWidth;
        centerY = usableTop + relY * usableHeight;
        boundsLeft = centerX - radius * 1.25f;
        boundsTop = centerY - radius * 1.25f;
        boundsRight = centerX + radius * 1.25f;
        boundsBottom = centerY + radius * 1.25f;
    }

    @Override
    void draw(Canvas canvas) {
        if (!isVisible()) return;
        if (id == TouchControlsConfig.ID_L1 || id == TouchControlsConfig.ID_R1) {
            drawShoulder(canvas, active && outActive);
            if (host.isEditMode()) drawEditDecoration(canvas, displayName());
            return;
        }
        if (active && outActive) {
            android.graphics.Paint stroke = host.getStrokePaint();
            stroke.setStyle(android.graphics.Paint.Style.STROKE);
            stroke.setStrokeWidth(Math.max(2f, radius * 0.07f));
            stroke.setColor(Color.argb(effectiveOpacity(), 255, 255, 255));
            canvas.drawCircle(centerX, centerY, radius * 1.08f, stroke);
            stroke.setStyle(android.graphics.Paint.Style.FILL);
        }
        if (id == TouchControlsConfig.ID_B && picture() == null) {
            drawBackArrow(canvas, active && outActive);
        } else {
            drawIcon(canvas, radius * 2.0f, radius * 2.0f, active && outActive);
        }
        if (host.isEditMode()) drawEditDecoration(canvas, displayName());
    }

    /** L1 and R1: a wide key, dark with a light edge as the back button. */
    private void drawShoulder(Canvas canvas, boolean pressed) {
        Paint fill = host.getFillPaint();
        Paint stroke = host.getStrokePaint();
        Paint text = host.getTextPaint();
        float half = radius * (pressed ? 0.94f : 1.0f), high = half * 0.62f, round = high * 0.6f;
        int alpha = pressed ? Math.min(255, effectiveOpacity() + 24) : effectiveOpacity();

        fill.setStyle(Paint.Style.FILL);
        fill.setColor(Color.argb(alpha * 210 / 255, 12, 19, 34));
        canvas.drawRoundRect(centerX - half, centerY - high, centerX + half, centerY + high, round, round, fill);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(Math.max(2f, radius * (pressed ? 0.1f : 0.06f)));
        stroke.setColor(Color.argb(alpha, 238, 244, 255));
        canvas.drawRoundRect(centerX - half, centerY - high, centerX + half, centerY + high, round, round, stroke);
        stroke.setStyle(Paint.Style.FILL);

        text.setTextAlign(Paint.Align.CENTER);
        text.setTextSize(half * 0.72f);
        text.setColor(Color.argb(alpha, 255, 255, 255));
        canvas.drawText(displayName(), centerX, centerY - (text.ascent() + text.descent()) / 2, text);
    }

    private void drawBackArrow(Canvas canvas, boolean pressed) {
        Paint fill = host.getFillPaint();
        Paint stroke = host.getStrokePaint();
        float buttonRadius = radius * (pressed ? 0.94f : 1.0f);

        fill.setStyle(Paint.Style.FILL);
        fill.setColor(Color.argb(effectiveOpacity() * 190 / 255, 12, 19, 34));
        canvas.drawCircle(centerX, centerY, buttonRadius, fill);

        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(Math.max(2f, radius * 0.05f));
        stroke.setColor(Color.argb(effectiveOpacity(), 238, 244, 255));
        canvas.drawCircle(centerX, centerY, buttonRadius * 0.96f, stroke);
        stroke.setStyle(Paint.Style.FILL);

        backArrow.reset();
        backArrow.moveTo(centerX + radius * 0.38f, centerY - radius * 0.09f);
        backArrow.lineTo(centerX - radius * 0.08f, centerY - radius * 0.09f);
        backArrow.lineTo(centerX - radius * 0.08f, centerY - radius * 0.30f);
        backArrow.lineTo(centerX - radius * 0.42f, centerY);
        backArrow.lineTo(centerX - radius * 0.08f, centerY + radius * 0.30f);
        backArrow.lineTo(centerX - radius * 0.08f, centerY + radius * 0.09f);
        backArrow.lineTo(centerX + radius * 0.38f, centerY + radius * 0.09f);
        backArrow.close();
        fill.setColor(Color.argb(effectiveOpacity(), 255, 255, 255));
        canvas.drawPath(backArrow, fill);
    }

    @Override
    boolean hitTest(float x, float y) {
        return x >= boundsLeft && x <= boundsRight
                && y >= boundsTop && y <= boundsBottom;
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
                    setOutputForId(id);
                }
                break;
            case MotionEvent.ACTION_MOVE:
                if (pointerId == pid) {
                    active = hitTest(x, y);
                    if (active) {
                        if (!outActive) setOutputForId(id);
                    } else if (outActive) {
                        releaseOutput();
                        onStateChanged();
                    }
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                if (pointerId == pid) {
                    releaseOutput();
                    pointerId = -1;
                    active = false;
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

    private void setOutputForId(int buttonId) {
        outActive = true;
        switch (buttonId) {
            case TouchControlsConfig.ID_JUMP:
                outButtons = host.CROSS;
                break;
            case TouchControlsConfig.ID_ACTION:
                outButtons = host.SQUARE;
                break;
            case TouchControlsConfig.ID_B:
                outButtons = host.CIRCLE;
                break;
            case TouchControlsConfig.ID_PAUSE:
                outButtons = host.START;
                break;
            case TouchControlsConfig.ID_SUPER:
                outButtons = host.TRIANGLE;
                break;
            case TouchControlsConfig.ID_L1:
                outButtons = host.L1;
                break;
            case TouchControlsConfig.ID_R1:
                outButtons = host.R1;
                break;
            default:
                outButtons = 0;
        }
        outLx = 128;
        outLy = 128;
        onStateChanged();
    }

    private void releaseOutput() {
        outActive = false;
        outButtons = 0;
        outLx = 128;
        outLy = 128;
    }

    @Override
    void release() {
        releaseOutput();
        pointerId = -1;
        active = false;
    }
}
