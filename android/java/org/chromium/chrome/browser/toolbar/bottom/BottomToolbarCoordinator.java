/* Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.toolbar.bottom;

import static org.chromium.build.NullUtil.assertNonNull;

import android.content.Context;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.View.OnClickListener;
import android.view.View.OnLongClickListener;
import android.view.ViewGroup;
import android.view.ViewStub;
import android.widget.PopupMenu;

import androidx.core.content.ContextCompat;

import com.google.android.material.button.MaterialButton;

import org.chromium.base.Callback;
import org.chromium.base.CallbackController;
import org.chromium.base.ContextUtils;
import org.chromium.base.Log;
import org.chromium.base.metrics.RecordUserAction;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.OneshotSupplier;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.build.annotations.Initializer;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ActivityTabProvider;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.app.ChromeActivity;
import org.chromium.chrome.browser.bookmarks.BookmarkManagerOpener;
import org.chromium.chrome.browser.bookmarks.BookmarkManagerOpenerImpl;
import org.chromium.chrome.browser.bookmarks.BookmarkModel;
import org.chromium.chrome.browser.compositor.CompositorViewHolder;
import org.chromium.chrome.browser.compositor.layouts.LayoutManagerImpl;
import org.chromium.chrome.browser.homepage.HomepageManager;
import org.chromium.chrome.browser.layouts.LayoutStateProvider;
import org.chromium.chrome.browser.layouts.LayoutType;
import org.chromium.chrome.browser.night_mode.GlobalNightModeStateProviderHolder;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.chrome.browser.tabmodel.IncognitoStateProvider;
import org.chromium.chrome.browser.tabmodel.TabModel;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.theme.ThemeColorProvider;
import org.chromium.chrome.browser.toolbar.LocationBarModel;
import org.chromium.chrome.browser.toolbar.home_button.HomeButton;
import org.chromium.chrome.browser.ui.appmenu.AppMenuButtonHelper;
import org.chromium.components.omnibox.OmniboxFocusReason;

/**
 * The root coordinator for the bottom toolbar. It has two sub-components: the browsing mode bottom
 * toolbar and the tab switcher mode bottom toolbar.
 */
@NullMarked
class BottomToolbarCoordinator implements View.OnLongClickListener {
    private static final String TAG = "BottomToolbar";

    /** The browsing mode bottom toolbar component */
    protected final BrowsingModeBottomToolbarCoordinator mBrowsingModeCoordinator;

    /** The tab switcher mode bottom toolbar component */
    private @Nullable TabSwitcherBottomToolbarCoordinator mTabSwitcherModeCoordinator;

    /** The tab switcher mode bottom toolbar stub that will be inflated when native is ready. */
    private final ViewStub mTabSwitcherModeStub;

    /** A provider that notifies components when the theme color changes. */
    private final ThemeColorProvider mThemeColorProvider;

    private LayoutStateProvider.@Nullable LayoutStateObserver mLayoutStateObserver;
    private @Nullable LayoutStateProvider mLayoutStateProvider;

    private final SettableMonotonicObservableSupplier<OnClickListener>
            mShareButtonListenerSupplier = ObservableSuppliers.createMonotonic();
    private final CallbackController mCallbackController = new CallbackController();
    MonotonicObservableSupplier<AppMenuButtonHelper> mMenuButtonHelperSupplier;
    private final Runnable mOriginalHomeButtonRunnable;
    private final BraveScrollingBottomViewResourceFrameLayout mScrollingBottomView;
    private @Nullable HomeButton mHomeButton;
    private @Nullable BookmarksButton mBookmarksButton;
    private @Nullable MaterialButton mNewTabButton;
    private final View mBottomContainerTopShadow;
    private boolean mBookmarkButtonFilled;
    private final NullableObservableSupplier<BookmarkModel> mBookmarkModelSupplier;
    private final LocationBarModel mLocationBarModel;
    private final HomepageManager mHomepageManager;
    private final BookmarkManagerOpener mBookmarkManagerOpener;
    private boolean mIsInTabSwitcherMode;
    private @Nullable TabModelSelector mTabModelSelector;

    private final Context mContext = ContextUtils.getApplicationContext();

