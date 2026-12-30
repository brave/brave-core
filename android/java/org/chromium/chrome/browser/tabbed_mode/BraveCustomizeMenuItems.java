/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tabbed_mode;

import android.content.Context;
import android.text.TextUtils;

import androidx.annotation.IdRes;
import androidx.annotation.StringRes;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.DeviceInfo;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveRewardsNativeWorker;
import org.chromium.chrome.browser.BraveRewardsPolicy;
import org.chromium.chrome.browser.brave_leo.BraveLeoPrefUtils;
import org.chromium.chrome.browser.brave_news.BraveNewsPolicy;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletPolicy;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.flags.ChromeFeatures;
import org.chromium.chrome.browser.incognito.IncognitoUtils;
import org.chromium.chrome.browser.multiwindow.BraveMultiWindowUtils;
import org.chromium.chrome.browser.multiwindow.MultiWindowUtils;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.ui.appmenu.AppMenuHandler.AppMenuItemType;
import org.chromium.chrome.browser.ui.appmenu.AppMenuItemProperties;
import org.chromium.chrome.browser.vpn.BraveVpnPolicy;
import org.chromium.chrome.browser.vpn.utils.BraveVpnPrefUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnUtils;
import org.chromium.components.webapps.WebappsUtils;
import org.chromium.ui.base.DeviceFormFactor;
import org.chromium.ui.modelutil.MVCListAdapter;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.function.Supplier;

/**
 * The app menu items that the Customize menu screens let the user show or hide, in menu order.
 *
 * <p>Built without an app menu, so the onboarding can list them too.
 */
@NullMarked
public class BraveCustomizeMenuItems {
    /**
     * Represents a menu item that can be controlled by policy.
     *
     * <p>To add a new policy-controlled menu item, add a new entry to {@link
     * #getPolicyControlledMenuItems()} with:
     *
     * <ul>
     *   <li>menuItemId: The resource ID of the menu item (e.g., R.id.brave_news_id)
     *   <li>title: The title shown in the Customize menu settings (e.g., R.string.brave_news_title)
     *   <li>isSupportedChecker: Lambda to check if feature is supported (e.g., () -> true)
     *   <li>isDisabledByPolicyChecker: Lambda to check policy state (e.g., () ->
     *       BraveNewsPolicy.isDisabledByPolicy(profile))
     *   <li>insertBeforeItemIds: List of menu item IDs to try inserting before
     * </ul>
     *
     * <p>Then build its app menu item in {@link BraveTabbedAppMenuPropertiesDelegate}.
     *
     * <p>The item will automatically be hidden/shown in the app menu based on policy ({@link
     * BraveTabbedAppMenuPropertiesDelegate}) and hidden/shown in the settings screen menu based on
     * policy ({@link #buildMainMenuModelList}).
     */
    static class PolicyControlledMenuItem {
        final int mMenuItemId;
        final @StringRes int mTitle;
        final Supplier<Boolean> mIsSupportedChecker;
        final Supplier<Boolean> mIsDisabledByPolicyChecker;
        final List<Integer> mInsertBeforeItemIds;

        PolicyControlledMenuItem(
                int menuItemId,
                @StringRes int title,
                Supplier<Boolean> isSupportedChecker,
                Supplier<Boolean> isDisabledByPolicyChecker,
                List<Integer> insertBeforeItemIds) {
            mMenuItemId = menuItemId;
            mTitle = title;
            mIsSupportedChecker = isSupportedChecker;
            mIsDisabledByPolicyChecker = isDisabledByPolicyChecker;
            mInsertBeforeItemIds = insertBeforeItemIds;
        }
    }

    private final Context mContext;
    private final @Nullable Profile mProfile;
    private final boolean mIsIncognito;
    private final boolean mJunitIsTesting;

    /**
     * @param context The context the menu is shown in.
     * @param profile The profile whose policies apply, or null for none, as when no tab is shown.
     * @param isIncognito Whether the menu is for an incognito tab, which has no Leo item.
     */
    public BraveCustomizeMenuItems(
            Context context, @Nullable Profile profile, boolean isIncognito) {
        this(context, profile, isIncognito, /* junitIsTesting= */ false);
    }

    /**
     * @param junitIsTesting Whether to skip the checks that need native code, which JUnit tests
     *     don't have.
     */
    BraveCustomizeMenuItems(
            Context context,
            @Nullable Profile profile,
            boolean isIncognito,
            boolean junitIsTesting) {
        mContext = context;
        mProfile = profile;
        mIsIncognito = isIncognito;
        mJunitIsTesting = junitIsTesting;
    }

