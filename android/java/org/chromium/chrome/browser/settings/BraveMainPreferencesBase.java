/* Copyright (c) 2019 The Brave Authors. All rights reserved.
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this file,
 * You can obtain one at https://mozilla.org/MPL/2.0/. */

package org.chromium.chrome.browser.settings;

import static org.chromium.build.NullUtil.assumeNonNull;

import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.Build;
import android.os.Bundle;
import android.provider.Settings;

import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;
import androidx.fragment.app.FragmentActivity;
import androidx.preference.Preference;
import androidx.preference.PreferenceGroupAdapter;
import androidx.preference.PreferenceScreen;

import org.chromium.base.BraveFeatureList;
import org.chromium.base.Callback;
import org.chromium.base.ContextUtils;
import org.chromium.base.task.PostTask;
import org.chromium.base.task.TaskTraits;
import org.chromium.brave.browser.customize_menu.CustomizeBraveMenu;
import org.chromium.build.annotations.NullMarked;
import org.chromium.build.annotations.Nullable;
import org.chromium.chrome.R;
import org.chromium.chrome.browser.accessibility.BraveAccessibilitySettings;
import org.chromium.chrome.browser.app_icon.BraveAppIconManager;
import org.chromium.chrome.browser.autofill.settings.AutofillAndPasswordsFragment;
import org.chromium.chrome.browser.autofill.settings.options.BraveAutofillOptionsSearchIndex;
import org.chromium.chrome.browser.autofill.settings.options.BraveAutofillOptionsSearchIndex.SettingsRoutes;
import org.chromium.chrome.browser.brave_leo.BraveLeoPrefUtils;
import org.chromium.chrome.browser.brave_news.BraveNewsPolicy;
import org.chromium.chrome.browser.brave_origin.BraveOriginPlansActivity;
import org.chromium.chrome.browser.brave_origin.BraveOriginSubscriptionPrefs;
import org.chromium.chrome.browser.crypto_wallet.BraveWalletPolicy;
import org.chromium.chrome.browser.flags.ChromeFeatureList;
import org.chromium.chrome.browser.homepage.settings.BraveHomepageSettings;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthManager;
import org.chromium.chrome.browser.incognito.reauth.IncognitoReauthSettingUtils;
import org.chromium.chrome.browser.notifications.BraveNotificationWarningDialog;
import org.chromium.chrome.browser.notifications.BravePermissionUtils;
import org.chromium.chrome.browser.notifications.permissions.BraveNotificationPermissionRationaleDialog;
import org.chromium.chrome.browser.onboarding.OnboardingPrefManager;
import org.chromium.chrome.browser.partnercustomizations.CloseBraveManager;
import org.chromium.chrome.browser.policy.PolicyServiceFactory;
import org.chromium.chrome.browser.privacy.BraveBrowserLockManager;
import org.chromium.chrome.browser.privacy.settings.BravePrivacySettings;
import org.chromium.chrome.browser.profiles.Profile;
import org.chromium.chrome.browser.rate.BraveRateDialogFragment;
import org.chromium.chrome.browser.search_engines.TemplateUrlServiceFactory;
import org.chromium.chrome.browser.settings.search.ChromeBaseSearchIndexProvider;
import org.chromium.chrome.browser.settings.search.SettingsIndexDataHolder;
import org.chromium.chrome.browser.tasks.tab_management.BraveTabUiFeatureUtilities;
import org.chromium.chrome.browser.toolbar.bottom.BottomToolbarConfiguration;
import org.chromium.chrome.browser.ui.bottombar.BottomBarConfigUtils;
import org.chromium.chrome.browser.vpn.BraveVpnPolicy;
import org.chromium.chrome.browser.vpn.settings.VpnCalloutPreference;
import org.chromium.chrome.browser.vpn.utils.BraveVpnPrefUtils;
import org.chromium.chrome.browser.vpn.utils.BraveVpnUtils;
import org.chromium.chrome.browser.widget.quickactionsearchandbookmark.utils.BraveSearchWidgetUtils;
import org.chromium.components.brave_account.BraveAccountFeatures;
import org.chromium.components.browser_ui.settings.ChromeBasePreference;
import org.chromium.components.browser_ui.settings.SettingsUtils;
import org.chromium.components.browser_ui.settings.search.PreferenceParser;
import org.chromium.components.browser_ui.settings.search.SearchIndexProvider;
import org.chromium.components.browser_ui.settings.search.SettingsIndexData;
import org.chromium.components.browser_ui.site_settings.BraveSiteSettingsPreferencesBase;
import org.chromium.components.browser_ui.site_settings.SiteSettings;
import org.chromium.components.policy.PolicyService;
import org.chromium.ui.base.DeviceFormFactor;
import org.chromium.ui.modaldialog.ModalDialogManager;

import java.util.HashMap;
import java.util.Map;

