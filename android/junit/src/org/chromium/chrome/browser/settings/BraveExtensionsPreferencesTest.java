/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.os.Bundle;

import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentFactory;
import androidx.fragment.app.testing.FragmentScenario;
import androidx.lifecycle.Lifecycle;
import androidx.preference.PreferenceCategory;

import org.jni_zero.JniUniquePtr;
import org.junit.After;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.Mock;
import org.mockito.junit.MockitoJUnit;
import org.mockito.junit.MockitoRule;
import org.robolectric.annotation.Config;

import org.chromium.base.Callback;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.brave.browser.extensions.BraveExtensionsSettingsBridge.ExtensionInfo;
import org.chromium.brave.browser.extensions.BraveExtensionsSettingsBridge.NativeBraveExtensionsSettingsBridge;
import org.chromium.brave.browser.extensions.BraveExtensionsSettingsBridge.Natives;
import org.chromium.brave.browser.extensions.BraveExtensionsSettingsBridgeJni;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.BraveRewardsNativeWorker;
import org.chromium.chrome.browser.BraveRewardsNativeWorkerJni;
import org.chromium.chrome.browser.profiles.Profile;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

/** Unit tests for {@link BraveExtensionsPreferences}. */
@RunWith(BaseRobolectricTestRunner.class)
@Config(manifest = Config.NONE)
public class BraveExtensionsPreferencesTest {
    private static final String SHAZAM_ID = "shazam";
    private static final String DARK_READER_ID = "dark_reader";
    private static final String MANAGED_ID = "managed";

    @Rule public final MockitoRule mMockitoRule = MockitoJUnit.rule();

    @Mock private Profile mProfile;
    @Mock private Natives mNatives;
    @Mock private BraveRewardsNativeWorker.Natives mRewardsNatives;
    @Mock private JniUniquePtr<NativeBraveExtensionsSettingsBridge> mNativePtr;

    private @Nullable FragmentScenario<BraveExtensionsPreferences> mScenario;

    @Before
    public void setUp() {
        BraveExtensionsSettingsBridgeJni.setInstanceForTesting(mNatives);
        // Keeps BravePreferenceFragment.onResume() off the Rewards natives.
        BraveRewardsNativeWorkerJni.setInstanceForTesting(mRewardsNatives);
        when(mNatives.init(any(), any())).thenReturn(mNativePtr);
        setExtensions(
                new ExtensionInfo(SHAZAM_ID, "Shazam", true, true, true),
                new ExtensionInfo(DARK_READER_ID, "Dark Reader", false, true, false),
                new ExtensionInfo(MANAGED_ID, "Managed", true, false, false));
    }

    @After
    public void tearDown() {
        // Destroys the fragment and with it the bridge.
        if (mScenario != null) mScenario.close();
    }

    @Test
    public void testListsExtensionsByName() {
        launch().onFragment(
                        fragment -> {
                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertEquals(3, rows.size());
                            assertEquals("Dark Reader", rows.get(0).getTitle().toString());
                            assertEquals("Managed", rows.get(1).getTitle().toString());
                            assertEquals("Shazam", rows.get(2).getTitle().toString());
                        });
    }

    @Test
    public void testSwitchesReflectState() {
        launch().onFragment(
                        fragment -> {
                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertFalse(rows.get(0).isChecked());
                            assertTrue(rows.get(0).isEnabled());
                            assertTrue(rows.get(1).isChecked());
                            assertFalse(rows.get(1).isEnabled());
                            assertTrue(rows.get(2).isChecked());
                        });
    }

    @Test
    public void testPinReflectsState() {
        launch().onFragment(
                        fragment -> {
                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertFalse(rows.get(0).isPinned());
                            assertFalse(rows.get(1).isPinned());
                            assertTrue(rows.get(2).isPinned());
                        });
    }

