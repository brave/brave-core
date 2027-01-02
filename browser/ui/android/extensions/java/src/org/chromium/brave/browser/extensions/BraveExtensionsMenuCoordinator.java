/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import android.app.Activity;
import android.content.Context;
import android.content.res.Resources;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;

import com.google.android.material.color.MaterialColors;

import org.chromium.base.Callback;
import org.chromium.base.supplier.NullableObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.theme.BraveDynamicColors;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTask;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeature;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeatureKey;
import org.chromium.chrome.browser.ui.extensions.ExtensionAction;
import org.chromium.chrome.browser.ui.extensions.ExtensionActionPopupContents;
import org.chromium.chrome.browser.ui.extensions.ExtensionsToolbarBridge;
import org.chromium.chrome.browser.ui.messages.snackbar.Snackbar;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManager;
import org.chromium.chrome.browser.ui.messages.snackbar.SnackbarManagerProvider;
import org.chromium.chrome.browser.ui.toolbar.InvocationSource;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetContent;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController.ShowContentResult;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetType;
import org.chromium.components.embedder_support.util.UrlConstants;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.display.DisplayAndroid;
import org.chromium.ui.display.DisplayUtil;

import java.util.HashSet;
import java.util.Set;

/** Phone bottom sheet listing the installed extensions, opened from the app menu. */
@NullMarked
public class BraveExtensionsMenuCoordinator implements ChromeAndroidTaskFeature {
    /** Gives access to the window's coordinator, e.g. from its activity. */
    public interface Provider {
        @Nullable BraveExtensionsMenuCoordinator getExtensionsMenuCoordinator();
    }

    private static final BottomSheetType SHEET_TYPE =
            new BottomSheetType.Builder().setUserInitiated(true).build();
    // 50% per design.
    private static final int DISABLED_ICON_ALPHA = 128;

    private final Activity mActivity;
    private final ActivityWindowAndroid mWindowAndroid;
    private final BottomSheetController mBottomSheetController;
    private final NullableObservableSupplier<Tab> mTabSupplier;
    private final Callback<String> mOpenUrl;
    private final Runnable mOpenSettings;
    private final ExtensionsToolbarBridge mBridge;
    private final ExtensionsToolbarBridge.Observer mBridgeObserver =
            new ExtensionsToolbarBridge.Observer() {
                @Override
                public void onActionsInitialized() {
                    updateList();
                }

                @Override
                public void onActionAdded(String actionId) {
                    updateList();
                }

                @Override
                public void onActionRemoved(String actionId) {
                    updateList();
                }

                @Override
                public void onActionUpdated(String actionId) {
                    updateList();
                    // E.g. a VPN extension's icon changing as it connects.
                    if (mPopupSheet != null && actionId.equals(mPopupActionId)) {
                        mPopupSheet.setIcon(getIcon(actionId, getCurrentWebContents()));
                    }
                    if (mActionUpdatedListener != null) {
                        mActionUpdatedListener.onResult(actionId);
                    }
                }
            };
    private @Nullable Callback<String> mActionUpdatedListener;
    // Actions found unable to run on the current page, shown as disabled in the list.
    private final Set<String> mCantRunActionIds = new HashSet<>();
    // Closes the popup when the tab changes, as upstream's toolbar popup does.
    private final Callback<@Nullable Tab> mTabObserver =
            tab -> {
                hidePopup();
                mCantRunActionIds.clear();
                updateList();
            };

    private @Nullable SheetContent mSheetContent;
    private @Nullable BraveExtensionPopupSheet mPopupSheet;
    private @Nullable String mPopupActionId;
    // Native posts a menu close after a "can't run" tap too, but the list stays open for it.
    // Counted, as quick taps can queue several closes.
    private int mMenuClosesToSkip;

