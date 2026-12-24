/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.tabbed_mode;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.verify;

import android.app.Activity;

import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.Mockito;
import org.robolectric.Robolectric;

import org.chromium.base.BravePreferenceKeys;
import org.chromium.base.supplier.ObservableSuppliers;
import org.chromium.base.supplier.SettableMonotonicObservableSupplier;
import org.chromium.base.supplier.SettableNullableObservableSupplier;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.base.test.util.Features.EnableFeatures;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.browser.ActivityTabProvider;
import org.chromium.chrome.browser.bookmarks.BookmarkModel;
import org.chromium.chrome.browser.browser_controls.BrowserControlsVisibilityManager;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.glic.toolbar_button.GlicButtonDelegate;
import org.chromium.chrome.browser.lifecycle.ActivityLifecycleDispatcher;
import org.chromium.chrome.browser.preferences.ChromeSharedPreferences;
import org.chromium.chrome.browser.preferences.ProfilePreferenceKeys;
import org.chromium.chrome.browser.profiles.ProfileSharedPreferences;
import org.chromium.chrome.browser.profiles.ProfileTokenProvider;
import org.chromium.chrome.browser.tab_group_suggestion.toolbar.GroupSuggestionsButtonController;
import org.chromium.chrome.browser.tabmodel.TabCreatorManager;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.tabstrip.StripVisibilityState;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarBehavior;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonController;
import org.chromium.chrome.browser.toolbar.adaptive.AdaptiveToolbarButtonVariant;
import org.chromium.chrome.browser.toolbar.adaptive.OptionalNewTabButtonController;
import org.chromium.chrome.browser.ttc.TtcEntryPoint;

import java.util.Arrays;
import java.util.function.Supplier;

