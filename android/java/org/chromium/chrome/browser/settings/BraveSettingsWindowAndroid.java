/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.ui.base.ActivityWindowAndroid;
import org.chromium.ui.base.IntentRequestTracker;
import org.chromium.ui.insets.InsetObserver;
import org.chromium.ui.modaldialog.ModalDialogManager;
import org.chromium.ui.modaldialog.ModalDialogManagerHolder;

/** The settings window, which lets native code show dialogs, as SearchActivity's does. */
@NullMarked
class BraveSettingsWindowAndroid extends ActivityWindowAndroid {
    private final ModalDialogManagerHolder mModalDialogManagerHolder;

    BraveSettingsWindowAndroid(
            SettingsActivity activity,
            boolean listenToActivityState,
            IntentRequestTracker intentRequestTracker,
            @Nullable InsetObserver insetObserver,
            boolean occlusionTrackingAllowed) {
        super(
                activity,
                listenToActivityState,
                intentRequestTracker,
                insetObserver,
                occlusionTrackingAllowed);
        mModalDialogManagerHolder = activity;
    }

    @Override
    public @Nullable ModalDialogManager getModalDialogManager() {
        return mModalDialogManagerHolder.getModalDialogManager();
    }
}