    /**
     * Returns the coordinator of {@code task}, creating it as a feature of the task if needed. Null
     * once the task is being destroyed.
     */
    public static @Nullable BraveExtensionsMenuCoordinator from(
            Activity activity,
            ChromeAndroidTask task,
            Profile profile,
            ActivityWindowAndroid windowAndroid,
            BottomSheetController bottomSheetController,
            NullableObservableSupplier<Tab> tabSupplier,
            Callback<String> openUrl,
            Runnable openSettings) {
        // Registered as a task feature so it's destroyed before the profile and the native
        // browser window it depends on.
        return (BraveExtensionsMenuCoordinator)
                task.addFeature(
                        new ChromeAndroidTaskFeatureKey(
                                BraveExtensionsMenuCoordinator.class, profile, windowAndroid),
                        () ->
                                new BraveExtensionsMenuCoordinator(
                                        activity,
                                        windowAndroid,
                                        bottomSheetController,
                                        tabSupplier,
                                        openUrl,
                                        openSettings,
                                        new ExtensionsToolbarBridge(task, profile)));
    }

    @VisibleForTesting
    BraveExtensionsMenuCoordinator(
            Activity activity,
            ActivityWindowAndroid windowAndroid,
            BottomSheetController bottomSheetController,
            NullableObservableSupplier<Tab> tabSupplier,
            Callback<String> openUrl,
            Runnable openSettings,
            ExtensionsToolbarBridge bridge) {
        mActivity = activity;
        mWindowAndroid = windowAndroid;
        mBottomSheetController = bottomSheetController;
        mTabSupplier = tabSupplier;
        mOpenUrl = openUrl;
        mOpenSettings = openSettings;
        mBridge = bridge;
        mBridge.addObserver(mBridgeObserver);
        mBridge.setActionListDelegate(
                new ExtensionsToolbarBridge.ActionListDelegate() {
                    @Override
                    public void triggerPopup(
                            String actionId,
                            ExtensionActionPopupContents popupContents,
                            boolean inspectWithDevTools) {
                        showPopup(actionId, popupContents);
                    }

                    // Native's fallback when the action can't run on the current page.
                    @Override
                    public void showContextMenu(String actionId) {
                        showCantRunSnackbar(actionId);
                    }

                    @Override
                    public boolean hasPoppedOutAction() {
                        return false;
                    }

                    @Override
                    public void hideActivePopup() {
                        hidePopup();
                    }

                    @Override
                    public boolean hasActivePopup() {
                        return mPopupSheet != null;
                    }
                });
        // Native closes the menu after running an action, including one that opens a popup.
        mBridge.setMenuDelegate(
                () -> {
                    if (mMenuClosesToSkip > 0) {
                        mMenuClosesToSkip--;
                        return;
                    }
                    dismissSheet();
                });
        mTabSupplier.addSyncObserver(mTabObserver);
    }

    @Override
    public void onAddedToTask(InitInfo initInfo) {}

    @Override
    public void onFeatureRemoved() {
        mTabSupplier.removeObserver(mTabObserver);
        if (mPopupSheet != null) {
            mPopupSheet.hide(/* animate= */ false);
        }
        if (mSheetContent != null) {
            mBottomSheetController.hideContent(mSheetContent, /* animate= */ false);
        }
        mBridge.setActionListDelegate(null);
        mBridge.setMenuDelegate(null);
        mBridge.removeObserver(mBridgeObserver);
        mBridge.destroy();
    }

    /** Pinned actions, in toolbar order. */
    public String[] getPinnedActionIds() {
        return mBridge.getPinnedActionIds();
    }

    /** Null if there's no such action. */
    public @Nullable String getActionName(String actionId) {
        ExtensionAction action = mBridge.getAction(actionId, getCurrentWebContents());
        return action != null ? action.getName() : null;
    }

    /** Null until the icon has loaded; see {@link #setActionUpdatedListener}. */
    public @Nullable Bitmap getActionIcon(String actionId) {
        return getIcon(actionId, getCurrentWebContents());
    }

    /** Called with an action's id when it changes, e.g. its icon finishes loading. */
    public void setActionUpdatedListener(@Nullable Callback<String> listener) {
        mActionUpdatedListener = listener;
    }

    /** Runs the action as its toolbar button would, e.g. opening its popup. */
    public void executeAction(String actionId) {
        mBridge.executeUserAction(actionId, InvocationSource.TOOLBAR_BUTTON);
    }

