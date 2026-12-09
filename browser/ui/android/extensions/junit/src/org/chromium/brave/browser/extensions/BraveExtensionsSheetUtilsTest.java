/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import static org.junit.Assert.assertEquals;

import android.content.Context;
import android.os.Build;
import android.view.View;
import android.view.WindowInsets;

import androidx.core.graphics.Insets;
import androidx.core.view.WindowInsetsCompat;
import androidx.test.core.app.ApplicationProvider;

import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.annotation.Config;

import org.chromium.base.test.BaseRobolectricTestRunner;

/** Unit tests for {@link BraveExtensionsSheetUtils}. */
@RunWith(BaseRobolectricTestRunner.class)
// Before R, WindowInsetsCompat reads the IME inset from the attached root view, which a
// detached test view doesn't have.
@Config(manifest = Config.NONE, minSdk = Build.VERSION_CODES.R)
public class BraveExtensionsSheetUtilsTest {
    private static final int NAV_BAR_HEIGHT = 48;
    private static final int IME_HEIGHT = 300;

    // Supplies the insets of a window the view isn't attached to.
    private static class TestView extends View {
        WindowInsets mRootWindowInsets;
        int mSetPaddingCount;

        TestView(Context context) {
            super(context);
        }

        @Override
        public WindowInsets getRootWindowInsets() {
            return mRootWindowInsets;
        }

        @Override
        public void setPadding(int left, int top, int right, int bottom) {
            mSetPaddingCount++;
            super.setPadding(left, top, right, bottom);
        }
    }

    private TestView mView;

    @Before
    public void setUp() {
        mView = new TestView(ApplicationProvider.getApplicationContext());
    }

    @Test
    public void testPadsByNavigationBar() {
        setInsets(NAV_BAR_HEIGHT, 0);

        BraveExtensionsSheetUtils.updateBottomInsetPadding(mView);

        assertEquals(NAV_BAR_HEIGHT, mView.getPaddingBottom());
    }

    @Test
    public void testNoPaddingOverKeyboard() {
        mView.setPadding(0, 0, 0, NAV_BAR_HEIGHT);
        setInsets(NAV_BAR_HEIGHT, IME_HEIGHT);

        BraveExtensionsSheetUtils.updateBottomInsetPadding(mView);

        assertEquals(0, mView.getPaddingBottom());
    }

    @Test
    public void testNoPaddingWithoutInsets() {
        mView.setPadding(0, 0, 0, NAV_BAR_HEIGHT);

        BraveExtensionsSheetUtils.updateBottomInsetPadding(mView);

        assertEquals(0, mView.getPaddingBottom());
    }

    @Test
    public void testKeepsOtherPadding() {
        mView.setPadding(1, 2, 3, 0);
        setInsets(NAV_BAR_HEIGHT, 0);

        BraveExtensionsSheetUtils.updateBottomInsetPadding(mView);

        assertEquals(1, mView.getPaddingLeft());
        assertEquals(2, mView.getPaddingTop());
        assertEquals(3, mView.getPaddingRight());
        assertEquals(NAV_BAR_HEIGHT, mView.getPaddingBottom());
    }

    // It runs on every measure, so an unchanged inset mustn't request another layout.
    @Test
    public void testUnchangedInsetDoesNotResetPadding() {
        setInsets(NAV_BAR_HEIGHT, 0);
        BraveExtensionsSheetUtils.updateBottomInsetPadding(mView);
        mView.mSetPaddingCount = 0;

        BraveExtensionsSheetUtils.updateBottomInsetPadding(mView);

        assertEquals(0, mView.mSetPaddingCount);
    }

    private void setInsets(int navBarBottom, int imeBottom) {
        WindowInsets insets =
                new WindowInsetsCompat.Builder()
                        .setInsets(
                                WindowInsetsCompat.Type.navigationBars(),
                                Insets.of(0, 0, 0, navBarBottom))
                        .setInsets(WindowInsetsCompat.Type.ime(), Insets.of(0, 0, 0, imeBottom))
                        .build()
                        .toWindowInsets();
        mView.mRootWindowInsets = insets;
    }
}
