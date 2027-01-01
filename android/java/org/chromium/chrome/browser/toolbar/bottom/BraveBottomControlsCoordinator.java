/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.toolbar.bottom;

import android.app.Activity;
import android.view.View;
import android.view.View.OnClickListener;
import android.view.View.OnLongClickListener;
import android.view.ViewGroup;

import androidx.annotation.Nullable;
import androidx.annotation.Px;

import org.chromium.base.Callback;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.NonNullObservableSupplier;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.cc.input.BrowserControlsState;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ActivityTabProvider;
import org.chromium.chrome.browser.bookmarks.BookmarkModel;
import org.chromium.chrome.browser.browser_controls.BottomControlsStacker;
import org.chromium.chrome.browser.browser_controls.BottomControlsStacker.LayerType;
import org.chromium.chrome.browser.browser_controls.BrowserStateBrowserControlsVisibilityDelegate;
import org.chromium.chrome.browser.compositor.layouts.LayoutManagerImpl;
import org.chromium.chrome.browser.fullscreen.FullscreenManager;
import org.chromium.chrome.browser.layouts.LayoutManager;
import org.chromium.chrome.browser.layouts.LayoutStateProvider;
import org.chromium.chrome.browser.overlay_panel.PanelState;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabObscuringHandler;
import org.chromium.chrome.browser.tabmodel.IncognitoStateProvider;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.tasks.tab_management.BraveTabUiFeatureUtilities;
import org.chromium.chrome.browser.theme.ThemeColorProvider;
import org.chromium.chrome.browser.toolbar.LocationBarModel;
import org.chromium.chrome.browser.ui.appmenu.AppMenuButtonHelper;
import org.chromium.chrome.browser.ui.edge_to_edge.EdgeToEdgeController;
import org.chromium.ui.base.WindowAndroid;
import org.chromium.ui.resources.ResourceManager;

import java.util.function.Supplier;

public class BraveBottomControlsCoordinator extends BottomControlsCoordinator {
    // To delete in bytecode, members from parent class will be used instead.
    private BottomControlsMediator mMediator;

    // Own members.
    private @Nullable BottomToolbarCoordinator mBottomToolbarCoordinator;
    private final Callback<Integer> mOnMenuItemSelected;
    private final OnLongClickListener mTabSwitcherLongclickListener;
    private final ActivityTabProvider mTabProvider;
    private final ThemeColorProvider mThemeColorProvider;
    private final MonotonicObservableSupplier<AppMenuButtonHelper> mMenuButtonHelperSupplier;
    private final Runnable mOpenHomepageAction;
    private final Callback<Integer> mSetUrlBarFocusAction;
    private final OneshotSupplier<LayoutStateProvider> mLayoutStateProviderSupplier;
    private final ScrollingBottomViewResourceFrameLayout mRoot;
    private final NullableObservableSupplier<BookmarkModel> mBookmarkModelSupplier;
    private final LocationBarModel mLocationBarModel;
    private final Runnable mTabGroupsSettingsObserver = this::onTabGroupsSettingsChanged;

    public BraveBottomControlsCoordinator(
            OneshotSupplier<LayoutStateProvider> layoutStateProviderSupplier,
            Callback<Integer> onMenuItemSelected,
            OnLongClickListener tabSwitcherLongclickListener,
            ActivityTabProvider tabProvider,
            Runnable openHomepageAction,
            Callback<Integer> setUrlBarFocusAction,
            MonotonicObservableSupplier<AppMenuButtonHelper> menuButtonHelperSupplier,
            ThemeColorProvider themeColorProvider,
            NullableObservableSupplier<BookmarkModel> bookmarkModelSupplier,
            LocationBarModel locationBarModel,
            /* Below are parameters from BottomControlsCoordinator */
            WindowAndroid windowAndroid,
            LayoutManager layoutManager,
            ResourceManager resourceManager,
            BottomControlsStacker controlsStacker,
            BrowserStateBrowserControlsVisibilityDelegate browserControlsVisibilityDelegate,
            FullscreenManager fullscreenManager,
            MonotonicObservableSupplier<EdgeToEdgeController> edgeToEdgeControllerSupplier,
            NullableObservableSupplier<Tab> tabSupplier,
            ScrollingBottomViewResourceFrameLayout root,
            @LayerType int layerType,
            @Px int height,
            OneshotSupplier<BottomControlsContentDelegate> contentDelegateSupplier,
            TabObscuringHandler tabObscuringHandler,
            NonNullObservableSupplier<@PanelState Integer> overlayPanelStateSupplier,
            NullableObservableSupplier<@BrowserControlsState Integer> constraintsSupplier,
            Supplier<Boolean> readAloudRestoringSupplier) {
        super(
                windowAndroid,
                layoutManager,
                resourceManager,
                controlsStacker,
                browserControlsVisibilityDelegate,
                fullscreenManager,
                edgeToEdgeControllerSupplier,
                tabSupplier,
                root,
                layerType,
                height,
                contentDelegateSupplier,
                tabObscuringHandler,
                overlayPanelStateSupplier,
                constraintsSupplier,
                readAloudRestoringSupplier);

        mOnMenuItemSelected = onMenuItemSelected;
        mTabSwitcherLongclickListener = tabSwitcherLongclickListener;
        mTabProvider = tabProvider;
        mThemeColorProvider = themeColorProvider;
        mOpenHomepageAction = openHomepageAction;
        mSetUrlBarFocusAction = setUrlBarFocusAction;
        mLayoutStateProviderSupplier = layoutStateProviderSupplier;
        mMenuButtonHelperSupplier = menuButtonHelperSupplier;
        mRoot = root;
        mBookmarkModelSupplier = bookmarkModelSupplier;
        mLocationBarModel = locationBarModel;

        BraveTabUiFeatureUtilities.addSettingsObserver(mTabGroupsSettingsObserver);
    }