    public void showSheet() {
        if (mSheetContent != null) return;

        Context context = getSheetContext();
        FrameLayout view = new SheetContainerView(context);
        LayoutInflater.from(context).inflate(R.layout.brave_extensions_menu_sheet, view, true);
        view.findViewById(R.id.extensions_menu_settings)
                .setOnClickListener(
                        v -> {
                            dismissSheet();
                            mOpenSettings.run();
                        });
        SheetContent content = new SheetContent(view);
        mSheetContent = content;
        mCantRunActionIds.clear();
        // Native may drop a posted close, e.g. if the action went away first.
        mMenuClosesToSkip = 0;
        updateList();
        if (mBottomSheetController.requestShowContentWithResult(content, /* animate= */ true)
                != ShowContentResult.SHOWN) {
            // Don't let a queued menu show later with a stale list.
            mBottomSheetController.hideContent(content, /* animate= */ false);
            mSheetContent = null;
        }
    }

    private void dismissSheet() {
        if (mSheetContent != null) {
            mBottomSheetController.hideContent(mSheetContent, /* animate= */ true);
        }
    }

    private void showPopup(String actionId, ExtensionActionPopupContents popupContents) {
        hidePopup();
        dismissSheet();

        WebContents webContents = getCurrentWebContents();
        ExtensionAction action = mBridge.getAction(actionId, webContents);
        String name = action != null ? action.getName() : "";
        BraveExtensionPopupSheet[] popupSheet = new BraveExtensionPopupSheet[1];
        popupSheet[0] =
                new BraveExtensionPopupSheet(
                        mActivity,
                        getSheetContext(),
                        mWindowAndroid,
                        mBottomSheetController,
                        popupContents,
                        name,
                        getIcon(actionId, webContents),
                        () -> {
                            hidePopup();
                            mOpenUrl.onResult(UrlConstants.CHROME_EXTENSIONS_ID_URL + actionId);
                        },
                        () -> {
                            if (mPopupSheet != popupSheet[0]) return;
                            mPopupSheet = null;
                            mPopupActionId = null;
                        });
        mPopupSheet = popupSheet[0];
        mPopupActionId = actionId;
        mPopupSheet.load();
    }

    private void hidePopup() {
        if (mPopupSheet != null) {
            mPopupSheet.hide(/* animate= */ true);
        }
    }

    private void showCantRunSnackbar(String actionId) {
        mMenuClosesToSkip++;
        if (mCantRunActionIds.add(actionId)) updateList();
        ExtensionAction action = mBridge.getAction(actionId, getCurrentWebContents());
        SnackbarManager snackbarManager = SnackbarManagerProvider.from(mWindowAndroid);
        if (action == null || snackbarManager == null) return;
        snackbarManager.showSnackbar(
                Snackbar.make(
                        mActivity.getString(
                                R.string.brave_extensions_popup_cant_run, action.getName()),
                        /* controller= */ null,
                        Snackbar.TYPE_NOTIFICATION,
                        Snackbar.UMA_UNKNOWN));
    }

    private @Nullable WebContents getCurrentWebContents() {
        Tab tab = mTabSupplier.get();
        return tab != null ? tab.getWebContents() : null;
    }

    // The layout colors resolve against the dynamic color overlay when it's on.
    private Context getSheetContext() {
        return BraveDynamicColors.isDynamicColorsEnabled()
                ? mActivity
                : new ContextThemeWrapper(mActivity, R.style.BraveExtensionsMenuSheetStaticColors);
    }

    // Same canvas spec as the toolbar's ExtensionActionIconUtil, which isn't visible here.
    private @Nullable Bitmap getIcon(String actionId, @Nullable WebContents webContents) {
        DisplayAndroid display = mWindowAndroid.getDisplay();
        int iconSize =
                mActivity
                        .getResources()
                        .getDimensionPixelSize(
                                R.dimen.brave_extensions_menu_sheet_icon_canvas_size);
        int iconSizeDp = DisplayUtil.pxToDp(display, iconSize);
        return mBridge.getIcon(
                actionId, webContents, iconSizeDp, iconSizeDp, display.getDipScale());
    }

