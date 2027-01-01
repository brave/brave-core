/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.text.TextUtils;

import org.chromium.build.annotations.NullMarked;
import org.chromium.components.offline_items_collection.ContentId;
import org.chromium.components.offline_items_collection.LegacyHelpers;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.components.offline_items_collection.OfflineItemState;

import java.util.ArrayList;
import java.util.Collection;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * Chooses which downloads "Delete all downloaded files" removes. The choice comes only from Brave's
 * own download records. Files in the Downloads folder that Brave did not download are never
 * considered, and a record is matched to a file by the path it stored, not by the file's contents.
 */
@NullMarked
public final class BraveDownloadDeleteSelection {
    private BraveDownloadDeleteSelection() {}

    /**
     * Returns whether {@code item} is deleted by "Delete all downloaded files": a completed
     * download that can be cleared from the list and is not already waiting behind an Undo
     * snackbar. Downloads the user cleared from the list still qualify.
     */
    public static boolean isDeletable(OfflineItem item) {
        return BraveDownloadHiddenStore.canClearFromList(item)
                && !BraveDownloadHiddenStore.isPendingDelete(item);
    }

    /**
     * Returns what the Downloads page's "Delete all downloads" deletes: every completed regular
     * download, including cleared ones. Dangerous downloads, offline pages and downloads that wait
     * behind another Undo snackbar are left out.
     */
    public static List<OfflineItem> selectForDeleteAll(Collection<OfflineItem> shown) {
        List<OfflineItem> selected = new ArrayList<>();
        for (OfflineItem item : shown) {
            if (item.state == OfflineItemState.COMPLETE
                    && !item.isDangerous
                    && LegacyHelpers.isLegacyDownload(item.id)
                    && !BraveDownloadHiddenStore.isPendingDelete(item)) {
                selected.add(item);
            }
        }
        return selected;
    }

    /**
     * Returns the ids to remove for {@code doomed}: the doomed downloads, plus every other record
     * in {@code all} that points at the same file, so no record is left pointing at a deleted file.
     * Records with no file path are only matched by their own id.
     */
    public static Set<ContentId> idsToRemove(
            Collection<OfflineItem> doomed, Collection<OfflineItem> all) {
        Set<String> paths = new HashSet<>();
        Set<ContentId> ids = new HashSet<>();
        for (OfflineItem item : doomed) {
            ids.add(assumeNonNull(item.id));
            if (!TextUtils.isEmpty(item.filePath)) paths.add(item.filePath);
        }
        for (OfflineItem item : all) {
            if (paths.contains(item.filePath)) ids.add(assumeNonNull(item.id));
        }
        return ids;
    }
}
