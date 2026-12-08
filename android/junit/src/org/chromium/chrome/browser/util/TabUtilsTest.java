/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.util;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.ArgumentMatchers.isNull;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.chrome.browser.tabmodel.TabCreator;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.tasks.tab_management.BraveTabUiFeatureUtilities;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.url.Origin;

/**
 * Tests that {@link TabUtils} opens URLs from web content (e.g. Brave News feed items) as
 * cross-site links, so they don't get SameSite=Strict cookies or {@code Sec-Fetch-Site: none}, and
 * only if they are HTTP(S).
 */
@RunWith(BaseRobolectricTestRunner.class)
public class TabUtilsTest {
    private static final String URL = "https://b.com/";
    private static final String[] NON_HTTP_URLS = {
        "javascript:alert(1)",
        "JavaScript:alert(1)",
        "chrome://settings/",
        "brave://settings/",
        "file:///sdcard/",
        "intent://b.com/#Intent;scheme=https;end",
        "data:text/html,hi",
        "b.com",
    };

    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Tab mTab;
    @Mock private TabCreator mTabCreator;
    @Mock private TabModelSelector mTabModelSelector;
    @Mock private Origin mOpaqueOrigin;

    @Before
    public void setUp() {
        Origin.setOpaqueOriginFactoryForTesting(() -> mOpaqueOrigin);
    }

    @After
    public void tearDown() {
        Origin.setOpaqueOriginFactoryForTesting(null);
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED);
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_TAB_GROUPS_ENABLED);
    }

    // Browser-initiated, so the load shows in the omnibox and doesn't launch apps, but with an
    // opaque initiator, so it's a cross-site navigation.
    private void assertUntrustedLoadOfUrl(LoadUrlParams params) {
        assertEquals(URL, params.getUrl());
        assertFalse(params.getIsRendererInitiated());
        assertSame(mOpaqueOrigin, params.getInitiatorOrigin());
    }

    private void assertOpensUntrustedUrlInNewTabInBackground(@TabLaunchType int launchType) {
        TabUtils.openUntrustedUrlInNewTabInBackground(
                mTabModelSelector, /* parent= */ mTab, /* isIncognito= */ false, URL);

        ArgumentCaptor<LoadUrlParams> params = ArgumentCaptor.forClass(LoadUrlParams.class);
        verify(mTabModelSelector)
                .openNewTab(params.capture(), eq(launchType), eq(mTab), /* incognito= */ eq(false));
        assertUntrustedLoadOfUrl(params.getValue());
    }

    @Test
    public void openUntrustedUrlInSameTab_usesOpaqueInitiator() {
        TabUtils.openUntrustedUrlInSameTab(mTab, URL);

        ArgumentCaptor<LoadUrlParams> params = ArgumentCaptor.forClass(LoadUrlParams.class);
        verify(mTab).loadUrl(params.capture());
        assertUntrustedLoadOfUrl(params.getValue());
    }

    @Test
    public void openUntrustedUrlInNewTab_usesOpaqueInitiator() {
        TabUtils.openUntrustedUrlInNewTab(mTabCreator, URL);

        ArgumentCaptor<LoadUrlParams> params = ArgumentCaptor.forClass(LoadUrlParams.class);
        verify(mTabCreator)
                .createNewTab(params.capture(), eq(TabLaunchType.FROM_CHROME_UI), isNull());
        assertUntrustedLoadOfUrl(params.getValue());
    }

    @Test
    public void openUntrustedUrlInNewTabInBackground_withTabGroups_usesOpaqueInitiator() {
        BraveTabUiFeatureUtilities.setTabGroupsEnabled(true);
        BraveTabUiFeatureUtilities.setOpenLinksInCurrentTabGroupEnabled(true);

        assertOpensUntrustedUrlInNewTabInBackground(
                TabLaunchType.FROM_LONGPRESS_BACKGROUND_IN_GROUP);
    }

    @Test
    public void openUntrustedUrlInNewTabInBackground_withoutTabGroups_usesOpaqueInitiator() {
        BraveTabUiFeatureUtilities.setTabGroupsEnabled(false);

        assertOpensUntrustedUrlInNewTabInBackground(TabLaunchType.FROM_LONGPRESS_BACKGROUND);
    }

    @Test
    public void openUntrustedUrl_ignoresNonHttpUrls() {
        for (String url : NON_HTTP_URLS) {
            TabUtils.openUntrustedUrlInSameTab(mTab, url);
            TabUtils.openUntrustedUrlInNewTab(mTabCreator, url);
            TabUtils.openUntrustedUrlInNewTabInBackground(
                    mTabModelSelector, /* parent= */ mTab, /* isIncognito= */ false, url);
        }

        verify(mTab, never()).loadUrl(any());
        verify(mTabCreator, never()).createNewTab(any(), anyInt(), any());
        verify(mTabModelSelector, never()).openNewTab(any(), anyInt(), any(), anyBoolean());
    }

    // Control: the check above doesn't reject plain HTTP.
    @Test
    public void openUntrustedUrlInSameTab_allowsHttp() {
        TabUtils.openUntrustedUrlInSameTab(mTab, "http://b.com/");

        ArgumentCaptor<LoadUrlParams> params = ArgumentCaptor.forClass(LoadUrlParams.class);
        verify(mTab).loadUrl(params.capture());
        assertEquals("http://b.com/", params.getValue().getUrl());
    }
}
