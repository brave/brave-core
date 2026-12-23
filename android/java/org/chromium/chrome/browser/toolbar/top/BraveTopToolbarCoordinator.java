/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.toolbar.top;

import android.content.Context;
import android.view.View;
import android.view.View.OnLongClickListener;

import androidx.annotation.ColorInt;

import org.chromium.base.Callback;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.NonNullObservableSupplier;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.build.annotations.Nullable;
import org.chromium.cc.input.BrowserControlsState;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.browser_controls.BrowserControlsStateProvider.ControlsPosition;
import org.chromium.chrome.browser.browser_controls.BrowserControlsVisibilityManager;
import org.chromium.chrome.browser.browser_controls.BrowserStateBrowserControlsVisibilityDelegate;
import org.chromium.chrome.browser.browser_controls.TopControlsStacker;
import org.chromium.chrome.browser.download.DownloadToolbarButtonState;
import org.chromium.chrome.browser.fullscreen.FullscreenManager;
import org.chromium.chrome.browser.layouts.LayoutStateProvider;
import org.chromium.chrome.browser.omnibox.OmniboxStub;
import org.chromium.chrome.browser.omnibox.styles.OmniboxResourceProvider;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabObscuringHandler;
import org.chromium.chrome.browser.tabmodel.IncognitoStateProvider;
import org.chromium.chrome.browser.theme.BraveDynamicColors;
import org.chromium.chrome.browser.theme.ThemeColorProvider;
import org.chromium.chrome.browser.toolbar.ToolbarDataProvider;
import org.chromium.chrome.browser.toolbar.ToolbarProgressBar;
import org.chromium.chrome.browser.toolbar.ToolbarTabController;
import org.chromium.chrome.browser.toolbar.back_button.BackButtonCoordinator;
import org.chromium.chrome.browser.toolbar.forward_button.ForwardButtonCoordinator;
import org.chromium.chrome.browser.toolbar.home_button.HomeButtonCoordinator;
import org.chromium.chrome.browser.toolbar.menu_button.MenuButton;
import org.chromium.chrome.browser.toolbar.menu_button.MenuButtonCoordinator;
import org.chromium.chrome.browser.toolbar.optional_button.ButtonDataProvider;
import org.chromium.chrome.browser.toolbar.top.NavigationPopup.HistoryDelegate;
import org.chromium.chrome.browser.toolbar.top.tab_strip.TabStripTransitionCoordinator.TabStripTransitionDelegate;
import org.chromium.chrome.browser.toolbar.top.tab_strip.TabStripTransitionCoordinator.TabStripTransitionHandler;
import org.chromium.chrome.browser.ui.appmenu.AppMenuButtonHelper;
import org.chromium.chrome.browser.ui.bottombar.BottomBarConfigUtils;
import org.chromium.chrome.browser.ui.bottombar.BottomBarUtils;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.signin.SigninAndHistorySyncActivityLauncher;
import org.chromium.chrome.browser.user_education.UserEducationHelper;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController;
import org.chromium.components.browser_ui.desktop_windowing.DesktopWindowStateManager;
import org.chromium.components.browser_ui.device_lock.DeviceLockActivityLauncher;
import org.chromium.components.browser_ui.util.CustomTabLauncher;
import org.chromium.ui.base.ActivityResultTracker;
import org.chromium.ui.base.WindowAndroid;
import org.chromium.ui.modaldialog.ModalDialogManager;
import org.chromium.ui.resources.ResourceManager;
import org.chromium.ui.util.ColorUtils;

import java.util.List;
import java.util.function.Supplier;

public class BraveTopToolbarCoordinator extends TopToolbarCoordinator {
    // To delete in bytecode. Variables from the parent class will be used instead.
    private OptionalBrowsingModeButtonController mOptionalButtonController;

    // Own members.
    private final ToolbarLayout mBraveToolbarLayout;
    private final MenuButtonCoordinator mBraveMenuButtonCoordinator;
    private boolean mIsBottomControlsVisible;
    private final NullableObservableSupplier<@BrowserControlsState Integer> mConstraintsProxy;
    private final ToolbarControlContainer mControlContainer;
    private boolean mInTabSwitcherMode;

