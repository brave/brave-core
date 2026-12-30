/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.app.Activity;
import android.view.LayoutInflater;
import android.view.View;

import androidx.annotation.LayoutRes;
import androidx.annotation.VisibleForTesting;

import org.chromium.base.ContextUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.app.ChromeActivity;
import org.chromium.chrome.browser.native_page.BraveContextMenuManager;
import org.chromium.chrome.browser.native_page.BraveSponsoredSiteMenuDelegate;
import org.chromium.chrome.browser.native_page.ContextMenuManager;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.suggestions.mostvisited.BraveMostVisitedSites;
import org.chromium.chrome.browser.suggestions.tile.Tile;
import org.chromium.chrome.browser.suggestions.tile.TileGroup;
import org.chromium.chrome.browser.suggestions.tile.TilesLinearLayout;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.components.browser_ui.widget.tile.TileView;
import org.chromium.components.embedder_support.util.UrlConstants;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.ui.base.PageTransition;
import org.chromium.url.GURL;

import java.util.List;
import java.util.Set;
import java.util.function.Supplier;

@NullMarked
public final class BraveSponsoredSiteTiles {
    private static final String SPONSORED_SITES_LEARN_MORE_URL =
            "https://support.brave.app/hc/en-us/articles/47175807694989";

    private BraveSponsoredSiteTiles() {}

    /**
     * Prepends the sponsored site tiles last published for the page that owns {@code setupDelegate}
     * to {@code parent}. Must be called right after {@code parent} is cleared. Does nothing if
     * there are no sponsored sites or {@code sectionTiles} are stale.
     */
    public static void addTo(
            TilesLinearLayout parent,
            List<Tile> sectionTiles,
            TileGroup.TileSetupDelegate setupDelegate,
            @LayoutRes int tileLayoutResId,
            float tileWidth,
            int titleLines,
            @Nullable Profile profile) {
        if (profile == null) return;

        BraveMostVisitedSites mostVisitedSites = BraveMostVisitedSites.from(setupDelegate);
        if (mostVisitedSites == null) return;

        addTo(
                parent,
                sectionTiles,
                () ->
                        (TileView)
                                LayoutInflater.from(parent.getContext())
                                        .inflate(tileLayoutResId, parent, false),
                tileWidth,
                titleLines,
                profile,
                mostVisitedSites.getSponsoredSites(),
                mostVisitedSites.getReplacedTopSites());
    }

    @VisibleForTesting
    static void addTo(
            TilesLinearLayout parent,
            List<Tile> sectionTiles,
            Supplier<TileView> tileViewFactory,
            float tileWidth,
            int titleLines,
            Profile profile,
            List<SponsoredSite> sponsoredSites,
            Set<GURL> replacedTopSites) {
        if (sponsoredSites.isEmpty()) return;

        for (Tile tile : sectionTiles) {
            // The tiles predate the sponsored sites that replaced this top site.
            if (replacedTopSites.contains(tile.getUrl())) return;
        }

        for (SponsoredSite sponsoredSite : sponsoredSites) {
            TileView tileView = tileViewFactory.get();
            tileView.initialize(
                    sponsoredSite.getTitle(),
                    /* showOfflineBadge= */ false,
                    /* showPinnedShortcutBadge= */ false,
                    /* icon= */ null,
                    titleLines);
            SponsoredSiteTileViewBinder.bind(
                    tileView,
                    sponsoredSite,
                    () -> openInCurrentTab(tileView, sponsoredSite.getTargetUrl()),
                    () -> showMenu(tileView, profile));
            parent.addUiView(tileView, tileWidth);
        }
    }

    private static void openInCurrentTab(View view, GURL url) {
        Activity activity = ContextUtils.activityFromContext(view.getContext());
        if (!(activity instanceof ChromeActivity chromeActivity)) return;

        loadInTab(chromeActivity.getActivityTab(), url);
    }

    @VisibleForTesting
    static void loadInTab(@Nullable Tab tab, GURL url) {
        if (!UrlConstants.HTTP_SCHEME.equals(url.getScheme())
                && !UrlConstants.HTTPS_SCHEME.equals(url.getScheme())) {
            return;
        }

        if (tab == null) return;

        tab.loadUrl(new LoadUrlParams(url.getSpec(), PageTransition.AUTO_BOOKMARK));
    }

    private static void showMenu(View anchorView, Profile profile) {
        BraveContextMenuManager manager =
                new BraveContextMenuManager(
                        new BraveNtpWidgetMenu.NoOpNavigationDelegate(),
                        enabled -> {},
                        () -> {},
                        "NtpSponsoredSite");
        manager.showListContextMenu(
                anchorView, new SponsoredSiteMenuDelegate(anchorView, UserPrefs.get(profile)));
    }

    @VisibleForTesting
    static class SponsoredSiteMenuDelegate extends ContextMenuManager.EmptyDelegate
            implements BraveSponsoredSiteMenuDelegate {
        private final View mAnchorView;
        private final PrefService mPrefService;

        SponsoredSiteMenuDelegate(View anchorView, PrefService prefService) {
            mAnchorView = anchorView;
            mPrefService = prefService;
        }

        @Override
        public void disableNewTabPageAds() {
            mPrefService.setBoolean(BravePref.SPONSORED_ENABLED, false);
        }

        @Override
        public void learnAboutSponsoredSites() {
            Activity activity = ContextUtils.activityFromContext(mAnchorView.getContext());
            if (!(activity instanceof BraveActivity braveActivity)) return;

            braveActivity.openNewOrSelectExistingTab(SPONSORED_SITES_LEARN_MORE_URL);
        }
    }
}
