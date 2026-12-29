package com.sonic4recomp;

import android.app.Activity;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.media.AudioAttributes;
import android.os.Build;
import android.os.SystemClock;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.text.StaticLayout;
import android.text.TextPaint;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.ViewTreeObserver;
import android.widget.Toast;
import java.util.ArrayList;
import java.util.List;

/**
 * Main touch controls overlay view.
 *
 * Orchestrates all control elements (D-Pad/Analog + buttons), manages
 * multitouch input distribution, safe area insets, and publishes
 * combined input to the native game via JNI.
 *
 * Correctly uses CELL_PAD_CTRL_* button bitmasks.
 */
public class TouchControlsView extends View {
    // ---- CELL_PAD_CTRL button bits (matches cellPad.h) ----
    static final int SELECT  = 1 << 0;   // 1
    static final int START   = 1 << 3;   // 8
    static final int UP      = 1 << 4;   // 16
    static final int RIGHT   = 1 << 5;   // 32
    static final int DOWN    = 1 << 6;   // 64
    static final int LEFT    = 1 << 7;   // 128
    static final int L2      = 1 << 8;   // 256
    static final int R2      = 1 << 9;   // 512
    static final int L1      = 1 << 10;  // 1024
    static final int R1      = 1 << 11;  // 2048
    static final int TRIANGLE = 1 << 12; // 4096
    static final int CIRCLE   = 1 << 13; // 8192
    static final int CROSS    = 1 << 14; // 16384
    static final int SQUARE   = 1 << 15; // 32768

    private final Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint strokePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final TextPaint textPaint = new TextPaint(Paint.ANTI_ALIAS_FLAG);

    private final List<TouchControlElement> elements = new ArrayList<>(8);

    private TouchControlsConfig config;
    private String layoutMode = TouchControlsConfig.MODE_DPAD;
    private int globalOpacity = 200;
    private boolean editMode = false;

    // Look: which pictures, and whether they are out of the way (TouchVisibility).
    private static final long LOOK_EVERY_MS = 100;
    private static final long PULSE_MS = 25;
    private int design = ButtonLook.CLASSIC;
    private Runnable lookListener;
    private Context texts;
    private int lookTold = -1;
    private boolean away;
    private boolean shoulders;      // the game shows L1/R1 now: the leaderboards, the stage select
    private TouchVisibility visibility = new TouchVisibility(new TouchControlsConfig());
    private Vibrator vibrator;
    private int pulsed;             // buttons of the last output, for the vibration
    private final Runnable lookRunnable = this::look;

    // Safe area insets
    private float insetLeft, insetTop, insetRight, insetBottom;
    private float usableWidth, usableHeight;
    private float usableLeft, usableTop;

    // Edit mode state
    private TouchControlElement draggingElement;
    private float dragStartX, dragStartY;
    private float dragStartRelX, dragStartRelY;
    private boolean pinching;
    private float pinchStartDist;
    private float pinchStartScale;
    private TouchControlElement pinchElement;
    private int editPointer1 = -1;
    private int editPointer2 = -1;

    // Combined output state
    private int combinedButtons;
    private int combinedLx, combinedLy;
    private final Runnable saveRunnable = this::saveConfig;

    public TouchControlsView(Context context, AttributeSet attrs) {
        this(context, attrs, 0);
    }

    public TouchControlsView(Context context, AttributeSet attrs, int defStyle) {
        super(context, attrs, defStyle);
        init();
    }

    public TouchControlsView(Context context, TouchControlsConfig config) {
        super(context);
        this.config = config != null ? config : new TouchControlsConfig();
        this.layoutMode = this.config.layoutMode;
        this.globalOpacity = this.config.globalOpacity;
        this.editMode = this.config.editEnabled;
        init();
        applyConfig();
        requestLayout();
    }

