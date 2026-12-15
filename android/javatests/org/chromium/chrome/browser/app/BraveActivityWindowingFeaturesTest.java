// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

package org.chromium.chrome.browser.app;

import static org.hamcrest.Matchers.notNullValue;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import static org.chromium.base.test.transit.Condition.whether;

import androidx.test.filters.MediumTest;
import androidx.test.platform.app.InstrumentationRegistry;

import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.ThreadUtils;
import org.chromium.base.TriState;
import org.chromium.base.test.transit.SimpleConditions;
import org.chromium.base.test.transit.Triggers;
import org.chromium.base.test.util.ApplicationTestUtils;
import org.chromium.base.test.util.CommandLineFlags;
import org.chromium.base.test.util.Criteria;
import org.chromium.base.test.util.CriteriaHelper;
import org.chromium.base.test.util.DoNotBatch;
import org.chromium.base.test.util.Features.DisableFeatures;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.flags.ChromeSwitches;
import org.chromium.chrome.browser.ntp.IncognitoNewTabPage;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tabmodel.IncognitoTabHostUtils;
import org.chromium.chrome.browser.tabmodel.TabModel;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTask;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeature;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskFeatureKey;
import org.chromium.chrome.browser.ui.browser_window.ChromeAndroidTaskTrackerFactory;
import org.chromium.chrome.browser.ui.extensions.windowing.ExtensionWindowControllerBridge;
import org.chromium.chrome.test.ChromeJUnit4ClassRunner;
import org.chromium.chrome.test.ChromeTabbedActivityTestRule;
import org.chromium.chrome.test.transit.page.NativePageCondition;
import org.chromium.chrome.test.transit.page.PageLoadedCondition;
import org.chromium.chrome.test.transit.tabmodel.TabAddedCondition;
import org.chromium.chrome.test.transit.tabmodel.TabSelectedCondition;
import org.chromium.chrome.test.util.MenuUtils;

/** Tests the extension window bridge registration in {@link BraveActivity}. */
@RunWith(ChromeJUnit4ClassRunner.class)
@CommandLineFlags.Add({ChromeSwitches.DISABLE_FIRST_RUN_EXPERIENCE})
@EnableFeatures(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS)
@DisableFeatures(ChromeFeatureList.ANDROID_OPEN_INCOGNITO_AS_WINDOW)
@DoNotBatch(reason = "Recreates ChromeTabbedActivity.")
public class BraveActivityWindowingFeaturesTest {
    @Rule
    public final ChromeTabbedActivityTestRule mActivityTestRule =
            new ChromeTabbedActivityTestRule();

    private Tab newIncognitoTabFromMenu() {
        ChromeTabbedActivity activity = mActivityTestRule.getActivity();
        TabModel tabModel = activity.getTabModelSelector().getModel(/* incognito= */ true);
        TabSelectedCondition tabSelected =
                new TabSelectedCondition(/* numTabsBeingSelected= */ 1, () -> tabModel);
        // IncognitoNewTabPageStation expects upstream's "You’ve gone Incognito" text, which Brave's
        // private NTP doesn't have, so wait on the Station's native page conditions only.
        NativePageCondition<IncognitoNewTabPage> incognitoNtp =
                new NativePageCondition<>(IncognitoNewTabPage.class, tabSelected);
        Triggers.runTo(
                        () ->
                                MenuUtils.invokeCustomMenuActionSync(
                                        InstrumentationRegistry.getInstrumentation(),
                                        activity,
                                        R.id.new_incognito_tab_menu_id))
                .waitFor(
                        new TabAddedCondition(/* numTabsBeingOpened= */ 1, () -> tabModel),
                        tabSelected,
                        new PageLoadedCondition(tabSelected, TriState.NOT_SET),
                        incognitoNtp,
                        SimpleConditions.uiThreadCondition(
                                "Incognito NTP is loaded",
                                incognitoNtp,
                                ntp -> whether(ntp.isLoadedForTests())));
        return tabSelected.get();
    }

    @Before
    public void setUp() {
        mActivityTestRule.startMainActivityOnBlankPage();
    }

    @Test
    @MediumTest
    public void testBridgePerProfile() {
        Tab incognitoTab = newIncognitoTabFromMenu();
        assertTrue(incognitoTab.isIncognito());
        Profile incognitoProfile = incognitoTab.getProfile();

        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    ChromeAndroidTask task = getChromeAndroidTask();
                    assertNotNull(getBridge(task, getRegularProfile()));
                    assertNotNull(getBridge(task, incognitoProfile));
                    assertEquals(2, countBridges(task));
                });
    }

    @Test
    @MediumTest
    public void testBridgeSurvivesClosingIncognitoTabsAfterRecreate() {
        assertTrue(newIncognitoTabFromMenu().isIncognito());

        ChromeTabbedActivity recreatedActivity =
                ApplicationTestUtils.recreateActivity(mActivityTestRule.getActivity());
        mActivityTestRule.setActivity(recreatedActivity);
        CriteriaHelper.pollUiThread(() -> mActivityTestRule.getActivityTab() != null);
        CriteriaHelper.pollUiThread(
                () ->
                        Criteria.checkThat(
                                getBridge(getChromeAndroidTask(), getRegularProfile()),
                                notNullValue()));

        // Destroys the incognito browser window.
        ThreadUtils.runOnUiThreadBlocking(IncognitoTabHostUtils::closeAllIncognitoTabs);
        CriteriaHelper.pollUiThread(
                () -> !mActivityTestRule.getActivity().getTabModelSelector().isIncognitoSelected());

        ThreadUtils.runOnUiThreadBlocking(
                () -> {
                    ChromeAndroidTask task = getChromeAndroidTask();
                    assertNotNull(getBridge(task, getRegularProfile()));
                    assertEquals(1, countBridges(task));
                });
        assertNotNull(mActivityTestRule.getActivityTab());
    }

    private ChromeAndroidTask getChromeAndroidTask() {
        ChromeAndroidTask task =
                ChromeAndroidTaskTrackerFactory.getInstance()
                        .get(mActivityTestRule.getActivity().getTaskId());
        assertNotNull(task);
        return task;
    }

    private Profile getRegularProfile() {
        return mActivityTestRule
                .getActivity()
                .getTabModelSelector()
                .getModel(/* incognito= */ false)
                .getProfile();
    }

    private ChromeAndroidTaskFeature getBridge(ChromeAndroidTask task, Profile profile) {
        return task.getFeatureForTesting(
                new ChromeAndroidTaskFeatureKey(
                        ExtensionWindowControllerBridge.class,
                        profile,
                        mActivityTestRule.getActivity().getWindowAndroid()));
    }

    private static int countBridges(ChromeAndroidTask task) {
        int count = 0;
        for (ChromeAndroidTaskFeature feature : task.getAllFeaturesForTesting()) {
            if (feature instanceof ExtensionWindowControllerBridge) {
                count++;
            }
        }
        return count;
    }
}
