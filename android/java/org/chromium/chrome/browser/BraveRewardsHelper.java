/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser;

import android.content.Context;
import android.graphics.Typeface;
import android.os.Build;
import android.text.Html;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.ClickableSpan;
import android.text.style.StyleSpan;

import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;

@NullMarked
public class BraveRewardsHelper {
    private static final String PREF_SHOW_BRAVE_REWARDS_ONBOARDING_MODAL =
            "show_brave_rewards_onboarding_modal";
    private static final String PREF_SHOW_BRAVE_REWARDS_ONBOARDING_ONCE =
            "show_brave_rewards_onboarding_once";
    private static final String PREF_SHOW_DECLARE_GEO_MODAL = "show_declare_geo_modal";
    private static final String PREF_SHOW_ONBOARDING_MINI_MODAL = "show_onboarding_mini_modal";
    private static final String PREF_NEXT_REWARDS_ONBOARDING_MODAL_DATE =
            "next_rewards_onboarding_modal_date";
    private static final String PREF_REWARDS_ENV_CHANGE = "rewards_env_change";
    private static final String PREF_REWARDS_ONBOARDING_MODAL = "rewards_onboarding_modal";
    private static final String PREF_REWARDS_ONBOARDING_ICON_TIMING =
            "rewards_onboarding_icon_timing";
    private static final String PREF_REWARDS_ONBOARDING_ICON_INVISIBLE_TIMING =
            "rewards_onboarding_icon_invisible_timing";
    private static final String PREF_REWARDS_ONBOARDING_ICON_INVISIBLE =
            "rewards_onboarding_icon_invisible";

    public static boolean isRewardsEnabled() {
        BraveRewardsNativeWorker worker = BraveRewardsNativeWorker.getInstance();
        return worker != null && worker.isRewardsEnabled();
    }

