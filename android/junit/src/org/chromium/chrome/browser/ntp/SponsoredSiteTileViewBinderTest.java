/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.text.TextUtils;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.constraintlayout.widget.ConstraintLayout;

import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.RobolectricUtil;
import org.chromium.build.annotations.Nullable;
import org.chromium.components.browser_ui.widget.R;
import org.chromium.components.browser_ui.widget.tile.TileView;
import org.chromium.url.GURL;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;

@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class SponsoredSiteTileViewBinderTest {
    private static final String NONEXISTENT_IMAGE_PATH = "/nonexistent/foo.webp";

    @Rule public TemporaryFolder mTemporaryFolder = new TemporaryFolder();

    @SuppressWarnings("deprecation")
    private String writeWebpImage(int width, int height) throws IOException {
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        bitmap.eraseColor(Color.RED);
        File imageFile = mTemporaryFolder.newFile();
        try (FileOutputStream outputStream = new FileOutputStream(imageFile)) {
            assertTrue(
                    bitmap.compress(Bitmap.CompressFormat.WEBP, /* quality= */ 100, outputStream));
        }
        return imageFile.getAbsolutePath();
    }

    private static void bind(TileView tileView, SponsoredSite sponsoredSite) {
        SponsoredSiteTileViewBinder.bind(tileView, sponsoredSite, () -> {}, () -> {});
    }

    private static @Nullable Bitmap getIcon(TileView tileView) {
        ImageView iconView = tileView.findViewById(R.id.tile_view_icon);
        Drawable icon = iconView.getDrawable();
        return icon instanceof BitmapDrawable bitmapDrawable ? bitmapDrawable.getBitmap() : null;
    }

    private static @Nullable TextView findAdDisclosureView(TileView tileView) {
        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        int titleViewId = tileView.findViewById(R.id.tile_view_title).getId();
        for (int i = 0; i < textContainer.getChildCount(); i++) {
            View child = textContainer.getChildAt(i);
            if (child.getLayoutParams() instanceof ConstraintLayout.LayoutParams layoutParams
                    && layoutParams.topToBottom == titleViewId) {
                return (TextView) child;
            }
        }
        return null;
    }

    private static SponsoredSite createSponsoredSite(String adDisclosure) {
        return new SponsoredSite(
                "Foo",
                adDisclosure,
                new GURL("https://foo.com"),
                NONEXISTENT_IMAGE_PATH,
                /* replacedTopSites= */ List.of());
    }

    private static SponsoredSite createSponsoredSiteWithImage(String imagePath) {
        return new SponsoredSite(
                "Foo",
                /* adDisclosure= */ "",
                new GURL("https://foo.com"),
                imagePath,
                /* replacedTopSites= */ List.of());
    }

    @Test
    public void contentDescriptionIncludesAdDisclosureWhenAdDisclosureIsSet() {
        SponsoredSite sponsoredSite = createSponsoredSite(/* adDisclosure= */ "Sponsored");

        assertEquals(
                "Foo, Sponsored",
                SponsoredSiteTileViewBinder.getContentDescription(
                        ContextUtils.getApplicationContext(), sponsoredSite));
    }

    @Test
    public void contentDescriptionIsTitleWhenAdDisclosureIsEmpty() {
        SponsoredSite sponsoredSite = createSponsoredSite(/* adDisclosure= */ "");

        assertEquals(
                "Foo",
                SponsoredSiteTileViewBinder.getContentDescription(
                        ContextUtils.getApplicationContext(), sponsoredSite));
    }

    @Test
    public void addsAdDisclosureBelowTitleWithTitleBottomPadding() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        int childCount = textContainer.getChildCount();

        bind(tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"));

        TextView titleView = tileView.findViewById(R.id.tile_view_title);
        assertEquals(childCount + 1, textContainer.getChildCount());
        TextView adDisclosureView = findAdDisclosureView(tileView);
        assertNotNull(adDisclosureView);
        assertEquals("Sponsored", adDisclosureView.getText().toString());
        ConstraintLayout.LayoutParams layoutParams =
                (ConstraintLayout.LayoutParams) adDisclosureView.getLayoutParams();
        assertEquals(ConstraintLayout.LayoutParams.PARENT_ID, layoutParams.startToStart);
        assertEquals(ConstraintLayout.LayoutParams.PARENT_ID, layoutParams.endToEnd);
        assertEquals(
                SponsoredSiteTileViewTestUtil.TITLE_BOTTOM_PADDING,
                adDisclosureView.getPaddingBottom());
        assertEquals(0, titleView.getPaddingBottom());
    }

    @Test
    public void ellipsizesAdDisclosureWithinTileWidth() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"));

        TextView adDisclosureView = findAdDisclosureView(tileView);
        assertNotNull(adDisclosureView);
        assertEquals(1, adDisclosureView.getMaxLines());
        assertEquals(TextUtils.TruncateAt.END, adDisclosureView.getEllipsize());
        ConstraintLayout.LayoutParams layoutParams =
                (ConstraintLayout.LayoutParams) adDisclosureView.getLayoutParams();
        assertTrue(layoutParams.constrainedWidth);
    }

    @Test
    public void stylesAdDisclosureWithAdDisclosureTextAppearance() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"));

        TextView adDisclosureView = findAdDisclosureView(tileView);
        assertNotNull(adDisclosureView);
        Resources resources = tileView.getResources();
        assertEquals(
                resources.getDimension(
                        org.chromium.brave.browser.ntp_widgets.R.dimen
                                .brave_ntp_sponsored_site_ad_disclosure_text_size),
                adDisclosureView.getTextSize(),
                /* delta= */ 0f);
        assertEquals(
                resources.getDimensionPixelSize(
                        org.chromium.brave.browser.ntp_widgets.R.dimen
                                .brave_ntp_sponsored_site_ad_disclosure_line_height),
                adDisclosureView.getLineHeight());
        assertEquals(0.01f, adDisclosureView.getLetterSpacing(), /* delta= */ 0f);
        assertEquals(
                tileView.getContext()
                        .getColor(
                                org.chromium.brave.browser.ntp_widgets.R.color
                                        .brave_ntp_sponsored_site_ad_disclosure_text),
                adDisclosureView.getCurrentTextColor());
    }

    @Test
    public void doesNotAddAdDisclosureWhenAdDisclosureIsEmpty() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        int childCount = textContainer.getChildCount();

        bind(tileView, createSponsoredSite(/* adDisclosure= */ ""));

        assertEquals(childCount, textContainer.getChildCount());
        assertNull(findAdDisclosureView(tileView));
    }

    @Test
    public void setsContentDescriptionWhenBound() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"));

        assertEquals("Foo, Sponsored", tileView.getContentDescription().toString());
    }

    @Test
    public void runsClickRunnableWhenTileIsClicked() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        AtomicBoolean wasClicked = new AtomicBoolean();
        SponsoredSiteTileViewBinder.bind(
                tileView,
                createSponsoredSite(/* adDisclosure= */ "Sponsored"),
                () -> wasClicked.set(true),
                () -> {});

        tileView.performClick();

        assertTrue(wasClicked.get());
    }

    @Test
    public void runsLongClickRunnableWhenTileIsLongClicked() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        AtomicBoolean wasLongClicked = new AtomicBoolean();
        SponsoredSiteTileViewBinder.bind(
                tileView,
                createSponsoredSite(/* adDisclosure= */ "Sponsored"),
                () -> {},
                () -> wasLongClicked.set(true));

        tileView.performLongClick();

        assertTrue(wasLongClicked.get());
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void setsIconWhenImageIsDecoded() throws IOException {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(
                tileView,
                createSponsoredSiteWithImage(writeWebpImage(/* width= */ 32, /* height= */ 32)));
        assertNull(getIcon(tileView));
        RobolectricUtil.runAllBackgroundAndUi();

        Bitmap icon = getIcon(tileView);
        assertNotNull(icon);
        assertEquals(32, icon.getWidth());
        assertEquals(32, icon.getHeight());
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void downsamplesLargeImageToIconSize() throws IOException {
        int iconSize =
                ContextUtils.getApplicationContext()
                        .getResources()
                        .getDimensionPixelSize(R.dimen.tile_view_icon_size_modern);
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(
                tileView,
                createSponsoredSiteWithImage(
                        writeWebpImage(/* width= */ iconSize * 4, /* height= */ iconSize * 4)));
        RobolectricUtil.runAllBackgroundAndUi();

        Bitmap icon = getIcon(tileView);
        assertNotNull(icon);
        assertEquals(iconSize, icon.getWidth());
        assertEquals(iconSize, icon.getHeight());
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void doesNotSetIconWhenImageCannotBeDecoded() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(tileView, createSponsoredSiteWithImage(NONEXISTENT_IMAGE_PATH));
        RobolectricUtil.runAllBackgroundAndUi();

        assertNull(getIcon(tileView));
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void setsCachedIconWithoutDecodingAgain() throws IOException {
        String imagePath = writeWebpImage(/* width= */ 32, /* height= */ 32);
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        bind(tileView, createSponsoredSiteWithImage(imagePath));
        RobolectricUtil.runAllBackgroundAndUi();
        Bitmap icon = getIcon(tileView);
        assertNotNull(icon);
        TileView otherTileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(otherTileView, createSponsoredSiteWithImage(imagePath));

        assertSame(icon, getIcon(otherTileView));
    }
}
