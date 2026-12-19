/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.custom_layout.popup_window_tooltip;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.os.Looper;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;

import org.chromium.base.test.BaseRobolectricTestRunner;

/** Unit tests for {@link PopupWindowTooltip}. */
@RunWith(BaseRobolectricTestRunner.class)
public class PopupWindowTooltipTest {
    private Activity mActivity;
    private View mAnchorView;

    @Before
    public void setUp() {
        mActivity = Robolectric.buildActivity(Activity.class).setup().get();
        FrameLayout rootView = new FrameLayout(mActivity);
        mAnchorView = new View(mActivity);
        rootView.addView(mAnchorView);
        mActivity.setContentView(rootView);
    }

    private PopupWindowTooltip createTooltip() {
        return new PopupWindowTooltip.Builder(mActivity)
                .anchorView(mAnchorView)
                .contentView(new TextView(mActivity))
                .build();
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
}
