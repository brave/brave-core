/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.bookmarks;

import org.chromium.chrome.browser.preferences.Pref;
import org.chromium.components.prefs.PrefService;

/** Brave's extension for BookmarkUiPrefs. */
public class BraveBookmarkUiPrefs extends BookmarkUiPrefs {
    private final PrefService mPrefService;

    public BraveBookmarkUiPrefs(PrefService prefService) {
        super(prefService);

        mPrefService = prefService;
    }

    /** Returns how the bookmark rows should be displayed, compact unless the user chose. */
    @Override
    public @BookmarkRowDisplayPref int getBookmarkRowDisplayPref() {
        if (mPrefService.isDefaultValuePreference(Pref.BOOKMARKS_ROW_DISPLAY)) {
            return BookmarkRowDisplayPref.COMPACT;
        }
        return super.getBookmarkRowDisplayPref();
    }
}