    BottomToolbarCoordinator(
            ScrollingBottomViewResourceFrameLayout scrollingBottomView,
            View root,
            ActivityTabProvider tabProvider,
            OnLongClickListener tabsSwitcherLongClickListner,
            ThemeColorProvider themeColorProvider,
            Runnable openHomepageAction,
            Callback<Integer> setUrlBarFocusAction,
            OneshotSupplier<LayoutStateProvider> layoutStateProviderSupplier,
            MonotonicObservableSupplier<AppMenuButtonHelper> menuButtonHelperSupplier,
            BottomControlsMediator bottomControlsMediator,
            NullableObservableSupplier<BookmarkModel> bookmarkModelSupplier,
            LocationBarModel locationBarModel) {
        layoutStateProviderSupplier.onAvailable(
                mCallbackController.makeCancelable(this::setLayoutStateProvider));

        final OnClickListener homeButtonListener =
                v -> {
                    openHomepageAction.run();
                };

        final OnClickListener searchAcceleratorListener =
                v -> {
                    setUrlBarFocusAction.onResult(OmniboxFocusReason.ACCELERATOR_TAP);
                };

        mHomepageManager = HomepageManager.getInstance();

        mBrowsingModeCoordinator =
                new BrowsingModeBottomToolbarCoordinator(
                        root,
                        tabProvider,
                        homeButtonListener,
                        searchAcceleratorListener,
                        mShareButtonListenerSupplier,
                        tabsSwitcherLongClickListner);

        mTabSwitcherModeStub = root.findViewById(R.id.bottom_toolbar_tab_switcher_mode_stub);

        mThemeColorProvider = themeColorProvider;

        mMenuButtonHelperSupplier = menuButtonHelperSupplier;
        mOriginalHomeButtonRunnable = openHomepageAction;
        mScrollingBottomView = (BraveScrollingBottomViewResourceFrameLayout) scrollingBottomView;

        mBottomContainerTopShadow =
                mScrollingBottomView.findViewById(R.id.bottom_container_top_shadow);

        mBookmarkModelSupplier = bookmarkModelSupplier;
        mLocationBarModel = locationBarModel;
        mBookmarkManagerOpener = new BookmarkManagerOpenerImpl();
    }

    /**
     * Initialize the bottom toolbar with the components that had native initialization
     * dependencies.
     *
     * <p>Calling this must occur after the native library have completely loaded.
     *
     * @param tabSwitcherListener An {@link OnClickListener} that is triggered when the tab switcher
     *     button is clicked.
     * @param newTabClickListener An {@link OnClickListener} that is triggered when the new tab
     *     button is clicked.
     * @param tabModelSelector Updates the tab count number in the tab switcher button and in the
     *     incognito toggle tab layout.
     * @param incognitoStateProvider Notifies components when incognito mode is entered or exited.
     * @param topToolbarRoot The root {@link ViewGroup} of the top toolbar.
     * @param closeAllTabsAction The runnable that asks to close all tabs, or all private tabs.
     */
    @Initializer
    void initializeWithNative(
            OnClickListener tabSwitcherListener,
            OnClickListener newTabClickListener,
            TabModelSelector tabModelSelector,
            IncognitoStateProvider incognitoStateProvider,
            ViewGroup topToolbarRoot,
            Runnable closeAllTabsAction) {
        mTabModelSelector = tabModelSelector;

        final OnClickListener closeTabsClickListener =
                v -> {
                    final boolean isIncognito = incognitoStateProvider.isIncognitoSelected();
                    if (isIncognito) {
                        RecordUserAction.record("MobileToolbarCloseAllIncognitoTabsButtonTap");
                    } else {
                        RecordUserAction.record("MobileToolbarCloseAllRegularTabsButtonTap");
                    }

                    closeAllTabsAction.run();
                };

        mBrowsingModeCoordinator.initializeWithNative(
                newTabClickListener,
                tabSwitcherListener,
                mMenuButtonHelperSupplier,
                tabModelSelector,
                mThemeColorProvider,
                incognitoStateProvider);
        mTabSwitcherModeCoordinator =
                new TabSwitcherBottomToolbarCoordinator(
                        mTabSwitcherModeStub,
                        topToolbarRoot,
                        incognitoStateProvider,
                        mThemeColorProvider,
                        newTabClickListener,
                        closeTabsClickListener,
                        mMenuButtonHelperSupplier,
                        tabModelSelector.getModel(false).getProfile());

        ChromeActivity activity = null;
        try {
            activity = BraveActivity.getBraveActivity();
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "initializeWithNative", e);
        }
        // Do not change bottom bar if HomePage is not customized.
        if (BottomToolbarVariationManager.shouldBottomControlsBeVisibleInOverviewMode()) {
            mLayoutStateObserver =
                    new LayoutStateProvider.LayoutStateObserver() {
                        @Override
                        public void onStartedShowing(@LayoutType int layoutType) {
                            if (layoutType != LayoutType.HUB) return;
                            mIsInTabSwitcherMode = true;
                            BrowsingModeBottomToolbarCoordinator browsingModeCoordinator =
                                    (BrowsingModeBottomToolbarCoordinator) mBrowsingModeCoordinator;
                            browsingModeCoordinator.getSearchAccelerator().setVisibility(View.GONE);
                            if (BottomToolbarVariationManager.isHomeButtonOnBottomControls()) {
                                browsingModeCoordinator
                                        .getHomeButton()
                                        .setVisibility(View.INVISIBLE);
                            }
                            if (BottomToolbarVariationManager.isBookmarkButtonOnBottomControls()) {
                                browsingModeCoordinator
                                        .getBookmarkButton()
                                        .setVisibility(View.INVISIBLE);
                            }
                            if (BottomToolbarVariationManager.isTabSwitcherOnBottomControls()) {
                                browsingModeCoordinator
                                        .getTabSwitcherButtonView()
                                        .setVisibility(View.INVISIBLE);
                            }
                            if (BottomToolbarVariationManager.isNewTabButtonOnBottomControls()) {
                                browsingModeCoordinator
                                        .getNewTabButtonParent()
                                        .setVisibility(View.VISIBLE);
                            }

                            mBottomContainerTopShadow.setVisibility(View.GONE);
                        }

                        @Override
                        public void onStartedHiding(@LayoutType int layoutType) {
                            if (layoutType != LayoutType.HUB) return;
                            mIsInTabSwitcherMode = false;
                            BrowsingModeBottomToolbarCoordinator browsingModeCoordinator =
                                    (BrowsingModeBottomToolbarCoordinator) mBrowsingModeCoordinator;
                            browsingModeCoordinator
                                    .getSearchAccelerator()
                                    .setVisibility(View.VISIBLE);
                            if (BottomToolbarVariationManager.isHomeButtonOnBottomControls()) {
                                browsingModeCoordinator.getHomeButton().setVisibility(View.VISIBLE);
                            }
                            if (BottomToolbarVariationManager.isBookmarkButtonOnBottomControls()) {
                                browsingModeCoordinator
                                        .getBookmarkButton()
                                        .setVisibility(View.VISIBLE);
                            }
                            if (BottomToolbarVariationManager.isTabSwitcherOnBottomControls()) {
                                browsingModeCoordinator
                                        .getTabSwitcherButtonView()
                                        .setVisibility(View.VISIBLE);
                            }
                            if (BottomToolbarVariationManager.isNewTabButtonOnBottomControls()) {
                                browsingModeCoordinator
                                        .getNewTabButtonParent()
                                        .setVisibility(View.GONE);
                            }

                            mBottomContainerTopShadow.setVisibility(View.VISIBLE);
                        }
                    };
        }

