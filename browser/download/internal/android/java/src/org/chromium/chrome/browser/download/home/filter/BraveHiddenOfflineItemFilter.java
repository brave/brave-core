/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.filter;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.download.BraveDownloadHiddenStore;
import org.chromium.components.offline_items_collection.OfflineItem;

/** Drops the downloads that the user cleared from the Downloads list. */
@NullMarked
public class BraveHiddenOfflineItemFilter extends OfflineItemFilter
        implements BraveDownloadHiddenStore.Observer {
    /** Creates an instance of this filter and wraps {@code source}. */
    public BraveHiddenOfflineItemFilter(OfflineItemFilterSource source) {
        super(source);
        onFilterChanged();
        BraveDownloadHiddenStore.addObserver(this);
    }

    /** Stops listening for changes. */
    public void destroy() {
        BraveDownloadHiddenStore.removeObserver(this);
    }

    // BraveDownloadHiddenStore.Observer implementation.
    @Override
    public void onHiddenDownloadsChanged() {
        onFilterChanged();
    }

    // OfflineItemFilter implementation.
    @Override
    protected boolean isFilteredOut(OfflineItem item) {
        return BraveDownloadHiddenStore.isHidden(item);
    }
}
