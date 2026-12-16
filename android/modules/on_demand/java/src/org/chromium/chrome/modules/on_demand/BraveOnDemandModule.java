/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.modules.on_demand;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;

/**
 * Accesses Brave code in upstream's on_demand split, which already ships androidx.pdf, so the
 * chrome split doesn't grow.
 */
@NullMarked
public final class BraveOnDemandModule {
    private BraveOnDemandModule() {}

    public static @Nullable BraveOnDemandModuleEntryPoints getEntryPoints() {
        if (!OnDemandModule.isInstalled()) return null;
        // Implemented by BraveOnDemandModuleEntryPointsImpl.
        Object entryPoints = OnDemandModule.getImpl().getInternalEntryPoints();
        return entryPoints instanceof BraveOnDemandModuleEntryPoints braveEntryPoints
                ? braveEntryPoints
                : null;
    }
}
