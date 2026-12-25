/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.filter;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.download.BraveDownloadHiddenStore;
import org.chromium.components.offline_items_collection.ContentId;
import org.chromium.components.offline_items_collection.LegacyHelpers;
import org.chromium.components.offline_items_collection.OfflineItem;
import org.chromium.components.offline_items_collection.OfflineItemState;

import java.util.List;
import java.util.Set;

/** Unit tests for {@link BraveHiddenOfflineItemFilter}. */
@RunWith(BaseRobolectricTestRunner.class)
public final class BraveHiddenOfflineItemFilterTest {
    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private OfflineItemFilterSource mSource;
    @Mock private OfflineItemFilterObserver mObserver;

    private BraveHiddenOfflineItemFilter mFilter;
    private OfflineItem mFirst;
    private OfflineItem mSecond;

    @Before
    public void setUp() {
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
        mFirst = download("first");
        mSecond = download("second");
        when(mSource.getItems()).thenReturn(Set.of(mFirst, mSecond));
        mFilter = new BraveHiddenOfflineItemFilter(mSource);
        mFilter.addObserver(mObserver);
    }

    @After
    public void tearDown() {
        mFilter.destroy();
        ContextUtils.getAppSharedPreferences().edit().clear().commit();
        BraveDownloadHiddenStore.resetForTesting();
    }

    private static OfflineItem download(String guid) {
        OfflineItem item = new OfflineItem();
        item.id = new ContentId(LegacyHelpers.LEGACY_DOWNLOAD_NAMESPACE, guid);
        item.state = OfflineItemState.COMPLETE;
        return item;
    }

    @Test
    public void testClearingHidesTheItemAndUndoRestoresIt() {
        BraveDownloadHiddenStore.hide(List.of(mFirst));

        assertEquals(Set.of(mSecond), mFilter.getItems());
        verify(mObserver).onItemsRemoved(Set.of(mFirst));

        BraveDownloadHiddenStore.unhide(List.of(mFirst));

        assertEquals(Set.of(mFirst, mSecond), mFilter.getItems());
        verify(mObserver).onItemsAdded(Set.of(mFirst));
    }

    @Test
    public void testItemsWaitingToBeDeletedAreHiddenUntilTheDeleteIsUndone() {
        BraveDownloadHiddenStore.markPendingDelete(List.of(mFirst, mSecond));

        assertEquals(Set.of(), mFilter.getItems());

        BraveDownloadHiddenStore.cancelPendingDelete(List.of(mFirst, mSecond));

        assertEquals(Set.of(mFirst, mSecond), mFilter.getItems());
    }

    @Test
    public void testNewItemsThatAreAlreadyHiddenStayHidden() {
        BraveDownloadHiddenStore.hide(List.of(mFirst));

        mFilter.onItemsAdded(List.of(mFirst));

        assertEquals(Set.of(mSecond), mFilter.getItems());
    }

    @Test
    public void testDestroyedFilterStopsFollowingTheStore() {
        mFilter.destroy();

        BraveDownloadHiddenStore.hide(List.of(mFirst));

        assertEquals(Set.of(mFirst, mSecond), mFilter.getItems());
    }
}
