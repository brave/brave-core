/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.download.home.toolbar;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;

import android.view.Menu;
import android.view.View;
import android.widget.PopupMenu;

import androidx.test.ext.junit.rules.ActivityScenarioRule;

import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.download.internal.R;
import org.chromium.ui.base.TestActivity;

import java.util.ArrayList;
import java.util.List;

/** Checks the controls the Downloads page menus offer for clearing and deleting downloads. */
@RunWith(BaseRobolectricTestRunner.class)
public final class BraveDownloadHomeMenuTest {
    @Rule
    public ActivityScenarioRule<TestActivity> mActivityScenarioRule =
            new ActivityScenarioRule<>(TestActivity.class);

    private Menu inflate(int menuRes) {
        Menu[] result = new Menu[1];
        mActivityScenarioRule
                .getScenario()
                .onActivity(
                        (TestActivity activity) -> {
                            PopupMenu popup = new PopupMenu(activity, new View(activity));
                            popup.inflate(menuRes);
                            result[0] = popup.getMenu();
                        });
        return result[0];
    }

    private static List<Integer> idsInGroup(Menu menu, int groupId) {
        List<Integer> ids = new ArrayList<>();
        for (int i = 0; i < menu.size(); i++) {
            if (menu.getItem(i).getGroupId() == groupId) ids.add(menu.getItem(i).getItemId());
        }
        return ids;
    }

    @Test
    public void testHeaderOrderPutsTheMenuButtonBeforeClose() {
        Menu menu = inflate(R.menu.download_manager_menu);

        assertEquals(
                List.of(
                        R.id.settings_menu_id,
                        R.id.search_menu_id,
                        R.id.more_menu_id,
                        R.id.close_menu_id),
                idsInGroup(menu, R.id.normal_menu_group));
    }

    @Test
    public void testSelectionModeOffersClearFromListBetweenShareAndDelete() {
        Menu menu = inflate(R.menu.download_manager_menu);

        assertEquals(
                List.of(
                        R.id.selection_mode_share_menu_id,
                        R.id.selection_mode_clear_from_list_menu_id,
                        R.id.selection_mode_delete_menu_id),
                idsInGroup(menu, R.id.selection_mode_menu_group));
    }

    @Test
    public void testMoreMenuOffersClearListAndDeleteAll() {
        Menu menu = inflate(R.menu.download_manager_more_menu);

        assertEquals(2, menu.size());
        assertNotNull(menu.findItem(R.id.clear_list_menu_id));
        assertNotNull(menu.findItem(R.id.delete_all_menu_id));
        assertEquals(R.id.clear_list_menu_id, menu.getItem(0).getItemId());
        assertEquals(R.id.delete_all_menu_id, menu.getItem(1).getItemId());
    }
}
