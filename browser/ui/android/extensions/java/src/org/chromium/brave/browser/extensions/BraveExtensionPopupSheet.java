/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.LayoutInflater;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.TextView;

import androidx.annotation.StringRes;

import com.google.android.material.color.MaterialColors;

import org.chromium.base.version_info.VersionInfo;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ui.extensions.ExtensionActionPopupContents;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetContent;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetController.ShowContentResult;
import org.chromium.components.browser_ui.bottomsheet.BottomSheetType;
import org.chromium.components.embedder_support.view.ContentView;
import org.chromium.components.thinwebview.ThinWebView;
import org.chromium.components.thinwebview.ThinWebViewAttachParams;
import org.chromium.components.thinwebview.ThinWebViewConstraints;
import org.chromium.components.thinwebview.ThinWebViewFactory;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.ViewAndroidDelegate;
import org.chromium.ui.base.WindowAndroid;
import org.chromium.ui.base.WindowAndroid.KeyboardShortcutsDelegate;
import org.chromium.ui.display.DisplayUtil;
import org.chromium.ui.modaldialog.ModalDialogManager;

/**
 * Phone bottom sheet hosting an extension action's popup, or its side panel, with a header for the
 * extension's name, settings and close buttons. It owns the popup and shows once the popup has
 * loaded.
 */
@NullMarked
class BraveExtensionPopupSheet implements BottomSheetContent {
    private static final BottomSheetType SHEET_TYPE =
            new BottomSheetType.Builder().setUserInitiated(true).build();
    // A popup narrower than the fill width is zoomed in up to this to fill it. One that needs
    // more is laid out at the fill width instead.
    private static final double MAX_ZOOM_FACTOR = 1.5;
    // Zoomed popups stop this short of the fill width, so a popup that reaches it has grown.
    private static final int ZOOMED_WIDTH_MARGIN_DP = 2;
    // Absorbs rounding in the reported width.
    private static final double ZOOM_FACTOR_TOLERANCE = 0.02;
    // Matches kMinSize in brave_extension_popup_bounds.cc.
    private static final int MIN_SIZE_DP = 25;
    // A zoomed popup at the min height can report a bit more, as its CSS height is rounded.
    private static final int MIN_HEIGHT_ROUNDING_DP = 2;
    // A popup's reported size can be off for a while after loading, e.g. until it renders.
    private static final long SETTLE_DELAY_MS = 500;

    private final Activity mActivity;
    private final WindowAndroid mWindowAndroid;
    private final BottomSheetController mBottomSheetController;
    private final ExtensionActionPopupContents mContents;
    private final ActivityWindowAndroid mPopupWindowAndroid;
    private final ContentView mContentView;
    private final ThinWebView mThinWebView;
    private final PopupSheetView mSheetView;
    private final View mHeader;
    private final ImageView mIconView;
    private final ViewGroup mPopupContainer;
    private final int mBackgroundColor;
    private final Runnable mOnDestroyed;
    // A side panel fills the sheet instead of sizing it to its content.
    private final boolean mIsSidePanel;
    private final int[] mHeaderLocation = new int[2];
    private final Runnable mFillHeightCheck = this::fillHeightIfCollapsed;
    private final Runnable mFillWidthCheck = this::fillWidthIfTooNarrow;

    // The popup's size, as last reported by the renderer. 0 until then.
    private int mPopupWidthDp;
    private int mPopupHeightDp;
    private int mPopupHeightPx;
    private double mZoomFactor = 1;
    // Set until the popup reports its size at the new zoom.
    private boolean mZoomPending;
    // Set once a loaded popup's settled width needs more than MAX_ZOOM_FACTOR, until the fill
    // width changes.
    private boolean mFillWidth;
    // Set once the popup's width has gone unchanged for SETTLE_DELAY_MS.
    private boolean mWidthSettled;
    // Set once a loaded popup stays at the min height, e.g. one sized to the viewport.
    private boolean mFillHeight;
    private boolean mLoaded;
    // Bounds last sent to native, in dp.
    private int mBoundsWidthDp;
    private int mBoundsMaxHeightDp;
    // The width, in dp, narrower popups are zoomed or stretched to: the portrait sheet's, so
    // they look the same in a wider landscape sheet.
    private int mFillWidthDp;
    private boolean mDestroyed;

