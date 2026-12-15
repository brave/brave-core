/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ui.extensions;

import android.content.Context;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.components.browser_ui.modaldialog.BraveModalDialogTouchFilter;
import org.chromium.ui.modaldialog.DialogDismissalCause;
import org.chromium.ui.modaldialog.ModalDialogManager;
import org.chromium.ui.modaldialog.ModalDialogProperties;
import org.chromium.ui.modaldialog.SimpleModalDialogController;
import org.chromium.ui.modelutil.PropertyModel;

import java.util.function.Supplier;

/** Extension install version of PermissionDialogMediator#showFilteredTouchEventDialog. */
@NullMarked
public class BraveExtensionInstallOverlayDialog
        implements BraveModalDialogTouchFilter.FullyObscuredTouchCallback {
    private final Context mContext;
    private final ModalDialogManager mModalDialogManager;
    private final Supplier<@Nullable PropertyModel> mInstallDialogModel;
    private @Nullable PropertyModel mDialogModel;

    public BraveExtensionInstallOverlayDialog(
            Context context,
            ModalDialogManager modalDialogManager,
            Supplier<@Nullable PropertyModel> installDialogModel) {
        mContext = context;
        mModalDialogManager = modalDialogManager;
        mInstallDialogModel = installDialogModel;
    }

    @Override
    public void run() {
        if (mDialogModel != null) return;

        SimpleModalDialogController controller =
                new SimpleModalDialogController(
                        mModalDialogManager,
                        (Integer dismissalCause) -> {
                            mDialogModel = null;
                            PropertyModel installDialogModel = mInstallDialogModel.get();
                            if (dismissalCause == DialogDismissalCause.POSITIVE_BUTTON_CLICKED
                                    && installDialogModel != null) {
                                mModalDialogManager.dismissDialog(
                                        installDialogModel, DialogDismissalCause.UNKNOWN);
                            }
                        });
        mDialogModel =
                new PropertyModel.Builder(ModalDialogProperties.ALL_KEYS)
                        .with(ModalDialogProperties.CONTROLLER, controller)
                        .with(
                                ModalDialogProperties.MESSAGE_PARAGRAPH_1,
                                mContext.getString(R.string.overlay_detected_dialog_message))
                        .with(
                                ModalDialogProperties.POSITIVE_BUTTON_TEXT,
                                mContext.getResources(),
                                R.string.cancel)
                        .with(
                                ModalDialogProperties.NEGATIVE_BUTTON_TEXT,
                                mContext.getResources(),
                                R.string.try_again)
                        .with(ModalDialogProperties.CANCEL_ON_TOUCH_OUTSIDE, true)
                        .build();
        mModalDialogManager.showDialog(mDialogModel, ModalDialogManager.ModalDialogType.APP, true);
    }
}
