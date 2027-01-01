/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download;

import android.os.Environment;

import androidx.annotation.VisibleForTesting;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.ContentUriUtils;
import org.chromium.base.ObserverList;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.components.offline_items_collection.ContentId;
import org.chromium.components.offline_items_collection.LegacyHelpers;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.components.offline_items_collection.OfflineItemState;

import java.io.File;
import java.util.Collection;
import java.util.HashSet;
import java.util.Set;

/**
 * Remembers which downloads the user cleared from the Downloads list. A cleared download is only
 * hidden: it stays in the download history, its file stays on the device, and it can still be
 * deleted later. The record is per install, so clearing the list in one Brave channel does not
 * affect another channel.
 *
 * <p>Downloads that are waiting to be deleted behind an Undo snackbar are hidden too, but only in
 * memory. If the process dies before the delete happens they show up again, because the delete
 * never went through.
 */
@NullMarked
public final class BraveDownloadHiddenStore {
    /** Notified when the set of hidden downloads changes. */
    public interface Observer {
        void onHiddenDownloadsChanged();
    }

    private static final ObserverList<Observer> sObservers = new ObserverList<>();

    /** Cleared downloads, persisted. Loaded on first use and kept in memory. */
    private static @Nullable Set<String> sHidden;

    /** Downloads waiting to be deleted, in memory only. */
    private static final Set<String> sPendingDelete = new HashSet<>();

    private BraveDownloadHiddenStore() {}

    public static void addObserver(Observer observer) {
        sObservers.addObserver(observer);
    }

    public static void removeObserver(Observer observer) {
        sObservers.removeObserver(observer);
    }

    /** Returns the GUID of {@code item} if it is a regular download, otherwise null. */
    private static @Nullable String guidOf(OfflineItem item) {
        ContentId id = item.id;
        return id != null && LegacyHelpers.isLegacyDownload(id) ? id.id : null;
    }

    /**
     * Returns whether {@code item} is a completed, safe, regular download that the Downloads list
     * shows and that can be cleared from it. Incognito downloads are never recorded, because the
     * record outlives the session. Transient downloads and downloads whose file was removed
     * elsewhere are not in the list.
     */
    public static boolean canClearFromList(OfflineItem item) {
        return guidOf(item) != null
                && item.state == OfflineItemState.COMPLETE
                && !item.isOffTheRecord
                && !item.isDangerous
                && !item.isTransient
                && !(item.externallyRemoved && isInPrimaryStorageDownloadDirectory(item.filePath));
    }

    /**
     * Same rule as the Downloads page's invalid-state filter: a file removed elsewhere is only
     * dropped from the list when it is in the download directory on primary storage.
     */
    private static boolean isInPrimaryStorageDownloadDirectory(@Nullable String path) {
        // Only primary storage can have a content URI as the file path.
        if (ContentUriUtils.isContentUri(path)) return true;

        File primaryDir = Environment.getExternalStorageDirectory();
        if (primaryDir == null || path == null) return false;
        return path.contains(primaryDir.getAbsolutePath());
    }

    /** Returns whether the user cleared {@code item}, or it is waiting to be deleted. */
    public static boolean isHidden(OfflineItem item) {
        String guid = guidOf(item);
        return guid != null && (hidden().contains(guid) || sPendingDelete.contains(guid));
    }

    /** Returns whether {@code item} is waiting to be deleted behind an Undo snackbar. */
    public static boolean isPendingDelete(OfflineItem item) {
        String guid = guidOf(item);
        return guid != null && sPendingDelete.contains(guid);
    }

    /** Hides the clearable items in {@code items}. Returns the items that were hidden. */
    public static Set<OfflineItem> hide(Collection<OfflineItem> items) {
        Set<OfflineItem> changed = new HashSet<>();
        Set<String> hidden = hidden();
        for (OfflineItem item : items) {
            String guid = guidOf(item);
            if (guid != null && canClearFromList(item) && hidden.add(guid)) changed.add(item);
        }
        if (!changed.isEmpty()) {
            persist();
            notifyObservers();
        }
        return changed;
    }

    /** Shows {@code items} in the list again. */
    public static void unhide(Collection<OfflineItem> items) {
        Set<String> hidden = hidden();
        boolean changed = false;
        for (OfflineItem item : items) {
            String guid = guidOf(item);
            if (guid != null && hidden.remove(guid)) changed = true;
        }
        if (changed) {
            persist();
            notifyObservers();
        }
    }

    /** Hides {@code items} while they wait to be deleted. This is not saved. */
    public static void markPendingDelete(Collection<OfflineItem> items) {
        boolean changed = false;
        for (OfflineItem item : items) {
            String guid = guidOf(item);
            if (guid != null && sPendingDelete.add(guid)) changed = true;
        }
        if (changed) notifyObservers();
    }

    /** Shows {@code items} again, because their delete was undone. */
    public static void cancelPendingDelete(Collection<OfflineItem> items) {
        boolean changed = false;
        for (OfflineItem item : items) {
            String guid = guidOf(item);
            if (guid != null && sPendingDelete.remove(guid)) changed = true;
        }
        if (changed) notifyObservers();
    }

    /** Forgets hidden and pending downloads that are no longer in {@code existing}. */
    public static void retainOnly(Collection<OfflineItem> existing) {
        Set<String> guids = new HashSet<>();
        for (OfflineItem item : existing) {
            String guid = guidOf(item);
            if (guid != null) guids.add(guid);
        }
        // A snapshot with no regular downloads may come from providers that are not ready yet, so
        // it says nothing about which downloads are gone.
        if (guids.isEmpty()) return;
        if (hidden().retainAll(guids)) persist();
        sPendingDelete.retainAll(guids);
    }

    @VisibleForTesting
    public static void resetForTesting() {
        sHidden = null;
        sPendingDelete.clear();
    }

    private static void notifyObservers() {
        for (Observer observer : sObservers) observer.onHiddenDownloadsChanged();
    }

    private static Set<String> hidden() {
        Set<String> hidden = sHidden;
        if (hidden == null) {
            hidden =
                    new HashSet<>(
                            ChromeSharedPreferences.getInstance()
                                    .readStringSet(
                                            BravePreferenceKeys.BRAVE_DOWNLOADS_HIDDEN_GUIDS));
            sHidden = hidden;
        }
        return hidden;
    }

    private static void persist() {
        ChromeSharedPreferences.getInstance()
                .writeStringSet(
                        BravePreferenceKeys.BRAVE_DOWNLOADS_HIDDEN_GUIDS, new HashSet<>(hidden()));
    }
}