    public void initializeWithNative(
            Activity activity,
            ResourceManager resourceManager,
            LayoutManagerImpl layoutManager,
            OnClickListener tabSwitcherListener,
            OnClickListener newTabClickListener,
            WindowAndroid windowAndroid,
            TabModelSelector tabModelSelector,
            IncognitoStateProvider incognitoStateProvider,
            ViewGroup topToolbarRoot,
            Runnable closeAllTabsAction) {
        super.initializeWithNative();

        if (BottomToolbarConfiguration.isBraveBottomControlsEnabled()) {
            mBottomToolbarCoordinator =
                    new BottomToolbarCoordinator(
                            mRoot,
                            mRoot.findViewById(R.id.bottom_toolbar),
                            mTabProvider,
                            mOnMenuItemSelected,
                            mTabSwitcherLongclickListener,
                            mThemeColorProvider,
                            mOpenHomepageAction,
                            mSetUrlBarFocusAction,
                            mLayoutStateProviderSupplier,
                            mMenuButtonHelperSupplier,
                            mMediator,
                            mBookmarkModelSupplier,
                            mLocationBarModel);

            mBottomToolbarCoordinator.initializeWithNative(
                    tabSwitcherListener,
                    newTabClickListener,
                    tabModelSelector,
                    incognitoStateProvider,
                    topToolbarRoot,
                    closeAllTabsAction);
        }
    }

    @Override
    public void destroy() {
        BraveTabUiFeatureUtilities.removeSettingsObserver(mTabGroupsSettingsObserver);
        super.destroy();

        if (mBottomToolbarCoordinator != null) mBottomToolbarCoordinator.destroy();
    }

    /** Keeps the tab groups bar in step with the tab groups switches in settings. */
    private void onTabGroupsSettingsChanged() {
        if (mMediator instanceof BraveBottomControlsMediator) {
            ((BraveBottomControlsMediator) mMediator).onTabGroupsSettingsChanged();
        }
    }

    public void updateBookmarkButton(boolean isBookmarked, boolean editingAllowed) {
        if (mBottomToolbarCoordinator != null) {
            mBottomToolbarCoordinator.updateBookmarkButton(isBookmarked, editingAllowed);
        }
    }

    public void updateHomeButtonState() {
        if (mBottomToolbarCoordinator != null) {
            mBottomToolbarCoordinator.updateHomeButtonState();
        }
    }

    public void setBottomToolbarVisible(boolean visible) {
        if (mMediator instanceof BraveBottomControlsMediator) {
            ((BraveBottomControlsMediator) mMediator).setBottomToolbarVisible(visible);
        }
        if (mBottomToolbarCoordinator != null) {
            mBottomToolbarCoordinator.setBottomToolbarVisible(visible);
        }
    }

    public NonNullObservableSupplier<Boolean> getBottomToolbarVisibleSupplier() {
        if (mMediator instanceof BraveBottomControlsMediator) {
            return ((BraveBottomControlsMediator) mMediator).getBottomToolbarVisibleSupplier();
        }
        assert false : "Make sure mMediator is properly patched in bytecode.";
        return null;
    }

    public NonNullObservableSupplier<Boolean> getTabGroupUiVisibleSupplier() {
        if (mMediator instanceof BraveBottomControlsMediator) {
            return ((BraveBottomControlsMediator) mMediator).getTabGroupUiVisibleSupplier();
        }
        assert false : "Make sure mMediator is properly patched in bytecode.";
        return null;
    }

    public boolean isInTabSwitcherMode() {
        return mBottomToolbarCoordinator != null && mBottomToolbarCoordinator.isInTabSwitcherMode();
    }

    /** Returns the bottom toolbar menu button view, or null if not available. */
    public @Nullable View getMenuButtonView() {
        return mBottomToolbarCoordinator != null
                ? mBottomToolbarCoordinator.getMenuButtonView()
                : null;
    }
}
