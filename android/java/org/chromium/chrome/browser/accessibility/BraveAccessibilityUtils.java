/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.accessibility;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;

/** Brave-specific overrides of upstream Android accessibility behavior. */
@NullMarked
public class BraveAccessibilityUtils {
    private BraveAccessibilityUtils() {}

    /**
     * Whether the toolbar should stay locked visible (not auto-hide on scroll) while an
     * accessibility service that requests touch exploration or gesture performing is running.
     *
     * <p>Upstream always locks the toolbar in that case (see
     * TabStateBrowserControlsVisibilityDelegate#enableHidingBrowserControls), but any OEM
     * accessibility service that merely declares those capabilities trips the check, regardless of
     * whether the user actually wants the toolbar pinned. Brave exposes this as a user choice in
     * Settings > Accessibility instead. See https://github.com/brave/brave-browser/issues/45836.
     */
    public static boolean shouldLockToolbarForAccessibility() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(BravePreferenceKeys.PREF_LOCK_TOOLBAR_FOR_ACCESSIBILITY, true);
    }
}
