/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tabmodel;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.brave_shields.BraveFirstPartyStorageCleanerUtils;
import org.chromium.chrome.browser.profiles.Profile;

/** Brave-specific tab restore helpers. */
@NullMarked
public class BraveTabPersistentStoreUtils {
    private BraveTabPersistentStoreUtils() {}

    /**
     * Returns whether the tab being restored for {@code url} should be skipped because its
     * domain is already scheduled for Forgetful Browsing (ephemeral storage) cleanup, matching
     * desktop's startup tab-restore behavior.
     */
    public static boolean shouldSkipRestoringTab(TabModel model, String url) {
        Profile profile = model.getProfile();
        if (profile == null) {
            return false;
        }
        return BraveFirstPartyStorageCleanerUtils.isScheduledForCleanup(profile, url);
    }
}
