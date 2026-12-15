/* Copyright (c) 2023 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.brave_leo;

import android.app.Activity;
import android.content.Context;
import android.view.inputmethod.InputMethodManager;

import org.jni_zero.CalledByNative;

import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.settings.BraveLeoPreferences;
import org.chromium.chrome.browser.settings.SettingsNavigationFactory;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.chrome.browser.tabmodel.document.ChromeAsyncTabLauncher;
import org.chromium.components.browser_ui.settings.SettingsNavigation;
import org.chromium.content_public.browser.WebContents;
import org.chromium.ui.base.WindowAndroid;

/** Launches Brave Leo settings page or subscription. */
public class BraveLeoSettingsLauncherHelper {
    private static final String ACCOUNT_PAGE_URL = "https://account.brave.com/";
    private static SettingsNavigation sLauncher;

    @CalledByNative
    private static void showBraveLeoSettings(WebContents webContents) {
        Context context = webContents.getTopLevelNativeWindow().getActivity().get();
        if (context == null) {
            return;
        }
        getLauncher().startSettings(context, BraveLeoPreferences.class);
    }

    @CalledByNative
    private static void goPremium(WebContents webContents) {
        BraveLeoUtils.goPremium(webContents.getTopLevelNativeWindow().getActivity().get());
    }

    @CalledByNative
    private static void managePremium(WebContents webContents) {
        if (BraveLeoPrefUtils.getIsSubscriptionActive(Profile.fromWebContents(webContents))) {
            BraveLeoUtils.openManageSubscription();
        } else {
            openURL(webContents, ACCOUNT_PAGE_URL);
        }
    }

    @CalledByNative
    private static void openURL(WebContents webContents, String url) {
        WindowAndroid window = webContents.getTopLevelNativeWindow();
        Activity activity = window != null ? window.getActivity().get() : null;
        new ChromeAsyncTabLauncher(/* incognito= */ false, activity)
                .launchUrl(url, TabLaunchType.FROM_CHROME_UI);
    }

    @CalledByNative
    private static void handleVoiceRecognition(WebContents webContents, String conversationUuid) {
        new BraveLeoVoiceRecognitionHandler(
                        webContents.getTopLevelNativeWindow(), webContents, conversationUuid)
                .startVoiceRecognition();
    }

    @CalledByNative
    private static void handleShowSoftKeyboard(WebContents webContents) {
        WindowAndroid windowAndroid = webContents.getTopLevelNativeWindow();
        if (windowAndroid == null || windowAndroid.getActivity() == null) {
            return;
        }
        Activity activity = windowAndroid.getActivity().get();
        if (activity == null
                || activity.getWindow() == null
                || activity.getWindow().getCurrentFocus() == null) {
            return;
        }
        InputMethodManager imm =
                (InputMethodManager) activity.getSystemService(Context.INPUT_METHOD_SERVICE);
        imm.showSoftInput(activity.getWindow().getCurrentFocus(), 0);
    }

    @CalledByNative
    private static void closeActivity(WebContents webContents) {
        WindowAndroid windowAndroid = webContents.getTopLevelNativeWindow();
        if (windowAndroid == null) {
            return;
        }
        Activity activity = windowAndroid.getActivity().get();
        if (activity == null) {
            return;
        }
        activity.finish();
    }

    private static SettingsNavigation getLauncher() {
        return sLauncher != null ? sLauncher : SettingsNavigationFactory.createSettingsNavigation();
    }
}
