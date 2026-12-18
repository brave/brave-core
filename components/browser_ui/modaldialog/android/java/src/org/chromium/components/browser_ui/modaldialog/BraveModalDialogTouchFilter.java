/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.components.browser_ui.modaldialog;

import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/** Reports taps that Android drops on touch-filtered dialog views under another app's window. */
@NullMarked
public final class BraveModalDialogTouchFilter {
    /** A TOUCH_FILTERED_CALLBACK that also wants fully obscured taps, not only partial ones. */
    public interface FullyObscuredTouchCallback extends Runnable {}

    private BraveModalDialogTouchFilter() {}

    static void onDispatchTouchEvent(
            ViewGroup dialog, MotionEvent event, @Nullable Runnable onTouchFiltered) {
        if (!(onTouchFiltered instanceof FullyObscuredTouchCallback)
                || event.getActionMasked() != MotionEvent.ACTION_DOWN
                || (event.getFlags() & MotionEvent.FLAG_WINDOW_IS_OBSCURED) == 0) {
            return;
        }
        if (hasFilteredViewAt(dialog, event.getX(), event.getY())) {
            onTouchFiltered.run();
        }
    }

    private static boolean hasFilteredViewAt(ViewGroup parent, float x, float y) {
        for (int i = parent.getChildCount() - 1; i >= 0; i--) {
            View child = parent.getChildAt(i);
            if (child.getVisibility() != View.VISIBLE) continue;

            float childX = x + parent.getScrollX() - child.getLeft();
            float childY = y + parent.getScrollY() - child.getTop();
            if (childX < 0
                    || childY < 0
                    || childX >= child.getWidth()
                    || childY >= child.getHeight()) {
                continue;
            }
            if (child.getFilterTouchesWhenObscured()) return true;
            if (child instanceof ViewGroup group && hasFilteredViewAt(group, childX, childY)) {
                return true;
            }
        }
        return false;
    }
}
