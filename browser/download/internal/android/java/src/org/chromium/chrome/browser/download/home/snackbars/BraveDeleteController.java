/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.snackbars;

import android.content.Context;

import org.chromium.base.Callback;
import org.chromium.base.ContextUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.download.BraveUndoSnackbar;
import org.chromium.chrome.browser.download.home.list.BraveDownloadListActions;
import org.chromium.chrome.browser.download.home.list.DateOrderedListCoordinator.DeleteController;
import org.chromium.chrome.browser.download.internal.R;
import org.chromium.chrome.browser.ui.messages.snackbar.Snackbar;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.components.offline_items_collection.OfflineItem;

import java.util.List;

/**
 * The Downloads page's delete controller. It passes deletes to the upstream snackbar and shows the
 * Cleared snackbar with Undo when downloads are cleared from the list.
 */
@NullMarked
public final class BraveDeleteController
        implements DeleteController, BraveDownloadListActions.ClearController {
    private final BraveUndoSnackbar mSnackbar;
    private final DeleteController mDelegate;

    /**
     * @param view The manager that shows the snackbars.
     * @param delegate The upstream controller that handles deletes.
     */
    public BraveDeleteController(SnackbarManager view, DeleteController delegate) {
        mSnackbar = new BraveUndoSnackbar(view);
        mDelegate = delegate;
    }

    @Override
    public void canDelete(List<OfflineItem> items, Callback<Boolean> callback) {
        mDelegate.canDelete(items, callback);
    }

    @Override
    public void canClear(List<OfflineItem> items, Callback<Boolean> callback) {
        assert !items.isEmpty();
        Context context = ContextUtils.getApplicationContext();
        mSnackbar.show(
                items,
                context.getString(R.string.download_cleared_single_message),
                context.getString(R.string.download_cleared_multiple_message),
                context.getString(R.string.undo),
                Snackbar.UMA_UNKNOWN,
                callback);
    }

    /** Dismisses the snackbars shown for clearing, with no action. */
    public void destroy() {
        mSnackbar.dismiss();
    }
}
