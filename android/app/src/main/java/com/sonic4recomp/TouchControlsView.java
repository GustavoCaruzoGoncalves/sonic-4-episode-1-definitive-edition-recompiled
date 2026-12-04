package com.sonic4recomp;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.util.SparseIntArray;
import android.view.MotionEvent;
import android.view.View;

/**
 * Landscape virtual pad. Pointer ids are tracked separately so a direction
 * can stay held while another finger presses jump. Touches that miss every
 * control fall through to the game surface.
 */
public class TouchControlsView extends View {
    static final int START = 1 << 3;
    static final int UP = 1 << 4;
    static final int RIGHT = 1 << 5;
    static final int DOWN = 1 << 6;
    static final int LEFT = 1 << 7;
    static final int TRIANGLE = 1 << 12;
    static final int CIRCLE = 1 << 13;
    static final int CROSS = 1 << 14;

    static final int ZONE_NONE = 0;
    static final int ZONE_DPAD = 1;
    static final int ZONE_CROSS = 2;
    static final int ZONE_CIRCLE = 3;
    static final int ZONE_START = 4;
    static final int ZONE_TRIANGLE = 6;

    private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint text = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Path triPath = new Path();
    private final SparseIntArray pointers = new SparseIntArray();

    private float dpadX, dpadY, dpadR;
    private float crossX, crossY, circleX, circleY, triangleX, triangleY, buttonR;
    private final RectF start = new RectF();
    private int buttons;
    private int dpadPointer = -1;

    public TouchControlsView(Context context) {
        super(context);
        setClickable(false);
        setFocusable(false);
        fill.setStyle(Paint.Style.FILL);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setColor(Color.WHITE);
        stroke.setStrokeJoin(Paint.Join.ROUND);
        stroke.setStrokeCap(Paint.Cap.ROUND);
        text.setColor(Color.WHITE);
        text.setTextAlign(Paint.Align.CENTER);
    }

    public void releaseAll() {
        pointers.clear();
        dpadPointer = -1;
        buttons = 0;
        Sonic4Activity.nativeSetPad(0, 128, 128);
        invalidate();
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        float aspect = 16f / 9f;
        float cw, ch, left, top;
        if (h > 0 && (float) w / (float) h > aspect) {
            ch = h;
            cw = h * aspect;
            left = (w - cw) * 0.5f;
            top = 0f;
        } else {
            cw = w;
            ch = w / aspect;
            left = 0f;
            top = (h - ch) * 0.5f;
        }
        float m = Math.min(cw, ch);
        dpadR = m * 0.13f;
        buttonR = m * 0.062f;
        dpadX = left + dpadR + m * 0.06f;
        dpadY = top + ch - dpadR - m * 0.08f;
        crossX = left + cw - buttonR - m * 0.07f;
        crossY = top + ch - buttonR - m * 0.10f;
        circleX = crossX - buttonR * 2.4f;
        circleY = crossY - buttonR * 1.6f;
        triangleX = crossX;
        triangleY = crossY - buttonR * 3.1f;
        float barH = buttonR * 1.05f;
        start.set(left + cw - buttonR * 4.6f, top + m * 0.05f,
                  left + cw - m * 0.05f, top + m * 0.05f + barH);
        text.setTextSize(buttonR * 0.55f);
    }

    private int hit(float x, float y) {
        if (dist(x, y, dpadX, dpadY) <= dpadR * 1.15f) return ZONE_DPAD;
        if (dist(x, y, crossX, crossY) <= buttonR * 1.25f) return ZONE_CROSS;
        if (dist(x, y, circleX, circleY) <= buttonR * 1.25f) return ZONE_CIRCLE;
        if (dist(x, y, triangleX, triangleY) <= buttonR * 1.25f) return ZONE_TRIANGLE;
        if (start.contains(x, y)) return ZONE_START;
        return ZONE_NONE;
    }