    /**
     * @param context The context to inflate the header with.
     * @param contents The popup. The sheet takes ownership of it.
     * @param name The extension's name.
     * @param icon The extension's icon, rendered at the menu sheet's icon canvas size.
     * @param onSettingsClicked Called when the settings button is tapped.
     * @param onDestroyed Called once the sheet has released the popup.
     */
    BraveExtensionPopupSheet(
            Activity activity,
            Context context,
            WindowAndroid windowAndroid,
            BottomSheetController bottomSheetController,
            ExtensionActionPopupContents contents,
            String name,
            @Nullable Bitmap icon,
            Runnable onSettingsClicked,
            Runnable onDestroyed) {
        mActivity = activity;
        mWindowAndroid = windowAndroid;
        mBottomSheetController = bottomSheetController;
        mContents = contents;
        mOnDestroyed = onDestroyed;

        mSheetView = new PopupSheetView(context);
        LayoutInflater.from(context)
                .inflate(R.layout.brave_extensions_popup_sheet, mSheetView, true);
        mHeader = mSheetView.findViewById(R.id.extensions_popup_header);
        mPopupContainer = mSheetView.findViewById(R.id.extensions_popup_content);
        mBackgroundColor = MaterialColors.getColor(mSheetView, R.attr.colorSurfaceContainerLow);

        TextView title = mSheetView.findViewById(R.id.extensions_popup_title);
        title.setText(name);
        mIconView = mSheetView.findViewById(R.id.extensions_popup_icon);
        setIcon(icon);
        mSheetView
                .findViewById(R.id.extensions_popup_settings)
                .setOnClickListener(v -> onSettingsClicked.run());
        mSheetView.findViewById(R.id.extensions_popup_close).setOnClickListener(v -> hide(true));

        // Same setup as upstream's toolbar popup, ExtensionActionPopup.
        WebContents webContents = contents.getWebContents();
        mIsSidePanel = BraveExtensionPopupBounds.isSidePanel(webContents);
        mContentView = ContentView.createContentView(activity, webContents);
        webContents.setDelegates(
                VersionInfo.getProductVersion(),
                ViewAndroidDelegate.createBasicDelegate(mContentView),
                mContentView,
                windowAndroid,
                WebContents.createDefaultInternalsHolder());
        mPopupWindowAndroid =
                new ActivityWindowAndroid(
                        activity,
                        /* listenToActivityState= */ true,
                        assumeNonNull(windowAndroid.getIntentRequestTracker()),
                        /* insetObserver= */ null,
                        /* occlusionTrackingAllowed= */ true) {
                    @Override
                    public @Nullable ModalDialogManager getModalDialogManager() {
                        return windowAndroid.getModalDialogManager();
                    }
                };
        mThinWebView =
                ThinWebViewFactory.create(
                        activity, new ThinWebViewConstraints(), mPopupWindowAndroid);
        mThinWebView.attachWebContents(
                webContents, mContentView, new ThinWebViewAttachParams.Builder().build());
        mPopupContainer.addView(
                mThinWebView.getView(),
                new FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        Gravity.CENTER_HORIZONTAL));

        contents.setDelegate(new ContentsDelegate());

        // The sheet's own measure pass refines these once it shows.
        mSheetView.measure(
                View.MeasureSpec.makeMeasureSpec(
                        mBottomSheetController.getMaxSheetWidth(), View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(
                        mBottomSheetController.getMaxSheetHeight(), View.MeasureSpec.AT_MOST));
        updateBounds();
    }

    /** Keeps the current icon if {@code icon} is null, e.g. not loaded yet. */
    void setIcon(@Nullable Bitmap icon) {
        if (icon != null) mIconView.setImageBitmap(icon);
    }

    /** Loads the popup. The sheet shows once it has loaded. */
    void load() {
        mContents.loadInitialPage();
    }

    /** Hides the sheet, or releases the popup right away if the sheet isn't showing. */
    void hide(boolean animate) {
        if (mBottomSheetController.getCurrentSheetContent() == this) {
            // destroy() is called once hidden.
            mBottomSheetController.hideContent(this, animate);
            return;
        }
        // Drops it from the queue in case it was requested while another sheet was showing.
        mBottomSheetController.hideContent(this, /* animate= */ false);
        destroy();
    }

    /** Sends the popup's max width and the height left for it to native, if changed. */
    private void updateBounds() {
        if (mDestroyed) return;
        int widthPx = mSheetView.mMeasuredWidthPx;
        int maxHeightPx = getMaxPopupHeightPx();
        if (widthPx <= 0 || maxHeightPx <= 0) return;

        int widthDp = DisplayUtil.pxToDp(mWindowAndroid.getDisplay(), widthPx);
        int fillWidthDp =
                Math.min(
                        widthDp, mActivity.getResources().getConfiguration().smallestScreenWidthDp);
        int maxHeightDp = DisplayUtil.pxToDp(mWindowAndroid.getDisplay(), maxHeightPx);
        if (widthDp == mBoundsWidthDp
                && fillWidthDp == mFillWidthDp
                && maxHeightDp == mBoundsMaxHeightDp) {
            return;
        }
        // Re-measured at its own width.
        if (fillWidthDp != mFillWidthDp) {
            mFillWidth = false;
            mWidthSettled = false;
        }
        mBoundsWidthDp = widthDp;
        mFillWidthDp = fillWidthDp;
        mBoundsMaxHeightDp = maxHeightDp;
        sendBounds();
        // The popup may not resize, e.g. when the sheet only widened.
        updateZoom();
    }

