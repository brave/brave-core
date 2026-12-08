/**
 * Copyright (c) 2020 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

package org.chromium.chrome.browser.util;

import static androidx.browser.customtabs.CustomTabsIntent.COLOR_SCHEME_DARK;
import static androidx.browser.customtabs.CustomTabsIntent.COLOR_SCHEME_LIGHT;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.provider.Browser;
import android.view.ContextThemeWrapper;
import android.view.MenuItem;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.PopupMenu;

import androidx.annotation.VisibleForTesting;
import androidx.browser.customtabs.CustomTabsIntent;

import org.jni_zero.CalledByNative;

import org.chromium.base.IntentUtils;
import org.chromium.base.Log;
import org.chromium.base.supplier.MonotonicObservableSupplier;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.ChromeTabbedActivity;
import org.chromium.chrome.browser.LaunchIntentDispatcher;
import org.chromium.chrome.browser.app.BraveActivity;
import org.chromium.chrome.browser.night_mode.GlobalNightModeStateProviderHolder;
import org.chromium.chrome.browser.tab.Tab;
import org.chromium.chrome.browser.tab.TabLaunchType;
import org.chromium.chrome.browser.tabmodel.TabCreator;
import org.chromium.chrome.browser.tabmodel.TabModelSelector;
import org.chromium.chrome.browser.tasks.tab_management.BraveTabUiFeatureUtilities;
import org.chromium.components.embedder_support.util.UrlUtilities;
import org.chromium.content_public.browser.LoadUrlParams;
import org.chromium.ui.util.ColorUtils;
import org.chromium.url.Origin;

@NullMarked
public class TabUtils {
    private static final String TAG = "TabUtils";

    public static void showTabPopupMenu(Context context, View view) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            Context wrapper = new ContextThemeWrapper(context,
                    GlobalNightModeStateProviderHolder.getInstance().isInNightMode()
                            ? R.style.NewTabPopupMenuDark
                            : R.style.NewTabPopupMenuLight);
            // Creating the instance of PopupMenu
            PopupMenu popup = new PopupMenu(wrapper, view);
            // Inflating the Popup using xml file
            popup.getMenuInflater().inflate(R.menu.new_tab_menu, popup.getMenu());

            if (braveActivity != null && braveActivity.getCurrentTabModel().isIncognito()) {
                popup.getMenu().findItem(R.id.new_tab_menu_id).setVisible(false);
            }
            // registering popup with OnMenuItemClickListener
            popup.setOnMenuItemClickListener(new PopupMenu.OnMenuItemClickListener() {
                @Override
                public boolean onMenuItemClick(MenuItem item) {
                    int id = item.getItemId();
                    if (id == R.id.new_tab_menu_id) {
                        openNewTab(braveActivity, false);
                    } else if (id == R.id.new_incognito_tab_menu_id) {
                        openNewTab(braveActivity, true);
                    }
                    return true;
                }
            });
            popup.show(); // showing popup menu
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "showTabPopupMenu", e);
        }
    }

    public static void openNewTab() {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            boolean isIncognito =
                    braveActivity != null && braveActivity.getCurrentTabModel().isIncognito();
            openNewTab(braveActivity, isIncognito);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openNewTab", e);
        }
    }

    private static void openNewTab(BraveActivity braveActivity, boolean isIncognito) {
        if (braveActivity == null) return;

        MonotonicObservableSupplier<TabModelSelector> supplier =
                braveActivity.getTabModelSelectorSupplier();
        TabModelSelector selector = supplier.get();
        if (selector == null) {
            return;
        }
        selector.getModel(isIncognito).commitAllTabClosures();
        braveActivity.getTabCreator(isIncognito).launchNtp(TabLaunchType.FROM_CHROME_UI);
    }

    public static void openUrlInNewTab(boolean isIncognito, String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            braveActivity.getTabCreator(isIncognito).launchUrl(url, TabLaunchType.FROM_CHROME_UI);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUrlInNewTab", e);
        }
    }

    /**
     * Like {@link #openUrlInNewTab}, but for a URL that comes from web content. See {@link
     * #createUntrustedLinkParams}.
     */
    public static void openUntrustedUrlInNewTab(boolean isIncognito, String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            openUntrustedUrlInNewTab(braveActivity.getTabCreator(isIncognito), url);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUntrustedUrlInNewTab", e);
        }
    }

    @VisibleForTesting
    static void openUntrustedUrlInNewTab(TabCreator tabCreator, String url) {
        LoadUrlParams params = createUntrustedLinkParams(url);
        if (params == null) return;
        tabCreator.createNewTab(params, TabLaunchType.FROM_CHROME_UI, /* parent= */ null);
    }

    public static void openUrlInNewTabInBackground(boolean isIncognito, String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            openInNewTabInBackground(
                    braveActivity.getTabModelSelectorSupplier().get(),
                    braveActivity.getActivityTab(),
                    isIncognito,
                    new LoadUrlParams(url));
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUrlInNewTabInBackground", e);
        }
    }

    /**
     * Like {@link #openUrlInNewTabInBackground}, but for a URL that comes from web content. See
     * {@link #createUntrustedLinkParams}.
     */
    public static void openUntrustedUrlInNewTabInBackground(boolean isIncognito, String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            openUntrustedUrlInNewTabInBackground(
                    braveActivity.getTabModelSelectorSupplier().get(),
                    braveActivity.getActivityTab(),
                    isIncognito,
                    url);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUntrustedUrlInNewTabInBackground", e);
        }
    }

    @VisibleForTesting
    static void openUntrustedUrlInNewTabInBackground(
            @Nullable TabModelSelector selector,
            @Nullable Tab parent,
            boolean isIncognito,
            String url) {
        LoadUrlParams params = createUntrustedLinkParams(url);
        if (params == null) return;
        openInNewTabInBackground(selector, parent, isIncognito, params);
    }

    private static void openInNewTabInBackground(
            @Nullable TabModelSelector selector,
            @Nullable Tab parent,
            boolean isIncognito,
            LoadUrlParams params) {
        if (selector == null || parent == null) return;
        selector.openNewTab(
                params,
                BraveTabUiFeatureUtilities.isBraveTabGroupsEnabled()
                        ? TabLaunchType.FROM_LONGPRESS_BACKGROUND_IN_GROUP
                        : TabLaunchType.FROM_LONGPRESS_BACKGROUND,
                parent,
                isIncognito);
    }

    public static void openUrlInSameTab(String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            if (braveActivity.getActivityTab() != null) {
                LoadUrlParams loadUrlParams = new LoadUrlParams(url);
                braveActivity.getActivityTab().loadUrl(loadUrlParams);
            }
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUrlInSameTab", e);
        }
    }

    /**
     * Like {@link #openUrlInSameTab}, but for a URL that comes from web content. See {@link
     * #createUntrustedLinkParams}.
     */
    public static void openUntrustedUrlInSameTab(String url) {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            openUntrustedUrlInSameTab(braveActivity.getActivityTab(), url);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openUntrustedUrlInSameTab", e);
        }
    }

    @VisibleForTesting
    static void openUntrustedUrlInSameTab(@Nullable Tab tab, String url) {
        if (tab == null) return;
        LoadUrlParams params = createUntrustedLinkParams(url);
        if (params == null) return;
        tab.loadUrl(params);
    }

    /**
     * Returns params that open {@code url}, which comes from web content (e.g. a Brave News feed
     * item), as a cross-site link rather than as if it was typed into the omnibox. Without an
     * initiator the navigation would send SameSite=Strict cookies and {@code Sec-Fetch-Site: none},
     * letting the content bypass the destination's CSRF protections. The navigation stays
     * browser-initiated, so it keeps showing in the omnibox and doesn't launch apps.
     *
     * <p>Returns null, so nothing is opened, unless {@code url} is HTTP(S). The content must not be
     * able to run script in the current page ({@code javascript:}) or open internal ({@code
     * chrome:}, {@code file:}) or app ({@code intent:}) URLs.
     */
    private static @Nullable LoadUrlParams createUntrustedLinkParams(String url) {
        if (!UrlUtilities.isHttpOrHttps(url)) {
            Log.w(TAG, "Not opening untrusted non-HTTP(S) URL");
            return null;
        }
        LoadUrlParams params = new LoadUrlParams(url);
        params.setInitiatorOrigin(Origin.createOpaqueOrigin());
        return params;
    }

    public static void reloadIgnoringCache() {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            if (braveActivity.getActivityTab() != null) {
                braveActivity.getActivityTab().reloadIgnoringCache();
            }
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "reloadIgnoringCache", e);
        }
    }

    public static void enableRewardsButton() {
        try {
            BraveActivity braveActivity = BraveActivity.getBraveActivity();
            if (braveActivity.getToolbarManager() == null) {
                return;
            }
            View toolbarView = braveActivity.findViewById(R.id.toolbar);
            if (toolbarView == null) {
                return;
            }
            FrameLayout rewardsLayout = toolbarView.findViewById(R.id.brave_rewards_button_layout);
            if (rewardsLayout == null) {
                return;
            }
            rewardsLayout.setVisibility(View.VISIBLE);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "enableRewardsButton", e);
        }
    }

    /**
     * Brings the ChromeTabbedActivity to the foreground of the screen. Creates an intent that
     * clears the activity stack and brings ChromeTabbedActivity to the top with ACTION_VIEW.
     *
     * @param activity The activity context used to create and start the intent
     */
    public static void bringChromeTabbedActivityToTheTop(Activity activity) {
        Intent braveActivityIntent = new Intent(activity, ChromeTabbedActivity.class);
        braveActivityIntent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP);
        braveActivityIntent.setAction(Intent.ACTION_VIEW);
        activity.startActivity(braveActivityIntent);
    }

    /**
     * Open link in a (normal/non-incognito) tab
     * @param activity packageContext/source of the intent
     * @param link to be opened
     */
    public static void openLinkWithFocus(Activity activity, String link) {
        TabUtils.openUrlInNewTab(false, link);
        TabUtils.bringChromeTabbedActivityToTheTop(activity);
    }

    /**
     * Opens a URL in a new or existing tab using BraveActivity. This method attempts to open the
     * URL in BraveActivity and bring it to the foreground. If BraveActivity cannot be found, logs
     * an error.
     *
     * @param url The URL to open in BraveActivity
     */
    @CalledByNative
    public static void openURLWithBraveActivity(String url) {
        try {
            BraveActivity activity = BraveActivity.getBraveActivity();
            activity.openNewOrSelectExistingTab(url, true);
            TabUtils.bringChromeTabbedActivityToTheTop(activity);
        } catch (BraveActivity.BraveActivityNotFoundException e) {
            Log.e(TAG, "openURLWithBraveActivity error", e);
        }
    }

    /**
     * Open link in a custom tab
     *
     * @param context packageContext/source of the intent
     * @param url to be opened
     */
    public static void openUrlInCustomTab(Context context, String url) {
        CustomTabsIntent customTabIntent =
                new CustomTabsIntent.Builder()
                        .setShowTitle(true)
                        .setColorScheme(ColorUtils.inNightMode(context) ? COLOR_SCHEME_DARK
                                                                        : COLOR_SCHEME_LIGHT)
                        .build();
        customTabIntent.intent.setData(Uri.parse(url));

        Intent intent = LaunchIntentDispatcher.createCustomTabActivityIntent(
                context, customTabIntent.intent);
        intent.setPackage(context.getPackageName());
        intent.putExtra(Browser.EXTRA_APPLICATION_ID, context.getPackageName());
        if (!(context instanceof Activity)) intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        IntentUtils.addTrustedIntentExtras(intent);

        context.startActivity(intent);
    }

    /** Returns transition for the given tab */
    public static int getTransition(Tab tab) {
        if (tab != null
                && tab.getWebContents() != null
                && tab.getWebContents().getNavigationController() != null
                && tab.getWebContents().getNavigationController().getVisibleEntry() != null) {
            int transition =
                    tab.getWebContents()
                            .getNavigationController()
                            .getVisibleEntry()
                            .getTransition();
            return transition;
        }
        return 0;
    }
}
