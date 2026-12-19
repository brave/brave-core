/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import android.app.Activity;
import android.graphics.Rect;
import android.view.View;
import android.view.ViewTreeObserver;

import org.chromium.build.annotations.NullMarked;
import org.chromium.content_public.browser.WebContents;

/**
 * Fits a side panel shown in the tablet toolbar's popup to the visible space below the popup's top,
 * so the keyboard or a short window doesn't cover its bottom. The popup window doesn't resize for
 * the keyboard, and a side panel fills whatever height it's given.
 */
@NullMarked
public class BraveSidePanelPopupFitter
        implements View.OnAttachStateChangeListener, ViewTreeObserver.OnGlobalLayoutListener {
    // Matches kSidePanelSize in brave_extension_popup_bounds.cc.
    private static final int MAX_WIDTH_DP = 400;
    private static final int MAX_HEIGHT_DP = 600;

    private final View mActivityView;
    private final WebContents mWebContents;
    private final View mContentView;
    private final Rect mVisibleFrame = new Rect();
    private final int[] mLocation = new int[2];
    private int mWidthDp;
    private int mHeightDp;

    /** Fits `contentView` while it's shown, if `webContents` is a side panel. */
    public static void maybeAttach(Activity activity, WebContents webContents, View contentView) {
        if (!BraveExtensionPopupBounds.isSidePanel(webContents)) {
            return;
        }
        contentView.addOnAttachStateChangeListener(
                new BraveSidePanelPopupFitter(activity, webContents, contentView));
    }

    private BraveSidePanelPopupFitter(
            Activity activity, WebContents webContents, View contentView) {
        mActivityView = activity.getWindow().getDecorView();
        mWebContents = webContents;
        mContentView = contentView;
    }

    @Override
    public void onViewAttachedToWindow(View view) {
        // The popup's own layout fits it once shown. The activity's window, unlike the popup's,
        // lays out again when the keyboard shows or hides.
        view.getViewTreeObserver().addOnGlobalLayoutListener(this);
        mActivityView.getViewTreeObserver().addOnGlobalLayoutListener(this);
    }

    @Override
    public void onViewDetachedFromWindow(View view) {
        view.getViewTreeObserver().removeOnGlobalLayoutListener(this);
        mActivityView.getViewTreeObserver().removeOnGlobalLayoutListener(this);
    }

    @Override
    public void onGlobalLayout() {
        if (mWebContents.isDestroyed()) {
            return;
        }
        mActivityView.getWindowVisibleDisplayFrame(mVisibleFrame);
        mContentView.getLocationOnScreen(mLocation);
        float density = mContentView.getResources().getDisplayMetrics().density;
        int widthDp = Math.min(MAX_WIDTH_DP, (int) (mVisibleFrame.width() / density));
        int heightDp =
                Math.min(MAX_HEIGHT_DP, (int) ((mVisibleFrame.bottom - mLocation[1]) / density));
        if (widthDp == mWidthDp && heightDp == mHeightDp) {
            return;
        }
        mWidthDp = widthDp;
        mHeightDp = heightDp;
        BraveExtensionPopupBounds.set(mWebContents, widthDp, widthDp, heightDp, heightDp);
    }
}
