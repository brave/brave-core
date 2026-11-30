/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import android.view.View;
import android.view.WindowInsets;

import androidx.core.view.WindowInsetsCompat;

import org.chromium.build.annotations.NullMarked;

/** Helpers shared by the Extensions menu and popup sheets. */
@NullMarked
final class BraveExtensionsSheetUtils {
    private BraveExtensionsSheetUtils() {}

    /**
     * Pads {@code view} by the system bars' bottom inset. Sheets that cover the bottom controls
     * reach the bottom of the screen and must keep their content above the navigation bar. Not
     * applied over the keyboard, which the sheet already sits above.
     */
    static void updateBottomInsetPadding(View view) {
        int bottomInset = 0;
        WindowInsets insets = view.getRootWindowInsets();
        if (insets != null) {
            WindowInsetsCompat insetsCompat = WindowInsetsCompat.toWindowInsetsCompat(insets, view);
            bottomInset =
                    Math.max(
                            0,
                            insetsCompat.getInsets(WindowInsetsCompat.Type.systemBars()).bottom
                                    - insetsCompat.getInsets(WindowInsetsCompat.Type.ime()).bottom);
        }
        if (view.getPaddingBottom() == bottomInset) return;
        view.setPadding(
                view.getPaddingLeft(), view.getPaddingTop(), view.getPaddingRight(), bottomInset);
    }
}
