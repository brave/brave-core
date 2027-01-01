/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ui;

import static org.chromium.ui.base.ViewUtils.dpToPx;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.VelocityTracker;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

import androidx.activity.ComponentActivity;
import androidx.annotation.VisibleForTesting;
import androidx.core.app.PictureInPictureModeChangedInfo;
import androidx.core.graphics.Insets;
import androidx.core.util.Consumer;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;

import org.chromium.base.ApplicationStatus;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;

/**
 * Shows the exclusive access notice (fullscreen, keyboard lock, pointer lock) as a small pill at
 * the top center of the window. Unlike the upstream bottom snackbar, it does not cover subtitles or
 * video controls, hides after {@link #AUTO_HIDE_DELAY_MS} unless the user is touching it, shows
 * again whenever the window regains focus, and is never shown in picture-in-picture. The user can
 * swipe it away to the left, right or up; this only ends the current showing, like the timeout. The
 * content container spans the whole window, so a swiped-up notice slides out under the status bar.
 *
 * <p>The notice is native Android UI above the web content, so a page cannot spoof or suppress it.
 */
@NullMarked
public class BraveExclusiveAccessNotice implements ApplicationStatus.WindowFocusChangedListener {
    @VisibleForTesting static final long AUTO_HIDE_DELAY_MS = 4000;

    private static final int MARGIN_DP = 16;
    private static final int PADDING_HORIZONTAL_DP = 20;
    private static final int PADDING_VERTICAL_DP = 12;
    private static final int CORNER_RADIUS_DP = 16;
    private static final int MAX_WIDTH_DP = 480;
    private static final int MAX_LINES = 5;
    private static final float DISMISS_DISTANCE_FRACTION = 1f / 3;
    private static final int FLING_VELOCITY_MULTIPLIER = 16;
    private static final long SWIPE_ANIMATION_MS = 150;
    private static final int BACKGROUND_COLOR = Color.argb(0xD9, 0x1C, 0x1C, 0x1E);

    private final ExclusiveAccessContext mContext;
    private final Handler mHandler = new Handler(Looper.getMainLooper());
    private final Runnable mAutoHide = this::removeView;
    private final Consumer<PictureInPictureModeChangedInfo> mPictureInPictureListener =
            info -> onPictureInPictureModeChanged(info.isInPictureInPictureMode());

    private final View.OnLayoutChangeListener mLayoutChangeListener =
            (v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) ->
                    updateTopMargin();

    private @Nullable String mText;
    private long mHideAtMs;
    private @Nullable TextView mView;
    private @Nullable ViewGroup mContainer;
    private @Nullable ComponentActivity mObservedActivity;

    BraveExclusiveAccessNotice(ExclusiveAccessContext context) {
        mContext = context;
    }

    /**
     * Shows {@code text}, or the last text when null.
     *
     * @return Whether this notice handles display; false means the caller should fall back to the
     *     upstream snackbar.
     */
    boolean show(@Nullable String text) {
        if (getContentContainer() == null) return false;
        if (text != null) mText = text;
        if (mText == null) return true;
        startObserving();
        display();
        return true;
    }

    /**
     * Updates the text and shows it, unless the same text is already visible, in which case the
     * hide timer keeps running.
     *
     * @return Whether this notice handles display; false means the caller should fall back to the
     *     upstream snackbar.
     */
    boolean update(String text) {
        if (text.equals(mText) && isVisible()) return true;
        return show(text);
    }

    /** Hides the notice and ends the session; it is no longer re-shown on focus changes. */
    void hide() {
        stopObserving();
        removeView();
        mText = null;
    }

    boolean isVisible() {
        return mView != null;
    }

    @Override
    public void onWindowFocusChanged(Activity activity, boolean hasFocus) {
        // A notice that is still showing keeps its timer, so focus changes during a rotation
        // do not extend it.
        if (!hasFocus || mText == null || activity != mContext.getActivity() || isVisible()) {
            return;
        }
        display();
    }

