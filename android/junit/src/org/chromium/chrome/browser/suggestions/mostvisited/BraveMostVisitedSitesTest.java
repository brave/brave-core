/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.suggestions.mostvisited;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentCaptor.forClass;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;

import android.graphics.Bitmap;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.Callback;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ntp.NtpUtil;
import org.chromium.chrome.browser.ntp.SponsoredSite;
import org.chromium.chrome.browser.ntp_background_images.NTPBackgroundImagesBridge;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.suggestions.SiteSuggestion;
import org.chromium.chrome.browser.suggestions.tile.TileGroup;
import org.chromium.chrome.browser.suggestions.tile.TileSource;
import org.chromium.url.GURL;

import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Unit tests for {@link BraveMostVisitedSites}.
 *
 * <p>Tests the Java-level tile filtering that separates "Show shortcuts" (custom links only) from
 * "Show frequently visited" (everything except custom links) without relying on C++ {@code
 * EnableTileTypes()} changes.
 */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveMostVisitedSitesTest {

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private MostVisitedSites mMockBridge;
    @Mock private MostVisitedSites.Observer mMockOuterObserver;
    @Mock private NTPBackgroundImagesBridge mMockNtpBackgroundImagesBridge;
    @Mock private MostVisitedSites.Observer mMockSecondOuterObserver;
    @Mock private MostVisitedSites mMockSecondBridge;
    @Mock private TileGroup mMockTileGroup;
    @Mock private TileGroup.TileSetupDelegate mMockTileSetupDelegate;

    private final Set<SponsoredSite> mSponsoredSitesWithoutIcon = new HashSet<>();
    private final List<List<SponsoredSite>> mSponsoredSiteIconRequests = new ArrayList<>();
    private @Nullable List<Callback<List<SponsoredSite>>> mPendingSponsoredSiteIconCallbacks;
    private BraveMostVisitedSites mSubject;
    private MostVisitedSites.Observer mFilteringObserver;

    @Before
    public void setUp() {
        stubSponsoredSites(new ArrayList<>());
        mSubject =
                new BraveMostVisitedSites(
                        mMockBridge, mMockNtpBackgroundImagesBridge, this::loadSponsoredSiteIcons);
        mSubject.setObserver(mMockOuterObserver, 8);

        // Capture the FilteringObserver that BraveMostVisitedSites passed to the bridge.
        ArgumentCaptor<MostVisitedSites.Observer> captor =
                forClass(MostVisitedSites.Observer.class);
        verify(mMockBridge).setObserver(captor.capture(), eq(8));
        mFilteringObserver = captor.getValue();
    }

    @After
    public void tearDown() {
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_NTP_TOP_SITES_DISPLAY_MODE);
        mSubject.destroy();
    }

    @Test
    public void testFilterForMode_shortcuts_keepsOnlyCustomLinks() {
        List<SiteSuggestion> mixed = mixedSuggestions();
        List<SiteSuggestion> result =
                BraveMostVisitedSites.filterForMode(mixed, NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        assertTrue(
                "All filtered tiles must be CUSTOM_LINKS",
                allMatch(result, TileSource.CUSTOM_LINKS));
        assertEquals(1, result.size());
    }

    @Test
    public void testFilterForMode_frequent_keepsOnlyTopSites() {
        List<SiteSuggestion> mixed = mixedSuggestions();
        List<SiteSuggestion> result =
                BraveMostVisitedSites.filterForMode(mixed, NtpUtil.TOP_SITES_MODE_FREQUENT);
        assertTrue("All filtered tiles must be TOP_SITES", allMatch(result, TileSource.TOP_SITES));
        assertEquals(2, result.size());
    }

    @Test
    public void testFilterForMode_shortcuts_emptyWhenNoCustomLinks() {
        List<SiteSuggestion> topSitesOnly =
                List.of(makeSuggestion("Example", "https://example.com", TileSource.TOP_SITES));
        List<SiteSuggestion> result =
                BraveMostVisitedSites.filterForMode(topSitesOnly, NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        assertTrue("Shortcuts mode with no custom links must be empty", result.isEmpty());
    }

    @Test
    public void testFilterForMode_frequent_emptyWhenOnlyCustomLinks() {
        List<SiteSuggestion> customOnly =
                List.of(makeSuggestion("My Site", "https://mysite.com", TileSource.CUSTOM_LINKS));
        List<SiteSuggestion> result =
                BraveMostVisitedSites.filterForMode(customOnly, NtpUtil.TOP_SITES_MODE_FREQUENT);
        assertTrue("Frequent mode with only custom links must be empty", result.isEmpty());
    }

    @Test
    public void testFilterForMode_shortcutsExcludesNonCustomSources() {
        List<SiteSuggestion> mixedSources = new ArrayList<>();
        mixedSources.add(makeSuggestion("Popular", "https://popular.com", TileSource.POPULAR));
        mixedSources.add(makeSuggestion("Top", "https://top.com", TileSource.TOP_SITES));
        mixedSources.add(makeSuggestion("Custom", "https://custom.com", TileSource.CUSTOM_LINKS));

        List<SiteSuggestion> shortcuts =
                BraveMostVisitedSites.filterForMode(mixedSources, NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        assertEquals(1, shortcuts.size());
        assertEquals(TileSource.CUSTOM_LINKS, shortcuts.get(0).source);
    }

    @Test
    public void testFilterForMode_frequentIncludesNonCustomSources() {
        // Frequent mode isn't just TOP_SITES: fallback sources like POPULAR must still show up
        // for profiles with little or no browsing history.
        List<SiteSuggestion> mixedSources = new ArrayList<>();
        mixedSources.add(makeSuggestion("Popular", "https://popular.com", TileSource.POPULAR));
        mixedSources.add(makeSuggestion("Top", "https://top.com", TileSource.TOP_SITES));
        mixedSources.add(makeSuggestion("Custom", "https://custom.com", TileSource.CUSTOM_LINKS));

        List<SiteSuggestion> frequent =
                BraveMostVisitedSites.filterForMode(mixedSources, NtpUtil.TOP_SITES_MODE_FREQUENT);
        assertEquals(2, frequent.size());
        assertFalse(
                "Frequent mode must still exclude custom links",
                allMatch(frequent, TileSource.CUSTOM_LINKS));
    }

    @Test
    public void testBridgeCallbackFiltersForCurrentMode_defaultFrequentMode() {
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(false), captor.capture());
        List<SiteSuggestion> delivered = captor.getValue();
        assertTrue(allMatch(delivered, TileSource.TOP_SITES));
        assertEquals(2, delivered.size());
    }

    @Test
    public void testBridgeCallbackFiltersForCurrentMode_frequentMode() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_FREQUENT);
        mFilteringObserver.onSiteSuggestionsAvailable(true, mixedSuggestions());

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(true), captor.capture());
        List<SiteSuggestion> delivered = captor.getValue();
        assertTrue(allMatch(delivered, TileSource.TOP_SITES));
        assertEquals(2, delivered.size());
    }

    @Test
    public void testModeChangeRefiltersCachedTiles() {
        // Start in frequent mode (default), receive tiles.
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        // Now switch to shortcuts mode — outer observer should be called again without any new
        // bridge callback, using the cached raw tile list.
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        // Called once initially (frequent) and once on mode change (shortcuts).
        verify(mMockOuterObserver, times(2))
                .onSiteSuggestionsAvailable(anyBoolean(), captor.capture());
        List<SiteSuggestion> secondCall = captor.getAllValues().get(1);
        assertTrue(
                "After mode change, only CUSTOM_LINKS tiles",
                allMatch(secondCall, TileSource.CUSTOM_LINKS));
        assertEquals(1, secondCall.size());
    }

    @Test
    public void testModeChangeWithNoCachedTiles_doesNotNotify() {
        // No bridge callback yet, so there's nothing to re-filter. Notifying here would flash an
        // empty list right before the bridge's first real callback (which already applies the
        // current mode) arrives.
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);

        verify(mMockOuterObserver, never()).onSiteSuggestionsAvailable(anyBoolean(), any());
    }

    @Test
    public void testIconCallbackPassedThrough() {
        GURL url = new GURL("https://example.com");
        mFilteringObserver.onIconMadeAvailable(url);
        verify(mMockOuterObserver).onIconMadeAvailable(url);
    }

    @Test
    public void testSwitchingModesTwice_correctFinalState() {
        // Receive tiles then flip mode twice: frequent (default) → frequent (explicit,
        // exercising the write path) → shortcuts.
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_FREQUENT);
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver, times(3))
                .onSiteSuggestionsAvailable(anyBoolean(), captor.capture());

        List<SiteSuggestion> thirdCall = captor.getAllValues().get(2);
        assertTrue(
                "Final mode is SHORTCUTS, expect CUSTOM_LINKS only",
                allMatch(thirdCall, TileSource.CUSTOM_LINKS));
    }

    @Test
    public void publishesTopSitesWithoutSponsoredSiteDuplicates() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(true), captor.capture());
        assertEquals(1, captor.getValue().size());
        assertEquals(new GURL("https://video.example.com"), captor.getValue().get(0).url);
        assertEquals(Set.of(new GURL("https://news.example.com")), mSubject.getReplacedTopSites());
    }

    @Test
    public void keepsSponsoredSitesSeparateForEachInstance() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));
        BraveMostVisitedSites otherSubject =
                new BraveMostVisitedSites(
                        mMockSecondBridge,
                        mMockNtpBackgroundImagesBridge,
                        this::loadSponsoredSiteIcons);
        otherSubject.setObserver(mMockSecondOuterObserver, 8);
        ArgumentCaptor<MostVisitedSites.Observer> captor =
                forClass(MostVisitedSites.Observer.class);
        verify(mMockSecondBridge).setObserver(captor.capture(), eq(8));

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());
        captor.getValue().onSiteSuggestionsAvailable(false, threeCustomLinks());

        assertEquals(1, mSubject.getSponsoredSites().size());
        assertEquals(Set.of(new GURL("https://news.example.com")), mSubject.getReplacedTopSites());
        assertTrue(otherSubject.getSponsoredSites().isEmpty());
        assertTrue(otherSubject.getReplacedTopSites().isEmpty());
        otherSubject.destroy();
    }

    @Test
    public void registersForTileSetupDelegateUntilDestroyed() {
        doReturn(mMockTileSetupDelegate).when(mMockTileGroup).getTileSetupDelegate();
        BraveMostVisitedSites subject =
                new BraveMostVisitedSites(
                        mMockSecondBridge,
                        mMockNtpBackgroundImagesBridge,
                        this::loadSponsoredSiteIcons);

        subject.setObserver(mMockTileGroup, 8);
        assertSame(subject, BraveMostVisitedSites.from(mMockTileSetupDelegate));

        subject.destroy();
        assertNull(BraveMostVisitedSites.from(mMockTileSetupDelegate));
    }

    @Test
    public void doesNotPublishStaleSponsoredSitesReply() {
        List<Callback<List<SponsoredSite>>> callbacks = captureSponsoredSitesCallbacks();
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        callbacks.get(0).onResult(List.of(makeSponsoredSite("https://news.example.com")));
        callbacks.get(1).onResult(new ArrayList<>());

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver, times(1))
                .onSiteSuggestionsAvailable(anyBoolean(), captor.capture());
        assertEquals(2, captor.getValue().size());
    }

    @Test
    public void refiltersCachedSuggestionsWhenSponsoredSitesUpdate() {
        ArgumentCaptor<NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver> observerCaptor =
                forClass(NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver.class);
        verify(mMockNtpBackgroundImagesBridge).addObserver(observerCaptor.capture());
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        observerCaptor.getValue().onSponsoredSitesUpdated();

        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(false), any());
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(true), any());
    }

    @Test
    public void doesNotPublishSponsoredSitesReplyAfterDestroy() {
        ArgumentCaptor<NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver> observerCaptor =
                forClass(NTPBackgroundImagesBridge.NTPBackgroundImageServiceObserver.class);
        verify(mMockNtpBackgroundImagesBridge).addObserver(observerCaptor.capture());
        List<Callback<List<SponsoredSite>>> callbacks = captureSponsoredSitesCallbacks();
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        mSubject.destroy();
        callbacks.get(0).onResult(new ArrayList<>());

        verify(mMockOuterObserver, never()).onSiteSuggestionsAvailable(anyBoolean(), any());
        verify(mMockNtpBackgroundImagesBridge).removeObserver(observerCaptor.getValue());
    }

    @Test
    public void skipsReplacedShortcutWhenReorderingCustomLink() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        stubSponsoredSites(List.of(makeSponsoredSite("https://b.example.com")));
        mFilteringObserver.onSiteSuggestionsAvailable(false, threeCustomLinks());

        mSubject.reorderCustomLink(new GURL("https://a.example.com"), 1);

        verify(mMockBridge).reorderCustomLink(new GURL("https://a.example.com"), 2);
    }

    @Test
    public void skipsReplacedShortcutWhenAddingCustomLinkAtPosition() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        stubSponsoredSites(List.of(makeSponsoredSite("https://b.example.com")));
        mFilteringObserver.onSiteSuggestionsAvailable(false, threeCustomLinks());

        mSubject.addCustomLink("D", new GURL("https://d.example.com"), 1);

        verify(mMockBridge).addCustomLink("D", new GURL("https://d.example.com"), 2);
    }

    @Test
    public void doesNotTranslatePositionInFrequentMode() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_FREQUENT);
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        mSubject.reorderCustomLink(new GURL("https://shortcut.example.com"), 0);

        verify(mMockBridge).reorderCustomLink(new GURL("https://shortcut.example.com"), 0);
    }

    @Test
    public void keepsPositionWhenReplacedShortcutComesAfterIt() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        stubSponsoredSites(List.of(makeSponsoredSite("https://c.example.com")));
        mFilteringObserver.onSiteSuggestionsAvailable(false, threeCustomLinks());

        assertEquals(1, mSubject.toStoredPosition(1));
    }

    @Test
    public void mapsPositionPastEndToEndOfStoredShortcuts() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        stubSponsoredSites(List.of(makeSponsoredSite("https://b.example.com")));
        mFilteringObserver.onSiteSuggestionsAvailable(false, threeCustomLinks());

        assertEquals(3, mSubject.toStoredPosition(2));
    }

    @Test
    public void passesNullPositionThroughWhenAddingCustomLink() {
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        mFilteringObserver.onSiteSuggestionsAvailable(false, threeCustomLinks());

        mSubject.addCustomLink("D", new GURL("https://d.example.com"), null);

        verify(mMockBridge).addCustomLink("D", new GURL("https://d.example.com"), null);
    }

    @Test
    public void publishesSuggestionsDirectlyWhenNtpBackgroundImagesBridgeIsUnavailable() {
        BraveMostVisitedSites subject =
                new BraveMostVisitedSites(
                        mMockBridge,
                        /* ntpBackgroundImagesBridge= */ null,
                        this::loadSponsoredSiteIcons);
        subject.setObserver(mMockSecondOuterObserver, 8);
        ArgumentCaptor<MostVisitedSites.Observer> captor =
                forClass(MostVisitedSites.Observer.class);
        verify(mMockBridge, times(2)).setObserver(captor.capture(), eq(8));

        captor.getAllValues().get(1).onSiteSuggestionsAvailable(false, mixedSuggestions());

        verify(mMockSecondOuterObserver).onSiteSuggestionsAvailable(eq(false), any());
        subject.destroy();
    }

    @Test
    public void publishesUserTriggeredWhenSponsoredSitesChange() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(true), any());
    }

    @Test
    public void doesNotForceUserTriggeredWhenSponsoredSitesAreUnchanged() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(true), any());
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(false), any());
    }

    @Test
    public void publishesSuggestionsOnlyAfterSponsoredSitesReply() {
        List<Callback<List<SponsoredSite>>> callbacks = captureSponsoredSitesCallbacks();
        NtpUtil.setTopSitesDisplayMode(NtpUtil.TOP_SITES_MODE_SHORTCUTS);
        mFilteringObserver.onSiteSuggestionsAvailable(false, threeCustomLinks());
        verify(mMockOuterObserver, never()).onSiteSuggestionsAvailable(anyBoolean(), any());

        callbacks.get(0).onResult(new ArrayList<>());

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver, times(1))
                .onSiteSuggestionsAvailable(eq(false), captor.capture());
        assertEquals(3, captor.getValue().size());
    }

    @Test
    public void keepsTopSiteWhenSponsoredSiteIconCannotBeLoaded() {
        SponsoredSite sponsoredSite = makeSponsoredSite("https://news.example.com");
        mSponsoredSitesWithoutIcon.add(sponsoredSite);
        stubSponsoredSites(List.of(sponsoredSite));

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(false), captor.capture());
        assertEquals(2, captor.getValue().size());
        assertTrue(mSubject.getSponsoredSites().isEmpty());
        assertTrue(mSubject.getReplacedTopSites().isEmpty());
    }

    @Test
    public void doesNotLoadIconsWhenNoSponsoredSiteMatchesTopSites() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://other.example.com")));

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        assertTrue(mSponsoredSiteIconRequests.isEmpty());
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(false), any());
    }

    @Test
    public void loadsIconsOnlyForSponsoredSitesMatchingTopSites() {
        SponsoredSite sponsoredSite = makeSponsoredSite("https://news.example.com");
        stubSponsoredSites(List.of(makeSponsoredSite("https://other.example.com"), sponsoredSite));

        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        assertEquals(List.of(List.of(sponsoredSite)), mSponsoredSiteIconRequests);
    }

    @Test
    public void publishesSuggestionsOnlyAfterSponsoredSiteIconsLoad() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));
        mPendingSponsoredSiteIconCallbacks = new ArrayList<>();
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());
        verify(mMockOuterObserver, never()).onSiteSuggestionsAvailable(anyBoolean(), any());

        resolveSponsoredSiteIcons(0);

        ArgumentCaptor<List<SiteSuggestion>> captor = captorForSuggestions();
        verify(mMockOuterObserver).onSiteSuggestionsAvailable(eq(true), captor.capture());
        assertEquals(1, captor.getValue().size());
        assertEquals(1, mSubject.getSponsoredSites().size());
    }

    @Test
    public void doesNotPublishStaleSponsoredSiteIconsReply() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));
        mPendingSponsoredSiteIconCallbacks = new ArrayList<>();
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        resolveSponsoredSiteIcons(0);
        verify(mMockOuterObserver, never()).onSiteSuggestionsAvailable(anyBoolean(), any());
        resolveSponsoredSiteIcons(1);

        verify(mMockOuterObserver, times(1)).onSiteSuggestionsAvailable(anyBoolean(), any());
    }

    @Test
    public void doesNotPublishSponsoredSiteIconsReplyAfterDestroy() {
        stubSponsoredSites(List.of(makeSponsoredSite("https://news.example.com")));
        mPendingSponsoredSiteIconCallbacks = new ArrayList<>();
        mFilteringObserver.onSiteSuggestionsAvailable(false, mixedSuggestions());

        mSubject.destroy();
        resolveSponsoredSiteIcons(0);

        verify(mMockOuterObserver, never()).onSiteSuggestionsAvailable(anyBoolean(), any());
    }

    private void loadSponsoredSiteIcons(
            List<SponsoredSite> sponsoredSites, Callback<List<SponsoredSite>> callback) {
        mSponsoredSiteIconRequests.add(sponsoredSites);
        if (mPendingSponsoredSiteIconCallbacks != null) {
            mPendingSponsoredSiteIconCallbacks.add(callback);
            return;
        }
        callback.onResult(withIcons(sponsoredSites));
    }

    private void resolveSponsoredSiteIcons(int index) {
        assertNotNull(mPendingSponsoredSiteIconCallbacks);
        mPendingSponsoredSiteIconCallbacks
                .get(index)
                .onResult(withIcons(mSponsoredSiteIconRequests.get(index)));
    }

    private List<SponsoredSite> withIcons(List<SponsoredSite> sponsoredSites) {
        List<SponsoredSite> sponsoredSitesWithIcon = new ArrayList<>();
        for (SponsoredSite sponsoredSite : sponsoredSites) {
            if (mSponsoredSitesWithoutIcon.contains(sponsoredSite)) continue;
            sponsoredSitesWithIcon.add(
                    sponsoredSite.withIcon(
                            Bitmap.createBitmap(
                                    /* width= */ 1, /* height= */ 1, Bitmap.Config.ARGB_8888)));
        }
        return sponsoredSitesWithIcon;
    }

    private void stubSponsoredSites(List<SponsoredSite> sponsoredSites) {
        doAnswer(
                        invocation -> {
                            Callback<List<SponsoredSite>> callback = invocation.getArgument(0);
                            callback.onResult(sponsoredSites);
                            return null;
                        })
                .when(mMockNtpBackgroundImagesBridge)
                .getSponsoredSites(any());
    }

    private List<Callback<List<SponsoredSite>>> captureSponsoredSitesCallbacks() {
        List<Callback<List<SponsoredSite>>> callbacks = new ArrayList<>();
        doAnswer(
                        invocation -> {
                            callbacks.add(invocation.getArgument(0));
                            return null;
                        })
                .when(mMockNtpBackgroundImagesBridge)
                .getSponsoredSites(any());
        return callbacks;
    }

    private static SponsoredSite makeSponsoredSite(String targetUrl) {
        return new SponsoredSite(
                "Foo", "Sponsored", new GURL(targetUrl), "/foo.webp", /* hasGenuineVisit= */ true);
    }

    private static List<SiteSuggestion> threeCustomLinks() {
        List<SiteSuggestion> list = new ArrayList<>();
        list.add(makeSuggestion("A", "https://a.example.com", TileSource.CUSTOM_LINKS));
        list.add(makeSuggestion("B", "https://b.example.com", TileSource.CUSTOM_LINKS));
        list.add(makeSuggestion("C", "https://c.example.com", TileSource.CUSTOM_LINKS));
        return list;
    }

    private static List<SiteSuggestion> mixedSuggestions() {
        List<SiteSuggestion> list = new ArrayList<>();
        list.add(
                makeSuggestion(
                        "My shortcut", "https://shortcut.example.com", TileSource.CUSTOM_LINKS));
        list.add(makeSuggestion("News", "https://news.example.com", TileSource.TOP_SITES));
        list.add(makeSuggestion("Video", "https://video.example.com", TileSource.TOP_SITES));
        return list;
    }

    private static SiteSuggestion makeSuggestion(String title, String url, int source) {
        return new SiteSuggestion(
                title, new GURL(url), /* titleSource= */ 0, source, /* sectionType= */ 0);
    }

    private static boolean allMatch(List<SiteSuggestion> list, int source) {
        for (SiteSuggestion s : list) {
            if (s.source != source) return false;
        }
        return true;
    }

    @SuppressWarnings("unchecked")
    private static ArgumentCaptor<List<SiteSuggestion>> captorForSuggestions() {
        return (ArgumentCaptor<List<SiteSuggestion>>) (ArgumentCaptor<?>) forClass(List.class);
    }
}
