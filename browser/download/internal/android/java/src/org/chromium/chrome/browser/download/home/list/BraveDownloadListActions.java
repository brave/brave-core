/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.list;

import android.view.MenuItem;
import android.view.View;
import android.widget.PopupMenu;

import org.chromium.base.Callback;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.download.BraveDownloadDeleteSelection;
import org.chromium.chrome.browser.download.BraveDownloadHiddenStore;
import org.chromium.chrome.browser.download.home.filter.BraveHiddenOfflineItemFilter;
import org.chromium.chrome.browser.download.home.filter.OfflineItemFilterSource;
import org.chromium.chrome.browser.download.home.list.DateOrderedListCoordinator.DeleteController;
import org.chromium.chrome.browser.download.home.snackbars.BraveDeleteController;
import org.chromium.chrome.browser.download.home.toolbar.BraveDownloadMoreMenu;
import org.chromium.chrome.browser.download.internal.R;
import org.chromium.components.browser_ui.widget.selectable_list.SelectionDelegate;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * The Brave actions of the Downloads page: clearing downloads from the list and deleting every
 * download. The Chromium list code only creates this and forwards to it.
 */
@NullMarked
public final class BraveDownloadListActions {
    /** Shows the snackbar with Undo that follows clearing downloads from the list. */
    public interface ClearController {
        /** Calls {@code callback} with {@code false} when the user chose to undo. */
        void canClear(List<OfflineItem> items, Callback<Boolean> callback);
    }

    private final BraveHiddenOfflineItemFilter mHiddenFilter;
    private final OfflineItemFilterSource mSource;
    private final OfflineItemFilterSource mCompleted;
    private final OfflineItemFilterSource mShown;
    private final SelectionDelegate<ListItem> mSelectionDelegate;
    private final @Nullable ClearController mClearController;
    private final Callback<List<OfflineItem>> mDeleteItems;
    private @Nullable PopupMenu mMoreMenu;

    /**
     * {@code completed} is what the page can show, and {@code shown} also applies the type chip and
     * search. The Cleared snackbar is shown when {@code deleteController} is a {@link
     * ClearController}.
     */
    public BraveDownloadListActions(
            BraveHiddenOfflineItemFilter hiddenFilter,
            OfflineItemFilterSource source,
            OfflineItemFilterSource completed,
            OfflineItemFilterSource shown,
            SelectionDelegate<ListItem> selectionDelegate,
            DeleteController deleteController,
            Callback<List<OfflineItem>> deleteItems) {
        mHiddenFilter = hiddenFilter;
        mSource = source;
        mCompleted = completed;
        mShown = shown;
        mSelectionDelegate = selectionDelegate;
        mClearController = deleteController instanceof ClearController clear ? clear : null;
        mDeleteItems = deleteItems;
    }

    /**
     * Returns whether the item menu offers Clear from list. Screens with their own model, such as
     * the Custom Tab download interstitial, have no clear callback and never do.
     */
    public static boolean canClearFromList(PropertyModel properties, OfflineItem item) {
        return properties.containsKey(ListProperties.CALLBACK_CLEAR_FROM_LIST)
                && BraveDownloadHiddenStore.canClearFromList(item);
    }

    /** Tears down the filter and dismisses the menu and snackbars. */
    public void destroy() {
        mHiddenFilter.destroy();
        if (mMoreMenu != null) mMoreMenu.dismiss();
        if (mClearController instanceof BraveDeleteController controller) controller.destroy();
    }

    /** Handles the Brave toolbar items. Returns whether {@code item} was handled. */
    public boolean onToolbarMenuItem(MenuItem item, View toolbar) {
        if (item.getItemId() == R.id.selection_mode_clear_from_list_menu_id) {
            clearSelectedItemsFromList();
            return true;
        } else if (item.getItemId() == R.id.more_menu_id) {
            if (mMoreMenu != null) mMoreMenu.dismiss();
            mMoreMenu = BraveDownloadMoreMenu.show(toolbar, this);
            return true;
        }
        return false;
    }

    /** Hides the selected downloads from the list. The downloaded files are kept. */
    public void clearSelectedItemsFromList() {
        clearFromList(ListUtils.toOfflineItems(mSelectionDelegate.getSelectedItems()));
        mSelectionDelegate.clearSelection();
    }

    /** Hides every download that matches the type chip and search, even those not paged in. */
    public void clearAllFromList() {
        clearFromList(new ArrayList<>(mShown.getItems()));
    }

    /** Hides one download from the list. The downloaded file is kept. */
    public void clearItemFromList(OfflineItem item) {
        clearFromList(Collections.singletonList(item));
    }

    /** Deletes every completed download that this page can show, including cleared ones. */
    public void deleteAllDownloads() {
        pruneHidden();
        List<OfflineItem> completed =
                BraveDownloadDeleteSelection.selectForDeleteAll(mCompleted.getItems());
        if (!completed.isEmpty()) mDeleteItems.onResult(completed);
    }

    private void clearFromList(List<OfflineItem> items) {
        pruneHidden();
        List<OfflineItem> cleared = new ArrayList<>(BraveDownloadHiddenStore.hide(items));
        if (cleared.isEmpty() || mClearController == null) return;
        mClearController.canClear(
                cleared,
                keep -> {
                    if (!keep) BraveDownloadHiddenStore.unhide(cleared);
                });
    }

    /** Forgets cleared downloads that no longer exist, so the record does not grow forever. */
    private void pruneHidden() {
        if (mSource.areItemsAvailable()) BraveDownloadHiddenStore.retainOnly(mSource.getItems());
    }
}