    @VisibleForTesting
    void onPictureInPictureModeChanged(boolean inPictureInPicture) {
        if (inPictureInPicture) {
            removeView();
        } else {
            display();
        }
    }

    @VisibleForTesting
    boolean isInPictureInPicture(Activity activity) {
        return activity.isInPictureInPictureMode();
    }

    // The notice has no click action; swipes are the only touch gesture, and TalkBack users get a
    // dismiss action.
    @SuppressLint("ClickableViewAccessibility")
    private void display() {
        removeView();
        Activity activity = mContext.getActivity();
        ViewGroup container = getContentContainer();
        if (mText == null
                || activity == null
                || container == null
                || activity.isFinishing()
                || activity.isDestroyed()
                || isInPictureInPicture(activity)) {
            return;
        }

        TextView view = createView(activity, mText);
        view.setOnTouchListener(new SwipeDismissListener(activity));
        ViewCompat.replaceAccessibilityAction(
                view,
                AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_DISMISS,
                /* label= */ null,
                (v, arguments) -> {
                    if (mView != v) return false;
                    removeView();
                    return true;
                });
        FrameLayout.LayoutParams params =
                new FrameLayout.LayoutParams(
                        ViewGroup.LayoutParams.WRAP_CONTENT,
                        ViewGroup.LayoutParams.WRAP_CONTENT,
                        Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        int margin = dpToPx(activity, MARGIN_DP);
        params.setMargins(margin, getTopInset(container) + margin, margin, 0);
        container.addView(view, params);
        mView = view;
        mContainer = container;
        // Rotation and insets changes lay the container out again. Only the margin is refreshed;
        // the hide timer is not restarted.
        container.addOnLayoutChangeListener(mLayoutChangeListener);
        scheduleAutoHide(AUTO_HIDE_DELAY_MS);
    }

    private void scheduleAutoHide(long delayMs) {
        mHideAtMs = SystemClock.uptimeMillis() + delayMs;
        mHandler.removeCallbacks(mAutoHide);
        mHandler.postDelayed(mAutoHide, delayMs);
    }

    private void removeView() {
        mHandler.removeCallbacks(mAutoHide);
        if (mContainer != null) {
            mContainer.removeOnLayoutChangeListener(mLayoutChangeListener);
            mContainer = null;
        }
        TextView view = mView;
        mView = null;
        if (view != null) view.animate().cancel();
        if (view != null && view.getParent() instanceof ViewGroup parent) {
            parent.removeView(view);
        }
    }

    private void updateTopMargin() {
        TextView view = mView;
        ViewGroup container = mContainer;
        Activity activity = mContext.getActivity();
        if (view == null
                || container == null
                || activity == null
                || !(view.getLayoutParams() instanceof FrameLayout.LayoutParams params)) {
            return;
        }
        int topMargin = getTopInset(container) + dpToPx(activity, MARGIN_DP);
        if (params.topMargin != topMargin) {
            params.topMargin = topMargin;
            view.setLayoutParams(params);
        }
    }

    private static TextView createView(Activity activity, String text) {
        TextView view = new TextView(activity);
        view.setText(text);
        view.setTextAppearance(R.style.TextAppearance_TextMedium_Primary_Baseline_Light);
        view.setGravity(Gravity.CENTER);
        view.setMaxLines(MAX_LINES);
        view.setEllipsize(TextUtils.TruncateAt.END);
        view.setMaxWidth(dpToPx(activity, MAX_WIDTH_DP));
        view.setPadding(
                dpToPx(activity, PADDING_HORIZONTAL_DP),
                dpToPx(activity, PADDING_VERTICAL_DP),
                dpToPx(activity, PADDING_HORIZONTAL_DP),
                dpToPx(activity, PADDING_VERTICAL_DP));
        GradientDrawable background = new GradientDrawable();
        background.setColor(BACKGROUND_COLOR);
        background.setCornerRadius(dpToPx(activity, CORNER_RADIUS_DP));
        view.setBackground(background);
        view.setAccessibilityLiveRegion(View.ACCESSIBILITY_LIVE_REGION_POLITE);
        return view;
    }

    private @Nullable ViewGroup getContentContainer() {
        Activity activity = mContext.getActivity();
        if (activity == null) return null;
        return activity.findViewById(android.R.id.content);
    }

    private static int getTopInset(View container) {
        WindowInsetsCompat insets = ViewCompat.getRootWindowInsets(container);
        if (insets == null) return 0;
        Insets bars =
                insets.getInsetsIgnoringVisibility(
                        WindowInsetsCompat.Type.systemBars()
                                | WindowInsetsCompat.Type.displayCutout());
        return bars.top;
    }

    private void startObserving() {
        if (mObservedActivity != null) return;
        ApplicationStatus.registerWindowFocusChangedListener(this);
        if (mContext.getActivity() instanceof ComponentActivity activity) {
            mObservedActivity = activity;
            activity.addOnPictureInPictureModeChangedListener(mPictureInPictureListener);
        }
    }

    private void stopObserving() {
        ApplicationStatus.unregisterWindowFocusChangedListener(this);
        if (mObservedActivity != null) {
            mObservedActivity.removeOnPictureInPictureModeChangedListener(
                    mPictureInPictureListener);
            mObservedActivity = null;
        }
    }

    /**
     * Lets the user swipe the notice away to the left, right or up. The distance is relative to the
     * notice, not the screen, so it takes the same effort on a phone and a tablet. The hide timer
     * is paused while the finger is down. A swipe that does not dismiss gets a fresh timeout; a tap
     * or other touch resumes with the time that was left. A second finger ends the gesture.
     */
    private class SwipeDismissListener implements View.OnTouchListener {
        private final int mSlop;
        private final int mMinFlingVelocity;
        private final int mMaxFlingVelocity;
        private float mDownX;
        private float mDownY;
        private boolean mSwiping;
        private boolean mHorizontal;
        private boolean mDismissing;
        private long mRemainingMs;
        private @Nullable VelocityTracker mTracker;

        SwipeDismissListener(Activity activity) {
            ViewConfiguration config = ViewConfiguration.get(activity);
            mSlop = config.getScaledTouchSlop();
            mMinFlingVelocity = config.getScaledMinimumFlingVelocity() * FLING_VELOCITY_MULTIPLIER;
            mMaxFlingVelocity = config.getScaledMaximumFlingVelocity();
        }

        @Override
        @SuppressLint("ClickableViewAccessibility")
        public boolean onTouch(View view, MotionEvent event) {
            switch (event.getActionMasked()) {
                case MotionEvent.ACTION_DOWN:
                    // The notice is already leaving; nothing to grab.
                    if (mDismissing) return true;
                    // A grab during a spring-back snaps the notice to rest.
                    view.animate().cancel();
                    view.setTranslationX(0);
                    view.setTranslationY(0);
                    view.setAlpha(1f);
                    mRemainingMs = Math.max(0, mHideAtMs - SystemClock.uptimeMillis());
                    mDownX = event.getRawX();
                    mDownY = event.getRawY();
                    mSwiping = false;
                    recycleTracker();
                    mTracker = VelocityTracker.obtain();
                    track(view, event);
                    mHandler.removeCallbacks(mAutoHide);
                    return true;
                case MotionEvent.ACTION_MOVE:
                    if (mTracker == null) return mDismissing;
                    track(view, event);
                    if (!mSwiping) startSwipeIfPastSlop(view, event);
                    if (mSwiping) drag(view, event);
                    return true;
                case MotionEvent.ACTION_UP:
                    if (mTracker == null) return mDismissing;
                    track(view, event);
                    finish(view, /* cancelled= */ false);
                    return true;
                case MotionEvent.ACTION_CANCEL:
                case MotionEvent.ACTION_POINTER_DOWN:
                    if (mTracker == null) return mDismissing;
                    finish(view, /* cancelled= */ true);
                    return true;
                default:
                    return false;
            }
        }

        private void startSwipeIfPastSlop(View view, MotionEvent event) {
            float dx = event.getRawX() - mDownX;
            float dy = event.getRawY() - mDownY;
            if (Math.abs(dx) > mSlop && Math.abs(dx) > Math.abs(dy)) {
                mHorizontal = true;
                // The slop distance does not count towards the drag, so the notice starts moving
                // smoothly. The offset is above zero once the swipe is recognised, so even a
                // flick that ends right there has a direction.
                mDownX += Math.signum(dx) * mSlop;
            } else if (-dy > mSlop && -dy > Math.abs(dx)) {
                mHorizontal = false;
                mDownY -= mSlop;
            } else {
                return;
            }
            mSwiping = true;
            if (view.getParent() != null) view.getParent().requestDisallowInterceptTouchEvent(true);
        }

        private void drag(View view, MotionEvent event) {
            float distance;
            float size;
            if (mHorizontal) {
                distance = event.getRawX() - mDownX;
                size = view.getWidth();
                view.setTranslationX(distance);
            } else {
                // Only upwards.
                distance = Math.min(event.getRawY() - mDownY, 0);
                size = view.getHeight();
                view.setTranslationY(distance);
            }
            view.setAlpha(Math.max(0f, 1f - Math.abs(distance) / Math.max(1, size)));
        }

        private void track(View view, MotionEvent event) {
            // The view moves under the finger, so express the event in unmoving coordinates.
            float tx = view.getTranslationX();
            float ty = view.getTranslationY();
            event.offsetLocation(tx, ty);
            if (mTracker != null) mTracker.addMovement(event);
            event.offsetLocation(-tx, -ty);
        }

        private void finish(View view, boolean cancelled) {
            VelocityTracker tracker = mTracker;
            if (tracker == null) return;
            tracker.computeCurrentVelocity(1000, mMaxFlingVelocity);
            float velocity = mHorizontal ? tracker.getXVelocity() : tracker.getYVelocity();
            recycleTracker();

            float distance = mHorizontal ? view.getTranslationX() : view.getTranslationY();
            float size = mHorizontal ? view.getWidth() : view.getHeight();
            boolean pastDistance = Math.abs(distance) > size * DISMISS_DISTANCE_FRACTION;
            boolean flung =
                    Math.abs(velocity) >= mMinFlingVelocity
                            && Math.signum(velocity) == Math.signum(distance);
            boolean wasSwiping = mSwiping;
            mSwiping = false;
            if (!cancelled && wasSwiping && (pastDistance || flung)) {
                animateOut(view, distance);
                return;
            }
            if (wasSwiping) {
                view.animate()
                        .translationX(0)
                        .translationY(0)
                        .alpha(1f)
                        .setDuration(SWIPE_ANIMATION_MS)
                        .start();
            }
            // A tap or a drag that did not become a swipe must not extend the notice. After a
            // swipe that did not dismiss it, the notice gets a fresh timeout.
            if (mView == view) scheduleAutoHide(wasSwiping ? AUTO_HIDE_DELAY_MS : mRemainingMs);
        }

        private void animateOut(View view, float distance) {
            // The hide timer stays cancelled; removeView() runs when the notice has left.
            mDismissing = true;
            var animator = view.animate().alpha(0f).setDuration(SWIPE_ANIMATION_MS);
            if (mHorizontal) {
                animator.translationX(Math.signum(distance) * view.getRootView().getWidth());
            } else {
                animator.translationY(-(view.getBottom() + view.getHeight()));
            }
            animator.withEndAction(
                    () -> {
                        if (mView == view) removeView();
                    });
            animator.start();
        }

        private void recycleTracker() {
            if (mTracker != null) mTracker.recycle();
            mTracker = null;
        }
    }
}