    /**
     * Configuration list of all policy-controlled menu items. To add a new feature, simply add an
     * entry here.
     */
    List<PolicyControlledMenuItem> getPolicyControlledMenuItems() {
        return Arrays.asList(
                new PolicyControlledMenuItem(
                        R.id.brave_wallet_id,
                        R.string.menu_brave_wallet,
                        () -> true,
                        () -> mProfile != null && BraveWalletPolicy.isDisabledByPolicy(mProfile),
                        Arrays.asList(R.id.brave_leo_id, R.id.all_bookmarks_menu_id)),
                new PolicyControlledMenuItem(
                        R.id.brave_leo_id,
                        R.string.menu_brave_leo,
                        () -> BraveLeoPrefUtils.isLeoEnabled() && !mIsIncognito,
                        () -> mProfile != null && BraveLeoPrefUtils.isLeoDisabledByPolicy(mProfile),
                        Arrays.asList(
                                R.id.recent_tabs_menu_id,
                                R.id.page_zoom_id,
                                R.id.find_in_page_id,
                                R.id.default_browser_promo_menu_id)),
                new PolicyControlledMenuItem(
                        R.id.brave_rewards_id,
                        R.string.menu_brave_rewards,
                        () -> {
                            // Native methods are not available in unit tests (Robolectric)
                            if (mJunitIsTesting) {
                                return false;
                            }
                            BraveRewardsNativeWorker worker =
                                    BraveRewardsNativeWorker.getInstance();
                            return worker != null && worker.isSupported();
                        },
                        () -> mProfile != null && BraveRewardsPolicy.isDisabledByPolicy(mProfile),
                        Arrays.asList(
                                R.id.brave_news_id,
                                CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID,
                                R.id.exit_id)),
                new PolicyControlledMenuItem(
                        R.id.brave_news_id,
                        R.string.brave_news_title,
                        () -> true,
                        () -> mProfile != null && BraveNewsPolicy.isDisabledByPolicy(mProfile),
                        Arrays.asList(CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID, R.id.exit_id)),
                // VPN feature checks call native code, so assume supported in JUnit tests
                new PolicyControlledMenuItem(
                        R.id.request_brave_vpn_id,
                        R.string.brave_vpn,
                        () -> mJunitIsTesting || BraveVpnUtils.isVpnFeatureSupported(mContext),
                        () -> mProfile != null && BraveVpnPolicy.isDisabledByPolicy(mProfile),
                        Arrays.asList(CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID, R.id.exit_id)),
                // VPN location requires actual subscription/region data, don't assume in tests
                new PolicyControlledMenuItem(
                        R.id.request_vpn_location_id,
                        R.string.change_location,
                        () ->
                                !mJunitIsTesting
                                        && BraveVpnUtils.isVpnFeatureSupported(mContext)
                                        && BraveVpnPrefUtils.isSubscriptionPurchase()
                                        && !TextUtils.isEmpty(BraveVpnPrefUtils.getRegionIsoCode()),
                        () -> mProfile != null && BraveVpnPolicy.isDisabledByPolicy(mProfile),
                        Arrays.asList(CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID, R.id.exit_id)));
    }

    /**
     * Inserts a menu item before the first matching item in the menu list.
     *
     * @param modelList The menu model list to modify
     * @param itemToInsert The menu item to insert
     * @param beforeItemIds List of menu item IDs to try inserting before (priority order - first ID
     *     in the list that exists in the menu wins)
     */
    static void insertMenuItemBefore(
            MVCListAdapter.ModelList modelList,
            MVCListAdapter.ListItem itemToInsert,
            List<Integer> beforeItemIds) {
        int insertIndex = modelList.size(); // Default to end if no match found
        // Try each ID in priority order - first one found in menu wins
        for (int targetId : beforeItemIds) {
            for (int i = 0; i < modelList.size(); i++) {
                MVCListAdapter.ListItem item = modelList.get(i);
                int itemId = item.model.get(AppMenuItemProperties.MENU_ITEM_ID);
                if (itemId == targetId) {
                    insertIndex = i;
                    break;
                }
            }
            if (insertIndex != modelList.size()) {
                break; // Found a match, stop searching
            }
        }
        modelList.add(insertIndex, itemToInsert);
    }

    /**
     * Builds the complete list of main menu items for the Customize menu settings screen using
     * cached policy values.
     *
     * <p>Policy values are cached in BraveActivity.onResumeWithNative() and read synchronously
     * here.
     *
     * @return The built menu model list with policy-controlled items filtered
     */
    public MVCListAdapter.ModelList buildMainMenuModelListWithPolicy() {
        Map<Integer, Boolean> policyStates = new HashMap<>();
        for (PolicyControlledMenuItem item : getPolicyControlledMenuItems()) {
            policyStates.put(item.mMenuItemId, item.mIsDisabledByPolicyChecker.get());
        }
        return buildMainMenuModelList(policyStates);
    }

