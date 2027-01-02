/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

// In this package to reach the package-private ContextMenuMediator.
package org.chromium.chrome.browser.contextmenu;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;

import static org.chromium.ui.listmenu.ListItemType.MENU_ITEM;
import static org.chromium.ui.listmenu.ListMenuItemProperties.CLICK_LISTENER;
import static org.chromium.ui.listmenu.ListMenuItemProperties.ENABLED;
import static org.chromium.ui.listmenu.ListMenuItemProperties.MENU_ITEM_ID;
import static org.chromium.ui.listmenu.ListMenuItemProperties.TITLE;

import android.app.Activity;
import android.view.View.OnClickListener;
import android.widget.ListView;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.Callback;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.ui.listmenu.ListMenuItemProperties;
import org.chromium.ui.listmenu.ListMenuUtils;
import org.chromium.ui.modelutil.MVCListAdapter.ListItem;
import org.chromium.ui.modelutil.MVCListAdapter.ModelList;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.List;

/** Tests that extension context menu items keep their own click listeners. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveContextMenuMediatorTest {
    private static final int ITEM_ID = 3;

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private ContextMenuHeaderCoordinator mHeaderCoordinator;
    @Mock private Callback<Integer> mClickCallback;
    @Mock private OnClickListener mItemClickListener;
    @Mock private Runnable mDismissDialog;

    private Activity mActivity;
    private ListView mListView;
    private ContextMenuMediator mMediator;

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(Activity.class).get();
        mListView = new ListView(mActivity);
        mMediator =
                new ContextMenuMediator(
                        mActivity, mHeaderCoordinator, mClickCallback, mDismissDialog);
    }

    @Test
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testItemWithOwnListenerKeepsIt() {
        ListItem item = buildMenuItems(createItem(mItemClickListener));

        item.model.get(CLICK_LISTENER).onClick(mListView);

        verify(mItemClickListener).onClick(any());
        verify(mClickCallback, never()).onResult(anyInt());
    }

    @Test
    @EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testItemWithoutListenerUsesClickCallback() {
        ListItem item = buildMenuItems(createItem(null));

        item.model.get(CLICK_LISTENER).onClick(mListView);

        verify(mClickCallback).onResult(ITEM_ID);
    }

    @Test
    @DisableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
    public void testItemWithOwnListenerIsOverriddenWhenFlagDisabled() {
        ListItem item = buildMenuItems(createItem(mItemClickListener));

        item.model.get(CLICK_LISTENER).onClick(mListView);

        verify(mItemClickListener, never()).onClick(any());
        verify(mClickCallback).onResult(ITEM_ID);
    }

    private ListItem createItem(OnClickListener listener) {
        PropertyModel.Builder builder =
                new PropertyModel.Builder(ListMenuItemProperties.ALL_KEYS)
                        .with(TITLE, "Item")
                        .with(ENABLED, true)
                        .with(MENU_ITEM_ID, ITEM_ID);
        if (listener != null) builder.with(CLICK_LISTENER, listener);
        return new ListItem(MENU_ITEM, builder.build());
    }

    private ListItem buildMenuItems(ListItem item) {
        ModelList group = new ModelList();
        group.add(item);
        ModelList result =
                mMediator.updateAndGetModelList(
                        List.of(group),
                        /* hasHeader= */ false,
                        ListMenuUtils.createHierarchicalMenuController(mActivity));
        return result.get(0);
    }
}
