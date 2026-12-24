/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.ntp;

import android.content.Context;
import android.content.res.Resources;
import android.graphics.Rect;
import android.text.method.LinkMovementMethod;
import android.text.style.ClickableSpan;
import android.view.Gravity;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.ViewTreeObserver;
import android.widget.TextView;

import androidx.core.content.ContextCompat;

import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.custom_layout.popup_window_tooltip.PopupWindowTooltip;
import org.chromium.chrome.browser.custom_layout.popup_window_tooltip.PopupWindowTooltipUtils;
import org.chromium.ui.text.SpanApplier;
import org.chromium.ui.text.SpanApplier.SpanInfo;

/**
 * The New Tab Takeover disclosure tooltip, anchored above the "Sponsored" label, or below it if
 * there is not enough space above.
 */
@NullMarked
class NewTabTakeoverDisclosureTooltip {
    static final String LEARN_MORE_URL =
            "https://support.brave.app/hc/en-us/articles/35182999599501";

    private static final long FADE_IN_DURATION_MS = 300;

    interface Delegate {
        void onPopupWindowTooltipDismissed(NewTabTakeoverDisclosureTooltip tooltip);

        void onLearnMoreClicked(NewTabTakeoverDisclosureTooltip tooltip);

        void onCloseClicked(NewTabTakeoverDisclosureTooltip tooltip);
    }

    private final PopupWindowTooltip mTooltip;
    private final View mDisclosureLabel;
    private final ViewTreeObserver.OnPreDrawListener mFollowDisclosureLabelListener;

    NewTabTakeoverDisclosureTooltip(Context context, View disclosureLabel, Delegate delegate) {
        mDisclosureLabel = disclosureLabel;
        Resources resources = context.getResources();
        int maxWidth =
                resources.getDimensionPixelSize(R.dimen.new_tab_takeover_disclosure_tooltip_width);
        int screenMargin =
                resources.getDimensionPixelSize(
                        R.dimen.new_tab_takeover_disclosure_tooltip_screen_margin);
        int width =
                Math.min(maxWidth, resources.getDisplayMetrics().widthPixels - 2 * screenMargin);
        int arrowWidth =
                resources.getDimensionPixelSize(
                        R.dimen.new_tab_takeover_disclosure_tooltip_arrow_width);
        int arrowHeight =
                resources.getDimensionPixelSize(
                        R.dimen.new_tab_takeover_disclosure_tooltip_arrow_height);
        float borderWidth =
                resources.getDimension(R.dimen.new_tab_takeover_disclosure_tooltip_border_width);

        View tooltipView =
                LayoutInflater.from(context)
                        .inflate(R.layout.new_tab_takeover_disclosure_tooltip, null, false);

        TextView textView = tooltipView.findViewById(R.id.new_tab_takeover_disclosure_tooltip_text);
        textView.setText(buildText(context, () -> delegate.onLearnMoreClicked(this)));
        textView.setMovementMethod(LinkMovementMethod.getInstance());

        View closeButton =
                tooltipView.findViewById(R.id.new_tab_takeover_disclosure_tooltip_close_button);
        closeButton.setOnClickListener(view -> delegate.onCloseClicked(this));

        boolean showAboveDisclosureLabel =
                fitsAboveDisclosureLabel(disclosureLabel, tooltipView, width, arrowHeight);

        mTooltip =
                new PopupWindowTooltip.Builder(context)
                        .anchorView(disclosureLabel)
                        .contentView(tooltipView)
                        .gravity(showAboveDisclosureLabel ? Gravity.TOP : Gravity.BOTTOM)
                        .arrowColor(ContextCompat.getColor(context, R.color.container_background))
                        .arrowBorder(
                                ContextCompat.getColor(context, R.color.divider_subtle),
                                borderWidth)
                        .dismissOnInsideTouch(false)
                        .dismissOnOutsideTouch(true)
                        .backgroundDimDisabled(true)
                        .invisibleBeforeDismiss(true)
                        .padding(0f)
                        .arrowWidth((float) arrowWidth)
                        .arrowHeight((float) arrowHeight)
                        .margin(0f)
                        .onDismissListener(
                                tooltip -> {
                                    diagNtt62942(
                                            "onPopupDismissed popup="
                                                    + System.identityHashCode(tooltip));
                                    stopFollowingDisclosureLabel();
                                    delegate.onPopupWindowTooltipDismissed(this);
                                })
                        .build();
        mFollowDisclosureLabelListener =
                () -> {
                    mTooltip.updateLocation();
                    return true;
                };

        PopupWindowTooltipUtils.setWidth(tooltipView, width);

        ViewGroup tooltipLayout = (ViewGroup) tooltipView.getParent();
        int shadowPadding = (int) tooltipView.getElevation();
        // The arrow already leaves room for the shadow on its side of the bubble so no padding is
        // needed there.
        tooltipLayout.setPadding(
                /* left= */ shadowPadding,
                /* top= */ showAboveDisclosureLabel ? shadowPadding : 0,
                /* right= */ shadowPadding,
                /* bottom= */ showAboveDisclosureLabel ? 0 : shadowPadding);
        tooltipLayout.setClipToPadding(false);
    }

    void show() {
        diagNtt62942("show");
        startFollowingDisclosureLabel();
        mTooltip.show();
    }

    void showWithFadeIn() {
        diagNtt62942("showWithFadeIn");
        startFollowingDisclosureLabel();
        mTooltip.showWithFadeIn(FADE_IN_DURATION_MS);
    }

    void dismiss() {
        diagNtt62942("dismiss");
        stopFollowingDisclosureLabel();
        mTooltip.dismiss();
    }

    private void startFollowingDisclosureLabel() {
        mDisclosureLabel.getViewTreeObserver().addOnPreDrawListener(mFollowDisclosureLabelListener);
    }

    private void stopFollowingDisclosureLabel() {
        ViewTreeObserver observer = mDisclosureLabel.getViewTreeObserver();
        if (observer.isAlive()) {
            observer.removeOnPreDrawListener(mFollowDisclosureLabelListener);
        }
    }

    private static boolean fitsAboveDisclosureLabel(
            View disclosureLabel, View tooltipView, int width, int extraHeight) {
        tooltipView.measure(
                View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                View.MeasureSpec.makeMeasureSpec(0, View.MeasureSpec.UNSPECIFIED));
        int tooltipHeight = tooltipView.getMeasuredHeight();

        Rect visibleDisplayFrame = new Rect();
        disclosureLabel.getWindowVisibleDisplayFrame(visibleDisplayFrame);
        float spaceAboveDisclosureLabel =
                PopupWindowTooltipUtils.calculeRectOnScreen(disclosureLabel).top
                        - visibleDisplayFrame.top;
        return spaceAboveDisclosureLabel >= tooltipHeight + extraHeight;
    }

    private static CharSequence buildText(Context context, Runnable onLearnMoreClicked) {
        return SpanApplier.applySpans(
                context.getString(R.string.new_tab_takeover_disclosure_tooltip_text),
                new SpanInfo(
                        "<link>",
                        "</link>",
                        new ClickableSpan() {
                            @Override
                            public void onClick(View widget) {
                                onLearnMoreClicked.run();
                            }
                        }));
    }

    // TODO(NTT62942): Temporary diagnostics for QA, remove before landing.
    private void diagNtt62942(String message) {
        org.chromium.base.Log.i(
                "NTT62942",
                "%d NttTooltip@%d %s",
                android.os.SystemClock.uptimeMillis(),
                System.identityHashCode(this),
                message);
    }
}