    private void sendBounds() {
        int minWidthDp = mIsSidePanel ? mBoundsWidthDp : mFillWidth ? mFillWidthDp : 0;
        BraveExtensionPopupBounds.set(
                mContents.getWebContents(),
                minWidthDp,
                mBoundsWidthDp,
                mIsSidePanel || mFillHeight ? mBoundsMaxHeightDp : 0,
                mBoundsMaxHeightDp);
    }

    /** Zooms a popup narrower than the fill width in to fill it, up to MAX_ZOOM_FACTOR. */
    private void updateZoom() {
        if (mDestroyed
                || mIsSidePanel
                || mZoomPending
                || mFillWidth
                // A blank page, e.g. before the popup renders, has nothing to fit.
                || mPopupWidthDp <= MIN_SIZE_DP
                || mFillWidthDp <= 0) {
            return;
        }
        mSheetView.removeCallbacks(mFillWidthCheck);
        double zoomFactor = 1;
        // At the fill width it may have grown, so it's re-measured unzoomed.
        if (mPopupWidthDp < mFillWidthDp) {
            double unzoomedWidthDp = mPopupWidthDp / mZoomFactor;
            double fillFactor = (mFillWidthDp - ZOOMED_WIDTH_MARGIN_DP) / unzoomedWidthDp;
            // Often a responsive popup at its narrowest. Waits for the width to settle after
            // loading, as one reported while rendering or before a new zoom applies can be off.
            if (fillFactor > MAX_ZOOM_FACTOR && mLoaded) {
                if (!mWidthSettled) {
                    mSheetView.postDelayed(mFillWidthCheck, SETTLE_DELAY_MS);
                    return;
                }
                mFillWidth = true;
                sendBounds();
            } else {
                zoomFactor = Math.max(1, Math.min(fillFactor, MAX_ZOOM_FACTOR));
            }
        }
        if (Math.abs(zoomFactor - mZoomFactor) < ZOOM_FACTOR_TOLERANCE) return;
        mZoomFactor = zoomFactor;
        mZoomPending = true;
        BraveExtensionPopupBounds.setZoomFactor(mContents.getWebContents(), zoomFactor);
    }

    private void fillWidthIfTooNarrow() {
        mWidthSettled = true;
        updateZoom();
    }

    // A blank page is at the min width too.
    private boolean isCollapsed() {
        return mPopupWidthDp > MIN_SIZE_DP
                && mPopupHeightDp > 0
                && mPopupHeightDp <= MIN_SIZE_DP + MIN_HEIGHT_ROUNDING_DP;
    }

    /**
     * Fills the sheet's height with a loaded popup that stays at the min height, e.g. one sized to
     * the viewport.
     */
    private void updateFillHeight() {
        mSheetView.removeCallbacks(mFillHeightCheck);
        if (mDestroyed || mIsSidePanel || mFillHeight || !mLoaded || !isCollapsed()) return;
        mSheetView.postDelayed(mFillHeightCheck, SETTLE_DELAY_MS);
    }

    private void fillHeightIfCollapsed() {
        if (mDestroyed || mFillHeight || !isCollapsed()) return;
        mFillHeight = true;
        sendBounds();
    }

    private int getMaxPopupHeightPx() {
        return mSheetView.mAvailableHeightPx
                - mHeader.getMeasuredHeight()
                - mSheetView.getPaddingBottom();
    }

    private void updatePopupHeight() {
        if (mPopupHeightPx <= 0) return;
        int maxHeightPx = getMaxPopupHeightPx();
        int heightPx = maxHeightPx > 0 ? Math.min(mPopupHeightPx, maxHeightPx) : mPopupHeightPx;
        ViewGroup.LayoutParams params = mPopupContainer.getLayoutParams();
        if (params.height == heightPx) return;
        params.height = heightPx;
        mPopupContainer.setLayoutParams(params);
    }

    // A popup narrower than the sheet is centered in it.
    private void updatePopupWidth() {
        if (mPopupWidthDp <= 0) return;
        int widthPx = DisplayUtil.dpToPx(mWindowAndroid.getDisplay(), mPopupWidthDp);
        View view = mThinWebView.getView();
        ViewGroup.LayoutParams params = view.getLayoutParams();
        if (params.width == widthPx) return;
        params.width = widthPx;
        view.setLayoutParams(params);
    }