        View root = (View) topToolbarRoot.getParent();
        View bottomToolbarBrowsing = root.findViewById(R.id.bottom_toolbar_browsing);
        View bottomToolbarButtons = root.findViewById(R.id.bottom_toolbar_buttons);

        mHomeButton = bottomToolbarBrowsing.findViewById(R.id.bottom_home_button);
        if (mHomeButton != null) {
            updateHomeButtonState();
            mHomeButton.setOnLongClickListener(this);

            final OnClickListener homeButtonListener =
                    v -> {
                        if (mHomepageManager.isHomepageEnabled()) {
                            try {
                                BraveActivity.getBraveActivity().setComesFromNewTab(true);
                            } catch (BraveActivity.BraveActivityNotFoundException e) {
                                Log.e(TAG, "HomeButton click", e);
                            }
                            mOriginalHomeButtonRunnable.run();
                        } else {
                            newTabClickListener.onClick(v);
                        }
                    };

            mHomeButton.setOnClickListener(homeButtonListener);
        }

        mBookmarksButton = bottomToolbarBrowsing.findViewById(R.id.bottom_bookmark_button);
        if (mBookmarksButton != null) {
            mBookmarksButton.setOnLongClickListener(this);
        }

        mNewTabButton = bottomToolbarButtons.findViewById(R.id.bottom_new_tab_button);
        if (mNewTabButton != null) {
            mNewTabButton.setOnLongClickListener(this);
        }

