/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.util.AttributeSet;
import android.view.Gravity;
import android.widget.FrameLayout;
import android.widget.LinearLayout;

import androidx.preference.Preference;
import androidx.preference.PreferenceViewHolder;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

import java.util.Random;

/**
 * A grid of selectable solid-color swatches, matching desktop's new tab page solid color list (see
 * browser/resources/brave_new_tab_page_refresh/state/background_store.ts#solidBackgrounds).
 */
@NullMarked
public class BraveSolidColorGridPreference extends Preference {
    // Keep in sync with the `solidBackgrounds` array used by desktop's NTP background settings.
    private static final String[] COLORS = {
        "#5B5C63", "#000000", "#151E9A", "#2197F9", "#1FC3DC",
        "#086582", "#67D4B4", "#077D5A", "#3C790B", "#AFCE57",
        "#F0CB44", "#F28A29", "#FC798F", "#C1226E", "#FAB5EE",
        "#C0C4FF", "#9677EE", "#5433B0", "#4A000C",
    };

    private static final int COLUMN_COUNT = 5;
    private static final int SWATCH_SIZE_DP = 32;
    private static final int SWATCH_MARGIN_DP = 6;
    private static final int SWATCH_RING_PADDING_DP = 4;

    private @Nullable Callback<String> mOnColorSelectedListener;
    private String mSelectedColor = "";

    public BraveSolidColorGridPreference(Context context, AttributeSet attrs) {
        super(context, attrs);
        setLayoutResource(R.layout.brave_solid_color_grid_preference);
        // Preference.onBindViewHolder() always does itemView.setId(mViewId) on every bind, and
        // mViewId defaults to 0 - without this, the grid container's real id gets stomped back
        // to 0 right after inflation, so findViewById(R.id.solid_color_grid) below always fails.
        setViewId(R.id.solid_color_grid);
    }

    public void setOnColorSelectedListener(Callback<String> listener) {
        mOnColorSelectedListener = listener;
    }

    /** The color pre-selected on a fresh install, matching desktop's `solidPreviewBackground`. */
    public static String getDefaultColor() {
        return COLORS[2];
    }

    /** Picks a uniformly random color from the palette, for "Refresh on every new tab" mode. */
    public static String getRandomColor() {
        return COLORS[new Random().nextInt(COLORS.length)];
    }

    /**
     * @param color A "#RRGGBB" string, or "" to show no selection (e.g. random mode).
     */
    public void setSelectedColor(String color) {
        mSelectedColor = color;
        notifyChanged();
    }

    @Override
    public void onBindViewHolder(PreferenceViewHolder holder) {
        super.onBindViewHolder(holder);

        LinearLayout container = (LinearLayout) holder.findViewById(R.id.solid_color_grid);
        if (container == null) return;

        container.removeAllViews();
        for (int i = 0; i < COLORS.length; i += COLUMN_COUNT) {
            LinearLayout row = new LinearLayout(getContext());
            row.setOrientation(LinearLayout.HORIZONTAL);
            container.addView(
                    row,
                    new LinearLayout.LayoutParams(
                            LinearLayout.LayoutParams.WRAP_CONTENT,
                            LinearLayout.LayoutParams.WRAP_CONTENT));
            for (int j = i; j < Math.min(i + COLUMN_COUNT, COLORS.length); j++) {
                row.addView(createSwatchView(COLORS[j]));
            }
        }
    }

    private FrameLayout createSwatchView(String color) {
        Context context = getContext();
        float density = context.getResources().getDisplayMetrics().density;
        int size = Math.round(SWATCH_SIZE_DP * density);
        int margin = Math.round(SWATCH_MARGIN_DP * density);
        int ringPadding = Math.round(SWATCH_RING_PADDING_DP * density);

        FrameLayout container = new FrameLayout(context);
        int containerSize = size + ringPadding * 2;
        LinearLayout.LayoutParams layoutParams =
                new LinearLayout.LayoutParams(containerSize, containerSize);
        layoutParams.setMargins(margin, margin, margin, margin);
        container.setLayoutParams(layoutParams);
        if (color.equalsIgnoreCase(mSelectedColor)) {
            container.setBackgroundResource(R.drawable.brave_solid_color_selected_ring);
        }

        GradientDrawable swatchDrawable = new GradientDrawable();
        swatchDrawable.setShape(GradientDrawable.OVAL);
        try {
            swatchDrawable.setColor(Color.parseColor(color));
        } catch (IllegalArgumentException exc) {
            swatchDrawable.setColor(Color.GRAY);
        }

        FrameLayout swatch = new FrameLayout(context);
        swatch.setBackground(swatchDrawable);
        FrameLayout.LayoutParams swatchParams = new FrameLayout.LayoutParams(size, size);
        swatchParams.gravity = Gravity.CENTER;
        swatch.setLayoutParams(swatchParams);
        swatch.setContentDescription(color);
        swatch.setOnClickListener(
                view -> {
                    setSelectedColor(color);
                    if (mOnColorSelectedListener != null) {
                        mOnColorSelectedListener.onResult(color);
                    }
                });

        container.addView(swatch);
        return container;
    }
}
