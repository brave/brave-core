/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.new_user_features;

import org.jni_zero.JniType;
import org.jni_zero.NativeMethods;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.ThreadUtils;
import org.chromium.base.shared_preferences.SharedPreferencesManager;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;

import java.util.HashMap;
import java.util.Map;

/**
 * Exposes NewUserFeaturesManager to Java. Feature states don't change during a session, so each one
 * is fetched from native only once.
 */
@NullMarked
public class NewUserFeaturesHelper {
    private static final Map<String, Boolean> sCache = new HashMap<>();
    private static boolean sDayZeroVariantMigrated;

    public static boolean isFeatureEnabled(String featureName) {
        ThreadUtils.assertOnUiThread();
        migrateDayZeroVariant();

        Boolean enabled = sCache.get(featureName);
        if (enabled != null) {
            return enabled;
        }
        enabled = NewUserFeaturesHelperJni.get().isFeatureEnabled(featureName);
        sCache.put(featureName, enabled);
        return enabled;
    }

    // Added 12/2026. The day zero experiment variant was stored in Java, so it's migrated here.
    private static void migrateDayZeroVariant() {
        if (sDayZeroVariantMigrated) {
            return;
        }
        sDayZeroVariantMigrated = true;

        final SharedPreferencesManager prefs = ChromeSharedPreferences.getInstance();
        if (!prefs.contains(BravePreferenceKeys.DAY_ZERO_EXPT_VARIANT)) {
            return;
        }
        final String variant = prefs.readString(BravePreferenceKeys.DAY_ZERO_EXPT_VARIANT, "");
        final String featureName =
                switch (variant) {
                    case "A" -> BraveFeatureList.QUICK_SEARCH_CONTROL_PARAM;
                    case "B" -> BraveFeatureList.QUICK_SEARCH_LITE;
                    case "Y" -> BraveFeatureList.ONBOARDING_CUSTOMIZE_STEP_RIGHT;
                    case "Z" -> BraveFeatureList.ONBOARDING_CUSTOMIZE_STEP_LEFT;
                    default -> null;
                };
        if (featureName != null) {
            NewUserFeaturesHelperJni.get().migrateDayZeroVariant(featureName);
        }
        prefs.removeKey(BravePreferenceKeys.DAY_ZERO_EXPT_VARIANT);
    }

    @NativeMethods
    interface Natives {
        boolean isFeatureEnabled(@JniType("std::string") String featureName);

        void migrateDayZeroVariant(@JniType("std::string") String featureName);
    }
}