    @Override
    public View getContentView() {
        return mSheetView;
    }

    @Override
    public @Nullable View getToolbarView() {
        return null;
    }

    @Override
    public int getVerticalScrollOffset() {
        // Popups often scroll an inner element, which the page's scroll offset doesn't reflect,
        // so swipes in the popup are always left to it. canDragSheet() keeps the header draggable.
        return mDestroyed ? 0 : 1;
    }

    @Override
    public boolean canDragSheet(@Nullable MotionEvent event) {
        if (event == null) return false;
        // Covers the handlebar too, which sits above the header.
        mHeader.getLocationOnScreen(mHeaderLocation);
        return event.getRawY() < mHeaderLocation[1] + mHeader.getHeight();
    }

    @Override
    public void destroy() {
        if (mDestroyed) return;
        mDestroyed = true;
        mSheetView.removeCallbacks(mFillHeightCheck);
        mSheetView.removeCallbacks(mFillWidthCheck);
        mContents.setDelegate(null);
        mThinWebView.destroy();
        mPopupWindowAndroid.destroy();
        mContents.destroy();
        mOnDestroyed.run();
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

    private class ContentsDelegate implements ExtensionActionPopupContents.Delegate {
        @Override
        public void resizeDueToAutoResize(int width, int height) {
            if (width != mPopupWidthDp) mWidthSettled = false;
            mPopupWidthDp = width;
            mZoomPending = false;
            mPopupHeightDp = height;
            mPopupHeightPx = DisplayUtil.dpToPx(mWindowAndroid.getDisplay(), height);
            updatePopupWidth();
            updatePopupHeight();
            updateFillHeight();
            updateZoom();
        }

        @Override
        public boolean handleKeyboardEvent(@Nullable KeyEvent event) {
            // Same as upstream's ExtensionActionPopup.
            if (event == null) return false;
            if (mActivity instanceof KeyboardShortcutsDelegate delegate
                    && delegate.handleKeyboardEvent(event)) {
                return true;
            }
            // Keeps unhandled events from being dispatched back to the popup in a loop.
            if (event.getAction() == KeyEvent.ACTION_DOWN) {
                return mActivity.onKeyDown(event.getKeyCode(), event);
            }
            return false;
        }

        @Override
        public void onLoaded() {
            mLoaded = true;
            updateFillHeight();
            updateZoom();
            if (mBottomSheetController.requestShowContentWithResult(
                            BraveExtensionPopupSheet.this, /* animate= */ true)
                    != ShowContentResult.SHOWN) {
                // Don't let a queued popup show later against a stale page.
                hide(/* animate= */ false);
                return;
            }
            mContentView.requestFocus();
        }

        @Override
        public void onClose() {
            hide(true);
        }
    }

    /**
     * Records the sheet width and the height the sheet allows its content, which it passes as an
     * at-most height when it measures the content to wrap it. Otherwise measures the content with
     * an at-most height too, so it only grows as tall as the popup.
     */
    private class PopupSheetView extends FrameLayout {
        private int mMeasuredWidthPx;
        private int mAvailableHeightPx;

        PopupSheetView(Context context) {
            super(context);
        }

        @Override
        protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
            int paddingBottom = getPaddingBottom();
            BraveExtensionsSheetUtils.updateBottomInsetPadding(this);
            int widthPx = MeasureSpec.getSize(widthMeasureSpec);
            int heightMode = MeasureSpec.getMode(heightMeasureSpec);
            boolean changed = widthPx != mMeasuredWidthPx || paddingBottom != getPaddingBottom();
            mMeasuredWidthPx = widthPx;
            if (heightMode == MeasureSpec.AT_MOST) {
                int availableHeightPx =
                        Math.min(
                                MeasureSpec.getSize(heightMeasureSpec),
                                mBottomSheetController.getMaxSheetHeight());
                changed |= availableHeightPx != mAvailableHeightPx;
                mAvailableHeightPx = availableHeightPx;
            } else if (heightMode == MeasureSpec.EXACTLY) {
                heightMeasureSpec =
                        MeasureSpec.makeMeasureSpec(
                                MeasureSpec.getSize(heightMeasureSpec), MeasureSpec.AT_MOST);
            }
            updatePopupHeight();
            super.onMeasure(widthMeasureSpec, heightMeasureSpec);
            // The header's height is known once measured. Sent after the measure pass, as it
            // reaches into the renderer.
            if (changed) post(BraveExtensionPopupSheet.this::updateBounds);
        }
    }
}
