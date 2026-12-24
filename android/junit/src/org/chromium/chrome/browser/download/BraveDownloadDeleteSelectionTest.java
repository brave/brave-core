/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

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

/**
 * Unit tests for {@link BraveDownloadDeleteSelection}. Which downloads count as clearable is
 * covered by {@link BraveDownloadHiddenStoreTest}; these tests cover what "Delete all downloaded
 * files" adds on top of that.
 */
@RunWith(BaseRobolectricTestRunner.class)
public final class BraveDownloadDeleteSelectionTest {
    @Before
    public void setUp() {
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
    }

    @After
    public void tearDown() {
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
    }

    private static OfflineItem download(String guid, String filePath) {
        OfflineItem item = new OfflineItem();
        item.id = idOf(guid);
        item.state = OfflineItemState.COMPLETE;
        item.filePath = filePath;
        return item;
    }

    private static ContentId idOf(String guid) {
        return new ContentId(LegacyHelpers.LEGACY_DOWNLOAD_NAMESPACE, guid);
    }

    @Test
    public void testDeleteAllFromTheDownloadsPageTakesEveryCompletedRegularDownload() {
        OfflineItem plain = download("plain", "/Download/plain.pdf");
        OfflineItem cleared = download("cleared", "/Download/cleared.pdf");
        BraveDownloadHiddenStore.hide(List.of(cleared));
        OfflineItem incognito = download("incognito", "/Download/incognito.pdf");
        incognito.isOffTheRecord = true;

        OfflineItem running = download("running", "/Download/running.pdf");
        running.state = OfflineItemState.IN_PROGRESS;
        OfflineItem dangerous = download("dangerous", "/Download/dangerous.pdf");
        dangerous.isDangerous = true;
        OfflineItem offlinePage = download("page", null);
        offlinePage.id = new ContentId("LEGACY_OFFLINE_PAGE", "page");
        OfflineItem waiting = download("waiting", "/Download/waiting.pdf");
        BraveDownloadHiddenStore.markPendingDelete(List.of(waiting));

        List<OfflineItem> selected =
                BraveDownloadDeleteSelection.selectForDeleteAll(
                        List.of(
                                plain,
                                cleared,
                                incognito,
                                running,
                                dangerous,
                                offlinePage,
                                waiting));

        assertEquals(List.of(plain, cleared, incognito), selected);
    }

    @Test
    public void testDownloadsClearedFromTheListAreStillDeletable() {
        OfflineItem cleared = download("cleared", "/Download/cleared.pdf");
        BraveDownloadHiddenStore.hide(List.of(cleared));

        assertTrue(BraveDownloadHiddenStore.isHidden(cleared));
        assertTrue(BraveDownloadDeleteSelection.isDeletable(cleared));
    }

    @Test
    public void testDownloadsWaitingBehindAnUndoSnackbarAreNotSelectedAgain() {
        OfflineItem item = download("a", "/Download/a.pdf");
        BraveDownloadHiddenStore.markPendingDelete(List.of(item));
        assertFalse(BraveDownloadDeleteSelection.isDeletable(item));

        BraveDownloadHiddenStore.cancelPendingDelete(List.of(item));
        assertTrue(BraveDownloadDeleteSelection.isDeletable(item));
    }

    @Test
    public void testRecordsThatPointAtTheSameFileAreRemovedTogether() {
        OfflineItem first = download("first", "/Download/document.pdf");
        OfflineItem second = download("second", "/Download/document.pdf");
        OfflineItem other = download("other", "/Download/other.pdf");

        assertEquals(
                Set.of(idOf("first"), idOf("second")),
                BraveDownloadDeleteSelection.idsToRemove(
                        List.of(first), List.of(first, second, other)));
    }

    @Test
    public void testRecordsWithNoFilePathAreOnlyMatchedByTheirOwnId() {
        OfflineItem noPath = download("noPath", null);
        OfflineItem emptyPath = download("emptyPath", "");
        OfflineItem alsoNoPath = download("alsoNoPath", null);
        OfflineItem alsoEmptyPath = download("alsoEmptyPath", "");

        assertEquals(
                Set.of(idOf("noPath"), idOf("emptyPath")),
                BraveDownloadDeleteSelection.idsToRemove(
                        List.of(noPath, emptyPath),
                        List.of(noPath, emptyPath, alsoNoPath, alsoEmptyPath)));
    }
}