        if (mScrollingBottomView != null && activity != null) {
            CompositorViewHolder viewHolder = activity.getCompositorViewHolderSupplier().get();
            assertNonNull(viewHolder);

            LayoutManagerImpl layoutManager = viewHolder.getLayoutManager();
            if (layoutManager != null) {
                mScrollingBottomView.setSwipeDetector(layoutManager.getToolbarSwipeHandler());
            }
        }
    }

    /**
     * @param isVisible Whether the bottom toolbar is visible.
     */
    void setBottomToolbarVisible(boolean isVisible) {
        if (mTabSwitcherModeCoordinator != null) {
            mTabSwitcherModeCoordinator.showToolbarOnTop(!isVisible, true);
        }
        mBrowsingModeCoordinator.onVisibilityChanged(isVisible);
    }

    /**
     * Clean up any state when the bottom toolbar is destroyed.
     */
    void destroy() {
        mBrowsingModeCoordinator.destroy();
        if (mTabSwitcherModeCoordinator != null) {
            mTabSwitcherModeCoordinator.destroy();
            mTabSwitcherModeCoordinator = null;
        }
        if (mLayoutStateProvider != null) {
            assertNonNull(mLayoutStateObserver);
            mLayoutStateProvider.removeObserver(mLayoutStateObserver);
            mLayoutStateProvider = null;
        }
        mThemeColorProvider.destroy();
    }

    private void setLayoutStateProvider(LayoutStateProvider layoutStateProvider) {
        assert mLayoutStateProvider == null : "the mLayoutStateProvider should set at most once.";

        assertNonNull(mLayoutStateObserver);
        mLayoutStateProvider = layoutStateProvider;
        mLayoutStateProvider.addObserver(mLayoutStateObserver);
        // Set layout state provider for browsing mode coordinator to detect tab overview mode
        ((BrowsingModeBottomToolbarCoordinator) mBrowsingModeCoordinator)
                .setLayoutStateProvider(layoutStateProvider);
    }

    public void updateBookmarkButton(boolean isBookmarked, boolean editingAllowed) {
        if (mBrowsingModeCoordinator != null) {
            ((BrowsingModeBottomToolbarCoordinator) mBrowsingModeCoordinator)
                    .updateBookmarkButton(isBookmarked, editingAllowed);
            if (mBookmarkButtonFilled != isBookmarked) {
                // We need to update cached image with new bookmark button state.
                mScrollingBottomView.triggerBitmapCapture(false);
                mBookmarkButtonFilled = isBookmarked;
            }
        }
    }

    @Override
    public boolean onLongClick(View v) {
        if (v == mHomeButton) {
            // It is currently a new tab button when homepage is disabled.
            if (!mHomepageManager.isHomepageEnabled()) {
                showTabPopupMenu(v);
                return true;
            }

        } else if (v == mBookmarksButton) {
            BottomToolbarBookmarksMenu.show(
                    v, mBookmarkModelSupplier, mLocationBarModel, mBookmarkManagerOpener);
            return true;
        } else if (v == mNewTabButton) {
            showTabPopupMenu(v);
            return true;
        }

        return false;
    }

    private void showTabPopupMenu(View anchor) {
        TabModelSelector selector = assertNonNull(mTabModelSelector);
        Context context =
                new ContextThemeWrapper(
                        anchor.getContext(),
                        GlobalNightModeStateProviderHolder.getInstance().isInNightMode()
                                ? R.style.NewTabPopupMenuDark
                                : R.style.NewTabPopupMenuLight);
        PopupMenu popup = new PopupMenu(context, anchor);
        popup.getMenuInflater().inflate(R.menu.new_tab_menu, popup.getMenu());
        popup.getMenu()
                .findItem(R.id.new_tab_menu_id)
                .setVisible(!selector.isIncognitoBrandedModelSelected());
        popup.setOnMenuItemClickListener(
                item -> {
                    int id = item.getItemId();
                    if (id != R.id.new_tab_menu_id && id != R.id.new_incognito_tab_menu_id) {
                        return false;
                    }
                    TabModel model = selector.getModel(id == R.id.new_incognito_tab_menu_id);
                    model.commitAllTabClosures();
                    model.getTabCreator().launchNtp(TabLaunchType.FROM_CHROME_UI);
                    return true;
                });
        popup.show();
    }

    public void updateHomeButtonState() {
        assert (mHomeButton != null);
        if (!mHomepageManager.isHomepageEnabled()) {
            mHomeButton.setImageDrawable(
                    ContextCompat.getDrawable(mContext, R.drawable.new_tab_icon));
            mHomeButton.setEnabled(true);
        } else {
            mHomeButton.setImageDrawable(
                    ContextCompat.getDrawable(mContext, R.drawable.ic_browser_home));
        }
    }

    public boolean isInTabSwitcherMode() {
        return mIsInTabSwitcherMode;
    }

    /** Returns the bottom toolbar menu button view, or null if not present. */
    @Nullable View getMenuButtonView() {
        return mBrowsingModeCoordinator.getMenuButton();
    }
}