    public BraveTopToolbarCoordinator(
            ToolbarControlContainer controlContainer,
            ToolbarLayout toolbarLayout,
            ToolbarDataProvider toolbarDataProvider,
            ToolbarTabController tabController,
            UserEducationHelper userEducationHelper,
            List<ButtonDataProvider> buttonDataProviders,
            OneshotSupplier<LayoutStateProvider> layoutStateProviderSupplier,
            ThemeColorProvider normalThemeColorProvider,
            IncognitoStateProvider incognitoStateProvider,
            MenuButtonCoordinator browsingModeMenuButtonCoordinator,
            MonotonicObservableSupplier<AppMenuButtonHelper> appMenuButtonHelperSupplier,
            @Nullable ToggleTabStackButtonCoordinator tabSwitcherButtonCoordinator,
            MonotonicObservableSupplier<Integer> tabCountSupplier,
            NonNullObservableSupplier<Boolean> homepageEnabledSupplier,
            Supplier<ResourceManager> resourceManagerSupplier,
            HistoryDelegate historyDelegate,
            boolean initializeWithIncognitoColors,
            NullableObservableSupplier<@BrowserControlsState Integer> constraintsSupplier,
            NonNullObservableSupplier<Boolean> compositorInMotionSupplier,
            BrowserStateBrowserControlsVisibilityDelegate
                    browserStateBrowserControlsVisibilityDelegate,
            FullscreenManager fullscreenManager,
            TabObscuringHandler tabObscuringHandler,
            @Nullable DesktopWindowStateManager desktopWindowStateManager,
            OneshotSupplier<TabStripTransitionDelegate> tabStripTransitionDelegateSupplier,
            TabStripTransitionHandler tabStripTransitionHandler,
            @Nullable OnLongClickListener onLongClickListener,
            ToolbarProgressBar progressBar,
            NullableObservableSupplier<Tab> tabSupplier,
            NonNullObservableSupplier<Boolean> toolbarNavControlsEnabledSupplier,
            @Nullable BackButtonCoordinator backButtonCoordinator,
            @Nullable ForwardButtonCoordinator forwardButtonCoordinator,
            HomeButtonCoordinator homeButtonCoordinator,
            TopControlsStacker topControlsStacker,
            BrowserControlsVisibilityManager browserControlsVisibilityManager,
            NonNullObservableSupplier<@ControlsPosition Integer> toolbarPositionSupplier,
            Supplier<Integer> incognitoWindowCountSupplier,
            MonotonicObservableSupplier<Profile> profileSupplier,
            OneshotSupplier<OmniboxStub> omniboxStubSupplier,
            SigninAndHistorySyncActivityLauncher signinAndHistorySyncActivityLauncher,
            WindowAndroid windowAndroid,
            ActivityResultTracker activityResultTracker,
            DeviceLockActivityLauncher deviceLockActivityLauncher,
            BottomSheetController bottomSheetController,
            ModalDialogManager modalDialogManager,
            SnackbarManager snackbarManager,
            Runnable onSigninTapped,
            NonNullObservableSupplier<DownloadToolbarButtonState> downloadButtonStateSupplier,
            Callback<Boolean> onDownloadButtonClicked,
            boolean suppressTabStripAtStart,
            OmniboxResourceProvider omniboxResourceProvider,
            CustomTabLauncher customTabLauncher) {
        super(
                controlContainer,
                toolbarLayout,
                toolbarDataProvider,
                tabController,
                userEducationHelper,
                buttonDataProviders,
                layoutStateProviderSupplier,
                normalThemeColorProvider,
                incognitoStateProvider,
                browsingModeMenuButtonCoordinator,
                appMenuButtonHelperSupplier,
                tabSwitcherButtonCoordinator,
                tabCountSupplier,
                homepageEnabledSupplier,
                resourceManagerSupplier,
                historyDelegate,
                initializeWithIncognitoColors,
                constraintsSupplier,
                compositorInMotionSupplier,
                browserStateBrowserControlsVisibilityDelegate,
                fullscreenManager,
                tabObscuringHandler,
                desktopWindowStateManager,
                tabStripTransitionDelegateSupplier,
                tabStripTransitionHandler,
                onLongClickListener,
                progressBar,
                tabSupplier,
                toolbarNavControlsEnabledSupplier,
                backButtonCoordinator,
                forwardButtonCoordinator,
                homeButtonCoordinator,
                topControlsStacker,
                browserControlsVisibilityManager,
                toolbarPositionSupplier,
                incognitoWindowCountSupplier,
                profileSupplier,
                omniboxStubSupplier,
                signinAndHistorySyncActivityLauncher,
                windowAndroid,
                activityResultTracker,
                deviceLockActivityLauncher,
                bottomSheetController,
                modalDialogManager,
                snackbarManager,
                onSigninTapped,
                downloadButtonStateSupplier,
                onDownloadButtonClicked,
                suppressTabStripAtStart,
                omniboxResourceProvider,
                customTabLauncher);

        mBraveToolbarLayout = toolbarLayout;
        mBraveMenuButtonCoordinator = browsingModeMenuButtonCoordinator;
        mConstraintsProxy = constraintsSupplier;
        mControlContainer = controlContainer;

        if (isToolbarPhone()) {
            ToolbarPhone toolbarPhone = (ToolbarPhone) mBraveToolbarLayout;
            if (BraveDynamicColors.isDynamicColorsEnabled()) {
                // Preserve and normalize the active dynamic NTP colors.
                // The translucent location bar overlaps Brave's toolbar button backgrounds.
                // Flatten its color first so the overlap does not apply the NTP accent twice.
                @ColorInt
                int opaqueLocationBarBackgroundColorForNtp =
                        ColorUtils.overlayColor(
                                toolbarPhone.mToolbarBackgroundColorForNtp,
                                toolbarPhone.mLocationBarBackgroundColorForNtp);
                toolbarPhone.mLocationBarBackgroundColorForNtp =
                        opaqueLocationBarBackgroundColorForNtp;
            } else {
                // We basically do here what we must do at ToolbarPhone.ctor
                // mLocationBarBackgroundColorForNtp =
                //      getContext().getColor(R.color.location_bar_background_color_for_ntp);

                // The application context does not respect the dark theme.
                Context toolbarContext = mBraveToolbarLayout.getContext();

                @ColorInt
                int locationBarBackgroundColorForNtp =
                        toolbarContext.getColor(R.color.location_bar_background_color_for_ntp);
                toolbarPhone.mLocationBarBackgroundColorForNtp = locationBarBackgroundColorForNtp;

                // We need to set toolbar background color which in upstream is calculated
                // at ToolbarPhone.updateLocationBarLayoutForExpansionAnimation with
                // ColorUtils.blendColorsMultiply(...), which otherwise will be a bit
                // more gray than white and will have poor contrast with address bar area.
                @ColorInt
                int toolbarBackgroundColorForNtp =
                        toolbarContext.getColor(R.color.toolbar_background_color_for_ntp);

                if (!ColorUtils.inNightMode(toolbarContext)) {
                    toolbarPhone.mToolbarBackgroundColorForNtp = toolbarBackgroundColorForNtp;
                }
            }

            // Brave's NTP draws a background image rather than upstream's home surface color, so
            // the toolbar matches the bottom bar instead.
            Context toolbarContext = mBraveToolbarLayout.getContext();
            if (BottomBarConfigUtils.isBottomBarEnabled(toolbarContext)) {
                toolbarPhone.mToolbarBackgroundColorForNtp =
                        BottomBarUtils.getBottomBarBackgroundColor(
                                toolbarContext, /* isIncognito= */ false);
            }
        }
    }

