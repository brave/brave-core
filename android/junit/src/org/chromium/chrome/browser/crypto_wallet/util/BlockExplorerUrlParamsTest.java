/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.crypto_wallet.util;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.url.Origin;

/**
 * Tests that {@link BlockExplorerUrlParams} opens block explorer URLs as cross-site links, so they
 * don't get SameSite=Strict cookies or {@code Sec-Fetch-Site: none}, and only if they are HTTP(S).
 */
@RunWith(BaseRobolectricTestRunner.class)
public class BlockExplorerUrlParamsTest {
    private static final String[] NON_HTTP_URLS = {
        "javascript:alert(1)",
        "JavaScript:alert(1)",
        "chrome://settings/",
        "brave://settings/",
        "file:///sdcard/",
        "intent://b.com/#Intent;scheme=https;end",
        "data:text/html,hi",
        "etherscan.io",
    };

    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Origin mOpaqueOrigin;

    @Before
    public void setUp() {
        Origin.setOpaqueOriginFactoryForTesting(() -> mOpaqueOrigin);
    }

    @After
    public void tearDown() {
        Origin.setOpaqueOriginFactoryForTesting(null);
    }

    // Browser-initiated, so the load shows in the omnibox and doesn't launch apps, but with an
    // opaque initiator, so it's a cross-site navigation.
    private void assertCrossSiteLoadOfUrl(String url) {
        LoadUrlParams params = BlockExplorerUrlParams.create(url);

        assertNotNull(params);
        assertEquals(url, params.getUrl());
        assertFalse(params.getIsRendererInitiated());
        assertSame(mOpaqueOrigin, params.getInitiatorOrigin());
    }

    @Test
    public void create_https_usesOpaqueInitiator() {
        assertCrossSiteLoadOfUrl("https://etherscan.io/address/0x0");
    }

    @Test
    public void create_http_usesOpaqueInitiator() {
        assertCrossSiteLoadOfUrl("http://etherscan.io/address/0x0");
    }

    @Test
    public void create_nonHttpUrl_returnsNull() {
        for (String url : NON_HTTP_URLS) {
            assertNull(url, BlockExplorerUrlParams.create(url));
        }
    }
}
