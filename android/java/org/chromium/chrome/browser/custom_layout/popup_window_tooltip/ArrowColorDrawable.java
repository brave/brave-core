/**
 * Copyright (c) 2021 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/.
 */
package org.chromium.chrome.browser.custom_layout.popup_window_tooltip;

import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.drawable.ColorDrawable;

import androidx.annotation.ColorInt;

public class ArrowColorDrawable extends ColorDrawable {
    public static final int LEFT = 0;
    public static final int TOP = 1;
    public static final int RIGHT = 2;
    public static final int BOTTOM = 3;
    public static final int AUTO = 4;

    private final Paint mPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint mBorderPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final int mBackgroundColor;
    private Path mPath;
    private Path mBorderPath;
    private final int mDirection;

    ArrowColorDrawable(@ColorInt int foregroundColor, int direction) {
        this(foregroundColor, direction, Color.TRANSPARENT, /* borderWidth= */ 0f);
    }

    ArrowColorDrawable(
            @ColorInt int foregroundColor,
            int direction,
            @ColorInt int borderColor,
            float borderWidth) {
        this.mBackgroundColor = Color.TRANSPARENT;
        this.mPaint.setColor(foregroundColor);
        this.mBorderPaint.setStyle(Paint.Style.STROKE);
        this.mBorderPaint.setStrokeJoin(Paint.Join.ROUND);
        this.mBorderPaint.setColor(borderColor);
        this.mBorderPaint.setStrokeWidth(borderWidth);
        this.mDirection = direction;
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        super.onBoundsChange(bounds);
        updatePath(bounds);
    }

    private synchronized void updatePath(Rect bounds) {
        mBorderPath = new Path();

        float inset = mBorderPaint.getStrokeWidth() / 2;
        float width = bounds.width();
        float height = bounds.height();

        switch (mDirection) {
            case LEFT:
                mBorderPath.moveTo(width, height - inset);
                mBorderPath.lineTo(inset, height / 2);
                mBorderPath.lineTo(width, inset);
                break;
            case TOP:
                mBorderPath.moveTo(inset, height);
                mBorderPath.lineTo(width / 2, inset);
                mBorderPath.lineTo(width - inset, height);
                break;
            case RIGHT:
                mBorderPath.moveTo(0, inset);
                mBorderPath.lineTo(width - inset, height / 2);
                mBorderPath.lineTo(0, height - inset);
                break;
            case BOTTOM:
                mBorderPath.moveTo(inset, 0);
                mBorderPath.lineTo(width / 2, height - inset);
                mBorderPath.lineTo(width - inset, 0);
                break;
        }

        mPath = new Path(mBorderPath);
        mPath.close();
    }

    @Override
    public void draw(Canvas canvas) {
        canvas.drawColor(mBackgroundColor);
        if (mPath == null) updatePath(getBounds());
        canvas.drawPath(mPath, mPaint);
        if (mBorderPaint.getStrokeWidth() > 0) {
            canvas.drawPath(mBorderPath, mBorderPaint);
        }
    }

    @Override
    public void setAlpha(int alpha) {
        mPaint.setAlpha(alpha);
        mBorderPaint.setAlpha(alpha);
    }

    @Override
    public void setColor(@ColorInt int color) {
        mPaint.setColor(color);
    }

    @Override
    public void setColorFilter(ColorFilter colorFilter) {
        mPaint.setColorFilter(colorFilter);
        mBorderPaint.setColorFilter(colorFilter);
    }

    @Override
    public int getOpacity() {
        if (mPaint.getColorFilter() != null) {
            return PixelFormat.TRANSLUCENT;
        }

        switch (mPaint.getColor() >>> 24) {
            case 255:
                return PixelFormat.OPAQUE;
            case 0:
                return PixelFormat.TRANSPARENT;
        }
        return PixelFormat.TRANSLUCENT;
    }
}
