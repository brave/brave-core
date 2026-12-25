/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.os.Environment;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.components.offline_items_collection.ContentId;
import org.chromium.components.offline_items_collection.LegacyHelpers;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.components.offline_items_collection.OfflineItemState;

import java.util.List;
import java.util.Set;

/** Unit tests for {@link BraveDownloadHiddenStore}. */
@RunWith(BaseRobolectricTestRunner.class)
public final class BraveDownloadHiddenStoreTest {
    private int mChangeCount;
    private final BraveDownloadHiddenStore.Observer mObserver = () -> mChangeCount++;

    @Before
    public void setUp() {
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
        BraveDownloadHiddenStore.addObserver(mObserver);
    }

    @After
    public void tearDown() {
        BraveDownloadHiddenStore.removeObserver(mObserver);
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
    }

    private static OfflineItem download(String guid, int state) {
        OfflineItem item = new OfflineItem();
        item.id = new ContentId(LegacyHelpers.LEGACY_DOWNLOAD_NAMESPACE, guid);
        item.state = state;
        return item;
    }

    @Test
    public void testOnlyCompletedDownloadsCanBeCleared() {
        OfflineItem done = download("done", OfflineItemState.COMPLETE);
        OfflineItem running = download("running", OfflineItemState.IN_PROGRESS);
        OfflineItem page = download("page", OfflineItemState.COMPLETE);
        page.id = new ContentId(LegacyHelpers.LEGACY_OFFLINE_PAGE_NAMESPACE, "page");

        assertTrue(BraveDownloadHiddenStore.canClearFromList(done));
        assertFalse(BraveDownloadHiddenStore.canClearFromList(running));
        assertFalse(BraveDownloadHiddenStore.canClearFromList(page));

        Set<OfflineItem> hidden = BraveDownloadHiddenStore.hide(List.of(done, running, page));
        assertEquals(Set.of(done), hidden);
        assertTrue(BraveDownloadHiddenStore.isHidden(done));
        assertFalse(BraveDownloadHiddenStore.isHidden(running));
        assertFalse(BraveDownloadHiddenStore.isHidden(page));
    }

    @Test
    public void testIncognitoDangerousTransientAndRemovedDownloadsCannotBeCleared() {
        OfflineItem incognito = download("incognito", OfflineItemState.COMPLETE);
        incognito.isOffTheRecord = true;
        OfflineItem dangerous = download("dangerous", OfflineItemState.COMPLETE);
        dangerous.isDangerous = true;

        OfflineItem transientItem = download("transient", OfflineItemState.COMPLETE);
        transientItem.isTransient = true;
        OfflineItem removedElsewhere = download("removed", OfflineItemState.COMPLETE);
        removedElsewhere.externallyRemoved = true;
        removedElsewhere.filePath =
                Environment.getExternalStorageDirectory().getAbsolutePath() + "/Download/gone.pdf";

        assertFalse(BraveDownloadHiddenStore.canClearFromList(transientItem));
        assertFalse(BraveDownloadHiddenStore.canClearFromList(removedElsewhere));
        assertFalse(BraveDownloadHiddenStore.canClearFromList(incognito));
        assertFalse(BraveDownloadHiddenStore.canClearFromList(dangerous));
        assertTrue(BraveDownloadHiddenStore.hide(List.of(incognito, dangerous)).isEmpty());
        assertFalse(BraveDownloadHiddenStore.isHidden(incognito));
    }

    @Test
    public void testRemovedDownloadsOutsidePrimaryStorageStayClearableBecauseThePageListsThem() {
        OfflineItem onCard = download("card", OfflineItemState.COMPLETE);
        onCard.externallyRemoved = true;
        onCard.filePath = "/mnt/second-volume/Download/photo.png";
        OfflineItem inPrimary = download("primary", OfflineItemState.COMPLETE);
        inPrimary.externallyRemoved = true;
        inPrimary.filePath =
                Environment.getExternalStorageDirectory().getAbsolutePath() + "/Download/photo.png";

        assertTrue(BraveDownloadHiddenStore.canClearFromList(onCard));
        assertFalse(BraveDownloadHiddenStore.canClearFromList(inPrimary));
    }

