/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.modules.on_demand;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/**
 * Gives access to Brave code in upstream's on_demand split. That split already ships androidx.pdf
 * for Chrome's PDF viewer, so Brave code using it lives there too instead of growing the chrome
 * split. The split is loaded lazily, on first use.
 */
@NullMarked
public final class BraveOnDemandModule {
    private BraveOnDemandModule() {}

    /** Returns Brave's on_demand entry points, or null if the split is unavailable. */
    public static @Nullable BraveOnDemandModuleEntryPoints getEntryPoints() {
        if (!OnDemandModule.isInstalled()) return null;
        // Upstream leaves this hook for downstream builds; Brave fills it with
        // BraveOnDemandModuleEntryPointsImpl.
        Object entryPoints = OnDemandModule.getImpl().getInternalEntryPoints();
        return entryPoints instanceof BraveOnDemandModuleEntryPoints braveEntryPoints
                ? braveEntryPoints
                : null;
    }
}