    private static float dist(float x, float y, float cx, float cy) {
        float dx = x - cx, dy = y - cy;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        int index = event.getActionIndex();
        int id = event.getPointerId(index);
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: {
                int zone = hit(event.getX(index), event.getY(index));
                if (zone == ZONE_NONE && action == MotionEvent.ACTION_DOWN && pointers.size() == 0)
                    return false;
                if (zone != ZONE_NONE) pointers.put(id, zone);
                if (zone == ZONE_DPAD) dpadPointer = id;
                break;
            }
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < event.getPointerCount(); i++) {
                    int pid = event.getPointerId(i);
                    if (pointers.get(pid, ZONE_NONE) == ZONE_DPAD)
                        dpadPointer = pid;
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                pointers.delete(id);
                if (dpadPointer == id) dpadPointer = -1;
                break;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                return true;
            default:
                break;
        }
        publish(event);
        invalidate();
        return true;
    }

    private void publish(MotionEvent event) {
        int bits = 0;
        int lx = 128, ly = 128;
        boolean dpad = false;
        for (int i = 0; i < pointers.size(); i++) {
            int zone = pointers.valueAt(i);
            if (zone == ZONE_CROSS) bits |= CROSS;
            else if (zone == ZONE_CIRCLE) bits |= CIRCLE;
            else if (zone == ZONE_TRIANGLE) bits |= TRIANGLE;
            else if (zone == ZONE_START) bits |= START;
            else if (zone == ZONE_DPAD) dpad = true;
        }
        if (dpad && dpadPointer >= 0) {
            int idx = event.findPointerIndex(dpadPointer);
            if (idx >= 0) {
                float nx = (event.getX(idx) - dpadX) / dpadR;
                float ny = (event.getY(idx) - dpadY) / dpadR;
                if (nx < -1f) nx = -1f;
                if (nx > 1f) nx = 1f;
                if (ny < -1f) ny = -1f;
                if (ny > 1f) ny = 1f;
                if (nx * nx + ny * ny > 0.06f) {
                    lx = clampStick(128f + nx * 127f);
                    ly = clampStick(128f + ny * 127f);
                    if (ny < -0.35f) bits |= UP;
                    if (ny > 0.35f) bits |= DOWN;
                    if (nx < -0.35f) bits |= LEFT;
                    if (nx > 0.35f) bits |= RIGHT;
                }
            }
        }
        buttons = bits;
        Sonic4Activity.nativeSetPad(bits, lx, ly);
    }

    private static int clampStick(float v) {
        int i = Math.round(v);
        if (i < 0) return 0;
        if (i > 255) return 255;
        return i;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        drawPad(canvas, dpadX, dpadY, dpadR, (buttons & (UP | DOWN | LEFT | RIGHT)) != 0);
        drawButton(canvas, crossX, crossY, buttonR, "X", (buttons & CROSS) != 0, 0xFF3DDC84);
        drawButton(canvas, circleX, circleY, buttonR, "O", (buttons & CIRCLE) != 0, 0xFFFF5A6A);
        drawTriangleButton(canvas, triangleX, triangleY, buttonR, (buttons & TRIANGLE) != 0, 0xFF4BA3FF);
        drawBar(canvas, start, "START", (buttons & START) != 0);
    }

    private void drawPad(Canvas canvas, float cx, float cy, float r, boolean pressed) {
        fill.setColor(pressed ? Color.argb(150, 255, 255, 255) : Color.argb(90, 20, 24, 32));
        canvas.drawCircle(cx, cy, r, fill);
        fill.setColor(Color.argb(160, 255, 255, 255));
        float arm = r * 0.16f;
        canvas.drawRoundRect(cx - arm, cy - r * 0.72f, cx + arm, cy + r * 0.72f, arm, arm, fill);
        canvas.drawRoundRect(cx - r * 0.72f, cy - arm, cx + r * 0.72f, cy + arm, arm, arm, fill);
    }

    private void drawButton(Canvas canvas, float cx, float cy, float r, String label, boolean pressed, int rgb) {
        int alpha = pressed ? 200 : 110;
        fill.setColor((alpha << 24) | (rgb & 0x00FFFFFF));
        canvas.drawCircle(cx, cy, r, fill);
        text.setTextSize(r * 0.7f);
        canvas.drawText(label, cx, cy + r * 0.22f, text);
    }

    private void drawTriangleButton(Canvas canvas, float cx, float cy, float r, boolean pressed, int rgb) {
        int alpha = pressed ? 200 : 110;
        fill.setColor((alpha << 24) | (rgb & 0x00FFFFFF));
        canvas.drawCircle(cx, cy, r, fill);
        float s = r * 0.42f;
        triPath.reset();
        triPath.moveTo(cx, cy - s);
        triPath.lineTo(cx + s * 0.92f, cy + s * 0.72f);
        triPath.lineTo(cx - s * 0.92f, cy + s * 0.72f);
        triPath.close();
        stroke.setStrokeWidth(Math.max(2.5f, r * 0.095f));
        canvas.drawPath(triPath, stroke);
    }

    private void drawBar(Canvas canvas, RectF rect, String label, boolean pressed) {
        fill.setColor(pressed ? Color.argb(180, 255, 255, 255) : Color.argb(100, 20, 24, 32));
        canvas.drawRoundRect(rect, rect.height() * 0.4f, rect.height() * 0.4f, fill);
        text.setTextSize(rect.height() * 0.45f);
        canvas.drawText(label, rect.centerX(), rect.centerY() + rect.height() * 0.15f, text);
    }
}
