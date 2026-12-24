/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tabbed_mode;

import android.os.Bundle;
import android.os.PersistableBundle;
import android.view.View;

import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;

import org.chromium.base.Callback;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.NonNullObservableSupplier;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.base.supplier.OneshotSupplierImpl;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ActivityTabProvider;
import org.chromium.chrome.browser.ChromeInactivityTracker;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.back_press.BackPressManager;
import org.chromium.chrome.browser.bookmarks.BookmarkManagerOpener;
import org.chromium.chrome.browser.bookmarks.BookmarkManagerOpenerImpl;
import org.chromium.chrome.browser.bookmarks.BookmarkModel;
import org.chromium.chrome.browser.bookmarks.TabBookmarker;
import org.chromium.chrome.browser.compositor.CompositorViewHolder;
import org.chromium.chrome.browser.compositor.layouts.LayoutManagerImpl;
import org.chromium.chrome.browser.ephemeraltab.EphemeralTabCoordinator;
import org.chromium.chrome.browser.flags.ActivityType;
import org.chromium.chrome.browser.fullscreen.BrowserControlsManager;
import org.chromium.chrome.browser.fullscreen.FullscreenManager;
import org.chromium.chrome.browser.hub.HubManager;
import org.chromium.chrome.browser.keyboard_accessory.ManualFillingComponent;
import org.chromium.chrome.browser.layouts.LayoutStateProvider;
import org.chromium.chrome.browser.lifecycle.ActivityLifecycleDispatcher;
import org.chromium.chrome.browser.multiwindow.MultiInstanceManager;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcher;
import org.chromium.chrome.browser.privacy.BraveBrowserLockManager;
import org.chromium.chrome.browser.privacy.settings.BravePrivacySettings;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileManager;
import org.chromium.chrome.browser.safe_browsing.AdvancedProtectionCoordinator;
import org.chromium.chrome.browser.share.ShareDelegate;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab_ui.TabContentManager;
import org.chromium.chrome.browser.tab_ui.TabSwitcher;
import org.chromium.chrome.browser.tabmodel.TabCreatorManager;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.tasks.tab_management.TabSwitcherBackPressHandlerManager;
import org.chromium.chrome.browser.tasks.tab_management.vertical_tabs.VerticalTabsActionDelegate;
import org.chromium.chrome.browser.toolbar.ToolbarHairlineView;
import org.chromium.chrome.browser.toolbar.ToolbarIntentMetadata;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.ui.BraveAdaptiveToolbarUiCoordinator;
import org.chromium.chrome.browser.ui.appmenu.AppMenuBlocker;
import org.chromium.chrome.browser.ui.appmenu.AppMenuDelegate;
import org.chromium.chrome.browser.ui.bottombar.BottomBarHostManager;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTask;
import org.chromium.chrome.browser.ui.edge_to_edge.EdgeToEdgeController;
import org.chromium.chrome.browser.ui.edge_to_edge.EdgeToEdgeUtils;
import org.chromium.chrome.browser.ui.edge_to_edge.TopInsetProvider;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.system.StatusBarColorController.StatusBarColorProvider;
import org.chromium.components.browser_ui.widget.MenuOrKeyboardActionController;
import org.chromium.ui.base.ActivityResultTracker;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.IntentRequestTracker;
import org.chromium.ui.base.ViewUtils;
import org.chromium.ui.edge_to_edge.EdgeToEdgeManager;
import org.chromium.ui.edge_to_edge.SystemBarColorHelper;
import org.chromium.ui.insets.InsetObserver;
import org.chromium.ui.modaldialog.ModalDialogManager;

import java.util.function.BooleanSupplier;
import java.util.function.Function;
import java.util.function.IntSupplier;
import java.util.function.Supplier;

public class BraveTabbedRootUiCoordinator extends TabbedRootUiCoordinator {
    // To delete in bytecode, parent class field will be used instead.
    private AdvancedProtectionCoordinator mAdvancedProtectionCoordinator;

    private final AppCompatActivity mBraveActivity;
    private final OneshotSupplier<HubManager> mHubManagerSupplier;
    private final MonotonicObservableSupplier<EdgeToEdgeController>
            mBraveEdgeToEdgeControllerSupplier;

