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
import org.chromium.chrome.browser.app_icon.BraveAppIconManager;
import org.chromium.chrome.browser.intents.BrowserIntentUtils;

import java.util.Set;

/** Tasks opened from Brave's launcher aliases must count as tabbed browser tasks. */
@RunWith(BaseRobolectricTestRunner.class)
public class BraveLauncherAliasTest {
    // Taken from BraveAppIconManager so that a new icon is covered, including by the name-shape
    // check the BrowserIntentUtils plaster relies on.
    private static final Set<String> LAUNCHER_ALIASES =
            BraveAppIconManager.setOfWithBraveLauncherAliases();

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