    private void init() {
        setClickable(false);
        setFocusable(false);
        setFocusableInTouchMode(false);

        fillPaint.setStyle(Paint.Style.FILL);
        strokePaint.setStyle(Paint.Style.STROKE);
        strokePaint.setColor(Color.WHITE);
        strokePaint.setStrokeJoin(Paint.Join.ROUND);
        strokePaint.setStrokeCap(Paint.Cap.ROUND);
        textPaint.setColor(Color.WHITE);
        textPaint.setTextAlign(Paint.Align.CENTER);
        textPaint.setFakeBoldText(true);

        setWillNotDraw(false);

        // Handle safe area insets
        ViewTreeObserver vto = getViewTreeObserver();
        vto.addOnGlobalLayoutListener(() -> updateInsets());
        setOnApplyWindowInsetsListener((view, insets) -> {
            updateInsets(insets);
            return insets;
        });

        design = ButtonLook.load(getContext()).touch;
    }

    // ---- Look ----

    /** The texts in the language of the launcher. */
    String text(int id) {
        if (texts == null) {
            Context context = getContext();
            texts = TouchControlsSettingsActivity.localized(context,
                    context instanceof Activity ? ((Activity) context).getIntent() : null);
        }
        return texts.getString(id);
    }

    int getDesign() { return design; }

    void setDesign(int design) {
        if (this.design == design) return;
        this.design = design;
        invalidate();
    }

    /** Called when the design, the opacity or the edit mode may have changed; every change draws the buttons again. */
    void setLookListener(Runnable listener) { lookListener = listener; }

    @Override
    public void invalidate() {
        super.invalidate();
        if (lookListener == null) return;       // also null while the parent's constructor runs
        int now = design << 10 | (isOff() ? 1 << 9 : 0) | globalOpacity << 1 | (editMode ? 1 : 0);
        if (now == lookTold) return;
        lookTold = now;
        lookListener.run();
    }

    /** Switched off by the player. Arranging the controls shows them all the same. */
    boolean isOff() {
        return !editMode && config != null && TouchControlsConfig.SHOW_OFF.equals(config.show);
    }

    /** Follows what the runtime says is in use, and the shortcut on the controller. */
    private void look() {
        int state = Sonic4Activity.nativeButtonLook();
        if (state >= 0) setDesign(state >> 1);
        boolean controller = state >= 0 && (state & 1) != 0;
        if (visibility.update(controller, Sonic4Activity.nativePadHeld(), editMode, SystemClock.uptimeMillis())) {
            saveConfig();
            if (isOff()) Toast.makeText(getContext(), text(R.string.touch_off_hint), Toast.LENGTH_LONG).show();
        }
        offerShoulders(Sonic4Activity.nativeShouldersWanted());
        show(visibility.shown());
        postDelayed(lookRunnable, LOOK_EVERY_MS);
    }

    /** L1 and R1 come and go with the screens of the game that use them; to be arranged, they are there. */
    boolean offers(int id) {
        return shoulders || editMode || (id != TouchControlsConfig.ID_L1 && id != TouchControlsConfig.ID_R1);
    }

    private void offerShoulders(boolean wanted) {
        if (wanted == shoulders) return;
        shoulders = wanted;
        for (TouchControlElement element : elements) if (!element.isVisible()) element.forceRelease();
        publishInput();
        invalidate();
    }

    /** Transparent, not gone: where a touch brings them back, it also presses the button under it. */
    private void show(boolean shown) {
        if (away != shown) return;
        away = !shown;
        if (away) releaseAll();     // a finger still on a hidden button must not hold it
        else invalidate();
        animate().cancel();
        if (shown) setAlpha(1f);
        else animate().alpha(0f).setDuration(200);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        post(lookRunnable);
    }

    @Override
    protected void onDetachedFromWindow() {
        removeCallbacks(lookRunnable);
        super.onDetachedFromWindow();
    }

    // ---- Configuration ----

    public TouchControlsConfig getConfig() { return config; }

    public void setConfig(TouchControlsConfig cfg) {
        this.config = cfg != null ? cfg : new TouchControlsConfig();
        this.layoutMode = this.config.layoutMode;
        this.globalOpacity = this.config.globalOpacity;
        this.editMode = this.config.editEnabled;
        applyConfig();
        invalidate();
    }

