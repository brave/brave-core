/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ui;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.doReturn;

import android.app.Activity;
import android.os.SystemClock;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.FrameLayout;
import android.widget.TextView;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.Robolectric;
import org.robolectric.shadows.ShadowLooper;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.ui.base.ViewUtils;

import java.util.concurrent.TimeUnit;

/** Unit tests for {@link BraveExclusiveAccessNotice}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveExclusiveAccessNoticeTest {
    private static final String TEXT = "example.com is in full screen. Swipe down to exit.";

    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private ExclusiveAccessContext mExclusiveAccessContext;

    private Activity mActivity;
    private ViewGroup mContent;
    private boolean mInPictureInPicture;
    private BraveExclusiveAccessNotice mNotice;

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(Activity.class).setup().get();
        mContent = mActivity.findViewById(android.R.id.content);
        doReturn(mActivity).when(mExclusiveAccessContext).getActivity();
        mNotice =
                new BraveExclusiveAccessNotice(mExclusiveAccessContext) {
                    @Override
                    boolean isInPictureInPicture(Activity activity) {
                        return mInPictureInPicture;
                    }
                };
    }

    @After
    public void tearDown() {
        mNotice.hide();
        mActivity.finish();
    }

    private void advanceMs(long ms) {
        ShadowLooper.idleMainLooper(ms, TimeUnit.MILLISECONDS);
    }

    private int noticeCount() {
        int count = 0;
        for (int i = 0; i < mContent.getChildCount(); i++) {
            if (mContent.getChildAt(i) instanceof TextView) count++;
        }
        return count;
    }

    @Test
    public void showsTopCenterWithText() {
        assertTrue(mNotice.update(TEXT));

        assertTrue(mNotice.isVisible());
        assertEquals(1, noticeCount());
        TextView view = (TextView) mContent.getChildAt(mContent.getChildCount() - 1);
        assertEquals(TEXT, view.getText().toString());
        FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) view.getLayoutParams();
        assertEquals(Gravity.TOP | Gravity.CENTER_HORIZONTAL, params.gravity);
        assertFalse(view.isClickable());
        assertEquals(5, view.getMaxLines());
        assertEquals(TextUtils.TruncateAt.END, view.getEllipsize());
    }

    @Test
    public void hidesAfterFourSeconds() {
        mNotice.update(TEXT);

        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS - 1);
        assertTrue(mNotice.isVisible());
        advanceMs(1);
        assertFalse(mNotice.isVisible());
        assertEquals(0, noticeCount());
    }

    @Test
    public void sameTextWhileVisibleDoesNotRestartTimer() {
        mNotice.update(TEXT);
        advanceMs(3000);

        mNotice.update(TEXT);
        advanceMs(1000);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void newTextReplacesNoticeAndRestartsTimer() {
        mNotice.update(TEXT);
        advanceMs(3000);

        mNotice.update("other text");
        advanceMs(3000);

        assertEquals(1, noticeCount());
        assertTrue(mNotice.isVisible());
        advanceMs(1000);
        assertFalse(mNotice.isVisible());
    }

    @Test
    public void reshowsWhenWindowRegainsFocus() {
        mNotice.update(TEXT);
        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS);
        assertFalse(mNotice.isVisible());

        mNotice.onWindowFocusChanged(mActivity, /* hasFocus= */ false);
        assertFalse(mNotice.isVisible());
        mNotice.onWindowFocusChanged(mActivity, /* hasFocus= */ true);

        assertTrue(mNotice.isVisible());
        assertEquals(1, noticeCount());
        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS);
        assertFalse(mNotice.isVisible());
    }

    @Test
    public void focusRegainedWhileVisibleDoesNotStackNotices() {
        mNotice.update(TEXT);

        mNotice.onWindowFocusChanged(mActivity, true);

        assertEquals(1, noticeCount());
    }

    @Test
    public void focusRegainedWhileVisibleDoesNotRestartTimer() {
        mNotice.update(TEXT);
        advanceMs(3000);

        mNotice.onWindowFocusChanged(mActivity, false);
        mNotice.onWindowFocusChanged(mActivity, true);
        advanceMs(1000);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void layoutChangeDoesNotRestartTimer() {
        mNotice.update(TEXT);
        advanceMs(3000);

        // Simulates a rotation: the container is measured and laid out again.
        mContent.layout(0, 0, mContent.getHeight() + 100, mContent.getWidth() + 100);
        ViewUtils.requestLayout(mContent, "BraveExclusiveAccessNoticeTest.layoutChange");
        ShadowLooper.idleMainLooper();
        assertTrue(mNotice.isVisible());
        assertEquals(1, noticeCount());
        advanceMs(1000);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void ignoresFocusOfOtherActivity() {
        mNotice.update(TEXT);
        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS);

        mNotice.onWindowFocusChanged(Robolectric.buildActivity(Activity.class).get(), true);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void hideEndsSessionSoFocusDoesNotReshow() {
        mNotice.update(TEXT);

        mNotice.hide();
        assertFalse(mNotice.isVisible());
        mNotice.onWindowFocusChanged(mActivity, true);

        assertFalse(mNotice.isVisible());
        assertEquals(0, noticeCount());
    }

    @Test
    public void neverShownInPictureInPicture() {
        mInPictureInPicture = true;

        assertTrue(mNotice.update(TEXT));
        assertFalse(mNotice.isVisible());
        mNotice.onWindowFocusChanged(mActivity, true);

        assertFalse(mNotice.isVisible());
        assertEquals(0, noticeCount());
    }

    @Test
    public void enteringPictureInPictureHidesVisibleNotice() {
        mNotice.update(TEXT);
        assertTrue(mNotice.isVisible());

        mInPictureInPicture = true;
        mNotice.onPictureInPictureModeChanged(true);

        assertFalse(mNotice.isVisible());
        assertEquals(0, noticeCount());
    }

    @Test
    public void leavingPictureInPictureShowsNoticeAgain() {
        mNotice.update(TEXT);
        mNotice.onPictureInPictureModeChanged(true);
        assertFalse(mNotice.isVisible());

        mNotice.onPictureInPictureModeChanged(false);

        assertTrue(mNotice.isVisible());
    }

    @Test
    public void fallsBackToSnackbarWithoutActivity() {
        doReturn(null).when(mExclusiveAccessContext).getActivity();

        assertFalse(mNotice.update(TEXT));
        assertFalse(mNotice.isVisible());
    }

    @Test
    public void fallbackWithoutActivityDoesNotKeepText() {
        doReturn(null).when(mExclusiveAccessContext).getActivity();
        assertFalse(mNotice.show(TEXT));

        doReturn(mActivity).when(mExclusiveAccessContext).getActivity();
        assertTrue(mNotice.show(null));
        assertFalse(mNotice.isVisible());
    }

    @Test
    public void showWithoutTextDoesNothing() {
        assertTrue(mNotice.show(null));
        assertFalse(mNotice.isVisible());
    }

    private TextView noticeView() {
        mContent.measure(
                View.MeasureSpec.makeMeasureSpec(1000, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(2000, View.MeasureSpec.EXACTLY));
        mContent.layout(0, 0, 1000, 2000);
        return (TextView) mContent.getChildAt(mContent.getChildCount() - 1);
    }

    /** Drags from the middle of the notice by (dx, dy) in five moves over {@code durationMs}. */
    private void swipe(TextView view, float dx, float dy, long durationMs, boolean release) {
        long down = SystemClock.uptimeMillis();
        send(view, MotionEvent.ACTION_DOWN, down, down, 0, 0);
        int moves = 5;
        for (int i = 1; i <= moves; i++) {
            send(
                    view,
                    MotionEvent.ACTION_MOVE,
                    down,
                    down + durationMs * i / moves,
                    dx * i / moves,
                    dy * i / moves);
        }
        if (release) send(view, MotionEvent.ACTION_UP, down, down + durationMs, dx, dy);
    }

    private void send(TextView view, int action, long down, long time, float dx, float dy) {
        MotionEvent event = MotionEvent.obtain(down, time, action, 500 + dx, 100 + dy, 0);
        // Real events are in the view's own coordinates, which shift as the view moves.
        event.offsetLocation(-view.getTranslationX(), -view.getTranslationY());
        view.dispatchTouchEvent(event);
        event.recycle();
    }

    /** Swipes by a fraction of the notice's size, slowly, so only the distance can dismiss it. */
    private void assertSwipeDismisses(float widthFraction, float heightFraction) {
        mNotice.update(TEXT);
        TextView view = noticeView();

        float dx = view.getWidth() * widthFraction;
        float dy = view.getHeight() * heightFraction;
        swipe(view, dx, dy, 2000, true);
        advanceMs(1000);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void swipeRightDismisses() {
        assertSwipeDismisses(0.8f, 0);
    }

    @Test
    public void swipeLeftDismisses() {
        assertSwipeDismisses(-0.8f, 0);
    }

    @Test
    public void swipeUpDismisses() {
        assertSwipeDismisses(0, -0.8f);
    }

    @Test
    public void shortFastFlingDismisses() {
        mNotice.update(TEXT);
        TextView view = noticeView();

        swipe(view, 60, 0, 40, true);
        advanceMs(1000);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void swipeDownDoesNotDismiss() {
        mNotice.update(TEXT);
        TextView view = noticeView();

        swipe(view, 0, 400, 100, true);

        assertTrue(mNotice.isVisible());
        assertEquals(0f, view.getTranslationY(), 0f);
    }

    @Test
    public void shortDragSpringsBackAndGetsFreshTimeout() {
        mNotice.update(TEXT);
        TextView view = noticeView();
        advanceMs(3000);

        // Past the touch slop, short of a third of the width.
        swipe(view, view.getWidth() * 0.4f, 0, 3000, true);
        advanceMs(1500);

        // Past the 1s that were left, so the timer was restarted.
        assertTrue(mNotice.isVisible());
        assertEquals(0f, view.getTranslationX(), 0f);
        assertEquals(1f, view.getAlpha(), 0f);
        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS - 1500);
        assertFalse(mNotice.isVisible());
    }

    @Test
    public void timerIsPausedWhileFingerIsDown() {
        mNotice.update(TEXT);
        TextView view = noticeView();

        swipe(view, view.getWidth() * 0.1f, 0, 100, false);
        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS * 2);

        assertTrue(mNotice.isVisible());
    }

    @Test
    public void tapDoesNotExtendTimer() {
        mNotice.update(TEXT);
        TextView view = noticeView();
        advanceMs(3000);

        swipe(view, 0, 0, 50, true);
        advanceMs(BraveExclusiveAccessNotice.AUTO_HIDE_DELAY_MS - 3000);

        assertFalse(mNotice.isVisible());
    }

    @Test
    public void swipeDismissStillReshowsOnFocusRegain() {
        assertSwipeDismisses(0.8f, 0);

        mNotice.onWindowFocusChanged(mActivity, true);

        assertTrue(mNotice.isVisible());
    }

    @Test
    public void accessibilityDismissActionHidesNotice() {
        mNotice.update(TEXT);
        TextView view = noticeView();

        assertTrue(view.performAccessibilityAction(AccessibilityNodeInfo.ACTION_DISMISS, null));

        assertFalse(mNotice.isVisible());
    }
}
