/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.toolbar;

import android.content.Context;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.view.Gravity;
import android.view.MenuItem;
import android.view.View;
import android.widget.PopupMenu;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.download.home.list.BraveDownloadListActions;
import org.chromium.chrome.browser.download.internal.R;

/** The Downloads header menu with Clear downloads list and Delete all downloads. */
@NullMarked
public final class BraveDownloadMoreMenu {
    private BraveDownloadMoreMenu() {}

    /**
     * Shows the menu under the toolbar's more button and returns it so the caller can dismiss it.
     */
    public static PopupMenu show(View toolbar, BraveDownloadListActions actions) {
        Context context = toolbar.getContext();
        View anchor = toolbar.findViewById(R.id.more_menu_id);
        PopupMenu popup = new PopupMenu(context, anchor != null ? anchor : toolbar, Gravity.END);
        popup.inflate(R.menu.download_manager_more_menu);

        MenuItem deleteAllItem = popup.getMenu().findItem(R.id.delete_all_menu_id);
        SpannableString deleteAllTitle = new SpannableString(deleteAllItem.getTitle());
        deleteAllTitle.setSpan(
                new ForegroundColorSpan(context.getColor(R.color.systemfeedback_error_text)),
                0,
                deleteAllTitle.length(),
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        deleteAllItem.setTitle(deleteAllTitle);

        popup.setOnMenuItemClickListener(
                item -> {
                    if (item.getItemId() == R.id.clear_list_menu_id) {
                        actions.clearAllFromList();
                        return true;
                    } else if (item.getItemId() == R.id.delete_all_menu_id) {
                        actions.deleteAllDownloads();
                        return true;
                    }
                    return false;
                });
        popup.show();
        return popup;
    }
}
