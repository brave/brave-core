/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp_customization;

import org.chromium.build.annotations.NullMarked;

/**
 * Brave-specific NTP customization utilities. Used via bytecode to replace methods in
 * NtpCustomizationUtils.
 */
@NullMarked
public class BraveNtpCustomizationUtils {
    private static final String TAG = "BraveNtpCustomizationUtils";

    /**
     * Replace NtpCustomizationUtils.isNtpThemeCustomizationEnabledByPolicy. Brave uses its own NTP
     * background system and does not participate in Chromium's NTP theme customization.
     */
    public static boolean isNtpThemeCustomizationEnabledByPolicy() {
        return false;
    }
}
