/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.app_icon;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.content.ComponentName;
import android.content.Context;
import android.content.pm.PackageManager;

import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.app_icon.BraveAppIconManager.AppIcon;

import java.util.Set;

/** Unit tests for {@link BraveAppIconManager}. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveAppIconManagerTest {
    private int stateOf(String className) {
        Context context = ContextUtils.getApplicationContext();
        return context.getPackageManager()
                .getComponentEnabledSetting(new ComponentName(context, className));
    }

    @Test
    public void defaultIconIsSelectedByDefault() {
        assertEquals(AppIcon.DEFAULT, BraveAppIconManager.getIcon());
    }

    @Test
    public void selectingAnIconEnablesOnlyItsAlias() {
        for (AppIcon icon : AppIcon.values()) {
            if (icon == AppIcon.DEFAULT) continue;
            BraveAppIconManager.setIcon(icon);

            assertEquals(icon, BraveAppIconManager.getIcon());
            assertEquals(
                    PackageManager.COMPONENT_ENABLED_STATE_DISABLED,
                    stateOf(ChromeTabbedActivity.MAIN_LAUNCHER_ACTIVITY_NAME));
            for (AppIcon other : AppIcon.values()) {
                if (other == AppIcon.DEFAULT) continue;
                assertEquals(
                        other.name(),
                        other == icon
                                ? PackageManager.COMPONENT_ENABLED_STATE_ENABLED
                                : PackageManager.COMPONENT_ENABLED_STATE_DEFAULT,
                        stateOf(other.getAlias()));
            }
        }
    }

    @Test
    public void selectingDefaultIconRestoresManifestDefaults() {
        BraveAppIconManager.setIcon(AppIcon.NEON);
        BraveAppIconManager.setIcon(AppIcon.DEFAULT);

        assertEquals(AppIcon.DEFAULT, BraveAppIconManager.getIcon());
        for (AppIcon icon : AppIcon.values()) {
            assertEquals(
                    icon.name(),
                    PackageManager.COMPONENT_ENABLED_STATE_DEFAULT,
                    stateOf(icon.getAlias()));
        }
    }

    @Test
    public void defaultIsNotAppliedWithoutALauncherEntry() {
        // No launcher entry: .Main is disabled but no Brave alias is enabled, as after the state
        // of a removed alias is lost.
        Context context = ContextUtils.getApplicationContext();
        context.getPackageManager()
                .setComponentEnabledSetting(
                        new ComponentName(
                                context, ChromeTabbedActivity.MAIN_LAUNCHER_ACTIVITY_NAME),
                        PackageManager.COMPONENT_ENABLED_STATE_DISABLED,
                        PackageManager.DONT_KILL_APP);

        assertFalse(BraveAppIconManager.isApplied(AppIcon.DEFAULT));

        BraveAppIconManager.setIcon(AppIcon.DEFAULT);

        assertTrue(BraveAppIconManager.isApplied(AppIcon.DEFAULT));
    }

    @Test
    public void onlyTheSelectedIconIsApplied() {
        BraveAppIconManager.setIcon(AppIcon.NEON);

        for (AppIcon icon : AppIcon.values()) {
            assertEquals(icon.name(), icon == AppIcon.NEON, BraveAppIconManager.isApplied(icon));
        }
    }

    @Test
    public void recognizesOnlyBraveLauncherAliases() {
        for (AppIcon icon : AppIcon.values()) {
            assertEquals(
                    icon.name(),
                    icon != AppIcon.DEFAULT,
                    BraveAppIconManager.isBraveLauncherAlias(icon.getAlias()));
        }
        assertFalse(BraveAppIconManager.isBraveLauncherAlias(null));
    }

    @Test
    public void recognizesEveryLauncherEntry() {
        // The upstream .Main alias and all of Brave's aliases.
        for (AppIcon icon : AppIcon.values()) {
            assertTrue(icon.name(), BraveAppIconManager.isLauncherEntry(icon.getAlias()));
        }
        assertFalse(BraveAppIconManager.isLauncherEntry(ChromeTabbedActivity.class.getName()));
        assertFalse(BraveAppIconManager.isLauncherEntry("com.example.Other"));
        assertFalse(BraveAppIconManager.isLauncherEntry(null));
    }

    @Test
    public void addsBraveLauncherAliasesToNames() {
        Set<String> names = BraveAppIconManager.withBraveLauncherAliases(Set.of("a"));

        assertTrue(names.contains("a"));
        for (AppIcon icon : AppIcon.values()) {
            if (icon == AppIcon.DEFAULT) continue;
            assertTrue(icon.name(), names.contains(icon.getAlias()));
        }
        assertEquals(AppIcon.values().length, names.size());
    }
}
