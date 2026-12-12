/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.content.browser.selection;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.view.Menu;
import android.view.View;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.content_public.browser.selection.SelectionMenuItem.ItemGroupOffset;
import org.chromium.ui.listmenu.ListItemType;
import org.chromium.ui.listmenu.ListMenuItemProperties;
import org.chromium.ui.listmenu.ListMenuSubmenuItemProperties;
import org.chromium.ui.listmenu.MenuModelBridge;
import org.chromium.ui.modelutil.MVCListAdapter.ListItem;
import org.chromium.ui.mojom.MenuSourceType;

import java.util.List;

/** Copies MenuModelBridge items into the touch selection action mode menu. */
@NullMarked
final class MenuModelBridgeActionModeItems {
    private static final int GROUP_ID = View.generateViewId();

    private MenuModelBridgeActionModeItems() {}

    static void add(
            Menu menu,
            @Nullable MenuModelBridge bridge,
            int sourceType,
            Runnable finishActionMode) {
        menu.removeGroup(GROUP_ID);
        // Touch menus carry extension items only; see GetSelectionPopupExtraItems().
        if (bridge == null
                || sourceType == MenuSourceType.NONE
                || sourceType == MenuSourceType.MOUSE
                || sourceType == MenuSourceType.KEYBOARD) {
            return;
        }
        add(menu, bridge.getListItems(), finishActionMode);
    }

    // Floating action mode can't show submenus, so their items are flattened.
    private static void add(Menu menu, List<ListItem> items, Runnable finishActionMode) {
        for (ListItem item : items) {
            if (item.type == ListItemType.MENU_ITEM_WITH_SUBMENU) {
                add(
                        menu,
                        assumeNonNull(
                                        item.model.get(
                                                ListMenuSubmenuItemProperties.SUBMENU_PROVIDER))
                                .get(),
                        finishActionMode);
                continue;
            }
            if (!item.model.containsKey(ListMenuItemProperties.CLICK_LISTENER)
                    || !item.model.get(ListMenuItemProperties.ENABLED)) {
                continue;
            }
            View.OnClickListener listener = item.model.get(ListMenuItemProperties.CLICK_LISTENER);
            if (listener == null) continue;
            menu.add(
                            GROUP_ID,
                            Menu.NONE,
                            ItemGroupOffset.ALTERNATIVE_ITEMS,
                            item.model.get(ListMenuItemProperties.TITLE))
                    .setOnMenuItemClickListener(
                            menuItem -> {
                                listener.onClick(null);
                                finishActionMode.run();
                                return true;
                            });
        }
    }
}