    /**
     * Builds the complete list of main menu items for the Customize menu settings screen.
     *
     * <p>This method creates a comprehensive list of all available main menu items that users can
     * customize through the menu settings. The list includes items like "New Tab", "History",
     * "Downloads", "Brave Wallet", etc., based on feature availability and device configuration.
     *
     * <p><strong>Note:</strong> This version defaults to showing all menu items based on the
     * provided policy states. For automatic policy-based filtering using cached values, use {@link
     * #buildMainMenuModelListWithPolicy()} instead.
     *
     * <p><strong>Note on Icons:</strong> The returned menu items do not include drawable icons
     * because {@link android.graphics.drawable.Drawable} objects cannot be parceled across activity
     * boundaries. Instead, the settings screen uses {@link
     * CustomizeBraveMenu#getDrawableResFromMenuItemId(int)} to map menu item IDs to their
     * corresponding drawable resource IDs for display.
     *
     * @param policyStates Map of menu item IDs to their disabled-by-policy state (true = disabled,
     *     false/not present = enabled)
     * @return a ModelList containing all customizable main menu items with their IDs and titles
     */
    private MVCListAdapter.ModelList buildMainMenuModelList(Map<Integer, Boolean> policyStates) {
        MVCListAdapter.ModelList modelList = new MVCListAdapter.ModelList();

        // New Tab
        addItem(modelList, R.id.new_tab_menu_id, R.string.menu_new_tab);

        // New Incognito Tab
        addItem(modelList, R.id.new_incognito_tab_menu_id, R.string.menu_new_incognito_tab);

        // Add to Group - omitted from the Customize menu when the "Enable tab groups" master
        // switch is off, so it is not offered as a customizable item.
        if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, true)) {
            addItem(modelList, R.id.add_to_group_menu_id, R.string.menu_add_tab_to_group);
        }

        // New Window
        if (!DeviceInfo.isAutomotive()) {
            addItem(modelList, R.id.new_window_menu_id, R.string.menu_new_window);
        }

        // New Incognito Window
        if (IncognitoUtils.shouldOpenIncognitoAsWindow() && !DeviceInfo.isAutomotive()) {
            addItem(
                    modelList,
                    R.id.new_incognito_window_menu_id,
                    R.string.menu_new_incognito_window);
        }

        // Move to other window
        if (MultiWindowUtils.isMultiInstanceApi31Enabled() && !DeviceInfo.isAutomotive()) {
            addItem(
                    modelList,
                    R.id.move_to_other_window_menu_id,
                    R.string.menu_move_to_other_window);
        }

        // Manage windows
        if (BraveMultiWindowUtils.isWindowManagerAvailable()) {
            // Remove the windows count placeholder.
            String manageWindows =
                    mContext.getString(R.string.menu_manage_all_windows, 0)
                            .replaceAll("\\s*\\(\\d+\\)$", "");

            modelList.add(buildItem(R.id.manage_all_windows_menu_id, manageWindows));
        }

        // Open History
        addItem(modelList, R.id.open_history_menu_id, R.string.menu_history);

        // Downloads
        addItem(modelList, R.id.downloads_menu_id, R.string.menu_downloads);

        // Bookmarks
        addItem(modelList, R.id.all_bookmarks_menu_id, R.string.menu_bookmarks);

        // Recent Tabs
        addItem(modelList, R.id.recent_tabs_menu_id, R.string.menu_recent_tabs);

        // Extensions
        if (shouldShowBraveExtensionsItem(isTablet())) {
            addItem(modelList, R.id.brave_extensions_menu_id, R.string.menu_extensions);
        }

        // Add Brave specific items (Wallet is handled by policy-controlled mechanism).
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_PLAYLIST)) {
            addItem(modelList, R.id.brave_playlist_id, R.string.brave_playlist);
            addItem(modelList, R.id.add_to_playlist_id, R.string.playlist_add_to_playlist);
        }
        addItem(modelList, R.id.default_browser_promo_menu_id, R.string.make_chrome_default);

        // Add policy-controlled items based on policy states, respecting their position
        for (PolicyControlledMenuItem item : getPolicyControlledMenuItems()) {
            // Check if item is disabled by policy (default to false/not disabled if not in map)
            boolean isDisabled = policyStates.getOrDefault(item.mMenuItemId, false);
            if (!isDisabled && item.mIsSupportedChecker.get()) {
                insertMenuItemBefore(
                        modelList,
                        buildItem(item.mMenuItemId, mContext.getString(item.mTitle)),
                        item.mInsertBeforeItemIds);
            }
        }

        addItem(modelList, R.id.exit_id, R.string.menu_exit);
        return modelList;
    }

    /**
     * Builds the complete list of page action items for the Customize menu settings screen.
     *
     * <p>This method creates a comprehensive list of all available page action menu items that
     * users can customize through the menu settings. Page actions are context-sensitive menu items
     * that operate on the current page, such as "Share", "Download Page", "Print", "Find in Page",
     * "Translate", etc., based on feature availability and current page context.
     *
     * <p><strong>Note on Icons:</strong> The returned menu items do not include drawable icons
     * because {@link android.graphics.drawable.Drawable} objects cannot be parceled across activity
     * boundaries. Instead, the settings screen uses {@link
     * CustomizeBraveMenu#getDrawableResFromMenuItemId(int)} to map menu item IDs to their
     * corresponding drawable resource IDs for display.
     *
     * @return a ModelList containing all customizable page action menu items with their IDs and
     *     titles
     */
    public MVCListAdapter.ModelList buildPageActionsModelList() {
        // Page Zoom
        final MVCListAdapter.ModelList modelList = new MVCListAdapter.ModelList();
        addItem(modelList, R.id.page_zoom_id, R.string.page_zoom_menu_title);
        // Share
        if (isTablet()) {
            addItem(modelList, R.id.share_menu_id, R.string.menu_share_page);
        }

        // Download Page
        addItem(modelList, R.id.download_page_id, R.string.menu_download_page);

        // Print
        addItem(modelList, R.id.print_id, R.string.menu_print);

        // Price Tracking enable
        addItem(
                modelList,
                R.id.enable_price_tracking_menu_id,
                R.string.enable_price_tracking_menu_item);

        // Price Tracking disable
        addItem(
                modelList,
                R.id.disable_price_tracking_menu_id,
                R.string.disable_price_tracking_menu_item);

        // Find in page
        addItem(modelList, R.id.find_in_page_id, R.string.menu_find_in_page);

        // Translate
        addItem(modelList, R.id.translate_id, R.string.menu_translate);

        // Shred
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SHRED)) {
            addItem(modelList, R.id.brave_shred_id, R.string.brave_menu_shred_text);
        }

        // Read aloud
        addItem(modelList, R.id.readaloud_menu_id, R.string.menu_listen_to_this_page);

        // Reader mode
        addItem(modelList, R.id.reader_mode_menu_id, R.string.show_reading_mode_text);

        // Open with…
        addItem(modelList, R.id.open_with_id, R.string.menu_open_with);

        // Universal Install
        if (WebappsUtils.isAddToHomeIntentSupported()) {
            addItem(
                    modelList,
                    R.id.universal_install,
                    isMergeInstallPwaAndCreateShortcutEnabled()
                            ? R.string.brave_menu_add_to_home_screen
                            : R.string.menu_install_create_shortcut);
        }

        // Auto Dark
        if (ChromeFeatureList.isEnabled(
                ChromeFeatureList.DARKEN_WEBSITES_CHECKBOX_IN_THEMES_SETTING)) {
            addItem(
                    modelList,
                    R.id.auto_dark_web_contents_id,
                    R.string.menu_auto_dark_web_contents);
        }

        // Paint Preview
        if (ChromeFeatures.PaintPreviewDemo.isEnabled()) {
            addItem(modelList, R.id.paint_preview_show_id, R.string.menu_paint_preview_show);
        }

        // Get Image Descriptions
        addItem(modelList, R.id.get_image_descriptions_id, R.string.menu_get_image_descriptions);

        // Listen to the Feed
        if (ChromeFeatureList.isEnabled(ChromeFeatureList.FEED_AUDIO_OVERVIEWS)) {
            addItem(modelList, R.id.listen_to_feed_id, R.string.menu_listen_to_feed);
        }

        return modelList;
    }

    /**
     * Adds an item with only its ID and title, as the Customize menu settings screen doesn't use
     * the rest.
     */
    private void addItem(MVCListAdapter.ModelList modelList, @IdRes int id, @StringRes int title) {
        modelList.add(buildItem(id, mContext.getString(title)));
    }

    private static MVCListAdapter.ListItem buildItem(@IdRes int id, String title) {
        return new MVCListAdapter.ListItem(
                AppMenuItemType.STANDARD,
                new PropertyModel.Builder(AppMenuItemProperties.ALL_KEYS)
                        .with(AppMenuItemProperties.MENU_ITEM_ID, id)
                        .with(AppMenuItemProperties.TITLE, title)
                        .build());
    }

    /**
     * Phones get their own Extensions item, as upstream's extensions menu entry points need the
     * tablet toolbar.
     */
    static boolean shouldShowBraveExtensionsItem(boolean isTablet) {
        return !isTablet && ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS);
    }

    static boolean isMergeInstallPwaAndCreateShortcutEnabled() {
        return ChromeFeatureList.isEnabled(
                BraveFeatureList.BRAVE_ANDROID_MERGE_INSTALL_PWA_AND_CREATE_SHORTCUT);
    }

    /** Same check as the app menu, where it's set when the menu is created. */
    private boolean isTablet() {
        return DeviceFormFactor.isNonMultiDisplayContextOnTablet(mContext);
    }
}
