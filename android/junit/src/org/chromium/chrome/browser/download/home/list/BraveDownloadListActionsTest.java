/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.list;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.Callback;
import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.download.BraveDownloadHiddenStore;
import org.chromium.chrome.browser.download.home.filter.BraveHiddenOfflineItemFilter;
import org.chromium.chrome.browser.download.home.filter.OfflineItemFilterObserver;
import org.chromium.chrome.browser.download.home.filter.OfflineItemFilterSource;
import org.chromium.chrome.browser.download.home.list.DateOrderedListCoordinator.DeleteController;
import org.chromium.components.browser_ui.widget.selectable_list.SelectionDelegate;
import org.chromium.components.offline_items_collection.ContentId;
import org.chromium.components.offline_items_collection.LegacyHelpers;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.components.offline_items_collection.OfflineItemState;
import org.chromium.ui.modelutil.PropertyKey;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.ArrayList;
import java.util.Collection;
import java.util.List;

/** Unit tests for {@link BraveDownloadListActions}. */
@RunWith(BaseRobolectricTestRunner.class)
public final class BraveDownloadListActionsTest {
    private static final class FakeSource implements OfflineItemFilterSource {
        final List<OfflineItem> mItems = new ArrayList<>();

        @Override
        public Collection<OfflineItem> getItems() {
            return mItems;
        }

        @Override
        public boolean areItemsAvailable() {
            return true;
        }

        @Override
        public void addObserver(OfflineItemFilterObserver observer) {}

        @Override
        public void removeObserver(OfflineItemFilterObserver observer) {}
    }

    private static final class FakeController
            implements DeleteController, BraveDownloadListActions.ClearController {
        final List<List<OfflineItem>> mCleared = new ArrayList<>();
        final List<Callback<Boolean>> mCallbacks = new ArrayList<>();

        @Override
        public void canDelete(List<OfflineItem> items, Callback<Boolean> callback) {}

        @Override
        public void canClear(List<OfflineItem> items, Callback<Boolean> callback) {
            mCleared.add(items);
            mCallbacks.add(callback);
        }
    }

    private final FakeSource mSource = new FakeSource();
    private final FakeController mController = new FakeController();
    private final List<OfflineItem> mDeleted = new ArrayList<>();
    private BraveDownloadListActions mActions;

    @Before
    public void setUp() {
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
        mActions =
                new BraveDownloadListActions(
                        new BraveHiddenOfflineItemFilter(mSource),
                        mSource,
                        mSource,
                        mSource,
                        new SelectionDelegate<>(),
                        mController,
                        mDeleted::addAll);
    }

    @After
    public void tearDown() {
        mActions.destroy();
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
    }

    private static OfflineItem download(String guid) {
        OfflineItem item = new OfflineItem();
        item.id = new ContentId(LegacyHelpers.LEGACY_DOWNLOAD_NAMESPACE, guid);
        item.state = OfflineItemState.COMPLETE;
        item.filePath = "/Download/" + guid + ".pdf";
        return item;
    }

    @Test
    public void testClearAllHidesTheShownDownloadsAndUndoShowsThemAgain() {
        OfflineItem first = download("first");
        OfflineItem second = download("second");
        mSource.mItems.addAll(List.of(first, second));

        mActions.clearAllFromList();

        assertTrue(BraveDownloadHiddenStore.isHidden(first));
        assertTrue(BraveDownloadHiddenStore.isHidden(second));
        assertEquals(1, mController.mCleared.size());

        mController.mCallbacks.get(0).onResult(false);

        assertFalse(BraveDownloadHiddenStore.isHidden(first));
        assertFalse(BraveDownloadHiddenStore.isHidden(second));
    }

    @Test
    public void testDeleteAllTakesClearedDownloadsAndSkipsRunningOnes() {
        OfflineItem plain = download("plain");
        OfflineItem cleared = download("cleared");
        OfflineItem running = download("running");
        running.state = OfflineItemState.IN_PROGRESS;
        mSource.mItems.addAll(List.of(plain, cleared, running));
        BraveDownloadHiddenStore.hide(List.of(cleared));

        mActions.deleteAllDownloads();

        assertEquals(List.of(plain, cleared), mDeleted);
    }

    @Test
    public void testDeleteAllDoesNothingWhenNothingIsCompleted() {
        OfflineItem running = download("running");
        running.state = OfflineItemState.IN_PROGRESS;
        mSource.mItems.add(running);

        mActions.deleteAllDownloads();

        assertTrue(mDeleted.isEmpty());
    }

    @Test
    public void testClearFromListIsNotOfferedWhenTheModelHasNoClearCallback() {
        OfflineItem item = download("item");

        PropertyModel interstitial =
                new PropertyModel(new PropertyKey[] {ListProperties.CALLBACK_REMOVE});
        PropertyModel downloadsList = new PropertyModel(ListProperties.ALL_KEYS);

        assertFalse(BraveDownloadListActions.canClearFromList(interstitial, item));
        assertTrue(BraveDownloadListActions.canClearFromList(downloadsList, item));
    }
}
