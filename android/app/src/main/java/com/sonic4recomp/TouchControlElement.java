package com.sonic4recomp;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.view.MotionEvent;

/**
 * Abstract base class for all touch control elements.
 *
 * Each element manages its own position, scale, opacity, and input state.
 * Controls report their hit-test regions and render themselves via Canvas.
 */
abstract class TouchControlElement {
    protected final TouchControlsView host;
    protected final int id;

    // Position (normalized 0..1 relative to useful screen area)
    protected float relX;
    protected float relY;
    // Scale multiplier
    protected float scale = 1.0f;
    // Opacity 0..255
    protected int opacity = 200;
    // Visibility
    protected boolean visible = true;
    // Active/pressed state
    protected boolean active;
    // Last reported bounds (pixel coordinates)
    protected float boundsLeft, boundsTop, boundsRight, boundsBottom;
    protected float centerX, centerY;
    protected float radius;
    protected final Paint iconPaint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
    protected final RectF iconBounds = new RectF();
    // Currently tracking pointer id (-1 = none)
    protected int pointerId = -1;

    // Current digital buttons bitmask (CELL_PAD_CTRL_*)
    protected int outButtons;
    // Current analog values (0..255, 128=center)
    protected int outLx = 128, outLy = 128;
    // Whether this element has active output
    protected boolean outActive;

    TouchControlElement(TouchControlsView host, int id) {
        this.host = host;
        this.id = id;
    }

    TouchControlElement(TouchControlsView host, int id, float x, float y, float scale, int opacity) {
        this.host = host;
        this.id = id;
        this.relX = x;
        this.relY = y;
        this.scale = scale;
        this.opacity = opacity;
    }

    void applyConfig(TouchControlsConfig.ButtonConfig cfg) {
        if (cfg == null) return;
        this.relX = cfg.x;
        this.relY = cfg.y;
        this.scale = cfg.scale;
        this.opacity = cfg.opacity;
        this.visible = cfg.visible;
    }

    TouchControlsConfig.ButtonConfig toConfig() {
        TouchControlsConfig.ButtonConfig config = new TouchControlsConfig.ButtonConfig(
                buttonIdToString(), relX, relY, scale, opacity);
        config.visible = visible;
        return config;
    }

    String buttonIdToString() {
        switch (id) {
            case TouchControlsConfig.ID_DPAD: return "dpad";
            case TouchControlsConfig.ID_ANALOG: return "analog";
            case TouchControlsConfig.ID_JUMP: return "jump";
            case TouchControlsConfig.ID_ACTION: return "action";
            case TouchControlsConfig.ID_B: return "b";
            case TouchControlsConfig.ID_PAUSE: return "pause";
            case TouchControlsConfig.ID_SUPER: return "super";
            case TouchControlsConfig.ID_L1: return "l1";
            case TouchControlsConfig.ID_R1: return "r1";
            default: return "unknown";
        }
    }

    protected String displayName() {
        switch (id) {
            case TouchControlsConfig.ID_DPAD: return host.text(R.string.touch_dpad);
            case TouchControlsConfig.ID_ANALOG: return host.text(R.string.touch_analog);
            case TouchControlsConfig.ID_JUMP: return host.text(R.string.touch_jump);
            case TouchControlsConfig.ID_ACTION: return host.text(R.string.touch_time);
            case TouchControlsConfig.ID_B: return host.text(R.string.touch_back);
            case TouchControlsConfig.ID_PAUSE: return host.text(R.string.touch_pause);
            case TouchControlsConfig.ID_SUPER: return host.text(R.string.touch_super);
            case TouchControlsConfig.ID_L1: return ButtonLook.shoulder(host.getDesign(), false);
            case TouchControlsConfig.ID_R1: return ButtonLook.shoulder(host.getDesign(), true);
            default: return "";
        }
    }

    abstract void layout(float usableLeft, float usableTop, float usableWidth, float usableHeight, float baseSize);

    abstract void draw(Canvas canvas);

    abstract boolean hitTest(float x, float y);

    abstract boolean onTouchEvent(MotionEvent event, int action, int pointerIndex, float x, float y);

    void release() {
        if (active || outButtons != 0 || outLx != 128 || outLy != 128) {
            active = false;
            outButtons = 0;
            outLx = 128;
            outLy = 128;
            outActive = false;
            pointerId = -1;
            onStateChanged();
        }
    }

    void forceRelease() {
        active = false;
        outButtons = 0;
        outLx = 128;
        outLy = 128;
        outActive = false;
        pointerId = -1;
    }

    void setEditing(boolean editing) {
        // Default: no special behavior
    }

    protected void onStateChanged() {
        host.publishInput();
        host.invalidate();
    }

    protected int effectiveOpacity() {
        return opacity * host.getGlobalOpacity() / 255;
    }

    /** The picture in the chosen design; null when there is none and the element draws itself. */
    protected Bitmap picture() {
        return ButtonLook.picture(host.getContext(), host.getDesign(), id);
    }

    protected void drawIcon(Canvas canvas, float maxWidth, float maxHeight, boolean pressed) {
        Bitmap icon = picture();
        if (icon == null) return;
        float pressScale = pressed ? 0.94f : 1.0f;
        float width = maxWidth * pressScale;
        float height = maxHeight * pressScale;
        iconBounds.set(centerX - width * 0.5f, centerY - height * 0.5f,
                centerX + width * 0.5f, centerY + height * 0.5f);
        int alpha = effectiveOpacity();
        iconPaint.setAlpha(pressed ? Math.min(255, alpha + 24) : alpha);
        TouchControlsSvg.drawIcon(canvas, icon, iconBounds, iconPaint);
    }

    protected void drawEditDecoration(Canvas canvas, String label) {
        float density = host.getResources().getDisplayMetrics().density;
        Paint stroke = host.getStrokePaint();
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(2 * density);
        stroke.setColor(Color.argb(220, 255, 200, 50));
        canvas.drawRoundRect(boundsLeft, boundsTop, boundsRight, boundsBottom,
                8 * density, 8 * density, stroke);
        stroke.setStyle(Paint.Style.FILL);

        Paint text = host.getTextPaint();
        text.setTextSize(12 * density);
        text.setColor(Color.argb(230, 255, 220, 120));
        text.setTextAlign(Paint.Align.CENTER);
        canvas.drawText(label, centerX, boundsTop - 5 * density, text);
    }

    public float getRelX() { return relX; }
    public float getRelY() { return relY; }
    public float getScale() { return scale; }
    public int getOpacity() { return opacity; }
    public boolean isVisible() { return visible && host.offers(id); }
    public boolean isActive() { return active; }
    public int getOutButtons() { return outButtons; }
    public int getOutLx() { return outLx; }
    public int getOutLy() { return outLy; }
    public boolean isOutActive() { return outActive; }
    public float getCenterX() { return centerX; }
    public float getCenterY() { return centerY; }
    public float getRadius() { return radius; }
    public int getId() { return id; }
    public float getBoundsLeft() { return boundsLeft; }
    public float getBoundsTop() { return boundsTop; }
    public float getBoundsRight() { return boundsRight; }
    public float getBoundsBottom() { return boundsBottom; }

    public void setRelX(float x) { this.relX = Math.max(0, Math.min(1, x)); }
    public void setRelY(float y) { this.relY = Math.max(0, Math.min(1, y)); }
    public void setScale(float s) { this.scale = Math.max(0.25f, Math.min(3.0f, s)); }
    public void setOpacity(int o) { this.opacity = Math.max(0, Math.min(255, o)); }
    public void setVisible(boolean v) { this.visible = v; }
}
