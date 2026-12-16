/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.crypto_wallet.util;

import org.chromium.base.Log;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.components.embedder_support.util.UrlUtilities;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.url.Origin;

/** Builds the {@link LoadUrlParams} for opening a wallet block explorer link. */
@NullMarked
public final class BlockExplorerUrlParams {
    private static final String TAG = "BlockExplorerUrl";

    private BlockExplorerUrlParams() {}

    /**
     * Returns params that open {@code url} as a cross-site link rather than as if it was typed into
     * the omnibox. The wallet panel is native, so without an initiator the navigation would send
     * SameSite=Strict cookies and {@code Sec-Fetch-Site: none}, letting the explorer recognize the
     * user via cookies set during normal browsing. An opaque initiator origin makes the load
     * cross-site (Strict cookies withheld, Lax sent). The navigation stays browser-initiated, so it
     * keeps showing in the omnibox and doesn't launch apps.
     *
     * <p>Returns null, so nothing should be opened, unless {@code url} is HTTP(S), mirroring the
     * {@code SchemeIsHTTPOrHTTPS} guard the WebUI handlers use.
     */
    public static @Nullable LoadUrlParams create(String url) {
        if (!UrlUtilities.isHttpOrHttps(url)) {
            Log.w(TAG, "Not opening non-HTTP(S) block explorer URL");
            return null;
        }
        LoadUrlParams params = new LoadUrlParams(url);
        params.setInitiatorOrigin(Origin.createOpaqueOrigin());
        return params;
    }
}
