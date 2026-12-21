/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.BitmapDrawable;
import android.text.TextUtils;
import android.util.LruCache;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import androidx.annotation.VisibleForTesting;
import androidx.constraintlayout.widget.ConstraintLayout;

import org.chromium.base.Callback;
import org.chromium.base.ThreadUtils;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.brave.browser.ntp_widgets.R;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.components.browser_ui.widget.tile.TileView;

import java.util.ArrayList;
import java.util.List;

@NullMarked
public final class SponsoredSiteTileViewBinder {
    private static final int MAX_CACHED_ICON_COUNT = 8;

    private static final LruCache<String, Bitmap> sIconCache =
            new LruCache<>(MAX_CACHED_ICON_COUNT);

    private SponsoredSiteTileViewBinder() {}

    /**
     * Decodes the icons of {@code sponsoredSites} in the background and passes {@code callback} the
     * sponsored sites whose icon was decoded, with their icon, in the order of {@code
     * sponsoredSites}. Must be called on the UI thread.
     */
    public static void loadIcons(
            Context context,
            List<SponsoredSite> sponsoredSites,
            Callback<List<SponsoredSite>> callback) {
        ThreadUtils.assertOnUiThread();
        int iconSize =
                context.getResources()
                        .getDimensionPixelSize(
                                org.chromium.components.browser_ui.widget.R.dimen
                                        .tile_view_icon_size);
        List<SponsoredSite> sites = new ArrayList<>(sponsoredSites);
        List<@Nullable Bitmap> cachedIcons = new ArrayList<>();
        for (SponsoredSite sponsoredSite : sites) {
            cachedIcons.add(sIconCache.get(sponsoredSite.getImagePath()));
        }

        PostTask.postTask(
                TaskTraits.USER_VISIBLE_MAY_BLOCK,
                () -> {
                    List<@Nullable Bitmap> icons = new ArrayList<>();
                    for (int i = 0; i < sites.size(); i++) {
                        Bitmap cachedIcon = cachedIcons.get(i);
                        icons.add(
                                cachedIcon != null
                                        ? cachedIcon
                                        : decodeIcon(sites.get(i).getImagePath(), iconSize));
                    }
                    PostTask.postTask(
                            TaskTraits.UI_DEFAULT,
                            () -> callback.onResult(cacheIcons(sites, icons)));
                });
    }

    /**
     * Binds {@code sponsoredSite}, returned by {@link #loadIcons}, to {@code tileView}. Must be
     * called once, on the UI thread, on a newly inflated {@code tileView}.
     */
    public static void bind(
            TileView tileView,
            SponsoredSite sponsoredSite,
            Runnable onClickRunnable,
            Runnable onLongClickRunnable) {
        Bitmap icon = sponsoredSite.getIcon();
        assert icon != null;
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

        if (icon != null) {
            tileView.setIconDrawable(new BitmapDrawable(tileView.getResources(), icon));
        }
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
        adDisclosureView.setEllipsize(TextUtils.TruncateAt.END);
        adDisclosureView.setTextAppearance(R.style.BraveNtpSponsoredSiteAdDisclosureText);
        adDisclosureView.setLineHeight(
                tileView.getResources()
                        .getDimensionPixelSize(
                                R.dimen.brave_ntp_sponsored_site_ad_disclosure_line_height));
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
        layoutParams.constrainedWidth = true;
        textContainer.addView(adDisclosureView, layoutParams);
    }

    private static List<SponsoredSite> cacheIcons(
            List<SponsoredSite> sponsoredSites, List<@Nullable Bitmap> icons) {
        List<SponsoredSite> sponsoredSitesWithIcon = new ArrayList<>();
        for (int i = 0; i < sponsoredSites.size(); i++) {
            SponsoredSite sponsoredSite = sponsoredSites.get(i);
            Bitmap icon = icons.get(i);
            if (icon == null) continue;

            sIconCache.put(sponsoredSite.getImagePath(), icon);
            sponsoredSitesWithIcon.add(sponsoredSite.withIcon(icon));
        }
        return sponsoredSitesWithIcon;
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
}