    private void updateList() {
        if (mSheetContent == null) return;
        View content = mSheetContent.getContentView();

        ViewGroup list = content.findViewById(R.id.extensions_menu_list);
        list.removeAllViews();
        WebContents webContents = getCurrentWebContents();
        LayoutInflater inflater = LayoutInflater.from(content.getContext());
        Resources res = mActivity.getResources();
        int iconSize =
                res.getDimensionPixelSize(R.dimen.brave_extensions_menu_sheet_icon_canvas_size);
        for (String actionId : mBridge.getAllActionIds()) {
            ExtensionAction action = mBridge.getAction(actionId, webContents);
            if (action == null) continue;

            TextView row =
                    (TextView)
                            inflater.inflate(
                                    R.layout.brave_extensions_menu_sheet_item, list, false);
            row.setText(action.getName());
            row.setOnClickListener(
                    v -> mBridge.executeUserAction(actionId, InvocationSource.MENU_ENTRY));
            // Kept tappable so the snackbar can explain why.
            boolean cantRun = mCantRunActionIds.contains(actionId);
            if (cantRun) row.setTextAppearance(R.style.BraveExtensionsMenuSheetItemDisabled);
            Bitmap icon = getIcon(actionId, webContents);
            if (icon != null) {
                // Sized to the canvas the icon is rendered at.
                BitmapDrawable drawable = new BitmapDrawable(res, icon);
                drawable.setBounds(0, 0, iconSize, iconSize);
                if (cantRun) drawable.setAlpha(DISABLED_ICON_ALPHA);
                row.setCompoundDrawablesRelative(drawable, null, null, null);
            }
            list.addView(row);
        }
    }

    /**
     * The sheet measures its content with an exact height when laid out. This turns it into an
     * at-most height so the list only shrinks to fit. Also keeps the list above the navigation bar.
     */
    private static class SheetContainerView extends FrameLayout {
        SheetContainerView(Context context) {
            super(context);
        }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            BraveExtensionsSheetUtils.updateBottomInsetPadding(this);
            if (MeasureSpec.getMode(heightMeasureSpec) == MeasureSpec.EXACTLY) {
                heightMeasureSpec =
                        MeasureSpec.makeMeasureSpec(
                                MeasureSpec.getSize(heightMeasureSpec), MeasureSpec.AT_MOST);
            }
            super.onMeasure(widthMeasureSpec, heightMeasureSpec);
        }
    }

    private class SheetContent implements BottomSheetContent {
        private final View mContentView;
        private final View mScrollView;
        private final int mBackgroundColor;

        SheetContent(View contentView) {
            mContentView = contentView;
            mScrollView = contentView.findViewById(R.id.extensions_menu_scroll_view);
            mBackgroundColor =
                    MaterialColors.getColor(contentView, R.attr.colorSurfaceContainerLow);
        }

        @Override
        public View getContentView() {
            return mContentView;
        }

        @Override
        public @Nullable View getToolbarView() {
            return null;
        }

        @Override
        public int getVerticalScrollOffset() {
            return mScrollView.getScrollY();
        }

        @Override
        public void destroy() {
            // Called once the sheet is dismissed.
            if (mSheetContent != this) return;
            mSheetContent = null;
        }

        @Override
        public BottomSheetType getSheetType() {
            return SHEET_TYPE;
        }

        @Override
        public boolean swipeToDismissEnabled() {
            return true;
        }

        @Override
        public float getHalfHeightRatio() {
            return HeightMode.DISABLED;
        }

        @Override
        public float getFullHeightRatio() {
            return HeightMode.WRAP_CONTENT;
        }

        @Override
        public int getSheetBackgroundColorOverride() {
            return mBackgroundColor;
        }

        @Override
        public boolean showHandlebar() {
            return true;
        }

        // Covering otherwise follows the scrim's visibility, which can go stale when one sheet
        // hides as the next shows.
        @Override
        public boolean coversBottomControls() {
            return true;
        }

        // Announces the sheet by its title, as upstream does for several sheets.
        @Override
        public @StringRes int getSheetHalfHeightAccessibilityStringId() {
            return R.string.menu_extensions;
        }

        @Override
        public @StringRes int getSheetFullHeightAccessibilityStringId() {
            return R.string.menu_extensions;
        }

        @Override
        public @StringRes int getSheetClosedAccessibilityStringId() {
            return R.string.menu_extensions;
        }
    }
}
