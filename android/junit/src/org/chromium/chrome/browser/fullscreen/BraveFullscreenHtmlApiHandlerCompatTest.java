/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.fullscreen;

import android.app.Activity;

import org.junit.runner.RunWith;

import org.chromium.base.supplier.SettableNonNullObservableSupplier;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.multiwindow.MultiWindowModeStateDispatcher;
import org.chromium.chrome.browser.tab.Tab;

/** Runs the picture-in-picture scenarios on {@link BraveFullscreenHtmlApiHandlerCompat}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveFullscreenHtmlApiHandlerCompatTest
        extends BraveFullscreenHtmlApiHandlerPictureInPictureTestBase {
    @Override
    protected FullscreenHtmlApiHandlerBase createHandler(
            Activity activity,
            SettableNonNullObservableSupplier<Boolean> areControlsHidden,
            MultiWindowModeStateDispatcher multiWindowDispatcher) {
        return new BraveFullscreenHtmlApiHandlerCompat(
                activity,
                areControlsHidden,
                /* exitFullscreenOnStop= */ false,
                multiWindowDispatcher) {
            @Override
            public void destroySelectActionMode(Tab tab) {}

            @Override
            protected void updateMultiTouchZoomSupport(boolean enable) {}
        };
    }
}