    public void saveConfig() {
        removeCallbacks(saveRunnable);
        if (config != null) {
            collectElementConfigs();
            config.save(getContext());
        }
    }

    private void scheduleSave() {
        removeCallbacks(saveRunnable);
        postDelayed(saveRunnable, 400);
    }

    private void applyConfig() {
        elements.clear();
        if (config == null) config = new TouchControlsConfig();
        visibility = new TouchVisibility(config);
        layoutMode = TouchControlsConfig.MODE_ANALOG.equals(config.layoutMode)
                ? TouchControlsConfig.MODE_ANALOG : TouchControlsConfig.MODE_DPAD;

        if (layoutMode.equals(TouchControlsConfig.MODE_ANALOG)) {
            TouchAnalog analog = new TouchAnalog(this, TouchControlsConfig.ID_ANALOG);
            TouchControlsConfig.ButtonConfig ac = config.getButtonConfig(TouchControlsConfig.ID_ANALOG);
            if (ac != null) analog.applyConfig(ac);
            elements.add(analog);
        } else {
            TouchDpad dpad = new TouchDpad(this, TouchControlsConfig.ID_DPAD);
            TouchControlsConfig.ButtonConfig dc = config.getButtonConfig(TouchControlsConfig.ID_DPAD);
            if (dc != null) dpad.applyConfig(dc);
            elements.add(dpad);
        }

        addButton(TouchControlsConfig.ID_JUMP);
        addButton(TouchControlsConfig.ID_ACTION);
        addButton(TouchControlsConfig.ID_B);
        addButton(TouchControlsConfig.ID_PAUSE);
        addButton(TouchControlsConfig.ID_SUPER);
        addButton(TouchControlsConfig.ID_L1);
        addButton(TouchControlsConfig.ID_R1);
        layoutElements();
        publishInput();
    }

    private void addButton(int id) {
        TouchButton btn = new TouchButton(this, id);
        TouchControlsConfig.ButtonConfig bc = config.getButtonConfig(id);
        if (bc != null) btn.applyConfig(bc);
        elements.add(btn);
    }

    private void collectElementConfigs() {
        if (config == null) return;
        config.layoutMode = layoutMode;
        config.globalOpacity = globalOpacity;
        config.editEnabled = editMode;
        for (TouchControlElement el : elements) {
            config.setButtonConfig(el.getId(), el.toConfig());
        }
    }

    public void setLayoutMode(String mode) {
        String selectedMode = TouchControlsConfig.MODE_ANALOG.equals(mode)
                ? TouchControlsConfig.MODE_ANALOG : TouchControlsConfig.MODE_DPAD;
        if (selectedMode.equals(layoutMode)) return;
        releaseAll();
        this.layoutMode = selectedMode;
        if (config != null) config.layoutMode = selectedMode;
        applyConfig();
        requestLayout();
        scheduleSave();
    }

    public String getLayoutMode() { return layoutMode; }

    public void setGlobalOpacity(int opacity) {
        this.globalOpacity = Math.max(0, Math.min(255, opacity));
        if (config != null) config.globalOpacity = globalOpacity;
        invalidate();
        scheduleSave();
    }

    public int getGlobalOpacity() { return globalOpacity; }

    public int getElementOpacity(int id) {
        TouchControlsConfig.ButtonConfig button = config == null ? null : config.getButtonConfig(id);
        return button == null ? 255 : button.opacity;
    }

    public void setElementOpacity(int id, int opacity) {
        TouchControlsConfig.ButtonConfig button = config == null ? null : config.getButtonConfig(id);
        if (button == null) return;
        button.opacity = Math.max(0, Math.min(255, opacity));
        for (TouchControlElement element : elements) {
            if (element.getId() == id) element.setOpacity(button.opacity);
        }
        invalidate();
        scheduleSave();
    }

    public void setElementVisible(int id, boolean visible) {
        TouchControlsConfig.ButtonConfig button = config == null ? null : config.getButtonConfig(id);
        if (button == null) return;
        button.visible = visible;
        releaseAll();
        for (TouchControlElement element : elements) {
            if (element.getId() == id) element.setVisible(visible);
        }
        invalidate();
        scheduleSave();
    }

