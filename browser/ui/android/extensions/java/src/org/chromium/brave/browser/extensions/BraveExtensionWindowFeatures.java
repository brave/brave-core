/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import androidx.annotation.VisibleForTesting;

import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.ui.browser_window.AndroidBrowserWindowObserver;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTask;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeatureKey;
import org.chromium.chrome.browser.ui.extensions.browser_window_helper.ExtensionBrowserWindowHelperBridge;
import org.chromium.chrome.browser.ui.extensions.browser_window_helper.ExtensionBrowserWindowHelperBridgeFactory;
import org.chromium.chrome.browser.ui.extensions.windowing.ExtensionWindowControllerBridge;
import org.chromium.chrome.browser.ui.extensions.windowing.ExtensionWindowControllerBridgeFactory;
import org.chromium.ui.base.ActivityWindowAndroid;

/** Adds extension window features for each browser window, so tab APIs also see incognito tabs. */
@NullMarked
public class BraveExtensionWindowFeatures implements AndroidBrowserWindowObserver {
    private final ChromeAndroidTask mTask;
    private final ActivityWindowAndroid mActivityWindowAndroid;

    public static BraveExtensionWindowFeatures attach(
            ChromeAndroidTask task, ActivityWindowAndroid activityWindowAndroid) {
        BraveExtensionWindowFeatures features =
                new BraveExtensionWindowFeatures(task, activityWindowAndroid);
        for (Profile profile : task.getValidProfilesForActivity(activityWindowAndroid)) {
            features.addFeatures(profile);
        }
        task.addAndroidBrowserWindowObserver(features);
        return features;
    }

    private BraveExtensionWindowFeatures(
            ChromeAndroidTask task, ActivityWindowAndroid activityWindowAndroid) {
        mTask = task;
        mActivityWindowAndroid = activityWindowAndroid;
    }

    public void detach() {
        mTask.removeAndroidBrowserWindowObserver(this);
    }

    @Override
    public void onBrowserWindowAdded(AndroidBrowserWindowInfo windowInfo) {
        onBrowserWindowAdded(windowInfo.mProfile, windowInfo.mActivityWindowAndroid);
    }

    @Override
    public void onBrowserWindowRemoved(AndroidBrowserWindowInfo windowInfo) {}

    @VisibleForTesting(otherwise = VisibleForTesting.PRIVATE)
    void onBrowserWindowAdded(
            Profile profile, @Nullable ActivityWindowAndroid activityWindowAndroid) {
        if (activityWindowAndroid != mActivityWindowAndroid) return;
        addFeatures(profile);
    }

    private void addFeatures(Profile profile) {
        mTask.addFeature(
                new ChromeAndroidTaskFeatureKey(
                        ExtensionBrowserWindowHelperBridge.class, profile, mActivityWindowAndroid),
                ExtensionBrowserWindowHelperBridgeFactory::create);
        mTask.addFeature(
                new ChromeAndroidTaskFeatureKey(
                        ExtensionWindowControllerBridge.class, profile, mActivityWindowAndroid),
                ExtensionWindowControllerBridgeFactory::create);
    }
}
