/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.custom_layout.popup_window_tooltip;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.os.Looper;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;

import org.chromium.base.test.BaseRobolectricTestRunner;

import java.time.Duration;

/** Unit tests for {@link PopupWindowTooltip}. */
@RunWith(BaseRobolectricTestRunner.class)
public class PopupWindowTooltipTest {
    private static final Duration SHOW_SETTLE_DURATION = Duration.ofMillis(100);
    private static final Duration DISMISS_SETTLE_DURATION = Duration.ofSeconds(1);
    private static final long FADE_IN_DURATION_MS = 1000;

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private PopupWindowTooltip.OnDismissListener mOnDismissListener;

    private Activity mActivity;
    private View mAnchorView;
    private View mContentView;

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(Activity.class).setup().get();
        FrameLayout rootView = new FrameLayout(mActivity);
        mAnchorView = new View(mActivity);
        rootView.addView(mAnchorView);
        mActivity.setContentView(rootView);
    }

    private PopupWindowTooltip createTooltip() {
        mContentView = new TextView(mActivity);
        return new PopupWindowTooltip.Builder(mActivity)
                .anchorView(mAnchorView)
                .contentView(mContentView)
                .build();
    }

    private PopupWindowTooltip.Builder createTooltipThatBecomesInvisibleBeforeDismissBuilder() {
        mContentView = new TextView(mActivity);
        return new PopupWindowTooltip.Builder(mActivity)
                .anchorView(mAnchorView)
                .contentView(mContentView)
                .invisibleBeforeDismiss(true);
    }

    private PopupWindowTooltip showTooltip(PopupWindowTooltip.Builder builder) {
        PopupWindowTooltip tooltip = builder.build();
        tooltip.show();
        shadowOf(Looper.getMainLooper()).idleFor(SHOW_SETTLE_DURATION);
        return tooltip;
    }

    private PopupWindowTooltip showTooltipThatBecomesInvisibleBeforeDismiss() {
        return showTooltip(createTooltipThatBecomesInvisibleBeforeDismissBuilder());
    }

    private void dispatchTouch(int action, float x, float y) {
        long now = SystemClock.uptimeMillis();
        MotionEvent event = MotionEvent.obtain(now, now, action, x, y, 0);
        mContentView.getRootView().dispatchTouchEvent(event);
        event.recycle();
    }

    private void dispatchOutsideTouch() {
        dispatchTouch(MotionEvent.ACTION_OUTSIDE, 0, 0);
    }

    private void dispatchTouchDownOutsidePopupWindow() {
        dispatchTouch(MotionEvent.ACTION_DOWN, -1, -1);
    }

    private void dispatchTouchDownInsidePopupWindow() {
        View popupDecorView = mContentView.getRootView();
        dispatchTouch(
                MotionEvent.ACTION_DOWN,
                popupDecorView.getWidth() / 2f,
                popupDecorView.getHeight() / 2f);
    }

    @Test
    public void testShowsTooltipAfterPostedShowRuns() {
        PopupWindowTooltip tooltip = createTooltip();

        tooltip.show();
        shadowOf(Looper.getMainLooper()).idle();

        assertTrue(tooltip.isShowing());
    }

    @Test
    public void testDoesNotShowTooltipWhenDismissedBeforePostedShowRuns() {
        PopupWindowTooltip tooltip = createTooltip();

        tooltip.show();
        tooltip.dismiss();
        shadowOf(Looper.getMainLooper()).idle();

        assertFalse(tooltip.isShowing());
    }

    @Test
    public void testDoesNotShowTooltipWithFadeInWhenDismissedBeforePostedShowRuns() {
        PopupWindowTooltip tooltip = createTooltip();

        tooltip.showWithFadeIn(100);
        tooltip.dismiss();
        shadowOf(Looper.getMainLooper()).idle();

        assertFalse(tooltip.isShowing());
    }

    @Test
    public void testIsDismissedWhileShowIsPending() {
        PopupWindowTooltip tooltip = createTooltip();

        tooltip.show();

        // show() only posts the popup; it is not on screen until the main looper runs the post.
        // Callers that guard on isShowing() would skip dismissing it in this window.
        assertFalse(tooltip.isShowing());
        assertFalse(tooltip.isDismissed());

        tooltip.dismiss();
        assertTrue(tooltip.isDismissed());
    }

    @Test
    public void testShowsContentOfTooltipThatBecomesInvisibleBeforeDismiss() {
        showTooltipThatBecomesInvisibleBeforeDismiss();

        assertTrue(mContentView.isShown());
    }

    @Test
    public void testStopsShowingTooltipImmediatelyOnDismissWithoutInvisibleBeforeDismiss() {
        PopupWindowTooltip tooltip = createTooltip();
        tooltip.show();
        shadowOf(Looper.getMainLooper()).idleFor(SHOW_SETTLE_DURATION);

        tooltip.dismiss();

        assertFalse(tooltip.isShowing());
    }

    @Test
    public void testKeepsPopupWindowShowingUntilRemovedOnDismiss() {
        PopupWindowTooltip tooltip = showTooltipThatBecomesInvisibleBeforeDismiss();

        tooltip.dismiss();

        assertTrue(tooltip.isShowing());
    }

    @Test
    public void testDoesNotNotifyDismissListenerBeforePopupWindowIsRemoved() {
        PopupWindowTooltip tooltip =
                showTooltip(
                        createTooltipThatBecomesInvisibleBeforeDismissBuilder()
                                .onDismissListener(mOnDismissListener));

        tooltip.dismiss();

        verify(mOnDismissListener, never()).onDismiss(any());
    }

    @Test
    public void testNotifiesDismissListenerOnceAfterPopupWindowIsRemoved() {
        PopupWindowTooltip tooltip =
                showTooltip(
                        createTooltipThatBecomesInvisibleBeforeDismissBuilder()
                                .onDismissListener(mOnDismissListener));

        tooltip.dismiss();
        tooltip.dismiss();
        shadowOf(Looper.getMainLooper()).idleFor(DISMISS_SETTLE_DURATION);

        verify(mOnDismissListener).onDismiss(tooltip);
    }

    @Test
    public void testMakesTooltipInvisibleBeforeRemovingPopupWindowWhenDismissed() {
        PopupWindowTooltip tooltip = showTooltipThatBecomesInvisibleBeforeDismiss();

        tooltip.dismiss();

        assertTrue(mContentView.isAttachedToWindow());
        assertFalse(mContentView.isShown());
    }

    @Test
    public void testRemovesPopupWindowAfterTooltipBecomesInvisibleWhenDismissed() {
        PopupWindowTooltip tooltip = showTooltipThatBecomesInvisibleBeforeDismiss();

        tooltip.dismiss();
        shadowOf(Looper.getMainLooper()).idleFor(DISMISS_SETTLE_DURATION);

        assertFalse(mContentView.isAttachedToWindow());
    }

    @Test
    public void testMakesTooltipInvisibleBeforeRemovingPopupWindowOnOutsideTouch() {
        PopupWindowTooltip tooltip = showTooltipThatBecomesInvisibleBeforeDismiss();

        dispatchOutsideTouch();

        assertTrue(tooltip.isDismissed());
        assertTrue(mContentView.isAttachedToWindow());
        assertFalse(mContentView.isShown());
    }

    @Test
    public void testRemovesPopupWindowAfterTooltipBecomesInvisibleOnOutsideTouch() {
        showTooltipThatBecomesInvisibleBeforeDismiss();

        dispatchOutsideTouch();
        shadowOf(Looper.getMainLooper()).idleFor(DISMISS_SETTLE_DURATION);

        assertFalse(mContentView.isAttachedToWindow());
    }

    @Test
    public void testMakesTooltipInvisibleBeforeRemovingPopupWindowOnTouchDownOutside() {
        PopupWindowTooltip tooltip =
                showTooltip(
                        createTooltipThatBecomesInvisibleBeforeDismissBuilder()
                                .dismissOnInsideTouch(false));

        dispatchTouchDownOutsidePopupWindow();

        assertTrue(tooltip.isDismissed());
        assertTrue(mContentView.isAttachedToWindow());
        assertFalse(mContentView.isShown());
    }

    @Test
    public void testRemovesPopupWindowAfterTooltipBecomesInvisibleOnTouchDownOutside() {
        showTooltip(
                createTooltipThatBecomesInvisibleBeforeDismissBuilder()
                        .dismissOnInsideTouch(false));

        dispatchTouchDownOutsidePopupWindow();
        shadowOf(Looper.getMainLooper()).idleFor(DISMISS_SETTLE_DURATION);

        assertFalse(mContentView.isAttachedToWindow());
    }

    @Test
    public void testDoesNotDismissTooltipOnTouchDownInsidePopupWindow() {
        PopupWindowTooltip tooltip =
                showTooltip(
                        createTooltipThatBecomesInvisibleBeforeDismissBuilder()
                                .dismissOnInsideTouch(false));

        dispatchTouchDownInsidePopupWindow();

        assertFalse(tooltip.isDismissed());
        assertTrue(mContentView.isAttachedToWindow());
    }

    @Test
    public void testDoesNotDismissTooltipOnTouchDownOutsideWhenOutsideTouchDismissalIsDisabled() {
        PopupWindowTooltip tooltip =
                showTooltip(
                        createTooltipThatBecomesInvisibleBeforeDismissBuilder()
                                .dismissOnOutsideTouch(false));

        dispatchTouchDownOutsidePopupWindow();

        assertFalse(tooltip.isDismissed());
        assertTrue(mContentView.isAttachedToWindow());
    }

    @Test
    public void testMakesTooltipInvisibleBeforeRemovingPopupWindowWhenDismissedDuringFadeIn() {
        PopupWindowTooltip tooltip =
                createTooltipThatBecomesInvisibleBeforeDismissBuilder().build();
        tooltip.showWithFadeIn(FADE_IN_DURATION_MS);
        shadowOf(Looper.getMainLooper()).idleFor(SHOW_SETTLE_DURATION);

        tooltip.dismiss();

        assertTrue(mContentView.isAttachedToWindow());
        assertFalse(mContentView.isShown());
    }
}
