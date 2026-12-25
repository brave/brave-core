/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ui.messages.snackbar.Snackbar;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager.SnackbarController;
import org.chromium.components.offline_items_collection.OfflineItem;

import java.util.List;
import java.util.Locale;

/** The snackbar with Undo that follows clearing or deleting downloads. */
@NullMarked
public final class BraveUndoSnackbar {
    private final SnackbarManager mManager;
    private final SnackbarController mController =
            new SnackbarController() {
                @Override
                public void onAction(@Nullable Object actionData) {
                    notifyDone(actionData, false);
                }

                @Override
                public void onDismissNoAction(@Nullable Object actionData) {
                    notifyDone(actionData, true);
                }
            };

    public BraveUndoSnackbar(SnackbarManager manager) {
        mManager = manager;
    }

    /**
     * Shows the snackbar. The title is the download's name, or the number of downloads, and fills
     * the {@code %1$s} of the template.
     *
     * @param done Called with {@code false} if the user tapped Undo, and with {@code true} once the
     *     snackbar went away without an action.
     */
    public void show(
            List<OfflineItem> items,
            String singleTemplate,
            String multipleTemplate,
            String undoText,
            int umaId,
            Callback<Boolean> done) {
        String title =
                items.size() == 1
                        ? items.get(0).title
                        : String.format(Locale.getDefault(), "%d", items.size());
        Snackbar snackbar = Snackbar.make(title, mController, Snackbar.TYPE_ACTION, umaId);
        snackbar.setAction(undoText, done);
        snackbar.setTemplateText(items.size() == 1 ? singleTemplate : multipleTemplate);
        mManager.showSnackbar(snackbar);
    }

    /** Dismisses the snackbars this object showed, with no action. */
    public void dismiss() {
        mManager.dismissSnackbars(mController);
    }

    @SuppressWarnings("unchecked")
    private static void notifyDone(@Nullable Object actionData, boolean keep) {
        if (actionData != null) ((Callback<Boolean>) actionData).onResult(keep);
    }
}
