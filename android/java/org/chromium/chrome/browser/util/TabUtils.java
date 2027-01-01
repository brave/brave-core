/**
 * Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

package org.chromium.chrome.browser.util;

import static androidx.browser.customtabs.CustomTabsIntent.COLOR_SCHEME_DARK;
import static androidx.browser.customtabs.CustomTabsIntent.COLOR_SCHEME_LIGHT;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.provider.Browser;

import androidx.browser.customtabs.CustomTabsIntent;

import org.jni_zero.CalledByNative;

import org.chromium.base.IntentUtils;
import org.chromium.base.Log;
import org.chromium.build.annotations.NullMarked;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.LaunchIntentDispatcher;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.ui.util.ColorUtils;

@NullMarked
public class TabUtils {
    private static final String TAG = "TabUtils";

    public static void openUrlInNewTab(boolean isIncognito, String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            braveActivity.getTabCreator(isIncognito).launchUrl(url, TabLaunchType.FROM_CHROME_UI);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUrlInNewTab", e);
        }
    }

    public static void openUrlInSameTab(String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            if (braveActivity.getActivityTab() != null) {
                LoadUrlParams loadUrlParams = new LoadUrlParams(url);
                braveActivity.getActivityTab().loadUrl(loadUrlParams);
            }
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUrlInSameTab", e);
        }
    }

    public static void reloadIgnoringCache() {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            if (braveActivity.getActivityTab() != null) {
                braveActivity.getActivityTab().reloadIgnoringCache();
            }
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "reloadIgnoringCache", e);
        }
    }

    /**
     * Brings the ChromeTabbedActivity to the foreground of the screen. Creates an intent that
     * clears the activity stack and brings ChromeTabbedActivity to the top with ACTION_VIEW.
     *
     * @param activity The activity context used to create and start the intent
     */
    public static void bringChromeTabbedActivityToTheTop(Activity activity) {
        Intent braveActivityIntent = new Intent(activity, ChromeTabbedActivity.class);
        braveActivityIntent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        braveActivityIntent.setAction(Intent.ACTION_VIEW);
        activity.startActivity(braveActivityIntent);
    }

    /**
     * Opens a URL in a new or existing tab using BraveActivity. This method attempts to open the
     * URL in BraveActivity and bring it to the foreground. If BraveActivity cannot be found, logs
     * an error.
     *
     * @param url The URL to open in BraveActivity
     */
    @CalledByNative
    public static void openURLWithBraveActivity(String url) {
        try {
            BraveActivity activity = BraveActivity.getBraveActivity();
            activity.openNewOrSelectExistingTab(url, true);
            TabUtils.bringChromeTabbedActivityToTheTop(activity);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openURLWithBraveActivity error", e);
        }
    }

    /**
     * Open link in a custom tab
     *
     * @param context packageContext/source of the intent
     * @param url to be opened
     */
    public static void openUrlInCustomTab(Context context, String url) {
        CustomTabsIntent customTabIntent =
                new CustomTabsIntent.Builder()
                        .setShowTitle(true)
                        .setColorScheme(ColorUtils.inNightMode(context) ? COLOR_SCHEME_DARK
                                                                        : COLOR_SCHEME_LIGHT)
                        .build();
        customTabIntent.intent.setData(Uri.parse(url));

        Intent intent = LaunchIntentDispatcher.createCustomTabActivityIntent(
                context, customTabIntent.intent);
        intent.setPackage(context.getPackageName());
        intent.putExtra(Browser.EXTRA_APPLICATION_ID, context.getPackageName());
        if (!(context instanceof Activity)) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        IntentUtils.addTrustedIntentExtras(intent);

        context.startActivity(intent);
    }
}