/** Unit tests for {@link BraveTabbedAdaptiveToolbarBehavior}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveTabbedAdaptiveToolbarBehaviorTest {
    @Mock private GlicButtonDelegate mGlicButtonDelegate;
    @Mock private TtcEntryPoint mTtcEntryPoint;

    private BraveTabbedAdaptiveToolbarBehavior mBehavior;

    @Before
    public void setUp() {
        Activity activity = Robolectric.setupActivity(Activity.class);
        AdaptiveToolbarBehavior.sValidButtons.clear();

        SettableNullableObservableSupplier<BookmarkModel> bookmarkModelSupplier =
                ObservableSuppliers.createNullable();
        SettableMonotonicObservableSupplier<Integer> tabStripVisibilitySupplier =
                ObservableSuppliers.createMonotonic();
        tabStripVisibilitySupplier.set(StripVisibilityState.VISIBLE);

        ActivityLifecycleDispatcher lifecycleDispatcher =
                Mockito.mock(ActivityLifecycleDispatcher.class);
        Supplier<@Nullable TabCreatorManager> tabCreatorManagerSupplier = () -> null;
        Supplier<GroupSuggestionsButtonController> groupSuggestionsControllerSupplier = () -> null;
        Supplier<TabModelSelector> tabModelSelectorSupplier = () -> null;

        mBehavior =
                new BraveTabbedAdaptiveToolbarBehavior(
                        activity,
                        lifecycleDispatcher,
                        tabCreatorManagerSupplier,
                        () -> null,
                        bookmarkModelSupplier,
                        new ActivityTabProvider(),
                        () -> {},
                        groupSuggestionsControllerSupplier,
                        tabModelSelectorSupplier,
                        tabStripVisibilitySupplier,
                        mGlicButtonDelegate,
                        () -> null,
                        Mockito.mock(BrowserControlsVisibilityManager.class),
                        ObservableSuppliers.alwaysFalse(),
                        ObservableSuppliers.alwaysFalse(),
                        mTtcEntryPoint);
    }

    @After
    public void tearDown() {
        AdaptiveToolbarBehavior.sValidButtons.clear();
        ChromeSharedPreferences.getInstance()
                .removeKey(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED);
        ProfileSharedPreferences.getForProfileToken(ProfileTokenProvider.DEFAULT_PROFILE_TOKEN)
                .removeKey(ProfilePreferenceKeys.BOTTOM_BAR_ENABLED);
    }

    private static void enableBottomBar() {
        ProfileSharedPreferences.getForProfileToken(ProfileTokenProvider.DEFAULT_PROFILE_TOKEN)
                .writeBoolean(ProfilePreferenceKeys.BOTTOM_BAR_ENABLED, true);
    }

    @Test
    public void resultFilter_returnsBraveVariantWhenDefaultIsUnknown() {
        int result = mBehavior.resultFilter(Arrays.asList(AdaptiveToolbarButtonVariant.BOOKMARKS));

        assertEquals(AdaptiveToolbarButtonVariant.BOOKMARKS, result);
    }

    @Test
    public void resultFilter_keepsCommonVariantPriority() {
        int result =
                mBehavior.resultFilter(
                        Arrays.asList(
                                AdaptiveToolbarButtonVariant.SHARE,
                                AdaptiveToolbarButtonVariant.HISTORY));

        assertEquals(AdaptiveToolbarButtonVariant.SHARE, result);
    }

    @Test
    public void resultFilter_keepsTabGroupingWhenTabGroupsEnabled() {
        // Tab groups are enabled by default (no pref written).
        AdaptiveToolbarBehavior.sValidButtons.add(AdaptiveToolbarButtonVariant.TAB_GROUPING);

        int result =
                mBehavior.resultFilter(Arrays.asList(AdaptiveToolbarButtonVariant.TAB_GROUPING));

        assertEquals(AdaptiveToolbarButtonVariant.TAB_GROUPING, result);
    }

    @Test
    public void resultFilter_dropsTabGroupingWhenTabGroupsDisabled() {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, false);
        AdaptiveToolbarBehavior.sValidButtons.add(AdaptiveToolbarButtonVariant.TAB_GROUPING);

        // The only predicted button is Tab grouping, which is filtered out, so nothing is shown.
        int result =
                mBehavior.resultFilter(Arrays.asList(AdaptiveToolbarButtonVariant.TAB_GROUPING));

        assertEquals(AdaptiveToolbarButtonVariant.UNKNOWN, result);
    }

    @Test
    public void canShowManualOverride_allowsTabGroupingWhenTabGroupsEnabled() {
        assertTrue(mBehavior.canShowManualOverride(AdaptiveToolbarButtonVariant.TAB_GROUPING));
    }

    @Test
    public void canShowManualOverride_blocksTabGroupingWhenTabGroupsDisabled() {
        ChromeSharedPreferences.getInstance()
                .writeBoolean(BravePreferenceKeys.BRAVE_TAB_GROUPS_FEATURE_ENABLED, false);

        assertFalse(mBehavior.canShowManualOverride(AdaptiveToolbarButtonVariant.TAB_GROUPING));
        // Non-grouping buttons are unaffected.
        assertTrue(mBehavior.canShowManualOverride(AdaptiveToolbarButtonVariant.BOOKMARKS));
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void registerPerSurfaceButtons_registersNewTabWithBottomBar() {
        enableBottomBar();
        AdaptiveToolbarButtonController controller =
                Mockito.mock(AdaptiveToolbarButtonController.class);

        mBehavior.registerPerSurfaceButtons(controller, () -> null);

        verify(controller)
                .addButtonVariant(
                        eq(AdaptiveToolbarButtonVariant.NEW_TAB),
                        any(OptionalNewTabButtonController.class));
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void canShowManualOverride_allowsNewTabWithBottomBar() {
        enableBottomBar();

        assertTrue(mBehavior.canShowManualOverride(AdaptiveToolbarButtonVariant.NEW_TAB));
        assertFalse(mBehavior.canShowManualOverride(AdaptiveToolbarButtonVariant.GLIC));
    }

    @Test
    @EnableFeatures(ChromeFeatureList.ANDROID_BOTTOM_BAR)
    public void resultFilter_keepsNewTabWithBottomBar() {
        enableBottomBar();

        int result = mBehavior.resultFilter(Arrays.asList(AdaptiveToolbarButtonVariant.NEW_TAB));

        assertEquals(AdaptiveToolbarButtonVariant.NEW_TAB, result);
    }
}
