/* Copyright (c) 2025 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.toolbar.adaptive;

import org.chromium.base.ContextUtils;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.preferences.Pref;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.ui.base.DeviceFormFactor;

/** Brave's defaults for the adaptive toolbar settings, which the user hasn't set yet. */
@NullMarked
public class BraveAdaptiveToolbarPrefs {
    public static @AdaptiveToolbarButtonVariant int getCustomizationSetting(Profile profile) {
        PrefService prefs = UserPrefs.get(profile.getOriginalProfile());
        if (!prefs.hasPrefPath(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING)) {
            return DeviceFormFactor.isNonMultiDisplayContextOnTablet(
                            ContextUtils.getApplicationContext())
                    ? AdaptiveToolbarButtonVariant.SHARE
                    : AdaptiveToolbarButtonVariant.NEW_TAB;
        }
        return prefs.getInteger(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_SETTING);
    }

    /**
     * Returns whether the customization preference toggle is enabled. Returns false if no value has
     * been set. The value returned is orthogonal to whether the corresponding feature flag is
     * enabled.
     */
    public static boolean isCustomizationPreferenceEnabled(Profile profile) {
        PrefService prefs = UserPrefs.get(profile.getOriginalProfile());
        return prefs.hasPrefPath(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_ENABLED)
                && prefs.getBoolean(Pref.ADAPTIVE_TOOLBAR_CUSTOMIZATION_ENABLED);
    }
}
