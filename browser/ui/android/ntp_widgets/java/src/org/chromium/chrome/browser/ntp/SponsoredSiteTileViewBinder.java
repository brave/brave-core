/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.util.LruCache;
import android.util.TypedValue;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import androidx.annotation.VisibleForTesting;
import androidx.constraintlayout.widget.ConstraintLayout;

import org.chromium.base.ThreadUtils;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.brave.browser.ntp_widgets.R;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.components.browser_ui.widget.tile.TileView;

@NullMarked
public final class SponsoredSiteTileViewBinder {
    private static final float AD_DISCLOSURE_TEXT_ALPHA = 0.6f;
    private static final float AD_DISCLOSURE_LETTER_SPACING = 0.01f;
    private static final int MAX_CACHED_ICON_COUNT = 8;

    private static final LruCache<String, Bitmap> sIconCache =
            new LruCache<>(MAX_CACHED_ICON_COUNT);

    private SponsoredSiteTileViewBinder() {}

    public static void bind(
            TileView tileView,
            SponsoredSite sponsoredSite,
            Runnable onClickRunnable,
            Runnable onLongClickRunnable) {
        String adDisclosure = sponsoredSite.getAdDisclosure();
        if (!adDisclosure.isEmpty()) {
            addAdDisclosureView(tileView, adDisclosure);
        }

        tileView.setContentDescription(getContentDescription(tileView.getContext(), sponsoredSite));
        tileView.setOnClickListener((View view) -> onClickRunnable.run());
        tileView.setOnLongClickListener(
                (View view) -> {
                    onLongClickRunnable.run();
                    return true;
                });

        loadIcon(tileView, sponsoredSite.getImagePath());
    }

    @VisibleForTesting
    static void clearIconCacheForTesting() {
        sIconCache.evictAll();
    }

    @VisibleForTesting
    static String getContentDescription(Context context, SponsoredSite sponsoredSite) {
        String adDisclosure = sponsoredSite.getAdDisclosure();
        if (adDisclosure.isEmpty()) {
            return sponsoredSite.getTitle();
        }
        return context.getString(
                R.string.brave_ntp_sponsored_site_tile_content_description,
                sponsoredSite.getTitle(),
                adDisclosure);
    }

    private static void addAdDisclosureView(TileView tileView, String adDisclosure) {
        TextView titleView =
                tileView.findViewById(
                        org.chromium.components.browser_ui.widget.R.id.tile_view_title);
        ViewGroup textContainer =
                tileView.findViewById(
                        org.chromium.components.browser_ui.widget.R.id.tile_text_container);
        assert titleView != null && textContainer instanceof ConstraintLayout;
        if (titleView == null || !(textContainer instanceof ConstraintLayout)) return;

        TextView adDisclosureView = new TextView(tileView.getContext());
        adDisclosureView.setId(View.generateViewId());
        adDisclosureView.setText(adDisclosure);
        adDisclosureView.setSingleLine(true);
        Resources resources = tileView.getResources();
        adDisclosureView.setTextSize(
                TypedValue.COMPLEX_UNIT_PX,
                resources.getDimension(R.dimen.brave_ntp_sponsored_site_ad_disclosure_text_size));
        adDisclosureView.setLineHeight(
                resources.getDimensionPixelSize(
                        R.dimen.brave_ntp_sponsored_site_ad_disclosure_line_height));
        adDisclosureView.setLetterSpacing(AD_DISCLOSURE_LETTER_SPACING);
        int titleColor = titleView.getCurrentTextColor();
        adDisclosureView.setTextColor(
                Color.argb(
                        Math.round(Color.alpha(titleColor) * AD_DISCLOSURE_TEXT_ALPHA),
                        Color.red(titleColor),
                        Color.green(titleColor),
                        Color.blue(titleColor)));
        adDisclosureView.setShadowLayer(
                titleView.getShadowRadius(),
                titleView.getShadowDx(),
                titleView.getShadowDy(),
                titleView.getShadowColor());
        adDisclosureView.setPadding(0, 0, 0, titleView.getPaddingBottom());
        titleView.setPadding(
                titleView.getPaddingLeft(),
                titleView.getPaddingTop(),
                titleView.getPaddingRight(),
                /* bottom= */ 0);

        ConstraintLayout.LayoutParams layoutParams =
                new ConstraintLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
        layoutParams.topToBottom = titleView.getId();
        layoutParams.startToStart = ConstraintLayout.LayoutParams.PARENT_ID;
        layoutParams.endToEnd = ConstraintLayout.LayoutParams.PARENT_ID;
        textContainer.addView(adDisclosureView, layoutParams);
    }

    private static void loadIcon(TileView tileView, String imagePath) {
        ThreadUtils.assertOnUiThread();
        Bitmap cachedIcon = sIconCache.get(imagePath);
        if (cachedIcon != null) {
            setIcon(tileView, cachedIcon);
            return;
        }

        int iconSize =
                tileView.getResources()
                        .getDimensionPixelSize(
                                org.chromium.components.browser_ui.widget.R.dimen
                                        .tile_view_icon_size);
        PostTask.postTask(
                TaskTraits.USER_VISIBLE_MAY_BLOCK,
                () -> {
                    Bitmap icon = decodeIcon(imagePath, iconSize);
                    if (icon == null) return;
                    PostTask.postTask(
                            TaskTraits.UI_DEFAULT,
                            () -> {
                                sIconCache.put(imagePath, icon);
                                setIcon(tileView, icon);
                            });
                });
    }

    private static @Nullable Bitmap decodeIcon(String imagePath, int iconSize) {
        if (iconSize <= 0) return null;

        BitmapFactory.Options boundsOptions = new BitmapFactory.Options();
        boundsOptions.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(imagePath, boundsOptions);
        if (boundsOptions.outWidth <= 0 || boundsOptions.outHeight <= 0) return null;

        BitmapFactory.Options decodeOptions = new BitmapFactory.Options();
        decodeOptions.inSampleSize = 1;
        while (boundsOptions.outWidth / (decodeOptions.inSampleSize * 2) >= iconSize
                && boundsOptions.outHeight / (decodeOptions.inSampleSize * 2) >= iconSize) {
            decodeOptions.inSampleSize *= 2;
        }
        return BitmapFactory.decodeFile(imagePath, decodeOptions);
    }

    private static void setIcon(TileView tileView, Bitmap icon) {
        tileView.setIconDrawable(new BitmapDrawable(tileView.getResources(), icon));
    }
}
