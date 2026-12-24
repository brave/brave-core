/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.content.Context;
import android.graphics.Rect;
import android.view.View;

import org.chromium.base.CallbackController;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.preferences.BravePref;
import org.chromium.chrome.browser.util.TabUtils;
import org.chromium.components.prefs.PrefService;

import java.util.function.BooleanSupplier;
import java.util.function.Consumer;

/**
 * Shows the New Tab Takeover disclosure tooltip next to the "Sponsored" label, and auto-displays it
 * while displays remain. The display count mirrors new_tab_takeover_disclosure_tooltip_util.cc.
 */
@NullMarked
class NewTabTakeoverDisclosureTooltipController {
    interface TooltipFactory {
        NewTabTakeoverDisclosureTooltip create(
                Context context,
                View disclosureLabel,
                NewTabTakeoverDisclosureTooltip.Delegate delegate);
    }

    private final View mRootView;
    private final PrefService mPrefService;
    private final BooleanSupplier mIsRewardsEnabled;
    private final TooltipFactory mTooltipFactory;

    private final NewTabTakeoverDisclosureTooltip.Delegate mTooltipDelegate =
            new NewTabTakeoverDisclosureTooltip.Delegate() {
                @Override
                public void onPopupWindowTooltipDismissed(NewTabTakeoverDisclosureTooltip tooltip) {
                    if (tooltip != mTooltip) {
                        return;
                    }
                    dismiss();
                }

                @Override
                public void onLearnMoreClicked(NewTabTakeoverDisclosureTooltip tooltip) {
                    dismiss();
                    suppressAutoDisplay();
                    TabUtils.openUrlInSameTab(NewTabTakeoverDisclosureTooltip.LEARN_MORE_URL);
                }

                @Override
                public void onCloseClicked(NewTabTakeoverDisclosureTooltip tooltip) {
                    dismiss();
                    suppressAutoDisplay();
                }
            };

    private @Nullable NewTabTakeoverDisclosureTooltip mTooltip;
    private @Nullable CallbackController mCallbackController;

    NewTabTakeoverDisclosureTooltipController(
            View rootView,
            PrefService prefService,
            BooleanSupplier isRewardsEnabled,
            TooltipFactory tooltipFactory,
            Consumer<Runnable> runWhenDisclosureLabelSettles,
            boolean shouldAutoDisplay) {
        mRootView = rootView;
        mPrefService = prefService;
        mIsRewardsEnabled = isRewardsEnabled;
        mTooltipFactory = tooltipFactory;

        if (shouldAutoDisplay && canAutoDisplay()) {
            CallbackController callbackController = new CallbackController();
            mCallbackController = callbackController;
            runWhenDisclosureLabelSettles.accept(
                    callbackController.makeCancelable(this::autoDisplay));
        }
    }

    void onDisclosureLabelClicked(View disclosureLabel) {
        diagNtt62942(
                "onDisclosureLabelClicked tooltip="
                        + System.identityHashCode(mTooltip)
                        + " tooltipShown="
                        + isTooltipShown());
        if (isTooltipShown()) {
            return;
        }

        openTooltip(disclosureLabel, /* shouldFadeIn= */ false);
    }

    void dismiss() {
        diagNtt62942("dismiss tooltip=" + System.identityHashCode(mTooltip));
        CallbackController callbackController = mCallbackController;
        if (callbackController != null) {
            mCallbackController = null;
            callbackController.destroy();
        }

        NewTabTakeoverDisclosureTooltip tooltip = mTooltip;
        if (tooltip == null) {
            return;
        }

        mTooltip = null;
        tooltip.dismiss();
    }

    private boolean isTooltipShown() {
        return mTooltip != null;
    }

    private @Nullable View findDisclosureLabelIfVisible() {
        View disclosureLabel = mRootView.findViewById(R.id.sponsored_label);
        if (disclosureLabel == null
                || !disclosureLabel.isShown()
                || !disclosureLabel.isLaidOut()
                || disclosureLabel.getAlpha() <= 0f
                || !isDisclosureLabelTextOnScreen(disclosureLabel)) {
            return null;
        }
        return disclosureLabel;
    }

    private static boolean isDisclosureLabelTextOnScreen(View disclosureLabel) {
        int baseline = disclosureLabel.getBaseline();
        Rect visibleRect = new Rect();
        return baseline >= 0
                && disclosureLabel.getLocalVisibleRect(visibleRect)
                && visibleRect.contains(0, 0, disclosureLabel.getWidth(), baseline);
    }

    private void openTooltip(View disclosureLabel, boolean shouldFadeIn) {
        NewTabTakeoverDisclosureTooltip tooltip =
                mTooltipFactory.create(
                        disclosureLabel.getContext(), disclosureLabel, mTooltipDelegate);
        mTooltip = tooltip;
        diagNtt62942(
                "openTooltip tooltip="
                        + System.identityHashCode(tooltip)
                        + " fadeIn="
                        + shouldFadeIn);
        if (shouldFadeIn) {
            tooltip.showWithFadeIn();
        } else {
            tooltip.show();
        }
    }

    private void autoDisplay() {
        diagNtt62942("autoDisplay");
        if (!canAutoDisplay()) {
            return;
        }

        View disclosureLabel = findDisclosureLabelIfVisible();
        if (disclosureLabel == null) {
            return;
        }

        recordAutoDisplay();
        if (!isTooltipShown()) {
            openTooltip(disclosureLabel, /* shouldFadeIn= */ true);
        }
    }

    // TODO(https://github.com/brave/brave-browser/issues/58801): Switch to
    // `kNewTabTakeoverDisclosureTooltipRemainingDisplayCount` once the New Tab
    // Takeover infobar is removed on all platforms.
    private void recordAutoDisplay() {
        mPrefService.setInteger(
                BravePref.NEW_TAB_TAKEOVER_INFOBAR_REMAINING_DISPLAY_COUNT,
                getRemainingDisplayCount() - 1);
    }

    private void suppressAutoDisplay() {
        mPrefService.setInteger(BravePref.NEW_TAB_TAKEOVER_INFOBAR_REMAINING_DISPLAY_COUNT, 0);
    }

    private boolean canAutoDisplay() {
        // TODO(aseren): DO NOT COMMIT. Local testing hack.
        if (true) return true;
        return !mIsRewardsEnabled.getAsBoolean() && getRemainingDisplayCount() > 0;
    }

    private int getRemainingDisplayCount() {
        return mPrefService.getInteger(BravePref.NEW_TAB_TAKEOVER_INFOBAR_REMAINING_DISPLAY_COUNT);
    }

    // TODO(NTT62942): Temporary diagnostics for QA, remove before landing.
    private void diagNtt62942(String message) {
        org.chromium.base.Log.i(
                "NTT62942",
                "%d NttController@%d %s",
                android.os.SystemClock.uptimeMillis(),
                System.identityHashCode(this),
                message);
    }
}
