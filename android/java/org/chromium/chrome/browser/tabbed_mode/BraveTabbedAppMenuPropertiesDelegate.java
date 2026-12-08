/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tabbed_mode;

import android.content.Context;
import android.content.res.Resources;
import android.content.res.TypedArray;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.TextPaint;
import android.text.TextUtils;
import android.util.SparseArray;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.TextView;

import androidx.annotation.NonNull;
import androidx.annotation.VisibleForTesting;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.core.content.ContextCompat;
import androidx.core.graphics.drawable.DrawableCompat;

import com.google.android.material.button.MaterialButton;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.DeviceInfo;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.NonNullObservableSupplier;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.brave.browser.extensions.BraveAndroidExtensions;
import org.chromium.brave.browser.extensions.BraveExtensionsMenuCoordinator;
import org.chromium.brave_vpn.mojom.BraveVpnConstants;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ActivityTabProvider;
import org.chromium.chrome.browser.BraveRewardsNativeWorker;
import org.chromium.chrome.browser.BraveRewardsPolicy;
import org.chromium.chrome.browser.app.appmenu.AppMenuIconRowFooter;
import org.chromium.chrome.browser.app.appmenu.AppMenuItemUtils;
import org.chromium.chrome.browser.app.appmenu.BraveExtensionsMenuItemViewBinder;
import org.chromium.chrome.browser.bookmarks.BookmarkModel;
import org.chromium.chrome.browser.brave_leo.BraveLeoPrefUtils;
import org.chromium.chrome.browser.brave_news.BraveNewsPolicy;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletPolicy;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.homepage.HomepageManager;
import org.chromium.chrome.browser.hub.HubManager;
import org.chromium.chrome.browser.incognito.IncognitoUtils;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthController;
import org.chromium.chrome.browser.layouts.LayoutStateProvider;
import org.chromium.chrome.browser.multiwindow.BraveMultiWindowUtils;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcher;
import org.chromium.chrome.browser.multiwindow.MultiWindowUtils;
import org.chromium.chrome.browser.open_in_app.OpenInAppMenuItemProvider;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.readaloud.ReadAloudController;
import org.chromium.chrome.browser.recent_tabs.RecentlyClosedEntriesManager;
import org.chromium.chrome.browser.set_default_browser.BraveSetDefaultBrowserUtils;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.toolbar.ToolbarManager;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.toolbar.menu_button.BraveMenuButtonCoordinator;
import org.chromium.chrome.browser.toolbar.top.BraveToolbarLayoutImpl;
import org.chromium.chrome.browser.ui.appmenu.AppMenuDelegate;
import org.chromium.chrome.browser.ui.appmenu.AppMenuHandler;
import org.chromium.chrome.browser.ui.appmenu.AppMenuHandler.AppMenuItemType;
import org.chromium.chrome.browser.ui.appmenu.AppMenuItemProperties;
import org.chromium.chrome.browser.ui.bottombar.BottomBarConfigUtils;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.side_ui.SideUiStateProvider;
import org.chromium.chrome.browser.util.BrowserUiUtils;
import org.chromium.chrome.browser.vpn.BraveVpnPolicy;
import org.chromium.chrome.browser.vpn.utils.BraveVpnPrefUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnProfileUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnUtils;
import org.chromium.components.browser_ui.accessibility.PageZoomManager;
import org.chromium.components.embedder_support.util.UrlConstants;
import org.chromium.components.embedder_support.util.UrlUtilities;
import org.chromium.components.webapps.WebappsUtils;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.modaldialog.ModalDialogManager;
import org.chromium.ui.modelutil.LayoutViewBuilder;
import org.chromium.ui.modelutil.MVCListAdapter;
import org.chromium.ui.modelutil.ModelListAdapter;
import org.chromium.ui.modelutil.PropertyModel;
import org.chromium.url.GURL;

import java.util.Arrays;
import java.util.HashMap;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;
import java.util.function.BiFunction;
import java.util.function.BooleanSupplier;
import java.util.function.Supplier;

/** Brave's extension for TabbedAppMenuPropertiesDelegate */
@NullMarked
public class BraveTabbedAppMenuPropertiesDelegate extends TabbedAppMenuPropertiesDelegate {
    // The menu's ListView needs contiguous view types, so this follows upstream's last one.
    private static final int BRAVE_EXTENSIONS_ITEM = TabbedAppMenuItemType.NEW_INCOGNITO + 1;
    private static final String BRAVE_SCHEME = "brave";
    public static final String EXTENSION_ACTION_ID_BUNDLE_KEY = "extension_action_id";

    private final AppMenuDelegate mBraveAppMenuDelegate;
    private final Context mBraveContext;
    // Not a model key: the menu recycles item views across models and compares their keys, so
    // every standard item must have the same ones.
    private final IdentityHashMap<PropertyModel, String> mPinnedExtensionActionIds =
            new IdentityHashMap<>();
    private @Nullable BraveExtensionsMenuCoordinator mPinnedExtensionsCoordinator;
    private boolean mJunitIsTesting;

    /**
     * Represents a menu item that can be controlled by policy.
     *
     * <p>To add a new policy-controlled menu item, add a new entry to {@link
     * #getPolicyControlledMenuItems()} with:
     *
     * <ul>
     *   <li>menuItemId: The resource ID of the menu item (e.g., R.id.brave_news_id)
     *   <li>itemBuilder: Method reference to build the menu item (e.g., this::buildBraveNewsItem)
     *   <li>isSupportedChecker: Lambda to check if feature is supported (e.g., () -> true)
     *   <li>isDisabledByPolicyChecker: Lambda to check policy state (e.g., () ->
     *       BraveNewsPolicy.isDisabledByPolicy(profile))
     *   <li>insertBeforeItemIds: List of menu item IDs to try inserting before
     * </ul>
     *
     * <p>The item will automatically be hidden/shown in the app menu based on policy ({@link
     * #updateMenuItemsBasedOnPolicy}) and hidden/shown in the settings screen menu based on policy
     * ({@link #buildMainMenuModelList}).
     */
    private static class PolicyControlledMenuItem {
        final int mMenuItemId;
        final Supplier<MVCListAdapter.ListItem> mItemBuilder;
        final Supplier<Boolean> mIsSupportedChecker;
        final Supplier<Boolean> mIsDisabledByPolicyChecker;
        final List<Integer> mInsertBeforeItemIds;

