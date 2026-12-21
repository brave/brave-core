/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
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
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicReference;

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

    private static List<SponsoredSite> loadIcons(List<SponsoredSite> sponsoredSites) {
        AtomicReference<List<SponsoredSite>> sponsoredSitesWithIcon = new AtomicReference<>();
        SponsoredSiteTileViewBinder.loadIcons(
                ContextUtils.getApplicationContext(), sponsoredSites, sponsoredSitesWithIcon::set);
        RobolectricUtil.runAllBackgroundAndUi();
        assertNotNull(sponsoredSitesWithIcon.get());
        return sponsoredSitesWithIcon.get();
    }

    private static List<String> getImagePaths(List<SponsoredSite> sponsoredSites) {
        List<String> imagePaths = new ArrayList<>();
        for (SponsoredSite sponsoredSite : sponsoredSites) {
            imagePaths.add(sponsoredSite.getImagePath());
        }
        return imagePaths;
    }

    private static Bitmap createIcon() {
        return Bitmap.createBitmap(/* width= */ 1, /* height= */ 1, Bitmap.Config.ARGB_8888);
    }

    private static void bind(
            TileView tileView,
            SponsoredSite sponsoredSite,
            Runnable onClickRunnable,
            Runnable onLongClickRunnable) {
        SponsoredSiteTileViewBinder.bind(
                tileView,
                sponsoredSite.withIcon(createIcon()),
                onClickRunnable,
                onLongClickRunnable);
    }

    private static void bind(TileView tileView, SponsoredSite sponsoredSite) {
        bind(tileView, sponsoredSite, () -> {}, () -> {});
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
                /* hasGenuineVisit= */ true);
    }

    private static SponsoredSite createSponsoredSiteWithImage(String imagePath) {
        return new SponsoredSite(
                "Foo",
                /* adDisclosure= */ "",
                new GURL("https://foo.com"),
                imagePath,
                /* hasGenuineVisit= */ true);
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

        bind(tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"));

        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        TextView titleView = tileView.findViewById(R.id.tile_view_title);
        assertEquals(3, textContainer.getChildCount());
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

        bind(tileView, createSponsoredSite(/* adDisclosure= */ ""));

        ViewGroup textContainer = tileView.findViewById(R.id.tile_text_container);
        assertEquals(2, textContainer.getChildCount());
    }

    @Test
    public void setsContentDescriptionWhenBound() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();

        bind(tileView, createSponsoredSite(/* adDisclosure= */ "Sponsored"));

        assertEquals("Foo, Sponsored", tileView.getContentDescription().toString());
    }

    @Test
    public void setsIconWhenBound() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        Bitmap icon = createIcon();

        SponsoredSiteTileViewBinder.bind(
                tileView,
                createSponsoredSite(/* adDisclosure= */ "Sponsored").withIcon(icon),
                () -> {},
                () -> {});

        assertSame(icon, getIcon(tileView));
    }

    @Test
    public void runsClickRunnableWhenTileIsClicked() {
        TileView tileView = SponsoredSiteTileViewTestUtil.createTileView();
        AtomicBoolean wasClicked = new AtomicBoolean();
        bind(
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
        bind(
                tileView,
                createSponsoredSite(/* adDisclosure= */ "Sponsored"),
                () -> {},
                () -> wasLongClicked.set(true));

        tileView.performLongClick();

        assertTrue(wasLongClicked.get());
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void loadsIconWhenImageIsDecoded() throws IOException {
        SponsoredSite sponsoredSite =
                createSponsoredSiteWithImage(writeWebpImage(/* width= */ 32, /* height= */ 32));

        List<SponsoredSite> sponsoredSites = loadIcons(List.of(sponsoredSite));

        assertEquals(1, sponsoredSites.size());
        Bitmap icon = sponsoredSites.get(0).getIcon();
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
                        .getDimensionPixelSize(R.dimen.tile_view_icon_size);
        SponsoredSite sponsoredSite =
                createSponsoredSiteWithImage(
                        writeWebpImage(/* width= */ iconSize * 4, /* height= */ iconSize * 4));

        List<SponsoredSite> sponsoredSites = loadIcons(List.of(sponsoredSite));

        assertEquals(1, sponsoredSites.size());
        Bitmap icon = sponsoredSites.get(0).getIcon();
        assertNotNull(icon);
        assertEquals(iconSize, icon.getWidth());
        assertEquals(iconSize, icon.getHeight());
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void skipsSponsoredSiteWhenImageCannotBeDecoded() throws IOException {
        String imagePath = writeWebpImage(/* width= */ 32, /* height= */ 32);

        List<SponsoredSite> sponsoredSites =
                loadIcons(
                        List.of(
                                createSponsoredSiteWithImage(NONEXISTENT_IMAGE_PATH),
                                createSponsoredSiteWithImage(imagePath)));

        assertEquals(List.of(imagePath), getImagePaths(sponsoredSites));
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void keepsSponsoredSitesOrder() throws IOException {
        String fooImagePath = writeWebpImage(/* width= */ 32, /* height= */ 32);
        String barImagePath = writeWebpImage(/* width= */ 32, /* height= */ 32);

        List<SponsoredSite> sponsoredSites =
                loadIcons(
                        List.of(
                                createSponsoredSiteWithImage(barImagePath),
                                createSponsoredSiteWithImage(fooImagePath)));

        assertEquals(List.of(barImagePath, fooImagePath), getImagePaths(sponsoredSites));
    }

    @Test
    @GraphicsMode(GraphicsMode.Mode.NATIVE)
    public void loadsCachedIconWithoutDecodingAgain() throws IOException {
        String imagePath = writeWebpImage(/* width= */ 32, /* height= */ 32);
        Bitmap icon = loadIcons(List.of(createSponsoredSiteWithImage(imagePath))).get(0).getIcon();
        assertNotNull(icon);

        List<SponsoredSite> sponsoredSites =
                loadIcons(List.of(createSponsoredSiteWithImage(imagePath)));

        assertSame(icon, sponsoredSites.get(0).getIcon());
    }
}
