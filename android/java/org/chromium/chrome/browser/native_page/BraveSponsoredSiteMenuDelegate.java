/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.native_page;

import org.chromium.build.annotations.NullMarked;

@NullMarked
public interface BraveSponsoredSiteMenuDelegate extends ContextMenuManager.Delegate {
    int BRAVE_DISABLE_NEW_TAB_PAGE_ADS = BraveNtpDelegate.BRAVE_HIDE_WIDGET + 1;
    int BRAVE_LEARN_ABOUT_SPONSORED_SITES = BRAVE_DISABLE_NEW_TAB_PAGE_ADS + 1;

    void disableNewTabPageAds();

    void learnAboutSponsoredSites();
}