    public BraveTabbedRootUiCoordinator(
            AppCompatActivity activity,
            @Nullable Callback<Boolean> onOmniboxFocusChangedListener,
            MonotonicObservableSupplier<ShareDelegate> shareDelegateSupplier,
            ActivityTabProvider tabProvider,
            MonotonicObservableSupplier<Profile> profileSupplier,
            NullableObservableSupplier<BookmarkModel> bookmarkModelSupplier,
            MonotonicObservableSupplier<TabBookmarker> tabBookmarkerSupplier,
            MonotonicObservableSupplier<TabModelSelector> tabModelSelectorSupplier,
            OneshotSupplier<TabSwitcher> tabSwitcherSupplier,
            OneshotSupplier<TabSwitcher> incognitoTabSwitcherSupplier,
            OneshotSupplier<HubManager> hubManagerSupplier,
            OneshotSupplier<ToolbarIntentMetadata> intentMetadataOneshotSupplier,
            OneshotSupplier<LayoutStateProvider> layoutStateProviderOneshotSupplier,
            BrowserControlsManager browserControlsManager,
            ActivityWindowAndroid windowAndroid,
            ActivityResultTracker activityResultTracker,
            OneshotSupplier<ChromeAndroidTask> chromeAndroidTaskSupplier,
            ActivityLifecycleDispatcher activityLifecycleDispatcher,
            MultiWindowModeStateDispatcher multiWindowModeStateDispatcher,
            MonotonicObservableSupplier<LayoutManagerImpl> layoutManagerSupplier,
            MenuOrKeyboardActionController menuOrKeyboardActionController,
            Supplier<Integer> activityThemeColorSupplier,
            MonotonicObservableSupplier<ModalDialogManager> modalDialogManagerSupplier,
            AppMenuBlocker appMenuBlocker,
            BooleanSupplier supportsAppMenuSupplier,
            MonotonicObservableSupplier<TabCreatorManager> tabCreatorManagerSupplier,
            FullscreenManager fullscreenManager,
            MonotonicObservableSupplier<CompositorViewHolder> compositorViewHolderSupplier,
            Supplier<TabContentManager> tabContentManagerSupplier,
            MonotonicObservableSupplier<SnackbarManager> snackbarManagerSupplier,
            SettableMonotonicObservableSupplier<EdgeToEdgeController> edgeToEdgeSupplier,
            TopInsetProvider topInsetProvider,
            OneshotSupplierImpl<SystemBarColorHelper> systemBarColorHelperSupplier,
            OneshotSupplierImpl<SystemBarColorHelper> topScalpColorHelperSupplier,
            @ActivityType int activityType,
            Supplier<Boolean> isInOverviewModeSupplier,
            AppMenuDelegate appMenuDelegate,
            StatusBarColorProvider statusBarColorProvider,
            SettableMonotonicObservableSupplier<EphemeralTabCoordinator>
                    ephemeralTabCoordinatorSupplier,
            IntentRequestTracker intentRequestTracker,
            InsetObserver insetObserver,
            Function<Tab, Boolean> backButtonShouldCloseTabFn,
            Callback<Tab> sendToBackground,
            boolean initializeUiWithIncognitoColors,
            BackPressManager backPressManager,
            TabSwitcherBackPressHandlerManager dragHandlerManager,
            @Nullable Bundle savedInstanceState,
            @Nullable PersistableBundle persistentState,
            @Nullable MultiInstanceManager multiInstanceManager,
            MonotonicObservableSupplier<ManualFillingComponent> manualFillingComponentSupplier,
            EdgeToEdgeManager edgeToEdgeManager,
            MonotonicObservableSupplier<BookmarkManagerOpener> bookmarkManagerOpenerSupplier,
            NonNullObservableSupplier<Boolean> xrSpaceModeObservableSupplier,
            OneshotSupplier<ChromeInactivityTracker> inactivityTrackerSupplier,
            @Nullable BottomBarHostManager bottomBarHostManager,
            VerticalTabsActionDelegate verticalTabsActionDelegate,
            Supplier<Boolean> urlBarVisibleSupplier,
            Runnable onTabLayoutAvailable,
            BooleanSupplier isWarmOnResumeSupplier,
            IntSupplier launchCauseSupplier) {
        super(
                activity,
                onOmniboxFocusChangedListener,
                shareDelegateSupplier,
                tabProvider,
                profileSupplier,
                bookmarkModelSupplier,
                tabBookmarkerSupplier,
                tabModelSelectorSupplier,
                tabSwitcherSupplier,
                incognitoTabSwitcherSupplier,
                hubManagerSupplier,
                intentMetadataOneshotSupplier,
                layoutStateProviderOneshotSupplier,
                browserControlsManager,
                windowAndroid,
                activityResultTracker,
                chromeAndroidTaskSupplier,
                activityLifecycleDispatcher,
                multiWindowModeStateDispatcher,
                layoutManagerSupplier,
                menuOrKeyboardActionController,
                activityThemeColorSupplier,
                modalDialogManagerSupplier,
                appMenuBlocker,
                supportsAppMenuSupplier,
                tabCreatorManagerSupplier,
                fullscreenManager,
                compositorViewHolderSupplier,
                tabContentManagerSupplier,
                snackbarManagerSupplier,
                edgeToEdgeSupplier,
                topInsetProvider,
                systemBarColorHelperSupplier,
                topScalpColorHelperSupplier,
                activityType,
                isInOverviewModeSupplier,
                appMenuDelegate,
                statusBarColorProvider,
                ephemeralTabCoordinatorSupplier,
                intentRequestTracker,
                insetObserver,
                backButtonShouldCloseTabFn,
                sendToBackground,
                initializeUiWithIncognitoColors,
                backPressManager,
                dragHandlerManager,
                savedInstanceState,
                persistentState,
                multiInstanceManager,
                manualFillingComponentSupplier,
                edgeToEdgeManager,
                bookmarkManagerOpenerSupplier,
                xrSpaceModeObservableSupplier,
                inactivityTrackerSupplier,
                bottomBarHostManager,
                verticalTabsActionDelegate,
                urlBarVisibleSupplier,
                onTabLayoutAvailable,
                isWarmOnResumeSupplier,
                launchCauseSupplier);

        mBraveActivity = activity;
        mHubManagerSupplier = hubManagerSupplier;
        mBraveEdgeToEdgeControllerSupplier = edgeToEdgeSupplier;
    }

