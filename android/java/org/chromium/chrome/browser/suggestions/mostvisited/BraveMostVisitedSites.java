/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.suggestions.mostvisited;

import android.content.SharedPreferences;

import androidx.annotation.VisibleForTesting;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Callback;
import org.chromium.base.ContextUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ntp.NtpUtil;
import org.chromium.chrome.browser.ntp.SponsoredSite;
import org.chromium.chrome.browser.ntp.SponsoredSiteTileViewBinder;
import org.chromium.chrome.browser.ntp.SponsoredSitesTopSitesUtil;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.suggestions.SiteSuggestion;
import org.chromium.chrome.browser.suggestions.tile.Tile;
import org.chromium.chrome.browser.suggestions.tile.TileGroup;
import org.chromium.chrome.browser.suggestions.tile.TileSource;
import org.chromium.url.GURL;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * Brave wrapper around {@link MostVisitedSites} that filters the tile list from the bridge based on
 * the current display mode:
 *
 * <ul>
 *   <li><b>Shortcuts mode</b> — passes only {@link TileSource#CUSTOM_LINKS} tiles. Because the
 *       bridge runs in mixed mode (both custom links and top-sites enabled), custom link tiles are
 *       empty until the user adds a shortcut, so the NTP correctly shows only "+" buttons.
 *   <li><b>Frequently visited mode</b> — passes every tile except {@link TileSource#CUSTOM_LINKS}
 *       (see {@link #filterForMode}), so fallback content such as {@link TileSource#POPULAR} tiles
 *       still shows up for profiles with little or no browsing history.
 * </ul>
 *
 * <p>Filtering in Java rather than by changing {@code EnableTileTypes()} in C++ avoids the {@code
 * ShouldQueryTopSites()} fallback issue: when custom links are not yet initialised the C++ layer
 * always queries top-sites regardless of the tile-type options, so both modes would receive
 * identical top-sites data.
 *
 * <p>Mode is stored locally in Android SharedPreferences via {@link NtpUtil#getTopSitesDisplayMode}
 * / {@link NtpUtil#setTopSitesDisplayMode}, which every tile-related call site (including this
 * class) uses directly. The underlying Chrome profile pref {@code ntp.custom_links_visible} is not
 * mirrored: it is registered upstream without {@code SYNCABLE_PREF}, so it never receives an
 * incoming Desktop-sync change to react to, and Brave's own tile filtering never reads it (this
 * bridge always runs the native side in mixed mode, filtering by display mode purely in Java — see
 * the class doc above).
 */
@NullMarked
public class BraveMostVisitedSites implements MostVisitedSites {
    /** Loads the icons of sponsored sites; see {@link SponsoredSiteTileViewBinder#loadIcons}. */
    @VisibleForTesting
    interface SponsoredSiteIconLoader {
        void loadIcons(List<SponsoredSite> sponsoredSites, Callback<List<SponsoredSite>> callback);
    }

    private static final Map<TileGroup.TileSetupDelegate, BraveMostVisitedSites>
            sInstancesByTileSetupDelegate = new HashMap<>();

    private final MostVisitedSites mBridge;
    private final @Nullable NTPBackgroundImagesBridge mNtpBackgroundImagesBridge;
    private final SponsoredSiteIconLoader mSponsoredSiteIconLoader;
    private MostVisitedSites.@Nullable Observer mOuterObserver;
    private TileGroup.@Nullable TileSetupDelegate mTileSetupDelegate;
    private List<SiteSuggestion> mCachedSuggestions;
    private boolean mHasReceivedData;
    private int mSponsoredSitesRequestId;
    private List<SponsoredSite> mSponsoredSites = Collections.emptyList();
    private Set<GURL> mReplacedTopSites = Collections.emptySet();

    private final SharedPreferences.OnSharedPreferenceChangeListener mPrefListener;
    private final NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver
            mSponsoredSitesObserver =
                    new NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver() {
                        @Override
                        public void onUpdated() {}

                        @Override
                        public void onSponsoredSitesUpdated() {
                            refilterCachedSuggestions();
                        }
                    };

    public BraveMostVisitedSites(Profile profile) {
        this(
                new MostVisitedSitesBridge(profile),
                NTPBackgroundImagesBridge.getInstance(profile),
                (sponsoredSites, callback) ->
                        SponsoredSiteTileViewBinder.loadIcons(
                                ContextUtils.getApplicationContext(), sponsoredSites, callback));
    }

    // The chromium wrapper is not usable for us, it has no listener registration API.
    @SuppressWarnings("UseSharedPreferencesManagerFromChromeCheck")
    @VisibleForTesting
    BraveMostVisitedSites(
            MostVisitedSites bridge,
            @Nullable NTPBackgroundImagesBridge ntpBackgroundImagesBridge,
            SponsoredSiteIconLoader sponsoredSiteIconLoader) {
        mBridge = bridge;
        mNtpBackgroundImagesBridge = ntpBackgroundImagesBridge;
        mSponsoredSiteIconLoader = sponsoredSiteIconLoader;
        mCachedSuggestions = new ArrayList<>();
        if (mNtpBackgroundImagesBridge != null) {
            mNtpBackgroundImagesBridge.addObserver(mSponsoredSitesObserver);
        }

        mPrefListener =
                (prefs, key) -> {
                    if (BravePreferenceKeys.BRAVE_NTP_TOP_SITES_DISPLAY_MODE.equals(key)) {
                        refilterCachedSuggestions();
                    }
                };
        ContextUtils.getAppSharedPreferences()
                .registerOnSharedPreferenceChangeListener(mPrefListener);
    }

    /**
     * Returns the instance rendering tiles for {@code setupDelegate}, or null if none is
     * registered.
     */
    public static @Nullable BraveMostVisitedSites from(TileGroup.TileSetupDelegate setupDelegate) {
        return sInstancesByTileSetupDelegate.get(setupDelegate);
    }

    /** Returns the sponsored sites from the last completed request; empty until the first reply. */
    public List<SponsoredSite> getSponsoredSites() {
        return mSponsoredSites;
    }

    /** Returns the top sites replaced by {@link #getSponsoredSites}. */
    public Set<GURL> getReplacedTopSites() {
        return mReplacedTopSites;
    }

    @Override
    public void setObserver(MostVisitedSites.Observer observer, int numSites) {
        mOuterObserver = observer;
        unregisterTileSetupDelegate();
        if (observer instanceof TileGroup tileGroup) {
            TileGroup.TileSetupDelegate setupDelegate = tileGroup.getTileSetupDelegate();
            mTileSetupDelegate = setupDelegate;
            sInstancesByTileSetupDelegate.put(setupDelegate, this);
        }
        mBridge.setObserver(new FilteringObserver(), numSites);
    }

    // See explanation for the same suppression above.
    @SuppressWarnings("UseSharedPreferencesManagerFromChromeCheck")
    @Override
    public void destroy() {
        ContextUtils.getAppSharedPreferences()
                .unregisterOnSharedPreferenceChangeListener(mPrefListener);
        if (mNtpBackgroundImagesBridge != null) {
            mNtpBackgroundImagesBridge.removeObserver(mSponsoredSitesObserver);
        }
        ++mSponsoredSitesRequestId;
        unregisterTileSetupDelegate();
        mOuterObserver = null;
        mBridge.destroy();
    }

    private void unregisterTileSetupDelegate() {
        if (mTileSetupDelegate == null) return;

        sInstancesByTileSetupDelegate.remove(mTileSetupDelegate);
        mTileSetupDelegate = null;
    }

    @Override
    public void addBlocklistedUrl(GURL url) {
        mBridge.addBlocklistedUrl(url);
    }

    @Override
    public void removeBlocklistedUrl(GURL url) {
        mBridge.removeBlocklistedUrl(url);
    }

    @Override
    public void recordPageImpression(int tilesCount) {
        mBridge.recordPageImpression(tilesCount);
    }

    @Override
    public void recordTileImpression(Tile tile) {
        mBridge.recordTileImpression(tile);
    }

    @Override
    public void recordOpenedMostVisitedItem(Tile tile) {
        mBridge.recordOpenedMostVisitedItem(tile);
    }

    @Override
    public double getSuggestionScore(GURL url) {
        return mBridge.getSuggestionScore(url);
    }

    @Override
    public boolean addCustomLink(String name, @Nullable GURL url, @Nullable Integer pos) {
        return mBridge.addCustomLink(name, url, pos == null ? null : toStoredPosition(pos));
    }

    @Override
    public boolean assignCustomLink(GURL keyUrl, String name, @Nullable GURL url) {
        return mBridge.assignCustomLink(keyUrl, name, url);
    }

    @Override
    public boolean deleteCustomLink(GURL keyUrl) {
        return mBridge.deleteCustomLink(keyUrl);
    }

    @Override
    public boolean hasCustomLink(GURL keyUrl) {
        return mBridge.hasCustomLink(keyUrl);
    }

    @Override
    public boolean reorderCustomLink(GURL keyUrl, int newPos) {
        return mBridge.reorderCustomLink(keyUrl, toStoredPosition(newPos));
    }

    /**
     * Shortcuts mode keeps only manually-pinned {@link TileSource#CUSTOM_LINKS} tiles. Frequent
     * mode keeps everything else (not just {@link TileSource#TOP_SITES}): the bridge can also
     * surface {@link TileSource#POPULAR}/{@code POPULAR_BAKED_IN} tiles as fallback content for
     * profiles with little or no browsing history, plus other upstream sources (allowlisted,
     * enterprise-shortcut, homepage tiles). Excluding everything but TOP_SITES would leave
     * "frequently visited" empty for exactly the profiles that fallback content exists for.
     */
    @VisibleForTesting
    static List<SiteSuggestion> filterForMode(List<SiteSuggestion> all, int displayMode) {
        List<SiteSuggestion> result = new ArrayList<>(all.size());
        for (SiteSuggestion s : all) {
            boolean isCustomLink = s.source == TileSource.CUSTOM_LINKS;
            boolean keep =
                    (displayMode == NtpUtil.TOP_SITES_MODE_SHORTCUTS)
                            ? isCustomLink
                            : !isCustomLink;
            if (keep) {
                result.add(s);
            }
        }
        return result;
    }

    private void refilterCachedSuggestions() {
        // Skip if the bridge hasn't delivered its first batch of suggestions yet:
        // mCachedSuggestions
        // is only an empty placeholder at that point, and notifying with it would flash an empty
        // list right before the real data (already correctly filtered) arrives.
        if (mOuterObserver == null || !mHasReceivedData) return;
        publish(
                /* isUserTriggered= */ true,
                filterForMode(mCachedSuggestions, NtpUtil.getTopSitesDisplayMode()));
    }

    private void publish(boolean isUserTriggered, List<SiteSuggestion> suggestions) {
        if (mOuterObserver == null) return;
        if (mNtpBackgroundImagesBridge == null) {
            mOuterObserver.onSiteSuggestionsAvailable(isUserTriggered, suggestions);
            return;
        }

        int requestId = ++mSponsoredSitesRequestId;
        mNtpBackgroundImagesBridge.getSponsoredSites(
                sponsoredSites -> {
                    if (requestId != mSponsoredSitesRequestId) return;
                    onSponsoredSitesAvailable(
                            requestId, isUserTriggered, suggestions, sponsoredSites);
                });
    }

    private void onSponsoredSitesAvailable(
            int requestId,
            boolean isUserTriggered,
            List<SiteSuggestion> suggestions,
            List<SponsoredSite> sponsoredSites) {
        List<GURL> topSites = new ArrayList<>(suggestions.size());
        for (SiteSuggestion suggestion : suggestions) {
            topSites.add(suggestion.url);
        }
        List<SponsoredSite> matchingSponsoredSites =
                SponsoredSitesTopSitesUtil.sponsoredSitesMatchingTopSites(topSites, sponsoredSites);
        if (matchingSponsoredSites.isEmpty()) {
            onSponsoredSiteIconsAvailable(
                    isUserTriggered, suggestions, topSites, Collections.emptyList());
            return;
        }

        mSponsoredSiteIconLoader.loadIcons(
                matchingSponsoredSites,
                sponsoredSitesWithIcon -> {
                    if (requestId != mSponsoredSitesRequestId) return;
                    onSponsoredSiteIconsAvailable(
                            isUserTriggered, suggestions, topSites, sponsoredSitesWithIcon);
                });
    }

    private void onSponsoredSiteIconsAvailable(
            boolean isUserTriggered,
            List<SiteSuggestion> suggestions,
            List<GURL> topSites,
            List<SponsoredSite> sponsoredSitesWithIcon) {
        if (mOuterObserver == null) return;

        Set<GURL> keptTopSites =
                new HashSet<>(
                        SponsoredSitesTopSitesUtil.topSitesWithoutSponsoredSiteDuplicates(
                                topSites, sponsoredSitesWithIcon));

        List<SiteSuggestion> keptSuggestions = new ArrayList<>(suggestions.size());
        Set<GURL> replacedTopSites = new HashSet<>();
        for (SiteSuggestion suggestion : suggestions) {
            if (keptTopSites.contains(suggestion.url)) {
                keptSuggestions.add(suggestion);
            } else {
                replacedTopSites.add(suggestion.url);
            }
        }

        boolean haveSponsoredSitesChanged =
                !haveSameTargetUrls(mSponsoredSites, sponsoredSitesWithIcon);
        mSponsoredSites = Collections.unmodifiableList(sponsoredSitesWithIcon);
        mReplacedTopSites = Collections.unmodifiableSet(replacedTopSites);
        mOuterObserver.onSiteSuggestionsAvailable(
                isUserTriggered || haveSponsoredSitesChanged, keptSuggestions);
    }

    private static boolean haveSameTargetUrls(
            List<SponsoredSite> sponsoredSites, List<SponsoredSite> otherSponsoredSites) {
        if (sponsoredSites.size() != otherSponsoredSites.size()) return false;
        for (int i = 0; i < sponsoredSites.size(); i++) {
            if (!sponsoredSites
                    .get(i)
                    .getTargetUrl()
                    .equals(otherSponsoredSites.get(i).getTargetUrl())) {
                return false;
            }
        }
        return true;
    }

    /**
     * Converts a position among the displayed shortcuts, which omit top sites replaced by sponsored
     * sites, to the matching index among the stored custom links.
     */
    @VisibleForTesting
    int toStoredPosition(int displayedPosition) {
        if (mNtpBackgroundImagesBridge == null
                || NtpUtil.getTopSitesDisplayMode() != NtpUtil.TOP_SITES_MODE_SHORTCUTS) {
            return displayedPosition;
        }
        List<SiteSuggestion> storedSuggestions =
                filterForMode(mCachedSuggestions, NtpUtil.getTopSitesDisplayMode());
        int displayedIndex = 0;
        for (int i = 0; i < storedSuggestions.size(); i++) {
            if (mReplacedTopSites.contains(storedSuggestions.get(i).url)) continue;
            if (displayedIndex == displayedPosition) return i;
            ++displayedIndex;
        }
        return displayedPosition + storedSuggestions.size() - displayedIndex;
    }

    private class FilteringObserver implements MostVisitedSites.Observer {
        @Override
        public void onSiteSuggestionsAvailable(
                boolean isUserTriggered, List<SiteSuggestion> suggestions) {
            mHasReceivedData = true;
            mCachedSuggestions = new ArrayList<>(suggestions);
            publish(isUserTriggered, filterForMode(suggestions, NtpUtil.getTopSitesDisplayMode()));
        }

        @Override
        public void onIconMadeAvailable(GURL siteUrl) {
            if (mOuterObserver != null) {
                mOuterObserver.onIconMadeAvailable(siteUrl);
            }
        }
    }
}
