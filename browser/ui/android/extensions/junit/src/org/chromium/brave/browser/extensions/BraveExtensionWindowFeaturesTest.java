/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.brave.browser.extensions;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTask;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeature;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeatureKey;
import org.chromium.chrome.browser.ui.extensions.browser_window_helper.ExtensionBrowserWindowHelperBridge;
import org.chromium.chrome.browser.ui.extensions.windowing.ExtensionWindowControllerBridge;
import org.chromium.ui.base.ActivityWindowAndroid;

import java.util.List;

/** Unit tests for {@link BraveExtensionWindowFeatures}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveExtensionWindowFeaturesTest {
    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private ChromeAndroidTask mTask;
    @Mock private ActivityWindowAndroid mActivityWindowAndroid;
    @Mock private ActivityWindowAndroid mOtherActivityWindowAndroid;
    @Mock private Profile mRegularProfile;
    @Mock private Profile mIncognitoProfile;

    @Before
    public void setUp() {
        when(mTask.getValidProfilesForActivity(mActivityWindowAndroid))
                .thenReturn(List.of(mRegularProfile));
    }

    @Test
    public void testAttach_addsFeaturesForEachExistingWindow() {
        when(mTask.getValidProfilesForActivity(mActivityWindowAndroid))
                .thenReturn(List.of(mRegularProfile, mIncognitoProfile));

        BraveExtensionWindowFeatures features =
                BraveExtensionWindowFeatures.attach(mTask, mActivityWindowAndroid);

        verifyFeaturesAdded(mRegularProfile, mActivityWindowAndroid);
        verifyFeaturesAdded(mIncognitoProfile, mActivityWindowAndroid);
        verify(mTask).addAndroidBrowserWindowObserver(features);
    }

    @Test
    public void testWindowAddedForSameActivity_addsFeatures() {
        BraveExtensionWindowFeatures features =
                BraveExtensionWindowFeatures.attach(mTask, mActivityWindowAndroid);

        features.onBrowserWindowAdded(mIncognitoProfile, mActivityWindowAndroid);

        verifyFeaturesAdded(mIncognitoProfile, mActivityWindowAndroid);
    }

    @Test
    public void testWindowAddedForOtherActivity_isIgnored() {
        BraveExtensionWindowFeatures features =
                BraveExtensionWindowFeatures.attach(mTask, mActivityWindowAndroid);
        clearInvocations(mTask);

        features.onBrowserWindowAdded(mIncognitoProfile, mOtherActivityWindowAndroid);
        features.onBrowserWindowAdded(mIncognitoProfile, null);

        verify(mTask, never()).addFeature(any(), any());
    }

    @Test
    public void testDetach_removesObserver() {
        BraveExtensionWindowFeatures features =
                BraveExtensionWindowFeatures.attach(mTask, mActivityWindowAndroid);

        features.detach();

        verify(mTask).removeAndroidBrowserWindowObserver(features);
    }

    private void verifyFeaturesAdded(Profile profile, ActivityWindowAndroid window) {
        verifyFeatureAdded(ExtensionBrowserWindowHelperBridge.class, profile, window);
        verifyFeatureAdded(ExtensionWindowControllerBridge.class, profile, window);
    }

    private void verifyFeatureAdded(
            Class<? extends ChromeAndroidTaskFeature> featureClass,
            Profile profile,
            ActivityWindowAndroid activityWindowAndroid) {
        verify(mTask)
                .addFeature(
                        eq(
                                new ChromeAndroidTaskFeatureKey(
                                        featureClass, profile, activityWindowAndroid)),
                        any());
    }
}