        PolicyControlledMenuItem(
                int menuItemId,
                Supplier<MVCListAdapter.ListItem> itemBuilder,
                Supplier<Boolean> isSupportedChecker,
                Supplier<Boolean> isDisabledByPolicyChecker,
                List<Integer> insertBeforeItemIds) {
            mMenuItemId = menuItemId;
            mItemBuilder = itemBuilder;
            mIsSupportedChecker = isSupportedChecker;
            mIsDisabledByPolicyChecker = isDisabledByPolicyChecker;
            mInsertBeforeItemIds = insertBeforeItemIds;
        }
    }

    /**
     * Configuration list of all policy-controlled menu items. To add a new feature, simply add an
     * entry here.
     */
    private List<PolicyControlledMenuItem> getPolicyControlledMenuItems() {
        return Arrays.asList(
                new PolicyControlledMenuItem(
                        R.id.brave_wallet_id,
                        this::buildBraveWalletItem,
                        () -> true,
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return tab != null
                                    && BraveWalletPolicy.isDisabledByPolicy(tab.getProfile());
                        },
                        Arrays.asList(R.id.brave_leo_id, R.id.all_bookmarks_menu_id)),
                new PolicyControlledMenuItem(
                        R.id.brave_leo_id,
                        this::buildBraveLeoItem,
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return BraveLeoPrefUtils.isLeoEnabled()
                                    && (tab == null || !tab.isIncognito());
                        },
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return tab != null
                                    && BraveLeoPrefUtils.isLeoDisabledByPolicy(tab.getProfile());
                        },
                        Arrays.asList(
                                R.id.recent_tabs_menu_id,
                                R.id.page_zoom_id,
                                R.id.find_in_page_id,
                                R.id.default_browser_promo_menu_id)),
                new PolicyControlledMenuItem(
                        R.id.brave_rewards_id,
                        this::buildBraveRewardsItem,
                        () -> {
                            // Native methods are not available in unit tests (Robolectric)
                            if (mJunitIsTesting) {
                                return false;
                            }
                            BraveRewardsNativeWorker worker =
                                    BraveRewardsNativeWorker.getInstance();
                            return worker != null && worker.isSupported();
                        },
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return tab != null
                                    && BraveRewardsPolicy.isDisabledByPolicy(tab.getProfile());
                        },
                        Arrays.asList(
                                R.id.brave_news_id,
                                CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID,
                                R.id.exit_id)),
                new PolicyControlledMenuItem(
                        R.id.brave_news_id,
                        this::buildBraveNewsItem,
                        () -> true,
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return tab != null
                                    && BraveNewsPolicy.isDisabledByPolicy(tab.getProfile());
                        },
                        Arrays.asList(CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID, R.id.exit_id)),
                // VPN feature checks call native code, so assume supported in JUnit tests
                new PolicyControlledMenuItem(
                        R.id.request_brave_vpn_id,
                        this::buildBraveVpnItem,
                        () -> mJunitIsTesting || BraveVpnUtils.isVpnFeatureSupported(mBraveContext),
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return tab != null
                                    && BraveVpnPolicy.isDisabledByPolicy(tab.getProfile());
                        },
                        Arrays.asList(CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID, R.id.exit_id)),
                // VPN location requires actual subscription/region data, don't assume in tests
                new PolicyControlledMenuItem(
                        R.id.request_vpn_location_id,
                        this::buildBraveVpnLocationIconItem,
                        () ->
                                !mJunitIsTesting
                                        && BraveVpnUtils.isVpnFeatureSupported(mBraveContext)
                                        && BraveVpnPrefUtils.isSubscriptionPurchase()
                                        && !TextUtils.isEmpty(BraveVpnPrefUtils.getRegionIsoCode()),
                        () -> {
                            Tab tab = mActivityTabProvider.get();
                            return tab != null
                                    && BraveVpnPolicy.isDisabledByPolicy(tab.getProfile());
                        },
                        Arrays.asList(CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID, R.id.exit_id)));
    }

    public BraveTabbedAppMenuPropertiesDelegate(
            Context context,
            ActivityTabProvider activityTabProvider,
            MultiWindowModeStateDispatcher multiWindowModeStateDispatcher,
            TabModelSelector tabModelSelector,
            ToolbarManager toolbarManager,
            View decorView,
            AppMenuDelegate appMenuDelegate,
            OneshotSupplier<LayoutStateProvider> layoutStateProvider,
            NullableObservableSupplier<BookmarkModel> bookmarkModelSupplier,
            ModalDialogManager modalDialogManager,
            SnackbarManager snackbarManager,
            @NonNull
                    OneshotSupplier<IncognitoReauthController>
                            incognitoReauthControllerOneshotSupplier,
            MonotonicObservableSupplier<ReadAloudController> readAloudControllerSupplier,
            PageZoomManager pageZoomManager,
            OneshotSupplier<HubManager> hubManagerSupplier,
            @Nullable OpenInAppMenuItemProvider openInAppMenuItemProvider,
            Supplier<@Nullable RecentlyClosedEntriesManager> recentlyClosedEntriesManagerSupplier,
            Supplier<@Nullable SideUiStateProvider> sideUiStateProviderSupplier,
            NonNullObservableSupplier<Boolean> xrSpaceModeObservableSupplier,
            BooleanSupplier canActivateTabLayoutToggleMenu) {
        super(
                context,
                activityTabProvider,
                multiWindowModeStateDispatcher,
                tabModelSelector,
                toolbarManager,
                decorView,
                appMenuDelegate,
                layoutStateProvider,
                bookmarkModelSupplier,
                modalDialogManager,
                snackbarManager,
                incognitoReauthControllerOneshotSupplier,
                readAloudControllerSupplier,
                pageZoomManager,
                hubManagerSupplier,
                openInAppMenuItemProvider,
                recentlyClosedEntriesManagerSupplier,
                sideUiStateProviderSupplier,
                xrSpaceModeObservableSupplier,
                canActivateTabLayoutToggleMenu);

        mBraveAppMenuDelegate = appMenuDelegate;
        mBraveContext = context;
    }

    /**
     * Checks if a menu item is present in the menu list.
     *
     * @param modelList The menu model list to search
     * @param menuItemId The menu item ID to look for
     * @return true if the item is present, false otherwise
     */
    private boolean isMenuItemPresent(MVCListAdapter.ModelList modelList, int menuItemId) {
        for (int i = 0; i < modelList.size(); i++) {
            MVCListAdapter.ListItem item = modelList.get(i);
            if (item.model.get(AppMenuItemProperties.MENU_ITEM_ID) == menuItemId) {
                return true;
            }
        }
        return false;
    }

    /**
     * Removes a menu item by ID from the menu list.
     *
     * @param modelList The menu model list to modify
     * @param menuItemId The menu item ID to remove
     */
    private void removeMenuItemById(MVCListAdapter.ModelList modelList, int menuItemId) {
        for (int i = 0; i < modelList.size(); i++) {
            MVCListAdapter.ListItem item = modelList.get(i);
            if (item.model.get(AppMenuItemProperties.MENU_ITEM_ID) == menuItemId) {
                modelList.removeAt(i);
                break;
            }
        }
    }

    /**
     * Inserts a menu item before the first matching item in the menu list.
     *
     * @param modelList The menu model list to modify
     * @param itemToInsert The menu item to insert
     * @param beforeItemIds List of menu item IDs to try inserting before (priority order - first ID
     *     in the list that exists in the menu wins)
     */
    private void insertMenuItemBefore(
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
     * Updates menu items based on cached policy states for all configured policy-controlled items.
     * Policy values are cached in BraveActivity.onResumeWithNative() and read synchronously here.
     *
     * @param modelList The menu model list to update
     */
    private void updateMenuItemsBasedOnPolicy(MVCListAdapter.ModelList modelList) {
        for (PolicyControlledMenuItem item : getPolicyControlledMenuItems()) {
            boolean isDisabled = item.mIsDisabledByPolicyChecker.get();
            if (isDisabled) {
                // Policy disables the feature - remove item if present
                removeMenuItemById(modelList, item.mMenuItemId);
            } else {
                // Policy allows the feature - add item if not present and supported
                if (!isMenuItemPresent(modelList, item.mMenuItemId)) {
                    if (item.mIsSupportedChecker.get()) {
                        insertMenuItemBefore(
                                modelList, item.mItemBuilder.get(), item.mInsertBeforeItemIds);
                    }
                }
            }
        }
    }

    private void onFooterViewInflated(AppMenuHandler appMenuHandler, View view) {
        // If it's still null, just hide the whole view
        if (mBookmarkModelSupplier.get() == null) {
            if (view != null) {
                view.setVisibility(View.GONE);
            }
            // Normally it should not happen
            assert false;
            return;
        }

        if (view instanceof AppMenuIconRowFooter) {
            ((AppMenuIconRowFooter) view)
                    .initialize(
                            appMenuHandler,
                            mBookmarkModelSupplier.get(),
                            mActivityTabProvider.get(),
                            mBraveAppMenuDelegate);
        }

        // Hide the bookmark button when the controls at the bottom already carry one - Brave's
        // bottom toolbar with the address bar on top, or the bottom bar, which always has one.
        boolean hasBookmarkButtonAtBottom =
                (BottomToolbarConfiguration.isBraveBottomControlsEnabled()
                                && BottomToolbarConfiguration.isToolbarTopAnchored())
                        || BottomBarConfigUtils.isBottomBarEnabled(mBraveContext);
        View bookmarkWrapper = view.findViewById(R.id.button_wrapper_bookmark);
        MaterialButton bookmarkButton = view.findViewById(R.id.bookmark_this_page_id);
        if (bookmarkButton != null && hasBookmarkButtonAtBottom) {
            if (bookmarkWrapper != null) bookmarkWrapper.setVisibility(View.GONE);
        }

        boolean showForwardButton = BottomToolbarConfiguration.isToolbarTopAnchored();
        View forwardWrapper = view.findViewById(R.id.button_wrapper_forward);
        MaterialButton forwardButton = view.findViewById(R.id.forward_menu_id);
        if (forwardButton != null) {
            showForwardButton = showForwardButton || forwardButton.isEnabled();
            if (forwardWrapper != null) {
                forwardWrapper.setVisibility(showForwardButton ? View.VISIBLE : View.GONE);
            }
        }

        View shareWrapper = view.findViewById(R.id.button_wrapper_share);
        MaterialButton shareButton = view.findViewById(R.id.share_menu_id);
        boolean showShareButton =
                BottomToolbarConfiguration.isToolbarTopAnchored() || !showForwardButton;
        if (shareButton != null) {
            Tab currentTab = mActivityTabProvider.get();
            if (currentTab != null && UrlUtilities.isNtpUrl(currentTab.getUrl().getSpec())) {
                shareButton.setEnabled(false);
            }
            if (shareWrapper != null) {
                shareWrapper.setVisibility(showShareButton ? View.VISIBLE : View.GONE);
            }
        }

        View homeWrapper = view.findViewById(R.id.button_wrapper_home);
        MaterialButton homeButton = view.findViewById(R.id.home_menu_id);
        if (homeButton != null && HomepageManager.getInstance() != null) {
            boolean showHome =
                    BottomToolbarConfiguration.isToolbarBottomAnchored()
                            && HomepageManager.getInstance().isHomepageEnabled();
            if (homeWrapper != null) {
                homeWrapper.setVisibility(showHome ? View.VISIBLE : View.GONE);
            }
        }
    }

    @Override
    public @Nullable View buildFooterView(AppMenuHandler appMenuHandler) {
        if (isMenuButtonAtBottom() && shouldShowPageMenu()) {
            View footer =
                    LayoutInflater.from(mBraveContext).inflate(R.layout.icon_row_menu_footer, null);

            this.onFooterViewInflated(appMenuHandler, footer);

            return footer;
        }
        return null;
    }

    /**
     * Whether the app menu opens from the bottom of the screen. The icon row then moves from the
     * top of the menu into a footer at its bottom, next to the button that opened it.
     */
    private boolean isMenuButtonAtBottom() {
        return BraveMenuButtonCoordinator.isMenuFromBottom() || isMenuButtonInBottomBar();
    }

    /** Whether the app menu button is the one upstream's bottom bar holds. */
    private boolean isMenuButtonInBottomBar() {
        return BottomBarConfigUtils.isBottomBarEnabled(mBraveContext)
                && BottomBarConfigUtils.shouldIncludeAppMenuButton();
    }

    private void maybeReplaceIcons(MVCListAdapter.ModelList modelList) {
        if (!shouldShowIconBeforeItem()) return;

        for (int i = 0; i < modelList.size(); ++i) {
            MVCListAdapter.ListItem item = modelList.get(i);
            Integer itemId = item.model.get(AppMenuItemProperties.MENU_ITEM_ID);
            if (itemId == null) continue;

            if (itemId == R.id.all_bookmarks_menu_id) {
                item.model.set(
                        AppMenuItemProperties.ICON,
                        AppCompatResources.getDrawable(
                                mBraveContext, R.drawable.ic_product_bookmarks));
            } else if (itemId == R.id.recent_tabs_menu_id) {
                item.model.set(
                        AppMenuItemProperties.ICON,
                        AppCompatResources.getDrawable(
                                mBraveContext, R.drawable.ic_browser_mobile_tabs));
            } else if (itemId == R.id.open_history_menu_id) {
                item.model.set(
                        AppMenuItemProperties.ICON,
                        AppCompatResources.getDrawable(mBraveContext, R.drawable.ic_history));
            } else if (itemId == R.id.downloads_menu_id) {
                item.model.set(
                        AppMenuItemProperties.ICON,
                        AppCompatResources.getDrawable(mBraveContext, R.drawable.ic_download));
            } else if (itemId == R.id.preferences_id) {
                item.model.set(
                        AppMenuItemProperties.ICON,
                        AppCompatResources.getDrawable(mBraveContext, R.drawable.ic_settings));
            } else if (itemId == R.id.download_page_id) {
                item.model.set(
                        AppMenuItemProperties.ICON,
                        AppCompatResources.getDrawable(
                                mBraveContext, R.drawable.ic_arrow_circle_down));
            }
        }
    }

    @Override
    protected MVCListAdapter.ListItem buildAddToHomescreenListItem(
            Tab currentTab, boolean showIcon) {
        MVCListAdapter.ListItem item = super.buildAddToHomescreenListItem(currentTab, showIcon);
        if (!isMergeInstallPwaAndCreateShortcutEnabled()) return item;

        // Keep the disabled styling upstream applies while a WebAPK install is pending.
        CharSequence oldTitle = item.model.get(AppMenuItemProperties.TITLE);
        SpannableString title =
                new SpannableString(mContext.getString(R.string.brave_menu_add_to_home_screen));
        if (oldTitle instanceof Spanned spanned) {
            for (Object span : spanned.getSpans(0, spanned.length(), Object.class)) {
                title.setSpan(span, 0, title.length(), spanned.getSpanFlags(span));
            }
        }
        item.model.set(AppMenuItemProperties.TITLE, title);

        if (showIcon) {
            item.model.set(
                    AppMenuItemProperties.ICON,
                    AppCompatResources.getDrawable(mBraveContext, R.drawable.ic_smartphone_home));
        }
        return item;
    }

    @Override
    protected MVCListAdapter.@Nullable ListItem maybeBuildRequestDesktopSiteListItem(
            @Nullable Tab currentTab, boolean isNativePage, boolean showIcon) {
        // The store always gets a desktop User-Agent so that it offers installs.
        WebContents webContents = currentTab != null ? currentTab.getWebContents() : null;
        GURL url = webContents != null ? webContents.getLastCommittedUrl() : null;
        if (url != null
                && url.getOrigin().getSpec().equals(UrlConstants.CHROME_WEBSTORE_URL)
                && BraveAndroidExtensions.areAllowed()) {
            return null;
        }
        return super.maybeBuildRequestDesktopSiteListItem(currentTab, isNativePage, showIcon);
    }

    private static boolean isMergeInstallPwaAndCreateShortcutEnabled() {
        return ChromeFeatureList.isEnabled(
                BraveFeatureList.BRAVE_ANDROID_MERGE_INSTALL_PWA_AND_CREATE_SHORTCUT);
    }

    @Override
    public boolean shouldShowNewWindow() {
        return BraveMultiWindowUtils.shouldEnableMultiWindows() && super.shouldShowNewWindow();
    }

    @Override
    protected boolean shouldShowMoveToOtherWindow() {
        return BraveMultiWindowUtils.shouldEnableMultiWindows()
                && super.shouldShowMoveToOtherWindow();
    }

    @Override
    protected boolean shouldShowPageInfoItem() {
        if (!super.shouldShowPageInfoItem()) {
            return false;
        }

        // Show the page info item only when the address bar has no
        // page info button.
        return BrowserUiUtils.isPageInfoMovedToAppMenu(mContext);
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
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.new_tab_menu_id,
                                R.string.menu_new_tab,
                                0,
                                isMenuIconAtStart())));

        // New Incognito Tab
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.new_incognito_tab_menu_id,
                                R.string.menu_new_incognito_tab,
                                0,
                                isMenuIconAtStart())));

        // Add to Group - omitted from the Customize menu when the "Enable tab groups" master
        // switch is off, so it is not offered as a customizable item.
        if (ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, true)) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.add_to_group_menu_id,
                                    R.string.menu_add_tab_to_group,
                                    0,
                                    isMenuIconAtStart())));
        }

        // New Window
        if (!DeviceInfo.isAutomotive()) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.new_window_menu_id,
                                    R.string.menu_new_window,
                                    0,
                                    isMenuIconAtStart())));
        }

        // New Incognito Window
        if (IncognitoUtils.shouldOpenIncognitoAsWindow() && !DeviceInfo.isAutomotive()) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.new_incognito_window_menu_id,
                                    R.string.menu_new_incognito_window,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Move to other window
        if (MultiWindowUtils.isMultiInstanceApi31Enabled() && !DeviceInfo.isAutomotive()) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.move_to_other_window_menu_id,
                                    R.string.menu_move_to_other_window,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Manage windows
        if (BraveMultiWindowUtils.isWindowManagerAvailable()) {
            // Remove the windows count placeholder.
            String manageWindows =
                    mContext.getString(R.string.menu_manage_all_windows, 0)
                            .replaceAll("\\s*\\(\\d+\\)$", "");

            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildBaseModelForTextItem(
                                            mAppMenuItemTheme,
                                            R.id.manage_all_windows_menu_id,
                                            isMenuIconAtStart())
                                    .with(AppMenuItemProperties.TITLE, manageWindows)
                                    .build()));
        }

        // Open History
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.open_history_menu_id,
                                R.string.menu_history,
                                0,
                                isMenuIconAtStart())));

        // Downloads
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.downloads_menu_id,
                                R.string.menu_downloads,
                                0,
                                isMenuIconAtStart())));

        // Bookmarks
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.all_bookmarks_menu_id,
                                R.string.menu_bookmarks,
                                0,
                                isMenuIconAtStart())));

        // Recent Tabs
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.recent_tabs_menu_id,
                                R.string.menu_recent_tabs,
                                0,
                                isMenuIconAtStart())));

        // Extensions
        if (shouldShowBraveExtensionsItem()) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.brave_extensions_menu_id,
                                    R.string.menu_extensions,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Add Brave specific items (Wallet is handled by policy-controlled mechanism).
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_PLAYLIST)) {
            modelList.add(buildBravePlaylistItem());
            modelList.add(buildBraveAddToPlaylistItem());
        }
        modelList.add(buildDefaultBrowserItem());

        // Add policy-controlled items based on policy states, respecting their position
        for (PolicyControlledMenuItem item : getPolicyControlledMenuItems()) {
            // Check if item is disabled by policy (default to false/not disabled if not in map)
            boolean isDisabled = policyStates.getOrDefault(item.mMenuItemId, false);
            if (!isDisabled && item.mIsSupportedChecker.get()) {
                insertMenuItemBefore(modelList, item.mItemBuilder.get(), item.mInsertBeforeItemIds);
            }
        }

        modelList.add(buildExitItem());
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
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.page_zoom_id,
                                R.string.page_zoom_menu_title,
                                0,
                                isMenuIconAtStart())));
        // Share
        if (mIsTablet) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.share_menu_id,
                                    R.string.menu_share_page,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Download Page
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.download_page_id,
                                R.string.menu_download_page,
                                0,
                                isMenuIconAtStart())));

        // Print
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.print_id,
                                R.string.menu_print,
                                0,
                                isMenuIconAtStart())));

        // Price Tracking enable
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.enable_price_tracking_menu_id,
                                R.string.enable_price_tracking_menu_item,
                                0,
                                isMenuIconAtStart())));

        // Price Tracking disable
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.disable_price_tracking_menu_id,
                                R.string.disable_price_tracking_menu_item,
                                0,
                                isMenuIconAtStart())));

        // Find in page
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.find_in_page_id,
                                R.string.menu_find_in_page,
                                0,
                                isMenuIconAtStart())));

        // Translate
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.translate_id,
                                R.string.menu_translate,
                                0,
                                isMenuIconAtStart())));

        // Shred
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SHRED)) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.brave_shred_id,
                                    R.string.brave_menu_shred_text,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Read aloud
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.readaloud_menu_id,
                                R.string.menu_listen_to_this_page,
                                0,
                                isMenuIconAtStart())));

        // Reader mode
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.reader_mode_menu_id,
                                R.string.show_reading_mode_text,
                                0,
                                isMenuIconAtStart())));

        // Open with…
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.open_with_id,
                                R.string.menu_open_with,
                                0,
                                isMenuIconAtStart())));

        // Universal Install
        if (WebappsUtils.isAddToHomeIntentSupported()) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.universal_install,
                                    isMergeInstallPwaAndCreateShortcutEnabled()
                                            ? R.string.brave_menu_add_to_home_screen
                                            : R.string.menu_install_create_shortcut,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Auto Dark
        if (ChromeFeatureList.isEnabled(
                ChromeFeatureList.DARKEN_WEBSITES_CHECKBOX_IN_THEMES_SETTING)) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.auto_dark_web_contents_id,
                                    R.string.menu_auto_dark_web_contents,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Paint Preview
        if (ChromeFeatureList.sPaintPreviewDemo.isEnabled()) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.paint_preview_show_id,
                                    R.string.menu_paint_preview_show,
                                    0,
                                    isMenuIconAtStart())));
        }

        // Get Image Descriptions
        modelList.add(
                new MVCListAdapter.ListItem(
                        AppMenuHandler.AppMenuItemType.STANDARD,
                        AppMenuItemUtils.buildModelForStandardMenuItem(
                                mContext,
                                mAppMenuItemTheme,
                                R.id.get_image_descriptions_id,
                                R.string.menu_get_image_descriptions,
                                0,
                                isMenuIconAtStart())));

        // Listen to the Feed
        if (ChromeFeatureList.isEnabled(ChromeFeatureList.FEED_AUDIO_OVERVIEWS)) {
            modelList.add(
                    new MVCListAdapter.ListItem(
                            AppMenuHandler.AppMenuItemType.STANDARD,
                            AppMenuItemUtils.buildModelForStandardMenuItem(
                                    mContext,
                                    mAppMenuItemTheme,
                                    R.id.listen_to_feed_id,
                                    R.string.menu_listen_to_feed,
                                    0,
                                    isMenuIconAtStart())));
        }

        return modelList;
    }

    @Override
    public MVCListAdapter.ModelList buildMenuModelList() {
        MVCListAdapter.ModelList modelList = super.buildMenuModelList();
        mPinnedExtensionActionIds.clear();

        int menuGroup = getMenuGroup();
        if (menuGroup == MenuGroup.PAGE_MENU) {
            // Build menu without policy-controlled items initially (safer default)
            // Policy-controlled items will be added/removed asynchronously based on policy checks
            populateBravePageModeMenu(modelList);
            // Check policies and update menu dynamically for all configured policy-controlled items
            updateMenuItemsBasedOnPolicy(modelList);
        }

        // When the "Enable tab groups" master switch is off, remove every tab group creation entry
        // point from the app menu (both the page menu and the tab switcher overview menu).
        if (!ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, true)) {
            maybeRemoveMenuItems(
                    modelList,
                    R.id.add_to_group_menu_id,
                    R.id.tab_groups_parent_menu_id,
                    R.id.new_tab_group_menu_id);
        }

        // Apply Brave icons.
        maybeReplaceIcons(modelList);

        // Customize menu item visibility.
        CustomizeBraveMenu.applyCustomization(mContext.getResources(), modelList);

        fitPinnedExtensionTitles(modelList);

        return modelList;
    }

    private void populateBravePageModeMenu(MVCListAdapter.ModelList modelList) {
        // Remove items that we don't use in Brave.
        maybeRemoveMenuItems(
                modelList,
                R.id.quick_delete_menu_id,
                R.id.quick_delete_divider_line_id,
                R.id.ntp_customization_id,
                R.id.help_id);
        if (!mIsTablet) {
            maybeRemoveMenuItems(modelList, R.id.share_menu_id);
        }
        putShareIconIntoIconRow(modelList);

        // Shred
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_SHRED)) {
            Tab tab = mActivityTabProvider.get();
            if (tab != null && !tab.isIncognito() && tab.getWebContents() != null) {
                GURL lastCommittedUrl = tab.getWebContents().getLastCommittedUrl();
                if (!lastCommittedUrl.getScheme().equals(UrlConstants.CHROME_SCHEME)
                        && !lastCommittedUrl
                                .getScheme()
                                .equals(UrlConstants.CHROME_NATIVE_SCHEME)) {
                    addMenuItemAfter(
                            modelList,
                            buildBraveShredItem(),
                            Arrays.asList(R.id.request_desktop_site_id));
                }
            }
        }

        if (shouldShowBraveExtensionsItem()) {
            // Recent tabs is followed by a divider, so adding another one before the item wraps it
            // into its own section.
            List<Integer> previousItemIds =
                    Arrays.asList(R.id.recent_tabs_menu_id, R.id.all_bookmarks_menu_id);
            addMenuItemAfter(modelList, buildBraveExtensionsItem(), previousItemIds);
            addMenuItemAfter(
                    modelList,
                    new MVCListAdapter.ListItem(
                            AppMenuItemType.DIVIDER,
                            AppMenuItemUtils.buildModelForDivider(R.id.divider_line_id)),
                    previousItemIds);
            addPinnedExtensionItems(modelList);
        }

        // Add Brave specific items (Wallet is handled by policy-controlled mechanism).
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_PLAYLIST)
                && ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.PREF_ENABLE_PLAYLIST, true)) {
            addMenuItemAfter(
                    modelList,
                    buildBravePlaylistItem(),
                    Arrays.asList(R.id.brave_wallet_id, R.id.all_bookmarks_menu_id));
        }
        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_PLAYLIST)
                && ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.PREF_ENABLE_PLAYLIST, true)
                && !ChromeSharedPreferences.getInstance()
                        .readBoolean(BravePreferenceKeys.PREF_ADD_TO_PLAYLIST_BUTTON, true)
                && BraveToolbarLayoutImpl.mShouldShowPlaylistMenu) {
            addMenuItemAfter(
                    modelList,
                    buildBraveAddToPlaylistItem(),
                    Arrays.asList(
                            R.id.brave_playlist_id,
                            R.id.brave_wallet_id,
                            R.id.all_bookmarks_menu_id));
        }
        // Policy-controlled items (Leo, Rewards, News, VPN) are handled by
        // updateMenuItemsBasedOnPolicy() - they are not added here to avoid showing them
        // if policy disables them
        modelList.add(buildCustomMenuItem());
        modelList.add(buildExitItem());
    }

    /**
     * Puts Brave's share icon into the app menu icon row.
     *
     * <p>The row renders five icons at most. Forward is the navigation icon Brave keeps, as back is
     * already served by the system back gesture.
     */
    private void putShareIconIntoIconRow(MVCListAdapter.ModelList modelList) {
        for (int i = 0; i < modelList.size(); ++i) {
            Integer itemId = modelList.get(i).model.get(AppMenuItemProperties.MENU_ITEM_ID);
            if (itemId == null || itemId != R.id.icon_row_menu_id) continue;

            MVCListAdapter.ModelList icons =
                    modelList.get(i).model.get(AppMenuItemProperties.ADDITIONAL_ICONS);
            maybeRemoveMenuItems(icons, R.id.back_menu_id);

            PropertyModel shareIcon =
                    AppMenuItemUtils.buildModelForIcon(
                            mContext,
                            R.id.share_menu_id,
                            R.string.share,
                            R.string.share,
                            R.drawable.ic_share_white_24dp);
            Tab currentTab = mActivityTabProvider.get();
            shareIcon.set(
                    AppMenuItemProperties.ENABLED,
                    currentTab != null && !UrlUtilities.isNtpUrl(currentTab.getUrl().getSpec()));
            // Keep reload last, as upstream does.
            icons.add(icons.size() - 1, new MVCListAdapter.ListItem(0, shareIcon));
            return;
        }

        assert !shouldShowIconRow() : "No icon row found in the app menu.";
    }

    private void maybeRemoveMenuItems(MVCListAdapter.ModelList modelList, int... itemIds) {
        for (int itemId : itemIds) {
            for (int i = 0; i < modelList.size(); ++i) {
                MVCListAdapter.ListItem item = modelList.get(i);
                if (item.model.get(AppMenuItemProperties.MENU_ITEM_ID) == itemId) {
                    modelList.removeAt(i);
                    break;
                }
            }
        }
    }

    /**
     * Adds a new menu item after the last item with an ID in the previousItemIds list.
     *
     * @param modelList The model list to which the item will be added.
     * @param itemToAdd The item to add to the model list.
     * @param previousItemIds A list of IDs of items that should precede the new item.
     */
    private void addMenuItemAfter(
            MVCListAdapter.ModelList modelList,
            MVCListAdapter.ListItem itemToAdd,
            List<Integer> previousItemIds) {
        for (int i = modelList.size() - 1; i >= 0; i--) {
            MVCListAdapter.ListItem item = modelList.get(i);
            if (previousItemIds.contains(item.model.get(AppMenuItemProperties.MENU_ITEM_ID))) {
                modelList.add(i + 1, itemToAdd);
                return;
            }
        }
        // If the previous item is not found, just add it to the end.
        modelList.add(itemToAdd);
    }

    @Override
    public boolean shouldShowIconRow() {
        if (isMenuButtonAtBottom()) {
            return false;
        }

        return super.shouldShowIconRow();
    }

    /**
     * Shows the upstream default browser menu item whenever Brave is not the default browser,
     * instead of following the upstream promo state and its feature flag.
     */
    @Override
    protected boolean shouldShowDefaultBrowserPromo() {
        return !BraveSetDefaultBrowserUtils.isBraveSetAsDefaultBrowser(mBraveContext);
    }

    private MVCListAdapter.ListItem buildDefaultBrowserItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.default_browser_promo_menu_id,
                        R.string.make_chrome_default,
                        0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildCustomMenuItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        CustomizeBraveMenu.BRAVE_CUSTOMIZE_ITEM_ID,
                        R.string.customize_menu_title,
                        shouldShowIconBeforeItem()
                                ? org.chromium.brave.browser.customize_menu.R.drawable
                                        .ic_window_screwdriver
                                : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildExitItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.exit_id,
                        R.string.menu_exit,
                        shouldShowIconBeforeItem() ? R.drawable.ic_outside : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveRewardsItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.brave_rewards_id,
                        R.string.menu_brave_rewards,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_bat_outline : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveWalletItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.brave_wallet_id,
                        R.string.menu_brave_wallet,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_brave_wallet : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBravePlaylistItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.brave_playlist_id,
                        R.string.brave_playlist,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_playlist : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveAddToPlaylistItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.add_to_playlist_id,
                        R.string.playlist_add_to_playlist,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_playlist_add : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveNewsItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.brave_news_id,
                        R.string.brave_news_title,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_brave_news : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveLeoItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.brave_leo_id,
                        R.string.menu_brave_leo,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_brave_leo : 0,
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveShredItem() {
        return new MVCListAdapter.ListItem(
                AppMenuHandler.AppMenuItemType.STANDARD,
                AppMenuItemUtils.buildModelForStandardMenuItem(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.brave_shred_id,
                        R.string.brave_menu_shred_text,
                        shouldShowIconBeforeItem() ? R.drawable.ic_shred_data : 0,
                        isMenuIconAtStart()));
    }

    /**
     * Phones get their own Extensions item, as upstream's extensions menu entry points need the
     * tablet toolbar.
     */
    private boolean shouldShowBraveExtensionsItem() {
        return !mIsTablet && ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS);
    }

    private MVCListAdapter.ListItem buildBraveExtensionsItem() {
        PropertyModel model =
                AppMenuItemUtils.populateBaseModelForTextItem(
                                new PropertyModel.Builder(
                                        BraveExtensionsMenuItemViewBinder.ALL_KEYS),
                                mAppMenuItemTheme,
                                R.id.brave_extensions_menu_id,
                                isMenuIconAtStart())
                        .with(
                                AppMenuItemProperties.TITLE,
                                mContext.getString(R.string.menu_extensions))
                        .with(
                                AppMenuItemProperties.ICON,
                                AppCompatResources.getDrawable(
                                        mContext, R.drawable.ic_browser_extensions))
                        .build();
        if (!canRunExtensionsOnCurrentPage()) {
            model.set(
                    BraveExtensionsMenuItemViewBinder.SUBTITLE,
                    mContext.getString(
                            R.string.brave_menu_extensions_unavailable_on_internal_pages));
            model.set(AppMenuItemProperties.ENABLED, false);
        }
        return new MVCListAdapter.ListItem(BRAVE_EXTENSIONS_ITEM, model);
    }

    // Customize menu hides them along with the Extensions item they follow.
    private void addPinnedExtensionItems(MVCListAdapter.ModelList modelList) {
        if (!CustomizeBraveMenu.isVisible(mContext.getResources(), R.id.brave_extensions_menu_id)
                || !(mBraveContext instanceof BraveExtensionsMenuCoordinator.Provider provider)) {
            return;
        }
        BraveExtensionsMenuCoordinator coordinator = provider.getExtensionsMenuCoordinator();
        if (coordinator == null) return;
        // Icons load asynchronously, so some arrive after the menu is shown.
        mPinnedExtensionsCoordinator = coordinator;
        coordinator.setActionUpdatedListener(this::updatePinnedExtensionIcon);

        boolean enabled = canRunExtensionsOnCurrentPage();
        List<Integer> previousItemIds =
                Arrays.asList(R.id.brave_extensions_menu_id, R.id.brave_pinned_extension_menu_id);
        for (String actionId : coordinator.getPinnedActionIds()) {
            String name = coordinator.getActionName(actionId);
            if (name == null) continue;
            PropertyModel model =
                    AppMenuItemUtils.populateBaseModelForTextItem(
                                    new PropertyModel.Builder(AppMenuItemProperties.ALL_KEYS),
                                    mAppMenuItemTheme,
                                    R.id.brave_pinned_extension_menu_id,
                                    isMenuIconAtStart())
                            .with(AppMenuItemProperties.TITLE, name)
                            // Read out in full when the title is ellipsized.
                            .with(AppMenuItemProperties.TITLE_CONDENSED, name)
                            // The extension's own icon.
                            .with(AppMenuItemProperties.ICON_NO_TINT, true)
                            .with(AppMenuItemProperties.ENABLED, enabled)
                            .build();
            mPinnedExtensionActionIds.put(model, actionId);
            setPinnedExtensionIcon(model, coordinator.getActionIcon(actionId));
            addMenuItemAfter(
                    modelList,
                    new MVCListAdapter.ListItem(AppMenuHandler.AppMenuItemType.STANDARD, model),
                    previousItemIds);
        }
    }

    // The menu widens to fit its widest item, so names are cut to the room the other items give.
    private void fitPinnedExtensionTitles(MVCListAdapter.ModelList modelList) {
        if (mPinnedExtensionActionIds.isEmpty()) return;
        TextView titleView = new TextView(mContext);
        titleView.setTextAppearance(R.style.TextAppearance_DensityAdaptive_TextLarge_Primary);
        TextPaint titlePaint = titleView.getPaint();
        float maxWidth = getMaxTitleWidth(modelList, titlePaint);
        for (PropertyModel model : mPinnedExtensionActionIds.keySet()) {
            CharSequence title = model.get(AppMenuItemProperties.TITLE);
            if (title == null) continue;
            model.set(
                    AppMenuItemProperties.TITLE,
                    TextUtils.ellipsize(title, titlePaint, maxWidth, TextUtils.TruncateAt.END));
        }
    }

    private float getMaxTitleWidth(MVCListAdapter.ModelList modelList, TextPaint titlePaint) {
        Resources resources = mContext.getResources();
        TypedArray attrs = mContext.obtainStyledAttributes(new int[] {R.attr.listItemIconSize});
        int iconSize = attrs.getDimensionPixelSize(0, 0);
        attrs.recycle();
        float maxWidth =
                resources.getDimensionPixelSize(R.dimen.menu_width_min)
                        - 2
                                * resources.getDimensionPixelSize(
                                        R.dimen.overflow_menu_item_lateral_padding)
                        - iconSize
                        - resources.getDimensionPixelSize(
                                R.dimen.brave_app_menu_item_text_padding_start);
        for (MVCListAdapter.ListItem item : modelList) {
            if (item.type != AppMenuHandler.AppMenuItemType.STANDARD
                    || item.model.get(AppMenuItemProperties.MENU_ITEM_ID)
                            == R.id.brave_pinned_extension_menu_id) {
                continue;
            }
            CharSequence title = item.model.get(AppMenuItemProperties.TITLE);
            if (title != null) {
                maxWidth = Math.max(maxWidth, titlePaint.measureText(title, 0, title.length()));
            }
        }
        return maxWidth;
    }

    private void updatePinnedExtensionIcon(String actionId) {
        if (mPinnedExtensionsCoordinator == null) return;
        for (Map.Entry<PropertyModel, String> entry : mPinnedExtensionActionIds.entrySet()) {
            if (entry.getValue().equals(actionId)) {
                setPinnedExtensionIcon(
                        entry.getKey(), mPinnedExtensionsCoordinator.getActionIcon(actionId));
            }
        }
    }

    private void setPinnedExtensionIcon(PropertyModel model, @Nullable Bitmap icon) {
        if (icon == null) return;
        model.set(AppMenuItemProperties.ICON, new BitmapDrawable(mContext.getResources(), icon));
    }

    @Override
    public void onMenuDismissed() {
        super.onMenuDismissed();
        if (mPinnedExtensionsCoordinator != null) {
            mPinnedExtensionsCoordinator.setActionUpdatedListener(null);
            mPinnedExtensionsCoordinator = null;
        }
        // The ids stay until the next build: the click is handled after the menu is dismissed.
    }

    private boolean canRunExtensionsOnCurrentPage() {
        Tab tab = mActivityTabProvider.get();
        WebContents webContents = tab != null ? tab.getWebContents() : null;
        return webContents != null && !isInternalPage(webContents.getLastCommittedUrl());
    }

    @Override
    public @Nullable Bundle getBundleForMenuItem(PropertyModel model) {
        String actionId = mPinnedExtensionActionIds.get(model);
        if (actionId != null) {
            Bundle bundle = new Bundle();
            bundle.putString(EXTENSION_ACTION_ID_BUNDLE_KEY, actionId);
            return bundle;
        }
        return super.getBundleForMenuItem(model);
    }

    private static boolean isInternalPage(GURL url) {
        return UrlUtilities.isInternalScheme(url) || BRAVE_SCHEME.equals(url.getScheme());
    }

    @Override
    public void registerCustomViewBinders(
            ModelListAdapter modelListAdapter,
            SparseArray<BiFunction<Context, PropertyModel, Integer>> customSizingSuppliers) {
        super.registerCustomViewBinders(modelListAdapter, customSizingSuppliers);
        modelListAdapter.registerType(
                BRAVE_EXTENSIONS_ITEM,
                new LayoutViewBuilder<>(R.layout.brave_extensions_menu_item),
                BraveExtensionsMenuItemViewBinder::bind);
        customSizingSuppliers.append(
                BRAVE_EXTENSIONS_ITEM, BraveExtensionsMenuItemViewBinder::getPixelHeight);
    }

    private MVCListAdapter.ListItem buildBraveVpnItem() {
        return new MVCListAdapter.ListItem(
                AppMenuItemType.TITLE_BUTTON,
                AppMenuItemUtils.buildModelForMenuItemWithCheckbox(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.request_brave_vpn_id,
                        R.string.brave_vpn,
                        shouldShowIconBeforeItem() ? R.drawable.ic_product_vpn : 0,
                        R.id.request_brave_vpn_check_id,
                        BraveVpnProfileUtils.getInstance().isBraveVPNConnected(mBraveContext),
                        isMenuIconAtStart()));
    }

    private MVCListAdapter.ListItem buildBraveVpnLocationIconItem() {
        String serverLocation = " %s  %s - %s";
        String regionName =
                BraveVpnPrefUtils.getRegionPrecision()
                                .equals(BraveVpnConstants.REGION_PRECISION_COUNTRY)
                        ? mBraveContext.getString(R.string.optimal_text)
                        : BraveVpnPrefUtils.getRegionNamePretty();
        Drawable secondaryActionIcon =
                AppCompatResources.getDrawable(mBraveContext, R.drawable.ic_chevron_right);
        secondaryActionIcon = DrawableCompat.wrap(secondaryActionIcon);
        DrawableCompat.setTint(
                secondaryActionIcon,
                ContextCompat.getColor(mBraveContext, R.color.vpn_timer_icon_color));
        PropertyModel model =
                AppMenuItemUtils.buildModelForMenuItemWithSecondaryButton(
                        mContext,
                        mAppMenuItemTheme,
                        R.id.request_vpn_location_id,
                        R.string.change_location,
                        0 /* iconResId */,
                        R.id.request_vpn_location_icon_id,
                        "" /* secondaryActionTitle */,
                        secondaryActionIcon,
                        isMenuIconAtStart());
        model.set(
                AppMenuItemProperties.TITLE,
                String.format(
                        serverLocation,
                        BraveVpnUtils.countryCodeToEmoji(BraveVpnPrefUtils.getRegionIsoCode()),
                        BraveVpnPrefUtils.getRegionIsoCode(),
                        regionName));
        return new MVCListAdapter.ListItem(AppMenuItemType.TITLE_BUTTON, model);
    }

    /**
     * Sets whether we're running in JUnit tests to avoid calling native code.
     *
     * @param isJunitTesting flag indicating whether native code should be avoided.
     */
    @VisibleForTesting
    public void setIsJunitTesting(boolean isJunitTesting) {
        mJunitIsTesting = isJunitTesting;
    }
}