    public void setEditMode(boolean editing) {
        if (editMode == editing) return;
        this.editMode = editing;
        if (config != null) config.editEnabled = editing;
        releaseAll();
        invalidate();
        scheduleSave();
    }

    public boolean isEditMode() { return editMode; }

    public void resetToDefaults() {
        if (config != null) config.resetToDefaults();
        layoutMode = TouchControlsConfig.MODE_DPAD;
        globalOpacity = 200;
        editMode = false;
        applyConfig();
        requestLayout();
        invalidate();
        scheduleSave();
    }

    // ---- Layout ----

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        updateInsets();
        layoutElements();
    }

    private void updateInsets() {
        updateInsets(getRootWindowInsets());
    }

    private void updateInsets(WindowInsets insets) {
        insetLeft = insetTop = insetRight = insetBottom = 0;
        if (insets != null && android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.R) {
            android.graphics.Insets bars =
                    insets.getInsetsIgnoringVisibility(WindowInsets.Type.systemBars());
            android.graphics.Insets cutout = insets.getInsets(WindowInsets.Type.displayCutout());
            insetLeft = Math.max(bars.left, cutout.left);
            insetTop = Math.max(bars.top, cutout.top);
            insetRight = Math.max(bars.right, cutout.right);
            insetBottom = Math.max(bars.bottom, cutout.bottom);
        } else if (insets != null) {
            insetLeft = insets.getSystemWindowInsetLeft();
            insetTop = insets.getSystemWindowInsetTop();
            insetRight = insets.getSystemWindowInsetRight();
            insetBottom = insets.getSystemWindowInsetBottom();
            if (insets.getDisplayCutout() != null) {
                insetLeft = Math.max(insetLeft, insets.getDisplayCutout().getSafeInsetLeft());
                insetTop = Math.max(insetTop, insets.getDisplayCutout().getSafeInsetTop());
                insetRight = Math.max(insetRight, insets.getDisplayCutout().getSafeInsetRight());
                insetBottom = Math.max(insetBottom, insets.getDisplayCutout().getSafeInsetBottom());
            }
        }
        usableLeft = insetLeft;
        usableTop = insetTop;
        usableWidth = Math.max(0, getWidth() - insetLeft - insetRight);
        usableHeight = Math.max(0, getHeight() - insetTop - insetBottom);
        layoutElements();
    }

    private void layoutElements() {
        if (usableWidth < 1 || usableHeight < 1) return;
        float baseSize = Math.min(usableWidth, usableHeight);

        for (TouchControlElement el : elements) {
            float relX = el.getRelX();
            float relY = el.getRelY();
            el.layout(usableLeft, usableTop, usableWidth, usableHeight, baseSize);
            clampElementPosition(el);
            el.layout(usableLeft, usableTop, usableWidth, usableHeight, baseSize);
            // Only the drawing is limited to this screen. Keeping the limited position would
            // save it, and a moment in portrait would move the player's buttons for good.
            el.setRelX(relX);
            el.setRelY(relY);
        }
    }

    private void clampElementPosition(TouchControlElement element) {
        float marginX = Math.min(0.5f, (element.getBoundsRight() - element.getCenterX()) / usableWidth);
        float marginY = Math.min(0.5f, (element.getBoundsBottom() - element.getCenterY()) / usableHeight);
        element.setRelX(Math.max(marginX, Math.min(1.0f - marginX, element.getRelX())));
        element.setRelY(Math.max(marginY, Math.min(1.0f - marginY, element.getRelY())));
    }

    // ---- Input Handling ----

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked();
        boolean usable = visibility.touched(SystemClock.uptimeMillis()) || editMode;
        show(usable);
        if (!usable) return false;

        // Edit mode: handle drag/pinch
        if (editMode) {
            handleEditTouch(event, action);
            return true;
        }

        // Normal mode: distribute to elements
        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                int idx = event.getActionIndex();
                float x = event.getX(idx);
                float y = event.getY(idx);
                TouchControlElement hit = pressedAt(x, y);
                if (hit != null) {
                    hit.onTouchEvent(event, action, idx, x, y);
                    invalidate();
                    return true;
                }
                return false;
            }
            case MotionEvent.ACTION_POINTER_DOWN: {
                int idx = event.getActionIndex();
                float x = event.getX(idx);
                float y = event.getY(idx);
                TouchControlElement hit = pressedAt(x, y);
                if (hit != null) {
                    hit.onTouchEvent(event, action, idx, x, y);
                    invalidate();
                    return true;
                }
                return true;
            }
            case MotionEvent.ACTION_MOVE: {
                boolean anyTracking = false;
                for (int i = 0; i < event.getPointerCount(); i++) {
                    int pid = event.getPointerId(i);
                    for (TouchControlElement el : elements) {
                        if (el.pointerId == pid) {
                            el.onTouchEvent(event, MotionEvent.ACTION_MOVE, i,
                                           event.getX(i), event.getY(i));
                            anyTracking = true;
                        }
                    }
                }
                if (anyTracking) {
                    publishInput();
                    invalidate();
                    return true;
                }
                return true;
            }
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                scheduleSave();
                return true;
            case MotionEvent.ACTION_POINTER_UP: {
                int id = event.getPointerId(event.getActionIndex());
                boolean wasTracking = false;
                for (TouchControlElement el : elements) {
                    if (el.pointerId == id) {
                        el.onTouchEvent(event, action, event.getActionIndex(),
                                       event.getX(event.getActionIndex()),
                                       event.getY(event.getActionIndex()));
                        wasTracking = true;
                    }
                }
                if (wasTracking) {
                    publishInput();
                    invalidate();
                    if (editMode) scheduleSave();
                    return true;
                }
                return true;
            }
            case MotionEvent.ACTION_UP:
                releaseAll();
                return true;
            default:
                return false;
        }
    }

    private TouchControlElement findElementAt(float x, float y) {
        for (TouchControlElement el : elements) {
            if (!el.isVisible()) continue;
            if (el.hitTest(x, y)) return el;
        }
        return null;
    }

    /** The control a new finger presses. A floating stick starts anywhere on the left that nothing else uses. */
    private TouchControlElement pressedAt(float x, float y) {
        TouchControlElement hit = findElementAt(x, y);
        boolean left = x < usableLeft + usableWidth * 0.45f && y > usableTop + usableHeight * 0.25f;
        if (!config.floating || (hit == null ? !left : !(hit instanceof TouchAnalog))) return hit;
        for (TouchControlElement el : elements) {
            if (!(el instanceof TouchAnalog) || !el.isVisible() || el.pointerId >= 0) continue;
            ((TouchAnalog) el).land(x, y);
            return el;
        }
        return hit;
    }

    boolean isControlAt(float x, float y) {
        return visibility.shown() && findElementAt(x, y) != null;
    }

    /** Pixels from the right edge that the buttons in the top right corner take up. */
    int topRightReserved() {
        float left = getWidth();
        if (isOff()) return 0;
        for (TouchControlElement el : elements)
            if (el.isVisible() && el.getCenterY() < getHeight() * 0.25f && el.getCenterX() > getWidth() * 0.75f)
                left = Math.min(left, el.getBoundsLeft());
        return Math.round(getWidth() - left);
    }

    // ---- Edit Mode ----

    private void handleEditTouch(MotionEvent event, int action) {
        switch (action) {
            case MotionEvent.ACTION_DOWN: {
                int idx = event.getActionIndex();
                float x = event.getX(idx);
                float y = event.getY(idx);
                TouchControlElement hit = findElementAt(x, y);
                if (hit != null) {
                    draggingElement = hit;
                    dragStartX = x;
                    dragStartY = y;
                    dragStartRelX = hit.getRelX();
                    dragStartRelY = hit.getRelY();
                    editPointer1 = event.getPointerId(idx);
                }
                break;
            }
            case MotionEvent.ACTION_POINTER_DOWN: {
                if (draggingElement != null && editPointer2 < 0) {
                    int idx = event.getActionIndex();
                    int firstIndex = findPointerIndex(editPointer1, event);
                    float x2 = event.getX(idx);
                    float y2 = event.getY(idx);
                    if (firstIndex >= 0 && findElementAt(x2, y2) == draggingElement) {
                        editPointer2 = event.getPointerId(idx);
                        float x1 = event.getX(firstIndex);
                        float y1 = event.getY(firstIndex);
                        pinchStartDist = dist(x1, y1, x2, y2);
                        pinchStartScale = draggingElement.getScale();
                        pinchElement = draggingElement;
                        pinching = true;
                    }
                }
                break;
            }
            case MotionEvent.ACTION_MOVE: {
                if (pinching && draggingElement != null && pinchElement != draggingElement) {
                    pinchElement = draggingElement;
                }
                if (pinching && pinchElement != null && editPointer1 >= 0 && editPointer2 >= 0) {
                    int i1 = findPointerIndex(editPointer1, event);
                    int i2 = findPointerIndex(editPointer2, event);
                    if (i1 >= 0 && i2 >= 0) {
                        float d = dist(event.getX(i1), event.getY(i1), event.getX(i2), event.getY(i2));
                        float ratio = d / Math.max(pinchStartDist, 1);
                        pinchElement.setScale(pinchStartScale * ratio);
                        layoutElements();
                        clampElementPosition(pinchElement);
                        pinchElement.layout(usableLeft, usableTop, usableWidth, usableHeight,
                                Math.min(usableWidth, usableHeight));
                        saveElementConfig(pinchElement);
                        scheduleSave();
                    }
                } else if (draggingElement != null) {
                    int i1 = findPointerIndex(editPointer1, event);
                    if (i1 >= 0) {
                        float x = event.getX(i1);
                        float y = event.getY(i1);
                        float dx = (x - dragStartX) / usableWidth;
                        float dy = (y - dragStartY) / usableHeight;
                        draggingElement.setRelX(dragStartRelX + dx);
                        draggingElement.setRelY(dragStartRelY + dy);
                        layoutElements();
                        saveElementConfig(draggingElement);
                        scheduleSave();
                    }
                }
                publishInput();
                invalidate();
                break;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: {
                int upId = event.getPointerId(event.getActionIndex());
                if (upId == editPointer1) {
                    int remainingIndex = findPointerIndex(editPointer2, event);
                    editPointer1 = editPointer2;
                    editPointer2 = -1;
                    pinching = false;
                    pinchElement = null;
                    if (editPointer1 >= 0 && draggingElement != null && remainingIndex >= 0) {
                        dragStartX = event.getX(remainingIndex);
                        dragStartY = event.getY(remainingIndex);
                        dragStartRelX = draggingElement.getRelX();
                        dragStartRelY = draggingElement.getRelY();
                    } else {
                        draggingElement = null;
                    }
                } else if (upId == editPointer2) {
                    int remainingIndex = findPointerIndex(editPointer1, event);
                    editPointer2 = -1;
                    pinching = false;
                    pinchElement = null;
                    if (draggingElement != null && remainingIndex >= 0) {
                        dragStartX = event.getX(remainingIndex);
                        dragStartY = event.getY(remainingIndex);
                        dragStartRelX = draggingElement.getRelX();
                        dragStartRelY = draggingElement.getRelY();
                    }
                }
                if (editPointer1 < 0 && editPointer2 < 0) {
                    draggingElement = null;
                    pinching = false;
                }
                if (action == MotionEvent.ACTION_UP) {
                    draggingElement = null;
                    pinchElement = null;
                    editPointer1 = -1;
                    editPointer2 = -1;
                    pinching = false;
                }
                publishInput();
                invalidate();
                scheduleSave();
                break;
            }
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                scheduleSave();
                break;
        }
    }

    private void saveElementConfig(TouchControlElement element) {
        if (config != null) config.setButtonConfig(element.getId(), element.toConfig());
    }

    private int findPointerIndex(int pid, MotionEvent event) {
        for (int i = 0; i < event.getPointerCount(); i++) {
            if (event.getPointerId(i) == pid) return i;
        }
        return -1;
    }

    private static float dist(float x1, float y1, float x2, float y2) {
        float dx = x2 - x1, dy = y2 - y1;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }

    // ---- Input Publishing ----

    void publishInput() {
        combinedButtons = 0;
        combinedLx = 128;
        combinedLy = 128;

        for (TouchControlElement el : elements) {
            if (!el.isVisible()) continue;
            if (el.isOutActive()) {
                combinedButtons |= el.getOutButtons();
                if (el.getOutLx() != 128 || el.getOutLy() != 128) {
                    combinedLx = el.getOutLx();
                    combinedLy = el.getOutLy();
                }
            }
        }

        int lx = Math.max(0, Math.min(255, combinedLx));
        int ly = Math.max(0, Math.min(255, combinedLy));
        Sonic4Activity.nativeSetPad(combinedButtons, lx, ly);
        if ((combinedButtons & ~pulsed) != 0 && config != null && config.haptic) pulse(config.hapticStrength);
        pulsed = combinedButtons;
    }

    /** A short vibration of the phone, 0 to 100. Without control of the strength, it is the length. */
    void pulse(int strength) {
        if (strength <= 0) return;
        if (vibrator == null) vibrator = getContext().getSystemService(Vibrator.class);
        if (vibrator == null || !vibrator.hasVibrator()) return;
        VibrationEffect effect = vibrator.hasAmplitudeControl()
                ? VibrationEffect.createOneShot(PULSE_MS, Math.max(1, strength * 255 / 100))
                : VibrationEffect.createOneShot(Math.max(5, PULSE_MS * 2 * strength / 100), VibrationEffect.DEFAULT_AMPLITUDE);
        // The player asked for it here: not subject to the phone's own touch feedback setting.
        if (Build.VERSION.SDK_INT >= 33)
            vibrator.vibrate(effect, VibrationAttributes.createForUsage(VibrationAttributes.USAGE_MEDIA));
        else
            vibrator.vibrate(effect, new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build());
    }

    public void releaseAll() {
        for (TouchControlElement el : elements) {
            el.forceRelease();
        }
        draggingElement = null;
        pinchElement = null;
        editPointer1 = -1;
        editPointer2 = -1;
        pinching = false;
        publishInput();
        invalidate();
    }

    // ---- Rendering ----

    @Override
    protected void onDraw(Canvas canvas) {
        // Draw semi-transparent background in edit mode (to show it's a HUD layer)
        if (editMode) {
            fillPaint.setColor(Color.argb(32, 0, 0, 0));
            canvas.drawRect(0, 0, getWidth(), getHeight(), fillPaint);
        }

        for (TouchControlElement el : elements) {
            el.draw(canvas);
        }

        // Edit mode instructions
        if (editMode) {
            drawEditOverlay(canvas);
        }
    }

    private void drawEditOverlay(Canvas canvas) {
        float density = getResources().getDisplayMetrics().density;
        textPaint.setTextSize(22 * density);
        textPaint.setColor(Color.argb(200, 255, 200, 50));
        textPaint.setTextAlign(Paint.Align.LEFT);
        float left = insetLeft + (Sonic4Activity.SETTINGS_BUTTON_END_DP + 8) * density;     // beside the HUD button
        canvas.drawText(text(R.string.touch_edit), left, insetTop + 44 * density, textPaint);

        textPaint.setTextSize(14 * density);
        String hint = text(R.string.touch_edit_hint);
        int width = (int) Math.max(1, getWidth() * 0.62f - left);
        StaticLayout lines = StaticLayout.Builder.obtain(hint, 0, hint.length(), textPaint, width).build();
        canvas.save();
        canvas.translate(left, insetTop + 52 * density);
        lines.draw(canvas);
        canvas.restore();
    }

    // ---- Public API ----

    public Paint getFillPaint() { return fillPaint; }
    public Paint getStrokePaint() { return strokePaint; }
    public Paint getTextPaint() { return textPaint; }
}
