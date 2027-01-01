/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.brave_news;

import org.chromium.base.Log;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.components.embedder_support.util.UrlUtilities;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.url.Origin;

/** Builds the {@link LoadUrlParams} for opening a link from the Brave News feed. */
@NullMarked
final class BraveNewsLinkParams {
    private static final String TAG = "BraveNewsLink";

    private BraveNewsLinkParams() {}

    /**
     * Returns params that open {@code url}, which comes from the feed, as a cross-site link rather
     * than as if it was typed into the omnibox. Without an initiator the navigation would send
     * SameSite=Strict cookies and {@code Sec-Fetch-Site: none}, letting feed content bypass the
     * destination's CSRF protections. The navigation stays browser-initiated, so it keeps showing
     * in the omnibox and doesn't launch apps.
     *
     * <p>Returns null, so nothing should be opened, unless {@code url} is HTTP(S). Feed content
     * must not be able to run script in the current page ({@code javascript:}) or open internal
     * ({@code chrome:}, {@code file:}) or app ({@code intent:}) URLs.
     */
    static @Nullable LoadUrlParams create(String url) {
        if (!UrlUtilities.isHttpOrHttps(url)) {
            Log.w(TAG, "Not opening non-HTTP(S) feed URL");
            return null;
        }
        LoadUrlParams params = new LoadUrlParams(url);
        params.setInitiatorOrigin(Origin.createOpaqueOrigin());
        return params;
    }
}