    @Test
    public void testPendingDeleteHidesTheItemButIsNotSaved() {
        OfflineItem item = download("a", OfflineItemState.COMPLETE);

        BraveDownloadHiddenStore.markPendingDelete(List.of(item));

        assertTrue(BraveDownloadHiddenStore.isHidden(item));
        assertTrue(BraveDownloadHiddenStore.isPendingDelete(item));
        assertEquals(1, mChangeCount);

        // A new process starts with no pending deletes, so the download is shown again.
        BraveDownloadHiddenStore.resetForTesting();
        assertFalse(BraveDownloadHiddenStore.isHidden(item));
    }

    @Test
    public void testCancellingAPendingDeleteShowsTheItemAgain() {
        OfflineItem item = download("a", OfflineItemState.COMPLETE);
        BraveDownloadHiddenStore.markPendingDelete(List.of(item));

        BraveDownloadHiddenStore.cancelPendingDelete(List.of(item));

        assertFalse(BraveDownloadHiddenStore.isHidden(item));
        assertEquals(2, mChangeCount);
    }

    @Test
    public void testHidingTwiceNotifiesOnce() {
        OfflineItem item = download("a", OfflineItemState.COMPLETE);

        assertEquals(1, BraveDownloadHiddenStore.hide(List.of(item)).size());
        assertEquals(1, mChangeCount);

        assertTrue(BraveDownloadHiddenStore.hide(List.of(item)).isEmpty());
        assertEquals(1, mChangeCount);
    }

    @Test
    public void testUnhideRestoresTheItem() {
        OfflineItem item = download("a", OfflineItemState.COMPLETE);
        BraveDownloadHiddenStore.hide(List.of(item));

        BraveDownloadHiddenStore.unhide(List.of(item));

        assertFalse(BraveDownloadHiddenStore.isHidden(item));
        assertEquals(2, mChangeCount);

        // Nothing to restore the second time.
        BraveDownloadHiddenStore.unhide(List.of(item));
        assertEquals(2, mChangeCount);
    }

    @Test
    public void testHiddenStateIsPersisted() {
        OfflineItem item = download("a", OfflineItemState.COMPLETE);
        BraveDownloadHiddenStore.hide(List.of(item));

        // Reload from storage, as a new process would. A fresh copy of the download is still
        // hidden.
        BraveDownloadHiddenStore.resetForTesting();
        assertTrue(BraveDownloadHiddenStore.isHidden(download("a", OfflineItemState.COMPLETE)));
    }

    @Test
    public void testRetainOnlyIgnoresASnapshotWithNoRegularDownloads() {
        OfflineItem cleared = download("cleared", OfflineItemState.COMPLETE);
        OfflineItem page = download("page", OfflineItemState.COMPLETE);
        page.id = new ContentId(LegacyHelpers.LEGACY_OFFLINE_PAGE_NAMESPACE, "page");
        BraveDownloadHiddenStore.hide(List.of(cleared));

        // Providers that are not ready yet can return only other kinds of items. That says nothing
        // about whether the cleared download still exists.
        BraveDownloadHiddenStore.retainOnly(List.of(page));
        BraveDownloadHiddenStore.retainOnly(List.of());

        assertTrue(BraveDownloadHiddenStore.isHidden(cleared));
    }

    @Test
    public void testRetainOnlyForgetsDownloadsThatAreGone() {
        OfflineItem kept = download("kept", OfflineItemState.COMPLETE);
        OfflineItem gone = download("gone", OfflineItemState.COMPLETE);
        BraveDownloadHiddenStore.hide(List.of(kept, gone));

        BraveDownloadHiddenStore.markPendingDelete(List.of(gone));

        BraveDownloadHiddenStore.retainOnly(List.of(kept));

        assertTrue(BraveDownloadHiddenStore.isHidden(kept));
        assertFalse(BraveDownloadHiddenStore.isHidden(gone));
        assertFalse(BraveDownloadHiddenStore.isPendingDelete(gone));
    }
}