    @Override
    protected void initProfileDependentFeatures(Profile currentlySelectedProfile) {
        super.initProfileDependentFeatures(currentlySelectedProfile);

        // Replace the upstream coordinator (which uses PrivacySettings.class) with one that
        // points to BravePrivacySettings so the advanced protection message navigates correctly.
        if (mAdvancedProtectionCoordinator != null) {
            mAdvancedProtectionCoordinator.destroy();
        }
        mAdvancedProtectionCoordinator =
                new AdvancedProtectionCoordinator(
                        mWindowAndroid,
                        currentlySelectedProfile.getOriginalProfile(),
                        BravePrivacySettings.class);
    }

    @Override
    public void onFinishNativeInitialization() {
        super.onFinishNativeInitialization();

        BraveBrowserLockManager lockManager = BraveBrowserLockManager.getInstance();
        if (lockManager != null && ProfileManager.isInitialized()) {
            lockManager.onNativeInitialized();
        }
    }

    @Override
    public void onPostInflationStartup() {
        super.onPostInflationStartup();

        assert mBraveActivity instanceof BraveActivity;

        if (mBraveActivity instanceof BraveActivity) {
            ((BraveActivity) mBraveActivity)
                    .updateBottomSheetPosition(
                            mBraveActivity.getResources().getConfiguration().orientation);
        }
    }

    @Override
    protected void onLayoutManagerAvailable(LayoutManagerImpl layoutManager) {
        super.onLayoutManagerAvailable(layoutManager);

        if (!BottomToolbarConfiguration.isBraveBottomControlsEnabled()) {
            // Nothing to make room for at the bottom of the hub.
            return;
        }

        mHubManagerSupplier.onAvailable(
                hubManager -> {
                    // Make it negative to indicate that we adjust the bottom margin.
                    int bottomToolbarHeight =
                            mBraveActivity
                                            .getResources()
                                            .getDimensionPixelSize(
                                                    R.dimen.brave_bottom_toolbar_height)
                                    * -1;
                    if (EdgeToEdgeUtils.isEdgeToEdgeBottomChinSupportedByDevice(mBraveActivity)
                            && mBraveEdgeToEdgeControllerSupplier.get() != null) {
                        bottomToolbarHeight -=
                                mBraveEdgeToEdgeControllerSupplier.get().getBottomInsetPx();
                    }
                    hubManager.setStatusIndicatorHeight(bottomToolbarHeight);
                });
    }

    @Override
    protected void initializeToolbar() {
        // Needs to be called before super.initializeToolbar() to ensure the toolbar hairline is
        // initialized with the correct height.
        initializeToolbarHairline();

        super.initializeToolbar();

        assert mAdaptiveToolbarUiCoordinator instanceof BraveAdaptiveToolbarUiCoordinator
                : "Bytecode change was not applied!";
        if (mAdaptiveToolbarUiCoordinator
                instanceof BraveAdaptiveToolbarUiCoordinator braveCoordinator) {
            braveCoordinator.initializeBrave(new BookmarkManagerOpenerImpl());
        }
    }

    private void initializeToolbarHairline() {
        if (mBraveActivity != null) {
            final View controlContainer = mBraveActivity.findViewById(R.id.control_container);
            assert controlContainer != null : "Something has changed in the upstream code!";
            if (controlContainer != null) {
                final ToolbarHairlineView toolbarHairline =
                        controlContainer.findViewById(R.id.toolbar_hairline);
                assert toolbarHairline != null : "Something has changed in the upstream code!";
                if (toolbarHairline != null) {
                    // Make sure the height is set to the correct value to be used by
                    // getMeasuredHeight()
                    toolbarHairline.getLayoutParams().height =
                            mBraveActivity
                                    .getResources()
                                    .getDimensionPixelSize(R.dimen.toolbar_hairline_height);
                    ViewUtils.requestLayout(
                            toolbarHairline,
                            "BraveTabbedRootUiCoordinator.initializeToolbarHairline");
                }
            }
        }
    }
}
