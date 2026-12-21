// Copyright (c) 2026 The Brave Authors. All rights reserved.
// This Source Code Form is subject to the terms of the Mozilla Public
// License, v. 2.0. If a copy of the MPL was not distributed with this file,
// You can obtain one at https://mozilla.org/MPL/2.0/.

package org.chromium.chrome.browser.app_icon;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.content.ComponentName;
import android.content.Context;
import android.content.pm.ActivityInfo;
import android.content.pm.PackageManager;
import android.graphics.drawable.AdaptiveIconDrawable;
import android.graphics.drawable.Drawable;

import androidx.annotation.RequiresApi;
import androidx.test.filters.SmallTest;

import org.junit.Test;
import org.junit.runner.RunWith;

import org.chromium.base.ContextUtils;
import org.chromium.base.test.BaseJUnit4ClassRunner;
import org.chromium.base.test.util.Batch;
import org.chromium.base.test.util.MinAndroidSdkLevel;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.app_icon.BraveAppIconManager.AppIcon;

/**
 * Checks {@link AppIcon} against the installed manifest, which unit tests cannot read. An alias
 * missing from the manifest makes choosing its icon throw.
 */
@RunWith(BaseJUnit4ClassRunner.class)
@Batch(Batch.UNIT_TESTS)
public class BraveAppIconManagerManifestTest {
    @Test
    @SmallTest
    public void everyIconAliasIsDeclaredForChromeTabbedActivity()
            throws PackageManager.NameNotFoundException {
        Context context = ContextUtils.getApplicationContext();
        for (AppIcon icon : AppIcon.values()) {
            ActivityInfo info =
                    context.getPackageManager()
                            .getActivityInfo(
                                    new ComponentName(context, icon.getAlias()),
                                    PackageManager.MATCH_DISABLED_COMPONENTS);
            assertEquals(icon.name(), ChromeTabbedActivity.class.getName(), info.targetActivity);
        }
    }

    @Test
    @SmallTest
    @MinAndroidSdkLevel(33)
    @RequiresApi(33)
    public void everyIconHasAThemedIconLayer() {
        Context context = ContextUtils.getApplicationContext();
        for (AppIcon icon : AppIcon.values()) {
            Drawable drawable = context.getDrawable(icon.getIcon());
            assertTrue(icon.name(), drawable instanceof AdaptiveIconDrawable);
            assertNotNull(icon.name(), ((AdaptiveIconDrawable) drawable).getMonochrome());
        }
    }
}
