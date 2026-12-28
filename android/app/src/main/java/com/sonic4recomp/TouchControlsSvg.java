package com.sonic4recomp;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.RectF;

/** Draws the picture of a touch control inside its bounds, keeping its proportions. */
final class TouchControlsSvg {
    private TouchControlsSvg() {}

    static void drawIcon(Canvas canvas, Bitmap icon, RectF bounds, Paint paint) {
        if (icon == null) return;
        float width = bounds.width();
        float height = bounds.height();
        float fit = Math.min(width / icon.getWidth(), height / icon.getHeight());
        float drawWidth = icon.getWidth() * fit;
        float drawHeight = icon.getHeight() * fit;
        float left = bounds.centerX() - drawWidth * 0.5f;
        float top = bounds.centerY() - drawHeight * 0.5f;
        bounds.set(left, top, left + drawWidth, top + drawHeight);
        canvas.drawBitmap(icon, null, bounds, paint);
    }
}
