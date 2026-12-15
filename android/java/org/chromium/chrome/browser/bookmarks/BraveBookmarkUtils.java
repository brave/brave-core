/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.bookmarks;

import android.app.Activity;
import android.view.View;

import androidx.appcompat.app.AppCompatActivity;

import org.chromium.base.Callback;
import org.chromium.base.Log;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.price_tracking.PriceDropNotificationManager;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.components.bookmarks.BookmarkId;
import org.chromium.components.bookmarks.BookmarkItem;
import org.chromium.components.bookmarks.BookmarkType;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController;

import java.util.Collections;
import java.util.List;

/** A class holding static util functions for bookmark. */
@NullMarked
public class BraveBookmarkUtils extends BookmarkUtils {
    private static final String TAG = "BraveBookmarkUtils";

    public static void addOrEditSingleBookmark(
            @Nullable BookmarkItem existingBookmarkItem,
            BookmarkModel bookmarkModel,
            Tab tab,
            BottomSheetController bottomSheetController,
            Activity activity,
            @BookmarkType int bookmarkType,
            Callback<List<@Nullable BookmarkId>> callback,
            boolean fromExplicitTrackUi,
            BookmarkManagerOpener bookmarkManagerOpener,
            PriceDropNotificationManager priceDropNotificationManager,
            boolean isBookmarkBarVisible,
            @Nullable View anchorView) {
        assert bookmarkModel.isBookmarkModelLoaded();
        if (existingBookmarkItem != null) {
            bookmarkModel.deleteBookmark(existingBookmarkItem.getId());
            callback.onResult(Collections.singletonList(existingBookmarkItem.getId()));
            return;
        }

        BraveBookmarkUtilsDummySuper.addOrEditSingleBookmark(
                existingBookmarkItem,
                bookmarkModel,
                tab,
                bottomSheetController,
                activity,
                bookmarkType,
                callback,
                fromExplicitTrackUi,
                bookmarkManagerOpener,
                priceDropNotificationManager,
                isBookmarkBarVisible,
                anchorView);
    }

    public static void showBookmarkImportExportDialog(
            AppCompatActivity appCompatActivity,
            boolean isImport,
            boolean isSuccess,
            String exportFilePath,
            @Nullable Tab tabToReload) {
        try {
            BraveBookmarkImportExportDialogFragment dialogFragment =
                    BraveBookmarkImportExportDialogFragment.newInstance(
                            isImport, isSuccess, exportFilePath);
            dialogFragment.setTabToReload(tabToReload);
            dialogFragment.show(
                    appCompatActivity.getSupportFragmentManager(),
                    "BraveBookmarkImportExportDialogFragment");
        } catch (IllegalStateException e) {
            Log.e(TAG, "showBookmarkImportExportDialog", e);
        }
    }

    public static boolean isSpecialFolder(BookmarkModel bookmarkModel, BookmarkItem item) {
        // This is to avoid the root folder to have different color and tint.
        return false;
    }
}