    public void onBottomControlsVisibilityChanged(boolean isVisible) {
        mIsBottomControlsVisible = isVisible;
        if (mBraveToolbarLayout instanceof BraveToolbarLayout) {
            ((BraveToolbarLayoutImpl) mBraveToolbarLayout)
                    .onBottomControlsVisibilityChanged(isVisible);
        }
        if (mOptionalButtonController != null) {
            mOptionalButtonController.updateButtonVisibility();
        }
    }

    public boolean isToolbarPhone() {
        return mBraveToolbarLayout instanceof ToolbarPhone;
    }

    @Override
    public MenuButton getMenuButtonWrapper() {
        // We consider that there is no top toolbar menu button, if bottom controls are visible.
        return mIsBottomControlsVisible ? null : mBraveMenuButtonCoordinator.getMenuButton();
    }

    public NullableObservableSupplier<@BrowserControlsState Integer> getConstraintsProxy() {
        return mConstraintsProxy;
    }

    @Override
    public void setTabSwitcherMode(boolean inTabSwitcherMode) {
        mInTabSwitcherMode = inTabSwitcherMode;

        super.setTabSwitcherMode(inTabSwitcherMode);
    }

    @Override
    public void onTabSwitcherTransitionFinished() {
        super.onTabSwitcherTransitionFinished();

        if (isToolbarPhone() && mInTabSwitcherMode) {
            // Make sure we have proper state at the end of the tab switcher transition.
            mControlContainer.setVisibility(View.VISIBLE);
        }
    }
}
