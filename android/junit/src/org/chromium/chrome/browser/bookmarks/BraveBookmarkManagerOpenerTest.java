/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.bookmarks;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.content.Intent;

import androidx.test.ext.junit.rules.ActivityScenarioRule;

import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.mockito.quality.Strictness;

import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.profiles.ProfileResolver;
import org.chromium.chrome.browser.profiles.ProfileResolverJni;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.url_constants.ExtensionsUrlOverrideRegistry;
import org.chromium.components.prefs.PrefService;
import org.chromium.components.user_prefs.UserPrefs;
import org.chromium.ui.base.TestActivity;

/** Tests that the bookmark manager opens Brave's bookmark activity. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveBookmarkManagerOpenerTest {
    @Rule
    public ActivityScenarioRule<TestActivity> mActivityScenarioRule =
            new ActivityScenarioRule<>(TestActivity.class);

    @Rule public MockitoRule mMockitoRule = MockitoJUnit.rule().strictness(Strictness.STRICT_STUBS);

    @Mock private Tab mCurrentTab;
    @Mock private Profile mProfile;
    @Mock private Profile mOriginalProfile;
    @Mock private ProfileResolver.Natives mProfileResolverNatives;

    private Activity mActivity;

    @Before
    public void setUp() {
        UserPrefs.setPrefServiceForTesting(mOriginalProfile, PrefService.createForTesting());
        ProfileResolverJni.setInstanceForTesting(mProfileResolverNatives);
        when(mProfileResolverNatives.tokenizeProfileToBytes(mProfile)).thenReturn(new byte[] {1});
        doReturn(mOriginalProfile).when(mProfile).getOriginalProfile();
        mActivityScenarioRule.getScenario().onActivity(activity -> mActivity = activity);
    }

    @After
    public void tearDown() {
        ExtensionsUrlOverrideRegistry.resetRegistry();
    }

    @Test
    public void testShowBookmarkManagerStartsBraveBookmarkActivity() {
        new BookmarkManagerOpenerImpl()
                .showBookmarkManager(mActivity, mCurrentTab, mProfile, /* folderId= */ null);

        Intent intent = shadowOf(mActivity).getNextStartedActivity();
        assertNotNull(intent);
        assertNotNull(intent.getComponent());
        assertEquals(
                "org.chromium.chrome.browser.app.bookmarks.BraveBookmarkActivity",
                intent.getComponent().getClassName());
    }
}
