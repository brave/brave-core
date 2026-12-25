/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.omnibox;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.lenient;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;

import org.jni_zero.JniUniquePtr;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Captor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.locale.LocaleManager;
import org.chromium.chrome.browser.locale.LocaleManagerDelegate;
import org.chromium.chrome.browser.omnibox.SearchEngineService.NativeSearchEngineServiceAndroid;
import org.chromium.chrome.browser.omnibox.SearchEngineService.SearchEngineIconObserver;
import org.chromium.chrome.browser.omnibox.status.StatusProperties.StatusIconResource;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.search_engines.SearchEngineType;
import org.chromium.chrome.browser.search_engines.TemplateUrlServiceFactory;
import org.chromium.chrome.browser.search_engines.settings.SearchEngineIconUtils;
import org.chromium.chrome.browser.ui.favicon.FaviconHelper;
import org.chromium.components.image_fetcher.ImageFetcher;
import org.chromium.components.search_engines.SearchEngineAssets;
import org.chromium.components.search_engines.TemplateUrl;
import org.chromium.components.search_engines.TemplateUrlService;
import org.chromium.url.GURL;

/** Tests that Brave Search uses its bundled icon instead of a favicon lookup. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveSearchEngineServiceUnitTest {
    // Users and Sync can change the keyword of Brave Search, so the icon must not depend on it.
    private static final String CHANGED_BRAVE_SEARCH_KEYWORD = ":changed";

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Captor private ArgumentCaptor<StatusIconResource> mStatusIconCaptor;
    @Mock private FaviconHelper mFaviconHelper;
    @Mock private ImageFetcher mImageFetcher;
    @Mock private TemplateUrlService mTemplateUrlService;
    @Mock private TemplateUrl mTemplateUrl;
    @Mock private LocaleManagerDelegate mLocaleManagerDelegate;
    @Mock private Profile mProfile;
    @Mock private SearchEngineIconObserver mEngineIconObserver;
    @Mock private SearchEngineService.Natives mSearchEngineServiceNatives;
    @Mock private JniUniquePtr<NativeSearchEngineServiceAndroid> mNativeSearchEngineServiceAndroid;

    private SearchEngineService mSearchEngineService;

    @Before
    public void setUp() {
        lenient().doReturn(true).when(mProfile).isNativeInitialized();
        SearchEngineServiceJni.setInstanceForTesting(mSearchEngineServiceNatives);
        lenient()
                .doReturn(mNativeSearchEngineServiceAndroid)
                .when(mSearchEngineServiceNatives)
                .init(any(), any());
        TemplateUrlServiceFactory.setInstanceForTesting(mTemplateUrlService);
        lenient()
                .doReturn("https://www.search.com/search?q={searchTerms}")
                .when(mTemplateUrl)
                .getURL();
        lenient()
                .doReturn(new GURL("https://cdn.search.brave.com/serp/favicon.ico"))
                .when(mTemplateUrl)
                .getFaviconURL();
        lenient()
                .doReturn(mTemplateUrl)
                .when(mTemplateUrlService)
                .getDefaultSearchEngineTemplateUrl();
        lenient()
                .doReturn(SearchEngineType.SEARCH_ENGINE_OTHER)
                .when(mTemplateUrlService)
                .getSearchEngineTypeFromTemplateUrl(any());
        lenient()
                .doReturn(true)
                .when(mFaviconHelper)
                .getLocalFaviconImageForURL(any(), any(), anyInt(), anyBoolean(), any());
        lenient().doReturn(false).when(mLocaleManagerDelegate).needToCheckForSearchEnginePromo();
        LocaleManager.getInstance().setDelegateForTest(mLocaleManagerDelegate);

        lenient().doReturn("other").when(mTemplateUrl).getKeyword();
        mSearchEngineService =
                new SearchEngineService(
                        mProfile,
                        new SearchEngineAssets(
                                SearchEngineIconUtils.createFaviconFetcher(
                                        mProfile, mFaviconHelper),
                                /* useStarterPackVectorIcons= */ true),
                        mImageFetcher);
        mSearchEngineService.addIconObserver(mEngineIconObserver);
        // Construction looks up the icon of the initial engine; only later lookups are of interest.
        clearInvocations(mEngineIconObserver, mFaviconHelper);
    }

    @Test
    public void braveSearchUsesBundledIconWithoutFaviconLookup() {
        lenient().doReturn(CHANGED_BRAVE_SEARCH_KEYWORD).when(mTemplateUrl).getKeyword();
        lenient()
                .doReturn("https://search.brave.com/search?q={searchTerms}")
                .when(mTemplateUrl)
                .getURL();

        mSearchEngineService.onTemplateURLServiceChanged();

        verify(mEngineIconObserver).onSearchEngineIconChanged(mStatusIconCaptor.capture());
        assertEquals(new StatusIconResource(R.drawable.ic_brave, 0), mStatusIconCaptor.getValue());
        verify(mFaviconHelper, never())
                .getLocalFaviconImageForURL(any(), any(), anyInt(), anyBoolean(), any());
    }
}