    public static void resetRewards() {
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_REWARDS_ENV_CHANGE, false);
        ChromeSharedPreferences.getInstance().writeLong(PREF_NEXT_REWARDS_ONBOARDING_MODAL_DATE, 0);
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_REWARDS_ONBOARDING_MODAL, false);
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_SHOW_ONBOARDING_MINI_MODAL, true);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_SHOW_BRAVE_REWARDS_ONBOARDING_MODAL, true);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_SHOW_BRAVE_REWARDS_ONBOARDING_ONCE, false);
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_SHOW_DECLARE_GEO_MODAL, false);
        ChromeSharedPreferences.getInstance().writeLong(PREF_REWARDS_ONBOARDING_ICON_TIMING, 0);
        ChromeSharedPreferences.getInstance()
                .writeLong(PREF_REWARDS_ONBOARDING_ICON_INVISIBLE_TIMING, 0);
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_REWARDS_ONBOARDING_ICON_INVISIBLE, false);
    }

    public static void setRewardsEnvChange(boolean isEnabled) {
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_REWARDS_ENV_CHANGE, isEnabled);
    }

    public static boolean hasRewardsEnvChange() {
        return ChromeSharedPreferences.getInstance().readBoolean(PREF_REWARDS_ENV_CHANGE, false);
    }

    public static long getNextRewardsOnboardingModalDate() {
        return ChromeSharedPreferences.getInstance()
                .readLong(PREF_NEXT_REWARDS_ONBOARDING_MODAL_DATE, 0);
    }

    public static void setNextRewardsOnboardingModalDate(long nextDate) {
        ChromeSharedPreferences.getInstance()
                .writeLong(PREF_NEXT_REWARDS_ONBOARDING_MODAL_DATE, nextDate);
    }

    public static long getRewardsOnboardingIconTiming() {
        return ChromeSharedPreferences.getInstance().readLong(PREF_REWARDS_ONBOARDING_ICON_TIMING);
    }

    public static void setRewardsOnboardingIconTiming(long nextDate) {
        ChromeSharedPreferences.getInstance()
                .writeLong(PREF_REWARDS_ONBOARDING_ICON_TIMING, nextDate);
    }

    public static long getRewardsOnboardingIconInvisibleTiming() {
        return ChromeSharedPreferences.getInstance()
                .readLong(PREF_REWARDS_ONBOARDING_ICON_INVISIBLE_TIMING);
    }

    public static void setRewardsOnboardingIconInvisibleTiming(long nextDate) {
        ChromeSharedPreferences.getInstance()
                .writeLong(PREF_REWARDS_ONBOARDING_ICON_INVISIBLE_TIMING, nextDate);
    }

    public static void setRewardsOnboardingIconInvisible(boolean hasUpdated) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_REWARDS_ONBOARDING_ICON_INVISIBLE, hasUpdated);
    }

    public static boolean hasRewardsOnboardingIconInvisibleUpdated() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(PREF_REWARDS_ONBOARDING_ICON_INVISIBLE, false);
    }

    public static void setRewardsOnboardingModalShown(boolean isShown) {
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_REWARDS_ONBOARDING_MODAL, isShown);
    }

    public static boolean hasRewardsOnboardingModalShown() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(PREF_REWARDS_ONBOARDING_MODAL, false);
    }

    public static boolean shouldShowRewardsOnboardingModalOnDay4() {
        BraveRewardsNativeWorker braveRewardsNativeWorker = BraveRewardsNativeWorker.getInstance();
        if (!hasRewardsOnboardingModalShown()
                && (getNextRewardsOnboardingModalDate() > 0
                        && System.currentTimeMillis() > getNextRewardsOnboardingModalDate())
                && shouldShowBraveRewardsOnboardingModal()
                && braveRewardsNativeWorker != null
                && braveRewardsNativeWorker.isSupported()) {
            if (isRewardsEnabled()) {
                setRewardsOnboardingModalShown(true);
                return false;
            } else {
                return true;
            }
        }
        return false;
    }

    public static boolean shouldShowMiniOnboardingModal() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(PREF_SHOW_ONBOARDING_MINI_MODAL, true);
    }

    public static void setShowMiniOnboardingModal(boolean enabled) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_SHOW_ONBOARDING_MINI_MODAL, enabled);
    }

    public static boolean shouldShowBraveRewardsOnboardingModal() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(PREF_SHOW_BRAVE_REWARDS_ONBOARDING_MODAL, true);
    }

    public static void setShowBraveRewardsOnboardingModal(boolean enabled) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_SHOW_BRAVE_REWARDS_ONBOARDING_MODAL, enabled);
    }

    public static boolean shouldShowBraveRewardsOnboardingOnce() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(PREF_SHOW_BRAVE_REWARDS_ONBOARDING_ONCE, false);
    }

    public static void setShowBraveRewardsOnboardingOnce(boolean enabled) {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(PREF_SHOW_BRAVE_REWARDS_ONBOARDING_ONCE, enabled);
    }

    public static boolean shouldShowDeclareGeoModal() {
        return ChromeSharedPreferences.getInstance()
                .readBoolean(PREF_SHOW_DECLARE_GEO_MODAL, false);
    }

    public static void setShowDeclareGeoModal(boolean enabled) {
        ChromeSharedPreferences.getInstance().writeBoolean(PREF_SHOW_DECLARE_GEO_MODAL, enabled);
    }

    public static ChromeTabbedActivity getChromeTabbedActivity() {
        return BraveActivity.getChromeTabbedActivity();
    }

    @Nullable
    public static Tab currentActiveChromeTabbedActivityTab() {
        ChromeTabbedActivity activity = BraveRewardsHelper.getChromeTabbedActivity();
        if (activity == null) {
            return null;
        }

        MonotonicObservableSupplier<TabModelSelector> supplier =
                activity.getTabModelSelectorSupplier();
        TabModelSelector selector = supplier.get();
        if (selector == null) {
            return null;
        }

        return activity.getActivityTab();
    }

    public static Spanned spannedFromHtmlString(String string) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            return Html.fromHtml(string, Html.FROM_HTML_MODE_LEGACY);
        } else {
            return Html.fromHtml(string);
        }
    }

    public static void setSpan(
            Context context,
            String text,
            SpannableString tosTextSS,
            int stringId,
            ClickableSpan clickableSpan) {
        String spanString = context.getResources().getString(stringId);
        int spanLength = spanString.length();
        int index = text.indexOf(spanString);
        tosTextSS.setSpan(
                clickableSpan, index, index + spanLength, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
        Typeface typeface = Typeface.create("sans-serif", Typeface.NORMAL);
        tosTextSS.setSpan(
                new StyleSpan(typeface.getStyle()),
                index,
                index + spanLength,
                Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }
}
