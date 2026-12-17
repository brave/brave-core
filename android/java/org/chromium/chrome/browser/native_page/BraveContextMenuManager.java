/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.native_page;

import androidx.annotation.DrawableRes;
import androidx.annotation.StringRes;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ntp.NtpUtil;
import org.chromium.chrome.browser.tasks.tab_management.BraveTabUiFeatureUtilities;
import org.chromium.chrome.browser.ui.native_page.TouchEnabledDelegate;
import org.chromium.components.browser_ui.widget.ListItemBuilder;
import org.chromium.ui.listmenu.ListItemType;
import org.chromium.ui.listmenu.ListMenuItemProperties;
import org.chromium.ui.modelutil.MVCListAdapter;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Brave's {@link ContextMenuManager}. Hides the "Open in new tab in group" item from native page
 * context menus (e.g. New Tab Page shortcut tiles, Recent tabs) when the Brave "Enable tab groups"
 * master switch is off, adds icons to native page context menu items, and adds the NTP top-sites
 * widget-control items ("Add site" / "Show frequently visited" / "Show favorites" / "Hide widget")
 * when the delegate is a {@link BraveNtpDelegate}. Instantiated in place of the upstream class via
 * a plaster redirect.
 *
 * <p>All customization happens in {@link #customizeMenuModel}, which runs after upstream has
 * finished building the standard items. Icons are set on already-built items via the mutable {@link
 * PropertyModel} rather than by hooking the item-construction loop itself, since that loop is where
 * upstream most often adds new per-item logic (e.g. the "disabled" state for a policy-restricted
 * item) — hooking it directly is what previously caused this patch to conflict on Chromium rebases.
 */
@NullMarked
public class BraveContextMenuManager extends ContextMenuManager {
    public BraveContextMenuManager(
            NativePageNavigationDelegate navigationDelegate,
            TouchEnabledDelegate touchEnabledDelegate,
            Runnable closeContextMenuCallback,
            String userActionPrefix) {
        super(navigationDelegate, touchEnabledDelegate, closeContextMenuCallback, userActionPrefix);
    }

    @Override
    protected @StringRes int getResourceIdForMenuItem(@ContextMenuItemId int id) {
        if (id == ContextMenuItemId.EDIT_SHORTCUT) {
            return R.string.brave_contextmenu_edit_favorite;
        } else if (id == ContextMenuItemId.PIN_THIS_SHORTCUT) {
            return R.string.brave_contextmenu_pin;
        }
        return super.getResourceIdForMenuItem(id);
    }

    @Override
    protected boolean shouldShowItem(@ContextMenuItemId int itemId, Delegate delegate) {
        if (itemId == ContextMenuItemId.OPEN_IN_NEW_TAB_IN_GROUP
                && !BraveTabUiFeatureUtilities.isTabGroupsEnabled()) {
            return false;
        }
        return super.shouldShowItem(itemId, delegate);
    }

    @Override
    protected void customizeMenuModel(MVCListAdapter.ModelList menuModel, Delegate delegate) {
        addIconsToStandardItems(menuModel);

        if (delegate instanceof BraveSponsoredSiteMenuDelegate) {
            menuModel.addAll(getSponsoredSiteMenuItems());
            return;
        }

        List<MVCListAdapter.ListItem> beforeItems = getMenuItemsBeforeStandardItems(delegate);
        if (!beforeItems.isEmpty()) {
            menuModel.addAll(beforeItems, 0);
        }

        List<MVCListAdapter.ListItem> afterItems = getMenuItemsAfterStandardItems(delegate);
        if (!afterItems.isEmpty()) {
            if (!menuModel.isEmpty()) {
                menuModel.add(
                        new MVCListAdapter.ListItem(ListItemType.DIVIDER, new PropertyModel()));
            }
            menuModel.addAll(afterItems);
        }
    }

    private void addIconsToStandardItems(MVCListAdapter.ModelList menuModel) {
        for (int i = 0; i < menuModel.size(); i++) {
            MVCListAdapter.ListItem item = menuModel.get(i);
            if (item.type != ListItemType.MENU_ITEM) continue;

            int iconId = getIconIdForMenuItem(item.model.get(ListMenuItemProperties.MENU_ITEM_ID));
            if (iconId != 0) {
                item.model.set(ListMenuItemProperties.START_ICON_ID, iconId);
            }
        }
    }

    private @DrawableRes int getIconIdForMenuItem(@ContextMenuItemId int id) {
        switch (id) {
            case ContextMenuItemId.OPEN_IN_NEW_TAB:
                return R.drawable.ic_browser_mobile_tab_new;
            case ContextMenuItemId.OPEN_IN_NEW_WINDOW:
            case ContextMenuItemId.OPEN_IN_OTHER_WINDOW:
                return R.drawable.ic_open_in_new;
            case ContextMenuItemId.OPEN_IN_NEW_TAB_IN_GROUP:
                return R.drawable.ic_group_new_tab;
            case ContextMenuItemId.OPEN_IN_INCOGNITO_TAB:
            case ContextMenuItemId.OPEN_IN_INCOGNITO_WINDOW:
                return R.drawable.ic_product_private_window;
            case ContextMenuItemId.SAVE_FOR_OFFLINE:
                return R.drawable.ic_download;
            case ContextMenuItemId.REMOVE:
            case ContextMenuItemId.REMOVE_ALL:
                return R.drawable.ic_trash;
            case ContextMenuItemId.PIN_THIS_SHORTCUT:
            case ContextMenuItemId.UNPIN:
                return R.drawable.ic_pin;
            case ContextMenuItemId.EDIT_SHORTCUT:
                return R.drawable.ic_edit_box;
            default:
                return 0;
        }
    }

    private List<MVCListAdapter.ListItem> getMenuItemsBeforeStandardItems(Delegate delegate) {
        if (!(delegate instanceof BraveNtpDelegate braveDelegate)
                || !braveDelegate.isBraveItemSupported(BraveNtpDelegate.BRAVE_ADD_SITE)) {
            return Collections.emptyList();
        }
        return List.of(
                new ListItemBuilder()
                        .withTitleRes(R.string.brave_ntp_add_site)
                        .withMenuId(BraveNtpDelegate.BRAVE_ADD_SITE)
                        .withStartIconRes(R.drawable.ic_browser_add)
                        .build());
    }

    private List<MVCListAdapter.ListItem> getSponsoredSiteMenuItems() {
        return List.of(
                new ListItemBuilder()
                        .withTitleRes(R.string.brave_ntp_remove_new_tab_page_ads)
                        .withMenuId(BraveSponsoredSiteMenuDelegate.BRAVE_DISABLE_NEW_TAB_PAGE_ADS)
                        .withStartIconRes(R.drawable.ic_trash)
                        .build(),
                new MVCListAdapter.ListItem(ListItemType.DIVIDER, new PropertyModel()),
                new ListItemBuilder()
                        .withTitleRes(R.string.brave_ntp_what_are_sponsored_sites)
                        .withMenuId(
                                BraveSponsoredSiteMenuDelegate.BRAVE_LEARN_ABOUT_SPONSORED_SITES)
                        .withStartIconRes(R.drawable.ic_help_outline)
                        .build());
    }

    /**
     * NTP widget control options appear at the bottom of the menu, behind a divider if anything
     * precedes them (see {@link #customizeMenuModel}).
     */
    private List<MVCListAdapter.ListItem> getMenuItemsAfterStandardItems(Delegate delegate) {
        if (!(delegate instanceof BraveNtpDelegate braveDelegate)) {
            return Collections.emptyList();
        }

        int currentMode = braveDelegate.getBraveTopSitesDisplayMode();
        int[] widgetItemIds = {
            BraveNtpDelegate.BRAVE_SHOW_FREQUENT,
            BraveNtpDelegate.BRAVE_SHOW_SHORTCUTS,
            BraveNtpDelegate.BRAVE_HIDE_WIDGET
        };
        int[] widgetItemRes = {
            R.string.brave_ntp_show_frequently_visited,
            R.string.brave_ntp_show_favorites,
            R.string.brave_ntp_hide_widget
        };
        int[] widgetItemIcons = {
            R.drawable.ic_history, R.drawable.ic_star_outline, R.drawable.ic_eye_off
        };

        List<MVCListAdapter.ListItem> items = new ArrayList<>();
        for (int i = 0; i < widgetItemIds.length; i++) {
            if (!braveDelegate.isBraveItemSupported(widgetItemIds[i])) continue;
            boolean isSelected =
                    (widgetItemIds[i] == BraveNtpDelegate.BRAVE_SHOW_FREQUENT
                                    && currentMode == NtpUtil.TOP_SITES_MODE_FREQUENT)
                            || (widgetItemIds[i] == BraveNtpDelegate.BRAVE_SHOW_SHORTCUTS
                                    && currentMode == NtpUtil.TOP_SITES_MODE_SHORTCUTS);
            ListItemBuilder builder =
                    new ListItemBuilder()
                            .withTitleRes(widgetItemRes[i])
                            .withMenuId(widgetItemIds[i])
                            .withStartIconRes(widgetItemIcons[i]);
            if (isSelected) {
                int endIconRes = braveDelegate.getSelectedModeEndIconRes();
                if (endIconRes != 0) builder.withEndIconRes(endIconRes);
            }
            items.add(builder.build());
        }

        return items;
    }

    @Override
    protected boolean handleMenuItemClick(@ContextMenuItemId int itemId, Delegate delegate) {
        if (delegate instanceof BraveSponsoredSiteMenuDelegate sponsoredSiteDelegate) {
            if (itemId == BraveSponsoredSiteMenuDelegate.BRAVE_DISABLE_NEW_TAB_PAGE_ADS) {
                sponsoredSiteDelegate.disableNewTabPageAds();
                return true;
            } else if (itemId == BraveSponsoredSiteMenuDelegate.BRAVE_LEARN_ABOUT_SPONSORED_SITES) {
                sponsoredSiteDelegate.learnAboutSponsoredSites();
                return true;
            }
        }
        if (delegate instanceof BraveNtpDelegate braveDelegate) {
            if (itemId == BraveNtpDelegate.BRAVE_ADD_SITE) {
                braveDelegate.braveAddSite();
                return true;
            } else if (itemId == BraveNtpDelegate.BRAVE_SHOW_FREQUENT) {
                braveDelegate.braveShowFrequent();
                return true;
            } else if (itemId == BraveNtpDelegate.BRAVE_SHOW_SHORTCUTS) {
                braveDelegate.braveShowShortcuts();
                return true;
            } else if (itemId == BraveNtpDelegate.BRAVE_HIDE_WIDGET) {
                braveDelegate.braveHideWidget();
                return true;
            }
        }
        return super.handleMenuItemClick(itemId, delegate);
    }
}
