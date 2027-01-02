/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.components.browser_ui.modaldialog;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.robolectric.Robolectric.buildActivity;

import android.app.Activity;
import android.content.Context;
import android.graphics.Rect;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.MotionEvent;
import android.view.View;
import android.view.View.MeasureSpec;
import android.widget.Button;
import android.widget.FrameLayout;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.ui.base.TestActivity;
import org.chromium.ui.modaldialog.ModalDialogProperties;
import org.chromium.ui.modelutil.PropertyModel;
import org.chromium.ui.modelutil.PropertyModelChangeProcessor;

/** Unit tests for {@link BraveModalDialogTouchFilter}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveModalDialogTouchFilterTest {
    private static class CountingCallback
            implements BraveModalDialogTouchFilter.FullyObscuredTouchCallback {
        int mCount;

        @Override
        public void run() {
            mCount++;
        }
    }

    private static class CountingRunnable implements Runnable {
        int mCount;

        @Override
        public void run() {
            mCount++;
        }
    }

    private static class NoOpController implements ModalDialogProperties.Controller {
        @Override
        public void onClick(PropertyModel model, int buttonType) {}

        @Override
        public void onDismiss(PropertyModel model, int dismissalCause) {}
    }

    private Activity mActivity;
    private FrameLayout mDialog;
    private FrameLayout mButtonBar;
    private Button mButton;
    private CountingCallback mCallback;

    @Before
    public void setUp() {
        mActivity = buildActivity(TestActivity.class).setup().get();
        mDialog = new FrameLayout(mActivity);
        mButtonBar = new FrameLayout(mActivity);
        mButton = new Button(mActivity);
        mButton.setFilterTouchesWhenObscured(true);
        mButtonBar.addView(mButton);
        mDialog.addView(mButtonBar);

        mButtonBar.layout(0, 100, 400, 200);
        mButton.layout(200, 50, 300, 100);
        mCallback = new CountingCallback();
    }

    @Test
    public void testModalDialogView_fullyObscuredTapOnButton_runsOptedInCallback() {
        CountingCallback callback = new CountingCallback();
        ModalDialogView dialogView = createModalDialogView(callback);

        dispatchOnPositiveButton(dialogView, MotionEvent.FLAG_WINDOW_IS_OBSCURED);

        assertEquals("Opted-in callback should run once.", 1, callback.mCount);
    }

    @Test
    public void testModalDialogView_fullyObscuredTapOnButton_doesNotRunPlainCallback() {
        CountingRunnable callback = new CountingRunnable();
        ModalDialogView dialogView = createModalDialogView(callback);

        dispatchOnPositiveButton(dialogView, MotionEvent.FLAG_WINDOW_IS_OBSCURED);

        assertEquals("Plain callback should keep upstream behavior.", 0, callback.mCount);
    }

    @Test
    public void testModalDialogView_partiallyObscuredTapOnButton_runsCallbackOnce() {
        CountingRunnable plainCallback = new CountingRunnable();
        dispatchOnPositiveButton(
                createModalDialogView(plainCallback),
                MotionEvent.FLAG_WINDOW_IS_PARTIALLY_OBSCURED);
        assertEquals("Upstream listener should run the plain callback.", 1, plainCallback.mCount);

        CountingCallback optedInCallback = new CountingCallback();
        dispatchOnPositiveButton(
                createModalDialogView(optedInCallback),
                MotionEvent.FLAG_WINDOW_IS_PARTIALLY_OBSCURED);
        assertEquals(
                "Only the upstream listener should run the opted-in callback.",
                1,
                optedInCallback.mCount);
    }

    @Test
    public void testFullyObscuredTapOnFilteredView_runsCallback() {
        dispatch(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals(1, mCallback.mCount);
    }

    @Test
    public void testPlainRunnable_isNotRun() {
        CountingRunnable callback = new CountingRunnable();
        BraveModalDialogTouchFilter.onDispatchTouchEvent(
                mDialog,
                obtain(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED),
                callback);
        assertEquals(0, callback.mCount);
    }

    @Test
    public void testNullCallback_doesNotThrow() {
        BraveModalDialogTouchFilter.onDispatchTouchEvent(
                mDialog,
                obtain(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED),
                null);
    }

    @Test
    public void testTapOutsideFilteredView_doesNotRunCallback() {
        dispatch(MotionEvent.ACTION_DOWN, 250, 120, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("Tap above the button", 0, mCallback.mCount);
        dispatch(MotionEvent.ACTION_DOWN, 100, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("Tap left of the button", 0, mCallback.mCount);
        dispatch(MotionEvent.ACTION_DOWN, 250, 300, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("Tap below the button bar", 0, mCallback.mCount);
    }

    @Test
    public void testNotFullyObscured_doesNotRunCallback() {
        dispatch(MotionEvent.ACTION_DOWN, 250, 175, 0);
        assertEquals("Unobscured tap", 0, mCallback.mCount);
        dispatch(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_PARTIALLY_OBSCURED);
        assertEquals("Partially obscured tap", 0, mCallback.mCount);
    }

    @Test
    public void testNonDownAction_doesNotRunCallback() {
        dispatch(MotionEvent.ACTION_MOVE, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("ACTION_MOVE", 0, mCallback.mCount);
        dispatch(MotionEvent.ACTION_UP, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("ACTION_UP", 0, mCallback.mCount);
    }

    @Test
    public void testHiddenFilteredView_doesNotRunCallback() {
        mButton.setVisibility(View.GONE);
        dispatch(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals(0, mCallback.mCount);
    }

    @Test
    public void testUnfilteredView_doesNotRunCallback() {
        mButton.setFilterTouchesWhenObscured(false);
        dispatch(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals(0, mCallback.mCount);
    }

    @Test
    public void testScrolledParent_hitTestsScrolledPosition() {
        mButtonBar.scrollTo(0, 40);
        dispatch(MotionEvent.ACTION_DOWN, 250, 115, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("Tap on the scrolled button", 1, mCallback.mCount);
        dispatch(MotionEvent.ACTION_DOWN, 250, 175, MotionEvent.FLAG_WINDOW_IS_OBSCURED);
        assertEquals("Tap on the button's unscrolled position", 1, mCallback.mCount);
    }

    private ModalDialogView createModalDialogView(Runnable touchFilteredCallback) {
        Context context =
                new ContextThemeWrapper(
                        mActivity, R.style.ThemeOverlay_BrowserUI_ModalDialog_TextPrimaryButton);
        ModalDialogView dialogView =
                (ModalDialogView)
                        LayoutInflater.from(context).inflate(R.layout.modal_dialog_view, null);
        PropertyModel model =
                new PropertyModel.Builder(ModalDialogProperties.ALL_KEYS)
                        .with(ModalDialogProperties.CONTROLLER, new NoOpController())
                        .with(ModalDialogProperties.POSITIVE_BUTTON_TEXT, "OK")
                        .with(ModalDialogProperties.FILTER_TOUCH_FOR_SECURITY, true)
                        .with(ModalDialogProperties.TOUCH_FILTERED_CALLBACK, touchFilteredCallback)
                        .build();
        PropertyModelChangeProcessor.create(model, dialogView, new ModalDialogViewBinder());
        dialogView.measure(
                MeasureSpec.makeMeasureSpec(400, MeasureSpec.AT_MOST),
                MeasureSpec.makeMeasureSpec(800, MeasureSpec.AT_MOST));
        dialogView.layout(0, 0, dialogView.getMeasuredWidth(), dialogView.getMeasuredHeight());
        return dialogView;
    }

    private static void dispatchOnPositiveButton(ModalDialogView dialogView, int flags) {
        View button = dialogView.findViewById(R.id.positive_button);
        Rect bounds = new Rect(0, 0, button.getWidth(), button.getHeight());
        assertFalse("Positive button should be laid out.", bounds.isEmpty());
        dialogView.offsetDescendantRectToMyCoords(button, bounds);
        dialogView.dispatchTouchEvent(
                obtain(
                        MotionEvent.ACTION_DOWN,
                        bounds.exactCenterX(),
                        bounds.exactCenterY(),
                        flags));
    }

    private void dispatch(int action, float x, float y, int flags) {
        BraveModalDialogTouchFilter.onDispatchTouchEvent(
                mDialog, obtain(action, x, y, flags), mCallback);
    }

    private static MotionEvent obtain(int action, float x, float y, int flags) {
        MotionEvent.PointerProperties properties = new MotionEvent.PointerProperties();
        properties.id = 0;
        properties.toolType = MotionEvent.TOOL_TYPE_FINGER;
        MotionEvent.PointerCoords coords = new MotionEvent.PointerCoords();
        coords.x = x;
        coords.y = y;
        return MotionEvent.obtain(
                0,
                0,
                action,
                1,
                new MotionEvent.PointerProperties[] {properties},
                new MotionEvent.PointerCoords[] {coords},
                0,
                0,
                1,
                1,
                0,
                0,
                0,
                flags);
    }
}
