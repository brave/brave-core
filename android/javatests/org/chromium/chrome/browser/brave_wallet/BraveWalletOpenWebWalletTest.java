/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.brave_wallet;

import static org.hamcrest.Matchers.is;
import static org.hamcrest.Matchers.notNullValue;

import android.app.Activity;

import androidx.test.filters.MediumTest;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ActivityState;
import org.chromium.base.ApplicationStatus;
import org.chromium.base.ThreadUtils;
import org.chromium.base.test.util.CommandLineFlags;
import org.chromium.base.test.util.Criteria;
import org.chromium.base.test.util.CriteriaHelper;
import org.chromium.base.test.util.DoNotBatch;
import org.chromium.base.test.util.HistogramWatcher;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.app.tabwindow.TabWindowManagerSingleton;
import org.chromium.chrome.browser.crypto_wallet.activities.BraveWalletActivity;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.multiwindow.MultiWindowUtils;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.chrome.test.ChromeTabbedActivityTestRule;
import org.chromium.chrome.test.util.ActivityTestUtils;

/**
 * Tests that showing the web Wallet from {@link BraveWalletActivity} brings the Wallet tab's window
 * to the front and dismisses the Wallet screen.
 */
@RunWith(ChromeJUnit4ClassRunner.class)
@CommandLineFlags.Add({ChromeSwitches.DISABLE_FIRST_RUN_EXPERIENCE})
@DoNotBatch(reason = "Each test opens and finishes BraveWalletActivity.")
public class BraveWalletOpenWebWalletTest {
    private static final String EARLY_FAILURE_HISTOGRAM =
            "Android.Intent.LaunchInInstance.EarlyFailureReason";
    private static final int ACTIVITY_NOT_FOUND_OR_WRONG_TYPE = 0;
    private static final String APP_TASK_RESULT_HISTOGRAM =
            "Android.Intent.LaunchInInstance.AppTaskStartActivity.Result";
    private static final String SAFE_START_RESULT_HISTOGRAM =
            "Android.Intent.LaunchInInstance.SafeStartActivity.Result";

    @Rule
    public final ChromeTabbedActivityTestRule mActivityTestRule =
            new ChromeTabbedActivityTestRule();

    @Before
    public void setUp() {
        mActivityTestRule.startMainActivityOnBlankPage();
    }

    @Test
    @MediumTest
    public void testShowWalletLaunchesIntoTheWalletTabWindow() {
        BraveWalletActivity walletActivity = openWalletScreen();

        // The bring-to-front intent is launched into the browser window, with no early failure.
        try (HistogramWatcher watcher =
                HistogramWatcher.newBuilder()
                        .expectNoRecords(EARLY_FAILURE_HISTOGRAM)
                        .expectBooleanRecord(
                                MultiWindowUtils.isMultiInstanceApi31Enabled()
                                        ? APP_TASK_RESULT_HISTOGRAM
                                        : SAFE_START_RESULT_HISTOGRAM,
                                true)
                        .build()) {
            ThreadUtils.runOnUiThreadBlocking(() -> walletActivity.showWallet(false));
        }

        assertWalletTabInFrontAndWalletScreenDismissed(walletActivity);
    }

    @Test
    @MediumTest
    public void testShowWalletFallsBackToMovingTheWindowTaskToFront() {
        BraveWalletActivity walletActivity = openWalletScreen();
        ChromeTabbedActivity tabbedActivity = mActivityTestRule.getActivity();
        // Make the browser's window id resolve to an activity that isn't a browser window, so
        // MultiWindowUtils.launchIntentInInstance() fails and openWebWallet() moves the window's
        // task to the front instead.
        int windowId =
                ThreadUtils.runOnUiThreadBlocking(
                        () ->
                                TabWindowManagerSingleton.getInstance()
                                        .getIdForWindow(tabbedActivity));
        MultiWindowUtils.setActivityByWindowIdForTesting(windowId, walletActivity);

        try (HistogramWatcher watcher =
                HistogramWatcher.newBuilder()
                        .expectIntRecord(EARLY_FAILURE_HISTOGRAM, ACTIVITY_NOT_FOUND_OR_WRONG_TYPE)
                        .expectNoRecords(APP_TASK_RESULT_HISTOGRAM)
                        .expectNoRecords(SAFE_START_RESULT_HISTOGRAM)
                        .build()) {
            ThreadUtils.runOnUiThreadBlocking(() -> walletActivity.showWallet(false));
        }

        assertWalletTabInFrontAndWalletScreenDismissed(walletActivity);
    }

    private BraveWalletActivity openWalletScreen() {
        Activity tabbedActivity = mActivityTestRule.getActivity();
        BraveWalletActivity walletActivity =
                ActivityTestUtils.waitForActivity(
                        InstrumentationRegistry.getInstrumentation(),
                        BraveWalletActivity.class,
                        () ->
                                ThreadUtils.runOnUiThreadBlocking(
                                        () ->
                                                ((BraveActivity) tabbedActivity)
                                                        .openBraveWallet(false, false, false)));
        CriteriaHelper.pollUiThread(
                () -> walletActivity.getLifecycleDispatcher().isNativeInitializationFinished());
        return walletActivity;
    }

    private void assertWalletTabInFrontAndWalletScreenDismissed(
            BraveWalletActivity walletActivity) {
        ChromeTabbedActivity tabbedActivity = mActivityTestRule.getActivity();
        CriteriaHelper.pollUiThread(
                () -> {
                    Criteria.checkThat(
                            walletActivity.isFinishing() || walletActivity.isDestroyed(), is(true));
                    Criteria.checkThat(
                            ApplicationStatus.getStateForActivity(tabbedActivity),
                            is(ActivityState.RESUMED));
                    Tab tab = tabbedActivity.getActivityTab();
                    Criteria.checkThat(tab, notNullValue());
                    Criteria.checkThat(tab.getUrl().getHost(), is(BraveActivity.BRAVE_WALLET_HOST));
                });
    }
}
