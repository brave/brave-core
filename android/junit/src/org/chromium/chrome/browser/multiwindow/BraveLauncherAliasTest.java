/* Copyright (c) 2026 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.multiwindow;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.app.ActivityManager.RecentTaskInfo;
import android.content.ComponentName;
import android.content.Intent;

import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseRobolectricTestRunner;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.intents.BrowserIntentUtils;

import java.util.List;

/** Tasks opened from Brave's launcher aliases must count as tabbed browser tasks. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveLauncherAliasTest {
    // The aliases declared in brave/android/java/AndroidManifest.xml.
    private static final List<String> LAUNCHER_ALIASES =
            List.of(
                    "org.chromium.chrome.browser.ThreeDLauncherAlias",
                    "org.chromium.chrome.browser.EightiesLauncherAlias",
                    "org.chromium.chrome.browser.AquaLauncherAlias",
                    "org.chromium.chrome.browser.BatLauncherAlias",
                    "org.chromium.chrome.browser.HoloLauncherAlias",
                    "org.chromium.chrome.browser.NeonLauncherAlias",
                    "org.chromium.chrome.browser.NetscapeLauncherAlias",
                    "org.chromium.chrome.browser.OriginLightLauncherAlias",
                    "org.chromium.chrome.browser.OriginDarkLauncherAlias",
                    "org.chromium.chrome.browser.SupernovaLauncherAlias",
                    "org.chromium.chrome.browser.TerminalLauncherAlias",
                    "org.chromium.chrome.browser.WindowsLauncherAlias");

    @Test
    public void aliasesAreTabbedModeComponents() {
        for (String alias : LAUNCHER_ALIASES) {
            assertTrue(alias, ChromeTabbedActivity.TABBED_MODE_COMPONENT_NAMES.contains(alias));
        }
    }

    @Test
    public void aliasTasksResolveToChromeTabbedActivity() {
        for (String alias : LAUNCHER_ALIASES) {
            RecentTaskInfo info = new RecentTaskInfo();
            info.baseActivity = new ComponentName(ContextUtils.getApplicationContext(), alias);

            assertEquals(
                    alias,
                    ChromeTabbedActivity.class.getName(),
                    MultiWindowUtils.getActivityNameFromTask(info));
        }
    }

    @Test
    public void aliasComponentsResolveToChromeTabbedActivity() {
        for (String alias : LAUNCHER_ALIASES) {
            Intent intent = new Intent();
            BrowserIntentUtils.setNonAliasedComponentForMainBrowsingActivity(
                    intent, new ComponentName(ContextUtils.getApplicationContext(), alias));

            assertEquals(
                    alias,
                    ChromeTabbedActivity.class.getName(),
                    intent.getComponent().getClassName());
        }
    }
}