// This excludes some settings in main settings screen.
@NullMarked
public abstract class BraveMainPreferencesBase extends BravePreferenceFragment
        implements Preference.OnPreferenceChangeListener {
    // sections
    private static final String PREF_FEATURES_SECTION = "features_section";
    private static final String PREF_DISPLAY_SECTION = "display_section";
    private static final String PREF_GENERAL_SECTION = "general_section";
    private static final String PREF_BASICS_SECTION = "basics_section";
    private static final String PREF_ADVANCED_SECTION = "advanced_section";
    private static final String PREF_SUPPORT_SECTION = "support_section";
    private static final String PREF_ABOUT_SECTION = "about_section";

    // prefs
    @VisibleForTesting static final String PREF_BRAVE_VPN_CALLOUT = "pref_vpn_callout";

    @VisibleForTesting
    static final String PREF_CLOSING_ALL_TABS_CLOSES_BRAVE = "closing_all_tabs_closes_brave";

    private static final String PREF_PRIVACY = "privacy";
    private static final String PREF_SHIELDS_AND_PRIVACY = "brave_shields_and_privacy";
    private static final String PREF_BRAVE_SEARCH_ENGINES = "brave_search_engines";
    @VisibleForTesting static final String PREF_BRAVE_NEWS_V2 = "brave_news_v2";
    private static final String PREF_BRAVE_PLAYLIST = "brave_playlist";
    private static final String PREF_SYNC = "brave_sync_layout";
    private static final String PREF_NOTIFICATIONS = "notifications";
    private static final String PREF_TABS = "tabs";
    private static final String PREF_MEDIA = "media";
    private static final String PREF_APPEARANCE = "brave_appearance";
    private static final String PREF_APP_ICON = "app_icon";
    private static final String PREF_NEW_TAB_PAGE = "background_images";
    private static final String PREF_ACCESSIBILITY = "accessibility";
    private static final String PREF_CONTENT_SETTINGS = "content_settings";
    private static final String PREF_ABOUT_CHROME = "about_chrome";
    private static final String PREF_BACKGROUND_IMAGES = "backgroud_images";
    @VisibleForTesting static final String PREF_BRAVE_WALLET = "brave_wallet";
    @VisibleForTesting static final String PREF_BRAVE_VPN = "brave_vpn";
    @VisibleForTesting static final String PREF_BRAVE_LEO = "brave_leo";
    private static final String PREF_BRAVE_ORIGIN = "brave_origin";
    private static final String PREF_BRAVE_EXTENSIONS = "brave_extensions";
    private static final String PREF_LANGUAGES = "languages";
    private static final String PREF_BRAVE_LANGUAGES = "brave_languages";
    private static final String PREF_RATE_BRAVE = "rate_brave";
    private static final String PREF_BRAVE_STATS = "brave_stats";
    private static final String PREF_DOWNLOADS = "brave_downloads";
    private static final String PREF_BROWSER_LOCK = "brave_browser_lock";
    private static final String PREF_HOME_SCREEN_WIDGET = "home_screen_widget";
    private static final String PREF_SAFETY_CHECK = "safety_check";
    private static final String PREF_TOOLBAR_SHORTCUT = "toolbar_shortcut";

    // Delay before opening OS security settings from Browser lock, so the toast shown just before
    // it isn't dropped by the foreground app switching.
    private static final long SECURITY_SETTINGS_REDIRECT_DELAY_MS = 50;

    private final HashMap<String, Preference> mRemovedPreferences = new HashMap<>();
    private @Nullable BraveAccountSectionController mAccountController;
    private @Nullable BraveEmailAliasesSectionController mEmailAliasesController;
    private @Nullable VpnCalloutPreference mVpnCalloutPreference;
    private boolean mNotificationClicked;

    // Whether Browser Lock was reachable (reauth feature available + device screen lock
    // configured) as of the last time this fragment resumed. The settings search index is a
    // session-long per-profile cache that isn't rebuilt just because this fragment resumed — see
    // invalidateSearchIndexIfBrowserLockGatingChanged().
    private @Nullable Boolean mLastKnownBrowserLockIndexable;

    // Observes the profile policy service so we can defer the policy-controlled feature rows
    // until Brave Origin policies are merged into the managed pref store. See
    // updateFeaturePolicyPreferences().
    private @Nullable PolicyService mFeaturePolicyService;
    private PolicyService.@Nullable Observer mFeaturePolicyServiceObserver;

    @Override
    public void onCreate(@Nullable Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        // Add brave's additional preferences here because |onCreatePreference| is not called
        // by subclass (MainPreference::onCreatePreferences()).
        // But, calling here has same effect because |onCreatePreferences()| is called by
        // onCreate().
        SettingsUtils.addPreferencesFromResource(this, R.xml.brave_main_preferences);

        // Forward the custom menu item keys from main settings to appearance preference screen.
        CustomizeBraveMenu.propagateMenuItemExtras(findPreference(PREF_APPEARANCE), getArguments());

        mAccountController = BraveAccountSectionController.maybeCreate(this);
        mEmailAliasesController = BraveEmailAliasesSectionController.maybeCreate(this);

        overrideChromiumPreferences();
        initRateBrave();
        setPreferenceListeners();
        notificationClick();
    }

    @Override
    public void onCreatePreferences(Bundle savedInstanceState, String rootKey) {}

    @Override
    protected PreferenceGroupAdapter onCreateAdapter(PreferenceScreen preferenceScreen) {
        return new BraveSettingsPreferenceGroupAdapter(preferenceScreen) {
            @Override
            protected boolean shouldClearIconTint(Preference preference) {
                String key = preference.getKey();
                return BraveAccountSectionController.PREF_BRAVE_ACCOUNT.equals(key)
                        || PREF_APP_ICON.equals(key);
            }
        };
    }

    @Override
    public void onResume() {
        super.onResume();

        // We need to organise the Brave preferences right away so all the theming is applied
        // correctly.
        organiseBravePreferences();
        // Run prepareBravePreferences() after finishing MainPreferences::updatePreferences().
        // Otherwise, some prefs could be added after finishing prepareBravePreferences().
        // Defers execution until after the current call stack completes.
        // Allows the fragment lifecycle to fully complete before updating preferences.
        // Prevents timing issues where preferences might not be fully initialized yet.
        PostTask.postTask(TaskTraits.UI_DEFAULT, this::prepareBravePreferences);

        // Hide the policy-controlled features until Brave Origin policies have been applied,
        // then evaluate their real policy state.
        updateFeaturePolicyPreferences();

        if (mNotificationClicked
                && BraveNotificationWarningDialog.shouldShowNotificationWarningDialog(getActivity())
                && !OnboardingPrefManager.getInstance()
                        .isNotificationPermissionEnablingDialogShownFromSetting()) {
            mNotificationClicked = false;
            if (BravePermissionUtils.hasNotificationPermission(getActivity())) {
                showNotificationWarningDialog();
            } else {
                showNotificationRationale();
            }
            OnboardingPrefManager.getInstance()
                    .setNotificationPermissionEnablingDialogShownFromSetting(true);
        }
    }

    @Override
    public void onConfigurationChanged(Configuration newConfig) {
        super.onConfigurationChanged(newConfig);
        // Fold/unfold triggers a configuration change without activity recreation.
        // Refresh containment styling after the layout pass completes.
        PostTask.postTask(TaskTraits.UI_DEFAULT, this::notifyPreferencesUpdated);
    }

    @Override
    public void onDestroy() {
        super.onDestroy();

        removeFeaturePolicyServiceObserver();
    }

    private void showNotificationRationale() {
        BraveNotificationPermissionRationaleDialog notificationWarningDialog =
                BraveNotificationPermissionRationaleDialog.newInstance();
        notificationWarningDialog.setCancelable(false);
        notificationWarningDialog.show(getChildFragmentManager(),
                BraveNotificationWarningDialog.NOTIFICATION_WARNING_DIALOG_TAG);
    }

    private void showNotificationWarningDialog() {
        BraveNotificationWarningDialog notificationWarningDialog =
                BraveNotificationWarningDialog.newInstance(
                        BraveNotificationWarningDialog.FROM_LAUNCHED_BRAVE_SETTINGS);
        notificationWarningDialog.setCancelable(false);
        notificationWarningDialog.show(getChildFragmentManager(),
                BraveNotificationWarningDialog.NOTIFICATION_WARNING_DIALOG_TAG);
    }

    private void notificationClick() {
        Preference notifications = findPreference(PREF_NOTIFICATIONS);
        if (notifications != null) {
            notifications.setOnPreferenceClickListener(preference -> {
                mNotificationClicked = true;

                Intent intent = new Intent();
                intent.setAction(Settings.ACTION_APP_NOTIFICATION_SETTINGS);
                intent.putExtra(Settings.EXTRA_APP_PACKAGE,
                        ContextUtils.getApplicationContext().getPackageName());
                startActivity(intent);
                // We handle the click so the default action isn't triggered.
                return true;
            });
        }
    }

    private void organiseBravePreferences() {
        // Below prefs are removed from main settings.
        removePreferenceIfPresent(MainSettings.PREF_SIGN_IN);
        removePreferenceIfPresent(MainSettings.PREF_SEARCH_ENGINE);
        removePreferenceIfPresent(MainSettings.PREF_DOWNLOADS);
        removePreferenceIfPresent(PREF_SAFETY_CHECK);
        removePreferenceIfPresent(MainSettings.PREF_SAFETY_HUB);
        removePreferenceIfPresent(MainSettings.PREF_ACCOUNT_AND_GOOGLE_SERVICES_SECTION);
        removePreferenceIfPresent(MainSettings.PREF_GOOGLE_SERVICES);
        removePreferenceIfPresent(PREF_LANGUAGES);
        removePreferenceIfPresent(PREF_BASICS_SECTION);
        // removePreferenceIfPresent(MainSettings.PREF_HOMEPAGE);

        removePreferenceIfPresent(PREF_ADVANCED_SECTION);
        removePreferenceIfPresent(PREF_PRIVACY);
        removePreferenceIfPresent(PREF_BRAVE_VPN_CALLOUT);
        removePreferenceIfPresent(MainSettings.PREF_SETTINGS_PROMO_CARD);

        if (!ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_PLAYLIST)) {
            removePreferenceIfPresent(PREF_BRAVE_PLAYLIST);
        }
        updateSearchEnginePreference();

        updateSummaries();

        // updates the icons - normally the ones from Chromium
        updatePreferenceIcons();
        // rearanges programmatically the order for the prefs from Brave and Chromium
        rearrangePreferenceOrders();

        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
            removePreferenceIfPresent(PREF_BACKGROUND_IMAGES);
        }
    }

    private void prepareBravePreferences() {
        // Register the final containment update listener. This runs after the current call stack
        // completes (posted via PostTask), so it fires after any synchronous observer callbacks
        // from MainSettings (e.g. onSignInAllowedChanged → updatePreferences →
        // notifyPreferencesUpdated) that would otherwise replace our listener with one that sees
        // preferences before Brave's rearrangement. Also handles the back-navigation timing race
        // where GlobalLayout fires before onResume's organiseBravePreferences completes.
        notifyPreferencesUpdated();
    }

    /** We need to override it to avoid NullPointerException in Chromium's child classes */
    // mRemovedPreferences stores the erased Preference type, but callers request a typed
    // subtype via T, so the (T) cast is unverifiable at compile time.
    @SuppressWarnings("unchecked")
    @Nullable
    @Override
    public <T extends Preference> T findPreference(CharSequence key) {
        T result = super.findPreference(key);
        if (result == null) {
            result = (T) mRemovedPreferences.get((String) key);
        }
        return result;
    }

    /**
     * Re-arrange by resetting each preference's order.
     * With this, we can insert our own preferences at any position.
     */
    private void rearrangePreferenceOrders() {
        int firstSectionOrder = 0;

        if (getActivity() != null
                && !getActivity().isFinishing()
                && BraveVpnPrefUtils.shouldShowCallout()
                && !BraveVpnPrefUtils.isSubscriptionPurchase()
                && BraveVpnUtils.isVpnFeatureSupported(getActivity())
                && !BraveVpnPolicy.isDisabledByPolicy(getProfile())) {
            if (mVpnCalloutPreference == null) {
                mVpnCalloutPreference = new VpnCalloutPreference(getActivity());
                // Dismissing the callout removes it from the screen, which changes the position of
                // the remaining preferences within their containment groups. Notify so the rounded
                // card styling gets recomputed; otherwise neighbors keep stale corner/margin
                // styling computed for their old positions.
                mVpnCalloutPreference.setOnDismissedCallback(this::notifyPreferencesUpdated);
            }
            if (mVpnCalloutPreference != null) {
                mVpnCalloutPreference.setKey(PREF_BRAVE_VPN_CALLOUT);
                mVpnCalloutPreference.setOrder(firstSectionOrder);
                getPreferenceScreen().addPreference(mVpnCalloutPreference);
            }
        }

        int braveAccountSectionOrder = firstSectionOrder;
        if (mAccountController != null) {
            setPreferenceOrder(
                    BraveAccountSectionController.PREF_BRAVE_ACCOUNT, ++braveAccountSectionOrder);
        } else {
            removePreferenceIfPresent(BraveAccountSectionController.PREF_BRAVE_ACCOUNT);
        }

        int featuresSectionOrder = braveAccountSectionOrder;
        setPreferenceOrder(PREF_FEATURES_SECTION, ++featuresSectionOrder);

        setPreferenceOrder(PREF_SHIELDS_AND_PRIVACY, ++featuresSectionOrder);
        setPreferenceOrder(PREF_BRAVE_NEWS_V2, ++featuresSectionOrder);

        setPreferenceOrder(PREF_BRAVE_WALLET, ++featuresSectionOrder);

        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_PLAYLIST)) {
            setPreferenceOrder(PREF_BRAVE_PLAYLIST, ++featuresSectionOrder);
        } else {
            removePreferenceIfPresent(PREF_BRAVE_PLAYLIST);
        }

        if (getActivity() != null
                && !getActivity().isFinishing()
                && BraveVpnUtils.isVpnFeatureSupported(getActivity())) {
            setPreferenceOrder(PREF_BRAVE_VPN, ++featuresSectionOrder);
        } else {
            removePreferenceIfPresent(PREF_BRAVE_VPN);
        }

        if (BraveLeoPrefUtils.isLeoEnabled()) {
            setPreferenceOrder(PREF_BRAVE_LEO, ++featuresSectionOrder);
        } else {
            removePreferenceIfPresent(PREF_BRAVE_LEO);
        }

        int generalOrder = featuresSectionOrder;
        setPreferenceOrder(PREF_GENERAL_SECTION, ++generalOrder);

        setPreferenceOrder(PREF_BRAVE_SEARCH_ENGINES, ++generalOrder);
        Preference preference = findPreference(MainSettings.PREF_HOMEPAGE);
        if (preference != null) {
            preference.setOrder(++generalOrder);
        }

        if (BraveSearchWidgetUtils.isRequestPinAppWidgetSupported()) {
            setPreferenceOrder(PREF_HOME_SCREEN_WIDGET, ++generalOrder);
        } else {
            removePreferenceIfPresent(PREF_HOME_SCREEN_WIDGET);
        }

        setPreferenceOrder(PREF_SYNC, ++generalOrder);
        setPreferenceOrder(PREF_BRAVE_STATS, ++generalOrder);
        // if notification is not available (eg. for emulators)
        if (findPreference(PREF_NOTIFICATIONS) != null) {
            findPreference(PREF_NOTIFICATIONS).setOrder(++generalOrder);
        }
        setPreferenceOrder(PREF_CONTENT_SETTINGS, ++generalOrder);
        if (shouldShowExtensionsPreference()) {
            setPreferenceOrder(PREF_BRAVE_EXTENSIONS, ++generalOrder);
        } else {
            removePreferenceIfPresent(PREF_BRAVE_EXTENSIONS);
        }
        setPreferenceOrder(PREF_DOWNLOADS, ++generalOrder);
        boolean tabGroupsSettingsEnabled =
                BraveTabUiFeatureUtilities.isBraveAndroidTabGroupsSettingsFeatureEnabled();
        if (tabGroupsSettingsEnabled) {
            removePreferenceIfPresent(PREF_CLOSING_ALL_TABS_CLOSES_BRAVE);
        } else {
            setPreferenceVisibleIfPresent(PREF_CLOSING_ALL_TABS_CLOSES_BRAVE, true);
        }

        if (IncognitoReauthManager.isIncognitoReauthFeatureAvailable()) {
            setPreferenceVisibleIfPresent(PREF_BROWSER_LOCK, true);
            setPreferenceOrder(PREF_BROWSER_LOCK, ++generalOrder);
        } else {
            removePreferenceIfPresent(PREF_BROWSER_LOCK);
        }

        if (!tabGroupsSettingsEnabled) {
            setPreferenceOrder(PREF_CLOSING_ALL_TABS_CLOSES_BRAVE, ++generalOrder);
        }

        if (ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_ORIGIN)) {
            setPreferenceOrder(PREF_BRAVE_ORIGIN, ++generalOrder);
        } else {
            removePreferenceIfPresent(PREF_BRAVE_ORIGIN);
        }

        // Only present when the upstream default browser entry point is enabled.
        Preference defaultBrowser = findPreference(MainSettings.PREF_DEFAULT_BROWSER);
        if (defaultBrowser != null) {
            defaultBrowser.setOrder(++generalOrder);
        }

        int displaySectionOrder = generalOrder;
        setPreferenceOrder(PREF_DISPLAY_SECTION, ++displaySectionOrder);

        setPreferenceOrder(PREF_TABS, ++displaySectionOrder);
        setPreferenceOrder(PREF_MEDIA, ++displaySectionOrder);
        setPreferenceOrder(PREF_APPEARANCE, ++displaySectionOrder);
        setPreferenceOrder(PREF_APP_ICON, ++displaySectionOrder);
        Preference appIcon = findPreference(PREF_APP_ICON);
        if (appIcon != null) {
            appIcon.setIcon(
                    BraveAppIconPreferences.getIconDrawable(
                            requireContext(),
                            BraveAppIconManager.getIcon(),
                            getResources()
                                    .getDimensionPixelSize(R.dimen.app_icon_main_settings_size)));
        }
        setPreferenceOrder(PREF_NEW_TAB_PAGE, ++displaySectionOrder);
        setPreferenceOrder(PREF_ACCESSIBILITY, ++displaySectionOrder);
        setPreferenceOrder(PREF_BRAVE_LANGUAGES, ++displaySectionOrder);

        int passwordsAndAutofillSectionOrder = displaySectionOrder;
        setPreferenceOrder(
                MainSettings.PREF_AUTOFILL_AND_PASSWORDS, ++passwordsAndAutofillSectionOrder);
        if (mEmailAliasesController != null) {
            setPreferenceOrder(
                    BraveEmailAliasesSectionController.PREF_EMAIL_ALIASES,
                    ++passwordsAndAutofillSectionOrder);
        } else {
            removePreferenceIfPresent(BraveEmailAliasesSectionController.PREF_EMAIL_ALIASES);
        }

        int supportSectionOrder = passwordsAndAutofillSectionOrder;
        setPreferenceOrder(PREF_SUPPORT_SECTION, ++supportSectionOrder);

        setPreferenceOrder(PREF_RATE_BRAVE, ++supportSectionOrder);

        int aboutSectionOrder = supportSectionOrder;
        // This preference doesn't exist by default in Release mode
        if (findPreference(MainSettings.PREF_DEVELOPER) != null) {
            findPreference(MainSettings.PREF_DEVELOPER).setOrder(++aboutSectionOrder);
        }
        setPreferenceOrder(PREF_ABOUT_SECTION, ++aboutSectionOrder);

        // This preference doesn't exist by default in Release mode
        if (findPreference(MainSettings.PREF_DEVELOPER) != null) {
            findPreference(MainSettings.PREF_DEVELOPER).setOrder(++aboutSectionOrder);
        }
        setPreferenceOrder(PREF_ABOUT_CHROME, ++aboutSectionOrder);

        if (!shouldShowHomepagePreference()) {
            removePreferenceIfPresent(MainSettings.PREF_HOMEPAGE);
        }

        // We want to move the address bar preference to the Appearence settings.
        removePreferenceIfPresent(MainSettings.PREF_ADDRESS_BAR);

        // We have our own Appearance settings so we don't need the upstream's one.
        removePreferenceIfPresent(MainSettings.PREF_APPEARANCE);

        resortPreferenceScreenChildren();
    }

    // Tablets reach extensions from the toolbar instead.
    private static boolean shouldShowExtensionsPreference() {
        return !DeviceFormFactor.isTablet()
                && ChromeFeatureList.isEnabled(BraveFeatureList.BRAVE_ANDROID_EXTENSIONS);
    }

    /** Whether any toolbar carries a home button, which the homepage setting applies to. */
    @VisibleForTesting
    static boolean shouldShowHomepagePreference() {
        // We don't have home button on address bar at the moment. The bottom bar always carries
        // one, either itself or in the top toolbar.
        return DeviceFormFactor.isTablet()
                || BottomToolbarConfiguration.isBraveBottomControlsEnabled()
                || BottomBarConfigUtils.isBottomBarEnabled(ContextUtils.getApplicationContext())
                || BottomToolbarConfiguration.isToolbarBottomAnchored();
    }

    // PreferenceGroup (with orderingFromXml=false) only re-sorts its children list when
    // addPreference() is called, not when setOrder() is called on existing preferences.
    // The addPreference(mVpnCalloutPreference) in rearrangePreferenceOrders() fires before the
    // setPreferenceOrder() calls, so it sorts with stale XML orders. Removing and re-adding any
    // always-present preference triggers a final sort with all the correct final order values.
    private void resortPreferenceScreenChildren() {
        Preference featuresSectionPref = findPreference(PREF_FEATURES_SECTION);
        assumeNonNull(featuresSectionPref);
        getPreferenceScreen().removePreference(featuresSectionPref);
        getPreferenceScreen().addPreference(featuresSectionPref);
    }

    // A wrapper to suppress NullAway warning for the prefs which always present
    private void setPreferenceOrder(CharSequence key, int order) {
        Preference preference = findPreference(key);
        assumeNonNull(preference);
        preference.setOrder(order);
    }

    private void updatePreferenceIcon(String preferenceString, int drawable) {
        Preference preference = findPreference(preferenceString);
        if (preference != null) {
            preference.setIcon(drawable);
        }
    }

    private void removePreferenceIfPresent(String key) {
        Preference preference = getPreferenceScreen().findPreference(key);
        if (preference != null) {
            getPreferenceScreen().removePreference(preference);
            mRemovedPreferences.put(preference.getKey(), preference);
        }
    }

    private void updatePreferenceIcons() {
        updatePreferenceIcon(
                BraveEmailAliasesSectionController.PREF_EMAIL_ALIASES, R.drawable.ic_email_shield);
        updatePreferenceIcon(PREF_CONTENT_SETTINGS, R.drawable.ic_tune);
        updatePreferenceIcon(PREF_DOWNLOADS, R.drawable.ic_download);
        updatePreferenceIcon(PREF_LANGUAGES, R.drawable.ic_product_translate);
        updatePreferenceIcon(PREF_BRAVE_LANGUAGES, R.drawable.ic_product_translate);
        updatePreferenceIcon(PREF_ABOUT_CHROME, R.drawable.ic_info_outline);
        updatePreferenceIcon(PREF_ACCESSIBILITY, R.drawable.ic_accessibility);
        updatePreferenceIcon(PREF_PRIVACY, R.drawable.ic_bar_chart_search);
        updatePreferenceIcon(PREF_NOTIFICATIONS, R.drawable.ic_notification);
        updatePreferenceIcon(MainSettings.PREF_DEVELOPER, R.drawable.ic_code);
        updatePreferenceIcon(MainSettings.PREF_HOMEPAGE, R.drawable.ic_browser_home);
        updatePreferenceIcon(MainSettings.PREF_TABS, R.drawable.ic_browser_mobile_tabs);
        // Same icon as the "Set as default browser" main menu item.
        updatePreferenceIcon(MainSettings.PREF_DEFAULT_BROWSER, R.drawable.ic_set_as_default);
        updatePreferenceIcon(
                MainSettings.PREF_ADDRESS_BAR,
                BottomToolbarConfiguration.isToolbarTopAnchored()
                        ? R.drawable.ic_browser_mobile_tabs_top
                        : R.drawable.ic_browser_mobile_tabs_bottom);
        updatePreferenceIcon(MainSettings.PREF_AUTOFILL_AND_PASSWORDS, R.drawable.ic_autofill);
        updatePreferenceIcon(PREF_TOOLBAR_SHORTCUT, R.drawable.ic_browser_customizable_shortcut);
    }

    private void updateSearchEnginePreference() {
        if (!TemplateUrlServiceFactory.getForProfile(getProfile()).isLoaded()) {
            ChromeBasePreference searchEnginePref =
                    (ChromeBasePreference) findPreference(PREF_BRAVE_SEARCH_ENGINES);
            assumeNonNull(searchEnginePref);
            searchEnginePref.setEnabled(false);
            return;
        }
    }

    private void updateSummary(String preferenceString, int summary) {
        Preference p = findPreference(preferenceString);
        assumeNonNull(p);
        p.setSummary(summary);
    }

    private void updateSummaries() {
        updateSummary(PREF_BRAVE_STATS, BraveStatsPreferences.getPreferenceSummary());

        Preference browserLockPref = findPreference(PREF_BROWSER_LOCK);
        if (browserLockPref != null && getActivity() != null) {
            boolean deviceScreenLockEnabled =
                    IncognitoReauthSettingUtils.isDeviceScreenLockEnabled();
            invalidateSearchIndexIfBrowserLockGatingChanged(deviceScreenLockEnabled);
            if (!deviceScreenLockEnabled) {
                // No screen lock: redirect the tap straight to OS security settings so the user
                // isn't sent into a useless sub-screen. The toast explains the redirect and
                // should appear over the system settings. Some Android releases drop a toast
                // shown after a request to open another app, so show it first and delay the
                // intent briefly.
                browserLockPref.setOnPreferenceClickListener(
                        pref -> {
                            Context context = requireContext();
                            // Not org.chromium.ui.widget.Toast: that is a custom-view toast, which
                            // Android hides once Brave goes to the background. This plain text
                            // toast stays visible over the system settings.
                            android.widget.Toast.makeText(
                                            context,
                                            R.string.brave_browser_lock_requires_screen_lock,
                                            android.widget.Toast.LENGTH_LONG)
                                    .show();
                            PostTask.postDelayedTask(
                                    TaskTraits.UI_DEFAULT,
                                    () -> {
                                        if (!isAdded()
                                                || getActivity() == null
                                                || getActivity().isFinishing()) {
                                            return;
                                        }
                                        // This redirect hands control straight back to OS
                                        // security settings and returns shortly after, not a
                                        // genuine backgrounding, so don't let it needlessly
                                        // re-show the lock on return.
                                        BraveBrowserLockManager.suppressNextRearm();
                                        context.startActivity(
                                                IncognitoReauthSettingUtils
                                                        .getSystemSecuritySettingsIntent());
                                    },
                                    SECURITY_SETTINGS_REDIRECT_DELAY_MS);
                            return true;
                        });
            } else {
                browserLockPref.setOnPreferenceClickListener(null);
            }
        }
    }

    // The search index (unlike browserLockPref's own summary/click-listener above, which this
    // method already refreshes on every resume) isn't rebuilt just because this fragment
    // resumed — it's cached per profile for the lifetime of the Settings activity. Without this,
    // a user who leaves Settings open, configures a device screen lock from OS settings, and
    // comes back would keep getting stale Browser Lock search results until Settings is fully
    // closed and reopened. Detect the transition and force a rebuild on the next search.
    private void invalidateSearchIndexIfBrowserLockGatingChanged(boolean deviceScreenLockEnabled) {
        boolean indexable =
                IncognitoReauthManager.isIncognitoReauthFeatureAvailable()
                        && deviceScreenLockEnabled;
        if (mLastKnownBrowserLockIndexable != null && mLastKnownBrowserLockIndexable != indexable) {
            SettingsIndexDataHolder.getForProfile(getProfile()).setNeedsIndexing();
        }
        mLastKnownBrowserLockIndexable = indexable;
    }

    private void overrideChromiumPreferences() {
        // Replace fragment.
        Preference shieldsAndPrivacyPreference = findPreference(PREF_SHIELDS_AND_PRIVACY);
        assumeNonNull(shieldsAndPrivacyPreference);
        shieldsAndPrivacyPreference.setFragment(BravePrivacySettings.class.getName());
        Preference homePagePreference = findPreference(MainSettings.PREF_HOMEPAGE);
        if (homePagePreference != null) {
            homePagePreference.setFragment(BraveHomepageSettings.class.getName());
        }
        Preference accessibilityPreference = findPreference(PREF_ACCESSIBILITY);
        if (accessibilityPreference != null) {
            accessibilityPreference.setFragment(BraveAccessibilitySettings.class.getName());
        }
        Preference tabsPreference = findPreference(PREF_TABS);
        if (tabsPreference != null
                && BraveTabUiFeatureUtilities.isBraveAndroidTabGroupsSettingsFeatureEnabled()) {
            tabsPreference.setFragment(BraveTabsAndTabGroupsSettings.class.getName());
        }
    }

    private void setPreferenceListeners() {
        Preference closingAllTabsClosesBravePreference =
                findPreference(PREF_CLOSING_ALL_TABS_CLOSES_BRAVE);
        if (closingAllTabsClosesBravePreference != null) {
            closingAllTabsClosesBravePreference.setOnPreferenceChangeListener(this);
        }

        Preference braveOriginPreference = findPreference(PREF_BRAVE_ORIGIN);
        if (braveOriginPreference != null) {
            braveOriginPreference.setOnPreferenceClickListener(
                    new Preference.OnPreferenceClickListener() {
                        @Override
                        public boolean onPreferenceClick(Preference preference) {
                            handleOriginPreferenceClick();
                            return true;
                        }
                    });
        }
    }

    private void handleOriginPreferenceClick() {
        if (getActivity() == null || getActivity().isFinishing()) {
            return;
        }

        // A Play Store purchase exists but the SKUs order ID fetch is still in
        // flight (e.g. after a device change). Skip the paywall and open the
        // pref screen, which renders the fetching spinner.
        if (BraveOriginSubscriptionPrefs.isFetchingCredentials(getProfile())) {
            SettingsNavigationFactory.createSettingsNavigation()
                    .startSettings(getActivity(), BraveOriginPreferences.class);
            return;
        }

        // Always check SKUs SDK credential summary to handle both Play Store
        // purchases and linked desktop purchases.
        BraveOriginSubscriptionPrefs.requestCredentialSummary(
                getProfile(),
                new Callback<Boolean>() {
                    @Override
                    public void onResult(Boolean isActive) {
                        if (getActivity() == null || getActivity().isFinishing()) {
                            return;
                        }
                        if (isActive != null && isActive) {
                            SettingsNavigationFactory.createSettingsNavigation()
                                    .startSettings(getActivity(), BraveOriginPreferences.class);
                        } else {
                            Intent intent =
                                    new Intent(getActivity(), BraveOriginPlansActivity.class);
                            getActivity().startActivity(intent);
                        }
                    }
                });
    }

    private void initRateBrave() {
        Preference rateBravePreference = findPreference(PREF_RATE_BRAVE);
        assumeNonNull(rateBravePreference);
        rateBravePreference.setOnPreferenceClickListener(
                new Preference.OnPreferenceClickListener() {
                    @Override
                    public boolean onPreferenceClick(Preference preference) {
                        BraveRateDialogFragment rateDialogFragment =
                                BraveRateDialogFragment.newInstance(true);
                        rateDialogFragment.show(
                                getParentFragmentManager(), BraveRateDialogFragment.TAG_FRAGMENT);
                        return true;
                    }
                });

        Preference homeScreenWidgetPreference = findPreference(PREF_HOME_SCREEN_WIDGET);
        if (homeScreenWidgetPreference != null) {
            homeScreenWidgetPreference.setOnPreferenceClickListener(
                    new Preference.OnPreferenceClickListener() {
                        @Override
                        public boolean onPreferenceClick(Preference preference) {
                            BraveSearchWidgetUtils.requestPinAppWidget();
                            return true;
                        }
                    });
        }
    }

    @Override
    public boolean onPreferenceChange(Preference preference, Object newValue) {
        String key = preference.getKey();
        if (PREF_CLOSING_ALL_TABS_CLOSES_BRAVE.equals(key)) {
            CloseBraveManager.setClosingAllTabsClosesBraveEnabled((boolean) newValue);
        }

        return true;
    }

    /** Checks if Leo AI is disabled by policy and removes the preference if so. */
    private void checkLeoPolicyAndUpdatePreference() {
        if (BraveLeoPrefUtils.isLeoDisabledByPolicy(getProfile())) {
            removePreferenceIfPresent(PREF_BRAVE_LEO);
        }
    }

    /** Checks if News is disabled by policy via Brave Origin and removes the preference if so. */
    private void checkNewsPolicyAndUpdatePreference() {
        if (BraveNewsPolicy.isDisabledByPolicy(getProfile())) {
            removePreferenceIfPresent(PREF_BRAVE_NEWS_V2);
        }
    }

    /** Checks if Brave VPN is disabled by policy and removes the preference if so. */
    private void checkVpnPolicyAndUpdatePreference() {
        if (BraveVpnPolicy.isDisabledByPolicy(getProfile())) {
            removePreferenceIfPresent(PREF_BRAVE_VPN);
            removePreferenceIfPresent(PREF_BRAVE_VPN_CALLOUT);
        }
    }

    /** Checks if Brave Wallet is disabled by policy and removes the preference if so. */
    private void checkWalletPolicyAndUpdatePreference() {
        if (BraveWalletPolicy.isDisabledByPolicy(getProfile())) {
            removePreferenceIfPresent(PREF_BRAVE_WALLET);
        }
    }

    /**
     * Hides the policy-controlled feature rows (VPN/Rewards-News/Wallet/Leo/Email Aliases and the
     * VPN promo callout) for Brave Origin subscribers until the profile policy service has finished
     * applying Brave Origin policies, then evaluates their real policy state.
     *
     * <p>Brave Origin merges its feature policies into the managed pref store as part of profile
     * policy initialization. In the brief window before that completes -- most visibly when the
     * Settings screen is recreated by the app-language-change restart -- managed prefs still read
     * as unset, so {@code isDisabledByPolicy()} returns false and the disabled features (plus the
     * VPN promo) would momentarily appear until the screen is reopened
     * (https://github.com/brave/brave-browser/issues/56156).
     *
     * <p>This mirrors the native {@code brave_policy::PolicyInitializationWaiter} pattern used by
     * the Ads/Rewards/News services: gate on {@link PolicyService#isInitializationComplete()},
     * which Brave's profile policy provider reports incomplete until Brave Origin policies are
     * merged. Non-Origin users have no feature policies to wait for, so they evaluate immediately
     * and never observe the policy service.
     */
    private void updateFeaturePolicyPreferences() {
        // Non-Origin users: nothing to wait for, keep today's behavior (no hide, no observer).
        if (!BraveOriginSubscriptionPrefs.getIsCredentialSummaryActiveCached()) {
            applyFeaturePolicies();
            return;
        }

        PolicyService policyService = PolicyServiceFactory.getProfilePolicyService(getProfile());
        if (!policyService.isInitializationComplete()) {
            // Fail safe: keep the policy-controlled features hidden until policies are applied.
            setPolicyControlledPreferencesVisible(false);
            if (mFeaturePolicyServiceObserver == null) {
                mFeaturePolicyService = policyService;
                mFeaturePolicyServiceObserver =
                        new PolicyService.Observer() {
                            @Override
                            public void onPolicyServiceInitialized() {
                                removeFeaturePolicyServiceObserver();
                                // Posted to mirror the native PolicyInitializationWaiter, which
                                // avoids re-entrancy from the policy-service notification.
                                PostTask.postTask(
                                        TaskTraits.UI_DEFAULT,
                                        () -> {
                                            if (isAdded()) {
                                                updateFeaturePolicyPreferences();
                                            }
                                        });
                            }
                        };
                policyService.addObserver(mFeaturePolicyServiceObserver);
            }
            return;
        }

        removeFeaturePolicyServiceObserver();
        // Policies are applied: remove the features actually disabled by policy while they are
        // still hidden, then reveal the ones that remain. Removing before revealing means a
        // disabled row is never made visible, so it cannot flash.
        applyFeaturePolicies();
        setPolicyControlledPreferencesVisible(true);
    }

    /** Removes the policy-controlled feature rows that are disabled by policy. */
    private void applyFeaturePolicies() {
        checkLeoPolicyAndUpdatePreference();
        checkNewsPolicyAndUpdatePreference();
        checkVpnPolicyAndUpdatePreference();
        checkWalletPolicyAndUpdatePreference();
        if (mEmailAliasesController != null) {
            mEmailAliasesController.updateVisibility();
        }
    }

    /** Toggles visibility of every policy-controlled feature surface still on the screen. */
    private void setPolicyControlledPreferencesVisible(boolean visible) {
        setPreferenceVisibleIfPresent(PREF_BRAVE_LEO, visible);
        setPreferenceVisibleIfPresent(PREF_BRAVE_NEWS_V2, visible);
        setPreferenceVisibleIfPresent(PREF_BRAVE_VPN, visible);
        setPreferenceVisibleIfPresent(PREF_BRAVE_WALLET, visible);
        setPreferenceVisibleIfPresent(PREF_BRAVE_VPN_CALLOUT, visible);
        if (mEmailAliasesController != null) {
            if (visible) {
                // Email Aliases is hidden rather than removed when disabled, so re-evaluate it.
                mEmailAliasesController.updateVisibility();
            } else {
                setPreferenceVisibleIfPresent(
                        BraveEmailAliasesSectionController.PREF_EMAIL_ALIASES, false);
            }
        }
    }

    private void setPreferenceVisibleIfPresent(String key, boolean visible) {
        Preference preference = getPreferenceScreen().findPreference(key);
        if (preference != null) {
            preference.setVisible(visible);
        }
    }

    private void removeFeaturePolicyServiceObserver() {
        if (mFeaturePolicyService != null && mFeaturePolicyServiceObserver != null) {
            mFeaturePolicyService.removeObserver(mFeaturePolicyServiceObserver);
        }
        mFeaturePolicyService = null;
        mFeaturePolicyServiceObserver = null;
    }

    // Handles Settings-search results that have no android:fragment and therefore reach
    // MainSettings.openSearchResult(). Bytecode redirects that call here (see
    // BraveMainPreferenceBaseClassAdapter) so Brave-only keys can be handled before delegating the
    // rest back to the upstream implementation.
    public static boolean openSearchResult(
            Context context,
            Profile profile,
            String key,
            Bundle extras,
            ModalDialogManager modalDialogManager,
            boolean shownInTab) {
        if (PREF_HOME_SCREEN_WIDGET.equals(key)) {
            // The Home screen widget entry has no sub-screen to open; it triggers a system
            // "pin widget" request. Keep the search state as is, like the other external-activity
            // results handled upstream.
            BraveSearchWidgetUtils.requestPinAppWidget();
            return false;
        }
        if (PREF_RATE_BRAVE.equals(key)) {
            if (ContextUtils.activityFromContext(context) instanceof FragmentActivity activity) {
                BraveRateDialogFragment.newInstance(true)
                        .show(
                                activity.getSupportFragmentManager(),
                                BraveRateDialogFragment.TAG_FRAGMENT);
            }
            return false;
        }
        if (BraveEmailAliasesSectionController.PREF_EMAIL_ALIASES.equals(key)) {
            // Email Aliases opens in its own activity rather than a settings sub-screen.
            BraveEmailAliasesSectionController.open(ContextUtils.activityFromContext(context));
            return false;
        }
        return MainSettings.openSearchResult(
                context, profile, key, extras, modalDialogManager, shownInTab);
    }

    // Wraps MainSettings.SEARCH_INDEX_DATA_PROVIDER and additionally removes upstream preferences
    // that BraveMainPreferencesBase hides from the Brave main settings UI.
    private static final SettingsRoutes AUTOFILL_OPTIONS_SEARCH_INDEX_ROUTES =
            new SettingsRoutes(
                    MainSettings.class.getName(),
                    MainSettings.PREF_AUTOFILL_AND_PASSWORDS,
                    AutofillAndPasswordsFragment.class.getName(),
                    AutofillAndPasswordsFragment.PREF_AUTOFILL_SETTINGS,
                    AutofillAndPasswordsFragment.EXTRA_REFERRER,
                    AutofillAndPasswordsFragment.AutofillSettingsReferrer.SETTINGS_MENU);

    // Search headers come from the XML categories, which don't match the sections the main
    // settings are reordered into at runtime in rearrangePreferenceOrders().
    private static void updateSearchIndexSectionHeaders(
            Context context, SettingsIndexData indexData) {
        setSearchIndexHeader(
                context,
                indexData,
                R.string.prefs_section_features,
                PREF_SHIELDS_AND_PRIVACY,
                PREF_BRAVE_NEWS_V2,
                PREF_BRAVE_WALLET,
                PREF_BRAVE_PLAYLIST,
                PREF_BRAVE_VPN,
                PREF_BRAVE_LEO);
        setSearchIndexHeader(
                context,
                indexData,
                R.string.prefs_section_general,
                PREF_BRAVE_SEARCH_ENGINES,
                MainSettings.PREF_HOMEPAGE,
                PREF_HOME_SCREEN_WIDGET,
                PREF_SYNC,
                PREF_BRAVE_STATS,
                PREF_NOTIFICATIONS,
                PREF_CONTENT_SETTINGS,
                PREF_BRAVE_EXTENSIONS,
                PREF_DOWNLOADS,
                PREF_BROWSER_LOCK,
                PREF_BRAVE_ORIGIN,
                MainSettings.PREF_DEFAULT_BROWSER);
        setSearchIndexHeader(
                context,
                indexData,
                R.string.prefs_section_display,
                PREF_TABS,
                PREF_MEDIA,
                PREF_APPEARANCE,
                PREF_APP_ICON,
                PREF_NEW_TAB_PAGE,
                PREF_ACCESSIBILITY,
                PREF_BRAVE_LANGUAGES,
                MainSettings.PREF_AUTOFILL_AND_PASSWORDS);
        setSearchIndexHeader(context, indexData, R.string.prefs_support_section, PREF_RATE_BRAVE);
        setSearchIndexHeader(
                context,
                indexData,
                R.string.prefs_about_section,
                MainSettings.PREF_DEVELOPER,
                PREF_ABOUT_CHROME);
    }

    private static void setSearchIndexHeader(
            Context context, SettingsIndexData indexData, @StringRes int headerId, String... keys) {
        String header = context.getString(headerId);
        for (String key : keys) {
            SettingsIndexData.Entry entry =
                    indexData.getEntryForKey(MainSettings.class.getName(), key);
            if (entry == null) continue;
            indexData.updateEntry(
                    entry.id, new SettingsIndexData.Entry.Builder(entry).setHeader(header).build());
        }
    }

    public static final ChromeBaseSearchIndexProvider SEARCH_INDEX_DATA_PROVIDER =
            new ChromeBaseSearchIndexProvider(MainSettings.class.getName(), 0) {

                @Override
                public void initPreferenceXml(
                        Context context,
                        Profile profile,
                        SettingsIndexData indexData,
                        Map<String, SearchIndexProvider> providerMap) {
                    MainSettings.SEARCH_INDEX_DATA_PROVIDER.initPreferenceXml(
                            context, profile, indexData, providerMap);
                    // Also index preferences from brave_main_preferences.xml, which is loaded
                    // alongside main_preferences.xml at runtime.
                    PreferenceParser.parseAndPopulate(
                            context,
                            R.xml.brave_main_preferences,
                            indexData,
                            MainSettings.class.getName(),
                            new Bundle(),
                            providerMap);
                }

                @Override
                public void updateDynamicPreferences(
                        Context context, SettingsIndexData indexData, Profile profile) {
                    MainSettings.SEARCH_INDEX_DATA_PROVIDER.updateDynamicPreferences(
                            context, indexData, profile);
                    BraveAutofillOptionsSearchIndex.updateSearchIndexEntries(
                            context, indexData, AUTOFILL_OPTIONS_SEARCH_INDEX_ROUTES);
                    updateSearchIndexSectionHeaders(context, indexData);
                    // Remove upstream preferences hidden from the main settings UI.
                    // "languages" is safe to remove now that
                    // LanguageSettings.SEARCH_INDEX_DATA_PROVIDER
                    // is replaced by BraveLanguageSettings.SEARCH_INDEX_DATA_PROVIDER in the
                    // registry.
                    indexData.removeEntry(getUniqueId("languages"));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_SIGN_IN));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_SEARCH_ENGINE));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_DOWNLOADS));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_SAFETY_HUB));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_SETTINGS_PROMO_CARD));
                    indexData.removeEntry(
                            getUniqueId(MainSettings.PREF_ACCOUNT_AND_GOOGLE_SERVICES_SECTION));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_GOOGLE_SERVICES));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_PRIVACY));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_APPEARANCE));
                    indexData.removeEntry(getUniqueId(MainSettings.PREF_ADDRESS_BAR));
                    // Account section is only shown when Brave Account is enabled.
                    if (!BraveAccountFeatures.isBraveAccountEnabled()) {
                        indexData.removeEntry(
                                getUniqueId(BraveAccountSectionController.PREF_BRAVE_ACCOUNT));
                    }
                    if (!BraveEmailAliasesSectionController.isEnabled(profile)) {
                        indexData.removeEntry(
                                getUniqueId(BraveEmailAliasesSectionController.PREF_EMAIL_ALIASES));
                    }
                    // Leaf switch with no sub-screen to navigate to from search results.
                    indexData.removeEntry(getUniqueId(PREF_CLOSING_ALL_TABS_CLOSES_BRAVE));
                    // Leaf prefs from brave_main_preferences.xml that are conditionally hidden.
                    if (!BraveSearchWidgetUtils.isRequestPinAppWidgetSupported()) {
                        indexData.removeEntry(getUniqueId(PREF_HOME_SCREEN_WIDGET));
                    }
                    if (!shouldShowExtensionsPreference()) {
                        indexData.removeEntry(getUniqueId(PREF_BRAVE_EXTENSIONS));
                    }
                    if (!IncognitoReauthManager.isIncognitoReauthFeatureAvailable()
                            || !IncognitoReauthSettingUtils.isDeviceScreenLockEnabled()) {
                        indexData.removeEntry(getUniqueId(PREF_BROWSER_LOCK));
                    }
                    // Remove features disabled by Brave Origin or enterprise policy.
                    if (BraveLeoPrefUtils.isLeoDisabledByPolicy(profile)) {
                        indexData.removeEntry(getUniqueId(PREF_BRAVE_LEO));
                    }
                    if (BraveNewsPolicy.isDisabledByPolicy(profile)) {
                        indexData.removeEntry(getUniqueId(PREF_BRAVE_NEWS_V2));
                    }
                    if (BraveVpnPolicy.isDisabledByPolicy(profile)) {
                        indexData.removeEntry(getUniqueId(PREF_BRAVE_VPN));
                    }
                    if (BraveWalletPolicy.isDisabledByPolicy(profile)) {
                        indexData.removeEntry(getUniqueId(PREF_BRAVE_WALLET));
                        // Also remove wallet-related entries from site settings.
                        String siteSettingsFrag = SiteSettings.class.getName();
                        indexData.removeEntryForKey(
                                siteSettingsFrag,
                                BraveSiteSettingsPreferencesBase.ETHEREUM_CONNECTED_SITES_KEY);
                        indexData.removeEntryForKey(
                                siteSettingsFrag,
                                BraveSiteSettingsPreferencesBase.SOLANA_CONNECTED_SITES_KEY);
                    }
                    // Replace the AppearancePreferences entry so that the search result opens
                    // BraveCustomizeMenuPreferenceFragment directly with the last live bundle
                    // (cached when the user opened Settings via the app menu). Only replace when
                    // the bundle is available — avoids overwriting a valid cached entry with null
                    // on sessions where populateBundle has not yet been called.
                    @Nullable Bundle searchBundle = CustomizeBraveMenu.getBundleForSearchResults();
                    if (searchBundle != null) {
                        indexData.removeEntryForKey(
                                AppearancePreferences.class.getName(),
                                AppearancePreferences.PREF_BRAVE_CUSTOMIZE_MENU);
                        indexData.addEntryForKey(
                                MainSettings.class.getName(),
                                AppearancePreferences.PREF_BRAVE_CUSTOMIZE_MENU,
                                context.getString(R.string.customize_menu_title),
                                null,
                                searchBundle,
                                org.chromium.brave.browser.customize_menu.settings
                                        .BraveCustomizeMenuPreferenceFragment.class
                                        .getName());
                    }
                }
            };
}