    @Test
    public void testToggleDisablesExtension() {
        when(mNatives.setEnabled(any(), eq(SHAZAM_ID), eq(false))).thenReturn(true);
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference shazam = getRows(fragment).get(2);

                            shazam.performClick();

                            verify(mNatives).setEnabled(mNativePtr, SHAZAM_ID, false);
                            assertFalse(shazam.isChecked());
                        });
    }

    @Test
    public void testRejectedToggleKeepsSwitch() {
        when(mNatives.setEnabled(any(), anyString(), anyBoolean())).thenReturn(false);
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference shazam = getRows(fragment).get(2);

                            shazam.performClick();

                            assertTrue(shazam.isChecked());
                        });
    }

    @Test
    public void testLockedRowIgnoresClick() {
        launch().onFragment(
                        fragment -> {
                            getRows(fragment).get(1).performClick();

                            verify(mNatives, never()).setEnabled(any(), anyString(), anyBoolean());
                        });
    }

    @Test
    public void testChangeUpdatesList() {
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference darkReader = getRows(fragment).get(0);
                            setExtensions(
                                    new ExtensionInfo(
                                            DARK_READER_ID, "Dark Reader", true, true, true));

                            fragment.onExtensionsChanged();

                            List<BraveExtensionPreference> rows = getRows(fragment);
                            assertEquals(1, rows.size());
                            // Reused, so its icon isn't loaded again.
                            assertSame(darkReader, rows.get(0));
                            assertTrue(darkReader.isChecked());
                            assertTrue(darkReader.isPinned());
                            verify(mNatives).loadIcon(any(), eq(DARK_READER_ID), anyInt(), any());
                        });
    }

    @Test
    public void testLoadedIconReplacesPlaceholder() {
        launch().onFragment(
                        fragment -> {
                            BraveExtensionPreference shazam = getRows(fragment).get(2);

                            captureIconCallback(SHAZAM_ID).onResult(createBitmap());

                            assertTrue(shazam.hasExtensionIcon());
                            assertTrue(shazam.getIcon() instanceof BitmapDrawable);
                        });
    }

    @Test
    public void testIconAfterDestroyIsDropped() {
        FragmentScenario<BraveExtensionsPreferences> scenario = launch();
        BraveExtensionPreference[] shazam = new BraveExtensionPreference[1];
        scenario.onFragment(fragment -> shazam[0] = getRows(fragment).get(2));
        Callback<@Nullable Bitmap> callback = captureIconCallback(SHAZAM_ID);

        scenario.moveToState(Lifecycle.State.DESTROYED);
        callback.onResult(createBitmap());

        assertFalse(shazam[0].hasExtensionIcon());
    }

    @Test
    public void testNoExtensionsHidesCategory() {
        setExtensions();
        launch().onFragment(fragment -> assertFalse(getCategory(fragment).isVisible()));
    }

    @Test
    public void testDestroyReleasesNative() {
        FragmentScenario<BraveExtensionsPreferences> scenario = launch();
        verify(mNativePtr, never()).destroy();

        scenario.moveToState(Lifecycle.State.DESTROYED);

        verify(mNativePtr).destroy();
    }

    @SuppressWarnings("unchecked")
    private Callback<@Nullable Bitmap> captureIconCallback(String extensionId) {
        ArgumentCaptor<Callback<@Nullable Bitmap>> callback =
                ArgumentCaptor.forClass(Callback.class);
        verify(mNatives).loadIcon(any(), eq(extensionId), anyInt(), callback.capture());
        return callback.getValue();
    }

    private static Bitmap createBitmap() {
        return Bitmap.createBitmap(24, 24, Bitmap.Config.ARGB_8888);
    }

    private void setExtensions(ExtensionInfo... extensions) {
        when(mNatives.getExtensions(any())).thenReturn(List.of(extensions));
    }

    private static PreferenceCategory getCategory(BraveExtensionsPreferences fragment) {
        return fragment.findPreference(BraveExtensionsPreferences.PREF_INSTALLED_EXTENSIONS);
    }

    // In display order, which comes from setOrder() rather than insertion.
    private static List<BraveExtensionPreference> getRows(BraveExtensionsPreferences fragment) {
        PreferenceCategory category = getCategory(fragment);
        List<BraveExtensionPreference> rows = new ArrayList<>();
        for (int i = 0; i < category.getPreferenceCount(); i++) {
            rows.add((BraveExtensionPreference) category.getPreference(i));
        }
        rows.sort(Comparator.comparingInt(BraveExtensionPreference::getOrder));
        return rows;
    }

    private FragmentScenario<BraveExtensionsPreferences> launch() {
        mScenario =
                FragmentScenario.launchInContainer(
                        BraveExtensionsPreferences.class,
                        Bundle.EMPTY,
                        R.style.Theme_Chromium_Settings,
                        new FragmentFactory() {
                            @Override
                            public Fragment instantiate(
                                    @NonNull ClassLoader classLoader, @NonNull String className) {
                                Fragment fragment = super.instantiate(classLoader, className);
                                if (fragment instanceof ProfileDependentSetting setting) {
                                    setting.setProfile(mProfile);
                                }
                                return fragment;
                            }
                        });
        return mScenario;
    }
}
